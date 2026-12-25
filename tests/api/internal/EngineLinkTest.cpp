// Smoke test that the engine links without the transports. This file may include
// upstream headers (tests/api/internal is exempt from the public-header rule).
#include <gtest/gtest.h>

#include "../TestDir.h"

#include "luxir/LuxirConfig.h"
#include "luxir/server/LuxirNode.h"

namespace {

TEST(EngineLinkTest, NodeStartsAndStops) {
  luxir_lib::test::TestDir dir;
  {
    luxir::LuxirConfig config;
    config.store.backend = "fs";
    config.store.data_dir = dir.path.string();
    luxir::LuxirNode node{config};
    EXPECT_FALSE(node.following());
    EXPECT_EQ(node.getFollower(), nullptr);
    (void)node.collections();
  }
  EXPECT_TRUE(std::filesystem::exists(dir.path));
}

}  // namespace
