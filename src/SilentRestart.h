#pragma once

// ESP.restart() with an RTC_NOINIT flag that survives the reboot, so setup()
// skips the boot splash and routes straight to a destination. Used to clear
// heap fragmentation accumulated during a wifi session — WiFi/LWIP/netif
// teardown scatters long-lived allocations across the heap, leaving ~50KB of
// contiguous space unrecoverable without a reboot.

void restartKeepingFlashArea();

void silentRestart();            // home screen
void silentRestartToReader();    // currently-open EPUB (APP_STATE.openEpubPath)
void silentRestartToSettings();  // Settings screen

// True once enterDeepSleep() has committed to sleeping: every silentRestart*() then does nothing, and a Wi-Fi session
// end leaves the radio to the sleep path (wifi_session::end()).
bool deepSleepSupersedesRestart();

// One-shot guarded variant for heap-fragmentation recovery: allows only one
// restart attempt across consecutive silent boots until a non-silent boot
// clears the latch.
bool trySilentRestartToReaderForHeapRecovery();
// Whether trySilentRestartToReaderForHeapRecovery() would restart now. Changes nothing, so a
// caller asks it BEFORE giving up what only the restart gives back (the framebuffers): a refusal
// found after that left the reader with no display buffers for the rest of the session.
bool heapRecoveryRestartAvailable();
