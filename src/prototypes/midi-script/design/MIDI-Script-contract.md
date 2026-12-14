# MIDI Script: contract (draft 0.5)

**Status:** draft for review. Nothing here is built yet. Numbers marked *proposed* are starting points to measure, not promises.

**Who this is for.** You know C, C++ or C#, and maybe not JavaScript. Every idea below has a short piece of code, and the JavaScript parts are explained in terms you already know.

**What it covers.** One small scripting contract for changing MIDI 1.0 and MIDI 2.0 messages (Universal MIDI Packets, UMP) in real time. The first home is the script step in Windows MIDI Patchbay. Windows MIDI Sequencer comes next. Windows MIDI Glass and other hosts come later.

**What it doesn't cover.** How a patch or sequence file stores a script. That belongs in each app's own guide, and [MIDI-Script-file-format.md](MIDI-Script-file-format.md) sets it out for Patchbay and the Sequencer. The editor. Delayed sends. A purpose-built engine (section 17 explains how this contract keeps that door open).

**Versions.** v1 is version 1, the first one. v2 comes next, and v3 after that. Each section says which one it is.

**How to use this document to build.** Sections 1 to 14 explain each idea with code. Section 15 has the exact rules for the edge cases. Where the two seem to differ, section 15 wins. Section 19 lists the decisions made so far, and why. If a new question comes up, add it there with a recommendation. Then it depends on who could see the answer. If nobody outside the code could (how the host stores a table, which thread loads a script), build what the recommendation says and keep going. If a script, a test file, a saved file or a person could see the difference (what a script reads or gets back, what's sent or counted, what's saved, or when the app asks before it runs a script), don't build that part until it's decided. Build the rest, and leave that part out.

## 1. The idea in one page

A script is a small piece of JavaScript with one function that runs once for every message:

```js
"use strict";

function onMessage(m) {
  if (m.kind === Kind.NoteOn || m.kind === Kind.NoteOff) {
    if (m.note > 115) { return; }   // 116 + 12 would pass 127: drop the note on and its note off together
    m.note = m.note + 12;           // up one octave: note on and note off both move
  }
  forward(m);                        // send it on
}
```

- `m` is the message. You read and change its fields by name (`m.note`, `m.velocity`), or by word and bit position when a message has no friendly names yet.
- `forward(m)` sends the message on. If you don't call it, the message stops here.
- **There is no concurrency.** A script is never reentrant: one call finishes before the next one starts, so a script never needs a lock (section 4).
- The engine is QuickJS-ng, a small, embeddable JavaScript engine. The host (Patchbay, Sequencer) gives your script the objects described in this document and nothing else. No files, no network, no clock, no timers.
- Speed: in a prototype on one desktop PC (x64), a script like the one above took about 160 to 400 nanoseconds a message on one core. That's roughly 2.5 to 6 million messages a second. It's one machine and one kind of script, so treat it as a first measurement, not a guarantee. This is the kind of script the contract is designed for. Scripts that make new objects or strings for every message are slower, and section 14 lists what to avoid.

## 2. Where scripts run

The language, the message object and the helpers are the same everywhere. Only the plumbing around them differs.

| Host | Where the script sits | Outputs | Version |
| --- | --- | --- | --- |
| Patchbay | A step in a patch, like Branch or Switch. It has one input and one or more outputs. | As many as the script declares. | v1 |
| Sequencer, input | On a MIDI input (an endpoint the app listens to). Runs once for each message that arrives, before any track sees it. | One. | v1 |
| Sequencer, track | On one track. Runs on what that track receives from its source, after any input script, before the echo you hear and before recording. | One. | v1 |
| Sequencer, output | On one track's output. Runs on each message the track plays to its destination. | One. | v2 |
| Patchbay, generator | The same step, when the script also (or only) makes messages on a clock. | As many as the script declares. | v2 |
| Glass | A script for a layout. Runs when controls change and on a clock, and makes messages from what it reads. | The layout's own named destinations. | v2 |

In the Sequencer, "forward" means "keep it": what you forward is what gets echoed and recorded. What you don't forward is neither heard nor recorded.

In v1, a script runs only when a message arrives, and it can't hold a message and send it later. That keeps every message's timing exactly what the host gave it. Scripts that make new messages on their own, on a clock or from other controls on a page, come in v2 and have their own section (section 13). Sending a message *later than now* (delay) is still not in the plan.

**What the host provides.** Each host decides which variables and values a script can see, and how long they last (section 7). Two groups have the same names in every host: `run`, for values that travel with one message, and `shared`, for values every script and step in the host can see. Anything else a host offers, such as the tempo in the Sequencer, goes in the `host` object. Each host's own guide lists what's in all three, when they're cleared, and what can change them. Only the way a script reads and writes those values is part of this contract.

**Scripts from other people.** Scripts travel inside patch, sequence and layout files, so someone can open a script a stranger wrote. That shapes three rules and two recommendations:

- **Scripts run only inside these apps,** in the app's own process. They never run in the MIDI service (`midisrv`) or in a driver. A script that fails can take its own step down, never MIDI for the rest of the PC.
- **A script gets nothing but the objects in this document.** No files, no network, no other apps, no clock.
- **A script can still send any MIDI message,** including SysEx, to whatever its step is connected to. That's power enough to matter. So when a file holds a script the person didn't write, the app asks before it runs it. It asks the first time routing would run the script, not when the file opens, so a person can open a file just to read it. Until they say yes, the script's steps pass nothing, and none of the script runs, not even its top-level code. The app can show the text, but it doesn't hand it to the JavaScript engine at all, not even to compile it, so a script written to attack the engine gets no chance to (decision 17).
- **Show the scripts, not just a question** (recommended, not required). When the app asks, it should let the person read the full text of every script in the file, in one window, before they decide. Scripts can sit in many places in a file, and finding each one to read it is hard.
- **Show what's hidden in the text** (required). Some Unicode characters change the order text is shown in, or don't show at all, so the code a person reads could differ from the code that runs. When the app shows a script, it shows each such character as a visible marker (such as `<U+202E>`), and says the script has them. The characters are the bidirectional controls (U+061C, U+200E, U+200F, U+202A to U+202E and U+2066 to U+2069) and the invisible ones (U+00AD, U+200B to U+200D, U+2060 and U+FEFF after the start of the text).
- **One list of every script** (recommended, not required). An app should be able to list all the scripts in a file, with what each one is attached to, and let the person turn each one on or off. A script that's turned off doesn't run, and the app's own guide says what passes in its place. The Sequencer and Glass need this list, because their scripts sit on inputs, tracks and layouts, where they're easy to miss. Patchbay doesn't, because every script is a step you can see on the canvas.

## 3. JavaScript for C, C++ and C# people

Read this once. It's short.

| JavaScript | What you already know |
| --- | --- |
| `let x = 5;` | A local variable with no declared type. It can hold anything. |
| `const k = 12;` | `const`. Can't be reassigned. |
| `===` and `!==` | Equality. **Always use these.** The two-character `==` converts types behind your back. |
| `function f(a, b) { ... }` | A function. Missing arguments are `undefined`. Extra arguments are ignored. |
| `undefined` | "No value." Reading a property that doesn't exist gives `undefined`, not an error. |
| `Uint32Array` | `uint32_t[]` |
| `ArrayBuffer` | A block of raw bytes (`void*` plus a length). |
| `{ a: 1 }` | An object. Think of a dictionary. It allocates memory. |
| `2 ** 13` | 2 to the 13th power (8192). C has no operator for this. |
| `m.velocity` | A property. For host objects like `m`, this runs host code. |

Six things that surprise people from a C background:

1. **All numbers are 64-bit floating point** (like C# `double`). Whole numbers are exact up to 9,007,199,254,740,992 (2 to the 53rd). There is no integer overflow: `0xFFFFFFFF + 1` is `4294967296`.
2. **Bit operators work on signed 32-bit integers.** `&`, `|`, `^`, `~`, `<<` and `>>` convert their inputs to `int32` first. A value with the top bit set turns negative. Use `>>>` (unsigned shift) to get back a normal number:

```js
const w = 0x80000000;       // 2147483648
(w | 0);                    // -2147483648   (surprise)
(w | 0) >>> 0;              // 2147483648    (>>> 0 means "treat as uint32")
w >> 31;                    // -1            (signed shift)
w >>> 31;                   // 1             (unsigned shift: what you want)
(0xFFFFFFFF + 1) >>> 0;     // 0             (wraps like uint32_t)
```

   Rule of thumb: use `>>>` for any value that can be 32 bits wide. UMP words and 32-bit values can.
3. **`/` is not integer division.** `7 / 2` is `3.5`. Use `Math.trunc(a / b)`, or `a >>> 1` for halving an unsigned value.
4. **Scripts run in strict mode.** The host adds `"use strict";` if you leave it out. In strict mode, using a variable you forgot to declare is an error, not a silent new global.
5. **Keep strings and objects out of the message path, and don't use BigInt.** Strings and objects work, but they're slow and allocate memory (section 14). BigInt (whole numbers of any size, written like `10n`) isn't available at all. This contract handles data wider than 32 bits as separate words or bytes, not as one large integer.
6. **End every statement with a semicolon.** JavaScript adds a missing one at *some* line breaks, not all. A line that starts with `(` or `[` is read as a continuation of the line above it. This is the example above with one semicolon left out:

```js
const w = 0x80000000;
(w | 0)                       // no semicolon here
(w | 0) >>> 0;                // WRONG: read as (w | 0)(w | 0) >>> 0, a call, which throws a TypeError
```

JavaScript objects are *references*, like C# classes and unlike C structs. This matters for the message:

```js
let last = m;   // WRONG: last is the same live object as m, which changes with the next message
```

`m` is a reference to a buffer the host reuses for every message. It's closer to a C# `ref struct` or a `Span` than to a value. To keep a message, copy it (section 5.8).

## 4. A first script, step by step

```js
"use strict";

// Runs once, when the step loads. Put set-up here.
midi.declare({
  outputs: ["notes", "rest"]          // two outputs on the Patchbay step: 0 and 1
});

let seen = 0;                          // script-local variable (section 7)

// Runs once for every message that reaches the step.
function onMessage(m) {
  seen += 1;

  if (m.kind === Kind.NoteOn || m.kind === Kind.NoteOff) {
    forward(m, outputs.notes);         // out the "notes" output
    return;                            // stop here
  }

  forward(m, outputs.rest);            // everything else
}
```

`midi.declare({ outputs: [...] })` names the step's outputs. The host then makes the `outputs` object, with one number for each name, counting from 0 in the order declared: `outputs.notes` is 0 and `outputs.rest` is 1. So `forward(m, outputs.notes)` does the same as `forward(m, 0)`. A name is easier to read than a number, and a misspelled name is caught (section 6).

The entry points. In v1 only `onMessage` matters; the v2 ones are in section 13:

| Name | When it runs |
| --- | --- |
| top-level code | Each time the script starts: when it loads, when it's edited, and when routing starts again. Declare things and make buffers here. It's the only place where allocating is free. It can't `forward`, and it has its own time limit (section 14). |
| `onMessage(m)` | For every message (required in v1). |
| `onStart()` | v2. Right after the top-level code, when routing starts. It can `forward`, for example to send a program change that sets up a synth (decision 23). |
| `onStop()` | v2. When the host stops routing. It can `forward`, for example to end held notes. |
| `onTick(t)` | v2. On each tick of a clock. |
| `onTransport(event)` | v2. When a followed clock starts, continues or stops. |
| `onControl(c)` | v2, Glass. When a control the script watches changes. |

Write each entry point as `function onMessage(m) { ... }`. The host looks for it by name when the script loads. `const onMessage = (m) => { ... }` doesn't count, and the script won't load. Section 15.1 has the full order of events.

`return;` leaves `onMessage` early, like `return;` in a `void` function.

**One message per call.** `onMessage` always gets exactly one message, even when several arrive together. Messages from one source arrive in the order they were received. There's no order between different sources: when two keyboards play at once, either one's message can come first.

**Which version of the contract.** `midi.version` is a whole number. It stays 1 until the first public release, even if v2 or v3 features ship in previews before then. After that release, each public update that adds to this contract raises it by one, and this document will say which update added what. The v1, v2 and v3 labels in this document are the order we plan to build things in, not values of `midi.version`. To check for one feature, test for it:

```js
if (typeof midi.newSysEx === "function") { /* this host has SysEx buffers */ }
```

`midi.declare` refuses a setting it doesn't know, so a script written for a newer host fails when it loads, with a clear error, instead of running half-working.

### No concurrency: scripts are never reentrant

**A script runs one call at a time. Always.** The host never calls a script while a call to that same script is still running. That holds whether the next message comes from another thread, from the same thread, or from a patch that loops back into the same script. (A `forward` can't loop back in during the call, because forwards go out after the call returns, section 6.) It covers every entry point: `onMessage`, and in v2 `onStart`, `onTick`, `onTransport`, `onControl` and `onStop`. Only one of them runs at a time, never two at once. A message that arrives during a call waits until the call ends.

So, inside a script:

- You never need a lock. There are no threads, atomics or shared memory to use one with.
- `m`, `run`, your `let` variables and your own buffers can't change under you while a call runs.
- The one exception is `shared`. Other steps in the host, including other scripts, may run at the same time as yours, and they can change a shared variable at any moment. If you need the same value twice in one call, read it once into a local (section 7).

Two different scripts are separate. They can run at the same time on different threads, because they share nothing but `shared`. Section 15.1 has the host's side of this rule.

### Names the host gives you

A few names are *globals*: you use them on their own, like `forward(m)`. Everything else is inside the `midi` object, like `midi.scaleUp(...)`.

- **Globals** are what almost every script uses. In v1 they are `forward`, `console`, `run`, `shared`, `host`, `outputs` and `midi`, plus the sets of constants `Kind`, `Protocol`, `Channels` and `Groups`.
- **Reserved globals.** `tables`, `controls`, `Table`, `Transport` and `SysEx` belong to features planned for v2 and v3. Every host defines them now, as empty frozen objects until their feature ships, so a script can't declare its own `let Transport` and then stop loading when v2 arrives. A script that tries gets the same load error as for any host name (below).
- **`midi`** holds the rest: `midi.declare`, `midi.newMessage`, the number helpers, and whatever later versions add. Keeping them there means a new helper never takes a name your script already uses. **No global is ever added after v1.** Everything new goes in `midi`, in `host`, or in one of the reserved names above.

`midi` is an ordinary JavaScript object whose properties are functions and values. The closest thing in C++ is a namespace, and in C# a static class. JavaScript has neither, so `midi.` is never implied: `scaleUp(64, 7, 16)` on its own means *your* `scaleUp`, if you wrote one.

The host's names can't be replaced. This is what QuickJS-ng does when a script tries:

| The script says | What happens |
| --- | --- |
| `function forward(m) { ... }` at the top level | The script doesn't load: `cannot define variable 'forward'` |
| `let forward = 1;`, `const midi = {};` or `class midi {}` | The script doesn't load: `redeclaration of 'midi'` |
| `var forward = 1;` or `forward = null;` | An error when that line runs: `'forward' is read-only`. At the top level, that means the script doesn't load. |
| `midi.scaleUp = null;` | An error when that line runs: `'scaleUp' is read-only` |
| `function scaleUp(v, f, t) { ... }` at the top level | Fine. It's your own function, and `midi.scaleUp` is still the host's. |
| `const { scaleUp } = midi;` at the top level | Fine, and handy: a short local name for `midi.scaleUp` (section 8). |
| `function forward() { ... }` inside `onMessage` | Allowed, but inside that function `forward` now means yours, the way a local variable hides a global in C++. Don't do it. |

## 5. The message `m` (v1)

### 5.1 Named fields: the friendly way

These work on any message that has the part. They use the same names as Patchbay's "parts of a message".

| Field | Meaning | Range |
| --- | --- | --- |
| `m.type` | UMP message type (the top 4 bits of word 0). Read-only. | 0 to 15 |
| `m.kind` | What the message is (section 5.2). Read-only. | a `Kind` constant |
| `m.group` | UMP group | 0 to 15 (`Groups.Group1` is 0) |
| `m.channel` | Channel | 0 to 15 (`Channels.Channel1` is 0) |
| `m.note` | Note number (notes, poly pressure, per-note messages) | 0 to 127 |
| `m.velocity` | Note velocity | 0 to 127 in MIDI 1.0, 0 to 65,535 in MIDI 2.0 (section 5.3) |
| `m.pressure` | Channel or poly pressure | 0 to 127 in MIDI 1.0, 0 to 4,294,967,295 in MIDI 2.0 |
| `m.pitchBend` | Pitch bend, for the channel or one note. Center is 8,192 (0x2000) in MIDI 1.0 and 2,147,483,648 (0x80000000) in MIDI 2.0. | 0 to 16,383 in MIDI 1.0, 0 to 4,294,967,295 in MIDI 2.0 |
| `m.controller` | Control change number | 0 to 127 |
| `m.controllerValue` | Control change value | 0 to 127 in MIDI 1.0, 0 to 4,294,967,295 in MIDI 2.0 |
| `m.controllerBank`, `m.controllerIndex` | Which MIDI 2.0 registered (RPN) or assignable (NRPN) controller. Per-note controllers have an index only. | bank 0 to 127, index 0 to 127 (per-note: 0 to 255) |
| `m.program` | Program number | 0 to 127 |
| `m.bankMsb`, `m.bankLsb` | Bank, on a MIDI 2.0 program change that carries one (section 15.5) | 0 to 127 |
| `m.value` | The message's one main number: velocity, controller value, pressure or pitch bend (section 15.6) | by message |

`m.protocol`, `m.wordCount` and `m.valueBits` (below) are read-only too. Writing a read-only field is ignored and counted. Section 15.5 lists which fields each message type has.

Groups and channels count from 0, as in files. People and screens count from 1, so channel 10 is 9 in a script. To keep the two apart, use the names in `Channels` and `Groups`. `Channels.Channel1` is 0 and `Channels.Channel16` is 15, and `Groups.Group1` to `Groups.Group16` work the same way.

```js
if (m.channel === Channels.Channel10) { return; }   // drop the drum channel
```

Each `Channels.Channel10` is a lookup when that line runs. On one PC (AMD, x64), it added about 13 nanoseconds to a call. In a busy script, look it up once at load time and use the copy, which costs next to nothing:

```js
const DRUMS = Channels.Channel10;    // looked up once, when the script loads

function onMessage(m) {
  if (m.channel === DRUMS) { return; }
  forward(m);
}
```

Reading the fields:

```js
function onMessage(m) {
  if (m.kind === Kind.NoteOn) {
    const group    = m.group;      // 0..15
    const channel  = m.channel;    // 0..15
    const note     = m.note;       // 0..127
    const velocity = m.velocity;   // 0..127 in MIDI 1.0, 0..65535 in MIDI 2.0
  }

  if (m.kind === Kind.ControlChange && m.controller === 7) {   // channel volume
    m.controllerValue = m.controllerValue >>> 1;               // half as loud (use >>>, not >>)
  }

  if (m.kind === Kind.PitchBend) {                             // halve the bend range
    const center = 2 ** (m.valueBits - 1);                     // 8192 in MIDI 1.0, 0x80000000 in MIDI 2.0
    const distance = m.pitchBend - center;                     // may be negative: that's fine in JavaScript
    m.pitchBend = center + Math.trunc(distance / 2);
  }

  forward(m);
}
```

What happens at the edges:

- **Writing a value that's too big or too small** stops at the nearest end of the range. `m.note = 132` gives 127. `m.velocity = -5` gives 0. (Decision 2. It's kinder than wrapping around.) Section 15.4 has the full rule, including fractions and values that aren't numbers. **Be careful with notes.** Clamping can make two different notes land on the same one: transposed up an octave, notes 116 to 127 would all become 127, and one note off would end all of them. For notes, check the range yourself and drop the note on and its note off together, as in the first script in this document.
- **Reading a field the message doesn't have** gives `undefined`. `undefined > 5` is `false`, so a typo like `m.velcity` quietly fails. Section 14 describes a checking mode that catches typos.
- **Writing a field the message doesn't have** does nothing and is counted by the step. The message stays as it was. That includes a misspelled name: `m.velcity = 100` doesn't make a new property on `m`. It's ignored and counted, like any other mistake (section 15.15).
- Writing a field never changes the message type, never turns a MIDI 1.0 note on into a note off, and never turns a note off into a note on. (A script that turns off `velocityZeroIsNoteOff` treats velocity 0 as an ordinary velocity, section 5.2.) This is the rule Patchbay's Put value step already follows. It applies to the friendly fields. `m.raw`, `setBits` and `m.words` are exact, so they do what you tell them (sections 5.4 to 5.6). To turn a message into a different kind on purpose, see section 5.9.

### 5.2 Kinds

`m.kind` says what a message *is*, the same way for MIDI 1.0 and MIDI 2.0 messages. Compare it with the `Kind` constants.

```js
switch (m.kind) {
  case Kind.NoteOn:          /* ... */ break;
  case Kind.NoteOff:         /* ... */ break;
  case Kind.ControlChange:   /* ... */ break;
  case Kind.ProgramChange:   /* ... */ break;
  case Kind.PitchBend:       /* ... */ break;
  default:                   /* every other message */ break;
}
```

The first list. The API catalog has the exact list, with each kind's number (section 15.17), and section 15.13 says how a message's kind is chosen. A new kind is added to the catalog, not written into the host by hand. Once released, a kind's number never changes, so a kind saved in `shared` still means the same thing later. Compare kinds by name, as in the `switch` above, never by number.

`NoteOn`, `NoteOff`, `PolyPressure`, `ControlChange`, `ProgramChange`, `ChannelPressure`, `PitchBend`, `RegisteredController` (RPN), `AssignableController` (NRPN), `RelativeRegisteredController`, `RelativeAssignableController`, `PerNotePitchBend`, `RegisteredPerNoteController`, `AssignablePerNoteController`, `PerNoteManagement`, `TimeCode`, `SongPosition`, `SongSelect`, `TuneRequest`, `TimingClock`, `Start`, `Continue`, `Stop`, `ActiveSensing`, `Reset`, `SysEx7`, `SysEx8`, `MixedDataSet`, `FlexData`, `Utility`, `Stream`, `Unknown`.

**RPN and NRPN in MIDI 1.0** arrive as several control change messages: CC 101 and 100 (or 99 and 98) pick the controller, then CC 6 and 38 carry the value. A script sees each of them as `Kind.ControlChange`. Only a MIDI 2.0 message is ever `Kind.RegisteredController` or `Kind.AssignableController`.

Two more properties that help:

```js
m.protocol  // Protocol.Midi1 for MIDI 1.0 channel voice (UMP type 2), Protocol.Midi2 for MIDI 2.0 (type 4), undefined for anything else
m.wordCount // 1, 2, 3 or 4: how many 32-bit words this message has
```

`m.wordCount` comes from the message type, through the Windows MIDI Services SDK (section 5.5), so it's right even for message types this version doesn't know, and you can always forward an unknown message intact.

**A MIDI 1.0 note on with velocity 0** means note off to most devices, and the UMP specification says to treat it that way when translating. By default, `m.kind` reports `Kind.NoteOff` for it, so scripts don't have to remember the special case (decision 8). On that message:

- `m.velocity` reads 0. Writing it is ignored and counted, because a note off is never turned into a note on (section 5.1). Changing the note, channel or group works as on any note off, so a transposer moves it with its note on.
- `m.raw.opcode` still reads 9 (note on), for a script that needs to know what's really there. To make it a real note off, see section 5.9.
- A **MIDI 2.0** note on with velocity 0 stays `Kind.NoteOn`. In MIDI 2.0, velocity 0 doesn't mean note off (M2-104).

```js
if (m.kind === Kind.NoteOff && m.protocol === Protocol.Midi1 && m.raw.opcode === 9) {
  // a MIDI 1.0 note on with velocity 0
}
```

**When velocity 0 means something else.** Some devices use a note on with velocity 0 as a message of its own. Mackie Control surfaces turn a light off with it, and some pad controllers use it to turn a pad's color off. A script for one of those should see the message as what it is, so it can turn the default off:

```js
midi.declare({ velocityZeroIsNoteOff: false });
```

Then a MIDI 1.0 note on with velocity 0 is `Kind.NoteOn`, and 0 is an ordinary velocity: `m.velocity = 0` on a note on stores 0, and the message stays a note on. The setting is for each script, and it changes only what that script sees. The message itself doesn't change, and the device or the next step still decides what velocity 0 means to it.

```js
// On the way to a Mackie Control surface: whatever lights a Solo button (notes 8 to 15)
// also lights the Select button on the same strip (notes 24 to 31).
midi.declare({ velocityZeroIsNoteOff: false });

const select = midi.newMessage();

function onMessage(m) {
  forward(m);
  if (m.kind === Kind.NoteOn && m.protocol === Protocol.Midi1 && m.note >= 8 && m.note <= 15) {
    select.reset(Kind.NoteOn, Protocol.Midi1);
    select.group    = m.group;
    select.channel  = m.channel;
    select.note     = m.note + 16;
    select.velocity = m.velocity;    // 127 on, 1 blinking, 0 off
    forward(select);
  }
}
```

With the default, this script would fail twice. A light-off message would be `Kind.NoteOff`, so the `if` wouldn't copy it, and the Select light would stay on. And `select.velocity = 0` would store 1, which makes the light blink instead of going out.

### 5.3 Resolution: the message's own numbers, or one scale for all

A MIDI 1.0 velocity has 7 bits and a MIDI 2.0 velocity has 16. By default, the friendly fields give you the number the message really holds: `m.velocity` is 0 to 127 on a MIDI 1.0 note and 0 to 65,535 on a MIDI 2.0 note. `m.valueBits` tells you which: 7, 14, 16 or 32.

```js
// Input is a MIDI 1.0 note on, velocity 96 (0x60):  word 0 = 0x20903C60
m.velocity          // 96
m.valueBits         // 7

m.velocity = 200;   // stops at 127, the top of a 7-bit velocity
```

This is the default because the exact number is often the meaning. Some MIDI 1.0 controllers light a pad or a key in a color chosen by the exact velocity sent to them: velocity 5 might mean red. A script that sends 5 should see 5 and write 5, not a 16-bit number the person has to work out.

**One scale for everything.** A script that should treat MIDI 1.0 and MIDI 2.0 messages the same way can ask for full scale instead:

```js
midi.declare({ fullScale: true });
```

Then the friendly fields always speak the *full* scale: velocity in 16 bits, and every other value in 32 bits. The host converts with the MIDI 2.0 bit-scaling rules (M2-115).

```js
// With fullScale. Input is a MIDI 1.0 note on, velocity 96 (0x60):  word 0 = 0x20903C60
m.velocity          // 49412 (0xC104): 96 scaled up to 16 bits, as the spec table shows
m.valueBits         // 7: how many bits the message really has

m.velocity = 0x8000;   // writing to a MIDI 1.0 note scales back down: the message now holds 64
```

- Scaling up and then back down gives you the original value, so a script that doesn't change `velocity` doesn't change the message.
- `fullScale` is set for each script. It changes the friendly fields and how `run` and `shared` values read (section 7). `m.raw`, `m.words` and the bit helpers are always exact.
- Without `fullScale`, the scale helpers (section 8) convert between resolutions when you need to:

```js
const floor = midi.scaleUp(16, 7, m.valueBits);   // 16 on the MIDI 1.0 scale, in this note's own resolution
```

Either way, by default, writing a friendly velocity on a MIDI 1.0 note on whose velocity is nonzero never gives 0. The lowest it goes is 1. If its stored velocity is already 0, it is a note off, and the write is ignored and counted. A script that sets `velocityZeroIsNoteOff: false` writes 0 like any other velocity (section 5.2).

### 5.4 Exact fields: `m.raw`

`m.raw` reads and writes each field exactly as the message stores it, with no scaling. The names follow the UMP spec's field names, in camelCase. The API catalog lists every raw name for every kind, with the word and bits it covers (section 15.17). Each field has one name, never two.

```js
if (m.kind === Kind.NoteOn && m.protocol === Protocol.Midi2) {
  m.raw.attributeType = 0;        // strip the attribute from a MIDI 2.0 note on
  m.raw.attributeData = 0;
}

m.raw.velocity     // 7 bits on a MIDI 1.0 note, 16 bits on a MIDI 2.0 note
m.raw.channel
m.raw.note
```

Reading a field the message doesn't have gives `undefined`. Writing to one does nothing. A value that's too wide for the field is cut to fit (like `& mask` in C). Raw means raw: no clamping, and no rules about note ons and note offs. The one thing `m.raw` can't change is the message type: writing `m.raw.messageType` is ignored and counted, as with `setBits` (section 5.6).

Without `fullScale`, `m.velocity` and `m.raw.velocity` read the same number. The difference is in writing: the friendly field stops at the ends of its range and, by default, never turns a note on into a note off, and the raw field cuts the value to fit and does exactly what you say.

### 5.5 One block of memory, many views (the "union" question)

JavaScript has no `union` keyword. What it has is better suited to this job: **one block of bytes with several typed views over it.**

```js
const buf   = new ArrayBuffer(16);
const words = new Uint32Array(buf);    // four 32-bit words
const bytes = new Uint8Array(buf);     // the same 16 bytes, one at a time

words[0] = 0x40903C00;
bytes[0]   // 0x00   (Windows is little-endian, so the bytes are reversed)
bytes[1]   // 0x3C
bytes[2]   // 0x90
bytes[3]   // 0x40
```

Write a word, read it back as bytes: same memory, different view. That's what a `union` gives you in C.

`m` works the same way. The host owns the memory. `m.words` is a `Uint32Array` that looks straight at it, with no copy. The named fields, `m.raw` and the bit helpers are different *views of the same four words*:

```js
function onMessage(m) {
  // All of these read the same bits:
  const a = m.raw.note;                  // exact field
  const b = m.getBits(0, 14, 8);         // word 0, bits 14 down to 8
  const c = (m.words[0] >>> 8) & 0x7F;   // by hand

  forward(m);
}
```

`m.words` always has four entries. Use `m.wordCount` to know how many belong to this message. `m.words[1]` is the message's second word, and changing it changes the message right away.

Writes to `m.words` go straight to memory with no checks, so they can change even the message type in word 0. That's allowed, and three rules keep it safe:

- When a message arrives, the words past its own length are 0. `midi.newMessage()` and `reset` clear all four words too.
- `m.wordCount`, `m.kind` and every field are worked out from the words each time you read them, so they always describe what's in memory now.
- `forward` sends as many words as the type in word 0 calls for *at that moment*. That number comes from the Windows MIDI Services SDK (`MidiMessageHelper.GetPacketTypeFromMessageFirstWord`): the host asks it once for each of the 16 types when the engine starts, and keeps the answers in a small table (section 17). The SDK follows the UMP spec's table of message types (M2-104): types 0, 1, 2, 6 and 7 are one word; 3, 4, 8, 9 and A are two; B and C are three; 5, D, E and F are four. It covers all 16 types, including the ones the spec reserves, so a message of a type this version doesn't know still goes out whole.

```js
m.words[0] = ((m.words[0] & 0x0FFFFFFF) | 0x40000000) >>> 0;   // make it type 4 (two words)
m.wordCount;                                                     // 2 now; word 1 is 0 unless you set it
```

**The memory doesn't move.** The block of memory behind `m.words` (`m.words.buffer`, 16 bytes) belongs to the host, and stays the same for as long as the script is loaded. A script can't take it away, move it or change its size. The `ArrayBuffer` methods that would (`transfer` and two methods like it) aren't there, and `resize` throws an error (section 15.15). The same goes for messages from `midi.newMessage()` and for tables.

**Tip:** don't put a `Uint8Array` over `m.words` to read UMP bytes. The byte order on Windows is the reverse of what the spec draws. Use `m.getByte(n)` (section 5.6), which counts in spec order.

### 5.6 Bits and bytes: for messages that don't have names yet

When a message isn't in the field table, or you're experimenting, use word and bit positions. **Bit 31 is the top bit of a word and bit 0 is the bottom**, as in the UMP spec and Patchbay's "bits" part.

```js
m.getBits(word, highBit, lowBit)           // read: returns a number
m.setBits(word, highBit, lowBit, value)    // write: value is cut to fit the width

m.getByte(n)        // byte n of the message, counting from the top byte of word 0 (spec order)
m.setByte(n, value)
```

```js
// A MIDI 2.0 note on, in binary. Word 0 = 0100 gggg 1001 cccc 0nnn nnnn aaaa aaaa
//   (type 4, group, opcode 9 for note on, channel, note, attribute type)
// Word 1 = vvvv vvvv vvvv vvvv dddd dddd dddd dddd   (velocity, attribute data)
const note     = m.getBits(0, 14, 8);      // 0x3C = 60
const velocity = m.getBits(1, 31, 16);     // top half of word 1

m.setBits(0, 27, 24, 5);                   // set the group to 5 (same as m.group = 5)
```

Out-of-range word or bit numbers are ignored when writing and give `undefined` when reading (section 15.10 has the details). The message type bits (word 0, bits 31 to 28) can't be changed this way. A write that covers any of them is ignored, all of it. Use `m.reset()` (section 5.7) to make a different kind of message, or `m.words` (section 5.5) if you really mean to change the type and keep the rest.

### 5.7 Building a message

```js
const out = midi.newMessage();      // make it once, at load time

function onMessage(m) {
  out.reset(Kind.NoteOn, Protocol.Midi2);          // a MIDI 2.0 note on: group, channel and note 0, velocity in the middle
  out.group    = m.group;
  out.channel  = Channels.Channel10;
  out.note     = 36;
  out.velocity = 0xC000;                           // MIDI 2.0 velocity: 16 bits
  forward(out);

  out.reset(Kind.ControlChange, Protocol.Midi1);   // a MIDI 1.0 control change instead
  out.controller = 74;
  out.controllerValue = 64;                        // MIDI 1.0 value: 7 bits
  forward(out);
}
```

`reset(kind, protocol)` clears the message and makes a new one of that kind. The protocol is `Protocol.Midi1` or `Protocol.Midi2`, or `m.protocol` to match the message that came in. System messages (`TimingClock`, `SongPosition` and the rest) are the same in both, so they don't need one. `reset` returns `true` when it worked and `false` when that kind can't be made this way: a SysEx message, a per-note pitch bend in MIDI 1.0, or a channel message with no protocol. A message from `midi.newMessage()` is empty until you call `reset`. Section 15.7 has the details.

### 5.8 Copying a message

`midi.newMessage()` makes a message you own. Make them at load time. After that, copying is a plain memory copy with no allocation.

```js
const copy = midi.newMessage();

function onMessage(m) {
  copy.copyFrom(m);                      // all 1 to 4 words
  copy.channel = (m.channel + 1) & 15;   // change the copy; m is untouched
  forward(m);
  forward(copy);                         // two messages out for one in
}
```

- `forward` copies the message at the moment you call it. You can forward `m`, change it, and forward it again.
- `copyFrom` copies the four words and nothing else. A message has no timestamp or run variables of its own to copy: those belong to the call (sections 7 and 15.9).
- You can call `midi.newMessage()` inside `onMessage`. It works, but it allocates memory on every message. Make them at load time.

### 5.9 Changing what a message is

Writing a friendly field never changes what a message is (section 5.1). When a device needs something different, there are two ways.

**Change the status in place, with `m.raw`.** Some synths and apps don't treat a MIDI 1.0 note on with velocity 0 as a note off. This turns it into a real note off (status 8), with a release velocity of 64, which the MIDI 1.0 specification recommends for a device that doesn't sense release velocity:

```js
function onMessage(m) {
  if (m.kind === Kind.NoteOff && m.protocol === Protocol.Midi1 && m.raw.opcode === 9) {
    m.raw.opcode   = 8;    // note off. Raw writes do exactly what you say.
    m.raw.velocity = 64;   // release velocity
  }
  forward(m);
}
```

Leave this out for devices that depend on the difference. Mackie Control surfaces, for one, use a note on with velocity 0 to turn a light off. A script that sets `velocityZeroIsNoteOff: false` sees this message as `Kind.NoteOn` with `m.velocity === 0`, so it tests for that instead.

**Build a new message.** To make a different kind of message, such as a note from a control change, build it with `midi.newMessage()` and `reset`, and forward it instead of `m`. It goes out with the timestamp of the message that came in (section 6), so the timing doesn't change. Here, pads that send control changes 20 to 27 play notes 36 to 43 instead:

```js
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
```

A note off built this way keeps the velocity `reset` gave it: 64 in MIDI 1.0 and 0x8000 in MIDI 2.0, the middle. With `fullScale`, `m.value` is always 32 bits and `note.velocity` always 16, so the velocity line becomes `midi.scaleDown(m.value, 32, 16)`.

## 6. Forward or stop (v1)

```js
forward(m);                  // send to the first output (Patchbay) or on (Sequencer)
forward(m, outputs.notes);   // send to the output named "notes"
forward(m, 1);               // outputs are numbered from 0, in the order declared
return;                      // end here: nothing more is sent
```

- Not calling `forward` drops the message. This is the explicit default (decision 3).
- You can call `forward` as many times as you want. Each call sends a copy of the message as it is at that moment. There's a cap per message (proposed: 64).
- The copies go out in the order you forwarded them, as soon as `onMessage` returns. Messages to each output keep their order. A host may also hold messages for a device until it has handled every message that arrived together with this one. If the script throws an error later in the same call, none of that call's copies go out (section 15.3).
- **Timestamps.** Every message a script forwards, including ones built with `midi.newMessage()`, carries the timestamp of the message that came in. Messages that arrived together share one timestamp. A script can't read or change it in version 1 (decision 21).
- `forward` returns `true` when the message was accepted and `false` when it wasn't: the cap was hit, or the output doesn't exist.
- A script that doesn't declare any outputs has one, number 0.
- A Sequencer script has one output. `outputs` is empty there, and `forward(m)` is the only form. A Sequencer script that declares `outputs` doesn't load.

**Why `forward` and not `send`.** `forward` hands a message to whatever comes next: the step's output in Patchbay, and the echo and recording in the Sequencer. It doesn't send the message straight to a device. A message the script built itself (section 5.9) goes the same way, so it uses the same word, even though nothing was handed in.

**Misspelled outputs.** `outputs.nots` (for `outputs.notes`) is `undefined`, and `forward(m, undefined)` is refused, not sent to output 0. So a typo drops the message and is counted, instead of quietly sending it somewhere else. In checking mode (section 14), reading `outputs.nots` throws an error that names it.

**Watch for stuck notes.** A note on and its note off have to be treated the same way, or a note keeps sounding. Three ways to get it wrong:

- You change note ons and forget the note offs (a transposer that moves only `Kind.NoteOn`).
- You choose the output from something that changes (a counter, a variable), so a note on goes to one output and its note off to another.
- You let the host clamp a note to the end of its range. Transposed up an octave, notes 116 to 127 all become 127, so several note ons share one note, and the first note off ends all of them. Check the range yourself and drop both messages instead.

Choosing by the note number, as in the next example, is safe: both messages of a note get the same answer.

**When the script is replaced or stopped,** the host ends the notes it started. An edit, a restart, or the step being turned off throws the running copy of the script away, and the new copy doesn't know which notes the old one left sounding. So the host sends a note off for each of them (section 15.12). That covers only the moment a copy is thrown away. While a copy runs, ending every note it starts is the script's job.

```js
midi.declare({ outputs: ["low", "high"] });

function onMessage(m) {
  if (m.kind === Kind.NoteOn || m.kind === Kind.NoteOff) {
    forward(m, m.note < 60 ? outputs.low : outputs.high);   // split the keyboard at middle C
  } else {
    forward(m, outputs.high);
  }
}
```

## 7. Variables: three scopes (v1)

| Scope | Lives | Who sees it | You write |
| --- | --- | --- | --- |
| Script | While the script is loaded. | Only this script. | `let count = 0;` at the top of the script |
| Message run (`run`) | Up to the host. In Patchbay: from when the message enters the patch until it finishes. | Up to the host. In Patchbay: this script, and the steps before and after it on this message's path. | `run.accented = 1;` |
| Shared (`shared`) | Up to the host. In Patchbay: until the app closes. Stopping and starting a patch keeps them, as Patchbay's memories do today. | Up to the host. In Patchbay: every script and step in the patch, every message. | `shared.lastNote = m.note;` |

**The host provides `run` and `shared`.** A script doesn't declare them or the names in them. The host decides:

- which names each one holds, and where the names come from. In Patchbay, `run` holds the patch's tags and `shared` holds its memories, from the same list of names the patch's own steps use.
- how long each value lasts, who else can see it, and when it's cleared. The host does whatever it takes to clear them at the right time, such as between messages, between runs, or when a file closes.
- whether they're there at all in a given entry point. Patchbay's `run` holds nothing outside `onMessage`, for example (section 15.1).

Each host's guide lists those choices. The contract covers how a script reads and writes the values (below, and section 15.4), and these rules for names:

- The set of names in `run` and `shared` is fixed before the script's top-level code runs, and doesn't change while the script is loaded. A host that changes it (because the person added a memory, say) starts the script again (section 15.1).
- Reading a name the host doesn't provide gives `undefined`, and writing one is ignored and counted. In checking mode (section 14), both throw an error that names it. So a misspelled name is caught in testing.
- A name that works after a dot (letters, digits and `_`, not starting with a digit) is read as `run.accented`. Any other name is read with brackets: `shared["Last note"]`.
- A host whose names ignore case, as Patchbay's do, matches a script's spelling to its name without regard to case: `shared.NoteOnCount` and `shared.noteOnCount` reach the same value. Pick one spelling and keep to it, so the script is easy to read.

**What's in a message-run or shared variable (decision 5).** In Patchbay, these are the slots Patchbay's own steps use. A script reads them by these rules:

- **Nothing yet.** A variable that nothing has set reads as `undefined`, not 0. Patchbay's Branch step can already tell "not set" from 0, so a script can too.
- **A plain number** (a counter, a note number, a controller number, anything a script wrote) reads as itself.
- **A scaled value**, which a visual step read from a message, reads as the number the message held. A velocity from a MIDI 1.0 note reads 0 to 127, and one from a MIDI 2.0 note reads 0 to 65,535, the same as `m.velocity` on the message it came from. A value typed into a visual step as a percent has no message behind it, so it always reads on the 32-bit scale, with or without `fullScale`: 50% reads 2,147,483,648.
- **With `fullScale`** (section 5.3), a scaled velocity reads on the 16-bit scale, like `m.velocity`, and every other scaled value reads on the 32-bit scale. That includes controller values, pressure and pitch bend. In both modes, a controller *number* is plain, not scaled: `m.controller === shared.watchedController` compares two controller numbers directly.
- **A script writes plain whole numbers** from 0 to 4,294,967,295. A number past either end stops at that end, a fraction loses the part after the point, and writing `undefined` clears the variable (like Set memory's Clear). Writing `NaN`, which is what `undefined + 1` gives, is ignored and counted.

The kind belongs to the stored value, not to its name or to the message the script is handling now. A stored 7-bit 64 reads as 64 by default. With `fullScale`, it reads as 32,768 when it is a velocity, 2,147,483,648 when it is a controller value, and 64 when it is plain.

**Comparing a stored value with the message in front of you.** A velocity stored from a MIDI 2.0 note and the velocity of a MIDI 1.0 note in `m` aren't on the same scale. `midi.readAt(scope, name, bits)` reads a variable converted to `bits`, so the two sides match. Here an earlier visual step stores a velocity in `run.minimumVelocity`, and the script raises any quieter note on to it:

```js
// In Patchbay, minimumVelocity is one of the patch's tags. Nothing to declare.

function onMessage(m) {
  if (m.kind === Kind.NoteOn) {
    const minimum = midi.readAt(run, "minimumVelocity", m.valueBits);   // on this note's own scale
    if (minimum !== undefined && m.velocity < minimum) {
      m.velocity = minimum;
    }
  }
  forward(m);
}
```

- `scope` is `run` or `shared`, and `name` is a name the host provides, in quotes.
- Unset reads `undefined`, and a plain number reads as itself, as with `run.minimumVelocity`.
- A scaled value is converted the way Patchbay's Put value step converts a stored value for a message: up with the MIDI 2.0 min-center-max rule, down by dropping the low bits, and a percent in proportion.
- `bits` is a whole number from 1 to 32. Anything else gives `undefined`, and is ignored and counted.
- With `fullScale`, `run.minimumVelocity` already reads on the same 16-bit scale as `m.velocity`, so comparing them directly works too.

**v1 host work:** Patchbay currently stores the number, its range, and whether it is set, but not whether it came from velocity. With `fullScale`, that decides whether it reads at 16 or 32 bits. (A percent doesn't need it: its range already marks it, and it always reads at 32 bits.) Add that value-kind information when a visual step reads a field. Copies between tags and memories, and the run variables captured by `forward`, must preserve it. An operation that keeps a value scaled keeps its kind; one that produces a plain value clears it. Publish the kind together with the value, range, and set/unset state, so concurrent readers never combine parts of different writes. Do not guess the kind from the bit width: both velocity and controller values can start at 7 bits.

```js
shared.noteOnCount = (shared.noteOnCount ?? 0) + 1;   // ?? works as in C#: use 0 when it's undefined
shared.lastNote = m.note;                             // a plain number
shared.lastNote = undefined;                          // cleared: reads as undefined again
```

Reading a variable returns a JavaScript number, not a number with a hidden kind. So `shared.savedVelocity = m.velocity` stores a plain number too. Script assignment never carries scale or kind information to the destination.

**A known limit in version 1.** Because a script stores only plain numbers, a velocity it saves keeps no record of its scale. If the script saves 100 from a MIDI 1.0 note, `midi.readAt` later returns 100 at any resolution, because a plain number reads as itself. A script that has to compare saved values across MIDI 1.0 and MIDI 2.0 messages should save them on one scale itself. With `fullScale`, every velocity it reads is already 16 bits, so saving `m.velocity` does that.

One thing to know when a script hands a value to a visual step. Steps that work with a share of a range (Put value, or a Branch testing a percent) read a plain number on the 0 to 127 scale. So write a level for them on that scale: `shared.level = midi.scaleDown(m.controllerValue, m.valueBits, 7);`. With `fullScale`, the value is always 32 bits, so that's `midi.scaleDown(m.controllerValue, 32, 7)`.

**Script variables are plain JavaScript.** Anything you declare with `let` outside a function stays alive between messages, like a `static` in C:

```js
let seen = 0;                          // counts every message this script has seen

function onMessage(m) {
  seen += 1;
  forward(m);
}
```

**Message-run variables** travel with the message. A later step (a Branch, say) can read what your script set, and your script can read what an earlier step set. Each `forward` captures the values at that moment, so two forwards can carry different values:

```js
// In Patchbay, octave is one of the patch's tags.

const up = midi.newMessage();

function onMessage(m) {
  if (m.kind === Kind.NoteOn || m.kind === Kind.NoteOff) {
    run.octave = 0;
    forward(m);                            // later steps see octave = 0

    if (m.note <= 115) {                   // the copy would pass 127 otherwise: skip it, note on and note off alike
      up.copyFrom(m);
      up.note = m.note + 12;
      run.octave = 1;
      forward(up);                         // later steps see octave = 1 on this copy
    }
  } else {
    forward(m);
  }
}
```

**Shared variables** are seen by everything in the host. In Patchbay, that's every script and step in the patch. Here the script accents every 100th note on:

```js
// In Patchbay, noteOnCount is one of the patch's memories.

function onMessage(m) {
  if (m.kind === Kind.NoteOn) {
    const count = (shared.noteOnCount ?? 0) + 1;   // starts at 1 when nothing has set it yet
    shared.noteOnCount = count;
    if (count % 100 === 0) {
      m.velocity = 2 ** m.valueBits - 1;           // the top on every 100th note on: 127 in MIDI 1.0, 65535 in MIDI 2.0
    }
  }
  forward(m);
}
```

About threads. A script is never reentrant (section 4): if two messages arrive together from two sources, the second waits its turn. So when only this script changes `shared.noteOnCount`, updating it is safe. If two *different* steps change the same shared variable, they can run at the same time, and an update can be lost (last write wins), just as Set memory steps in Patchbay work today. If you need the same shared variable twice in one call, read it once into a local.

**Patchbay's choices (decision 5).** In Patchbay, `run` holds the patch's *tags* and `shared` holds its *memories*. They come from the patch's one list of names, so a Set memory step can feed a script and a script can feed a Branch step. A patch has up to 64 of each. To give a script a new name, add a tag or a memory to the patch. Patchbay then starts the script again with the new name in place.

## 8. Number helpers (v1)

The helpers live in the `midi` object (section 4 explains why).

| Helper | Does |
| --- | --- |
| `midi.scaleUp(value, fromBits, toBits)` | Upscale a value with the MIDI 2.0 min-center-max rules (M2-115, section 3). 0 stays 0, the maximum stays the maximum, the center stays the center. |
| `midi.scaleDown(value, fromBits, toBits)` | Downscale by cutting off the low bits (M2-115, section 3.4). |
| `midi.scaleUpZero(value, fromBits, toBits)` | Upscale by zero extension, for the registered controllers that use it (RPN index 0 to 31, M2-115, section 4). |
| `midi.scaleDownZero(value, fromBits, toBits)` | Downscale by rounding to the nearest value, then stopping at the top of the smaller range (M2-115, section 4.4). `midi.scaleDownZero(0xAEBA, 16, 7)` is 87, and `midi.scaleDownZero(0xAF00, 16, 7)` is 88, as in the spec's table. |
| `midi.combine7(msb, lsb)` | Two 7-bit values into one 14-bit value: `(msb << 7) \| lsb`. |
| `midi.readAt(scope, name, bits)` | A `run` or `shared` variable at the resolution you ask for (section 7). |

```js
midi.scaleUp(96, 7, 16)           // 0xC104 (49412): the spec's table value for 96
midi.scaleUp(127, 7, 16)          // 0xFFFF
midi.scaleUp(64, 7, 32)           // 0x80000000: the center stays the center
midi.scaleDown(0xAEBA, 16, 7)     // 87: the spec's table value
midi.scaleDown(0xFFFFFFFF, 32, 7) // 127

const coarse = 0x40, fine = 0x20;
const v14 = midi.combine7(coarse, fine);   // 0x2020 (8224)
const v32 = midi.scaleUp(v14, 14, 32);     // a 14-bit pair on the 32-bit scale
const msb = v14 >> 7, lsb = v14 & 0x7F;    // and back apart: 14-bit values are small enough for >>
```

A script that uses them a lot can copy them into short names once, at load time. The short name is the same function under a name of your own, a bit like `using static` in C#. It's also a little faster, for the same reason as copying `Channels.Channel10` (section 5.1):

```js
const { scaleUp, scaleDown, combine7 } = midi;   // now scaleUp(96, 7, 16) works on its own
```

The helpers accept 1 to 32 bits and return a whole, non-negative number. A value too big for `fromBits` stops at its top, a negative value counts as 0, and a fraction loses the part after the point. Bad arguments (bits outside 1 to 32, scaling "up" to fewer bits, or anything that isn't a number) return `undefined`. Section 15.10 has every case.

## 9. Branching and deciding (v1)

It's ordinary JavaScript: `if`, `else`, `switch`, `?:`, `&&`, `||`, `!`, `<`, `===` and the rest. Short examples:

```js
// Drop everything on channel 10, keep the rest
if (m.channel === Channels.Channel10) { return; }
forward(m);
```

```js
// Keep only notes from 36 to 96, and drop quiet note ons. Note offs in the range still go through, and other messages pass.
if (m.kind === Kind.NoteOn || m.kind === Kind.NoteOff) {
  if (m.note < 36 || m.note > 96) { return; }
  if (m.kind === Kind.NoteOn && m.velocity < midi.scaleUp(16, 7, m.valueBits)) { return; }   // quieter than 16 out of 127
}
forward(m);
```

```js
// Different handling for MIDI 1.0 and MIDI 2.0 messages
if (m.protocol === Protocol.Midi1) { /* 7- and 14-bit values */ } else if (m.protocol === Protocol.Midi2) { /* 16- and 32-bit values */ }
```

```js
// Compare a field of the message with a shared variable. If nothing has set it, it's undefined and never matches.
if (m.kind === Kind.ControlChange && m.controller === shared.watchedController) { /* ... */ }
```

`switch` has the usual C rules: add `break;`, or it falls through to the next case.

Bounded loops are fine (`for (let i = 0; i < 16; i += 1)`). A loop that doesn't end gets cut off by the time limit (section 14).

## 10. Lookup tables (v2)

The host holds tables, such as ones you define in the step's settings (an editor, a list of numbers). A script reads them by name from `tables`. Like `run` and `shared` (section 7), the host decides which tables a script can see, and their names are fixed before the script's top-level code runs. A name that isn't there reads `undefined`, and throws in checking mode.

```js
// The step's settings hold two tables, noteMap and ccRename.

function onMessage(m) {
  if (m.kind === Kind.NoteOn || m.kind === Kind.NoteOff) {
    const mapped = tables.noteMap[m.note];                           // table indexed by note number
    if (mapped === undefined || mapped === Table.Empty) { return; }  // no entry: drop the note on and its note off
    m.note = mapped;
  } else if (m.kind === Kind.ControlChange) {
    const renamed = tables.ccRename[m.controller];
    if (renamed !== undefined && renamed !== Table.Empty) { m.controller = renamed; }
  }
  forward(m);
}
```

- A table is a `Float64Array`, a list of numbers. Each cell holds a whole number from -2,147,483,648 to 4,294,967,295. That covers a negative offset (a table of semitone shifts, say), any MIDI 2.0 value, and any whole 32-bit message word, which reads as the same positive number `m.words` gives. The index is the key: `tables.noteMap[60]` is the 61st entry.
- A cell the person left blank in the editor holds `Table.Empty`, which is `-Infinity`. No real cell can hold `-Infinity`, so a table with blank cells can still hold every 32-bit number. A table with 128 cells has a cell for every note and every controller number, so for those only `Table.Empty` can mean "no entry".
- An index past the end of the table gives `undefined`. `tables.noteMap.length` is the size. A script that indexes with a big number (a 32-bit value, say) has to check for `undefined` as well as `Table.Empty`.
- Lookups are as fast as in a list of 32-bit whole numbers. On one PC (AMD, x64), looking a note up in a 128-cell table took the same time, within about 1 nanosecond, whether the table was an `Int32Array`, a `Uint32Array` or a `Float64Array`, and whether or not it held values above 2,147,483,647. The cost is memory: 8 bytes a cell instead of 4.
- Tables are read-only. The host marks their memory as unchangeable, so writing a cell does nothing. QuickJS doesn't report that as an error, even in strict mode, so the step can't count it either. Because no script can change a table, the host keeps one copy of each table, outside each script's memory limit, and every script that uses it reads that copy.
- Proposed limit: 64 tables and 65,536 numbers in all per script.

## 11. SysEx (v3)

SysEx arrives in pieces: SysEx7 messages carry up to 6 data bytes each. A buffer joins them. The buffer is made at load time, has a fixed size, and never grows.

```js
const sx = midi.newSysEx(4096);        // 4 KB: room for something like a MIDI-CI program list

function onMessage(m) {
  if (m.kind !== Kind.SysEx7) { forward(m); return; }

  switch (sx.add(m)) {                 // add this piece's data bytes
    case SysEx.Incomplete:             // not finished yet: hold on
      return;
    case SysEx.Overflow:               // too big for the buffer
    case SysEx.Broken:                 // pieces out of order
      sx.clear();
      return;
    case SysEx.Complete:               // the whole message is in sx
      break;
  }

  // sx.length data bytes are in the buffer. There is no F0 or F7: UMP leaves them out.
  // sx.byte(0) is the first byte after F0.
  // ... read or change it here ...

  sx.forward(m.group);                 // cut it into SysEx7 pieces again and forward them
  sx.clear();
}
```

**Reading a MUID from a MIDI-CI message.** A MIDI-CI message is Universal SysEx: the bytes are `7E`, a device ID, `0D`, a sub-ID#2, a version, then the source MUID (4 bytes, 7 bits each, least significant first), then the destination MUID. A MUID is 28 bits and the broadcast MUID is `0x0FFFFFFF`.

```js
const isCi = sx.length >= 13 && sx.byte(0) === 0x7E && sx.byte(2) === 0x0D;
if (isCi) {
  const subId2     = sx.byte(3);
  const sourceMuid = sx.getMuid(5);    // bytes 5..8, LSB first, a number up to 0x0FFFFFFF
  const destMuid   = sx.getMuid(9);    // bytes 9..12
  shared.lastCiSender = sourceMuid;
}
```

**Building a MIDI-CI message from variables:**

```js
const reply = midi.newSysEx(256);
const ciVersion = 0x02;                // the MIDI-CI message format this script uses: 0x02 is MIDI-CI 1.2 (M2-101)

function startCi(buf, deviceId, subId2, version, sourceMuid, destMuid) {
  buf.clear();
  buf.push(0x7E);
  buf.push(deviceId);
  buf.push(0x0D);
  buf.push(subId2);
  buf.push(version);
  buf.pushMuid(sourceMuid);            // writes 4 bytes, LSB first
  buf.pushMuid(destMuid);
}

// A Discovery inquiry is sub-ID#2 0x70, sent to the broadcast MUID.
// The fields that follow are in the MIDI-CI specification (M2-101).
if (shared.myMuid !== undefined) {     // nothing to send until this device has a MUID
  startCi(reply, 0x7F, 0x70, ciVersion, shared.myMuid, 0x0FFFFFFF);
  reply.forward(m.group);              // cut it into SysEx7 pieces and forward them
}
```

Not decided yet (v3): one buffer per group (UMP allows SysEx from different groups to interleave), how a buffer's `forward` counts against the forward cap, and whether it takes an output.

**Holding SysEx changes the order.** While a script collects the pieces, the other messages it forwards in the meantime go out first. So the rebuilt SysEx comes out *after* messages that arrived while it was coming in. It goes out with the timestamp of its last piece, because it's sent from the call that handled that piece (section 15.9).

## 12. The Sequencer (v1 input and track, v2 output)

The script is the same. The host changes in four ways:

1. **One output.** `forward(m)` keeps the message.
2. **No `outputs`.** There's only one place to go.
3. **The Sequencer's own `run` and `shared`.** The Sequencer decides which names they hold, and its guide lists them (section 7). The plan: `shared` lasts while the sequence is open. `run` goes from the input script to the track script, so a value the input script sets reaches the track script. When one input feeds several tracks, each track's script gets its own copy, so a change on one track doesn't reach another. `run` is cleared when the track script forwards or drops the message.
4. **Order.** Input script, then track script, then (when armed) the echo you hear and the recording. For playback, the v2 output script runs just before a track's messages are sent to its destination.

When each one runs:

- **An input script** runs on every message that arrives on that input, before anything else in the app sees it. That includes the app's own listening, such as the keys that set live transpose (decision 11).
- **A track script** runs only when the track takes input from its device: when it's armed (for what you hear, what's recorded and what Capture keeps), or when an arpeggiator on it plays from the keys you hold. A track that isn't listening doesn't run its script.
- **An output script** (v2) runs while the track plays, armed or not.

```js
// Input script: ignore the keyboard's clock and active sensing, and set a floor under velocity.
// fullScale lets one number work for MIDI 1.0 and MIDI 2.0 keyboards.
midi.declare({ fullScale: true });

function onMessage(m) {
  if (m.kind === Kind.TimingClock || m.kind === Kind.ActiveSensing) { return; }
  if (m.kind === Kind.NoteOn && m.velocity < 0x2000) { m.velocity = 0x2000; }
  forward(m);
}
```

```js
// Track script: force everything onto channel 5, so a keyboard on any channel plays this track's synth
function onMessage(m) {
  if (m.channel !== undefined) { m.channel = Channels.Channel5; }   // messages without a channel have none to change
  forward(m);
}
```

```js
// Output script (v2): play this track an octave lower than it was written
function onMessage(m) {
  if (m.kind === Kind.NoteOn || m.kind === Kind.NoteOff) {
    if (m.note < 12) { return; }        // would go below 0: drop the note on and its note off together
    m.note = m.note - 12;
  }
  forward(m);
}
```

An output script changes what's *sent*. What's stored in the clip stays as it was recorded or drawn.

## 13. Scripts that make messages (v2)

In v1 a script answers messages. A *generator* script makes them. It runs on a clock (Patchbay and Glass), or when another control on a page changes (Glass), and it sends new messages built from what it knows. The language, `forward`, the message object and the helpers are all the same. What's new is how the script gets started, and that there's no incoming `m` to start from.

### 13.1 What's different

- **Nothing to copy from.** Build every message with `midi.newMessage()` and `reset` (section 5.7), and set `group` and `channel` yourself. `reset(kind, protocol)` gives a message on group 0 and channel 0 (section 15.7).
- **A tree of its own (Patchbay).** The Clock, MIDI Time Code and LFO steps already work this way: what they send comes from nowhere, so it carries nothing from an earlier step. In a generator, `run` variables start unset on each call.
- **Both at once.** One script can have `onMessage` and `onTick`. An arpeggiator listens for held notes in one and plays them in the other. The two never run at the same moment, because a script is never reentrant (section 4).
- **Same limits.** Every entry point has the time limit in section 14.
- **Messages meet destinations as they do today.** If a generated MIDI 2.0 message goes to a MIDI 1.0 destination, the host does whatever it already does for any message in that case. Glass, for one, scales the value to fit.

### 13.2 A clock (Patchbay and Glass)

You ask for a clock in `declare`:

```js
midi.declare({
  outputs: ["notes"],
  clock: { source: "own", ticksPerQuarter: 4 }     // a tick every sixteenth note
});
```

| Setting | Meaning |
| --- | --- |
| `source: "own"` | The host's own tempo. In Patchbay it's the step's tempo setting, as on its Clock and LFO steps. It starts when routing starts. |
| `source: "input"` | Follows the MIDI timing clock that arrives on the step's input (24 pulses per quarter note). Start, Continue and Stop come with it. |
| `ticksPerQuarter` | How many ticks you want per quarter note. Proposed: 1 to 96 for `own`. For `input` it has to divide 24 evenly: 1, 2, 3, 4, 6, 8, 12 or 24. |

`onTick(t)` runs on every tick. `t` is a host object like `m`, so it's reused and you shouldn't keep it:

| Field | Meaning |
| --- | --- |
| `t.tick` | Ticks since the clock started, counting from 0. |
| `t.sub` | Which tick this is within its quarter note, from 0 to `ticksPerQuarter - 1`. `t.sub === 0` is "on the beat". |
| `t.quarter` | Whole quarter notes since the start. |
| `t.running` | `true` while the clock runs. |
| `t.bpm` | The tempo, for `own`. `undefined` for `input` (we only count pulses). |
| `t.late` | `true` when this tick is being delivered after the next tick was already due, such as in a catch-up burst after a stall. A script can keep its place but skip sending on a late tick, so a stall doesn't come out as a flood of old notes. |
| `t.skipped` | How many ticks the host skipped just before this one, after a long stall (section 15.16). Usually 0. `t.tick` counts skipped ticks too. |

`onTransport(event)` runs when the clock starts, continues or stops. `event` is `Transport.Start`, `Transport.Continue` or `Transport.Stop`. A Start sends the count back to 0. `onStop()` runs when the host stops routing. Section 15.16 has the exact rules: when the first tick comes, what Continue does, and what runs first.

A step pattern on the host's own tempo:

```js
midi.declare({
  outputs: ["notes"],
  clock: { source: "own", ticksPerQuarter: 4 }
});

const pattern = new Uint8Array([36, 0, 0, 0, 36, 0, 0, 0, 36, 0, 0, 36, 0, 0, 0, 0]);   // 0 = rest
const note = midi.newMessage();
let sounding = 0;

function play(kind, n) {
  note.reset(kind, Protocol.Midi2);   // a blank MIDI 2.0 message
  note.channel  = Channels.Channel10;
  note.note     = n;
  note.velocity = 0xC000;
  forward(note);
}

function onTick(t) {
  if (sounding !== 0) { play(Kind.NoteOff, sounding); sounding = 0; }   // end the last note
  const n = pattern[t.tick % 16];
  if (n !== 0) { play(Kind.NoteOn, n); sounding = n; }
}

function onStop() {                                                     // don't leave a note hanging
  if (sounding !== 0) { play(Kind.NoteOff, sounding); sounding = 0; }
}
```

An arpeggiator that follows the clock coming in, and listens for held notes in `onMessage`:

```js
midi.declare({
  outputs: ["notes"],
  clock: { source: "input", ticksPerQuarter: 4 }
});

const held = new Uint8Array(16);      // held notes, up to 16
let heldCount = 0;
let step = -1;
let sounding = -1;
const out = midi.newMessage();

function play(kind, n) {
  out.reset(kind, Protocol.Midi2);
  out.note = n;
  out.velocity = 0xC000;
  forward(out);
}

function release() {
  if (sounding >= 0) { play(Kind.NoteOff, sounding); sounding = -1; }
}

function onMessage(m) {
  if (m.kind === Kind.NoteOn) {
    if (heldCount < 16) { held[heldCount] = m.note; heldCount += 1; }
  } else if (m.kind === Kind.NoteOff) {
    for (let i = 0; i < heldCount; i += 1) {
      if (held[i] === m.note) {
        held[i] = held[heldCount - 1];     // take it out; the order isn't kept
        heldCount -= 1;
        break;
      }
    }
  } else {
    forward(m);                            // everything else goes straight through
  }
}

function onTick(t) {
  release();
  if (heldCount > 0) {
    step = (step + 1) % heldCount;
    sounding = held[step];
    play(Kind.NoteOn, sounding);
  }
}

function onTransport(event) {
  if (event === Transport.Start) { step = -1; }
  if (event === Transport.Stop) { release(); }
}

function onStop() { release(); }
```

When a step follows an input clock, the clock messages (timing clock, Start, Continue, Stop) go to the clock and not to `onMessage` (decision 13).

If ticks are late, you still get them in order, and `t.tick` counts all of them, so a pattern never loses its place. `t.late` tells you which ones came late. After a long stall, such as a PC waking from sleep, the host doesn't deliver every tick it owes. It delivers at most one quarter note's worth, the newest ones, and skips the rest. `t.tick` still counts the skipped ones, and `t.skipped` says how many there were (decision 14, section 15.16):

```js
function onTick(t) {
  if (sounding !== 0) { play(Kind.NoteOff, sounding); sounding = 0; }   // always end a sounding note
  if (t.late) { return; }                                               // keep counting, but don't start old notes
  const n = pattern[t.tick % 16];
  if (n !== 0) { play(Kind.NoteOn, n); sounding = n; }
}
```

### 13.3 Other controls on the page (Glass)

A Glass script names the controls it reads and the destinations it sends to:

```js
midi.declare({
  outputs:  ["Synth"],                          // names from the layout's own destination table
  controls: ["cutoff", "drive"]                 // ids of controls in the layout
});
```

- A name in `outputs` has to be one of the layout's named destinations. A control in `controls` has to be an `id` in the layout. A name that isn't there is an error when the script loads.
- The `controls` object is the host's (section 7). It holds every control in the layout, whether or not the script lists it (decision 15). The `controls` list in `declare` says only which ones call `onControl` when they change.
- Names with a space or a hyphen need brackets: `outputs["Main Synth"]`, `controls["filter-cutoff"]`.
- A control object has:

| Field | Meaning |
| --- | --- |
| `controls.cutoff.value` | The control's value on the 32-bit scale, 0 to 4,294,967,295. It's the same scale as a MIDI 2.0 control change value, so you can assign it straight into one. |
| `controls.cutoff.fraction` | The same value as a number from 0 to 1. |

- A toggle or pad reads 0 when it's off and the top of the range when it's on (proposed).
- Any control in the layout can be read, whether or not its page is showing (decision 15).
- `onControl(c)` runs when a control the script watches changes. `c` is the same object as `controls.cutoff`, so you can compare them with `===`. If a control changes faster than the script runs, the host may skip steps in between, and the script sees the latest value.

Making a new message from two controls:

```js
midi.declare({
  outputs:  ["Synth"],
  controls: ["cutoff", "drive"]
});

const cc = midi.newMessage();

function onControl(c) {
  // "Brightness" is the cutoff, pushed up by as much as a quarter of the range by the drive knob.
  cc.reset(Kind.ControlChange, Protocol.Midi2);
  cc.controller = 74;
  cc.controllerValue = controls.cutoff.value + (controls.drive.value >>> 2);   // stops at the top of the range
  forward(cc, outputs.Synth);
}
```

Reading controls and a clock in one script, so a fader sets how deep a tremolo goes:

```js
midi.declare({
  outputs:  ["Synth"],
  controls: ["depth"],
  clock:    { source: "own", ticksPerQuarter: 24 }
});

const cc = midi.newMessage();

function onTick(t) {
  const phase = t.tick % 96;                                     // one cycle a bar (4 x 24 ticks)
  const triangle = phase < 48 ? phase / 48 : (96 - phase) / 48;  // 0 up to 1 and back down
  cc.reset(Kind.ControlChange, Protocol.Midi2);
  cc.controller = 1;                                             // mod wheel
  cc.controllerValue = Math.floor(triangle * controls.depth.value);
  forward(cc, outputs.Synth);
}
```

Where Glass's own clock tempo comes from (a layout setting, or a control) is Glass's choice (decision 18).

### 13.4 Rules for generators

- **A cap on how fast a script may send.** A clock script that sends too much could flood a device. Proposed: 10,000 messages a second per script, on top of the 64 per call. Over the cap, `forward` returns `false` and the step counts it.
- **Reading, not writing, controls.** v2 doesn't let a script change a control's value. If it's added, a script's own change won't call `onControl` again, so a script can't loop on itself (decision 16).
- **Scripts from someone else.** A clock or a control makes a script able to send on its own, with nothing coming in, so the rule in section 2 matters more here. The same rule covers both: the app asks before it runs a script the person didn't write (decision 17).

## 14. Writing fast scripts, limits and mistakes

### The fast subset

A script that follows these rules runs at about the speeds in section 1.

- **Do:** numbers and booleans, `let` and `const`, `if`, `switch`, `for` and `while` with a clear end, your own functions, host objects (`m`, `run`, `shared`, `tables`), typed arrays, the `Math` functions.
- **Avoid inside `onMessage`:** `{ }` objects, `[ ]` arrays, `=>` closures, strings, `new`, spread (`...`), `.map` and `.forEach`. Every one of these allocates memory and makes the next message slower. Do them once at load time.
- **Never:** `BigInt`, `eval`, `Function(...)`, anything that waits. These aren't available. The host compiles a script before it runs it, then runs it with no way to compile more, so `eval` and `Function(...)` throw an error. It removes the `BigInt` function and refuses a BigInt literal like `10n` when the script loads. (QuickJS itself still understands those literals, so that check is what enforces it.) Section 15.8 lists everything that's left out, and why.

The host can count how many times a script asks for memory while it handles messages and show that number on the step. A script that allocates on every message gets a visible warning, because that's what makes a real-time script glitch.

The fast subset is also the part of JavaScript a smaller, faster engine could run. Writing to it keeps scripts portable.

### Limits (proposed, to be measured)

| Limit | Default |
| --- | --- |
| Slow-call warning | Longer than 100 microseconds. Report it to the host; this is not a timeout. |
| Hard timeout for one `onMessage` call | 10 milliseconds by default. The host may set a different timeout for each step. |
| Timeouts before the step is turned off | 3 within 1 second (proposed). See "The breaker" below. |
| Time for a whole block of messages that arrive together | Measured separately. The host decides whether to impose a block budget and how to handle it (decision 7). |
| Memory per script | 1 MB |
| Stack per script (how deep calls can go) | 64 KB, enough for ordinary code and a little recursion |
| Script size | 256 KB of text (proposed). A bigger script doesn't load. |
| Top-level code at each start | 100 milliseconds (proposed). The host may set a different limit for each step. Top-level code that runs longer, or runs out of memory, stops the script from loading. |
| Compiling | No time limit of its own. QuickJS can't stop partway through compiling, so the size limit is what keeps it short. Measure how long 256 KB takes on the slowest PC we support. It happens off the message path. |
| `forward` calls per message | 64 |
| Outputs per script | 64 |
| `run` and `shared` names | Up to the host. Patchbay: up to 64 each per patch (the same list Patchbay already has) |
| Tables | 64 tables, 65,536 numbers in all |
| Warning and hard timeout for one `onStart`, `onTick`, `onTransport`, `onStop` or `onControl` call | The same policy as `onMessage`, using that step's host-set timeout. |
| Messages a generator may forward per second | 10,000 per script (v2) |
| Ticks per quarter note | 1 to 96 on the host's own clock. A divisor of 24 when following an input clock (v2) |

Each script has its own copy of the engine (a QuickJS *runtime*), so the memory limit is per script, and one script's memory and clean-up never slow down another.

**Slow is not fatal.** A call that takes 250 microseconds is slow, but it has not timed out. Count it and report its duration to the host. If it returns normally, its forwards are delivered as usual. Crossing the warning threshold alone never throws an error, drops a message, or bypasses the step, including in checking mode. Patchbay can show that a step is slow; another host may choose a different response.

**The host owns the timeout.** A host can allow more time for a step that is not performance-critical, or less time for a step that is. The timeout is a host setting, not something the script can raise. The 10-millisecond default is a guard against runaway work, not a target processing time or a promise about latency.

**The breaker.** A timeout guards one call, but a script that times out on *every* message still costs 10 milliseconds a message. Messages from one source wait their turn, so on a busy controller the wait grows until the MIDI service starts dropping messages to this app. So when a step reaches the host-set hard timeout 3 times within 1 second (proposed), the host turns the step off. Running out of memory counts the same as a timeout here (section 15.11). When the host turns the step off, it ends the notes the script started (section 15.12):

- While it's off, the script isn't called. Each message is handled as decision 4 says for an error: dropped by default, or passed on untouched if the person chose that for the step. Nothing is sent from `onStop` or any other entry point.
- The step shows that it's off and why, and the host counts it (the "Turned off" count, below).
- It comes back on when the script is edited, when routing starts again, or when the person turns it back on.
- Slow calls never count toward the breaker. Only hard timeouts and running out of memory do. Other errors don't, because they end quickly.
- The host may set a different count or window for each step, like the timeout.

### When a script goes wrong

| What happened | What the host does |
| --- | --- |
| The script throws an error | The message is dropped, along with anything the call already forwarded. The error is counted and the last error text is kept for the step. The script stays loaded. |
| It reaches the host-set hard timeout | The call is cut off at the next engine interrupt check. Same as a thrown error. The script can't catch this one with `try`. A slow-call warning alone does not take this path. Three in a second turn the step off (the breaker, above). |
| It calls too deep (the stack limit) | Same as a thrown error. |
| It runs out of memory | Same as a thrown error, and then the host reloads the script, off the message path, because the engine may not be safe to use after that. The host ends the notes the old copy started (section 15.12), and the script starts again from its top-level code. Until it's back, messages are handled as section 15.1 says for a start in progress. Running out of memory counts toward the breaker, so a script that keeps doing it is turned off instead of reloading forever. A reload that fails is a load failure (next row). |
| It fails to load (a syntax error, a missing `onMessage`, a bad `declare`, JavaScript that section 15.8 refuses, more than 256 KB of text, or top-level code that throws, runs too long or runs out of memory) | The step passes nothing and shows the error. The host doesn't try again on its own. It tries again when the script is edited, when routing starts again, when the host's names change, or when the person asks (section 15.1). |

Whether an error drops the message or passes it on untouched is decision 4.

**An error can leave work half-done.** A call that ends early throws away its forwards and its changes to `run`, so a message passed on after an error carries the run variables it came in with (decision 4). It doesn't undo anything else. Your `let` variables, typed arrays and `shared` keep whatever the call wrote before it stopped. (The host can't undo `shared`, because other steps may already have read it.) A script that changes several related values (a list of held notes and its count, say) should change them in an order that's safe to stop in the middle of. That includes `onStop`: its forwards are thrown away on an error too (decision 24), and the host ends the script's notes after it anyway (section 15.12).

**Error text.** The app's own messages ("The script took too long", "Output 'nots' doesn't exist") come from its resource files, so they're translated like the rest of the app. Messages from the JavaScript engine itself, such as a syntax error or `x is not defined`, are in English, as the engine writes them. Both come with the line number.

### Counted, not stopped

Some mistakes don't stop a script. The thing it asked for just doesn't happen, and the step counts it. This document calls that **ignored and counted**. The host also counts slow calls, which are not mistakes. The step exposes these counts:

| Count | What it counts |
| --- | --- |
| Ignored | Writes and calls that did nothing because they were mistakes: a field the message doesn't have, a read-only field, a value that isn't a number, an output that doesn't exist, a bad bit range, a velocity write on a note off. |
| Refused | Forwards that went over a cap (64 per call, or the generator rate). They aren't mistakes, so they're never errors. |
| Slow | Calls that took longer than 100 microseconds, whether or not they later timed out. The host also receives the duration, so it can show how slow the step is. |
| Errors | Calls that ended early: a thrown error, the hard timeout, the stack limit or the memory limit. |
| Turned off | Times the breaker turned the step off. The step also shows whether it's off now. |

### Checking mode

Reading a misspelled name gives `undefined` (section 5.1). In checking mode (a "Check script" button, and the test runner in section 16), anything this document calls **ignored and counted** throws an error instead, and so does reading a name that doesn't exist at all on `m`, `run`, `shared`, `host`, `tables` or `outputs`, or writing one on any host object (section 15.15). It's slower, and that's fine when you're testing. The API is the same in both modes. A name that exists but doesn't apply to the current message (like `m.channel` on a system message) still *reads* as `undefined` in both, and so does a `getBits` or `getByte` read outside the message (section 15.10). Reads are never counted. Forwards over a cap are refused in both modes, never thrown.

### `console`

`console.log(...)` writes a line to the script's console, a bit like `printf`. `console.warn(...)` and `console.error(...)` do the same, with the line marked as a warning or an error. JavaScript programmers know these from web browsers and Node.js, and examples online use them.

```js
function onMessage(m) {
  if (m.kind === Kind.NoteOn) {
    console.log("note", m.note, "velocity", m.velocity);
  }
  forward(m);
}
```

- **Where it shows up.** Each script step has a console window in the app (Patchbay and the Sequencer), and the command-line test runner prints it (section 16). The host keeps the last lines (proposed: 1,000) while no window is open, so you can open it after something goes wrong.
- **What it costs.** Making the text allocates memory, so `console` is for writing and testing. The host takes a limited number of lines a second (proposed: 100) and counts the ones it drops, so a busy script can't flood the app. Take the calls out when the script works.
- **Not a clock.** The console shows when each line was written, but the script itself still can't read the time.

### Common mistakes

```js
if (m.velocity = 0) { ... }          // assigns 0! (use ===)
if (m.note == "60") { ... }          // works, but don't: use === and numbers
m.raw.note = m.raw.note + 12;        // raw is cut to 7 bits, not clamped: 120 + 12 becomes 4
m.value >> 8                         // wrong for 32-bit values: use >>>
let saved = m;                       // saves a reference, not a copy (section 3)
shared.count += 1;                   // if count was never set: undefined + 1 is NaN, which is ignored, so it never starts
```

## 15. The exact rules

This section is for whoever builds a host or writes the tests. Each rule settles an edge case the earlier sections skip. Where they seem to differ, this section wins.

### 15.1 Starting, running and stopping

A script is a classic script, not a module, so `import` and `export` aren't allowed. Each start goes in this order:

0. **Approval.** If the app has to ask the person first (section 2), it asks before step 1, and nothing below happens until they say yes. Until then the app may check the script's size and show its hidden characters, because those are checks on the text, but the engine never sees it. It isn't compiled, it isn't checked for refused JavaScript, and none of it runs, top-level code included. The test runner treats every script as approved.
1. The host makes a new engine for the script (section 15.11), with its memory and stack limits already set, and compiles it, off the message path. A syntax error, a script over the size limit, anything section 15.8 refuses, or running out of memory while compiling, stops here. The host then sets up `run`, `shared`, `host` and (v2) `tables` and `controls`, with every name they'll hold (section 7). Their values are whatever the host has for them at that moment. The test runner applies a case's `shared` fixtures here, before step 2.
2. The top-level code runs once, within its own time limit (section 14). It can call `midi.declare`, once (section 15.14). Calling `declare` a second time, or from a function the host calls later, is an error. A script that doesn't call it has one output (number 0). `forward` returns `false` here and sends nothing. `outputs` reads as empty until `declare` runs, then holds the declared names. When the top-level code ends, the set of names in `outputs` is fixed for as long as the script is loaded.
3. The host looks up the entry points, which have to be function declarations. A v1 script needs `onMessage`. A v2 generator needs at least one of `onMessage`, `onTick` and `onControl`. Without one, the script doesn't load.
4. v2: `onStart()` runs, if there is one. It can `forward`.
5. `onMessage(m)` runs for each message (section 15.2). v2 generators also get `onTick`, `onTransport` and `onControl`.
6. When routing stops, the v2 `onStop()` runs, if there is one, and can `forward`. Then the host ends any notes the script started and didn't end (section 15.12), and throws the engine away.

A start happens when the script loads, when it's edited, when routing starts again, when the host changes the names it provides in `run`, `shared` or `tables` (section 7), and after the engine runs out of memory (section 15.11). If a copy of the script is already running, the host throws it away first, and ends the notes it started (section 15.12). So `let` variables start fresh every time (decision 6). The values in `run` and `shared` last as long as the host says: in Patchbay, memories last until the app closes (section 7).

**When a start fails.** Steps 1 to 3 can fail: a syntax error, a script that's too big, JavaScript section 15.8 refuses, a bad `declare` (section 15.14), a missing entry point, or top-level code that throws, runs past its time limit or runs out of memory. Then the script doesn't load. The step passes nothing and shows the error. The host doesn't try again on its own, so a script that can't load never loops. It tries again when the script is edited, when routing starts again, when the host's names change, or when the person asks.

**While a start runs.** It happens off the message path, so it can take a while without holding up other steps. A host may load its scripts before routing starts, so no message has to wait. A message that arrives at a step while its script is loading is handled as decision 4 says for an error, but isn't counted as one.

**`run` and `shared` in each entry point.** What they hold outside `onMessage` is the host's choice, and its guide says. If a host provides no `run` values in an entry point (Patchbay's top-level code, `onStart`, `onStop` and generator calls, for example), the names are still there: reads give `undefined`, and writes are kept only until that call ends.

```js
midi.declare({ outputs: ["out"] });   // fine: top-level code, once

function onMessage(m) {
  midi.declare({ outputs: ["x"] });   // error: declare works only in top-level code
}
```

**Not reentrant. There is no concurrency inside a script.** The host never calls a script while that script is still running: not from another thread, not from the same thread, and not from inside a host helper the script called. For every entry point, one call ends before the next begins. A message or tick that arrives during a call waits its turn, and is never run alongside it. The host keeps each script to one call at a time with a lock or queue of its own. Two different scripts may run at the same time on different threads, and they share only `shared` (section 7).

### 15.2 How messages reach a script

- **From the COM callback.** A host receives messages through the Windows MIDI Services COM extension callback (`IMidiEndpointConnectionRaw`), not the WinRT `MessageReceived` event. It splits each block of words the service hands over into single messages, without allocating, and calls the script once for each. Patchbay's route engine already works this way. The WinRT event makes new objects for every message, and that cost would count against the script. The Sequencer still uses the WinRT event for its inputs today, so moving it is a v1 task (section 17).
- **One message per call.** `onMessage` always gets exactly one message, even when several arrive together. A script never sees a block.
- **Order.** Messages from one source reach the script in the order they were received. There's no order between different sources: when two keyboards play at once, either one's message can come first.
- **One timestamp per block.** Messages that arrived in the same block share its timestamp (section 15.9).
- **Time for a block.** Measure the whole block as well as each call. The 100-microsecond warning does not bound either one. With a 10-millisecond per-call timeout, 64 calls could take about 640 milliseconds before device output is flushed, plus host overhead and interrupt-check delays. A host may impose a separate block budget. If it does, it must define and report what happens to messages still waiting; the scripting contract does not silently drop or pass them through. How long a whole block may take is part of decision 7.

### 15.3 `forward`, outputs and names

**When forwards go out** (decision 20).

- The host holds each forward made during a call, with a copy of the words and the run variables at that moment.
- When the call returns normally, it delivers them in the order they were made. Messages to each output keep their order.
- A host may also hold messages for a device until it has handled the whole block, then send them together. Patchbay already does this.
- If the call ends with an error, the host throws that call's forwards away, in every entry point, `onStop` included (decision 24). Forwards from earlier calls in the same block still go out.
- If the call ends with an error, the host also undoes the call's changes to `run`. Before the call, it keeps a copy of the incoming words and of the run variables. With decision 4's pass-through option, the original words go on with the run variables they came in with, even after the script changed `m` or `run`. A host can skip the copy for a step that drops messages on an error.
- Because nothing goes out until the call returns, a message can't come back around into the script while it's still running. (Patchbay also refuses a loop between steps with no device in it.)

```js
function onMessage(m) {
  forward(m);                 // held, not sent yet
  m.channel = 1;
  forward(m);                 // held
  notAFunction();             // a ReferenceError ends the call, so neither copy goes out
}
```

**The output argument.**

| Call | What happens |
| --- | --- |
| `forward(m)` | Output 0. |
| `forward(m, outputs.notes)` | The output named `notes`. |
| `forward(m, 1)` | Output 1, counting from 0 in the order declared. |
| `forward(m, undefined)`, which is also what `forward(m, outputs.nots)` passes | Ignored and counted. Returns `false`. |
| `forward(m, 99)` with fewer outputs, `forward(m, -1)`, `forward(m, 1.5)`, `forward(m, "notes")` | Ignored and counted. Returns `false`. |
| `forward(x)` where `x` isn't a message | Ignored and counted. Returns `false`. |
| `forward` in top-level code | Returns `false`. Nothing is sent and nothing is counted. |
| A forward over a cap | Refused and counted. Returns `false`. |

**`outputs`** is a host object with one number for each declared output, in the order declared: `outputs.notes === 0`. Its names are fixed when the top-level code ends (section 15.1), and a script can't add, change or delete them. In checking mode, reading a name that isn't declared throws.

**Output names.** In Patchbay, an output name works after a dot: letters, digits and `_`, not starting with a digit. It's up to 32 characters, and unique in the script, even when only the case differs: `Notes` and `notes` can't both be there. A name that breaks a rule, an empty list, or more than 64 outputs, is a load error (section 15.14). The step shows the name on screen unless the person gives that output a label of its own, so a label can change without breaking the script. In Glass, the names are the layout's own destination names (section 13.3).

### 15.4 Writing a number

One rule covers every write the host can see: named fields, `m.raw`, `setBits`, `setByte`, `run` and `shared`.

1. **It has to be a number.** A string, `true` or `false`, `null`, an object, or `NaN` is ignored and counted. Nothing is converted for you: `m.note = "60"` does nothing. The one exception: writing `undefined` to `run` or `shared` clears the variable.
2. **A fraction loses the part after the point,** toward zero. 3.9 becomes 3, and -3.9 becomes -3.
3. **Then it depends on where it goes.**
   - **Named fields, `run` and `shared`** stop at the nearest end of their range. `Infinity` gives the top and `-Infinity` gives the bottom. `run` and `shared` hold 0 to 4,294,967,295.
   - **`m.raw`, `setBits` and `setByte`** keep the low bits that fit, like `(value >>> 0) & mask` in C, so -1 becomes all ones. `Infinity` and `-Infinity` have no bits, so they're ignored and counted.
   - **`m.words`** is a plain typed array, and the host can't see writes to it. JavaScript's own rules apply: a `Uint32Array` keeps the low 32 bits, `NaN` and `Infinity` become 0, and a fraction loses the part after the point.
   - **Tables** are read-only. Writing a cell does nothing, and the host can't see the write to count it (section 10).

```js
m.velocity = 70000;        // on a MIDI 2.0 note: 65535, the top
m.velocity = 1000.7;       // 1000
m.velocity = "loud";       // ignored and counted (throws in checking mode)
m.raw.note = 200;          // 72: 200 & 0x7F
m.raw.note = -1;           // 127: all ones
shared.count = -5;         // 0
shared.count = undefined;  // cleared
m.words[1] = -1;           // 0xFFFFFFFF: the typed array's rule, not the host's
```

### 15.5 Which fields each message has

| Type | Messages | `group` | `channel` | Other named fields |
| --- | --- | --- | --- | --- |
| 0 | Utility | no | no | none |
| 1 | System common and real time | yes | no | none (use `m.raw`) |
| 2 | MIDI 1.0 channel voice | yes | yes | by kind (below) |
| 3 | SysEx7 | yes | no | none |
| 4 | MIDI 2.0 channel voice | yes | yes | by kind (below) |
| 5 | SysEx8 and mixed data set | yes | no | none |
| D | Flex data | yes | only when its 2-bit address field is 0 (one channel). When it's 1 (the whole group), or 2 or 3 (reserved by the spec), `channel` reads `undefined`. | none |
| F | UMP stream | no | no | none |
| 6 to C, and E | Reserved by the spec | no (decision 22) | no | none. Use `getBits` and `m.words`. |

"No" means the field reads `undefined`, and writing it is ignored and counted. The group and channel columns come from the Windows MIDI Services SDK (`MidiMessageHelper.MessageTypeHasGroupField` and `MessageTypeHasChannelField`), asked once for each type when the engine starts and kept in the host's table (section 17). For Flex Data, the host then checks the address field, as the table says.

| Field | Kinds that have it |
| --- | --- |
| `note` | `NoteOn`, `NoteOff`, `PolyPressure`, and the per-note kinds: `PerNotePitchBend`, `RegisteredPerNoteController`, `AssignablePerNoteController`, `PerNoteManagement` |
| `velocity` | `NoteOn`, `NoteOff` |
| `pressure` | `PolyPressure`, `ChannelPressure` |
| `pitchBend` | `PitchBend`, `PerNotePitchBend` |
| `controller`, `controllerValue` | `ControlChange` |
| `controllerBank`, `controllerIndex` | `RegisteredController`, `AssignableController`, `RelativeRegisteredController`, `RelativeAssignableController` (bank and index, 0 to 127). `RegisteredPerNoteController` and `AssignablePerNoteController` have an index only (0 to 255). |
| `program` | `ProgramChange` |
| `bankMsb`, `bankLsb` | A MIDI 2.0 `ProgramChange` whose "bank valid" bit is set |

**Banks.** When the bank valid bit is clear, `m.bankMsb` and `m.bankLsb` read `undefined`, and writing them is ignored and counted. Writing them never sets the bit. To add a bank to a program change, set the bit first: `m.raw.bankValid = 1;`. In MIDI 1.0, a bank arrives as separate control changes (CC 0 and CC 32), so read it with `controller` and `controllerValue`. (Patchbay's own Bank parts also read CC 0 and CC 32 on MIDI 1.0 messages. In a script, each field means one thing.)

**Read-only:** `type`, `kind`, `protocol`, `wordCount` and `valueBits`. Writing them is ignored and counted.

### 15.6 `m.value` for each kind

| Kind | `m.value` is | `m.valueBits` (MIDI 1.0 / 2.0) | Scale with `fullScale` |
| --- | --- | --- | --- |
| `NoteOn`, `NoteOff` | `m.velocity` | 7 / 16 | 16 bits |
| `PolyPressure`, `ChannelPressure` | `m.pressure` | 7 / 32 | 32 bits |
| `ControlChange` | `m.controllerValue` | 7 / 32 | 32 bits |
| `PitchBend` | `m.pitchBend` | 14 / 32 | 32 bits |
| `PerNotePitchBend` | `m.pitchBend` | none / 32 | 32 bits |
| `RegisteredController`, `AssignableController`, `RegisteredPerNoteController`, `AssignablePerNoteController` | the 32-bit data, exactly | none / 32 | 32 bits |
| `RelativeRegisteredController`, `RelativeAssignableController` | the 32-bit data as a signed number, -2,147,483,648 to 2,147,483,647 (the spec stores it as two's complement) | none / 32 | 32 bits |
| Everything else, including `ProgramChange` | `undefined` | `undefined` | |

Without `fullScale`, `m.value` has `m.valueBits` bits.

For the registered and assignable controllers, `m.value` is the only named field for the data. Writing `m.value` writes the same field on the same scale, with the same protections. In particular, by default, a friendly velocity write through either `m.value` or `m.velocity` is ignored and counted on a MIDI 1.0 note on whose stored velocity is 0. With `velocityZeroIsNoteOff: false`, that message is an ordinary note on, and the write works (section 5.2). A relative value stops at the ends of its signed range.

### 15.7 `reset` and `newMessage`

- **`midi.newMessage()`** gives four zero words. That's a Utility NOOP (type 0). It has no group, channel or other named fields, so writes to them are ignored and counted until you call `reset`.
- **`reset(kind, protocol)`** makes a message of that kind, in MIDI 1.0 (`Protocol.Midi1`) or MIDI 2.0 (`Protocol.Midi2`). It clears all four words, then sets the type and the status. Group and channel are 0, and so is every other field, with two exceptions that start in the middle:
  - **Velocity** on a note on or note off: 64 in MIDI 1.0, 0x8000 in MIDI 2.0. By default, a MIDI 1.0 note on with velocity 0 would be a note off, and its velocity couldn't be written (section 5.2).
  - **Pitch bend:** the center, so a new pitch bend means "no bend".
- **What it can make:** every kind in section 5.2 except `SysEx7`, `SysEx8`, `MixedDataSet`, `FlexData`, `Utility`, `Stream` and `Unknown`. Kinds that exist only in MIDI 2.0 (the registered, assignable, relative and per-note kinds) can't be made with `Protocol.Midi1`. System messages are the same in both, so the protocol is ignored for them and can be left out. A channel message needs one: `reset(Kind.NoteOn)` on its own fails.
- **When it can't,** it returns `false` and leaves the message as it was. That's ignored and counted, so it throws in checking mode.

```js
const out = midi.newMessage();                         // a Utility NOOP until reset

function onMessage(m) {
  if (!out.reset(Kind.PerNotePitchBend, Protocol.Midi1)) {
    // false: MIDI 1.0 has no per-note pitch bend, and out is unchanged
  }
  out.reset(Kind.PitchBend, Protocol.Midi1);           // true: a MIDI 1.0 pitch bend at the center
  forward(m);
}
```

### 15.8 The JavaScript you get

The engine is QuickJS-ng, with only part of the standard library.

| Available | Not available |
| --- | --- |
| `Object`, `Array`, `Number`, `Boolean`, `String`, `Symbol`, `Reflect`, `Iterator`, the `Error` types, `Math` (but not `Math.random`), `ArrayBuffer`, typed arrays with `Number` elements, `DataView` (without its BigInt accessors), `globalThis`, and the host's own `console` (section 14) | `Date`, `Math.random`, `performance`, `eval`, `Function(...)` as a way to compile code, `Promise`, and everything that makes one (such as `Array.fromAsync`), `async` and `await`, generators (`function*`), `import` and `export`, `BigInt` and literals like `10n`, `BigInt64Array`, `BigUint64Array`, regular expressions (`RegExp` and `/.../`), `JSON`, `Proxy`, `Map`, `Set`, `WeakMap`, `WeakSet`, `WeakRef`, `FinalizationRegistry`, `SharedArrayBuffer`, `Atomics`, `ArrayBuffer`'s `transfer`, `transferToFixedLength` and `transferToImmutable`, `queueMicrotask`, `atob`, `btoa` |

Why each one is out:

- **No clock or randomness** (`Date`, `performance`, `Math.random`). A script's output depends only on what comes in, so a test gives the same answer every time. A seeded random is on the list for later (section 18).
- **No waiting** (`Promise`, `async`, `queueMicrotask`). Nothing runs after a call returns.
- **No compiling** (`eval`, `Function(...)`). A script is compiled once, when it loads.
- **No `BigInt`.** Data wider than 32 bits is available through words or bytes.
- **No shared memory** (`SharedArrayBuffer`, `Atomics`). Scripts don't share memory with anything.
- **No taking memory away** (`transfer` and the two methods like it). They'd let a script pull the host's own memory out from under `m.words` (section 15.15).
- **The rest** (`RegExp`, `JSON`, `Proxy`, `Map`, `Set`, the weak references, `atob`, `btoa`) isn't needed for MIDI, and allocates. Adding one later is easy. Taking one away later would break scripts.

How the host makes it so, in this order:

1. **Build the engine without the parts in the right column,** then remove anything still exposed before the script runs. This includes `BigInt`, `BigInt64Array`, `BigUint64Array`, the BigInt get/set methods on `DataView.prototype`, `Math.random`, `SharedArrayBuffer`, `Atomics`, `transfer`, `transferToFixedLength` and `transferToImmutable` on `ArrayBuffer.prototype`, `queueMicrotask`, `Promise`, and every function that returns a promise, such as `Array.fromAsync`. QuickJS-ng keeps no promise constructor when `Promise` is left out, so a test has to show that calling an `async` function, or anything else that would make a promise, fails with an error and doesn't crash.
2. **Compile in a context that has no RegExp compiler.** QuickJS-ng's parser then refuses a regular expression literal itself ("RegExp are not supported"), with the line. No scanner has to find `/.../`.
3. **Then scan the tokens for the rest.** QuickJS still *reads* `10n`, `async`, `await`, `function*`, `yield` and `import` even with the objects behind them gone. So after a successful compile, a load check scans the script's tokens and refuses those, with an error that gives the line. It refuses the words `async`, `await`, `yield` and `import` anywhere except right after a `.` (where they're property names), so a variable can't be named `async` either. Because step 2 already refused every regular expression, each `/` the scanner meets is division or the start of a comment. That's the case that makes JavaScript hard to scan, and it's gone. The scanner still has to skip strings, template literals and comments correctly.
4. **Run in a second context that has no compiler.** The script compiled in step 2 runs in a context without one. So `eval(...)`, `Function(...)` and `(function () {}).constructor(...)` throw a `TypeError`.

Also:

- `console` is the host's own, which writes to the step's console. QuickJS's own `console` isn't used.
- `Kind`, `Protocol`, `Channels`, `Groups`, `console` and `midi` are frozen, and so are the reserved `Table`, `Transport` and `SysEx` (section 4). `run`, `shared`, `host`, `outputs`, `tables` and `controls` are host objects whose names are fixed (sections 7 and 15.1). None of the host's globals can be reassigned, deleted or declared again. A script that tries doesn't load, or fails on that line (section 4).

### 15.9 Same objects every time, and timestamps

**Same objects.** `m`, `m.words`, `m.raw`, `run`, `shared`, `tables` and `outputs`, and in v2 `t` and each control `c`, are the same objects on every call. The host doesn't make new ones, so reading them never allocates. Keeping a reference is allowed, but it always shows the *current* message, never an old one. To keep a message, copy it (section 5.8). A message from `midi.newMessage()` keeps the same `words` and `raw` for as long as it exists. The memory behind them stays put too (section 15.15).

**Timestamps.**

- Every message a call forwards carries the timestamp of the message that started the call. That includes messages built with `newMessage` and SysEx forwarded from a buffer. Messages that arrived in the same block share one timestamp (section 15.2).
- v2: in `onTick`, the time the tick was due on the host's own clock, or the timestamp of the pulse that made it when following an input clock. In `onTransport`, the timestamp of the Start, Continue or Stop message. In `onControl`, the time the control changed. In `onStart` and `onStop`, the time routing started or stopped. In a Sequencer output script, the time the track plays the message.
- The note offs the host sends itself, when it replaces or stops a copy of a script, carry the time it sends them (section 15.12).
- Scripts can't read or change a timestamp in version 1 (decision 21). Reading `m.timestamp` gives `undefined`, like any name that doesn't exist, and throws in checking mode.

### 15.10 Bit and scale helpers at the edges

For `getBits(word, high, low)`, `setBits(word, high, low, value)`, `getByte(n)` and `setByte(n, value)`:

| Case | Reading gives | Writing |
| --- | --- | --- |
| `word` is 0 to `m.wordCount - 1`, and `31 >= high >= low >= 0`, all whole numbers | the bits | stores the value by the rule in section 15.4 |
| `word` is negative, or `m.wordCount` or more | `undefined` | ignored and counted |
| `high` is less than `low`, or a bit is outside 0 to 31 | `undefined` | ignored and counted |
| An argument isn't a whole number (`1.5`, `NaN`, `"2"`) | `undefined` | ignored and counted |
| The range covers any of bits 31 to 28 of word 0 (the type) | the bits | the whole write is ignored and counted |
| `n` is 0 to `4 * m.wordCount - 1` | the byte | stores the value by the rule in section 15.4 |
| `setByte(0, value)` | | always ignored and counted, because byte 0 holds the type. Use `m.group` or `setBits(0, 27, 24, value)`. |

Ranges are measured against `m.wordCount`, the message's own size. To reach the unused words after a shorter message, use `m.words` (section 5.5).

For the scale helpers:

- **The value.** Not a number gives `undefined`. A fraction loses the part after the point. Below 0 counts as 0. Above the largest `fromBits` number (2 to the `fromBits`, minus 1) counts as that largest number.
- **The bits.** Whole numbers from 1 to 32. `scaleUp` and `scaleUpZero` need `toBits` to be at least `fromBits`. `scaleDown` and `scaleDownZero` need it to be at most `fromBits`. Equal bits return the value. Anything else gives `undefined`.
- **`combine7(msb, lsb)`.** Each part loses any fraction, then stops at 0 and 127. Not a number gives `undefined`.
- A scale helper that gives `undefined` for a bad argument (bits, or a value that isn't a number) counts it as ignored, so it throws in checking mode. Bringing a value into range (a fraction, below 0, too big for `fromBits`) is not a mistake: it isn't counted and never throws.
- `getBits` and `getByte` reads that give `undefined` are not counted and never throw, in either mode. A script can probe a word that may not be there, the same way it reads a field a message may not have. Only the matching writes are counted.

```js
m.getBits(1, 31, 16);          // velocity, on a MIDI 2.0 note on (two words)
m.getBits(1, 31, 16);          // undefined on a MIDI 1.0 note: it has one word
m.getBits(0, 8, 14);           // undefined: high is below low
m.setBits(0, 31, 24, 0x45);    // ignored: it covers the type bits
midi.scaleUp(200, 7, 16);      // 200 is more than 7 bits, so it counts as 127: 0xFFFF
midi.scaleUp(-3, 7, 16);       // counts as 0: 0
midi.scaleUp(64, 16, 7);       // undefined: that's scaling down
midi.combine7(1, 300);         // 300 stops at 127: 0xFF
```

### 15.11 The engine, memory and the time limit

- **One engine per script.** Each script gets its own QuickJS runtime. The memory limit (1 MB) and the stack limit (64 KB) are set on that runtime, and its clean-up (garbage collection) never pauses another script.
- **Measuring a call.** The host measures elapsed time with a monotonic clock, from entry to return or abort, including host helpers called by the script. Time waiting to enter the script and time delivering its completed forwards are measured separately. These measurements do not expose a clock to the script.
- **The warning.** Record one slow-call count when a call takes longer than 100 microseconds, and report its duration to the host without stopping it. A host decides how to present or handle repeated warnings. This is separate from the hard timeout.
- **The hard timeout.** QuickJS checks back with the host every so often while a script runs. At the step's host-set deadline (10 milliseconds by default), the host requests an interrupt. The engine ends the call with an error that the script's `try` can't catch, and that call's pending forwards are discarded. The host also checks the deadline when the call returns, before delivering its forwards, so returning after the deadline does not avoid the timeout. A timeout by itself does not require a runtime reload; the next message runs normally unless the breaker has turned the step off (section 14). The interrupt is cooperative, not an exact wall-clock cutoff: host helpers must also be bounded, and a call can exceed the deadline before the next check.
- **The stack.** Calls nested too deep end with a `RangeError`, which a script *can* catch. Either way, the next message runs normally.
- **Memory.** When the runtime runs out of memory, the call ends. The host then throws the runtime away, ends the notes that copy started (section 15.12), and loads the script again, off the message path, because QuickJS may not be safe to use after that. Loading again runs the top-level code, so `let` variables start over. `run` and `shared` keep whatever the host keeps (in Patchbay, memories are kept). While it reloads, messages are handled as section 15.1 says for a start in progress.
- **No reload loops.** Each time a script runs out of memory during a call, it counts toward the breaker, the same as a hard timeout (section 14). So a script that runs out of memory over and over is turned off, not reloaded forever. Running out of memory while loading (compiling or top-level code) is a load failure, and the host doesn't try again on its own (section 15.1).
- **Loading has limits too.** The memory and stack limits are set before the script compiles. The top-level code runs with its own time limit (section 14), using the same interrupt as a call. Compiling can't be interrupted, so the 256 KB size limit is what keeps it short.

### 15.12 Ending notes when a copy is replaced or stopped

Each start makes a new copy of the script, with fresh `let` variables. A new copy doesn't know which notes the old one left sounding, so it can't end them. The host does (decision 25).

- **What the host keeps track of.** For each copy, every note on it forwarded that hasn't ended yet: the output, group, channel and note number. A forwarded note off for the same output, group, channel and note ends it, in either protocol. So does a forwarded MIDI 1.0 note on with velocity 0, whatever `velocityZeroIsNoteOff` says, because devices treat it as a note off. A forwarded control change 120 (All Sound Off) or 123 (All Notes Off) ends every note on that output, group and channel. A note started twice is one entry. Only forwards that went out count, not ones an error threw away.
- **When.** Whenever the host throws a copy away while it has notes sounding: the script is edited, routing stops or starts again, the host's names change, the engine runs out of memory, the breaker turns the step off, the person turns the script off, or the step is removed. In v2, `onStop` runs first, and the notes it ends are already ended.
- **What it sends.** One note off for each note still sounding, on the same output, group, channel and note number, in the protocol of the note on that started it. It's the message `reset(Kind.NoteOff, protocol)` makes (section 15.7): velocity 64 in MIDI 1.0 and 0x8000 in MIDI 2.0, with no attribute. The note offs carry the time the host sends them, and no run variables. They go out after the old copy's last call ends, and before the new copy's first call. They go where the script's forwards go: through the next steps in Patchbay, and in the Sequencer, to the echo and, while recording, into the recording. They don't count against the script's caps.
- **What it doesn't do.** It doesn't pair notes while a copy runs. That's still the script's job (decision 12). It doesn't reset anything else a script may have left on, such as sustain or pitch bend. And it can't stop the new copy from sending a note off for a note that isn't sounding, which is harmless. A transposer edited in the middle of a note gets a note off for its old note from the host, and later a second note off, for a different note, from the new copy. No note sticks.
- **What it costs.** Each forwarded note on, note off, and control change 120 or 123 updates the list. How the host stores it is its choice. A bit for every group, channel and note takes 4 KB per output.

### 15.13 How `m.kind` is worked out

The kind comes from the message type (the top 4 bits of word 0) and, for most types, the status after it. The API catalog has the same rules as data (section 15.17).

| Type | Kind |
| --- | --- |
| 0 | `Utility`, whatever its status. |
| 1 | By the status byte (bits 23 to 16): F1 `TimeCode`, F2 `SongPosition`, F3 `SongSelect`, F6 `TuneRequest`, F8 `TimingClock`, FA `Start`, FB `Continue`, FC `Stop`, FE `ActiveSensing`, FF `Reset`. Every other status byte is `Unknown`. |
| 2 | By the status (bits 23 to 20): 8 `NoteOff`, 9 `NoteOn`, A `PolyPressure`, B `ControlChange`, C `ProgramChange`, D `ChannelPressure`, E `PitchBend`. 0 to 7 and F are `Unknown`. |
| 3 | `SysEx7`. |
| 4 | By the status (bits 23 to 20): 0 `RegisteredPerNoteController`, 1 `AssignablePerNoteController`, 2 `RegisteredController`, 3 `AssignableController`, 4 `RelativeRegisteredController`, 5 `RelativeAssignableController`, 6 `PerNotePitchBend`, 8 `NoteOff`, 9 `NoteOn`, A `PolyPressure`, B `ControlChange`, C `ProgramChange`, D `ChannelPressure`, E `PitchBend`, F `PerNoteManagement`. 7 is `Unknown`. |
| 5 | By the status (bits 23 to 20): 0 to 3 `SysEx8`, 8 and 9 `MixedDataSet`. The rest are `Unknown`. |
| D | `FlexData`. |
| F | `Stream`. |
| 6 to C, and E | `Unknown` (decision 22). |

- **Velocity 0.** A type 2 message with status 9 and a velocity of 0 (bits 6 to 0) is `NoteOff` while `velocityZeroIsNoteOff` is on, and `NoteOn` when it's off. A type 4 note on is always `NoteOn` (section 5.2).
- `m.raw.opcode` is bits 23 to 20 in types 2 and 4, so a script can always see the real status.
- **Only the type and status count,** plus the velocity in that one case. Writing `m.note` or `m.channel` never changes the kind. Writing a friendly velocity can't either, because by default it never gives 0 on a MIDI 1.0 note on (section 5.3). Raw writes and `m.words` can change it, and `m.kind` then reads the new kind (section 5.5).

### 15.14 `midi.declare` settings

`midi.declare` takes one plain object: `{ ... }`. Calling it with nothing, or with `{}`, declares nothing and still counts as the one call. Anything else, such as a list, a number or `null`, is a load error.

| Setting | Value | When it's left out | Rules |
| --- | --- | --- | --- |
| `outputs` | A list of 1 to 64 names, as strings | One output, number 0 | Patchbay: each name works after a dot (letters, digits and `_`, not starting with a digit), 1 to 32 characters. Glass (v2): each name is one of the layout's destination names, spelled exactly as the layout spells it. Every host: no two names can be the same, even when only the case differs (`Notes` and `notes`). Not allowed in the Sequencer. |
| `fullScale` | `true` or `false` | `false` | Section 5.3. |
| `velocityZeroIsNoteOff` | `true` or `false` | `true` | Section 5.2. |
| `clock` | v2. `{ source, ticksPerQuarter }`, both required | No clock | `source` is `"own"` or `"input"`. `ticksPerQuarter` is a whole number: 1 to 96 for `"own"`, and 1, 2, 3, 4, 6, 8, 12 or 24 for `"input"` (section 13.2). Only in hosts that have clocks. |
| `controls` | v2, Glass. A list of control ids, as strings | No control calls `onControl` | Each is an `id` in the layout, spelled exactly as the layout spells it, with no repeats (section 13.3). Glass only. |

Every rule broken is a load error that names the setting (decision 27):

- **Nothing is converted.** `fullScale: 1`, `fullScale: "true"` and `ticksPerQuarter: "4"` are errors. They don't become `true` and 4.
- **Setting names are exact,** case and all. `FullScale` is an unknown setting, and so is any name inside `clock` other than `source` and `ticksPerQuarter`.
- **An unknown setting is an error,** and so is a setting this host doesn't support, such as `outputs` in the Sequencer or `controls` outside Glass. A script written for a newer or different host fails as it loads, instead of running half-working (section 4).
- **`outputs: []` is an error.** Leave `outputs` out for one output.
- **`undefined` is the same as leaving a setting out,** so `{ outputs: wantTwo ? ["a", "b"] : undefined }` works.
- The host copies what it needs when `declare` runs. Changing the object or the list afterward changes nothing. `declare` returns `undefined`.

### 15.15 Host objects: names that aren't there, and memory that stays put

The *host objects* are `m` and every message from `midi.newMessage()`, `m.raw`, `outputs`, `run`, `shared` and `host`, and in v2 `tables`, `t`, `controls` and each control. SysEx buffers join them in v3.

- **No new properties.** Writing a name a host object doesn't have is ignored and counted, and throws in checking mode (decision 26). It never makes a new property, so `m.velcity = 100` can't quietly add one that nothing reads. The same goes for writing over a method, such as `m.getBits = null`, and for a read-only field (section 15.5). A host object isn't extensible, so `Object.defineProperty` can't add a property either. That throws a `TypeError`, as JavaScript does for any object that isn't extensible. `delete` can't remove anything from a host object.
- **Reading a name that isn't there** gives `undefined`, and throws in checking mode (section 14).
- **The frozen sets of constants are different.** `Kind`, `Protocol`, `Channels`, `Groups`, `midi`, `console`, `Table`, `Transport` and `SysEx` are ordinary frozen JavaScript objects. Scripts run in strict mode, so writing to them is an error, in both modes (section 4).
- **Typed arrays follow JavaScript's rules.** `m.words` and tables are typed arrays, not host objects. Writing past their end does nothing and isn't counted (sections 5.5 and 10).
- **How a host can do it.** Only names that aren't there need extra work. QuickJS-ng hands a write that finds no property to a handler on the object's prototype chain (`set_property` in `JSClassExoticMethods`), so a host can put a catch-all at the end of the chain and leave the names that are there as fast as they were.

**Memory that stays put.**

- The memory behind `m.words`, behind every message from `midi.newMessage()`, and behind every table belongs to the host. It stays the same for as long as that copy of the script is loaded. A script can't detach it, move it or change its size.
- `m.words.buffer` is exactly 16 bytes: the message's four words. A script may put its own views over it, such as a `DataView`, and they always see the current message.
- In QuickJS-ng, a script can detach an `ArrayBuffer` only with `transfer`, `transferToFixedLength` or `transferToImmutable`. The host deletes all three from `ArrayBuffer.prototype` before any script code runs (section 15.8), so they're gone for a script's own buffers too.
- Host buffers are fixed-length, so `resize` on one throws a `TypeError`. A buffer a script makes itself with `maxByteLength` can still grow and shrink.
- Tables are also immutable, which blocks every change to them (section 10).
- A conformance test tries each of these on every kind of host buffer, checks that each one throws, and checks that `m.words` still reads the message afterward.

### 15.16 Clocks, in order (v2)

**The host's own clock** (`source: "own"`):

- It starts when routing starts, right after `onStart`. Tick 0 is due at that moment, and tick *n* is due *n* tick lengths later. A tick length is 60 ÷ (`bpm` × `ticksPerQuarter`) seconds.
- A tempo change takes effect from the next tick, which is due one new tick length after the last tick that was due. The count doesn't start over.
- There are no transport events: `onTransport` never runs for the host's own clock.
- The last tick is the last one due before routing stops. `onStop` comes after it.
- **Late ticks.** When the host gets to run ticks, it delivers every tick that's due, oldest first. A tick has `t.late` set when the next tick was already due as it's delivered.
- **After a long stall.** If more than `ticksPerQuarter` ticks are due at once, the host skips the oldest and delivers only the newest `ticksPerQuarter` of them (decision 14). `t.tick`, `t.sub` and `t.quarter` count the skipped ticks too, so they say where the clock really is. The first tick delivered after a skip has `t.skipped` set to how many were skipped. On every other tick, `t.skipped` is 0. So a PC waking from an hour of sleep gives the script one quarter note of late ticks, not millions.

**Following an input clock** (`source: "input"`):

- Timing clock, Start, Continue and Stop messages on the step's input go to the clock, not to `onMessage` (decision 13). Every other message reaches `onMessage`, Song Position included. In v2, Song Position doesn't move the count.
- Until the first Start or Continue, the clock is stopped. Pulses (timing clock messages) don't count while it's stopped, and make no ticks. Many devices send pulses all the time, so this matters.
- **Start** runs `onTransport(Transport.Start)`, puts the count back to 0, and starts the clock. The first pulse after it is pulse 0, which makes tick 0.
- **Continue** runs `onTransport(Transport.Continue)` and starts the clock again from where it stopped. A Continue before any Start counts from 0.
- **Stop** runs `onTransport(Transport.Stop)` and stops the clock. The count stays where it is.
- Each Start, Continue or Stop runs `onTransport` once, even when it doesn't change whether the clock runs, such as a Stop while it's stopped.
- Pulse *p*, counting from 0 since the last Start, makes a tick when *p* is a whole multiple of 24 ÷ `ticksPerQuarter`. That tick is number *p* ÷ (24 ÷ `ticksPerQuarter`).
- Everything happens in the order the messages arrived, one call at a time. A Start's `onTransport` runs before the tick its next pulse makes.
- `t.late` is always `false` and `t.skipped` is always 0, because each tick happens as its pulse is handled.
- A tick's forwards carry the timestamp of the pulse that made it. `onTransport`'s forwards carry the timestamp of the Start, Continue or Stop (section 15.9).

**Both kinds.** `onStart` runs before the first tick and the first message, and `onStop` after the last. Ticks never run at the same time as `onMessage` or each other (section 4). Between a tick of the host's own clock and a message from outside, there's no set order, just as between two inputs.

### 15.17 The API catalog

This document explains the API. The *API catalog* lists it exactly, as data: one machine-readable file, `midi-script-api.json`, kept with this contract. It's the first thing to build (section 17).

- **What's in it.** Every global and everything in it, with its type and whether it's read-only. Every constant's value: `Kind`, `Protocol`, `Channels`, `Groups`, `Transport` and `Table.Empty`. For each kind: how it's recognized (section 15.13), its friendly fields with the word, bits and range they have in each protocol, its `m.raw` names with the word and bits each one covers, and the words `reset(kind, protocol)` makes (section 15.7). The `declare` settings and their rules (section 15.14).
- **Versions.** The file has its own `catalogVersion`, and says which `midi.version` it describes. Once released, a name or number in it never changes meaning. A new kind gets a new number, and a name that's dropped is never used again for something else.
- **One name, one field.** Each `m.raw` name is one field, with one word and bit range. A field never has two names.
- **What's made from it.** The host's field table and constants, the prelude that sets up the globals, the `midi-script.d.ts` declarations (section 17), and a conformance test for each kind that reads and writes every field and checks `reset`. Nothing on that list is written by hand where the catalog could make it.
- **When it and this document differ,** one of them is wrong. Fix it before building. Don't pick one.

## 16. Tests that outlast the engine

Every behavior in this document is tested with scripts, input messages and the output they must give, not with engine details. A test is a JSON file. This one tests the first script in this document:

```json
{
  "script": "transpose-octave.js",
  "host": "patchbay",
  "checking": false,
  "cases": [
    {
      "name": "A note on and its note off both go up an octave",
      "in": [
        { "words": ["40903C00", "C0000000"] },
        { "words": ["40803C00", "80000000"] }
      ],
      "out": [
        { "output": 0, "words": ["40904800", "C0000000"] },
        { "output": 0, "words": ["40804800", "80000000"] }
      ]
    },
    {
      "name": "Note 115 is the highest that moves (to 127)",
      "in":  [ { "words": ["40907300", "C0000000"] } ],
      "out": [ { "output": 0, "words": ["40907F00", "C0000000"] } ]
    },
    {
      "name": "Note 116 would pass 127: its note on and note off are both dropped",
      "in": [
        { "words": ["40907400", "C0000000"] },
        { "words": ["40807400", "80000000"] }
      ],
      "out": []
    },
    {
      "name": "A MIDI 1.0 note on with velocity 0 is a note off, so it moves too",
      "in":  [ { "words": ["20903C00"] } ],
      "out": [ { "output": 0, "words": ["20904800"] } ]
    },
    {
      "name": "Other messages pass through unchanged",
      "in":  [ { "words": ["40B00700", "80000000"] } ],
      "out": [ { "output": 0, "words": ["40B00700", "80000000"] } ]
    }
  ]
}
```

This one tests the "every 100th note on" script in section 7, in checking mode, with shared variables and timestamps:

```json
{
  "script": "accent-every-100th.js",
  "host": "patchbay",
  "names": { "shared": ["noteOnCount"] },
  "checking": true,
  "cases": [
    {
      "name": "The 100th note on is played at full velocity",
      "shared": { "noteOnCount": 98 },
      "in": [
        { "words": ["40903C00", "40000000"], "timestamp": 1000 },
        { "words": ["40903E00", "40000000"], "timestamp": 1010 }
      ],
      "out": [
        { "output": 0, "words": ["40903C00", "40000000"], "timestamp": 1000 },
        { "output": 0, "words": ["40903E00", "FFFF0000"], "timestamp": 1010 }
      ],
      "sharedAfter": { "noteOnCount": 100 },
      "counters": { "ignored": 0, "refused": 0 }
    },
    {
      "name": "Counting starts at 1 when nothing has set the count",
      "in":  [ { "words": ["40903C00", "40000000"] } ],
      "out": [ { "output": 0, "words": ["40903C00", "40000000"] } ],
      "sharedAfter": { "noteOnCount": 1 }
    }
  ]
}
```

This one checks that a restart ends a note the old copy started, for the first script in this document. The incoming note off then reaches the new copy, which moves it up an octave too. That second note off is for a note that's no longer sounding, which is harmless (section 15.12):

```json
{
  "script": "transpose-octave.js",
  "host": "patchbay",
  "cases": [
    {
      "name": "A restart ends the note the old copy started",
      "in": [
        { "words": ["40903C00", "C0000000"] },
        { "restart": true },
        { "words": ["40803C00", "80000000"] }
      ],
      "out": [
        { "output": 0, "words": ["40904800", "C0000000"] },
        { "output": 0, "words": ["40804800", "80000000"], "from": "host" },
        { "output": 0, "words": ["40804800", "80000000"] }
      ]
    }
  ]
}
```

This one checks a load error, for a script that says `midi.declare({ fullScale: 1 });`:

```json
{
  "script": "full-scale-one.js",
  "host": "patchbay",
  "cases": [
    { "name": "fullScale has to be true or false, not 1", "loadError": "fullScale" }
  ]
}
```

And this one checks errors and counts, for a script that says `forward(m, outputs.nots)` where it meant `outputs.notes`:

```json
{
  "script": "typo-in-output.js",
  "host": "patchbay",
  "outputs": ["notes", "rest"],
  "cases": [
    {
      "name": "Normally, the typo drops the message and counts it",
      "checking": false,
      "in":  [ { "words": ["40903C00", "40000000"] } ],
      "out": [],
      "counters": { "ignored": 1 }
    },
    {
      "name": "In checking mode, the same typo is an error that names it",
      "checking": true,
      "in":  [ { "words": ["40903C00", "40000000"] } ],
      "out": [],
      "errors": { "count": 1, "last": "nots" }
    }
  ]
}
```

**Each case starts fresh.** The script is loaded again for every case: a new engine, `run` and `shared` set up with the file's `names` and the case's fixtures, and then its top-level code run again, in that order (section 15.1). Every name the case doesn't give a value starts unset. Nothing carries over from one case to the next. Inside a case, a `restart` or an `edit` loads a new copy the same way, except that `shared` keeps its values. A case that needs state builds it with several `in` entries. The test runner treats every script as approved (section 15.1).

**The file.**

| Field | Meaning |
| --- | --- |
| `script` | The script file, in the same folder as the test. |
| `host` | `patchbay`, `sequencer-input`, `sequencer-track`, `sequencer-output` (v2) or `glass` (v2). It sets what the script gets, such as `outputs`, a clock or controls. |
| `checking` | `true` to run in checking mode (section 14). The default is `false`. A case can set it too. |
| `onError` | `"drop"` (the default) or `"passThrough"`: what the step does with a message when a call fails (decision 4). A case can set it too. |
| `timeoutUs` | The step's hard timeout, in microseconds of fake time. The default is 10,000. |
| `loadTimeoutUs` | The time limit for top-level code, in microseconds of fake time. The default is 100,000 (proposed). |
| `breaker` | How many timeouts within how much fake time turn the step off. The default is `{ "count": 3, "windowUs": 1000000 }`. |
| `outputs` | Optional. Patchbay: the output names the script has to declare, in order, or the test fails. Glass: the layout's destination names. |
| `names` | The names the test host provides, as a host would (section 7): `{ "run": ["octave"], "shared": ["noteOnCount"] }`. A name used in a fixture but missing here makes the test file invalid. The default is no names. |
| `tables` | v2. Tables by name: `{ "noteMap": [36, 38, null] }`. Each cell is a whole number from -2,147,483,648 to 4,294,967,295, or `null` for a blank cell. |
| `controls` | v2, Glass. Each control's starting value on the 32-bit scale: `{ "cutoff": 2147483648 }`. |
| `cases` | The list of cases. |

**A case.**

| Field | Meaning |
| --- | --- |
| `name` | What the case shows. |
| `checking` | Overrides the file's setting for this case. |
| `onError` | Overrides the file's setting for this case. |
| `loadUs` | How long the top-level code takes, in fake time. The default is 0. |
| `loadError` | Words that have to appear in the load error. The case passes only if the script fails to load with that text. A case with `loadError` has no `in` or `out`. |
| `shared` | `shared` values to set before the case starts. Each name has to be in the file's `names`. Any not listed start unset. |
| `in` | What happens, in order (next table). |
| `out` | Every message the script sent, in order, across all outputs. `[]` means nothing was sent. |
| `sharedAfter` | `shared` values after the case. `null` means unset. Only the names listed are checked. |
| `counters` | `ignored`, `refused`, `slow` and `turnedOff` counts after the case (section 14). Only the names listed are checked. |
| `errors` | `{ "count": 1, "last": "nots" }`: how many calls ended with an error, and words that have to appear in the last error's text. The test runner always uses the English text. |

**An `in` entry** is one of these:

| Entry | What happens |
| --- | --- |
| `{ "words": [...], "run": { "octave": 1 }, "timestamp": 1000, "elapsedUs": 250 }` | A message arrives, on its own. `run` sets run variables an earlier step set (the default is all unset). `timestamp` is a whole number from 0 to 9,007,199,254,740,991 (2 to the 53rd, minus 1), the largest a JSON number holds exactly (the default is 0). `elapsedUs` is how long the call takes on the fake clock (the default is 0). Every entry that calls the script can have it, and in a `block`, each message has its own. |
| `{ "block": [ { "words": [...] }, { "words": [...] } ], "timestamp": 1000 }` | Several messages arrive together, in one block, as the COM callback hands them over (section 15.2). Each runs `onMessage` in order, they share the block's timestamp, and each can have its own `run`. Use it to test that a failed call in a block throws away only its own forwards. |
| `{ "tick": 4 }` | v2, `source: "own"` only. The clock moves on 4 ticks, so `onTick` runs 4 times. The test host makes the ticks itself, so a pattern test needs no real clock and gives the same answer every time. Add `"late": true` to deliver them as one late burst, as after a stall. If there are more than `ticksPerQuarter`, the oldest are skipped (section 15.16). With `source: "input"`, `tick` makes the test file invalid: send timing clock messages (`{ "words": ["10F80000"] }`) instead, and the test host turns every 24 ÷ `ticksPerQuarter` of them into a tick, as a host would. |
| `{ "transport": "Start" }` | v2. `onTransport` runs with `Start`, `Continue` or `Stop`. |
| `{ "control": "cutoff", "value": 2147483648 }` | v2, Glass. A control changes, and `onControl` runs. |
| `{ "stop": true }` | Routing stops. In v2, `onStop` runs. Then the host ends the notes the script started (section 15.12). Only a `restart` can come after it. (`onStart` runs at the start of every case that has one.) |
| `{ "restart": true }` | Routing stops, if it hasn't, and starts again. In order: v2's `onStop`, the host ending notes, a new copy of the script, its top-level code, and v2's `onStart` (section 15.1). `shared` keeps its values, as Patchbay keeps its memories. The breaker starts over. |
| `{ "edit": "other-script.js" }` | The script is edited while routing. The host ends the old copy's notes, and the named script, from the same folder, loads in its place. If it doesn't load, the messages after it are handled as section 15.1 says for a failed start. |
| `{ "wait": 1000000 }` | The fake clock moves on that many microseconds, with no call. Use it to space out timeouts for the breaker. |
| `{ "turnOn": true }` | The person turns a step the breaker turned off back on. |

**An `out` entry** is `{ "output": 0, "words": [...] }`. `output` is a number or a declared name. It can also have `run`, to check the run variables that went with that forward (only the names listed), and `timestamp`. `from` says who sent it: `"script"` (the default), `"passThrough"` for the original message passed on after an error (decision 4), or `"host"` for a note off the host sent to end a copy's notes (section 15.12).

**Variable fixtures.** In `shared` and an input's `run`, a number means plain and `null` means unset. A scaled value is `{ "raw": 64, "range": 127, "kind": "velocity" }`. `raw` is the stored number and `range` is the top of its stored scale. `kind` is required. Without `fullScale`, a `"velocity"` or `"value"` value reads as its stored number. With `fullScale`, `"velocity"` selects the 16-bit read scale and `"value"` the 32-bit one. A `"percent"` value, typed into a visual step, always reads on the 32-bit scale, in both modes (section 7). The host keeps this information; the script reads only the resulting number. These forms also work in `sharedAfter` and an output's `run`, where an object checks that the stored raw value, range, and kind were preserved.

| Stored fixture | What the script reads | With `fullScale` |
| --- | --- | --- |
| `null` | `undefined` | `undefined` |
| `0` | `0`, set, not unset | `0` |
| `64` | `64`, a plain number | `64` |
| `{ "raw": 64, "range": 127, "kind": "velocity" }` | `64` | `32768`, on the same scale as `m.velocity` |
| `{ "raw": 32768, "range": 65535, "kind": "velocity" }` | `32768` | `32768`, unchanged |
| `{ "raw": 64, "range": 127, "kind": "value" }` | `64` | `2147483648`, on the same scale as `m.controllerValue` |
| `{ "raw": 5000, "range": 10000, "kind": "percent" }` (50.00%) | `2147483648`: a percent always reads at 32 bits, rounded to the nearest whole number | `2147483648` |

Required scale cases cover both modes: MIDI 1.0 and MIDI 2.0 stored velocities compared with `m.velocity`, directly with `fullScale` and through `midi.readAt` without it; a plain controller number compared with `m.controller`; a scaled controller value; unset versus zero; and script writes replacing scaled values with plain ones. Copies and forwards must retain the stored kind, even when the next message has a different kind.

Required velocity-0 cases: a MIDI 1.0 note on with velocity 0 with `velocityZeroIsNoteOff` on (it reads `NoteOff`, a velocity write is ignored and counted, and changing the note moves it) and off (it reads `NoteOn`, and writing velocity 0 stores 0), and a MIDI 2.0 note on with velocity 0 in both (always `NoteOn`).

Required contract cases also cover: every type and status in section 15.13; every rule in section 15.14, each as a `loadError` case; writing names that aren't there on each host object (section 15.15); `transfer`, `transferToFixedLength`, `transferToImmutable` and `resize` on every kind of host buffer; the host ending notes on `stop`, `restart`, `edit` and the breaker (section 15.12); and, with `onError` set to `"passThrough"`, a call that changes `run` and the words and then throws, whose message goes on with its original words and run variables.

**The fake clock.** Each case has a clock of its own that starts at 0 and moves only when the test says so: by each call's `elapsedUs`, by `loadUs`, and by `wait`. The time limits, the slow-call warning and the breaker all read it, never the PC's clock, so a timing test gives the same answer on every PC. A call's fake time passes as it returns. So a call whose `elapsedUs` reaches its timeout runs to the end, and then times out by the check made on return (section 15.11). It's an error, its forwards and `run` changes are thrown away, and its changes to `let` variables and `shared` stay.

**Timing tests.** `"elapsedUs": 100` gives no warning, and 101 gives one slow count. A call at 250 keeps its forwards and has no error. A call at 10,000, the default timeout, is an error and loses its forwards. With `"timeoutUs": 20000`, a call at 12,000 is slow but finishes normally. Three calls at 10,000 within 1,000,000 of fake time turn the step off: the host ends the script's notes, the next message isn't passed to the script, it's handled as `onError` says, and `turnedOff` is 1. Two timeouts with a `wait` of more than 1,000,000 between them don't. A `loadUs` past `loadTimeoutUs` is a load error. Test any host-specific block budget separately, including its handling of messages still waiting.

**Words.** Each word is a string of exactly 8 hex digits, in upper or lower case: `"40903c00"` is fine. `"40903C0"` and `"0x40903C00"` make the test file invalid. The number of words has to match the message type (section 5.5), in `in` and in `out`: a MIDI 2.0 note on needs two. A test with the wrong number fails, so a missing word never slips by.

**Where tests run.** The same file runs against QuickJS now, against any later engine, and against the Patchbay and Sequencer hosts. That's what keeps the contract honest. A tests-only host can run any script from the command line with no Patchbay, no service and no devices.

**Two kinds of tests.** These JSON files are *conformance tests*. They check the contract, use only the fake clock, and run against any engine and any host. Some things can't be checked that way, because they're about the engine itself: the real interrupt stopping `while (true) {}`, in a call and in top-level code, the memory limit and the reload after it, the stack limit, and how long compiling 256 KB takes. Those are *engine tests*. They run against the real engine with real time, in the host's own test framework, and they change when the engine changes. Asking before running a stranger's script is tested in each app's own tests, because it's about the app's windows, not the script.

## 17. How this gets built

**First version.** QuickJS-ng in the host, with five pieces. The API catalog comes first, because the others are made from it.

**Which QuickJS-ng.** Version 0.18.0, the latest release, and the one every measurement in this document used. The copy of vcpkg in this repository has a `quickjs-ng` port, but it's version 0.15.1, so pin 0.18.0 with an overlay port, the way LibMidi2 pins its own (`src/in-box/Libs/LibMidi2/overlay-ports`). Build it as a static library without its `libc` feature, which adds files, timers and other things a script must not have (section 15.8). QuickJS-ng is MIT licensed. Add it to `NOTICE.md` when it first ships. Moving to a newer release later means running the engine tests and the speed measurements again.

The five pieces:

1. The API catalog, `midi-script-api.json` (section 15.17).
2. A native message object. Its accessors run C++ that works directly on the host's words, with no allocation (prototype: about 160 ns a message).
3. A table of UMP fields that the accessors read, made from the catalog, so adding a message to the catalog adds its fields to the script. The table in the repo that the MIDI Multitool already uses has the same shape.
4. A short JavaScript prelude, made from the catalog, that wires up `Kind`, `Protocol`, `Channels` and `Groups`, the host objects (`outputs`, `run`, `shared`, `host`, and in v2 `tables` and `controls`), and the frozen placeholders for the reserved names (section 4).
5. A table of message facts, made from the Windows MIDI Services SDK. When the engine starts, the host asks the SDK about each of the 16 message types once (a type is the top 4 bits of word 0, so `type << 28` is a first word of that type): its word count (`MidiMessageHelper.GetPacketTypeFromMessageFirstWord`), and whether it has a group or a channel (`MessageTypeHasGroupField` and `MessageTypeHasChannelField`). It keeps the 16 answers in a small table, and every accessor reads the table. That keeps the SDK as the one source of truth for these facts without a WinRT call on every field read, which would be slow because `m.kind`, `m.wordCount` and every field are worked out again on each read (section 5.5). A unit test checks the table against the SDK for all 16 types, so the two can never drift apart. Group and channel are 4-bit fields the accessor reads and writes itself, after the table says the field exists. That avoids the SDK's `MidiGroup` and `MidiChannel` objects, which `GetGroupFromMessageFirstWord` and `GetChannelFromMessageFirstWord` would make new for every message.

**Later, if we need it.** A purpose-built engine that runs the same fast subset. It would need its own parser (QuickJS doesn't expose one), but nothing else in this contract changes: same scripts, same objects, same test files. The tests in section 16 are what carries over. The glue code isn't.

**Host work for v1.** Patchbay's shared values need to retain their value kind as well as their number, range, and set/unset state (section 7). With `fullScale`, the kind decides whether a stored value reads at 16 or 32 bits. It is not deferred to a later version.

**Tools for writing scripts.**

- v1: a TypeScript declaration file (`midi-script.d.ts`), made from the catalog, that describes `m`, `Kind`, `midi` and the rest. Visual Studio Code reads it with no add-in, so a script gets completion lists and pop-up help as you type. With `// @ts-check` at the top of the script and `/** @param {MidiMessage} m */` above `onMessage`, VS Code also underlines a misspelled field such as `m.velcity`.
- v1: the command-line test runner from section 16, which also prints the script's console.
- v2: a VS Code extension that knows the MIDI types, runs the test files, and attaches to a running patch. Attached, it shows that step's console, counters and last error, and reloads the script when you save it. Pausing on a breakpoint would stop MIDI through that step, so stepping through code would work only in the test runner, and QuickJS-ng doesn't include a debugger. That part needs more research.

The Sequencer receives its MIDI inputs through the WinRT `MessageReceived` event today. That's where its input scripts will run. Move that input to the COM extension callback, the way Patchbay's route engine does it (section 15.2), before measuring script speed in the Sequencer. Otherwise its numbers include the event's own cost, and they can't be compared with Patchbay's. Moving the rest of the Sequencer's sending and receiving to the COM interfaces is a separate item on the Sequencer's own list.

## 18. What's not in version 1

- Sending a message *later* (a delayed `forward`), so no delay effects that aren't tied to a clock. A script can only send now: when a message arrives, on a tick, or when a control changes.
- Settings that show up as knobs in the step's inspector, so a script can say "transpose: -24 to 24".
- `m.toMidi1()` and `m.toMidi2()` for whole-message translation (we already use libmidi2 for that elsewhere).
- Sparse tables (a key that isn't a small number).
- Random numbers (a seeded `midi.random()` so tests give the same answer every time).
- Per-note helpers (which notes are held).

## 19. Decisions

Every decision below is made, and each one says what was chosen and why. **If a new question comes up, add it here with a recommendation.** If nobody outside the code could see the answer (how the host stores a table, which thread loads a script), build what the recommendation says and keep going. If a script, a test file, a saved file or a person could see the difference (what a script reads or gets back, what's sent or counted, what's saved, or when the app asks before it runs a script), that part waits for a decision. Build the rest, and leave that part out until it's decided.

1. **Resolution. Decided.** The friendly fields give the message's own numbers by default. A script that wants one scale for MIDI 1.0 and 2.0 asks for it with `midi.declare({ fullScale: true })`: velocity in 16 bits and every other value in 32. Full scale is off by default because the exact number is often the meaning. Some MIDI 1.0 controllers choose a pad or key color by the exact velocity they receive, and a 16-bit number there only confuses people. The scale helpers stay, for converting by hand (section 5.3).
2. **Missing fields and out-of-range writes. Decided.** Reading a missing field gives `undefined`, writing to one does nothing, and a friendly field stops at its range instead of wrapping (`m.raw` and bits wrap). A checking mode throws on unknown names and on everything that's ignored and counted (section 14). The other choice was to throw always, which turns one typo into a dropped message.
3. **Forgetting `forward`. Decided.** The message stops. It matches "end the step without forwarding", and a script that forgets shows up at once.
4. **Errors. Decided.** Drop the message and count the error, with a per-step option to pass the message through untouched instead. A broken script should be noisy, not quietly route around your mistake. Either way, an error throws away the call's forwards and its changes to `run`, so a message passed through goes on with the words and the run variables it came in with (section 15.3). The script's other changes stay, because another step may already have read `shared`.
5. **Variables. Decided.** The host provides `run`, `shared` and (v2) `tables`. A script doesn't declare them. The host decides which names they hold, how long values last, who else sees them, and when they're cleared, and its guide says so (section 7). That gives each host room to offer what suits it. The contract fixes only how values read and write. Unset reads as `undefined`, and a plain number reads as itself. A scaled value reads as the number it was stored with. A percent reads at 32 bits. With `fullScale`, a scaled velocity reads at 16 bits like `m.velocity`, and every other scaled value at 32 bits. `midi.readAt` reads a variable at any resolution. Scripts write plain whole numbers (section 7). Retaining the stored value's kind is required v1 host work for Patchbay. A helper for scripts to write scaled values is not in version 1, and section 7 explains what that means for a script.
6. **When script state resets. Decided.** A script's own `let` variables reset when the script is edited, when the patch stops routing and starts again, and when the host changes the names it provides, because a patch restarting should start clean. Whether `run` and `shared` values reset is the host's choice (decision 5). Patchbay keeps its memories until the app closes, and scripts share them with Patchbay's own steps.
7. **Limits. Decided.** The timing policy is a warning above 100 microseconds and a default hard timeout of 10 milliseconds per call. The host may set the timeout per step and decides how to handle slow-but-not-fatal calls. Patchbay should be able to show a slow step, and allow more time for a step that is not performance-critical. A breaker turns a step off after 3 hard timeouts within 1 second (proposed), because a script that times out on every message would back up its source until the MIDI service drops messages to the app (section 14). While it's off, messages are handled as decision 4 says, and it comes back on when the script is edited, routing restarts, or the person turns it on. Only hard timeouts and running out of memory count toward it, so a script that keeps running out of memory is turned off instead of reloading forever (section 15.11). Measure whole-block duration too; a host that adds a block budget must define and report its handling of messages still waiting. There is no automatic pass-through on a warning. Top-level code has a time limit of its own: 100 milliseconds (proposed), which the host can set. The other starting limits (1 MB, 64 KB of stack, 256 KB of script text and 64 forwards) are still numbers to measure.
8. **Note on with velocity 0. Decided.** A setting for each script, `velocityZeroIsNoteOff`, on by default. While it's on, `m.kind` reports `NoteOff` for a MIDI 1.0 note on with velocity 0, because the spec treats it that way and most scripts would otherwise need a special case. On that message, friendly velocity writes (`m.velocity` and `m.value`) are ignored and counted, and `m.raw.opcode` shows the real status. Raw writes remain exact, so `m.raw.opcode = 8` makes it a real note off (section 5.9). A script for a device that uses velocity 0 as a message of its own, such as a Mackie Control surface or a pad controller that sets colors by velocity, turns the setting off. Then the message is `NoteOn`, and 0 is an ordinary velocity (section 5.2). A MIDI 2.0 note on with velocity 0 is always a note on.
9. **Names. Decided.** `forward`, `run`, `shared`, `host`, `outputs`, `Kind`, `Channels`, `Groups` and `m.raw` stay. `outputs` is the one global that a `declare` setting fills, and it has that setting's name. `run`, `shared`, `host`, `tables` and `controls` come from the host. **No global is added after v1.** `tables`, `controls`, `Table`, `Transport` and `SysEx` are reserved now, as frozen placeholders until their feature ships, because host names can't be declared again: a script with its own `let Transport` would stop loading the day v2 added that global. Anything new after that goes in `midi` or `host` (section 4). `send` was the other choice for `forward`. `forward` stays because the message goes to whatever comes next, not straight to a device (section 6). It reads less naturally for a message the script built itself, but that message goes the same way, so one word is clearer than two. SysEx buffers use `forward` too (section 11).
10. **Output name. Decided: "output".** Patchbay already shows "Output" on Branch and Switch steps ("Output 1", "Add output", and the Yes, No and Default outputs), its documentation says "output", and its patch files say `sourceOutput`. Only some names inside Patchbay's code still say "way", and nobody sees those. The script step says "output" too.
11. **Sequencer attach points. Decided.** Input and track come first, with the output script in v2. One script can't be on both. An input script runs before anything else in the app sees a message from that input, including the keys that set live transpose and any clock the app follows, so a script can fix what a keyboard sends before the app acts on it. The cost: a broken input script can stop the app from hearing its transpose keys or its clock.
12. **Patchbay stuck notes. Decided.** Branch and Switch keep a note on and its note off on the same output. A script doesn't, because it decides everything. There's no helper for that in version 1. The host does end a copy's notes when it throws that copy away (decision 25), but only at that moment.
13. **Input clock and `onMessage` (v2). Decided.** When a script follows a clock that arrives on its input, the clock messages go to the clock and not to `onMessage`, so they aren't handled twice. A script that wants them can leave `clock` out and read them as ordinary messages.
14. **Late ticks (v2). Decided.** Late ticks are delivered in order, so a pattern never loses its place, and each has `t.late` set, so a script can keep counting but skip sending. After a long stall, such as a PC waking from sleep, the host delivers at most one quarter note's worth of the newest ticks it owes, and skips the rest. `t.tick` still counts every tick, and `t.skipped` says how many were skipped (section 15.16). Delivering every tick could mean millions of calls after a long sleep, for notes nobody wants to hear. Whether to send on a late tick is the script's choice.
15. **Reading controls (v2, Glass). Decided.** `.value` on the 32-bit scale plus `.fraction`, any control in the layout, any page.
16. **Writing controls (v2, Glass). Decided.** Not in v2. If it's added later, a script's own change doesn't call `onControl`. It stays out until someone asks.
17. **Scripts from someone else (v1). Decided.** Scripts arrive inside patch, sequence and layout files, so they can be code from strangers (section 2). When a file holds a script the person didn't write or hasn't allowed on this PC, the app asks before it runs it. Until they say yes, the script's steps pass nothing. The app remembers the answer for that script's exact text, so an edited script asks again. The app asks the first time routing would run the script, not as the file opens. In Patchbay that's usually as the patch opens, but a person can still open a patch just to read it. Two more things are recommended for every app that runs scripts, but not required. When it asks, the app should show the full text of every script in the file, in one window, so the person can read them before deciding. And the app should be able to list all the scripts in a file, with what each one is attached to, and let the person turn each one on or off. The Sequencer and Glass need that list, because their scripts are easy to miss. Patchbay doesn't, because every script is a step on its canvas (section 2). One more is required: wherever an app shows a script's text, it shows hidden bidirectional and invisible Unicode characters as visible markers, so the code a person reads is the code that runs (section 2). Until the person says yes, the script's text never reaches the JavaScript engine. It isn't compiled or checked, and none of it runs, not even its top-level code. The engine's own parser is code a stranger's script could attack, so it waits for the answer too (section 15.1).
18. **Glass's own clock. Left to Glass.** Where its tempo comes from: a layout setting, a control, or the tempo of a clock arriving on an input. Glass's own design decides. Until it does, use a layout setting.
19. **Blank table cells (v2). Decided.** Tables are `Float64Array`s. A cell holds any whole number from -2,147,483,648 to 4,294,967,295, so it can hold a negative offset, any MIDI 2.0 value or a whole 32-bit message word, and a blank cell holds `Table.Empty`, which is `-Infinity` (section 10). The earlier plan, an `Int32Array` with -2,147,483,648 as the blank, couldn't hold a word or a value above 2,147,483,647 as a positive number. Worse, its blank had the same 32 bits as 0x80000000, the center value of every MIDI 2.0 controller. Lookups measured the same speed for all three kinds of array, so the only cost is memory: 8 bytes a cell instead of 4. Tables are read-only, so the host keeps one copy for all the scripts that use it.
20. **When forwards go out. Decided.** The host holds a call's forwards and delivers them in order when the call returns, and throws them away when it fails (section 15.3). A failed call never sends half its output, and a message can't loop back into a script that's still running. Patchbay already holds messages until it has handled a whole block, so this adds no cost there.
21. **Timestamps in scripts. Decided.** In version 1 a script can't read or change `m.timestamp`. Every forward carries the timestamp of the message that started the call (section 15.9). Reading it is easy to add later. Changing it would be a delay, which section 18 leaves out.
22. **Message types the spec reserves. Decided.** The spec says a future type may or may not have a group. Scripts read `m.group` as `undefined` on them, while Patchbay's own steps treat them as having one. The SDK's `MessageTypeHasGroupField` also says they have none. No answer is better than a wrong one, and `getBits` still reads the bits.
23. **`onStart` (v2). Decided.** v1 doesn't have `onStart`, because top-level code already runs at every start. In v2, `onStart` runs right after the top-level code and can `forward`, so a script can send set-up messages when routing starts (section 15.1).
24. **Errors in `onStop` (v2). Decided.** Forwards `onStop` made before an error or a timeout are thrown away, as in every other entry point (section 15.3). The host ends the script's notes after `onStop` anyway (decision 25), so a broken `onStop` can't leave notes stuck, and it never sends half its output. A step the breaker has turned off doesn't run `onStop` at all.
25. **Notes left sounding when a copy is replaced (v1). Decided.** When the host throws a copy of a script away (an edit, a restart, a change of names, running out of memory, the breaker, or routing stopping), it sends a note off for every note that copy forwarded and didn't end, on the same output (section 15.12). The new copy can't know about those notes, and v1 has no `onStop` for the script to end them itself. Patchbay's controller steps already end their notes when routing stops. The other choices were to apply edits only at the next routing start, which still leaves running out of memory and the breaker, or to let notes stick.
26. **Names that aren't there, on host objects (v1). Decided.** Writing a name that `m`, `host` or another host object doesn't have is ignored and counted, and throws in checking mode. It never makes a new property (section 15.15). That matches decision 2. Always throwing would turn one typo into a dropped message.
27. **`midi.declare` checks (v1). Decided.** Strict. Each setting has to have the right type, with nothing converted, so `fullScale: 1` doesn't load. `outputs: []` doesn't load, and output names can't differ only in case. A setting the host doesn't support doesn't load (section 15.14). A script that loads does what it says.

## Appendix: everything in one place

**Globals.** `forward(m, output)`, `console` (`log`, `warn`, `error`), `Kind`, `Protocol` (`Midi1`, `Midi2`), `Channels` (`Channel1` to `Channel16`), `Groups` (`Group1` to `Group16`), `outputs`, `run`, `shared`, `host`, `midi`. Reserved now, filled in later: `tables` and `Table` (`Empty`) in v2, `Transport` (`Start`, `Continue`, `Stop`) in v2, `controls` in v2 (Glass), `SysEx` in v3. No other global is ever added (section 4).

**From the host.** `run`, `shared`, `host` and (v2) `tables` and `controls`: the host decides what's in them and how long it lasts (section 7).

**`midi`.** `version`, `declare({ outputs, fullScale, velocityZeroIsNoteOff })`, `newMessage()`, `newSysEx(bytes)`, `scaleUp`, `scaleDown`, `scaleUpZero`, `scaleDownZero`, `combine7`, `readAt(scope, name, bits)`. v2 adds `clock: { source, ticksPerQuarter }` and, in Glass, `controls: [ids]` (which controls call `onControl`) to `declare`.

**Message `m`.** `type`, `kind`, `protocol`, `wordCount`, `words`, `group`, `channel`, `note`, `velocity`, `pressure`, `pitchBend`, `controller`, `controllerValue`, `controllerBank`, `controllerIndex`, `program`, `bankMsb`, `bankLsb`, `value`, `valueBits`, `raw.*`, `getBits`, `setBits`, `getByte`, `setByte`, `reset(kind, protocol)` (returns `true` or `false`), `copyFrom(other)`.

**SysEx buffer.** `add(m)`, `clear()`, `length`, `byte(i)`, `push(b)`, `getMuid(i)`, `pushMuid(muid)`, `forward(group)`.

**Tick `t` (v2).** `tick`, `sub`, `quarter`, `running`, `bpm`, `late`, `skipped`.

**Control (v2, Glass).** `controls.<id>.value`, `controls.<id>.fraction`.

**Entry points.** top-level code, `onMessage(m)`. v2: `onStart()`, `onStop()`, `onTick(t)`, `onTransport(event)`, `onControl(c)`.

**Concurrency.** None. A script is never reentrant: one call at a time, for every entry point (section 4).

**The exact list.** The API catalog, `midi-script-api.json`, lists every name and number here, as data (section 15.17).

**Counts on each step.** Ignored, refused, slow, errors and turned off (section 14).
