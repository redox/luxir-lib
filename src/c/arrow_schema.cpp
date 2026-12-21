// deriveSchemaJson (arrow_schema.h).
#include "arrow_schema.h"

#include <charconv>
#include <cstring>
#include <map>
#include <memory_resource>

#include "internal.h"

#include "luxir/api/build.h"

namespace luxir_c {
namespace {

[[noreturn]] void invalid(const std::string& message) { throw Error{LUXIR_E_INVALID_ARGUMENT, message}; }

bool startsWith(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }

void appendJsonString(std::string& out, std::string_view s) {
  out += '"';
  for (char c : s) {
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if ((unsigned char)c < 0x20) {
      char buf[8];
      std::snprintf(buf, sizeof buf, "\\u%04x", (unsigned)(unsigned char)c);
      out += buf;
    } else {
      out += c;
    }
  }
  out += '"';
}

const char* fieldDef(ArrowColumnType type) {
  switch (type.kind) {
    case ArrowKind::UTF8:
    case ArrowKind::LARGE_UTF8: return R"({"type":"text"})";
    case ArrowKind::INT8:
    case ArrowKind::INT16:
    case ArrowKind::INT32:
    case ArrowKind::INT64:
    case ArrowKind::UINT8:
    case ArrowKind::UINT16:
    case ArrowKind::UINT32:
    case ArrowKind::UINT64: return R"({"type":"int","index":"range"})";
    case ArrowKind::FLOAT16:
    case ArrowKind::FLOAT32: return R"({"type":"float","index":"range"})";
    case ArrowKind::FLOAT64: return R"({"type":"double","index":"range"})";
    case ArrowKind::BOOL: return R"({"type":"boolean","index":"match"})";
    case ArrowKind::DATE32: return R"({"type":"local_date","index":"range"})";
    case ArrowKind::DATE64:
    case ArrowKind::TS_S:
    case ArrowKind::TS_MS: return R"({"type":"date","index":"range"})";
    case ArrowKind::TS_US:
    case ArrowKind::TS_NS: return R"({"type":"date","unit":"ns","index":"range"})";
    default: return nullptr;
  }
}

}  // namespace

ArrowColumnType classify(const ArrowSchema& column) {
  std::string_view f = column.format != nullptr ? column.format : "";
  static const std::map<std::string_view, ArrowKind> simple = {
      {"u", ArrowKind::UTF8},     {"U", ArrowKind::LARGE_UTF8}, {"c", ArrowKind::INT8},    {"s", ArrowKind::INT16},
      {"i", ArrowKind::INT32},    {"l", ArrowKind::INT64},      {"C", ArrowKind::UINT8},   {"S", ArrowKind::UINT16},
      {"I", ArrowKind::UINT32},   {"L", ArrowKind::UINT64},     {"e", ArrowKind::FLOAT16}, {"f", ArrowKind::FLOAT32},
      {"g", ArrowKind::FLOAT64},  {"b", ArrowKind::BOOL},       {"tdD", ArrowKind::DATE32}, {"tdm", ArrowKind::DATE64}};
  if (auto it = simple.find(f); it != simple.end()) return {it->second};
  if (startsWith(f, "tss:")) return {ArrowKind::TS_S};
  if (startsWith(f, "tsm:")) return {ArrowKind::TS_MS};
  if (startsWith(f, "tsu:")) return {ArrowKind::TS_US};
  if (startsWith(f, "tsn:")) return {ArrowKind::TS_NS};
  if (startsWith(f, "+w:") && column.n_children == 1 && column.children[0]->format != nullptr &&
      std::strcmp(column.children[0]->format, "f") == 0) {
    uint32_t dims = 0;
    auto digits = f.substr(3);
    auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), dims);
    if (ec == std::errc() && end == digits.data() + digits.size() && dims > 0) return {ArrowKind::VECTOR_F32, dims};
  }
  return {};
}

std::string deriveSchemaJson(const ArrowSchema& schema, std::string_view rowKeyColumn, std::string_view overridesJson) {
  if (schema.format == nullptr || std::strcmp(schema.format, "+s") != 0)
    invalid("schema: expected an Arrow struct (format +s), got " + std::string(schema.format ? schema.format : "NULL"));
  // Overrides, re-serialized one field at a time by upstream's own codec.
  std::map<std::string, std::string, std::less<>> overrides;
  if (!overridesJson.empty()) {
    std::pmr::monotonic_buffer_resource mr;
    auto* def = luxir::api::build::allocMessage<luxir::api::SchemaDef>(mr);
    std::string error;
    if (!luxir::api::read_json(*def, luxir::api::build::arenaStr(mr, overridesJson), mr, &error))
      invalid("schema_json: " + error);
    for (const auto& [name, value] : def->fields) {
      auto field = *value.pointer();
      if (name == rowKeyColumn) {
        // It may be indexed; it stays the single int column row keys are read from.
        using FieldClass = luxir::api::FieldDef::FieldClass;
        if ((field.type && *field.type != FieldClass::INT) || (field.column && !*field.column))
          invalid("schema_json: the row key column " + std::string(name) + " must stay {\"type\":\"int\",\"column\":true}");
        field.type = FieldClass::INT;
        field.column = true;
        if (!field.index) field.index = luxir::api::FieldDef::IndexMode::NONE;
      }
      std::string json;
      if (!luxir::api::write_json(field, json)) invalid("schema_json: field " + std::string(name));
      overrides.emplace(std::string(name), std::move(json));
    }
  }
  std::string out = R"({"append_only":{"enabled":true},"fields":{)";
  bool rowKeySeen = false;
  for (int64_t i = 0; i < schema.n_children; i++) {
    const ArrowSchema& column = *schema.children[i];
    std::string_view name = column.name != nullptr ? column.name : "";
    std::string def;
    if (name == rowKeyColumn) {
      auto kind = classify(column).kind;
      if (kind != ArrowKind::UINT64 && kind != ArrowKind::INT64)
        invalid("row key column " + std::string(name) + ": expected UInt64 or Int64, got " + column.format);
      def = R"({"type":"int","index":"none","column":true})";
      if (auto it = overrides.find(name); it != overrides.end()) {
        def = it->second;
        overrides.erase(it);
      }
      rowKeySeen = true;
    } else if (auto it = overrides.find(name); it != overrides.end()) {
      def = it->second;
      overrides.erase(it);
    } else if (auto type = classify(column); type.kind == ArrowKind::VECTOR_F32) {
      def = R"({"type":"vector","dims":)" + std::to_string(type.dims) + R"(,"metric":"cosine"})";
    } else if (const char* d = fieldDef(type)) {
      def = d;
    } else {
      invalid("column " + std::string(name) + ": unsupported Arrow type " + column.format);
    }
    if (i > 0) out += ',';
    appendJsonString(out, name);
    out += ':';
    out += def;
  }
  if (!rowKeySeen) invalid("row key column " + std::string(rowKeyColumn) + " is not in the schema");
  if (!overrides.empty()) invalid("schema_json: no column named " + overrides.begin()->first);
  out += "}}";
  return out;
}

}  // namespace luxir_c
