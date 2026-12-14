"use strict";

// Each note number tries one thing a script can't do to a host object (contract section 15.15).
const spare = midi.newMessage();

function onMessage(m) {
  switch (m.note) {
    case 0: m.velcity = 100; break;          // a misspelled field
    case 1: m.raw.velcity = 100; break;      // a misspelled raw field
    case 2: outputs.notThere = 1; break;
    case 3: run.notThere = 1; break;
    case 4: shared.notThere = 1; break;
    case 5: host.notThere = 1; break;
    case 6: spare.velcity = 100; break;      // a message the script made
    case 7: m.getBits = null; break;         // writing over a method
    case 8: m.wordCount = 1; break;          // a read-only field
    case 9: if (m.velcity === undefined) { m.velocity = 1; } break;   // reading a name that isn't there
    case 10: m.words[4] = 1; break;          // past the end of a typed array
  }
  forward(m);
}
