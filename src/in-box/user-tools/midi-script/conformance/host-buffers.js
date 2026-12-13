"use strict";

// Tries what strict mode and the host forbid, and records each check that went wrong as a bit
// in shared.failures. 0 means every check passed.
const spare = midi.newMessage();

function throwsTypeError(action) {
  try {
    action();
  } catch (e) {
    return e instanceof TypeError;
  }
  return false;
}

function checkHostBuffer(buffer, first) {
  let failures = 0;
  if (buffer.byteLength !== 16) { failures |= first; }
  if (!throwsTypeError(() => buffer.transfer())) { failures |= first << 1; }
  if (!throwsTypeError(() => buffer.transferToFixedLength())) { failures |= first << 2; }
  if (!throwsTypeError(() => buffer.transferToImmutable())) { failures |= first << 3; }
  if (!throwsTypeError(() => buffer.resize(8))) { failures |= first << 4; }
  if (!throwsTypeError(() => buffer.resize(32))) { failures |= first << 5; }
  if (buffer.byteLength !== 16) { failures |= first << 6; }
  return failures;
}

function onMessage(m) {
  const before = m.words[0];
  let failures = 0;

  if (!throwsTypeError(() => Object.defineProperty(m, "extra", { value: 1 }))) { failures |= 1 << 0; }
  if (!throwsTypeError(() => Object.defineProperty(spare, "extra", { value: 1 }))) { failures |= 1 << 1; }
  try { delete m.note; } catch (e) { }
  if (m.note !== 60) { failures |= 1 << 2; }
  if (!throwsTypeError(() => { Kind.NoteOn = 99; })) { failures |= 1 << 3; }
  if (!throwsTypeError(() => { midi.version = 2; })) { failures |= 1 << 4; }

  failures |= checkHostBuffer(m.words.buffer, 1 << 5);       // bits 5 to 11
  failures |= checkHostBuffer(spare.words.buffer, 1 << 12);  // bits 12 to 18

  // A buffer the script makes itself can still grow and shrink, but it can't be transferred either.
  const own = new ArrayBuffer(8, { maxByteLength: 16 });
  own.resize(16);
  if (own.byteLength !== 16) { failures |= 1 << 19; }
  if (!throwsTypeError(() => own.transfer())) { failures |= 1 << 20; }

  // m.words still reads the message, and a view the script makes over its buffer sees it too.
  if (m.words[0] !== before) { failures |= 1 << 21; }
  if (new DataView(m.words.buffer).getUint32(0, true) !== before) { failures |= 1 << 22; }

  shared.failures = failures;
  forward(m);
}
