#include <gtest/gtest.h>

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

}  // namespace
}  // namespace luxir_lib
