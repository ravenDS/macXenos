/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_APP_INSTALLED_CONTENT_H_
#define XENIA_APP_INSTALLED_CONTENT_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xe {
namespace app {

// What is installed in the content folder (Install Content, or what games
// downloaded or made there), for the dashboard's Manage Content.
//
// A package is extracted to
//   <content root>/<profile XUID>/<title ID>/<content type>/<package>/
// with its header (its name, type and owner, and the licenses it grants)
// beside the type folders, in
//   <content root>/<XUID>/<title ID>/Headers/<content type>/<package>.header
// Saved games and profiles aren't listed: Profiles has them. Neither is the
// dashboard's own content (title FFFE07D1: profiles, the gamer pictures
// macXenos downloads).
//
// When macXenos installed a package it also kept what the package says of
// itself (Emulator::SaveContentPackageInfo), under `info_root`:
//   <info root>/<XUID>/<title ID>/<content type>/<package>.toml and .png

struct InstalledContent {
  uint64_t xuid = 0;  // 0: every profile's.
  uint32_t title_id = 0;
  uint32_t content_type = 0;
  // The package's folder name: its content ID, for a download.
  std::string file_name;
  // Its name, from its header; empty without one.
  std::string display_name;
  // The licenses it grants, a mask of bits (0x1 the commonest), from its
  // header: what a game is told it has, before the license_mask and
  // addon_full_license settings add theirs. None when the header doesn't say:
  // one a game wrote for content it made, or no header.
  std::optional<uint32_t> license_mask;
  std::filesystem::path path;  // The package folder.
  uint64_t size = 0;           // All its files, in bytes.
  uint32_t file_count = 0;
  // From the package itself, when macXenos installed it; else empty.
  std::string title_name;
  std::string description;
  std::string publisher;
  // Its picture, from the package when macXenos installed it, or the one a
  // game gave it; empty for none.
  std::filesystem::path thumbnail;

  // "XUID/TITLE/TYPE/package", relative to the content root: what the
  // dashboard names it by.
  std::string key() const;
};

// Every package installed, in no particular order.
std::vector<InstalledContent> ListInstalledContent(
    const std::filesystem::path& content_root,
    const std::filesystem::path& info_root);

// The package `key` names, if it's one ListInstalledContent lists.
std::optional<InstalledContent> FindInstalledContent(
    const std::filesystem::path& content_root,
    const std::filesystem::path& info_root, std::string_view key);

// How many packages ListInstalledContent lists for `title_id`, every
// profile's, without reading them.
uint32_t CountInstalledContent(const std::filesystem::path& content_root,
                               uint32_t title_id);

// The title update the kernel applies to `title_id` (KernelState::
// FindTitleUpdate: the first package folder listed in XUID 0's 000B0000),
// or empty when none is installed.
std::filesystem::path FindTitleUpdate(const std::filesystem::path& content_root,
                                      uint32_t title_id);

// Deletes a package: its folder, its header and picture, and what macXenos
// kept about it. True when it's gone.
bool DeleteInstalledContent(const std::filesystem::path& content_root,
                            const std::filesystem::path& info_root,
                            const InstalledContent& content);

}  // namespace app
}  // namespace xe

#endif  // XENIA_APP_INSTALLED_CONTENT_H_
