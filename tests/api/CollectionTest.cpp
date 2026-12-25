#include <gtest/gtest.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include <luxir_lib/luxir_lib.h>

#include "TestDir.h"

namespace luxir_lib {
namespace {

using test::TestDir;

class CollectionTest : public ::testing::Test {
protected:
  TestDir dir;
  std::unique_ptr<Engine> engine = Engine::open({.data_dir = dir.path});
  Collection books = engine->collection("books");

  void addDune() {
    books.add(R"([{"id":"b1","title_t":"Dune","year_i":1965},
                  {"id":"b2","title_t":"Dune Messiah","year_i":1969},
                  {"id":"b3","title_t":"The Way of Kings","year_i":2010}])");
    books.commit();
  }
};

TEST_F(CollectionTest, AddCommitSearch) {
  addDune();
  auto r = books.search(R"({"query":"title_t:(dune OR messiah) AND year_i:>=1965","count_limit":-1})");
  EXPECT_EQ(r.found, 2) << r.json;
  EXPECT_NE(r.json.find("\"found\""), std::string::npos) << r.json;
}

TEST_F(CollectionTest, UpdateWithInlineCommit) {
  auto r = books.update(R"({"docs":[{"id":"b1","title_t":"Dune"}],"commit":{}})");
  EXPECT_TRUE(r.ok);
  EXPECT_TRUE(r.commit.has_value());
  EXPECT_EQ(books.search(R"({"query":"title_t:dune","count_limit":-1})").found, 1);
}

TEST_F(CollectionTest, FoundIsOptInLikeUpstream) {
  addDune();
  EXPECT_EQ(books.search(R"({"query":"title_t:dune"})").found, -1);
  EXPECT_EQ(books.search(R"({"query":"title_t:dune","count_limit":-1})").found, 2);
}

TEST_F(CollectionTest, UncommittedDocsAreNotVisible) {
  books.add(R"([{"id":"b1","title_t":"Dune"}])");
  EXPECT_EQ(books.search(R"({"query":"title_t:dune","count_limit":-1})").found, 0);
  books.commit();
  EXPECT_EQ(books.search(R"({"query":"title_t:dune","count_limit":-1})").found, 1);
}

TEST_F(CollectionTest, RemoveById) {
  addDune();
  std::vector<std::string> ids{"b1"};
  books.remove(ids);
  books.commit();
  EXPECT_EQ(books.search(R"({"query":"title_t:dune","count_limit":-1})").found, 1);
}

TEST_F(CollectionTest, RemoveTakesIdsVerbatim) {
  books.add(R"([{"id":"a\"b\\c\n","title_t":"Dune"},{"id":"a","title_t":"Dune"}])");
  books.commit();
  std::vector<std::string> ids{"a\"b\\c\n"};
  EXPECT_TRUE(books.remove(ids).ok);
  books.commit();
  EXPECT_EQ(books.search(R"({"query":"title_t:dune","count_limit":-1})").found, 1);
}

TEST_F(CollectionTest, GetById) {
  addDune();
  std::vector<std::string> ids{"b3"};
  auto r = books.get(ids);
  EXPECT_NE(r.json.find("Kings"), std::string::npos) << r.json;
  EXPECT_EQ(r.json.find("Dune"), std::string::npos) << r.json;
}

TEST_F(CollectionTest, MalformedJsonThrows) {
  for (const char* body : {"{", R"({"no_such_field":1})"}) {
    try {
      books.update(body);
      ADD_FAILURE() << "update accepted " << body;
    } catch (const Error& e) {
      EXPECT_EQ(e.kind(), ErrorKind::INVALID_REQUEST) << body << ": " << e.what();
    }
    try {
      books.search(body);
      ADD_FAILURE() << "search accepted " << body;
    } catch (const Error& e) {
      EXPECT_EQ(e.kind(), ErrorKind::INVALID_REQUEST) << body << ": " << e.what();
    }
  }
}

TEST_F(CollectionTest, SearchMissingCollectionThrows) {
  try {
    engine->collection("does_not_exist").search(R"({"query":"*:*","count_limit":-1})");
    FAIL() << "search on a missing collection succeeded";
  } catch (const Error& e) {
    EXPECT_EQ(e.kind(), ErrorKind::NOT_FOUND) << e.what();
  }
  auto names = engine->collections();
  EXPECT_EQ(std::find(names.begin(), names.end(), "does_not_exist"), names.end());
}

TEST_F(CollectionTest, DocumentErrorsAreReportedNotThrown) {
  auto r = books.update(R"({"docs":[{"id":"ok1","year_i":1},{"id":"bad","year_i":"not a number"}],"commit":{}})");
  EXPECT_FALSE(r.ok);
  EXPECT_EQ(r.total_errors, 1);
}

TEST_F(CollectionTest, ConcurrentUpdateAndSearch) {
  constexpr int kThreads = 4, kOps = 50;
  std::atomic<int> failures{0};
  std::vector<std::thread> threads;
  for (int t = 0; t < kThreads; t++) {
    threads.emplace_back([&, t] {
      try {
        for (int i = 0; i < kOps; i++) {
          books.add("[{\"id\":\"t" + std::to_string(t) + "_" + std::to_string(i) + "\",\"tag_s\":\"x\"}]");
          books.search(R"({"query":"tag_s:x","count_limit":-1})");
        }
      } catch (...) {
        failures++;
      }
    });
  }
  for (auto& th : threads) th.join();
  books.commit();
  EXPECT_EQ(failures.load(), 0);
  EXPECT_EQ(books.search(R"({"query":"tag_s:x","count_limit":-1})").found, kThreads * kOps);
}

}  // namespace
}  // namespace luxir_lib
