// The query-shape hints (query_hints.h) on lowered queries.
#include <gtest/gtest.h>

#include <memory_resource>
#include <string>

#include "query_hints.h"

#include "luxir/api/build.h"
#include "luxir/query/ParseContext.h"
#include "luxir/query/ProtobufQueryParser.h"
#include "luxir/query/Query.h"
#include "luxir/schema/Schema.h"
#include "luxir/util/MemPool.h"

using namespace luxir;

namespace {

std::shared_ptr<Schema> textSchema() {
  std::pmr::monotonic_buffer_resource mr;
  auto* def = api::build::allocMessage<api::SchemaDef>(mr);
  std::string json = R"({"fields":{"title":{"type":"text"},"tag":{"type":"string"},"n":{"type":"int","index":"range"}}})";
  if (!api::read_json(*def, json, mr)) throw std::runtime_error("schema");
  return Schema::fromProto(*def);
}

// A request query and its lowering against the schema (nullptr: matches nothing).
struct Lowered {
  std::shared_ptr<Schema> schema = textSchema();
  MemPool pool;
  google::protobuf::Arena arena;
  std::pmr::monotonic_buffer_resource mr;
  const api::Query* wire = nullptr;
  const Query* query = nullptr;

  Lowered& operator()(const std::string& json) {
    auto* message = api::build::allocMessage<api::Query>(mr);
    std::string error;
    if (!api::read_json(*message, api::build::arenaStr(mr, json), mr, &error)) throw std::runtime_error(error);
    ParseContext context(pool, *schema, arena, CoerceContext{}, "q");
    wire = message;
    query = ProtobufQueryParser(context).parse(*message);
    return *this;
  }
  bool splits() const { return luxir_c::splitsByDocRange(*wire); }
  bool counts() const { return luxir_c::countsWithoutPostings(query); }
  bool expands() {
    return luxir_c::expandsTerms(*wire, [&](const api::Query& leaf) -> const Query* {
      ParseContext context(pool, *schema, arena, CoerceContext{}, "q");
      return ProtobufQueryParser(context).parse(leaf);
    });
  }
};

}  // namespace

TEST(QueryHintsTest, Splits) {
  Lowered q;
  EXPECT_TRUE(q(R"({"match":{"title":"round"}})").splits());
  EXPECT_TRUE(q(R"({"phrase":{"field":"title","text":"round plain"}})").splits());
  EXPECT_TRUE(q(R"({"all":true})").splits());
  EXPECT_TRUE(q(R"({"boolean":{"required":[{"match":{"title":"round"}}],"optional":[{"match":{"title":"plain"}}]}})").splits());
  // Multi-term queries: the dictionary scan repeats per split, the match walk divides.
  EXPECT_TRUE(q(R"({"regex":{"field":"title","pattern":"r.*d"}})").splits());
  EXPECT_TRUE(q(R"({"fuzzy":{"field":"title","term":"rond"}})").splits());
  EXPECT_TRUE(q(R"({"wildcard":{"field":"title","pattern":"ro*"}})").splits());
  EXPECT_TRUE(q(R"({"prefix":{"field":"title","prefix":"ro"}})").splits());
}

TEST(QueryHintsTest, CountsWithoutPostings) {
  Lowered q;
  EXPECT_TRUE(q(R"({"match":{"title":"round"}})").counts());
  EXPECT_FALSE(q(R"({"phrase":{"field":"title","text":"round plain"}})").counts());
  EXPECT_FALSE(q(R"({"boolean":{"required":[{"match":{"title":"round"}},{"match":{"title":"plain"}}]}})").counts());
}

TEST(QueryHintsTest, ExpandsTerms) {
  Lowered q;
  EXPECT_TRUE(q(R"({"regex":{"field":"title","pattern":"r.*d"}})").expands());
  EXPECT_TRUE(q(R"({"fuzzy":{"field":"title","term":"rond"}})").expands());
  EXPECT_TRUE(q(R"({"wildcard":{"field":"title","pattern":"ro*"}})").expands());
  EXPECT_TRUE(q(R"({"prefix":{"field":"title","prefix":"ro"}})").expands());
  EXPECT_TRUE(q(R"({"boolean":{"required":[{"match":{"title":"round"}}],"optional":[{"regex":{"field":"title","pattern":"p.*"}}]}})").expands());
  // A match expands when it is fuzzy or case-insensitive; a range over a string field walks
  // its slice of the dictionary.
  EXPECT_TRUE(q(R"({"match":{"title":"round","case_insensitive":true}})").expands());
  EXPECT_TRUE(q(R"({"match":{"title":"round plain","fuzziness":"1"}})").expands());
  EXPECT_TRUE(q(R"({"range":{"field":"tag","gte":"a","lt":"m"}})").expands());
  EXPECT_FALSE(q(R"({"range":{"field":"n","gte":1,"lt":5}})").expands());
  EXPECT_FALSE(q(R"({"match":{"title":"round"}})").expands());
  EXPECT_FALSE(q(R"({"phrase":{"field":"title","text":"round plain"}})").expands());
  EXPECT_FALSE(q(R"({"all":true})").expands());
  EXPECT_FALSE(q(R"({"boolean":{"required":[{"match":{"title":"round"}}]}})").expands());
}
