"use strict";

// Reports how shared.level reads, by writing what it sees into other shared values.
// m.value is the message's main value: a note's velocity, or a control change's value.
function onMessage(m) {
  shared.read = shared.level;
  shared.atSeven = midi.readAt(shared, "level", 7);
  shared.atSixteen = midi.readAt(shared, "level", 16);
  shared.atMessageScale = midi.readAt(shared, "level", m.valueBits);
  shared.sameAsValue = shared.level === m.value ? 1 : 0;
  shared.sameAtMessageScale = midi.readAt(shared, "level", m.valueBits) === m.value ? 1 : 0;
  if (m.kind === Kind.ControlChange) {
    shared.sameAsController = shared.level === m.controller ? 1 : 0;
  }
  forward(m);
}
