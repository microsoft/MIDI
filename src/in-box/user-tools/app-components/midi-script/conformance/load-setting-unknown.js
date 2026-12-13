"use strict";

midi.declare({ speed: 2 });

function onMessage(m) {
  forward(m);
}
