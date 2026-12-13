"use strict";

midi.declare({ FullScale: true });

function onMessage(m) {
  forward(m);
}
