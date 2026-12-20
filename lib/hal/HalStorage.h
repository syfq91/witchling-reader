#pragma once

#include <Print.h>
#include <common/FsApiConstants.h>  // for oflag_t
#include <freertos/semphr.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class HalFile;

// Name of the file at the root of a per-book cache directory that holds user state rather than
// derived cache: the OPDS Progression sync config, written once at download by
// src/network/OpdsProgressionSync. Sections, thumbnails and progress are rebuildable from the
// book; the progression endpoint is not -- nothing rewrites it but another download -- so every
// cache wipe passes it to removeDir()'s keepFile.
inline constexpr const char* kBookCacheStateFile = "opds_sync.json";

class HalStorage {
 public:
  HalStorage();
  bool begin();
  bool ready() const;
  // Unmount cleanly on the way into deep sleep: flushes the FAT/directory cache
  // and ends the card session. Call it AFTER the sleep path's last write.
  void prepareForSleep();

  std::vector<String> listFiles(const char* path = "/", int maxFiles = 200);
  // Read the entire file at `path` into a String. Returns empty string on failure.
  String readFile(const char* path);
  // Low-memory helpers:
  // Stream the file contents to a `Print` (e.g. `Serial`, or any `Print`-derived object).
  // Returns true on success, false on failure.
  bool readFileToStream(const char* path, Print& out, size_t chunkSize = 256);
  // Read up to `bufferSize-1` bytes into `buffer`, null-terminating it. Returns bytes read.
  size_t readFileToBuffer(const char* path, char* buffer, size_t bufferSize, size_t maxBytes = 0);
  // Read the whole file at `path` into `out`. Unlike readFile(), the size is
  // checked against `cap` before anything is allocated, so an unexpectedly
  // large file fails instead of claiming the heap. Fails on missing,
  // directory, empty, above-`cap` and short-read files.
  bool readFileToString(const char* moduleName, const std::string& path, size_t cap, std::string& out);
  // Write a string to `path` on the SD card. Overwrites existing file.
  // Returns true on success.
  bool writeFile(const char* path, const String& content);
  // Ensure a directory exists, creating it if necessary. Returns true on success.
  bool ensureDirectoryExists(const char* path);

  HalFile open(const char* path, const oflag_t oflag = O_RDONLY);
  bool mkdir(const char* path, const bool pFlag = true);
  bool exists(const char* path);
  // exists() for a file that writeFile() saves (settings.json, the credential stores). writeFile() moves the old copy
  // to <path>.bak before it moves the new one in, so a power cut between the two leaves only the .bak, and a load
  // that asked exists() fell back to defaults that the next save then wrote over it. When `path` is missing, this
  // puts that copy back first. While the file is there it costs what exists() does.
  bool savedFileExists(const char* path);
  bool remove(const char* path);
  bool rename(const char* oldPath, const char* newPath);
  bool rmdir(const char* path);
  // Whether two paths name one file or folder. FAT compares names without case, so
  // "/Books/a.epub" and "/books/A.EPUB" are the same file, which comparing the strings misses.
  // False when either cannot be opened, `same` then false as well.
  bool areSameFile(const char* first, const char* second, bool& same);

  bool openFileForRead(const char* moduleName, const char* path, HalFile& file);
  bool openFileForRead(const char* moduleName, const std::string& path, HalFile& file);
  bool openFileForRead(const char* moduleName, const String& path, HalFile& file);
  bool openFileForWrite(const char* moduleName, const char* path, HalFile& file);
  bool openFileForWrite(const char* moduleName, const std::string& path, HalFile& file);
  bool openFileForWrite(const char* moduleName, const String& path, HalFile& file);
  // Opens an EXISTING file for reading and writing without truncating it, so a caller can seek
  // and rewrite part of it. openFileForWrite truncates, which is right for caches written in one
  // go and wrong for any store that grows in place (see FootnotePreviews, which appends note
  // text as the reader moves through a book). Fails when the file does not exist.
  bool openFileForUpdate(const char* moduleName, const char* path, HalFile& file);
  bool openFileForUpdate(const char* moduleName, const std::string& path, HalFile& file);
  // Deletes `path` and everything under it. With `keepFile`, a file of that name at the root of
  // `path` survives the wipe: the SDK takes `path` itself down with it, so the directory is then
  // recreated around the kept file. Fails if the wipe fails or that file cannot be put back.
  bool removeDir(const char* path, const char* keepFile = nullptr);
  // Copies srcPath to dstPath (replacing it). True only for a complete copy: on any failure,
  // a read error included, dstPath is removed rather than left half-written.
  bool copyFile(const char* moduleName, const std::string& srcPath, const char* dstPath);

  uint64_t sdTotalBytes() const;
  uint64_t sdUsedBytes();
  uint64_t sdFreeBytes();

  // Goes up whenever the firmware creates, removes, renames or opens for writing anything on the
  // card outside its own cache folder (/.crosspoint), and when a USB Drive session ends: whatever
  // was worked out from the card's contents before -- a folder's book count -- may no longer
  // hold. It errs towards going up: a write that changed nothing costs a recount, never a wrong
  // answer. Kept in RAM, so it means "since boot"; a card edited elsewhere while the device was
  // off or asleep (a wake is a boot) is not something it can see.
  uint32_t contentGeneration() const { return contentGeneration_.load(std::memory_order_relaxed); }

  static HalStorage& getInstance() { return instance; }

  class StorageLock;  // private class, used internally

 private:
  friend class HalFile;  // HalFile::rename() changes the card too

  void noteContentChange(const char* path);

  static HalStorage instance;

  bool initialized = false;
  SemaphoreHandle_t storageMutex = nullptr;
  std::atomic<uint32_t> contentGeneration_{0};
};

#define Storage HalStorage::getInstance()

class HalFile : public Print {
  friend class HalStorage;
  class Impl;
  // Frees an open's Impl, never the one every failed open shares (HalStorage.cpp).
  struct ImplDeleter {
    void operator()(Impl* impl) const;
  };
  // Null only in a handle that was never opened (or was moved from): an open always leaves an
  // Impl, a failed one too, so a handle may be closed whatever its open returned.
  std::unique_ptr<Impl, ImplDeleter> impl;
  explicit HalFile(Impl* impl);

 public:
  HalFile();
  ~HalFile();
  HalFile(HalFile&&);
  HalFile& operator=(HalFile&&);
  HalFile(const HalFile&) = delete;
  HalFile& operator=(const HalFile&) = delete;

  void flush();
  size_t getName(char* name, size_t len);
  size_t size();
  size_t fileSize();
  bool seek(size_t pos);
  bool seekCur(int64_t offset);
  bool seekSet(size_t offset);
  int available() const;
  size_t position() const;
  int read(void* buf, size_t count);
  int read();  // read a single byte

  uint64_t size64();
  uint64_t fileSize64();
  bool seek64(uint64_t pos);
  bool seekSet64(uint64_t offset);
  uint64_t position64() const;
  size_t write(const void* buf, size_t count);
  // Print's own write(buffer, size) sends the bytes one by one through write(uint8_t), each taking the storage
  // lock and SdFat's sector cache on its own. Anything that writes a file through a Print& went that way: the zip
  // extractor (CSS, the cover), BufferedPrint (every BMP the image converters write), ArduinoJson (state.json).
  // Measured on the X3, 2026-11-13: 37,031 calls for 36 KB of CSS at a book's first open.
  size_t write(const uint8_t* buf, size_t count) override;
  size_t write(uint8_t b) override;
  // Cuts the file, open for writing, to its first `length` bytes, and leaves the position there. False for a length
  // past its end.
  bool truncate(uint64_t length);
  bool rename(const char* newPath);
  bool getModifyDateTime(uint16_t* pdate, uint16_t* ptime);
  // The file's first cluster (0 while empty): tells a replaced file from the one it replaced.
  uint32_t firstCluster();
  bool getCreateDateTime(uint16_t* pdate, uint16_t* ptime);
  bool isDirectory() const;
  // Where the entry sits in its folder: two handles in one folder with the same index are the same entry, however
  // each was opened. One opened through an 8.3 alias does not know its long name (getName() gives the alias back),
  // while one from openNextFile() on the folder does, so this is how the long name behind an alias is found.
  uint32_t dirIndex() const;
  void rewindDirectory();
  bool close();
  // Whether the file is one run of clusters. On FAT32 SdFat walks the file's cluster chain once to find out and, when
  // it is, keeps that: every later seek then finds its cluster directly, where it walked the chain from the file's
  // start for any seek backwards (an exFAT file carries the fact itself). For a file read at scattered offsets for a
  // long time, as an SD-mode font is.
  bool detectContiguous();
  HalFile openNextFile();
  bool isOpen() const;
  operator bool() const;
};

// Only do renaming FsFile to HalFile if this header is included by downstream code
// The renaming is to allow using the thread-safe HalFile instead of the raw FsFile, without needing to change the
// downstream code
#ifndef HAL_STORAGE_IMPL
using FsFile = HalFile;
#endif

// Downstream code must use Storage instead of SdMan
#ifdef SdMan
#undef SdMan
#endif
