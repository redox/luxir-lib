// luxir_index_*: an index opened over a luxir_reader (implemented by the search task).
#include "internal.h"

using namespace luxir_c;

extern "C" luxir_index* luxir_index_open(const luxir_reader* in) {
  return guardPtr<luxir_index>([&]() -> luxir_index* {
    requireArg(in, "in");
    notImplemented("luxir_index_open");
  });
}

extern "C" int luxir_index_info_get(const luxir_index* index, luxir_index_info* info) {
  return guard([&] {
    requireArg(index, "index");
    requireArg(info, "info");
    notImplemented("luxir_index_info_get");
    return LUXIR_OK;
  });
}

extern "C" void luxir_index_close(luxir_index* index) {
  if (index == nullptr) return;
}
