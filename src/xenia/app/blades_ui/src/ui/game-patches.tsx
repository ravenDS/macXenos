import { useEffect, useRef, useState } from "react";
import { send, useNative, type GamePatchEntry, type GamePatches as GamePatchesState, type GamePatchFile } from "../native";
import type { BladeTone } from "./blade";
import { Glyph } from "./glyph";
import { playSound } from "./sound";
import { openSubBlade, SubBlade, useSubBladeOpen } from "./sub-blade";
import { showToast } from "./toast";
import { formatList, t } from "../i18n";

/**
 * Game patches: a game's patch files (the game-patches format, one or more
 * "<title ID> - <title>.patch.toml" in the patches folder or built into
 * macXenos), opened from a recent game on Home, on a sub-blade from the
 * right. Each file is a row, followed by its patches: A turns the
 * highlighted patch on or off (its is_enabled, written in place), or on a
 * file opens it in a text editor, as X does on any row; Y shows the file in
 * Finder. A game with no file gets one to fill in as this opens.
 */

export function openGamePatches(titleId: string, name: string) {
  send({ op: "patchesOpen", titleId, name });
  openSubBlade("game-patches");
}

type Row =
  | { kind: "file"; file: GamePatchFile }
  | { kind: "patch"; file: GamePatchFile; patch: GamePatchEntry; index: number };

function rowsOf(state: GamePatchesState | null): Row[] {
  const rows: Row[] = [];
  for (const file of state?.files ?? []) {
    rows.push({ kind: "file", file });
    file.patches.forEach((patch, index) => rows.push({ kind: "patch", file, patch, index }));
  }
  return rows;
}

const fileTitle = (file: GamePatchFile) => file.file.replace(/\.patch\.toml$/i, "");
const patchName = (patch: GamePatchEntry) => patch.name || t("patches.unnamed");

/** "3 patches · 1 on · For default_mp.xex". */
function fileSummary(file: GamePatchFile, state: GamePatchesState): string {
  if (file.error) return t("patches.file.error", { error: file.error });
  const parts = [
    file.patches.length
      ? t("patches.file.count", { count: file.patches.length, enabled: file.patches.filter((p) => p.enabled).length })
      : t("patches.file.empty")
  ];
  if (file.fits.length) parts.push(t("patches.file.fits", { modules: formatList(file.fits) }));
  else if (state.modules.length && file.hashes.length) parts.push(t("patches.file.otherVersion"));
  if (file.builtIn) parts.push(t("patches.file.builtIn"));
  return parts.join(" · ");
}

/** Label, value, and whether the value is hex to set in the data face. */
type Fact = [string, string] | [string, string, "data"];

function Facts({ facts }: { facts: Fact[] }) {
  return (
    <dl className="content-facts m-0 grid w-full">
      {facts.map(([label, value, data]) => (
        <div key={label} className="contents">
          <dt>{label}</dt>
          <dd className={`m-0${data ? " fact-data" : ""}`}>{value}</dd>
        </div>
      ))}
    </dl>
  );
}

/** The highlighted row in full, beside the list. */
function PatchCard({ row, state }: { row: Row; state: GamePatchesState }) {
  if (row.kind === "patch") {
    return (
      <div className="achievement-card grid justify-items-start gap-[0.45em]">
        <span className="achievement-card-name">{patchName(row.patch)}</span>
        {row.patch.desc ? <span className="achievement-card-text patch-desc">{row.patch.desc}</span> : null}
        <Facts
          facts={[
            [t("patches.facts.status"), t(row.patch.enabled ? "common.on" : "common.off")],
            ...(row.patch.author ? [[t("patches.facts.author"), row.patch.author] as Fact] : []),
            [t("patches.facts.file"), row.file.file]
          ]}
        />
        {row.file.builtIn ? <p className="menu-note m-0 text-[0.85em]">{t("patches.builtIn.note")}</p> : null}
      </div>
    );
  }
  const { file } = row;
  const none = t("patches.facts.none");
  return (
    <div className="achievement-card grid justify-items-start gap-[0.45em]">
      <span className="achievement-card-name [overflow-wrap:anywhere]">{file.file}</span>
      {file.error ? <span className="achievement-card-text">{t("patches.file.error", { error: file.error })}</span> : null}
      <Facts
        facts={[
          [t("patches.facts.game"), file.titleName ? `${file.titleName} (${state.titleId})` : state.titleId],
          [t("patches.facts.location"), file.builtIn ? t("patches.file.builtIn") : t("patches.location.user")],
          file.hashes.length ? [t("patches.facts.hashes"), file.hashes.join("\n"), "data"] : [t("patches.facts.hashes"), none],
          state.modules.length
            ? [t("patches.facts.modules"), state.modules.map((m) => `${m.name}\n${m.hash}`).join("\n"), "data"]
            : [t("patches.facts.modules"), none],
          ...(file.mediaIds.length ? [[t("patches.facts.mediaIds"), file.mediaIds.join("\n"), "data"] as Fact] : [])
        ]}
      />
      {file.builtIn ? <p className="menu-note m-0 text-[0.85em]">{t("patches.builtIn.note")}</p> : null}
    </div>
  );
}

export function GamePatches({ tone }: { tone: BladeTone }) {
  const { gamePatches } = useNative();
  const isOpen = useSubBladeOpen("game-patches");
  // Kept while the sub-blade slides away, after the app has let go of it.
  const last = useRef<GamePatchesState | null>(null);
  if (gamePatches) last.current = gamePatches;
  const state = isOpen ? gamePatches : last.current;
  const rows = rowsOf(state);
  const [at, setAt] = useState(0);
  const wasOpen = useRef(false);

  // Closing lets the app forget the files.
  useEffect(() => {
    if (isOpen) {
      wasOpen.current = true;
      return;
    }
    if (wasOpen.current) {
      wasOpen.current = false;
      send({ op: "patchesClose" });
    }
  }, [isOpen]);

  // A file made as this opened, and a change that failed: said once each.
  const told = useRef({ created: "", serial: -1 });
  useEffect(() => {
    if (!isOpen || !gamePatches) return;
    const { created, error } = gamePatches;
    if (told.current.serial < 0) told.current.serial = error.serial;
    if (created && created !== told.current.created) {
      told.current.created = created;
      showToast(t("patches.created"), created);
    }
    if (error.serial > told.current.serial) {
      told.current.serial = error.serial;
      playSound("bump");
      showToast(t("patches.error"), error.text, { sound: false });
    }
  }, [isOpen, gamePatches]);
  useEffect(() => {
    if (!isOpen) told.current = { created: "", serial: -1 };
  }, [isOpen]);

  const focused = rows[Math.min(at, rows.length - 1)];
  const edit = (row: Row | undefined) => {
    if (!row) return;
    playSound("select");
    send({ op: "patchesEdit", file: row.file.file });
  };
  const reveal = (row: Row | undefined) => {
    if (!row) return;
    send({ op: "patchesReveal", file: row.file.file });
  };
  const toggle = (row: Row & { kind: "patch" }) => {
    playSound("toggle");
    send({ op: "patchSet", file: row.file.file, index: row.index, enabled: !row.patch.enabled });
  };

  const effective = !!state && (state.setting === "on" || (state.setting === "default" && state.global));

  return (
    <SubBlade
      id="game-patches"
      side="right"
      tone={tone}
      title={state?.name || state?.titleId || t("home.patches")}
      tabLabel={t("patches.tab")}
      count={rows.length}
      resetKey={state?.titleId}
      onFocusChange={setAt}
      onActivate={(index) => {
        const row = rows[index];
        if (!row) return;
        if (row.kind === "patch") toggle(row);
        else edit(row);
      }}
      onX={() => edit(focused)}
      onY={() => reveal(focused)}
      legend={(index) => {
        const row = rows[index];
        return {
          left: row
            ? [
                { button: "y" as const, label: t("patches.reveal"), onClick: () => reveal(row) },
                { button: "x" as const, label: t("patches.edit"), onClick: () => edit(row) }
              ]
            : [],
          right: [
            { button: "b" as const, label: t("legend.back") },
            ...(row
              ? [
                  {
                    button: "a" as const,
                    label:
                      row.kind === "patch"
                        ? t(row.patch.enabled ? "patches.turnOff" : "patches.turnOn")
                        : t("patches.edit")
                  }
                ]
              : [])
          ]
        };
      }}
      empty={state ? t("patches.empty") : undefined}
    >
      {(rowProps, focus) => {
        if (!state || !rows.length) return null;
        const shown = rows[focus];
        return (
          <div className="grid grid-cols-1 items-start gap-x-[clamp(16px,2.6%,40px)] gap-y-[1em] min-[860px]:grid-cols-[minmax(0,1.6fr)_minmax(0,1fr)]">
            <div className="grid gap-[0.8em]">
              {!effective ? <p className="menu-note m-0 text-[0.78em]">{t("patches.note.off")}</p> : null}
              <p className="menu-note m-0 text-[0.78em]">{t("patches.note.next")}</p>
              <ul className="subblade-list m-0 grid list-none p-0" aria-label={state.name || state.titleId}>
                {rows.map((row, index) =>
                  row.kind === "file" ? (
                    <li key={`file:${row.file.file}`} className="subblade-item patch-file">
                      <button type="button" {...rowProps(index)}>
                        <span className="achievement-art achievement-art--none relative inline-grid shrink-0" aria-hidden="true">
                          <Glyph name="layers" />
                        </span>
                        <span className="grid min-w-0">
                          <span className="subblade-name truncate">{fileTitle(row.file)}</span>
                          <span className="subblade-sub truncate">{fileSummary(row.file, state)}</span>
                        </span>
                        <span />
                      </button>
                    </li>
                  ) : (
                    <li key={`patch:${row.file.file}:${row.index}`} className="subblade-item patch-row">
                      <button type="button" {...rowProps(index)} aria-pressed={row.patch.enabled}>
                        <span className="patch-indent" aria-hidden="true" />
                        <span className="grid min-w-0">
                          <span className="subblade-name truncate">{patchName(row.patch)}</span>
                          <span className="subblade-sub truncate">
                            {row.patch.author ? t("patches.by", { author: row.patch.author }) : row.patch.desc}
                          </span>
                        </span>
                        <span className="patch-switch text-[0.7em]" data-on={row.patch.enabled ? "true" : undefined}>
                          {t(row.patch.enabled ? "common.on" : "common.off")}
                        </span>
                      </button>
                    </li>
                  )
                )}
              </ul>
            </div>
            {/* Pinned while the list scrolls; on a narrow window the rows
                say enough. */}
            <div className="sticky top-0 hidden text-[0.8em] min-[860px]:block">
              {shown ? <PatchCard row={shown} state={state} /> : null}
            </div>
          </div>
        );
      }}
    </SubBlade>
  );
}
