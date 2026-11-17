#include "qplat.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace voidenv {

bool ReadQPlat(const std::string &path, QPlat &out, std::string &error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    error = "cannot open";
    return false;
  }
  out.bytes.assign(std::istreambuf_iterator<char>(in), {});
  auto &b = out.bytes;
  if (b.size() < 12 || std::memcmp(b.data(), "QPLT", 4) != 0) {
    error = "not a .qplat";
    return false;
  }
  uint32_t version, jsonLen;
  std::memcpy(&version, b.data() + 4, 4);
  std::memcpy(&jsonLen, b.data() + 8, 4);
  if (version != 1) {
    error = "unsupported version " + std::to_string(version);
    return false;
  }
  if (12ull + jsonLen > b.size()) {
    error = "truncated";
    return false;
  }
  out.doc.Parse(reinterpret_cast<const char *>(b.data() + 12), jsonLen);
  if (out.doc.HasParseError() || !out.doc.IsObject() || !out.doc.HasMember("objects") ||
      !out.doc.HasMember("meshes")) {
    error = "bad JSON";
    return false;
  }
  out.blobStart = 12 + jsonLen;
  return true;
}

const uint8_t *BlobRange(const QPlat &q, const rapidjson::Value &range, size_t &len) {
  if (!range.IsArray() || range.Size() < 2) return nullptr;
  size_t off = range[0].GetUint64();
  len = range[1].GetUint64();
  if (q.blobStart + off + len > q.bytes.size()) return nullptr;
  return q.bytes.data() + q.blobStart + off;
}

int MeshIndex(const rapidjson::Value &object) {
  return object.HasMember("mesh") ? object["mesh"].GetInt() : -1;
}

namespace {

std::vector<int> subtree(const std::vector<std::vector<int>> &children, int root) {
  std::vector<int> out, stack{root};
  while (!stack.empty()) {
    int k = stack.back();
    stack.pop_back();
    out.push_back(k);
    for (int c : children[k]) stack.push_back(c);
  }
  return out;
}

}

BuildPlan PlanBuild(const rapidjson::Document &doc, int triangleLimit) {
  auto &objs = doc["objects"];
  const int n = (int)objs.Size();
  BuildPlan plan;
  plan.skip.assign(n, false);
  plan.ringCount.assign(n, 0);

  std::vector<int> meshTris;
  for (auto &m : doc["meshes"].GetArray()) {
    int t = 0;
    for (auto &sub : m["submeshes"].GetArray()) t += sub[2].GetInt() / 3;
    meshTris.push_back(t);
  }
  auto ownTris = [&](int i) {
    int mi = MeshIndex(objs[i]);
    return (mi >= 0 && mi < (int)meshTris.size()) ? meshTris[mi] : 0;
  };

  std::vector<std::vector<int>> children(n);
  for (int i = 0; i < n; i++) {
    int p = objs[i]["parent"].GetInt();
    if (p >= 0 && p < n) children[p].push_back(i);
  }

  std::vector<bool> inPrefab(n, false);
  std::vector<long long> prefabTris(n, 0);
  long long ringTris = 0, total = 0;
  for (int i = 0; i < n; i++) {
    if (!objs[i].HasMember("rings")) continue;
    auto &r = objs[i]["rings"];
    int prefab = r.HasMember("prefab") ? r["prefab"].GetInt() : -1;
    if (prefab < 0 || prefab >= n) continue;
    plan.ringCount[i] = std::clamp(r["count"].GetInt(), 0, 200);
    long long t = 0;
    for (int k : subtree(children, prefab)) {
      inPrefab[k] = true;
      t += ownTris(k);
    }
    prefabTris[i] = t;
    ringTris += t * plan.ringCount[i];
  }
  for (int i = 0; i < n; i++) {
    if (!inPrefab[i]) total += ownTris(i);
  }
  total += ringTris;
  plan.trianglesBefore = total;

  if (total > triangleLimit) {
    std::vector<int> order;
    for (int i = 0; i < n; i++) {
      if (!inPrefab[i] && !objs[i].HasMember("tube") && ownTris(i) > 0) order.push_back(i);
    }
    std::sort(order.begin(), order.end(), [&](int a, int b) { return ownTris(a) > ownTris(b); });
    for (int i : order) {
      if (total <= triangleLimit || total - ringTris <= triangleLimit / 2) break;
      plan.skip[i] = true;
      total -= ownTris(i);
    }
    if (total > triangleLimit && ringTris > 0) {
      double keep = std::max(0.1, double(triangleLimit - (total - ringTris)) / ringTris);
      long long newRingTris = 0;
      for (int i = 0; i < n; i++) {
        if (plan.ringCount[i] == 0) continue;
        plan.ringCount[i] = std::max(1, int(plan.ringCount[i] * keep));
        newRingTris += prefabTris[i] * plan.ringCount[i];
      }
      total = total - ringTris + newRingTris;
    }
  }
  plan.trianglesAfter = total;
  return plan;
}

}
