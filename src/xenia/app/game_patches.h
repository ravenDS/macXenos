/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_APP_GAME_PATCHES_H_
#define XENIA_APP_GAME_PATCHES_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "xenia/patcher/patch_settings.h"

namespace xe {
namespace app {

// A game's patch files, for the dashboard's Game patches (Home > a recent
// game): read, a patch turned on or off, a new file made for a game that has
// none. Where they live and the per-game setting: patcher/patch_settings.h.
// The format: https://github.com/xenia-canary/game-patches

struct GamePatch {
  std::string name;
  std::string description;
  std::string author;
  bool enabled = false;
};

struct GamePatchFile {
  std::filesystem::path path;
  std::string file_name;
  // Shipped with the program, with no user file of the same name yet.
  bool built_in = false;
  // As the file says.
  std::string title_name;
  uint32_t title_id = 0;
  std::vector<uint64_t> hashes;
  std::vector<std::string> media_ids;
  // Why it can't be read ("line 12: ..."); empty when it reads. PatchDB
  // skips a file that doesn't.
  std::string error;
  std::vector<GamePatch> patches;
};

GamePatchFile ReadGamePatchFile(const std::filesystem::path& path,
                                bool built_in);

// `title_id`'s files: "<title ID>*.patch.toml" in the user's folder, and the
// built-in ones no user file replaces. By file name.
std::vector<GamePatchFile> ListGamePatchFiles(
    const std::filesystem::path& user_folder,
    const std::filesystem::path& built_in_folder, uint32_t title_id);

// Names, sizes and times of those files, to notice when one changes.
std::string GamePatchFilesStamp(const std::filesystem::path& user_folder,
                                const std::filesystem::path& built_in_folder,
                                uint32_t title_id);

// `text` (a patch file) with the `index`th [[patch]]'s is_enabled set, and
// every other byte as it was: only that value changes, or a line is added
// when the patch has none. Empty, with `error`, when it can't be done.
std::optional<std::string> SetPatchEnabledInText(const std::string& text,
                                                 size_t index, bool enabled,
                                                 std::string* error);

// Turns a file's patch on or off. A built-in file is copied to `user_folder`
// first (a user file of the same name replaces it); `written` is the file
// changed.
bool SetGamePatchEnabled(const std::filesystem::path& user_folder,
                         const GamePatchFile& file, size_t index, bool enabled,
                         std::filesystem::path* written, std::string* error);

// "Game: Part 2" -> "Game Part 2": the title as a file name holds it.
std::string PatchFileTitle(std::string_view title_name);

// A file for a game that has none, for the user to fill in:
// "<title ID> - <title>.patch.toml" in `user_folder`, its hash the modules
// the game was seen to run (none: an empty hash, and how to find it).
std::optional<std::filesystem::path> CreateGamePatchFile(
    const std::filesystem::path& user_folder, uint32_t title_id,
    const std::string& title_name,
    const std::vector<patcher::TitleModule>& modules, std::string* error);

}  // namespace app
}  // namespace xe

#endif  // XENIA_APP_GAME_PATCHES_H_
