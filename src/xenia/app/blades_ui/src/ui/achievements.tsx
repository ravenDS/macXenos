import { useEffect, useRef, useState } from "react";
import { send, useNative, type Achievement, type AchievementEditor, type AchievementTitle } from "../native";
import type { BladeTone } from "./blade";
import { Glyph } from "./glyph";
import { playSound } from "./sound";
import { openSubBlade, SubBlade, useSubBladeOpen, type RowProps } from "./sub-blade";
import { showToast } from "./toast";
import { formatDate, t, type MessageKey } from "../i18n";

/**
 * A profile's achievements, on a sub-blade from the right, in two levels as
 * the console showed them: the games the profile has played (most recently
 * played first), then a game's achievements. A unlocks the highlighted
 * achievement, or locks it again (pressed twice, as that loses its date);
 * X unlocks every locked one, or locks them all again once all are
 * unlocked (pressed twice either way); Y shows or hides the secret
 * ones' names; B goes back a level. A game's first row picks the date its
 * unlocks record: the moment each is made, or a date chosen on a third
 * level, a row each for the year, month, day, hour and minute, stepped
 * with ← and →.
 *
 * Only a signed-in profile has its games loaded, and changes wait until no
 * game runs: a game writes the same files (BladesModel).
 */

let target = "";
export function openAchievements(xuid: string) {
  target = xuid;
  send({ op: "achievementsOpen", xuid });
  openSubBlade("achievements");
}

type Level = "games" | "title" | "date";

const SECRET_KEY = "macxenos.achievements.showSecret";

function savedShowSecret(): boolean {
  try {
    return window.localStorage.getItem(SECRET_KEY) === "true";
  } catch {
    return false;
  }
}

function rememberShowSecret(value: boolean) {
  try {
    window.localStorage.setItem(SECRET_KEY, String(value));
  } catch {
    // Remembering it is a convenience.
  }
}

// --- The unlock date ----------------------------------------------------------------

/** No earlier than the Xbox 360's launch, and never in the future. */
const FIRST_DAY = new Date(2005, 10, 22).getTime();

const FIELDS = ["year", "month", "day", "hour", "minute"] as const;
type Field = (typeof FIELDS)[number];
const FIELD_LABEL: Record<Field, MessageKey> = {
  year: "achievements.date.year",
  month: "achievements.date.month",
  day: "achievements.date.day",
  hour: "achievements.date.hour",
  minute: "achievements.date.minute"
};

/** This minute, which a chosen date starts from. */
function thisMinute(): number {
  const now = new Date();
  now.setSeconds(0, 0);
  return now.getTime();
}

const daysIn = (year: number, month: number) => new Date(year, month + 1, 0).getDate();

/** `time` with one field moved a step, kept to the days that exist (31
    January plus a month is 29 February) and between the launch and now. */
function stepDate(time: number, field: Field, step: -1 | 1): number {
  const date = new Date(time);
  if (field === "year" || field === "month") {
    const day = date.getDate();
    date.setDate(1);
    if (field === "year") date.setFullYear(date.getFullYear() + step);
    else date.setMonth(date.getMonth() + step);
    date.setDate(Math.min(day, daysIn(date.getFullYear(), date.getMonth())));
  } else if (field === "day") date.setDate(date.getDate() + step);
  else if (field === "hour") date.setHours(date.getHours() + step);
  else date.setMinutes(date.getMinutes() + step);
  return Math.min(Math.max(date.getTime(), FIRST_DAY), thisMinute());
}

function fieldValue(time: number, field: Field): string {
  const date = new Date(time);
  switch (field) {
    case "year":
      return String(date.getFullYear());
    case "month":
      return formatDate(date, { month: "long" });
    case "day":
      return String(date.getDate());
    case "hour":
      return formatDate(date, { hour: "numeric" });
    case "minute":
      return String(date.getMinutes()).padStart(2, "0");
  }
}

const formatUnlockDate = (time: number) =>
  formatDate(new Date(time), { dateStyle: "medium", timeStyle: "short" });

// --- Rows ------------------------------------------------------------------------------

function Gamerscore({ value }: { value: number }) {
  return (
    <span className="game-score inline-flex items-center gap-[0.25em]">
      {value}
      <span className="gamerscore-g" aria-label={t("allGames.gamerscore")}>
        G
      </span>
    </span>
  );
}

/** An achievement's picture: greyed with a padlock while locked; a padlock
    alone while macXenos has no picture for it yet, or while it's a secret
    still kept (its picture would give it away). */
function AchievementArt({
  achievement,
  hidden = false,
  large = false
}: {
  achievement: Achievement;
  hidden?: boolean;
  large?: boolean;
}) {
  const className = `achievement-art relative inline-grid shrink-0${large ? " achievement-art--large" : ""}`;
  if (!achievement.image || hidden) {
    return (
      <span className={`${className} achievement-art--none`} aria-hidden="true">
        <Glyph name={achievement.unlocked ? "star" : "lock"} />
      </span>
    );
  }
  return (
    <span className={className} data-locked={achievement.unlocked ? undefined : true} aria-hidden="true">
      <img className="achievement-image" src={achievement.image} alt="" loading="lazy" width={64} height={64} />
      {achievement.unlocked ? null : (
        <span className="achievement-badge absolute inline-grid">
          <Glyph name="lock" />
        </span>
      )}
    </span>
  );
}

/** What an achievement shows: a secret one's name and description stay
    hidden while it is locked, unless they're asked for. */
function shown(achievement: Achievement, showSecret: boolean) {
  const hidden = achievement.secret && !achievement.unlocked && !showSecret;
  return {
    hidden,
    name: hidden ? t("achievements.secret") : achievement.name,
    description: hidden
      ? t("achievements.secret.detail")
      : achievement.unlocked
        ? achievement.description
        : achievement.lockedDescription || achievement.description
  };
}

function status(achievement: Achievement): string {
  if (!achievement.unlocked) return t("achievements.status.locked");
  return achievement.time
    ? t("achievements.status.unlockedOn", { date: formatUnlockDate(achievement.time) })
    : t("achievements.status.unlocked");
}

/** The highlighted achievement in full, beside the list. */
function AchievementCard({ achievement, showSecret }: { achievement: Achievement; showSecret: boolean }) {
  const { hidden, name, description } = shown(achievement, showSecret);
  return (
    <div className="achievement-card grid justify-items-start gap-[0.45em]">
      <AchievementArt achievement={achievement} hidden={hidden} large />
      <span className="achievement-card-name">{name}</span>
      <Gamerscore value={achievement.gamerscore} />
      {description ? <span className="achievement-card-text">{description}</span> : null}
      <span className="achievement-card-status" data-unlocked={achievement.unlocked || undefined}>
        {status(achievement)}
      </span>
      {achievement.online ? <span className="achievement-card-text">{t("achievements.status.online")}</span> : null}
      {achievement.image || hidden ? null : <span className="achievement-card-note">{t("achievements.noPicture")}</span>}
    </div>
  );
}

function DateCard({ time }: { time: number | null }) {
  return (
    <div className="achievement-card grid justify-items-start gap-[0.45em]">
      <span className="achievement-art achievement-art--large achievement-art--none" aria-hidden="true">
        <Glyph name="clock" />
      </span>
      <span className="achievement-card-name">{time === null ? t("achievements.date.now") : formatUnlockDate(time)}</span>
      <span className="achievement-card-text">
        {time === null
          ? t("achievements.date.now.detail")
          : t("achievements.date.custom.detail", { date: formatUnlockDate(time) })}
      </span>
    </div>
  );
}

function SpinRow({
  rowProps,
  label,
  value,
  onStep
}: {
  rowProps: RowProps;
  label: string;
  value: string;
  onStep: (step: -1 | 1) => void;
}) {
  // The arrows are for the pointer; the keys and the pad use ← and →.
  const arrow = (step: -1 | 1) => (
    <span
      className="achievement-spin-arrow inline-grid cursor-pointer"
      aria-hidden="true"
      onClick={(event) => {
        event.stopPropagation();
        onStep(step);
      }}
    >
      {step < 0 ? "‹" : "›"}
    </span>
  );
  return (
    // A click on the row only points at it: the arrows change the value, and
    // "Use this date" takes it (as A does from the keys and the pad).
    <button
      type="button"
      {...rowProps}
      onClick={() => {}}
      className={`${rowProps.className} achievement-spin`}
      aria-label={`${label}: ${value}`}
    >
      <span className="subblade-name truncate">{label}</span>
      <span className="achievement-spin-value inline-flex items-center gap-[0.5em]">
        {arrow(-1)}
        <span className="min-w-[4.5em] text-center">{value}</span>
        {arrow(1)}
      </span>
    </button>
  );
}

// --- The sub-blade -----------------------------------------------------------------------

export function Achievements({ tone }: { tone: BladeTone }) {
  const { profiles, achievementEditor } = useNative();
  const isOpen = useSubBladeOpen("achievements");
  // Kept while the sub-blade slides away, after the app has let go of it.
  const lastEditor = useRef<AchievementEditor | null>(null);
  if (achievementEditor && achievementEditor.xuid === target) lastEditor.current = achievementEditor;
  const editor = isOpen
    ? achievementEditor?.xuid === target
      ? achievementEditor
      : null
    : lastEditor.current;
  const profile = profiles.find((p) => p.xuid === target);

  const [level, setLevel] = useState<Level>("games");
  // The game opened, and the row it was on in the list of games.
  const [openTitle, setOpenTitle] = useState("");
  const [lastGame, setLastGame] = useState(0);
  // A game opens on its first achievement, and comes back from the date
  // on the date's row.
  const [titleFocus, setTitleFocus] = useState(1);
  // The date unlocks record: null for the moment each is made.
  const [date, setDate] = useState<number | null>(null);
  const [draft, setDraft] = useState(thisMinute);
  const [showSecret, setShowSecret] = useState(savedShowSecret);
  // The achievement a first A has armed to lock, and a first X (unlock all,
  // or lock all once every one is unlocked).
  const [armedLock, setArmedLock] = useState<number | null>(null);
  const [armedAll, setArmedAll] = useState(false);
  // A game's achievements a moment after asking, so "can't be read" isn't
  // flashed while they arrive.
  const [waited, setWaited] = useState(false);
  const wasOpen = useRef(false);

  // A fresh editor starts at the games, dated now; closing lets the app
  // forget it.
  useEffect(() => {
    if (isOpen) {
      wasOpen.current = true;
      setLevel("games");
      setOpenTitle("");
      setLastGame(0);
      setDate(null);
      setArmedLock(null);
      setArmedAll(false);
      return;
    }
    if (wasOpen.current) {
      wasOpen.current = false;
      send({ op: "achievementsClose" });
    }
  }, [isOpen]);

  useEffect(() => {
    if (level !== "title") return;
    setWaited(false);
    const timer = window.setTimeout(() => setWaited(true), 800);
    return () => window.clearTimeout(timer);
  }, [level, openTitle]);

  // Presses that aren't confirmed lapse.
  useEffect(() => {
    if (armedLock === null && !armedAll) return;
    const timer = window.setTimeout(() => {
      setArmedLock(null);
      setArmedAll(false);
    }, 5000);
    return () => window.clearTimeout(timer);
  }, [armedLock, armedAll]);

  const titles: AchievementTitle[] = (editor?.titles ?? []).filter((title) => title.total > 0);
  const data = editor?.title && editor.title.id === openTitle ? editor.title : null;
  const achievements = data?.achievements ?? [];
  const editable = !!editor?.editable;
  const locked = achievements.filter((achievement) => !achievement.unlocked);
  const hasHiddenSecrets = locked.some((achievement) => achievement.secret);

  // Signed out under the editor: nothing of its games is loaded any more.
  useEffect(() => {
    if (isOpen && editor && !editor.signedIn && level !== "games") {
      setLevel("games");
      setOpenTitle("");
    }
  }, [isOpen, editor, level]);

  const gameName = data?.name ?? titles.find((title) => title.id === openTitle)?.name ?? "";

  const openGame = (index: number) => {
    const title = titles[index];
    if (!title) return;
    setLastGame(index);
    setOpenTitle(title.id);
    setTitleFocus(1);
    setLevel("title");
    setArmedLock(null);
    setArmedAll(false);
    send({ op: "achievementsTitle", titleId: title.id });
  };

  const notWhilePlaying = () => {
    playSound("bump");
    showToast(gameName, t("achievements.whilePlaying"), { sound: false });
  };

  const setUnlocked = (ids: number[], unlocked: boolean) => {
    if (!editor || !data || !ids.length) return;
    send({
      op: "achievementsSet",
      xuid: editor.xuid,
      titleId: data.id,
      ids,
      unlocked,
      ...(unlocked && date !== null ? { time: date } : {})
    });
  };

  const toggle = (achievement: Achievement) => {
    if (!editable) {
      notWhilePlaying();
      return;
    }
    const { name } = shown(achievement, true);
    const detail = t("achievements.toast.detail", { gamerscore: achievement.gamerscore, name });
    if (!achievement.unlocked) {
      setArmedLock(null);
      setUnlocked([achievement.id], true);
      showToast(t("achievements.unlocked.toast"), detail);
      return;
    }
    // Locking loses when it was unlocked, so it asks twice.
    if (armedLock !== achievement.id) {
      setArmedLock(achievement.id);
      return;
    }
    setArmedLock(null);
    setUnlocked([achievement.id], false);
    showToast(t("achievements.locked.toast"), detail);
  };

  const changeAll = () => {
    if (level !== "title" || !achievements.length) return;
    if (!editable) {
      notWhilePlaying();
      return;
    }
    if (!armedAll) {
      setArmedAll(true);
      setArmedLock(null);
      playSound("toggle");
      return;
    }
    setArmedAll(false);
    if (locked.length) {
      setUnlocked(
        locked.map((achievement) => achievement.id),
        true
      );
      showToast(gameName, t("achievements.unlockedAll.toast", { count: locked.length }));
    } else {
      setUnlocked(
        achievements.map((achievement) => achievement.id),
        false
      );
      showToast(gameName, t("achievements.lockedAll.toast", { count: achievements.length }));
    }
  };

  const toggleSecret = () => {
    if (level !== "title" || !hasHiddenSecrets) return;
    const next = !showSecret;
    setShowSecret(next);
    rememberShowSecret(next);
    playSound("toggle");
  };

  const chooseDate = (time: number | null) => {
    setDate(time);
    setTitleFocus(0);
    setLevel("title");
    showToast(t("achievements.date"), time === null ? t("achievements.date.now") : formatUnlockDate(time), {
      sound: false
    });
  };

  const activate = (index: number) => {
    if (level === "games") openGame(index);
    else if (level === "title") {
      if (index === 0) {
        setDraft(date ?? thisMinute());
        setLevel("date");
      } else if (achievements[index - 1]) toggle(achievements[index - 1]);
    } else if (index === 0) chooseDate(null);
    else chooseDate(draft);
  };

  const adjust = (index: number, step: -1 | 1) => {
    const field = level === "date" ? FIELDS[index - 1] : undefined;
    if (!field) return false;
    const next = stepDate(draft, field, step);
    if (next === draft) {
      playSound("bump");
      return false;
    }
    setDraft(next);
    return true;
  };

  const count =
    level === "games" ? titles.length : level === "title" ? (data ? achievements.length + 1 : 0) : FIELDS.length + 2;

  const legendA = (at: number): string | null => {
    if (level === "games") return titles.length ? t("legend.select") : null;
    if (level === "date") return at === 0 ? t("legend.select") : t("achievements.date.use");
    if (at === 0) return data ? t("legend.select") : null;
    const achievement = achievements[at - 1];
    if (!achievement || !editable) return null;
    if (!achievement.unlocked) return t("achievements.unlock");
    return armedLock === achievement.id ? t("legend.confirm") : t("achievements.lock");
  };

  const title =
    level === "games" ? t("achievements.title") : level === "title" ? gameName : t("achievements.date");

  const empty =
    level === "games"
      ? !editor
        ? undefined
        : !editor.signedIn
          ? t("achievements.signedOut", { gamertag: profile?.gamertag ?? "" })
          : t("achievements.games.empty")
      : level === "title" && waited
        ? t("achievements.unavailable")
        : undefined;

  return (
    <SubBlade
      id="achievements"
      side="right"
      tone={tone}
      title={title}
      tabLabel={profile?.gamertag}
      count={count}
      resetKey={`${level}:${openTitle}`}
      resetFocus={level === "games" ? lastGame : level === "title" ? titleFocus : 1}
      onFocusChange={(index) => {
        const achievement = level === "title" ? achievements[index - 1] : undefined;
        if (!achievement || achievement.id !== armedLock) setArmedLock(null);
      }}
      onActivate={activate}
      onAdjust={adjust}
      onX={changeAll}
      onY={toggleSecret}
      onBack={() => {
        setArmedLock(null);
        setArmedAll(false);
        if (level === "date") {
          setTitleFocus(0);
          setLevel("title");
          return true;
        }
        if (level === "title") {
          setLevel("games");
          setOpenTitle("");
          send({ op: "achievementsTitle", titleId: "" });
          return true;
        }
        return false;
      }}
      legend={(at) => {
        const a = legendA(at);
        return {
          left:
            level === "title" && data
              ? [
                  ...(hasHiddenSecrets
                    ? [
                        {
                          button: "y" as const,
                          label: showSecret ? t("achievements.hideSecret") : t("achievements.showSecret"),
                          onClick: toggleSecret
                        }
                      ]
                    : []),
                  ...(editable && achievements.length
                    ? [
                        {
                          button: "x" as const,
                          label: locked.length
                            ? armedAll
                              ? t("achievements.unlockAll.again")
                              : t("achievements.unlockAll")
                            : armedAll
                              ? t("achievements.lockAll.again")
                              : t("achievements.lockAll"),
                          onClick: changeAll
                        }
                      ]
                    : [])
                ]
              : [],
          right: [{ button: "b" as const, label: t("legend.back") }, ...(a ? [{ button: "a" as const, label: a }] : [])]
        };
      }}
      empty={empty}
    >
      {(rowProps, focus) =>
        level === "games" ? (
          titles.length ? (
            <div className="grid gap-[0.8em]">
              {editable ? null : <p className="menu-note m-0 text-[0.78em]">{t("achievements.whilePlaying.note")}</p>}
              <ul className="subblade-list m-0 grid list-none p-0" aria-label={t("achievements.title")}>
                {titles.map((game, index) => (
                  <li key={game.id} className="subblade-item">
                    <button type="button" {...rowProps(index)}>
                      <img className="game-icon" src={game.icon || "/macxenos-icon-dark.webp"} alt="" aria-hidden="true" />
                      <span className="grid min-w-0">
                        <span className="subblade-name truncate">{game.name || game.id}</span>
                        <span className="subblade-sub truncate">
                          {t("allGames.achievements", { unlocked: game.unlocked, total: game.total })}
                        </span>
                      </span>
                      <Gamerscore value={game.score} />
                    </button>
                  </li>
                ))}
              </ul>
            </div>
          ) : null
        ) : level === "title" ? (
          data ? (
            <div className="grid grid-cols-1 items-start gap-x-[clamp(16px,2.6%,40px)] gap-y-[1em] min-[860px]:grid-cols-[minmax(0,1.6fr)_minmax(0,1fr)]">
              <div className="grid gap-[0.8em]">
                <p className="subblade-sub m-0">
                  {t("achievements.summary", {
                    unlocked: achievements.length - locked.length,
                    total: achievements.length,
                    score: achievements.reduce((sum, a) => sum + (a.unlocked ? a.gamerscore : 0), 0),
                    maxScore: achievements.reduce((sum, a) => sum + a.gamerscore, 0)
                  })}
                </p>
                {editable ? null : <p className="menu-note m-0 text-[0.78em]">{t("achievements.whilePlaying.note")}</p>}
                <ul className="subblade-list achievement-list m-0 grid list-none p-0" aria-label={gameName}>
                  <li className="subblade-item">
                    <button type="button" {...rowProps(0)}>
                      <span className="achievement-art achievement-art--none" aria-hidden="true">
                        <Glyph name="clock" />
                      </span>
                      <span className="grid min-w-0">
                        <span className="subblade-name truncate">{t("achievements.date")}</span>
                        <span className="subblade-sub truncate">
                          {date === null ? t("achievements.date.now") : formatUnlockDate(date)}
                        </span>
                      </span>
                      <span />
                    </button>
                  </li>
                  {achievements.map((achievement, index) => {
                    const { hidden, name, description } = shown(achievement, showSecret);
                    return (
                      <li key={achievement.id} className="subblade-item">
                        <button type="button" {...rowProps(index + 1)}>
                          <AchievementArt achievement={achievement} hidden={hidden} />
                          <span className="grid min-w-0">
                            <span className="subblade-name truncate">{name}</span>
                            <span className="subblade-sub truncate">{description}</span>
                            <span className="sr-only">{status(achievement)}</span>
                          </span>
                          {armedLock === achievement.id ? (
                            <span className="subblade-action text-[0.7em]" data-armed>
                              {t("profiles.picker.manage.again")}
                            </span>
                          ) : (
                            <Gamerscore value={achievement.gamerscore} />
                          )}
                        </button>
                      </li>
                    );
                  })}
                </ul>
              </div>
              {/* Pinned while the list scrolls; on a narrow window the rows
                  say enough. */}
              <div className="sticky top-0 hidden text-[0.8em] min-[860px]:block">
                {focus === 0 || !achievements[focus - 1] ? (
                  <DateCard time={date} />
                ) : (
                  <AchievementCard achievement={achievements[focus - 1]} showSecret={showSecret} />
                )}
              </div>
            </div>
          ) : null
        ) : (
          <div className="grid grid-cols-1 items-start gap-x-[clamp(16px,2.6%,40px)] gap-y-[1em] min-[860px]:grid-cols-[minmax(0,1.6fr)_minmax(0,1fr)]">
            <ul className="subblade-list m-0 grid list-none p-0" aria-label={t("achievements.date")}>
              <li className="subblade-item">
                <button type="button" {...rowProps(0)}>
                  <span className="achievement-art achievement-art--none" aria-hidden="true">
                    <Glyph name="clock" />
                  </span>
                  <span className="grid min-w-0">
                    <span className="subblade-name truncate">{t("achievements.date.now")}</span>
                    <span className="subblade-sub truncate">{t("achievements.date.now.detail")}</span>
                  </span>
                  <span className="achievement-check" aria-hidden="true">
                    {date === null ? "✓" : ""}
                  </span>
                </button>
              </li>
              {FIELDS.map((field, index) => (
                <li key={field} className="subblade-item">
                  <SpinRow
                    rowProps={rowProps(index + 1)}
                    label={t(FIELD_LABEL[field])}
                    value={fieldValue(draft, field)}
                    onStep={(step) => {
                      if (adjust(index + 1, step)) playSound("toggle");
                    }}
                  />
                </li>
              ))}
              <li className="subblade-item">
                <button type="button" {...rowProps(FIELDS.length + 1)}>
                  <span className="achievement-art achievement-art--none" aria-hidden="true">
                    <Glyph name="clock" />
                  </span>
                  <span className="grid min-w-0">
                    <span className="subblade-name truncate">{t("achievements.date.use")}</span>
                    <span className="subblade-sub truncate">{formatUnlockDate(draft)}</span>
                  </span>
                  <span className="achievement-check" aria-hidden="true">
                    {date !== null && date === draft ? "✓" : ""}
                  </span>
                </button>
              </li>
            </ul>
            <div className="sticky top-0 hidden text-[0.8em] min-[860px]:block">
              <DateCard time={focus === 0 ? null : draft} />
            </div>
          </div>
        )
      }
    </SubBlade>
  );
}
