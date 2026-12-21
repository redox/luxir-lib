// Pins the behavior of shims/ (see shims/README.md).
#include <gtest/gtest.h>

#include <filesystem>

#include "luxir/LuxirConfig.h"
#include "luxir/server/LuxirNode.h"
#include "luxir/util/ApiError.h"

namespace {

TEST(ShimTest, FollowerRefusesToStart) {
  auto dir = std::filesystem::temp_directory_path() / ("luxir_lib_shim_" + std::to_string(::getpid()));
  std::filesystem::remove_all(dir);
  luxir::LuxirConfig config;
  config.store.backend = "fs";
  config.store.data_dir = dir.string();
  config.replication.source = "http://127.0.0.1:1";
  try {
    luxir::LuxirNode node{config};
    FAIL() << "a following node must not start in luxir-lib";
  } catch (const luxir::ApiError& e) {
    EXPECT_EQ(e.kind, luxir::ErrorKind::FAILED_PRECONDITION);
    EXPECT_EQ(e.code, "replication_unsupported");
  }
  std::filesystem::remove_all(dir);
}

}  // namespace
