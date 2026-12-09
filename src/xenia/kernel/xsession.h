/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_XSESSION_H_
#define XENIA_KERNEL_XSESSION_H_

#include <array>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

#include "xenia/base/memory.h"
#include "xenia/kernel/xobject.h"
#include "xenia/xbox.h"

namespace xe {
namespace kernel {

enum SessionFlags {
  HOST = 0x01,
  PRESENCE = 0x02,
  STATS = 0x04,
  MATCHMAKING = 0x08,
  ARBITRATION = 0x10,
  PEER_NETWORK = 0x20,
  SOCIAL_MATCHMAKING_ALLOWED = 0x80,
  INVITES_DISABLED = 0x0100,
  JOIN_VIA_PRESENCE_DISABLED = 0x0200,
  JOIN_IN_PROGRESS_DISABLED = 0x0400,
  JOIN_VIA_PRESENCE_FRIENDS_ONLY = 0x0800,
  UNKNOWN = 0x1000,  // 4156091D and 5841128F sets this flag?

  SINGLEPLAYER_WITH_STATS = PRESENCE | STATS | INVITES_DISABLED |
                            JOIN_VIA_PRESENCE_DISABLED |
                            JOIN_IN_PROGRESS_DISABLED,

  LIVE_MULTIPLAYER_STANDARD = PRESENCE | STATS | MATCHMAKING | PEER_NETWORK,
  LIVE_MULTIPLAYER_RANKED = LIVE_MULTIPLAYER_STANDARD | ARBITRATION,
  SYSTEMLINK = PEER_NETWORK,
  GROUP_LOBBY = PRESENCE | PEER_NETWORK,
  GROUP_GAME = STATS | MATCHMAKING | PEER_NETWORK,

  // HELPERS
  SYSTEMLINK_FEATURES = HOST | SYSTEMLINK,
  LIVE_FEATURES = PRESENCE | STATS | MATCHMAKING | ARBITRATION
};

// The flags XSessionModify may change: who can join and how. The others
// (host, presence, stats, matchmaking, arbitration, peer network) stay as
// XSessionCreate set them.
constexpr uint32_t kSessionModifiableFlags =
    SessionFlags::INVITES_DISABLED | SessionFlags::JOIN_VIA_PRESENCE_DISABLED |
    SessionFlags::JOIN_IN_PROGRESS_DISABLED |
    SessionFlags::JOIN_VIA_PRESENCE_FRIENDS_ONLY;

inline bool IsOfflineSession(const SessionFlags flags) { return !flags; }

inline bool IsXboxLiveSession(const SessionFlags flags) {
  return !IsOfflineSession(flags) && flags & SessionFlags::LIVE_FEATURES;
}

// XGI message 0x000B0018, XSessionModify(hSession, dwFlags,
// dwMaxPublicSlots, dwMaxPrivateSlots, pXOverlapped): 0x10 bytes, the
// session object and the three values (layout as Xenia Edge's xgi_app.cc;
// Left 4 Dead 2 sends it on both sides right after XSessionCreate).
struct XSessionModifyRequest {
  uint32_t session_ptr = 0;
  uint32_t flags = 0;
  uint32_t max_public_slots = 0;
  uint32_t max_private_slots = 0;
};

inline bool ParseXSessionModify(const uint8_t* buffer, uint32_t length,
                                XSessionModifyRequest* out) {
  if (!buffer || length < 0x10) {
    return false;
  }
  out->session_ptr = xe::load_and_swap<uint32_t>(buffer + 0x0);
  out->flags = xe::load_and_swap<uint32_t>(buffer + 0x4);
  out->max_public_slots = xe::load_and_swap<uint32_t>(buffer + 0x8);
  out->max_private_slots = xe::load_and_swap<uint32_t>(buffer + 0xC);
  return true;
}

// The flags a session has after XSessionModify: the join and invite flags
// from the request, the rest from before.
inline uint32_t ModifiedSessionFlags(uint32_t current, uint32_t requested) {
  return (current & ~kSessionModifiableFlags) |
         (requested & kSessionModifiableFlags);
}

// XGI messages 0x000B0012 (join) and 0x000B0013 (leave): 0x14 bytes, the
// session object, a count, an XUID array, a user index array and (join
// only) a private slot array. XSessionJoinLocal/LeaveLocal pass user
// indices and no XUIDs; XSessionJoinRemote/LeaveRemote pass XUIDs and no
// indices (Shadowrun's host adds the joining player this way).
struct XSessionMembersRequest {
  uint32_t session_ptr = 0;
  uint32_t count = 0;
  uint32_t xuid_array_ptr = 0;
  uint32_t user_index_array_ptr = 0;
  uint32_t private_slot_array_ptr = 0;
  bool remote() const { return xuid_array_ptr != 0 && !user_index_array_ptr; }
};

inline bool ParseXSessionMembers(const uint8_t* buffer, uint32_t length,
                                 XSessionMembersRequest* out) {
  if (!buffer || length < 0x10) {
    return false;
  }
  out->session_ptr = xe::load_and_swap<uint32_t>(buffer + 0x0);
  out->count = xe::load_and_swap<uint32_t>(buffer + 0x4);
  out->xuid_array_ptr = xe::load_and_swap<uint32_t>(buffer + 0x8);
  out->user_index_array_ptr = xe::load_and_swap<uint32_t>(buffer + 0xC);
  out->private_slot_array_ptr =
      length >= 0x14 ? xe::load_and_swap<uint32_t>(buffer + 0x10) : 0;
  return true;
}

// XSESSION_INFO: XNKID sessionID (8), XNADDR hostAddress (0x24), XNKEY
// keyExchangeKey (0x10). Kept as bytes; only the title reads it.
struct XSESSION_INFO {
  uint8_t data[0x3C];
};
static_assert_size(XSESSION_INFO, 0x3C);

// The kernel object behind an XSession handle (XamSessionCreateHandle). It
// talks to no network: it keeps what the title created the session with and
// what the other XSession messages change, so XSessionModify and
// XSessionGetDetails answer from the session the title actually has. Before
// this every handle was the one 0xCAFEDEAD stub, XSessionModify was an
// unhandled XGI message (X_E_FAIL) and nothing tracked members: 415608C3 with
// a title update reports "error modifying session" while setting up a local
// match and drops the signed-in player from the lobby.
class XSession : public XObject {
 public:
  static const Type kObjectType = Type::Session;

  explicit XSession(KernelState* kernel_state);

  X_STATUS Initialize();

  // The session whose guest body is at |guest_ptr|, or null if the pointer
  // isn't one XamSessionRefObjByHandle handed out.
  static object_ref<XSession> FromGuest(KernelState* kernel_state,
                                        uint32_t guest_ptr);

  // Records the creation parameters. The session info and nonce are read
  // back from the title's buffers as they are after XSessionCreate filled
  // them; nothing here writes them.
  void Create(uint32_t flags, uint32_t user_index, uint32_t max_public_slots,
              uint32_t max_private_slots, uint32_t session_info_ptr,
              uint32_t nonce_ptr);
  // XSessionDelete. Named apart from XObject::Delete, which drops the handle.
  void DeleteSession();
  // The XNKID in the session info it was created with: the host's own for a
  // host, the host's for a joiner, zero for a session without one.
  std::array<uint8_t, 8> session_id();
  // Local users join and leave by index, remote ones by XUID.
  void Join(uint32_t count, uint32_t xuids_ptr, uint32_t user_indices_ptr,
            uint32_t private_slots_ptr);
  void Leave(uint32_t count, uint32_t xuids_ptr, uint32_t user_indices_ptr);
  void Start();
  void End();
  // Takes the join and invite flags and the new slot counts. Offline nothing
  // enforces the rest, so a request the console would refuse is logged and
  // succeeds rather than failing the title's lobby.
  X_RESULT Modify(uint32_t flags, uint32_t max_public_slots,
                  uint32_t max_private_slots);
  // Fills XSESSION_LOCAL_DETAILS and as many members as fit in the buffer.
  X_RESULT GetDetails(uint32_t size_ptr, uint32_t details_ptr);

 private:
  enum State : uint32_t {
    kLobby = 0,
    kRegistration = 1,
    kInGame = 2,
    kReporting = 3,
    kDeleted = 4,
  };

  struct Member {
    uint64_t xuid = 0;
    uint32_t user_index = XUserIndexNone;
    bool private_slot = false;
  };

  // The rest expect mutex_ held.
  // A context of the user who created the session, 0 when unset.
  uint32_t CreatorContext(uint32_t id) const;
  // Public and private slots the members take.
  std::pair<uint32_t, uint32_t> UsedSlots() const;

  // Requests for one session can arrive on several threads.
  std::mutex mutex_;
  uint32_t flags_ = 0;
  uint32_t user_index_ = XUserIndexNone;
  uint32_t max_public_slots_ = 0;
  uint32_t max_private_slots_ = 0;
  uint32_t game_type_ = 0;
  uint32_t game_mode_ = 0;
  State state_ = kLobby;
  uint64_t nonce_ = 0;
  XSESSION_INFO info_{};
  std::vector<Member> members_;
};

}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_XSESSION_H_
