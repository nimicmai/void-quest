#pragma once

#include "UnityEngine/Camera.hpp"
#include "UnityEngine/SceneManagement/Scene.hpp"
#include "UnityEngine/Texture.hpp"

namespace voidenv {

void OnSceneLoaded(UnityEngine::SceneManagement::Scene scene);
void OnGameplayCamera(UnityEngine::Camera *camera);
UnityEngine::Camera *GameplayCamera();
UnityEngine::Texture *LightTexture(UnityEngine::Texture *original);
void ApplyEnvironment();

}
