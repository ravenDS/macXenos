/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2024 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_UI_WINDOW_MAC_H_
#define XENIA_UI_WINDOW_MAC_H_

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "xenia/ui/menu_item.h"
#include "xenia/ui/window.h"

namespace xe {
namespace ui {

class MacWindow : public Window {
 public:
  MacWindow(WindowedAppContext& app_context, const std::string_view title,
            uint32_t desired_logical_width, uint32_t desired_logical_height)
      : Window(app_context, title, desired_logical_width,
               desired_logical_height) {}
  ~MacWindow();

  // macOS reports sizes in points; 96 is treated as the unscaled baseline, with
  // the backing scale factor folded into GetLatestDpiImpl.
  uint32_t GetMediumDpi() const override { return 96; }

  // Shows the standard macOS About panel (app icon + version from the bundle)
  // with a credits block of clickable links. Also invoked by the application
  // menu's About item.
  void ShowAboutDialog() override;

  // The window's content view (NSView*): a plain container holding the game's
  // Metal view, so other views (the Preferences overlay) can sit above it.
  void* native_container_view() const { return container_view_; }
  // The Metal view inside the container (NSView*), which has keyboard focus.
  void* native_game_view() const { return metal_view_; }

  // What the application menu's Settings… item (⌘,) does.
  void SetSettingsHandler(std::function<void()> handler) {
    settings_handler_ = std::move(handler);
  }
  void HandleSettingsRequested() {
    if (settings_handler_) {
      auto handler = settings_handler_;
      handler();
    }
  }

  // Where the window sits while windowed (its content area, in screen points
  // with Cocoa's bottom-left origin) and whether it is in full screen: what a
  // relaunch hands to the next process so its window opens the same way.
  // `valid` once the window has been placed.
  struct Placement {
    bool valid = false;
    bool fullscreen = false;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
  };
  // Kept up to date on the UI thread; safe to call from any thread.
  Placement GetPlacement() const;
  // Opens the window with its content at this rectangle (as GetPlacement
  // gives it) rather than centred, when that is still on a screen. Call
  // before Open.
  void SetInitialPlacement(const Placement& placement) {
    initial_placement_ = placement;
  }

  // Called by the Cocoa window delegate (defined in the .mm).
  void HandleResize();
  void HandleMove();
  void HandleNativeClose();
  void HandleFocus(bool has_focus);
  // A full-screen transition starting (towards full screen when `entering`)
  // and ending (in full screen or not, also when it failed), including those
  // macOS starts itself: the green button, Enter Full Screen, ⌃⌘F.
  void HandleFullscreenTransitionStart(bool entering);
  void HandleFullscreenTransitionEnd(bool fullscreen);
  // macOS refused the transition towards full screen (`entering`) or out.
  void HandleFullscreenTransitionFailed(bool entering);

  // Called by the content NSView on keyDown:/keyUp:. ns_event is an opaque
  // NSEvent* (this header is included from plain C++ too). Translates the native
  // event into Xenia key events and forwards printable characters to ImGui.
  void HandleKeyEvent(void* ns_event, bool is_down);

  // Called by the content NSView on mouse events. ns_event is an opaque
  // NSEvent*. |button| matches ui::MouseEvent::Button (0=none, 1=left, 2=right,
  // 3=middle); |action| is 0=down, 1=up, 2=move, 3=wheel. Translates to
  // window-local physical pixels and dispatches to the input listeners (ImGui),
  // so the in-window menu and dialogs are clickable.
  void HandleMouseEvent(void* ns_event, int button, int action);

 protected:
  uint32_t GetLatestDpiImpl() const override;

  bool OpenImpl() override;
  void RequestCloseImpl() override;
  void ApplyNewTitle() override;
  void ApplyNewFullscreen() override;
  // Resizes the NSWindow content to the desired logical size (un-zooming first),
  // clamped to the screen's visible frame. See window.h.
  void SetDesiredLogicalSizeImpl() override;
  void FocusImpl() override;

  // Builds the native NSMenu tree from GetMainMenu() and installs it as the
  // app-global NSApp.mainMenu (prepending a standard application menu). The
  // macOS menu bar is global rather than per-window; with the single-window
  // emulator this is applied from the window that owns the menu.
  void ApplyNewMainMenu(MenuItem* old_main_menu) override;
  void CompleteMainMenuItemsUpdateImpl() override;

  std::unique_ptr<Surface> CreateSurfaceImpl(
      Surface::TypeFlags allowed_types) override;
  void RequestPaintImpl() override;

 private:
  // Updates the Window's actual size from the native view's backing pixels.
  void UpdateSizeFromView();
  // Records where the window is into placement_, while it's windowed (not in,
  // entering or leaving full screen).
  void UpdatePlacement();
  // A second later, whether the window got to the full-screen state asked
  // for; macOS can refuse or drop a request (right after a relaunch, while the
  // previous process's full-screen Space is going away), so it's asked again,
  // a few times at most.
  void CheckFullscreenLater();
  void CheckFullscreen();

  // hide_cursor: hides the pointer over the game once the mouse has been still
  // for a while. Polled by cursor_timer_; AppKit shows the pointer again as
  // soon as the mouse moves.
  void UpdateCursorAutoHide();
  // Whether the pointer may be hidden now: hide_cursor allows it (on, or
  // fullscreen while in full screen), this window is the active one, and the
  // pointer is over the game view itself (not the title bar, another window or
  // the Preferences overlay). |mouse| is in screen coordinates.
  bool CursorAutoHideApplies(double mouse_x, double mouse_y) const;

  // Coalesces paint requests: at most one paint is queued on the main dispatch
  // queue at a time (see RequestPaintImpl). Atomic because RequestPaint may be
  // called from non-UI threads.
  std::atomic<bool> paint_scheduled_{false};

  // True while a programmatic SetDesiredLogicalSizeImpl resize is in flight, so
  // the resulting size feedback isn't mistaken for a user (kManual) resize and
  // doesn't overwrite the window_size_x/y cvars.
  bool applying_desired_size_ = false;

  // Between a full-screen transition's start and its end: the resizes it
  // makes aren't the user's, and the window isn't where it'll be.
  bool fullscreen_transition_ = false;
  // See GetPlacement. Written on the UI thread, read from any.
  mutable std::mutex placement_mutex_;
  Placement placement_;
  // Where to open (SetInitialPlacement); centred when not valid.
  Placement initial_placement_;
  // CheckFullscreen's checks since the last request.
  int fullscreen_checks_ = 0;
  // Expires with the window, for the delayed checks.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);

  // Opaque Objective-C pointers (this header is included from plain C++ too).
  void* window_ = nullptr;     // NSWindow*
  void* metal_view_ = nullptr; // NSView* hosting a CAMetalLayer
  void* container_view_ = nullptr;  // NSView*, the window's content view
  std::function<void()> settings_handler_;
  void* delegate_ = nullptr;   // XeniaWindowDelegate*

  // hide_cursor state (see UpdateCursorAutoHide).
  void* cursor_timer_ = nullptr;  // NSTimer*, retained
  std::chrono::steady_clock::time_point cursor_last_activity_;
  double cursor_last_x_ = 0.0;
  double cursor_last_y_ = 0.0;
  bool cursor_position_known_ = false;
  // Whether this window hid the pointer and the mouse hasn't moved since.
  bool cursor_auto_hidden_ = false;
};

// Native macOS menu backing. Mirrors Win32MenuItem / GTKMenuItem: each node
// eagerly builds its native objects in the constructor and appends children as
// the cross-platform tree is assembled. kNormal/kPopup own an NSMenu; the item
// shown in the parent's NSMenu is the NSMenuItem (a separator, a leaf, or the
// submenu carrier for a popup).
class MacMenuItem final : public MenuItem {
 public:
  MacMenuItem(Type type, const std::string& text, const std::string& hotkey,
              std::function<void()> callback);
  ~MacMenuItem() override;

  // Opaque Objective-C pointers (this header is included from plain C++ too).
  void* ns_menu() const { return ns_menu_; }            // NSMenu*
  void* ns_menu_item() const { return ns_menu_item_; }  // NSMenuItem*

  void SetEnabled(bool enabled) override;

  using MenuItem::OnSelected;

 protected:
  void OnChildAdded(MenuItem* child_item) override;
  void OnChildRemoved(MenuItem* child_item) override;

 private:
  void* ns_menu_ = nullptr;       // NSMenu* (retained) for kNormal/kPopup
  void* ns_menu_item_ = nullptr;  // NSMenuItem* (retained) for popup/leaf/sep
  void* target_ = nullptr;        // XeniaMenuTarget* (retained) for kString
};

}  // namespace ui
}  // namespace xe

#endif  // XENIA_UI_WINDOW_MAC_H_
