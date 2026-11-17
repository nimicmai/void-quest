#pragma once

#include "UnityEngine/Color.hpp"

namespace voidenv {

void ResetPulse();
void ApplyPulseCamera();
void OnPulseEvent(int type, int value, float brightness, UnityEngine::Color highlight);
void UpdatePulse();

}
