"use strict";

midi.declare({ outputs: ["a23456789012345678901234567890123"] });

function onMessage(m) {
  forward(m);
}
