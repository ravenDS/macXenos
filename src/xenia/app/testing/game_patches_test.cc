/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "third_party/catch/include/catch.hpp"
#include "xenia/app/game_patches.h"
#include "xenia/patcher/patch_settings.h"

namespace xe {
namespace app {
namespace test {

namespace fs = std::filesystem;

namespace {

struct Scratch {
  fs::path root;
  Scratch() {
    static int counter = 0;
    root = fs::temp_directory_path() /
           ("xe_game_patches_test_" + std::to_string(getpid()) + "_" +
            std::to_string(counter++));
    fs::remove_all(root);
    fs::create_directories(root);
  }
  ~Scratch() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};

void Write(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out << text;
}

std::string Read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream text;
  text << in.rdbuf();
  return text.str();
}

const char* kTwoPatches =
    "# Comment kept as it is.\n"
    "title_name = \"Example Game: Sequel\"\n"
    "title_id = \"415608C3\"\n"
    "hash = [\n"
    "    \"3B1E3C6D1A2B4C5D\", # default_mp.xex\n"
    "    \"0123456789ABCDEF\",\n"
    "]\n"
    "media_id = \"2E8C1B6A\"\n"
    "\n"
    "[[patch]]\n"
    "    name = \"Unlock FPS\"\n"
    "    desc = \"\"\"Removes the 60 fps cap.\n"
    "Needs vsync off.\"\"\"\n"
    "    author = \"Someone\"\n"
    "    is_enabled = false # off by default\n"
    "\n"
    "    [[patch.be32]]\n"
    "        address = 0x82000000\n"
    "        value = 0x60000000\n"
    "\n"
    "[[patch]]\n"
    "    name = \"No intro\"\n"
    "    author = \"Someone else\"\n"
    "\n"
    "    [[patch.be32]]\n"
    "        address = 0x82000010\n"
    "        value = 0x4E800020\n";

}  // namespace

TEST_CASE("a patch file's game, hashes and patches are read",
          "[app][game_patches]") {
  Scratch scratch;
  const fs::path path =
      scratch.root / "415608C3 - Example Game Sequel.patch.toml";
  Write(path, kTwoPatches);
  const GamePatchFile file = ReadGamePatchFile(path, false);
  CHECK(file.error.empty());
  CHECK(file.title_name == "Example Game: Sequel");
  CHECK(file.title_id == 0x415608C3);
  REQUIRE(file.hashes.size() == 2);
  CHECK(file.hashes[0] == 0x3B1E3C6D1A2B4C5Dull);
  CHECK(file.media_ids == std::vector<std::string>{"2E8C1B6A"});
  REQUIRE(file.patches.size() == 2);
  CHECK(file.patches[0].name == "Unlock FPS");
  CHECK(file.patches[0].description ==
        "Removes the 60 fps cap.\nNeeds vsync off.");
  CHECK(file.patches[0].author == "Someone");
  CHECK_FALSE(file.patches[0].enabled);
  CHECK(file.patches[1].name == "No intro");
  CHECK_FALSE(file.patches[1].enabled);

  Write(scratch.root / "broken.patch.toml", "title_name = \"x\nhash = 1\n");
  const GamePatchFile broken =
      ReadGamePatchFile(scratch.root / "broken.patch.toml", false);
  CHECK_FALSE(broken.error.empty());
  CHECK(broken.patches.empty());
}

TEST_CASE("turning a patch on changes only its value", "[app][game_patches]") {
  std::string error;
  const std::string text = kTwoPatches;
  auto on = SetPatchEnabledInText(text, 0, true, &error);
  REQUIRE(on);
  std::string expected = text;
  expected.replace(expected.find("is_enabled = false"), 18,
                   "is_enabled = true");
  CHECK(*on == expected);

  // Back off again: the same text as before.
  auto off = SetPatchEnabledInText(*on, 0, false, &error);
  REQUIRE(off);
  CHECK(*off == text);
}

TEST_CASE("a patch without is_enabled gets a line of its own",
          "[app][game_patches]") {
  std::string error;
  auto on = SetPatchEnabledInText(kTwoPatches, 1, true, &error);
  REQUIRE(on);
  CHECK(on->find("    author = \"Someone else\"\n    is_enabled = true\n") !=
        std::string::npos);
  // Everything else as it was.
  std::string without = *on;
  without.erase(without.find("    is_enabled = true\n"), 22);
  CHECK(without == kTwoPatches);

  // Windows line breaks, and no break at the end of the file.
  const std::string crlf =
      "title_name = \"T\"\r\ntitle_id = \"00000001\"\r\nhash = \"1\"\r\n"
      "[[patch]]\r\n  name = \"P\"\r\n  author = \"A\"";
  auto added = SetPatchEnabledInText(crlf, 0, true, &error);
  REQUIRE(added);
  CHECK(*added == crlf + "\r\n  is_enabled = true");
}

TEST_CASE("a change that can't be made is refused", "[app][game_patches]") {
  std::string error;
  CHECK_FALSE(SetPatchEnabledInText(kTwoPatches, 2, true, &error));
  CHECK(error.find("no patch 3") != std::string::npos);
  CHECK_FALSE(SetPatchEnabledInText("title_name = \"x", 0, true, &error));
  CHECK_FALSE(error.empty());
}

TEST_CASE("a game's files: the user's replace built-in ones",
          "[app][game_patches]") {
  Scratch scratch;
  const fs::path user = scratch.root / "patches";
  const fs::path built_in = scratch.root / "game_patches";
  Write(user / "415608c3 - Example Game (MP).patch.toml", kTwoPatches);
  Write(built_in / "415608C3 - Example Game.patch.toml", kTwoPatches);
  Write(built_in / "415608c3 - Example Game (MP).patch.toml", "broken =");
  Write(user / "4D5307E6 - Other Game.patch.toml", kTwoPatches);
  Write(user / "415608C3 notes.txt", "x");
  const auto files = ListGamePatchFiles(user, built_in, 0x415608C3);
  REQUIRE(files.size() == 2);
  CHECK(files[0].file_name == "415608C3 - Example Game.patch.toml");
  CHECK(files[0].built_in);
  CHECK(files[1].file_name == "415608c3 - Example Game (MP).patch.toml");
  CHECK_FALSE(files[1].built_in);
  CHECK(files[1].error.empty());

  // Turning on a built-in file's patch copies it to the user's folder.
  fs::path written;
  std::string error;
  REQUIRE(SetGamePatchEnabled(user, files[0], 0, true, &written, &error));
  CHECK(written == user / "415608C3 - Example Game.patch.toml");
  CHECK(Read(built_in / "415608C3 - Example Game.patch.toml") == kTwoPatches);
  const auto after = ListGamePatchFiles(user, built_in, 0x415608C3);
  REQUIRE(after.size() == 2);
  CHECK_FALSE(after[0].built_in);
  CHECK(after[0].patches[0].enabled);

  const std::string stamp = GamePatchFilesStamp(user, built_in, 0x415608C3);
  Write(user / "415608C3 - Extra.patch.toml", kTwoPatches);
  CHECK(GamePatchFilesStamp(user, built_in, 0x415608C3) != stamp);
}

TEST_CASE("a new file for a game names it and its modules",
          "[app][game_patches]") {
  Scratch scratch;
  const fs::path user = scratch.root / "patches";
  CHECK(PatchFileTitle("Other Game: Part 2") == "Other Game Part 2");
  CHECK(PatchFileTitle("What? / Why.") == "What Why");

  std::string error;
  auto none = CreateGamePatchFile(user, 0x4D5307E6, "Other Game: \"Part 2\"",
                                  {}, &error);
  REQUIRE(none);
  CHECK(none->filename() == "4D5307E6 - Other Game Part 2.patch.toml");
  GamePatchFile file = ReadGamePatchFile(*none, false);
  CHECK(file.error.empty());
  CHECK(file.title_name == "Other Game: \"Part 2\"");
  CHECK(file.title_id == 0x4D5307E6);
  CHECK(file.hashes.empty());
  CHECK(file.patches.empty());
  // Not twice.
  CHECK_FALSE(CreateGamePatchFile(user, 0x4D5307E6, "Other Game: \"Part 2\"",
                                  {}, &error));

  auto two = CreateGamePatchFile(user, 0x415608C3, "Example Game",
                                 {{"default.xex", 0x1111222233334444ull},
                                  {"default_mp.xex", 0xAAAABBBBCCCCDDDDull}},
                                 &error);
  REQUIRE(two);
  file = ReadGamePatchFile(*two, false);
  CHECK(file.error.empty());
  CHECK(file.hashes ==
        std::vector<uint64_t>{0x1111222233334444ull, 0xAAAABBBBCCCCDDDDull});

  auto unnamed =
      CreateGamePatchFile(user, 0x12345678, "", {{"a.xex", 1}}, &error);
  REQUIRE(unnamed);
  CHECK(unnamed->filename() == "12345678.patch.toml");
  CHECK(ReadGamePatchFile(*unnamed, false).hashes == std::vector<uint64_t>{1});
}

TEST_CASE("each game's patch setting and modules are kept",
          "[app][patch_settings]") {
  using namespace xe::patcher;
  Scratch scratch;
  CHECK(GetTitlePatches(scratch.root, 0x415608C3) == TitlePatches::kDefault);
  CHECK(TitlePatchesApply(scratch.root, 0x415608C3, true));
  CHECK_FALSE(TitlePatchesApply(scratch.root, 0x415608C3, false));

  REQUIRE(SetTitlePatches(scratch.root, 0x415608C3, TitlePatches::kOn));
  REQUIRE(SetTitlePatches(scratch.root, 0x4D5307E6, TitlePatches::kOff));
  CHECK(GetTitlePatches(scratch.root, 0x415608C3) == TitlePatches::kOn);
  CHECK(TitlePatchesApply(scratch.root, 0x415608C3, false));
  CHECK_FALSE(TitlePatchesApply(scratch.root, 0x4D5307E6, true));

  RecordTitleModule(scratch.root, 0x415608C3, "default_mp.xex",
                    0x3B1E3C6D1A2B4C5Dull);
  RecordTitleModule(scratch.root, 0x415608C3, "default.xex", 1);
  RecordTitleModule(scratch.root, 0x415608C3, "default.xex", 2);
  const auto modules = GetTitleModules(scratch.root, 0x415608C3);
  REQUIRE(modules.size() == 2);
  CHECK(modules[0].name == "default.xex");
  CHECK(modules[0].hash == 2);
  CHECK(modules[1].name == "default_mp.xex");
  CHECK(modules[1].hash == 0x3B1E3C6D1A2B4C5Dull);

  // Back to the default: the game's line goes, its modules stay.
  REQUIRE(SetTitlePatches(scratch.root, 0x415608C3, TitlePatches::kDefault));
  CHECK(GetTitlePatches(scratch.root, 0x415608C3) == TitlePatches::kDefault);
  CHECK(GetTitleModules(scratch.root, 0x415608C3).size() == 2);
  CHECK(GetTitlePatches(scratch.root, 0x4D5307E6) == TitlePatches::kOff);

  // A broken file is kept aside, not lost.
  Write(scratch.root / "patch_settings.toml", "[apply\n");
  CHECK(GetTitlePatches(scratch.root, 0x4D5307E6) == TitlePatches::kDefault);
  CHECK(fs::exists(scratch.root / "patch_settings.toml.bak"));
}

}  // namespace test
}  // namespace app
}  // namespace xe
