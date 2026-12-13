"use strict";

midi.declare({ outputs: [1] });

function onMessage(m) {
  forward(m);
}
