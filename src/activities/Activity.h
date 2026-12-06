#pragma once
#include <HalBlePool.h>  // CP_BLE_FRAMEBUFFER_POOL
#include <Logging.h>

#include <cassert>
#include <memory>
#include <string>
#include <utility>

#include "ActivityManager.h"  // for using the ActivityManager singleton
#include "ActivityResult.h"
#include "ButtonEventManager.h"
#include "DarkMode.h"
#include "GfxRenderer.h"
#include "ListRowTap.h"
#include "MappedInputManager.h"
#include "RenderLock.h"
#include "SerialTestApi.h"  // SERIAL_TEST_API

// Activity::hasPendingScreenWork() is compiled where something asks it: the serial CMD:IDLE, and the C3's Bluetooth LE
// radio, whose pool is the secondary framebuffer ([ble_c3] in platformio.ini). A virtual is a slot in every activity's
// vtable, so builds with neither leave it out.
#if SERIAL_TEST_API || CP_BLE_FRAMEBUFFER_POOL
#define CP_SCREEN_WORK_QUERY 1
#else
#define CP_SCREEN_WORK_QUERY 0
#endif

class Activity {
  friend class ActivityManager;

 protected:
  std::string name;
  GfxRenderer& renderer;
  MappedInputManager& mappedInput;
  ButtonEventManager& buttonEvents;

  ActivityResultHandler resultHandler;
  ActivityResult result;
  ListRowTap::ActivationState listTapActivation;
  // A sheet over the screen it was opened from (the light drawer, a confirmation, Quick Overrides, the dictionary's
  // word select), set in its constructor. Opening one is not a refresh checkpoint, so it never pays an owed clean;
  // closing it returns to the screen below, which does (RefreshPolicy.h). A field, not a virtual like
  // overlaysScreenBelow(): it is needed on every board, where that one is compiled out with the touch layer and steers
  // only the touch gate.
  bool opensAsOverlay_ = false;

 private:
  // Set by ActivityManager when releaseBuriedState() dropped something: this activity can not be
  // drawn again, so the manager reboots to Settings rather than resume it.
  bool buriedStateReleased = false;

 public:
  enum class ListPageDirection : uint8_t { Back, Forward };

  explicit Activity(std::string name, GfxRenderer& renderer, MappedInputManager& mappedInput)
      : name(std::move(name)), renderer(renderer), mappedInput(mappedInput), buttonEvents(globalButtonEvents()) {}
  virtual ~Activity() = default;
  const std::string& getName() const { return name; }
  virtual void onEnter();
  virtual void onExit();
  virtual void loop() {}

  virtual void render(RenderLock&&) {}

  // If immediate is true, the update will be triggered immediately.
  // Otherwise, it will be deferred until the end of the current loop iteration.
  virtual void requestUpdate(bool immediate = false);

  // Request an immediate render and block until it completes.
  virtual void requestUpdateAndWait();

  // True when another render has already been queued while this one is still running.
  // See ActivityManager::isUpdateSuperseded() for the contract — advisory only, and
  // meant to be read from render() as late as possible.
  bool isUpdateSuperseded() const;

  virtual bool skipLoopDelay() { return false; }
  // preventAutoSleep() means "busy": it holds off the sleep timeout AND keeps the CPU at full
  // speed, because main.cpp treats it as user activity. keepAwake() is the idle counterpart:
  // the device must not time out to sleep, but nothing is running between events, so the idle
  // governor may still downclock and light-sleep (e.g. reader auto page turn, issue #293).
  virtual bool preventAutoSleep() { return false; }
  virtual bool keepAwake() { return false; }
  // True while the activity has handed the raw SD card to something outside the
  // firmware (USB Drive). The filesystem is unmounted for the duration, so both
  // main.cpp's loop and ActivityManager's stand down: no screenshots, no sleep,
  // no button shortcuts, no navigation. Such an activity leaves by rebooting,
  // never by transitioning — a transition would let filesystem users back in
  // while the host still owns the sectors.
  virtual bool requiresExclusiveStorageLoop() const { return false; }
  virtual bool isReaderActivity() const { return false; }
  bool opensAsOverlay() const { return opensAsOverlay_; }
  // The reader's page controls take the input while this screen is on top: the reader actions set on buttons and
  // gestures come here (ActivityManager::currentIsReaderActivity()). The EPUB reader answers false while its bars are
  // open over the page and it draws them itself: they take the keys and the touch, as a screen pushed over it would.
  virtual bool takesReaderControls() const { return isReaderActivity(); }
  // The panel's polarity this screen goes out in under Dark Mode (DarkMode::invertsOutput): inverted with the setting,
  // unless it shows a picture of its own or the frame already on screen. ActivityManager sets the panel from it before
  // the screen's onEnter() and at every render pass.
  virtual DarkMode::ScreenPolarity outputPolarity() const { return DarkMode::ScreenPolarity::FollowDarkMode; }
  // This screen's Left and Right buttons and left/right swipe zones mean the opposite of their labels (a right-to-left
  // book under Follow Book): main.cpp reverses the directional page actions configured on them. Asked of the top
  // activity only.
  virtual bool mirrorsLeftRight() const { return false; }
  // Draws book text (titles, authors, file names, chapter names) and only black and white: outside the reader, the
  // last book's font is open read-only behind the UI faces while it is current (syncUiBookFonts), so a script they lack
  // draws; and its passes draw first-sight glyphs in the lent secondary framebuffer (lendFramebufferForGlyphs).
  virtual bool drawsBookText() const { return false; }
  virtual bool usesWifi() const { return false; }

  // What a tap on the row at `index` should do, moving this screen's selection if it lands on a
  // new row. See ListRowTap.h for the rule; most implementations are one call to
  // ListRowTap::apply().
  //
  // `Selected` means the highlight moved; the dispatcher applies the user's tap preference and
  // either repaints or arms the row for a second tap. `Activate` means the tapped row was already
  // selected; it still requires a preceding tap in two-step mode because keyboard focus is not
  // touch confirmation. Activation synthesizes Confirm so a tap runs the SAME handler the button
  // does rather than a second copy that can drift.
  virtual ListRowTap::Result selectListRow(int /*index*/) { return ListRowTap::Result::Rejected; }

  // Handle a touch page gesture without translating it into a physical button. Activities whose
  // Left/Right buttons mean something other than list paging override this boundary.
  virtual bool pageList(ListPageDirection /*direction*/) { return false; }

  // Appends what a test script needs to know about this activity's state to `out`, as
  // space-separated key=value pairs, for the serial CMD:STATE. Called under the render lock.
  // Write each pair with SerialCommandGrammar::appendField(), which quotes a value with spaces.
  // Default: nothing beyond the activity's name, which the caller already writes.
  virtual void appendDebugState(std::string& /*out*/) const {}

#if CP_SCREEN_WORK_QUERY
  // For ActivityManager::busyReason(), which the serial CMD:IDLE and the C3's Bluetooth LE radio ask. Called from the
  // loop task WITHOUT the render lock, as hasPendingBackgroundWork() below; an activity that must lock to answer should
  // Try and report busy when it cannot.
  //
  // True while what is on screen is about to change without input: the reader's page still being
  // built, a page turn on its way to the panel. CMD:IDLE:SCREEN waits for it, and so does the radio before it takes the
  // secondary framebuffer back for its heap after a build (BleRadioPolicy::poolReady).
  virtual bool hasPendingScreenWork() { return false; }
#endif
#if SERIAL_TEST_API
  // For the serial CMD:IDLE (SerialTestApi).
  // True while work the screen does on its own is running or about to start: a look-ahead section
  // build, a cover decode. A full CMD:IDLE waits for it too. Not skipLoopDelay(): the transfer
  // screens hold that for their whole life.
  virtual bool hasPendingBackgroundWork() { return false; }
  // For the serial CMD:PAGE: hands the page on screen to SerialTestApi::sendPage() and returns nullptr, or returns
  // why it could not ("no page"; "busy" while it may still change on its own; "no memory" when sendPage() found no
  // block for its scratch). Called on the loop task under RenderLock(ExclusiveActivityAccess). Only the EPUB reader
  // has a page.
  virtual const char* sendPageOnScreen() { return "not in the reader"; }
#endif

  // Called while this activity is buried on the stack, before a download that needs the heap in
  // one piece (releaseMemoryForDownload()). Drop what the activity built only to draw itself, such
  // as row lists and labels; the object must stay valid to destroy. Return true if anything was
  // dropped: the activity can then not be shown again, so ActivityManager reboots to Settings
  // rather than resume it. Every caller of the release reboots on exit anyway; that is the net.
  virtual bool releaseBuriedState() { return false; }

  // Return true to suppress the minute-tick requestUpdate() from ActivityManager when nothing
  // status-bar-relevant has changed since the last render. Skipping avoids a no-op page render
  // followed by a no-diff e-ink refresh, which on X3 panels accumulates visible speckle.
  virtual bool shouldSkipPeriodicUpdate() const { return false; }

  // Called by ActivityManager when a globally-configured button action targets the
  // current activity. Override in reader activities to handle reader-specific actions.
  // Non-reader activities can ignore this (default is no-op).
  // `pagesTurnedAhead`: for the ten-page jumps, the pages the same press's Short already turned
  // (ButtonEventManager::shortGoesAheadOfDouble(): the Short does not wait for the Double); jump the
  // rest. 0 for every other action and every other press.
  virtual void onButtonAction(CrossPointSettings::BUTTON_ACTION, uint8_t /*pagesTurnedAhead*/) {}

  // Whether a reader-scoped `action` configured on `button` comes here through onButtonAction()
  // although this is not the reader. Off that screen the press normally falls through raw, so the
  // screen's own use of the button wins (see main.cpp) -- which leaves a button it has no use for
  // doing nothing. A paginated screen opened from the reader opts in for the page turns on such a
  // button, so a Power button set to turn pages turns its pages too.
  // Every Confirm press means something on this screen, so a double or long press stays with it
  // whatever action the button is bound to. Two quick presses on a key type a letter twice, and a
  // global Back bound there threw away the text in hand.
  virtual bool keepsConfirmGestures() const { return false; }
  virtual bool takesButtonAction(CrossPointSettings::BUTTON_ACTION, MappedInputManager::Button) const { return false; }
#if CP_TOUCH_UI
  // Every contact on this screen is its own: while it is on top the bound gestures (main.cpp, GestureEventManager) do
  // not run. For a screen whose controls follow a finger, where a drag along a slider would otherwise also be the swipe
  // a gesture is bound to, and a hold on a control in a corner the corner's action. Compiled out with the touch layer,
  // as overlaysScreenBelow() is.
  virtual bool keepsTouchContacts() const { return false; }
#endif

  // A manual force refresh (a button or gesture bound to Force Refresh) while this activity is on
  // top. Return true when the activity repaints itself in `mode`; false lets main.cpp re-flush the
  // displayed frame as it stands. Override when that frame is more than the B/W buffer -- an
  // anti-aliased or grayscale page, whose gray planes a raw flush would strip -- or when the write
  // buffer may hold something other than the screen, such as the reader's pre-rendered next page.
  // Ported from crosspoint-reader PR #2683 ("fix: restore antialiasing after manual refresh",
  // @thiagokokada): the hook and the raw-flush fallback are theirs; the mode parameter (for the
  // separate HALF and FAST actions) and the per-reader overrides are ours.
  virtual bool handleForcedRefresh(HalDisplay::RefreshMode /*mode*/) { return false; }

  // Start a new activity without destroying the current one
  // Note: requestUpdate() will be invoked automatically once resultHandler finishes
  //
  // Virtual because a suspended activity keeps whatever it was holding: the stack keeps this
  // object alive but stops calling loop(), so any background work it owns freezes in place
  // without releasing its resources. An activity that lends out a shared resource must hand it
  // back here — see EpubReaderActivity, whose look-ahead build borrows the display's secondary
  // framebuffer and silently degraded every refresh the child activity drew.
  virtual void startActivityForResult(std::unique_ptr<Activity>&& activity, ActivityResultHandler resultHandler);

  // Set the result to be passed back to the previous activity when this activity finishes
  void setResult(ActivityResult&& result);

  // Finish this activity and return to the previous one on the stack (if any)
  void finish();

  // Convenience method to facilitate API transition to ActivityManager
  // TODO: remove this in near future
  void onGoHome();
};
