import type { BladeDef } from "../ui/blade";
import type { MenuItem } from "../ui/blade-menu";
import { AppIcon } from "../ui/app-icon";
import { openAllGames, sorted, titleOf } from "../ui/all-games";
import { formatBytes, openManageContent } from "../ui/manage-content";
import { openFolderEditor } from "../ui/folder-editor";
import { openGamePatches } from "../ui/game-patches";
import type { GameListPref } from "../ui/preferences";
import { ScanProgress } from "../ui/scan-progress";
import { showToast } from "../ui/toast";
import {
  send,
  useNative,
  type GameDetails,
  type GamePatchSetting,
  type NativeState,
  type RecentTitle
} from "../native";
import { Aside, PaneAction } from "./parts";
import { formatDate, formatList, formatNumber, t, type MessageKey } from "../i18n";

/* ==========================================================================
   Home: the dashboard you land on, as the console's own was. What is
   playing, the games you played last, the way to start another, and (as
   Dashboard › Game list chooses) every game. Rows here do something when
   chosen (A), rather than opening options.
   ========================================================================== */

export function whenPlayed(seconds: number): string {
  if (!seconds) return "";
  const then = new Date(seconds * 1000);
  const days = Math.floor((Date.now() - then.getTime()) / 86_400_000);
  if (days <= 0) return t("played.today");
  if (days === 1) return t("played.yesterday");
  if (days < 7) return t("played.daysAgo", { days });
  const date = formatDate(then, { month: "long", day: "numeric", year: "numeric" });
  return t("played.on", { date });
}

/** A game's own icon, as a lit tile where the app icon otherwise stands. */
function GameArt({ icon, name }: { icon: string; name: string }) {
  return (
    <div className="game-art relative grid aspect-square w-[min(17dvh,170px)] place-items-center overflow-hidden rounded-[14%]">
      <img className="h-full w-full object-cover" src={icon} alt={t("home.gameIcon", { name })} />
      <span className="game-art-gloss pointer-events-none absolute inset-0" aria-hidden="true" />
    </div>
  );
}

/** "2 folders", or that there are none yet. */
function GameFoldersValue() {
  const { gameFolders } = useNative();
  const count = gameFolders.folders.length;
  if (gameFolders.scanning) {
    const { checked, total } = gameFolders;
    return (
      <>
        {total
          ? t("home.gameFolders.scanningPercent", { percent: Math.round((Math.min(checked, total) / total) * 100) })
          : t("home.gameFolders.scanning")}
      </>
    );
  }
  return <>{count === 0 ? t("home.gameFolders.none") : t("home.gameFolders.count", { count })}</>;
}

/** The folders All Games looks in, and the two things to do with them:
    change the list (on its own sub-blade) or look through them again. */
function GameFoldersPane() {
  const { gameFolders, allGames } = useNative();
  const { folders, scanning } = gameFolders;
  return (
    <>
      <p className="m-0">{t("home.gameFolders.detail")}</p>
      {folders.length ? (
        <ul className="game-folder-list m-0 grid list-none gap-[0.2em] p-0">
          {folders.map((folder) => (
            <li key={folder} className="menu-spec text-[0.8em] [overflow-wrap:anywhere]">
              {folder}
            </li>
          ))}
        </ul>
      ) : (
        <Aside>{t("home.gameFolders.empty")}</Aside>
      )}
      {/* Side by side: → steps from one to the other, as ↓ does. */}
      <div className="flex flex-wrap gap-x-[0.6em]">
        <PaneAction onSelect={openFolderEditor}>{t("home.gameFolders.edit")}</PaneAction>
        <PaneAction disabled={!folders.length || scanning} onSelect={() => send({ op: "gameFoldersRescan" })}>
          {t("home.gameFolders.refresh")}
        </PaneAction>
      </div>
      {scanning ? (
        <ScanProgress />
      ) : folders.length ? (
        <Aside>{t("home.gameFolders.games", { count: allGames.length })}</Aside>
      ) : null}
    </>
  );
}

function fileName(path: string): string {
  return path.split("/").pop() ?? path;
}

/* --- A game's details and patches ------------------------------------------ */

const hex8 = (value: number) => (value >>> 0).toString(16).toUpperCase().padStart(8, "0");

/** "NTSC-U/PAL", or "World" for a game that plays in every region. The
    regions' names are the same in every language. */
export function regionText(mask: number): string {
  const regions = mask >>> 0;
  if (regions === 0xffffffff) return t("region.world");
  const names: string[] = [];
  if (regions & 0xff) names.push("NTSC-U");
  if (regions & 0xff00) names.push("NTSC-J");
  if (regions & 0xff0000) names.push("PAL");
  return names.length ? names.join("/") : t("region.other", { mask: hex8(regions) });
}

/** xex2_version: major.minor.build.qfe. */
export function versionText(version: number): string {
  const v = version >>> 0;
  return `${v >>> 28}.${(v >>> 24) & 0xf}.${(v >>> 8) & 0xffff}.${v & 0xff}`;
}

// The game whose details the app was last asked for, so the cursor resting
// on it (and every new state) asks once.
let detailsAsked = "";
function askDetails(title: RecentTitle) {
  const key = `${title.path}\n${title.titleId ?? ""}`;
  if (key === detailsAsked) return;
  detailsAsked = key;
  send({ op: "gameDetails", path: title.path, titleId: title.titleId ?? "" });
}

const PATCH_SETTINGS: { value: GamePatchSetting; label: MessageKey }[] = [
  { value: "default", label: "home.patches.default" },
  { value: "on", label: "home.patches.on" },
  { value: "off", label: "home.patches.off" }
];

/** Game patches for one game: its own choice over Apply game patches, how
    many it has, and the way to them. */
function GamePatchesBlock({ title, details }: { title: RecentTitle; details: GameDetails | null }) {
  if (!details) return null;
  const titleId = details.titleId || title.titleId || "";
  const patches = details.patches;
  const name = title.name || fileName(title.path);
  // No title ID: said once the file has been read and gave none.
  if (!titleId || !patches) return details.info ? <Aside>{t("home.patches.noTitleId")}</Aside> : null;
  const choose = (value: GamePatchSetting, label: string) => {
    if (value === patches.setting) return;
    send({ op: "gamePatchSetting", titleId, setting: value });
    showToast(t("toast.preferenceSaved"), t("settings.savedValue", { name: t("home.patches"), value: label, later: "" }));
  };
  return (
    <>
      <p className="pane-subheading m-0">{t("home.patches")}</p>
      <div role="radiogroup" aria-label={t("home.patches")} className="flex flex-wrap gap-[0.5em]">
        {PATCH_SETTINGS.map((option) => (
          <button
            key={option.value}
            type="button"
            role="radio"
            aria-checked={patches.setting === option.value}
            className="pref-option rounded-row inline-flex min-h-[2.2em] cursor-pointer items-center whitespace-nowrap px-[0.85em]"
            onClick={() => choose(option.value, t(option.label))}
          >
            {t(option.label)}
          </button>
        ))}
      </div>
      <Aside>
        {t("home.patches.global", { value: t(patches.global ? "home.patches.on" : "home.patches.off") })}
      </Aside>
      <Aside>
        {patches.files
          ? t("home.patches.summary", { total: patches.total, enabled: patches.enabled })
          : t("home.patches.noFile")}
      </Aside>
      <PaneAction onSelect={() => openGamePatches(titleId, name)}>{t("home.patches.open")}</PaneAction>
    </>
  );
}

/** How much is installed for one game, and the way to it in Manage
    Content (when there is any). */
function InstalledContentBlock({ title, details }: { title: RecentTitle; details: GameDetails | null }) {
  const titleId = details?.titleId || title.titleId || "";
  if (!details || !titleId) return null;
  return (
    <>
      <p className="pane-subheading m-0">{t("content.title")}</p>
      <Aside>{details.content ? t("home.content.count", { count: details.content }) : t("home.content.none")}</Aside>
      <PaneAction disabled={!details.content} onSelect={() => openManageContent(titleId)}>
        {t("home.manageContent")}
      </PaneAction>
    </>
  );
}

/** What a game's file says of it, its patches and its content, and at the
    foot where the file is. */
function GamePane({ title }: { title: RecentTitle }) {
  const { gameDetails, titleOpen } = useNative();
  const details = gameDetails?.path === title.path ? gameDetails : null;
  const info = details?.info ?? null;
  const titleId = details?.titleId || title.titleId || "";
  // Two groups, a blank line between: what the game is (version, region,
  // progress), then how it's identified and stored.
  const about: [string, string][] = [];
  const ids: [string, string][] = [];
  if (info?.read && (info.version || details?.titleUpdate != null)) {
    const update =
      details?.titleUpdate != null ? t("home.game.titleUpdate", { version: versionText(details.titleUpdate) }) : "";
    about.push([t("home.game.version"), [info.version ? versionText(info.version) : "", update].filter(Boolean).join(" ")]);
  }
  if (info?.read && info.region !== null) about.push([t("home.game.region"), regionText(info.region)]);
  if (title.achievements) {
    const { unlocked, total } = title.achievements;
    about.push([t("home.game.achievements"), `${formatNumber(unlocked)}/${formatNumber(total)}`]);
  }
  if (titleId) ids.push([t("home.game.titleId"), titleId]);
  if (info?.read) {
    if (info.mediaId) ids.push([t("home.game.mediaId"), info.mediaId]);
    if (info.discs > 1) ids.push([t("home.game.disc"), t("home.game.discOf", { disc: info.disc, discs: info.discs })]);
    if (info.size) ids.push([t("home.game.size"), formatBytes(info.size)]);
  }
  const fact = ([label, value]: [string, string]) => (
    <div key={label} className="contents">
      <dt>{label}</dt>
      <dd className="m-0">{value}</dd>
    </div>
  );
  return (
    <>
      <p>{title.lastPlayed ? whenPlayed(title.lastPlayed) : t("played.never")}</p>
      {about.length || ids.length ? (
        // One list, so both groups' values line up.
        <dl className="content-facts game-facts m-0 grid">
          {about.map(fact)}
          {about.length && ids.length ? <div className="col-span-2 h-[0.6em]" aria-hidden="true" /> : null}
          {ids.map(fact)}
        </dl>
      ) : null}
      {!info ? (
        <Aside>{t("home.game.reading")}</Aside>
      ) : !info.read ? (
        <Aside>{t("home.game.unreadable")}</Aside>
      ) : null}
      <GamePatchesBlock title={title} details={details} />
      <InstalledContentBlock title={title} details={details} />
      <p className="pane-subheading m-0">{t("home.game.path")}</p>
      <p className="menu-spec m-0 text-[0.78em] [overflow-wrap:anywhere]">{title.path}</p>
      {/* Choosing it quits the game that's running: said while one is. */}
      {titleOpen ? <Aside>{t("home.recent.switch")}</Aside> : null}
    </>
  );
}

/** A game's row: its icon and name, and its details in the pane. A plays
    it; X opens its options. */
function gameRow(id: string, title: RecentTitle, label: string, section?: string): MenuItem {
  return {
    id,
    section,
    label,
    glyph: "disc",
    image: title.icon || undefined,
    feature: title.icon ? <GameArt icon={title.icon} name={label} /> : undefined,
    heading: label,
    detail: <GamePane title={title} />,
    onSelect: () => send({ op: "launch", path: title.path }),
    onFocus: () => askDetails(title),
    paneOptions: t("legend.gameOptions")
  };
}

/** How many recent games Home shows: the one played last, above the list of
    every game, or eight when the games are on the game library's own blade. */
const RECENT_GAMES: Record<GameListPref, number> = { home: 1, blade: 8 };

/** "Guide on a controller, F6 or ⌘," — how to bring the dashboard back. */
export function dashboardShortcuts(state: NativeState): string {
  const ways: string[] = [];
  const button = String(state.cvars.preferences_button?.value ?? "guide");
  if (button === "guide") ways.push(t("shortcuts.guide"));
  else if (button === "back_start") ways.push(t("shortcuts.backStart"));
  const key = String(state.cvars.preferences_key?.value ?? "F6");
  if (key && key !== "none") ways.push(key);
  ways.push("⌘,");
  return formatList(ways, "disjunction");
}

export function home(state: NativeState, gameList: GameListPref): BladeDef {
  const menu: MenuItem[] = [];
  // Every game listed on Home (Dashboard › Game list); otherwise the games
  // are on the library's blade, and Home is as it always was.
  const listed = gameList === "home";

  if (state.titleOpen) {
    menu.push(
      {
        id: "resume",
        section: t("home.nowPlaying"),
        label: state.titleName ? t("home.resume", { title: state.titleName }) : t("home.resume.untitled"),
        glyph: "play",
        heading: state.titleName || t("home.nowPlaying"),
        detail: <p>{t("home.resume.detail")}</p>,
        onSelect: () => send({ op: "close" })
      },
      {
        id: "restart",
        label: t("home.restart"),
        glyph: "branch",
        heading: t("home.restart"),
        detail: (
          <>
            <p>{t("home.restart.detail")}</p>
            <Aside>{t("home.unsavedLost")}</Aside>
          </>
        ),
        onSelect: () => send({ op: "action", id: "relaunch" })
      },
      {
        id: "quit",
        label: t("home.quit"),
        glyph: "console",
        heading: t("home.quit"),
        detail: (
          <>
            <p>{t("home.quit.detail")}</p>
            <Aside>{t("home.unsavedLost")}</Aside>
          </>
        ),
        onSelect: () => send({ op: "stopGame" })
      }
    );
  }

  // The game played last, or the recent ones on the library's blade. While
  // a game runs, Now playing stands where Last played would, and that game
  // is the one played last: it comes back once the game is quit.
  if (!(listed && state.titleOpen)) {
    state.recentTitles.slice(0, RECENT_GAMES[gameList]).forEach((title, index) => {
      const section = index === 0 ? t(listed ? "home.lastPlayed" : "home.recentGames") : undefined;
      menu.push(gameRow(`recent-${index}`, title, title.name || fileName(title.path), section));
    });
  }

  // The rows under More, as they always were with the library blade. With
  // every game listed on Home, they go under Manage instead, Open a game has
  // a disc, and installing and managing content share one row.
  const rows: MenuItem[] = [];
  // The way into the game library, when the games are kept there.
  if (!listed) {
    rows.push({
      id: "all-games",
      label: t("home.allGames"),
      glyph: "blocks",
      value: state.allGames.length ? <>{state.allGames.length}</> : undefined,
      heading: t("home.allGames"),
      detail: (
        <>
          <p>{t("home.allGames.detail")}</p>
          {state.gameFolders.folders.length ? (
            <Aside>{t("home.allGames.sortHint")}</Aside>
          ) : (
            <Aside>{t("home.allGames.addHint")}</Aside>
          )}
        </>
      ),
      onSelect: openAllGames
    });
  }

  rows.push(
    {
      id: "open",
      label: t("home.open"),
      glyph: listed ? "disc" : "folder",
      heading: t("home.open"),
      detail: (
        <>
          <p>{t("home.open.detail")}</p>
          <Aside>{t("home.open.hint")}</Aside>
        </>
      ),
      onSelect: () => send({ op: "openGame" })
    },
    {
      id: "game-folders",
      label: t("home.gameFolders"),
      glyph: "folder",
      value: <GameFoldersValue />,
      heading: t("home.gameFolders"),
      detail: <GameFoldersPane />
    }
  );
  if (listed) {
    rows.push({
      id: "installed-content",
      label: t("content.title"),
      glyph: "layers",
      heading: t("content.title"),
      detail: (
        <>
          <p className="m-0">{t("home.install.detail")}</p>
          {/* Side by side, as in Game folders: → steps from one to the
              other, as ↓ does. */}
          <div className="flex flex-wrap gap-x-[0.6em]">
            <PaneAction onSelect={() => send({ op: "installContent" })}>{t("home.install")}</PaneAction>
            {/* "Manage": short, so both fit on one line in most languages. */}
            <PaneAction onSelect={openManageContent}>{t("home.manageContent.short")}</PaneAction>
          </div>
        </>
      )
    });
  } else {
    rows.push(
      {
        id: "install",
        label: t("home.install"),
        glyph: "layers",
        heading: t("home.install"),
        detail: <p>{t("home.install.detail")}</p>,
        onSelect: () => send({ op: "installContent" })
      },
      {
        id: "manage-content",
        label: t("home.manageContent"),
        glyph: "blocks",
        heading: t("home.manageContent"),
        detail: <p>{t("home.manageContent.detail")}</p>,
        onSelect: openManageContent
      }
    );
  }
  menu.push({ ...rows[0], section: t(listed ? "home.manage" : "home.more") }, ...rows.slice(1));

  // Every game, A to Z, the recent ones too, under everything else, and how
  // many there are.
  if (listed) {
    const heading = t("home.allGames.count", { count: state.allGames.length });
    sorted(state.allGames, "alpha").forEach((game, index) => {
      menu.push(gameRow(`game-${index}`, game, titleOf(game), index === 0 ? heading : undefined));
    });
  }

  return {
    id: "home",
    label: t("home.tab"),
    title: "macXenos",
    tone: "green",
    feature: (
      <div className="grid justify-items-center gap-[0.4em]">
        <AppIcon />
        <p className="menu-spec m-0 text-[0.85em]">
          {t("home.version", { version: state.appVersion || t("home.developmentBuild") })}
        </p>
      </div>
    ),
    menu
  };
}
