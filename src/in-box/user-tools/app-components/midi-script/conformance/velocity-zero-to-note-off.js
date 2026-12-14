"use strict";

// From the MIDI Script contract (section 5.9): some synths and apps don't treat a MIDI 1.0 note on
// with velocity 0 as a note off. This turns it into a real note off, with a release velocity of 64.
function onMessage(m) {
  if (m.kind === Kind.NoteOff && m.protocol === Protocol.Midi1 && m.raw.opcode === 9) {
    m.raw.opcode   = 8;    // note off. Raw writes do exactly what you say.
    m.raw.velocity = 64;   // release velocity
  }
  forward(m);
}
