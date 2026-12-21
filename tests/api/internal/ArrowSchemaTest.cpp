// Arrow to luxir: the schema derived from an Arrow schema (arrow_schema.h) and the
// documents built from a batch (arrow_rows.h).
#include <gtest/gtest.h>

#include <cstring>
#include <deque>
#include <memory_resource>
#include <string>
#include <vector>

#include "arrow_rows.h"
#include "arrow_schema.h"
#include "internal.h"

#include "luxir/api/build.h"
#include "luxir/schema/Schema.h"

using namespace luxir;

namespace {

// Arrow C structs over test-owned buffers (nothing here is released through them).
struct Arrow {
  std::deque<ArrowSchema> schemas;
  std::deque<ArrowArray> arrays;
  std::deque<std::vector<ArrowSchema*>> schemaKids;
  std::deque<std::vector<ArrowArray*>> arrayKids;
  std::deque<std::vector<const void*>> buffers;
  std::deque<std::string> strings;

  ArrowSchema* schema(const std::string& format, const std::string& name, std::vector<ArrowSchema*> kids = {}) {
    auto& s = schemas.emplace_back();
    s.format = strings.emplace_back(format).c_str();
    s.name = strings.emplace_back(name).c_str();
    s.flags = ARROW_FLAG_NULLABLE;
    s.n_children = (int64_t)kids.size();
    s.children = schemaKids.emplace_back(std::move(kids)).data();
    return &s;
  }
  ArrowArray* array(int64_t length, std::vector<const void*> bufs, std::vector<ArrowArray*> kids = {},
                    int64_t nullCount = 0) {
    auto& a = arrays.emplace_back();
    a.length = length;
    a.null_count = nullCount;
    a.n_buffers = (int64_t)bufs.size();
    a.buffers = buffers.emplace_back(std::move(bufs)).data();
    a.n_children = (int64_t)kids.size();
    a.children = arrayKids.emplace_back(std::move(kids)).data();
    return &a;
  }
  // A struct schema of single-format columns.
  ArrowSchema* table(const std::vector<std::pair<std::string, std::string>>& columns) {
    std::vector<ArrowSchema*> kids;
    for (const auto& [name, format] : columns) kids.push_back(schema(format, name));
    return schema("+s", "", kids);
  }
};

// A schema JSON in upstream's canonical form, for comparison.
std::string canonical(const std::string& json) {
  std::pmr::monotonic_buffer_resource mr;
  auto* def = api::build::allocMessage<api::SchemaDef>(mr);
  std::string error, out;
  if (!api::read_json(*def, api::build::arenaStr(mr, json), mr, &error)) return "unparsable: " + error + ": " + json;
  api::write_json(*def, out);
  return out;
}

std::pair<int, std::string> errorOf(const std::function<void()>& f) {
  try {
    f();
  } catch (const luxir_c::Error& e) {
    return {e.code, e.message};
  }
  return {LUXIR_OK, ""};
}

const api::Val* field(const api::Map& doc, std::string_view name) {
  for (const auto& [key, value] : doc.fields)
    if (key == name) return value.pointer();
  return nullptr;
}

template <class T>
T valueOf(const api::Map& doc, std::string_view name) {
  auto* v = field(doc, name);
  if (v == nullptr) throw std::runtime_error("no field " + std::string(name));
  return std::get<T>(v->kind);
}

}  // namespace

TEST(ArrowSchemaTest, MapsEveryType) {
  Arrow arrow;
  auto* vec = arrow.schema("+w:4", "vec", {arrow.schema("f", "item")});
  std::vector<ArrowSchema*> kids;
  for (auto [name, format] : std::vector<std::pair<const char*, const char*>>{
           {"rid", "L"}, {"tu", "u"}, {"tbig", "U"}, {"i8", "c"}, {"i16", "s"}, {"i32", "i"}, {"i64", "l"},
           {"u8", "C"}, {"u16", "S"}, {"u32", "I"}, {"u64", "L"}, {"f16", "e"}, {"f32", "f"}, {"f64", "g"},
           {"flag", "b"}, {"day", "tdD"}, {"dayms", "tdm"}, {"tss", "tss:"}, {"tsms", "tsm:UTC"},
           {"tsus", "tsu:"}, {"tsns", "tsn:Europe/Paris"}})
    kids.push_back(arrow.schema(format, name));
  kids.push_back(vec);
  auto* schema = arrow.schema("+s", "", kids);

  auto json = luxir_c::deriveSchemaJson(*schema, "rid", "");
  const char* rangeInt = R"({"type":"int","index":"range"})";
  const char* date = R"({"type":"date","index":"range"})";
  const char* dateNs = R"({"type":"date","unit":"ns","index":"range"})";
  std::string expected = std::string(R"({"append_only":{"enabled":true},"fields":{)") +
                         R"("rid":{"type":"int","index":"none","column":true},)" +
                         R"("tu":{"type":"text"},"tbig":{"type":"text"},)" + R"("i8":)" + rangeInt + R"(,"i16":)" +
                         rangeInt + R"(,"i32":)" + rangeInt + R"(,"i64":)" + rangeInt + R"(,"u8":)" + rangeInt +
                         R"(,"u16":)" + rangeInt + R"(,"u32":)" + rangeInt + R"(,"u64":)" + rangeInt +
                         R"(,"f16":{"type":"float","index":"range"},"f32":{"type":"float","index":"range"},)" +
                         R"("f64":{"type":"double","index":"range"},"flag":{"type":"boolean","index":"match"},)" +
                         R"("day":{"type":"local_date","index":"range"},"dayms":)" + date + R"(,"tss":)" + date +
                         R"(,"tsms":)" + date + R"(,"tsus":)" + dateNs + R"(,"tsns":)" + dateNs +
                         R"(,"vec":{"type":"vector","dims":4,"metric":"cosine"}}})";
  EXPECT_EQ(canonical(json), canonical(expected));

  // And the engine accepts it.
  std::pmr::monotonic_buffer_resource mr;
  auto* def = api::build::allocMessage<api::SchemaDef>(mr);
  ASSERT_TRUE(api::read_json(*def, api::build::arenaStr(mr, json), mr));
  EXPECT_NO_THROW(Schema::fromProto(*def));
}

TEST(ArrowSchemaTest, RowKeyColumn) {
  Arrow arrow;
  for (const char* format : {"L", "l"}) {
    auto json = luxir_c::deriveSchemaJson(*arrow.table({{"rid", format}, {"body", "u"}}), "rid", "");
    EXPECT_EQ(canonical(json),
              canonical(R"({"append_only":{"enabled":true},"fields":{"rid":{"type":"int","index":"none","column":true},)"
                        R"("body":{"type":"text"}}})"))
        << format;
  }
}

// Spec 6.4: the row key is not searchable unless overridden. The override may index it,
// never stop it being a single int column, which is what search reads row keys from.
TEST(ArrowSchemaTest, RowKeyOverrideIndexesIt) {
  Arrow arrow;
  auto* schema = arrow.table({{"rid", "L"}, {"body", "u"}});
  auto json = luxir_c::deriveSchemaJson(*schema, "rid", R"({"fields":{"rid":{"index":"range"}}})");
  EXPECT_EQ(canonical(json),
            canonical(R"({"append_only":{"enabled":true},"fields":{"rid":{"type":"int","index":"range","column":true},)"
                      R"("body":{"type":"text"}}})"));
  for (const char* bad : {R"({"fields":{"rid":{"type":"string"}}})", R"({"fields":{"rid":{"column":false}}})"}) {
    auto [code, message] = errorOf([&] { luxir_c::deriveSchemaJson(*schema, "rid", bad); });
    EXPECT_EQ(code, LUXIR_E_INVALID_ARGUMENT) << bad;
    EXPECT_NE(message.find("row key"), std::string::npos) << message;
  }
}

TEST(ArrowSchemaTest, MissingRowKeyIsInvalid) {
  Arrow arrow;
  auto* schema = arrow.table({{"rid", "L"}, {"body", "u"}});
  auto [code, message] = errorOf([&] { luxir_c::deriveSchemaJson(*schema, "nope", ""); });
  EXPECT_EQ(code, LUXIR_E_INVALID_ARGUMENT);
  EXPECT_NE(message.find("nope"), std::string::npos) << message;
  auto [code2, message2] = errorOf([&] { luxir_c::deriveSchemaJson(*schema, "body", ""); });
  EXPECT_EQ(code2, LUXIR_E_INVALID_ARGUMENT) << message2;
}

TEST(ArrowSchemaTest, UnsupportedTypeIsInvalid) {
  Arrow arrow;
  auto* schema = arrow.table({{"rid", "L"}, {"tags", "+m"}});
  auto [code, message] = errorOf([&] { luxir_c::deriveSchemaJson(*schema, "rid", ""); });
  EXPECT_EQ(code, LUXIR_E_INVALID_ARGUMENT);
  EXPECT_NE(message.find("column tags: unsupported Arrow type +m"), std::string::npos) << message;
  // An override makes it acceptable: the column is then the override's business.
  EXPECT_NO_THROW(luxir_c::deriveSchemaJson(*schema, "rid", R"({"fields":{"tags":{"type":"string"}}})"));
}

TEST(ArrowSchemaTest, OverrideReplacesField) {
  Arrow arrow;
  auto json = luxir_c::deriveSchemaJson(*arrow.table({{"rid", "L"}, {"title", "u"}}), "rid",
                                        R"({"fields":{"title":{"type":"string"}}})");
  EXPECT_EQ(canonical(json),
            canonical(R"({"append_only":{"enabled":true},"fields":{"rid":{"type":"int","index":"none","column":true},)"
                      R"("title":{"type":"string"}}})"));
}

TEST(ArrowSchemaTest, OverrideUnknownColumnIsInvalid) {
  Arrow arrow;
  auto* schema = arrow.table({{"rid", "L"}, {"title", "u"}});
  auto [code, message] =
      errorOf([&] { luxir_c::deriveSchemaJson(*schema, "rid", R"({"fields":{"other":{"type":"string"}}})"); });
  EXPECT_EQ(code, LUXIR_E_INVALID_ARGUMENT);
  EXPECT_NE(message.find("other"), std::string::npos) << message;
}

TEST(ArrowRowsTest, SlicedArrayWithNulls) {
  Arrow arrow;
  uint64_t rids[] = {10, 11, 12, 13, 14, 15};
  int32_t offsets[] = {0, 1, 2, 3, 3, 4, 5};  // row 3 is null
  const char* data = "abcef";
  uint8_t valid = 0xff & ~(1u << 3);
  auto* schema = arrow.table({{"rid", "L"}, {"body", "u"}});
  auto* batch = arrow.array(6, {nullptr}, {arrow.array(6, {nullptr, rids}), arrow.array(6, {&valid, offsets, data}, {}, 1)});
  batch->offset = 2;
  batch->length = 3;

  std::pmr::monotonic_buffer_resource mr;
  auto* request = api::build::allocMessage<api::UpdateRequest>(mr);
  luxir_c::appendRows(*schema, *batch, "rid", *request, mr);
  ASSERT_EQ(request->docs.size(), 3u);
  EXPECT_EQ(valueOf<int64_t>(request->docs[0], "rid"), 12);
  EXPECT_EQ(valueOf<std::string_view>(request->docs[0], "body"), "c");
  EXPECT_EQ(valueOf<int64_t>(request->docs[1], "rid"), 13);
  EXPECT_EQ(field(request->docs[1], "body"), nullptr);
  EXPECT_EQ(valueOf<std::string_view>(request->docs[2], "body"), "e");

  // A second batch appends.
  luxir_c::appendRows(*schema, *batch, "rid", *request, mr);
  EXPECT_EQ(request->docs.size(), 6u);
  EXPECT_EQ(valueOf<int64_t>(request->docs[5], "rid"), 14);
}

TEST(ArrowRowsTest, TimestampUnits) {
  Arrow arrow;
  uint64_t rids[] = {1};
  int64_t us[] = {1000}, ms[] = {5}, s[] = {7}, ns[] = {9};
  int32_t days[] = {19358};  // 2023-01-01
  auto* schema = arrow.table({{"rid", "L"}, {"us", "tsu:"}, {"ms", "tsm:"}, {"s", "tss:"}, {"ns", "tsn:"}, {"d", "tdD"}});
  auto* batch = arrow.array(1, {nullptr},
                            {arrow.array(1, {nullptr, rids}), arrow.array(1, {nullptr, us}), arrow.array(1, {nullptr, ms}),
                             arrow.array(1, {nullptr, s}), arrow.array(1, {nullptr, ns}), arrow.array(1, {nullptr, days})});
  std::pmr::monotonic_buffer_resource mr;
  auto* request = api::build::allocMessage<api::UpdateRequest>(mr);
  luxir_c::appendRows(*schema, *batch, "rid", *request, mr);
  ASSERT_EQ(request->docs.size(), 1u);
  EXPECT_EQ(valueOf<int64_t>(request->docs[0], "us"), 1000000);
  EXPECT_EQ(valueOf<int64_t>(request->docs[0], "ms"), 5);
  EXPECT_EQ(valueOf<int64_t>(request->docs[0], "s"), 7000);
  EXPECT_EQ(valueOf<int64_t>(request->docs[0], "ns"), 9);
  EXPECT_EQ(valueOf<std::string_view>(request->docs[0], "d"), "2023-01-01");
}

TEST(ArrowRowsTest, UInt64AboveInt64MaxIsInvalid) {
  Arrow arrow;
  uint64_t rids[] = {1, 2};
  uint64_t big[] = {5, (uint64_t)INT64_MAX + 1};
  auto* schema = arrow.table({{"rid", "L"}, {"n", "L"}});
  auto* batch = arrow.array(2, {nullptr}, {arrow.array(2, {nullptr, rids}), arrow.array(2, {nullptr, big})});
  std::pmr::monotonic_buffer_resource mr;
  auto* request = api::build::allocMessage<api::UpdateRequest>(mr);
  auto [code, message] = errorOf([&] { luxir_c::appendRows(*schema, *batch, "rid", *request, mr); });
  EXPECT_EQ(code, LUXIR_E_INVALID_ARGUMENT);
  EXPECT_NE(message.find("n"), std::string::npos) << message;
}
