"use strict";

midi.declare({ outputs: [] });

function onMessage(m) {
  forward(m);
}
