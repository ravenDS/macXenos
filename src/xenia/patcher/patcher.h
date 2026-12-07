/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_PATCHER_H_
#define XENIA_PATCHER_H_

#include <filesystem>
#include <optional>
#include <string>

#include "xenia/memory.h"
#include "xenia/patcher/patch_db.h"

namespace xe {
namespace patcher {

class Patcher {
 public:
  Patcher(const std::filesystem::path patches_root);

  void ApplyPatch(Memory* memory, const PatchInfoEntry* patch);
  // A module of the title just loaded: its patches apply when the title's
  // own setting (patch_settings.h) says so, else when apply_patches does.
  void ApplyPatchesForTitle(Memory* memory, const uint32_t title_id,
                            const std::optional<uint64_t> hash);
  // Keeps a module's hash for the dashboard, which matches it to patch files
  // and gives it to a new one.
  void RecordModule(const uint32_t title_id, const std::string& name,
                    const std::optional<uint64_t> hash);

  bool IsAnyPatchApplied() { return is_any_patch_applied_; }

 private:
  PatchDB* patch_db_;
  std::filesystem::path patches_root_;
  bool is_any_patch_applied_;
};

}  // namespace patcher
}  // namespace xe
#endif
