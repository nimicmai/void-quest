#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifndef RAPIDJSON_HAS_STDSTRING
#define RAPIDJSON_HAS_STDSTRING 1
#endif
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"

namespace voidenv {

struct QPlat {
  std::string file;
  std::vector<uint8_t> bytes;
  size_t blobStart = 0;
  rapidjson::Document doc;
};

bool ReadQPlat(const std::string &path, QPlat &out, std::string &error);

const uint8_t *BlobRange(const QPlat &q, const rapidjson::Value &range, size_t &len);

template <typename T> std::vector<T> BlobArray(const QPlat &q, const rapidjson::Value &obj, const char *key) {
  std::vector<T> out;
  if (!obj.HasMember(key)) return out;
  size_t len = 0;
  const uint8_t *p = BlobRange(q, obj[key], len);
  if (!p) return out;
  out.resize(len / sizeof(T));
  std::memcpy(out.data(), p, out.size() * sizeof(T));
  return out;
}

int MeshIndex(const rapidjson::Value &object);

struct BuildPlan {
  std::vector<bool> skip;
  std::vector<int> ringCount;
  long long trianglesBefore = 0;
  long long trianglesAfter = 0;
};

BuildPlan PlanBuild(const rapidjson::Document &doc, int triangleLimit);

}
