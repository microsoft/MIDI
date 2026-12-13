"use strict";

// velocityZeroIsNoteOff is on, as it is by default. A MIDI 1.0 note on with velocity 0 reads as a note off.
function onMessage(m) {
  if (m.kind === Kind.NoteOff) {
    m.velocity = 100;      // ignored and counted on a MIDI 1.0 note on with velocity 0
    m.note = m.note + 1;   // changing the note still works
  }
  forward(m);
}
