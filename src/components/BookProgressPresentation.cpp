#include "BookProgressPresentation.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Xtc.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "FinishedCoverMark.h"
#include "fontIds.h"

namespace BookProgressPresentation {
namespace {
// Pace-based ETA is not supported without reading stats.
std::string bookEtaSuffix(const RecentBook& /*book*/, int /*progressPercent*/) { return {}; }
// Finished: a black band across the foot of the cover with a white tick and the word, laid out by
// FinishedCoverMark. A white line above the band keeps it apart from dark cover art. UI_10 bold, not
// the cover labels' SMALL: SMALL has no bold face, and its thin regular strokes break up white on black.
void drawFinishedMark(const GfxRenderer& renderer, const Rect& coverRect) {
  constexpr int font = UI_10_FONT_ID;
  const char* const word = tr(STR_BOOK_FINISHED);
  const FinishedCoverMark::Layout mark =
      FinishedCoverMark::place({coverRect.x, coverRect.y, coverRect.width, coverRect.height},
                               {renderer.getLineHeight(font), renderer.getFontAscenderSize(font),
                                renderer.getTextWidth(font, word, EpdFontFamily::BOLD)});
  const FinishedCoverMark::Box& band = mark.band;
  if (band.width <= 0 || band.height <= 0) return;
  if (band.y - 1 > coverRect.y) renderer.fillRect(band.x, band.y - 1, band.width, 1, false);
  renderer.fillRect(band.x, band.y, band.width, band.height, true);

  const FinishedCoverMark::Box& tick = mark.tick;
  if (tick.width > 0) {
    // drawLine thickens downwards, so the strokes' top edges keep `stroke` px clear of the tick's foot.
    const int foot = tick.y + tick.height - mark.stroke;
    const int elbowX = tick.x + tick.width / 3;
    renderer.drawLine(tick.x, tick.y + (foot - tick.y) / 2 + 1, elbowX, foot, mark.stroke, false);
    renderer.drawLine(elbowX, foot, tick.x + tick.width - 1, tick.y, mark.stroke, false);
  }
  if (mark.showWord) renderer.drawText(font, mark.wordX, mark.wordY, word, false, EpdFontFamily::BOLD);
}
}  // namespace

int readPercent(const RecentBook& book) { return readPercent(book.path); }

int readPercent(const std::string& bookPath) {
  if (bookPath.empty()) {
    return -1;
  }

  std::string cachePath;
  int percentByteOffset = 0;  // byte index of the percent field in progress.bin

  if (FsHelpers::hasEpubExtension(bookPath)) {
    cachePath = Epub(bookPath, "/.crosspoint").getCachePath();
    percentByteOffset = 6;  // epub: [spineIdx(2), page(2), chapterPageCount(2), percent(1)]
  } else if (FsHelpers::hasXtcExtension(bookPath)) {
    cachePath = Xtc(bookPath, "/.crosspoint").getCachePath();
    percentByteOffset = 4;  // xtc: [page(4), percent(1)]

  } else {
    return -1;
  }

  FsFile progressFile;
  if (!Storage.openFileForRead("UIT", cachePath + "/progress.bin", progressFile)) {
    return -1;
  }

  uint8_t data[7];
  const int dataSize = progressFile.read(data, 7);
  progressFile.close();

  if (dataSize < percentByteOffset + 1) {
    return -1;  // old format (or pre-render placeholder) without the percent byte
  }

  int percent = static_cast<int>(data[percentByteOffset]);
  if (percent > 100) percent = 100;
  return percent;
}

void drawIndicator(const GfxRenderer& renderer, Rect coverRect, int progressPercent) {
  if (progressPercent <= 0) {
    return;  // unread or no data — no indicator
  }

  if (progressPercent >= 100) {
    drawFinishedMark(renderer, coverRect);
    return;
  }

  // In progress: a bar along the bottom edge, black outline + black fill on a
  // white halo so the empty portion stays visible over dark art.
  constexpr int barH = 5;
  const int barX = coverRect.x + 3;
  const int barW = coverRect.width - 6;
  const int barY = coverRect.y + coverRect.height - barH - 3;
  if (barW < 6) {
    return;
  }
  renderer.fillRect(barX - 1, barY - 1, barW + 2, barH + 2, false);
  renderer.drawRect(barX, barY, barW, barH, true);
  const int fillW = (barW - 2) * progressPercent / 100;
  if (fillW > 0) {
    renderer.fillRect(barX + 1, barY + 1, fillW, barH - 2, true);
  }
}

std::string formatStatus(const RecentBook& book, int progressPercent) {
  if (progressPercent < 0) {
    return {};
  }
  std::string line = std::to_string(progressPercent) + "%";
  const std::string eta = bookEtaSuffix(book, progressPercent);
  if (!eta.empty()) {
    line += " · " + eta;
  }
  return line;
}

void drawBadge(const GfxRenderer& renderer, Rect coverRect, const RecentBook& book, int progressPercent,
               const std::string& history) {
  if (progressPercent < 0 && history.empty()) {
    return;
  }
  // Stacked pill: percent, then the pace-based ETA, then -- when the caller had no room for it
  // under the cover -- the compact reading history. Short lines stacked read narrower than one
  // long "62% · ~45m" string. Any of them may be empty and is then skipped.
  const std::string percent = progressPercent >= 0 ? std::to_string(progressPercent) + "%" : std::string{};
  const std::string eta = progressPercent >= 0 ? bookEtaSuffix(book, progressPercent) : std::string{};
  const std::string* const candidates[] = {&percent, &eta, &history};
  const std::string* lines[3];
  int lineCount = 0;
  int textW = 0;
  for (const std::string* line : candidates) {
    if (line->empty()) continue;
    lines[lineCount++] = line;
    textW = std::max(textW, renderer.getTextWidth(SMALL_FONT_ID, line->c_str()));
  }

  constexpr int inset = 6;  // clear the cover's rounded corner + selection ring
  constexpr int padX = 6;
  constexpr int padY = 3;
  constexpr int lineGap = 1;
  const int textH = renderer.getLineHeight(SMALL_FONT_ID);
  const int badgeW = textW + 2 * padX;
  const int badgeH = textH * lineCount + lineGap * (lineCount - 1) + 2 * padY;
  const int badgeX = coverRect.x + coverRect.width - badgeW - inset;
  const int badgeY = coverRect.y + inset;

  // White fill + black frame + black text: self-contained contrast on any cover
  // corner (the white background guarantees the black text stays legible, the
  // frame separates the pill from light artwork).
  renderer.fillRoundedRect(badgeX, badgeY, badgeW, badgeH, 4, Color::White);
  renderer.drawRoundedRect(badgeX, badgeY, badgeW, badgeH, 1, 4, true);
  for (int i = 0; i < lineCount; ++i) {
    const int w = renderer.getTextWidth(SMALL_FONT_ID, lines[i]->c_str());
    renderer.drawText(SMALL_FONT_ID, badgeX + (badgeW - w) / 2, badgeY + padY + i * (textH + lineGap),
                      lines[i]->c_str(), true);
  }
}

std::string formatReadingDuration(uint32_t /*totalSeconds*/) { return {}; }

std::string formatLastRead(time_t /*epoch*/) { return {}; }

std::string historyLine(const RecentBook& /*book*/) { return {}; }

std::string historyLineCompact(const RecentBook& /*book*/) { return {}; }

}  // namespace BookProgressPresentation
