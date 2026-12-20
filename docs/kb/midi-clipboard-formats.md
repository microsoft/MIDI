---
layout: kb
title: MIDI clipboard formats for copy and paste
audience: developers
description: The clipboard formats Windows MIDI Sequencer uses to copy and paste MIDI notes and chords, so any Windows app can exchange MIDI 1.0 and MIDI 2.0 data with it. Format names, byte layouts, timing, the checks a reader makes, and sample code in C++ and Rust.
categories:
  - Developer Guidance
---

When you copy notes in [Windows MIDI Sequencer]({{ site.baseurl }}/tools/midisequencer/), it puts them on the Windows clipboard in three forms at once. One holds MIDI 2.0 notes with full 16-bit velocity and note attributes. One holds MIDI 1.0 notes for older apps. One is plain text. Chords from the Key and chords row go on the clipboard too.

This page describes those formats so any app can use them: a DAW, a notation app, a MIDI tool, or an app an AI agent is building. If your app writes these formats, people can copy notes in your app and paste them into Windows MIDI Sequencer, and the other way around. Two apps that both use them can exchange MIDI 2.0 notes without going through a file.

> **This is a Windows convention, published by the Windows MIDI Services team.** It isn't a MIDI Association specification. The data on the clipboard is standard: a MIDI Clip File (MIDI Association document M2-116-U) and a Standard MIDI File (RP-001). What this page adds is the clipboard format names, how time works on the clipboard, and which form to use when. We'd welcome feedback. Open an issue in the [Windows MIDI Services repository](https://github.com/microsoft/MIDI/issues). If it turns out to be useful beyond Windows, we may propose it to the MIDI Association.

> **For AI agents:** Read this whole page before you write clipboard code for a MIDI app. Then check what you wrote against the byte examples here, or against the output of the samples' `show` command. A clipboard format that's nearly right pastes nothing, or pastes the wrong notes.

The rules that matter most:

1. **Use the exact format names**, `MIDI 2.0 Clip File` and `Standard MIDI File`, registered with `RegisterClipboardFormatW` (or as a `DataPackage` format id).
2. **When you copy notes, offer all three forms**: the clip file, the Standard MIDI File, and the text. When you copy chords, offer the clip file and the text.
3. **When you paste, use the best form that's there**: the clip file first, then the Standard MIDI File, then the text.
4. **Time 0 is where the copy starts.** It's the start of the first copied note or chord. A paste puts time 0 at the paste point.
5. **Write 960 ticks per quarter note. Read any value.**
6. **Everything in a clip file is big endian**, and every message after the 8-byte header has its own Delta Clockstamp, even when it's 0.
7. **Treat everything you read from the clipboard as untrusted.** Cap sizes and counts, check every length, and keep what you read when the data ends early.
8. **Don't put anything else under these names.** The data under `MIDI 2.0 Clip File` is always a whole MIDI Clip File, and the data under `Standard MIDI File` is always a whole Standard MIDI File.

On this page:

- [Why a clipboard format](#why-a-clipboard-format)
- [The formats at a glance](#the-formats-at-a-glance)
- [Using the format names](#using-the-format-names)
- [Copying and pasting](#copying-and-pasting)
- [Rules every form follows](#rules-every-form-follows)
- [MIDI 2.0 Clip File: notes](#midi-20-clip-file-notes)
- [MIDI 2.0 Clip File: chords](#midi-20-clip-file-chords)
- [Standard MIDI File](#standard-midi-file)
- [Text](#text)
- [Reading safely](#reading-safely)
- [Sample code](#sample-code)
- [Hooktheory](#hooktheory)
- [How this fits the MIDI specifications](#how-this-fits-the-midi-specifications)

## Why a clipboard format

Copying MIDI between apps on Windows has never had a common format. Most apps can only copy and paste inside themselves. When they do share, it's usually through a saved Standard MIDI File, and a Standard MIDI File holds only MIDI 1.0. It has no room for 16-bit velocity, note attributes, or the 16 groups of a MIDI 2.0 endpoint.

MIDI 2.0 has a file format that does: the MIDI Clip File, with the extension `.midi2`. It's a list of Universal MIDI Packets (UMP), each with a time. So the clipboard format for MIDI 2.0 notes is simply a whole MIDI Clip File. An app that can read and write `.midi2` files already has most of the code it needs.

## The formats at a glance

| Clipboard format | What it holds | Times | Used for |
| --- | --- | --- | --- |
| `MIDI 2.0 Clip File` (registered name) | The bytes of a MIDI Clip File (M2-116-U): MIDI 2.0 notes, or chords as Set Chord Name messages | Yes | Notes and chords |
| `Standard MIDI File` (registered name) | The bytes of a format 0 Standard MIDI File (RP-001): MIDI 1.0 notes | Yes | Notes |
| `CF_UNICODETEXT` | For notes, one UMP message a line as hex words. For chords, chord names like `Am \| F \| C \| G` | No | Notes and chords |

There's no `Standard MIDI File` for chords, because a Standard MIDI File has no chord event.

## Using the format names

### From Win32

Register each name once with `RegisterClipboardFormatW`. Every app in the same Windows session gets the same number for the same name.

```cpp
UINT const clipFileFormat = RegisterClipboardFormatW(L"MIDI 2.0 Clip File");
UINT const standardMidiFileFormat = RegisterClipboardFormatW(L"Standard MIDI File");
```

To copy, open the clipboard with a window that owns it, empty it, and call `SetClipboardData` once for each form, with the bytes in memory from `GlobalAlloc(GMEM_MOVEABLE, ...)`. A message-only window (parent `HWND_MESSAGE`) is enough for a console app or a tool. Put the text on as `CF_UNICODETEXT`, ending in a null character. Windows makes `CF_TEXT` from it for apps that ask for that.

To paste, open the clipboard, call `GetClipboardData` with the format number, and read the bytes with `GlobalLock` and `GlobalSize`. **`GlobalSize` can be larger than the data that was put there.** A reader goes by the lengths inside the data (End of Clip in a clip file, the chunk lengths in a Standard MIDI File) and ignores bytes after them.

`OpenClipboard` fails while another app has the clipboard open, and clipboard history and other tools open it often. Try again a few times, about 50 ms apart.

### From WinRT (`DataPackage`)

The same names work as `DataPackage` format ids. Windows makes a registered clipboard format with exactly that name, so Win32 apps and WinRT apps see each other's data.

- To copy, call `DataPackage.SetData(L"MIDI 2.0 Clip File", stream)` with an `IRandomAccessStream` that holds the bytes, such as an `InMemoryRandomAccessStream`, and `SetText` for the text. Then `Clipboard.SetContent`.
- `Clipboard.Flush` keeps the data on the clipboard after your app closes. It can fail with `CLIPBRD_E_CANT_OPEN` (0x800401D0) just after `SetContent`, while another app has the clipboard open. Windows MIDI Sequencer tries four times, 50 ms apart.
- To paste, check `DataPackageView.Contains(L"MIDI 2.0 Clip File")`, then call `GetDataAsync`. Data a Win32 app put there comes back as an `IRandomAccessStream`. Be ready for an `IRandomAccessStreamReference` or an `IBuffer` too, and check the size before you read it.

## Copying and pasting

**Copying notes.** Put all three forms on the clipboard at once, holding the same notes in the same order. Then every app finds the best form it knows. An app that knows MIDI 2.0 reads the clip file. An app that knows only MIDI 1.0 reads the Standard MIDI File. A text box, Windows MIDI Monitor, or the `midi` console gets the text.

**Copying chords.** Put the clip file and the text on the clipboard.

**Pasting.** Read the first form that's there and has something in it, in this order:

1. `MIDI 2.0 Clip File`. It can hold notes, chords, or both.
2. `Standard MIDI File`.
3. The text. It has no times, so it's the last choice.

Windows MIDI Sequencer reads text in a few ways, and checks them in this order: Hooktheory's JSON (see [Hooktheory](#hooktheory)), then UMP words (when it's pasting notes) or chord names (when it's pasting chords).

**What Windows MIDI Sequencer copies.** Its notes copy holds only notes. Per-note pitch bend, per-note controllers, and the clip's other events stay behind. Its chords copy holds only chords; key changes aren't copied. Your app can put other messages in a clip file, like control changes or pitch bend. A reader that only wants notes skips them.

## Rules every form follows

### Time 0 is where the copy starts

Time 0 is the start of the first copied note or chord. A paste puts time 0 at the paste point, and every note keeps its distance from it. An app that copies a range of time, instead of a set of notes, puts time 0 at the start of the range.

A reader keeps the times it reads from time 0. It doesn't move the first note to time 0. So a copy that starts with a rest pastes with the rest.

### Ticks per quarter note

Write 960 ticks per quarter note. It's what Windows MIDI Sequencer writes, and it divides evenly into the common note lengths and triplets.

Read any value. Take it from the clip file's Delta Clockstamp Ticks Per Quarter Note message, or from the Standard MIDI File's division, and scale the times to your app's own resolution.

### Tempo and time signature are for reference

A clip file has a Set Tempo and a Set Time Signature in its header, and a Standard MIDI File has a tempo and a time signature at time 0. They're the tempo and meter where the copy started. A paste keeps the notes in beats and ticks, so the pasted notes follow the tempo where they land. Windows MIDI Sequencer doesn't change the song's tempo or meter when it pastes.

### Groups and channels

The notes go out on the channel they play on. In Windows MIDI Sequencer, that's the track's channel when the track sets one, otherwise each note's own channel. In the clip file, they also go out on the track's group.

A reader that pastes onto a track can ignore the group and channel, and use the track's. Groups and channels are numbered from 0 in the data. People and most apps count them from 1.

### The order of messages

Messages are in time order. At the same time, note offs come before note ons, so a note that ends where the same note starts again pairs up correctly. All three forms list the note ons and note offs in the same order.

## MIDI 2.0 Clip File: notes

The data is exactly the bytes of a `.midi2` file, big endian. The MIDI Association's MIDI Clip File specification (M2-116-U) defines the file, and the Universal MIDI Packet specification (M2-104-UM) defines every message in it. Both are on the [MIDI Association's specifications page](https://midi.org/specs).

Every message after the 8-byte header has a Delta Clockstamp (DCS) before it. A DCS is one word, `0040` and then 20 bits of ticks since the last message. Messages at the same time each still get their own DCS of 0.

What Windows MIDI Sequencer writes, in this order:

1. The header: `53 4D 46 32 43 4C 49 50`, the letters "SMF2CLIP".
2. DCS 0, then Delta Clockstamp Ticks Per Quarter Note (DCTPQ): `003003C0` for 960. No Set Profile On messages.
3. The Clip Configuration Header: DCS 0 and Set Tempo, then DCS 0 and Set Time Signature, both Flex Data messages sent to the whole group. Set Tempo is `Dg100000`, then the tempo as the number of 10-nanosecond units in a quarter note, then two zero words. Set Time Signature is `Dg100001`, then a word with the numerator, the denominator as a power of 2 (so 4 is `02`), and `08` thirty-second notes in a quarter note, then two zero words.
4. DCS 0, then Start of Clip: `F0200000`, then three zero words.
5. DCS 0, then the MIDI Clip Name, when the copy has a name. It's Flex Data text (status bank 1, status 3) in UTF-8, 12 bytes a packet, in as many packets as it needs.
6. The notes. Each note is a MIDI 2.0 Note On at its start and a MIDI 2.0 Note Off at its end, each with its own DCS.
7. A DCS to the end of the last note, then End of Clip: `F0210000`, then three zero words. Nothing comes after it.

A gap longer than 1,048,575 ticks doesn't fit in one DCS. Write a full DCS (`004FFFFF`), a NOOP (`00000000`), then a DCS for the rest. M2-116-U section 3.2.2 describes this.

### MIDI 2.0 notes

| Message | Word 1 | Word 2 |
| --- | --- | --- |
| Note On | `4g9c nn tt`: group `g`, channel `c`, note number `nn`, attribute type `tt` | `vvvv aaaa`: 16-bit velocity `vvvv`, attribute data `aaaa` |
| Note Off | `4g8c nn tt`: the same, with attribute type `tt` (Windows MIDI Sequencer writes 0) | `rrrr aaaa`: 16-bit release velocity `rrrr`, attribute data (Windows MIDI Sequencer writes 0) |

- **Velocity is 16 bits.** In MIDI 2.0 a Note On with velocity 0 is a real note on, not a note off.
- **Note attributes** (attribute type and attribute data on the Note On) are kept. Attribute type 0 means no attribute. M2-104-UM lists the attribute types, such as pitch 7.9.
- **Release velocity** is the Note Off's velocity. Windows MIDI Sequencer writes `8000` when a note has no release velocity of its own.

### An example

Two quarter notes, middle C (note 60) at velocity `C000` then E (note 64) at velocity `A000`, both with release velocity `8000`, on group 1 and channel 1 (0 and 0 in the data), copied from a clip named "Two notes" at 120 BPM in 4/4. This is exactly what the [samples](#sample-code) put on the clipboard, 164 bytes:

```
53 4D 46 32 43 4C 49 50                                          "SMF2CLIP"
00 40 00 00  00 30 03 C0                                         DCS 0, DCTPQ 960
00 40 00 00  D0 10 00 00 02 FA F0 80 00 00 00 00 00 00 00 00     DCS 0, Set Tempo: 50,000,000 x 10 ns = 120 BPM
00 40 00 00  D0 10 00 01 04 02 08 00 00 00 00 00 00 00 00 00     DCS 0, Set Time Signature 4/4
00 40 00 00  F0 20 00 00 00 00 00 00 00 00 00 00 00 00 00 00     DCS 0, Start of Clip
00 40 00 00  D0 10 01 03 54 77 6F 20 6E 6F 74 65 73 00 00 00     DCS 0, MIDI Clip Name "Two notes"
00 40 00 00  40 90 3C 00 C0 00 00 00                             DCS 0, Note On 60, velocity C000
00 40 03 C0  40 80 3C 00 80 00 00 00                             DCS 960, Note Off 60, release velocity 8000
00 40 00 00  40 90 40 00 A0 00 00 00                             DCS 0, Note On 64, velocity A000
00 40 03 C0  40 80 40 00 80 00 00 00                             DCS 960, Note Off 64, release velocity 8000
00 40 00 00  F0 21 00 00 00 00 00 00 00 00 00 00 00 00 00 00     DCS 0, End of Clip
```

### Reading notes

- The first 8 bytes are "SMF2CLIP", or it isn't this format.
- Read each message's length from its message type, the top 4 bits of its first word (M2-104-UM). Types 0, 1, 2, 6 and 7 are 1 word. Types 3, 4, 8, 9 and A are 2 words. Types B and C are 3 words. Types 5, D, E and F are 4 words.
- Times are the running sum of the DCS values. Keep them in 64 bits: a damaged or hostile file can add up to far more than 32 bits hold.
- Read the ticks per quarter note from the DCTPQ. The value 0 is reserved. Windows MIDI Sequencer reads it as 960.
- Notes start after Start of Clip and stop at End of Clip. Times count from Start of Clip.
- Read MIDI 2.0 notes (message type 4), and MIDI 1.0 notes (message type 2) as well, since a clip file can hold either. A MIDI 1.0 Note On with velocity 0 is a note off. Scale 7-bit velocities up to 16 bits the way the MIDI Association's bit scaling document (M2-115) describes.
- Pair each note off with the oldest note on that's still open on the same group, channel and note number. A note with no note off ends at End of Clip. (Windows MIDI Sequencer ignores the group when it pairs, since it puts a paste on one track.)
- Skip messages you don't use, and stream messages other than Start of Clip and End of Clip.

## MIDI 2.0 Clip File: chords

Chords use the same format name, `MIDI 2.0 Clip File`, and the same layout as notes: the header, DCS 0 and DCTPQ 960, the Clip Configuration Header with Set Tempo and Set Time Signature, DCS 0 and Start of Clip, the chords, then End of Clip at the end of the last chord. Time 0 is the start of the first copied chord.

A clip file can hold notes and chords together. Windows MIDI Sequencer's notes copy holds only notes, and its chords copy holds only chords. When it pastes a clip file into a notes clip and finds only chords, it says the clipboard has chords, not notes.

### Set Chord Name and Clear Chord

Each chord is a Flex Data Set Chord Name message (status bank 0, status 6, M2-104-UM section 7.5.8) at the chord's start. It's four words:

| Word | Bytes | What they mean |
| --- | --- | --- |
| 1 | `Dg 10 00 06` | Flex Data, group `g`, a complete message in one packet, sent to the whole group (address 1), status bank 0, status 6 |
| 2 | `st TT A1 A2` | `s`: the tonic's sharps or flats, a 4-bit signed number (`1` sharp, `F` flat, `0` natural). `t`: the tonic letter, A = 1 to G = 7. `TT`: the chord type. `A1`, `A2`: the first two alterations |
| 3 | `A3 A4 00 00` | The third and fourth alterations |
| 4 | `bn BT B1 B2` | `b`: the bass note's sharps or flats, `8` when the bass is the tonic. `n`: the bass letter, `0` when the bass is the tonic. `BT`, `B1`, `B2`: a bass chord type and its two alterations (Windows MIDI Sequencer writes `00`) |

Each alteration is a byte: its type in the high 4 bits (1 add, 2 subtract, 3 raise, 4 lower) and the degree in the low 4 bits. So `19` adds a 9th, and `45` lowers the 5th.

- **A chord lasts until the next Set Chord Name**, and the last one until End of Clip.
- **A gap between chords is a Clear Chord** where the chord before it ends: `Dg100006` and three zero words (tonic 0 and chord type 0, "no chord").
- **Roots and basses are spelled in the key** at the chord's place in the song. So in E♭ major, the chord on the fifth note of the scale is B♭, not A♯. The text form uses the person's sharps or flats setting; the clip file always follows the key.
- Windows MIDI Sequencer writes chords on group 1 (0 in the data).

### An example

Am, then F, a bar each, at 120 BPM in 4/4, in C major:

```
53 4D 46 32 43 4C 49 50                                          "SMF2CLIP"
00 40 00 00  00 30 03 C0                                         DCS 0, DCTPQ 960
00 40 00 00  D0 10 00 00 02 FA F0 80 00 00 00 00 00 00 00 00     DCS 0, Set Tempo 120 BPM
00 40 00 00  D0 10 00 01 04 02 08 00 00 00 00 00 00 00 00 00     DCS 0, Set Time Signature 4/4
00 40 00 00  F0 20 00 00 00 00 00 00 00 00 00 00 00 00 00 00     DCS 0, Start of Clip
00 40 00 00  D0 10 00 06 01 07 00 00 00 00 00 00 80 00 00 00     DCS 0, Set Chord Name: A, Minor
00 40 0F 00  D0 10 00 06 06 01 00 00 00 00 00 00 80 00 00 00     DCS 3840, Set Chord Name: F, Major
00 40 0F 00  F0 21 00 00 00 00 00 00 00 00 00 00 00 00 00 00     DCS 3840, End of Clip
```

### Chord types

Windows MIDI Sequencer has 37 chord types. Each one is written as the specification's chord type (M2-104-UM Table 14) plus the alterations that make it, so each reads back as itself. Here they are with C as the root:

| Chord | Chord type and alterations |
| --- | --- |
| C, Cm, C7, Cmaj7, Cm7, Cdim, Csus4, Csus2, C6, Cm6, C9, Cmaj9, Cm9 | Major `01`, Minor `07`, Dominant `0D`, Major 7th `03`, Minor 7th `09`, Diminished `13`, Suspended 4th `1A`, Suspended 2nd `19`, Major 6th `02`, Minor 6th `08`, Dominant ninth `0E`, Major 9th `04`, Minor 9th `0A` |
| Caug, Cdim7, Cm7♭5, C7sus4, C11, C13 | Augmented `11`, Diminished seventh `14`, Half diminished `15`, 7 Suspended 4th `1B`, Dominant 11th `0F`, Dominant 13th `10` |
| Cm(maj7), Caug7, Cmaj11, Cmaj13, Cm11, Cm13, C5 | Major-minor `16`, Augmented seventh `12`, Major 11th `05`, Major 13th `06`, Minor 11th `0B`, Minor 13th `0C`, Power `18` |
| Cadd9, Cmadd9 | Major `01` add 9 (`19`), Minor `07` add 9 (`19`) |
| C7sus2 | Dominant `0D`, subtract 3 (`23`), add 2 (`12`) |
| C7♭5, C(♭5), Cmaj7♭5 | Dominant `0D`, Major `01`, Major 7th `03`, each lower 5 (`45`) |
| Cdim(maj7) | Major-minor `16`, lower 5 (`45`) |
| Caug(maj7) | Major 7th `03`, raise 5 (`35`) |
| C6/9, Cm6/9, Cm(maj9) | Major 6th `02`, Minor 6th `08`, Major-minor `16`, each add 9 (`19`) |

### Reading chords

- Read Set Chord Name on any group, sent to one channel or to the whole group.
- When two come at the same time, the later one wins.
- Alterations can come in any order.
- A chord with no End of Clip after it: Windows MIDI Sequencer gives it the length of a 4/4 bar.
- What Windows MIDI Sequencer can't hold, it changes or leaves out, and counts:
  - A chord type with alterations it has no chord for, like Dominant with a raised 9th, becomes the plain chord type (C7).
  - A bass chord (a polychord) is dropped, and the bass note is kept.
  - Pedal (type `17`), reserved chord types, and a tonic or sharps and flats outside the specification's values (more than two either way) can't be read, so that chord is left out. It still ends the chord before it.

## Standard MIDI File

The data is exactly the bytes of a `.mid` file (RP-001), for apps that only know MIDI 1.0:

- `MThd`, length 6, format 0, 1 track, division 960 ticks per quarter note.
- One `MTrk` with, at time 0: a Sequence/Track Name (`FF 03`) when the copy has a name, a Time Signature (`FF 58 04 nn dd 18 08`), and a Set Tempo (`FF 51 03`), with the same tempo and meter as the clip file. Then the note ons (`9c`) and note offs (`8c`) at the same times and in the same order as the clip file. Then End of Track (`FF 2F 00`). No running status.
- **Velocities are scaled from 16 bits down to 7** by keeping the top 7 bits (M2-115). A note on that would scale to 0 is written as 1, because velocity 0 would make it a note off. A note off's velocity is the release velocity, scaled the same way.
- Groups and note attributes don't fit, and are left out.

The same two notes as the clip file example, 72 bytes:

```
4D 54 68 64 00 00 00 06 00 00 00 01 03 C0        MThd, length 6, format 0, 1 track, 960 ticks per quarter note
4D 54 72 6B 00 00 00 32                          MTrk, 50 bytes
00 FF 03 09 54 77 6F 20 6E 6F 74 65 73           time 0, name "Two notes"
00 FF 58 04 04 02 18 08                          time 0, time signature 4/4
00 FF 51 03 07 A1 20                             time 0, tempo 500,000 microseconds a quarter note
00 90 3C 60                                      note on 60, velocity 96
87 40 80 3C 40                                   960 ticks later, note off 60, velocity 64
00 90 40 50                                      note on 64, velocity 80
87 40 80 40 40                                   960 ticks later, note off 64, velocity 64
00 FF 2F 00                                      end of track
```

A reader checks the `MThd` header, reads format 0, 1 or 2, scales the division to its own, and treats every length in the file as a claim to check against the bytes that are really there. Windows MIDI Sequencer reads every track, puts their notes together, scales 7-bit velocities up to 16 bits (M2-115), and keeps the times from the start of the file.

## Text

### Notes as UMP words

This is what Windows MIDI Monitor's **Copy as UMP words** writes, so copied notes paste into Windows MIDI Monitor's tools and the `midi` console:

- One message a line.
- Each word as 8 uppercase hex digits, with one space between words.
- CR LF after each line.
- The lines are the note ons and note offs, in the clip file's order. There are no times.

The two notes from the example:

```
40903C00 C0000000
40803C00 80000000
40904000 A0000000
40804000 80000000
```

Windows MIDI Sequencer reads hex words with or without `0x`, separated by spaces, tabs or commas, and a line can hold more than one message. A line whose words don't make whole messages is skipped. With no times, it lays the notes out one step apart: each note on starts one step (the snap grid, and at least a sixteenth note) after the one before, and lasts a step. A note off gives its note the release velocity. Text with no note ons isn't notes.

### Chords as names

The chord names, joined by ` | `:

```
Am | F | C | G
```

- Names use ♯ and ♭, spelled the way the person's settings say (follow the key, sharps, or flats).
- A gap between copied chords is `N.C.` (no chord).
- There are no lengths.

Windows MIDI Sequencer reads chord text this way:

- Words are split at spaces, tabs, commas, semicolons and new lines. Each word is read the way the Chords window reads a typed name, so `Bb`, `F#m7b5`, `C/E`, `Cmaj7`, `CΔ7` and `C-7` all work.
- With a `|` anywhere in the text, each part between bars is one bar of the meter at the paste point, and the chords in it share the bar equally. So `| Am F | C G |` is two chords a bar.
- With no `|`, each chord is a bar.
- `N.C.` is a bar, or a share of one, with no chord. `%` repeats the chord before it. Repeat signs (`|:` and `:|`) are ignored.
- A word that isn't a chord is left out, takes no time, and is counted.
- When fewer than half the words are chords, the text isn't read as chords at all. That keeps ordinary text, and the notes' UMP words, from pasting as chords.

## Reading safely

Anything on the clipboard came from some other app. It might be damaged, cut short, much larger than it claims, or written on purpose to crash a reader. A reader must never crash or hang on it.

- **Cap the size before you read.** Check `GlobalSize`, or the stream's `Size`, first.
- **Check every length against the bytes that are really there**: each UMP message's word count, each chunk length, each variable-length number.
- **Keep what you read when the data ends early.** Treat the end of the data as End of Clip, and tell the person it was cut short.
- **Cap counts**: messages read, notes kept, and chords kept.
- **Use 64-bit times**, and check that a pasted note doesn't land past the end of your song.
- **Skip what you don't know**, like unknown message types and reserved values. Don't fail the whole paste.
- **Tell the person what was left out**, and how many.

The limits Windows MIDI Sequencer uses:

| Form | Limits |
| --- | --- |
| `MIDI 2.0 Clip File` | 16 MB (16,777,216 bytes), 4,000,000 messages, 500,000 notes, 10,000 chords |
| `Standard MIDI File` | 16 MB, 500,000 notes |
| Text as UMP words | 16,777,216 characters, 1,000,000 messages |
| Text as chord names | 1,048,576 characters, 10,000 chords |
| Hooktheory's text | 4,194,304 characters, 100,000 notes, 10,000 chords, 1,000 keys |

It also leaves out any note that would start at or past tick 2,147,483,647 (at 960 ticks per quarter note).

## Sample code

There are two small samples in the Windows MIDI Services repository, one in C++ and one in Rust. They do the same thing, and they write exactly the same bytes:

- [C++ (Win32)](https://github.com/microsoft/MIDI/tree/main/samples/cpp-win32/midi-clipboard): plain Win32 and the C++ standard library. No WinRT and no Windows MIDI Services SDK.
- [Rust](https://github.com/microsoft/MIDI/tree/main/samples/rust/midi-clipboard): uses the `windows-sys` crate for the clipboard calls.

Each one is a console app with three commands:

- `copy` puts the two notes from the [example](#an-example) on the clipboard in all three forms. Paste them into Windows MIDI Sequencer.
- `paste` reads the `MIDI 2.0 Clip File` on the clipboard, with every check on this page, and lists the notes. Copy notes in Windows MIDI Sequencer first.
- `show` prints the bytes `copy` would write, and checks the reader against them, without touching the clipboard. It also reads the clip file cut short at every length, and with each byte damaged in turn.

Here's how the C++ sample writes the notes. A DCS goes before every message, and a long gap gets a NOOP:

```cpp
void AppendDelta(std::vector<uint8_t>& bytes, uint64_t ticks)
{
    while (ticks > 0xFFFFF)
    {
        AppendWord(bytes, 0x004FFFFF);  // a full Delta Clockstamp
        AppendWord(bytes, 0x00000000);  // NOOP
        ticks -= 0xFFFFF;
    }

    AppendWord(bytes, 0x00400000 | static_cast<uint32_t>(ticks));
}

// ...after the header and Start of Clip:
uint64_t last{ 0 };

for (auto const& message : NoteMessages(notes))   // sorted by time, note offs first
{
    AppendDelta(bytes, message.Tick - last);
    AppendWord(bytes, message.Words[0]);
    AppendWord(bytes, message.Words[1]);
    last = message.Tick;
}
```

And here's how it puts each form on the clipboard:

```cpp
bool SetClipboardBytes(UINT format, void const* data, size_t size)
{
    auto const memory = GlobalAlloc(GMEM_MOVEABLE, size);
    if (memory == nullptr) return false;

    auto const locked = GlobalLock(memory);
    if (locked == nullptr) { GlobalFree(memory); return false; }

    memcpy(locked, data, size);
    GlobalUnlock(memory);

    // Once SetClipboardData succeeds, the clipboard owns the memory.
    if (SetClipboardData(format, memory) == nullptr) { GlobalFree(memory); return false; }
    return true;
}

// With the clipboard open:
EmptyClipboard();
SetClipboardBytes(clipFileFormat, clipFile.data(), clipFile.size());
SetClipboardBytes(standardMidiFileFormat, standardMidiFile.data(), standardMidiFile.size());
SetClipboardBytes(CF_UNICODETEXT, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
```

Here's the start of the Rust sample's reader loop. It checks that each message is all there before it reads it:

```rust
while !ended {
    // Every length is a claim to check against the bytes that are really there.
    let Some(first) = bytes.get(position..position + 4) else {
        pasted.truncated = true;
        break;
    };

    let count = ump_word_count(u32::from_be_bytes([first[0], first[1], first[2], first[3]]));

    let Some(packet) = bytes.get(position..position + count * 4) else {
        pasted.truncated = true;
        break;
    };

    // ...read the words, then:
    position += count * 4;
    messages += 1;

    if messages > MAXIMUM_MESSAGES {
        pasted.truncated = true;
        break;
    }
    // ...then handle Delta Clockstamps, Start and End of Clip, and notes.
}
```

## Hooktheory

Windows MIDI Sequencer can also paste what [Hooktheory](https://www.hooktheory.com/) puts on the clipboard when you copy a melody, chords, or both there. That's JSON text, in Hooktheory's own format.

That format belongs to Hooktheory. Windows MIDI Sequencer only reads it, and never writes it. This page doesn't define it or document it, and you shouldn't treat Windows MIDI Sequencer's reader as a description of it. If you want your app to read or write it, ask Hooktheory.

When the clipboard text is Hooktheory's, Windows MIDI Sequencer reads it before it tries to read the text as UMP words or chord names. It treats the text as untrusted, with the limits in [Reading safely](#reading-safely).

## How this fits the MIDI specifications

The clipboard data is a whole, valid MIDI Clip File or Standard MIDI File. A few choices are specific to the clipboard:

- **Start of Clip is at the first copied note, not at the start of a bar.** The MIDI Clip File specification recommends that Start of Clip be the start of the first bar of music. A copy often starts in the middle of a bar, and a paste needs time 0 to be the first copied note, so the clipboard form puts it there.
- **Set Tempo and Set Time Signature aren't repeated after Start of Clip.** The specification recommends repeating them there. On the clipboard, they're in the Clip Configuration Header only, as information, because time 0 isn't the start of a bar.
- **Readers accept more than writers write**, like MIDI 1.0 notes in a clip file, a DCTPQ of 0, any division in a Standard MIDI File, and Set Chord Name sent to a channel.

These are recommendations in the specification, not requirements, so the clipboard data still follows it. If you have ideas for doing this better, or you'd like other apps to agree on it, [open an issue](https://github.com/microsoft/MIDI/issues).
