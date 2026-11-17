#pragma once

#include "GlobalNamespace/BeatmapCallbacksController.hpp"
#include "GlobalNamespace/ColorScheme.hpp"
#include "UnityEngine/Color.hpp"

namespace voidenv {

void OnCallbacksUpdate(GlobalNamespace::BeatmapCallbacksController *callbacks, float songTime);
void CaptureColorScheme(GlobalNamespace::ColorScheme *scheme);
void CaptureEffectColors(int value, bool boost, UnityEngine::Color normal, UnityEngine::Color highlight);

}
