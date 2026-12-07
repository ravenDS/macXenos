/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_APP_GAME_INFO_H_
#define XENIA_APP_GAME_INFO_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace xe {
namespace app {

// What a game's file says of the game, for the Home blade's recent games:
// read from its default.xex's header (plain on disc; only the image behind
// it is encrypted) and, for a package, from the package's own header.

struct XexHeaderInfo {
  uint32_t title_id = 0;
  uint32_t media_id = 0;
  uint32_t version = 0;       // xex2_version: major.minor.build.qfe
  uint32_t base_version = 0;  // the version title updates build on
  uint8_t disc_number = 0;
  uint8_t disc_count = 0;
  // The regions it runs in (xex2_region_flags: 0xFF NTSC-U, 0xFF00 NTSC-J,
  // 0xFF0000 PAL, all set: region free); none when the header has no
  // security info.
  std::optional<uint32_t> region;
  // A patch (.xexp, a title update): the version it makes the game.
  std::optional<uint32_t> patch_target_version;
};

// An XEX2 header, from the start of the file.
std::optional<XexHeaderInfo> ParseXexHeader(const std::vector<uint8_t>& data);

struct GameInfo {
  enum class Format {
    kUnknown,
    kExecutable,  // default.xex, in a folder of the game's files
    kDiscImage,   // .iso
    kZarchive,    // .zar, a compressed disc image
    kPackage,     // Arcade, Games on Demand, a demo...
  };
  Format format = Format::kUnknown;
  // A package's XContent type (0xD0000 Arcade, 0x7000 Games on Demand...).
  uint32_t content_type = 0;
  // Nothing read: the file is gone, or isn't a game.
  bool read = false;
  XexHeaderInfo xex;
  // Bytes on disk: the image, or the package with its data; 0 for a folder.
  uint64_t size = 0;
};

GameInfo ReadGameInfo(const std::filesystem::path& path);

// The version a title update makes the game: its default.xexp's (else its
// first .xexp's) delta patch target, from the update's package folder.
std::optional<uint32_t> ReadTitleUpdateVersion(
    const std::filesystem::path& package_folder);

}  // namespace app
}  // namespace xe

#endif  // XENIA_APP_GAME_INFO_H_
