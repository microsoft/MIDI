# Linked lyric repeats: plan

**Status:** plan, not built. Pete chose on December 14 to finish lyric streams first and come back to this.

## What it's for

A chorus is often sung several times with the same words. Today, MusicXML import writes repeats out, so every repeat gets its own copy of each syllable. To fix a typo in the chorus, you fix it in every repeat. With linked repeats, a word sung in several repeats is stored once. Change it once, and every repeat changes.

## What it builds on

Lyric streams (BL02 part 1) give each stream a stable ID, its own syllables, a language, a singer and a send channel. Linked repeats add one thing to a stream: a way to say "these syllables are sung again here".

## The model

Pete confirmed these rules on December 11. They still apply.

- **Source syllables.** A stream keeps each syllable once, with a stable ID, at its place in the written score.
- **Occurrences.** An occurrence says "this run of source syllables is sung again, starting at this tick, on this repeat pass". MusicXML import makes one occurrence for each time the score repeats a passage.
- **The words you see and hear are worked out.** The timeline, the lyrics bar, playback and every export use the stream's syllables with every occurrence written out. Nothing is stored twice.
- **Old readers.** The written-out syllables are also saved in the place older versions read. Older versions open the file read-only, because it's a newer version, so they can't overwrite the links.

## Editing rules

- Changing a syllable's text, ruby or line break changes it in every repeat that uses it. The editor shows how many places use it.
- Moving a syllable in time moves it in every repeat. An edit that would push a syllable out of its repeat is refused as a whole. Nothing is clamped or moved anywhere else.
- A syllable inserted inside a linked run appears in every repeat. At the edge of a run, the editor asks which side it belongs to.
- Deleting a syllable used in several repeats asks first, then removes it everywhere in one undo step.
- Undo and redo restore the syllables, IDs and occurrences together.
- Copy and paste keep links inside what's copied and give the pasted syllables new IDs.

## File format

The next free native file version (7; versions 1 to 6 are taken, and pattern step locks took 6 after this plan was written). A stream without occurrences doesn't need it, so songs that don't use links keep their current version. The reader validates every occurrence: IDs unique, ranges inside the stream, no two occurrences claiming the same ticks, and the counts within `SequenceLimits`. A file that fails is refused with a clear error. The reader never falls back to the written-out copy, which could be stale.

## Import and export

- **MusicXML import** makes occurrences for repeats, endings and jumps instead of copies. Verse choice per pass stays as it is.
- **Standard MIDI File, LRC and MIDI 2.0 clip import** have no repeat information, so they make no links.
- **Every export** writes the repeats out, exactly as today. A score export doesn't write repeat signs for linked lyrics.

## Earlier work to reuse

An earlier prototype built a validated model, a resolver, size budgets and file reading for this design. It was written against an older version of the code, before lyric streams. Port its resolver and validation rules onto the streams model one piece at a time, with its tests, rather than merging the old code.

## Tests

Linked edits in every repeat; inserts inside a run and at its edges; timing edits refused at a repeat's edge; delete with several uses; undo and redo; copy and paste with new IDs; save and reopen at version 7; songs without links staying at their old version; bad and overlapping occurrences refused; budgets over the limit refused; MusicXML repeats, endings and jumps making the right occurrences; every export identical to today's for the same words.

## Size

About three to five days, including the editor's linked-use display and the tests.

## Decisions for Pete

1. Should there be an **Unlink this repeat** command, so one repeat can be changed alone? The December 11 rules leave it out.
2. Should moving a syllable in one repeat move it in all of them (today's rule), or only that repeat?
3. Should **Duplicate** on a run of syllables make a linked repeat, or a plain copy?
