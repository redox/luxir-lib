// deriveSchemaJson (arrow_schema.h).
#include "arrow_schema.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <map>
#include <memory_resource>

#include "wire.h"

namespace luxir_c {
namespace {

namespace api = luxir::api;
using api::FieldDef;
using FieldClass = FieldDef::FieldClass;
using IndexMode = FieldDef::IndexMode;

[[noreturn]] void invalid(const std::string& message) { throw Error{LUXIR_E_INVALID_ARGUMENT, message}; }

bool startsWith(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }

// The field a column becomes, without an override. Returns whether type is supported.
bool defaultField(ArrowColumnType type, FieldDef& field) {
  field.index = IndexMode::RANGE;
  switch (type.kind) {
    case ArrowKind::UTF8:
    case ArrowKind::LARGE_UTF8:
      field.type = FieldClass::TEXT;
      field.index.reset();
      return true;
    case ArrowKind::INT8:
    case ArrowKind::INT16:
    case ArrowKind::INT32:
    case ArrowKind::INT64:
    case ArrowKind::UINT8:
    case ArrowKind::UINT16:
    case ArrowKind::UINT32:
    case ArrowKind::UINT64: field.type = FieldClass::INT; return true;
    case ArrowKind::FLOAT16:
    case ArrowKind::FLOAT32: field.type = FieldClass::FLOAT; return true;
    case ArrowKind::FLOAT64: field.type = FieldClass::DOUBLE; return true;
    case ArrowKind::BOOL:
      field.type = FieldClass::BOOLEAN;
      field.index = IndexMode::MATCH;
      return true;
    case ArrowKind::DATE32: field.type = FieldClass::LOCAL_DATE; return true;
    case ArrowKind::DATE64:
    case ArrowKind::TS_S:
    case ArrowKind::TS_MS: field.type = FieldClass::DATE; return true;
    case ArrowKind::TS_US:
    case ArrowKind::TS_NS:
      field.type = FieldClass::DATE;
      field.unit = FieldDef::DateUnit::NS;
      return true;
    case ArrowKind::VECTOR_F32:
      field.type = FieldClass::VECTOR;
      field.index.reset();
      field.dims = (int32_t)type.dims;
      field.metric = FieldDef::Metric::COSINE;
      return true;
    case ArrowKind::UNSUPPORTED: break;
  }
  return false;
}

// Completes the row key's field: it may be indexed, and stays the single int column row
// keys are read from.
void requireRowKeyField(FieldDef& field, std::string_view name) {
  if ((field.type && *field.type != FieldClass::INT) || (field.column && !*field.column))
    invalid("schema_json: the row key column " + std::string(name) + " must stay {\"type\":\"int\",\"column\":true}");
  field.type = FieldClass::INT;
  field.column = true;
  if (!field.index) field.index = IndexMode::NONE;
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
  std::pmr::monotonic_buffer_resource mr;
  api::SchemaDef overrides;
  if (!overridesJson.empty())
    overrides = *parseJson<api::SchemaDef>(overridesJson, mr, LUXIR_E_INVALID_ARGUMENT, "schema_json");

  size_t columns = (size_t)schema.n_children;
  api::SchemaDef def;
  def.append_only = api::SchemaDef::AppendOnly{.enabled = true};
  std::span<const std::pair<std::string_view, hpp_proto::indirect_view<FieldDef>>> entries;
  auto* entry = api::build::allocArray(entries, columns, mr);
  bool rowKeySeen = false;
  for (size_t i = 0; i < columns; i++) {
    const ArrowSchema& column = *schema.children[i];
    std::string_view name = column.name != nullptr ? column.name : "";
    bool rowKey = name == rowKeyColumn;
    rowKeySeen |= rowKey;
    auto type = classify(column);
    if (rowKey && type.kind != ArrowKind::UINT64 && type.kind != ArrowKind::INT64)
      invalid("row key column " + std::string(name) + ": expected UInt64 or Int64, got " + column.format);
    auto* field = api::build::allocMessage<FieldDef>(mr);
    if (const auto* replacement = overrides.fields.find(name)) *field = **replacement;
    else if (!rowKey && !defaultField(type, *field))
      invalid("column " + std::string(name) + ": unsupported Arrow type " + column.format);
    if (rowKey) requireRowKeyField(*field, name);
    entry[i] = {name, field};
  }
  if (!rowKeySeen) invalid("row key column " + std::string(rowKeyColumn) + " is not in the schema");
  for (const auto& [name, replacement] : overrides.fields) {
    auto known = [&](const auto& e) { return e.first == name; };
    if (std::none_of(entries.begin(), entries.end(), known)) invalid("schema_json: no column named " + std::string(name));
  }
  def.fields = entries;
  std::string out;
  if (!api::write_json(def, out)) throw Error{LUXIR_E_INTERNAL, "schema: not renderable"};
  return out;
}

}  // namespace luxir_c
