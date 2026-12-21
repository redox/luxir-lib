// Consumer smoke test: prints "found: 2" when the installed package works end to end.
#include <cstdio>

#include <luxir_lib/luxir_lib.h>

int main() {
  try {
    auto engine = luxir_lib::Engine::open({});
    auto books = engine->collection("books");
    books.add(R"([{"id":"b1","title_t":"Dune"},{"id":"b2","title_t":"Dune Messiah"}])");
    books.commit();
    auto r = books.search(R"({"query":"title_t:dune","count_limit":-1})");
    std::printf("found: %lld\n", (long long)r.found);
    return r.found == 2 ? 0 : 1;
  } catch (const luxir_lib::Error& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
