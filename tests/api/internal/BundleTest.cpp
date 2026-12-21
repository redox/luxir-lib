// The index bundle (src/c/bundle.h): an index built with no LuxirNode, written as one
// file, and opened again over a read callback, with no thread of its own.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <format>
#include <memory_resource>
#include <mutex>
#include <vector>

#define XXH_STATIC_LINKING_ONLY
#include <xxhash.h>

#include "bundle.h"
#include "internal.h"
#include "node_free_writer.h"

#include "luxir/api/build.h"
#include "luxir/query/ParseContext.h"
#include "luxir/query/ParseView.h"
#include "luxir/query/ProtobufQueryParser.h"
#include "luxir/query/Query.h"
#include "luxir/search/IndexReader.h"
#include "luxir/util/MemPool.h"

using namespace luxir;

namespace {

constexpr const char* SCHEMA = R"({"fields":{"body_t":{"type":"text"},"n_i":{"type":"int"}}})";
constexpr int DOCS = 500;  // every tenth is "round"

int threadCount() {
  int count = 0;
  if (DIR* dir = opendir("/proc/self/task")) {
    while (dirent* e = readdir(dir)) count += e->d_name[0] != '.';
    closedir(dir);
  }
  return count;
}

std::vector<std::byte> buildBundle(int docs = DOCS) {
  std::pmr::monotonic_buffer_resource mr;
  std::string json = R"({"docs":[)";
  for (int i = 0; i < docs; i++)
    json += std::format(R"({}{{"id":"{}","body_t":"{} number {}","n_i":{}}})", i ? "," : "", i,
                        i % 10 == 0 ? "round" : "plain", i, i);
  json += "]}";
  auto* request = api::build::allocMessage<api::UpdateRequest>(mr);
  std::string error;
  if (!api::read_json(*request, api::build::arenaStr(mr, json), mr, &error)) throw std::runtime_error(error);
  luxir_c::NodeFreeWriter writer(SCHEMA, 64, "");
  writer.submit(*request);
  writer.finish();
  std::vector<std::byte> out;
  luxir_c::writeBundle(writer.dir(), *writer.snapshot(), "id", [&](const void* data, size_t len) {
    auto* p = (const std::byte*)data;
    out.insert(out.end(), p, p + len);
  });
  return out;
}

// Every read the bundle makes, in order.
struct Reads {
  std::mutex mutex;
  std::vector<std::pair<uint64_t, size_t>> ops;
  uint64_t bytes = 0;
};

luxir_c::ReadFn readerOver(const std::vector<std::byte>& file, Reads& reads) {
  return [&file, &reads](void* buf, size_t len, uint64_t offset) {
    if (offset > file.size() || len > file.size() - offset) throw std::runtime_error("read past the end");
    std::memcpy(buf, file.data() + offset, len);
    std::lock_guard lock(reads.mutex);
    reads.ops.push_back({offset, len});
    reads.bytes += len;
  };
}

int64_t countHits(const std::shared_ptr<IndexReader>& reader, const std::string& json) {
  luxir_c::ReadSession session;  // cached reads pin through the request's scope
  MemPool pool;
  google::protobuf::Arena arena;
  std::pmr::monotonic_buffer_resource mr;
  auto* wire = api::build::allocMessage<api::Query>(mr);
  std::string error;
  if (!api::read_json(*wire, api::build::arenaStr(mr, json), mr, &error)) throw std::runtime_error(error);
  auto schema = reader->schema();
  auto viewReader = reader;
  ParseView view(*schema, nullptr, &viewReader, nullptr);
  ParseContext context(pool, *schema, arena, CoerceContext{}, "q", nullptr, &view);
  Query* query = ProtobufQueryParser(context).parse(*wire);
  if (query == nullptr) return 0;
  Query::Context ctx(pool, *reader);
  auto* weight = query->createWeight(ctx, Query::NEED_SCORES);
  int64_t hits = 0;
  for (auto& segment : ctx.topReader.segments()) {
    auto* scorer = weight->createScorer(pool, segment);
    if (scorer == nullptr) continue;
    for (int32_t d = scorer->next(); d != PostingsReader::END; d = scorer->next()) hits++;
  }
  return hits;
}

// The error code and message of f(), which must throw luxir_c::Error.
std::pair<int, std::string> errorOf(const std::function<void()>& f) {
  try {
    f();
  } catch (const luxir_c::Error& e) {
    return {e.code, e.message};
  }
  return {LUXIR_OK, ""};
}

void writeU64(std::vector<std::byte>& file, size_t at, uint64_t v) { std::memcpy(file.data() + at, &v, 8); }

uint64_t readU64(const std::vector<std::byte>& file, size_t at) {
  uint64_t v;
  std::memcpy(&v, file.data() + at, 8);
  return v;
}

}  // namespace

TEST(BundleTest, RoundTripSearchesThroughCallbacks) {
  auto file = buildBundle();
  Reads reads;
  auto reader = luxir_c::openBundle(readerOver(file, reads), file.size());
  ASSERT_EQ(reader->segments().size(), 1u);
  EXPECT_EQ(reader->maxDoc(), DOCS);
  EXPECT_EQ(countHits(reader, R"({"match":{"body_t":"round"}})"), DOCS / 10);
  EXPECT_EQ(countHits(reader, R"({"match":{"body_t":"number"}})"), DOCS);
}

TEST(BundleTest, OpenReadsTailFirst) {
  auto file = buildBundle();
  Reads reads;
  luxir_c::openBundle(readerOver(file, reads), file.size());
  ASSERT_FALSE(reads.ops.empty());
  EXPECT_EQ(reads.ops[0].first, file.size() - std::min<uint64_t>(file.size(), 65536));
}

TEST(BundleTest, ReadsAreRanged) {
  auto file = buildBundle(20000);  // well past the open's 64 KiB tail read
  Reads reads;
  auto reader = luxir_c::openBundle(readerOver(file, reads), file.size());
  uint64_t opened = reads.bytes;
  EXPECT_LT(opened, file.size());
  EXPECT_EQ(countHits(reader, R"({"match":{"n_i":7}})"), 1);
  EXPECT_LT(reads.bytes - opened, file.size() / 4) << file.size() << " bytes in the file";
}

TEST(BundleTest, NoThreadsStarted) {
  buildBundle();  // first use: plugins, allocators and the process-wide cache settle
  auto before = threadCount();
  auto file = buildBundle();
  Reads reads;
  auto reader = luxir_c::openBundle(readerOver(file, reads), file.size());
  EXPECT_EQ(countHits(reader, R"({"match":{"body_t":"round"}})"), DOCS / 10);
  EXPECT_EQ(threadCount(), before);
}

TEST(BundleTest, TruncatedFileIsFormatError) {
  auto file = buildBundle();
  Reads reads;
  for (uint64_t size : {(uint64_t)0, (uint64_t)10, (uint64_t)file.size() / 2, (uint64_t)file.size() - 1}) {
    auto [code, message] = errorOf([&] { luxir_c::openBundle(readerOver(file, reads), size); });
    EXPECT_EQ(code, LUXIR_E_FORMAT) << size << ": " << message;
  }
}

TEST(BundleTest, BadMagicIsFormatError) {
  auto file = buildBundle();
  file.back() = (std::byte)'Q';
  Reads reads;
  auto [code, message] = errorOf([&] { luxir_c::openBundle(readerOver(file, reads), file.size()); });
  EXPECT_EQ(code, LUXIR_E_FORMAT) << message;
}

TEST(BundleTest, OtherEngineVersionIsFormatError) {
  auto file = buildBundle();
  size_t trailer = file.size() - 32;
  uint64_t footerOffset = readU64(file, trailer), footerLength = readU64(file, trailer + 8);
  // footer = u32 format_version | u32 length | engine version bytes | ...
  size_t engine = (size_t)footerOffset + 8;
  ASSERT_EQ(std::memcmp(file.data() + engine, luxir_c::engineVersion().data(), luxir_c::engineVersion().size()), 0);
  file[engine] = file[engine] == (std::byte)'9' ? (std::byte)'8' : (std::byte)'9';
  writeU64(file, trailer + 16, XXH3_64bits(file.data() + footerOffset, (size_t)footerLength));
  Reads reads;
  auto [code, message] = errorOf([&] { luxir_c::openBundle(readerOver(file, reads), file.size()); });
  EXPECT_EQ(code, LUXIR_E_FORMAT) << message;
  EXPECT_NE(message.find("reindex"), std::string::npos) << message;
  EXPECT_NE(message.find(luxir_c::engineVersion()), std::string::npos) << message;
}

TEST(BundleTest, ComponentsRecordTheirXxh3) {
  auto file = buildBundle();
  Reads reads;
  auto footer = luxir_c::readFooter(readerOver(file, reads), file.size());
  ASSERT_FALSE(footer.components.empty());
  for (const auto& c : footer.components)
    EXPECT_EQ(c.xxh3, XXH3_64bits(file.data() + c.offset, (size_t)c.length)) << c.name;
}
