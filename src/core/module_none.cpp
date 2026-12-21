// The launcher without a module (module.h): the common pages alone.

#include "module.h"

namespace launcher {

static_assert(!game::kHighwayPreview && !game::kCharacterImport,
              "game.h turns on what the Guitar Hero module has: recomp_launcher_add needs MODULES guitar_hero");

std::unique_ptr<Module> MakeModule(App&) { return std::make_unique<Module>(); }

void LoadModuleOptions(const Config&, const std::filesystem::path&) {}
void SaveModuleOptions(std::ostream&) {}

}  // namespace launcher
