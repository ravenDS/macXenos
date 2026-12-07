/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_PATCHER_PATCH_SETTINGS_H_
#define XENIA_PATCHER_PATCH_SETTINGS_H_

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace xe {
namespace patcher {

// Where game patches live, and what macXenos keeps per game beside the patch
// files (whose own `is_enabled` says which patches of a file apply).
//
// Patch files use the game-patches format
// (https://github.com/xenia-canary/game-patches), one or more per game, named
// "<title ID> - <title name>.patch.toml":
// - the user's, in the storage root's patches/ folder;
// - built-in ones shipped with the program (docs/game_patches): game_patches/
//   beside a bare binary, Contents/Resources/game_patches/ in the app bundle.
//   A user file of the same name replaces a built-in one.
std::filesystem::path UserPatchesFolder(
    const std::filesystem::path& storage_root);
// Empty when the program has none.
std::filesystem::path BuiltInPatchesFolder();

// Per game, in the storage root's patch_settings.toml:
//   [apply]                 "415608C3" = true or false: whether the game's
//                           patches apply, whatever apply_patches says. A
//                           game not listed follows apply_patches.
//   [modules."415608C3"]    "default.xex" = "3B1E3C6D1A2B4C5D": the module
//                           hash of each executable the game last ran, as a
//                           patch file's `hash` names it.
enum class TitlePatches { kDefault, kOn, kOff };

TitlePatches GetTitlePatches(const std::filesystem::path& storage_root,
                             uint32_t title_id);
bool SetTitlePatches(const std::filesystem::path& storage_root,
                     uint32_t title_id, TitlePatches setting);
// Whether a game's patches apply: its own setting, else `apply_patches`.
bool TitlePatchesApply(const std::filesystem::path& storage_root,
                       uint32_t title_id, bool apply_patches);

struct TitleModule {
  std::string name;  // "default.xex"
  uint64_t hash = 0;
};
// In name order.
std::vector<TitleModule> GetTitleModules(
    const std::filesystem::path& storage_root, uint32_t title_id);
// Keeps `name`'s hash (a title update changes it). Does nothing when it is
// already the one kept.
void RecordTitleModule(const std::filesystem::path& storage_root,
                       uint32_t title_id, const std::string& name,
                       uint64_t hash);

}  // namespace patcher
}  // namespace xe

#endif  // XENIA_PATCHER_PATCH_SETTINGS_H_
