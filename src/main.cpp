#include "main.hpp"

#include "config.hpp"
#include "hooks.hpp"
#include "scotland2/shared/modloader.h"
#include "settings_ui.hpp"

static modloader::ModInfo modInfo{MOD_ID, VERSION, 0};

MOD_EXTERN_FUNC void setup(CModInfo *info) noexcept {
  *info = modInfo.to_c();
  Paper::Logger::RegisterFileContextId(PaperLogger.tag);
  PaperLogger.info("Void {} setup()", VERSION);
  voidenv::LoadConfig(modInfo);
}

MOD_EXTERN_FUNC void late_load() noexcept {
  il2cpp_functions::Init();
  voidenv::InstallHooks();
  voidenv::RegisterSettingsUi();
}
