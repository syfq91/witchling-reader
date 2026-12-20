#pragma once

#include <BoardConfig.h>

// Ask what the board CAN DO, not what it IS.
//
// Why this file exists (see docs/contributing/board-support.md,
// "Ask what the board can do"):
//
// `HalGPIO::deviceIsX3()` has ~38 call sites and is a stand-in for at least six
// unrelated questions — is there a hardware RTC, is there an IMU, is the battery
// read over I2C or ADC, does the panel need a half-refresh settle, how is USB
// presence detected, and where are the physical buttons. That works only while
// exactly two boards exist and every question happens to correlate.
//
// It breaks silently on a third board. On X4 Pro `deviceIsX3()` returns false,
// so every one of those questions takes the **X4** branch by default. The board
// does not fail loudly; it is subtly wrong in six places that each look like an
// unrelated bug. Widening `DeviceType` to {X3, X4, X4Pro, LilyGo} multiplies the
// conflation by four rather than removing it.
//
// So each predicate below answers ONE question, from the active board profile.
// Adding a board then means filling in a profile, not editing call sites.
//
// The call sites have moved over: board questions to the predicates here, panel
// questions to the SDK's display (GfxRenderer::fastRefreshNeedsHostFrame(),
// asyncRefreshHoldsFrameBuffer()), key placement to
// ButtonGeometry. Each answers as `deviceIsX3()` did on every shipped board.
//
// `deviceIsX3()` itself stays for the one question it IS: which C3 board this is.
// The dual X3+X4 binary's runtime detection in HalGPIO::begin() sets it, selects
// the SDK profile from it, and HalDisplay::begin() hands it to the panel driver.
// Nothing else should ask.
namespace HalCapabilities {

// --- Sensors -----------------------------------------------------------------

// A battery-backed real-time clock is present (X4 has none; falls back to ESP32 RTC).
inline bool hasHardwareRtc() { return false; }

inline BoardConfig::RtcType rtcType() { return BoardConfig::RtcType::None; }

// An IMU is present (X4 carries none).
inline bool hasTiltSensor() { return false; }

// --- Battery -----------------------------------------------------------------

// Charge comes from an I2C fuel gauge (X4 has none).
inline bool hasI2cFuelGauge() { return false; }

// Charge comes from an ADC pin (X4 reads ADC).
inline bool hasAdcBattery() { return true; }

// Any battery reading is available, by either route.
inline bool hasBatteryReading() { return true; }

// --- Power and USB -----------------------------------------------------------

// The power button closes a battery MOSFET that a latch pin then holds (the X4's
// GPIO13; PowerConfig::latch0GatesBattery). So being powered at all means the
// button was pressed, and driving the latch LOW is the battery power-off. The
// X4 Pro also carries a latch0, but it keeps a peripheral rail up, so it is not
// this; the X3 has no latch at all, and its GPIO13 is the SD rail enable.
inline bool hasButtonGatedBatteryLatch() {
  return BoardConfig::ACTIVE.power.latch0GatesBattery &&
         BoardConfig::ACTIVE.power.latch0 != BoardConfig::PIN_UNASSIGNED;
}

// USB presence has to come from the fuel gauge's charge current: the board has a
// BQ27220 to read, no charger IC that could report the input rail, and no pin
// that reads the cable. That is the X3. Its GPIO20 is the gauge's I2C data line,
// which reads HIGH from the bus pull-ups whatever the cable does; the profile
// used to list it as usbDetect anyway and now leaves usbDetect unassigned
// (Free-Ink edcc629), so both forms count as "no pin".
//
// The charger test is what keeps the T5S3 out. It has a BQ27220 and no usbDetect
// either, but its BQ25896 answers for the rail, and a cable inferred from charge
// current would close the serial-log gate on a full battery (main.cpp).
//
// Reading the gauge is an I2C transaction, so it is polled on a throttle rather
// than every loop like a pin.
constexpr bool usbPresenceFromFuelGauge(const BoardConfig::BoardProfile& p) {
  const bool noDetectPin = p.usbDetect == BoardConfig::PIN_UNASSIGNED || p.usbDetect == p.batteryGauge.i2cSda;
  return p.batteryGauge.gaugeAddr != 0 && p.batteryGauge.gaugeType == BoardConfig::GaugeType::Bq27220 &&
         p.batteryGauge.chargerAddr == 0 && noDetectPin;
}
inline bool usbPresenceFromFuelGauge() { return usbPresenceFromFuelGauge(BoardConfig::ACTIVE); }

// A charger IC reports whether power comes in (the Picco's SGM41562, the T5S3's BQ25896). On these boards it is the
// only thing that sees a wall charger: no detect pin, and a charger enumerates no USB host link.
inline bool chargerReportsInputPower() { return BoardConfig::ACTIVE.batteryGauge.chargerAddr != 0; }

// Pinned against the shipped profiles, so an SDK resync that changes any of the
// fields above fails the build here instead of silently turning the X3's
// charging indication and USB wake handling off.
static_assert(usbPresenceFromFuelGauge(BoardConfig::XTEINK_X3) &&
                  usbPresenceFromFuelGauge(BoardConfig::XTEINK_X3_UC8279),
              "X3: USB presence must come from the BQ27220");
static_assert(!usbPresenceFromFuelGauge(BoardConfig::XTEINK_X4) &&
                  !usbPresenceFromFuelGauge(BoardConfig::XTEINK_X4_PRO) &&
                  !usbPresenceFromFuelGauge(BoardConfig::LILYGO_T5S3),
              "only the X3 infers USB from the fuel gauge");

// --- Display -----------------------------------------------------------------

// Settle passes after a half refresh (UC8253 quirk, X4 does not need this).
inline bool panelNeedsHalfRefreshSettle() { return false; }

// The panel visibly fades in direct sunlight unless it is powered down between
// refreshes, so the "sunlight fading fix" is worth offering here.
//
// Recorded per board rather than derived: it is a property of the glass and the
// enclosure, not of the controller, and it is not something the firmware can
// probe. Mirrors SettingRequires::SunlightFadingPanel.
inline bool panelFadesInSunlight() { return BoardConfig::ACTIVE.panelFadesInSunlight; }

// --- Input / chrome ----------------------------------------------------------

// A touch panel is present (disabled for X4).
inline bool hasTouch() { return false; }

// The board's touch controller reports more than one contact.
inline bool hasMultiTouch() { return false; }

// The touch controller reports a capacitive Home key.
inline bool hasHomeKey() { return false; }

// Dedicated Back and Confirm buttons exist in hardware (always true on X4).
inline bool hasBackAndConfirmButtons() { return true; }

// The physical button topology.
inline BoardConfig::InputStyle inputStyle() { return BoardConfig::ACTIVE.inputStyle; }

// The front strip's Left and Right are touch targets on the panel rather than keys in the case, so
// they turn with the screen while the real keys stay Up and Down (Murphy).
inline bool frontStripIsVirtual() { return false; }

// True when the SD card is reached over SPI (always true on X4).
inline bool sdUsesSpi() { return true; }

// Whether the panel can start while the card mounts (HalDisplay::startBesideCard()): the card has its own SDMMC bus,
// and the boards that have one (X4 Pro, X4 Classic, Murphy, Picco) have two cores. Not the EEGO A4, although its two
// SPI buses are separate too: its GPIO6 powers the panel on some units and the card on others, and the card's mount is
// what finds out which (SDCardManager::begin()).
// By the build's own board, so the code is gone where the answer is no.
constexpr bool panelStartsBesideCard(const BoardConfig::BoardProfile& p = BoardConfig::DEFAULT_DEVICE) {
  return p.sdmmc.busWidth != 0;
}
static_assert(!panelStartsBesideCard(BoardConfig::EEGO_A4) && !panelStartsBesideCard(BoardConfig::LILYGO_T5S3) &&
                  !panelStartsBesideCard(BoardConfig::STICKY) && !panelStartsBesideCard(BoardConfig::XTEINK_X4) &&
                  !panelStartsBesideCard(BoardConfig::XTEINK_X3),
              "these boards share a bus or a power switch between panel and card");

// The MCU pin the ROM samples at reset to choose boot vs. download mode. Holding
// it LOW while the chip comes out of reset enters ROM download mode, so firmware
// never runs and no boot-time key combo on that pin can ever be observed.
#if defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32H2)
inline constexpr int8_t BOOT_MODE_STRAP_PIN = 9;
#else  // ESP32 / ESP32-S2 / ESP32-S3
inline constexpr int8_t BOOT_MODE_STRAP_PIN = 0;
#endif

// True when this board wires its Up key to that strapping pin, so a boot-time
// combo must use a different key. Always false on X4 (uses ADC ladder).
inline bool upKeyIsBootStrap() { return false; }

// Chrome scale factor for finger-sized targets. 1.0 on button boards.
inline float uiScale() { return 1.0f; }

// FAST ghosts badly enough on this panel that the UI cannot rely on each screen's own cleaning:
inline bool clearsGhostsOnEveryScreen() { return false; }

inline bool halfRefreshFlashesBlack() { return false; }
inline bool panelIdlesThroughControllerSleep() { return false; }
inline bool powersPanelOffWhenIdle() { return false; }
inline unsigned long panelIdlePowerOffAfterMs() { return 120000; }
inline bool halfRefreshIsGentle() { return false; }
inline bool panelRestsPoweredOff() { return false; }
inline bool hasFourDirectionKeys() { return false; }
inline const char* boardDisplayName() { return "Xteink X4"; }

struct ImageGray4Levels {
  uint8_t thresholds[3];
  uint8_t feedback[4];
};
inline constexpr ImageGray4Levels kUnmeasuredImageGray4 = {{30, 50, 140}, {0, 85, 170, 255}};
inline constexpr ImageGray4Levels kX4ImageGray4 = {{24, 68, 172}, {0, 36, 192, 255}};
inline ImageGray4Levels imageGray4Levels() {
  return BoardConfig::ACTIVE.displayController == BoardConfig::DisplayController::SSD1677 ? kX4ImageGray4
                                                                                           : kUnmeasuredImageGray4;
}

// The panel can show gray at all.
inline bool panelShowsGray() { return true; }

// Every S3 build: the secondary framebuffer is never given up...
inline bool keepsSecondaryBuffer() { return false; }

inline bool offersSyncSetupInReader() { return false; }
inline bool buildsInPsram() { return false; }

// True when an image decode can run through a refresh...
inline bool decodesThroughRefresh() { return false; }

// A new font on the reader bars' Layout tab waits for them to close; every other value there is laid out under them at
// once.
inline bool defersLiveFontChange() { return true; }

// A frontlight is present (none on X4).
inline bool hasFrontlight() { return false; }

// A frontlight on a board whose hardware RTC keeps the time of day through sleep (none on X4).
inline bool hasFrontlightAndRtc() { return false; }

inline bool restartsAfterWifiSession() { return true; }
inline bool defersUiLookChange() { return true; }
constexpr bool hasBleRadio() { return false; }

// The frontlight has a second (warm) channel.
inline bool hasColorTemperature() { return false; }

// Human-readable board name for the UI.
inline const char* boardDisplayName(BoardConfig::Board board) { return "X4"; }

}  // namespace HalCapabilities

#define BOARD_SUPPORT_OWNS_BUSES 0
