# Live previews while playing (BL05 and BL06): proposal

**Status:** proposal, not built. Waiting for Pete's decision.

## What's built today

Since Preview 17, a melodic pattern's **As played** row and a generator's note preview show the pitches a placement plays: the song's key at the placement, the chord on each beat when **Chord tones** is on, and the selected loop pass. That works while the song is stopped, and it uses the same rules while it plays.

While a song plays, the previews don't follow what the engine is really doing:

- Live transpose, from the toolbar or from a MIDI keyboard.
- Chords played on a keyboard (live chords).
- **Fill**, **Freeze**, and the pass a frozen generator is pinned to.
- A clip launched on a track in place of its timeline, and the pass that clip is on.

## Why the simple approach doesn't work

An investigation on December 13 checked whether the screen could read these values from the engine with one lock. It can't, for two reasons.

1. **The engine renders ahead of the playhead.** It renders up to 40 ms ahead (`LookAheadMicroseconds`, `PlaybackEngine.h`), plus each device's lead. When clip A hands over to clip B inside that window, the engine has already replaced A's launch record with B's (`TrackLaunch`, `PlaybackEngine.h`). The record keeps no previous clip or start. So while the playhead is still in A, the engine can only say "B". It no longer knows which clip, pass or transpose the listener is hearing.
2. **Things change between asking and showing.** A preview is worked out on a background thread. Between taking the values and showing the result, a quantized Fill can start, a MIDI keyboard can change the transpose or chord, or Freeze can pin a pass. The MIDI input handler changes the engine before it tells the screen. So every value the screen kept can still match while the preview is already out of date.

## Proposal: the engine writes down what it rendered

Make the engine the only source of truth, and have it keep a short record of the context it used for every stretch it rendered.

### The heard record

For each track, the engine keeps a small ring of **stretches**. A stretch is one run of the track's rendering with one unchanged context:

- the unwrapped start and end tick;
- the clip and placement it played, as small numbers (see "Names as numbers");
- the clip's unwrapped start, so the pass can be worked out;
- the live transpose, live chord and Fill state in force;
- the Freeze pin, if there was one;
- the ticket of the song it was rendered from (see "Names as numbers");
- the run it belongs to: a number that goes up each time playback starts or jumps;
- a sequence number that only goes up.

The engine adds a stretch whenever any of these change: a launch, a loop pass, a transpose or chord change, Fill turning on or off at its quantized tick, or a Freeze pin. That covers changes from a MIDI keyboard too, because the engine writes the stretch from the values it renders with.

### Where the playhead is

The playhead is the engine's tick at the current time (`TickAtTimestamp`). The engine already sends each device's messages early by that device's lead, so this tick is what the listener hears from every device at once. The screen doesn't need to do any math per device.

### Starting, stopping and jumping

Some stretches are rendered but never heard, because playback stopped or jumped before the playhead got to them. The screen must never show one of those.

- **Stop** empties every ring. The previews go back to the stopped behavior.
- **A start, or a jump while playing,** begins a new run. A jump starts the unwrapped tick count again, so a stretch from the old run can have the same ticks as one from the new run. The screen ignores any stretch from an older run.
- Between a jump and the moment the new run starts sounding, no stretch of the new run is under the playhead yet. The editor keeps what it's showing until one is.

The ring has a fixed size, set once per song (for example, 32 stretches per track). It only needs to reach back as far as the playhead can trail the render point: the look-ahead plus the longest device lead, with room to spare. If the stretch under the playhead has already been overwritten, the answer is "not available", never a guess.

### Writing without slowing playback

- The engine writes the ring during its sweep, with no memory allocation and no extra lock. Each entry is plain numbers.
- Each track's ring uses a sequence lock. The writer bumps a counter before and after it writes. The counter and the entry's words are atomic values, so a copy that races the writer is caught and thrown away, never used.
- A reader tries once per frame. If it loses the race, it keeps the last good copy it read and tries again at the next frame. A reader never spins, so it can never hold up the sweep, and the preview doesn't flicker to "not available" because of a race.
- The screen never takes the engine's playback lock to read the ring. The December 13 investigation found the screen could stall the sweep by waiting on that lock.

### Names as numbers

Clip and placement IDs are strings, and copying strings would allocate. When the screen hands the engine a new song (`SetSequence`), it also builds a table that gives each clip and placement a number. The engine stores those numbers. The screen keeps the exact song copy and table it handed over, with a ticket number, so it can turn the numbers back into IDs.

A song handed over while playing doesn't change what's already been rendered. Stretches from the old song are still heard for up to the look-ahead plus the longest device lead. So the screen keeps the previous song copy and table as well as the latest one, and looks each stretch up by its own ticket. It drops the previous one once no ring holds a stretch with its ticket. A stretch whose ticket matches neither gives "not available".

### Asking for a preview

1. The editor asks the engine for the stretch under the playhead for the placement it's showing. It gets a copy of the entry and its sequence number.
2. The background worker gets plain values only: a copy of the generator's or pattern's settings, the key and chord rows for the stretch, and the stretch entry. It never touches the engine, never moves a generator's seed, and never calls `PassToPlay`.
3. Before the result is shown, the editor checks the stretch under the playhead again. If its sequence number is different, the result is thrown away and a new preview is asked for. Because every context change makes a new stretch, any change between steps 1 and 3 is always caught.
4. The editor asks again only when the stretch under the playhead changes, not on every frame.

Generators that listen to input, or follow held keys, show **Input unavailable** while playing. The notes they'll play depend on what a person plays next.

### While stopped

Nothing changes. The editors keep today's behavior: the selected placement, and the first or picked pass.

### What each editor shows

- **BL05, pattern editor:** the **As played** row uses the stretch's key, transpose and chord. Written steps stay editable and unchanged. Drum patterns never move.
- **BL06, generator drawings:** draw the pass and context of the stretch under the playhead. A frozen generator draws its pinned pass. **Fill** draws as requested, and as playing once its tick has passed.

## Tests

Engine tests with a fake clock:

- A hands over to B inside the look-ahead. The ring still says A under the playhead until the playhead reaches B.
- A loop wraps, and the pass number is right on both sides.
- A transpose arrives from MIDI input while a stretch is rendering. A new stretch starts at the right tick.
- Fill's quantized tick passes while a preview worker runs. The result is rejected and asked for again.
- A Freeze pin, and pass numbers after a thaw.
- A ring that's too small reports "not available" instead of a wrong stretch.
- A jump while playing: no stretch from before the jump is used after it, even where the ticks match.
- Stop: every ring is empty, and the previews go back to the stopped behavior.
- A new song handed over while playing: stretches from the old song still give the right clip until the playhead passes them.
- The sequence lock under a writer that never stops: no torn copy is ever accepted, and a reader that loses keeps its last good copy.
- The writer doesn't allocate (counted in a test).

UI checks need Pete's approval before any run.

## Cost

About 80 bytes per stretch, so about 2.5 KB per track for 32 stretches. One write per context change, not per message. The screen reads at most once per frame for each open editor.

## Considered and not chosen

The screen could keep working everything out from the song, as it does while stopped. The engine would send it only the live changes (transpose, chords, Fill, Freeze and launches), each stamped with its tick, and the screen would apply each one once the playhead reaches that tick. That needs fewer engine changes. But the screen would have to repeat the engine's rules for hand-overs, loop passes and Freeze, and the two copies of those rules could drift apart. The ring keeps the engine as the only source of truth.

## Decisions for Pete

1. Build it this way, or keep the previews to the stopped behavior.
2. The ring size: 32 stretches per track, or work it out from the longest device lead.
3. While playing, should a listening generator show **Input unavailable**, or its last pass?
