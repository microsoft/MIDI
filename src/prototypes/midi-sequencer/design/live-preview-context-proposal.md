# Live previews while playing (BL05 and BL06)

**Status:** approved by Pete on December 16, 2026, and built. This page now describes what was built. Where the build differs from the proposal, the section says so and why.

## What was missing

Since Preview 17, a melodic pattern's **As played** row and a generator's note preview show the pitches a placement plays: the song's key at the placement, the chord on each beat when **Chord tones** is on, and the selected loop pass. That works while the song is stopped, and it uses the same rules while it plays.

Before this change, while a song played, the previews didn't follow what the engine was really doing:

- Live transpose, from the toolbar or from a MIDI keyboard.
- Chords played on a keyboard (live chords).
- **Fill**, **Freeze**, and the pass a frozen generator is pinned to.
- A clip launched on a track in place of its timeline, and the pass that clip is on.

## Why the simple approach doesn't work

An investigation on December 13 checked whether the screen could read these values from the engine with one lock. It can't, for two reasons.

1. **The engine renders ahead of the playhead.** It renders up to 40 ms ahead (`LookAheadMicroseconds`, `PlaybackEngine.h`), plus each device's lead. When clip A hands over to clip B inside that window, the engine has already replaced A's launch record with B's (`TrackLaunch`, `PlaybackEngine.h`). The record keeps no previous clip or start. So while the playhead is still in A, the engine can only say "B". It no longer knows which clip, pass or transpose the listener is hearing.
2. **Things change between asking and showing.** The proposal planned to work out previews on a background thread. Between taking the values and showing the result, a quantized Fill can start, a MIDI keyboard can change the transpose or chord, or Freeze can pin a pass. The MIDI input handler changes the engine before it tells the screen. So every value the screen kept can still match while the preview is already out of date.

## What was built: the engine writes down what it rendered

The engine is the only source of truth. It keeps a short record of the context it used for every stretch it rendered. The code is in `HeardRecord.h` and `HeardRecord.cpp` (the record), `PlaybackEngineHeard.cpp` (where the engine writes and reads it), `LivePreview.h` and `LivePreview.cpp` (the rules the previews share with playback), and `MainWindowLivePreview.cpp` (the clip editor).

### The heard record

For each track, the engine keeps a ring of **stretches**. A stretch is one run of the track's rendering with one unchanged context:

- when it's heard: the clock times it starts and ends (the proposal used ticks; see "Where the playhead is");
- the song ticks it covers, wrapped round the loop, and the unwrapped tick it starts at;
- what the track played: its timeline, a launched clip (as a number, see "Names as numbers"), or nothing;
- the launched clip's unwrapped start, so its pass can be worked out;
- the live transpose (in semitones or in scale steps), the chord from the keyboard and the tick it started at, and Fill;
- whether the track moves with live transpose;
- up to four frozen generators and the pass each one played, plus a flag that says more were frozen;
- the run it belongs to, and which stretch of that run it is;
- a sequence number that only goes up.

The placement isn't stored. The editor already knows which placement it shows, so it works out the pass from that placement and the tick being heard.

The engine writes one entry for each piece it renders. When a piece carries on from the newest stretch, in the same run and with the same context, that stretch just gets longer. Anything else starts a new stretch: a launch, going round the loop, a transpose or chord change, Fill turning on or off at its quantized tick, or a Freeze pin. That covers changes from a MIDI keyboard too, because the engine writes the stretch from the values it renders with.

To learn the Freeze pins, the engine clears a small fixed list before each piece. While that piece renders, each frozen generator adds its clip and the pass it played (`FrozenPasses`, `GeneratorControls.h`).

### Where the playhead is

The engine sends each device's messages early by that device's lead, so a tick is heard from every device at the clock time the tempo map gives it (`TimestampAtTick`). So each stretch stores the clock times it's heard, and the editor asks for the stretch at the clock time now. The screen doesn't need to do any math per device, and it doesn't need to turn the time back into a tick first.

Within one stretch, the wrapped and unwrapped ticks differ by the same amount, so the unwrapped tick being heard is the stretch's unwrapped start plus how far the playhead is past its start tick. A launched clip's pass is that tick, less the clip's unwrapped start, divided by the clip's length.

### Starting, stopping and jumping

Some stretches are rendered but never heard, because playback stopped or jumped before the playhead got to them. The screen must never show one of those.

- **Every start, every jump while playing and every stop** begins a new run. The run number is atomic, so the screen reads it without a lock, and it ignores any stretch from an older run. A jump starts the unwrapped tick count again, so a stretch from the old run can have the same ticks as one from the new run. The run number is what tells them apart.
- **Stop** doesn't empty the rings (the proposal said it would). Moving to a new run does the same job without the screen racing the engine, and the previews go back to the stopped behavior as soon as the screen sees playback has stopped.
- Between a jump and the moment the new run starts sounding, no stretch of the new run is under the playhead yet. The editor keeps what it's showing until one is.

The ring holds a fixed 32 stretches per track (`HeardStretchesPerTrack`). It only needs to reach back as far as the playhead can trail the render point: the look-ahead plus the longest device lead, with room to spare. If the stretch under the playhead has already been overwritten, the answer is "not available", never a guess, and the preview shows what it shows while stopped.

### Writing without slowing playback

- The engine writes the ring during its sweep, with no memory allocation and no extra lock. Each entry is plain numbers, about 200 bytes.
- Each slot in the ring has its own sequence lock. The writer makes the slot's counter odd, writes the entry's words, then makes it even again. The counter and the words are atomic values, so a copy that races the writer is caught and thrown away, never used.
- A reader tries once per frame. If it loses the race, it keeps the last good copy it read and tries again at the next frame (`HeardWatch`). A reader never spins, so it can never hold up the sweep, and the preview doesn't flicker to "not available" because of a race.
- The screen never takes the engine's playback lock to read the ring. The December 13 investigation found the screen could stall the sweep by waiting on that lock.
- The rings live in a book, one ring per track ID. The book is made on the thread that hands over the song, never by the sweep, and only when tracks come or go, so a track keeps its ring and what's in it. The screen gets the book through a small lock of its own that the sweep never takes, and holds it while it reads, so a ring can't be freed under it.

### Names as numbers

A clip ID is a string, and copying a string would allocate. So a stretch stores a 64-bit hash of the launched clip's ID (FNV-1a, `HeardClipHash`) instead, and the editor hashes the clip it shows the same way to see whether it's the one launched. Frozen generators are stored by the same hash.

The proposal had the screen build a table of numbers for each song it handed over, with a ticket for each song, and keep the previous song's table while its stretches could still be heard. The hash was built instead because it needs no table to keep in step with each song handed over, it keeps working across edits made while playing, and it never allocates. Two clip IDs giving the same hash is very unlikely, and would only make a preview wrong for a moment.

### Asking for a preview

1. Once a frame while playing, the clip editor asks the engine what its track is heard playing now (`HeardAt`). It gets a copy of the stretch, or "not yet", "not available" or "lost the race".
2. From the stretch, the editor works out the pass of its clip that's being heard (`HeardPassOf`): the pass of its placement when the track plays its timeline, or the launched clip's own pass when the stretch says this clip is launched. Anything else, such as another clip launched on the track, shows what it shows while stopped.
3. Only that pass is drawn with the stretch's context. Other passes in a generator's drawings show what they show while stopped, except that the pass just before the heard one is drawn with the same live transpose and chord, so **New notes** counts only what the generator changed.
4. The previews are worked out again only when what's heard changes, not on every frame. The context is part of each preview's cache key.

The proposal had a background worker make each preview and check the stretch again before showing it. The previews are quick to work out, so they're made on the screen's own thread from the copy, as they are while stopped, and there's nothing to check again.

Generators that listen to input, or play the keys held, show **Input unavailable** while playing, and draw no notes. The notes they'll play depend on what a person plays next. The pass roll says it as its caption. The velocity drawing says it under its band. The Learn circle lights no walk, and the caption under it says why. They all go back to normal when playback stops.

### One copy of the rules

The previews use the same rules as playback, from one place (`LivePreview.h`):

- How live transpose moves a note, in semitones or in scale steps (`LiveTransposedNumber`). Playback moves its rendered notes with it too.
- Which clips read the moved key or chords themselves, which notes live transpose doesn't move again, and which notes end where a new chord from the keyboard starts (`LiveRulesFor`). Drum patterns never move.

`PlayedPatternSteps`, `PlayedNumbers` and `GeneratorDrawingNotes` take the context as an optional last parameter. Without it, they give the same results as before.

### While stopped

Nothing changes. The editors keep today's behavior: the selected placement, and the first or picked pass.

### What each editor shows

- **BL05, pattern editor:** the **As played** row shows the heard pass with the stretch's key, transpose, chord and Fill. Written steps stay editable and unchanged. Drum patterns never move.
- **BL05, notes clips:** the outlines of the notes as played follow the same context.
- **BL06, generator drawings:** draw the heard pass with the stretch's context. A frozen generator draws the pass it's pinned to, from the stretch. When more than four generators were frozen in one piece, the editor asks the engine for the pin instead. **Fill** draws once the stretch says it's on, which is once its quantized tick is heard.

### What the launcher shows

The launcher, the track headers, and the clip editor's playhead and pass caption switch to a newly launched clip when it's heard, not when it's rendered. Before, they switched up to the look-ahead plus the device lead early.

This doesn't use the heard record. The record stores a hash of the clip, not its ID or its slot, and it can say "not yet". Instead, the engine's launch record keeps what the track played before its last switch, and where that switch is. Until the switch is heard, the launch state (`LaunchState`, `PlaybackEngineLaunchHeard.cpp`) shows the clip before it, with the new one still pending at the switch's tick. Progress and Pass follow the clip that's heard. The screen already reads the launch state once a frame, so this adds no new wait, and keeping the old clip costs no memory allocation.

Each view also says what's been rendered (`Rendered`). Some things act on what playback will do, not on what's heard, so they keep reading that and behave exactly as before:

- A second click on the playing clip in the launcher stops it.
- Freeze pins the clip the track plays.
- Stopping at the end of the song, and a setlist's next song, wait while a launched clip plays.
- A control surface's slot lights.

What playback does at a launch is unchanged.

A scene's **Then** works the same way. It's queued a little ahead of the look-ahead, so before, the scene headers and the stage view switched to the next scene early. Now the scene Then state (`SceneThenState`) keeps showing the scene before it, counting down to where the Then takes over, with the next scene waiting, until that place is heard. A scene launched by hand, Back to timeline, Play, a jump and Stop still show at once. Performance states plan their recalls ahead of time, so they read what's been rendered (`RenderedSceneThenState`) and behave exactly as before. A control surface's slot lights stay on what's been rendered too.

## Tests

The heard record tests (`HeardRecordTests`) use a fake clock and the engine's test output:

- A hands over to B inside the look-ahead. The ring still says A under the playhead until the playhead reaches B.
- The launcher shows A, with B pending, until B is heard, and then B. A launched clip's Progress and Pass follow the clip that's heard.
- A scene's Then, to the next scene or to Stop, shows the scene before it, counting down, until it's heard, and then the new one (`SceneThenTests`). What performance states read switches as soon as it's rendered, as before.
- A launched clip goes round the loop, and its pass number keeps counting on both sides.
- A transpose from MIDI input while playing starts a new stretch where it's first heard.
- Fill's stretch starts on its quantized tick.
- A Freeze pin is recorded until the generator is thawed.
- A ring that's too small reports "not available", never a wrong stretch.
- A jump while playing: no stretch from before the jump is used after it, even where the ticks match.
- Stop: nothing from before it is used, so the previews go back to the stopped behavior.
- A song handed over while playing keeps the track's ring and what's in it.
- The sequence lock under a writer that never stops: no torn copy is ever accepted, and a reader that loses keeps its last good copy.
- The writer doesn't allocate (counted in a test).

The preview tests (`LivePreviewTests`) check that the **As played** row and a notes clip's played notes move with live transpose, in semitones and in scale steps; that a generator reading the moved key isn't moved again; that a chord from the keyboard replaces the row's chord in a drawing; that Fill shows the fill steps; and that a launched clip shows the pass it's got to. The existing tests check that leaving the context out gives the same results as before.

UI checks need Pete's approval before any run.

## Cost

About 200 bytes per stretch, so about 7 KB per track for 32 stretches. One write per piece rendered, not per message, and no allocation. The screen reads at most once per frame for each open editor.

## Known limits

- **Repeat** and **Half time** aren't in the record, so the previews don't show them.
- When a second launch is rendered before the first one is heard, the launcher goes straight from the first clip to the third. The clip between them plays for less than the look-ahead and isn't shown. A scene's Then is the same: when a second Then is queued before the first is heard, the scene between them isn't shown, and the first scene's count sits at the end until the third scene is heard.
- A clip that doesn't follow the key has no **As played** row or played outlines, even on a track that moves with live transpose.
- While Sequencer follows an outside clock, the times in the record are close, not exact.

## Considered and not chosen

The screen could keep working everything out from the song, as it does while stopped. The engine would send it only the live changes (transpose, chords, Fill, Freeze and launches), each stamped with its tick, and the screen would apply each one once the playhead reaches that tick. That needs fewer engine changes. But the screen would have to repeat the engine's rules for hand-overs, loop passes and Freeze, and the two copies of those rules could drift apart. The ring keeps the engine as the only source of truth.

## Decisions

Pete decided these on December 16, 2026:

1. Build it this way.
2. The ring holds a fixed 32 stretches per track.
3. While playing, a generator that listens to input or follows held keys shows **Input unavailable**.

He then asked for two more, built the same day:

4. The launcher and the editor's playhead switch to a newly launched clip when it's heard, not when it's rendered.
5. A listening generator's velocity and Learn views say **Input unavailable** while playing, instead of going blank.

And then, also the same day:

6. A control surface's slot lights stay on what's been rendered, as they are today.
7. The scene headers and the stage view switch to the next scene of a **Then** when it's heard, not when it's rendered.
