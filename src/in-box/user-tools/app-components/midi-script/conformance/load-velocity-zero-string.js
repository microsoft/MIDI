"use strict";

midi.declare({ velocityZeroIsNoteOff: "true" });

function onMessage(m) {
  forward(m);
}
