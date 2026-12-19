// PROTOTYPE. Draws the chord wheel in comp 14 (and the Multitool sketch) from data-* attributes, and
// copies the repeated window header into each frame. Nothing here is product code.
//
// A wheel position is "ring:place": ring M (major), m (minor) or d (diminished); place 0 to 11
// round the circle of fifths, 0 at the top for C and clockwise by fifths (1 is G, 11 is F).
//
//   data-mode     chords (three rings) or keys (two rings, the Multitool's wheel today)
//   data-size     width and height in pixels
//   data-fn       the key's own chords and their job: "M:0:home,M:1:tension,..."
//   data-current  the chord being edited (or the key, in keys mode)
//   data-labels   a label to show instead of the triad name: "m:11:Dm7"
//   data-rank     numbered suggestions: "M:1:1,d:0:2"
//   data-star     suggestions from outside the key: "m:8,M:10"
//   data-near     softly lit (keys mode: the key's neighbors)
//   data-hover    outlined, as under the pointer
//   data-playing  ringed in green, as the chord playing now
//   data-center   one or two lines for the middle, split with "|"

(function () {
    const NS = "http://www.w3.org/2000/svg";
    const FLAT = "\u266D";
    const SHARP = "\u266F";
    const LABELS = {
        M: ["C", "G", "D", "A", "E", "B", "F" + SHARP, "D" + FLAT, "A" + FLAT, "E" + FLAT, "B" + FLAT, "F"],
        m: ["Am", "Em", "Bm", "F" + SHARP + "m", "C" + SHARP + "m", "G" + SHARP + "m", "E" + FLAT + "m", "B" + FLAT + "m", "Fm", "Cm", "Gm", "Dm"],
        d: ["B\u00B0", "F" + SHARP + "\u00B0", "C" + SHARP + "\u00B0", "G" + SHARP + "\u00B0", "D" + SHARP + "\u00B0", "A" + SHARP + "\u00B0", "F\u00B0", "C\u00B0", "G\u00B0", "D\u00B0", "A\u00B0", "E\u00B0"],
    };
    const JOB = { home: "#6CCB5F", away: "#60CDFF", tension: "#FFB547" };
    const FONT = "Segoe UI Variable Text, Segoe UI, sans-serif";

    function el(name, attrs, parent) {
        const e = document.createElementNS(NS, name);

        for (const [k, v] of Object.entries(attrs || {})) {
            e.setAttribute(k, v);
        }

        if (parent) {
            parent.appendChild(e);
        }

        return e;
    }

    function parseMap(text) {
        const map = new Map();

        (text || "").split(",").map(s => s.trim()).filter(Boolean).forEach(s => {
            const parts = s.split(":");
            map.set(parts[0] + ":" + parts[1], parts.length > 2 ? parts.slice(2).join(":") : true);
        });

        return map;
    }

    function withAlpha(hex, alpha) {
        const n = parseInt(hex.slice(1), 16);
        return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${alpha})`;
    }

    function sector(cx, cy, r1, r2, a0, a1) {
        const at = (r, a) => `${(cx + r * Math.cos(a)).toFixed(2)},${(cy + r * Math.sin(a)).toFixed(2)}`;
        return `M${at(r1, a0)} L${at(r2, a0)} A${r2},${r2} 0 0 1 ${at(r2, a1)} L${at(r1, a1)} A${r1},${r1} 0 0 0 ${at(r1, a0)} Z`;
    }

    function drawWheel(host) {
        const size = Number(host.dataset.size || 300);
        const keys = host.dataset.mode === "keys";
        const svg = el("svg", { width: size, height: size, viewBox: `0 0 ${size} ${size}`, role: "img" }, host);
        const cx = size / 2, cy = size / 2, R = size / 2 - 3;
        const rings = keys
            ? [["M", .63, 1, 15], ["m", .36, .63, 12]]
            : [["M", .72, 1, 14], ["m", .5, .72, 12], ["d", .3, .5, 10]];
        const inner = keys ? .36 : .3;
        const fn = parseMap(host.dataset.fn);
        const rank = parseMap(host.dataset.rank);
        const star = parseMap(host.dataset.star);
        const near = parseMap(host.dataset.near);
        const labels = parseMap(host.dataset.labels);
        const current = host.dataset.current || "";
        const hover = host.dataset.hover || "";
        const playing = host.dataset.playing || "";
        const half = 15 * Math.PI / 180;

        rings.forEach(([ring, f0, f1, fontSize]) => {
            for (let place = 0; place < 12; place++) {
                const id = ring + ":" + place;
                const mid = (-90 + place * 30) * Math.PI / 180;
                const r1 = R * f0, r2 = R * f1;
                let fill = "rgba(255,255,255,0.035)";
                let ink = "rgba(255,255,255,0.5)";
                let weight = 400;
                const job = fn.get(id);

                if (job) {
                    fill = withAlpha(JOB[job], .22);
                    ink = "#FFFFFF";
                    weight = 600;
                }

                if (near.has(id)) {
                    fill = "rgba(96,205,255,0.18)";
                    ink = "#FFFFFF";
                }

                if (id === current) {
                    fill = "#60CDFF";
                    ink = "#000000";
                    weight = 700;
                }

                el("path", { d: sector(cx, cy, r1, r2, mid - half, mid + half), fill, stroke: "#262626", "stroke-width": 2 }, svg);

                if (id === hover) {
                    el("path", { d: sector(cx, cy, r1 + 2, r2 - 2, mid - half + .025, mid + half - .025), fill: "rgba(255,255,255,0.10)", stroke: "#FFFFFF", "stroke-width": 1.5 }, svg);
                }

                if (id === playing) {
                    el("path", { d: sector(cx, cy, r1 + 2, r2 - 2, mid - half + .025, mid + half - .025), fill: "none", stroke: "#6CCB5F", "stroke-width": 2 }, svg);
                }

                const rl = (r1 + r2) / 2;
                const text = el("text", {
                    x: (cx + rl * Math.cos(mid)).toFixed(2), y: (cy + rl * Math.sin(mid) + fontSize * .36).toFixed(2),
                    "text-anchor": "middle", "font-size": fontSize, "font-weight": weight, fill: ink, "font-family": FONT,
                }, svg);
                text.textContent = labels.get(id) || LABELS[ring][place];

                if (rank.has(id)) {
                    const a = mid + half * .8, r = r2 - 7;
                    const bx = cx + r * Math.cos(a), by = cy + r * Math.sin(a);
                    el("circle", { cx: bx.toFixed(2), cy: by.toFixed(2), r: 6, fill: "#FFFFFF", stroke: "#262626", "stroke-width": 1.5 }, svg);
                    const n = el("text", { x: bx.toFixed(2), y: (by + 3).toFixed(2), "text-anchor": "middle", "font-size": 8.5, "font-weight": 700, fill: "#000", "font-family": FONT }, svg);
                    n.textContent = rank.get(id);
                }

                if (star.has(id)) {
                    const a = mid + half * .8, r = r2 - 7;
                    const s = el("text", {
                        x: (cx + r * Math.cos(a)).toFixed(2), y: (cy + r * Math.sin(a) + 4).toFixed(2),
                        "text-anchor": "middle", "font-size": 11, fill: "#E8A2FF", "font-family": FONT,
                    }, svg);
                    s.textContent = "\u2605";
                }
            }
        });

        el("circle", { cx, cy, r: R * inner - 2, fill: "rgba(255,255,255,0.05)", stroke: "rgba(255,255,255,0.14)" }, svg);
        const lines = (host.dataset.center || "").split("|").filter(Boolean);

        lines.forEach((line, i) => {
            const y = cy + (i - (lines.length - 1) / 2) * 15 + 4;
            const t = el("text", {
                x: cx, y, "text-anchor": "middle", "font-size": i === 0 ? 13 : 10, "font-weight": i === 0 ? 600 : 400,
                fill: i === 0 ? "#FFFFFF" : "rgba(255,255,255,0.6)", "font-family": FONT,
            }, svg);
            t.textContent = line;
        });
    }

    function copyParts() {
        document.querySelectorAll("[data-ce-copy]").forEach(target => {
            const source = document.getElementById(target.dataset.ceCopy);

            if (source) {
                target.innerHTML = source.innerHTML;
            }
        });
    }

    // With ?check, adds this page's own problems to the report seq.js writes: text cut off in the
    // chord editor's parts, and anything outside its window or overlapping its neighbor.
    function check() {
        const pre = document.getElementById("report");

        if (!pre) {
            return;
        }

        const report = JSON.parse(pre.textContent);
        const name = e => e.textContent.trim().replace(/\s+/g, " ").slice(0, 50);
        const texts = ".ce-tile .n, .ce-tile .r, .ce-tile .w, .ce-pad .n, .ce-pad .r, .ce-pad .f, .ce-chip, .ce-blk, .ce-big, " +
            ".ce-props .k, .ce-props .v, .ce-count, .ce-cap, .ce-line, .ce-lane-l, .ce-view, .ce-prog .t, .ce-fits, .ce-chord .n, .ce-head .nm, " +
            ".ce-head .sb, .ce-keyband, .ce-clip, .ce-sect-head, .ce-fn, .ce-legend, .ce-fillbar";

        document.querySelectorAll(texts).forEach(e => {
            if (getComputedStyle(e).display !== "inline" && e.scrollWidth > e.clientWidth + 1) {
                report.problems.push(`cut off: "${name(e)}"`);
            }
        });

        document.querySelectorAll(".ce-win").forEach(win => {
            const w = win.getBoundingClientRect();

            win.querySelectorAll(".ce-body > *, .ce-tile, .ce-pad, .ce-prog, .ce-chip").forEach(e => {
                const r = e.getBoundingClientRect();

                if (r.height > 0 && (r.bottom > w.bottom - 1 || r.right > w.right - 1)) {
                    report.problems.push(`outside the chord editor: "${name(e)}"`);
                }
            });

            win.querySelectorAll(".ce-group .ce-ctl, .ce-ghead, .ce-card").forEach(row => {
                const box = row.closest(".ce-box").getBoundingClientRect();

                [...row.children].forEach(e => {
                    if (e.getBoundingClientRect().right > box.right - 1) {
                        report.problems.push(`spills out of its box: "${name(e)}"`);
                    }
                });
            });
        });

        document.querySelectorAll(".ce-tiles, .ce-pads, .ce-chips, .ce-blocks").forEach(box => {
            const b = box.getBoundingClientRect();

            [...box.children].forEach(e => {
                if (e.getBoundingClientRect().right > b.right + 1) {
                    report.problems.push(`spills out of its row: "${name(e)}"`);
                }
            });
        });

        pre.textContent = JSON.stringify(report);
    }

    // A chord box the way the Multitool's ChordPictures draws one: low string on the left, the nut
    // at the top, x over a string that isn't played and o over an open one. data-box is the shape
    // in a line of text, low string first ("xx0211").
    function drawChordBox(host) {
        const shape = host.dataset.box || "";
        const w = Number(host.dataset.width || 110), h = Number(host.dataset.height || 130);
        const svg = el("svg", { width: w, height: h, viewBox: `0 0 ${w} ${h}`, role: "img" }, host);
        const strings = shape.length, frets = 4;
        const left = 14, right = w - 14, top = 30, bottom = h - 10;
        const sx = i => left + i * (right - left) / (strings - 1);
        const fy = f => top + f * (bottom - top) / frets;
        const ink = "rgba(255,255,255,0.7)";

        const title = el("text", { x: w / 2, y: 11, "text-anchor": "middle", "font-size": 11, "font-weight": 600, fill: "#FFFFFF", "font-family": FONT }, svg);
        title.textContent = host.dataset.name || "";
        el("line", { x1: left, y1: top, x2: right, y2: top, stroke: "#FFFFFF", "stroke-width": 3 }, svg);

        for (let f = 1; f <= frets; f++) {
            el("line", { x1: left, y1: fy(f), x2: right, y2: fy(f), stroke: ink, "stroke-width": 1 }, svg);
        }

        for (let i = 0; i < strings; i++) {
            el("line", { x1: sx(i), y1: top, x2: sx(i), y2: bottom, stroke: ink, "stroke-width": 1 }, svg);
            const fret = shape[i];

            if (fret === "x" || fret === "0") {
                const mark = el("text", { x: sx(i), y: top - 5, "text-anchor": "middle", "font-size": 10, fill: ink, "font-family": FONT }, svg);
                mark.textContent = fret === "x" ? "\u00D7" : "\u25CB";
            } else {
                el("circle", { cx: sx(i), cy: (fy(Number(fret)) + fy(Number(fret) - 1)) / 2, r: 5.5, fill: "#60CDFF" }, svg);
            }
        }
    }

    // Theory terms off: every [data-plain] inside a [data-terms="plain"] frame shows its plain
    // words instead, and the frame's Theory terms switch shows off.
    function applyTerms() {
        document.querySelectorAll('[data-terms="plain"]').forEach(root => {
            root.querySelectorAll("[data-plain]").forEach(e => { e.textContent = e.dataset.plain; });
            root.querySelectorAll(".ce-terms .toggle-sw").forEach(t => t.classList.add("off"));
        });
    }

    document.addEventListener("DOMContentLoaded", () => {
        copyParts();
        applyTerms();
        document.querySelectorAll("[data-wheel]").forEach(drawWheel);
        document.querySelectorAll("[data-box]").forEach(drawChordBox);
    });

    if (location.search.includes("check") && document.fonts) {
        document.fonts.ready.then(() => setTimeout(check, 50));
    }
})();
