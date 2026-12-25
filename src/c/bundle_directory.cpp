// BundleDirectory: bundle components as read-only files (bundle_directory.h).
#include "bundle_directory.h"

#include <atomic>

#include "internal.h"

namespace luxir_c {
namespace {

// One component: ranged reads served inline, on the caller's thread.
class ComponentSource final : public luxir::ReadSource {
  ReadFn read_;
  uint64_t base, length;
  luxir::ReadIdentity id;

public:
  ComponentSource(ReadFn read, const Component& c, luxir::ReadIdentity identity)
      : read_(std::move(read)), base(c.offset), length(c.length), id(std::move(identity)) {}
  uint64_t size() const override { return length; }
  const luxir::ReadIdentity& identity() const override { return id; }
  Shape shape() const override { return {.preferredBytes = 0, .maxBytes = 0, .concurrency = 1}; }
  void read(std::span<const luxir::ReadOp> ops, luxir::ReadDone done) noexcept override {
    for (size_t i = 0; i < ops.size(); i++) {
      std::exception_ptr error;
      try {
        luxir::checkReadOp(ops[i], length);
        read_(ops[i].dest, (size_t)ops[i].length, base + ops[i].offset);
      } catch (...) {
        error = std::current_exception();
      }
      done(i, error);
    }
  }
};

std::atomic<uint64_t> nextBundle{0};

}  // namespace

BundleDirectory::BundleDirectory(ReadFn read, const std::vector<Component>& components) : read(std::move(read)) {
  for (const auto& c : components) files.emplace(c.name, c);
  identity.backend = "luxir-lib-bundle";
  identity.nameSpace = std::to_string(nextBundle.fetch_add(1));
}

void BundleDirectory::reject(std::string_view operation) const {
  throw luxir::ReadOnlyError("index bundle: " + std::string(operation) + " rejected");
}

const Component& BundleDirectory::component(std::string_view name) const {
  auto it = files.find(name);
  if (it == files.end()) throw Error{LUXIR_E_FORMAT, "index bundle has no file " + std::string(name)};
  return it->second;
}

void BundleDirectory::listFiles(std::vector<FileInfo>& target) {
  for (const auto& [name, c] : files) target.push_back({name, c.length});
}

std::shared_ptr<luxir::InputFile> BundleDirectory::openFile(std::string_view name, luxir::OpenOptions) {
  // Only through the cache (CacheDirectory), which reads openSource ranges.
  throw std::logic_error("index bundle: " + std::string(name) + " opened without the cache");
}

std::shared_ptr<luxir::ReadSource> BundleDirectory::openSource(std::string_view name, luxir::OpenOptions) {
  luxir::ReadIdentity id = identity;
  id.version = std::string(name);
  return std::make_shared<ComponentSource>(read, component(name), std::move(id));
}

std::shared_ptr<luxir::ChecksumReader> BundleDirectory::openChecksum(std::string_view, bool) { return {}; }
std::unique_ptr<luxir::File> BundleDirectory::createFile(std::string_view name) { reject("createFile " + std::string(name)); }
bool BundleDirectory::deleteFile(std::string_view name) { reject("deleteFile " + std::string(name)); }
void BundleDirectory::deletePrefix(std::string_view) { reject("deletePrefix"); }
void BundleDirectory::deleteDurably(std::span<const std::string>) { reject("deleteDurably"); }
void BundleDirectory::finishFile(luxir::File&) { reject("finishFile"); }
auto BundleDirectory::publishFile(std::string_view name, std::span<const std::byte>, PublishCondition)
    -> std::optional<PublicationVersion> {
  reject("publishFile " + std::string(name));
}
auto BundleDirectory::readPublished(std::string_view) -> std::optional<Publication> { return {}; }
void BundleDirectory::sync(std::span<const std::string>) { reject("sync"); }
void BundleDirectory::linkFile(luxir::Directory&, std::string_view) { reject("linkFile"); }
void BundleDirectory::clear() { reject("clear"); }

}  // namespace luxir_c
