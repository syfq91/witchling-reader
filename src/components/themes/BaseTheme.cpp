#include "BaseTheme.h"

#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "I18n.h"
#include "RecentBooksStore.h"
#include "SerialTestApi.h"
#include "UiFontScale.h"
#include "components/BookProgressPresentation.h"
#include "components/UITheme.h"
#include "components/themes/CardTextFit.h"
#include "components/themes/HeaderLayout.h"
#include "fontIds.h"

// Internal constants
namespace {
constexpr int homeMenuMargin = 20;
constexpr int homeMarginTop = 30;
constexpr int subtitleY = 738;
// The reader status bar has no battery slot by default, so show the battery glyph beside the
// left book percentage once the charge is low. Ten percent matches Lyra's first battery segment:
// at or below it that icon has no filled segment, and the reader otherwise gets no warning at all.
constexpr uint16_t kLowBatteryPercent = 10;

// Helper: draw battery icon at given position
void drawBatteryIcon(const GfxRenderer& renderer, int x, int y, int battWidth, int rectHeight, uint16_t percentage) {
  // Draw battery outline (shared code)
  BaseTheme::drawBatteryOutline(renderer, x, y, battWidth, rectHeight);

  const bool charging = powerManager.isExternalPowerPresent();

  // The +1 is to round up, so that we always fill at least one pixel
  const int maxFillWidth = battWidth - 5;
  const int fillHeight = rectHeight - 4;
  if (maxFillWidth <= 0 || fillHeight <= 0) {
    return;
  }
  int filledWidth = percentage * maxFillWidth / 100 + 1;
  if (filledWidth > maxFillWidth) {
    filledWidth = maxFillWidth;
  }

  // When charging, ensure minimum fill so lightning bolt is fully visible
  constexpr int minFillForBolt = 8;
  if (charging && filledWidth < minFillForBolt) {
    filledWidth = std::min(minFillForBolt, maxFillWidth);
  }

  renderer.fillRect(x + 2, y + 2, filledWidth, fillHeight);

  // Draw lightning bolt when charging (white/inverted on black fill for visibility)
  if (charging) {
    BaseTheme::drawBatteryLightningBolt(renderer, x + 4, y + 2);
  }
}

int progressBarPixelHeight(const uint8_t progressBar, const uint8_t thickness, const ThemeMetrics& metrics) {
  const int reservedHeight = UITheme::getProgressBarHeight(progressBar, thickness);
  return std::max(0, reservedHeight - metrics.progressBarMarginTop);
}

int statusBarProgressPercent(const float bookProgress) {
  return std::clamp(static_cast<int>(std::lround(bookProgress)), 0, 100);
}

constexpr int SYNC_INDICATOR_SIZE = 12;

void drawSyncIndicator(const GfxRenderer& renderer, const int x, const int y, const SyncIndicator indicator) {
  const int r = SYNC_INDICATOR_SIZE / 2;
  const int cx = x + r;
  const int cy = y + r;
  switch (indicator) {
    case SyncIndicator::None:
      return;
    case SyncIndicator::Active:
      renderer.drawArc(r, cx, cy, 1, -1, 2, true);
      renderer.drawArc(r, cx, cy, -1, 1, 2, true);
      renderer.fillRect(cx + r - 3, cy - 1, 4, 3, true);
      renderer.fillRect(cx - r, cy - 1, 4, 3, true);
      return;
    case SyncIndicator::Failed:
      renderer.drawArc(r, cx, cy, 1, -1, 1, true);
      renderer.drawArc(r, cx, cy, -1, -1, 1, true);
      renderer.drawArc(r, cx, cy, 1, 1, 1, true);
      renderer.drawArc(r, cx, cy, -1, 1, 1, true);
      renderer.fillRect(cx - 1, cy - 4, 2, 5, true);
      renderer.fillRect(cx - 1, cy + 2, 2, 2, true);
      return;
  }
}

// A memory chip, as wide as the sync indicator: a body with its die, and pins above and below.
void drawLowMemoryIndicator(const GfxRenderer& renderer, const int x, const int y) {
  renderer.drawRect(x + 1, y + 2, SYNC_INDICATOR_SIZE - 2, SYNC_INDICATOR_SIZE - 4, true);
  renderer.fillRect(x + 4, y + 5, SYNC_INDICATOR_SIZE - 8, SYNC_INDICATOR_SIZE - 10, true);
  for (int pin = x + 3; pin < x + SYNC_INDICATOR_SIZE - 2; pin += 2) {
    renderer.fillRect(pin, y, 1, 2, true);
    renderer.fillRect(pin, y + SYNC_INDICATOR_SIZE - 2, 1, 2, true);
  }
}
}  // namespace

void BaseTheme::drawBatteryOutline(const GfxRenderer& renderer, int x, int y, int battWidth, int rectHeight) {
  // Top line
  renderer.drawLine(x + 1, y, x + battWidth - 3, y);
  // Bottom line
  renderer.drawLine(x + 1, y + rectHeight - 1, x + battWidth - 3, y + rectHeight - 1);
  // Left line
  renderer.drawLine(x, y + 1, x, y + rectHeight - 2);
  // Battery end
  renderer.drawLine(x + battWidth - 2, y + 1, x + battWidth - 2, y + rectHeight - 2);
  renderer.drawPixel(x + battWidth - 1, y + 3);
  renderer.drawPixel(x + battWidth - 1, y + rectHeight - 4);
  renderer.drawLine(x + battWidth - 0, y + 4, x + battWidth - 0, y + rectHeight - 5);
}

void BaseTheme::drawBatteryLightningBolt(const GfxRenderer& renderer, int boltX, int boltY) {
  // Draw lightning bolt (white/inverted on black fill for visibility)
  renderer.drawLine(boltX + 4, boltY + 0, boltX + 5, boltY + 0, false);
  renderer.drawLine(boltX + 3, boltY + 1, boltX + 4, boltY + 1, false);
  renderer.drawLine(boltX + 2, boltY + 2, boltX + 5, boltY + 2, false);
  renderer.drawLine(boltX + 3, boltY + 3, boltX + 4, boltY + 3, false);
  renderer.drawLine(boltX + 2, boltY + 4, boltX + 3, boltY + 4, false);
  renderer.drawLine(boltX + 1, boltY + 5, boltX + 4, boltY + 5, false);
  renderer.drawLine(boltX + 2, boltY + 6, boltX + 3, boltY + 6, false);
  renderer.drawLine(boltX + 1, boltY + 7, boltX + 2, boltY + 7, false);
}

void BaseTheme::drawBatteryLeft(const GfxRenderer& renderer, Rect rect, const bool showPercentage) const {
  // Left aligned: icon on left, percentage on right (reader mode)
  const uint16_t percentage = powerManager.getBatteryPercentage();
  const int y = rect.y + 6;

  if (showPercentage) {
    const auto percentageText = std::to_string(percentage) + "%";
    renderer.drawText(SMALL_FONT_ID, rect.x + BaseTheme::batteryPercentSpacing + BaseMetrics::values.batteryWidth,
                      rect.y, percentageText.c_str());
  }

  drawBatteryIcon(renderer, rect.x, y, BaseMetrics::values.batteryWidth, rect.height, percentage);
}

int BaseTheme::statusBarBatteryWidth(const GfxRenderer& renderer, const ThemeMetrics& metrics,
                                     const bool showPercentage) {
  int width = metrics.batteryWidth;
  if (showPercentage) {
    char percentageText[8];
    snprintf(percentageText, sizeof(percentageText), "%u%%",
             static_cast<unsigned>(powerManager.getBatteryPercentage()));
    width += batteryPercentSpacing + renderer.getTextWidth(SMALL_FONT_ID, percentageText);
  }
  return width;
}

void BaseTheme::drawBatteryRight(const GfxRenderer& renderer, Rect rect, const bool showPercentage) const {
  // Right aligned: percentage on left, icon on right (UI headers)
  // rect.x is already positioned for the icon (drawHeader calculated it)
  const uint16_t percentage = powerManager.getBatteryPercentage();
  const int y = rect.y + 6;

  if (showPercentage) {
    const auto percentageText = std::to_string(percentage) + "%";
    const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, percentageText.c_str());
    // Clear the area where we're going to draw the text to prevent ghosting
    const auto textHeight = renderer.getTextHeight(SMALL_FONT_ID);
    renderer.fillRect(rect.x - textWidth - BaseTheme::batteryPercentSpacing, rect.y, textWidth, textHeight, false);
    // Draw text to the left of the icon
    renderer.drawText(SMALL_FONT_ID, rect.x - textWidth - BaseTheme::batteryPercentSpacing, rect.y,
                      percentageText.c_str());
  }

  // Icon is already at correct position from rect.x
  drawBatteryIcon(renderer, rect.x, y, BaseMetrics::values.batteryWidth, rect.height, percentage);
}

int BaseTheme::drawProgressBar(const GfxRenderer& renderer, Rect rect, const size_t current, const size_t total) const {
  // The percentage sits this far below the bar; what follows it starts below its line.
  constexpr int kPercentGap = 15;
  const int percentY = rect.y + rect.height + kPercentGap;
  const int bottom = percentY + renderer.getLineHeight(UI_10_FONT_ID);
  if (total == 0) {
    return bottom;
  }

  // Use 64-bit arithmetic to avoid overflow for large files
  const int percent = static_cast<int>((static_cast<uint64_t>(current) * 100) / total);

  LOG_DBG("UI", "Drawing progress bar: current=%u, total=%u, percent=%d", current, total, percent);
  // Draw outline
  renderer.drawRect(rect.x, rect.y, rect.width, rect.height);

  // Draw filled portion
  const int fillWidth = (rect.width - 4) * percent / 100;
  if (fillWidth > 0) {
    renderer.fillRect(rect.x + 2, rect.y + 2, fillWidth, rect.height - 4);
  }

  // Draw percentage text centered below bar
  const std::string percentText = std::to_string(percent) + "%";
  renderer.drawCenteredText(UI_10_FONT_ID, percentY, percentText.c_str());
  return bottom;
}

int BaseTheme::hintLabelWidth(const GfxRenderer& renderer, const int fontId, const char* label) {
  return label != nullptr && label[0] != '\0' ? renderer.getTextWidth(fontId, label) : 0;
}

BaseTheme::FittedHintLabel BaseTheme::fitHintLabel(const GfxRenderer& renderer, const int fontId, const char* label,
                                                   const int maxWidth) {
  const int fitted = renderer.getTextWidth(fontId, label) > maxWidth ? FIT_SMALL_FONT_ID : fontId;
  return {fitted, renderer.truncatedText(fitted, label, maxWidth)};
}

BaseTheme::FittedMessage BaseTheme::fitMessage(const GfxRenderer& renderer, const char* text, const int fontId,
                                               const int smallerFontId, const int maxWidth, const int maxLines,
                                               const bool bold) {
  const EpdFontFamily::Style style = bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  const int width = std::max(1, maxWidth);
  const int fitted = renderer.getTextWidth(fontId, text, style) <= width ? fontId : smallerFontId;
  return {fitted, renderer.wrappedText(fitted, text, width, maxLines, style)};
}

void BaseTheme::layOutButtonHints(const GfxRenderer& renderer, const int fontId, const int base, const int (&tuned)[4],
                                  const char* const (&labels)[4], int (&x)[4], int (&width)[4]) {
  const int maxWidth = HintLayout::bottomMaxWidth(renderer.getScreenWidth(), base, tuned);
  for (int i = 0; i < 4; i++) {
    const int needed = hintLabelWidth(renderer, fontId, labels[i]) + HintLayout::BOTTOM_LABEL_PADDING;
    width[i] = HintLayout::grow(base, needed, maxWidth);
  }
  HintLayout::placeBottom(renderer.getScreenWidth(), base, tuned, width, x);
}

HintLayout::Span BaseTheme::sideHintSpan(const GfxRenderer& renderer) {
  // The header sits at the logical top, which crosses the side column only in the two portrait
  // frames; the landscape ones run it along another panel edge.
  const GfxRenderer::Orientation orientation = renderer.getOrientation();
  const bool landscape = orientation == GfxRenderer::Orientation::LandscapeClockwise ||
                         orientation == GfxRenderer::Orientation::LandscapeCounterClockwise;
  const HintLayout::HeaderEdge header =
      orientation == GfxRenderer::Orientation::Portrait           ? HintLayout::HeaderEdge::PanelTop
      : orientation == GfxRenderer::Orientation::PortraitInverted ? HintLayout::HeaderEdge::PanelBottom
                                                                  : HintLayout::HeaderEdge::None;
  // Read live: the bottom strip and the header both grow with the UI font size.
  const ThemeMetrics& metrics = UITheme::getInstance().getMetrics();
  const int panelHeight = landscape ? renderer.getScreenWidth() : renderer.getScreenHeight();
  return HintLayout::sideFreeSpan(panelHeight, metrics.buttonHintsHeight, metrics.topPadding + metrics.headerHeight,
                                  header);
}

int BaseTheme::sideHintNeededLength(const GfxRenderer& renderer, const int fontId, const char* upLabel,
                                    const char* downLabel) {
  return std::max(hintLabelWidth(renderer, fontId, upLabel), hintLabelWidth(renderer, fontId, downLabel)) +
         HintLayout::SIDE_LABEL_PADDING;
}
void BaseTheme::drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                const char* btn4) const {
  const GfxRenderer::Orientation orig_orientation = renderer.getOrientation();
  // The strip is laid out in panel coordinates so each box lands beside the button it names. In
  // PortraitInverted the panel is simply turned 180°, so drawing it inverted instead of upright
  // keeps the boxes on the same panel edge AND lets the reader read the labels — drawing them
  // upright there put every word upside down. (The landscape modes are a different problem: their
  // strip is a vertical column, which needs rotated text rather than a rotated page.)
  const bool inverted = orig_orientation == GfxRenderer::Orientation::PortraitInverted;
  renderer.setDrawOrientation(inverted ? GfxRenderer::Orientation::PortraitInverted
                                       : GfxRenderer::Orientation::Portrait);

  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int buttonWidth = std::min(106, pageWidth / 4);
  // Read live rather than from the constexpr table: the strip grows with the UI font size.
  const int buttonHeight = UITheme::getInstance().getMetrics().buttonHintsHeight;
  const int buttonY = buttonHeight;  // Distance from bottom
  constexpr int textYOffset = 7;     // Distance from top of button to text baseline
  // Hand-tuned for the X4 width (480); other widths spread evenly.
  constexpr int x4ButtonPositions[] = {25, 130, 245, 350};
  int buttonPositions[4];
  const int sw = renderer.getScreenWidth();
  if (sw == 480) {
    for (int i = 0; i < 4; i++) buttonPositions[i] = x4ButtonPositions[i];
  } else {
    const int gap = (sw - 4 * buttonWidth) / 5;
    for (int i = 0; i < 4; i++) buttonPositions[i] = gap + i * (buttonWidth + gap);
  }
  const char* labels[] = {btn1, btn2, btn3, btn4};
  // Inverted flips both axes, so the strip's panel-bottom band becomes the top one and each slot
  // mirrors across the width. Labels keep their hardware index — the mirroring is what carries
  // each box back to its own button.
  const int stripY = inverted ? 0 : pageHeight - buttonY;

  for (int i = 0; i < 4; i++) {
    // Only draw if the label is non-empty
    if (labels[i] != nullptr && labels[i][0] != '\0') {
      const int x = inverted ? pageWidth - buttonPositions[i] - buttonWidth : buttonPositions[i];
      renderer.fillRect(x, stripY, buttonWidth, buttonHeight, false);
      // See LyraTheme::drawButtonHints: fixed box, scaling font, centred text. Shrink first,
      // clip only if even the smaller face will not fit.
      const int labelFont =
          renderer.getTextWidth(UI_10_FONT_ID, labels[i]) > buttonWidth - 4 ? FIT_SMALL_FONT_ID : UI_10_FONT_ID;
      const std::string label = renderer.truncatedText(labelFont, labels[i], buttonWidth - 4);
      const int textWidth = renderer.getTextWidth(labelFont, label.c_str());
      const int textX = x + (buttonWidth - 1 - textWidth) / 2;
      renderer.drawText(labelFont, textX, stripY + textYOffset, label.c_str());
      renderer.drawRect(x, stripY, buttonWidth, buttonHeight);
    }
  }

  renderer.setDrawOrientation(orig_orientation);
}

void BaseTheme::drawSideButtonHints(GfxRenderer& renderer, const char* upBtn, const char* downBtn) const {
  if (BaseMetrics::values.sideButtonHintsWidth == 0) return;  // no side column on this panel
  // Like drawButtonHints: the geometry below is written in PANEL coordinates, so each box stays
  // beside the button it names whichever way the device is held. The side buttons sit on the
  // panel's right edge (BTN_UP nearest the top) — which is the edge getContentRect() reserves in
  // every orientation, while the logical right edge is a different one in three of the four.
  //
  // The labels run bottom-to-top along the panel, which reads correctly in Portrait and in
  // LandscapeClockwise but turned 180° in the other two. Drawing inverted fixes both: the
  // mirroring below keeps every box on the same panel spot and turns only the text round, which
  // is all LandscapeCounterClockwise needs too (issue #336).
  const GfxRenderer::Orientation orig_orientation = renderer.getOrientation();
  const bool inverted = orig_orientation == GfxRenderer::Orientation::PortraitInverted ||
                        orig_orientation == GfxRenderer::Orientation::LandscapeCounterClockwise;
  renderer.setDrawOrientation(inverted ? GfxRenderer::Orientation::PortraitInverted
                                       : GfxRenderer::Orientation::Portrait);

  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  constexpr int buttonWidth = BaseMetrics::values.sideButtonHintsWidth;  // Width on screen (height when rotated)
  constexpr int buttonHeight = 80;                                       // Height on screen (width when rotated)
  constexpr int buttonMargin = 4;

  const auto textCW = [&](const int fontId, const int x, const int y, const char* text) {
    const int textWidth = renderer.getTextWidth(fontId, text);
    const int textHeight = renderer.getTextHeight(fontId);
    renderer.drawTextRotated90CW(fontId, inverted ? screenWidth - x - textHeight : x,
                                 inverted ? screenHeight - 1 - y + textWidth : y, text);
  };

  // X4 layout: Both buttons stacked on right side
  constexpr int topButtonY = 345;
  const char* labels[] = {upBtn, downBtn};
  const int x = screenWidth - buttonMargin - buttonWidth;
  constexpr int maxTextWidth = buttonHeight - 6;

  for (int i = 0; i < 2; i++) {
    if (labels[i] != nullptr && labels[i][0] != '\0') {
      const int fontId =
          renderer.getTextWidth(SMALL_FONT_ID, labels[i]) > maxTextWidth ? FIT_SMALL_FONT_ID : SMALL_FONT_ID;
      const std::string text = renderer.truncatedText(fontId, labels[i], maxTextWidth);
      const int y = topButtonY + i * buttonHeight;
      const int textWidth = renderer.getTextWidth(fontId, text.c_str());
      const int textHeight = renderer.getTextHeight(fontId);
      textCW(fontId, x + (buttonWidth - textHeight) / 2, y + (buttonHeight + textWidth) / 2, text.c_str());
    }
  }

  renderer.setDrawOrientation(orig_orientation);
}

void BaseTheme::drawHeader(const GfxRenderer& renderer, Rect rect, const char* title, const char* subtitle) const {
  // Hide last battery draw
  constexpr int maxBatteryWidth = 80;
  renderer.fillRect(rect.x + rect.width - maxBatteryWidth, rect.y + 5, maxBatteryWidth,
                    BaseMetrics::values.batteryHeight + 10, false);

  const bool showBatteryPercentage =
      SETTINGS.hideBatteryPercentage != CrossPointSettings::HIDE_BATTERY_PERCENTAGE::HIDE_ALWAYS;
  // Position icon at right edge, drawBatteryRight will place text to the left
  const int batteryX = rect.x + rect.width - 12 - BaseMetrics::values.batteryWidth;
  drawBatteryRight(renderer,
                   Rect{batteryX, rect.y + 5, BaseMetrics::values.batteryWidth, BaseMetrics::values.batteryHeight},
                   showBatteryPercentage);

  if (title) {
    int padding = rect.width - batteryX + BaseMetrics::values.batteryWidth;
    auto truncatedTitle = renderer.truncatedText(UI_12_FONT_ID, title,
                                                 rect.width - padding * 2 - BaseMetrics::values.contentSidePadding * 2,
                                                 EpdFontFamily::BOLD);
    if (PanelMetrics::COMPACT) {
      // Centred where it fits, but a narrow panel has the battery text in the title's way.
      const int titleWidth = renderer.getTextWidth(UI_12_FONT_ID, truncatedTitle.c_str(), EpdFontFamily::BOLD);
      const int centredX = rect.x + (rect.width - titleWidth) / 2;
      const int clearOfBattery = rect.x + rect.width - maxBatteryWidth - titleWidth;
      renderer.drawText(UI_12_FONT_ID, std::max(rect.x, std::min(centredX, clearOfBattery)), rect.y + 5,
                        truncatedTitle.c_str(), true, EpdFontFamily::BOLD);
    } else {
      renderer.drawCenteredText(UI_12_FONT_ID, rect.y + 5, truncatedTitle.c_str(), true, EpdFontFamily::BOLD);
    }
  }

  // The band has no room for a second line, so the subtitle goes in the line kept for it at the foot
  // of the content, right-aligned under the header's right edge. A screen whose header has one takes
  // its body from UITheme::getBodyRect() with the same subtitle, which ends above that line.
  if (HeaderLayout::hasText(subtitle)) {
    auto truncatedSubtitle = renderer.truncatedText(
        SMALL_FONT_ID, subtitle, rect.width - BaseMetrics::values.contentSidePadding * 2, EpdFontFamily::REGULAR);
    int truncatedSubtitleWidth = renderer.getTextWidth(SMALL_FONT_ID, truncatedSubtitle.c_str());
    renderer.drawText(SMALL_FONT_ID,
                      rect.x + rect.width - BaseMetrics::values.contentSidePadding - truncatedSubtitleWidth,
                      UITheme::getSubtitleLine(renderer).y, truncatedSubtitle.c_str(), true);
  }
}

void BaseTheme::drawSubHeader(const GfxRenderer& renderer, Rect rect, const char* label, const char* rightLabel) const {
  constexpr int underlineHeight = 2;  // Height of selection underline
  constexpr int underlineGap = 4;     // Gap between text and underline
  constexpr int labelGap = 10;
  const int contentWidth = std::max(0, rect.width - BaseMetrics::values.contentSidePadding * 2);

  // The right label is truncated against the space actually available, not a fixed 200px cap.
  // The cap predates any caller that puts something long there: the Calibre screen's right label
  // is the device IP, and a three-digit-octet address clipped to a stub the user cannot type in.
  // Ported from crosspoint-reader PR #3235 (FDKevin / @fdkevin0).
  int labelWidth = contentWidth;
  if (rightLabel) {
    auto truncatedRightLabel = renderer.truncatedText(SMALL_FONT_ID, rightLabel, contentWidth, EpdFontFamily::REGULAR);
    const int rightLabelWidth = renderer.getTextWidth(SMALL_FONT_ID, truncatedRightLabel.c_str());
    renderer.drawText(SMALL_FONT_ID, rect.x + rect.width - BaseMetrics::values.contentSidePadding - rightLabelWidth,
                      rect.y + 7, truncatedRightLabel.c_str());
    labelWidth = std::max(0, contentWidth - rightLabelWidth - labelGap);
  }

  if (labelWidth > 0) {
    auto truncatedLabel = renderer.truncatedText(UI_12_FONT_ID, label, labelWidth, EpdFontFamily::REGULAR);
    renderer.drawText(UI_12_FONT_ID, rect.x + BaseMetrics::values.contentSidePadding, rect.y, truncatedLabel.c_str(),
                      true, EpdFontFamily::REGULAR);
  }
}

// Draw the "Recent Book" cover card on the home screen
// TODO: Refactor method to make it cleaner, split into smaller methods
void BaseTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                                    const int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                                    bool& bufferRestored, std::function<bool()> storeCoverBuffer) const {
  const bool hasContinueReading = !recentBooks.empty();
  const bool bookSelected = hasContinueReading && selectorIndex == 0;

  // --- Top "book" card for the current title (selectorIndex == 0) ---
  // When there's no cover image, use fixed size (half screen)
  // When there's cover image, adapt width to image aspect ratio, keep height fixed at 400px
  const int baseHeight = rect.height;  // The tile height the layout settled on, not the metric

  // The cover thumbnail's height is part of its filename, and HomeActivity generates the file
  // from this same rect (getHomeCoverRenderHeight). Asking for BaseMetrics::homeCoverHeight
  // instead is equivalent only while the tile is never trimmed -- and computeHomeScreenLayout
  // trims it as soon as the menu needs the room, at which point this side asks the card for a
  // file the other side never wrote and the cover reads "Loading..." for ever.
  const int coverThumbHeight = std::max(120, rect.height);

  int bookWidth, bookX;
  bool hasCoverImage = false;

  if (hasContinueReading && !recentBooks[0].coverBmpPath.empty()) {
    // Try to get actual image dimensions from BMP header
    const std::string coverBmpPath = UITheme::getCoverThumbPath(recentBooks[0].coverBmpPath, coverThumbHeight);

    FsFile file;
    if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
      Bitmap bitmap(file);
      // Never draw the no-cover marker: scaling a 1x1 BMP into the slot paints a solid block.
      // Falling through to the existing no-cover branch shows the theme's own tile instead.
      if (bitmap.parseHeaders() == BmpReaderError::Ok &&
          !UITheme::isCoverPlaceholderBmp(bitmap.getWidth(), bitmap.getHeight())) {
        hasCoverImage = true;
        const int imgWidth = bitmap.getWidth();
        const int imgHeight = bitmap.getHeight();

        // Calculate width based on aspect ratio, maintaining baseHeight
        if (imgWidth > 0 && imgHeight > 0) {
          const float aspectRatio = static_cast<float>(imgWidth) / static_cast<float>(imgHeight);
          bookWidth = static_cast<int>(baseHeight * aspectRatio);

          // Ensure width doesn't exceed reasonable limits (max 90% of screen width)
          const int maxWidth = static_cast<int>(rect.width * 0.9f);
          if (bookWidth > maxWidth) {
            bookWidth = maxWidth;
          }
        } else {
          bookWidth = rect.width / 2;  // Fallback
        }
      }
      file.close();
    }
  }

  if (!hasCoverImage) {
    // No cover: use half screen size
    bookWidth = rect.width / 2;
  }

  bookX = rect.x + (rect.width - bookWidth) / 2;
  const int bookY = rect.y;
  const int bookHeight = baseHeight;

  // Bookmark dimensions (used in multiple places)
  const int bookmarkWidth = bookWidth / 8;
  const int bookmarkHeight = bookHeight / 5;
  const int bookmarkX = bookX + bookWidth - bookmarkWidth - 10;
  const int bookmarkY = bookY + 5;

  // Draw book card regardless, fill with message based on `hasContinueReading`
  {
    // Draw cover image as background if available (inside the box)
    // Only load from SD on first render, then use stored buffer

    if (hasContinueReading && !recentBooks[0].coverBmpPath.empty() && !coverRendered) {
      const std::string coverBmpPath = UITheme::getCoverThumbPath(recentBooks[0].coverBmpPath, coverThumbHeight);

      // First time: load cover from SD and render
      FsFile file;
      if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
        Bitmap bitmap(file);
        // Never draw the no-cover marker: scaling a 1x1 BMP into the slot paints a solid block.
        // Falling through to the existing no-cover branch shows the theme's own tile instead.
        if (bitmap.parseHeaders() == BmpReaderError::Ok &&
            !UITheme::isCoverPlaceholderBmp(bitmap.getWidth(), bitmap.getHeight())) {
          LOG_DBG("THEME", "Rendering bmp");

          renderer.fillRect(bookX, bookY, bookWidth, bookHeight, false);
          renderer.drawBitmap(bitmap, bookX, bookY, bookWidth, bookHeight);

          // Draw border around the card
          renderer.drawRect(bookX, bookY, bookWidth, bookHeight);

          // No bookmark ribbon when cover is shown - it would just cover the art

          // Store the buffer with cover image for fast navigation
          coverBufferStored = storeCoverBuffer();
          coverRendered = coverBufferStored;  // Only consider it rendered if we successfully stored the buffer

          // First render: if selected, draw selection indicators now
          if (bookSelected) {
            LOG_DBG("THEME", "Drawing selection");
            renderer.drawRect(bookX + 1, bookY + 1, bookWidth - 2, bookHeight - 2);
            renderer.drawRect(bookX + 2, bookY + 2, bookWidth - 4, bookHeight - 4);
          }
        }
        file.close();
      }
    }

    if (!bufferRestored && !coverRendered) {
      // No cover image: draw border or fill, plus bookmark as visual flair
      if (bookSelected) {
        renderer.fillRect(bookX, bookY, bookWidth, bookHeight);
      } else {
        renderer.drawRect(bookX, bookY, bookWidth, bookHeight);
      }

      // Draw bookmark ribbon when no cover image (visual decoration)
      if (hasContinueReading) {
        const int notchDepth = bookmarkHeight / 3;
        const int centerX = bookmarkX + bookmarkWidth / 2;

        const int xPoints[5] = {
            bookmarkX,                  // top-left
            bookmarkX + bookmarkWidth,  // top-right
            bookmarkX + bookmarkWidth,  // bottom-right
            centerX,                    // center notch point
            bookmarkX                   // bottom-left
        };
        const int yPoints[5] = {
            bookmarkY,                                // top-left
            bookmarkY,                                // top-right
            bookmarkY + bookmarkHeight,               // bottom-right
            bookmarkY + bookmarkHeight - notchDepth,  // center notch point
            bookmarkY + bookmarkHeight                // bottom-left
        };

        // Draw bookmark ribbon (inverted if selected)
        renderer.fillPolygon(xPoints, yPoints, 5, !bookSelected);
      }
    }

    // If buffer was restored, draw selection indicators if needed
    if (bufferRestored && bookSelected && coverRendered) {
      // Draw selection border (no bookmark inversion needed since cover has no bookmark)
      renderer.drawRect(bookX + 1, bookY + 1, bookWidth - 2, bookHeight - 2);
      renderer.drawRect(bookX + 2, bookY + 2, bookWidth - 4, bookHeight - 4);
    } else if (!coverRendered && !bufferRestored) {
      // Selection border already handled above in the no-cover case
    }
  }

  if (hasContinueReading) {
    const std::string& lastBookTitle = recentBooks[0].title;
    const std::string& lastBookAuthor = recentBooks[0].author;

    // Invert text colors based on selection state:
    // - With cover: selected = white text on black box, unselected = black text on white box
    // - Without cover: selected = white text on black card, unselected = black text on white card

    auto lines = renderer.wrappedText(UI_12_FONT_ID, lastBookTitle.c_str(), bookWidth - 40, 3);

    // What you have put into the book, under the title block rather than over the cover art.
    // The card is a little over half the screen wide, so the sentence gets up to two lines, set
    // in the non-scaling small face: this block is centred inside a fixed-height card and sits
    // above the "Continue Reading" label, so it must not grow with the UI font setting.
    const std::string history = BookProgressPresentation::historyLine(recentBooks[0]);
    const int historyLineHeight = renderer.getLineHeight(FIT_SMALL_FONT_ID);
    auto historyLines = history.empty() ? std::vector<std::string>{}
                                        : renderer.wrappedText(FIT_SMALL_FONT_ID, history.c_str(), bookWidth - 40, 2);

    const auto truncatedAuthor = lastBookAuthor.empty()
                                     ? std::string{}
                                     : renderer.truncatedText(UI_10_FONT_ID, lastBookAuthor.c_str(), bookWidth - 40);

    constexpr int boxPadding = 8;
    constexpr int continuePadding = 6;
    const int titleLineHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int smallLineHeight = renderer.getLineHeight(UI_10_FONT_ID);
    const int continueY = bookY + bookHeight - smallLineHeight * 3 / 2;

    // The block has to end above the "Continue Reading" label, with the box drawn round it over a
    // cover clear of the label's own box. A card trimmed for a long menu at a large UI font has
    // less room there than a three-line title, author and history take, and they ran into the
    // label; CardTextFit decides what gives way (#375).
    const int textTop = bookY + boxPadding;
    const int textBottom = continueY - continuePadding / 2 - 2 * boxPadding;
    CardTextFit::Parts parts{};
    parts[CardTextFit::Title] = {titleLineHeight, static_cast<int>(lines.size()), 0};
    parts[CardTextFit::Author] = {smallLineHeight, truncatedAuthor.empty() ? 0 : 1, smallLineHeight / 2};
    parts[CardTextFit::Series] = {smallLineHeight, 0, 0};  // no series here, by the home card's design
    parts[CardTextFit::History] = {historyLineHeight, static_cast<int>(historyLines.size()), historyLineHeight / 2};
    const CardTextFit::Result fit = CardTextFit::fit(parts, textBottom - textTop, /*tightGap=*/4);

    if (fit.lines[CardTextFit::Title] < static_cast<int>(lines.size())) {
      lines = renderer.wrappedText(UI_12_FONT_ID, lastBookTitle.c_str(), bookWidth - 40, fit.lines[CardTextFit::Title]);
    }
    if (fit.lines[CardTextFit::History] < static_cast<int>(historyLines.size())) {
      historyLines.clear();
      if (fit.lines[CardTextFit::History] > 0) {
        const std::string compact = BookProgressPresentation::historyLineCompact(recentBooks[0]);
        historyLines.push_back(renderer.truncatedText(FIT_SMALL_FONT_ID, compact.c_str(), bookWidth - 40));
      }
    }

    // Vertically center the title block within the card, but never down into the label
    const int totalTextHeight = fit.height;
    const int titleYStart =
        std::max(textTop, std::min(bookY + (bookHeight - totalTextHeight) / 2, textBottom - totalTextHeight));

    // If cover image was rendered, draw box behind title and author
    if (coverRendered) {
      // Calculate the max text width for the box
      int maxTextWidth = 0;
      for (const auto& line : lines) {
        const int lineWidth = renderer.getTextWidth(UI_12_FONT_ID, line.c_str());
        if (lineWidth > maxTextWidth) {
          maxTextWidth = lineWidth;
        }
      }
      if (!truncatedAuthor.empty()) {
        const int authorWidth = renderer.getTextWidth(UI_10_FONT_ID, truncatedAuthor.c_str());
        if (authorWidth > maxTextWidth) {
          maxTextWidth = authorWidth;
        }
      }
      for (const auto& line : historyLines) {
        const int historyWidth = renderer.getTextWidth(FIT_SMALL_FONT_ID, line.c_str());
        if (historyWidth > maxTextWidth) {
          maxTextWidth = historyWidth;
        }
      }

      const int boxWidth = maxTextWidth + boxPadding * 2;
      const int boxHeight = totalTextHeight + boxPadding * 2;
      const int boxX = rect.x + (rect.width - boxWidth) / 2;
      const int boxY = titleYStart - boxPadding;

      // Draw box (inverted when selected: black box instead of white)
      renderer.fillRect(boxX, boxY, boxWidth, boxHeight, bookSelected);
      // Draw border around the box (inverted when selected: white border instead of black)
      renderer.drawRect(boxX, boxY, boxWidth, boxHeight, !bookSelected);
    }

    int lineY = titleYStart + fit.tops[CardTextFit::Title];
    for (const auto& line : lines) {
      renderer.drawCenteredText(UI_12_FONT_ID, lineY, line.c_str(), !bookSelected);
      lineY += titleLineHeight;
    }

    if (!truncatedAuthor.empty()) {
      renderer.drawCenteredText(UI_10_FONT_ID, titleYStart + fit.tops[CardTextFit::Author], truncatedAuthor.c_str(),
                                !bookSelected);
    }

    lineY = titleYStart + fit.tops[CardTextFit::History];
    for (const auto& line : historyLines) {
      renderer.drawCenteredText(FIT_SMALL_FONT_ID, lineY, line.c_str(), !bookSelected);
      lineY += historyLineHeight;
    }

    // "Continue Reading" label at the bottom
    if (coverRendered) {
      // Draw box behind "Continue Reading" text (inverted when selected: black box instead of white)
      const char* continueText = tr(STR_CONTINUE_READING);
      const int continueTextWidth = renderer.getTextWidth(UI_10_FONT_ID, continueText);
      const int continueBoxWidth = continueTextWidth + continuePadding * 2;
      const int continueBoxHeight = renderer.getLineHeight(UI_10_FONT_ID) + continuePadding;
      const int continueBoxX = rect.x + (rect.width - continueBoxWidth) / 2;
      const int continueBoxY = continueY - continuePadding / 2;
      renderer.fillRect(continueBoxX, continueBoxY, continueBoxWidth, continueBoxHeight, bookSelected);
      renderer.drawRect(continueBoxX, continueBoxY, continueBoxWidth, continueBoxHeight, !bookSelected);
      renderer.drawCenteredText(UI_10_FONT_ID, continueY, continueText, !bookSelected);
    } else {
      renderer.drawCenteredText(UI_10_FONT_ID, continueY, tr(STR_CONTINUE_READING), !bookSelected);
    }
  } else {
    // No book to continue reading. Each line stays inside the card: a size smaller when it does not
    // fit, wrapped only when even that does not. German's "Aktuell kein Buch geöffnet" is twice
    // the length of "No open book". Ported from crosspoint-reader PR #4330 (Mikalai Kryvusha).
    const int textWidth = bookWidth - 16;
    const FittedMessage title = fitMessage(renderer, tr(STR_NO_OPEN_BOOK), UI_12_FONT_ID, UI_10_FONT_ID, textWidth, 3);
    const FittedMessage hint = fitMessage(renderer, tr(STR_START_READING), UI_10_FONT_ID, SMALL_FONT_ID, textWidth, 3);
    const int titleLineHeight = renderer.getLineHeight(title.fontId);
    const int hintLineHeight = renderer.getLineHeight(hint.fontId);
    const int blockHeight =
        static_cast<int>(title.lines.size()) * titleLineHeight + static_cast<int>(hint.lines.size()) * hintLineHeight;
    int y = bookY + (bookHeight - blockHeight) / 2;
    for (const auto& line : title.lines) {
      renderer.drawCenteredText(title.fontId, y, line.c_str());
      y += titleLineHeight;
    }
    for (const auto& line : hint.lines) {
      renderer.drawCenteredText(hint.fontId, y, line.c_str());
      y += hintLineHeight;
    }
  }
}

void BaseTheme::drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                               const std::function<std::string(int index)>& buttonLabel,
                               const std::function<UIIcon(int index)>& rowIcon) const {
  int rowHeight = UITheme::getInstance().getMetrics().menuRowHeight;
  int rowSpacing = BaseMetrics::values.menuSpacing;
  if (buttonCount > 0 && rect.height > 0) {
    const int defaultHeight = buttonCount * rowHeight + std::max(0, buttonCount - 1) * rowSpacing;
    if (defaultHeight > rect.height) {
      rowSpacing = std::max(0, (rect.height - buttonCount * rowHeight) / std::max(1, buttonCount - 1));
      if (buttonCount * rowHeight + std::max(0, buttonCount - 1) * rowSpacing > rect.height) {
        rowHeight = std::max(30, (rect.height - std::max(0, buttonCount - 1) * rowSpacing) / buttonCount);
      }
      if (buttonCount * rowHeight + std::max(0, buttonCount - 1) * rowSpacing > rect.height) {
        rowHeight = std::max(1, rect.height / buttonCount);
        rowSpacing = 0;
      }
    }
  }

  for (int i = 0; i < buttonCount; ++i) {
    const int tileY = rect.y + static_cast<int>(i) * (rowHeight + rowSpacing);

    const bool selected = selectedIndex == i;

    if (selected) {
      renderer.fillRect(rect.x + BaseMetrics::values.contentSidePadding, tileY,
                        rect.width - BaseMetrics::values.contentSidePadding * 2, rowHeight);
    } else {
      renderer.drawRect(rect.x + BaseMetrics::values.contentSidePadding, tileY,
                        rect.width - BaseMetrics::values.contentSidePadding * 2, rowHeight);
    }

    std::string labelStr = buttonLabel(i);
    const char* label = labelStr.c_str();
    const int textWidth = renderer.getTextWidth(UI_10_FONT_ID, label);
    const int textX = rect.x + (rect.width - textWidth) / 2;
    const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
    const int textY = tileY + (rowHeight - lineHeight) / 2;  // vertically centered assuming y is top of text
    // Invert text when the tile is selected, to contrast with the filled background
    renderer.drawText(UI_10_FONT_ID, textX, textY, label, selectedIndex != i);
  }
}

void BaseTheme::overlayOnDisplayedFrame(const GfxRenderer& renderer, const char* what) {
  if (!renderer.restoreDisplayedFrame()) LOG_DBG("GUI", "%s over a frame the display does not know", what);
}

void BaseTheme::shipPopup(const GfxRenderer& renderer, const PopupShip ship) {
  if (ship == PopupShip::Caller) return;  // drawn only; the caller's displayBuffer() ships it
  if (ship == PopupShip::Async) {
    renderer.triggerDisplayAsync();
  } else {
    renderer.displayBuffer();
  }
}

Rect BaseTheme::drawPopup(const GfxRenderer& renderer, const char* message, const bool overlayDisplayedFrame,
                          const PopupShip ship) const {
  SerialTestApi::notePopup(message);  // for CMD:STATE and EVT:POPUP; LyraTheme::drawPopup does the same
  // Re-seed the write buffer from the frame on screen so the box overlays current content, not the
  // stale two-refreshes-ago frame left by the last buffer swap. Compose-then-popup callers skip this.
  if (overlayDisplayedFrame) overlayOnDisplayedFrame(renderer, "Popup");
  constexpr int margin = 15;
  constexpr int y = 60;
  int textWidth = 0;
  const std::vector<std::string> lines =
      popupLines(renderer, message, renderer.getScreenWidth() - (margin + 2) * 2, /*bold=*/true, textWidth);
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int w = textWidth + margin * 2;
  const int h = lineHeight * static_cast<int>(lines.size()) + margin * 2;
  const int x = (renderer.getScreenWidth() - w) / 2;

  renderer.fillRect(x - 2, y - 2, w + 4, h + 4, true);  // frame thickness 2
  renderer.fillRect(x, y, w, h, false);

  int textY = y + margin - 2;
  for (const std::string& line : lines) {
    const int lineWidth = renderer.getTextWidth(UI_12_FONT_ID, line.c_str(), EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, x + (w - lineWidth) / 2, textY, line.c_str(), true, EpdFontFamily::BOLD);
    textY += lineHeight;
  }
  shipPopup(renderer, ship);
  return Rect{x, y, w, h};
}

std::vector<std::string> BaseTheme::popupLines(const GfxRenderer& renderer, const char* message, const int maxWidth,
                                               const bool bold, int& widest) {
  const EpdFontFamily::Style style = bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  std::vector<std::string> lines = renderer.wrappedText(UI_12_FONT_ID, message, maxWidth, POPUP_MAX_LINES, style);
  if (lines.empty()) lines.emplace_back();  // an empty message: the box keeps its one line
  widest = 0;
  for (const std::string& line : lines) {
    widest = std::max(widest, renderer.getTextWidth(UI_12_FONT_ID, line.c_str(), style));
  }
  return lines;
}


void BaseTheme::fillPopupProgress(const GfxRenderer& renderer, const Rect& layout, const int progress) const {
  constexpr int barHeight = 4;
  const int barWidth = layout.width - 30;  // twice the margin in drawPopup to match text width
  const int barX = layout.x + (layout.width - barWidth) / 2;
  const int barY = layout.y + layout.height - 10;

  int fillWidth = barWidth * progress / 100;

  renderer.fillRect(barX, barY, fillWidth, barHeight, true);

  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void BaseTheme::drawStatusBar(GfxRenderer& renderer, const float bookProgress, const int currentPage,
                              const int pageCount, const std::string& bookTitle, const std::string& chapterTitle,
                              const int paddingBottom, const bool isStarred, const std::string& printedPageLabel,
                              const bool fillMargin, const bool pageCountApproximate,
                              const std::vector<float>& chapterMarkers, const bool lowMemory,
                              const bool fillFromRight) const {
  if (!SETTINGS.showStatusBar) {
    return;
  }
  // While a section is still being laid out the total page count is a byte-based estimate, shown
  // with a leading "~" so the reader knows it will firm up as the chapter finishes building.
  const char* pageCountPrefix = pageCountApproximate ? "~" : "";
  auto metrics = UITheme::getInstance().getMetrics();
  int orientedMarginTop, orientedMarginRight, orientedMarginBottom, orientedMarginLeft;
  renderer.getOrientedViewableTRBL(&orientedMarginTop, &orientedMarginRight, &orientedMarginBottom,
                                   &orientedMarginLeft);

  const auto screenHeight = renderer.getScreenHeight();
  const auto screenWidth = renderer.getScreenWidth();
  // fillMargin: extend bar edge-to-edge under the bezel, adapted from upstream PR #2138
  const int barMarginLeft = fillMargin ? 0 : orientedMarginLeft;
  const int barMarginRight = fillMargin ? 0 : orientedMarginRight;
  const int progressBarMaxWidth = screenWidth - barMarginLeft - barMarginRight;

  const bool statusAtTop = (SETTINGS.statusBarPosition == CrossPointSettings::STATUS_BAR_POSITION::STATUS_BAR_TOP);

  // Draw single progress bar matching status bar location (always thin thickness)
  if (SETTINGS.statusBarProgressBar != CrossPointSettings::STATUS_BAR_PROGRESS_BAR::HIDE_PROGRESS) {
    const int barHeight =
        progressBarPixelHeight(SETTINGS.statusBarProgressBar, CrossPointSettings::PROGRESS_BAR_THIN, metrics);
    if (barHeight > 0) {
      const int progress = statusBarProgressPercent(bookProgress);
      const int barWidth = progressBarMaxWidth * progress / 100;
      const int barX = fillFromRight ? barMarginLeft + progressBarMaxWidth - barWidth : barMarginLeft;
      const int extraBottom = (!statusAtTop && fillMargin) ? orientedMarginBottom - 1 : 0;
      const int totalBarHeight = barHeight + extraBottom;
      const int y = statusAtTop ? orientedMarginTop + paddingBottom
                                : screenHeight - orientedMarginBottom - paddingBottom - barHeight;

      // Clear the progress bar strip to ensure a clean background on redraws
      renderer.fillRect(barMarginLeft, y, progressBarMaxWidth, totalBarHeight, false);

      // Draw the filled portion of the progress bar
      if (barWidth > 0) {
        renderer.fillRect(barX, y, barWidth, totalBarHeight, true);
      }

      // Draw chapter markers for book progress bar
      if (!chapterMarkers.empty()) {
        int lastMarkerX = -100;
        for (const float markerProg : chapterMarkers) {
          const int offset = static_cast<int>(std::round(progressBarMaxWidth * markerProg));
          const int markerX = fillFromRight ? barMarginLeft + progressBarMaxWidth - offset : barMarginLeft + offset;
          if (markerX <= barMarginLeft || markerX >= barMarginLeft + progressBarMaxWidth) {
            continue;
          }
          // Avoid clustering: ensure at least 2px of spacing between adjacent markers
          if (std::abs(markerX - lastMarkerX) < 3) {
            continue;
          }
          lastMarkerX = markerX;

          // Inverted color (white) when progress bar has passed the chapter, black otherwise
          const bool passed = fillFromRight ? markerX >= barX : markerX < barMarginLeft + barWidth;
          const bool markerColor = !passed;
          renderer.fillRect(markerX, y, 1, totalBarHeight, markerColor);
        }
      }
    }
  }

  if (!UITheme::hasStatusBarItems() && !lowMemory) {
    return;
  }

  const int adjacentProgressHeight =
      UITheme::getProgressBarHeight(SETTINGS.statusBarProgressBar, CrossPointSettings::PROGRESS_BAR_THIN);
  const int statusItemsHeight = UITheme::getStatusBarItemsHeight();

  const int textY = statusAtTop ? orientedMarginTop + paddingBottom + adjacentProgressHeight + 4
                                : screenHeight - orientedMarginBottom - paddingBottom - adjacentProgressHeight -
                                      statusItemsHeight + 4;

  auto getSlotText = [&](const uint8_t slot) -> std::string {
    switch (slot) {
      case CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_PAGE_COUNT: {
        char buf[32];
        snprintf(buf, sizeof(buf), "%d/%s%d", currentPage, pageCountPrefix, pageCount);
        if (!printedPageLabel.empty()) {
          return printedPageLabel + " " + buf;
        }
        return std::string(buf);
      }
      case CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_BOOK_PERCENTAGE: {
        char buf[16];
        snprintf(buf, sizeof(buf), "%.0f%%", bookProgress);
        return std::string(buf);
      }
      case CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_PAGE_AND_PERCENTAGE: {
        char buf[48];
        snprintf(buf, sizeof(buf), "%d/%s%d  %.0f%%", currentPage, pageCountPrefix, pageCount, bookProgress);
        if (!printedPageLabel.empty()) {
          return printedPageLabel + " " + buf;
        }
        return std::string(buf);
      }
      case CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_CHAPTER_TITLE:
        return chapterTitle;
      case CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_BOOK_TITLE:
        return bookTitle;
      default:
        return "";
    }
  };

  const bool showBatteryPercentage =
      SETTINGS.hideBatteryPercentage == CrossPointSettings::HIDE_BATTERY_PERCENTAGE::HIDE_NEVER;
  const int leftEdge = metrics.statusBarHorizontalMargin + orientedMarginLeft;
  const int rightEdge = screenWidth - metrics.statusBarHorizontalMargin - orientedMarginRight;

  // A legacy layout may still name a battery slot. In that case the battery is already drawn
  // below, and the low-battery glyph beside the book percentage would be a duplicate.
  const bool batterySlotShown = SETTINGS.statusBarLeft == CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_BATTERY ||
                                SETTINGS.statusBarMiddle == CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_BATTERY ||
                                SETTINGS.statusBarRight == CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_BATTERY;

  // 1. Left slot
  int leftClusterWidth = 0;
  if (SETTINGS.statusBarLeft == CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_BATTERY) {
    GUI.drawBatteryLeft(renderer, Rect{leftEdge + 1, textY, metrics.batteryWidth, metrics.batteryHeight},
                        showBatteryPercentage);
    leftClusterWidth = 1 + statusBarBatteryWidth(renderer, metrics, showBatteryPercentage);
  } else if (SETTINGS.statusBarLeft != CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_HIDE) {
    const std::string text = getSlotText(SETTINGS.statusBarLeft);
    if (!text.empty()) {
      const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, text.c_str());
      renderer.drawText(SMALL_FONT_ID, leftEdge, textY, text.c_str());
      leftClusterWidth = textWidth;

      // Low charge: append the theme's battery glyph after the book percentage. The layout width
      // grows with it so the middle title's reserve (below) still keeps clear of the cluster.
      if (!batterySlotShown &&
          SETTINGS.statusBarLeft == CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_BOOK_PERCENTAGE &&
          powerManager.getBatteryPercentage() <= kLowBatteryPercent) {
        const int glyphGap = batteryPercentSpacing;
        GUI.drawBatteryLeft(renderer,
                            Rect{leftEdge + textWidth + glyphGap, textY, metrics.batteryWidth, metrics.batteryHeight},
                            /*showPercentage=*/false);
        leftClusterWidth += glyphGap + metrics.batteryWidth;
      }
    }
  }

  // 2. Right slot
  int rightClusterWidth = 0;
  const int starWidth = isStarred ? renderer.getTextWidth(SMALL_FONT_ID, "*") : 0;
  const int starGap = 6;
  const int starReserve = isStarred ? starWidth + starGap : 0;

  if (SETTINGS.statusBarRight == CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_BATTERY) {
    const int battWidth = statusBarBatteryWidth(renderer, metrics, showBatteryPercentage);
    GUI.drawBatteryRight(renderer,
                         Rect{rightEdge - metrics.batteryWidth, textY, metrics.batteryWidth, metrics.batteryHeight},
                         showBatteryPercentage);
    if (isStarred) {
      renderer.drawText(SMALL_FONT_ID, rightEdge - battWidth - starReserve, textY, "*");
    }
    rightClusterWidth = battWidth + starReserve;
  } else if (SETTINGS.statusBarRight != CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_HIDE) {
    const std::string text = getSlotText(SETTINGS.statusBarRight);
    if (!text.empty()) {
      const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, text.c_str());
      renderer.drawText(SMALL_FONT_ID, rightEdge - textWidth, textY, text.c_str());
      if (isStarred) {
        renderer.drawText(SMALL_FONT_ID, rightEdge - textWidth - starReserve, textY, "*");
      }
      rightClusterWidth = textWidth + starReserve;
    } else if (isStarred) {
      renderer.drawText(SMALL_FONT_ID, rightEdge - starWidth, textY, "*");
      rightClusterWidth = starWidth;
    }
  } else if (isStarred) {
    renderer.drawText(SMALL_FONT_ID, rightEdge - starWidth, textY, "*");
    rightClusterWidth = starWidth;
  }

  // 3. Middle slot
  if (SETTINGS.statusBarMiddle == CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_BATTERY) {
    const int battWidth = statusBarBatteryWidth(renderer, metrics, showBatteryPercentage);
    const int midX = leftEdge + (rightEdge - leftEdge - battWidth) / 2;
    GUI.drawBatteryLeft(renderer, Rect{midX, textY, metrics.batteryWidth, metrics.batteryHeight},
                        showBatteryPercentage);
  } else if (SETTINGS.statusBarMiddle != CrossPointSettings::STATUS_BAR_SLOT_CONTENT::SLOT_HIDE) {
    std::string text = getSlotText(SETTINGS.statusBarMiddle);
    if (!text.empty()) {
      const int renderableWidth = rightEdge - leftEdge;
      const int titleMarginLeft = leftClusterWidth > 0 ? leftClusterWidth + 16 : 0;
      const int titleMarginRight = rightClusterWidth > 0 ? rightClusterWidth + 16 : 0;

      int titleMarginLeftAdjusted = std::max(titleMarginLeft, titleMarginRight);
      int availableSpace = renderableWidth - 2 * titleMarginLeftAdjusted;

      int textWidth = renderer.getTextWidth(SMALL_FONT_ID, text.c_str());
      if (textWidth > availableSpace) {
        availableSpace = renderableWidth - titleMarginLeft - titleMarginRight;
        titleMarginLeftAdjusted = titleMarginLeft;
      }
      if (textWidth > availableSpace && availableSpace > 0) {
        text = renderer.truncatedText(SMALL_FONT_ID, text.c_str(), availableSpace);
        textWidth = renderer.getTextWidth(SMALL_FONT_ID, text.c_str());
      }
      if (availableSpace > 0) {
        renderer.drawText(SMALL_FONT_ID, leftEdge + titleMarginLeftAdjusted + (availableSpace - textWidth) / 2, textY,
                          text.c_str());
      }
    }
  }
  if (lowMemory) {
    drawLowMemoryIndicator(renderer, rightEdge - rightClusterWidth - 14, textY + 6);
  }
}

void BaseTheme::drawHelpText(const GfxRenderer& renderer, Rect rect, const char* label) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  auto truncatedLabel =
      renderer.truncatedText(SMALL_FONT_ID, label, rect.width - metrics.contentSidePadding * 2, EpdFontFamily::REGULAR);
  renderer.drawCenteredText(SMALL_FONT_ID, rect.y, truncatedLabel.c_str());
}

void BaseTheme::drawTextField(const GfxRenderer& renderer, Rect rect, const int textWidth, bool cursorMode,
                              int contentStartX, int contentWidth) const {
  (void)textWidth;
  (void)contentStartX;
  (void)contentWidth;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int bracketHeight = lineHeight;
  const int fieldLeft = rect.x + 15;
  const int fieldRight = rect.x + rect.width - 15;
  const int topY = rect.y - 7;
  const int bottomY = rect.y + rect.height + lineHeight + 7;
  const int tickLen = bracketHeight / 2;
  const int thickness = cursorMode ? 3 : 1;

  renderer.fillRect(fieldLeft, topY, thickness, bottomY - topY + 1, true);
  renderer.drawLine(fieldLeft, topY, fieldLeft + tickLen, topY, thickness, true);
  renderer.drawLine(fieldLeft, bottomY, fieldLeft + tickLen, bottomY, thickness, true);

  renderer.fillRect(fieldRight - thickness + 1, topY, thickness, bottomY - topY + 1, true);
  renderer.drawLine(fieldRight, topY, fieldRight - tickLen, topY, thickness, true);
  renderer.drawLine(fieldRight, bottomY, fieldRight - tickLen, bottomY, thickness, true);
}
