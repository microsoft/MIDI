---
layout: tools_page
title: Windows MIDI Multitool
tool: midimultitool
description: Tempo, note lengths, pitch, chords, guitar shapes, timecode, MIDI 2.0 values, message translation and Windows timestamps, worked out for you
icon: /assets/images/midimultitool.png
categories:
  - General Purpose MIDI Tools
---

> This page covers information about a Windows MIDI Services feature and application that will be released in 2027. It's currently available in preview at [https://aka.ms/midireleases](https://aka.ms/midireleases).

Windows MIDI Multitool, called Windows MIDI Calculator until December 2026, answers the questions that come up while you make music or write MIDI software. What tempo is this loop? How long is a dotted eighth at 128 BPM? What note is 450 Hz? What's in a Dm7/G? How far apart are these two timestamps? What number goes in a MIDI 2.0 message for this pitch?

Keep it open next to your music app. Every answer can be copied with one click, and the Multitool keeps a history of what you copied.

## Quick start

![The Windows MIDI Multitool on the Tempo and beats page, with numbered callouts on the list of pages, the session values, the tap tempo pad, a copy button, History, and the compact view, settings and keep on top buttons]({{ site.baseurl }}/assets/images/midimultitool-quick-start.png)

1. **The pages.** Each one is a set of tools for one kind of question, and they're grouped by topic. **MIDI 2.0** has MIDI 2.0 values, UMP fields, and translation between message formats. **Notes and chords** has notes and pitch, chords and scales, the circle of fifths, the chord chart, and guitar and strings. **Time** has tempo and beats, timecode and samples, and Windows timestamps. Click a group's name to hide or show its pages.
2. **The session values** are the tempo, meter, sample rate, tuning and frame rate you're working at. Every page that needs one of them uses these, so set them once to match your project. **Reset** puts back 120 BPM, 4/4, 48,000 Hz, 440 Hz and 24 fps.
3. **Tap tempo.** Click the pad, or press T or the spacebar, along with the music. The dots show how many taps count, and the line under them says how steady you were. Stop for a moment and the next tap starts over.
4. **Copy.** Every answer has a copy button. It puts the answer on the clipboard and keeps it in History. In the note lengths table, click any number to copy it.
5. **History** lists the answers you copied, newest first.
6. **Compact view, Settings and Keep on top.** The first button switches to the [compact view](#compact-view). **Settings** has the appearance options, what to call middle C, and the ticks per quarter note. The pin button keeps the Multitool on top of your other windows.

The session values are saved, so they're the same the next time you open the Multitool.

## MIDI messages under the answers

Answers that are notes, chords or keys show the MIDI messages for them underneath. Choose how to see them: MIDI 2.0, MIDI 1.0 in a Universal MIDI Packet (UMP), or MIDI 1.0 bytes. For a chord, the MIDI 2.0 messages include a Set Chord Name message, which tells another device or app the name of the chord, not just its notes.

- **Copy messages** copies them as text.
- **Play** sends them to a MIDI device. Use the arrow beside it to choose the device, group and channel. On **Chords and scales** and **Circle of fifths**, choose them once in **Plays on**, at the top of the page, and Play has no arrow. Every Play in the Multitool uses the same device. A new Play stops the one before it. The Multitool doesn't connect to the MIDI service until you choose a device or play something.
- **Open in MIDI Explorer** opens [Windows MIDI Explorer]({{ site.baseurl }}/tools/midiexplorer/) with the messages already in it, so you can change them and send them.

## Compact view

![The Tempo and beats page in the compact view, a smaller window with no list of pages]({{ site.baseurl }}/assets/images/midimultitool-compact.png)

The compact view button in the title bar, or **Ctrl+Shift+O**, shows just the page you're on in a small window that stays on top of your music app. Press it again to go back to the full window.

## Tempo and beats

This is the page in the quick start.

- **Tap tempo** finds the tempo of something you hear. **Use as session tempo** makes it the tempo every page uses.
- **Beat calculator** works out one of three things from the other two: the tempo, the length, or the number of bars. Use it when you know a drum loop is 8 bars long and lasts 15.6 seconds and you want its tempo. Lengths can be typed as minutes and seconds (`0:15.600`) or as samples at the session sample rate.
- **Note lengths** shows how long each note value lasts at the session tempo: straight, dotted and triplet, in milliseconds, hertz (for an LFO or a delay synced to the beat), samples or ticks. Under the table are one bar, 16 bars, and a pre-delay that ends on a 1/64 note.
- **Tempo change** shows what happens when you go from one tempo to another: how much faster it is, how long a part becomes, and how far the pitch moves if you speed up audio without time-stretching it.
- **Measure MIDI Clock** listens to a device or app that sends MIDI Clock, such as a drum machine, and shows its tempo. Turn on **Tap the tempo with notes** to tap the tempo by playing notes on a MIDI keyboard instead.

## Notes and pitch

![The Notes and pitch page]({{ site.baseurl }}/assets/images/midimultitool-pitch.png)

- **Note to frequency.** Type a note, such as `A3`, `C#4` or `60`, and an amount of cents. You get the frequency, the MIDI note number, how long one cycle lasts and how many samples it takes, and the note's name for an app that calls middle C something else.
- **Frequency to note.** Type a frequency and you get the nearest note and how many cents sharp or flat it is, shown on a tuner. You also get the note as a fraction and the MIDI 2.0 Pitch 7.9 value for it. **Open it on the MIDI 2.0 values page** takes it there.
- **Interval** names the distance between two notes, such as a perfect fifth, in semitones and cents, and gives the frequency ratio.
- **Note table** lists an octave of notes with their frequencies in a tuning you choose: equal temperament, just intonation, Pythagorean, quarter-comma meantone or Werckmeister III, built on any note. A3 keeps the session frequency in every tuning, and each note shows how many cents it moved.

## Chords and scales

![The Chords and scales page]({{ site.baseurl }}/assets/images/midimultitool-chords.png)

<!-- screenshot needed: the Chords and scales page with the Plays on card at the top -->

**Plays on**, at the top of the page, picks the MIDI device, group, channel and velocity for every Play on the page.

- **Chord to notes.** Type a chord, such as `Dm7/G`, `B♭maj7`, `F#m7b5` or `C/E`, or choose its root, type and bass from the lists. The keyboard and the boxes under it show its notes, voiced the way the Windows MIDI Sequencer plays a chord: close together from middle C up, with the bass an octave lower. **Copy notes** copies their names.
- **Name a chord** works the other way. Click keys on the keyboard, or choose a MIDI keyboard under **Listen to** and play the notes on it, and you get every chord name those notes make, best first. The lowest key is the bass, so C, E, G and A with C lowest is C6, and the same notes with A lowest are Am7. **Play** sends the chord to the device in **Plays on**.
- **Chords in a key** lists the chord built on each note of a key, with its Roman numeral. Choose triads or sevenths. Select a chord to see its notes in Chord to notes. **Scale notes** lists the key's notes, and for a mode, which major key has the same notes. **Show this key on the circle of fifths** opens it there.

The Multitool knows 37 chord types, from triads and power chords to 13ths, including 6/9, m(maj7), 7♭5 and aug7. You can type a flat as `b` or `♭` and a sharp as `#` or `♯`. Note names are spelled the way the chord is written, so B♭maj7 shows D and F, not C♯ and E♯. Each one can be sent in a MIDI 2.0 Set Chord Name message.

The Multitool and the Windows MIDI Sequencer read and name chords with the same code, so any chord named here can be typed on the Sequencer's Key and chords row.

## Chord chart

![The Chord chart page, with each chord on C shown on a keyboard and as a guitar chord diagram]({{ site.baseurl }}/assets/images/midimultitool-chart.png)

**Every chord on one root** shows each chord type on a root you choose, grouped into families such as major, minor, seventh and suspended. Each chord shows its notes on a keyboard and its easiest shape on the instrument you choose. Select a chord to see it on the Chords and scales page.

## Circle of fifths

![The Circle of fifths page, with C major selected on the wheel and its notes, chords and MIDI messages beside it]({{ site.baseurl }}/assets/images/midimultitool-fifths.png)

<!-- screenshot needed: the Circle of fifths page with Plays on at the top, the wheel showing Chords, What comes next after Am, and the Progressions card -->

**Plays on**, at the top of the page, picks the MIDI device, group, channel and velocity that chords on the page play on. When you've picked a device, pointing at a chord plays it, so you can explore by ear.

Select a key on the circle. The keys beside it share all but one of its notes, and the key just inside or outside it is its relative, with the same notes. **In this key** shows the key signature, the notes, the neighboring keys and the chord on each note. Select a chord to see its notes on the Chords and scales page. Under it are the MIDI 2.0 Set Key Signature message and the messages for the key's home chord, so **Play** lets you hear the key.

With the keyboard, the left and right arrow keys go around the circle. Up chooses the major key and down the minor key.

- **Keys or Chords.** Switch the wheel to **Chords** to see the chords around the key you picked, with major chords outside, minor chords in the middle and diminished chords inside. The key's own chords are colored by what they do. Chords next to each other share the most notes, so a short step on the wheel sounds smooth and a long jump sounds bold. Point at a chord to hear it and read why it fits, and select it to see what could come next.
- **What comes next** shows chords that sound good after the one you picked. **Expected** is what usually follows it, and **Colorful** has a note or two from outside the key, which adds color. Each card says why it fits in a few words. Point at one to hear it, and select it to move on and see what could follow it. That way you can build a whole progression one chord at a time. **Start over** goes back to good places to start.
- **Theory terms**, the switch on the What comes next card, picks the words. When it's on, chords are called **Tonic**, **Predominant** and **Dominant**, the names a music theory class uses, and reasons say things like "resolves to C". When it's off, you see plain words: **Home**, **Away** and **Tension**, and reasons like "pulls home". Each function also has a shape and a color, so you never have to go by color alone. Only the words change. The suggestions stay the same.
- **Progressions** lists chord progressions that songs use again and again, like Pop, Jazz ii–V–I and the 12-bar blues, in the key you picked, as rows of colored blocks. Pick a kind at the top, such as **Jazz**, to see fewer. Select a progression to see its MIDI messages. Its play button plays it a chord a beat at the session's tempo. **Copy chords** copies it as text, like Am | F | C | G, so you can paste it onto the Key and chords row in [Windows MIDI Sequencer]({{ site.baseurl }}/tools/midisequencer/), a chord a bar, or into any document.

The Multitool and the Windows MIDI Sequencer's Chords window suggest chords with the same rules, so both apps give the same suggestions and the same reasons.

## Guitar and strings

![The Guitar and strings page, with a G chord on the fretboard]({{ site.baseurl }}/assets/images/midimultitool-strings.png)

Choose the instrument and tuning at the top of the page: guitar in standard and several alternate tunings, seven-string guitar, bass, five-string bass, ukulele, baritone ukulele, mandolin, banjo, violin, viola or cello.

- **Name a chord on the fretboard.** Select a place on each string you want to play. The top line is the highest string, as in tab. You get the chord name, the notes, the MIDI note numbers and the MIDI messages.
- **Chord shapes** lists ways to play a chord on the instrument, easiest first. Select one to put it on the fretboard.
- **Tab to notes.** Paste guitar tab, a line for each string with the highest first. Each column with a fret number becomes notes, with their names and MIDI note numbers, and the MIDI messages to play them in turn. This helps when you're moving a part from tab to a keyboard or a sequencer.
- **Capo and frets** shows the key you hear when you play shapes in one key with a capo, and how far each fret is from the nut for a scale length you choose.


## Timecode and samples

![The Timecode and samples page]({{ site.baseurl }}/assets/images/midimultitool-timecode.png)

- **Timecode calculator** adds, subtracts, multiplies and divides timecodes. Choose the frame rate, type the first timecode, choose an operation, and type the second timecode, or a plain number to multiply or divide by. **Use as A** carries the answer into the first box so you can keep going. Each answer you use goes on the list under the timecode calculator. Switch to **Frames** to type frame counts instead of timecodes.
- **Convert a timecode** turns a timecode into frames, real time, samples at the session sample rate, and the bar and beat at the session tempo. **Same moment at** moves it to another frame rate and shows the part of a frame left over.
- **Samples and buffers** turns a number of samples into time and bars, and shows how long one buffer lasts at common buffer sizes. The row for the session sample rate is lit. That number is only the buffer: your audio interface adds its own converter and driver time on top, in each direction.

The frame rates are 23.976, 24, 25, 29.97 drop frame, 29.97 non-drop, 30, 50, 59.94 drop frame, 59.94 non-drop and 60. A drop frame timecode is written with a semicolon before the frames, such as `01:00:00;00`, the way editors write it. Typing fills from the right, so `1:20` is one second and twenty frames, and `1000` is ten seconds.

Drop frame skips frame numbers at the start of every minute except each tenth minute, so the count keeps up with the clock. If you type one of the skipped numbers, the Multitool says so instead of guessing.

## MIDI 2.0 values

![The MIDI 2.0 values page]({{ site.baseurl }}/assets/images/midimultitool-midi2.png)

- **Note pitch** turns a note and cents, or a frequency, into the MIDI 2.0 Pitch 7.9 value used in note on attributes, with a picture of its bits, and the Pitch 7.25 value used by the per-note pitch controller. **Read a pitch value** works the other way.
- **Pitch bend** gives the bend value for an amount of cents at a bend range, as a 32-bit MIDI 2.0 value and a 14-bit MIDI 1.0 value, and the RPN 0 data that sets the range on the receiver.
- **Value scaling** shows a value at 7, 14, 16 and 32 bits, the way MIDI 2.0 scales them up and down. Min-center-max keeps the bottom, the center and the top in place. Zero-extension, used for RPNs 0 to 31 and pitch values, pads with zeros instead.
- **UMP timing** turns a JR Timestamp into time, and Delta Clockstamp ticks into time at a tempo.
- **Decode UMP words** names a message you paste as hexadecimal words, such as a row from the Windows MIDI Monitor, shows its fields, and gives the MIDI 1.0 bytes when it has them.
- **Manufacturer ID** turns a manufacturer's System Exclusive ID between its MIDI 1.0 bytes and its MIDI 2.0 form, such as `0xA06B`.

## UMP fields

Every MIDI message the Universal MIDI Packet (UMP) can carry, MIDI 1.0 and MIDI 2.0, drawn word by word as colored bit fields. The messages are grouped by message type, from 0x0 to 0xF, with the bit numbers over each group. The colors show what each field is for: the message type and status, where the message goes or what it changes, the value it carries, options and flags, reserved bits that are sent as 0, and bits the specification leaves unused, which receivers ignore. Point at a field to see its full name, its word and bits, and its value when every message of that kind has the same one. Messages that share a layout, such as Start, Stop and Continue, share a row. Controllers with a special layout of their own, such as Pitch Bend Sensitivity and Portamento Control, get a row of their own after the general message.

The table covers the messages in the UMP and MIDI 2.0 Protocol specification up through the version named at the bottom of the page.

## Translation

![The Translation page, with MIDI 1.0 bytes beside the same messages as UMP words, and MIDI 1.0 Protocol words beside MIDI 2.0 Protocol words]({{ site.baseurl }}/assets/images/midimultitool-translate.png)

Type or paste messages on either side and the other side follows.

- **MIDI 1.0 bytes and UMP** turns MIDI 1.0 bytes, such as `90 3C 64`, into MIDI 1.0 UMP words, and back. MIDI 1.0 bytes don't say which group they're on, so choose the group for the UMP.
- **MIDI 1.0 and MIDI 2.0 Protocol** turns MIDI 1.0 UMP words into MIDI 2.0 UMP words, and back. It uses the default translation in the MIDI 2.0 specification. A bank select joins the program change after it, and an RPN or NRPN becomes one MIDI 2.0 message.

## Windows timestamps

![The Windows timestamps page]({{ site.baseurl }}/assets/images/midimultitool-time.png)

- **This PC** shows the MIDI timestamp now, the number of ticks a second, how long the PC has been running, and its system timer. The numbers come from the same clock the MIDI service stamps every message with. **Freeze** stops them so you can copy one.
- **MIDI timestamp** turns a timestamp into seconds, milliseconds and microseconds, and into a date and time for a timestamp taken on this PC since it last started. For a timestamp from another PC or a log, set its ticks per second.
- **Between two timestamps** shows how far apart two timestamps are, such as two rows from the MIDI Monitor, and moves a timestamp by an amount of milliseconds.
- **Other Windows time values** converts between the formats Windows code meets: local time, UTC, FILETIME, WinRT DateTime, .NET DateTime ticks, Unix time and MIDI timestamps. Choose what you're typing, then type it. Under it, **A length** turns a number of ticks into time.

## History

![The History page]({{ site.baseurl }}/assets/images/midimultitool-history.png)

Every answer you copy is kept here, with the page and the question it came from. The Multitool keeps the last 500. Pin an answer to keep it at the top until you unpin it. Search finds an answer by its words or numbers. **Save as text** writes the history to a file, and **Clear** removes everything but the pinned answers.

History is kept for your account on this PC. Nothing is sent anywhere.

## Middle C

Middle C is MIDI note 60. The Multitool calls it C3, the same as the Windows MIDI Services API and the other Windows MIDI tools. Many apps call it C4, and a few C5. If yours does, change it under **Middle C** in Settings: **Default for all Windows MIDI tools** changes every tool, and **In this app** changes only the Multitool. Every note name in the Multitool follows right away, including the tuning reference in the session values. See [Where is Middle C?]({{ site.baseurl }}/kb/where-is-middle-c/).

## Starting from the command line

```
midimultitool.exe [page] [value]

  [page]    Optional. The page to open: tempo, pitch, chords, chart,
            fifths, strings, timecode, midi2, umpfields, translate, time
            or history.

  [value]   Optional. Something to fill in on that page: the session tempo
            on tempo, a note on pitch, a chord on chords, guitar tab on
            strings, a timecode on timecode, UMP words on midi2, MIDI 1.0
            bytes or UMP words on translate, or a MIDI timestamp on time.
```

For example, `midimultitool.exe midi2 40904503 C9248AC7` opens the MIDI 2.0 values page and decodes those two words. Without a page, the Multitool opens on the page you used last.

## Learn more

- [The Universal MIDI Packet (UMP) data format primer]({{ site.baseurl }}/kb/ump-data-format-primer/) explains the MIDI 2.0 messages and values the Multitool works out
- [Windows MIDI Monitor]({{ site.baseurl }}/tools/midi2monitor/) shows the timestamps and UMP words you can paste into the Multitool
- [Windows MIDI Sequencer]({{ site.baseurl }}/tools/midisequencer/) uses the same chord names as Chords and scales
- [Windows MIDI Explorer]({{ site.baseurl }}/tools/midiexplorer/) opens with the messages from any answer, ready to send

## App provenance

This app was coded by AI using GitHub Copilot, guided by Pete Brown.
