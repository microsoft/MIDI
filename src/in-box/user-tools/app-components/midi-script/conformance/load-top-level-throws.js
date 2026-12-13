"use strict";

throw new Error("at load");

function onMessage(m) {
  forward(m);
}
