// The smallest luxir-lib program: index two books in memory, commit, search.
// Build against the installed package with find_package(luxir_lib CONFIG REQUIRED)
// and target_link_libraries(app PRIVATE luxir_lib::luxir_lib).
#include <cstdio>

#include <luxir_lib/luxir_lib.h>

int main() {
  try {
    // No data_dir: an in-memory engine. Pass {.data_dir = "books_data"} to persist.
    auto engine = luxir_lib::Engine::open({});
    auto books = engine->collection("books");
    books.add(R"([
      {"id":"b1","title_t":"Dune","year_i":1965},
      {"id":"b2","title_t":"Dune Messiah","year_i":1969}
    ])");
    books.commit();
    // Field suffixes pick the type (_t text, _i integer); count_limit:-1 asks for `found`.
    auto result = books.search(R"({"query":"title_t:dune AND year_i:>=1965","count_limit":-1})");
    std::printf("found: %lld\n%s\n", (long long)result.found, result.json.c_str());
    return 0;
  } catch (const luxir_lib::Error& e) {
    std::fprintf(stderr, "error (%s/%s): %s\n", luxir_lib::errorKindName(e.kind()), e.code().c_str(), e.what());
    return 1;
  }
}
