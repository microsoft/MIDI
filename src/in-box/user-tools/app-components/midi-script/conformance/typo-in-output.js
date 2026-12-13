"use strict";

midi.declare({ outputs: ["notes", "rest"] });

// A typo: the script meant outputs.notes.
function onMessage(m) {
  forward(m, outputs.nots);
}
