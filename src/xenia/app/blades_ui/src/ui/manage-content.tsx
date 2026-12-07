import { useEffect, useRef, useState } from "react";
import { send, useNative, type InstalledContent, type InstalledContentItem } from "../native";
import type { BladeTone } from "./blade";
import { Glyph } from "./glyph";
import { playSound } from "./sound";
import { openSubBlade, SubBlade, useSubBladeOpen } from "./sub-blade";
import { showToast } from "./toast";
import { formatNumber, t, type MessageKey } from "../i18n";

/**
 * Manage Content: what is installed in the content folder (downloadable
 * content, title updates and the rest Install Content puts there), on a
 * sub-blade from the left, in two levels: the games it belongs to, named
 * ones A to Z, then a game's packages, each with its license mask. A shows the highlighted package in
 * Finder; X deletes it (pressed twice); B goes back a level. Deleting waits
 * until no game runs: a game may have the package open.
 *
 * Opened from a recent game on Home, it starts at that game's packages, and
 * B from there goes back to Home.
 */

// The game Manage Content opens on; "" for the list of games.
let openFor = "";

export function openManageContent(titleId = "") {
  openFor = titleId;
  send({ op: "contentOpen" });
  openSubBlade("manage-content");
}

const ALL_PROFILES = "0000000000000000";

/** XContent types by name; the rest are "other". */
const TYPE_LABEL: Record<number, MessageKey> = {
  0x2: "content.type.download",
  0x3: "content.type.publisher",
  0x4000: "content.type.installedGame",
  0x7000: "content.type.gamesOnDemand",
  0x9000: "content.type.avatarItem",
  0x20000: "content.type.gamerPicture",
  0x30000: "content.type.theme",
  0x40000: "content.type.cache",
  0x80000: "content.type.demo",
  0x90000: "content.type.video",
  0xb0000: "content.type.titleUpdate",
  0xc0000: "content.type.video",
  0xd0000: "content.type.arcade",
  0x100000: "content.type.video",
  0x200000: "content.type.video",
  0x300000: "content.type.video",
  0x400000: "content.type.video",
  0x500000: "content.type.video",
  0x600000: "content.type.video"
};

const hex8 = (value: number) => value.toString(16).toUpperCase().padStart(8, "0");

/** A license mask as the header has it: 0x1, 0x508, 0xFFFFFFFF. */
export const licenseHex = (mask: number) => `0x${(mask >>> 0).toString(16).toUpperCase()}`;

export function contentType(type: number): string {
  const key = TYPE_LABEL[type];
  return key ? t(key) : t("content.type.other", { type: hex8(type) });
}

/** 1.2 GB, 340 MB, 12 KB, in the dashboard's language. */
export function formatBytes(bytes: number): string {
  const units = ["byte", "kilobyte", "megabyte", "gigabyte", "terabyte"] as const;
  let value = bytes;
  let unit = 0;
  while (value >= 1000 && unit < units.length - 1) {
    value /= 1000;
    unit++;
  }
  return formatNumber(value, {
    style: "unit",
    unit: units[unit],
    unitDisplay: unit === 0 ? "long" : "short",
    maximumFractionDigits: unit < 2 ? 0 : 1
  });
}

const gameName = (game: { id: string; name: string }) => game.name || t("content.game.unknown", { id: game.id });
const itemName = (item: InstalledContentItem) => item.name || item.fileName;

/** A package's picture: its own, else its game's, else a plain tile. */
function ContentArt({ item, gameIcon, large = false }: { item?: InstalledContentItem; gameIcon: string; large?: boolean }) {
  const src = item?.icon || gameIcon;
  const className = `achievement-art relative inline-grid shrink-0${large ? " achievement-art--large" : ""}`;
  if (!src) {
    return (
      <span className={`${className} achievement-art--none`} aria-hidden="true">
        <Glyph name="layers" />
      </span>
    );
  }
  return (
    <span className={className} aria-hidden="true">
      <img className="achievement-image" src={src} alt="" loading="lazy" />
    </span>
  );
}

/** The highlighted package in full, beside the list. */
function ContentCard({
  item,
  gameIcon,
  profileName
}: {
  item: InstalledContentItem;
  gameIcon: string;
  profileName: (xuid: string) => string;
}) {
  const facts: [string, string][] = [
    [t("content.facts.type"), contentType(item.type)],
    [t("content.facts.size"), `${formatBytes(item.size)} · ${t("content.facts.files", { count: item.files })}`],
    [t("content.facts.titleId"), item.key.split("/")[1] ?? ""],
    [t("content.facts.contentId"), item.fileName],
    [t("content.facts.license"), item.license === null ? t("content.facts.license.none") : licenseHex(item.license)],
    [t("content.facts.profile"), profileName(item.xuid)]
  ];
  if (item.publisher) facts.push([t("content.facts.publisher"), item.publisher]);
  return (
    <div className="achievement-card grid justify-items-start gap-[0.45em]">
      <ContentArt item={item} gameIcon={gameIcon} large />
      <span className="achievement-card-name">{itemName(item)}</span>
      {item.description ? <span className="achievement-card-text">{item.description}</span> : null}
      <dl className="content-facts m-0 grid w-full">
        {facts.map(([label, value]) => (
          <div key={label} className="contents">
            <dt>{label}</dt>
            <dd className="m-0">{value}</dd>
          </div>
        ))}
      </dl>
    </div>
  );
}

export function ManageContent({ tone }: { tone: BladeTone }) {
  const { installedContent, profiles } = useNative();
  const isOpen = useSubBladeOpen("manage-content");
  // Kept while the sub-blade slides away, after the app has let go of it.
  const last = useRef<InstalledContent | null>(null);
  if (installedContent) last.current = installedContent;
  const content = isOpen ? installedContent : last.current;

  const [openGame, setOpenGame] = useState("");
  // The game it was opened on, if any.
  const [cameFor, setCameFor] = useState("");
  const [lastGame, setLastGame] = useState(0);
  const [armed, setArmed] = useState("");
  // The highlighted row, for X.
  const [at, setAt] = useState(0);
  const wasOpen = useRef(false);

  // A fresh Manage Content starts at the games; closing lets the app forget
  // what it found.
  useEffect(() => {
    if (isOpen) {
      wasOpen.current = true;
      setOpenGame(openFor);
      setCameFor(openFor);
      setLastGame(0);
      setArmed("");
      return;
    }
    if (wasOpen.current) {
      wasOpen.current = false;
      send({ op: "contentClose" });
    }
  }, [isOpen]);

  // A delete that isn't confirmed lapses.
  useEffect(() => {
    if (!armed) return;
    const timer = window.setTimeout(() => setArmed(""), 5000);
    return () => window.clearTimeout(timer);
  }, [armed]);

  const games = content?.games ?? [];
  const game = openGame ? games.find((g) => g.id === openGame) : undefined;
  const editable = !!content?.editable;

  // Its last package deleted: back to the games.
  useEffect(() => {
    if (isOpen && openGame && content && !game) setOpenGame("");
  }, [isOpen, openGame, content, game]);

  const profileName = (xuid: string) =>
    xuid === ALL_PROFILES
      ? t("content.facts.profile.all")
      : (profiles.find((p) => p.xuid === xuid)?.gamertag ?? xuid);

  const deleteItem = (item: InstalledContentItem | undefined) => {
    if (!item) return;
    if (!editable) {
      playSound("bump");
      showToast(itemName(item), t("content.whilePlaying"), { sound: false });
      return;
    }
    if (armed !== item.key) {
      setArmed(item.key);
      playSound("toggle");
      return;
    }
    setArmed("");
    send({ op: "contentDelete", key: item.key });
    showToast(t("content.deleted"), itemName(item));
  };

  const count = game ? game.items.length : games.length;

  return (
    <SubBlade
      id="manage-content"
      side="left"
      tone={tone}
      title={game ? gameName(game) : t("content.title")}
      tabLabel={t("content.tab")}
      count={count}
      resetKey={openGame}
      resetFocus={game ? 0 : lastGame}
      onFocusChange={(index) => {
        setAt(index);
        setArmed("");
      }}
      onActivate={(index) => {
        if (!game) {
          const next = games[index];
          if (!next) return;
          setLastGame(index);
          setOpenGame(next.id);
          return;
        }
        const item = game.items[index];
        if (item) send({ op: "contentReveal", key: item.key });
      }}
      onX={() => {
        if (game) deleteItem(game.items[Math.min(at, game.items.length - 1)]);
      }}
      onBack={() => {
        setArmed("");
        // Opened on this game: back to Home.
        if (!game || game.id === cameFor) return false;
        setOpenGame("");
        return true;
      }}
      legend={(row) => {
        const item = game?.items[row];
        return {
          left:
            item && editable
              ? [
                  {
                    button: "x" as const,
                    label: armed === item.key ? t("content.delete.again") : t("content.delete"),
                    onClick: () => deleteItem(item)
                  }
                ]
              : [],
          right: [
            { button: "b" as const, label: t("legend.back") },
            ...(count ? [{ button: "a" as const, label: game ? t("content.reveal") : t("legend.select") }] : [])
          ]
        };
      }}
      empty={content ? t("content.empty") : undefined}
    >
      {(rowProps, focus) => {
        if (!game) {
          return games.length ? (
            <ul className="subblade-list m-0 grid list-none p-0" aria-label={t("content.title")}>
              {games.map((g, index) => (
                <li key={g.id} className="subblade-item">
                  <button type="button" {...rowProps(index)}>
                    <ContentArt gameIcon={g.icon} />
                    <span className="grid min-w-0">
                      <span className="subblade-name truncate">{gameName(g)}</span>
                      <span className="subblade-sub truncate">
                        {t("content.game.count", {
                          count: g.items.length,
                          size: formatBytes(g.items.reduce((sum, item) => sum + item.size, 0))
                        })}
                      </span>
                    </span>
                    <span />
                  </button>
                </li>
              ))}
            </ul>
          ) : null;
        }
        const focused = game.items[focus];
        return (
          <div className="grid grid-cols-1 items-start gap-x-[clamp(16px,2.6%,40px)] gap-y-[1em] min-[860px]:grid-cols-[minmax(0,1.6fr)_minmax(0,1fr)]">
            <div className="grid gap-[0.8em]">
              {editable ? null : <p className="menu-note m-0 text-[0.78em]">{t("content.whilePlaying.note")}</p>}
              <ul className="subblade-list m-0 grid list-none p-0" aria-label={gameName(game)}>
                {game.items.map((item, index) => (
                  <li key={item.key} className="subblade-item">
                    <button type="button" {...rowProps(index)}>
                      <ContentArt item={item} gameIcon={game.icon} />
                      <span className="grid min-w-0">
                        <span className="subblade-name truncate">{itemName(item)}</span>
                        <span className="subblade-sub truncate">
                          {t("content.item.detail", { type: contentType(item.type), size: formatBytes(item.size) })}
                        </span>
                      </span>
                      {armed === item.key ? (
                        <span className="subblade-action text-[0.7em]" data-armed>
                          {t("content.delete.again.short")}
                        </span>
                      ) : item.license !== null ? (
                        <span
                          className="subblade-action content-license text-[0.7em]"
                          title={t("content.facts.license")}
                          aria-label={`${t("content.facts.license")} ${licenseHex(item.license)}`}
                        >
                          {licenseHex(item.license)}
                        </span>
                      ) : (
                        <span />
                      )}
                    </button>
                  </li>
                ))}
              </ul>
            </div>
            {/* Pinned while the list scrolls; on a narrow window the rows
                say enough. */}
            <div className="sticky top-0 hidden text-[0.8em] min-[860px]:block">
              {focused ? <ContentCard item={focused} gameIcon={game.icon} profileName={profileName} /> : null}
            </div>
          </div>
        );
      }}
    </SubBlade>
  );
}
