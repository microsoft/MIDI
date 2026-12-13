"use strict";

midi.declare({ outputs: "notes" });

function onMessage(m) {
  forward(m);
}
