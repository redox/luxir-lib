// Smoke test that the engine links without the transports. This file may include
// upstream headers (tests/api/internal is exempt from the public-header rule).
#include <gtest/gtest.h>

#include <filesystem>

#include "luxir/LuxirConfig.h"
#include "luxir/server/LuxirNode.h"

namespace {

TEST(EngineLinkTest, NodeStartsAndStops) {
  auto dir = std::filesystem::temp_directory_path() / ("luxir_lib_link_" + std::to_string(::getpid()));
  std::filesystem::remove_all(dir);
  {
    luxir::LuxirConfig config;
    config.store.backend = "fs";
    config.store.data_dir = dir.string();
    luxir::LuxirNode node{config};
    EXPECT_FALSE(node.following());
    EXPECT_EQ(node.getFollower(), nullptr);
    (void)node.collections();
  }
  EXPECT_TRUE(std::filesystem::exists(dir));
  std::filesystem::remove_all(dir);
}

}  // namespace
