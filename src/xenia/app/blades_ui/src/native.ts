import { useSyncExternalStore } from "react";
import { setSystemLanguages } from "./i18n";

/* ==========================================================================
   The bridge to the emulator (blades_overlay_mac.mm / blades_model.cc).

   The app pushes its whole state as JSON through window.__xeniaReceive; the
   page posts small messages back through the "xenia" WebKit message handler.
   Everything the blades show comes from this state, and every change goes
   back as a message, so nothing here owns a setting.

   Opened in a plain browser (npm run dev), there is no app: a mock state
   stands in so the blades can be built and screenshotted on their own.
   ========================================================================== */

export type CvarType = "bool" | "int" | "uint" | "float" | "string" | "path";

/** Every config setting the emulator defines, by name: the keys of
    mock-cvars.json, which tools/gen-mock-cvars.py builds from the DEFINE_*
    macros (npm run check fails if it is out of date). A name the emulator
    doesn't have is a type error, not a row that silently shows nothing. */
export type CvarName = keyof typeof import("./mock-cvars.json");
export type CvarValue = boolean | number | string;

export type Cvar = {
  name: CvarName;
  category: string;
  type: CvarType;
  value: CvarValue;
  defaultValue: CvarValue;
  description: string;
  /** Changed since this process started, for "applies next launch". */
  changed: boolean;
};

export type Renderer = "metal" | "vulkan" | "none";

export type Controller = {
  slot: number;
  present: boolean;
  kind: string;
  name: string;
  /** Whether the controller reports vibration motors. */
  rumble: boolean;
};

export type Hotkey = {
  id: number;
  /** "A + Guide = Toggle Fullscreen": the buttons, then what they do. */
  label: string;
  enabled: boolean;
  /** Works during a game (needs controller_hotkeys); otherwise home screen. */
  inGame: boolean;
};

export type RebindOutput = { output: string; label: string; binding: string };

export type RecentTitle = {
  name: string;
  path: string;
  /** 8 hex digits; "" when not known (absent in All Games). */
  titleId?: string;
  lastPlayed: number;
  /** The game's own icon (/title-icons/ID.png), or "" if not seen yet. */
  icon: string;
  /** The first signed-in player's progress in it, when they have played it. */
  achievements?: { unlocked: number; total: number; score: number; maxScore: number };
  /** Which disc of a multi-disc game this is; 0 (or absent) for one disc. */
  disc?: number;
};

/** The folders the app looks in for games (game_library.h). */
export type GameFolders = {
  folders: string[];
  /** A scan is running; the list fills in when it ends. */
  scanning: boolean;
  /** While it runs: games found so far, and how many of `total` it has read
      (`total` is 0 until it has listed every folder). */
  found: number;
  checked: number;
  total: number;
};

export type MusicPlayer = {
  /** The player is on (enable_xmp) and exists. */
  available: boolean;
  state: "idle" | "playing" | "paused";
  volume: number;
};

export type AudioOutput = {
  name: string;
  isDefault: boolean;
};

export type AudioInput = {
  name: string;
  channels: number;
  isDefault: boolean;
  isUsbMic: boolean;
};

export type Profile = {
  /** 16 hex digits; too wide for a JavaScript number. */
  xuid: string;
  gamertag: string;
  /** The player slot it is signed in to, or -1. */
  slot: number;
  /** Its gamer picture (64x64, /content/...), or "" for none yet. */
  picture: string;
  /** Its gamercard numbers: counted while it is signed in, remembered after.
      Missing for a profile not signed in since they were first kept. */
  stats?: { games: number; gamerscore: number; achievements: number };
};

/** A game a profile has played, in its achievement editor. */
export type AchievementTitle = {
  /** The title ID, 8 hex digits. */
  id: string;
  name: string;
  /** Its icon (/title-icons/...), or "" for none. */
  icon: string;
  unlocked: number;
  total: number;
  score: number;
  maxScore: number;
};

export type Achievement = {
  id: number;
  name: string;
  description: string;
  /** What the game shows while it is locked. */
  lockedDescription: string;
  gamerscore: number;
  unlocked: boolean;
  /** Unlocked on Xbox Live (on a console). */
  online: boolean;
  /** When it was unlocked, in Unix milliseconds; 0 when locked or unknown. */
  time: number;
  /** A secret achievement: its name and description stay hidden until it
      is unlocked. */
  secret: boolean;
  /** Its picture (/title-icons/achievements/...), or "" while macXenos has
      none: a locked one's arrives the next time the game runs. */
  image: string;
};

/** The achievement editor (Profiles), while open for a profile. */
export type AchievementEditor = {
  xuid: string;
  /** Only a signed-in profile's games are loaded. */
  signedIn: boolean;
  /** Changes wait until no game runs. */
  editable: boolean;
  /** The games it played, most recently played first. */
  titles: AchievementTitle[];
  /** The game open in the editor, with its achievements. */
  title: { id: string; name: string; achievements: Achievement[] } | null;
};

/** A package installed in the content folder (Manage Content). */
export type InstalledContentItem = {
  /** "XUID/TITLE/TYPE/package": what the ops name it by. */
  key: string;
  /** From its header; "" without one. */
  name: string;
  /** Its folder: its content ID, for a download. */
  fileName: string;
  /** The XContent type (0x2 a download, 0xB0000 a title update, ...). */
  type: number;
  /** The profile it belongs to, 16 hex digits; all zeros for everyone's. */
  xuid: string;
  /** Bytes. */
  size: number;
  files: number;
  /** From the package, when macXenos installed it; else "". */
  description: string;
  publisher: string;
  /** The licenses it grants, a mask of bits (0x1 the commonest), from its
   *  header; null when the header doesn't say (content a game made). */
  license: number | null;
  /** Its picture (/title-icons/... or /content/...), or "". */
  icon: string;
};

export type InstalledContentGame = {
  /** The title ID, 8 hex digits. */
  id: string;
  /** "" when nothing names it. */
  name: string;
  icon: string;
  items: InstalledContentItem[];
};

/** What a game's file says of it (Home > a recent game). */
export type GameFileInfo = {
  /** false: nothing could be read (the file moved, or isn't a game). */
  read: boolean;
  format: "executable" | "disc" | "zarchive" | "package" | "unknown";
  /** A package's XContent type (0xD0000 Arcade, 0x7000 Games on Demand). */
  contentType: number;
  /** 8 hex digits, or "". */
  mediaId: string;
  /** xex2_version: major.minor.build.qfe packed, 0 when unknown. */
  version: number;
  baseVersion: number;
  disc: number;
  discs: number;
  /** The regions it runs in (0xFF NTSC-U, 0xFF00 NTSC-J, 0xFF0000 PAL;
      0xFFFFFFFF region free), null when unknown. */
  region: number | null;
  /** Bytes on disk; 0 for a game folder. */
  size: number;
};

export type GamePatchSetting = "default" | "on" | "off";

/** The recent game the cursor is on, as the app last read it. */
export type GameDetails = {
  path: string;
  /** "" while it isn't known. */
  titleId: string;
  /** It is the game running now. */
  running: boolean;
  /** Its packages in the content folder (Manage Content's), every profile's. */
  content: number;
  /** The version its installed title update makes it (xex2_version), or
      null without one. */
  titleUpdate: number | null;
  /** null while its file is being read. */
  info: GameFileInfo | null;
  /** null without a title ID. */
  patches: {
    setting: GamePatchSetting;
    /** apply_patches: what "default" follows. */
    global: boolean;
    files: number;
    total: number;
    enabled: number;
  } | null;
};

export type GamePatchEntry = { name: string; desc: string; author: string; enabled: boolean };

export type GamePatchFile = {
  file: string;
  /** Shipped with macXenos; changing it makes the user's own copy. */
  builtIn: boolean;
  titleName: string;
  /** Module hashes, 16 hex digits each. */
  hashes: string[];
  mediaIds: string[];
  /** The game's executables (as last seen running) it is for. */
  fits: string[];
  /** Why it can't be read; "" when it can. */
  error: string;
  patches: GamePatchEntry[];
};

/** Game patches (a sub-blade from Home), while open. */
export type GamePatches = {
  titleId: string;
  name: string;
  setting: GamePatchSetting;
  global: boolean;
  running: boolean;
  /** The user's patches folder. */
  folder: string;
  /** A file made for the game as this opened, as it had none; else "". */
  created: string;
  /** The last change that failed; each new one has a higher serial. */
  error: { serial: number; text: string };
  /** The game's executables as last seen running, and their hashes. */
  modules: { name: string; hash: string }[];
  files: GamePatchFile[];
};

/** Manage Content, while open: by game, named games A to Z first. */
export type InstalledContent = {
  /** Deleting waits until no game runs. */
  editable: boolean;
  games: InstalledContentGame[];
};

export type ConsoleOption = { value: number; label: string };

export type ConsoleField = {
  id: string;
  label: string;
  type: "choice" | "bool" | "float" | "text";
  value: number | boolean | string;
  options?: ConsoleOption[];
  /** Read-only (shown, never edited), e.g. the console's network identity. */
  readOnly?: boolean;
};

/** The dashboard's sounds: not shipped, downloaded on request from a
    community pack (dashboard_sounds_mac.h), which the page credits. */
/** App updates (updater_mac.h). */
export type Updater = {
  /** This copy can update itself: a release bundle carrying Sparkle. False
      for a development build. */
  available: boolean;
  /** The first-launch question about update checks has been answered. */
  asked: boolean;
};

export type DashSounds = {
  status: "missing" | "downloading" | "ready" | "failed" | "unavailable";
  /** Why the last download failed. */
  error: string;
  /** The first-run offer has been answered, either way. */
  asked: boolean;
  pack?: string;
  author?: string;
  site?: string;
};

/** The Xbox 360 gamer pictures (gamer_pictures_mac.h): a one-time download
    on request from the Internet Archive, not shipped. */
export type GamerPictures = {
  status: "missing" | "downloading" | "installing" | "ready" | "failed" | "unavailable";
  error: string;
  /** Installed pictures and the titles they come from (when ready). */
  pictures: number;
  titles: number;
  /** What the installed pictures take on disk. */
  bytes: number;
  /** Bytes so far and in all, while downloading; `total` is the size before. */
  received: number;
  total: number;
  collection?: string;
  site?: string;
};

export type NativeState = {
  /** False until the app has answered "ready"; the mock is always true. */
  connected: boolean;
  renderer: Renderer;
  /** The renderer the `gpu` setting picks for the next launch. */
  selectedRenderer: Renderer;
  titleOpen: boolean;
  titleName: string;
  /** Upscalers the running presenter offers (MetalFX is Metal-only). */
  upscalers: string[];
  /** Every setting the app reports; a few may be missing (another
      platform's), so look them up rather than assume them. */
  cvars: { [K in CvarName]?: Cvar };
  controllers: Controller[];
  hotkeys: Hotkey[];
  rebind: {
    slot: number;
    name: string;
    capturing: string;
    outputs: RebindOutput[];
  };
  console: {
    /** The console settings can't change under a running game. */
    editable: boolean;
    fields: ConsoleField[];
  };
  timeScalar: number;
  recentTitles: RecentTitle[];
  /** Every game in the game folders and every game played here, once each,
      in no particular order (All Games sorts them). Never played: 0. */
  allGames: RecentTitle[];
  gameFolders: GameFolders;
  musicPlayer: MusicPlayer;
  audioOutputs: AudioOutput[];
  audioInputs: AudioInput[];
  profiles: Profile[];
  /** The achievement editor, or null while it is closed. */
  achievementEditor: AchievementEditor | null;
  /** Manage Content, or null while it is closed. */
  installedContent: InstalledContent | null;
  /** The recent game the Home cursor is on, or null. */
  gameDetails: GameDetails | null;
  /** Game patches, or null while it is closed. */
  gamePatches: GamePatches | null;
  dashSounds: DashSounds;
  gamerPictures: GamerPictures;
  /** The Mac's preferred languages, most preferred first (BCP 47); empty
      off macOS. The dashboard's "Same as my Mac" picks from these. */
  systemLanguages: string[];
  /** The version, "1.0" (or "1.0+3" for a development build), for the
      Dashboard blade. */
  appVersion: string;
  /** The build: "commit (date)" for a release, "branch@commit (date)" for
      a development build. */
  appBuild: string;
  updater: Updater;
};

export type NativeMessage =
  | { op: "ready" }
  | { op: "set"; name: CvarName; value: CvarValue }
  | { op: "reset"; name: CvarName }
  | { op: "resetAll" }
  | { op: "console"; id: string; value: number | boolean | string }
  | { op: "consoleReset" }
  | { op: "hotkey"; id: number; enabled: boolean }
  | { op: "assign"; from: number; to: number }
  | { op: "rebind"; output: string }
  | { op: "rebindCancel" }
  | { op: "rebindReset" }
  | { op: "action"; id: string; value?: number }
  | { op: "sound"; file: string; gain: number }
  | { op: "dashSounds"; action: "download" | "decline" }
  | { op: "updateOffer"; schedule: "launch" | "weekly" | "monthly" | "never" }
  | { op: "gamerPicturesDownload" }
  | { op: "gamerPicturesReveal" }
  | { op: "gamerPicturesDelete" }
  | { op: "profilePicture"; xuid: string; picture: string }
  | { op: "gameFolderAdd" }
  | { op: "pickFolder"; name: CvarName; title: string }
  | { op: "gameFolderRemove"; path: string }
  | { op: "gameFoldersRescan" }
  | { op: "launch"; path: string }
  | { op: "openGame" }
  | { op: "installContent" }
  | { op: "stopGame" }
  | { op: "music"; id: "pause" | "resume" | "next" | "previous" | "volume"; value?: number }
  | { op: "profileCreate"; gamertag: string }
  | { op: "profileSignIn"; xuid: string; slot: number }
  | { op: "profileSignOut"; xuid: string }
  | { op: "profileRename"; xuid: string; gamertag: string }
  | { op: "profileDelete"; xuid: string }
  | { op: "profileFolder"; xuid: string }
  | { op: "achievementsOpen"; xuid: string }
  | { op: "achievementsClose" }
  /** "" goes back to the list of games. */
  | { op: "achievementsTitle"; titleId: string }
  /** `time` (Unix milliseconds) dates an unlock; none for the moment it's
      made. Ignored while a game runs. */
  | { op: "achievementsSet"; xuid: string; titleId: string; ids: number[]; unlocked: boolean; time?: number }
  | { op: "contentOpen" }
  | { op: "contentClose" }
  | { op: "contentReveal"; key: string }
  /** Ignored while a game runs. */
  | { op: "contentDelete"; key: string }
  | { op: "gameDetails"; path: string; titleId: string }
  | { op: "gamePatchSetting"; titleId: string; setting: GamePatchSetting }
  | { op: "patchesOpen"; titleId: string; name: string }
  | { op: "patchesClose" }
  | { op: "patchSet"; file: string; index: number; enabled: boolean }
  | { op: "patchesEdit"; file: string }
  | { op: "patchesReveal"; file: string }
  | { op: "close" };

type WebKitHandler = { postMessage(message: unknown): void };

function handler(): WebKitHandler | null {
  const webkit = (window as unknown as {
    webkit?: { messageHandlers?: { xenia?: WebKitHandler } };
  }).webkit;
  return webkit?.messageHandlers?.xenia ?? null;
}

/** True inside the app; false in a browser on the mock. */
export const inApp = () => handler() !== null;

let state: NativeState = emptyState();
const listeners = new Set<() => void>();

function emit() {
  for (const listener of listeners) listener();
}

/** The app's state and this page's NativeState are written by hand on both
    sides (blades_model.cc, above). A field one side renamed shows up here,
    once, as a "Blades page:" line in the app's log rather than as a blank
    row nobody notices. */
let contractChecked = false;
function checkContract(received: Record<string, unknown>) {
  if (contractChecked) return;
  contractChecked = true;
  const expected = Object.keys(emptyState()).filter((key) => key !== "connected");
  const missing = expected.filter((key) => !(key in received));
  const unknown = Object.keys(received).filter((key) => !expected.includes(key));
  if (missing.length || unknown.length) {
    console.error(
      `state from the app does not match NativeState: missing ${missing.join(", ") || "none"}; unknown ${unknown.join(", ") || "none"}`
    );
  }
}

/** The app calls this with its whole state, as JSON. */
(window as unknown as { __xeniaReceive: (json: string) => void }).__xeniaReceive = (
  json: string
) => {
  try {
    const received = JSON.parse(json) as Record<string, unknown>;
    checkContract(received);
    state = { ...received, connected: true } as NativeState;
    setSystemLanguages(state.systemLanguages ?? []);
    emit();
  } catch (error) {
    console.error("xenia state", error);
  }
};

/** The app calls this each time it shows the dashboard. */
export const SHOWN_EVENT = "xenia-shown";
(window as unknown as { __xeniaShown: () => void }).__xeniaShown = () => {
  window.dispatchEvent(new CustomEvent(SHOWN_EVENT));
};

export function send(message: NativeMessage) {
  const native = handler();
  if (native) {
    native.postMessage(message);
    return;
  }
  // Outside the app only the dev server has a stand-in; a shipped page with
  // no app behind it has nothing to talk to.
  if (!import.meta.env.DEV) return;
  void import("./mock").then(({ mockApply }) => {
    state = mockApply(state, message);
    emit();
  });
}

let started = false;
function start() {
  if (started) return;
  started = true;
  if (handler()) {
    send({ op: "ready" });
  } else if (import.meta.env.DEV) {
    void import("./mock").then(({ mockState }) => {
      state = mockState();
      emit();
    });
  }
}

function subscribe(listener: () => void) {
  start();
  listeners.add(listener);
  return () => listeners.delete(listener);
}

export function useNative(): NativeState {
  return useSyncExternalStore(subscribe, () => state, () => state);
}

export function getNative(): NativeState {
  return state;
}

/** Sets a setting right away in the page (so the UI answers at once) and
    tells the app, which applies and saves it and pushes the new state. */
export function setCvar(name: CvarName, value: CvarValue) {
  const cvar = state.cvars[name];
  if (cvar) {
    state = {
      ...state,
      cvars: { ...state.cvars, [name]: { ...cvar, value, changed: true } }
    };
    emit();
  }
  send({ op: "set", name, value });
}

function emptyState(): NativeState {
  return {
    connected: false,
    renderer: "none",
    selectedRenderer: "none",
    titleOpen: false,
    titleName: "",
    upscalers: ["bilinear", "cas", "fsr"],
    cvars: {},
    controllers: [],
    hotkeys: [],
    rebind: { slot: -1, name: "", capturing: "", outputs: [] },
    console: { editable: true, fields: [] },
    timeScalar: 1,
    recentTitles: [],
    allGames: [],
    gameFolders: { folders: [], scanning: false, found: 0, checked: 0, total: 0 },
    musicPlayer: { available: false, state: "idle", volume: 1 },
    audioOutputs: [],
    audioInputs: [],
    profiles: [],
    achievementEditor: null,
    installedContent: null,
    gameDetails: null,
    gamePatches: null,
    dashSounds: { status: "unavailable", error: "", asked: true },
    gamerPictures: { status: "unavailable", error: "", pictures: 0, titles: 0, bytes: 0, received: 0, total: 0 },
    systemLanguages: [],
    appVersion: "",
    appBuild: "",
    updater: { available: false, asked: true }
  };
}
