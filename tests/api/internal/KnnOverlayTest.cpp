// A vector build writes its IVF overlay into the index file.
#include <gtest/gtest.h>

#include <cstring>
#include <memory_resource>
#include <string>
#include <vector>

#include "bundle.h"
#include "handles.h"
#include "node_free_writer.h"

#include "luxir/api/build.h"
#include "luxir/store/Manifest.h"

using namespace luxir;

TEST(KnnOverlayTest, FinishBuildsOverlay) {
  constexpr int DOCS = 2000, DIMS = 16;
  luxir_c::NodeFreeWriter writer(R"({"append_only":{"enabled":true},"fields":{)"
                                 R"("rid":{"type":"int","index":"none","column":true},)"
                                 R"("emb":{"type":"vector","dims":16,"metric":"cosine"}}})",
                                 0, "");
  std::string json = R"({"docs":[)";
  uint32_t x = 3;
  for (int i = 0; i < DOCS; i++) {
    json += (i ? "," : "") + std::string(R"({"rid":)") + std::to_string(i) + R"(,"emb":[)";
    for (int d = 0; d < DIMS; d++) {
      x = x * 1103515245u + 12345u;
      float v = (d == i % DIMS ? 1.0f : 0.0f) + (float)((x >> 16) & 0xff) / 2550.0f;
      json += (d ? "," : "") + std::to_string(v);
    }
    json += "]}";
  }
  json += "]}";
  std::pmr::monotonic_buffer_resource mr;
  auto* request = api::build::allocMessage<api::UpdateRequest>(mr);
  std::string error;
  ASSERT_TRUE(api::read_json(*request, api::build::arenaStr(mr, json), mr, &error)) << error;
  writer.submit(*request);
  writer.finish();
  std::vector<char> file;
  luxir_c::writeBundle(writer.dir(), *writer.snapshot(), "rid", [&](const void* data, size_t len) {
    file.insert(file.end(), (const char*)data, (const char*)data + len);
  });
  auto footer = luxir_c::readFooter(
      [&](void* buf, size_t len, uint64_t offset) { std::memcpy(buf, file.data() + offset, len); }, file.size());
  auto bytes = std::make_shared<const std::vector<std::byte>>(footer.manifest);
  auto info = Manifest::decode(bytes, mr);
  ASSERT_EQ(info.segments.size(), 1u);
  bool found = false;
  for (const auto& overlay : info.segments[0].overlays)
    found |= overlay.kind == "vector_faiss" && overlay.name == "vec.emb";
  EXPECT_TRUE(found);
}

// luxir_search_options.ef_search reaches upstream as the kNN query's IVF effort.
TEST(KnnSearchWidthTest, EfSearchSetsNprobe) {
  std::pmr::monotonic_buffer_resource mr;
  auto decode = [&](const char* json) {
    auto* q = api::build::allocMessage<api::Query>(mr);
    EXPECT_TRUE(api::read_json(*q, api::build::arenaStr(mr, json), mr));
    return q;
  };
  auto* knn = decode(R"({"knn":{"field":"emb","query":[1,0],"k":5,"ivf":{"min_scan_fraction":0.5}}})");
  auto wide = luxir_c::withSearchWidth(*knn, 128);
  auto* arm = std::get_if<api::KnnQuery>(&wide.kind);
  ASSERT_NE(arm, nullptr);
  ASSERT_TRUE(arm->ivf.has_value());
  EXPECT_EQ(arm->ivf->nprobe, 128);
  EXPECT_EQ(arm->ivf->min_scan_fraction, 0.5f);
  // The prepared query is left alone, and 0 keeps upstream's adaptive default.
  EXPECT_EQ(std::get<api::KnnQuery>(knn->kind).ivf->nprobe, 0);
  EXPECT_EQ(std::get<api::KnnQuery>(luxir_c::withSearchWidth(*knn, 0).kind).ivf->nprobe, 0);
  // Other queries are unchanged.
  auto* match = decode(R"({"match":{"title":"x"}})");
  EXPECT_TRUE(std::holds_alternative<api::Match>(luxir_c::withSearchWidth(*match, 64).kind));
}
