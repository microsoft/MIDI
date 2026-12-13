"use strict";

// For devices that depend on the difference, such as Mackie Control surfaces, which use a note on
// with velocity 0 to turn a light off. Every note on moves up one, and gets velocity 0.
midi.declare({ velocityZeroIsNoteOff: false });

function onMessage(m) {
  if (m.kind === Kind.NoteOn) {
    m.note = m.note + 1;
    m.velocity = 0;        // stores 0: it doesn't make the message a note off
  }
  forward(m);
}
