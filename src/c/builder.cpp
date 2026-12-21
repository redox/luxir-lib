// luxir_builder_*: an index from Arrow batches (implemented by the builder task).
#include "internal.h"

using namespace luxir_c;

extern "C" luxir_builder* luxir_builder_new(const struct ArrowSchema* schema, const luxir_build_options* options) {
  return guardPtr<luxir_builder>([&]() -> luxir_builder* {
    requireArg(schema, "schema");
    requireArg(options, "options");
    notImplemented("luxir_builder_new");
  });
}

extern "C" int luxir_builder_add(luxir_builder* builder, struct ArrowArray* batch) {
  return guard([&] {
    // The batch is ours from here on, whatever happens.
    struct Release {
      ArrowArray* a;
      ~Release() {
        if (a != nullptr && a->release != nullptr) a->release(a);
      }
    } release{batch};
    requireArg(builder, "builder");
    requireArg(batch, "batch");
    notImplemented("luxir_builder_add");
    return LUXIR_OK;
  });
}

extern "C" int luxir_builder_finish(luxir_builder* builder, const luxir_writer* out, luxir_build_info* info) {
  return guard([&] {
    requireArg(builder, "builder");
    requireArg(out, "out");
    notImplemented("luxir_builder_finish");
    return LUXIR_OK;
  });
}

extern "C" void luxir_builder_free(luxir_builder* builder) {
  if (builder == nullptr) return;
}
