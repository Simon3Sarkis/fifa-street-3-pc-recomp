// fifastreet3 - shader preparation at first start.

#pragma once

#include <filesystem>

namespace rex::filesystem {
class VirtualFileSystem;
}

namespace fs3 {

// Fills the shader cache (cache_root/shaders/shareable) with the game's shaders and pipeline
// descriptions before the game draws anything, so a new player's first menus and match don't
// stop to build them. The microcode comes from the player's own game files; only what is missing
// from the cache is added. Call before the cache is loaded (OnPreLaunchModule).
void PrepareShaders(rex::filesystem::VirtualFileSystem* vfs,
                    const std::filesystem::path& cache_root);

}  // namespace fs3
