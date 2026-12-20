// A fresh temporary directory, removed on destruction. Public-API tests only.
#pragma once

#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <string>

namespace luxir_lib::test {

class TestDir {
public:
  std::filesystem::path path;

  TestDir() {
    static std::atomic<int> counter{0};
    path = std::filesystem::temp_directory_path() /
           ("luxir_lib_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter++));
    std::filesystem::remove_all(path);
  }
  ~TestDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
  TestDir(const TestDir&) = delete;
  TestDir& operator=(const TestDir&) = delete;
};

}  // namespace luxir_lib::test
