#pragma once
#include <HalStorage.h>
#include <TextScale.h>

#include <cstdint>
#include <cstdio>
#include <iosfwd>
#include <string>
#include <vector>

#include "TouchUi.h"  // CP_TOUCH_UI
#include "components/themes/PanelMetrics.h"

namespace ButtonActionOptions {
struct Caps;
}

class CrossPointSettings {
 private:
  // Private constructor for singleton
  CrossPointSettings() = default;

  // Static instance
  static CrossPointSettings instance;

  void applyDeviceButtonDefaults();

 public:
  // Delete copy constructor and assignment
  CrossPointSettings(const CrossPointSettings&) = delete;
  CrossPointSettings& operator=(const CrossPointSettings&) = delete;

  enum SLEEP_SCREEN_MODE { DARK = 0, LIGHT = 1, CUSTOM = 2, COVER = 3, SLEEP_SCREEN_MODE_COUNT };
  enum SLEEP_SCREEN_COVER_MODE { FIT = 0, CROP = 1, SLEEP_SCREEN_COVER_MODE_COUNT };
  enum SLEEP_IMAGE_PICK_MODE { PICK_RANDOM = 0, PICK_SEQUENTIAL = 1, SLEEP_IMAGE_PICK_MODE_COUNT };
  enum SLEEP_SCREEN_COVER_FILTER {
    NO_FILTER = 0,
    BLACK_AND_WHITE = 1,
    INVERTED_BLACK_AND_WHITE = 2,
    // Greyscale like NO_FILTER, but stretches the image's own tonal range first.
    ADAPTIVE_TONE = 3,
    // Greyscale too, but levels via the histogram's own CDF rather than its endpoints.
    // Reaches bimodal images that ADAPTIVE_TONE leaves flat, at the cost of more dither
    // texture in smooth gradients -- see AdaptiveTone.h.
    EQUALIZE_TONE = 4,
    SLEEP_SCREEN_COVER_FILTER_COUNT
  };

  enum STATUS_BAR_PROGRESS_BAR { BOOK_PROGRESS = 0, HIDE_PROGRESS = 1, STATUS_BAR_PROGRESS_BAR_COUNT };
  enum STATUS_BAR_PROGRESS_BAR_THICKNESS {
    PROGRESS_BAR_THIN = 0,
    PROGRESS_BAR_NORMAL = 1,
    PROGRESS_BAR_THICK = 2,
    STATUS_BAR_PROGRESS_BAR_THICKNESS_COUNT
  };
  enum STATUS_BAR_TITLE { BOOK_TITLE = 0, CHAPTER_TITLE = 1, HIDE_TITLE = 2, STATUS_BAR_TITLE_COUNT };
  enum STATUS_BAR_POSITION { STATUS_BAR_TOP = 0, STATUS_BAR_BOTTOM = 1, STATUS_BAR_POSITION_COUNT };
  // Compatibility aliases
  using STATUS_BAR_ITEMS_POSITION = STATUS_BAR_POSITION;
  static constexpr uint8_t STATUS_BAR_ITEMS_TOP = STATUS_BAR_TOP;
  static constexpr uint8_t STATUS_BAR_ITEMS_BOTTOM = STATUS_BAR_BOTTOM;

  enum STATUS_BAR_SLOT_CONTENT {
    SLOT_HIDE = 0,
    SLOT_BATTERY = 1,
    SLOT_PAGE_COUNT = 2,
    SLOT_BOOK_PERCENTAGE = 3,
    SLOT_PAGE_AND_PERCENTAGE = 4,
    SLOT_CHAPTER_TITLE = 5,
    SLOT_BOOK_TITLE = 6,
    STATUS_BAR_SLOT_CONTENT_COUNT
  };

  enum ORIENTATION {
    PORTRAIT = 0,       // 480x800 logical coordinates (current default)
    LANDSCAPE_CW = 1,   // 800x480 logical coordinates, rotated 180° (swap top/bottom)
    INVERTED = 2,       // 480x800 logical coordinates, inverted
    LANDSCAPE_CCW = 3,  // 800x480 logical coordinates, native panel orientation
    ORIENTATION_COUNT
  };

  // Front button hardware identifiers (for remapping)
  enum FRONT_BUTTON_HARDWARE {
    FRONT_HW_BACK = 0,
    FRONT_HW_CONFIRM = 1,
    FRONT_HW_LEFT = 2,
    FRONT_HW_RIGHT = 3,
    FRONT_BUTTON_HARDWARE_COUNT
  };

  // Font family options (built-in fonts only; SD card fonts use sdFontFamilyName)
  enum FONT_FAMILY { SERIF = 0, NOTOSANS = 1, FONT_FAMILY_COUNT };
  static constexpr uint8_t BUILTIN_FONT_COUNT = FONT_FAMILY_COUNT;
  // Publisher Fonts: what of a book's embedded fonts the reader uses. Off and Body Text keep Stage A's stored 0/1;
  // the mode names follow crosspoint-reader PR #3934 (Justin Mitchell).
  enum PUBLISHER_FONTS {
    PUBLISHER_FONTS_OFF = 0,      // nothing from the book
    PUBLISHER_FONTS_BODY = 1,     // its body family as the book's font
    PUBLISHER_FONTS_ACCENTS = 2,  // the reader's font for the body, the book's other families where it uses them
    PUBLISHER_FONTS_ALL = 3,      // Body Text and Accents
    PUBLISHER_FONTS_COUNT
  };
  // Font size options, in ASCENDING PIXEL ORDER, which is also the order the settings UI shows
  // them in -- a row's option index IS its stored value everywhere (device selector, web API,
  // settings JSON), so the two cannot be allowed to disagree.
  //
  // These values are PERSISTED and they were NOT always in this order. PT_10 was appended as 4
  // and sat between PT_18 and nothing, so the picker read "Small Medium Large X-Large
  // Tiny". That was tolerable while the labels were adjectives; it is plainly broken once they
  // read "12pt 14pt 16pt 18pt 10pt". Rather than add an index-to-value indirection for the sake
  // of one misplaced entry, the values are renumbered and old files are migrated on load -- see
  // FONT_SIZE_ORDER_VERSION and remapLegacyFontSize().
  //
  // Named by POINT SIZE, not by adjective. The adjectives were never accurate -- "medium" was
  // whatever 14 pt happened to be -- they ran out at "extra large" and degenerated into XX_LARGE,
  // and the labels a reader sees have been point sizes since the UI stopped guessing at names.
  // Only the VALUES are persisted, never the identifiers, so the rename cost nothing.
  //
  // PT_20/22/24/26 have no faces of their own: they render the 18 pt master scaled (see
  // BUILTIN_FACE_MAX_POINTS and GfxRenderer::insertScaledFont). In every other respect they are
  // ordinary rungs -- selectable as the default size, available as a per-book override, and
  // cached separately because each carries its own font ID.
  enum FONT_SIZE {
    PT_10 = 0,
    PT_12 = 1,
    PT_14 = 2,
    PT_16 = 3,
    PT_18 = 4,
    PT_20 = 5,
    PT_22 = 6,
    PT_24 = 7,
    PT_26 = 8,
    FONT_SIZE_COUNT
  };

  /// Bumped when the meaning of a stored reader size changes. A settings or recent-books file
  /// stamped lower holds values in an older meaning and is converted as it loads.
  ///
  /// 1 = PT_10 moved from 4 to 0 and everything below it shifted up one, so the enum runs in
  ///     pixel order.
  /// 2 = the values are point sizes, not FONT_SIZE values. An SD family offers the sizes it was
  ///     built at (7 pt, 13 pt), which no fixed enum can name.
  static constexpr uint8_t FONT_SIZE_ORDER_VERSION = 2;
  /// The first stamp whose values are point sizes. A fixed 2, not FONT_SIZE_ORDER_VERSION: a later
  /// bump must not turn every version-2 file back into enum values.
  static constexpr uint8_t FIRST_POINT_SIZE_VERSION = 2;

  /// Reader sizes are stored as POINT SIZES: fontPointSize, txtFontPointSize and a book's
  /// fontSizeOverride. FONT_SIZE survives only as the built-in ladder, i.e. which faces exist.
  static constexpr uint8_t DEFAULT_FONT_POINT_SIZE = PanelMetrics::capped(14, 10);
  /// Bounds for a stored point size. A book's override is an int8_t with -1 for "follow the
  /// default", which caps it at 127. No .cpfont comes near that: the converter refuses a line
  /// height over 255 px, about 100 pt at 150 DPI. 1 is what SdCardFontRegistry::parseFilename()
  /// accepts.
  static constexpr uint8_t MIN_FONT_POINT_SIZE = 1;
  static constexpr uint8_t MAX_FONT_POINT_SIZE = 127;

  /// A persisted FONT_SIZE from a file stamped `fileVersion` (0 or 1), in the version-1 numbering.
  ///
  /// Out-of-range input is returned untouched rather than guessed at: it is either a
  /// hand-edited file or a value from a firmware newer than this one, and both are better left
  /// for the caller's own clamp to deal with.
  static constexpr uint8_t remapLegacyFontSize(const uint8_t stored, const uint8_t fileVersion) {
    if (fileVersion >= 1) return stored;
    // v0: PT_12=0 PT_14=1 PT_16=2 PT_18=3 PT_10=4. PT_20 did not exist.
    switch (stored) {
      case 0:
        return PT_12;
      case 1:
        return PT_14;
      case 2:
        return PT_16;
      case 3:
        return PT_18;
      case 4:
        return PT_10;
      default:
        return stored;
    }
  }

  /// A reader size read from a file stamped `fileVersion`, as a point size. Returns 0 when the
  /// stored value is unusable: absent (pass -1), out of range, or a FONT_SIZE no rung carries.
  ///
  /// The caller supplies the fallback because it differs: a setting falls back to
  /// DEFAULT_FONT_POINT_SIZE, a book's override to "follow the default".
  static constexpr uint8_t fontPointSizeFromStored(const int stored, const uint8_t fileVersion) {
    if (stored < 0 || stored > 255) return 0;
    const auto value = static_cast<uint8_t>(stored);
    if (fileVersion >= FIRST_POINT_SIZE_VERSION) {
      return value >= MIN_FONT_POINT_SIZE && value <= MAX_FONT_POINT_SIZE ? value : 0;
    }
    return fontSizePoints(remapLegacyFontSize(value, fileVersion));
  }

  /// The reader size ladder: every rung in ASCENDING PIXEL order, paired with the point size its
  /// faces are generated at.
  ///
  /// ONE table because there were four — this list, a copy in getTallerBuiltinReaderFontId(), the
  /// point-size map in SdCardFontSystem.cpp, and the pair of arrays in
  /// EpubReaderActivity::buildReaderFontSizeLadder(). Adding PT_20 meant updating all of them,
  /// and each failed differently and silently when missed: "one size bigger" would skip the new
  /// rung, SD fonts would load the wrong point size, the heading ladder would ignore it.
  ///
  /// FONT_SIZE values are frozen history: files stamped before FIRST_POINT_SIZE_VERSION stored them,
  /// and fontPointSizeFromStored() reads those files by these values. Never renumber or insert a
  /// rung in the middle -- an old file's "1" would then name a different size.
  ///
  /// Adding a size at the TOP is: append a rung here, add the case to getBuiltinReaderFontId(), and
  /// add it to SYNTH_FONT_SIZES in lib/EpdFont/scripts/font-sizes.sh for its font ID. main.cpp
  /// registers every rung above BUILTIN_FACE_MAX_POINTS as the master scaled, so it needs nothing.
  struct ReaderFontRung {
    FONT_SIZE size;
    uint8_t points;  ///< the point size it renders at
  };
  static constexpr ReaderFontRung FONT_SIZE_RUNGS[] = {
      {PT_10, 10}, {PT_12, 12}, {PT_14, 14}, {PT_16, 16}, {PT_18, 18},
      {PT_20, 20}, {PT_22, 22}, {PT_24, 24}, {PT_26, 26},
  };
  static constexpr int FONT_SIZE_RUNG_COUNT = static_cast<int>(sizeof(FONT_SIZE_RUNGS) / sizeof(FONT_SIZE_RUNGS[0]));

  /// The largest rung with faces of its own (font-sizes.sh's SYNTH_FONT_MASTER, which must agree).
  /// Every rung above it has none and draws this size's faces enlarged, at builtinFaceScale(), so
  /// its faces are the master. 20 pt had faces until they were dropped for the flash they took.
  static constexpr uint8_t BUILTIN_FACE_MAX_POINTS = 18;

  /// The scale a built-in rung draws its faces at: exactly 1 for a rung with faces of its own, its
  /// size over the master's above that -- 20 pt is the 18 pt faces at x1.11.
  static constexpr TextScale builtinFaceScale(const uint8_t points) {
    return points > BUILTIN_FACE_MAX_POINTS ? TextScale::ratio(points, BUILTIN_FACE_MAX_POINTS) : TextScale();
  }

  /// The point size a FONT_SIZE renders at, or 0 if it names no rung.
  static constexpr uint8_t fontSizePoints(const uint8_t size) {
    for (const ReaderFontRung& r : FONT_SIZE_RUNGS) {
      if (r.size == size) return r.points;
    }
    return 0;
  }
  /// Every FONT_SIZE value must name exactly one rung. The settings UI indexes its label list by
  /// enum VALUE, so a value with no rung would render as a blank, selectable row.
  static constexpr bool ladderCoversEveryFontSize() {
    for (int v = 0; v < FONT_SIZE_COUNT; ++v) {
      if (fontSizePoints(static_cast<uint8_t>(v)) == 0) return false;
    }
    return true;
  }

  /// The built-in rung that draws `pt`: the closest one, ties to the smaller. Built-in faces exist
  /// only on the ladder, so a size chosen under an SD family is drawn with the nearest of them.
  /// Must agree with ReaderSizeList::builtin().snap(), which is what the settings row shows.
  static constexpr FONT_SIZE builtinRungForPoints(const uint8_t pt) {
    FONT_SIZE best = FONT_SIZE_RUNGS[0].size;
    int bestDiff = 256;
    for (const ReaderFontRung& r : FONT_SIZE_RUNGS) {
      const int diff = r.points > pt ? r.points - pt : pt - r.points;
      if (diff < bestDiff) {
        best = r.size;
        bestDiff = diff;
      }
    }
    return best;
  }

  // Stored by number, in LineSpacingStep's order (Epub/LineSpacing.h): a percentage of Normal, then FROM_BOOK, Book's
  // style. Renumbered at LINE_SPACING_ORDER_VERSION 1 and 2; older files are converted as they load.
  enum LINE_COMPRESSION {
    LINE_SPACING_80 = 0,
    LINE_SPACING_85 = 1,
    LINE_SPACING_90 = 2,
    LINE_SPACING_95 = 3,
    LINE_SPACING_100 = 4,
    LINE_SPACING_110 = 5,
    LINE_SPACING_120 = 6,
    LINE_SPACING_130 = 7,
    LINE_SPACING_145 = 8,
    LINE_SPACING_160 = 9,
    LINE_SPACING_175 = 10,
    FROM_BOOK = 11,
    LINE_COMPRESSION_COUNT
  };
  // Stored by number, in ParagraphIndent's order (Epub/ParagraphIndent.h): none, four sizes in ems, then Book's style.
  enum PARAGRAPH_INDENT {
    PARAGRAPH_INDENT_NONE = 0,
    PARAGRAPH_INDENT_HALF_EM = 1,
    PARAGRAPH_INDENT_ONE_EM = 2,
    PARAGRAPH_INDENT_ONE_AND_HALF_EM = 3,
    PARAGRAPH_INDENT_TWO_EM = 4,
    PARAGRAPH_INDENT_FROM_BOOK = 5,
    PARAGRAPH_INDENT_COUNT
  };
  // Stored by number, in VerticalText's order (Epub/FlowContext.h).
  enum VERTICAL_TEXT { VERTICAL_TEXT_AUTOMATIC = 0, VERTICAL_TEXT_ON = 1, VERTICAL_TEXT_OFF = 2, VERTICAL_TEXT_COUNT };
  // Whether a vertical book's page-turn buttons follow its page progression or keep their usual sides.
  enum PAGE_TURN_BUTTONS { PAGE_TURN_FOLLOW_BOOK = 0, PAGE_TURN_FIXED = 1, PAGE_TURN_BUTTONS_COUNT };
  enum PARAGRAPH_ALIGNMENT {
    JUSTIFIED = 0,
    LEFT_ALIGN = 1,
    CENTER_ALIGN = 2,
    RIGHT_ALIGN = 3,
    BOOK_STYLE = 4,
    PARAGRAPH_ALIGNMENT_COUNT
  };

  // Hide battery percentage
  enum HIDE_BATTERY_PERCENTAGE { HIDE_NEVER = 0, HIDE_READER = 1, HIDE_ALWAYS = 2, HIDE_BATTERY_PERCENTAGE_COUNT };

  // Size of the menu/chrome text. Kept for UiFontLadder / layout compatibility, defaulting to Normal.
  enum UI_FONT_SIZE { UI_FONT_SIZE_DEFAULT = 0, UI_FONT_SIZE_COUNT };

  // Image rendering in EPUB reader. Stored by number: a new value goes last. IMAGES_DISPLAY_BW lays images out as
  // IMAGES_DISPLAY does and draws them in black and white, with no gray pass (activities/reader/ReaderImageMode.h).
  enum IMAGE_RENDERING {
    IMAGES_DISPLAY = 0,
    IMAGES_PLACEHOLDER = 1,
    IMAGES_SUPPRESS = 2,
    IMAGES_DISPLAY_BW = 3,
    IMAGE_RENDERING_COUNT
  };

  // Text Anti-Aliasing (activities/settings/TextAntiAliasingOption.h). Stored by number: a new value goes last. Off and
  // Fast keep the 0 and 1 of the switch the setting was, so an install that had it on gets Fast, the default. Fast puts
  // a text page and its grey up in one refresh where the panel can (one grey level), Two-Pass shows the page and then
  // its grey (two levels); on any other panel both are the board's anti-aliasing.
  enum TEXT_ANTI_ALIASING { TEXT_AA_OFF = 0, TEXT_AA_FAST = 1, TEXT_AA_TWO_PASS = 2, TEXT_AA_COUNT };

  // File browser sort mode (per-session, not persisted)
  enum FILE_SORT_MODE { SORT_BY_NAME = 0, SORT_BY_DATE = 1, SORT_BY_SIZE = 2, SORT_BY_TYPE = 3, FILE_SORT_MODE_COUNT };

  // File browser sort direction (per-session, not persisted)
  enum FILE_SORT_DIRECTION { SORT_ASCENDING = 0, SORT_DESCENDING = 1, FILE_SORT_DIRECTION_COUNT };

  // How Browse Files shows a book: its filename; its title, author, series and progress; or its
  // cover in a grid.
  enum FILE_BROWSER_VIEW {
    BROWSER_VIEW_FILES = 0,
    BROWSER_VIEW_DETAILS = 1,
    BROWSER_VIEW_COVERS = 2,
    FILE_BROWSER_VIEW_COUNT
  };

  // Action mapped to each tilt gesture direction.
  enum TILT_GESTURE_ACTION {
    TILT_ACT_NONE = 0,
    TILT_ACT_NEXT_PAGE = 1,
    TILT_ACT_PREV_PAGE = 2,
    TILT_GESTURE_ACTION_COUNT
  };

  // The tilt that turns pages: a twist about the text's vertical axis (right edge away or toward), or a flip about
  // its horizontal one (top edge away or toward). TiltRate::Axis in the same order.
  enum TILT_AXIS { TILT_AXIS_SIDEWAYS = 0, TILT_AXIS_FORWARD_BACK = 1, TILT_AXIS_COUNT };

  // Text darkness for AA glyph rendering (forwarded to GfxRenderer::setTextDarkness)
  enum TEXT_DARKNESS {
    DARKNESS_NORMAL = 0,      // true 4-level AA
    DARKNESS_DARK = 1,        // historical default — bolder dark-gray AA
    DARKNESS_EXTRA_DARK = 2,  // both AA shades pushed to darkest gray state
    DARKNESS_MAXIMUM = 3,     // skip grayscale passes — AA pixels stay solid black from BW pass
    // Lighter than NORMAL: both AA shades take the LIGHT tone instead of their
    // own. Appended rather than placed at 0, where it belongs on a darkness
    // scale, because this value is PERSISTED — inserting would silently turn
    // every saved DARKNESS_DARK into DARKNESS_NORMAL and so on down the list.
    // The menu therefore reads Normal, Dark, Extra Dark, Maximum, Lighter.
    DARKNESS_LIGHT = 4,
    TEXT_DARKNESS_COUNT
  };
#ifdef ENABLE_IMAGE_DITHERING_EXTENSION
  enum IMAGE_DITHERING {
    IMAGE_DITHER_BAYER = 0,
    IMAGE_DITHER_ATKINSON = 1,
    IMAGE_DITHER_DIFFUSED_BAYER = 2,
    IMAGE_DITHERING_COUNT
  };
#else
  enum IMAGE_DITHERING { IMAGE_DITHER_BAYER = 0, IMAGE_DITHERING_COUNT };
#endif

  // Sleep screen settings
  uint8_t sleepScreen = DARK;
  // Sleep screen cover mode settings
  uint8_t sleepScreenCoverMode = FIT;
  // Sleep screen cover filter
  uint8_t sleepScreenCoverFilter = NO_FILTER;
  // Sleep image pick mode (random vs sequential walk-through)
  uint8_t sleepImagePickMode = PICK_RANDOM;
  // Status bar settings
  uint8_t showStatusBar = 1;
  uint8_t statusBarPosition = STATUS_BAR_BOTTOM;
  uint8_t statusBarLeft = SLOT_BOOK_PERCENTAGE;
  uint8_t statusBarMiddle = SLOT_CHAPTER_TITLE;
  uint8_t statusBarRight = SLOT_PAGE_COUNT;
  uint8_t statusBarProgressBar = BOOK_PROGRESS;
  // Printed ("physical") page number from the book's page-list. Drawn in parentheses to the left of
  // the device page counter when both share a location; otherwise on its own. Default on.
  uint8_t statusBarPrintedPage = 1;
  // Text rendering settings
  uint8_t extraParagraphSpacing = 1;
  // A body paragraph's first-line indent: Book's Style (the book's, one em where it sets none and extra paragraph
  // spacing is off), or a size the reader chose. See ParagraphIndent.h.
  uint8_t paragraphIndent = PARAGRAPH_INDENT_FROM_BOOK;
  // The interval Auto Turn last ran at, in seconds: where its picker opens. The reader starts it from the menu.
  uint8_t autoTurnSeconds = 30;
#if defined(FREEINK_DEVICE_MURPHY) && FREEINK_DEVICE_MURPHY && !FREEINK_MURPHY_GRAY
  uint8_t textAntiAliasing = TEXT_AA_OFF;  // the panel has no gray: the pass would only cost time
#else
  uint8_t textAntiAliasing = TEXT_AA_FAST;
#endif
  // Text darkness (0 = normal, 1 = dark, 2 = extra dark). Default 1 preserves
  // historical AA rendering (both grayscale shades drawn in the MSB pass).
  uint8_t textDarkness = DARKNESS_DARK;
  // EPUB reading orientation settings
  // 0 = portrait (default), 1 = landscape clockwise, 2 = inverted, 3 = landscape counter-clockwise
  uint8_t orientation = PORTRAIT;
  // Front button remap (logical -> hardware)
  // Used by MappedInputManager to translate logical buttons into physical front buttons.
  uint8_t frontButtonBack = FRONT_HW_BACK;
  uint8_t frontButtonConfirm = FRONT_HW_CONFIRM;
  uint8_t frontButtonLeft = FRONT_HW_LEFT;
  uint8_t frontButtonRight = FRONT_HW_RIGHT;
  // Reader font settings (EPUB)
  uint8_t fontFamily = SERIF;
  // SD card font family name (empty = use built-in fontFamily)
  char sdFontFamilyName[32] = "";
  // Folder name under /dictionaries (or /.dictionaries) of the StarDict
  // dictionary used for word lookup; empty means no dictionary is selected.
  // A folder NAME, not a path: DictionaryRegistry::resolveBasePath rejects
  // separators and dot prefixes so a hand-edited value cannot escape the roots.
  char dictionaryName[32] = "";
  // Point size of the EPUB reader font, persisted as "fontSize". Shown and drawn snapped to the
  // sizes the active family offers (ReaderSizeList), never rewritten to them.
  uint8_t fontPointSize = DEFAULT_FONT_POINT_SIZE;
  uint8_t lineSpacing = LINE_SPACING_100;
  uint8_t verticalText = VERTICAL_TEXT_AUTOMATIC;
  uint8_t pageTurnButtons = PAGE_TURN_FOLLOW_BOOK;
  uint8_t paragraphAlignment = JUSTIFIED;
  // Auto-sleep timeout in minutes (0 = never sleep, 1-60).
  uint8_t sleepTimeoutMinutes = 10;
  // Full-refresh frequency in pages (0 = never full-refresh, 1-60).
#if defined(FREEINK_DEVICE_MURPHY) && FREEINK_DEVICE_MURPHY
  uint8_t refreshFrequencyPages = 5;
#else
  uint8_t refreshFrequencyPages = 15;
#endif
  // Perform a half refresh on the page immediately following an EPUB page that displayed images.
  uint8_t halfRefreshAfterImagePage = 1;
  // A 240 px column leaves wide gaps without it.
  uint8_t hyphenationEnabled = PanelMetrics::COMPACT ? 1 : 0;
  // Widow and orphan control: a page ends early rather than leave a paragraph's first or last line alone on it.
  // Off, every page fills (#579: on a page of ten lines the rule could leave two empty). Disabled.
  uint8_t widowOrphanControl = 0;
  // Snap near-body font sizes (within ±10% of the body size) to plain body text, so publisher
  // sizing renders native — both inline wrappers like <span style="font-size:0.92em"> around whole
  // paragraphs and a size stated on the block itself (p.body { font-size: 1.1em }). Default on.
  uint8_t fontSizeNormalization = 1;

  // The reader's margins, in pixels on top of the panel's viewable insets (ReaderUtils::addReaderMargins): Top &
  // Bottom, never less than the status bar there, and Left & Right. One "screenMargin" for all four sides before; a
  // file with only that key gives it to both (screenMarginFromStored).
  static constexpr uint8_t SCREEN_MARGIN_MIN = 5;
  static constexpr uint8_t SCREEN_MARGIN_MAX = 40;
  static constexpr uint8_t SCREEN_MARGIN_STEP = 5;
  static constexpr uint8_t DEFAULT_SCREEN_MARGIN = 5;
  uint8_t screenMarginVertical = DEFAULT_SCREEN_MARGIN;
  uint8_t screenMarginHorizontal = DEFAULT_SCREEN_MARGIN;
  /// A reader margin read from a settings file: its own key's value (`stored`, -1 when the file has none), else the one
  /// margin of a file from before the two (`legacy`, -1 when absent), else the default. Clamped to the rows' range, as
  /// the settings loop clamps a value row.
  static constexpr uint8_t screenMarginFromStored(const int stored, const int legacy) {
    const int value = stored >= 0 ? stored : legacy >= 0 ? legacy : DEFAULT_SCREEN_MARGIN;
    return static_cast<uint8_t>(value < SCREEN_MARGIN_MIN   ? SCREEN_MARGIN_MIN
                                : value > SCREEN_MARGIN_MAX ? SCREEN_MARGIN_MAX
                                                            : value);
  }

  // Extra clearance from the panel edge, on TOP of the board profile's own viewableInsets --
  // see GfxRenderer::setViewablePaddingProvider. The profile says where the case covers the
  // glass; this says how much further in the reader wants content to sit, because on some
  // boards (the T5 S3) the plastic cover comes near enough to the live pixels that text at the
  // profile inset is hard to read.
  //
  // 0 = Narrow, i.e. exactly what the board declares and what every device did before this
  // existed, so the default changes nothing anywhere.
  enum EDGE_MARGIN : uint8_t { EDGE_MARGIN_NARROW = 0, EDGE_MARGIN_MEDIUM, EDGE_MARGIN_LARGE };
  uint8_t edgeMargin = EDGE_MARGIN_NARROW;
  static constexpr int EDGE_MARGIN_STEP_PX = 5;
  // Pixels to inset each edge by. Clamped against a corrupt settings file rather than trusted:
  // this reaches a renderer that has no other opinion about it.
  int getEdgeMarginPadding() const {
    const uint8_t step = edgeMargin <= EDGE_MARGIN_LARGE ? edgeMargin : static_cast<uint8_t>(EDGE_MARGIN_NARROW);
    return step * EDGE_MARGIN_STEP_PX;
  }
  // OPDS download destination folder ("" = SD root). Global; edited from the
  // OPDS server list. Persisted via a category-less SettingInfo::String in
  // SettingsList.h, so it stays out of the on-device Settings screen.
  char opdsDownloadFolder[64] = "";
  // On-disk filename format for OPDS downloads (0=Author-Title default, 1=Title-Author,
  // 2=Title). See OpdsFilenameFormat. Persisted via a category-less SettingInfo::Enum,
  // edited from the OPDS server list; hidden from the on-device Settings screen.
  uint8_t opdsFilenameFormat = 0;
  // Hide battery percentage
  uint8_t hideBatteryPercentage = HIDE_NEVER;
  // NOT a preference: the measured cost of a FAST refresh on this panel, carried across boots so
  // the first decision after a reboot is as good as the last one before it. Written from
  // HalDisplay's measurement, never from the UI, and absent from the JSON settings file for that
  // reason. 0 means not yet measured.
  uint16_t measuredFastRefreshMs = 0;
  // Menu/chrome text size (UI_FONT_SIZE)
  uint8_t uiFontSize = UI_FONT_SIZE_DEFAULT;
  // Dark Mode: every screen but the sleep screens and the image viewer white on black. A DarkMode::Setting: off, on,
  // or Scheduled, from darkModeFrom to darkModeUntil (half-hour slots of the day, DarkMode::SLOT_MINUTES). See
  // DarkMode.h; what the screens follow now is DarkModeNow::isDark().
  uint8_t darkMode = 0;
  uint8_t darkModeFrom = 44;   // 22:00
  uint8_t darkModeUntil = 14;  // 07:00
  // Sunlight fading compensation
  uint8_t fadingFix = 0;

  // Use book's embedded CSS styles for EPUB rendering (1 = enabled, 0 = disabled)
  uint8_t embeddedStyle = 1;
  // Publisher Fonts (PUBLISHER_FONTS; BookFonts). Off by default: opening a book in its own font installs its family
  // into the single glyph store, and so does the next book.
  uint8_t publisherFonts = PUBLISHER_FONTS_OFF;
  // Show hidden files/directories (starting with '.') in the file browser (0 = hidden, 1 = show)
  uint8_t showHiddenFiles = 0;
  // Show file extensions in the file browser (0 = hidden, 1 = show)
  uint8_t showFileExtensions = 0;
  // Browse Files view (FILE_BROWSER_VIEW). Not All Files or the pickers, which list files.
  uint8_t fileBrowserView = BROWSER_VIEW_FILES;
  // Image rendering mode in EPUB reader
  uint8_t imageRendering = IMAGES_DISPLAY;
  // Show a placeholder for large images (>800×600 source pixels) instead of decoding immediately.
  // The user can press OK on the placeholder page to decode the image on demand.
  uint8_t largeImagePlaceholder = 1;
  // Tilt page turns (boards with an IMU: X3, Picco).
  uint8_t tiltPageTurn = 0;
  uint8_t tiltAxis = TILT_AXIS_SIDEWAYS;
  // Action for a tilt to the right (Sideways) or forward (ForwardBack): that edge of the text moves away.
  uint8_t tiltPositiveAction = TILT_ACT_NEXT_PAGE;
  // Action for a tilt to the left or back.
  uint8_t tiltNegativeAction = TILT_ACT_PREV_PAGE;
  // The reader turns to the way the device is held (boards with an IMU).
  uint8_t autoRotate = 0;

  // Tracks button-action enum ordering and board-specific keymap defaults.
  // 1: BTN_BACK inserted before the board-gated block. Older settings keep
  //    explicit custom actions, while old built-in Confirm double/long entries
  //    inherit Murphy's Back/Sleep defaults.
  // 2: BTN_READER_BARS inserted after BTN_BACK.
  // 3: BTN_CONFIRM inserted after BTN_READER_BARS. A stored built-in short Power takes the board's
  //    default, Confirm on a board with no Back or Home key (BOOX Picco), in place of nothing.
  static constexpr uint8_t BUTTON_ACTIONS_VERSION = 3;

  // Enable synthetic TOC fallback for malformed/sparse TOC books (enabled by default; removed from settings)
  uint8_t syntheticTocFallback = 1;
  // Expand semantic EPUB footnote references with a short inline preview. Disabled by default; removed from settings.
  uint8_t inlineFootnotePreviews = 0;
  // Move finished book to /COMPLETED when the end-of-book screen action is selected.
  uint8_t moveFinishedBooksToCompleted = 0;
  // Remove finished book from Recent Books when the end-of-book screen action is selected.
  uint8_t removeFinishedBooksFromRecents = 0;
  // Keyboard layouts the language key cycles through: bit i enables keyboard_layouts::ALL[i]
  // (see activities/util/KeyboardLayoutSet.h). 0 means "not configured" -- the UI language's
  // layout plus English -- so a reader who never opens the screen follows the UI language.
  uint16_t keyboardLayouts = 0;
  // Which entries sit on the home screen (1) rather than behind its "More" entry (0). An entry
  // with nothing behind it (no bookmarks) shows in neither place.
  // Settings has no switch: it is where these are turned back on. See HomeMenu.cpp.
  uint8_t showBrowseFilesOnHome = 1;
  uint8_t showRecentBooksOnHome = 1;
  uint8_t showBookmarksOnHome = 1;
  uint8_t showFileTransferOnHome = 1;
  // Accept any TLS certificate on https requests (1 = skip validation).
  //
  // For self-hosted servers with a private CA or a self-signed certificate —
  // an OPDS catalog or a local KOReader sync server — where the alternative is
  // that the device simply cannot reach them. It disables authentication of the
  // peer for every https call the firmware makes, so credentials sent to such a
  // server are only as safe as the network path. OTA is deliberately exempt:
  // firmware is executed, so it stays verified whatever this is set to.
  uint8_t skipHttpsValidation = 1;

  // Configurable actions for short / double / long press on each logical button.
  //
  // BTN_DEFAULT means "do the activity's natural behaviour for this button" — it
  // is context-sensitive on purpose (e.g. Confirm-short opens the reader menu but
  // selects an entry in a list), which is why it can't be replaced by baking a
  // fixed action into the defaults. BTN_IGNORE is the opposite: explicitly do
  // nothing and suppress the built-in behaviour for that press.
  //
  // settings.json stores these by name (ButtonActionNames.h), so a new value can go anywhere, given a name there and
  // a line in ButtonActionOptions.h (its label and what the board needs for it).
  enum BUTTON_ACTION {
    BTN_DEFAULT = 0,
    BTN_PAGE_FORWARD,
    BTN_PAGE_BACK,
    BTN_PAGE_FORWARD_10,
    BTN_PAGE_BACK_10,
    BTN_GO_HOME,
    BTN_SLEEP,
    BTN_FORCE_REFRESH,
    BTN_FORCE_FAST_REFRESH,
    BTN_OPEN_TOC,
    BTN_OPEN_BOOKMARKS,
    BTN_STAR_PAGE,
    BTN_FOOTNOTES,
    BTN_NEXT_SECTION,
    BTN_PREV_SECTION,
    BTN_EXIT_READER,
    BTN_READER_MENU,
    BTN_UNUSED_BIONIC_READING,
    BTN_CYCLE_FONT_SIZE,
    BTN_CYCLE_ORIENTATION,
    BTN_QUICK_OVERRIDES,
    BTN_IGNORE,
    BTN_DICTIONARY,
    BTN_SYNC_PROGRESS,
    BTN_BACK,
    // Open the reader bars, as a short Confirm in a book does: for a second way in (a double
    // press, a gesture) or a board whose Confirm sits awkwardly. A reader without bars (XTC, TXT)
    // opens what its Confirm opens.
    BTN_READER_BARS,
    // Send a normal Confirm press to the current activity, as BTN_BACK sends Back. On a board with no
    // Back or Home key (BOOX Picco) a short press of Power carries it by default.
    BTN_CONFIRM,
    BTN_TOGGLE_DARK_MODE,
    BTN_AUTO_PAGE_TURN,
    BTN_SCREENSHOT,
    BTN_TOGGLE_TOUCH_LOCK,
    // --- Board-gated actions MUST stay at the end of this enum ---------------
    BTN_LIGHT_TOGGLE,
    BTN_LIGHT_BRIGHTER,
    BTN_LIGHT_DIMMER,
    BTN_LIGHT_WARMER,
    BTN_LIGHT_COOLER,
    // Bluetooth Remote on or off (bleRemote), on a board with a BLE radio. Global. Switching on with no remote saved
    // opens the Bluetooth Remote screen on its search (ActivityManager::openBleRemote).
    BTN_TOGGLE_BLE_REMOTE,
    BUTTON_ACTION_COUNT
  };

  // Short-press actions (default: built-in)
  uint8_t btnShortBack = BTN_DEFAULT;
  uint8_t btnShortConfirm = BTN_DEFAULT;
  uint8_t btnShortLeft = BTN_DEFAULT;
  uint8_t btnShortRight = BTN_DEFAULT;
  uint8_t btnShortPageBack = BTN_DEFAULT;
  uint8_t btnShortPageForward = BTN_DEFAULT;
  uint8_t btnShortPower = BTN_DEFAULT;

  // Double-press actions (default: BTN_DEFAULT = disabled, no disambiguation wait)
  uint8_t btnDoubleBack = BTN_DEFAULT;
  uint8_t btnDoubleConfirm = BTN_DEFAULT;
  uint8_t btnDoubleLeft = BTN_PAGE_BACK_10;
  uint8_t btnDoubleRight = BTN_PAGE_FORWARD_10;
  uint8_t btnDoublePageBack = BTN_DEFAULT;
  uint8_t btnDoublePageForward = BTN_DEFAULT;
  uint8_t btnDoublePower = BTN_DEFAULT;

  // Long-press actions (default: built-in)
  uint8_t btnLongBack = BTN_DEFAULT;
  uint8_t btnLongConfirm = BTN_DEFAULT;
  uint8_t btnLongLeft = BTN_PREV_SECTION;
  uint8_t btnLongRight = BTN_NEXT_SECTION;
  uint8_t btnLongPageBack = BTN_DEFAULT;
  uint8_t btnLongPageForward = BTN_DEFAULT;
  uint8_t btnLongPower = BTN_DEFAULT;

  ~CrossPointSettings() = default;

  // Get singleton instance
  static CrossPointSettings& getInstance() { return instance; }

  // How long the power button must be held to put the device to sleep, measured from the
  // press edge in loop(). Device-measured at 401-410 ms of real hold on X3 and X4.
  static constexpr uint16_t getPowerButtonDuration() { return 400; }

  // The same gesture in the other direction, but the wake gate compares against millis()
  // — time since app start, not since the press (see HalGPIO::verifyPowerButtonWakeup).
  // The press that caused the wake began before the app did, so the ROM and second-stage
  // bootloader are already part of the user's hold and nothing charges for them: the real
  // hold is prelude + this value. Shortened from the sleep threshold to claw some of that
  // asymmetry back, and deliberately not shortened further — the gate's job is to reject a
  // stray pocket press, and the prelude is the only margin left doing that.
  static constexpr uint16_t getPowerWakeHoldDuration() { return 300; }

  // What the wake gate holds a press to. After a power-on reset the prelude is known (`preAppMs`,
  // BootDiag::setPreAppMs): the press is timed from the moment it powered the device, against the
  // sleep gesture's own duration. A power-on is every wake of the X3, and of the X4 with its latch
  // cut, and there the prelude is the bootloader checking the whole app image -- about a second,
  // which used to come on top of the 300 ms instead of counting toward it. Any other wake is timed
  // in app time as above.
  struct WakeHold {
    uint16_t requiredMs;
    uint16_t heldBeforeAppMs;  // what the press had lasted when the app started
  };
  static constexpr WakeHold wakeHoldFor(const uint16_t preAppMs) {
    return preAppMs > 0 ? WakeHold{getPowerButtonDuration(), preAppMs} : WakeHold{getPowerWakeHoldDuration(), 0};
  }
  int getReaderFontId() const;
  // Pure built-in lookup (family + ladder rung -> font ID), independent of SD-card font selection.
  // Takes a FONT_SIZE rather than a uint8_t so a stored point size cannot be passed by mistake;
  // those go through getBuiltinReaderFontIdForPoints().
  static int getBuiltinReaderFontId(uint8_t family, FONT_SIZE size);
  // The built-in face that draws a stored point size: the nearest rung (builtinRungForPoints()).
  // Used by the per-book fontFamilyOverride path, so an override forces back to a known built-in
  // even when an SD font is the global default.
  static int getBuiltinReaderFontIdForPoints(const uint8_t family, const uint8_t pt) {
    return getBuiltinReaderFontId(family, builtinRungForPoints(pt));
  }
  // The Publisher Fonts (PUBLISHER_FONTS) a book is drawn with: its override
  // (BookReaderOverrides::publisherFontsOverride), or `setting` (publisherFonts) when it has none.
  static constexpr uint8_t publisherFontsFor(const int8_t bookOverride, const uint8_t setting) {
    return bookOverride >= 0 && bookOverride < PUBLISHER_FONTS_COUNT ? static_cast<uint8_t>(bookOverride) : setting;
  }
  // Heading sizing: return the built-in fontId `stepUp` sizes taller than `size` for
  // `family`, clamped at the largest size. Steps walk the ascending-pixel ladder
  // (PT_10<PT_12<PT_14<PT_16<PT_18), not the FONT_SIZE enum order. `actualStep`
  // (out) receives how many steps were actually taken before the cap (so the caller can
  // compute a residual multiplier when clamped). Returns 0 for unknown families.
  static int getTallerBuiltinReaderFontId(uint8_t family, uint8_t size, uint8_t stepUp, uint8_t* actualStep = nullptr);

  bool saveToFile() const;
  bool loadFromFile();
  void loadStartupFromNvs();
  void saveStartupToNvs() const;

  static void validateFrontButtonMapping(CrossPointSettings& settings);

  // True for an action only the reader can carry out. Such an action must NOT be
  // consumed on another screen: doing so would swallow the input and shadow that
  // screen's own handling of it. Buttons let the event fall through to the
  // activity; gestures decline to claim the contact at all.
  //
  // Everything not named here is global — go home, sleep, the refreshes,
  // bookmarks, the reading light, the touch-navigation switch — and works
  // wherever it is triggered.
  static bool isReaderScopedAction(uint8_t action);

  // The same action with its direction reversed, for a right-to-left book's Left and Right: page back and forward,
  // ten pages back and forward, previous and next section swap; every other action, and BTN_DEFAULT, is returned
  // unchanged.
  static constexpr uint8_t mirroredDirection(const uint8_t action) {
    switch (action) {
      case BTN_PAGE_FORWARD:
        return BTN_PAGE_BACK;
      case BTN_PAGE_BACK:
        return BTN_PAGE_FORWARD;
      case BTN_PAGE_FORWARD_10:
        return BTN_PAGE_BACK_10;
      case BTN_PAGE_BACK_10:
        return BTN_PAGE_FORWARD_10;
      case BTN_NEXT_SECTION:
        return BTN_PREV_SECTION;
      case BTN_PREV_SECTION:
        return BTN_NEXT_SECTION;
      default:
        return action;
    }
  }

  // A stored action from a settings file written at BUTTON_ACTIONS_VERSION `fromVersion`, in today's numbering. Each
  // version that inserted an action before the board-gated block moved every action from its place up by one. The
  // insertions run in order and each lands after the one before, so today's value of an inserted action is also where
  // it went in. Past the end is left for the loader's range check.
  static constexpr uint8_t upgradeStoredAction(uint8_t action, const int fromVersion) {
    if (fromVersion < 1 && action >= BTN_BACK) ++action;
    if (fromVersion < 2 && action >= BTN_READER_BARS) ++action;
    if (fromVersion < 3 && action >= BTN_CONFIRM) ++action;
    return action;
  }

  // Enforce settings whose values depend on others. Call after any setting mutation that could
  // invalidate such a pair.
  static void normalizeDependentSettings(CrossPointSettings& settings);

  TextScale getReaderLineCompression() const;
  unsigned long getSleepTimeoutMs() const;
  int getRefreshFrequency() const;
};

// Outside the class because a constexpr member cannot be called in a static_assert within its
// own definition -- the class is still incomplete there.
static_assert(CrossPointSettings::FONT_SIZE_RUNG_COUNT == static_cast<int>(CrossPointSettings::FONT_SIZE_COUNT) &&
                  CrossPointSettings::ladderCoversEveryFontSize(),
              "every FONT_SIZE must appear exactly once in FONT_SIZE_RUNGS; a FONT_SIZE without a rung has no "
              "point size, and builtinRungForPoints() could never choose it");
static_assert(CrossPointSettings::fontSizePoints(CrossPointSettings::builtinRungForPoints(
                  CrossPointSettings::BUILTIN_FACE_MAX_POINTS)) == CrossPointSettings::BUILTIN_FACE_MAX_POINTS,
              "the scaling master must be a rung of its own; the sizes above it are drawn from its faces");

// Helper macro to access settings
#define SETTINGS CrossPointSettings::getInstance()
