"use strict";

// Counts its calls in a let variable and in shared, sets a run value, and forwards the message.
// The timing cases set how long each call takes on the fake clock.
let calls = 0;

function onMessage(m) {
  calls = calls + 1;
  shared.calls = calls;
  run.octave = 3;
  forward(m);
}
