"use strict";

// A control change sets a run value, changes the words, forwards and then throws.
// Everything else goes on unchanged.
function onMessage(m) {
  if (m.kind === Kind.ControlChange) {
    run.octave = 2;
    m.controller = 1;
    forward(m);
    throw new Error("on purpose");
  }
  forward(m);
}
