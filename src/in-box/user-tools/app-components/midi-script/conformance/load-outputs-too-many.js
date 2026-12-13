"use strict";

midi.declare({ outputs: Array.from({ length: 65 }, (_, i) => "out" + i) });

function onMessage(m) {
  forward(m);
}
