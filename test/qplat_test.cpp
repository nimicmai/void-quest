#include <cassert>
#include <cstdio>
#include <string>

#include "qplat.hpp"

using namespace voidenv;

static QPlat load(const std::string &path) {
  QPlat q;
  std::string error;
  if (!ReadQPlat(path, q, error)) {
    std::printf("FAIL %s: %s\n", path.c_str(), error.c_str());
    std::exit(1);
  }
  return q;
}

static long long meshVertexCheck(const QPlat &q) {
  long long bad = 0;
  for (auto &m : q.doc["meshes"].GetArray()) {
    int n = m["vertexCount"].GetInt();
    if ((int)BlobArray<float>(q, m, "vertices").size() != n * 3) bad++;
    for (auto &sub : m["submeshes"].GetArray()) {
      size_t len = 0;
      auto p = BlobRange(q, sub, len);
      if (!p || len != (size_t)sub[2].GetInt() * 4) bad++;
    }
  }
  return bad;
}

int main(int argc, char **argv) {
  std::string dir = argc > 1 ? argv[1] : ".";

  {
    QPlat q;
    std::string error;
    assert(!ReadQPlat(dir + "/missing.qplat", q, error) && error == "cannot open");
  }

  auto hype = load(dir + "/HYPE TRIANGLE Minimal.qplat");
  assert(meshVertexCheck(hype) == 0);
  auto plan = PlanBuild(hype.doc, 150000);
  assert(plan.trianglesBefore == plan.trianglesAfter);
  int rings = 0;
  for (int c : plan.ringCount) rings += c;
  assert(rings == 70);
  for (bool s : plan.skip) assert(!s);

  auto tight = PlanBuild(hype.doc, 1000);
  assert(tight.trianglesAfter < tight.trianglesBefore);
  int cut = 0;
  for (int c : tight.ringCount) cut += c;
  assert(cut >= 1 && cut < 70);

  auto cherry = load(dir + "/Cherry Grove.qplat");
  assert(meshVertexCheck(cherry) == 0);
  auto full = PlanBuild(cherry.doc, 500000);
  assert(full.trianglesAfter == full.trianglesBefore);
  auto limited = PlanBuild(cherry.doc, 50000);
  int skipped = 0;
  for (bool s : limited.skip) skipped += s;
  assert(skipped > 0 && limited.trianglesAfter < full.trianglesBefore);

  std::printf("ok: hype %lld tris, cherry %lld -> %lld at 50k (%d pieces skipped)\n", plan.trianglesAfter,
              full.trianglesBefore, limited.trianglesAfter, skipped);
}
