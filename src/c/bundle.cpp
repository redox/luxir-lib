// The index bundle: write, footer, open (bundle.h).
#include "bundle.h"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <memory_resource>
#include <mutex>
#include <set>

#define XXH_STATIC_LINKING_ONLY
#include <xxhash.h>

#include "bundle_directory.h"
#include "internal.h"
#include "version.h"

#include "luxir/index/CommitSnapshot.h"
#include "luxir/schema/SchemaCache.h"
#include "luxir/search/IndexReader.h"
#include "luxir/store/Manifest.h"
#include "luxir/store/ReadAccounts.h"
#include "luxir/store/ReadScope.h"
#include "luxir/store/ReadScopeBinding.h"
#include "luxir/store/cache/CacheDirectory.h"

namespace luxir_c {
namespace {

constexpr char MAGIC[8] = {'L', 'U', 'X', 'I', 'R', 'I', 'D', 'X'};
constexpr uint64_t COPY_CHUNK = 1 << 20;
constexpr uint64_t CACHE_BYTES = 512ull << 20;

[[noreturn]] void formatError(const std::string& message) { throw Error{LUXIR_E_FORMAT, message}; }

void putU32(std::string& out, uint32_t v) { out.append((const char*)&v, 4); }
void putU64(std::string& out, uint64_t v) { out.append((const char*)&v, 8); }
void putStr(std::string& out, std::string_view s) {
  putU32(out, (uint32_t)s.size());
  out.append(s);
}

// Bounds-checked little-endian reads of a footer.
struct Cursor {
  const std::byte* p;
  size_t left;
  void need(size_t n) {
    if (n > left) formatError("corrupt index file: footer ends early");
  }
  uint32_t u32() {
    uint32_t v;
    need(4);
    std::memcpy(&v, p, 4);
    p += 4, left -= 4;
    return v;
  }
  uint64_t u64() {
    uint64_t v;
    need(8);
    std::memcpy(&v, p, 8);
    p += 8, left -= 8;
    return v;
  }
  std::string str() {
    size_t n = u32();
    need(n);
    std::string s((const char*)p, n);
    p += n, left -= n;
    return s;
  }
};

// Reads [offset, offset + length) of a file synchronously.
void readRange(luxir::ReadSource& source, uint64_t offset, uint64_t length, char* dest) {
  luxir::ReadOp op{.offset = offset, .length = length, .dest = dest};
  std::mutex mutex;
  std::condition_variable cv;
  bool finished = false;
  std::exception_ptr error;
  source.read(std::span(&op, 1), [&](size_t, std::exception_ptr e) {
    std::lock_guard lock(mutex);
    error = e;
    finished = true;
    cv.notify_one();
  });
  std::unique_lock lock(mutex);
  cv.wait(lock, [&] { return finished; });
  if (error) std::rethrow_exception(error);
}

// The cache every open bundle shares: no background thread (headroom off, no reserve).
std::shared_ptr<luxir::CacheStorage> cacheStorage() {
  static auto storage = [] {
    luxir::cache::CacheOptions options;
    options.capacityBytes = CACHE_BYTES;
    options.headroom = false;
    options.reclaimReserveBytes = 0;
    return std::make_shared<luxir::CacheStorage>(options, std::make_shared<luxir::StorageMemory>(CACHE_BYTES));
  }();
  return storage;
}

// What the returned reader keeps alive.
struct OpenedBundle {
  std::shared_ptr<luxir::Directory> dir;
  std::shared_ptr<const luxir::CommitSnapshot> snapshot;
  std::unique_ptr<luxir::IndexReader> reader;
};

}  // namespace

// Pins a request holds: counted, no ceiling (the cache's capacity bounds them).
class SessionPins final : public luxir::PinAccount {
  std::atomic<uint64_t> retained = 0;

public:
  void charge(uint64_t bytes) override { retained.fetch_add(bytes, std::memory_order_relaxed); }
  void release(uint64_t bytes) noexcept override { retained.fetch_sub(bytes, std::memory_order_relaxed); }
  bool allowsResidentRead() const noexcept override { return true; }
  uint64_t pinnedBytes() const noexcept override { return retained.load(std::memory_order_relaxed); }
};

struct ReadSession::Impl {
  std::shared_ptr<SessionPins> pins = std::make_shared<SessionPins>();
  luxir::ReadScope scope{luxir::ReadRole::REQUEST, pins};
  luxir::ReadFrameBinding binding{luxir::ReadFrame::independent(&scope)};
};

ReadSession::ReadSession() : impl(std::make_unique<Impl>()) {}
ReadSession::~ReadSession() = default;

std::string engineVersion() { return LUXIR_C_VERSION; }

void writeBundle(luxir::Directory& dir, const luxir::CommitSnapshot& snapshot, std::string_view rowKey,
                 const std::function<void(const void*, size_t)>& sink) {
  std::pmr::monotonic_buffer_resource arena;
  auto info = luxir::Manifest::decode(snapshot.bytes, arena);
  std::vector<Component> components;
  std::set<std::string, std::less<>> seen;
  uint64_t offset = 0;
  std::vector<char> buffer;
  for (const auto& file : snapshot.files) {
    if (!seen.insert(file.name).second) continue;
    auto source = dir.openSource(file.name, {.size = file.size});
    if (source->size() != file.size) throw Error{LUXIR_E_INTERNAL, "index file " + file.name + " changed size"};
    buffer.resize((size_t)std::min(file.size, COPY_CHUNK));
    XXH3_state_t hash;
    XXH3_64bits_reset(&hash);
    for (uint64_t at = 0; at < file.size; at += COPY_CHUNK) {
      uint64_t n = std::min(COPY_CHUNK, file.size - at);
      readRange(*source, at, n, buffer.data());
      XXH3_64bits_update(&hash, buffer.data(), (size_t)n);
      sink(buffer.data(), (size_t)n);
    }
    components.push_back({file.name, offset, file.size, XXH3_64bits_digest(&hash)});
    offset += file.size;
  }
  std::string footer;
  putU32(footer, FORMAT_VERSION);
  putStr(footer, engineVersion());
  putStr(footer, std::string_view((const char*)snapshot.bytes->data(), snapshot.bytes->size()));
  putStr(footer, info.schema_file.name);
  putStr(footer, rowKey);
  putU32(footer, (uint32_t)components.size());
  for (const auto& c : components) {
    putStr(footer, c.name);
    putU64(footer, c.offset);
    putU64(footer, c.length);
    putU64(footer, c.xxh3);
  }
  std::string trailer;
  putU64(trailer, offset);
  putU64(trailer, footer.size());
  putU64(trailer, XXH3_64bits(footer.data(), footer.size()));
  trailer.append(MAGIC, sizeof MAGIC);
  sink(footer.data(), footer.size());
  sink(trailer.data(), trailer.size());
}

BundleFooter readFooter(const ReadFn& read, uint64_t size) {
  if (size < TRAILER_BYTES) formatError("not an index file: " + std::to_string(size) + " bytes");
  uint64_t tailBytes = std::min(size, TAIL_READ_BYTES);
  std::vector<std::byte> tail((size_t)tailBytes);
  read(tail.data(), tail.size(), size - tailBytes);
  const std::byte* trailer = tail.data() + tail.size() - TRAILER_BYTES;
  if (std::memcmp(trailer + 24, MAGIC, sizeof MAGIC) != 0) formatError("not an index file: bad magic");
  uint64_t footerOffset, footerLength, checksum;
  std::memcpy(&footerOffset, trailer, 8);
  std::memcpy(&footerLength, trailer + 8, 8);
  std::memcpy(&checksum, trailer + 16, 8);
  if (footerOffset > size || footerLength > size - footerOffset || footerOffset + footerLength != size - TRAILER_BYTES)
    formatError("corrupt index file: footer out of range");
  std::vector<std::byte> footerBytes;
  const std::byte* footer;
  if (footerOffset >= size - tailBytes) {
    footer = tail.data() + (footerOffset - (size - tailBytes));
  } else {
    footerBytes.resize((size_t)footerLength);
    read(footerBytes.data(), footerBytes.size(), footerOffset);
    footer = footerBytes.data();
  }
  if (XXH3_64bits(footer, (size_t)footerLength) != checksum) formatError("corrupt index file: footer checksum mismatch");

  Cursor in{footer, (size_t)footerLength};
  BundleFooter out;
  out.formatVersion = in.u32();
  if (out.formatVersion != FORMAT_VERSION)
    formatError("index file format " + std::to_string(out.formatVersion) + ", this engine reads format " +
                std::to_string(FORMAT_VERSION) + ": reindex");
  out.engineVersion = in.str();
  if (out.engineVersion != engineVersion())
    formatError("index built by engine " + out.engineVersion + ", this is engine " + engineVersion() +
                ": reindex with this version");
  auto manifest = in.str();
  out.manifest.resize(manifest.size());
  std::memcpy(out.manifest.data(), manifest.data(), manifest.size());
  out.schemaFile = in.str();
  out.rowKey = in.str();
  uint32_t n = in.u32();
  for (uint32_t i = 0; i < n; i++) {
    Component c;
    c.name = in.str();
    c.offset = in.u64();
    c.length = in.u64();
    c.xxh3 = in.u64();
    if (c.offset > footerOffset || c.length > footerOffset - c.offset)
      formatError("corrupt index file: component " + c.name + " out of range");
    out.components.push_back(std::move(c));
  }
  return out;
}

std::shared_ptr<luxir::IndexReader> openBundle(ReadFn read, uint64_t size, BundleFooter* footerOut) {
  auto footer = readFooter(read, size);
  if (footerOut != nullptr) *footerOut = footer;
  auto opened = std::make_shared<OpenedBundle>();
  auto bundle = std::make_shared<BundleDirectory>(read, footer.components);
  auto storage = cacheStorage();
  opened->dir = std::make_shared<luxir::CacheDirectory>(bundle, storage, storage->memory());
  auto bytes = std::make_shared<const std::vector<std::byte>>(std::move(footer.manifest));
  std::pmr::monotonic_buffer_resource arena;
  try {
    auto info = luxir::Manifest::decode(bytes, arena);
    if (info.schema_file.name != footer.schemaFile) formatError("corrupt index file: schema file mismatch");
    luxir::SchemaCache schemas;
    auto schema = schemas.load(*opened->dir, info);
    opened->snapshot = luxir::CommitSnapshot::fromBytes(bytes, std::move(schema));
  } catch (const Error&) {
    throw;
  } catch (const std::exception& e) {
    formatError(std::string("corrupt index file: ") + e.what());
  }
  opened->reader = std::make_unique<luxir::IndexReader>(*opened->dir, *opened->snapshot);
  return std::shared_ptr<luxir::IndexReader>(opened, opened->reader.get());
}

}  // namespace luxir_c
