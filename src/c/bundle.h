// The index bundle: one immutable file holding a committed index, written once,
// sequentially, and read back through ranged reads (a luxir_reader).
//
//   [component payloads][footer][trailer]
//   footer  = u32 format_version | str engine_version | bytes manifest | str schema_file
//           | str row_key | u32 n | n x (str name, u64 offset, u64 length, u64 xxh3_64)
//           (str/bytes = u32 length + raw)
//   trailer = u64 footer_offset | u64 footer_length | u64 xxh3_64(footer) | "LUXIRIDX"
// Little-endian throughout.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace luxir {
class Directory;
class IndexReader;
struct CommitSnapshot;
}  // namespace luxir

namespace luxir_c {

constexpr uint32_t FORMAT_VERSION = 1;
constexpr uint64_t TRAILER_BYTES = 32;
constexpr uint64_t TAIL_READ_BYTES = 64 * 1024;

// The engine an index file is bound to: luxir_version().
std::string engineVersion();

// Reads len bytes at offset into buf; throws on failure. Called from several threads.
using ReadFn = std::function<void(void* buf, size_t len, uint64_t offset)>;

struct Component {
  std::string name;
  uint64_t offset;
  uint64_t length;
  uint64_t xxh3;  // of the component's bytes; recorded at build time, not checked on open
};

struct BundleFooter {
  uint32_t formatVersion;
  std::string engineVersion;
  std::vector<std::byte> manifest;
  std::string schemaFile;
  std::string rowKey;  // the column search returns as each hit's row key
  std::vector<Component> components;
};

// Streams every file the snapshot names, then the footer and trailer, to sink.
void writeBundle(luxir::Directory& dir, const luxir::CommitSnapshot& snapshot, std::string_view rowKey,
                 const std::function<void(const void*, size_t)>& sink);

// One tail read of min(size, 64 KiB), a second only for a larger footer. Throws
// Error{LUXIR_E_FORMAT} for anything but a bundle this engine wrote.
BundleFooter readFooter(const ReadFn& read, uint64_t size);

// Binds a request ReadScope to the calling thread for its lifetime: searches of a
// bundle read through the cache, which pins under the bound scope. One per request,
// on the thread that runs it.
class ReadSession {
  struct Impl;
  std::unique_ptr<Impl> impl;

public:
  ReadSession();
  ~ReadSession();
  ReadSession(const ReadSession&) = delete;
  ReadSession& operator=(const ReadSession&) = delete;
};

// A reader over the bundle; it keeps its directory (and read) alive. footer, when
// given, receives the bundle's footer.
std::shared_ptr<luxir::IndexReader> openBundle(ReadFn read, uint64_t size, BundleFooter* footer = nullptr);

}  // namespace luxir_c
