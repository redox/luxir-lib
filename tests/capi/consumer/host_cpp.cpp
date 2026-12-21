// A C++ host of the C archive, built by clang++ against the host's own C++ runtime. The
// archive carries a hidden copy of GCC's runtime; the host must keep its own: exceptions,
// locale-aware iostreams and inline functions resolve to the host, never to the archive.
#include <luxir_lib/luxir.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// An inline function with an engine inline's mangled name: the host's definition wins.
namespace luxir {
[[gnu::noinline]] inline double sortableInt64ToDouble(int64_t) { return 42.0; }
}  // namespace luxir

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "capi_host_cpp: FAILED %s (%s)\n", what, luxir_last_error_message());
    failures++;
  }
}

// rid (UInt64) and title (Utf8) over vectors the Columns object owns.
struct Columns {
  std::vector<uint64_t> rids;
  std::vector<int32_t> offsets{0};
  std::string text;
  const void* ridBuffers[2] = {nullptr, nullptr};
  const void* titleBuffers[3] = {nullptr, nullptr, nullptr};
  ArrowArray ridArray{}, titleArray{}, batch{};
  ArrowArray* children[2] = {&ridArray, &titleArray};
  ArrowSchema ridSchema{}, titleSchema{}, schema{};
  ArrowSchema* schemaChildren[2] = {&ridSchema, &titleSchema};

  explicit Columns(int n) {
    for (int i = 0; i < n; i++) {
      rids.push_back(1000 + (uint64_t)i);
      text += (i % 10 == 0 ? "round " : "plain ") + std::to_string(i);
      offsets.push_back((int32_t)text.size());
    }
    ridBuffers[1] = rids.data();
    titleBuffers[1] = offsets.data();
    titleBuffers[2] = text.data();
    ridArray = {n, 0, 0, 2, 0, ridBuffers, nullptr, nullptr, &noRelease, nullptr};
    titleArray = {n, 0, 0, 3, 0, titleBuffers, nullptr, nullptr, &noRelease, nullptr};
    batch = {n, 0, 0, 1, 2, nullptr, children, nullptr, &noRelease, nullptr};
    static const void* none[1] = {nullptr};
    batch.buffers = none;
    ridSchema = {"L", "rid", nullptr, 0, 0, nullptr, nullptr, &noReleaseSchema, nullptr};
    titleSchema = {"u", "title", nullptr, 0, 0, nullptr, nullptr, &noReleaseSchema, nullptr};
    schema = {"+s", "", nullptr, 0, 2, schemaChildren, nullptr, &noReleaseSchema, nullptr};
  }
  static void noRelease(ArrowArray* a) { a->release = nullptr; }
  static void noReleaseSchema(ArrowSchema* s) { s->release = nullptr; }
};

struct Buffer {
  std::vector<uint8_t> bytes;
  static int write(void* ctx, const void* data, size_t len) {
    auto& b = static_cast<Buffer*>(ctx)->bytes;
    b.insert(b.end(), (const uint8_t*)data, (const uint8_t*)data + len);
    return 0;
  }
  static int read(void* ctx, void* buf, size_t len, uint64_t offset) {
    auto& b = static_cast<Buffer*>(ctx)->bytes;
    if (offset > b.size() || len > b.size() - offset) return 1;
    std::memcpy(buf, b.data() + offset, len);
    return 0;
  }
};

uint64_t roundTitles() {
  Columns columns(100);
  luxir_build_options options{};
  options.row_key_column = "rid";
  luxir_builder* builder = luxir_builder_new(&columns.schema, &options);
  check(builder != nullptr, "luxir_builder_new");
  if (builder == nullptr) return 0;
  check(luxir_builder_add(builder, &columns.batch) == LUXIR_OK, "luxir_builder_add");
  Buffer file;
  luxir_writer writer{&file, &Buffer::write};
  luxir_build_info info{};
  check(luxir_builder_finish(builder, &writer, &info) == LUXIR_OK, "luxir_builder_finish");
  std::string schema = info.schema_json != nullptr ? info.schema_json : "";
  luxir_builder_free(builder);
  luxir_reader reader{&file, file.bytes.size(), &Buffer::read};
  luxir_index* index = luxir_index_open(&reader);
  check(index != nullptr, "luxir_index_open");
  std::string json = R"({"match":{"title":"round"}})";
  luxir_query* query = luxir_query_prepare(schema.c_str(), json.data(), json.size());
  check(query != nullptr, "luxir_query_prepare");
  uint64_t n = 0;
  if (index != nullptr && query != nullptr) check(luxir_count(index, query, 0, 0, &n) == LUXIR_OK, "luxir_count");
  luxir_query_free(query);
  luxir_index_close(index);
  return n;
}

}  // namespace

int main() {
  check(luxir_version() != nullptr && *luxir_version() != 0, "luxir_version");
  check(roundTitles() == 10, "10 round titles");

  // The host's exceptions unwind through the host's runtime, after the archive ran.
  try {
    throw std::runtime_error("host exception");
  } catch (const std::exception& e) {
    check(std::string(e.what()) == "host exception", "host exception caught");
  }

  // The host's iostreams and locale.
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << 1234567.5 << ' ' << std::setprecision(3) << 3.14159 << ' ' << std::hex << 255;
  check(out.str() == "1.23457e+06 3.14 ff", "classic-locale formatting");

  check(luxir::sortableInt64ToDouble(0) == 42.0, "host inline wins");

  if (failures != 0) return 1;
  std::printf("capi_host_cpp: OK\n");
  return 0;
}
