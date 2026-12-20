// Data-driven golden suite: every directory under $LUXIR_LIB_GOLDEN_DIR/cases (default:
// tests/golden in the source tree) is one test, GoldenTest/<case>. See README.md.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <glaze/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <luxir_lib/luxir_lib.h>

namespace fs = std::filesystem;

namespace {

using Json = glz::generic_sorted_i64;

// Always volatile: timing and commit ids differ on every run.
const std::vector<std::string> kAlwaysIgnored = {"/took_us", "/commit"};

std::string readFile(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) throw std::runtime_error("cannot read " + p.string());
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

Json parse(const std::string& text, const std::string& what) {
  Json v;
  if (auto ec = glz::read_json(v, text)) {
    throw std::runtime_error(what + ": invalid JSON: " + glz::format_error(ec, text));
  }
  return v;
}

std::string render(const Json& v) {
  std::string out;
  (void)glz::write<glz::opts{.prettify = true}>(v, out);
  return out;
}

std::string renderCompact(const Json& v) {
  std::string out;
  (void)glz::write_json(v, out);
  return out;
}

std::vector<std::string> pointerTokens(const std::string& ptr) {
  std::vector<std::string> tokens;
  if (ptr.empty()) return tokens;
  if (ptr[0] != '/') throw std::runtime_error("JSON pointer must start with '/': " + ptr);
  size_t pos = 1;
  while (true) {
    size_t next = ptr.find('/', pos);
    std::string tok = ptr.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
    std::string unescaped;
    for (size_t i = 0; i < tok.size(); i++) {
      if (tok[i] == '~' && i + 1 < tok.size()) {
        unescaped += tok[i + 1] == '1' ? '/' : '~';
        i++;
      } else {
        unescaped += tok[i];
      }
    }
    tokens.push_back(unescaped);
    if (next == std::string::npos) break;
    pos = next + 1;
  }
  return tokens;
}

// Removes the value a JSON pointer names; "*" matches every array element or member.
void erasePointer(Json& v, const std::vector<std::string>& tokens, size_t i = 0) {
  if (i >= tokens.size()) return;
  const std::string& tok = tokens[i];
  bool last = i + 1 == tokens.size();
  if (v.is_object()) {
    auto& obj = v.get_object();
    if (tok == "*") {
      if (last) obj.clear();
      else for (auto& [k, child] : obj) erasePointer(child, tokens, i + 1);
      return;
    }
    auto it = obj.find(tok);
    if (it == obj.end()) return;
    if (last) obj.erase(it);
    else erasePointer(it->second, tokens, i + 1);
  } else if (v.is_array()) {
    auto& arr = v.get_array();
    if (tok == "*") {
      if (last) arr.clear();
      else for (auto& child : arr) erasePointer(child, tokens, i + 1);
      return;
    }
    char* end = nullptr;
    unsigned long idx = std::strtoul(tok.c_str(), &end, 10);
    if (end == tok.c_str() || *end || idx >= arr.size()) return;
    if (last) arr.erase(arr.begin() + (long)idx);
    else erasePointer(arr[idx], tokens, i + 1);
  }
}

std::string escapeToken(const std::string& key) {
  std::string out;
  for (char c : key) {
    if (c == '~') out += "~0";
    else if (c == '/') out += "~1";
    else out += c;
  }
  return out;
}

std::optional<double> asNumber(const Json& v) {
  if (v.holds<double>()) return v.get<double>();
  if (v.holds<int64_t>()) return (double)v.get<int64_t>();
  return std::nullopt;
}

// First JSON pointer at which `a` and `b` differ, or nullopt when equal. Numbers
// compare by value (1 == 1.0); object keys are compared as sets.
std::optional<std::string> firstDiff(const Json& a, const Json& b, const std::string& path) {
  auto na = asNumber(a), nb = asNumber(b);
  if (na && nb) return *na == *nb ? std::nullopt : std::optional(path);
  if (a.data.index() != b.data.index()) return path;
  if (a.is_object()) {
    const auto& oa = a.get_object();
    const auto& ob = b.get_object();
    std::vector<std::string> keys;
    for (const auto& [k, _] : oa) keys.push_back(k);
    for (const auto& [k, _] : ob) keys.push_back(k);
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    for (const auto& k : keys) {
      std::string child = path + "/" + escapeToken(k);
      auto ia = oa.find(k), ib = ob.find(k);
      if (ia == oa.end() || ib == ob.end()) return child;
      if (auto d = firstDiff(ia->second, ib->second, child)) return d;
    }
    return std::nullopt;
  }
  if (a.is_array()) {
    const auto& aa = a.get_array();
    const auto& ab = b.get_array();
    for (size_t i = 0; i < std::min(aa.size(), ab.size()); i++) {
      if (auto d = firstDiff(aa[i], ab[i], path + "/" + std::to_string(i))) return d;
    }
    if (aa.size() != ab.size()) return path + "/" + std::to_string(std::min(aa.size(), ab.size()));
    return std::nullopt;
  }
  return renderCompact(a) == renderCompact(b) ? std::nullopt : std::optional(path);
}

std::string describeAt(const Json& root, const std::string& ptr) {
  const Json* v = &root;
  for (const auto& tok : pointerTokens(ptr)) {
    if (v->is_object()) {
      auto it = v->get_object().find(tok);
      if (it == v->get_object().end()) return "(absent)";
      v = &it->second;
    } else if (v->is_array()) {
      size_t idx = std::stoul(tok);
      if (idx >= v->get_array().size()) return "(absent)";
      v = &v->get_array()[idx];
    } else {
      return "(absent)";
    }
  }
  return renderCompact(*v);
}

class GoldenCase : public testing::Test {
public:
  explicit GoldenCase(fs::path dir) : dir_(std::move(dir)) {}

  void TestBody() override {
    auto engine = luxir_lib::Engine::open({});
    std::string schema;
    if (fs::exists(dir_ / "schema.json")) schema = readFile(dir_ / "schema.json");
    auto coll = engine->createCollection("golden", schema);

    std::string docs = "[";
    std::istringstream lines(readFile(dir_ / "docs.ndjson"));
    for (std::string line; std::getline(lines, line);) {
      if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
      if (docs.size() > 1) docs += ',';
      docs += line;
    }
    docs += ']';
    auto added = coll.add(docs);
    ASSERT_TRUE(added.ok) << added.json;
    coll.commit();

    auto result = coll.search(readFile(dir_ / "request.json"));
    Json actual = parse(result.json, "response");
    std::vector<std::string> ignored = kAlwaysIgnored;
    if (fs::exists(dir_ / "ignore.json")) {
      Json extra = parse(readFile(dir_ / "ignore.json"), "ignore.json");
      for (const auto& p : extra.get_array()) ignored.push_back(p.get<std::string>());
    }
    for (const auto& p : ignored) erasePointer(actual, pointerTokens(p));

    fs::path expectedPath = dir_ / "expected.json";
    const char* update = std::getenv("LUXIR_LIB_GOLDEN_UPDATE");
    if (update && std::string(update) == "1") {
      std::ofstream(expectedPath, std::ios::binary | std::ios::trunc) << render(actual) << '\n';
      return;
    }
    ASSERT_TRUE(fs::exists(expectedPath))
      << expectedPath << " is missing; run with LUXIR_LIB_GOLDEN_UPDATE=1 to create it, then review it";
    Json expected = parse(readFile(expectedPath), "expected.json");
    if (auto diff = firstDiff(expected, actual, "")) {
      FAIL() << "golden mismatch in " << dir_.filename().string() << " at " << (diff->empty() ? "/" : *diff)
             << "\n  expected: " << describeAt(expected, *diff) << "\n  actual:   " << describeAt(actual, *diff)
             << "\nfull actual response (ignored keys removed):\n"
             << render(actual)
             << "\nIf the change is intended: LUXIR_LIB_GOLDEN_UPDATE=1 tools/lx test golden, then review the diff.";
    }
  }

private:
  fs::path dir_;
};

}  // namespace

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  const char* env = std::getenv("LUXIR_LIB_GOLDEN_DIR");
  fs::path root = env && *env ? fs::path(env) : fs::path(LUXIR_LIB_GOLDEN_DEFAULT_DIR);
  std::vector<fs::path> cases;
  if (fs::is_directory(root / "cases")) {
    for (const auto& e : fs::directory_iterator(root / "cases")) {
      if (e.is_directory() && fs::exists(e.path() / "request.json")) cases.push_back(e.path());
    }
  }
  std::sort(cases.begin(), cases.end());
  if (cases.empty()) {
    std::fprintf(stderr, "golden: no cases under %s/cases\n", root.string().c_str());
    return 1;
  }
  for (const auto& dir : cases) {
    testing::RegisterTest("GoldenTest", dir.filename().string().c_str(), nullptr, nullptr, __FILE__, __LINE__,
                          [dir]() -> testing::Test* { return new GoldenCase(dir); });
  }
  return RUN_ALL_TESTS();
}
