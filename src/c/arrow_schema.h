// Arrow columns as luxir fields: the type map of the C builder.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include <luxir_lib/luxir.h>

namespace luxir_c {

// How a column's values reach a luxir document.
enum class ArrowKind {
  UNSUPPORTED,
  UTF8,        // u
  LARGE_UTF8,  // U
  INT8, INT16, INT32, INT64, UINT8, UINT16, UINT32, UINT64,
  FLOAT16, FLOAT32, FLOAT64,
  BOOL,
  DATE32,  // days -> ISO date (local_date)
  DATE64,  // ms
  TS_S, TS_MS, TS_US, TS_NS,
  VECTOR_F32,  // FixedSizeList<float32>
};

struct ArrowColumnType {
  ArrowKind kind = ArrowKind::UNSUPPORTED;
  uint32_t dims = 0;  // VECTOR_F32
};

ArrowColumnType classify(const ArrowSchema& column);

// An upstream schema JSON for a struct schema: {"append_only":{"enabled":true},"fields":{...}},
// one field per column; overridesJson ({"fields":{"<column>":{...}}}) replaces whole
// definitions by column name. Throws Error{LUXIR_E_INVALID_ARGUMENT} on a missing or
// mistyped row key, an unsupported type, or an override naming no column.
std::string deriveSchemaJson(const ArrowSchema& schema, std::string_view rowKeyColumn, std::string_view overridesJson);

}  // namespace luxir_c
