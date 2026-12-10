/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2024 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/window_mac.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>

#include "xenia/base/cvar.h"
#include "xenia/base/logging.h"
#include "xenia/base/utf8.h"
#include "xenia/ui/surface_mac.h"
#include "xenia/ui/ui_event.h"
#include "xenia/ui/updater_mac.h"
#include "xenia/ui/virtual_key.h"

DEFINE_string(hide_cursor, "fullscreen",
              "Hide the mouse pointer over the game once the mouse has been "
              "still for hide_cursor_seconds. Moving the mouse shows it "
              "again.\n"
              " on = always.\n"
              " fullscreen = only while the window is in full screen.\n"
              " off = never.",
              "Display");
DEFINE_uint32(hide_cursor_seconds, 3,
              "With hide_cursor, how many seconds the mouse must be still "
              "before the pointer hides (1 to 3600).",
              "Display");

// Shows the standard macOS About panel. The app icon and version come from the
// bundle's Info.plist automatically; the credits block carries clickable links
// (the standard panel makes NSLinkAttributeName runs clickable). Used by both
// the application-menu About item and the cross-platform Help > About.
static void ShowMacAboutPanel() {
  NSMutableParagraphStyle* para = [[NSMutableParagraphStyle alloc] init];
  para.alignment = NSTextAlignmentCenter;
  para.paragraphSpacing = 6.0;
  NSDictionary* text_attrs = @{
    NSParagraphStyleAttributeName : para,
    NSFontAttributeName : [NSFont systemFontOfSize:11.0],
    NSForegroundColorAttributeName : [NSColor labelColor],
  };
  NSMutableAttributedString* credits =
      [[NSMutableAttributedString alloc] init];
  // Each line is a label (localized: Localizable.strings, generated from the
  // dashboard's catalogs) over its link.
  void (^add_line)(NSString*, NSString*) = ^(NSString* label, NSString* url) {
    [credits appendAttributedString:[[NSAttributedString alloc]
                                         initWithString:[label stringByAppendingString:@"\n"]
                                             attributes:text_attrs]];
    NSMutableDictionary* link_attrs = [text_attrs mutableCopy];
    link_attrs[NSLinkAttributeName] = url;
    [credits appendAttributedString:[[NSAttributedString alloc]
                                         initWithString:url
                                             attributes:link_attrs]];
    [credits appendAttributedString:[[NSAttributedString alloc]
                                         initWithString:@"\n\n"
                                             attributes:text_attrs]];
  };

  add_line(NSLocalizedString(@"macXenos — an unofficial macOS build of Xenia Canary. Ported by dmg:", @"About panel"),
           @"https://www.patreon.com/dmug");
  add_line(NSLocalizedString(@"Official website:", @"About panel"), @"https://macxenos.com");
  add_line(NSLocalizedString(@"Source code and bug reports:", @"About panel"),
           @"https://github.com/bourbonicfisky/macXenos");
  add_line(NSLocalizedString(@"Original project:", @"About panel"),
           @"https://github.com/xenia-canary/xenia-canary");
  add_line(NSLocalizedString(@"Xenia project:", @"About panel"), @"https://xenia.jp/about/");
  add_line(NSLocalizedString(@"Game compatibility:", @"About panel"),
           @"https://xenia-manager.github.io/compatibility");

  [NSApp orderFrontStandardAboutPanel:@{
    NSAboutPanelOptionApplicationName : @"macXenos",
    NSAboutPanelOptionCredits : credits,
  }];
  [NSApp activateIgnoringOtherApps:YES];
}

// Delegate forwarding native window events back into the MacWindow.
@interface XeniaWindowDelegate : NSObject <NSWindowDelegate> {
  xe::ui::MacWindow* window_;
}
- (instancetype)initWithWindow:(xe::ui::MacWindow*)window;
// Standard application-menu actions. Routed through the delegate (already
// retained for the window's lifetime) so the app menu needs no extra owner.
- (void)quit:(id)sender;
- (void)openAbout:(id)sender;
- (void)openSettings:(id)sender;
- (void)checkForUpdates:(id)sender;
@end

@implementation XeniaWindowDelegate
- (instancetype)initWithWindow:(xe::ui::MacWindow*)window {
  self = [super init];
  if (self) {
    window_ = window;
  }
  return self;
}
- (void)quit:(id)sender {
  // Same clean close path as the cross-platform File>Exit item.
  if (window_) {
    window_->RequestClose();
  }
}
- (void)openAbout:(id)sender { ShowMacAboutPanel(); }
- (void)checkForUpdates:(id)sender { xe::ui::CheckForMacUpdates(); }
- (void)openSettings:(id)sender {
  if (window_) {
    window_->HandleSettingsRequested();
  }
}
- (void)windowDidResize:(NSNotification*)notification {
  window_->HandleResize();
}
- (void)windowDidMove:(NSNotification*)notification {
  window_->HandleMove();
}
- (void)windowWillEnterFullScreen:(NSNotification*)notification {
  window_->HandleFullscreenTransitionStart(true);
}
- (void)windowDidEnterFullScreen:(NSNotification*)notification {
  window_->HandleFullscreenTransitionEnd(true);
}
- (void)windowDidFailToEnterFullScreen:(NSWindow*)window {
  window_->HandleFullscreenTransitionFailed(true);
}
- (void)windowWillExitFullScreen:(NSNotification*)notification {
  window_->HandleFullscreenTransitionStart(false);
}
- (void)windowDidExitFullScreen:(NSNotification*)notification {
  window_->HandleFullscreenTransitionEnd(false);
}
- (void)windowDidFailToExitFullScreen:(NSWindow*)window {
  window_->HandleFullscreenTransitionFailed(false);
}
- (void)windowWillClose:(NSNotification*)notification {
  window_->HandleNativeClose();
}
- (void)windowDidBecomeKey:(NSNotification*)notification {
  window_->HandleFocus(true);
}
- (void)windowDidResignKey:(NSNotification*)notification {
  window_->HandleFocus(false);
}
@end

// Layer-hosting content view that accepts first-responder status so the window
// receives keyboard events, then forwards them into the MacWindow (and on into
// ImGui dialogs). Without this the view never sees keyDown:/keyUp:.
@interface XeniaContentView : NSView {
  xe::ui::MacWindow* window_;
}
- (instancetype)initWithFrame:(NSRect)frame
                       window:(xe::ui::MacWindow*)window;
@end

@implementation XeniaContentView
- (instancetype)initWithFrame:(NSRect)frame
                       window:(xe::ui::MacWindow*)window {
  self = [super initWithFrame:frame];
  if (self) {
    window_ = window;
  }
  return self;
}
- (BOOL)acceptsFirstResponder {
  return YES;
}
- (BOOL)canBecomeKeyView {
  return YES;
}
- (void)keyDown:(NSEvent*)event {
  // Note: intentionally not calling super, which would NSBeep on unhandled keys.
  window_->HandleKeyEvent((__bridge void*)event, true);
}
- (void)keyUp:(NSEvent*)event {
  window_->HandleKeyEvent((__bridge void*)event, false);
}
// Deliver the first click to an inactive window straight to the content (so the
// menu is usable without an extra activating click).
- (BOOL)acceptsFirstMouse:(NSEvent*)event {
  return YES;
}
// Mouse forwarding. button: 1=left, 2=right, 3=middle. action: 0=down, 1=up,
// 2=move, 3=wheel.
- (void)mouseDown:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 1, 0);
}
- (void)mouseUp:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 1, 1);
}
- (void)mouseDragged:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 1, 2);
}
- (void)rightMouseDown:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 2, 0);
}
- (void)rightMouseUp:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 2, 1);
}
- (void)rightMouseDragged:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 2, 2);
}
- (void)otherMouseDown:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 3, 0);
}
- (void)otherMouseUp:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 3, 1);
}
- (void)mouseMoved:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 0, 2);
}
- (void)scrollWheel:(NSEvent*)event {
  window_->HandleMouseEvent((__bridge void*)event, 0, 3);
}
@end

// Bridges a native NSMenuItem target/action to a stored C++ callback. Each
// kString MacMenuItem owns one of these (retained), wiring the menu click to
// the cross-platform MenuItem::OnSelected.
@interface XeniaMenuTarget : NSObject {
 @public
  std::function<void()> action;
}
- (void)invoke:(id)sender;
@end

@implementation XeniaMenuTarget
- (void)invoke:(id)sender {
  // Copy onto the stack first: the action may synchronously tear down the
  // owning MenuItem (and thus this target), as the cross-platform contract for
  // OnSelected warns.
  std::function<void()> fn = action;
  if (fn) {
    fn();
  }
}
@end

namespace xe {
namespace ui {

namespace {

// Translates a native macOS NSEvent virtual key code (kVK_*) into Xenia's
// Windows-style VirtualKey for the navigation/editing keys ImGui consumes.
// Returns VirtualKey::kNone for keys that should be represented by their
// character instead (letters, digits, punctuation - derived by the caller).
VirtualKey TranslateMacKeyCode(uint16_t key_code) {
  switch (key_code) {
    case 0x24:  // kVK_Return
    case 0x4C:  // kVK_ANSI_KeypadEnter
      return VirtualKey::kReturn;
    case 0x30:  // kVK_Tab
      return VirtualKey::kTab;
    case 0x33:  // kVK_Delete (Backspace)
      return VirtualKey::kBack;
    case 0x75:  // kVK_ForwardDelete
      return VirtualKey::kDelete;
    case 0x35:  // kVK_Escape
      return VirtualKey::kEscape;
    case 0x31:  // kVK_Space
      return VirtualKey::kSpace;
    case 0x7B:  // kVK_LeftArrow
      return VirtualKey::kLeft;
    case 0x7C:  // kVK_RightArrow
      return VirtualKey::kRight;
    case 0x7D:  // kVK_DownArrow
      return VirtualKey::kDown;
    case 0x7E:  // kVK_UpArrow
      return VirtualKey::kUp;
    case 0x73:  // kVK_Home
      return VirtualKey::kHome;
    case 0x77:  // kVK_End
      return VirtualKey::kEnd;
    case 0x74:  // kVK_PageUp
      return VirtualKey::kPrior;
    case 0x79:  // kVK_PageDown
      return VirtualKey::kNext;
    case 0x7A:  // kVK_F1
      return VirtualKey::kF1;
    case 0x78:  // kVK_F2
      return VirtualKey::kF2;
    case 0x63:  // kVK_F3
      return VirtualKey::kF3;
    case 0x76:  // kVK_F4
      return VirtualKey::kF4;
    case 0x60:  // kVK_F5
      return VirtualKey::kF5;
    case 0x61:  // kVK_F6
      return VirtualKey::kF6;
    case 0x62:  // kVK_F7
      return VirtualKey::kF7;
    case 0x64:  // kVK_F8
      return VirtualKey::kF8;
    case 0x65:  // kVK_F9
      return VirtualKey::kF9;
    case 0x6D:  // kVK_F10
      return VirtualKey::kF10;
    case 0x67:  // kVK_F11
      return VirtualKey::kF11;
    case 0x6F:  // kVK_F12
      return VirtualKey::kF12;
    // Punctuation / OEM keys by physical position (ANSI layout key codes),
    // matching the Win32 OEM virtual keys the keyboard input driver's default
    // bindings use (';' = A, ''' = B, ...). Layout-independent like Win32.
    case 0x29:  // kVK_ANSI_Semicolon
      return VirtualKey::kOem1;
    case 0x18:  // kVK_ANSI_Equal
      return VirtualKey::kOemPlus;
    case 0x2B:  // kVK_ANSI_Comma
      return VirtualKey::kOemComma;
    case 0x1B:  // kVK_ANSI_Minus
      return VirtualKey::kOemMinus;
    case 0x2F:  // kVK_ANSI_Period
      return VirtualKey::kOemPeriod;
    case 0x2C:  // kVK_ANSI_Slash
      return VirtualKey::kOem2;
    case 0x32:  // kVK_ANSI_Grave
      return VirtualKey::kOem3;
    case 0x21:  // kVK_ANSI_LeftBracket
      return VirtualKey::kOem4;
    case 0x2A:  // kVK_ANSI_Backslash
      return VirtualKey::kOem5;
    case 0x1E:  // kVK_ANSI_RightBracket
      return VirtualKey::kOem6;
    case 0x27:  // kVK_ANSI_Quote
      return VirtualKey::kOem7;
    case 0x0A:  // kVK_ISO_Section (the extra ISO key left of Z / by 1)
      return VirtualKey::kOem102;
    // ANSI keypad keys (Numpad * / + / - / digits).
    case 0x41:  // kVK_ANSI_KeypadDecimal
      return VirtualKey::kDecimal;
    case 0x43:  // kVK_ANSI_KeypadMultiply
      return VirtualKey::kMultiply;
    case 0x45:  // kVK_ANSI_KeypadPlus
      return VirtualKey::kAdd;
    case 0x4B:  // kVK_ANSI_KeypadDivide
      return VirtualKey::kDivide;
    case 0x4E:  // kVK_ANSI_KeypadMinus
      return VirtualKey::kSubtract;
    case 0x52:  // kVK_ANSI_Keypad0
      return VirtualKey::kNumpad0;
    case 0x53:  // kVK_ANSI_Keypad1
      return VirtualKey::kNumpad1;
    case 0x54:  // kVK_ANSI_Keypad2
      return VirtualKey::kNumpad2;
    case 0x55:  // kVK_ANSI_Keypad3
      return VirtualKey::kNumpad3;
    case 0x56:  // kVK_ANSI_Keypad4
      return VirtualKey::kNumpad4;
    case 0x57:  // kVK_ANSI_Keypad5
      return VirtualKey::kNumpad5;
    case 0x58:  // kVK_ANSI_Keypad6
      return VirtualKey::kNumpad6;
    case 0x59:  // kVK_ANSI_Keypad7
      return VirtualKey::kNumpad7;
    case 0x5B:  // kVK_ANSI_Keypad8
      return VirtualKey::kNumpad8;
    case 0x5C:  // kVK_ANSI_Keypad9
      return VirtualKey::kNumpad9;
    default:
      return VirtualKey::kNone;
  }
}

// Strips Windows-style '&' mnemonic markers for native display, collapsing the
// literal "&&" escape to a single '&' (mirrors the Win32/GTK convention), then
// looks the English title up in the app's Localizable.strings (generated from
// the dashboard's catalogs, blades_ui/tools/native-strings.mjs). A title the
// tables don't have, such as a game's name in Open Recent, stays as it is.
NSString* MakeNativeMenuTitle(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '&') {
      if (i + 1 < text.size() && text[i + 1] == '&') {
        out.push_back('&');
        ++i;
      }
      // Otherwise drop the mnemonic marker.
    } else {
      out.push_back(text[i]);
    }
  }
  NSString* title = [NSString stringWithUTF8String:out.c_str()];
  return title ? NSLocalizedString(title, nil) : @"";
}

// Builds the standard macOS application menu (the first, app-named menu) with
// About / Hide / Quit. Quit and About route through the window delegate; the
// Hide/Show items use the standard NSApplication responder-chain selectors.
NSMenuItem* CreateApplicationMenuItem(XeniaWindowDelegate* delegate) {
  NSMenuItem* app_item = [[NSMenuItem alloc] init];
  NSMenu* app_menu = [[NSMenu alloc] initWithTitle:@""];
  app_menu.autoenablesItems = NO;

  // Prefer the bundle's CFBundleName (e.g. "macXenos") so the app menu reads
  // "About macXenos / Quit macXenos" for the packaged .app. For the bare dev
  // binary (no bundle) this is empty, so fall back to the process name.
  NSString* app_name =
      [[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleName"];
  if (app_name.length == 0) {
    app_name = [[NSProcessInfo processInfo] processName];
  }

  NSMenuItem* about =
      [[NSMenuItem alloc] initWithTitle:[NSString stringWithFormat:NSLocalizedString(@"About %@", @"app menu"), app_name]
                                 action:@selector(openAbout:)
                          keyEquivalent:@""];
  about.target = delegate;
  [app_menu addItem:about];
  // Only in a bundle packaged with Sparkle and a feed (updater_mac.h).
  if (xe::ui::StartMacUpdater()) {
    NSMenuItem* updates =
        [[NSMenuItem alloc] initWithTitle:NSLocalizedString(@"Check for Updates…", @"app menu")
                                   action:@selector(checkForUpdates:)
                            keyEquivalent:@""];
    updates.target = delegate;
    [app_menu addItem:updates];
  }
  [app_menu addItem:[NSMenuItem separatorItem]];

  // Preferences, as every Mac app has them: ⌘, opens the blades.
  NSMenuItem* settings = [[NSMenuItem alloc] initWithTitle:NSLocalizedString(@"Settings…", @"app menu")
                                                    action:@selector(openSettings:)
                                             keyEquivalent:@","];
  settings.target = delegate;
  [app_menu addItem:settings];
  [app_menu addItem:[NSMenuItem separatorItem]];

  NSMenuItem* hide =
      [[NSMenuItem alloc] initWithTitle:[NSString stringWithFormat:NSLocalizedString(@"Hide %@", @"app menu"), app_name]
                                 action:@selector(hide:)
                          keyEquivalent:@"h"];
  [app_menu addItem:hide];
  NSMenuItem* hide_others =
      [[NSMenuItem alloc] initWithTitle:NSLocalizedString(@"Hide Others", @"app menu")
                                 action:@selector(hideOtherApplications:)
                          keyEquivalent:@"h"];
  hide_others.keyEquivalentModifierMask =
      NSEventModifierFlagCommand | NSEventModifierFlagOption;
  [app_menu addItem:hide_others];
  [app_menu addItem:[[NSMenuItem alloc] initWithTitle:NSLocalizedString(@"Show All", @"app menu")
                                               action:@selector(unhideAllApplications:)
                                        keyEquivalent:@""]];
  [app_menu addItem:[NSMenuItem separatorItem]];

  NSMenuItem* quit =
      [[NSMenuItem alloc] initWithTitle:[NSString stringWithFormat:NSLocalizedString(@"Quit %@", @"app menu"), app_name]
                                 action:@selector(quit:)
                          keyEquivalent:@"q"];
  if (delegate) {
    quit.target = delegate;
  } else {
    // Fallback if the delegate isn't available yet: standard termination.
    quit.action = @selector(terminate:);
  }
  [app_menu addItem:quit];

  app_item.submenu = app_menu;
  return app_item;
}

}  // namespace

std::unique_ptr<Window> Window::Create(WindowedAppContext& app_context,
                                       const std::string_view title,
                                       uint32_t desired_logical_width,
                                       uint32_t desired_logical_height) {
  return std::make_unique<MacWindow>(app_context, title, desired_logical_width,
                                     desired_logical_height);
}

std::unique_ptr<MenuItem> MenuItem::Create(Type type, const std::string& text,
                                           const std::string& hotkey,
                                           std::function<void()> callback) {
  return std::make_unique<MacMenuItem>(type, text, hotkey, callback);
}

MacMenuItem::MacMenuItem(Type type, const std::string& text,
                         const std::string& hotkey,
                         std::function<void()> callback)
    : MenuItem(type, text, hotkey, std::move(callback)) {
  @autoreleasepool {
    NSString* title = MakeNativeMenuTitle(text);
    switch (type) {
      case Type::kNormal: {
        // Root container: the menu bar itself.
        NSMenu* menu = [[NSMenu alloc] initWithTitle:@""];
        menu.autoenablesItems = NO;
        ns_menu_ = (__bridge_retained void*)menu;
        break;
      }
      case Type::kPopup: {
        // A top-level/submenu title carrying its own NSMenu of children.
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title
                                                      action:nil
                                               keyEquivalent:@""];
        NSMenu* submenu = [[NSMenu alloc] initWithTitle:title];
        submenu.autoenablesItems = NO;
        item.submenu = submenu;
        ns_menu_item_ = (__bridge_retained void*)item;
        ns_menu_ = (__bridge_retained void*)submenu;
        break;
      }
      case Type::kSeparator: {
        ns_menu_item_ = (__bridge_retained void*)[NSMenuItem separatorItem];
        break;
      }
      case Type::kString: {
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title
                                                      action:nil
                                               keyEquivalent:@""];
        // Bridge the native action to the stored C++ callback. Deliberately no
        // keyEquivalent for cross-platform items: existing HandleKeyEvent stays
        // the source of truth for shortcuts, so menu items don't double-fire or
        // steal keystrokes. The shortcut text is rendered for discoverability.
        XeniaMenuTarget* target = [[XeniaMenuTarget alloc] init];
        MacMenuItem* owner = this;
        target->action = [owner]() { owner->OnSelected(); };
        item.target = target;
        item.action = @selector(invoke:);
        if (!hotkey.empty()) {
          NSString* shortcut =
              [NSString stringWithUTF8String:hotkey.c_str()];
          NSString* full =
              [NSString stringWithFormat:@"%@\t%@", title, shortcut];
          item.attributedTitle = [[NSAttributedString alloc] initWithString:full];
        }
        target_ = (__bridge_retained void*)target;
        ns_menu_item_ = (__bridge_retained void*)item;
        break;
      }
    }
  }
}

MacMenuItem::~MacMenuItem() {
  @autoreleasepool {
    if (ns_menu_) {
      NSMenu* menu = (__bridge_transfer NSMenu*)ns_menu_;
      ns_menu_ = nullptr;
      (void)menu;
    }
    if (ns_menu_item_) {
      NSMenuItem* item = (__bridge_transfer NSMenuItem*)ns_menu_item_;
      ns_menu_item_ = nullptr;
      (void)item;
    }
    if (target_) {
      XeniaMenuTarget* target = (__bridge_transfer XeniaMenuTarget*)target_;
      target_ = nullptr;
      (void)target;
    }
  }
}

void MacMenuItem::SetEnabled(bool enabled) {
  @autoreleasepool {
    // Container (root menu / popup submenu): apply to the items shown in this
    // menu. For the root menu these are the top-level titles, matching
    // SetMainMenuEnabled.
    NSMenu* menu = (__bridge NSMenu*)ns_menu_;
    if (menu) {
      for (NSMenuItem* item in menu.itemArray) {
        item.enabled = enabled ? YES : NO;
      }
      return;
    }
    // Leaf item (e.g. a kString action): enable/disable just this NSMenuItem,
    // so individual lifecycle items can be greyed per state. Relies on the
    // owning menu's autoenablesItems=NO (set when the menu is built).
    NSMenuItem* item = (__bridge NSMenuItem*)ns_menu_item_;
    if (item) {
      item.enabled = enabled ? YES : NO;
    }
  }
}

void MacMenuItem::OnChildAdded(MenuItem* generic_child_item) {
  @autoreleasepool {
    auto child = static_cast<MacMenuItem*>(generic_child_item);
    // Container is the NSMenu of a kNormal root or a kPopup submenu.
    NSMenu* menu = (__bridge NSMenu*)ns_menu_;
    if (!menu || child->type() == Type::kNormal) {
      return;
    }
    NSMenuItem* item = (__bridge NSMenuItem*)child->ns_menu_item();
    if (item) {
      [menu addItem:item];
    }
  }
}

void MacMenuItem::OnChildRemoved(MenuItem* generic_child_item) {}

MacWindow::~MacWindow() {
  EnterDestructor();
  @autoreleasepool {
    NSTimer* cursor_timer = (__bridge_transfer NSTimer*)cursor_timer_;
    cursor_timer_ = nullptr;
    [cursor_timer invalidate];
    if (cursor_auto_hidden_) {
      cursor_auto_hidden_ = false;
      [NSCursor setHiddenUntilMouseMoves:NO];
    }
    NSWindow* window = (__bridge_transfer NSWindow*)window_;
    window_ = nullptr;
    XeniaWindowDelegate* delegate =
        (__bridge_transfer XeniaWindowDelegate*)delegate_;
    delegate_ = nullptr;
    metal_view_ = nullptr;
    container_view_ = nullptr;
    if (window) {
      [window setDelegate:nil];
      [window close];
    }
    (void)delegate;
  }
}

uint32_t MacWindow::GetLatestDpiImpl() const {
  CGFloat scale = 1.0;
  NSWindow* window = (__bridge NSWindow*)window_;
  if (window) {
    scale = [window backingScaleFactor];
  } else {
    scale = [[NSScreen mainScreen] backingScaleFactor];
  }
  return uint32_t(96.0 * scale);
}

bool MacWindow::OpenImpl() {
  @autoreleasepool {
    uint32_t logical_width = GetDesiredLogicalWidth();
    uint32_t logical_height = GetDesiredLogicalHeight();
    NSRect content_rect =
        NSMakeRect(0, 0, CGFloat(logical_width), CGFloat(logical_height));

    NSWindow* window = [[NSWindow alloc]
        initWithContentRect:content_rect
                  styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                             NSWindowStyleMaskMiniaturizable |
                             NSWindowStyleMaskResizable)
                    backing:NSBackingStoreBuffered
                      defer:NO];

    // A layer-hosting view backed by a CAMetalLayer for MoltenVK presentation.
    // Use a first-responder-accepting subclass so keyboard input reaches ImGui.
    XeniaContentView* view =
        [[XeniaContentView alloc] initWithFrame:content_rect window:this];
    CAMetalLayer* metal_layer = [CAMetalLayer layer];
    metal_layer.contentsScale = [window backingScaleFactor];
    [view setLayer:metal_layer];
    [view setWantsLayer:YES];
    view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;

    // The content view is a plain container with the Metal view filling it. A
    // layer-hosting view must not have subviews of its own, so anything drawn
    // over the game (the Preferences blades) is a sibling in this container.
    NSView* container = [[NSView alloc] initWithFrame:content_rect];
    container.wantsLayer = YES;
    container.autoresizesSubviews = YES;
    [container addSubview:view];

    [window setContentView:container];
    [window setTitle:[NSString stringWithUTF8String:std::string(GetTitle())
                                                        .c_str()]];
    [window setReleasedWhenClosed:NO];
    // macOS doesn't restore the previous session's window: whether the app
    // starts in full screen is the fullscreen setting's ("Start in full
    // screen") alone, and a relaunch places the window itself
    // (SetInitialPlacement).
    [window setRestorable:NO];
    // Permit native (Spaces) fullscreen so the cross-platform fullscreen toggle
    // and the green title-bar button work; see ApplyNewFullscreen.
    window.collectionBehavior =
        window.collectionBehavior | NSWindowCollectionBehaviorFullScreenPrimary;
    // Deliver mouseMoved: to the first responder so ImGui gets hover updates
    // (menu highlight, etc.), not just clicks/drags.
    [window setAcceptsMouseMovedEvents:YES];

    XeniaWindowDelegate* delegate =
        [[XeniaWindowDelegate alloc] initWithWindow:this];
    [window setDelegate:delegate];

    // Where a relaunch's previous process had its window, when that's still
    // on a screen; otherwise centred.
    bool placed = false;
    if (initial_placement_.valid && initial_placement_.width > 0 &&
        initial_placement_.height > 0) {
      const NSRect placed_content = NSMakeRect(
          CGFloat(initial_placement_.x), CGFloat(initial_placement_.y),
          CGFloat(initial_placement_.width),
          CGFloat(initial_placement_.height));
      for (NSScreen* screen in [NSScreen screens]) {
        const NSRect overlap =
            NSIntersectionRect(placed_content, [screen visibleFrame]);
        if (overlap.size.width >= 64 && overlap.size.height >= 64) {
          placed = true;
          break;
        }
      }
      if (placed) {
        [window setFrame:[window frameRectForContentRect:placed_content]
                 display:NO];
      }
    }
    if (!placed) {
      [window center];
    }
    [window makeKeyAndOrderFront:nil];
    // Bring the whole app to the foreground, not just order this window within
    // it. On a self-relaunch (posix_spawn from the prior instance, used by the
    // emulation lifecycle Reboot/Load controls) the new process can launch
    // backgrounded: the window stays unfocused, macOS marks it occluded, and
    // the presenter throttles painting - so it shows black until the user clicks
    // it. Activating here, when the window is actually shown (not at run-loop
    // start before it exists), foregrounds it reliably past the relaunch focus
    // race. Harmless on a normal launch (already frontmost).
    [NSApp activateIgnoringOtherApps:YES];
    // Route keyboard events to the content view.
    [window makeFirstResponder:view];

    window_ = (__bridge_retained void*)window;
    metal_view_ = (__bridge void*)view;
    container_view_ = (__bridge void*)container;
    delegate_ = (__bridge_retained void*)delegate;

    // hide_cursor. Polled rather than driven by mouse events, so event
    // delivery to the game view and the Preferences overlay is untouched. The
    // timer only runs in the default run loop mode, so not while a menu is
    // open or the window is being resized.
    cursor_last_activity_ = std::chrono::steady_clock::now();
    NSTimer* cursor_timer =
        [NSTimer timerWithTimeInterval:0.25
                               repeats:YES
                                 block:^(NSTimer* timer) {
                                   this->UpdateCursorAutoHide();
                                 }];
    cursor_timer.tolerance = 0.05;
    [[NSRunLoop mainRunLoop] addTimer:cursor_timer
                              forMode:NSDefaultRunLoopMode];
    cursor_timer_ = (__bridge_retained void*)cursor_timer;

    UpdateSizeFromView();
    UpdatePlacement();
    OnSurfaceChanged(true);
  }
  return true;
}

void MacWindow::RequestCloseImpl() {
  NSWindow* window = (__bridge NSWindow*)window_;
  if (window) {
    [window performClose:nil];
  }
}

void MacWindow::ShowAboutDialog() { ShowMacAboutPanel(); }

void MacWindow::FocusImpl() {
  NSWindow* window = (__bridge NSWindow*)window_;
  if (window) {
    [window makeKeyAndOrderFront:nil];
  }
}

void MacWindow::ApplyNewTitle() {
  NSWindow* window = (__bridge NSWindow*)window_;
  if (window) {
    [window setTitle:[NSString stringWithUTF8String:std::string(GetTitle())
                                                        .c_str()]];
  }
}

void MacWindow::ApplyNewFullscreen() {
  // Reconcile the native window state with the desired IsFullscreen() (this hook
  // means "make native match desired", so toggle only when they differ — robust
  // to redundant applies). macOS auto-hides/reveals the menu bar in native
  // fullscreen, so unlike GTK the menu needs no detaching here.
  NSWindow* window = (__bridge NSWindow*)window_;
  if (!window) {
    return;
  }
  bool native_fullscreen =
      ([window styleMask] & NSWindowStyleMaskFullScreen) != 0;
  if (native_fullscreen != IsFullscreen()) {
    {
      // As requested, before macOS starts the transition.
      std::lock_guard<std::mutex> lock(placement_mutex_);
      placement_.fullscreen = IsFullscreen();
    }
    XELOGI("Full screen: asking macOS to {} full screen",
           IsFullscreen() ? "enter" : "leave");
    [window toggleFullScreen:nil];
    fullscreen_checks_ = 0;
    CheckFullscreenLater();
  }
}

void MacWindow::CheckFullscreenLater() {
  const std::weak_ptr<bool> alive = alive_;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(NSEC_PER_SEC)),
                 dispatch_get_main_queue(), ^{
                   if (!alive.expired()) {
                     CheckFullscreen();
                   }
                 });
}

void MacWindow::CheckFullscreen() {
  NSWindow* window = (__bridge NSWindow*)window_;
  if (!window || app_context().HasQuitFromUIThread()) {
    return;
  }
  const bool native_fullscreen =
      ([window styleMask] & NSWindowStyleMaskFullScreen) != 0;
  if (!fullscreen_transition_ && native_fullscreen == IsFullscreen()) {
    return;
  }
  if (++fullscreen_checks_ > 6) {
    XELOGW("Full screen: macOS didn't {} full screen; giving up",
           IsFullscreen() ? "enter" : "leave");
    if (!fullscreen_transition_) {
      OnDesiredFullscreenUpdate(native_fullscreen);
      std::lock_guard<std::mutex> lock(placement_mutex_);
      placement_.fullscreen = native_fullscreen;
    }
    return;
  }
  if (!fullscreen_transition_) {
    XELOGW("Full screen: still {}, asking macOS again",
           native_fullscreen ? "in full screen" : "windowed");
    [window toggleFullScreen:nil];
  }
  CheckFullscreenLater();
}

void MacWindow::SetDesiredLogicalSizeImpl() {
  @autoreleasepool {
    NSWindow* window = (__bridge NSWindow*)window_;
    if (!window) {
      return;
    }
    // Never fight native (Spaces) fullscreen; the common Window also guards this,
    // but the native state is the source of truth here.
    if (([window styleMask] & NSWindowStyleMaskFullScreen) != 0) {
      return;
    }
    // Un-maximize (un-zoom) so the requested size is actually applied.
    if ([window isZoomed]) {
      [window zoom:nil];
    }
    // Clamp the requested logical (point) size to the screen's visible frame so
    // the title bar can't land off-screen on smaller displays. visibleFrame is
    // in points, matching the logical desired size.
    NSScreen* screen = [window screen];
    if (!screen) {
      screen = [NSScreen mainScreen];
    }
    NSRect visible = [screen visibleFrame];
    CGFloat width = CGFloat(GetDesiredLogicalWidth());
    CGFloat height = CGFloat(GetDesiredLogicalHeight());
    if (width > visible.size.width) {
      width = visible.size.width;
    }
    if (height > visible.size.height) {
      height = visible.size.height;
    }
    // Store the (possibly clamped) logical size back as the desired size.
    OnDesiredLogicalSizeUpdate(uint32_t(width), uint32_t(height));
    // setContentSize: delivers a delegate resize (HandleResize); flag it so the
    // feedback isn't treated as a user resize. Re-center for a tidy placement.
    applying_desired_size_ = true;
    [window setContentSize:NSMakeSize(width, height)];
    [window center];
    UpdateSizeFromView();
    applying_desired_size_ = false;
    UpdatePlacement();
  }
}

void MacWindow::ApplyNewMainMenu(MenuItem* old_main_menu) {
  // The macOS menu bar is app-global (NSApp.mainMenu); applied here from the
  // single emulator window that owns the menu. Runs on the UI thread, which is
  // the main thread on macOS (where AppKit requires menu mutation).
  @autoreleasepool {
    auto* main_menu = static_cast<MacMenuItem*>(GetMainMenu());
    NSMenu* bar = main_menu ? (__bridge NSMenu*)main_menu->ns_menu() : nil;
    if (!bar) {
      [NSApp setMainMenu:[[NSMenu alloc] initWithTitle:@""]];
      return;
    }
    // Prepend the standard application menu once. Tagged so repeated applies
    // (e.g. via CompleteMainMenuItemsUpdate) don't insert duplicates.
    static const NSInteger kAppMenuTag = 0x58454E49;  // 'XENI'
    if (bar.numberOfItems == 0 || [bar itemAtIndex:0].tag != kAppMenuTag) {
      NSMenuItem* app_item =
          CreateApplicationMenuItem((__bridge XeniaWindowDelegate*)delegate_);
      app_item.tag = kAppMenuTag;
      [bar insertItem:app_item atIndex:0];
    }
    [NSApp setMainMenu:bar];
  }
}

void MacWindow::CompleteMainMenuItemsUpdateImpl() {
  // Item state (enabled flags, titles) is reflected live on the NSMenu objects,
  // so no rebuild is required; ensure the bar is installed.
  ApplyNewMainMenu(GetMainMenu());
}

std::unique_ptr<Surface> MacWindow::CreateSurfaceImpl(
    Surface::TypeFlags allowed_types) {
  if ((allowed_types & Surface::kTypeFlag_MetalLayer) && metal_view_) {
    NSView* view = (__bridge NSView*)metal_view_;
    return std::make_unique<MetalLayerSurface>((__bridge void*)view.layer);
  }
  return nullptr;
}

void MacWindow::RequestPaintImpl() {
  // Coalesce: keep at most one paint queued so repeated RequestPaint calls (or a
  // self-reposting continuous paint) don't pile up.
  bool already_scheduled = paint_scheduled_.exchange(true);
  if (already_scheduled) {
    return;
  }
  // Schedule the paint on a *later* run-loop iteration via the main dispatch
  // queue. Deliberately NOT through CallInUIThreadDeferred: that routes into the
  // pending-functions queue, which ExecutePendingFunctionsFromUIThread drains in
  // a tight while-loop. A paint that re-requests itself every frame (e.g. while
  // an ImGui drawer is active, like the persistent macOS menu bar) would then
  // recurse there forever and never return to the Cocoa event loop -> beachball,
  // no input. A plain dispatch_async re-queues for a fresh loop pass, so input
  // events are processed between paints.
  dispatch_async(dispatch_get_main_queue(), ^{
    paint_scheduled_.store(false);
    if (!app_context().HasQuitFromUIThread()) {
      OnPaint();
    }
  });
}

void MacWindow::UpdateSizeFromView() {
  NSView* view = (__bridge NSView*)metal_view_;
  if (!view) {
    return;
  }
  NSSize backing = [view convertSizeToBacking:view.bounds.size];
  // Test aid: XE_MAC_DRAWABLE_SCALE=2..4 multiplies the drawable as if the
  // display had that much higher density (the compositor scales it down to the
  // window), to exercise and measure 4K / 5K output paths on a lower-resolution
  // display.
  static const uint32_t s_drawable_scale = [] {
    const char* value = std::getenv("XE_MAC_DRAWABLE_SCALE");
    int scale = value ? std::atoi(value) : 1;
    return uint32_t(scale >= 2 && scale <= 4 ? scale : 1);
  }();
  backing.width *= s_drawable_scale;
  backing.height *= s_drawable_scale;
  uint32_t physical_width = uint32_t(backing.width);
  uint32_t physical_height = uint32_t(backing.height);
  // Keep the CAMetalLayer's drawable size in physical pixels.
  CAMetalLayer* layer = (CAMetalLayer*)view.layer;
  layer.drawableSize = CGSizeMake(backing.width, backing.height);
  WindowDestructionReceiver destruction_receiver(this);
  // canary's OnActualSizeUpdate takes a WindowResizeAction; a native/user resize
  // is kManual (matching window_gtk.cc / window_win.cc) and persists the size to
  // window_size_x/y. A programmatic auto-size (SetDesiredLogicalSizeImpl) is not
  // a user action, so report it as non-manual to avoid clobbering those cvars.
  // A full-screen transition's resizes aren't the user's either.
  WindowResizeAction action =
      applying_desired_size_ || fullscreen_transition_
          ? WindowResizeAction::kAutoMaximize
          : WindowResizeAction::kManual;
  OnActualSizeUpdate(physical_width, physical_height, action,
                     destruction_receiver);
}

void MacWindow::HandleResize() {
  UpdateSizeFromView();
  UpdatePlacement();
}

void MacWindow::HandleMove() { UpdatePlacement(); }

void MacWindow::HandleFullscreenTransitionStart(bool entering) {
  XELOGI("Full screen: {}", entering ? "entering" : "leaving");
  fullscreen_transition_ = true;
  // The common Window learns of it now, also when macOS started it, so
  // IsFullscreen is right from the start and the transition's resizes aren't
  // kept as the user's window size (OnActualSizeUpdate).
  OnDesiredFullscreenUpdate(entering);
  std::lock_guard<std::mutex> lock(placement_mutex_);
  placement_.fullscreen = entering;
}

void MacWindow::HandleFullscreenTransitionEnd(bool fullscreen) {
  XELOGI("Full screen: {}", fullscreen ? "in full screen" : "windowed");
  OnDesiredFullscreenUpdate(fullscreen);
  {
    std::lock_guard<std::mutex> lock(placement_mutex_);
    placement_.fullscreen = fullscreen;
  }
  // The size it has now is still the transition's doing.
  UpdateSizeFromView();
  fullscreen_transition_ = false;
  // Back in a window, where it was before.
  UpdatePlacement();
}

void MacWindow::HandleFullscreenTransitionFailed(bool entering) {
  // Still wanted: CheckFullscreen asks again shortly, and settles for the
  // window as it is if macOS keeps refusing.
  XELOGW("Full screen: macOS couldn't {} full screen",
         entering ? "enter" : "leave");
  fullscreen_transition_ = false;
  UpdateSizeFromView();
  UpdatePlacement();
  CheckFullscreenLater();
}

void MacWindow::UpdatePlacement() {
  NSWindow* window = (__bridge NSWindow*)window_;
  if (!window || fullscreen_transition_ ||
      ([window styleMask] & NSWindowStyleMaskFullScreen) != 0) {
    return;
  }
  const NSRect content = [window contentRectForFrameRect:[window frame]];
  std::lock_guard<std::mutex> lock(placement_mutex_);
  placement_.valid = true;
  placement_.x = int32_t(std::lround(content.origin.x));
  placement_.y = int32_t(std::lround(content.origin.y));
  placement_.width = int32_t(std::lround(content.size.width));
  placement_.height = int32_t(std::lround(content.size.height));
}

MacWindow::Placement MacWindow::GetPlacement() const {
  std::lock_guard<std::mutex> lock(placement_mutex_);
  return placement_;
}

void MacWindow::HandleKeyEvent(void* ns_event, bool is_down) {
  NSEvent* event = (__bridge NSEvent*)ns_event;
  if (!event) {
    return;
  }

  const NSEventModifierFlags flags = [event modifierFlags];
  const bool shift_pressed = (flags & NSEventModifierFlagShift) != 0;
  const bool ctrl_pressed = (flags & NSEventModifierFlagControl) != 0;
  const bool alt_pressed = (flags & NSEventModifierFlagOption) != 0;
  const bool super_pressed = (flags & NSEventModifierFlagCommand) != 0;
  const bool capital_pressed = (flags & NSEventModifierFlagCapsLock) != 0;

  // Resolve a Windows-style virtual key for the navigation/editing keys, and
  // fall back to deriving one from the (modifier-independent) character for
  // letters and digits so ImGui shortcut handling (Ctrl/Cmd+A/C/V/X/...) works.
  VirtualKey virtual_key = TranslateMacKeyCode([event keyCode]);
  if (virtual_key == VirtualKey::kNone) {
    NSString* bare = [event charactersIgnoringModifiers];
    if (bare && [bare length] > 0) {
      unichar c = [bare characterAtIndex:0];
      if (c >= 'a' && c <= 'z') {
        c = unichar(c - 'a' + 'A');
      }
      if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
        virtual_key = VirtualKey(c);
      }
    }
  }

  WindowDestructionReceiver destruction_receiver(this);
  KeyEvent e(this, virtual_key, [event isARepeat] ? 1 : 0, !is_down,
             shift_pressed, ctrl_pressed, alt_pressed, capital_pressed);

  if (is_down) {
    OnKeyDown(e, destruction_receiver);
    if (destruction_receiver.IsWindowDestroyedOrClosed()) {
      return;
    }
    // Forward printable characters to ImGui text fields. Skip when Ctrl/Cmd is
    // held so shortcuts don't also insert text.
    if (!ctrl_pressed && !super_pressed) {
      NSString* characters = [event characters];
      const NSUInteger length = characters ? [characters length] : 0;
      for (NSUInteger i = 0; i < length; ++i) {
        const unichar ch = [characters characterAtIndex:i];
        // Skip control chars, DEL, and the private-use range macOS uses for
        // function/arrow keys.
        if (ch < 0x20 || ch == 0x7F || (ch >= 0xF700 && ch <= 0xF8FF)) {
          continue;
        }
        KeyEvent char_event(this, VirtualKey(ch), 1, false, shift_pressed,
                            ctrl_pressed, alt_pressed, capital_pressed);
        char_event.set_unicode(ch);
        OnKeyChar(char_event, destruction_receiver);
        if (destruction_receiver.IsWindowDestroyedOrClosed()) {
          return;
        }
      }
    }
  } else {
    OnKeyUp(e, destruction_receiver);
  }
}

void MacWindow::HandleMouseEvent(void* ns_event, int button, int action) {
  NSEvent* event = (__bridge NSEvent*)ns_event;
  NSView* view = (__bridge NSView*)metal_view_;
  if (!event || !view) {
    return;
  }

  // Window-local position in physical (backing) pixels with a top-left origin -
  // the coordinate space ImGui expects (it scales by medium/actual DPI back to
  // logical points, consistent with the physical surface size). NSView reports
  // points with a bottom-left origin, so flip Y and scale by the backing factor.
  NSPoint loc_window = [event locationInWindow];
  NSPoint loc_view = [view convertPoint:loc_window fromView:nil];
  CGFloat scale = [[view window] backingScaleFactor];
  if (scale <= 0.0) {
    scale = 1.0;
  }
  int32_t x = int32_t(loc_view.x * scale);
  int32_t y = int32_t((view.bounds.size.height - loc_view.y) * scale);

  MouseEvent::Button mouse_button = MouseEvent::Button::kNone;
  switch (button) {
    case 1:
      mouse_button = MouseEvent::Button::kLeft;
      break;
    case 2:
      mouse_button = MouseEvent::Button::kRight;
      break;
    case 3:
      mouse_button = MouseEvent::Button::kMiddle;
      break;
    default:
      break;
  }

  int32_t scroll_y = 0;
  if (action == 3) {
    CGFloat dy = [event scrollingDeltaY];
    // Precise (trackpad) deltas are already in pixels; line deltas are in
    // notches, so scale them to Windows' WHEEL_DELTA units that ImGui expects.
    scroll_y = [event hasPreciseScrollingDeltas]
                   ? int32_t(dy)
                   : int32_t(dy * CGFloat(MouseEvent::kScrollPerDetent));
  }

  WindowDestructionReceiver destruction_receiver(this);
  MouseEvent e(this, mouse_button, x, y, 0, scroll_y);
  switch (action) {
    case 0:
      OnMouseDown(e, destruction_receiver);
      break;
    case 1:
      OnMouseUp(e, destruction_receiver);
      break;
    case 2:
      OnMouseMove(e, destruction_receiver);
      break;
    case 3:
      OnMouseWheel(e, destruction_receiver);
      break;
    default:
      break;
  }
}

namespace {
enum class CursorAutoHideMode { kOff, kFullscreen, kOn };

// hide_cursor, read on every tick so a change applies at once. "true" and
// "false" are taken for on and off; anything else is warned about once and
// treated as the default, fullscreen.
CursorAutoHideMode GetCursorAutoHideMode() {
  const std::string_view mode = cvars::hide_cursor;
  if (xe::utf8::equal_case(mode, "fullscreen")) {
    return CursorAutoHideMode::kFullscreen;
  }
  if (xe::utf8::equal_case(mode, "on") || xe::utf8::equal_case(mode, "true")) {
    return CursorAutoHideMode::kOn;
  }
  if (xe::utf8::equal_case(mode, "off") ||
      xe::utf8::equal_case(mode, "false")) {
    return CursorAutoHideMode::kOff;
  }
  static bool warned = false;
  if (!warned) {
    warned = true;
    XELOGW(
        "hide_cursor: unknown value '{}', expected on, fullscreen or off; "
        "using fullscreen",
        mode);
  }
  return CursorAutoHideMode::kFullscreen;
}
}  // namespace

bool MacWindow::CursorAutoHideApplies(double mouse_x, double mouse_y) const {
  NSWindow* window = (__bridge NSWindow*)window_;
  NSView* game_view = (__bridge NSView*)metal_view_;
  NSView* container = (__bridge NSView*)container_view_;
  if (!window || !game_view || !container) {
    return false;
  }
  switch (GetCursorAutoHideMode()) {
    case CursorAutoHideMode::kOff:
      return false;
    case CursorAutoHideMode::kFullscreen:
      if (([window styleMask] & NSWindowStyleMaskFullScreen) == 0) {
        return false;
      }
      break;
    case CursorAutoHideMode::kOn:
      break;
  }
  if (![NSApp isActive] || ![window isKeyWindow] || ![window isVisible] ||
      [NSApp modalWindow] != nil) {
    return false;
  }
  // The pointer must be over this window, not over another window or the
  // menu bar in front of it...
  const NSPoint mouse = NSMakePoint(CGFloat(mouse_x), CGFloat(mouse_y));
  if ([NSWindow windowNumberAtPoint:mouse belowWindowWithWindowNumber:0] !=
      [window windowNumber]) {
    return false;
  }
  // ...and over the game view itself: not the title bar, and not the
  // Preferences overlay or anything else shown above the game.
  const NSPoint in_window = [window convertPointFromScreen:mouse];
  NSView* frame_view = [container superview];
  const NSPoint in_frame =
      frame_view ? [frame_view convertPoint:in_window fromView:nil] : in_window;
  return [container hitTest:in_frame] == game_view;
}

void MacWindow::UpdateCursorAutoHide() {
  const auto now = std::chrono::steady_clock::now();
  const NSPoint mouse = [NSEvent mouseLocation];
  const bool moved = !cursor_position_known_ ||
                     double(mouse.x) != cursor_last_x_ ||
                     double(mouse.y) != cursor_last_y_;
  if (moved) {
    cursor_position_known_ = true;
    cursor_last_x_ = double(mouse.x);
    cursor_last_y_ = double(mouse.y);
    // AppKit has shown the pointer again by itself.
    cursor_auto_hidden_ = false;
  }
  // Holding a button (dragging, or a click in progress) is using the mouse too.
  if (moved || [NSEvent pressedMouseButtons] != 0) {
    cursor_last_activity_ = now;
  }

  if (!CursorAutoHideApplies(mouse.x, mouse.y)) {
    // Show a pointer this window hid once it no longer should be hidden: the
    // setting turned off, full screen left, the overlay opened, another
    // window in front.
    if (cursor_auto_hidden_) {
      cursor_auto_hidden_ = false;
      [NSCursor setHiddenUntilMouseMoves:NO];
    }
    return;
  }
  if (cursor_auto_hidden_) {
    return;
  }
  const uint32_t seconds =
      std::clamp(uint32_t(cvars::hide_cursor_seconds), uint32_t(1),
                 uint32_t(3600));
  if (now - cursor_last_activity_ >= std::chrono::seconds(seconds)) {
    // Hidden until the mouse moves: AppKit shows it again on any movement,
    // so the pointer can't stay hidden by mistake.
    [NSCursor setHiddenUntilMouseMoves:YES];
    cursor_auto_hidden_ = true;
  }
}

void MacWindow::HandleNativeClose() {
  // For the single-window emulator, closing the window ends the app.
  app_context().QuitFromUIThread();
}

void MacWindow::HandleFocus(bool has_focus) {
  // Coming back to the window counts as using the mouse, so the pointer isn't
  // hidden the moment the window is active again.
  if (has_focus) {
    cursor_last_activity_ = std::chrono::steady_clock::now();
  }
  WindowDestructionReceiver destruction_receiver(this);
  OnFocusUpdate(has_focus, destruction_receiver);
}

}  // namespace ui
}  // namespace xe
