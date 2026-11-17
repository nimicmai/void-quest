#include "environment.hpp"

#include <optional>
#include <string>
#include <vector>

#include "GlobalNamespace/BloomFogSO.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/SceneManagement/SceneManager.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/Transform.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "culling_mask.hpp"
#include "main.hpp"
#include "platforms.hpp"
#include "pulse.hpp"
#include "scene_filter.hpp"
#include "settings.hpp"

namespace voidenv {

namespace {

using UnityEngine::Renderer;
using UnityEngine::SceneManagement::Scene;

constexpr const char *kMenuScene = "MainMenu";
constexpr const char *kMenuEnvironment = "MainMenuEnvironment";
constexpr const char *kMenuEnvironmentObjects[] = {"Wrapper/MenuEnvironmentManager",
                                                   "Wrapper/MenuEnvironmentCore"};

struct HiddenRenderer {
  SafePtrUnity<Renderer> renderer;
  std::string scene;
};
std::vector<HiddenRenderer> hidden;

std::optional<SafePtrUnity<UnityEngine::Camera>> gameplayCamera;
int gameplayCameraMask = 0;
std::optional<bool> gameFogEnabled;

bool shouldHide(const std::string &scene, const Settings &cfg) {
  return cfg.enabled && ShouldHideScene(scene, cfg.hideEnvironment, cfg.hideMenuEnvironment);
}

void pruneHidden() {
  std::vector<HiddenRenderer> alive;
  alive.reserve(hidden.size());
  for (auto &h : hidden) {
    if (h.renderer) alive.push_back(h);
  }
  hidden.clear();
  for (auto &h : alive) hidden.push_back(h);
}

int hideUnder(UnityEngine::GameObject *object, const std::string &trackAs) {
  int count = 0;
  for (auto renderer : object->GetComponentsInChildren<Renderer *>(true)) {
    if (renderer && renderer->get_enabled()) {
      renderer->set_enabled(false);
      hidden.push_back({SafePtrUnity<Renderer>(renderer), trackAs});
      count++;
    }
  }
  return count;
}

void hideScene(Scene scene, const std::string &name) {
  int count = 0;
  for (auto root : scene.GetRootGameObjects()) {
    if (root) count += hideUnder(root, name);
  }

}

void hideMenuEnvironment(Scene menu) {
  int count = 0;
  for (auto root : menu.GetRootGameObjects()) {
    if (!root) continue;
    for (auto path : kMenuEnvironmentObjects) {
      std::string_view p(path);
      auto slash = p.find('/');
      if (std::string(root->get_name()) != p.substr(0, slash)) continue;
      auto child = root->get_transform()->Find(std::string(p.substr(slash + 1)));
      if (child) count += hideUnder(child->get_gameObject(), kMenuEnvironment);
    }
  }

}

void applyFog(const Settings &cfg) {
  for (auto fog : UnityEngine::Resources::FindObjectsOfTypeAll<GlobalNamespace::BloomFogSO *>()) {
    if (!fog) continue;
    if (!gameFogEnabled) gameFogEnabled = fog->get_bloomFogEnabled();
    bool want = WantBloomFog(*gameFogEnabled, cfg);
    if (fog->get_bloomFogEnabled() != want) fog->set_bloomFogEnabled(want);
  }
}

void applyCullingMask(const Settings &cfg) {
  auto camera = GameplayCamera();
  if (!camera) return;
  int mask = EnvironmentCullingMask(gameplayCameraMask, cfg.enabled && cfg.hideEnvironment);
  if (PlatformActive()) mask |= 1 << kPlatformLayer;
  camera->set_cullingMask(mask);
}

constexpr const char *kFloorParts[] = {"PlayersPlace"};
constexpr const char *kHighwayParts[] = {"TrackConstruction", "Construction", "Floor", "FloorConstruction"};

void showPart(UnityEngine::GameObject *part) {
  for (auto renderer : part->GetComponentsInChildren<Renderer *>(true)) {
    if (!renderer) continue;
    auto go = renderer->get_gameObject();
    if (std::string(go->get_name()).find("Mirror") != std::string::npos) continue;
    go->set_layer(kPlatformLayer);
    renderer->set_enabled(true);
  }
}

template <size_t N> void showParts(Scene scene, const char *const (&names)[N]) {
  for (auto root : scene.GetRootGameObjects()) {
    if (!root) continue;
    for (auto name : names) {
      if (std::string(root->get_name()) == name) {
        showPart(root);
      } else if (auto child = root->get_transform()->Find(name)) {
        showPart(child->get_gameObject());
      }
    }
  }
}

void keepPlatformParts(Scene scene) {
  KeepParts keep = PlatformKeeps();
  if (keep.floor) showParts(scene, kFloorParts);
  if (keep.highway) showParts(scene, kHighwayParts);
}

}

UnityEngine::Camera *GameplayCamera() {
  return (gameplayCamera && *gameplayCamera) ? gameplayCamera->ptr() : nullptr;
}

void OnSceneLoaded(Scene scene) {
  pruneHidden();
  const Settings &cfg = CurrentSettings().Get();
  std::string name = scene.get_name();
  if (name == kMenuScene && shouldHide(kMenuEnvironment, cfg)) hideMenuEnvironment(scene);
  if (!shouldHide(name, cfg)) return;
  hideScene(scene, name);
  if (name.find("Menu") == std::string::npos) {
    SpawnPlatform(scene);
    keepPlatformParts(scene);
    applyCullingMask(cfg);
  }
}

void OnGameplayCamera(UnityEngine::Camera *camera) {
  gameplayCamera.emplace(camera);
  gameplayCameraMask = camera->get_cullingMask();
  const Settings &cfg = CurrentSettings().Get();
  ResetPulse();
  ApplyPulseCamera();
  applyCullingMask(cfg);
  applyFog(cfg);
}

UnityEngine::Texture *LightTexture(UnityEngine::Texture *original) {
  if (BlackOutLightTexture(CurrentSettings().Get(), GameplayCamera() != nullptr)) {
    return UnityEngine::Texture2D::get_blackTexture().ptr();
  }
  return original;
}

void ApplyEnvironment() {
  const Settings &cfg = CurrentSettings().Get();
  applyCullingMask(cfg);
  applyFog(cfg);
  ApplyPulseCamera();

  pruneHidden();
  std::vector<HiddenRenderer> keep;
  for (auto &h : hidden) {
    if (shouldHide(h.scene, cfg)) {
      keep.push_back(h);
    } else {
      h.renderer->set_enabled(true);
    }
  }
  hidden.clear();
  for (auto &h : keep) hidden.push_back(h);

  for (int i = 0; i < UnityEngine::SceneManagement::SceneManager::get_sceneCount(); i++) {
    Scene scene = UnityEngine::SceneManagement::SceneManager::GetSceneAt(i);
    if (!scene.get_isLoaded()) continue;
    std::string name = scene.get_name();
    if (shouldHide(name, cfg)) hideScene(scene, name);
    if (name == kMenuScene && shouldHide(kMenuEnvironment, cfg)) hideMenuEnvironment(scene);
    if (shouldHide(name, cfg) && name.find("Menu") == std::string::npos) keepPlatformParts(scene);
  }
}

}
