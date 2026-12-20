#include "ActivityManager.h"

#include <Arduino.h>
#include <GlyphProvider.h>
#include <HalCapabilities.h>
#include <HalPowerManager.h>
#include <Logging.h>
#include <Memory.h>  // makeUniqueNoThrow
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

#include <algorithm>

#include "CrossPointState.h"
#include "DarkMode.h"
#include "DarkModeNow.h"
#include "FlashLayoutNotice.h"
#include "OpdsServerStore.h"
#include "SdCardFontGlobals.h"
#include "SettingsList.h"
#include "SilentRestart.h"
#include "boot_sleep/BootActivity.h"
#include "boot_sleep/SleepActivity.h"
#include "browser/OpdsBookBrowserActivity.h"
#include "components/UITheme.h"
#include "home/FileBrowserActivity.h"
#include "home/GlobalBookmarksActivity.h"
#include "home/HomeActivity.h"
#include "home/HomeMenu.h"
#include "home/HomeMoreActivity.h"
#include "network/CrossPointWebServerActivity.h"
#include "network/WifiSessionEnd.h"
#include "reader/ReaderActivity.h"
#include "settings/OpdsServerListActivity.h"
#include "settings/SettingsActivity.h"
#include "util/FlashLayoutNoticeActivity.h"
#include "util/FullScreenMessageActivity.h"
#include "util/SerialCommandGrammar.h"

// Guards ActivityManager's cross-task state (requestedUpdate, waitingTaskHandle),
// which the loop task and the render task both touch.
//
// This used to pass a null mux. That is a latent bug that only
// bites on a dual-core part: on the single-core ESP32-C3 the port ignores the
// mux and just disables interrupts, so a null pointer is harmless — but on the
// dual-core ESP32-S3 the same macro performs a real spinlock_acquire() and
// asserts the lock is non-null. It boot-looped the X4 Pro with
// "assert failed: spinlock_acquire spinlock.h:84 (lock)".
//
// One mux for all four sections is deliberate: they are short, they guard the
// same handful of fields, and sharing one preserves the mutual exclusion the
// nullptr form gave them (a global interrupt disable made every section
// exclusive with every other).
static portMUX_TYPE activityStateMux = portMUX_INITIALIZER_UNLOCKED;

#ifndef DEBUG_MEMORY_CONSUMPTION
#define DEBUG_MEMORY_CONSUMPTION 0
#endif

void ActivityManager::begin() {
  // Create FreeRTOS objects here rather than in the constructor: ActivityManager
  // is a global, and its constructor runs before the scheduler starts. Calling
  // xSemaphoreCreateMutex() that early corrupts the TLSF heap metadata.
  renderingMutex = xSemaphoreCreateMutex();
  assert(renderingMutex != nullptr && "Failed to create rendering mutex");

  // 10 KB: the render task runs the firmware's deepest call chains — page build/parse, CSS
  // resolve, image decode (JPEG/PNG) + dither — and its stack abuts the heap top, so an
  // overflow spills into the heap and surfaces as a corruption assert elsewhere (see the
  // documented hazard in EpubReaderActivity). Field high-water dipped to ~1.7 KB free of the
  // former 8 KB on a parse-on-render-task pass; +2 KB restores a safer margin. renderTaskLoop()
  // also warns (RENDER_STACK_WARN_BYTES) if the live margin ever gets thin again.
  // Pin the render task to CPU 1 on dual-core parts (S3), CPU 0 on single-core
  // (C3, where this is the only choice and the call is equivalent to
  // xTaskCreate). Ported from upstream/develop, whose comment gives the reason:
  // keep long renders and cover decodes off CPU 0's idle watchdog. CPU 0 also
  // runs the Arduino loop task and the system/WiFi tasks, so a multi-second page
  // build or JPEG decode landing there can starve the idle task and trip the
  // watchdog. On the C3 this changes nothing.
#if defined(configNUM_CORES) && configNUM_CORES > 1
  constexpr BaseType_t renderTaskCore = 1;
#else
  constexpr BaseType_t renderTaskCore = 0;
#endif
  xTaskCreatePinnedToCore(&renderTaskTrampoline, "ActivityManagerRender",
                          10240,              // Stack size (bytes)
                          this,               // Parameters
                          1,                  // Priority
                          &renderTaskHandle,  // Task handle
                          renderTaskCore);
  assert(renderTaskHandle != nullptr && "Failed to create render task");
}

#if DEBUG_MEMORY_CONSUMPTION
static void logActivityStackState(const char* stage, Activity* currentActivity, size_t stackSize) {
  const uint32_t freeHeap = esp_get_free_heap_size();
  const uint32_t contigHeap = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
  LOG_DBG("ACT", "%s: current=%s stackSize=%zu free=%lu contig=%lu", stage,
          currentActivity ? currentActivity->getName().c_str() : "<none>", stackSize, freeHeap, contigHeap);
}
#else
static inline void logActivityStackState(const char*, Activity*, size_t) {}
#endif

// A replace that unwound the stack, such as a global action, can leave the radio up: the Wi-Fi picker leaves it to the
// screen that opened it, whose session end then never ran (Settings' Wi-Fi actions end theirs in a result handler,
// endRadioLeftOnBySettingAction(); the clock screens only once their join is done). Ended once every screen has exited,
// unless the next one takes the radio over (it uses Wi-Fi) or the background sync holds it (the worker turns it off
// itself). A restart goes where the replace was going: the open book for a reader, otherwise Home.
static void endWifiSessionLeftUp(const Activity& next) {
  if (WiFi.getMode() == WIFI_MODE_NULL || next.usesWifi()) return;
#if CROSSPOINT_KOREADER_AUTOSYNC
  if (KOReaderSyncWorker::isBusy()) return;
#endif
  LOG_INF("ACT", "The screens left the radio up; ending the session");
  if (wifi_session::end("ACT") == wifi_session::Exit::CarryOn) return;
  if (next.isReaderActivity()) {
    silentRestartToReader();
  } else {
    silentRestart();
  }
}

void ActivityManager::renderTaskTrampoline(void* param) {
  auto* self = static_cast<ActivityManager*>(param);
  self->renderTaskLoop();
}

void ActivityManager::renderTaskLoop() {
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
  // The kernel's CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK is OFF in the precompiled
  // arduino-esp32 IDF libs and can't be flipped without rebuilding IDF. The canary
  // (configCHECK_FOR_STACK_OVERFLOW==2) IS on but only fires at a context switch —
  // too late here, because a deep render excursion spills into the heap and the next
  // synchronous free trips multi_heap poisoning before any yield. Install the
  // end-of-stack hardware watchpoint ourselves on THIS task so an overflow faults at
  // the exact instruction that writes past the stack limit, yielding a backtrace at
  // the offending frame. Single-core C3: one set persists (the kernel does not re-arm
  // watchpoints on context switch when the Kconfig option is off), and the watched
  // address belongs only to this task's stack, so other tasks can't false-trigger it.
  vPortSetStackWatchpoint(pxTaskGetStackStart(nullptr));
#endif
  while (true) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    // Acquire the lock before reading currentActivity to avoid a TOCTOU race
    // where the main task deletes the activity between the null-check and render().
    RenderLock lock;
    if (currentActivity) {
      HalPowerManager::Lock powerLock;  // Ensure we don't go into low-power mode while rendering
      // Publish "a pass is in flight" from INSIDE the lock, so a transition holding the mutex
      // can read it as proof that no pass can begin behind its back. It stays set across the
      // window where render() drops the mutex (renderContents' pre-waveform unlock), which is
      // exactly the window a plain RenderLock cannot see — see RenderLock(ExclusiveActivityAccess).
      renderPassActive.store(true, std::memory_order_release);
      renderPassesStarted.fetch_add(1, std::memory_order_relaxed);
      // A Dark Mode change since the last frame (Settings, the web settings, the light drawer) lands on this one.
      applyOutputPolarity();
      renderer.setRefreshBudgetPages(static_cast<uint8_t>(SETTINGS.getRefreshFrequency()));
      renderer.setCleanAfterPictures(SETTINGS.halfRefreshAfterImagePage != 0);
      {
        // A screen that draws book text draws its first-sight glyphs in the secondary framebuffer, not on the heap:
        // black-and-white screens all. The reader keeps it for its grayscale passes and pre-renders.
        const bool lend = currentActivity->drawsBookText() && !currentActivity->isReaderActivity();
        const glyph_miss::LendScope glyphLend(lend ? &lendFramebufferForGlyphs : nullptr);
        currentActivity->render(std::move(lock));
      }
      renderer.countFastRefreshes(true);
      // Cleared unconditionally on every exit path of render(): the call cannot throw
      // (-fno-exceptions) and every `return` inside it lands here.
      renderPassActive.store(false, std::memory_order_release);
      // Always-on guard (cheap; one read): warn once if the render task's stack high-water gets
      // dangerously thin. The render task's stack abuts the heap top — an overflow spills into
      // the heap and shows up as an unrelated corruption assert. Tracks the running minimum so
      // it only logs when a new low crosses the threshold (no per-pass spam). uxTaskGetStack...
      // returns bytes on the C3 (StackType_t == uint8_t).
      {
        static constexpr unsigned RENDER_STACK_WARN_BYTES = 1536;
        static unsigned lowestRenderStackFree = UINT_MAX;
        const unsigned stackFree = static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr));
        if (stackFree < lowestRenderStackFree) {
          lowestRenderStackFree = stackFree;
          if (stackFree < RENDER_STACK_WARN_BYTES) {
            LOG_ERR("MEM", "Render task stack LOW: %u bytes free (new min) — stack-into-heap overflow risk", stackFree);
          }
        }
      }
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
      // Render runs the deepest call chains in the firmware (page build + image
      // decode + dither) on this task's fixed 8 KB stack, which is heap-allocated
      // at the top of RAM abutting the heap's top block. If a render pass overflows
      // it spills downward into that block, surfacing later as a lazy multi_heap
      // poisoning assert on an unrelated free (e.g. a JPEG cleanup). The high-water
      // mark is the MINIMUM free stack ever seen by this task, so sampling it right
      // after render() returns captures the deepest excursion of the pass just run.
      // bytes (StackType_t == uint8_t on the C3). Approaching 0 ⇒ overflow.
      // Emit the stack high-water on its own line BEFORE the heap walk: if the
      // corruption is a stack-into-heap spill, heap_caps_check_integrity_all() can
      // itself fault while chasing trampled TLSF pointers (see the warning on
      // checkHeapIntegrity in EpubReaderActivity), which would swallow this number.
      const unsigned stackFreeBytes = static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr));
      LOG_INF("MEM", "Render pass done [%s]: stack high-water=%u bytes free (min ever)",
              currentActivity->getName().c_str(), stackFreeBytes);
      if (!heap_caps_check_integrity_all(/*print_errors=*/true)) {
        LOG_ERR("MEM", "HEAP CORRUPT immediately after render pass <-- the render task is the writer");
      }
#endif
    }
    // Notify any task blocked in requestUpdateAndWait() that the render is done.
    TaskHandle_t waiter = nullptr;
    taskENTER_CRITICAL(&activityStateMux);
    waiter = waitingTaskHandle;
    waitingTaskHandle = nullptr;
    taskEXIT_CRITICAL(&activityStateMux);
    if (waiter) {
      xTaskNotify(waiter, 1, eIncrement);
    }
  }
}

// Refresh hygiene (RefreshPolicy.h, docs/activity-manager.md "Refresh hygiene"): an activity change is where an owed
// clean is paid, by the first frame that may pay. Opening an overlay is not one: the sheet is part of the screen it
// covers, and closing it returns to that screen, which pays. The wake needs no exception: its HALF pays the debt off,
// and the reader's first frame over the same page then adds one page, below any budget of 2 or more.
void ActivityManager::noteRefreshCheckpoint() {
  if (!currentActivity) return;
  renderer.weighFrames(!currentActivity->isReaderActivity());
  if (!currentActivity->opensAsOverlay()) renderer.markRefreshCheckpoint();
}

void ActivityManager::applyOutputPolarity() {
  const auto screen = currentActivity ? currentActivity->outputPolarity() : DarkMode::ScreenPolarity::FollowDarkMode;
  renderer.setOutputInverted(DarkMode::invertsOutput(DarkModeNow::isDark(), screen, renderer.isOutputInverted()));
}

void ActivityManager::loop() {
  // Drain leftover input after an activity transition so that the button press/release
  // used to leave one activity cannot bleed into the next.  We consume events until
  // every button is released and no press/release edges remain.
  if (drainInput) {
    if (mappedInput.wasAnyPressed() || mappedInput.wasAnyReleased() ||
        mappedInput.isPressed(MappedInputManager::Button::Back) ||
        mappedInput.isPressed(MappedInputManager::Button::Confirm) ||
        mappedInput.isPressed(MappedInputManager::Button::Left) ||
        mappedInput.isPressed(MappedInputManager::Button::Right) ||
        mappedInput.isPressed(MappedInputManager::Button::Up) ||
        mappedInput.isPressed(MappedInputManager::Button::Down)) {
      // Still have pending input — skip the activity loop but continue with
      // the rest (pending-action processing, render flushing) so that
      // transitions and screen updates are not delayed.
    } else {
      drainInput = false;
    }
  }

  if (!drainInput && currentActivity) {
    // Note: do not hold a lock here, the loop() method must be responsible for acquire one if needed
    currentActivity->loop();
  }

  while (pendingAction != PendingAction::None) {
    if (pendingAction == PendingAction::Pop) {
      // Exclusive: this branch destroys currentActivity, so it must also outwait an
      // in-flight render pass, not just the mutex.
      RenderLock lock{RenderLock::ExclusiveActivityAccess{}};

      if (!currentActivity) {
        // Should never happen in practice
        LOG_ERR("ACT", "Pop set but currentActivity is null; ignoring pop request");
        pendingAction = PendingAction::None;
        continue;
      }

      const bool exitingReader = currentActivity->isReaderActivity();
      ActivityResult pendingResult = std::move(currentActivity->result);

      // Destroy the current activity
      exitActivity(lock);
      pendingAction = PendingAction::None;

      sdFontSystem.releaseFamilyList();  // see the Replace path
      if (stackActivities.empty()) {
        LOG_DBG("ACT", "No more activities on stack, returning from child");
        if (exitingReader) {
          unloadSdFontIfLoaded();
        }
        lock.unlock();  // returnFromChild may acquire its own lock via replaceActivity
        returnFromChild();
        continue;  // Will launch the target activity immediately

      } else {
        if (stackActivities.back()->buriedStateReleased) {
          // The activity below dropped its rows for a download; it cannot be drawn again. Every
          // download that releases reboots in its own onExit(), so this is only the net.
          LOG_ERR("ACT", "Resuming an activity whose state was released; rebooting to Settings");
          SETTINGS.saveToFile();
          silentRestartToSettings();
        }
        currentActivity = std::move(stackActivities.back());
        stackActivities.pop_back();
        refreshWifiActivityFlag();
        noteActivityChanged();
        if (exitingReader && !currentActivity->isReaderActivity()) {
          unloadSdFontIfLoaded();
        }
        syncBookFonts();
        LOG_DBG("ACT", "Popped from activity stack, new size = %zu", stackActivities.size());
        // Handle result if necessary
        if (currentActivity->resultHandler) {
          LOG_DBG("ACT", "Handling result for popped activity");

          // Move it here to avoid the case where handler calling another startActivityForResult()
          auto handler = std::move(currentActivity->resultHandler);
          currentActivity->resultHandler = nullptr;
          lock.unlock();  // Handler may acquire its own lock
          handler(pendingResult);
        }

        // Arm input drain so the button that triggered the pop doesn't bleed into the
        // restored activity (or into a new activity the handler just pushed).
        drainInput = true;
        buttonEvents.drain();

        // Request an update to ensure the popped activity gets re-rendered
        if (pendingAction == PendingAction::None) {
          requestUpdate();
        }

        // Handler may request another pending action, we will handle it in the next loop iteration
        continue;
      }

    } else if (pendingActivity) {
      // Current activity has requested a new activity to be launched
      // Exclusive: the Replace path destroys currentActivity (and the Push path hands it to the
      // stack while the render task may still hold a pointer to it), so both need the render
      // pass to have finished, not merely the mutex to be free.
      RenderLock lock{RenderLock::ExclusiveActivityAccess{}};

      const bool enteringReader = pendingActivity->isReaderActivity();
      const bool exitingReader = currentActivity && currentActivity->isReaderActivity();
      const bool shouldUnloadSdFont = exitingReader && !enteringReader;

      if (pendingAction == PendingAction::Replace) {
#if DEBUG_MEMORY_CONSUMPTION
        logActivityStackState("replace_before", currentActivity.get(), stackActivities.size());
#endif
        // Destroy the current activity
        exitActivity(lock);
        // Clear the stack
        while (!stackActivities.empty()) {
          stackActivities.back()->onExit();
          stackActivities.pop_back();
        }
        endWifiSessionLeftUp(*pendingActivity);
        if (shouldUnloadSdFont) {
          unloadSdFontIfLoaded();
        }
#if DEBUG_MEMORY_CONSUMPTION
        logActivityStackState("replace_after_clear", nullptr, stackActivities.size());
#endif
      } else if (pendingAction == PendingAction::Push) {
#if DEBUG_MEMORY_CONSUMPTION
        logActivityStackState("push_before", currentActivity.get(), stackActivities.size());
#endif
        // Move current activity to stack
        stackActivities.push_back(std::move(currentActivity));
#if DEBUG_MEMORY_CONSUMPTION
        LOG_DBG("ACT", "Pushed to activity stack, new size = %zu", stackActivities.size());
        logActivityStackState("push_after", currentActivity.get(), stackActivities.size());
#else
        LOG_DBG("ACT", "Pushed to activity stack, new size = %zu", stackActivities.size());
#endif
      }
      // The SD font list goes at every screen change (~12 KB on the X3): a book reads only the families it draws, the
      // option rows only the names, and a screen that shows the families reads the list again. Read late, it splits the
      // largest block while it is held: on the X3 Home had a 20,468 B one after the font picker, against 61,428 B
      // (2026-11-16). Nothing holds a family of it across this, and nothing draws.
      sdFontSystem.releaseFamilyList();
      pendingAction = PendingAction::None;
      currentActivity = std::move(pendingActivity);
      refreshWifiActivityFlag();
      noteActivityChanged();
      syncBookFonts();

      lock.unlock();  // onEnter may acquire its own lock
      currentActivity->onEnter();

      // Arm input drain so the button that triggered the transition doesn't bleed
      // into the new activity.
      drainInput = true;
      buttonEvents.drain();

      // onEnter may request another pending action, we will handle it in the next loop iteration
      continue;
    }
  }

  if (requestedUpdate) {
    taskENTER_CRITICAL(&activityStateMux);
    requestedUpdate = false;
    taskEXIT_CRITICAL(&activityStateMux);
    // Using direct notification to signal the render task to update
    // Increment counter so multiple rapid calls won't be lost
    if (renderTaskHandle) {
      xTaskNotify(renderTaskHandle, 1, eIncrement);
    }
  }
}

void ActivityManager::exitActivity(const RenderLock& lock) {
  // Note: lock must be held by the caller
  if (currentActivity) {
    currentActivity->onExit();
    currentActivity.reset();
    refreshWifiActivityFlag();
  }
}

void ActivityManager::syncBookFonts() {
  // A reader anywhere on the stack owns the fonts: its menu, TOC and lists borrow from its set.
  syncUiBookFonts(currentActivity && currentActivity->drawsBookText(), isReaderActivity());
}

void ActivityManager::refreshWifiActivityFlag() {
  // The whole stack, not just the top: a network activity with a prompt or a picker above it still
  // owns the radio -- it brought it up and takes it down in its own onExit().
  bool uses = currentActivity && currentActivity->usesWifi();
  for (const auto& buried : stackActivities) uses = uses || buried->usesWifi();
  activityUsesWifi.store(uses, std::memory_order_relaxed);
}

void ActivityManager::replaceActivity(std::unique_ptr<Activity>&& newActivity) {
  // Note: no lock here, this is usually called by loop() and we may run into deadlock
  if (currentActivity) {
    // Defer launch if we're currently in an activity, to avoid deleting the current activity
    // leading to the "delete this" problem
#if DEBUG_MEMORY_CONSUMPTION
    LOG_DBG("ACT", "replaceActivity requested: current=%s stackSize=%zu", currentActivity->getName().c_str(),
            stackActivities.size());
#endif
    pendingActivity = std::move(newActivity);
    pendingAction = PendingAction::Replace;
  } else {
    // No current activity, safe to launch immediately
    currentActivity = std::move(newActivity);
    refreshWifiActivityFlag();
    noteActivityChanged();
    syncBookFonts();
    currentActivity->onEnter();
  }
}

void ActivityManager::goToFileTransfer(NetworkMode /*selected*/) {
  // The activity does not preselect a row yet; the parameter keeps the call sites upstream-shaped.
  replaceActivity(std::make_unique<CrossPointWebServerActivity>(renderer, mappedInput));
}

void ActivityManager::goToSettings(const int tab) {
  replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInput, tab));
}

void ActivityManager::goToFileBrowser(std::string path, std::string focusName) {
  const bool isRoot = (path.empty() || path == "/") && focusName.empty();
  const auto mode = isRoot ? FileBrowserActivity::Mode::Recents : FileBrowserActivity::Mode::Books;
  replaceActivity(
      std::make_unique<FileBrowserActivity>(renderer, mappedInput, std::move(path), std::move(focusName), mode));
}

// Recent Books is Browse Files over the recent-books list: the same views, keys and Options.
void ActivityManager::goToRecentBooks(std::string focusName) {
  replaceActivity(std::make_unique<FileBrowserActivity>(renderer, mappedInput, "/", std::move(focusName),
                                                        FileBrowserActivity::Mode::Recents));
}

void ActivityManager::goToGlobalBookmarks() { goToGlobalBookmarks({}); }

void ActivityManager::goToGlobalBookmarks(ReturnHint hint) {
  hasReturnHint = false;
  replaceActivity(std::make_unique<GlobalBookmarksActivity>(renderer, mappedInput, std::move(hint)));
}

void ActivityManager::goToBrowser() {
  const auto& servers = OPDS_STORE.getServers();
  // Skip the server picker when there's only one server configured
  if (servers.size() == 1) {
    replaceActivity(std::make_unique<OpdsBookBrowserActivity>(renderer, mappedInput, servers[0]));
  } else {
    replaceActivity(std::make_unique<OpdsServerListActivity>(renderer, mappedInput, true));
  }
}

void ActivityManager::goToBrowserWithSearch(std::string query) {
  const auto& servers = OPDS_STORE.getServers();
  if (servers.size() == 1) {
    replaceActivity(std::make_unique<OpdsBookBrowserActivity>(renderer, mappedInput, servers[0], std::move(query)));
  } else {
    replaceActivity(std::make_unique<OpdsServerListActivity>(renderer, mappedInput, true, std::move(query)));
  }
}

void ActivityManager::armBookOpenRefresh(const std::string& path) const {
  // The reader's first page diffs against whatever the panel holds -- a list and its covers, the
  // carousel, a menu, the last book's page -- and a FAST diff of a change that size leaves the old
  // screen ghosting through. A HALF clears it. Measured on cached opens: about 0.1 s more on the X3,
  // where the page's HALF is the plain `_half` (a 453 ms waveform against 383 ms FAST); 1.4 s more
  // on the T5S3, and 0.7 s from a list, which no longer paints the busy indicator first
  // (showBusyIndicator()).
  // Not for a picture: the viewer refreshes it HALF itself, and an armed HALF would go on its
  // loading popup instead.
  if (ReaderActivity::isImageFile(path)) return;
  renderer.setNextDisplayRefreshMode(HalDisplay::HALF_REFRESH);
}

void ActivityManager::openBook(std::string path) {
  armBookOpenRefresh(path);
  goToReader(std::move(path));
}

void ActivityManager::goToReader(std::string path) {
  // The book's font is loaded by ReaderActivity::onEnter(), once the activity it replaces has exited.
  replaceActivity(std::make_unique<ReaderActivity>(renderer, mappedInput, std::move(path)));
}

void ActivityManager::replaceWithReader(std::string path, ReturnHint hint) {
  armBookOpenRefresh(path);
  returnHint = std::move(hint);
  hasReturnHint = true;
  replaceActivity(std::make_unique<ReaderActivity>(renderer, mappedInput, std::move(path)));  // see goToReader()
}

void ActivityManager::replaceWithFileBrowser(std::string path, ReturnHint hint, std::string focusName) {
  returnHint = std::move(hint);
  hasReturnHint = true;
  replaceActivity(std::make_unique<FileBrowserActivity>(renderer, mappedInput, std::move(path), std::move(focusName)));
}

void ActivityManager::returnFromChild() {
  if (!hasReturnHint) {
    goHome();
    return;
  }
  ReturnHint hint = std::move(returnHint);
  returnHint = {};
  hasReturnHint = false;

  switch (hint.target) {
    case ReturnTo::FileBrowser:
      goToFileBrowser(std::move(hint.path), std::move(hint.selectName));
      break;
    case ReturnTo::AllFiles:
      replaceActivity(std::make_unique<FileBrowserActivity>(renderer, mappedInput, std::move(hint.path),
                                                            std::move(hint.selectName),
                                                            FileBrowserActivity::Mode::AllFiles));
      break;
    case ReturnTo::RecentBooks:
      goToRecentBooks(std::move(hint.selectName));
      break;
    case ReturnTo::GlobalBookmarks:
      goToGlobalBookmarks(std::move(hint));
      break;
    case ReturnTo::Home:
    default:
      goHome(std::move(hint.selectName), hint.selectIndex);
      break;
  }
}

void ActivityManager::goToSleep(bool fromTimeout) {
  sleepTransition = true;
  replaceActivity(std::make_unique<SleepActivity>(renderer, mappedInput, fromTimeout));
  loop();  // Important: sleep screen must be rendered immediately, the caller will go to sleep right after this returns
  sleepTransition = false;
}

void ActivityManager::goToBoot() { replaceActivity(std::make_unique<BootActivity>(renderer, mappedInput)); }

void ActivityManager::goToFullScreenMessage(std::string message, EpdFontFamily::Style style) {
  replaceActivity(std::make_unique<FullScreenMessageActivity>(renderer, mappedInput, std::move(message), style));
}

void ActivityManager::goToFlashLayoutNotice() {
  replaceActivity(std::make_unique<FlashLayoutNoticeActivity>(renderer, mappedInput));
}
void ActivityManager::goToHomeMore() { replaceActivity(std::make_unique<HomeMoreActivity>(renderer, mappedInput)); }

void ActivityManager::goToHomeMenuAction(const HomeMenuAction action) {
  switch (action) {
    case HomeMenuAction::FileBrowser:
      goToRecentBooks();
      break;
    case HomeMenuAction::Recents:
      goToRecentBooks();
      break;
    case HomeMenuAction::GlobalBookmarks:
      goToGlobalBookmarks();
      break;
    case HomeMenuAction::FileTransfer:
      goToFileTransfer();
      break;
    case HomeMenuAction::More:
      goToHomeMore();
      break;
    case HomeMenuAction::Settings:
      goToSettings();
      break;
    default:
      break;
  }
}
void ActivityManager::goHome(std::string focusBookPath, int focusSelectorIndex) {
  hasReturnHint = false;
  // A board left with another firmware's partition table runs in emergency mode: said once, on the way Home.
  if (FlashLayoutNotice::due()) {
    goToFlashLayoutNotice();
    return;
  }
  replaceActivity(std::make_unique<HomeActivity>(renderer, mappedInput, std::move(focusBookPath), focusSelectorIndex));
}

void ActivityManager::pushActivity(std::unique_ptr<Activity>&& activity) {
  if (pendingActivity) {
    // Should never happen in practice
    LOG_ERR("ACT", "pendingActivity while pushActivity is not expected");
    pendingActivity.reset();
  }
#if DEBUG_MEMORY_CONSUMPTION
  LOG_DBG("ACT", "pushActivity requested: current=%s stackSize=%zu",
          currentActivity ? currentActivity->getName().c_str() : "<none>", stackActivities.size());
#endif
  pendingActivity = std::move(activity);
  pendingAction = PendingAction::Push;
}

int ActivityManager::releaseBuriedActivityState() {
  int released = 0;
  for (const auto& activity : stackActivities) {
    if (activity->releaseBuriedState()) {
      activity->buriedStateReleased = true;
      ++released;
    }
  }
  return released;
}

void ActivityManager::popActivity() {
  if (pendingActivity) {
    // Should never happen in practice
    LOG_ERR("ACT", "pendingActivity while popActivity is not expected");
    pendingActivity.reset();
  }
  pendingAction = PendingAction::Pop;
}

bool ActivityManager::preventAutoSleep() const { return currentActivity && currentActivity->preventAutoSleep(); }

bool ActivityManager::keepAwake() const { return currentActivity && currentActivity->keepAwake(); }

bool ActivityManager::requiresExclusiveStorageLoop() const {
  return currentActivity && currentActivity->requiresExclusiveStorageLoop();
}

bool ActivityManager::isReaderActivity() const {
  if (currentActivity && currentActivity->isReaderActivity()) return true;
  return std::any_of(stackActivities.begin(), stackActivities.end(),
                     [](const auto& activity) { return activity->isReaderActivity(); });
}

bool ActivityManager::currentIsReaderActivity() const {
  return currentActivity && currentActivity->takesReaderControls();
}

bool ActivityManager::currentMirrorsLeftRight() const { return currentActivity && currentActivity->mirrorsLeftRight(); }

#if CP_TOUCH_UI
bool ActivityManager::currentKeepsTouchContacts() const {
  return currentActivity && currentActivity->keepsTouchContacts();
}

LongPressSpot ActivityManager::currentLongPressSpotAt(const int x, const int y) const {
  return currentActivity ? currentActivity->longPressSpotAt(x, y) : LongPressSpot::Zone;
}
#endif

bool ActivityManager::skipLoopDelay() const { return currentActivity && currentActivity->skipLoopDelay(); }

void ActivityManager::describeState(std::string& out) const {
  out += "activity=";
  out += currentActivityName();
  std::string stack;
  for (size_t i = 0; i < stackActivities.size(); ++i) {
    if (i > 0) stack += ',';
    stack += stackActivities[i]->getName();
  }
  SerialCommandGrammar::appendField(out, "stack", stack);
  if (currentActivity) currentActivity->appendDebugState(out);
}

const char* ActivityManager::currentActivityName() const {
  return currentActivity ? currentActivity->getName().c_str() : "none";
}

#if SERIAL_TEST_API
const char* ActivityManager::sendPageOnScreen() {
  return currentActivity ? currentActivity->sendPageOnScreen() : "not in the reader";
}
#endif

const char* ActivityManager::busyReason(const bool includeBackground) {
  if (pendingAction != PendingAction::None) return "transition";
  // A press the loop has not taken in yet, or one the classifier is still deciding about. Not
  // isGestureInFlight(): its emitted-but-unconsumed events can stay queued for a screen's life.
  if (mappedInput.hasPendingInput() || buttonEvents.isMidGesture()) return "input";
  // A frame is queued (requestedUpdate, or a notification the render task has not taken), is
  // being drawn (renderPassActive covers the stretch where render() lets go of the mutex), has a
  // task waiting on it, or is still going onto the panel. The waiter is read under the mux its
  // writers hold: on the dual-core S3 the render task can clear it while this runs.
  taskENTER_CRITICAL(&activityStateMux);
  const bool renderAwaited = waitingTaskHandle != nullptr;
  taskEXIT_CRITICAL(&activityStateMux);
  if (isUpdateSuperseded() || renderPassActive.load(std::memory_order_acquire) || renderAwaited || RenderLock::peek() ||
      renderer.isRefreshPending()) {
    return "render";
  }
  // Between taking its notification and taking the mutex the render task shows none of the above
  // for an instant; CMD:IDLE's quiet window (IdleGate) is long enough to see the pass that follows.
#if CP_SCREEN_WORK_QUERY
  if (currentActivity && currentActivity->hasPendingScreenWork()) return "render";
#endif
#if SERIAL_TEST_API
  if (includeBackground && currentActivity && currentActivity->hasPendingBackgroundWork()) return "background";
#else
  (void)includeBackground;
#endif
  return nullptr;
}

bool ActivityManager::currentKeepsConfirmGestures() const {
  return currentActivity && currentActivity->keepsConfirmGestures();
}

bool ActivityManager::currentTakesButtonAction(const CrossPointSettings::BUTTON_ACTION action,
                                               const MappedInputManager::Button button) const {
  if (currentIsReaderActivity()) return true;
  return currentActivity && currentActivity->takesButtonAction(action, button);
}

void ActivityManager::dispatchButtonAction(const CrossPointSettings::BUTTON_ACTION action,
                                           const uint8_t pagesTurnedAhead) {
  // A screen other than the reader opts in per button, which this call does not know, so it is
  // let through here and vetted by the callers: main.cpp hands a reader-scoped button action to
  // such a screen only once currentTakesButtonAction() agreed, and the gesture path offers it none
  // outside the reader. Every other screen keeps the no-op onButtonAction().
  if (currentActivity) {
    currentActivity->onButtonAction(action, pagesTurnedAhead);
  }
}

#if CP_TOUCH_UI
void ActivityManager::dispatchButtonActionAt(const CrossPointSettings::BUTTON_ACTION action, const int x, const int y) {
  if (currentActivity) {
    currentActivity->onButtonActionAt(action, x, y);
  }
}
#endif

bool ActivityManager::handleForcedRefresh(const HalDisplay::RefreshMode mode) {
  return currentActivity && currentActivity->handleForcedRefresh(mode);
}

void ActivityManager::requestUpdate(bool immediate) {
  if (immediate) {
    if (renderTaskHandle) {
      xTaskNotify(renderTaskHandle, 1, eIncrement);
    }
  } else {
    // Deferring the update until current loop is finished
    // This is to avoid multiple updates being requested in the same loop
    taskENTER_CRITICAL(&activityStateMux);
    requestedUpdate = true;
    taskEXIT_CRITICAL(&activityStateMux);
  }
}
void ActivityManager::requestUpdateAndWait() {
  if (!renderTaskHandle) {
    return;
  }

  // Atomic section to perform checks
  taskENTER_CRITICAL(&activityStateMux);
  auto currTaskHandler = xTaskGetCurrentTaskHandle();
  auto mutexHolder = xSemaphoreGetMutexHolder(renderingMutex);
  bool isRenderTask = (currTaskHandler == renderTaskHandle);
  bool alreadyWaiting = (waitingTaskHandle != nullptr);
  bool holdingRenderLock = (mutexHolder == currTaskHandler);
  if (!alreadyWaiting && !isRenderTask && !holdingRenderLock) {
    waitingTaskHandle = currTaskHandler;
  }
  taskEXIT_CRITICAL(&activityStateMux);

  // Render task cannot call requestUpdateAndWait() or it will cause a deadlock
  assert(!isRenderTask && "Render task cannot call requestUpdateAndWait()");

  // There should never be the case where 2 tasks are waiting for a render at the same time
  assert(!alreadyWaiting && "Already waiting for a render to complete");

  // Cannot call while holding RenderLock or it will cause a deadlock
  assert(!holdingRenderLock && "Cannot call requestUpdateAndWait() while holding RenderLock");

  xTaskNotify(renderTaskHandle, 1, eIncrement);
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}

bool ActivityManager::isUpdateSuperseded() const {
  // Requested on the loop task but not yet converted into a task notification (that happens
  // at the end of ActivityManager::loop()).
  if (requestedUpdate) {
    return true;
  }
  if (!renderTaskHandle) {
    return false;
  }
  // renderTaskLoop() takes its wake-up with ulTaskNotifyTake(pdTRUE, ...), which zeroes the
  // notification value before render() is entered. Anything counted here was therefore posted
  // by a requestUpdate() that landed *during* the current render. Clearing no bits (mask 0)
  // makes this a pure read.
  return ulTaskNotifyValueClear(renderTaskHandle, 0) > 0;
}

// RenderLock

RenderLock::RenderLock(const Mode mode) {
  // A zero timeout makes the take a pure attempt. portMAX_DELAY blocks until it succeeds (the
  // kernel is built with INCLUDE_vTaskSuspend), so Blocking always ends up locked.
  isLocked = xSemaphoreTake(activityManager.renderingMutex, mode == Mode::Try ? 0 : portMAX_DELAY) == pdTRUE;
}

RenderLock::RenderLock([[maybe_unused]] Activity&) {
  xSemaphoreTake(activityManager.renderingMutex, portMAX_DELAY);
  isLocked = true;
}

RenderLock::RenderLock(ExclusiveActivityAccess) {
  // This waits for the render task to leave render(). Called FROM the render task it would wait
  // on itself forever, so state the invariant rather than leaving a future misuse to present as
  // an unexplained freeze — which is the exact class of bug this constructor exists to remove.
  assert(xTaskGetCurrentTaskHandle() != activityManager.renderTaskHandle &&
         "RenderLock(ExclusiveActivityAccess) must not be taken on the render task");

  // See the header for why the mutex alone is not enough. Take it, and only keep it if no
  // render pass is in flight; otherwise hand it straight back so the render task can finish.
  constexpr TickType_t RETRY_DELAY_TICKS = 1;
  constexpr unsigned long SLOW_WAIT_WARN_MS = 5000;
  const unsigned long start = millis();
  bool warned = false;
  bool waited = false;
  while (true) {
    xSemaphoreTake(activityManager.renderingMutex, portMAX_DELAY);
    if (!activityManager.renderPassActive.load(std::memory_order_acquire)) {
      isLocked = true;
      // Only ever logged when we actually had to wait, so it is silent on the common path and
      // one line per genuinely-overlapping transition otherwise. That line IS the evidence this
      // guard exists for: it marks a transition that arrived while the render task was inside
      // render() — the interleaving that used to run the activity's destructor (or race
      // endBackgroundBorrow()) out from under a pass still using the object. Compiled out at
      // LOG_LEVEL=0, so it costs nothing in a release build.
      if (waited) {
        LOG_DBG("ACT", "Transition waited %lums for an in-flight render pass (activity teardown deferred)",
                millis() - start);
      }
      return;
    }
    waited = true;
    // The render task is in its mid-pass unlocked window and wants the mutex back. Give it up
    // and yield: a plain retry at equal priority could re-win the mutex before the render task
    // is scheduled, so the vTaskDelay is load-bearing, not a politeness.
    xSemaphoreGive(activityManager.renderingMutex);
    vTaskDelay(RETRY_DELAY_TICKS);
    // A pass that never ends means a wedged panel or a stuck build slice, not lock contention.
    // Say so once rather than looking like an unexplained freeze — this wait blocks activity
    // transitions, so it is the first thing a "device hung on Back" report would land on.
    if (!warned && millis() - start > SLOW_WAIT_WARN_MS) {
      warned = true;
      LOG_ERR("ACT", "Activity transition waiting >%lums for the in-flight render pass to finish", SLOW_WAIT_WARN_MS);
    }
  }
}

namespace {
void (*renderLockReleaseHook)() = nullptr;
}  // namespace

void RenderLock::setReleaseHook(void (*hook)()) { renderLockReleaseHook = hook; }

RenderLock::~RenderLock() { unlock(); }

void RenderLock::unlock() {
  if (isLocked) {
    if (renderLockReleaseHook) renderLockReleaseHook();  // still under the mutex
    xSemaphoreGive(activityManager.renderingMutex);
    isLocked = false;
  }
}

/**
 *
 * Checks if renderingMutex is busy.
 *
 * @return true if renderingMutex is busy, otherwise false.
 *
 * Asks the mutex for its holder rather than peeking it as a queue. xQueuePeek() is not defined
 * for mutex-type queues: it reinterprets the holder/recursion union as queue pointers, and on a
 * free mutex it also pops a task off xTasksWaitingToReceive — waking a waiter that then finds
 * the mutex still unavailable. It happened to be harmless for a plain (non-recursive) mutex,
 * but it is unsupported API use in the reader's hottest polling path, and the holder query
 * answers exactly the same question legally.
 */
bool RenderLock::peek() { return xSemaphoreGetMutexHolder(activityManager.renderingMutex) != nullptr; };

bool RenderLock::heldByCurrentTask() {
  return xSemaphoreGetMutexHolder(activityManager.renderingMutex) == xTaskGetCurrentTaskHandle();
}
