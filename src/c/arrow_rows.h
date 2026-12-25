// Arrow batches as luxir documents: one api::Map per row of a struct batch.
#pragma once

#include <memory_resource>
#include <string_view>

#include <luxir_lib/luxir.h>

namespace luxir::api {
struct UpdateRequest;
}

namespace luxir_c {

// Appends one document per row of batch (respecting each array's offset and validity)
// to request.docs, allocated in mr. Nulls omit the field. Dates and timestamps become
// epoch values in their field's unit (Date32: an ISO date). Throws
// Error{LUXIR_E_INVALID_ARGUMENT} for a null row key, a UInt64 above INT64_MAX, an
// overflowing timestamp or a column of an unsupported type.
void appendRows(const ArrowSchema& schema, const ArrowArray& batch, std::string_view rowKeyColumn,
                luxir::api::UpdateRequest& request, std::pmr::memory_resource& mr);

}  // namespace luxir_c
