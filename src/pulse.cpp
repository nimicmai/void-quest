#include "pulse.hpp"

#include <cmath>
#include <optional>

#include "UnityEngine/CameraClearFlags.hpp"
#include "UnityEngine/Time.hpp"
#include "environment.hpp"
#include "settings.hpp"

namespace voidenv {

namespace {

constexpr float kFadeSeconds = 0.12f;

std::optional<UnityEngine::CameraClearFlags> gameClearFlags;
UnityEngine::Color gameBackground{0, 0, 0, 1};
UnityEngine::Color color{0, 0, 0, 1};
float startTime = -1000.0f;
float peak = 0.0f;
float appliedK = -1;

bool isBigFlash(int type, int value) {
  if (type != 0 && type != 4) return false;
  return value == 2 || value == 3 || value == 6 || value == 7 || value == 10 || value == 11;
}

}

void ResetPulse() {
  gameClearFlags.reset();
  startTime = -1000.0f;
  appliedK = -1;
}

void ApplyPulseCamera() {
  auto camera = GameplayCamera();
  if (!camera) return;
  if (!gameClearFlags) {
    gameClearFlags = camera->get_clearFlags();
    gameBackground = camera->get_backgroundColor();
  }
  if (WantPulse(CurrentSettings().Get())) {
    camera->set_clearFlags(UnityEngine::CameraClearFlags::SolidColor);
  } else {
    camera->set_clearFlags(*gameClearFlags);
    camera->set_backgroundColor(gameBackground);
  }
}

void OnPulseEvent(int type, int value, float brightness, UnityEngine::Color highlight) {
  if (!isBigFlash(type, value)) return;
  const Settings &cfg = CurrentSettings().Get();
  if (!WantPulse(cfg)) return;
  if (!(brightness > 0.0f)) brightness = 1.0f;
  if (brightness > 1.2f) brightness = 1.2f;
  color = highlight;
  peak = cfg.pulseStrength * brightness;
  startTime = UnityEngine::Time::get_time();
}

void UpdatePulse() {
  auto camera = GameplayCamera();
  if (!camera || !WantPulse(CurrentSettings().Get())) return;
  float age = UnityEngine::Time::get_time() - startTime;
  float k = age < 0 ? 0.0f : peak * std::exp(-age / kFadeSeconds);
  if (k < 0.002f) k = 0.0f;
  if (k == appliedK) return;
  appliedK = k;
  camera->set_backgroundColor(UnityEngine::Color(color.r * k, color.g * k, color.b * k, 1.0f));
}

}
