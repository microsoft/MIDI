// PROTOTYPE. Comps 10 to 12: drawings for the redesigned generator panels. Each host element says
// what to draw with data- attributes, so the HTML stays readable. Uses svgEl from seq.js.

const GEN = (() => {
    const css = name => getComputedStyle(document.documentElement).getPropertyValue(name).trim();
    const C = () => ({
        text: css("--text"), text2: css("--text2"), text3: css("--text3"), accent: css("--accent"),
        stroke: css("--stroke-strong"), divider: css("--divider"), lane: css("--lane-bg"), card: css("--card-alt"),
        mute: css("--mute"), rec: css("--rec"), play: css("--play"),
    });

    function svgIn(host, w, h) {
        const svg = svgEl("svg", { width: w, height: h, viewBox: `0 0 ${w} ${h}` }, host);
        svg.style.display = "block";
        return svg;
    }

    function text(svg, x, y, s, attrs) {
        const t = svgEl("text", Object.assign({ x, y, "font-size": 11, fill: C().text3, "font-family": "Segoe UI Variable Text, Segoe UI" }, attrs || {}), svg);
        t.textContent = s;
        return t;
    }

    // ---- the stroke lane: one cell a step, a picture of what the letter does

    const strokeKinds = {
        D: { glyph: "down", loud: 1 }, U: { glyph: "up", loud: 1 }, d: { glyph: "down", loud: .55 }, u: { glyph: "up", loud: .55 },
        x: { glyph: "mute", loud: .6 }, R: { glyph: "rasg", loud: 1 }, T: { glyph: "trem", loud: .9 }, B: { glyph: "bass", loud: .85 },
        P: { glyph: "pinch", loud: .9 }, G: { glyph: "gliss-up", loud: .8 }, g: { glyph: "gliss-down", loud: .8 },
        "1": { glyph: "string", loud: .8, n: 1 }, "2": { glyph: "string", loud: .8, n: 2 }, "3": { glyph: "string", loud: .8, n: 3 }, "4": { glyph: "string", loud: .8, n: 4 },
        X: { glyph: "hit", loud: 1 }, "-": { glyph: "rest", loud: 0 },
    };

    function drawGlyph(svg, kind, cx, cy, size, color, soft) {
        const c = C();
        const s = size;
        const opacity = soft ? .62 : 1;
        const line = (x1, y1, x2, y2, w) => svgEl("line", { x1, y1, x2, y2, stroke: color, "stroke-width": w || 2.4, "stroke-linecap": "round", opacity }, svg);
        const head = (x, y, up) => svgEl("path", { d: up ? `M${x - s * .28} ${y + s * .3} L${x} ${y} L${x + s * .28} ${y + s * .3}` : `M${x - s * .28} ${y - s * .3} L${x} ${y} L${x + s * .28} ${y - s * .3}`, stroke: color, "stroke-width": 2.4, fill: "none", "stroke-linecap": "round", "stroke-linejoin": "round", opacity }, svg);

        switch (kind.glyph) {
            case "down": line(cx, cy - s * .55, cx, cy + s * .55); head(cx, cy + s * .55, false); break;
            case "up": line(cx, cy + s * .55, cx, cy - s * .55); head(cx, cy - s * .55, true); break;
            case "mute": line(cx - s * .32, cy - s * .32, cx + s * .32, cy + s * .32); line(cx + s * .32, cy - s * .32, cx - s * .32, cy + s * .32); break;
            case "rasg": for (let i = 0; i < 4; i++) { line(cx - s * .42 + i * s * .28, cy - s * .5, cx - s * .42 + i * s * .28, cy + s * .35, 1.8); } head(cx, cy + s * .58, false); break;
            case "trem": for (let i = 0; i < 6; i++) { line(cx - s * .5 + i * s * .2, cy + (i % 2 ? -1 : 1) * s * .35, cx - s * .5 + (i + 1) * s * .2, cy + (i % 2 ? 1 : -1) * s * .35, 1.8); } break;
            case "bass": svgEl("circle", { cx, cy: cy + s * .25, r: s * .22, fill: color, opacity }, svg); line(cx + s * .22, cy + s * .25, cx + s * .22, cy - s * .55, 1.8); break;
            case "pinch": svgEl("circle", { cx: cx - s * .2, cy: cy + s * .3, r: s * .17, fill: color, opacity }, svg); svgEl("circle", { cx: cx + s * .2, cy: cy - s * .3, r: s * .17, fill: color, opacity }, svg); break;
            case "gliss-up": svgEl("path", { d: `M${cx - s * .5} ${cy + s * .5} Q${cx} ${cy + s * .4} ${cx + s * .45} ${cy - s * .5}`, stroke: color, "stroke-width": 2, fill: "none", opacity }, svg); head(cx + s * .45, cy - s * .5, true); break;
            case "gliss-down": svgEl("path", { d: `M${cx - s * .5} ${cy - s * .5} Q${cx} ${cy - s * .4} ${cx + s * .45} ${cy + s * .5}`, stroke: color, "stroke-width": 2, fill: "none", opacity }, svg); head(cx + s * .45, cy + s * .5, false); break;
            case "string": text(svg, cx, cy + 5, String(kind.n), { "text-anchor": "middle", "font-size": 15, "font-weight": 700, fill: color }); break;
            case "hit": svgEl("rect", { x: cx - s * .4, y: cy - s * .4, width: s * .8, height: s * .8, rx: 3, fill: color, opacity }, svg); break;
            case "rest": line(cx - s * .3, cy, cx + s * .3, cy, 1.6); break;
        }
    }

    // A lane of steps. data-pattern, data-steps-per-beat, data-beats, data-ring ("ring" or a percent),
    // data-levels "normal,soft" in percent, data-selected (a step index), data-height.
    function strokeLane(host) {
        const c = C();
        const pattern = host.dataset.pattern;
        const perBeat = Number(host.dataset.stepsPerBeat || 2);
        const w = host.clientWidth || Number(host.dataset.width);
        const h = Number(host.dataset.height || 190);
        const svg = svgIn(host, w, h);
        const axis = 46;
        const steps = pattern.length;
        const cell = (w - axis) / steps;
        const laneTop = 18, laneH = h - 18 - 58, ringTop = laneTop + laneH + 10, ringH = 22;
        const [normal, soft] = (host.dataset.levels || "80,50").split(",").map(Number);
        const selected = host.dataset.selected === undefined ? -1 : Number(host.dataset.selected);

        // Beat numbers along the top.
        for (let i = 0; i < steps; i++) {
            const x = axis + i * cell;

            if (i % perBeat === 0) {
                text(svg, x + 4, 12, String(i / perBeat + 1), { fill: c.text2, "font-weight": 600 });
            } else {
                text(svg, x + 4, 12, "&", { fill: c.text3 });
            }
        }

        // The cells.
        for (let i = 0; i < steps; i++) {
            const x = axis + i * cell;
            const k = host.dataset.mode === "hits"
                ? (pattern[i] === "X" ? strokeKinds.X : pattern[i] === "x" ? { glyph: "hit", loud: .55 } : strokeKinds["-"])
                : (strokeKinds[pattern[i]] || strokeKinds["-"]);
            svgEl("rect", { x: x + 2, y: laneTop, width: cell - 4, height: laneH, rx: 5, fill: i % perBeat === 0 ? c.lane : "transparent", stroke: i === selected ? c.accent : c.divider, "stroke-width": i === selected ? 2 : 1 }, svg);

            if (k.loud > 0) {
                // How loud, as a bar from the bottom, with the stroke's picture on top.
                const level = (k.loud >= .99 ? normal : k.loud < .7 ? soft : normal * k.loud) / 100;
                const barH = (laneH - 8) * level;
                svgEl("rect", { x: x + 8, y: laneTop + laneH - 4 - barH, width: cell - 16, height: barH, rx: 3, fill: c.accent, opacity: .16 }, svg);
                drawGlyph(svg, k, x + cell / 2, laneTop + laneH / 2 - 4, Math.min(cell * .55, 30), pattern[i] === "x" && host.dataset.mode !== "hits" ? c.mute : c.accent, k.loud < .7);
            }
        }

        // The two loudness levels, as lines across the lane with handles on the axis.
        const levelY = p => laneTop + laneH - 4 - (laneH - 8) * p / 100;
        [[normal, (host.dataset.levelNames || "Strokes,Soft").split(",")[0], 1], [soft, (host.dataset.levelNames || "Strokes,Soft").split(",")[1], .6]].forEach(([p, label, o]) => {
            const y = levelY(p);
            svgEl("line", { x1: axis - 4, y1: y, x2: w, y2: y, stroke: c.accent, "stroke-width": 1, "stroke-dasharray": "3 4", opacity: .55 * o }, svg);
            svgEl("path", { d: `M${axis - 12} ${y - 6} L${axis - 3} ${y} L${axis - 12} ${y + 6} Z`, fill: c.accent, opacity: o }, svg);
            text(svg, 0, y + 4, `${label}`, { "font-size": 10, fill: c.text3 });
            text(svg, 0, y + 15, `${p}%`, { "font-size": 10, fill: c.text2 });
        });

        // How long each stroke sounds.
        text(svg, 0, ringTop + 15, "Sounds", { "font-size": 10, fill: c.text3 });
        const ring = host.dataset.ring || "ring";
        const starts = [...pattern].map((ch, i) => ({ ch, i })).filter(s => (strokeKinds[s.ch] || {}).loud > 0);

        starts.forEach((s, n) => {
            const next = n + 1 < starts.length ? starts[n + 1].i : steps;
            const muted = s.ch === "x" && host.dataset.mode !== "hits";
            const len = ring === "ring" && !muted ? (next - s.i) : (muted ? .2 : Number(ring) / 100);
            const x = axis + s.i * cell + 4;
            const bw = Math.max(6, len * cell - 8);
            svgEl("rect", { x, y: ringTop, width: bw, height: ringH, rx: 4, fill: muted ? c.mute : c.accent, opacity: muted ? .55 : .38 }, svg);

            if (n === 0 && ring !== "ring") {
                svgEl("rect", { x: x + bw - 3, y: ringTop - 3, width: 6, height: ringH + 6, rx: 2, fill: c.text }, svg);
            }
        });
    }

    // ---- the strum curve: when each string sounds, a beat line, loudness per string, loose ghosts

    function curveAt(shape, x, bend) {
        const b = .2 + bend * 1.8;

        switch (shape) {
            case "speedingup": return 1 - Math.pow(1 - x, 1 + b);
            case "slowingdown": return Math.pow(x, 1 + b);
            case "ease": return x < .5 ? Math.pow(2 * x, 1 + b) / 2 : 1 - Math.pow(2 - 2 * x, 1 + b) / 2;
            case "rake": return x < .6 ? x / .6 * .85 : .85 + (x - .6) / .4 * .15;
            default: return x;
        }
    }

    // data-shape, data-strings, data-spread (ms), data-most, data-bend (0-1), data-lands
    // (first|middle|last), data-tilt (-50..50), data-loose (0-100), data-bass (on|off)
    function strumCurve(host) {
        const c = C();
        const w = host.clientWidth || Number(host.dataset.width);
        const h = Number(host.dataset.height || 250);
        const svg = svgIn(host, w, h);
        const strings = Number(host.dataset.strings || 6);
        const spread = Number(host.dataset.spread || 35), most = Number(host.dataset.most || 150);
        const bend = Number(host.dataset.bend || .5), tilt = Number(host.dataset.tilt || 0) / 50, loose = Number(host.dataset.loose || 0) / 100;
        const shape = host.dataset.shape || "speedingup";
        const lands = host.dataset.lands || "first";
        const left = 70, right = 92, top = 22, bottom = 34;
        const usable = w - left - right;
        const rowGap = (h - top - bottom) / (strings - 1);
        const names = ["E", "A", "D", "G", "B", "E"];
        const at = i => spread * curveAt(shape, i / (strings - 1), bend);
        const shift = lands === "middle" ? at(Math.floor((strings - 1) / 2)) : lands === "last" ? at(strings - 1) : 0;
        const xOf = ms => left + (ms - shift + most * .25) / (most * 1.25) * usable;

        svgEl("rect", { x: 0, y: 0, width: w, height: h, rx: 6, fill: c.lane }, svg);

        // Milliseconds along the bottom.
        for (let ms = -40; ms <= most; ms += 20) {
            const x = xOf(ms + shift);

            if (x < left - 2 || x > w - right + 2) {
                continue;
            }

            svgEl("line", { x1: x, y1: top - 6, x2: x, y2: h - bottom + 4, stroke: c.divider }, svg);
            text(svg, x, h - bottom + 18, ms === 0 ? "0" : `${ms}`, { "text-anchor": "middle", "font-size": 10 });
        }

        text(svg, w - right + 8, h - bottom + 18, "ms", { "font-size": 10 });

        // The strings, lowest at the bottom, named.
        for (let i = 0; i < strings; i++) {
            const y = h - bottom - rowGap * i;
            svgEl("line", { x1: left - 8, y1: y, x2: w - right + 6, y2: y, stroke: c.text3, opacity: .35 }, svg);
            text(svg, left - 26, y + 4, names[i] || String(i + 1), { "font-size": 11, fill: c.text2 });
        }

        // The beat: the strum's first, middle or last note lands on it.
        const beatX = xOf(shift);
        svgEl("line", { x1: beatX, y1: top - 14, x2: beatX, y2: h - bottom + 6, stroke: c.play, "stroke-width": 2 }, svg);
        text(svg, beatX + 5, top - 6, "Beat", { "font-size": 10, fill: c.play, "font-weight": 600 });

        // Ghost strums: how far a loose hand wanders.
        if (loose > 0) {
            const rnd = mulberry32(7);

            for (let g = 0; g < 5; g++) {
                const off = (rnd() - .5) * 2 * loose * 14, stretch = 1 + (rnd() - .5) * loose * .5;
                let prev = null;

                for (let i = 0; i < strings; i++) {
                    const p = { x: xOf(at(i) * stretch + off), y: h - bottom - rowGap * i };

                    if (prev) {
                        svgEl("line", { x1: prev.x, y1: prev.y, x2: p.x, y2: p.y, stroke: c.accent, opacity: .16, "stroke-width": 1.2 }, svg);
                    }

                    prev = p;
                }
            }
        }

        // Each string's note, joined along the shape; the dot's size is how loud it is.
        let prev = null, last = null;

        for (let i = 0; i < strings; i++) {
            const x = xOf(at(i)), y = h - bottom - rowGap * i;
            const loud = Math.max(.25, Math.min(1, .7 + tilt * (.5 - i / (strings - 1))));

            if (prev) {
                svgEl("line", { x1: prev.x, y1: prev.y, x2: x, y2: y, stroke: c.accent, "stroke-width": 1.6, opacity: .6 }, svg);
            }

            const bassPinned = host.dataset.bass === "on" && i === 0;
            svgEl("circle", { cx: bassPinned ? beatX : x, cy: y, r: 3 + loud * 5, fill: bassPinned ? c.play : c.accent }, svg);
            prev = { x, y };
            last = { x, y };
        }

        // The handle that sets how long the strum takes, and the bend handle in the middle.
        svgEl("circle", { cx: last.x, cy: last.y, r: 9, fill: "none", stroke: c.text, "stroke-width": 1.8 }, svg);
        text(svg, last.x + 14, last.y + 4, `${spread} ms`, { "font-size": 12, fill: c.text, "font-weight": 600 });
        const mid = Math.floor((strings - 1) / 2);
        const bx = xOf(at(mid)), by = h - bottom - rowGap * mid;
        svgEl("rect", { x: bx - 6, y: by - 6, width: 12, height: 12, rx: 2, fill: "none", stroke: c.text, "stroke-width": 1.6, transform: `rotate(45 ${bx} ${by})` }, svg);
        text(svg, bx + 12, by - 8, `Bend ${Math.round(bend * 100)}%`, { "font-size": 10, fill: c.text2 });

        // Loudness across the strings: a slope to drag, at the right.
        const sx = w - right + 34, sTop = top, sBot = h - bottom;
        svgEl("line", { x1: sx, y1: sTop, x2: sx, y2: sBot, stroke: c.divider, "stroke-width": 6, "stroke-linecap": "round" }, svg);
        const ty = (sTop + sBot) / 2 - tilt * (sBot - sTop) / 2;
        svgEl("circle", { cx: sx, cy: ty, r: 7, fill: c.text }, svg);
        text(svg, sx - 26, sTop - 8, "Louder", { "font-size": 10 });
        text(svg, sx - 4, ty + 22, `${Math.round(tilt * 50)}%`, { "font-size": 10, fill: c.text2 });
    }

    // ---- a guitar or ukulele neck: capo, where the shapes stay, the chord being played

    // data-strings, data-frets, data-capo, data-position, data-shape "x32010" (fret per string, low
    // first, x muted), data-chord
    function neck(host) {
        const c = C();
        const w = host.clientWidth || Number(host.dataset.width);
        const h = Number(host.dataset.height || 112);
        const svg = svgIn(host, w, h);
        const strings = Number(host.dataset.strings || 6), frets = Number(host.dataset.frets || 9);
        const capo = Number(host.dataset.capo || 0), position = Number(host.dataset.position || 0);
        const shape = host.dataset.shape || "x32010";
        const left = 18, right = 8, top = 22, bottom = 18;
        const fw = (w - left - right) / frets, sg = (h - top - bottom) / (strings - 1);
        const yOf = s => h - bottom - s * sg;
        const xOf = f => left + (f - .5) * fw;

        svgEl("rect", { x: left, y: top - 6, width: w - left - right, height: h - top - bottom + 12, rx: 3, fill: c.card, stroke: c.divider }, svg);

        // Where the shapes stay: a window of four frets.
        const from = Math.max(capo, position);
        svgEl("rect", { x: left + from * fw, y: top - 8, width: fw * 4, height: h - top - bottom + 16, rx: 4, fill: c.accent, opacity: .12, stroke: c.accent, "stroke-opacity": .5 }, svg);
        text(svg, left + from * fw + 4, 12, from === 0 ? "Open shapes" : `Shapes near fret ${from}`, { "font-size": 10, fill: c.accent, "font-weight": 600 });

        svgEl("line", { x1: left, y1: top - 6, x2: left, y2: h - bottom + 6, stroke: c.text2, "stroke-width": 4 }, svg);

        for (let f = 1; f <= frets; f++) {
            svgEl("line", { x1: left + f * fw, y1: top - 6, x2: left + f * fw, y2: h - bottom + 6, stroke: c.text3, opacity: .5 }, svg);

            if ([3, 5, 7, 9].includes(f)) {
                svgEl("circle", { cx: left + (f - .5) * fw, cy: h - 6, r: 2.5, fill: c.text3 }, svg);
            }
        }

        for (let s = 0; s < strings; s++) {
            svgEl("line", { x1: left, y1: yOf(s), x2: w - right, y2: yOf(s), stroke: c.text2, "stroke-width": 1 + (strings - s) * .2, opacity: .7 }, svg);
        }

        if (capo > 0) {
            svgEl("rect", { x: left + capo * fw - 5, y: top - 10, width: 10, height: h - top - bottom + 20, rx: 4, fill: c.text }, svg);
            text(svg, left + capo * fw - 12, h - 1, `Capo ${capo}`, { "font-size": 10, fill: c.text });
        }

        [...shape].forEach((ch, s) => {
            const y = yOf(s);

            if (ch === "x") {
                text(svg, left - 13, y + 4, "×", { "font-size": 12, fill: c.mute });
            } else if (ch === "0") {
                svgEl("circle", { cx: left - 9 + (capo ? capo * fw : 0), cy: y, r: 4, fill: "none", stroke: c.accent, "stroke-width": 1.5 }, svg);
            } else {
                svgEl("circle", { cx: xOf(Number(ch) + capo), cy: y, r: 6, fill: c.accent }, svg);
            }
        });
    }

    // ---- a keyboard across the whole range, with the notes a part plays lit

    // data-low, data-high (note numbers shown), data-notes "48,55,60,64" lit, data-from/data-to a
    // bracket for the range a part reaches, data-mark a single note, data-height
    function miniKeys(host) {
        const c = C();
        const w = host.clientWidth || Number(host.dataset.width);
        const h = Number(host.dataset.height || 54);
        const svg = svgIn(host, w, h);
        const low = Number(host.dataset.low || 24), high = Number(host.dataset.high || 96);
        const lit = (host.dataset.notes || "").split(",").filter(Boolean).map(Number);
        const isBlackKey = n => [1, 3, 6, 8, 10].includes(n % 12);
        const whites = [];

        for (let n = low; n <= high; n++) {
            if (!isBlackKey(n)) {
                whites.push(n);
            }
        }

        const kw = w / whites.length;
        const top = host.dataset.from ? 14 : 2;
        const kh = h - top - 2;
        const xOfWhite = n => whites.indexOf(n) * kw;

        if (host.dataset.from) {
            const a = xOfWhite(Number(host.dataset.from) - (isBlackKey(Number(host.dataset.from)) ? 1 : 0));
            const b = xOfWhite(Number(host.dataset.to) - (isBlackKey(Number(host.dataset.to)) ? 1 : 0)) + kw;
            svgEl("path", { d: `M${a + 1} 11 L${a + 1} 4 L${b - 1} 4 L${b - 1} 11`, stroke: c.accent, fill: "none", "stroke-width": 1.5 }, svg);
        }

        whites.forEach((n, i) => {
            const on = lit.includes(n);
            svgEl("rect", { x: i * kw + .5, y: top, width: kw - 1, height: kh, rx: 1.5, fill: on ? c.accent : "#E9E9E9", stroke: "#00000040" }, svg);

            if (n % 12 === 0) {
                text(svg, i * kw + 2, top + kh - 3, `C${n / 12 - 2 + 1 - 1}`, { "font-size": Math.min(9, kw * .8), fill: on ? "#000" : "#555" });
            }
        });

        for (let n = low; n <= high; n++) {
            if (isBlackKey(n)) {
                const x = xOfWhite(n - 1) + kw * .68;
                svgEl("rect", { x, y: top, width: kw * .64, height: kh * .6, rx: 1, fill: lit.includes(n) ? c.accent : "#1B1B1B" }, svg);
            }
        }

        if (host.dataset.mark) {
            const m = Number(host.dataset.mark);
            const x = isBlackKey(m) ? xOfWhite(m - 1) + kw : xOfWhite(m) + kw / 2;
            svgEl("circle", { cx: x, cy: top + kh - 8, r: 4, fill: c.rec }, svg);
        }
    }

    // ---- small pictures for tiles

    // data-kind: guitar, ukulele, piano, harp, written, and for Block chords and the arpeggiator,
    // a list of lit rows on a five-line ladder: data-lit "0,2,4"; data-contour "0,1,2,3,2,1"
    function tilePic(host) {
        const c = C();
        const w = Number(host.dataset.width || 64), h = Number(host.dataset.height || 34);
        const svg = svgIn(host, w, h);
        const kind = host.dataset.kind;
        const stroke = host.closest(".sel") ? c.accent : c.text2;

        if (kind === "guitar" || kind === "ukulele") {
            const n = kind === "guitar" ? 6 : 4;
            svgEl("rect", { x: 4, y: 6, width: w - 8, height: h - 12, rx: 3, fill: "none", stroke: c.divider }, svg);

            for (let i = 0; i < n; i++) {
                svgEl("line", { x1: 4, y1: 8 + i * (h - 16) / (n - 1), x2: w - 4, y2: 8 + i * (h - 16) / (n - 1), stroke, opacity: .8 }, svg);
            }

            for (let f = 1; f < 4; f++) {
                svgEl("line", { x1: 4 + f * (w - 8) / 4, y1: 6, x2: 4 + f * (w - 8) / 4, y2: h - 6, stroke: c.text3, opacity: .6 }, svg);
            }
        } else if (kind === "piano") {
            for (let i = 0; i < 9; i++) {
                svgEl("rect", { x: 3 + i * (w - 6) / 9, y: 4, width: (w - 6) / 9 - 1, height: h - 8, rx: 1, fill: "#E9E9E9" }, svg);
            }

            [0, 1, 3, 4, 5, 7].forEach(i => svgEl("rect", { x: 3 + (i + .7) * (w - 6) / 9, y: 4, width: (w - 6) / 9 * .6, height: (h - 8) * .6, fill: "#1B1B1B" }, svg));
        } else if (kind === "harp") {
            svgEl("path", { d: `M8 ${h - 4} L8 4 Q${w / 2} 2 ${w - 8} ${h * .45} L${w - 8} ${h - 4} Z`, fill: "none", stroke, "stroke-width": 1.4 }, svg);

            for (let i = 1; i < 8; i++) {
                const x = 8 + i * (w - 16) / 8;
                svgEl("line", { x1: x, y1: h - 4, x2: x, y2: 4 + (x - 8) / (w - 16) * h * .45, stroke, opacity: .7 }, svg);
            }
        } else if (kind === "written") {
            for (let i = 0; i < 5; i++) {
                svgEl("line", { x1: 4, y1: 7 + i * 5, x2: w - 4, y2: 7 + i * 5, stroke: c.text3, opacity: .6 }, svg);
            }

            [[20, 22], [20, 17], [20, 12]].forEach(([x, y]) => svgEl("ellipse", { cx: x, cy: y, rx: 4, ry: 3, fill: stroke }, svg));
            [[42, 22], [42, 14]].forEach(([x, y]) => svgEl("ellipse", { cx: x, cy: y, rx: 4, ry: 3, fill: stroke }, svg));
        } else if (host.dataset.lit !== undefined) {
            const lit = host.dataset.lit.split(",").filter(Boolean).map(Number);
            const rows = Number(host.dataset.rows || 4);
            const gap = (h - 8) / (rows - 1);

            for (let i = 0; i < rows; i++) {
                const y = h - 4 - i * gap;
                const on = lit.includes(i);
                svgEl("line", { x1: 6, y1: y, x2: w - 6, y2: y, stroke: c.divider }, svg);
                svgEl("rect", { x: w / 2 - 12, y: y - 3, width: 24, height: 6, rx: 3, fill: on ? stroke : "none", stroke: on ? stroke : c.text3, opacity: on ? 1 : .45 }, svg);
            }

            if (host.dataset.label) {
                text(svg, 4, 10, host.dataset.label, { "font-size": 9 });
            }
        } else if (host.dataset.contour !== undefined) {
            const pts = host.dataset.contour.split(",").map(Number);
            const most = Math.max(...pts, 1);
            const step = (w - 12) / Math.max(1, pts.length - 1);
            const d = pts.map((p, i) => `${i ? "L" : "M"}${6 + i * step} ${h - 5 - p / most * (h - 10)}`).join(" ");
            svgEl("path", { d, stroke, fill: "none", "stroke-width": 1.6, "stroke-linejoin": "round" }, svg);
            pts.forEach((p, i) => svgEl("circle", { cx: 6 + i * step, cy: h - 5 - p / most * (h - 10), r: 2.4, fill: stroke }, svg));
        }
    }

    // ---- a piano roll preview of one pass (Block chords, arpeggiator)

    // data-hits "0:48,55,60,64:4|4:..." start beat:notes:length beats; data-beats
    function passRoll(host) {
        const c = C();
        const w = host.clientWidth || Number(host.dataset.width);
        const h = Number(host.dataset.height || 120);
        const svg = svgIn(host, w, h);
        const beats = Number(host.dataset.beats || 16);
        const hits = host.dataset.hits.split("|").map(s => { const [b, n, l] = s.split(":"); return { b: Number(b), n: n.split(",").map(Number), l: Number(l) }; });
        const all = hits.flatMap(x => x.n);
        const lo = Math.min(...all) - 2, hi = Math.max(...all) + 2;
        const yOf = n => h - 6 - (n - lo) / (hi - lo) * (h - 12);
        svgEl("rect", { x: 0, y: 0, width: w, height: h, rx: 6, fill: c.lane }, svg);

        for (let b = 0; b <= beats; b++) {
            svgEl("line", { x1: b * w / beats, y1: 0, x2: b * w / beats, y2: h, stroke: c.divider, "stroke-width": b % 4 === 0 ? 1.5 : .6 }, svg);
        }

        hits.forEach(x => x.n.forEach(n => svgEl("rect", { x: x.b * w / beats + 1, y: yOf(n) - 3, width: Math.max(3, x.l * w / beats - 2), height: 6, rx: 2, fill: c.accent }, svg)));

        (host.dataset.chords || "").split("|").filter(Boolean).forEach(s => {
            const [b, name] = s.split(":");
            text(svg, Number(b) * w / beats + 4, 12, name, { "font-size": 11, fill: c.text2, "font-weight": 600 });
        });
    }

    function drawAll() {
        document.querySelectorAll("[data-gen]").forEach(host => {
            const kind = host.dataset.gen;
            ({ lane: strokeLane, curve: strumCurve, neck, keys: miniKeys, pic: tilePic, roll: passRoll })[kind](host);
        });
    }

    // Extra checks for these comps: text cut off in a field, a card spilling out of its column.
    function check() {
        const pre = document.getElementById("report");

        if (!pre) {
            return;
        }

        const report = JSON.parse(pre.textContent);
        document.querySelectorAll(".gp-note .t, .gp-seg > div, .gp-tile, .gp-title, .gp-form > .l").forEach(el => {
            if (el.offsetParent !== null && el.scrollWidth > el.clientWidth + 1) {
                report.problems.push(`cut off: "${el.textContent.trim().replace(/\s+/g, " ").slice(0, 50)}"`);
            }
        });
        document.querySelectorAll(".gp-col, .gp-panel").forEach(col => {
            const r = col.getBoundingClientRect();
            [...col.children].forEach(ch => {
                const cr = ch.getBoundingClientRect();

                if (cr.height > 0 && (cr.bottom > r.bottom + 1 || cr.right > r.right + 1)) {
                    report.problems.push(`spills out of its column: "${ch.textContent.trim().replace(/\s+/g, " ").slice(0, 50)}"`);
                }
            });
        });
        pre.textContent = JSON.stringify(report);
    }

    return { drawAll, check };
})();

document.addEventListener("DOMContentLoaded", () => GEN.drawAll());

if (document.fonts) {
    document.fonts.ready.then(() => setTimeout(GEN.check, 0));
}
