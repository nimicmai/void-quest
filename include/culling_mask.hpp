#pragma once

namespace voidenv {

constexpr int kEnvironmentLayers = (1 << 13) | (1 << 14) | (1 << 29);

constexpr int EnvironmentCullingMask(int original, bool hide) {
  return hide ? (original & ~kEnvironmentLayers) : original;
}

}
