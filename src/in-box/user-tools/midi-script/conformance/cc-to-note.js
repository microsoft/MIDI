"use strict";

// From the MIDI Script contract (section 5.9): pads that send control changes 20 to 27 play notes 36 to 43 instead.
const note = midi.newMessage();

function onMessage(m) {
  if (m.kind === Kind.ControlChange && m.controller >= 20 && m.controller <= 27) {
    const pressed = m.value > 0;
    note.reset(pressed ? Kind.NoteOn : Kind.NoteOff, m.protocol);   // same protocol as the control change
    note.group   = m.group;
    note.channel = m.channel;
    note.note    = 36 + (m.controller - 20);
    if (pressed) {
      note.velocity = midi.scaleDown(m.value, m.valueBits, note.valueBits);   // 7 bits to 7, or 32 to 16
    }
    forward(note);                                                   // instead of m
    return;
  }
  forward(m);
}
