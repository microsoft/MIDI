"use strict";

midi.declare({ clock: { source: "own", ticksPerQuarter: 4 } });

function onMessage(m) {
  forward(m);
}
