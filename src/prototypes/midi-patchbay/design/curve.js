// PROTOTYPE. Draws the response curve comps from data attributes, and works out the numbers they
// quote, so a picture and the sentence beside it can't disagree.
//
//   <div class="cv" data-size="440" data-points='[[0,0,"c"],[40,70,"s"],[127,127,"c"]]'></div>
//
// A point is [input, output, type, handles]. Input and output run 0 to 127 whichever way the page
// labels them. The type is "c" (corner: straight lines in and out), "s" (smooth: the line leaves
// and arrives along a tangent worked out so the curve never overshoots) or "h" (handles: the
// handles are given as [inDx, inDy, outDx, outDy] from the point). A handle can't reach past the
// neighboring point's input value, and can't leave 0 to 127, so the curve is always a function
// of the input and always stays inside the graph.
//
// Other data attributes: data-selected (a point index), data-others (JSON: [{points, color,
// label}]), data-hist (comma list of bar heights), data-live (an input value), data-livewhole
// (the live message is MIDI 1.0, so its readout is whole numbers), data-tip (a point index, draws
// the drag tooltip), data-color, data-label, data-compact, data-mini, data-fill.
//
// Every number the comps print follows the app's High-resolution values setting (0 to 100% by
// default, or 0 to 127, with 0 to 4 decimal places). The page address chooses it: add
// ?values=127 or ?decimals=3. See fmt().
//
// <span data-eval="cv-main:64"></span> is replaced by what that curve gives for input 64. Also
// data-val and data-pt, described above fillEvaluations().

(function () {
    "use strict";

    const NS = "http://www.w3.org/2000/svg";

    function make(name, attrs, parent) {
        const node = document.createElementNS(NS, name);

        for (const key in attrs || {}) {
            node.setAttribute(key, attrs[key]);
        }

        if (parent) {
            parent.appendChild(node);
        }

        return node;
    }

    const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));

    // The app's "High-resolution values" setting. The default is 0 to 100% with two decimal places.
    // Add ?values=127 to a page's address to see 0 to 127 instead, and ?decimals=0 to 4 to change
    // the decimal places. A MIDI 1.0 message has only 128 steps, so its readouts are whole numbers
    // on either setting, as in traffic windows. Raw values aren't drawn here: the graph and its
    // boxes show 0 to 127 when the setting is Raw, so that is the page above.
    const QUERY = new URLSearchParams(window.location.search);
    const SHOW_PERCENT = QUERY.get("values") !== "127";
    const ASKED_DECIMALS = parseInt(QUERY.get("decimals"), 10);
    const DECIMALS = Number.isNaN(ASKED_DECIMALS) ? 2 : clamp(ASKED_DECIMALS, 0, 4);

    function fmt(value, whole) {
        if (whole) {
            return String(Math.round(value));
        }

        return SHOW_PERCENT ? (value / 127 * 100).toFixed(DECIMALS) + "%" : value.toFixed(DECIMALS);
    }

    // The tangent at each point for "smooth" points: Fritsch and Butland's weighted harmonic mean
    // of the two neighboring slopes, and zero at a peak or a valley, which is what keeps a
    // smooth curve from going past its own points.
    function tangents(points) {
        const n = points.length;
        const h = [];
        const d = [];

        for (let i = 0; i < n - 1; i++) {
            h[i] = points[i + 1][0] - points[i][0];
            d[i] = (points[i + 1][1] - points[i][1]) / h[i];
        }

        const m = new Array(n).fill(0);

        if (n < 2) {
            return m;
        }

        m[0] = d[0];
        m[n - 1] = d[n - 2];

        for (let i = 1; i < n - 1; i++) {
            if (d[i - 1] * d[i] <= 0) {
                m[i] = 0;
                continue;
            }

            const w1 = 2 * h[i] + h[i - 1];
            const w2 = h[i] + 2 * h[i - 1];

            m[i] = (w1 + w2) / (w1 / d[i - 1] + w2 / d[i]);
        }

        return m;
    }

    // One cubic Bezier per gap between two points: [x0, y0, x1, y1, x2, y2, x3, y3].
    function segments(points) {
        const m = tangents(points);
        const out = [];

        for (let i = 0; i < points.length - 1; i++) {
            const a = points[i];
            const b = points[i + 1];
            const dx = b[0] - a[0];
            let leave = [0, 0];
            let arrive = [0, 0];

            if (a[2] === "s") {
                leave = [dx / 3, m[i] * dx / 3];
            } else if (a[2] === "h") {
                const g = a[3] || [0, 0, dx / 3, 0];
                leave = [clamp(g[2], 0, dx), g[3]];
            }

            if (b[2] === "s") {
                arrive = [-dx / 3, -m[i + 1] * dx / 3];
            } else if (b[2] === "h") {
                const g = b[3] || [-dx / 3, 0, 0, 0];
                arrive = [clamp(g[0], -dx, 0), g[1]];
            }

            // Both handles may not cross each other, or the curve could double back.
            if (leave[0] > dx + arrive[0]) {
                const middle = (leave[0] + dx + arrive[0]) / 2;
                leave[0] = middle;
                arrive[0] = middle - dx;
            }

            out.push([
                a[0], a[1],
                a[0] + leave[0], clamp(a[1] + leave[1], 0, 127),
                b[0] + arrive[0], clamp(b[1] + arrive[1], 0, 127),
                b[0], b[1]]);
        }

        return out;
    }

    function bezier(s, t) {
        const u = 1 - t;
        const a = u * u * u;
        const b = 3 * u * u * t;
        const c = 3 * u * t * t;
        const d = t * t * t;

        return [a * s[0] + b * s[2] + c * s[4] + d * s[6], a * s[1] + b * s[3] + c * s[5] + d * s[7]];
    }

    // What the curve gives for an input. The x of each piece only ever goes forward, so a
    // bisection finds the right t.
    function evalAt(points, x) {
        const segs = segments(points);

        for (const s of segs) {
            if (x >= s[0] - 1e-9 && x <= s[6] + 1e-9) {
                let lo = 0;
                let hi = 1;

                for (let i = 0; i < 40; i++) {
                    const mid = (lo + hi) / 2;

                    if (bezier(s, mid)[0] < x) {
                        lo = mid;
                    } else {
                        hi = mid;
                    }
                }

                return clamp(bezier(s, (lo + hi) / 2)[1], 0, 127);
            }
        }

        return x;
    }

    function pathOf(points, px, py) {
        const segs = segments(points);
        let d = `M${px(segs[0][0]).toFixed(2)},${py(segs[0][1]).toFixed(2)}`;

        for (const s of segs) {
            d += ` C${px(s[2]).toFixed(2)},${py(s[3]).toFixed(2)} ${px(s[4]).toFixed(2)},${py(s[5]).toFixed(2)} ${px(s[6]).toFixed(2)},${py(s[7]).toFixed(2)}`;
        }

        return d;
    }

    function label(parent, x, y, text, anchor, color, size) {
        const node = make("text", {
            x, y, fill: color || "rgba(255,255,255,.54)", "font-size": size || 10.5,
            "font-family": "Segoe UI Variable Text, Segoe UI, sans-serif", "text-anchor": anchor || "start"
        }, parent);

        node.textContent = text;

        return node;
    }

    function draw(host) {
        const size = parseFloat(host.dataset.size || "300");
        const mini = host.dataset.mini === "1";
        const compact = host.dataset.compact === "1";
        const percent = SHOW_PERCENT;
        const color = host.dataset.color || "#60CDFF";
        const points = JSON.parse(host.dataset.points);
        const others = host.dataset.others ? JSON.parse(host.dataset.others) : [];
        const selected = host.dataset.selected === undefined ? -1 : parseInt(host.dataset.selected, 10);

        const ml = mini ? 2 : compact ? 28 : 38;
        const mr = mini ? 2 : compact ? 10 : 16;
        const mt = mini ? 2 : compact ? 10 : 16;
        const mb = mini ? 2 : compact ? 24 : 34;
        const gw = size - ml - mr;
        const gh = gw;
        const width = size;
        const height = gh + mt + mb;

        const px = v => ml + v / 127 * gw;
        const py = v => mt + gh - v / 127 * gh;

        host.style.width = width + "px";
        host.style.height = height + "px";
        host.innerHTML = "";

        const svg = make("svg", { width, height, viewBox: `0 0 ${width} ${height}` }, host);
        svg.style.display = "block";

        make("rect", {
            x: ml, y: mt, width: gw, height: gh, rx: mini ? 3 : 4,
            fill: "rgba(0,0,0,.26)", stroke: "rgba(255,255,255,.12)", "stroke-width": 1
        }, svg);

        // Grid, with the labels the app would show.
        const ticks = percent ? [0, 25, 50, 75, 100] : [0, 32, 64, 96, 127];

        if (!mini) {
            for (const tick of ticks) {
                const v = percent ? tick / 100 * 127 : tick;

                if (tick !== 0 && tick !== ticks[ticks.length - 1]) {
                    make("line", { x1: px(v), y1: mt, x2: px(v), y2: mt + gh, stroke: "rgba(255,255,255,.075)" }, svg);
                    make("line", { x1: ml, y1: py(v), x2: ml + gw, y2: py(v), stroke: "rgba(255,255,255,.075)" }, svg);
                }

                const text = percent ? tick + "%" : String(tick);

                label(svg, px(v), mt + gh + (compact ? 14 : 17), text, "middle");
                label(svg, ml - (compact ? 8 : 10), py(v) + 3.5, text, "end");
            }

            label(svg, ml + gw, mt + gh + (compact ? 28 : 31), "In", "end", "rgba(255,255,255,.7)", 11);
            label(svg, ml + 2, mt - 6, "Out", "start", "rgba(255,255,255,.7)", 11);
        } else {
            make("line", { x1: px(63.5), y1: mt, x2: px(63.5), y2: mt + gh, stroke: "rgba(255,255,255,.06)" }, svg);
            make("line", { x1: ml, y1: py(63.5), x2: ml + gw, y2: py(63.5), stroke: "rgba(255,255,255,.06)" }, svg);
        }

        // How hard the player has been playing: bars along the bottom.
        if (host.dataset.hist) {
            const bars = host.dataset.hist.split(",").map(Number);
            const peak = Math.max(...bars);
            const barWidth = gw / bars.length;

            bars.forEach((value, i) => {
                const h = value / peak * gh * 0.26;

                make("rect", {
                    x: ml + i * barWidth + 1, y: mt + gh - h, width: Math.max(1, barWidth - 2), height: h,
                    fill: "rgba(255,255,255,.10)", rx: 1
                }, svg);
            });
        }

        // The straight line, for comparison.
        make("line", {
            x1: px(0), y1: py(0), x2: px(127), y2: py(127),
            stroke: "rgba(255,255,255,.34)", "stroke-width": 1, "stroke-dasharray": mini ? "2 3" : "4 4"
        }, svg);

        for (const other of others) {
            make("path", {
                d: pathOf(other.points, px, py), fill: "none", stroke: other.color,
                "stroke-width": mini ? 1.4 : 1.8, opacity: .55, "stroke-linejoin": "round"
            }, svg);

            if (other.label) {
                const at = other.labelAt || 112;
                const x = px(at);
                const y = py(evalAt(other.points, at));

                make("rect", { x: x - 10, y: y - 21, width: 20, height: 15, rx: 7.5, fill: "#2B2B2B", stroke: other.color, "stroke-width": 1.4, opacity: .85 }, svg);
                label(svg, x, y - 10, other.label, "middle", other.color, 10.5).setAttribute("font-weight", "600");
            }
        }

        const d = pathOf(points, px, py);

        if (host.dataset.fill === "1") {
            make("path", {
                d: `${d} L${px(127)},${py(0)} L${px(0)},${py(0)} Z`, fill: color, opacity: .07, stroke: "none"
            }, svg);
        }

        make("path", {
            d, fill: "none", stroke: color, "stroke-width": mini ? 1.8 : 2.6,
            "stroke-linejoin": "round", "stroke-linecap": "round"
        }, svg);

        if (host.dataset.label) {
            const at = parseFloat(host.dataset.labelAt || "112");
            const x = px(at);
            const y = py(evalAt(points, at));

            make("rect", { x: x - 10, y: y - 21, width: 20, height: 15, rx: 7.5, fill: "#2B2B2B", stroke: color, "stroke-width": 1.8 }, svg);
            label(svg, x, y - 10, host.dataset.label, "middle", color, 10.5).setAttribute("font-weight", "600");
        }

        // Guides from the selected point to both axes.
        if (selected >= 0 && !mini) {
            const p = points[selected];

            make("line", { x1: px(p[0]), y1: py(p[1]), x2: px(p[0]), y2: mt + gh, stroke: color, opacity: .45, "stroke-dasharray": "2 3" }, svg);
            make("line", { x1: ml, y1: py(p[1]), x2: px(p[0]), y2: py(p[1]), stroke: color, opacity: .45, "stroke-dasharray": "2 3" }, svg);
        }

        // Handles of the selected point, with a line back to it.
        if (selected >= 0 && !mini && points[selected][2] === "h") {
            const p = points[selected];
            const segs = segments(points);
            const before = segs[selected - 1];
            const after = segs[selected];
            const ends = [];

            if (before) {
                ends.push([before[4], before[5]]);
            }

            if (after) {
                ends.push([after[2], after[3]]);
            }

            for (const e of ends) {
                make("line", { x1: px(p[0]), y1: py(p[1]), x2: px(e[0]), y2: py(e[1]), stroke: "#FFFFFF", opacity: .6, "stroke-width": 1.2 }, svg);
                make("rect", {
                    x: px(e[0]) - 4.5, y: py(e[1]) - 4.5, width: 9, height: 9, fill: "#FFFFFF", stroke: "#1C1C1C", "stroke-width": 1.4,
                    transform: `rotate(45 ${px(e[0])} ${py(e[1])})`
                }, svg);
            }
        }

        // The points.
        points.forEach((p, i) => {
            const isSelected = i === selected;
            const radius = mini ? 2.2 : compact ? (isSelected ? 6 : 4.6) : (isSelected ? 8 : 6);

            if (mini) {
                make("circle", { cx: px(p[0]), cy: py(p[1]), r: radius, fill: color }, svg);
                return;
            }

            if (isSelected) {
                make("circle", { cx: px(p[0]), cy: py(p[1]), r: radius + 5, fill: color, opacity: .2 }, svg);
            }

            if (p[2] === "s") {
                make("circle", { cx: px(p[0]), cy: py(p[1]), r: radius, fill: isSelected ? color : "#1E1E1E", stroke: color, "stroke-width": 2 }, svg);
            } else {
                const half = radius * 0.92;

                make("rect", {
                    x: px(p[0]) - half, y: py(p[1]) - half, width: half * 2, height: half * 2, rx: 2,
                    fill: isSelected ? color : "#1E1E1E", stroke: color, "stroke-width": 2
                }, svg);
            }
        });

        // The drag tooltip.
        if (host.dataset.tip !== undefined && !mini) {
            const p = points[parseInt(host.dataset.tip, 10)];
            const text = `In ${fmt(p[0])} · Out ${fmt(p[1])}`;
            const w = text.length * 6.4 + 16;
            const x = clamp(px(p[0]) - w - 12, ml + 2, ml + gw - w - 2);
            const y = clamp(py(p[1]) - 32, mt + 2, mt + gh - 30);

            make("rect", { x, y, width: w, height: 22, rx: 4, fill: "#3A3A3A", stroke: "rgba(255,255,255,.2)" }, svg);
            label(svg, x + 8, y + 15, text, "start", "#FFFFFF", 11.5);
        }

        // Where the last note landed.
        if (host.dataset.live !== undefined && !mini) {
            const inValue = parseFloat(host.dataset.live);
            const outValue = evalAt(points, inValue);
            const x = px(inValue);
            const y = py(outValue);
            const hot = "#FF8A65";

            make("line", { x1: x, y1: mt + gh, x2: x, y2: y, stroke: hot, "stroke-dasharray": "3 3", opacity: .85 }, svg);
            make("line", { x1: ml, y1: y, x2: x, y2: y, stroke: hot, "stroke-dasharray": "3 3", opacity: .85 }, svg);
            make("circle", { cx: x, cy: y, r: 6, fill: hot, stroke: "#1C1C1C", "stroke-width": 1.5 }, svg);

            const whole = host.dataset.livewhole === "1";
            const text = `In ${fmt(inValue, whole)} → Out ${fmt(outValue, whole)}`;
            const w = text.length * 6.2 + 16;
            const bx = clamp(x + 12, ml + 2, ml + gw - w - 2);
            const by = clamp(y + 14, mt + 2, mt + gh - 26);

            make("rect", { x: bx, y: by, width: w, height: 22, rx: 4, fill: "#3A2B26", stroke: hot, "stroke-width": 1 }, svg);
            label(svg, bx + 8, by + 15, text, "start", "#FFD9CC", 11.5);
        }
    }

    // A piano keyboard, 128 keys, with some of them lit. Same drawing as the note filter comp.
    function keyboard(host) {
        const lit = host.dataset.lit || "all";
        const range = lit.startsWith("range:") ? lit.slice(6).split("-").map(Number) : null;
        const white = 75;
        const widthOf = host.clientWidth / white;
        const keys = document.createElement("div");

        keys.className = "keys";
        keys.style.height = (host.dataset.height || 44) + "px";
        host.innerHTML = "";
        host.appendChild(keys);

        const isLit = (note, isBlack) =>
            lit === "all" ? true : lit === "white" ? !isBlack : lit === "black" ? isBlack
            : range ? note >= range[0] && note <= range[1] : false;

        const blacks = [];
        let index = 0;

        for (let note = 0; note < 128; note++) {
            const isBlack = [1, 3, 6, 8, 10].includes(note % 12);

            if (isBlack) {
                blacks.push({ x: index * widthOf - widthOf * 0.32, on: isLit(note, true) });
                continue;
            }

            const key = document.createElement("div");

            key.className = "w" + (isLit(note, false) ? " in" : "");
            key.style.left = index * widthOf + "px";
            key.style.width = widthOf + "px";
            keys.appendChild(key);
            index++;
        }

        for (const b of blacks) {
            const key = document.createElement("div");

            key.className = "b" + (b.on ? " in" : "");
            key.style.left = b.x + "px";
            key.style.width = widthOf * 0.64 + "px";
            keys.appendChild(key);
        }
    }

    // Text that has to agree with a curve, in whichever unit the app is set to:
    //   data-eval="cv-main:64"        what the curve gives for an input of 64 (add :whole for MIDI 1.0)
    //   data-val="64"                 the number 64 itself, as the setting shows it (add :whole)
    //   data-pt="cv-main:2:in"        input (or :out) of point 2, counting from 0
    function fillEvaluations() {
        document.querySelectorAll("[data-eval]").forEach(span => {
            const [id, input, whole] = span.dataset.eval.split(":");
            const points = JSON.parse(document.getElementById(id).dataset.points);

            span.textContent = fmt(evalAt(points, parseFloat(input)), whole === "whole");
        });

        document.querySelectorAll("[data-val]").forEach(span => {
            const [value, whole] = span.dataset.val.split(":");

            span.textContent = fmt(parseFloat(value), whole === "whole");
        });

        document.querySelectorAll("[data-pt]").forEach(span => {
            const [id, index, side, whole] = span.dataset.pt.split(":");
            const points = JSON.parse(document.getElementById(id).dataset.points);

            span.textContent = fmt(points[parseInt(index, 10)][side === "in" ? 0 : 1], whole === "whole");
        });

        // The setting's name for the choice, as the Settings page words it.
        document.querySelectorAll("[data-unit]").forEach(span => {
            const places = ["no decimal places", "one decimal place", "two decimal places", "three decimal places", "four decimal places"][DECIMALS];

            span.textContent = (SHOW_PERCENT ? "0-100%" : "0-127") + " (" + places + ")";
        });
    }

    window.CurveMath = { segments, evalAt, tangents };

    window.addEventListener("load", () => {
        document.querySelectorAll(".cv").forEach(draw);
        document.querySelectorAll(".kbd").forEach(keyboard);
        fillEvaluations();
    });
})();
