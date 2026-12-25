// Pins the behavior of shims/ (see shims/README.md).
#include <gtest/gtest.h>

#include "../TestDir.h"

#include "luxir/LuxirConfig.h"
#include "luxir/server/LuxirNode.h"
#include "luxir/util/ApiError.h"

namespace {

TEST(ShimTest, FollowerRefusesToStart) {
  luxir_lib::test::TestDir dir;
  luxir::LuxirConfig config;
  config.store.backend = "fs";
  config.store.data_dir = dir.path.string();
  config.replication.source = "http://127.0.0.1:1";
  try {
    luxir::LuxirNode node{config};
    FAIL() << "a following node must not start in luxir-lib";
  } catch (const luxir::ApiError& e) {
    EXPECT_EQ(e.kind, luxir::ErrorKind::FAILED_PRECONDITION);
    EXPECT_EQ(e.code, "replication_unsupported");
  }
}

}  // namespace
