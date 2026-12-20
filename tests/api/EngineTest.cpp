#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include <luxir_lib/luxir_lib.h>

#include "TestDir.h"

namespace luxir_lib {
namespace {

using test::TestDir;

TEST(EngineTest, OpenCreatesDataDir) {
  TestDir dir;
  auto engine = Engine::open({.data_dir = dir.path / "data"});
  ASSERT_NE(engine, nullptr);
  EXPECT_TRUE(std::filesystem::is_directory(dir.path / "data"));
}

TEST(EngineTest, ReopenSeesCommittedDocs) {
  TestDir dir;
  {
    auto engine = Engine::open({.data_dir = dir.path});
    auto books = engine->collection("books");
    books.add(R"([{"id":"b1","title_t":"Dune"}])");
    books.commit();
  }
  auto engine = Engine::open({.data_dir = dir.path});
  auto result = engine->collection("books").search(R"({"query":"title_t:dune","count_limit":-1})");
  EXPECT_EQ(result.found, 1);
}

TEST(EngineTest, SecondEngineOnSameDirFails) {
  TestDir dir;
  auto first = Engine::open({.data_dir = dir.path});
  EXPECT_THROW(Engine::open({.data_dir = dir.path}), Error);
}

TEST(EngineTest, InMemoryEngineWithoutDataDir) {
  auto engine = Engine::open({});
  auto c = engine->collection("mem");
  c.update(R"({"docs":[{"id":"m1","title_t":"memory"}],"commit":{}})");
  EXPECT_EQ(c.search(R"({"query":"title_t:memory","count_limit":-1})").found, 1);
}

TEST(EngineTest, CollectionsListsCreatedCollections) {
  auto engine = Engine::open({});
  engine->createCollection("alpha");
  engine->collection("beta").update(R"({"docs":[{"id":"x"}],"commit":{}})");
  auto names = engine->collections();
  EXPECT_NE(std::find(names.begin(), names.end(), "alpha"), names.end());
  EXPECT_NE(std::find(names.begin(), names.end(), "beta"), names.end());
}

TEST(EngineTest, CollectionAfterEngineDestroyedThrowsUnavailable) {
  auto engine = Engine::open({});
  auto c = engine->collection("gone");
  c.update(R"({"docs":[{"id":"g1"}],"commit":{}})");
  engine.reset();
  for (auto call : {+[](Collection& h) { h.search(R"({"query":"*:*"})"); },
                    +[](Collection& h) { h.update(R"({"docs":[{"id":"g2"}]})"); },
                    +[](Collection& h) { h.commit(); }}) {
    try {
      call(c);
      ADD_FAILURE() << "expected Error after ~Engine";
    } catch (const Error& e) {
      EXPECT_EQ(e.kind(), ErrorKind::UNAVAILABLE);
      EXPECT_EQ(e.code(), "engine_closed");
    }
  }
}

// ~Engine while other threads are inside search and update: it waits for them, and
// every later call fails cleanly with engine_closed (run under ASan too).
TEST(EngineTest, DestroyEngineWhileCallsInFlight) {
  auto engine = Engine::open({});
  auto c = engine->collection("busy");
  c.update(R"({"docs":[{"id":"seed","title_t":"busy"}],"commit":{}})");
  std::atomic<int> running = 0, closed = 0;
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; t++) {
    threads.emplace_back([&, t] {
      running++;
      for (int i = 0;; i++) {
        try {
          if ((t + i) % 2) {
            c.search(R"({"query":"title_t:busy","count_limit":-1})");
          } else {
            c.update("{\"docs\":[{\"id\":\"d" + std::to_string(t) + "_" + std::to_string(i) + "\"}]}");
          }
        } catch (const Error& e) {
          EXPECT_EQ(e.code(), "engine_closed") << e.what();
          closed++;
          return;
        }
      }
    });
  }
  while (running < 4) std::this_thread::yield();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  engine.reset();
  for (auto& th : threads) th.join();
  EXPECT_EQ(closed, 4);
}

}  // namespace
}  // namespace luxir_lib
