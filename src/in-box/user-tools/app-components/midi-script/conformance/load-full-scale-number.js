"use strict";

midi.declare({ fullScale: 1 });

function onMessage(m) {
  forward(m);
}
