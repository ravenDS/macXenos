import { useEffect, useLayoutEffect, useRef, useState } from "react";

type Geometry = {
  width: number;
  height: number;
  /** Midway between the tab's paddings, and how far apart they are: the
      ribbon left showing beside the next tab. */
  centre: number;
  visible: number;
  bow: number;
  overrun: number;
};

/** How far a label's glyphs reach above and below their baseline, as
    fractions of the font's size: its own glyphs', or the font's tallest
    and deepest lower case if they reach further, so the labels in one font
    share a baseline. Measured on a canvas, in the text's font. */
function inkOf(text: SVGTextElement, label: string): { above: number; below: number } {
  const style = getComputedStyle(text);
  const context = document.createElement("canvas").getContext("2d");
  let above = 0;
  let below = 0;
  if (context) {
    context.font = `${style.fontStyle} ${style.fontWeight} 100px ${style.fontFamily}`;
    for (const sample of [label, "dfhklt", "gjpqy"]) {
      const metrics = context.measureText(sample);
      above = Math.max(above, (metrics.actualBoundingBoxAscent || 0) / 100);
      below = Math.max(below, (metrics.actualBoundingBoxDescent || 0) / 100);
    }
  }
  // Selawik's, if the canvas could not say.
  return above > 0 ? { above, below } : { above: 0.75, below: 0.24 };
}

/**
 * A tab label that bends with its ribbon. The ribbon's edge is the cubic in
 * blade.css — top to bottom, both control points --bow-ctl toward screen
 * centre at 25% and 75% of the height — so the label runs along that same
 * curve, shifted sideways to the middle of the visible ribbon.
 *
 * SVG paths take pixels, so the tab is measured once mounted. Until then (and
 * in the server HTML) the straight label stands in; it stays afterwards as the
 * button's accessible name.
 */
export function TabLabel({
  id,
  label,
  side,
  drop = 0.215,
  fit,
  inset = 0
}: {
  id: string;
  label: string;
  side: "left" | "center" | "right";
  /** How far down the tab the label starts, as a fraction of its height:
      the straight label's 21.5dvh, unless the theme moves it (classic-tab.tsx). */
  drop?: number;
  /** How far down the tab the label may run, as a fraction of its height,
      when the theme ends its panel there (classic-tab.tsx). A label that
      would run further, or that is taller than its panel is wide, is set
      smaller to fit, down to half its size. Such a label sits on its
      baseline, moved so its glyphs centre on the panel: engines differ on
      where a "central" baseline lies on a path (WebKit leaves the alphabetic
      one on it), and a panel has no room to spare. */
  fit?: number;
  /** How far in from the tab's outer edge the theme's panel starts, as a
      fraction of the tab's width: the label centres on the panel. */
  inset?: number;
}) {
  const ref = useRef<HTMLSpanElement>(null);
  const textRef = useRef<SVGTextElement>(null);
  const [geometry, setGeometry] = useState<Geometry | null>(null);
  // The label's length and font size at full size, and how far its glyphs
  // reach from its baseline, measured only when it has to fit.
  const [full, setFull] = useState({ length: 0, size: 0, above: 0, below: 0 });
  const fits = fit !== undefined;

  useEffect(() => {
    const tab = ref.current?.parentElement;
    if (!tab) return;

    const measure = () => {
      const style = getComputedStyle(tab);
      const width = tab.clientWidth;
      // The label already centres between the tab's paddings, which keep it
      // clear of the neighbouring ribbon; the curve starts from that line.
      const left = parseFloat(style.paddingLeft);
      const right = width - parseFloat(style.paddingRight);
      setGeometry({
        width,
        height: tab.clientHeight,
        centre: (left + right) / 2,
        visible: right - left,
        bow: parseFloat(style.getPropertyValue("--bow")) || 0,
        overrun: parseFloat(style.getPropertyValue("--overrun")) || 0
      });
    };

    measure();
    const observer = new ResizeObserver(measure);
    observer.observe(tab);
    return () => observer.disconnect();
    // Which rail a tab sits in changes its paddings, not its size.
  }, [side]);

  // Measured once per size and text, and again once the fonts are in; the
  // scale it sets is the text's own font size, so it is taken off again.
  useLayoutEffect(() => {
    if (!fits || !geometry) return;
    const measure = () => {
      const text = textRef.current;
      if (!text) return;
      const scale = parseFloat(text.getAttribute("font-size") ?? "") || 1;
      setFull({
        length: text.getComputedTextLength() / scale,
        size: parseFloat(getComputedStyle(text).fontSize) / scale,
        ...inkOf(text, label)
      });
    };
    measure();
    document.fonts?.ready.then(measure);
  }, [fits, geometry, label]);

  const lean = side === "right" ? -1 : 1;
  let scale = 1;
  let shift = 0;
  if (geometry) {
    // The panel: the visible ribbon between the tab's paddings, less the
    // inset, with the label centred on it.
    const panel = geometry.visible - inset * geometry.width;
    shift = (lean * inset * geometry.width) / 2;
    if (fits && full.length > 0) {
      // Across the ribbon the glyphs keep a tenth of the panel clear on
      // either side.
      const along = (geometry.height * (fit - drop)) / full.length;
      const across = (0.8 * panel) / ((full.above + full.below) * full.size);
      scale = Math.max(0.5, Math.min(1, along, across));
      // The path runs top to bottom, so the glyphs' tops face +x: the
      // baseline goes half their reach short of the middle.
      shift -= ((full.above - full.below) / 2) * full.size * scale;
    }
  }

  const pathId = `tab-path-${id}`;
  let path = "";
  if (geometry) {
    // The ribbon's curve runs --overrun past both ends of the tab (see
    // tokens.css), so the path does too.
    const { height: h, bow, overrun: o } = geometry;
    const c = geometry.centre + shift;
    const ctl = c + lean * bow * (4 / 3);
    path = `M ${c} ${-o} C ${ctl} ${h * 0.25 - o / 2}, ${ctl} ${h * 0.75 + o / 2}, ${c} ${h + o}`;
  }

  return (
    <>
      <span
        ref={ref}
        className={`tab-label [writing-mode:vertical-rl] whitespace-nowrap${
          geometry ? " sr-only" : ""
        }`}
      >
        {label}
      </span>
      {geometry ? (
        <svg
          className="tab-curve pointer-events-none absolute inset-0 overflow-visible"
          width={geometry.width}
          height={geometry.height}
          aria-hidden="true"
        >
          <path id={pathId} d={path} fill="none" />
          {/* startOffset is the drop: the path starts --overrun above the
              tab and is all but vertical, so distance along it is height plus
              that overrun. */}
          <text
            ref={textRef}
            dominantBaseline={fits ? "alphabetic" : "central"}
            fontSize={scale < 1 ? `${Math.round(scale * 1000) / 1000}em` : undefined}
          >
            <textPath href={`#${pathId}`} startOffset={geometry.height * drop + geometry.overrun}>
              {label}
            </textPath>
          </text>
        </svg>
      ) : null}
    </>
  );
}
