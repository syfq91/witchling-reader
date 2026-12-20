#include <Arduino.h>
#include <BoardConfig.h>
#include <CooperativeAbort.h>
#include <Epub.h>
#include <Epub/BookFonts.h>
#include <Epub/BookMetadataCache.h>
#include <Epub/CjkLineBreak.h>
#include <Epub/Section.h>
#include <Epub/WordShapeCache.h>
#include <FlashArea.h>
#include <FontCacheManager.h>
#include <FontDecompressor.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalCapabilities.h>
#include <HalDisplay.h>
#include <HalGPIO.h>
#include <HalI2cBus.h>
#include <HalPowerManager.h>
#include <HalSpiBus.h>
#include <HalStorage.h>
#include <HalSystem.h>
#include <HalTiltSensor.h>
#include <I18n.h>
#include <JsonFile.h>
#include <Logging.h>
#include <PowerWatch.h>
#include <SPI.h>
#include <WiFi.h>
#include <builtinFonts/all.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_private/esp_clk.h>
#include <esp_wifi.h>
#include <soc/rtc.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "BleRadio.h"
#include "BootDiagnostics.h"
#include "ButtonActionCaps.h"
#include "ButtonEventManager.h"
#include "CjkUiFonts.h"
#include "CjkUiPack.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "DarkMode.h"
#include "DarkModeNow.h"
#include "GlobalBookmarkIndex.h"
#include "HyphenationPacks.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "RecentBooksStore.h"
#include "SdCardFontSystem.h"
#include "SerialBuffers.h"
#include "SerialTestApi.h"
#include "SilentRestart.h"
#include "UiFontScale.h"
#include "activities/Activity.h"
#include "activities/ActivityManager.h"
#include "activities/settings/SdFirmwareUpdateActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/OtaBootSwitch.h"
#include "network/WifiJoinTally.h"
#include "network/WifiJoinWatch.h"
#include "network/WifiSessionEnd.h"
#include "util/ButtonNavigator.h"
#include "util/WakeTrace.h"

#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
#include <BootHeapProbe.h>
// Static-init heap probes bracketing this TU's globals (slots 4/5); see BootHeapProbe.h.
static BootHeapProbe s_probeMainFirst(4);
#endif
GfxRenderer renderer(display);
MappedInputManager mappedInputManager(gpio, renderer);
ButtonEventManager buttonEventManager(mappedInputManager);

// Lets lib-layer long tasks (image decoders) bail out mid-work so a queued button
// press is serviced on the next main-loop pass. Installed once in setup().
static bool hasPendingButtonInput() { return mappedInputManager.hasPendingInput(); }
ButtonEventManager& globalButtonEvents() { return buttonEventManager; }
ActivityManager activityManager(renderer, mappedInputManager);
FontDecompressor fontDecompressor;
SdCardFontSystem sdFontSystem;
FontCacheManager fontCacheManager(renderer.getFontMap(), renderer.getSdCardFonts(), renderer.getSdCardFontAliases());

// Fonts
EpdFont serif14RegularFont(&serif_14_regular);
EpdFont serif14BoldFont(&serif_14_bold);
EpdFont serif14ItalicFont(&serif_14_italic);
EpdFont serif14BoldItalicFont(&serif_14_bolditalic);
EpdFontFamily serif14FontFamily(&serif14RegularFont, &serif14BoldFont, &serif14ItalicFont, &serif14BoldItalicFont);
EpdFont serif10RegularFont(&serif_10_regular);
EpdFont serif10BoldFont(&serif_10_bold);
EpdFont serif10ItalicFont(&serif_10_italic);
EpdFont serif10BoldItalicFont(&serif_10_bolditalic);
EpdFontFamily serif10FontFamily(&serif10RegularFont, &serif10BoldFont, &serif10ItalicFont, &serif10BoldItalicFont);
EpdFont serif12RegularFont(&serif_12_regular);
EpdFont serif12BoldFont(&serif_12_bold);
EpdFont serif12ItalicFont(&serif_12_italic);
EpdFont serif12BoldItalicFont(&serif_12_bolditalic);
EpdFontFamily serif12FontFamily(&serif12RegularFont, &serif12BoldFont, &serif12ItalicFont, &serif12BoldItalicFont);
EpdFont serif16RegularFont(&serif_16_regular);
EpdFont serif16BoldFont(&serif_16_bold);
EpdFont serif16ItalicFont(&serif_16_italic);
EpdFont serif16BoldItalicFont(&serif_16_bolditalic);
EpdFontFamily serif16FontFamily(&serif16RegularFont, &serif16BoldFont, &serif16ItalicFont, &serif16BoldItalicFont);
EpdFont serif18RegularFont(&serif_18_regular);
EpdFont serif18BoldFont(&serif_18_bold);
EpdFont serif18ItalicFont(&serif_18_italic);
EpdFont serif18BoldItalicFont(&serif_18_bolditalic);
EpdFontFamily serif18FontFamily(&serif18RegularFont, &serif18BoldFont, &serif18ItalicFont, &serif18BoldItalicFont);

EpdFont notosans10RegularFont(&notosans_10_regular);
EpdFont notosans10BoldFont(&notosans_10_bold);
EpdFont notosans10ItalicFont(&notosans_10_italic);
EpdFont notosans10BoldItalicFont(&notosans_10_bolditalic);
EpdFontFamily notosans10FontFamily(&notosans10RegularFont, &notosans10BoldFont, &notosans10ItalicFont,
                                   &notosans10BoldItalicFont);
EpdFont notosans12RegularFont(&notosans_12_regular);
EpdFont notosans12BoldFont(&notosans_12_bold);
EpdFont notosans12ItalicFont(&notosans_12_italic);
EpdFont notosans12BoldItalicFont(&notosans_12_bolditalic);
EpdFontFamily notosans12FontFamily(&notosans12RegularFont, &notosans12BoldFont, &notosans12ItalicFont,
                                   &notosans12BoldItalicFont);
EpdFont notosans14RegularFont(&notosans_14_regular);
EpdFont notosans14BoldFont(&notosans_14_bold);
EpdFont notosans14ItalicFont(&notosans_14_italic);
EpdFont notosans14BoldItalicFont(&notosans_14_bolditalic);
EpdFontFamily notosans14FontFamily(&notosans14RegularFont, &notosans14BoldFont, &notosans14ItalicFont,
                                   &notosans14BoldItalicFont);
EpdFont notosans16RegularFont(&notosans_16_regular);
EpdFont notosans16BoldFont(&notosans_16_bold);
EpdFont notosans16ItalicFont(&notosans_16_italic);
EpdFont notosans16BoldItalicFont(&notosans_16_bolditalic);
EpdFontFamily notosans16FontFamily(&notosans16RegularFont, &notosans16BoldFont, &notosans16ItalicFont,
                                   &notosans16BoldItalicFont);
EpdFont notosans18RegularFont(&notosans_18_regular);
EpdFont notosans18BoldFont(&notosans_18_bold);
EpdFont notosans18ItalicFont(&notosans_18_italic);
EpdFont notosans18BoldItalicFont(&notosans_18_bolditalic);
EpdFontFamily notosans18FontFamily(&notosans18RegularFont, &notosans18BoldFont, &notosans18ItalicFont,
                                   &notosans18BoldItalicFont);

EpdFont smallFont(&notosans_8_regular);
EpdFontFamily smallFontFamily(&smallFont);

#if FREEINK_DEVICE_MURPHY
EpdFont murphySmall6Font(&notosans_6_regular);
EpdFontFamily murphySmall6FontFamily(&murphySmall6Font);

EpdFont ui8RegularFont(&inter_ui_8_regular);
EpdFont ui8BoldFont(&inter_ui_8_bold);
EpdFontFamily ui8FontFamily(&ui8RegularFont, &ui8BoldFont);
#endif

EpdFont ui10RegularFont(&inter_ui_10_regular);
EpdFont ui10BoldFont(&inter_ui_10_bold);
EpdFontFamily ui10FontFamily(&ui10RegularFont, &ui10BoldFont);

EpdFont ui12RegularFont(&inter_ui_12_regular);
EpdFont ui12BoldFont(&inter_ui_12_bold);
EpdFontFamily ui12FontFamily(&ui12RegularFont, &ui12BoldFont);

// SilentRestart.h definitions. RTC_NOINIT survives ESP.restart() but not power loss.
RTC_NOINIT_ATTR uint32_t silentRebootMagic;
RTC_NOINIT_ATTR uint32_t silentRebootTarget;
// Whether the light was actually lit when a silent reboot was armed.
//
// A silent reboot is the firmware's own decision, so the device must come back looking
// exactly as it left -- and "was the light on" is a question only the hardware can answer.
// SETTINGS.frontlightOn cannot: JsonSettingsIO saves it as a stored PREFERENCE that
// deliberately survives a trip to a board with no light, so after a wake that left the light
// off (Restore Light on Wake disabled) it still reads 1 while the panel is dark. Reading it
// on the silent path turned the light on unasked at the next maintenance reboot.
RTC_NOINIT_ATTR uint32_t silentRebootLightOn;
RTC_NOINIT_ATTR uint32_t heapRecoveryRestartLatch;
// Single-shot latch for the boot-time heap integrity recovery restart.
// Prevents an infinite reset loop if the heap is still corrupt after one clean restart.
RTC_NOINIT_ATTR uint32_t heapCorruptionBootLatch;
constexpr uint32_t SILENT_REBOOT_MAGIC = 0xC1EAB007;
constexpr uint32_t SILENT_REBOOT_TARGET_HOME = 0;
constexpr uint32_t SILENT_REBOOT_TARGET_READER = 1;
// Sleep was requested while the display framebuffers were released (web server
// session frees both for WiFi heap). SleepActivity cannot render without a
// framebuffer, so reboot to reestablish it and finish the sleep transition right
// after setup(). Two targets so fromTimeout survives the reboot.
constexpr uint32_t SILENT_REBOOT_TARGET_SLEEP = 4;
constexpr uint32_t SILENT_REBOOT_TARGET_SLEEP_TIMEOUT = 5;
// Boot into Settings after a settings action left the radio up on its way out
// (the WiFi Networks picker, Weather's city search), so the user lands back where
// they started instead of on Home.
constexpr uint32_t SILENT_REBOOT_TARGET_SETTINGS = 7;
// Upper bound for the cold-boot sanity check on silentRebootTarget (RTC_NOINIT is
// uninitialized on power-up). Must equal the highest target above — keep it in
// sync when adding one, or the new target silently reads as HOME.
constexpr uint32_t SILENT_REBOOT_TARGET_MAX = SILENT_REBOOT_TARGET_SETTINGS;
constexpr uint32_t HEAP_RECOVERY_RESTART_LATCH_MAGIC = 0x48EA9C01;

// How the device is coming back to life, resolved once at boot. Both resume
// flows suppress the splash and leave the panel holding its pre-boot frame; a
// plain boot shows the splash. See setup() for the resolution.
enum class BootResume : uint8_t {
  Splash,        // cold boot, flash, panic, or plain reboot
  Silent,        // heap-defrag ESP.restart() (RTC flag; lost on power loss)
  ReaderResume,  // wake from deep sleep heading straight back into the reader
};

// Latched true once enterDeepSleep() commits to sleeping, before it tears down
// the current activity. WiFi activities call silentRestart() in onExit() to
// clear heap fragmentation on the way out, but deep sleep is a full chip reset
// on wake and already clears the heap, so rebooting here would just power the
// device back up against the user's sleep gesture. Never cleared:
// startDeepSleep() does not return, so a set latch only ends at the wakeup reset.
static bool deepSleepInProgress = false;

bool deepSleepSupersedesRestart() { return deepSleepInProgress; }

// Arms the RTC flags setup() reads back after a silent reboot. Single entry point so a new
// restart target cannot forget to capture the live light state along with the destination.
static void armSilentReboot(const uint32_t target) {
  silentRebootTarget = target;
  silentRebootLightOn = 0;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
}

// The last step before every planned ESP.restart() whose card is still ours: a flash area held in PSRAM (a board
// without a usable `spiffs` partition) writes what changed to its card file, as before deep sleep, so the language
// slot, the font cache and the glyphs rendered so far outlive the restart. Nothing is written when nothing changed;
// on the partition this does nothing.
void restartKeepingFlashArea() {
  FlashArea::sync();
  delay(50);
  ESP.restart();
}

void silentRestart() {
  if (deepSleepInProgress) return;  // sleeping supersedes the heap-defrag reboot
  armSilentReboot(SILENT_REBOOT_TARGET_HOME);
  LOG_DBG("MAIN", "Silent restart (target=home)");
  restartKeepingFlashArea();
}

void silentRestartToReader() {
  if (deepSleepInProgress) return;  // sleeping supersedes the heap-defrag reboot
  armSilentReboot(SILENT_REBOOT_TARGET_READER);
  LOG_DBG("MAIN", "Silent restart (target=reader)");
  restartKeepingFlashArea();
}

void silentRestartToSettings() {
  if (deepSleepInProgress) return;
  armSilentReboot(SILENT_REBOOT_TARGET_SETTINGS);
  LOG_DBG("MAIN", "Silent restart (target=settings)");
  restartKeepingFlashArea();
}

bool heapRecoveryRestartAvailable() {
  if (deepSleepInProgress) return false;  // sleeping supersedes the heap-defrag reboot
  if (heapRecoveryRestartLatch == HEAP_RECOVERY_RESTART_LATCH_MAGIC) {
    LOG_ERR("MAIN", "Heap-recovery restart suppressed by safety latch");
    return false;
  }
  return true;
}

bool trySilentRestartToReaderForHeapRecovery() {
  if (!heapRecoveryRestartAvailable()) return false;
  heapRecoveryRestartLatch = HEAP_RECOVERY_RESTART_LATCH_MAGIC;
  armSilentReboot(SILENT_REBOOT_TARGET_READER);
  LOG_ERR("MAIN", "Silent restart (target=reader, heap recovery)");
  restartKeepingFlashArea();
  return true;
}

// Restart as part of an in-progress sleep transition: setup() reestablishes the
// framebuffers, then routes straight back into enterDeepSleep(). No
// deepSleepInProgress guard — this restart IS the sleep path, not a competing
// heap-defrag reboot.
static void silentRestartToSleep(bool fromTimeout) {
  armSilentReboot(fromTimeout ? SILENT_REBOOT_TARGET_SLEEP_TIMEOUT : SILENT_REBOOT_TARGET_SLEEP);
  LOG_INF("MAIN", "Silent restart (target=sleep, framebuffers released, fromTimeout=%d)", fromTimeout ? 1 : 0);
  restartKeepingFlashArea();
}

// Earliest millis() value at which a held-power-button press is allowed to trigger sleep.
// Set near the end of setup() so a wake-press held a bit too long does not bounce straight
// back into deep sleep before the user sees the page.
static unsigned long allowSleepAt = 0;

// ---- Leftover wake-press guard ---------------------------------------------------------
// The wake press is usually STILL HELD when setup() finishes. Nothing on screen confirms
// that the gesture was accepted (a reader resume deliberately paints nothing until the page
// lands — see BootResume::ReaderResume), so the user keeps holding "to be sure".
//
// setup() used to answer that by blocking on gpio.waitForStablePowerRelease(). That charged
// the user's finger straight to the boot: measured on X4, the `rel` phase cost 1290 ms and
// 3050 ms on two long-hold wakes, against 200 ms — the stability tail alone — on a wake the
// user had already released. Same firmware, same book: 6.8 s to the page versus 3.9 s. The
// hold was not slow to *register*, it was slow because holding is what stalled the boot.
//
// So boot no longer waits. This latch swallows the leftover press from the main loop
// instead, which preserves the one thing the wait was for: the release bounce (10-50 ms on
// these switches, well past InputManager's 5 ms debounce) must not reach the press-type FSM
// as a second click, which on a device with double-click-to-sleep configured would put it
// straight back to sleep.
//
// Serviced by serviceBootPowerRelease(), defined below BootDiag::markPhase().
static bool bootPowerReleasePending = false;
static unsigned long bootPowerReleasedSince = 0;

static void logStartupMemory(const char* stage) {
  const uint32_t freeHeap = esp_get_free_heap_size();
  const uint32_t minFree = esp_get_minimum_free_heap_size();
  const uint32_t free8bit = heap_caps_get_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
  const uint32_t largest8bit = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
  const uint32_t freeInternal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  const uint32_t largestInternal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);

  LOG_INF("MEM", "Startup[%s] free=%lu min=%lu 8bit=%lu largest8=%lu internal=%lu largestInternal=%lu", stage,
          static_cast<unsigned long>(freeHeap), static_cast<unsigned long>(minFree),
          static_cast<unsigned long>(free8bit), static_cast<unsigned long>(largest8bit),
          static_cast<unsigned long>(freeInternal), static_cast<unsigned long>(largestInternal));
}

// The boot phase trace, the wake-gate verdict and the sleep breadcrumb all live in
// BootDiagnostics now, so BootDiagnosticsActivity can render them on device — a reporter
// without a serial monitor could not read any of it before, and a battery-powered device
// never even opens the log wire. Only the BootPhase name is pulled in unqualified: it
// appears at fourteen call sites through setup() and reads better unqualified there.
using BootDiag::BootPhase;

// Poll the raw power pin and keep the boot press away from the event system until it has
// been released for RELEASE_STABLE_MS. See the latch's declaration for why boot no longer
// blocks on this. Call once per loop tick, after ButtonEventManager has drained the sampler
// queue and before any power handling.
static void serviceBootPowerRelease() {
  if (!bootPowerReleasePending) return;
  // Same window waitForStablePowerRelease() used; the raw pin is read directly for the same
  // reason it did — the 5 ms debounce is too short for mechanical release bounce.
  constexpr unsigned long RELEASE_STABLE_MS = 200;
  const unsigned long now = millis();
  if (!HalGPIO::powerPinPressed()) {
    if (bootPowerReleasedSince == 0) bootPowerReleasedSince = now;
  } else {
    bootPowerReleasedSince = 0;
  }
  // Unconditional, including on the tick that clears the latch: drain() resets every FSM and
  // flushes the sampler's edge queue plus the pending press/release bits, so neither the boot
  // press, its release, nor the bounce that follows can be seen by loop() or by an activity.
  // It also keeps gpio.wasPressed(BTN_POWER) false, which is what stops the hold-to-sleep
  // timer in loop() from ever starting on the wake press.
  buttonEventManager.drain();
  if (bootPowerReleasedSince != 0 && now - bootPowerReleasedSince >= RELEASE_STABLE_MS) {
    bootPowerReleasePending = false;
    // Stamped here rather than in setup(), so `rel` in the boot trace still reports how long
    // the user kept holding past the point the device was ready — it just no longer costs
    // that time. Read it back with CMD:BOOTLOG, which now prints it after the fact.
    BootDiag::markPhase(BootPhase::PowerRelease);
    LOG_DBG("MAIN", "Wake press released at %lu ms (boot was not blocked on it)", now);
  }
}

// Translate HalPowerManager's report of its own last steps into breadcrumb stages. The
// HAL cannot call BootDiag directly (it must not depend on app code), and startDeepSleep()
// does not return, so this is the only point at which "we got as far as arming the wake
// source" can be recorded at all.
static void onSleepStep(HalPowerManager::SleepStep step, unsigned long waitedMs, bool timedOut, bool storageLive) {
  using Step = HalPowerManager::SleepStep;
  switch (step) {
    case Step::RailsConfigured:
      BootDiag::markSleepStage(BootDiag::SleepStage::RailsConfigured);
      break;
    case Step::AwaitingRelease:
      BootDiag::markSleepStage(BootDiag::SleepStage::AwaitingRelease);
      break;
    case Step::ReleaseDone:
      BootDiag::noteReleaseWait(waitedMs, timedOut);
      // Persist ONLY on a timeout. The breadcrumb cannot carry this: on an X4 sleeping
      // with the latch cut the rail is gone before the next boot, and the C3 cannot tell a
      // reset press from a power-on, so without this the pathological case leaves no trace
      // at all. A timeout is also the one safe moment to write — the device is provably
      // still executing, whereas a clean release drops the rail immediately and a write
      // into a collapsing rail is how SD cards lose their FAT.
      if (timedOut) {
        BootDiag::persistReleaseTimeout(storageLive);
      }
      break;
    case Step::WakeArmed:
      BootDiag::markSleepStage(BootDiag::SleepStage::WakeArmed);
      break;
  }
}

// Stores loaded after the first boot paint so wake paints sooner.
static void loadDeferredStores() { OPDS_STORE.loadFromFile(); }

// Enter deep sleep mode. fromTimeout=true marks an auto-sleep. `trigger` is diagnostics only —
// it does not change behaviour, it just records which gesture asked for the sleep, which is
// the first thing a "it did not wake up" report needs pinned down.
void enterDeepSleep(bool fromTimeout = false, BootDiag::SleepTrigger trigger = BootDiag::SleepTrigger::PowerHold) {
  LOG_DBG("MAIN", "enterDeepSleep called at millis=%lu, powerBtn isPressed=%d, rawPin=%d", millis(),
          gpio.isPressed(HalGPIO::BTN_POWER), HalGPIO::powerPinPressed());
  // The web server activity releases BOTH framebuffers for WiFi heap
  // (releaseFrameBuffers() nulls the renderer's pointer). SleepActivity would
  // render the sleep screen into nullptr and crash, so reboot instead: setup()
  // reallocates the buffers and routes straight back here to finish the sleep.
  if (renderer.getFrameBuffer() == nullptr) {
    silentRestartToSleep(fromTimeout);
    return;  // not reached — silentRestartToSleep() restarts the chip
  }
  BootDiag::beginSleep(fromTimeout ? BootDiag::SleepTrigger::Timeout : trigger, false,
                       activityManager.isReaderActivity());
  // Stop the background sampler before tearing down the display/power rails so no
  // ADC read races with that teardown. From here sleep prep reads the power pin
  // directly (HalGPIO::startDeepSleep / waitForStablePowerRelease).
  gpio.stopInputSampler();
  HalPowerManager::Lock powerLock;  // Ensure we are at normal CPU frequency for sleep preparation
  APP_STATE.lastSleepFromReader = activityManager.isReaderActivity();
  // If sleeping from a running reader the book loaded successfully, so the boot-loop
  // guard count is no longer needed. Reset here, before the state is saved below; the
  // reader's onExit() resets it again when goToSleep() replaces the activity (its
  // ActivityManager::loop() runs onExit() for the replace).
  if (APP_STATE.lastSleepFromReader) {
    APP_STATE.readerActivityLoadCount = 0;
  }

  // Sleeping from a book with a book still open means the next boot's destination is already
  // known: setup() will route straight back into the reader. Paint NOTHING before that page.
  //
  // The reason is specific to the panel, not to taste. After begin() the X3 driver arms exactly
  // one mandatory full sync (Uc8253X3Driver: _initialFullSyncsRemaining = 1) — the controller's
  // DTM1 baseline was wiped to white by the power-down, so the first refresh must drive every
  // pixel whatever mode it asks for. Measured on X3: ~2.3 s. Whichever frame paints first
  // consumes it, and everything after it is a cheap differential.
  //
  // So an intermediate frame is not "a cheap extra refresh" — it spends the single expensive
  // sync on a throwaway image and forces the page to pay a second refresh on top. Skipping straight
  // to the page lets the page itself consume the mandatory sync, removing a whole refresh from the wake.
  //
  // The trade-off, deliberately taken: for the ~700 ms the book takes to open there is no
  // on-screen acknowledgement of the wake press. The panel is not blank — it still physically
  // holds the sleep screen — so this reads as "not woken yet" rather than as a fault.
  //
  // Where the page can be saved and painted while the book opens (saveWakePage), the wake paints
  // it first instead: that frame IS the page, so the sync is spent on it, and the book opens
  // during its waveform. The reader's own refresh is then a FAST over it. X3, 2026-12-01: the
  // card read 1 MB during that waveform without slowing it.
  const bool resumeIntoReader = APP_STATE.lastSleepFromReader && !APP_STATE.openEpubPath.empty();
  APP_STATE.showBootScreen = !resumeIntoReader;

  APP_STATE.saveToFile();
  BootDiag::markSleepStage(BootDiag::SleepStage::StatePersisted);
  // Tear down WiFi so the modem power domain isn't held alive across deep sleep.
  // Wake from deep sleep is effectively a chip reset, so no state needs to survive.
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }
  // Under powerLock, at the normal clock its deinit needs. A stop the SDK cannot finish within its wait is left to the
  // deep sleep, which powers the controller down with the rest of the chip.
  deepSleepInProgress = true;
  activityManager.goToSleep(fromTimeout);

  BootDiag::markSleepStage(BootDiag::SleepStage::ScreenPainted);
  halTiltSensor.deepSleep();

  display.deepSleep();
  BootDiag::markSleepStage(BootDiag::SleepStage::PanelAsleep);
  // A flash area held in RAM (a board without the flash partition) writes what changed since its last sync, the
  // glyphs rendered while reading among it; on the partition this does nothing.
  FlashArea::sync();
  // Persist before the last two steps, which are the ones that can strand the device:
  // the release wait and the wake arming. Everything that could still touch the SD card
  // is done, so this is the last safe moment to write. The record is amended in place on
  // the next boot when the RTC breadcrumb survived — see BootDiag::persistBoot().
  BootDiag::persistSleep();
  // After the last write of the whole sleep sequence, and only there: this ends
  // the card session, so anything writing afterwards would find no card. Leaves
  // a still-powered card (the T5S3 has no SD rail to cut) idle in a state it
  // defines instead of mid-transaction with a dirty cache.
  Storage.prepareForSleep();
  LOG_DBG("MAIN", "Entering deep sleep (powerBtn isPressed=%d, rawPin=%d)", gpio.isPressed(HalGPIO::BTN_POWER),
          HalGPIO::powerPinPressed());

  powerManager.startDeepSleep(gpio, false);
}

// The UI font ladder. Murphy uses 6/8/10 pt for its Small/Normal/Large roles at Normal, then
// 8/10/12 pt at Large. Other boards keep their 8/10/12 and 10/12/14 pt steps. The ladder stays
// in 1-bit Inter/Noto faces because UI screens do not prewarm glyphs: a compressed 2-bit face
// would inflate a whole DEFLATE group per glyph on each repaint, the regression that stalled
// crosspoint-reader#3083.
//
// UiFontLadder::STEPS records the actual line heights for each device's choices; applyTo() adds
// each step's growth to the metrics that have to hold its text.
void applyUiFontScale() {
  renderer.replaceFont(SMALL_FONT_ID, smallFontFamily);
  renderer.replaceFont(UI_10_FONT_ID, ui10FontFamily);
  renderer.replaceFont(UI_12_FONT_ID, ui12FontFamily);

  // UiFontLadder::STEPS is what the themes size their rows from, so it has to describe the
  // fonts that were just bound. Regenerating a face can change its advanceY, and a skew here
  // would show up as clipped or floating menu text on every screen with no other symptom.
  const UiFontLadder::Step& step = UiFontLadder::STEPS[0];
  const int live[] = {renderer.getLineHeight(SMALL_FONT_ID), renderer.getLineHeight(UI_10_FONT_ID),
                      renderer.getLineHeight(UI_12_FONT_ID)};
  if (live[0] != step.small || live[1] != step.body || live[2] != step.title) {
    LOG_ERR("MAIN", "UI font ladder step 0 stale: table %d/%d/%d, fonts %d/%d/%d", step.small, step.body, step.title,
            live[0], live[1], live[2]);
  }
}

void applyUiLook() {
  applyUiFontScale();
  UITheme::getInstance().reload();
}

namespace {
void openUiBookFonts();  // syncUiBookFonts' opener, below
}  // namespace

void setupDisplayAndFonts(bool seamless = false, bool skipSdFontDiscovery = false) {
  display.begin(seamless);
  // Carry the panel's measured FAST cost across the reboot. Without this the first decision that
  // depends on it is made blind, and on a slow panel that means one avoidable slow repaint per
  // boot before the measurement catches up. Seed-only: a live measurement always wins.
  display.seedLastFastRefreshMs(SETTINGS.measuredFastRefreshMs);
  renderer.begin();
  activityManager.begin();
  // Dark Mode before the first paint, whichever it is: the splash, a Quick Resume page restored in the polarity it was
  // saved in, or the reader's first page.
  activityManager.applyOutputPolarity();
  LOG_DBG("MAIN", "Display initialized");

  // Initialize font decompressor for compressed reader fonts
  if (!fontDecompressor.init()) {
    LOG_ERR("MAIN", "Font decompressor init failed");
  }
  fontCacheManager.setFontDecompressor(&fontDecompressor);
  renderer.setFontCacheManager(&fontCacheManager);
  // Bound once and never rebound: applyUiFontScale() leaves these alone, because their whole
  // purpose is to be the size that does not move when the ladder does.
#if FREEINK_DEVICE_MURPHY
  renderer.insertFont(FIT_SMALL_FONT_ID, murphySmall6FontFamily);
  renderer.insertFont(FIT_BODY_FONT_ID, ui8FontFamily);
  renderer.insertFont(FIT_TITLE_FONT_ID, ui10FontFamily);
#else
  renderer.insertFont(FIT_SMALL_FONT_ID, smallFontFamily);
  renderer.insertFont(FIT_BODY_FONT_ID, ui10FontFamily);
  renderer.insertFont(FIT_TITLE_FONT_ID, ui12FontFamily);
#endif
  renderer.insertFont(SERIF_14_FONT_ID, serif14FontFamily);
  renderer.insertFont(SERIF_10_FONT_ID, serif10FontFamily);
  renderer.insertFont(SERIF_12_FONT_ID, serif12FontFamily);
  renderer.insertFont(SERIF_16_FONT_ID, serif16FontFamily);
  renderer.insertFont(SERIF_18_FONT_ID, serif18FontFamily);

  renderer.insertFont(NOTOSANS_10_FONT_ID, notosans10FontFamily);
  renderer.insertFont(NOTOSANS_12_FONT_ID, notosans12FontFamily);
  renderer.insertFont(NOTOSANS_14_FONT_ID, notosans14FontFamily);
  renderer.insertFont(NOTOSANS_16_FONT_ID, notosans16FontFamily);
  renderer.insertFont(NOTOSANS_18_FONT_ID, notosans18FontFamily);

  // 20/22/24/26 pt have no faces: they render the 18 pt master scaled, x1.11 to x1.44. Real faces
  // cost about half a megabyte per size (20 pt's eight were 505,656 B) that the app partition does
  // not have. See insertScaledFont() for why the scale belongs to the font ID rather than being
  // threaded through the reader.
  static_assert(CrossPointSettings::BUILTIN_FACE_MAX_POINTS == 18, "the masters below are the 18 pt families");
  for (const auto& rung : CrossPointSettings::FONT_SIZE_RUNGS) {
    if (rung.points <= CrossPointSettings::BUILTIN_FACE_MAX_POINTS) continue;
    const float scale = CrossPointSettings::builtinFaceScale(rung.points);
    const TextScale faceScale = TextScale::fromRaw(static_cast<uint32_t>(scale * 1048576.0F));
    renderer.insertScaledFont(CrossPointSettings::getBuiltinReaderFontId(CrossPointSettings::SERIF, rung.size),
                              serif18FontFamily, faceScale);
    renderer.insertScaledFont(CrossPointSettings::getBuiltinReaderFontId(CrossPointSettings::NOTOSANS, rung.size),
                              notosans18FontFamily, faceScale);
  }
  // CJK glyphs behind every UI face, so a Chinese, Japanese or Korean UI draws, and the language
  // picker draws those languages' names whatever the UI language is. See CjkUiFonts.h.
  CjkUiFonts::attach(smallFont, 8);
#if FREEINK_DEVICE_MURPHY
  CjkUiFonts::attach(murphySmall6Font, 6);
  CjkUiFonts::attach(ui8RegularFont, 8);
  CjkUiFonts::attach(ui8BoldFont, 8);
#endif
  CjkUiFonts::attach(ui10RegularFont, 10);
  CjkUiFonts::attach(ui10BoldFont, 10);
  CjkUiFonts::attach(ui12RegularFont, 12);
  CjkUiFonts::attach(ui12BoldFont, 12);
  CjkUiFonts::setReaderFontOpener(&openUiBookFonts);
  // The faces ship compressed; those the language pack does not hold decode through the same
  // decompressor as the reader faces, glyph by glyph.
  CjkUiFonts::setDecompressor(&fontDecompressor);
  CjkUiFonts::setLanguage(I18N.getLanguage());
  // Chinese and Japanese write no spaces: wrapped UI text breaks between their characters by the
  // reader's CJK rules, kinsoku included.
  renderer.setWordBreaker(&CjkLineBreak::breakByteOffsets);
  // The three UI slots are bound by the font ladder rather than registered here, so the first
  // bind and every later rebind run the same code path.
  applyUiFontScale();

  // Discover SD card fonts (under /.crosspoint/fonts/) and load the family
  // currently selected in settings (if any). Safe to call without an SD card.
  // Skipped on the serial-transfer boot path: that activity only uses built-in
  // UI fonts, and it reboots on exit, so Home re-discovers fonts then. Saves an
  // SD directory scan on the reboot the host is waiting through.
  if (!skipSdFontDiscovery) {
    sdFontSystem.begin(renderer);
  }

  LOG_DBG("MAIN", "Fonts setup");
}

// Defined here to satisfy SdCardFontGlobals.h's extern declaration. Keeps
// activity-side callers out of SdCardFontSystem internals.
void ensureSdFontLoaded() { sdFontSystem.ensureLoaded(renderer); }

void unloadSdFontIfLoaded() {
  sdFontSystem.unload(renderer);
  // Book close: the glyph store wrote the glyphs this book rendered into the flash area. A PSRAM image keeps them on
  // the card from here, not only from the next sleep; nothing is written when nothing changed.
  FlashArea::sync();
}

namespace {
// The Publisher Fonts the book is drawn with: its own choice, else the setting.
uint8_t publisherFontsMode(const BookReaderOverrides& book) {
  return CrossPointSettings::publisherFontsFor(book.publisherFontsOverride, SETTINGS.publisherFonts);
}

// The cache of the EPUB at `path` when Publisher Fonts apply to it, else "": they are on for the book, its own style
// is in use, and no font family has been chosen for it (a family chosen for a book still beats them).
std::string publisherFontsCache(const char* path, const BookReaderOverrides& book) {
  const bool embeddedStyle =
      book.embeddedStyleOverride >= 0 ? book.embeddedStyleOverride != 0 : SETTINGS.embeddedStyle != 0;
  if (publisherFontsMode(book) == CrossPointSettings::PUBLISHER_FONTS_OFF || !embeddedStyle ||
      book.fontFamilyOverride >= 0 || !book.sdFontFamilyOverride.empty()) {
    return {};
  }
  return Epub::cachePathFor(path, "/.crosspoint");
}

// The SD families the EPUB at `path` is drawn in, the body's first, and their size: what its open loads. `body` holds
// the body's name, which families[0] points into, or the book's own family's. False, choosing nothing, while they wait
// (`wait`): Publisher Fonts have not examined the book, or a first open does not know its language yet. `opening`: a
// book open, which also tries the accent families again that the memory ladder left out (BookFonts::accentLimit).
bool chooseEpubFonts(const char* path, const bool wait, const bool opening,
                     const char* (&families)[1 + BookFonts::kMaxAccents], std::string& body, uint8_t& size) {
  // For EPUB: honour per-book SD font and/or size overrides. The reader activity has not started yet, but the book's
  // own settings are on the card already (RecentBooksStore::readerOverrides).
  const BookReaderOverrides book = RECENT_BOOKS.readerOverrides(path);
  size = (book.fontSizeOverride >= 0) ? static_cast<uint8_t>(book.fontSizeOverride) : SETTINGS.fontPointSize;

  // Publisher Fonts: not examined yet, what is loaded stays, until the reader has examined the book and asks again.
  const std::string cachePath = publisherFontsCache(path, book);
  if (wait && !cachePath.empty() && BookFonts::read(cachePath) == BookFonts::State::Pending) return false;
  // They do not apply to the book now (off, the book's own style off, a font chosen for it): the accent families the
  // memory ladder left out of it are tried again once they do (BookFonts::accentLimit).
  if (opening && cachePath.empty()) {
    BookFonts::setAccentLimit(Epub::cachePathFor(path, "/.crosspoint"), 0, BookFonts::kMaxAccents);
  }

  // The book's language picks the font below (SdCardFontSystem): a first open waits for it.
  if (wait && sdFontSystem.waitsForReaderLanguage()) return false;
  // No family override: the global SD font (if any), at the effective size.
  const char* family = SETTINGS.sdFontFamilyName;
  const bool ownFont = !book.sdFontFamilyOverride.empty() || book.fontFamilyOverride >= 0;
  if (!book.sdFontFamilyOverride.empty()) {
    family = book.sdFontFamilyOverride.c_str();  // per-book SD font override
  } else if (book.fontFamilyOverride >= 0) {
    family = "";  // per-book built-in font override: no SD font needed; unload if one was active
  }
  // A CJK or Indic book whose font has none of its script takes a Noto family of its region or script; a Noto CJK
  // family loads as its sibling for a CJK book's language. Both are the face the reader's resolvers hand out for it.
  sdFontSystem.selectLanguageFamily(ownFont ? nullptr : family);
  if (sdFontSystem.languageFamily()[0] != '\0') family = sdFontSystem.languageFamily();
  body = sdFontSystem.effectiveReaderFamily(family);
  // The families BookFonts copied out of the book: its body family in place of the reader's font, and its accent
  // families beside whichever draws the body. They load together, the body's first and the most used accent next.
  sdFontSystem.selectBookFamilies(cachePath, publisherFontsMode(book), body.c_str());
  families[0] = sdFontSystem.bookFamilyName()[0] != '\0' ? sdFontSystem.bookFamilyName() : body.c_str();
  for (uint8_t n = 0; n < BookFonts::kMaxAccents; ++n) families[1 + n] = sdFontSystem.accentFamilyName(n);
  return true;
}
}  // namespace

bool bookFontsPendingForPath(const char* path) {
  // No shortcut on the setting being Off: a book can have them on of its own
  // (BookReaderOverrides::publisherFontsOverride).
  if (!path || !FsHelpers::hasEpubExtension(std::string_view(path))) return false;
  const std::string cachePath = publisherFontsCache(path, RECENT_BOOKS.readerOverrides(path));
  return !cachePath.empty() && BookFonts::read(cachePath) == BookFonts::State::Pending;
}

void ensureSdFontLoadedForPath(const char* path, const bool waitForBookFonts) {
  if (!path) {
    sdFontSystem.selectBookFamilies({});
    ensureSdFontLoaded();
    return;
  }
  // Writing a not-yet-cached SD font into the flash partition stalls the open for a
  // moment; advertise it. Callers (ReaderActivity::onEnter and the reader) already hold a
  // RenderLock, so the lambda must not take one. Fires only on a genuine first load.
  const auto onColdFontLoad = [] { GUI.drawPopup(renderer, tr(STR_LOADING_FONT)); };

  const char* families[1 + BookFonts::kMaxAccents] = {};
  std::string readerFamily;
  uint8_t size = 0;
  if (!chooseEpubFonts(path, waitForBookFonts, /*opening=*/true, families, readerFamily, size)) return;
  sdFontSystem.ensureLoaded(renderer, families, 1 + BookFonts::kMaxAccents, size, onColdFontLoad);
}

namespace {
// The UI's book-text fonts outside the reader (syncUiBookFonts): wanted while a screen that draws book text is current,
// opened by the first string that needs a glyph from them (openUiBookFonts), at most once per screen, and closed by
// whatever opened them only.
bool uiBookFontsWanted = false;
bool uiBookFontsTried = false;
bool uiBookFontsOpen = false;

// The last book's fonts as its open chose them, in the language it was read in, read-only: when the glyph store holds
// them. Asked only by a string with a character the UI faces lack; one the book's font lacks too falls through to the
// UI faces (FallbackFaceProvider). Inside a render pass, under the RenderLock
// (CjkUiFonts::readerFaceAt): a screen's cover work, done before it draws (BookInfoActivity::onEnter) or while it does
// not, never has them on the heap.
void openUiBookFonts() {
  if (!uiBookFontsWanted || uiBookFontsTried || uiBookFontsOpen || !sdFontSystem.loadedFamily().empty()) return;
  uiBookFontsTried = true;
  if (!FsHelpers::hasEpubExtension(APP_STATE.openEpubPath)) return;
  const char* path = APP_STATE.openEpubPath.c_str();
  std::string language;
  if (BookMetadataCache::readLanguage(Epub::cachePathFor(path, "/.crosspoint"), language)) {
    sdFontSystem.setReaderLanguage(language);
  }
  const char* families[1 + BookFonts::kMaxAccents] = {};
  std::string body;
  uint8_t size = 0;
  if (!chooseEpubFonts(path, /*wait=*/false, /*opening=*/false, families, body, size)) return;
  uiBookFontsOpen = sdFontSystem.openReadOnly(renderer, families, 1 + BookFonts::kMaxAccents, size);
  LOG_INF("MAIN", "Book text fonts for the UI: %s %s (free=%lu)", families[0],
          uiBookFontsOpen ? "open" : "not in the store", static_cast<unsigned long>(esp_get_free_heap_size()));
}
}  // namespace

void syncUiBookFonts(const bool bookText, const bool reader) {
  std::optional<RenderLock> lock;  // an unload: the TTF engine works under the RenderLock (spec 3.4)
  if (!RenderLock::heldByCurrentTask()) lock.emplace();
  // Kept from one book-text screen to the next: opening it again costs 35-100 ms a visit (X3, more as the glyph store
  // fills), which the user weighs above the ~4 KB it holds on Home after the Library. Any other screen closes it; a
  // reader owns the fonts, and takes over what the UI opened.
  if (uiBookFontsOpen && !bookText && !reader) sdFontSystem.unload(renderer);
  if (!bookText || reader) uiBookFontsOpen = false;
  uiBookFontsWanted = bookText && !reader;
  uiBookFontsTried = false;  // each screen tries once
  CjkUiPack::release();
  CjkUiFonts::setInReader(reader);
}

// --- Temporary boot-phase heap-corruption bisect probes -------------------------------
// Field data shows the heap can already be corrupt at the existing setup() check even
// on the boot AFTER esp_restart()'s full DRAM re-init — i.e. the corruption is
// re-created during early init, not inherited from the crashed session. These probes
// record WHICH phase breaks it; results are logged once serial is up.
//   preCtors  — C constructor at priority 101, runs before all C++ global ctors
//               (default priority 65535). false here ⇒ IDF/Arduino SDK init.
//   setupEntry — first statement of setup(). false here (with preCtors true) ⇒ one of
//               OUR C++ global constructors.
//   (the existing post-OTA check then isolates the OTA/NVS block)
// Remove once the writer is found.
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
static bool s_heapOkPreCtors = true;
static bool s_heapOkSetupEntry = true;
extern "C" __attribute__((constructor(101))) void heapProbePreCppCtors() {
  s_heapOkPreCtors = heap_caps_check_integrity_all(/*print_errors=*/false);
}
#endif

#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
// Last probe of this TU — constructed after every global declared above (slot 5).
static BootHeapProbe s_probeMainLast(5);
#endif

// Maps the user's configured power-button sleep gesture(s) to the matching wake
// gesture(s), so waking mirrors however the device was put to sleep: a long hold
// wakes from a long-hold sleep, a double click wakes from a double-click sleep, and
// so on. Several can be configured at once (e.g. short AND long both power off), in
// which case any one of them wakes it. Relies on SETTINGS already having been loaded
// via loadStartupFromNvs() — btnShortPower/btnDoublePower/btnLongPower are NVS-backed
// specifically so this decision doesn't need the full settings file loaded from SD.
static HalGPIO::WakeGestures wakeGestureFromSettings() {
  using BA = CrossPointSettings::BUTTON_ACTION;
  HalGPIO::WakeGestures gestures;
  gestures.shortAllowed = SETTINGS.btnShortPower == BA::BTN_SLEEP;
  gestures.doubleClick = SETTINGS.btnDoublePower == BA::BTN_SLEEP;
  // Long-press-to-sleep is not user-remappable (loop()'s power-hold timer always owns
  // it, independent of btnLongPower's value — see the "not user-remappable" comment at
  // its call site), so long-hold-to-wake is unconditionally enabled to match.
  gestures.longHold = true;
  return gestures;
}

#ifdef ENABLE_SERIAL_LOG
// The first Serial.begin() of a boot, UNCONDITIONAL -- see the isUsbConnected() gate in openSerialLogIfHostPresent(),
// which sizes the transfer buffers but must NOT gate this. A board with no usbDetect pin (T5S3: usbDetect =
// PIN_UNASSIGNED) can never satisfy that gate from electrical detection, so Serial.begin() never ran there and no log
// line could reach the host however the transport was set.
//
// Not before the 250 ms floor: it lets the USB Serial/JTAG peripheral finish power-on and the host complete enumeration
// before we touch CDC state; without it a cold boot races and the board has to be physically replugged before logs flow
// (a warm reboot hides this, because USB is already enumerated). Ported from upstream/feat-touch, which carries the
// same reasoning. Counted from the app's start: that is where the delay ran when it was sized.
//
// The floor used to be waited out right after the wake gate, with nothing else going on: up to 230 ms of dark screen
// on a wake by a tap, in every release build. Now the boot goes on and opens the wire at the first call that finds the
// time passed; only the last one, ahead of the display, waits. Lines logged before that are in the RTC ring alone.
// YACP 1.x (Sichroteph/YACP, src/main.cpp) waits only the remainder too.
//
// Returns whether the wire is open.
static bool beginUsbWire(const bool wait) {
  constexpr unsigned long kUsbEnumerationFloorMs = 250;
  static bool begun = false;
  if (begun) return true;
  if (const unsigned long appMs = millis(); appMs < kUsbEnumerationFloorMs) {
    if (!wait) return false;
    delay(kUsbEnumerationFloorMs - appMs);
  }
  Serial.begin(115200);
  begun = true;
  return true;
}

// Whether someone is waiting for this boot: a wake, a power-on or a planned restart. After a crash, a watchdog or a
// reset from the host the log from the first line is worth more than the time.
static bool bootIsWaitedFor() {
  const esp_reset_reason_t reason = esp_reset_reason();
  return reason == ESP_RST_DEEPSLEEP || reason == ESP_RST_POWERON || reason == ESP_RST_SW;
}
#endif

// Opens the USB log once its time has come (beginUsbWire()), and at the last call whatever the time.
static void openSerialLogWhenDue([[maybe_unused]] const bool wait) {
#ifdef ENABLE_SERIAL_LOG
  static bool asked = false;
  if (asked || !beginUsbWire(wait)) return;
  asked = true;
  if (openSerialLogIfHostPresent()) BootDiag::markPhase(BootPhase::SerialUp);
#endif
}

void setup() {
  // FIRST statement, ahead of the NVS read and the wake gate: on the X4 the battery
  // MOSFET is gated by GPIO13 (BoardProfile power.latch0), and BoardConfig documents a
  // hardware revision in the field that does NOT self-latch — those units stay powered
  // only while the power button physically bridges the rail. holdPowerRails() drives the
  // latch and is the SDK's documented "call it first thing in setup()" contract
  // (BoardConfig.h: selectDevice() re-asserts it once the real board is known, on the
  // premise that the consumer already called it once).
  //
  // Until this landed, the latch was first asserted inside gpio.begin() — after the NVS
  // read, after the wake gate's up-to-300 ms hold window, after three full
  // heap_caps_check_integrity_all() walks and the OTA state read. A non-self-latching
  // unit therefore had to be held for the whole of that (plus the ~200-300 ms bootloader
  // that millis() does not count) or the rail dropped mid-boot and nothing happened at
  // all: the panel still showed the sleep screen, so it read as "stuck asleep, the power
  // button does nothing" (issue #155). Asserting it here is a no-op on self-latching
  // units and costs one GPIO write.
  //
  // Safe before device detection: the dual C3 binary boots with the X4 profile, whose
  // latch0 is GPIO13; the X3 profiles leave latch0 unassigned and carry GPIO13 as their
  // SD rail enable, which wants HIGH at boot anyway. selectDevice() in gpio.begin()
  // re-runs holdPowerRails() with the resolved profile. It stays ahead of the serial
  // bring-up below because that one can spend up to 250 ms in delay() after a reset: on a
  // non-self-latching unit the rail must already be held before anything blocks for that long.
  BoardConfig::holdPowerRails();

  // On a power-on reset the RTC timer started with the rail, so it minus millis() is what ran before the app: the ROM
  // and the second-stage bootloader. Read before anything below can block. The raw counter, not esp_rtc_get_time_us():
  // that one starts counting at the first calibration, in the app's startup, and drops the ticks before it -- which
  // are exactly the ones wanted here (it measured 1 ms on an X3 cold boot).
  if (esp_reset_reason() == ESP_RST_POWERON) {
    const uint64_t sincePowerOnMs = rtc_time_slowclk_to_us(rtc_time_get(), esp_clk_slowclk_cal_get()) / 1000;
    const unsigned long appMs = millis();
    if (sincePowerOnMs > appMs) {
      BootDiag::setPreAppMs(static_cast<uint16_t>(std::min<uint64_t>(sincePowerOnMs - appMs, UINT16_MAX)));
    }
  }

  BootDiag::markPhase(BootPhase::SetupEntry);
  // Load just the settings we need before any other init, so the wake gesture mirrors
  // whichever press type(s) the user configured to put the device to sleep.
  SETTINGS.loadStartupFromNvs();
  BootDiag::markPhase(BootPhase::NvsSettings);
  // Ahead of the serial bring-up below: its delay() used to come first, and a press
  // released during it found the pin HIGH and was refused, so it lengthened the hold every
  // wake needs, release builds included. Neither this nor the NVS read logs anything, which
  // is all the TX timeout below has to come first for.
  {
    const auto hold = CrossPointSettings::wakeHoldFor(BootDiag::preAppMs());
    BootDiag::setWakeCheck(
        gpio.verifyPowerButtonWakeup(wakeGestureFromSettings(), hold.requiredMs, hold.heldBeforeAppMs));
  }
  BootDiag::markPhase(BootPhase::WakeGate);

#ifdef ENABLE_SERIAL_LOG
  constexpr unsigned long kUsbEnumerationFloorMs = 250;
  if (const unsigned long appMs = millis(); appMs < kUsbEnumerationFloorMs) {
    delay(kUsbEnumerationFloorMs - appMs);
  }
  Serial.begin(115200);
#endif
#if defined(ENABLE_SERIAL_LOG) && defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
  logSerial.setTxTimeoutMs(1);
#endif

  // print_errors=true: the corrupt block's address and overwritten values go to the
  // boot console (USB-CDC on boot — the same channel the panic dumps reach), giving the
  // exact damaged block for THIS build so the written value can be symbolized.
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
  s_heapOkSetupEntry = heap_caps_check_integrity_all(/*print_errors=*/true);
#else
  heap_caps_check_integrity_all(/*print_errors=*/true);
#endif
  {
    esp_ota_img_states_t otaState;
    const esp_partition_t* running = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(running, &otaState) == ESP_OK && otaState == ESP_OTA_IMG_PENDING_VERIFY) {
      esp_ota_mark_app_valid_cancel_rollback();
    }
  }

  // Heap integrity check — must run before any allocation.
  //
  // The ESP32-C3 does not zero DRAM on a soft/WDT reset, so the heap metadata
  // from the previous boot is still in place. If that boot ended with a watchdog
  // timeout while malloc/free was mid-flight, the TLSF free-block sentinel
  // (0xabba1234) will have been partially overwritten. Any subsequent heap walk
  // (malloc, free, getMaxAllocHeap, heap_caps_check_integrity) will then read
  // the corrupted sentinel and either crash or loop until the interrupt WDT fires,
  // producing another WDT reset — a self-perpetuating crash loop.
  //
  // Mitigation: detect corruption here and reset immediately via esp_restart().
  // esp_restart() triggers a SW_CPU_RESET which goes through the ROM bootloader,
  // re-initialises DRAM fully, and produces a clean heap on the following boot.
  // A RTC_NOINIT latch prevents infinite loops if the corruption re-appears.
  //
  // print_errors=true writes details to UART0 before Arduino Serial is open.
  {
    static constexpr uint32_t HEAP_CORRUPTION_BOOT_MAGIC = 0xBEEF4321;
    const bool alreadyAttempted = (heapCorruptionBootLatch == HEAP_CORRUPTION_BOOT_MAGIC);
    if (!alreadyAttempted && !heap_caps_check_integrity_all(/*print_errors=*/true)) {
      heapCorruptionBootLatch = HEAP_CORRUPTION_BOOT_MAGIC;
      // flash-area: not chosen yet this early in boot, so nothing in it to keep.
      esp_restart();  // clean DRAM reset — heap will be intact on next boot
    }
    heapCorruptionBootLatch = 0;  // clear latch on a clean-heap boot
  }
  const bool heapIntactAtBoot = heap_caps_check_integrity_all(/*print_errors=*/false);

  // Read-and-clear so a panic later in setup() doesn't loop into silent reboot.
  // Bound the target range too — RTC_NOINIT memory is uninitialized on cold boot.
  const bool isSilentReboot = (silentRebootMagic == SILENT_REBOOT_MAGIC);
  const uint32_t silentRebootTargetSnapshot =
      (isSilentReboot && silentRebootTarget <= SILENT_REBOOT_TARGET_MAX) ? silentRebootTarget : 0;
  // Read-and-clear alongside the magic: a stale 1 here must not outlive the reboot that set it.
  const bool lightWasOnAtSilentReboot = isSilentReboot && silentRebootLightOn == 1;
  silentRebootMagic = 0;
  silentRebootTarget = 0;
  silentRebootLightOn = 0;
  if (!isSilentReboot) {
    heapRecoveryRestartLatch = 0;
  }

  powerManager.setSleepStepHook(onSleepStep);
  HalSystem::begin();
  // Create the shared-SPI-bus mutex before anything can touch the panel or the
  // SD card, so no first-use allocation happens inside a refresh or read path.
  HalSpiBus::begin();
  HalI2cBus::begin();
#if BOARD_SUPPORT_OWNS_BUSES
  // One lock for one bus. The board-support layer drives the PCA9535 and the
  // TPS65185 under a mutex of its own, and LovyanGFX's EPD panel task runs those
  // helpers on EVERY refresh to raise the panel rails -- while the GT911 is
  // polled from the input sampler and the RTC and gauge from this task, all
  // under HalI2cBus. Two mutexes over one Wire serialise nothing, and the
  // failure is not a bad register read: a collided power-up returns false,
  // Panel_EPD's task ignores that, and the frame is clocked out with the
  // high-voltage rails down -- a page that lands weakly or not at all, then gets
  // repainted by the next refresh.
  //
  // Here rather than inside HalI2cBus because this is the one file that already
  // knows which board it is; the HAL takes a handle and asks no questions.
  HalI2cBus::adoptMutex(BoardT5S3::i2cMutexHandle());
#endif
  gpio.begin();
  HalI2cBus::ensureBusStarted();
  powerManager.begin();
  halTiltSensor.begin();

  // The board's Wi-Fi TX-power ceiling (BoardProfile::wifiMaxTxPower, quarter-dBm): only the
  // EEGO A4 sets one, 15 dBm, the cap its stock firmware applies. The IDF takes it only once
  // Wi-Fi has started, so it is applied on every STA and AP start rather than at each place
  // that brings Wi-Fi up. Compiled in only for a build whose board has a cap; the one build
  // that holds two boards (X3 + X4) has none.
  // Ported from crosspoint-reader/crosspoint-reader PR #3993
  // ("fix: Add WiFi TX power limit configuration", Justin Mitchell).
  if constexpr (BoardConfig::DEFAULT_DEVICE.wifiMaxTxPower != 0) {
    const auto applyTxCap = [](arduino_event_id_t, arduino_event_info_t) {
      const esp_err_t err = esp_wifi_set_max_tx_power(static_cast<int8_t>(BoardConfig::ACTIVE.wifiMaxTxPower));
      if (err != ESP_OK) LOG_ERR("WIFI", "TX power cap failed: %d", err);
    };
    WiFi.onEvent(applyTxCap, ARDUINO_EVENT_WIFI_STA_START);
    WiFi.onEvent(applyTxCap, ARDUINO_EVENT_WIFI_AP_START);
  }
  gpio_deep_sleep_hold_dis();  // Release deep sleep GPIO hold state from previous sleep cycle
  BootDiag::markPhase(BootPhase::HwInit);

  const auto wakeupReason = gpio.getWakeupReason();

  if (wakeupReason == HalGPIO::WakeupReason::AfterUSBPower) {
    // If USB power caused a cold boot, go back to sleep immediately without initializing subsystems
    LOG_DBG("MAIN", "Wakeup reason: After USB Power => Deep sleep");
    halTiltSensor.deepSleep();
    // This boot is being abandoned before Storage.begin(), so it writes no boot record,
    // and on an X4 sleeping with the latch cut the breadcrumb dies with the rail. Count it
    // in NVS instead — otherwise a run of these is invisible and the device just looks dead.
    BootDiag::noteAbortedBoot(BootDiag::SleepTrigger::UsbPowerBoot, BootDiag::wakeCheck().verdict);
    BootDiag::beginSleep(BootDiag::SleepTrigger::UsbPowerBoot, false, /*fromReader=*/false);
    powerManager.startDeepSleep(gpio, false);
    return;
  }

  // Same fix as SystemStatus::collectFast(): the old deviceIsX3() ternary logged
  // "X4" on every S3 board, because deviceIsX3() is false there by construction.
  LOG_INF("MAIN", "Hardware detect: %s (%ux%u)", HalCapabilities::boardDisplayName(BoardConfig::ACTIVE.board),
          BoardConfig::ACTIVE.displayWidth, BoardConfig::ACTIVE.displayHeight);
  // The gate runs while the hardware starts, so this is the first chance to report it. INF
  // level: a rejected wake leaves no other trace, and release builds must be able to
  // answer "why did nothing happen when I pressed power".
  LOG_INF("BOOT", "Wake gate: %s (decided at %u ms, gate saw the press for %u ms, required %u ms)",
          HalGPIO::wakeVerdictName(BootDiag::wakeCheck().verdict), BootDiag::wakeCheck().decidedAtMs,
          BootDiag::wakeCheck().heldMs, BootDiag::wakeCheck().requiredMs);
  LOG_DBG("MAIN", "Wakeup reason: %d, millis=%lu, rawPowerPin=%d", static_cast<int>(wakeupReason), millis(),
          HalGPIO::powerPinPressed());
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
  // Re-log the boot-time heap integrity results now that serial is open. The three
  // probes bracket the boot phases: preCtors CORRUPT ⇒ IDF/Arduino SDK init;
  // setupEntry CORRUPT (preCtors OK) ⇒ one of our C++ global constructors;
  // postOta CORRUPT (setupEntry OK) ⇒ the OTA-rollback/NVS block at the top of setup().
  LOG_INF("MEM", "Heap integrity at boot: preCtors=%s setupEntry=%s postOta=%s", s_heapOkPreCtors ? "OK" : "CORRUPT",
          s_heapOkSetupEntry ? "OK" : "CORRUPT", heapIntactAtBoot ? "OK" : "CORRUPT");
  {
    // Static-init bisect pairs (see BootHeapProbe.h). A CORRUPT slot whose paired "pre"
    // slot is OK convicts the global bracketed by that pair; all-OK pairs with
    // setupEntry=CORRUPT mean the writer is a global in an unprobed translation unit.
    const bool* s = bootHeapProbeSlots();
    LOG_INF(
        "MEM",
        "Static-init probes: preDisplay=%s postDisplay=%s preTheme=%s postTheme=%s mainFirst=%s mainLast=%s "
        "preHyphenation=%s postHyphenation=%s preGPIO=%s postGPIO=%s prePower=%s postPower=%s preTilt=%s postTilt=%s",
        s[0] ? "OK" : "CORRUPT", s[1] ? "OK" : "CORRUPT", s[2] ? "OK" : "CORRUPT", s[3] ? "OK" : "CORRUPT",
        s[4] ? "OK" : "CORRUPT", s[5] ? "OK" : "CORRUPT", s[6] ? "OK" : "CORRUPT", s[7] ? "OK" : "CORRUPT",
        s[8] ? "OK" : "CORRUPT", s[9] ? "OK" : "CORRUPT", s[10] ? "OK" : "CORRUPT", s[11] ? "OK" : "CORRUPT",
        s[12] ? "OK" : "CORRUPT", s[13] ? "OK" : "CORRUPT");
  }
  if (!s_heapOkSetupEntry) {
    // Corruption geometry: the bad head sits at SOC_ROM_STACK_START - 0x2000 across
    // builds — exactly 8 KB below the heap's top boundary, which abuts the ROM/startup
    // stack that static init runs on. Dump the words around the canary: a downward
    // stack spill leaves 0x42xxxxxx return addresses and 0x3fcdxxxx frame pointers;
    // anything else points at a different writer.
    const uintptr_t suspect = SOC_ROM_STACK_START - 0x2000;
    const uint32_t* base = reinterpret_cast<const uint32_t*>(suspect - 0x40);
    for (int row = 0; row < 8; row++) {
      LOG_INF("MEM", "dump %08x: %08lx %08lx %08lx %08lx", static_cast<unsigned>(suspect - 0x40 + row * 16),
              static_cast<unsigned long>(base[row * 4]), static_cast<unsigned long>(base[row * 4 + 1]),
              static_cast<unsigned long>(base[row * 4 + 2]), static_cast<unsigned long>(base[row * 4 + 3]));
    }
  }
#endif
  logStartupMemory("after_hw_init");

  if (wakeupReason == HalGPIO::WakeupReason::PowerButton && !BootDiag::wakeCheck().accepted()) {
    LOG_INF("BOOT", "Wake gate rejected the press (%s), returning to deep sleep",
            HalGPIO::wakeVerdictName(BootDiag::wakeCheck().verdict));
    halTiltSensor.deepSleep();
    // Same as the USB path above, and this is the one that matters: a device waking,
    // refusing the press and sleeping again — several times a minute, leaving the panel
    // untouched — is indistinguishable from a dead one unless the aborts are counted
    // somewhere that survives the rail.
    BootDiag::noteAbortedBoot(BootDiag::SleepTrigger::WakeGateRejected, BootDiag::wakeCheck().verdict);
    BootDiag::beginSleep(BootDiag::SleepTrigger::WakeGateRejected, false, /*fromReader=*/false);
    powerManager.startDeepSleep(gpio, false);
    return;
  }

  display.startBesideCard();

  // Recovery firmware mode: hold left side button (BTN_UP) together with the power button at
  // boot to skip directly to the SD-card firmware update screen. Useful on devices where USB
  // flashing has been locked down (e.g. recent X3 firmware).
  bool recoveryFirmwareMode = false;
  unsigned long keysFirstSampledMs = 0;  // 0: not a key wake, nothing sampled
  if (wakeupReason == HalGPIO::WakeupReason::PowerButton) {
    // Everything here sits between the wake gesture and the first paint, on a dark screen, so nothing here waits.
    //
    // The combo is read from fresh ADC samples (isHeldNow), which need no warm-up. The "hold Back at boot to skip
    // resuming the reader" check further down reads the debounced cache instead (isPressed), which takes a key once two
    // samples more than the 5 ms debounce apart agree: the first here, the second after the card mount. A loop of
    // samples stood here for that, 60 ms of every key wake (500 ms before that); since an S3 key wake counts as a
    // power-button wake, those boards paid it too (#1157).
    gpio.update();
    keysFirstSampledMs = millis();
    // Up normally, Down on a board that wires Up to the MCU's boot-mode strap.
    // There, holding Up through the reset enters ROM download mode instead of
    // running this firmware at all, so the combo could never fire and the user
    // is left looking at a device that appears dead. See upKeyIsBootStrap().
    const bool upIsStrap = HalCapabilities::upKeyIsBootStrap();
    // Not without an app slot to write into (ota_boot::idleAppPartition()): the picker could only fail.
    if (gpio.isHeldNow(upIsStrap ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP) && ota_boot::idleAppPartition() != nullptr) {
      recoveryFirmwareMode = true;
      LOG_INF("MAIN", "Recovery firmware mode (%s + POWER held at boot)", upIsStrap ? "DOWN" : "UP");
    }
    BootDiag::markPhase(BootPhase::RecoverySettle);
  }

  // SD Card Initialization
  // We need 6 open files concurrently when parsing a new chapter
  if (!Storage.begin()) {
    openSerialLogWhenDue(/*wait=*/true);
    LOG_ERR("MAIN", "SD card initialization failed");
    setupDisplayAndFonts();
    BootDiag::markPhase(BootPhase::DisplayFonts);
    activityManager.goToFullScreenMessage("SD card error", EpdFontFamily::BOLD);
    BootDiag::markPhase(BootPhase::FirstPaint);
    BootDiag::logSummary();
    return;
  }
  if (keysFirstSampledMs != 0) {
    // The second sample (see the first, above). Clock and mount have taken 10 ms or more on every board measured; the
    // wait is for a boot where they do not.
    constexpr unsigned long KEY_SAMPLE_GAP_MS = 10;
    if (const unsigned long gapMs = millis() - keysFirstSampledMs; gapMs < KEY_SAMPLE_GAP_MS) {
      delay(KEY_SAMPLE_GAP_MS - gapMs);
    }
    gpio.update();
  }
  BootDiag::markPhase(BootPhase::SdMount);
  // First point at which the card is writable. Files this boot's record and amends the
  // previous sleep's, so the pair "how the last sleep ended" / "how this boot started"
  // is on the card before anything later in setup() can hang or panic.
  const bool previousSessionSlept = BootDiag::persistBoot();
  // A settings or password file that a save cut short left under its .bak name goes back before anything loads it.
  // The search reads all of /.crosspoint, so it runs only where a save can have been cut: not after a sleep, nor
  // after a planned restart.
  if (!previousSessionSlept && !isSilentReboot) JsonFile::recoverCutSaves("/.crosspoint");
  logStartupMemory("after_storage_begin");

  SETTINGS.loadFromFile();
  // APP_STATE is needed before display init to resolve whether to show the boot screen.
  APP_STATE.loadFromFile();
  LOG_INF("MAIN", "Loaded state: book='%s' lastSleepFromReader=%d readerLoadCount=%u showBootScreen=%d",
          APP_STATE.openEpubPath.c_str(), APP_STATE.lastSleepFromReader ? 1 : 0, APP_STATE.readerActivityLoadCount,
          APP_STATE.showBootScreen ? 1 : 0);

  HalSystem::checkPanic();
  HalSystem::clearPanic();  // TODO: move this to an activity when we have one to display the panic info
  // The flash area before anything uses it, so every boot says in its log where the area is, or that it has none, and
  // a board without the `spiffs` partition takes its PSRAM image while the PSRAM is still one block.
  FlashArea::get();
  if (!FlashArea::asExpected()) {
    LOG_ERR("FLA",
            "emergency mode: another firmware's partition table (`spiffs` %u KB, ours %u KB); a full install "
            "from the web flasher writes ours",
            static_cast<unsigned>(FlashArea::partitionBytes() / 1024),
            static_cast<unsigned>(FlashArea::kExpectedBytes / 1024));
  }
  // A CJK language's pack carries its CJK UI faces, so the faces are read straight from flash
  // instead of decoded per glyph (CjkUiFonts.h). Registered before the first pack is resolved.
  I18N.setPackExtension(&CjkUiFonts::packExtension());
  I18N.loadSettings();
  HyphenationPacks::begin();
  UITheme::getInstance().reload();
  ButtonNavigator::setMappedInputManager(mappedInputManager);
  buttonEventManager.setReaderActionQuery([](const uint8_t action, const MappedInputManager::Button button) {
    return activityManager.currentTakesButtonAction(static_cast<CrossPointSettings::BUTTON_ACTION>(action), button);
  });

  // Navigation follows the screen, not the panel: rotating the device rotates which physical
  // button means "up". The input layer sits below the renderer and so cannot ask it directly —
  // this bridges the two, and is queried live so it can never go stale.
  // See MappedInputManager::buttonFor and issue #87.
  MappedInputManager::setOrientationProvider([] {
    const auto held = renderer.getHeldOrientation();
    // Landscape swaps the key roles because a physical strip then stands vertically. A virtual strip
    // has no such place to stand, and swapping turned the real Up and Down keys into Left and Right:
    // Rename and Delete on the Starred Pages list, with nothing on screen to say so.
    if (HalCapabilities::frontStripIsVirtual() && (held == GfxRenderer::Orientation::LandscapeClockwise ||
                                                   held == GfxRenderer::Orientation::LandscapeCounterClockwise)) {
      return MappedInputManager::ScreenOrientation::Portrait;
    }
    switch (held) {
      case GfxRenderer::Orientation::LandscapeClockwise:
        return MappedInputManager::ScreenOrientation::LandscapeClockwise;
      case GfxRenderer::Orientation::PortraitInverted:
        return MappedInputManager::ScreenOrientation::PortraitInverted;
      case GfxRenderer::Orientation::LandscapeCounterClockwise:
        return MappedInputManager::ScreenOrientation::LandscapeCounterClockwise;
      case GfxRenderer::Orientation::Portrait:
        break;
    }
    return MappedInputManager::ScreenOrientation::Portrait;
  });

  BootDiag::markPhase(BootPhase::ConfigLoad);
  openSerialLogWhenDue(/*wait=*/true);
  // First serial output only here to avoid timing inconsistencies for power button press duration verification
  LOG_DBG("MAIN", "Starting CrossPoint version " CROSSPOINT_VERSION);
  logStartupMemory("before_display_fonts");

  // Resolve the single boot-presentation decision. Skipping the splash also
  // skips the panel-clearing pass and the X3 initial-full-sync arming (see
  // HalDisplay::begin), so the first paint is FAST_REFRESH (~500ms) over the
  // retained frame and input dispatches against a visible UI.
  const BootResume resume = isSilentReboot             ? BootResume::Silent
                            : APP_STATE.showBootScreen ? BootResume::Splash
                                                       : BootResume::ReaderResume;

  setupDisplayAndFonts(resume != BootResume::Splash);
  BootDiag::markPhase(BootPhase::DisplayFonts);
  logStartupMemory("after_display_fonts");
  // A chapter build with nothing lent takes a region of PSRAM, as large as the block the board lends instead of its
  // framebuffer, rather than the 10 KB parse arena: the X4 Pro's resident builds laid out at less than half the speed.
  if (HalCapabilities::keepsSecondaryBuffer()) Section::setOwnedBuildRegionBytes(WordShapeCache::kLargeArenaBytes);

  // A wake straight back into the book (the last branch of the routing below). Decided before the paint, so that the
  // boot-loop guard -- the path cleared from the state until the reader has opened the book -- goes into the one state
  // write the Quick Resume and reader-resume branches make anyway, ahead of their paint: a resume writes state.json
  // once here and once when the reader is in, not twice here. Back is the one held through the wake.
  const bool wakeIntoBook = APP_STATE.lastSleepFromReader && !APP_STATE.openEpubPath.empty();
  const bool resumeIntoBook = !recoveryFirmwareMode && resume != BootResume::Silent && wakeIntoBook &&
                              !mappedInputManager.isPressed(MappedInputManager::Button::Back) &&
                              APP_STATE.readerActivityLoadCount == 0;
  const std::string resumePath = resumeIntoBook ? APP_STATE.openEpubPath : std::string();
  if (resumeIntoBook) {
    APP_STATE.openEpubPath = "";
    APP_STATE.readerActivityLoadCount++;
  }
  // The saves below come before the book opens, so they skip state-copy.json (CrossPointState::Copy). A cut one
  // leaves state.json unreadable and the next boot loads the copy the last sleep wrote, which resumes into the book
  // once more: its own wake writes the boot-loop guard again before the book opens.
  bool stateSaved = false;

  switch (resume) {
    case BootResume::Silent:
      // After a silent reboot the panel still shows the previous session's pixels but
      // the SDK's RED-RAM diff buffer was cleared by begin(). A FAST refresh would only
      // flip pixels the SDK *thinks* changed, leaving the old screen visible. Force the
      // first paint to HALF_REFRESH so the panel cleanly repaints; subsequent paints
      // resume FAST as normal.
      renderer.setNextDisplayRefreshMode(HalDisplay::HALF_REFRESH);
      break;
    case BootResume::ReaderResume:
      // Deliberately paints nothing: the panel keeps physically showing the sleep screen until
      // the reader's own first render lands, so the X3's single mandatory full sync is spent on
      // the page instead of an interstitial. Still re-arms the splash for the next plain boot.
      APP_STATE.showBootScreen = true;
      APP_STATE.saveToFile(CrossPointState::Copy::Skip);
      stateSaved = true;
      // Because nothing painted, that first render lands on a panel still holding the sleep image
      // while begin() has just cleared the SDK's RED-RAM diff buffer — and seamless=true above
      // skipped the resync that would otherwise rebase it. A FAST refresh only flips the pixels
      // the SDK thinks changed, so the page composites over the sleep screen instead of replacing
      // it (issue #158). Same failure and the same one-shot cure as the Silent branch above.
      //
      // This does NOT cost the wake an extra refresh: it upgrades the page's OWN paint from FAST
      // to HALF rather than adding an interstitial, so the bargain this branch exists to make is
      // intact. X3 was never affected — Uc8253X3Driver arms _initialFullSyncsRemaining = 1, so its
      // first refresh drives every pixel whatever mode it asks for — and is unchanged by this.
      //
      // The override is renderer-level, so whichever activity paints first consumes it. That also
      // covers the routes where a ReaderResume boot lands on Home instead: Back held at boot,
      // readerActivityLoadCount > 0 after a reader crash, or a quick-resume sleep whose frame file
      // is missing. On the cache-miss path the indexing popup clears it on X4 and re-arms
      // forceHalfRefreshAfterPopup_ for the content page, which is the intended handoff.
      renderer.setNextDisplayRefreshMode(HalDisplay::HALF_REFRESH);
      break;
    case BootResume::Splash:
      activityManager.goToBoot();
      break;
  }
  // The paints above are synchronous (BootActivity::onEnter -> displayBuffer), so this
  // stamp is the moment the panel finished the waveform — i.e. when the user actually
  // sees the logo. On a power-button boot it is also the first visible feedback of any
  // kind, which is what makes the gap back to `gate` the number that matters. A restored
  // page started without waiting is the exception: this stamps its start, and the page is
  // on the glass about one waveform later (the X3's _full: ~0.9 s).
  BootDiag::markPhase(BootPhase::FirstPaint);

  // Split checkpoints: two boots of the same firmware differed by 14780 B of free heap and, far
  // more importantly, by largest8 65524 vs 26612 at after_activity_route — and the only thing
  // that differed was the reading-stats file (1 book / 110 s vs 36 books / 100788 s). Boot min
  // free was 30044 against 69932, so the load also peaks ~40 KB transiently. That contig gap is
  // what decides whether a big chapter's section build finishes or aborts, so it needs to be
  // attributable to one of these three stores rather than inferred across boots.
  logStartupMemory("before_stores");
  loadDeferredStores();
  // The recent-books list is not loaded here, nor anywhere: each call reads what it needs from
  // recent-books.bin (RecentBooksStore). Loaded at boot it split the largest free block for the
  // session -- the reader opened every book with 45 KB of it instead of 61 KB (X3).
  logStartupMemory("after_recent_books");
  // Nor is the bookmark index, for the same reason: GlobalBookmarkIndex::Hold.
  BootDiag::markPhase(BootPhase::StoreLoad);

  if (recoveryFirmwareMode) {
    // Skip normal home/reader routing: jump straight into the SD firmware picker.
    activityManager.replaceActivity(
        std::make_unique<SdFirmwareUpdateActivity>(renderer, mappedInputManager, /*recoveryMode=*/true));
  } else if (resume == BootResume::Silent && (silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SLEEP ||
                                              silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SLEEP_TIMEOUT)) {
    // Sleep was requested while the framebuffers were released (web server
    // session). They exist again now — finish the interrupted sleep transition.
    // The forced HALF_REFRESH from the Silent branch above cleanly repaints the
    // panel (still showing the old session's pixels) with the sleep screen.
    LOG_INF("MAIN", "Resuming sleep transition after framebuffer-recovery reboot");
    enterDeepSleep(/*fromTimeout=*/silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SLEEP_TIMEOUT);
    return;  // not reached — enterDeepSleep() never returns
  } else if (resume == BootResume::Silent && silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_READER &&
             !APP_STATE.openEpubPath.empty()) {
    activityManager.goToReader(APP_STATE.openEpubPath);
  } else if (resume == BootResume::Silent && silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SETTINGS) {
    activityManager.goToSettings();

  } else if (resume == BootResume::Silent) {
    // target == home (or reader with no open book): land on home — don't fall
    // through to the sleep-wake "resume reader" logic, which fires on stale
    // openEpubPath + lastSleepFromReader from a prior session.
    activityManager.goHome();
  } else if (!resumeIntoBook) {
    activityManager.goHome();
  } else {
    // The state already holds the boot-loop guard (resumeIntoBook, above): on the card if a resume branch wrote it,
    // here otherwise (the splash), before the book is opened.
    if (!stateSaved) APP_STATE.saveToFile(CrossPointState::Copy::Skip);
    // This is the wake-straight-back-into-the-book branch: tell the wake trace that the open
    // it is about to see is a resume, so its summary line separates resume cost from the cost
    // of an ordinary library open.
    WakeTrace::armResume();
    activityManager.goToReader(resumePath);
  }

  BootDiag::markPhase(BootPhase::ActivityRoute);
  logStartupMemory("after_activity_route");

  // The wake press may still be held. Arm the latch that swallows it (and its release
  // bounce) from the main loop rather than blocking here — see bootPowerReleasePending.
  // Skip on silent reboot: the firmware triggered the restart, so the button isn't held.
  if (!isSilentReboot) {
    bootPowerReleasePending = true;
    bootPowerReleasedSince = 0;
  }
  // All boot-time power-button handling (which drives inputMgr.update() directly)
  // is done — hand button sampling to the background sampler so presses are caught
  // on a steady ~10ms cadence even while the loop task is busy building sections.
  gpio.startInputSampler();
  SerialTestApi::begin(renderer);
  // Now that the background sampler is live, let long lib-layer tasks (cover image
  // decoders) poll for queued presses and yield so button input keeps priority.
  CooperativeAbort::setLongTaskAbortPredicate(&hasPendingButtonInput);
  // Flush any pin state transitions that occurred during boot before entering the main loop
  mappedInputManager.update();
  buttonEventManager.drain();

  // Block held-power sleep for the first 2 seconds. The user often releases
  // the wake-press a fraction late; without this guard the loop() power-hold check would
  // immediately fire enterDeepSleep().
  allowSleepAt = millis() + 2000;
  BootDiag::logSummary();
  logStartupMemory("setup_complete");
  // Keep the serial log ready.
}

void loop() {
  static unsigned long maxLoopDuration = 0;
  const unsigned long loopStartTime = millis();
  mappedInputManager.update();
  buttonEventManager.update();
  // Must follow the drain above and precede every power consumer below.
  serviceBootPowerRelease();
  halTiltSensor.update(static_cast<CrossPointTiltPageTurn::Value>(SETTINGS.tiltPageTurn),
                       static_cast<TiltRate::Axis>(SETTINGS.tiltAxis),
                       static_cast<CrossPointOrientation::Value>(SETTINGS.orientation), SETTINGS.autoRotate != 0,
                       activityManager.isReaderActivity());
  powerManager.serviceGaugeCapacityLoad();

  renderer.setFadingFix(SETTINGS.fadingFix);
  renderer.setTextDarkness(SETTINGS.textDarkness);
  // Extra clearance from the panel edge, on top of the board profile's own inset. Pushed here
  // rather than once at boot so the Settings screen takes effect on the next render.
  renderer.setViewablePadding(SETTINGS.getEdgeMarginPadding());

  // Check for any user activity (button press or release, screen touch) or
  // active background work.
  //
  // wasTouchActivity() is the touch analogue of wasAnyPressed/Released and must
  // be here: on a touch board a user can read a whole chapter by tapping and
  // never press a button, and without this the device would sleep under their
  // finger. Always false on non-touch boards.
  static unsigned long lastActivityTime = millis();
  // Start of the auto-sleep countdown. Follows lastActivityTime, and is additionally held
  // while the activity asks to stay awake without counting as activity (Activity::keepAwake()).
  static unsigned long sleepTimerStart = lastActivityTime;
  // isAnyPressed() alongside the edge checks: a button that is DOWN produces no press/release
  // edges, so an edge-only test reads a held finger as an idle device. With IDLE_DOWNCLOCK_MS at
  // 500 ms and ButtonEventManager's long-press at 1000 ms, every long press used to cross the
  // idle threshold mid-hold — the CPU dropped to 10 MHz and the action the long press triggered
  // then ran there. Harmless for most actions, fatal for one: a long press that brings WiFi up
  // (reader -> KOReader sync) reached WiFi.begin() at 10 MHz and wedged. Holding a button is
  // user activity by any reasonable reading, so count it as such. wasTouchActivity() is the same
  // argument for the touch boards: a finger on the glass raises no button edge at all.
  if (gpio.wasAnyPressed() || gpio.wasAnyReleased() || gpio.isAnyPressed() || halTiltSensor.hadActivity() ||
      activityManager.preventAutoSleep()) {
    lastActivityTime = millis();         // Reset inactivity timer
    powerManager.setPowerSaving(false);  // Restore normal CPU frequency on user activity
    sleepTimerStart = lastActivityTime;
  } else if (activityManager.keepAwake()) {
    // Hold off the sleep timeout only. lastActivityTime also drives the idle governor below, so
    // stamping it here would pin the CPU at full speed for as long as the activity stays awake.
    sleepTimerStart = millis();
  }

  // Power-hold timer for sleep.
  static unsigned long powerHoldStart = 0;

  const unsigned long sleepTimeoutMs = SETTINGS.getSleepTimeoutMs();
  if (millis() - sleepTimerStart >= sleepTimeoutMs) {
    LOG_DBG("SLP", "Auto-sleep triggered after %lu ms of inactivity", sleepTimeoutMs);
    enterDeepSleep(/*fromTimeout=*/true);
    // This should never be hit as `enterDeepSleep` calls esp_deep_sleep_start
    return;
  }

  // Track power button hold for sleep.  We require a fresh press edge (wasPressed)
  // before starting to measure hold time, so that a hold carried over from boot
  // (wake-up press) is never misinterpreted as a "go to sleep" press.
  // The power button long-press is not user-remappable, so this path always owns it.
  // Sleep mapped to other buttons is handled by the dispatcher's BTN_SLEEP case below.
  if (gpio.wasPressed(HalGPIO::BTN_POWER)) {
    powerHoldStart = millis();
    LOG_DBG("MAIN", "loop: power button press detected (fresh edge)");
  }
  if (millis() >= allowSleepAt && gpio.isPressed(HalGPIO::BTN_POWER) && powerHoldStart > 0) {
    const unsigned long heldTime = millis() - powerHoldStart;
    if (heldTime > SETTINGS.getPowerButtonDuration()) {
      LOG_DBG("MAIN", "loop: power button held for %lu ms (> %u ms), entering deep sleep", heldTime,
              SETTINGS.getPowerButtonDuration());
      enterDeepSleep();
      // This should never be hit as `enterDeepSleep` calls esp_deep_sleep_start
      return;
    }
  }

  if (!gpio.isPressed(HalGPIO::BTN_POWER)) {
    powerHoldStart = 0;
  }

  // Refresh the battery icon when USB is plugged or unplugged.
  // Placed after sleep guards so we never queue a render that won't be processed.
  if (gpio.wasUsbStateChanged()) {
    activityManager.requestUpdate();
  }
  // A wall charger enumerates no host, so only the charger IC sees it come and go (Picco, T5S3).
  if (powerManager.wasChargerInputChanged()) {
    activityManager.requestUpdate();
  }

  // Dispatch globally-configured button actions before handing control to the activity.
  // Only non-Default actions are intercepted here; Default falls through to the activity.
  {
    using BA = CrossPointSettings::BUTTON_ACTION;
    using B = MappedInputManager::Button;
    // Five percent, matching CrossInk's frontlight panel. Ten was too coarse:
    // the SDK maps percent to duty through a gamma-1.6554 curve, so most of the
    // usable range sits in the bottom third and a 10-point step there is a large
    // visible jump. The brightness slider remains the way to set an exact level.
    constexpr int LIGHT_STEP_PERCENT = 5;
    // Left and Right on a page that reverses them (activity on top: a right-to-left book under Follow Book) run the
    // opposite directional action; BTN_DEFAULT is not directional, so the reader's own built-in swap handles it and
    // nothing swaps twice.
    const bool mirrorLeftRight = activityManager.currentMirrorsLeftRight();
    auto actionFor = [&](const ButtonEventManager::ButtonEvent& ev) -> uint8_t {
      const auto mirrored = [&](const uint8_t a) {
        return mirrorLeftRight ? CrossPointSettings::mirroredDirection(a) : a;
      };
      switch (ev.button) {
        case B::Back:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortBack;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoubleBack;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongBack;
          }
          break;
        case B::Confirm:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortConfirm;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoubleConfirm;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongConfirm;
          }
          break;
        case B::Left:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return mirrored(SETTINGS.btnShortLeft);
            case ButtonEventManager::PressType::Double:
              return mirrored(SETTINGS.btnDoubleLeft);
            case ButtonEventManager::PressType::Long:
              return mirrored(SETTINGS.btnLongLeft);
          }
          break;
        case B::Right:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return mirrored(SETTINGS.btnShortRight);
            case ButtonEventManager::PressType::Double:
              return mirrored(SETTINGS.btnDoubleRight);
            case ButtonEventManager::PressType::Long:
              return mirrored(SETTINGS.btnLongRight);
          }
          break;
        case B::PageBack:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortPageBack;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoublePageBack;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongPageBack;
          }
          break;
        case B::PageForward:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortPageForward;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoublePageForward;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongPageForward;
          }
          break;
        case B::Power:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortPower;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoublePower;
            case ButtonEventManager::PressType::Long:
              // Unreachable, and left that way on purpose. The power-hold timer above
              // sleeps the device at getPowerButtonDuration() (400 ms), so the press is
              // long gone before ButtonEventManager's LONG_PRESS_MS (1000 ms) could emit a
              // Long for Power. btnLongPower survives only as the settings screen's way of
              // stating "Long press: Sleep" (SettingsList.h gives it that single option and
              // no selector); dispatching it here would imply it were configurable.
              break;
          }
          break;
        default:
          break;  // Up/Down are the PageBack/PageForward buttons under their list-navigation
                  // names. The FSM emits both names for one press, and the PageBack/PageForward
                  // event above already carries the configured action — so these fall through
                  // to the activity, which is what list-style activities match on.
      }
      return BA::BTN_DEFAULT;
    };
    // Reader-scoped actions are only meaningful inside the reader (they funnel through
    // dispatchButtonAction(), a no-op elsewhere). When such an action is configured on a
    // button but we are NOT in the reader, intercepting it would silently SWALLOW the
    // event — shadowing the current activity's own built-in handling for that button
    // (e.g. RecentBooks long-Left=remove / long-Right=info, which defaulted to
    // BTN_PREV_SECTION / BTN_NEXT_SECTION). Outside the reader we must let the original
    // (button, pressType) event fall through to the activity instead. The predicate is
    // shared with the gesture path, which needs the same answer for the same reason.
    //
    // "In the reader" is currentIsReaderActivity(), the reader ON TOP — the test
    // currentTakesButtonAction() starts from. isReaderActivity() also answers true under a screen opened
    // from the reader (its menu, TOC, starred pages), where the action would be claimed and then
    // dropped: in landscape the printed-page dialog lost its Double (±10) that way, because its
    // digit buttons are the front Left/Right and those carry a reader-scoped double by default.
    //
    // The one exception is a screen that opts in for a button it has no use for of its own: the
    // dictionary definition takes the page turns configured on Power, a button it otherwise ignores.
    const auto isReaderScopedAction = [](const uint8_t a) { return CrossPointSettings::isReaderScopedAction(a); };
    // Executes one resolved action. Extracted from the button loop below so the
    // gesture path runs exactly the same code: a gesture bound to "Reader Menu"
    // must do precisely what a button bound to it does, and two copies of this
    // ladder would not stay that way. Returns false only when the device is on
    // its way into deep sleep and the caller must stop. `pagesTurnedAhead`: a Double
    // whose Short already turned a page (ButtonEvent::shortWentAhead).
    auto runAction = [&](const BA action, const uint8_t pagesTurnedAhead) -> bool {
      if (isReaderScopedAction(action)) {
#if CP_TOUCH_UI
        if (at.x >= 0) {
          activityManager.dispatchButtonActionAt(action, at.x, at.y);
          return true;
        }
#endif
        activityManager.dispatchButtonAction(action, pagesTurnedAhead);
        return true;
      }
      switch (action) {
        case BA::BTN_PAGE_FORWARD:
        case BA::BTN_PAGE_BACK:
        case BA::BTN_PAGE_FORWARD_10:
        case BA::BTN_PAGE_BACK_10:
        case BA::BTN_OPEN_TOC:
        case BA::BTN_STAR_PAGE:
        case BA::BTN_FOOTNOTES:
        case BA::BTN_NEXT_SECTION:
        case BA::BTN_PREV_SECTION:
        case BA::BTN_EXIT_READER:
        case BA::BTN_READER_MENU:
        case BA::BTN_READER_BARS:
        case BA::BTN_CYCLE_FONT_SIZE:
        case BA::BTN_CYCLE_ORIENTATION:
        case BA::BTN_QUICK_OVERRIDES:
        case BA::BTN_DICTIONARY:
        case BA::BTN_SYNC_PROGRESS:
          activityManager.dispatchButtonAction(action, pagesTurnedAhead);
          break;
        case BA::BTN_GO_HOME:
          activityManager.goHome();
          break;
        case BA::BTN_BACK:
          mappedInputManager.injectLogicalPress(B::Back);
          buttonEventManager.pushEventFront(
              {B::Back, ButtonEventManager::PressType::Short, millis(), /*bypassActionMapping=*/true});
          break;
        case BA::BTN_SLEEP:
          enterDeepSleep(/*fromTimeout=*/false, BootDiag::SleepTrigger::ButtonAction);
          // enterDeepSleep() never returns; report it anyway rather than relying
          // on that, so the caller stops processing.
          return false;
        case BA::BTN_FORCE_REFRESH:
        case BA::BTN_FORCE_FAST_REFRESH: {
          const auto mode = action == BA::BTN_FORCE_FAST_REFRESH ? HalDisplay::FAST_REFRESH : HalDisplay::HALF_REFRESH;
          // The activity ON TOP gets the first say: the readers re-render their current page,
          // which keeps its gray planes and never flushes the EPUB reader's pre-rendered next
          // page. This used to ask isReaderActivity(), which is also true under the reader's menu
          // and TOC -- the refresh went to the reader, which was not drawing, and did nothing.
          //
          // Everything else re-flushes the frame on the panel, put in the write buffer first:
          // displayBuffer() ends in a buffer swap, so it holds the frame from TWO refreshes ago, and
          // flushing it as it stood briefly showed the previous screen. Where the frame is not known
          // the write buffer goes out as it stands, as before, and the log says so.
          if (!activityManager.handleForcedRefresh(mode)) {
            RenderLock lock;
            renderer.syncWriteBufferFromDisplayed();
            renderer.displayBuffer(mode);
          }
          break;
        }
        case BA::BTN_OPEN_BOOKMARKS:
          activityManager.goToGlobalBookmarks();
          break;
        case BA::BTN_CONFIRM:
          mappedInputManager.injectLogicalPress(B::Confirm);
          buttonEventManager.pushEventFront(
              {B::Confirm, ButtonEventManager::PressType::Short, millis(), /*bypassActionMapping=*/true});
          break;
        case BA::BTN_IGNORE:
          // Explicit "do nothing": swallow the event so neither a global action nor the
          // activity's built-in behaviour fires. A press that produced a Long emits no
          // Short, so a long-press mapped to Ignore is fully inert — the release cannot
          // leak through as a page turn.
          break;
        default:
          break;
      }
      return true;
    };

    const bool confirmWaits =
        buttonEventManager.hasDoubleAction(B::Confirm) && !activityManager.currentKeepsConfirmGestures();
    mappedInputManager.setConfirmWaitsForGesture(confirmWaits);

    ButtonEventManager::ButtonEvent ev;
    ButtonEventManager::ButtonEvent defaultEvents[ButtonEventManager::MAX_QUEUED_EVENTS];
    int defaultCount = 0;
    const auto leaveToScreen = [&](const ButtonEventManager::ButtonEvent& event) {
      if (defaultCount < ButtonEventManager::MAX_QUEUED_EVENTS) defaultEvents[defaultCount++] = event;
    };
    const auto takeShortLeftToScreen = [&](const B button) {
      for (int i = 0; i < defaultCount; ++i) {
        const ButtonEventManager::ButtonEvent& left = defaultEvents[i];
        if (left.button != button || left.type != ButtonEventManager::PressType::Short || left.bypassActionMapping) {
          continue;
        }
        for (int j = i; j + 1 < defaultCount; ++j) defaultEvents[j] = defaultEvents[j + 1];
        --defaultCount;
        return true;
      }
      return false;
    };
    while (buttonEventManager.consumeEvent(ev)) {
      if (ev.bypassActionMapping) {
        leaveToScreen(ev);
        continue;
      }
      const uint8_t action = actionFor(ev);
      const bool keptByScreen = ev.button == B::Confirm && activityManager.currentKeepsConfirmGestures();
      if (keptByScreen || action == BA::BTN_DEFAULT ||
          (isReaderScopedAction(action) &&
           !activityManager.currentTakesButtonAction(static_cast<BA>(action), ev.button))) {
        leaveToScreen(ev);
        continue;
      }
      uint8_t pagesTurnedAhead = ev.shortWentAhead ? 1 : 0;
      if (pagesTurnedAhead > 0 && takeShortLeftToScreen(ev.button)) pagesTurnedAhead = 0;
      if (!runAction(static_cast<BA>(action), pagesTurnedAhead)) return;
    }

    for (int i = defaultCount - 1; i >= 0; --i) {
      ButtonEventManager::ButtonEvent& held = defaultEvents[i];
      if (confirmWaits && held.button == B::Confirm && !held.offeredToPolling) {
        mappedInputManager.injectLogicalPress(B::Confirm);
        held.offeredToPolling = true;
      }
      buttonEventManager.pushEventFront(held);
    }
  }

  const unsigned long activityStartTime = millis();
  activityManager.loop();
  const unsigned long activityDuration = millis() - activityStartTime;
  // Time spent inside the activity's loop() is work, not idle time. The OPDS browser downloads a book whole inside one
  // call, and turns DOWNLOADING (which holds off auto-sleep) only inside it, after the sleep check above: a download
  // longer than the sleep timeout put the device to sleep the moment it returned. Both clocks move, as the idle
  // governor below reads lastActivityTime and would light-sleep straight after the download. Both were stamped before
  // the call, so neither passes millis(). Ported from crosspoint-reader PR #4538 (John Stader, @jstader).
  lastActivityTime += activityDuration;
  sleepTimerStart += activityDuration;

  // After the activity's pass, so a pending CMD:IDLE sees what it queued.
  SerialTestApi::service();
  switch (SerialTestApi::takePowerRequest()) {
    case SerialTestApi::PowerRequest::None:
      break;
    case SerialTestApi::PowerRequest::Sleep:
      // The reply is already out; deep sleep ends the USB link, and only a button wakes the device.
      logSerial.flush();
      enterDeepSleep(/*fromTimeout=*/false, BootDiag::SleepTrigger::SerialCommand);
      return;
    case SerialTestApi::PowerRequest::Reboot:
      logSerial.flush();
      silentRestart();
      return;
  }

  const unsigned long loopDuration = millis() - loopStartTime;
  if (loopDuration > maxLoopDuration) {
    maxLoopDuration = loopDuration;
    if (maxLoopDuration > 50) {
      LOG_DBG("LOOP", "New max loop duration: %lu ms (activity: %lu ms)", maxLoopDuration, activityDuration);
    }
  }

  // Add delay at the end of the loop to prevent tight spinning
  // When an activity requests skip loop delay (e.g., webserver running), use yield() for faster response
  // Otherwise, use longer delay to save power
  if (activityManager.skipLoopDelay()) {
    powerManager.setPowerSaving(false);  // Make sure we're at full performance when skipLoopDelay is requested
    yield();                             // Give FreeRTOS a chance to run tasks, but return immediately
  } else {
    // Two-stage idle backoff, ported from crosspoint-reader PR #2525 (Brian Pugh /
    // @BrianPugh), which measured 9.68 mA -> 2.78 mA idle on an X3 with a PPK2.
    const unsigned long idleMs = millis() - lastActivityTime;
    // A still-held wake press is flushed before it reaches lastActivityTime, so the loop
    // reads as idle while the finger is down. Light sleep arms the power pin as a LEVEL
    // wake, which an already-LOW pin satisfies immediately: the chip would spin through
    // arm/sleep/reject/disarm every tick for as long as the user holds. Poll instead.
    if (idleMs >= HalPowerManager::IDLE_LIGHT_SLEEP_MS && !bootPowerReleasePending) {
      // Idle: light-sleep between polls instead of busy-delaying. Race-to-sleep —
      // run the brief wake windows at the normal clock, not LOW_POWER_FREQ. The
      // board's sleep-floor current is paid per millisecond regardless of CPU
      // speed, so finishing the per-wake work ~16x faster and returning to sleep
      // costs less charge than stretching the window at 10 MHz. The downclock
      // below only serves the pre-sleep 100 Hz polling phase. When lightSleep()
      // declines, the fallback delay() runs at the normal clock too — but that
      // only happens when USB (externally powered), WiFi, or a render Lock (full
      // speed wanted anyway) is active.
      powerManager.setPowerSaving(false);
      if (!powerManager.lightSleep(gpio)) {
        delay(10);  // declined (render Lock, WiFi, USB, mid-debounce): poll at 100 Hz
      }
    } else {
      // Response window after recent input: keep 100 Hz polling for snappy
      // interaction, but downclock once rapid-input bursts have settled — renders
      // re-raise the clock via HalPowerManager::Lock, so full speed only serves
      // loop bookkeeping here.
      if (idleMs >= HalPowerManager::IDLE_DOWNCLOCK_MS) {
        powerManager.setPowerSaving(true);
      }
      delay(10);
    }
  }
}
