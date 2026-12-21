// appendRows (arrow_rows.h).
#include "arrow_rows.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <format>

#include "arrow_schema.h"
#include "internal.h"

#include "luxir/api/build.h"

namespace luxir_c {
namespace {

namespace build = luxir::api::build;

[[noreturn]] void invalid(const std::string& message) { throw Error{LUXIR_E_INVALID_ARGUMENT, message}; }

bool bit(const void* bits, int64_t i) { return (((const uint8_t*)bits)[i >> 3] >> (i & 7)) & 1; }

template <class T>
T at(const ArrowArray& a, int buffer, int64_t i) {
  T v;
  std::memcpy(&v, (const char*)a.buffers[buffer] + i * (int64_t)sizeof(T), sizeof(T));
  return v;
}

float halfToFloat(uint16_t h) {
  uint32_t sign = (h >> 15) & 1, exp = (h >> 10) & 0x1f, mant = h & 0x3ff;
  float v;
  if (exp == 0) v = std::ldexp((float)mant, -24);
  else if (exp == 31) v = mant ? NAN : INFINITY;
  else v = std::ldexp((float)(mant | 0x400), (int)exp - 25);
  return sign ? -v : v;
}

std::string_view isoDate(int32_t days, std::pmr::memory_resource& mr) {
  std::chrono::year_month_day ymd{std::chrono::sys_days{std::chrono::days{days}}};
  auto text = std::format("{:04}-{:02}-{:02}", (int)ymd.year(), (unsigned)ymd.month(), (unsigned)ymd.day());
  return build::arenaStr(mr, text);
}

int64_t scaled(int64_t v, int64_t factor, std::string_view column) {
  int64_t out;
  if (__builtin_mul_overflow(v, factor, &out)) invalid("column " + std::string(column) + ": timestamp out of range");
  return out;
}

int64_t unsigned64(uint64_t v, std::string_view column) {
  if (v > (uint64_t)INT64_MAX) invalid("column " + std::string(column) + ": UInt64 value " + std::to_string(v) +
                                       " is above the largest indexable integer (INT64_MAX)");
  return (int64_t)v;
}

// Sets *out from row i (an index into the column's arrays, offset applied) of a column.
void value(const ArrowSchema& schema, const ArrowArray& a, ArrowColumnType type, int64_t i, std::string_view name,
           luxir::api::Val& out, std::pmr::memory_resource& mr) {
  switch (type.kind) {
    case ArrowKind::UTF8: {
      int32_t begin = at<int32_t>(a, 1, i), end = at<int32_t>(a, 1, i + 1);
      out.kind = build::arenaStr(mr, std::string_view((const char*)a.buffers[2] + begin, (size_t)(end - begin)));
      return;
    }
    case ArrowKind::LARGE_UTF8: {
      int64_t begin = at<int64_t>(a, 1, i), end = at<int64_t>(a, 1, i + 1);
      out.kind = build::arenaStr(mr, std::string_view((const char*)a.buffers[2] + begin, (size_t)(end - begin)));
      return;
    }
    case ArrowKind::INT8: out.kind = (int64_t)at<int8_t>(a, 1, i); return;
    case ArrowKind::INT16: out.kind = (int64_t)at<int16_t>(a, 1, i); return;
    case ArrowKind::INT32: out.kind = (int64_t)at<int32_t>(a, 1, i); return;
    case ArrowKind::INT64: out.kind = at<int64_t>(a, 1, i); return;
    case ArrowKind::UINT8: out.kind = (int64_t)at<uint8_t>(a, 1, i); return;
    case ArrowKind::UINT16: out.kind = (int64_t)at<uint16_t>(a, 1, i); return;
    case ArrowKind::UINT32: out.kind = (int64_t)at<uint32_t>(a, 1, i); return;
    case ArrowKind::UINT64: out.kind = unsigned64(at<uint64_t>(a, 1, i), name); return;
    case ArrowKind::FLOAT16: out.kind = (double)halfToFloat(at<uint16_t>(a, 1, i)); return;
    case ArrowKind::FLOAT32: out.kind = (double)at<float>(a, 1, i); return;
    case ArrowKind::FLOAT64: out.kind = at<double>(a, 1, i); return;
    case ArrowKind::BOOL: out.kind = bit(a.buffers[1], i); return;
    case ArrowKind::DATE32: out.kind = isoDate(at<int32_t>(a, 1, i), mr); return;
    case ArrowKind::DATE64:
    case ArrowKind::TS_MS:
    case ArrowKind::TS_NS: out.kind = at<int64_t>(a, 1, i); return;
    case ArrowKind::TS_S:
    case ArrowKind::TS_US: out.kind = scaled(at<int64_t>(a, 1, i), 1000, name); return;
    case ArrowKind::VECTOR_F32: {
      const ArrowArray& child = *a.children[0];
      std::span<const float> values;
      float* dest = build::allocArray(values, type.dims, mr);
      std::memcpy(dest, (const float*)child.buffers[1] + child.offset + i * (int64_t)type.dims,
                  type.dims * sizeof(float));
      luxir::api::Vector vector;
      vector.f32 = luxir::api::ArrFloat{values};
      out.kind = vector;
      return;
    }
    case ArrowKind::UNSUPPORTED: break;
  }
  invalid("column " + std::string(name) + ": unsupported Arrow type " + schema.format);
}

}  // namespace

void appendRows(const ArrowSchema& schema, const ArrowArray& batch, std::string_view rowKeyColumn,
                luxir::api::UpdateRequest& request, std::pmr::memory_resource& mr) {
  if (schema.format == nullptr || std::strcmp(schema.format, "+s") != 0) invalid("batch: expected an Arrow struct");
  if (batch.n_children != schema.n_children)
    invalid(std::format("batch has {} columns, its schema {}", batch.n_children, schema.n_children));
  if (batch.length < 0 || batch.offset < 0) invalid("batch: negative length or offset");
  size_t rows = (size_t)batch.length, before = request.docs.size(), columns = (size_t)schema.n_children;
  std::span<const luxir::api::Map> docs;
  auto* out = build::allocArray(docs, before + rows, mr);
  std::copy(request.docs.begin(), request.docs.end(), out);
  bool rowKeySeen = false;
  for (size_t c = 0; c < columns; c++) {
    const ArrowSchema& column = *schema.children[c];
    const ArrowArray& array = *batch.children[c];
    std::string_view columnName = column.name != nullptr ? column.name : "";
    bool rowKey = columnName == rowKeyColumn;
    rowKeySeen |= rowKey;
    auto type = classify(column);
    if (type.kind == ArrowKind::UNSUPPORTED) invalid("column " + std::string(columnName) + ": unsupported Arrow type " + column.format);
    if (array.length < batch.offset + batch.length) invalid("column " + std::string(columnName) + ": shorter than the batch");
    auto name = build::arenaStr(mr, columnName);
    bool hasNulls = array.null_count != 0 && array.n_buffers > 0 && array.buffers[0] != nullptr;
    for (size_t r = 0; r < rows; r++) {
      int64_t i = array.offset + batch.offset + (int64_t)r;
      if (hasNulls && !bit(array.buffers[0], i)) {
        if (rowKey) invalid(std::format("row {}: the row key {} is null", r, columnName));
        continue;
      }
      auto* slot = build::mapSlot(out[before + r].fields, columns, name, mr);
      value(column, array, type, i, columnName, *slot, mr);
    }
  }
  if (!rowKeySeen) invalid("row key column " + std::string(rowKeyColumn) + " is not in the batch");
  request.docs = docs;
}

}  // namespace luxir_c
