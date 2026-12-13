"use strict";

// From the MIDI Script contract (section 7). In Patchbay, noteOnCount is one of the patch's memories.
function onMessage(m) {
  if (m.kind === Kind.NoteOn) {
    const count = (shared.noteOnCount ?? 0) + 1;   // starts at 1 when nothing has set it yet
    shared.noteOnCount = count;
    if (count % 100 === 0) {
      m.velocity = 2 ** m.valueBits - 1;           // the top on every 100th note on
    }
  }
  forward(m);
}
