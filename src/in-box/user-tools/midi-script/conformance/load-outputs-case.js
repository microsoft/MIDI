"use strict";

midi.declare({ outputs: ["Notes", "notes"] });

function onMessage(m) {
  forward(m);
}
