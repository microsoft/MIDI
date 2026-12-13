"use strict";

// The first script in the MIDI Script contract (section 1): every note up an octave.
function onMessage(m) {
  if (m.kind === Kind.NoteOn || m.kind === Kind.NoteOff) {
    if (m.note > 115) { return; }   // 116 + 12 would pass 127: drop the note on and its note off together
    m.note = m.note + 12;
  }
  forward(m);
}
