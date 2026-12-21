// luxir-lib shim for upstream src/luxir/server/ReplicationFollower.cpp (excluded:
// the follower pulls from a source node over HTTP/TLS). Signatures come from the
// unmodified upstream header. A node only constructs a follower when
// config.replication.source is set, which a library engine never does; asking for
// it fails loudly instead of silently not replicating. Behavior pinned by
// tests/api/internal/ShimTest.cpp.
#include "luxir/server/ReplicationFollower.h"

#include <ostream>

#include "luxir/util/ApiError.h"

namespace luxir {

struct ReplicationFollower::Impl {};

ReplicationFollower::ReplicationFollower(LuxirNode& node) {
  (void)node;
  throw ApiError(ErrorKind::FAILED_PRECONDITION, "replication_unsupported",
                 "luxir-lib does not include the replication follower (replication.source must be empty)");
}

ReplicationFollower::~ReplicationFollower() = default;

void ReplicationFollower::seed(const std::vector<Collections::Opened>& opened) { (void)opened; }

bool ReplicationFollower::pull(std::ostream& output) {
  output << "replication follower not available in luxir-lib\n";
  return false;
}

void ReplicationFollower::start() {}

void ReplicationFollower::stop() {}

void ReplicationFollower::deleteOrphan(const CollectionId& id) { (void)id; }

void ReplicationFollower::repair(const CollectionId& id, const std::shared_ptr<Collection>& collection,
                                 const std::string& reason, std::span<const FileDescriptor> suspects) {
  (void)id;
  (void)collection;
  (void)reason;
  (void)suspects;
}

void ReplicationFollower::stats(api::ReplicationStatus& out, std::pmr::memory_resource& arena) {
  (void)out;
  (void)arena;
}

bool ReplicationFollower::ready(std::string& pending) {
  pending.clear();
  return true;
}

}  // namespace luxir
