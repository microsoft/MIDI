"use strict";

// The same report as scale.js, with fullScale on.
midi.declare({ fullScale: true });

function onMessage(m) {
  shared.read = shared.level;
  shared.atSeven = midi.readAt(shared, "level", 7);
  shared.sameAsValue = shared.level === m.value ? 1 : 0;
  if (m.kind === Kind.ControlChange) {
    shared.sameAsController = shared.level === m.controller ? 1 : 0;
  }
  forward(m);
}
