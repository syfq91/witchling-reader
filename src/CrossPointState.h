#pragma once
#include <cstdint>
#include <iosfwd>
#include <string>

struct PendingBookmarkJumpState {
  bool active = false;
  std::string bookPath;     // source file path for disambiguation
  uint16_t spineIndex = 0;  // EPUB spine; ignored for TXT
  uint16_t pageNumber = 0;  // page within spine (EPUB) or global page (TXT)

  void clear() {
    active = false;
    bookPath.clear();
    spineIndex = 0;
    pageNumber = 0;
  }
};

#if SERIAL_TEST_API
// Where the next EPUB open should land, as a share of the book (the serial
// CMD:ACT:READER:<path>@<n>%). RAM only: unlike a bookmark jump it is acted on by the open that
// follows it at once, so there is nothing to survive a reboot for.
struct PendingPercentJumpState {
  bool active = false;
  std::string bookPath;
  uint8_t percent = 0;
};
#endif

class CrossPointState {
  // Static instance
  static CrossPointState instance;

 public:
  std::string openEpubPath;
  size_t lastSleepImage = SIZE_MAX;  // SIZE_MAX = unset sentinel
  uint8_t readerActivityLoadCount = 0;
  bool lastSleepFromReader = false;
  // How Recent Books shows its list: a CrossPointSettings::FILE_BROWSER_VIEW, chosen there from
  // Options > View. Its own, not Browse Files' (SETTINGS.fileBrowserView): changing one leaves the
  // other as it was. Details (list view) by default.
  uint8_t recentBooksView = 1;
  // When false, setup() skips the boot screen on wake (used by reader resume).
  bool showBootScreen = true;
  // The light drawer's Dark Mode switch while Scheduled runs it: the other polarity until the night hours next change
  // (DarkMode::NightFlip; epoch seconds, 0 = none).
  uint32_t darkModeFlipUntil = 0;
  bool darkModeFlipDark = false;
  // The packs the reader offered and was told no (HyphenationPacks, UiLanguagePacks), as two-letter codes back to back,
  // empty -- no heap -- when none: a hyphenation pack by its language, lower case ("de"), a CJK interface pack by its
  // interface language, upper case ("ZH"). They are not offered again; the Font Manager still has them.
  std::string hyphenationOffersDeclined;
  // The reading fonts a book's open offered and was told no (BookPackOffer), by their script, comma-separated, empty
  // when none: "Devanagari,JP". A book in the script is not asked again; the Font Manager still has them.
  std::string fontOffersDeclined;
  // The layout the emergency-mode notice was last shown for (FlashLayoutNotice::layoutMark(): the `spiffs` partition's
  // size in KB plus 1), 0 when never: shown once per layout, and again only for another one.
  uint32_t flashLayoutNoticeFor = 0;
  PendingBookmarkJumpState pendingBookmarkJump;
#if SERIAL_TEST_API
  PendingPercentJumpState pendingPercentJump;  // not saved; see the type
#endif
  ~CrossPointState() = default;

  // Get singleton instance
  static CrossPointState& getInstance() { return instance; }

  // Whether a save writes state-copy.json first (CrossPointState.cpp). Every save does but the wake's: those come
  // before the book opens, and the copy's lookup would hold the wake up (10 to 20 ms on an X3 with 250 books).
  enum class Copy : uint8_t { Write, Skip };
  bool saveToFile(Copy copy = Copy::Write) const;

  bool loadFromFile();
};

// Helper macro to access settings
#define APP_STATE CrossPointState::getInstance()
