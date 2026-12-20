#include "FileBrowserModel.h"

#include <Arduino.h>
#include <CooperativeAbort.h>
#include <FirmwareFiles.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <HalSystem.h>
#include <Logging.h>
#include <Memory.h>
#include <ProtectedPaths.h>
#include <Utf8.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <mutex>

#include "FolderCountMemo.h"
#include "RecentBooksStore.h"

namespace {

// The part of the filter that does not depend on what the browser is picking: a hidden entry and
// the FAT volume-information folder are never listed, whatever the mode.
bool isListableName(const char* name) {
  if (!SETTINGS.showHiddenFiles && name[0] == '.') return false;
  return strcmp(name, "System Volume Information") != 0;
}

// The books the reader can open. Images are not books: the viewer opens them, but in the book
// browser they are mostly covers saved beside the book they belong to, listed a second time.
bool isReadableBook(const std::string_view filename) {
  return FsHelpers::hasEpubExtension(filename) || FsHelpers::hasXtcExtension(filename);
}

bool isViewableImage(const std::string_view filename) {
  return FsHelpers::hasBmpExtension(filename) || FsHelpers::hasJpgExtension(filename) ||
         FsHelpers::hasPngExtension(filename);
}

std::string fileExtension(const std::string& name) {
  const char* dot = strrchr(name.c_str(), '.');
  if (!dot || dot == name.c_str() || name.back() == '/') {
    return "";  // directory, no extension, or dot-file
  }
  return std::string(dot + 1);
}

// The in-RAM listing of a folder whose SD index could not be built. Free heap it leaves to the
// rest of the screen: a page of rows, a cover thumbnail, the render task. The figure is the one
// crosspoint-reader PR #2385 settled on for the same listing, from the X3's observed low point.
constexpr uint32_t RAM_LISTING_HEAP_FLOOR = 24 * 1024;
// What one kept entry costs the heap: its std::string, the block its name takes (book filenames
// run 30 to 60 bytes; with the allocator's header and the heap-poisoning canaries, about 64), its
// size and date, and its row in resort()'s index.
constexpr size_t RAM_LISTING_ENTRY_BYTES = sizeof(std::string) + 64 + 2 * sizeof(uint32_t) + sizeof(size_t);
// The four per-entry arrays -- names, sizes, dates, the sort's index -- are a block each, and are
// counted as if all of them came out of the largest free one, less some slack for the allocator.
constexpr size_t RAM_LISTING_ARRAY_BYTES = sizeof(std::string) + 2 * sizeof(uint32_t) + sizeof(size_t);
constexpr uint32_t RAM_LISTING_BLOCK_SLACK = 1024;

}  // namespace

void FileBrowserModel::load() {
  // What the last load listed goes first: its names, and an index open on the old folder.
  releaseRamListing();
  fileIndex = nullptr;
  if (mode == Mode::Recents) {
    loadRecents();
    return;
  }

  // Names are kept only while the folder may still turn out small. A large one is counted, and the
  // SD index then reads it for itself. Reading it into RAM first held every name, size and date as
  // well, for as long as the folder was open; and the name vector's doubling asked for one 24 KB
  // block at the 513th entry, which a heap with both framebuffers in it seldom has -- the device
  // aborted on the way into the folder.
  //
  // Based on crosspoint-reader PR #2385 (Adrian Ratiu, @10ne1), reworked for the SD index: there
  // the listing is always in RAM and is cut off at a heap floor; here only the fallback is.
  const size_t entries = readDirectory(INDEX_THRESHOLD, 0);
  if (entries >= INDEX_THRESHOLD) {
    releaseRamListing();
    if (openIndex()) return;
    // No index (an SD write error): the folder is listed from RAM, as far as the heap has room.
    readDirectory(ramListingRoom(entries), RAM_LISTING_HEAP_FLOOR);
    if (files.size() < entries) {
      LOG_ERR("FBR", "Low heap: listing %u of %u entries in %s", static_cast<unsigned>(files.size()),
              static_cast<unsigned>(entries), basepath.c_str());
    }
  }
  resort();
}

size_t FileBrowserModel::readDirectory(const size_t keep, const uint32_t heapFloor, const size_t stopAt) {
  auto root = Storage.open(basepath.c_str());
  if (!root || !root.isDirectory()) {
    if (root) root.close();
    return 0;
  }

  root.rewindDirectory();

  // One block each for what is kept: grown entry by entry, every doubling asked for twice the room
  // while the old block was still held, and left it behind as a hole.
  files.reserve(keep);
  fileSizes.reserve(keep);
  fileDateTimes.reserve(keep);
  size_t room = keep;
  size_t accepted = 0;

  char name[500];
  for (auto file = root.openNextFile(); file && accepted < stopAt; file = root.openNextFile()) {
    file.getName(name, sizeof(name));
    const bool isDir = file.isDirectory();
    if (!acceptEntry(name, isDir, file)) {
      file.close();
      continue;
    }

    ++accepted;
    // Below the floor nothing more is kept, even should the heap recover: the list stays a prefix.
    if (files.size() < room && heapFloor > 0 && ESP.getFreeHeap() < heapFloor) room = files.size();
    if (files.size() >= room) {
      file.close();
      continue;
    }

    if (isDir) {
      std::string& dirName = files.emplace_back();
      dirName.reserve(strlen(name) + 1);  // the name and its '/' in one block
      dirName.append(name).push_back('/');
      fileSizes.push_back(0);      // directories have size 0
      fileDateTimes.push_back(0);  // will use default date
    } else {
      files.emplace_back(name);
      fileSizes.push_back(static_cast<uint32_t>(file.fileSize()));
      uint16_t fdate = 0, ftime = 0;
      file.getModifyDateTime(&fdate, &ftime);
      uint32_t combined = (static_cast<uint32_t>(fdate) << 16) | ftime;
      fileDateTimes.push_back(combined);
    }
    file.close();
  }
  root.close();
  return accepted;
}

size_t FileBrowserModel::ramListingRoom(const size_t entries) {
  const uint32_t freeHeap = ESP.getFreeHeap();
  const uint32_t largestBlock = ESP.getMaxAllocHeap();
  const size_t byHeap =
      freeHeap > RAM_LISTING_HEAP_FLOOR ? (freeHeap - RAM_LISTING_HEAP_FLOOR) / RAM_LISTING_ENTRY_BYTES : 0;
  const size_t byBlock =
      largestBlock > RAM_LISTING_BLOCK_SLACK ? (largestBlock - RAM_LISTING_BLOCK_SLACK) / RAM_LISTING_ARRAY_BYTES : 0;
  return std::min({entries, byHeap, byBlock});
}

void FileBrowserModel::releaseRamListing() {
  files.clear();
  files.shrink_to_fit();
  fileSizes.clear();
  fileSizes.shrink_to_fit();
  fileDateTimes.clear();
  fileDateTimes.shrink_to_fit();
}

bool FileBrowserModel::acceptForBooks(const char* name, const bool isDir, HalFile& /*entry*/) {
  if (!isListableName(name)) return false;
  if (isDir) return true;  // every folder is worth descending into
  return isReadableBook(std::string_view{name});
}

bool FileBrowserModel::isOpenable(const std::string_view filename) {
  return isReadableBook(filename) || isViewableImage(filename);
}

namespace {

// Folder counts already worked out this session (see FolderCountMemo). One table for every
// browser, so leaving Browse Files and coming back keeps them; 512 bytes, whatever the library.
// The render task reads it (a folder card being drawn) while the loop task's walk writes it.
FolderCountMemo folderCounts;
std::mutex folderCountsMutex;

int rememberedCount(const std::string& folder, const uint32_t stamp) {
  std::lock_guard<std::mutex> guard(folderCountsMutex);
  return folderCounts.find(folder, stamp);
}

void rememberCount(const std::string& folder, const int books, const uint32_t stamp) {
  std::lock_guard<std::mutex> guard(folderCountsMutex);
  folderCounts.store(folder, books, stamp);
}

// What a count depends on besides the folder: what is on the card, and whether hidden entries
// are counted (isListableName).
uint32_t countStamp() { return (Storage.contentGeneration() << 1) | (SETTINGS.showHiddenFiles ? 1u : 0u); }

}  // namespace

int FileBrowserModel::knownBooksBelow(const std::string& dirPath) { return rememberedCount(dirPath, countStamp()); }

// Depth first, one open directory per level -- at most MAX_DEPTH + 1 of them, however wide the
// tree -- so a folder's total is complete when its directory runs out, and is recorded then.
// A folder already in the table is added without being entered, so a count interrupted by a
// button press resumes past everything it finished, and counting a parent after a child (or the
// other way round) walks each folder once.
int FileBrowserModel::countBooksBelow(const std::string& dirPath) {
  constexpr int MAX_DEPTH = 8;  // as deep as anyone files books; a cycle-proof bound besides
  const uint32_t stamp = countStamp();
  if (const int known = rememberedCount(dirPath, stamp); known >= 0) return known;

  struct Level {
    HalFile dir;
    std::string path;
    int books = 0;
    bool complete = true;  // nothing below was cut off by MAX_DEPTH
  };
  std::vector<Level> levels;
  levels.reserve(MAX_DEPTH + 1);  // references into it stay valid while it grows
  {
    auto root = Storage.open(dirPath.c_str());
    if (!root || !root.isDirectory()) return 0;
    root.rewindDirectory();
    levels.push_back(Level{std::move(root), dirPath});
  }
  int counted = 0;  // every book found so far, for the cap
  char name[500];
  while (true) {
    if (CooperativeAbort::shouldAbortLongTask()) return -1;  // the levels close their directories
    if (counted > MAX_COUNTED_BOOKS) {
      // More than the card can say. The folder asked about is recorded as such; the ones still
      // open below it are not finished, so they are not recorded at all.
      rememberCount(dirPath, MAX_COUNTED_BOOKS + 1, stamp);
      return MAX_COUNTED_BOOKS + 1;
    }
    Level& level = levels.back();
    auto entry = level.dir.openNextFile();
    if (!entry) {
      // This folder is done. Its total is recorded when nothing in it was cut off by depth, and
      // always for the folder asked about -- that is the number on its card.
      level.dir.close();
      const int books = level.books;
      const bool complete = level.complete;
      if (complete || levels.size() == 1) rememberCount(level.path, books, stamp);
      levels.pop_back();
      if (levels.empty()) return std::min(books, MAX_COUNTED_BOOKS + 1);
      levels.back().books += books;
      levels.back().complete = levels.back().complete && complete;
      HalSystem::feedWatchdog();
      continue;
    }
    entry.getName(name, sizeof(name));
    const bool isDir = entry.isDirectory();
    entry.close();
    if (!isListableName(name)) continue;
    if (!isDir) {
      if (isReadableBook(std::string_view{name})) {
        ++level.books;
        ++counted;
      }
      continue;
    }
    std::string child = level.path + "/" + name;
    if (const int known = rememberedCount(child, stamp); known >= 0) {
      level.books += known;
      counted += known;
      continue;
    }
    if (levels.size() > MAX_DEPTH) {
      level.complete = false;  // deeper than we look: this total is a lower bound
      continue;
    }
    auto sub = Storage.open(child.c_str());
    if (!sub || !sub.isDirectory()) continue;
    sub.rewindDirectory();
    levels.push_back(Level{std::move(sub), std::move(child)});
  }
}

bool FileBrowserModel::acceptForAllFiles(const char* name, const bool /*isDir*/, HalFile& /*entry*/) {
  return isListableName(name);
}

bool FileBrowserModel::acceptForFirmware(const char* name, const bool isDir, HalFile& /*entry*/) {
  if (!isListableName(name)) return false;
  if (isDir) return true;
  return FsHelpers::checkFileExtension(std::string_view{name}, ".bin");
}

bool FileBrowserModel::acceptForFolders(const char* name, const bool isDir, HalFile& /*entry*/) {
  // Only somewhere a file can be put. Listing the files too would be scenery to scroll past.
  return isListableName(name) && isDir;
}

bool FileBrowserModel::acceptEntry(const char* name, const bool isDir, HalFile& entry) const {
  switch (mode) {
    case Mode::PickFirmware:
      return acceptForFirmware(name, isDir, entry);
    case Mode::PickFolder:
      return acceptForFolders(name, isDir, entry);
    case Mode::AllFiles:
      return acceptForAllFiles(name, isDir, entry);
    case Mode::Books:
    case Mode::Recents:
      break;
  }
  return acceptForBooks(name, isDir, entry);
}

FileBrowserModel::IndexFilter FileBrowserModel::indexFilter() const {
  switch (mode) {
    case Mode::PickFirmware:
      return {&acceptForFirmware, 2};
    case Mode::PickFolder:
      return {&acceptForFolders, 3};
    case Mode::AllFiles:
      return {&acceptForAllFiles, 1};
    case Mode::Books:
    case Mode::Recents:
      break;
  }
  return {&acceptForBooks, 0};
}

// The SD index for a folder of INDEX_THRESHOLD entries or more. False when it could not be had,
// and the folder is then listed from RAM.
bool FileBrowserModel::openIndex() {
  fileIndex = makeUniqueNoThrow<FileIndex>();
  if (!fileIndex) {
    LOG_ERR("FBR", "OOM: FileIndex for %s", basepath.c_str());
    return false;
  }
  const FileIndex::SortMode indexSortMode = static_cast<FileIndex::SortMode>(sortMode);
  const IndexFilter filter = indexFilter();
  if (!fileIndex->open(basepath.c_str(), indexSortMode, filter.accept, filter.id)) {
    LOG_ERR("FBR", "FileIndex build failed for %s, falling back to in-RAM sort", basepath.c_str());
    fileIndex = nullptr;
    return false;
  }
  rebuildMatches();  // the rows were just renumbered
  return true;
}

size_t FileBrowserModel::unfilteredEntryCount() const { return fileIndex ? fileIndex->totalCount() : files.size(); }

size_t FileBrowserModel::entryCount() const {
  if (streamsRecents()) return recentCount;
  if (listsPaths()) return deepResults.size();
  return isFiltered() ? matches.size() : unfilteredEntryCount();
}

bool FileBrowserModel::indexEntryAt(const size_t displayIndex, FileIndex::Entry& out) {
  if (!fileIndex) return false;
  const bool desc = (sortDirection == CrossPointSettings::SORT_DESCENDING);
  return fileIndex->entryAt(displayIndex, desc, out);
}

// Returns the row's name in the canonical browser form: a trailing '/' marks a
// directory. For the in-RAM backend `files` already stores this form; for the SD
// index we reconstruct it from the Entry. Out-of-range / index-read failure → "".
std::string FileBrowserModel::entryName(const size_t displayIndex) {
  if (streamsRecents()) {
    if (!ensureRecentRow(displayIndex)) return "";
    const std::string& bookPath = recentWindow[displayIndex - recentWindowStart].path;
    return bookPath.size() > 1 && bookPath.front() == '/' ? bookPath.substr(1) : "";
  }
  if (listsPaths()) {
    return displayIndex < deepResults.size() ? deepResults[displayIndex] : "";
  }
  if (isFiltered()) {
    if (displayIndex >= matches.size()) return "";
    return backendEntryName(matches[displayIndex]);
  }
  return backendEntryName(displayIndex);
}

std::string FileBrowserModel::backendEntryName(const size_t displayIndex) {
  FileIndex::Entry e;
  if (indexEntryAt(displayIndex, e)) {
    std::string name(e.name);
    if (e.isDir) name += '/';
    return name;
  }
  if (fileIndex || displayIndex >= files.size()) return "";  // index read failed, or OOR
  return files[displayIndex];
}

size_t FileBrowserModel::findEntry(const std::string& name) {
  if (streamsRecents()) {
    // Window by window from the newest, each the one after the last: a few reads for a hundred books.
    for (size_t i = 0; i < recentCount; i++)
      if (entryName(i) == name) return i;
    return recentCount;
  }
  if (listsPaths()) {
    for (size_t i = 0; i < deepResults.size(); i++)
      if (deepResults[i] == name) return i;
    return deepResults.size();
  }
  if (isFiltered()) {
    for (size_t i = 0; i < matches.size(); i++)
      if (backendEntryName(matches[i]) == name) return i;
    return matches.size();
  }
  if (fileIndex) {
    // The index stores names without the trailing '/'; strip it for the lookup.
    std::string bare = name;
    if (!bare.empty() && bare.back() == '/') bare.pop_back();
    const bool desc = (sortDirection == CrossPointSettings::SORT_DESCENDING);
    const size_t row = fileIndex->findRowByName(bare.c_str(), desc);
    return (row == SIZE_MAX) ? entryCount() : row;
  }
  for (size_t i = 0; i < files.size(); i++)
    if (files[i] == name) return i;
  return files.size();
}

void FileBrowserModel::setFilter(std::string query) {
  // Trim: a stray space from the keyboard should not be the reason nothing matches.
  while (!query.empty() && query.front() == ' ') query.erase(query.begin());
  while (!query.empty() && query.back() == ' ') query.pop_back();
  if (query == filterQuery) return;
  filterQuery = std::move(query);
  rebuildMatches();
}

void FileBrowserModel::rebuildMatches() {
  matches.clear();
  if (filterQuery.empty()) {
    matches.shrink_to_fit();  // an unfiltered browser should not keep the capacity around
    return;
  }
  // Substring match on search keys (utf8SearchFold): either case, in Latin, Greek and Cyrillic
  // alike, and a Greek name's accents not needed in the query. The lowercase mapping is the one the
  // hyphenators and the dictionary already use, so it costs no table of its own.
  std::string needle = filterQuery;
  utf8SearchFold(needle);

  const size_t total = unfilteredEntryCount();
  for (size_t i = 0; i < total && matches.size() < MAX_MATCHES; i++) {
    std::string name = backendEntryName(i);
    if (name.empty()) continue;
    if (name.back() == '/') name.pop_back();  // match on the name, not the marker
    utf8SearchFold(name);
    if (name.find(needle) != std::string::npos) matches.push_back(static_cast<uint32_t>(i));
  }
}

std::string FileBrowserModel::entryFullPath(const size_t displayIndex) {
  const std::string name = entryName(displayIndex);
  if (name.empty()) return "";
  const std::string& base = listsPaths() ? deepRoot : basepath;
  std::string full = base;
  if (full.empty() || full.back() != '/') full += '/';
  full += name;
  if (!full.empty() && full.back() == '/') full.pop_back();  // directories carry a marker
  return full;
}

uint32_t FileBrowserModel::entrySize(const size_t displayIndex) {
  if (listsPaths()) return 0;
  size_t backendIndex = displayIndex;
  if (isFiltered()) {
    if (displayIndex >= matches.size()) return 0;
    backendIndex = matches[displayIndex];
  }
  FileIndex::Entry e;
  if (indexEntryAt(backendIndex, e)) return e.isDir ? 0 : e.size;
  if (fileIndex || backendIndex >= fileSizes.size()) return 0;
  return fileSizes[backendIndex];
}

std::string FileBrowserModel::resultFolder(const size_t displayIndex) {
  if (!listsPaths() || displayIndex >= deepResults.size()) return "";
  const std::string& rel = deepResults[displayIndex];
  const size_t slash = rel.rfind('/');
  if (slash == std::string::npos) return deepRoot;  // it sat in the search root
  std::string folder = deepRoot;
  if (folder.empty() || folder.back() != '/') folder += '/';
  folder += rel.substr(0, slash);
  return folder;
}

void FileBrowserModel::searchEverywhere(const std::string& query) {
  clearDeepSearch();
  if (query.empty()) return;

  std::string needle = query;
  utf8SearchFold(needle);  // as rebuildMatches() matches

  deepRoot = basepath;
  deepSearch = true;

  // Depth first, one open directory per level, as countBooksBelow walks: what the search holds is
  // bounded by how deep it goes, not by how wide a folder is. A queue of the folders still to visit
  // held a path for every one of them, and above a library of a thousand author folders that queue
  // alone ran the heap out. Explicit levels, not recursion: the reader's task stack is not the
  // place to find out how deep a card goes.
  constexpr int MAX_DEPTH = 8;  // as countBooksBelow and the book index look
  struct Level {
    HalFile dir;
    std::string path;
  };
  std::vector<Level> levels;
  levels.reserve(MAX_DEPTH + 1);  // references into it stay valid while it grows
  {
    auto root = Storage.open(basepath.c_str());
    if (!root || !root.isDirectory()) {
      if (root) root.close();
      return;
    }
    root.rewindDirectory();
    levels.push_back(Level{std::move(root), basepath});
  }

  char name[500];
  while (!levels.empty() && deepResults.size() < MAX_DEEP_RESULTS) {
    Level& level = levels.back();
    auto entry = level.dir.openNextFile();
    if (!entry) {
      level.dir.close();
      levels.pop_back();
      continue;
    }
    entry.getName(name, sizeof(name));
    const bool isDir = entry.isDirectory();
    entry.close();
    // "." and ".." always; anything else beginning with a dot only when the browser is
    // showing hidden files, so a search sees exactly what browsing would.
    if (name[0] == '.') {
      const bool dotdot = (name[1] == '\0') || (name[1] == '.' && name[2] == '\0');
      if (dotdot || !SETTINGS.showHiddenFiles) continue;
    }
    std::string child = level.path;
    if (child.empty() || child.back() != '/') child += '/';
    child += name;
    if (isDir) {
      if (!acceptEntry(name, true, entry) || static_cast<int>(levels.size()) > MAX_DEPTH) continue;
      auto sub = Storage.open(child.c_str());
      if (!sub || !sub.isDirectory()) {
        if (sub) sub.close();
        continue;
      }
      sub.rewindDirectory();
      levels.push_back(Level{std::move(sub), std::move(child)});
      continue;
    }
    if (!acceptEntry(name, false, entry)) continue;
    std::string folded = name;
    utf8SearchFold(folded);
    if (folded.find(needle) == std::string::npos) continue;
    // Stored relative to the root, so the row shows which folder it came from.
    deepResults.push_back(child.substr(deepRoot.size() + (deepRoot.back() == '/' ? 0 : 1)));
  }
  // Stopped at the cap with folders still unread: there may be more.
  if (!levels.empty()) deepTruncated = true;
}

void FileBrowserModel::resort() {
  if (fileIndex || mode == Mode::Recents) return;  // ordered at build time / by recency
  // Whatever happens below renumbers the rows, so the match list is rebuilt at the end.
  // Create index array to preserve metadata array alignment
  std::vector<size_t> indices(files.size());
  for (size_t i = 0; i < files.size(); ++i) indices[i] = i;

  std::sort(indices.begin(), indices.end(), [this](size_t idx_a, size_t idx_b) {
    const std::string& a = files[idx_a];
    const std::string& b = files[idx_b];
    const bool isDir_a = a.back() == '/';
    const bool isDir_b = b.back() == '/';

    // Directories always sort first
    if (isDir_a != isDir_b) return isDir_a;

    // Both are directories or both are files; apply sort mode
    const char* name_a = a.c_str();
    const char* name_b = b.c_str();

    int cmp = 0;  // -1 if a < b, 0 if equal, +1 if a > b

    switch (sortMode) {
      case CrossPointSettings::SORT_BY_NAME:
        cmp = FsHelpers::naturalCompare(name_a, name_b);
        break;

      case CrossPointSettings::SORT_BY_DATE: {
        // Use cached metadata (no file opens)
        uint32_t dt_a = (idx_a < fileDateTimes.size()) ? fileDateTimes[idx_a] : 0;
        uint32_t dt_b = (idx_b < fileDateTimes.size()) ? fileDateTimes[idx_b] : 0;
        if (dt_a < dt_b) {
          cmp = -1;
        } else if (dt_a > dt_b) {
          cmp = 1;
        } else {
          cmp = FsHelpers::naturalCompare(name_a, name_b);  // Tie: use name
        }
        break;
      }

      case CrossPointSettings::SORT_BY_SIZE: {
        // Use cached metadata (no file opens)
        uint32_t size_a = (idx_a < fileSizes.size()) ? fileSizes[idx_a] : 0;
        uint32_t size_b = (idx_b < fileSizes.size()) ? fileSizes[idx_b] : 0;
        if (size_a < size_b) {
          cmp = -1;
        } else if (size_a > size_b) {
          cmp = 1;
        } else {
          cmp = FsHelpers::naturalCompare(name_a, name_b);  // Tie: use name
        }
        break;
      }

      case CrossPointSettings::SORT_BY_TYPE: {
        std::string ext_a = fileExtension(a);
        std::string ext_b = fileExtension(b);
        // Case-insensitive extension comparison
        std::transform(ext_a.begin(), ext_a.end(), ext_a.begin(), ::tolower);
        std::transform(ext_b.begin(), ext_b.end(), ext_b.begin(), ::tolower);
        cmp = FsHelpers::naturalCompare(ext_a.c_str(), ext_b.c_str());
        if (cmp == 0) {
          cmp = FsHelpers::naturalCompare(name_a, name_b);  // Tie: use name
        }
        break;
      }

      default:
        cmp = 0;
    }

    // Apply sort direction
    if (sortDirection == CrossPointSettings::SORT_DESCENDING) {
      cmp = -cmp;
    }

    return cmp < 0;
  });

  // Put the rows in that order in place, one cycle of the permutation at a time (indices[row] is
  // the entry that belongs at row): each name is moved to its row, not copied into a second
  // listing, which held every name twice at once. A row done is marked by indices[row] == row.
  for (size_t start = 0; start < indices.size(); ++start) {
    if (indices[start] == start) continue;
    std::string name = std::move(files[start]);
    const uint32_t size = fileSizes[start];
    const uint32_t dateTime = fileDateTimes[start];
    size_t row = start;
    while (indices[row] != start) {
      const size_t from = indices[row];
      files[row] = std::move(files[from]);
      fileSizes[row] = fileSizes[from];
      fileDateTimes[row] = fileDateTimes[from];
      indices[row] = row;
      row = from;
    }
    files[row] = std::move(name);
    fileSizes[row] = size;
    fileDateTimes[row] = dateTime;
    indices[row] = row;
  }
  rebuildMatches();  // the rows were just renumbered
}

// The recent-books list, newest first, as paths relative to "/" -- the shape a card-wide search's
// results already have, so every row accessor serves both. Streamed: its first window now, the
// rest as the list is scrolled to it (ensureRecentRow).
void FileBrowserModel::loadRecents() {
  clearDeepSearch();
  deepRoot = "/";
  recentCount = RECENT_BOOKS.count();
  ensureRecentRow(0);
}

bool FileBrowserModel::ensureRecentRow(const size_t displayIndex) {
  if (displayIndex >= recentWindowStart && displayIndex < recentWindowStart + recentWindow.size()) return true;
  if (displayIndex >= recentCount) return false;
  const size_t start = displayIndex / kRecentWindow * kRecentWindow;
  uint32_t before = RecentBooksStore::kNewest;
  size_t at = 0;
  if (recentWindow.size() == kRecentWindow && start == recentWindowStart + kRecentWindow) {
    before = recentWindow.back().seq;
    at = start;
  }
  std::vector<RecentBooksStore::Row> rows;
  rows.reserve(kRecentWindow);
  for (;;) {
    rows.clear();
    RECENT_BOOKS.rowsBefore(before, kRecentWindow, rows);
    if (at == start || rows.size() < kRecentWindow) break;
    before = rows.back().seq;
    at += rows.size();
  }
  recentWindow = std::move(rows);
  recentWindowStart = at;
  // A page drops the books gone from the card that it meets: the list may be shorter than it was counted.
  recentCount = RECENT_BOOKS.count();
  return displayIndex >= recentWindowStart && displayIndex < recentWindowStart + recentWindow.size();
}

void FileBrowserModel::clear() {
  releaseRamListing();
  filterQuery.clear();
  matches.clear();
  matches.shrink_to_fit();
  clearDeepSearch();
  if (fileIndex) fileIndex->close();
  fileIndex = nullptr;
}
