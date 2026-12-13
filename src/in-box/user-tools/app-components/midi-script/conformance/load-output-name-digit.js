"use strict";

midi.declare({ outputs: ["2notes"] });

function onMessage(m) {
  forward(m);
}
