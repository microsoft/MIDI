"use strict";

// undefined is the same as leaving a setting out, and the host copies what it needs when declare runs.
const names = ["notes", "rest"];
const settings = { outputs: names, fullScale: undefined, velocityZeroIsNoteOff: undefined };
const returned = midi.declare(settings);
names[0] = "changed";
settings.outputs = ["other"];

function onMessage(m) {
  if (m.note === 1) {
    midi.declare({});                          // works only in top-level code
  }
  m.velocity = returned === undefined ? 1 : 2; // declare returns undefined
  forward(m, outputs.rest);
}
