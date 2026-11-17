#include "platforms.hpp"

#include <dirent.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <random>

#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/MaterialPropertyBlock.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Rendering/IndexFormat.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/SceneManagement/SceneManager.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector2.hpp"
#include "UnityEngine/Vector3.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "bsml/shared/Helpers/utilities.hpp"
#include "main.hpp"
#include "qplat.hpp"
#include "settings.hpp"

namespace voidenv {

namespace {

using rapidjson::Value;
using UnityEngine::Color;
using UnityEngine::GameObject;
using UnityEngine::Material;
using UnityEngine::Mesh;
using UnityEngine::Transform;
using UnityEngine::Vector3;

constexpr int kEventTypes = 5;

struct GameMaterials {
  SafePtrUnity<Material> dark, glow, transparentGlow;
  SafePtrUnity<UnityEngine::Shader> lit, unlitTexture;
  bool Complete() const { return dark && glow && transparentGlow && lit; }
};

struct RingSet {
  std::vector<SafePtrUnity<Transform>> rings;
  std::vector<float> angle, delay;
  int eventType = -1;
  float step = 0, flexy = 1, target = 0, dir = 1;
  float lastEventTime = -1000;
};

struct LightState {
  Color from{0, 0, 0, 0}, to{0, 0, 0, 0};
  float start = 0, duration = 0;
  bool seen = false;

  Color At(float now) const {
    if (duration <= 0 || now >= start + duration) return to;
    float t = std::max(0.0f, (now - start) / duration);
    return Color(from.r + (to.r - from.r) * t, from.g + (to.g - from.g) * t, from.b + (to.b - from.b) * t,
                 from.a + (to.a - from.a) * t);
  }
};

struct Spawned {
  SafePtrUnity<GameObject> root;
  std::map<int, SafePtrUnity<Material>> lightMaterials;
  std::vector<SafePtrUnity<UnityEngine::Renderer>> lightRenderers[kEventTypes];
  std::vector<RingSet> rings;
  std::vector<SafePtrUnity<UnityEngine::Object>> assets;
};

std::optional<QPlat> loaded;
std::optional<GameMaterials> gameMaterials;
std::optional<Spawned> spawned;
LightState lights[kEventTypes];
Color appliedColor[kEventTypes];
bool applied[kEventTypes] = {};
std::optional<SafePtr<UnityEngine::MaterialPropertyBlock>> lightBlock;
int colorId = 0;
bool ringEffectsSeen = false;
int lastRingEffectFrame = -1;
std::mt19937 rng{std::random_device{}()};

template <typename T> T *own(T *asset) {
  if (asset && spawned) spawned->assets.emplace_back(static_cast<UnityEngine::Object *>(asset));
  return asset;
}

void destroySpawned() {
  if (!spawned) return;
  if (spawned->root) UnityEngine::Object::Destroy(spawned->root.ptr());
  for (auto &a : spawned->assets) {
    if (a) UnityEngine::Object::Destroy(a.ptr());
  }
  spawned.reset();
}

Color jsonColor(const Value &v, Color fallback = {1, 1, 1, 1}) {
  if (!v.IsArray() || v.Size() < 4) return fallback;
  return Color(v[0].GetFloat(), v[1].GetFloat(), v[2].GetFloat(), v[3].GetFloat());
}

Vector3 jsonVector(const Value &v) { return Vector3(v[0].GetFloat(), v[1].GetFloat(), v[2].GetFloat()); }

Material *findMaterial(std::string_view name) {
  for (auto m : UnityEngine::Resources::FindObjectsOfTypeAll<Material *>()) {
    if (m && std::string(m->get_name()) == name) return m;
  }
  return nullptr;
}

UnityEngine::Shader *findShader(std::string_view name) {
  for (auto s : UnityEngine::Resources::FindObjectsOfTypeAll<UnityEngine::Shader *>()) {
    if (s && std::string(s->get_name()) == name) return s;
  }
  return nullptr;
}

Material *newLitMaterial(Material *environmentBase, UnityEngine::Shader *shader, bool textured) {
  auto mat = environmentBase ? Material::New_ctor(environmentBase) : Material::New_ctor(shader);
  for (auto keyword : {"DIFFUSE", "ENABLE_DIFFUSE"}) mat->EnableKeyword(keyword);
  mat->SetFloat("_EnableDiffuse", 1);
  if (textured) {
    for (auto keyword : {"DIFFUSE_TEXTURE", "ENABLE_DIFFUSE_TEXTURE", "_DIFFUSE_TEXTURE_SOURCE_TEXTURE"}) {
      mat->EnableKeyword(keyword);
    }
    mat->SetFloat("_EnableDiffuseTexture", 1);
  }
  return mat;
}

GameMaterials &materialsFromGame() {
  if (gameMaterials && gameMaterials->Complete()) return *gameMaterials;
  gameMaterials.emplace();
  auto &g = *gameMaterials;
  if (auto m = findMaterial("DarkEnvironmentSimple")) g.dark.emplace(m);
  for (auto [name, slot] : {std::pair{"EnvLightOpaque", &g.glow}, std::pair{"EnvLight", &g.transparentGlow}}) {
    if (auto m = findMaterial(name)) {
      m->DisableKeyword("ENABLE_HEIGHT_FOG");
      slot->emplace(m);
    }
  }
  for (auto name : {"Custom/SimpleLit", "Standard", "Legacy Shaders/Diffuse"}) {
    if (auto s = findShader(name)) {
      g.lit.emplace(s);
      break;
    }
  }
  if (auto s = findShader("Unlit/Texture")) {
    g.unlitTexture.emplace(s);
  } else if (auto found = UnityEngine::Shader::Find("Unlit/Texture")) {
    g.unlitTexture.emplace(found.ptr());
  }
  return g;
}

Mesh *buildMesh(const QPlat &q, const Value &m) {
  int n = m["vertexCount"].GetInt();
  auto verts = BlobArray<float>(q, m, "vertices");
  if ((int)verts.size() < n * 3) return nullptr;
  auto mesh = own(Mesh::New_ctor());
  if (m.HasMember("name")) mesh->set_name(m["name"].GetString());
  if (n > 65000) mesh->set_indexFormat(UnityEngine::Rendering::IndexFormat::UInt32);

  ArrayW<Vector3> v(n);
  for (int i = 0; i < n; i++) v[i] = Vector3(verts[i * 3], verts[i * 3 + 1], verts[i * 3 + 2]);
  mesh->set_vertices(v);

  auto normals = BlobArray<float>(q, m, "normals");
  bool hasNormals = (int)normals.size() >= n * 3;
  if (hasNormals) {
    ArrayW<Vector3> nv(n);
    for (int i = 0; i < n; i++) nv[i] = Vector3(normals[i * 3], normals[i * 3 + 1], normals[i * 3 + 2]);
    mesh->set_normals(nv);
  }
  auto uv = BlobArray<float>(q, m, "uv0");
  if ((int)uv.size() >= n * 2) {
    ArrayW<UnityEngine::Vector2> uvw(n);
    for (int i = 0; i < n; i++) uvw[i] = UnityEngine::Vector2(uv[i * 2], uv[i * 2 + 1]);
    mesh->set_uv(uvw);
  }
  auto colors = BlobArray<float>(q, m, "colors");
  if ((int)colors.size() >= n * 4) {
    ArrayW<Color> cw(n);
    for (int i = 0; i < n; i++) cw[i] = Color(colors[i * 4], colors[i * 4 + 1], colors[i * 4 + 2], colors[i * 4 + 3]);
    mesh->set_colors(cw);
  }

  auto &subs = m["submeshes"];
  mesh->set_subMeshCount((int)subs.Size());
  for (rapidjson::SizeType s = 0; s < subs.Size(); s++) {
    size_t len = 0;
    const uint8_t *p = BlobRange(q, subs[s], len);
    if (!p) continue;
    size_t count = len / 4;
    ArrayW<int32_t> tris(count);
    std::memcpy(tris.begin(), p, count * 4);
    for (size_t i = 0; i < count; i++) {
      if (tris[i] < 0 || tris[i] >= n) tris[i] = 0;
    }
    mesh->SetTriangles(tris, (int)s, false);
  }
  if (!hasNormals) mesh->RecalculateNormals();
  mesh->RecalculateBounds();
  return mesh;
}

Mesh *unitCube() {
  static const float v[] = {0.5f, -0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f, 0.5f, -0.5f, 0.5f, 0.5f, 0.5f,
                            -0.5f, -0.5f, -0.5f, -0.5f, -0.5f, 0.5f, -0.5f, 0.5f, -0.5f, -0.5f, 0.5f, 0.5f};
  static const int t[] = {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 2, 6, 7, 2, 7, 3,
                          0, 1, 5, 0, 5, 4, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5};
  auto mesh = own(Mesh::New_ctor());
  ArrayW<Vector3> verts(8);
  for (int i = 0; i < 8; i++) verts[i] = Vector3(v[i * 3], v[i * 3 + 1], v[i * 3 + 2]);
  mesh->set_vertices(verts);
  ArrayW<int32_t> tris(36);
  for (int i = 0; i < 36; i++) tris[i] = t[i];
  mesh->SetTriangles(tris, 0);
  mesh->RecalculateNormals();
  mesh->RecalculateBounds();
  return mesh;
}

UnityEngine::Texture2D *buildTexture(const QPlat &q, const Value &t) {
  size_t len = 0;
  const uint8_t *p = BlobRange(q, t["png"], len);
  if (!p) return nullptr;
  ArrayW<uint8_t> data(len);
  std::memcpy(data.begin(), p, len);
  return own(BSML::Utilities::LoadTextureRaw(data));
}

Material *buildMaterial(const Value &m, const std::vector<SafePtrUnity<UnityEngine::Texture2D>> &textures,
                        GameMaterials &g) {
  std::string kind = m["kind"].GetString();
  if (kind == "dark" && g.dark) return g.dark.ptr();
  if (kind == "glow" && g.glow) return g.glow.ptr();
  if (kind == "transparent_glow" && g.transparentGlow) return g.transparentGlow.ptr();

  Color c = jsonColor(m["color"]);
  bool hasEmission = m.HasMember("emission") && m["emission"].IsArray();
  std::string shader = m.HasMember("shader") ? m["shader"].GetString() : "";
  int tex = m.HasMember("texture") ? m["texture"].GetInt() : -1;
  bool textured = tex >= 0 && tex < (int)textures.size() && textures[tex];
  bool glowy = hasEmission || shader.find("Glow") != std::string::npos || shader.find("Neon") != std::string::npos;
  bool unlit = shader.starts_with("Unlit/");

  Material *mat = nullptr;
  if (glowy && !textured && g.glow) {
    mat = own(Material::New_ctor(g.glow.ptr()));
    if (hasEmission) c = jsonColor(m["emission"], c);
  } else if (unlit && textured && g.unlitTexture) {
    mat = own(Material::New_ctor(g.unlitTexture.ptr()));
  } else if (g.lit) {
    bool darkIsLit = g.dark && g.dark->get_shader() && g.dark->get_shader().ptr() == g.lit.ptr();
    mat = own(newLitMaterial(darkIsLit ? g.dark.ptr() : nullptr, g.lit.ptr(), textured));
  } else if (g.dark) {
    mat = own(Material::New_ctor(g.dark.ptr()));
  }
  if (!mat) return nullptr;
  mat->SetColor("_Color", c);
  for (auto prop : {"_BaseColor", "_TintColor", "_MainColor"}) {
    if (mat->HasProperty(prop)) mat->SetColor(prop, c);
  }
  if (textured) {
    for (auto prop : {"_DiffuseTexture", "_MainTex", "_BaseMap", "_Tex"}) {
      if (mat->HasProperty(prop)) mat->SetTexture(prop, textures[tex].ptr());
    }
  }
  return mat;
}

Material *lightMaterial(int eventType, bool transparent, Color base) {
  auto &g = *gameMaterials;
  Material *src = transparent && g.transparentGlow ? g.transparentGlow.ptr() : g.glow ? g.glow.ptr() : nullptr;
  if (!src) return nullptr;
  if (eventType < 0) {
    auto m = own(Material::New_ctor(src));
    m->set_color(base);
    return m;
  }
  int key = eventType * 2 + (transparent ? 1 : 0);
  auto it = spawned->lightMaterials.find(key);
  if (it != spawned->lightMaterials.end() && it->second) return it->second.ptr();
  auto m = own(Material::New_ctor(src));
  m->set_color(base);
  spawned->lightMaterials.erase(key);
  spawned->lightMaterials.emplace(key, SafePtrUnity<Material>(m));
  return m;
}

void addTubeBox(GameObject *go, const Value &tube, Material *mat, Mesh *cube) {
  if (!cube || !mat) return;
  float width = tube["width"].GetFloat(), length = tube["length"].GetFloat(), center = tube["center"].GetFloat();
  auto box = GameObject::New_ctor("TubeBox");
  box->set_layer(kPlatformLayer);
  auto t = box->get_transform();
  t->SetParent(go->get_transform(), false);
  t->set_localPosition(Vector3(0, (0.5f - center) * length, 0));
  t->set_localScale(Vector3(width * 2, length, width * 2));
  box->AddComponent<UnityEngine::MeshFilter *>()->set_sharedMesh(cube);
  box->AddComponent<UnityEngine::MeshRenderer *>()->set_sharedMaterial(mat);
}

struct Assets {
  std::vector<SafePtrUnity<UnityEngine::Texture2D>> textures;
  std::vector<SafePtrUnity<Material>> materials;
  std::vector<SafePtrUnity<Mesh>> meshes;
  SafePtrUnity<Mesh> cube;
};

Assets buildAssets(const QPlat &q, const BuildPlan &plan, GameMaterials &g) {
  auto &doc = q.doc;
  Assets a;
  if (doc.HasMember("textures")) {
    for (auto &t : doc["textures"].GetArray()) a.textures.emplace_back(buildTexture(q, t));
  }
  if (doc.HasMember("materials")) {
    for (auto &m : doc["materials"].GetArray()) a.materials.emplace_back(buildMaterial(m, a.textures, g));
  }
  auto &meshes = doc["meshes"];
  a.meshes.resize(meshes.Size());
  auto &objs = doc["objects"];
  for (rapidjson::SizeType i = 0; i < objs.Size(); i++) {
    int mi = MeshIndex(objs[i]);
    if (plan.skip[i] || mi < 0 || mi >= (int)meshes.Size() || a.meshes[mi]) continue;
    a.meshes[mi] = buildMesh(q, meshes[mi]);
  }
  return a;
}

void addRenderer(GameObject *go, const Value &o, Mesh *mesh, Assets &a, GameMaterials &g) {
  go->AddComponent<UnityEngine::MeshFilter *>()->set_sharedMesh(mesh);
  auto renderer = go->AddComponent<UnityEngine::MeshRenderer *>();
  if (o.HasMember("tube")) {
    auto &tube = o["tube"];
    int id = tube["lightsID"].GetInt();
    int eventType = (id >= 1 && id <= kEventTypes) ? id - 1 : -1;
    renderer->set_sharedMaterial(lightMaterial(eventType, false, jsonColor(tube["color"])));
  } else if (o.HasMember("materials")) {
    auto &mats = o["materials"];
    ArrayW<Material *> arr(mats.Size());
    for (rapidjson::SizeType k = 0; k < mats.Size(); k++) {
      int mi = mats[k].GetInt();
      bool valid = mi >= 0 && mi < (int)a.materials.size() && a.materials[mi];
      arr[k] = valid ? a.materials[mi].ptr() : g.dark ? g.dark.ptr() : nullptr;
    }
    renderer->set_sharedMaterials(arr);
  }
  if (o.HasMember("rendererEnabled") && !o["rendererEnabled"].GetBool()) renderer->set_enabled(false);
}

std::vector<SafePtrUnity<GameObject>> buildObjects(const QPlat &q, const BuildPlan &plan, Assets &a,
                                                   GameMaterials &g, Transform *root) {
  auto &objs = q.doc["objects"];
  std::vector<SafePtrUnity<GameObject>> gos(objs.Size());
  for (rapidjson::SizeType i = 0; i < objs.Size(); i++) {
    auto &o = objs[i];
    auto go = GameObject::New_ctor(o["name"].GetString());
    gos[i] = go;
    go->set_layer(kPlatformLayer);

    int parent = o["parent"].GetInt();
    bool hasParent = parent >= 0 && parent < (int)i && gos[parent];
    auto t = go->get_transform();
    t->SetParent(hasParent ? gos[parent]->get_transform().ptr() : root, false);
    if (o.HasMember("pos")) {
      auto &r = o["rot"];
      t->set_localPosition(jsonVector(o["pos"]));
      t->set_localRotation(UnityEngine::Quaternion(r[0].GetFloat(), r[1].GetFloat(), r[2].GetFloat(), r[3].GetFloat()));
      t->set_localScale(jsonVector(o["scale"]));
    }

    int mi = MeshIndex(o);
    bool hasMesh = !plan.skip[i] && mi >= 0 && mi < (int)a.meshes.size() && a.meshes[mi];
    if (hasMesh) {
      addRenderer(go, o, a.meshes[mi].ptr(), a, g);
    } else if (o.HasMember("tube")) {
      auto &tube = o["tube"];
      int id = tube["lightsID"].GetInt();
      int eventType = (id >= 1 && id <= kEventTypes) ? id - 1 : -1;
      if (!a.cube) a.cube = unitCube();
      addTubeBox(go, tube, lightMaterial(eventType, true, jsonColor(tube["color"])), a.cube.ptr());
    }

    bool isTemplate = o.HasMember("template") && o["template"].GetBool();
    go->SetActive(o["active"].GetBool() && !isTemplate);
  }
  return gos;
}

void buildRings(const QPlat &q, const BuildPlan &plan, std::vector<SafePtrUnity<GameObject>> &gos) {
  auto &objs = q.doc["objects"];
  for (rapidjson::SizeType i = 0; i < objs.Size(); i++) {
    auto &o = objs[i];
    if (!o.HasMember("rings") || !gos[i]) continue;
    auto &r = o["rings"];
    int prefab = r.HasMember("prefab") ? r["prefab"].GetInt() : -1;
    if (prefab < 0 || prefab >= (int)gos.size() || !gos[prefab]) continue;

    auto templ = gos[prefab].ptr();
    templ->SetActive(false);
    RingSet set;
    set.eventType = r["rotation"].GetBool() ? r["rotationEvent"].GetInt() : -1;
    set.step = r["rotationStep"].GetFloat();
    set.flexy = std::max(0.05f, r["flexy"].GetFloat());
    float startAngle = r["startAngle"].GetFloat(), startStep = r["startStep"].GetFloat();
    float posStep = r["step"].GetFloat();
    set.target = startAngle;

    for (int k = 0; k < plan.ringCount[i]; k++) {
      auto ring = UnityEngine::Object::Instantiate(templ, gos[i]->get_transform().ptr(), false);
      auto rt = ring->get_transform();
      float angle = startAngle + k * startStep;
      rt->set_localPosition(Vector3(0, 0, k * posStep));
      rt->set_localEulerAngles(Vector3(0, 0, angle));
      ring->SetActive(true);
      set.rings.emplace_back(rt.ptr());
      set.angle.push_back(angle);
      set.delay.push_back(0);
    }
    spawned->rings.push_back(std::move(set));
  }
}

void registerLightRenderers(GameObject *root) {
  for (auto renderer : root->GetComponentsInChildren<UnityEngine::Renderer *>(true)) {
    if (!renderer) continue;
    auto shared = renderer->get_sharedMaterial();
    if (!shared) continue;
    for (auto &[key, mat] : spawned->lightMaterials) {
      if (mat && mat.ptr() == shared.ptr()) {
        spawned->lightRenderers[key / 2].emplace_back(renderer);
        break;
      }
    }
  }
}

void build(const QPlat &q, UnityEngine::SceneManagement::Scene scene) {
  auto &g = materialsFromGame();
  spawned.emplace();
  BuildPlan plan = PlanBuild(q.doc, CurrentSettings().Get().maxPlatformTriangles);
  if (plan.trianglesAfter < plan.trianglesBefore) {
    PaperLogger.info("platform {}: {} triangles over the limit, trimmed to {}", q.file, plan.trianglesBefore,
                     plan.trianglesAfter);
  }

  Assets assets = buildAssets(q, plan, g);
  auto root = GameObject::New_ctor("VoidPlatform");
  UnityEngine::SceneManagement::SceneManager::MoveGameObjectToScene(root, scene);
  spawned->root.emplace(root);

  auto gos = buildObjects(q, plan, assets, g, root->get_transform().ptr());
  buildRings(q, plan, gos);
  registerLightRenderers(root);
  PaperLogger.info("platform {} spawned: {} objects, {} triangles, {} ring sets", q.file, gos.size(),
                   plan.trianglesAfter, spawned->rings.size());
}

}

std::vector<std::string> ListPlatforms() {
  std::vector<std::string> out;
  if (DIR *dir = opendir(kPlatformDir)) {
    while (auto e = readdir(dir)) {
      std::string n = e->d_name;
      if (n.size() > 6 && n.ends_with(".qplat")) out.push_back(n.substr(0, n.size() - 6));
    }
    closedir(dir);
  }
  std::sort(out.begin(), out.end());
  return out;
}

void SpawnPlatform(UnityEngine::SceneManagement::Scene scene) {
  ringEffectsSeen = false;
  for (auto &l : lights) l = {};
  std::fill(std::begin(applied), std::end(applied), false);
  destroySpawned();
  const Settings &cfg = CurrentSettings().Get();
  if (!cfg.enabled || !cfg.hideEnvironment || cfg.platform.empty()) return;

  if (!loaded || loaded->file != cfg.platform) {
    loaded.reset();
    QPlat q;
    std::string error;
    if (!ReadQPlat(std::string(kPlatformDir) + cfg.platform + ".qplat", q, error)) {
      PaperLogger.warn("platform {}: {}", cfg.platform, error);
      return;
    }
    q.file = cfg.platform;
    loaded.emplace(std::move(q));
  }
  try {
    build(*loaded, scene);
  } catch (const std::exception &e) {
    PaperLogger.error("platform {}: build failed: {}", cfg.platform, e.what());
    destroySpawned();
  }
}

bool PlatformActive() { return spawned && spawned->root; }

KeepParts PlatformKeeps() {
  KeepParts keep;
  if (!PlatformActive() || !loaded || !loaded->doc.HasMember("hide")) return keep;
  auto &hide = loaded->doc["hide"];
  auto flag = [&](const char *name) { return hide.HasMember(name) && hide[name].IsBool() && hide[name].GetBool(); };
  keep.floor = !flag("hideDefaultPlatform");
  keep.highway = !flag("hideHighway");
  return keep;
}

void OnLightEvent(int eventType, int value, float brightness, Color normal, Color highlight) {
  if (eventType < 0 || eventType >= kEventTypes) return;
  if (!(brightness > 0)) brightness = 1;
  auto scale = [brightness](Color c) { return Color(c.r * brightness, c.g * brightness, c.b * brightness, c.a); };
  auto &l = lights[eventType];
  float now = UnityEngine::Time::get_time();
  Color current = l.At(now);
  Color off(normal.r, normal.g, normal.b, 0);
  l.seen = true;
  l.start = now;
  switch (value) {
    case 0:
      l.from = l.to = Color(0, 0, 0, 0);
      l.duration = 0;
      break;
    case 2: case 6: case 10:
      l.from = scale(highlight);
      l.to = scale(normal);
      l.duration = 0.6f;
      break;
    case 3: case 7: case 11:
      l.from = scale(highlight);
      l.to = off;
      l.duration = 1.5f;
      break;
    case 4: case 8: case 12:
      l.from = current;
      l.to = scale(normal);
      l.duration = 0.2f;
      break;
    default:
      l.from = l.to = scale(normal);
      l.duration = 0;
      break;
  }
}

void OnRingSpawnerEvent(int eventType) {
  if (!PlatformActive() || ringEffectsSeen) return;
  float now = UnityEngine::Time::get_time();
  for (auto &set : spawned->rings) {
    if (set.eventType != eventType) continue;
    set.dir = (rng() & 1) ? 1.0f : -1.0f;
    set.target += set.dir * 90.0f;
    set.lastEventTime = now;
    for (size_t k = 0; k < set.delay.size(); k++) set.delay[k] = k * 0.008f;
  }
}

void OnRingEffect(float angle, float step) {
  ringEffectsSeen = true;
  int frame = UnityEngine::Time::get_frameCount();
  if (!PlatformActive() || frame == lastRingEffectFrame) return;
  lastRingEffectFrame = frame;
  float now = UnityEngine::Time::get_time();
  for (auto &set : spawned->rings) {
    if (set.eventType < 0) continue;
    set.target = angle;
    set.dir = step < 0 ? -1.0f : 1.0f;
    set.lastEventTime = now;
    for (size_t k = 0; k < set.delay.size(); k++) set.delay[k] = k * 0.008f;
  }
}

void UpdatePlatform() {
  if (!PlatformActive()) return;
  float now = UnityEngine::Time::get_time();
  if (!colorId) colorId = UnityEngine::Shader::PropertyToID("_Color");
  if (!lightBlock || !*lightBlock) lightBlock.emplace(UnityEngine::MaterialPropertyBlock::New_ctor());
  auto block = lightBlock->ptr();
  const float brightness = CurrentSettings().Get().platformLights;
  for (int type = 0; type < kEventTypes; type++) {
    if (!lights[type].seen) continue;
    Color c = lights[type].At(now);
    c = Color(c.r * brightness, c.g * brightness, c.b * brightness, c.a);
    if (applied[type] && c.r == appliedColor[type].r && c.g == appliedColor[type].g &&
        c.b == appliedColor[type].b && c.a == appliedColor[type].a) {
      continue;
    }
    applied[type] = true;
    appliedColor[type] = c;
    for (auto &[key, mat] : spawned->lightMaterials) {
      if (key / 2 == type && mat) mat->SetColor(colorId, c);
    }
    block->SetColor(colorId, c);
    for (auto &r : spawned->lightRenderers[type]) {
      if (r) r->SetPropertyBlock(block);
    }
  }
  float dt = UnityEngine::Time::get_deltaTime();
  for (auto &set : spawned->rings) {
    if (set.eventType < 0) continue;
    float ease = std::min(1.0f, dt * set.flexy * 2.0f);
    for (size_t k = 0; k < set.rings.size(); k++) {
      if (!set.rings[k] || now - set.lastEventTime < set.delay[k]) continue;
      float want = set.target + set.dir * k * set.step;
      if (std::abs(want - set.angle[k]) < 0.01f) continue;
      set.angle[k] += (want - set.angle[k]) * ease;
      set.rings[k]->set_localEulerAngles(Vector3(0, 0, set.angle[k]));
    }
  }
}

}
