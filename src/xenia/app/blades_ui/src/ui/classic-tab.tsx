import { useEffect, useRef, useState, type RefObject } from "react";
import { TabLabel } from "./tab-label";
import { useTheme } from "./theme";

/**
 * The Classic theme's tabs, drawn the way the 2005 dashboard drew them.
 *
 * Each tab is a strip of pale metal whose edges follow the same bow as every
 * other edge on the deck (blade.css), outlined dark on its outer side, where
 * it throws its shadow on the tab beneath. Its label sits on a panel a
 * little darker than the strip and shaded under its top: the panel starts
 * with a level step and rounded corners some way down the strip, and ends in
 * a long S that sweeps it toward the inner edge, where it carries on as a
 * sliver to the foot. Above the step the strip is narrower on its inner
 * side, flaring wide into the step, so the panel reads as a tab standing out
 * of the sheet. Every line round the panel has a bright bevel on the strip's
 * side. The open blade's own tab is the blade's tone at its brightest,
 * glassy at its top and along the S where it bends, darkening toward its
 * inner side; the gap beside its strip is the tone too, and it runs straight
 * into the open panel beside it. A sub-blade's tab is drawn as the open
 * blade's (sub-blade.tsx).
 *
 * The console set every tab lower the further its blade lay from the open
 * one, and the panel's colour and the strip's shade changed with it, so a
 * tab follows its distance from the open blade (`depth`), eased over the
 * slide as the blades move. At night the same tabs take Night's slate.
 *
 * Everything is measured off captures of the dashboard, as a fraction of the
 * screen's height or in pixels at 1280×720.
 */

/** Where a tab's panel starts, as a fraction of the screen's height. */
export function classicTabTop(depth: number): number {
  if (depth < 1) return 0.158 + (0.192 - 0.158) * depth;
  return 0.192 + 0.0145 * (Math.min(depth, 6) - 1);
}

/** Where the panel's S begins, as a fraction of the screen's height: from
    62.5%, a little lower on the open blade's tab. */
function classicTabS(depth: number): number {
  return 0.625 + 0.01 * Math.max(0, 1 - depth);
}

/** Where the label starts on its tab, for TabLabel. */
function classicLabelDrop(depth: number): number {
  return classicTabTop(depth) + 0.022;
}

/** How far down its panel the label may run, for TabLabel: clear of the S. */
function classicLabelEnd(depth: number): number {
  return classicTabS(depth) - 0.025;
}

// --- Easing the depth -------------------------------------------------------

/** cubic-bezier(x1, y1, x2, y2), as CSS evaluates it. */
function cubicBezier(x1: number, y1: number, x2: number, y2: number) {
  const at = (a: number, b: number, t: number) =>
    3 * a * t * (1 - t) * (1 - t) + 3 * b * t * t * (1 - t) + t * t * t;
  return (x: number) => {
    let lo = 0;
    let hi = 1;
    for (let i = 0; i < 24; i += 1) {
      const mid = (lo + hi) / 2;
      if (at(x1, x2, mid) < x) lo = mid;
      else hi = mid;
    }
    return at(y1, y2, (lo + hi) / 2);
  };
}

// --ease-blade in tokens.css.
const easeBlade = cubicBezier(0.22, 1, 0.36, 1);

function reducedMotion() {
  const root = document.documentElement.dataset;
  return (
    root.motion === "reduced" ||
    (window.matchMedia("(prefers-reduced-motion: reduce)").matches &&
      root.motionOverride !== "on")
  );
}

/**
 * The depth as shown: it follows a change over the blade slide (--slide),
 * with the slide's easing, so the tabs settle as the blades do.
 */
function useEasedDepth(depth: number): number {
  const [shown, setShown] = useState(depth);
  const shownRef = useRef(depth);

  useEffect(() => {
    const start = shownRef.current;
    const slide = getComputedStyle(document.documentElement).getPropertyValue("--slide").trim();
    const duration = (parseFloat(slide) || 0) * (slide.endsWith("ms") ? 1 : 1000);
    if (start === depth || duration <= 0 || reducedMotion()) {
      shownRef.current = depth;
      setShown(depth);
      return;
    }
    const t0 = performance.now();
    let frame = 0;
    const step = (now: number) => {
      const p = Math.min(1, (now - t0) / duration);
      const value = start + (depth - start) * easeBlade(p);
      shownRef.current = value;
      setShown(value);
      if (p < 1) frame = requestAnimationFrame(step);
    };
    frame = requestAnimationFrame(step);
    return () => cancelAnimationFrame(frame);
  }, [depth]);

  return shown;
}

/** A tab's label, centred on its panel from where the panel starts, and set
    smaller if it would run into the S or is taller than the panel is wide. */
export function ClassicTabLabel({
  id,
  label,
  side,
  depth
}: {
  id: string;
  label: string;
  side: "left" | "center" | "right";
  depth: number;
}) {
  const shown = useEasedDepth(depth);
  return (
    <TabLabel
      id={id}
      label={label}
      side={side}
      drop={classicLabelDrop(shown)}
      fit={classicLabelEnd(shown)}
      inset={8 / TAB_W}
    />
  );
}

// --- Geometry ---------------------------------------------------------------

type Point = [number, number];
type Cubic = [Point, Point, Point, Point];

const lerp = (a: Point, b: Point, t: number): Point => [
  a[0] + (b[0] - a[0]) * t,
  a[1] + (b[1] - a[1]) * t
];

/** de Casteljau: the cubic cut in two at t. */
function split(c: Cubic, t: number): [Cubic, Cubic] {
  const ab = lerp(c[0], c[1], t);
  const bc = lerp(c[1], c[2], t);
  const cd = lerp(c[2], c[3], t);
  const abc = lerp(ab, bc, t);
  const bcd = lerp(bc, cd, t);
  const p = lerp(abc, bcd, t);
  return [
    [c[0], ab, abc, p],
    [p, bcd, cd, c[3]]
  ];
}

/** The stretch of a cubic between t0 and t1. */
function segment(c: Cubic, t0: number, t1: number): Cubic {
  const tail = t0 > 0 ? split(c, t0)[1] : c;
  if (t1 >= 1) return tail;
  return split(tail, (t1 - t0) / (1 - t0))[0];
}

const reverse = (c: Cubic): Cubic => [c[3], c[2], c[1], c[0]];
const moved = (c: Cubic, dx: number): Cubic =>
  c.map(([x, y]) => [x + dx, y]) as Cubic;

function pointAt(c: Cubic, t: number): Point {
  const u = 1 - t;
  const a = u * u * u;
  const b = 3 * u * u * t;
  const d = 3 * u * t * t;
  const e = t * t * t;
  return [
    a * c[0][0] + b * c[1][0] + d * c[2][0] + e * c[3][0],
    a * c[0][1] + b * c[1][1] + d * c[2][1] + e * c[3][1]
  ];
}

/** The t at which a top-to-bottom edge reaches height y. */
function tAt(c: Cubic, y: number): number {
  let lo = 0;
  let hi = 1;
  for (let i = 0; i < 30; i += 1) {
    const mid = (lo + hi) / 2;
    if (pointAt(c, mid)[1] < y) lo = mid;
    else hi = mid;
  }
  return (lo + hi) / 2;
}

const xAt = (c: Cubic, y: number) => pointAt(c, tAt(c, y))[0];

const n = (v: number) => Math.round(v * 100) / 100;
const pt = ([x, y]: Point) => `${n(x)} ${n(y)}`;
const curve = (c: Cubic) => `C ${pt(c[1])}, ${pt(c[2])}, ${pt(c[3])}`;

type Box = { width: number; height: number; bow: number; overrun: number };

/** The box of the element an SVG fills, kept up to date as it resizes. */
function useHolderBox(ref: RefObject<SVGSVGElement | null>): Box | null {
  const [box, setBox] = useState<Box | null>(null);
  useEffect(() => {
    const holder = ref.current?.parentElement;
    if (!holder) return;
    const measure = () => {
      const style = getComputedStyle(holder);
      setBox({
        width: holder.clientWidth,
        height: holder.clientHeight,
        bow: parseFloat(style.getPropertyValue("--bow")) || 0,
        overrun: parseFloat(style.getPropertyValue("--overrun")) || 0
      });
    };
    measure();
    const observer = new ResizeObserver(measure);
    observer.observe(holder);
    return () => observer.disconnect();
  }, [ref]);
  return box;
}

/**
 * A tab's width at 1280×720, which the console's proportions were measured
 * at. Sizes across a tab scale with its width, sizes down it with the
 * screen's height, so a tall, narrow window keeps the tab's proportions.
 */
const TAB_W = 86;

/**
 * The tab's paths, for a tab on the left rail or the open blade. The right
 * rail draws the same paths mirrored.
 */
function paths(box: Box, depth: number) {
  const { width: w, height: h, bow, overrun: o } = box;
  const kx = w / TAB_W;
  const ky = h / 720;
  const open = Math.max(0, 1 - depth);

  // The outer edge is the ribbon's own curve from blade.css: from --overrun
  // above the tab to --overrun below it, control points --bow-ctl in at a
  // quarter and three quarters of that height. The inner edge is the same
  // curve --bow short of the box's far side.
  const ctl = (bow * 4) / 3;
  const outer: Cubic = [
    [0, -o],
    [ctl, h * 0.25 - o / 2],
    [ctl, h * 0.75 + o / 2],
    [0, h + o]
  ];
  const inner = moved(outer, w - bow);

  // The panel stands 8px in from the strip's outer edge. Above it the strip
  // is narrower on its inner side, flaring into the step: by 13.5px on the
  // rails, where the next tab hides 6px of the gap, and by 9.5px on the
  // open blade's tab, whose gap all shows. The panel's corner is round, 7px;
  // the flare is wider than it is tall, 12px across and 9.5px down on the
  // open blade's tab, 6.5px down on the rails.
  const inset = 8 * kx;
  const neck = (9.5 + 4 * Math.min(1, depth)) * kx;
  const sliver = 9 * kx;
  const rTop = 7 * kx;
  const flareX = 12 * kx;
  const flareY = (9.5 - 3 * Math.min(1, depth)) * kx;

  const panelEdge = moved(outer, inset);
  const neckEdge = moved(inner, -neck);
  const sliverEdge = moved(inner, -sliver);

  const top = h * classicTabTop(depth);
  // The S runs from 62% to 74% of the height, a little lower on the open
  // blade's tab.
  const s1 = h * classicTabS(depth);
  const s2 = h * (0.735 + 0.015 * open);
  const sMid = (s1 + s2) / 2;

  const strip = [
    `M ${pt(outer[0])}`,
    curve(outer),
    `L ${pt(inner[3])}`,
    curve(reverse(inner)),
    "Z"
  ].join(" ");

  // The panel, overrunning the strip's inner edge: the strip clips it.
  const panelTopX = xAt(panelEdge, top);
  const sStart: Point = [xAt(panelEdge, s1), s1];
  const sEnd: Point = [xAt(sliverEdge, s2), s2];
  const s: Cubic = [sStart, [sStart[0], sMid], [sEnd[0], sMid], sEnd];
  const panel = [
    `M ${pt([panelTopX + rTop, top])}`,
    `L ${pt([w + 40, top])}`,
    `L ${pt([w + 40, h + o])}`,
    `L ${pt(sliverEdge[3])}`,
    curve(reverse(segment(sliverEdge, tAt(sliverEdge, s2), 1))),
    curve(reverse(s)),
    curve(reverse(segment(panelEdge, tAt(panelEdge, top + rTop), tAt(panelEdge, s1)))),
    `Q ${pt([panelTopX, top])}, ${pt([panelTopX + rTop, top])}`,
    "Z"
  ].join(" ");

  // The gap above the panel, between the narrower strip and the ribbon's
  // inner edge, flaring into the step as the outline does.
  const neckX = xAt(neckEdge, top);
  const flare = [
    `M ${pt(neckEdge[0])}`,
    curve(segment(neckEdge, 0, tAt(neckEdge, top - flareY))),
    `Q ${pt([neckX, top])}, ${pt([neckX - flareX, top])}`
  ];
  const gap = [...flare, `L ${pt([w + 40, top])}`, `L ${pt([w + 40, -o])}`, "Z"].join(" ");

  // The line round the panel where it meets the pale strip: down the strip's
  // inner edge (the neck, drawn fainter), along the step, round the corner
  // and down the panel's outer side, through the S and down the sliver.
  const neckLine = flare.join(" ");
  const panelLine = [
    `M ${pt([neckX - flareX, top])}`,
    `L ${pt([panelTopX + rTop, top])}`,
    `Q ${pt([panelTopX, top])}, ${pt([xAt(panelEdge, top + rTop), top + rTop])}`,
    curve(segment(panelEdge, tAt(panelEdge, top + rTop), tAt(panelEdge, s1))),
    curve(s),
    curve(segment(sliverEdge, tAt(sliverEdge, s2), 1))
  ].join(" ");

  const outerLine = [`M ${pt(outer[0])}`, curve(outer)].join(" ");
  const innerLine = [`M ${pt(inner[0])}`, curve(inner)].join(" ");
  // Everything beyond the outer edge, where the tab's shadow falls.
  const outside = [
    `M ${pt(outer[0])}`,
    curve(outer),
    `L ${pt([-w, h + o])}`,
    `L ${pt([-w, -o])}`,
    "Z"
  ].join(" ");
  // The panel's outline from just into the S to the foot, which the open
  // tab's reflection follows: its round end gives the reflection its
  // rounded top.
  const glint = s1 + 10 * ky;
  const sGlint = segment(s, tAt(s, glint), 1);
  const reflect = [
    `M ${pt(sGlint[0])}`,
    curve(sGlint),
    curve(segment(sliverEdge, tAt(sliverEdge, s2), 1))
  ].join(" ");

  return {
    strip,
    panel,
    gap,
    neckLine,
    panelLine,
    outline: `${neckLine} ${panelLine}`,
    outerLine,
    innerLine,
    outside,
    reflect,
    kx,
    ky,
    top,
    s1,
    s2,
    glint,
    panelTopX,
    innerTopX: xAt(inner, top)
  };
}

// --- Colours ------------------------------------------------------------------

const hex = (v: number) =>
  Math.round(Math.max(0, Math.min(255, v)))
    .toString(16)
    .padStart(2, "0");

/**
 * The sheet's colour at a shade (0–255). Day's is plain grey, as the
 * console's chrome was; Night's is Night's own slate (blade.css's tab
 * skins), a touch of violet in it.
 */
const sheet = (v: number, night: boolean) =>
  night ? `#${hex(v)}${hex(v - 1)}${hex(v + 8)}` : `#${hex(v)}${hex(v)}${hex(v)}`;

type Side = "left" | "center" | "right";

/**
 * The strip's shade. The light falls from the right: the left rail darkens a
 * step with each blade away from the open one, the right rail stays bright.
 * At night the strips are Night's dark slate, the same way round.
 */
function stripShade(side: Side, depth: number, night: boolean) {
  const away = Math.max(0, Math.min(depth, 4) - 1);
  if (night) return side === "right" ? 0x38 - Math.max(0, depth - 1) : 0x36 - 0x05 * away;
  if (side === "right") return 0xe4 - 2 * Math.max(0, depth - 1);
  return 0xdf - 0x10 * away;
}

/**
 * Down the strip, as [fraction of the screen's height, shade offset]: the
 * left rail's strips darken over their last sixth and lift again at the
 * foot; the right rail's, in the light, keep their shade.
 */
function stripStops(side: Side, night: boolean): [number, number][] {
  if (night) return side === "right" ? [[0, 3], [0.5, 0], [1, -2]] : [[0, 3], [0.5, 0], [1, -6]];
  if (side === "right") return [[0, 5], [0.5, 1], [1, 0]];
  return [[0, 4], [0.5, 0], [0.72, -5], [0.84, -0x12], [0.93, -0x28], [1, -0x1c]];
}

/**
 * Down the panel, as [fraction of the way from its step to the S, shade
 * offset from the strip's], and at the foot. By day the panel is a little
 * darker than its strip, deepest in the shade of the step; at night it is
 * lighter, as Night's label panels are.
 */
function panelStops(night: boolean): { stops: [number, number][]; foot: number } {
  if (night) {
    return { stops: [[0, 0x08], [0.14, 0x0e], [0.45, 0x1a], [0.75, 0x15], [1, 0x11]], foot: 0x09 };
  }
  return { stops: [[0, -0x30], [0.14, -0x24], [0.45, -0x0e], [0.75, -0x15], [1, -0x1a]], foot: -0x26 };
}

/**
 * The outer edge, as [px in from the edge at 1280×720, opacity]: a dark
 * line, then the sheet turning toward the light over the next few pixels.
 * Each is a stroke along the edge, clipped to the strip; they add up.
 */
const EDGE_RAMP: [number, number][] = [
  [9, 0.03],
  [7, 0.052],
  [5.5, 0.087],
  [4, 0.119],
  [3, 0.189],
  [2, 0.25]
];
const EDGE_LINE = 1.5;

/**
 * The shadow a tab throws outward onto the one beneath it, as [px out from
 * its edge at 1280×720, opacity]: over half dark at the edge, a third 4px
 * out, then fading evenly to nothing 20px out, as the console's did. Strokes
 * along the edge every 1.5px, clipped to the outside; a drop-shadow would be
 * heavier to draw and its blur fades too slowly.
 */
const SHADOW_RAMP: [number, number][] = [
  [19.5, 0.016],
  [18, 0.012],
  [16.5, 0.03],
  [15, 0.04],
  [13.5, 0.036],
  [12, 0.043],
  [10.5, 0.036],
  [9, 0.037],
  [7.5, 0.055],
  [6, 0.072],
  [4.5, 0.092],
  [3, 0.194],
  [1.5, 0.256]
];

/** The open tab darkening toward its inner edge, neck and all, as [px in
    from the edge, opacity]. */
const INNER_RAMP: [number, number][] = [
  [19, 0.04],
  [15, 0.0625],
  [11, 0.056],
  [7, 0.082],
  [4.5, 0.103],
  [2.5, 0.214]
];

/** The open tab's reflection along its S, as [px in from the outline,
    opacity]: nearly even for 17px, then gone by 22px, the soft edge of
    glass. */
const GLINT_RAMP: [number, number][] = [
  [22, 0.2],
  [20.5, 0.2],
  [19, 0.2],
  [17, 0.15],
  [12, 0.12],
  [7, 0.1]
];

// --- The tab ------------------------------------------------------------------

export function ClassicTabArt({ id, side, depth }: { id: string; side: Side; depth: number }) {
  const ref = useRef<SVGSVGElement>(null);
  const box = useHolderBox(ref);
  const night = useTheme() === "dark";
  const shown = useEasedDepth(depth);

  const p = box ? paths(box, shown) : null;
  const shade = stripShade(side, shown, night);
  const open = Math.max(0, 1 - shown);
  const ids = {
    clip: `classic-clip-${id}`,
    panel: `classic-panel-clip-${id}`,
    outside: `classic-outside-${id}`,
    fade: `classic-fade-${id}`,
    fill: `classic-fill-${id}`,
    tone: `classic-tone-${id}`,
    glass: `classic-glass-${id}`,
    glint: `classic-glint-${id}`,
    tint: `classic-tint-${id}`
  };

  let defs = null;
  let art = null;
  if (box && p) {
    const { kx, ky, top, s1, s2, glint } = p;
    // Offsets along the panel's gradients, which run from its step to the foot.
    const run = Math.max(1, box.height - top);
    const at = (y: number) => Math.max(0, Math.min(1, (y - top) / run));
    const { stops, foot } = panelStops(night);
    // ...and along the reflection's, from the top of its round end to the
    // foot.
    const glintTop = glint - 24 * kx;
    const glintRun = Math.max(1, box.height + box.overrun - glintTop);
    const along = (y: number) => Math.max(0, Math.min(1, (y - glintTop) / glintRun));

    // The open tab's glass: brightest at the panel's outer top corner, and
    // gone 44px down its outer side but 14px down its inner one, so it
    // never meets the gap above it with an edge.
    const width = Math.max(1, p.innerTopX - p.panelTopX);
    const deep = 44 * ky;
    const shallow = 14 * ky;
    const norm = Math.hypot(deep - shallow, width);
    const reach = (deep * width) / norm;
    const glassEnd: Point = [
      p.panelTopX + (((deep - shallow) / norm) * reach),
      top + (width / norm) * reach
    ];

    defs = (
      <defs>
        <clipPath id={ids.clip}>
          <path d={p.strip} />
        </clipPath>
        <clipPath id={ids.panel}>
          <path d={p.panel} />
        </clipPath>
        <clipPath id={ids.outside}>
          <path d={p.outside} />
        </clipPath>
        {/* The strip catches a little light at its top; on the left rail
            it loses some toward the foot. */}
        <linearGradient id={ids.fade} gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2={box.height}>
          {stripStops(side, night).map(([offset, step]) => (
            <stop key={offset} offset={offset} stopColor={sheet(shade + step, night)} />
          ))}
        </linearGradient>
        <linearGradient id={ids.fill} gradientUnits="userSpaceOnUse" x1="0" y1={top} x2="0" y2={box.height}>
          {stops.map(([along, step]) => (
            <stop key={along} offset={at(top + along * (s1 - top))} stopColor={sheet(shade + step, night)} />
          ))}
          <stop offset="1" stopColor={sheet(shade + foot, night)} />
        </linearGradient>
        {/* The open blade's tab: its tone brighter than the blade's,
            brightest where it bends into the S. */}
        <linearGradient id={ids.tone} gradientUnits="userSpaceOnUse" x1="0" y1={top} x2="0" y2={box.height}>
          <stop offset="0" className="classic-tone-body" />
          <stop offset={at(s1)} className="classic-tone-s" />
          <stop offset="1" className="classic-tone-foot" />
        </linearGradient>
        {/* Its reflection is brightest where the S begins, and fades down
            the sliver below it. */}
        <linearGradient id={ids.glint} gradientUnits="userSpaceOnUse" x1="0" y1={glintTop} x2="0" y2={box.height + box.overrun}>
          <stop offset="0" className="classic-glass" stopOpacity="1" />
          <stop offset={along((s1 + s2) / 2)} className="classic-glass" stopOpacity="0.9" />
          <stop offset={along(s2)} className="classic-glass" stopOpacity="0.55" />
          <stop offset={along(s2 + 40 * ky)} className="classic-glass" stopOpacity="0" />
        </linearGradient>
        <linearGradient
          id={ids.glass}
          gradientUnits="userSpaceOnUse"
          x1={p.panelTopX}
          y1={top}
          x2={glassEnd[0]}
          y2={glassEnd[1]}
        >
          <stop offset="0" className="classic-glass" stopOpacity="0.92" />
          <stop offset="0.5" className="classic-glass" stopOpacity="0.45" />
          <stop offset="1" className="classic-glass" stopOpacity="0" />
        </linearGradient>
        {/* Toward the foot everything takes on the open blade's tone,
            as the console's chrome reflected it. */}
        <linearGradient id={ids.tint} x1="0" y1="0" x2="0" y2="1">
          <stop offset="0.55" className="classic-tint" stopOpacity="0" />
          <stop offset="1" className="classic-tint" stopOpacity="0.2" />
        </linearGradient>
      </defs>
    );

    art = (
      <>
      {/* The tab's shadow on the one beneath it. */}
      <g clipPath={`url(#${ids.outside})`}>
        {SHADOW_RAMP.map(([px, opacity]) => (
          <path
            key={px}
            className="classic-shadow"
            d={p.outerLine}
            strokeWidth={2 * px * kx}
            strokeOpacity={opacity}
          />
        ))}
      </g>
      <g clipPath={`url(#${ids.clip})`}>
        <path d={p.strip} fill={`url(#${ids.fade})`} />
        {/* A bright bevel along the pale side of every line round the
            panel: drawn across the line, then half covered by the gap and
            the panel. */}
        <path className="classic-bevel" d={p.outline} strokeWidth={4.5 * kx} />
        <path d={p.gap} fill={`url(#${ids.fade})`} />
        <path className="classic-neck" d={p.gap} />
        <path d={p.panel} fill={`url(#${ids.fill})`} />
        {open > 0 ? <path className="classic-neck-tone" d={p.gap} opacity={open} /> : null}
        <g clipPath={`url(#${ids.panel})`}>
          {open > 0 ? (
            <g opacity={open}>
              <path d={p.panel} fill={`url(#${ids.tone})`} />
              <path d={p.panel} fill={`url(#${ids.glass})`} />
              {/* A reflection lies along the S where the panel bends,
                  hard by its outline. */}
              {GLINT_RAMP.map(([px, opacity]) => (
                <path
                  key={px}
                  d={p.reflect}
                  fill="none"
                  stroke={`url(#${ids.glint})`}
                  strokeLinecap="round"
                  strokeWidth={2 * px * kx}
                  strokeOpacity={opacity}
                />
              ))}
            </g>
          ) : null}
          {/* The panel's own edge, turning away along its outline. */}
          <path className="classic-panel-edge" d={p.outline} strokeWidth={5 * kx} />
        </g>
        {/* The open tab's inner side, neck and all, turns under the open
            blade into its shade. */}
        {open > 0 ? (
          <g opacity={open}>
            {INNER_RAMP.map(([px, opacity]) => (
              <path
                key={px}
                className="classic-inner-shade"
                d={p.innerLine}
                strokeWidth={2 * px * kx}
                strokeOpacity={opacity}
              />
            ))}
          </g>
        ) : null}
        <rect
          x={-10}
          y={-box.overrun}
          width={box.width + 60}
          height={box.height + box.overrun * 2}
          fill={`url(#${ids.tint})`}
        />
        {EDGE_RAMP.map(([px, opacity]) => (
          <path
            key={px}
            className="classic-edge-ramp"
            d={p.outerLine}
            strokeWidth={2 * px * kx}
            strokeOpacity={opacity}
          />
        ))}
        <path className="classic-edge" d={p.outerLine} strokeWidth={2 * EDGE_LINE * kx} />
        <path className="classic-line" d={p.panelLine} strokeWidth={1.2 * kx} />
        <path className="classic-line classic-line--neck" d={p.neckLine} strokeWidth={1.2 * kx} />
        {open > 0 ? (
          <path className="classic-inner-line" d={p.innerLine} strokeWidth={3 * kx} opacity={open} />
        ) : null}
      </g>
      </>
    );
  }

  return (
    <svg
      ref={ref}
      className="classic-tab absolute inset-0 h-full w-full overflow-visible"
      aria-hidden="true"
    >
      {defs}
      <g transform={side === "right" && box ? `matrix(-1 0 0 1 ${box.width} 0)` : undefined}>{art}</g>
    </svg>
  );
}

// --- The open panel's edges ----------------------------------------------------

/**
 * The open blade darkens toward both its curved edges, as the console's did
 * where it turned away under the tabs: a few strokes along each edge, widest
 * the faintest, clipped to the panel so they shade inward only. Strokes, not
 * a blur, so nothing heavier than a path is drawn as the blades slide.
 */
export function ClassicPanelArt({ id }: { id: string }) {
  const ref = useRef<SVGSVGElement>(null);
  const box = useHolderBox(ref);

  let shape = "";
  let left = "";
  let right = "";
  if (box) {
    const { width: w, height: h, bow, overrun: o } = box;
    const ctl = (bow * 4) / 3;
    // The waist in blade.css: each side bows --bow toward the middle.
    const leftEdge: Cubic = [
      [0, -o],
      [ctl, h * 0.25 - o / 2],
      [ctl, h * 0.75 + o / 2],
      [0, h + o]
    ];
    const rightEdge = leftEdge.map(([x, y]) => [w - x, y]) as Cubic;
    left = [`M ${pt(leftEdge[0])}`, curve(leftEdge)].join(" ");
    right = [`M ${pt(rightEdge[0])}`, curve(rightEdge)].join(" ");
    shape = [left, `L ${pt(rightEdge[3])}`, curve(reverse(rightEdge)), "Z"].join(" ");
  }
  const clip = `classic-panel-${id}`;

  return (
    <svg
      ref={ref}
      className="classic-panel absolute inset-0 h-full w-full overflow-visible"
      aria-hidden="true"
    >
      {box ? (
        <>
          <defs>
            <clipPath id={clip}>
              <path d={shape} />
            </clipPath>
          </defs>
          <g clipPath={`url(#${clip})`}>
            {[4, 10, 18, 28].map((width) => (
              <path key={`l${width}`} className="classic-panel-shade" d={left} strokeWidth={width * 0.6} />
            ))}
            {[4, 10, 18, 28, 40].map((width) => (
              <path key={`r${width}`} className="classic-panel-shade" d={right} strokeWidth={width} />
            ))}
          </g>
        </>
      ) : null}
    </svg>
  );
}
