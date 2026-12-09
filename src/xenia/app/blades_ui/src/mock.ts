import cvars from "./mock-cvars.json";
import { keptByResetAll } from "./content/advanced";
import type {
  Achievement,
  AchievementEditor,
  Cvar,
  CvarName,
  GameDetails,
  GameFileInfo,
  GamePatchFile,
  GamePatchSetting,
  InstalledContentGame,
  NativeMessage,
  NativeState
} from "./native";

/* A stand-in for the app, for `npm run dev` in a browser. mock-cvars.json is
   every config setting with its source default (regenerate it from the
   DEFINE_* macros when settings change); the rest is a plausible console. */

export function mockState(): NativeState {
  const state: NativeState = {
    connected: true,
    renderer: "metal",
    selectedRenderer: "metal",
    titleOpen: false,
    titleName: "",
    upscalers: ["bilinear", "cas", "fsr", "metalfx"],
    cvars: structuredClone(cvars as unknown as Record<string, Cvar>),
    controllers: [
      { slot: 0, present: true, kind: "Xbox", name: "Xbox Wireless Controller", rumble: true },
      { slot: 1, present: false, kind: "Unknown", name: "", rumble: false },
      { slot: 2, present: false, kind: "Unknown", name: "", rumble: false },
      { slot: 3, present: false, kind: "Unknown", name: "", rumble: false }
    ],
    hotkeys: [
      { id: 1, label: "Y + Guide = Toggle Fullscreen", enabled: true, inGame: true },
      { id: 2, label: "Right Shoulder + Guide = Clear GPU Cache", enabled: true, inGame: true },
      { id: 3, label: "Left Shoulder + Guide = Toggle Controller Vibration", enabled: true, inGame: true },
      { id: 4, label: "D-PAD Down + Guide = Half CPU Scalar", enabled: true, inGame: true },
      { id: 5, label: "A + Guide = Toggle Readback Resolve (Vulkan only)", enabled: true, inGame: true },
      { id: 6, label: "B + Guide = Toggle between loglevel set in config and the 'Disabled' loglevel.", enabled: false, inGame: true },
      { id: 7, label: "Start = Run Selected Title", enabled: true, inGame: false },
      { id: 8, label: "D-PAD Down = Title Selection +1", enabled: true, inGame: false },
      { id: 9, label: "D-PAD Up = Title Selection -1", enabled: true, inGame: false }
    ],
    rebind: {
      slot: 0,
      name: "Xbox Wireless Controller",
      capturing: "",
      outputs: [
        { output: "a", label: "A / Cross", binding: "b0" },
        { output: "b", label: "B / Circle", binding: "b1" },
        { output: "x", label: "X / Square", binding: "b2" },
        { output: "y", label: "Y / Triangle", binding: "b3" },
        { output: "leftshoulder", label: "Left bumper (LB / L1)", binding: "b4" },
        { output: "rightshoulder", label: "Right bumper (RB / R1)", binding: "b5" },
        { output: "lefttrigger", label: "Left trigger (LT / L2)", binding: "a2" },
        { output: "righttrigger", label: "Right trigger (RT / R2)", binding: "a5" },
        { output: "back", label: "Back / Share", binding: "b6" },
        { output: "start", label: "Start / Options", binding: "b7" },
        { output: "guide", label: "Guide / Home", binding: "b8" },
        { output: "leftstick", label: "Left stick click (LS / L3)", binding: "b9" },
        { output: "rightstick", label: "Right stick click (RS / R3)", binding: "b10" },
        { output: "dpup", label: "D-pad up", binding: "h0.1" },
        { output: "dpdown", label: "D-pad down", binding: "h0.4" },
        { output: "dpleft", label: "D-pad left", binding: "h0.8" },
        { output: "dpright", label: "D-pad right", binding: "h0.2" }
      ]
    },
    console: {
      editable: true,
      fields: [
        { id: "language", label: "Language", type: "choice", value: 1, options: [
          { value: 1, label: "English" }, { value: 2, label: "Japanese" }, { value: 3, label: "German" },
          { value: 4, label: "French" }, { value: 5, label: "Spanish" }, { value: 6, label: "Italian" }
        ] },
        { id: "country", label: "Country", type: "choice", value: 103, options: [
          { value: 103, label: "United States" }, { value: 39, label: "Great Britain" }, { value: 36, label: "Japan" }
        ] },
        { id: "time_zone", label: "Time zone", type: "choice", value: 4, options: [
          { value: 3, label: "(GMT-08:00) Pacific Time" }, { value: 4, label: "(GMT-07:00) Mountain Time" },
          { value: 25, label: "(GMT) Greenwich Mean Time" }
        ] },
        { id: "dst_off", label: "Disable daylight saving time", type: "bool", value: false },
        { id: "clock_24h", label: "24-hour clock", type: "bool", value: false },
        { id: "av_region", label: "AV region", type: "choice", value: 0x00400100, options: [
          { value: 0x00400100, label: "NTSC" }, { value: 0x00400200, label: "NTSC-J" },
          { value: 0x00400400, label: "PAL" }, { value: 0x00800300, label: "PAL 50Hz" }
        ] },
        { id: "resolution", label: "Resolution", type: "choice", value: 2, options: [
          { value: 1, label: "640x480" }, { value: 2, label: "1280x720" }, { value: 3, label: "1920x1080" }
        ] },
        { id: "widescreen", label: "Widescreen", type: "bool", value: true },
        { id: "audio_mono", label: "Mono", type: "bool", value: false },
        { id: "dolby_pro_logic", label: "Dolby Pro Logic", type: "bool", value: false },
        { id: "dolby_digital", label: "Dolby Digital", type: "bool", value: true },
        { id: "music_volume", label: "Music player volume", type: "float", value: 1 },
        { id: "parental_control", label: "Parental control", type: "bool", value: false },
        { id: "mac_address", label: "MAC address", type: "text", value: "7C:ED:8D:12:34:56", readOnly: true }
      ]
    },
    timeScalar: 1,
    recentTitles: [
      { name: "Sonic Generations", path: "/Games/Sonic Generations (World).iso", titleId: "534507F6", lastPlayed: 1791530000, icon: "/macxenos-icon-dark.webp", achievements: { unlocked: 12, total: 50, score: 175, maxScore: 1000 } },
      { name: "Just Cause 2", path: "/Games/Just Cause 2.iso", titleId: "535107E4", lastPlayed: 1791440000, icon: "", achievements: { unlocked: 3, total: 49, score: 45, maxScore: 1000 } },
      { name: "Viva Piñata", path: "/Games/Viva Pinata.iso", titleId: "", lastPlayed: 1790900000, icon: "" },
      { name: "Red Dead Redemption", path: "/Games/Red Dead Redemption.iso", titleId: "5454082B", lastPlayed: 1790500000, icon: "", achievements: { unlocked: 0, total: 50, score: 0, maxScore: 1000 } },
      { name: "Gears of War 3", path: "/Games/Gears of War 3.iso", titleId: "4D5308AB", lastPlayed: 1790100000, icon: "", achievements: { unlocked: 7, total: 50, score: 80, maxScore: 1000 } },
      { name: "Halo 3", path: "/Games/Halo 3.iso", titleId: "4D5307E6", lastPlayed: 1789900000, icon: "", achievements: { unlocked: 1, total: 49, score: 5, maxScore: 1000 } },
      { name: "Assassin's Creed", path: "/Games/Assassins Creed.iso", titleId: "555307DC", lastPlayed: 1789000000, icon: "" },
      { name: "Ultra Street Fighter IV", path: "/Games/USF4.iso", titleId: "434307DE", lastPlayed: 1788000000, icon: "", achievements: { unlocked: 20, total: 50, score: 310, maxScore: 1000 } },
      { name: "LEGO Star Wars II", path: "/Games/LEGO Star Wars II.iso", titleId: "", lastPlayed: 1787000000, icon: "" }
    ],
    gameFolders: { folders: ["/Volumes/Plex/Emulation/Xbox 360 Decompressed"], scanning: false, found: 0, checked: 0, total: 0 },
    musicPlayer: { available: false, state: "idle", volume: 1 },
    audioOutputs: [
      { name: "MacBook Pro Speakers", isDefault: true },
      { name: "Studio Display Speakers", isDefault: false }
    ],
    audioInputs: [
      { name: "MacBook Pro Microphone", channels: 1, isDefault: true, isUsbMic: false },
      { name: "Logitech USB Microphone", channels: 1, isDefault: false, isUsbMic: true }
    ],
    // In the browser the sounds come from public/dash-sounds if a developer
    // put them there (never committed).
    dashSounds: {
      status: "missing",
      error: "",
      // true skips the first-run offer; set false to see it.
      asked: true,
      pack: "Xbox 360 Blades",
      author: "squabbled",
      site: "DeckThemes"
    },
    achievementEditor: null,
    installedContent: null,
    gameDetails: null,
    gamePatches: null,
    profiles: [
      {
        xuid: "E030000012345678",
        gamertag: "dmug",
        slot: 0,
        picture: "/gamer-pictures/robot.png",
        stats: { games: 10, gamerscore: 1250, achievements: 56 }
      },
      { xuid: "E030000087654321", gamertag: "Player Two", slot: -1, picture: "" }
    ],
    gamerPictures: {
      status: "missing",
      error: "",
      pictures: 0,
      titles: 0,
      bytes: 0,
      received: 0,
      total: 116904804,
      collection: "Xbox 360 Profile Picture Collection",
      site: "the Internet Archive"
    },
    systemLanguages: [],
    appVersion: "1.0",
    appBuild: "202611140930 (codex/metal-foundation-integration@4774abdb6)",
    updater: { available: true, asked: true },
    allGames: []
  };
  // The folder holds a few games not played yet, besides the played ones.
  state.allGames = [
    ...state.recentTitles,
    ...["Alan Wake", "Bayonetta", "Crackdown", "Dead Rising", "Fable II", "Mass Effect"].map((name) => ({
      name,
      path: `/Volumes/Plex/Emulation/Xbox 360 Decompressed/${name}.iso`,
      lastPlayed: 0,
      icon: ""
    })),
    ...[1, 2, 3].map((disc) => ({
      name: "Final Fantasy XIII",
      path: `/Volumes/Plex/Emulation/Xbox 360 Decompressed/Final Fantasy XIII (USA) (Disc ${disc}).iso`,
      lastPlayed: 0,
      icon: "",
      disc
    }))
  ];
  return state;
}

// --- The achievement editor's stand-in -------------------------------------------
// A few games the first profile played, their achievements kept here so
// changes last for the session. Gamer pictures stand in for achievement
// art; one locked achievement has none yet, as one never seen in game.

type MockGame = { id: string; name: string; icon: string; achievements: Achievement[] };

const art = (name: string) => `/gamer-pictures/${name}.png`;
const day = (iso: string) => new Date(iso).getTime();

function achievement(
  id: number,
  name: string,
  description: string,
  gamerscore: number,
  image: string,
  options: Partial<Achievement> = {}
): Achievement {
  return {
    id,
    name,
    description,
    lockedDescription: description,
    gamerscore,
    unlocked: false,
    online: false,
    time: 0,
    secret: false,
    image,
    ...options
  };
}

const mockGames: Record<string, MockGame[]> = {
  E030000012345678: [
    {
      id: "534507D6",
      name: "Sonic Generations",
      icon: "/macxenos-icon-dark.webp",
      achievements: [
        achievement(1, "Welcome to the Party", "Clear the first act of Green Hill.", 10, art("astronaut"), {
          unlocked: true,
          time: day("2026-09-30T20:14:00"),
          online: true
        }),
        achievement(2, "Speed Demon", "Finish any act in under a minute.", 20, art("bengaltiger"), {
          unlocked: true,
          time: day("2026-10-02T21:40:00")
        }),
        achievement(3, "Ring Hoarder", "Hold 500 rings at once.", 30, art("8ball"), {
          lockedDescription: "Collect a lot of rings."
        }),
        achievement(4, "Time Eater", "Defeat the final boss.", 50, art("castle"), {
          secret: true,
          lockedDescription: "Continue playing to unlock this secret achievement."
        }),
        achievement(5, "Classic Collector", "Find every red star ring in the classic acts.", 25, ""),
        achievement(6, "Chilly Reception", "Clear City Escape without being hit.", 15, art("cactus")),
        achievement(7, "Boost Master", "Boost for 30 seconds without stopping.", 10, art("boombox"), {
          unlocked: true,
          time: day("2026-10-05T18:02:00")
        }),
        achievement(8, "Rival Battle", "Beat Metal Sonic.", 20, art("alien"), {
          secret: true,
          lockedDescription: "Continue playing to unlock this secret achievement."
        })
      ]
    },
    {
      id: "5454082B",
      name: "Just Cause 2",
      icon: "",
      achievements: [
        achievement(1, "Base Jumper", "Jump off the tallest building in Panau.", 10, art("balloonanimal"), {
          unlocked: true,
          time: day("2026-08-12T22:30:00")
        }),
        achievement(2, "Agency Man", "Complete every agency mission.", 50, art("bandito")),
        achievement(3, "Chaos Theory", "Cause 1,000,000 chaos.", 40, art("bullet"))
      ]
    },
    {
      id: "4D5307E6",
      name: "Halo 3",
      icon: "",
      achievements: [
        achievement(1, "Landfall", "Complete the first mission on Normal or harder.", 10, art("bow"), {
          unlocked: true,
          time: day("2007-09-25T23:10:00"),
          online: true
        }),
        achievement(2, "Lone Wolf", "Finish a campaign mission alone on Legendary.", 25, art("ancientwarrior"))
      ]
    },
    // Played, but with no achievements: not offered.
    { id: "4D5307D3", name: "Kinect Hub", icon: "", achievements: [] }
  ]
};

function mockEditor(state: NativeState, xuid: string, titleId: string): AchievementEditor {
  const profile = state.profiles.find((p) => p.xuid === xuid);
  const signedIn = !!profile && profile.slot >= 0;
  const games = signedIn ? mockGames[xuid] ?? [] : [];
  const game = games.find((g) => g.id === titleId);
  return {
    xuid,
    signedIn,
    editable: signedIn && !state.titleOpen,
    titles: games.map((g) => ({
      id: g.id,
      name: g.name,
      icon: g.icon,
      unlocked: g.achievements.filter((a) => a.unlocked).length,
      total: g.achievements.length,
      score: g.achievements.reduce((sum, a) => sum + (a.unlocked ? a.gamerscore : 0), 0),
      maxScore: g.achievements.reduce((sum, a) => sum + a.gamerscore, 0)
    })),
    title: game ? { id: game.id, name: game.name, achievements: game.achievements.map((a) => ({ ...a })) } : null
  };
}

// --- Manage Content's stand-in ----------------------------------------------------
// A few games' packages, kept here so deletes last for the session: two
// named games, one no one could name, and a pack that belongs to a profile.

const ALL = "0000000000000000";
const item = (
  titleId: string,
  type: number,
  fileName: string,
  name: string,
  size: number,
  extra: Partial<InstalledContentGame["items"][number]> = {}
): InstalledContentGame["items"][number] => ({
  key: `${extra.xuid ?? ALL}/${titleId}/${type.toString(16).toUpperCase().padStart(8, "0")}/${fileName}`,
  name,
  fileName,
  type,
  xuid: ALL,
  size,
  files: 3,
  description: "",
  publisher: "",
  license: 0x1,
  icon: "",
  ...extra
});

let mockContent: InstalledContentGame[] = [
  {
    id: "415608C3",
    name: "Call of Duty: Black Ops II",
    icon: "/macxenos-icon-dark.webp",
    items: [
      item("415608C3", 0x2, "0D8F96E8C6B3D7E4F1A2", "Revolution", 1_480_000_000, {
        description: "Four new multiplayer maps, a new Zombies map and the Peacekeeper SMG.",
        publisher: "Activision",
        license: 0x508,
        icon: "/gamer-pictures/bullet.png",
        files: 42
      }),
      item("415608C3", 0x2, "0D8F96E8C6B3D7E4F1A3", "Uprising", 1_620_000_000, { files: 38 }),
      item("415608C3", 0xb0000, "TU_16L61V6_0000014000000.00000.00", "Title Update 18", 88_400_000, { files: 1 })
    ]
  },
  {
    id: "4D5307E6",
    name: "Halo 3",
    icon: "",
    items: [
      item("4D5307E6", 0x2, "8F0C4E2A1B5D6C7E9F00", "Mythic Map Pack", 412_000_000, {
        xuid: "E030000012345678",
        key: "E030000012345678/4D5307E6/00000002/8F0C4E2A1B5D6C7E9F00",
        publisher: "Microsoft Game Studios",
        license: 0xffffffff,
        icon: "/gamer-pictures/ancientwarrior.png"
      })
    ]
  },
  {
    id: "584109C2",
    name: "",
    icon: "",
    items: [item("584109C2", 0x9000, "AVATAR01", "Retro Helmet", 524_288, { files: 2, license: null })]
  }
];

// Game patches: what each game's file says, its patch files and its setting.
const mockFileInfo = (path: string): { titleId: string; info: GameFileInfo } => {
  const base: GameFileInfo = {
    read: true,
    format: "disc",
    contentType: 0,
    mediaId: "2E8C1B6A",
    version: 0x20005000,
    baseVersion: 0x20000000,
    disc: 1,
    discs: 1,
    region: 0xffffffff,
    size: 7_838_695_424
  };
  if (path.includes("LEGO")) return { titleId: "", info: { ...base, read: false, format: "unknown", region: null, size: 0 } };
  if (path.includes("Viva")) return { titleId: "4D5307D3", info: { ...base, region: 0x00ff00ff, mediaId: "5A9F0C11" } };
  if (path.includes("Red Dead")) return { titleId: "", info: { ...base, disc: 1, discs: 2, region: 0x000000ff } };
  return { titleId: "", info: base };
};

const MODULES: Record<string, { name: string; hash: string }[]> = {
  "534507F6": [{ name: "default.xex", hash: "8D3E2F1A5B6C7D90" }],
  "4D5307E6": [
    { name: "default.xex", hash: "1A2B3C4D5E6F7081" },
    { name: "mainmenu.xex", hash: "9F8E7D6C5B4A3921" }
  ]
};

const patchFile = (file: string, titleName: string, hashes: string[], patches: GamePatchFile["patches"], builtIn = false): GamePatchFile => ({
  file,
  builtIn,
  titleName,
  hashes,
  mediaIds: [],
  fits: [],
  error: "",
  patches
});

let mockPatchFiles: Record<string, GamePatchFile[]> = {
  "534507F6": [
    patchFile("534507F6 - Sonic Generations.patch.toml", "Sonic Generations", ["8D3E2F1A5B6C7D90"], [
      { name: "Unlock FPS", desc: "Removes the 30 fps cap.\nNeeds vsync off.", author: "Someone", enabled: false },
      { name: "Disable motion blur", desc: "", author: "Another", enabled: true },
      { name: "Skip intro videos", desc: "Goes straight to the title screen.", author: "Someone", enabled: false }
    ])
  ],
  "4D5307E6": [
    patchFile("4D5307E6 - Halo 3.patch.toml", "Halo 3", ["1A2B3C4D5E6F7081"], [
      { name: "60 FPS", desc: "Doubles the frame rate.", author: "macXenos", enabled: false }
    ], true),
    patchFile("4D5307E6 - Halo 3 (TU0).patch.toml", "Halo 3", ["0000111122223333"], [
      { name: "Widescreen fix", desc: "", author: "Someone", enabled: false }
    ])
  ]
};
const mockPatchSettings: Record<string, GamePatchSetting> = {};

const withFits = (titleId: string) =>
  (mockPatchFiles[titleId] ?? []).map((file) => ({
    ...file,
    fits: (MODULES[titleId] ?? []).filter((m) => file.hashes.includes(m.hash)).map((m) => m.name)
  }));

const TITLE_UPDATES: Record<string, number> = { "4D5307E6": 0x20000300 };

function mockDetails(state: NativeState, path: string, titleId: string): GameDetails {
  const read = mockFileInfo(path);
  const id = titleId || read.titleId;
  const files = mockPatchFiles[id] ?? [];
  return {
    path,
    titleId: id,
    running: false,
    content: mockContent.find((game) => game.id === id)?.items.length ?? 0,
    titleUpdate: TITLE_UPDATES[id] ?? null,
    info: read.info,
    patches: id
      ? {
          setting: mockPatchSettings[id] ?? "default",
          global: Boolean(state.cvars.apply_patches?.value ?? true),
          files: files.length,
          total: files.reduce((sum, f) => sum + f.patches.length, 0),
          enabled: files.reduce((sum, f) => sum + f.patches.filter((p) => p.enabled).length, 0)
        }
      : null
  };
}

function mockGamePatches(state: NativeState, titleId: string, name: string, created = "") {
  return {
    titleId,
    name,
    setting: mockPatchSettings[titleId] ?? "default",
    global: Boolean(state.cvars.apply_patches?.value ?? true),
    running: false,
    folder: "/Users/you/Library/Application Support/macXenos/patches",
    created,
    error: state.gamePatches?.error ?? { serial: 0, text: "" },
    modules: MODULES[titleId] ?? [],
    files: withFits(titleId)
  };
}

// Both the open sub-blade and the hovered game, after a change.
function refreshPatches(state: NativeState): NativeState {
  const details = state.gameDetails;
  const patches = state.gamePatches;
  return {
    ...state,
    gameDetails: details ? mockDetails(state, details.path, details.titleId) : null,
    gamePatches: patches ? { ...mockGamePatches(state, patches.titleId, patches.name, patches.created), error: patches.error } : null
  };
}

const mockInstalledContent = (state: NativeState) => ({
  editable: !state.titleOpen,
  games: mockContent.map((game) => ({ ...game, items: [...game.items] }))
});

export function mockApply(state: NativeState, message: NativeMessage): NativeState {
  switch (message.op) {
    case "profilePicture":
      return {
        ...state,
        profiles: state.profiles.map((p) => (p.xuid === message.xuid ? { ...p, picture: message.picture } : p))
      };
    case "gamerPicturesDelete":
      return { ...state, gamerPictures: { ...state.gamerPictures, status: "missing", pictures: 0, titles: 0, bytes: 0 } };
    case "gamerPicturesReveal":
      return state;
    case "gamerPicturesDownload":
      return { ...state, gamerPictures: { ...state.gamerPictures, status: "downloading", received: 41_000_000 } };
    case "gameFolderAdd":
      return { ...state, gameFolders: { ...state.gameFolders, folders: [...state.gameFolders.folders, "/Volumes/Games"] } };
    case "pickFolder": {
      const cvar = state.cvars[message.name];
      if (!cvar) return state;
      return { ...state, cvars: { ...state.cvars, [message.name]: { ...cvar, value: "/Volumes/Games/Chosen", changed: true } } };
    }
    case "gameFolderRemove":
      return {
        ...state,
        gameFolders: { ...state.gameFolders, folders: state.gameFolders.folders.filter((f) => f !== message.path) }
      };
    case "updateOffer":
      return {
        ...state,
        updater: { ...state.updater, asked: true },
        cvars: state.cvars.check_for_updates
          ? {
              ...state.cvars,
              check_for_updates: { ...state.cvars.check_for_updates, value: message.schedule }
            }
          : state.cvars
      };
    case "dashSounds":
      return {
        ...state,
        dashSounds: {
          ...state.dashSounds,
          asked: true,
          status: message.action === "download" ? "ready" : state.dashSounds.status
        }
      };
    case "set": {
      const cvar = state.cvars[message.name];
      if (!cvar) return state;
      const next = { ...state, cvars: { ...state.cvars, [message.name]: { ...cvar, value: message.value, changed: true } } };
      if (message.name === "gpu") {
        const v = String(message.value);
        next.selectedRenderer = v === "vulkan" ? "vulkan" : "metal";
      }
      return next;
    }
    case "reset": {
      const cvar = state.cvars[message.name];
      if (!cvar) return state;
      return { ...state, cvars: { ...state.cvars, [message.name]: { ...cvar, value: cvar.defaultValue, changed: true } } };
    }
    case "resetAll": {
      const cvars = { ...state.cvars };
      for (const [name, cvar] of Object.entries(cvars)) {
        if (keptByResetAll(cvar)) continue;
        if (cvar.value !== cvar.defaultValue) cvars[name as CvarName] = { ...cvar, value: cvar.defaultValue, changed: true };
      }
      return { ...state, cvars };
    }
    case "console":
      return {
        ...state,
        console: {
          ...state.console,
          fields: state.console.fields.map((f) => (f.id === message.id ? { ...f, value: message.value } : f))
        }
      };
    case "achievementsOpen":
      return { ...state, achievementEditor: mockEditor(state, message.xuid, "") };
    case "achievementsClose":
      return { ...state, achievementEditor: null };
    case "achievementsTitle": {
      const editor = state.achievementEditor;
      return editor ? { ...state, achievementEditor: mockEditor(state, editor.xuid, message.titleId) } : state;
    }
    case "achievementsSet": {
      const editor = state.achievementEditor;
      const game = (mockGames[message.xuid] ?? []).find((g) => g.id === message.titleId);
      if (!editor || !editor.editable || !game) return state;
      const time = message.time ?? Date.now();
      game.achievements = game.achievements.map((a) =>
        !message.ids.includes(a.id)
          ? a
          : message.unlocked
            ? { ...a, unlocked: true, time }
            : { ...a, unlocked: false, online: false, time: 0 }
      );
      return { ...state, achievementEditor: mockEditor(state, editor.xuid, editor.title?.id ?? "") };
    }
    case "gameDetails":
      return { ...state, gameDetails: message.path ? mockDetails(state, message.path, message.titleId) : null };
    case "gamePatchSetting":
      if (message.setting === "default") delete mockPatchSettings[message.titleId];
      else mockPatchSettings[message.titleId] = message.setting;
      return refreshPatches(state);
    case "patchesOpen": {
      let created = "";
      if (!mockPatchFiles[message.titleId]?.length) {
        created = `${message.titleId} - ${message.name.replace(/[/\\:*?"<>|]/g, "")}.patch.toml`;
        const hashes = (MODULES[message.titleId] ?? []).map((m) => m.hash);
        mockPatchFiles = { ...mockPatchFiles, [message.titleId]: [patchFile(created, message.name, hashes, [])] };
      }
      return { ...state, gamePatches: mockGamePatches(state, message.titleId, message.name, created) };
    }
    case "patchesClose":
      return { ...state, gamePatches: null };
    case "patchSet":
    case "patchesEdit": {
      const titleId = state.gamePatches?.titleId ?? "";
      mockPatchFiles = {
        ...mockPatchFiles,
        [titleId]: (mockPatchFiles[titleId] ?? []).map((file) =>
          file.file !== message.file
            ? file
            : {
                ...file,
                builtIn: false,
                patches:
                  message.op === "patchSet"
                    ? file.patches.map((p, i) => (i === message.index ? { ...p, enabled: message.enabled } : p))
                    : file.patches
              }
        )
      };
      return refreshPatches(state);
    }
    case "patchesReveal":
      return state;
    case "contentOpen":
      return { ...state, installedContent: mockInstalledContent(state) };
    case "contentClose":
      return { ...state, installedContent: null };
    case "contentReveal":
      return state;
    case "contentDelete":
      if (state.titleOpen) return state;
      mockContent = mockContent
        .map((game) => ({ ...game, items: game.items.filter((i) => i.key !== message.key) }))
        .filter((game) => game.items.length);
      return refreshPatches({ ...state, installedContent: mockInstalledContent(state) });
    case "profileSignIn":
      return {
        ...state,
        profiles: state.profiles.map((p) =>
          p.xuid === message.xuid ? { ...p, slot: message.slot } : p.slot === message.slot ? { ...p, slot: -1 } : p
        )
      };
    case "profileSignOut":
      return { ...state, profiles: state.profiles.map((p) => (p.xuid === message.xuid ? { ...p, slot: -1 } : p)) };
    case "profileRename":
      return {
        ...state,
        profiles: state.profiles.map((p) => (p.xuid === message.xuid ? { ...p, gamertag: message.gamertag } : p))
      };
    case "profileDelete":
      return { ...state, profiles: state.profiles.filter((p) => p.xuid !== message.xuid) };
    case "profileCreate":
      return {
        ...state,
        profiles: [
          ...state.profiles,
          { xuid: `E0300000${Date.now().toString(16).slice(-8).toUpperCase()}`, gamertag: message.gamertag, slot: -1, picture: "" }
        ]
      };
    case "hotkey":
      return { ...state, hotkeys: state.hotkeys.map((h) => (h.id === message.id ? { ...h, enabled: message.enabled } : h)) };
    case "rebind":
      return { ...state, rebind: { ...state.rebind, capturing: message.output } };
    case "rebindCancel":
      return { ...state, rebind: { ...state.rebind, capturing: "" } };
    case "action":
      if (message.id === "timeScalar" && typeof message.value === "number") {
        return { ...state, timeScalar: message.value };
      }
      return state;
    default:
      return state;
  }
}

/** A few entries for the Acknowledgements sub-blade on the dev server, which
    has no collected acknowledgements.json. */
export const mockAcknowledgements = [
  {
    name: "Xenia",
    license: "BSD-3-Clause",
    url: "https://github.com/xenia-canary/xenia-canary",
    note: "macXenos is a macOS port of Xenia Canary.",
    text: "Copyright (c) 2015, Ben Vanik.\nAll rights reserved.\n\nRedistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:\n\n* Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer."
  },
  {
    name: "SDL2",
    license: "Zlib",
    url: "https://www.libsdl.org",
    note: "",
    text: "Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>\n\nThis software is provided 'as-is', without any express or implied warranty."
  },
  {
    name: "Sparkle",
    license: "MIT",
    url: "https://sparkle-project.org",
    note: "",
    text: "Copyright (c) 2006-2013 Andy Matuschak.\n\nPermission is hereby granted, free of charge, to any person obtaining a copy of this software."
  }
];
