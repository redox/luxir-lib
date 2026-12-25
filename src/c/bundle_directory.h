// A read-only luxir::Directory over a bundle's component table: every file is a
// byte range of the bundle, read inline through a ReadFn. Every mutation throws.
#pragma once

#include <map>

#include "bundle.h"
#include "luxir/store/Directory.h"

namespace luxir_c {

class BundleDirectory final : public luxir::Directory {
  ReadFn read;
  std::map<std::string, Component, std::less<>> files;
  luxir::ReadIdentity identity;  // unique per open bundle: the shared cache never mixes two

  [[noreturn]] void reject(std::string_view operation) const;
  const Component& component(std::string_view name) const;

public:
  BundleDirectory(ReadFn read, const std::vector<Component>& components);

  void listFiles(std::vector<FileInfo>& target) override;
  std::shared_ptr<luxir::InputFile> openFile(std::string_view name, luxir::OpenOptions options = {}) override;
  std::shared_ptr<luxir::ReadSource> openSource(std::string_view name, luxir::OpenOptions options = {}) override;
  std::shared_ptr<luxir::ChecksumReader> openChecksum(std::string_view name, bool direct = false) override;
  std::unique_ptr<luxir::File> createFile(std::string_view name) override;
  bool deleteFile(std::string_view name) override;
  void deletePrefix(std::string_view prefix) override;
  void deleteDurably(std::span<const std::string> names) override;
  void finishFile(luxir::File& file) override;
  std::optional<PublicationVersion> publishFile(std::string_view name, std::span<const std::byte> bytes,
                                                PublishCondition condition) override;
  std::optional<Publication> readPublished(std::string_view name) override;
  void sync(std::span<const std::string> names) override;
  void linkFile(luxir::Directory& source, std::string_view name) override;
  void clear() override;
};

}  // namespace luxir_c
