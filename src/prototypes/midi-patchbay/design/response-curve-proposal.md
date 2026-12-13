# Response curves in MIDI Patchbay: design proposal

Status: **proposal and mockups**, December 2026. No code has changed. The screens are HTML mockups in this folder. Open `index.html` in a browser and look at pages 9 to 13.

This is for whoever decides whether to build it, and for whoever builds it. It assumes you know how MIDI Patchbay steps work today.

## The short version

1. **Add one new step, Response curve.** You draw a curve on a graph. The input value is along the bottom and the value that comes out is up the side. It can reshape note velocity, a controller (such as the mod wheel or an expression pedal) or pressure.
2. **The number of points is not fixed.** Double-click the graph to add a point, drag a point to move it, and double-click a point to remove it. The first and last points stay on the left and right edges.
3. **Each point is a corner, smooth, or has handles.** Corner and smooth need no dragging beyond the point itself. Handles are there for people who want to pull the line by hand, and they are held inside two limits so a curve can never break.
4. **One step can hold several curves**, each for some of the notes or controllers. The usual example is one curve for the white keys and another for the black keys.
5. **Nothing that works today changes.** Velocity rescaler, Aftertouch rescaler and CC values stay as they are, and patches that use them open the same way. Heavier touch and Lighter touch become presets of the new step, and they are exact.
6. **The same drawing control and the same engine are shared with MIDI Sequencer**, which can use them later as an input curve on a track.

## What a customer showed us

A customer showed us an app they made for reshaping the velocity of notes with a drawn graph. It has one graph for the white keys and one for the black keys. Each graph has input 0 to 127 along the bottom and output 0 to 127 up the side. You drag points, and you double-click to add or remove one. The end points stay put. A second part of the app changes controller values with a rule on each row.

In their app the number of points is fixed. There is no reason ours has to be, and nothing in the file or the engine needs it. The picture and the sentence "draw it, and the notes follow" are what people liked, so that is what the comps copy. The comps don't copy the app's layout or its look.

## What Patchbay does today

- **Velocity rescaler** picks one of four shapes: Unchanged, Heavier touch, Lighter touch or Fixed. It can also squeeze the result between a minimum and a maximum. It treats every note the same.
- **CC values**, **Aftertouch rescaler** and the (N)RPN value steps share one set of controls: Invert, Linear, Slow rise or Fast rise, and an input and an output range.
- The small curve preview in those dialogs is only a picture. You can't drag it.

That is enough for "a bit heavier", and it isn't enough for "my soft playing is too quiet, my loud playing is fine, and the black keys are always too loud". Those are shapes with a bend in one place and not another.

## The screens

| Page | What it shows |
| --- | --- |
| [9. The dialog](9-curve-dialog.html) | The Response curve step opened for velocity, with five points. The third is selected and is being dragged. Live dot, histogram of recent playing, the point table and a sentence worked out from the curve. |
| [10. White keys and black keys](10-curve-two-keys.html) | Two curves in one step. A list of curves with small graphs, a keyboard that shows which keys a curve covers, and the other curve drawn faintly for comparison. |
| [11. In a patch](11-curve-in-patch.html) | The step in the Routing window. A new tile in the palette, a thumbnail of the curve on the card, and the inspector holding a smaller editor that works while you play. |
| [12. Controllers](12-curve-controllers.html) | The same step reshaping a controller. Pick the controller with Learn, and four everyday fixes: a backwards pedal, a pedal that never reaches the ends, a wheel that is too strong and a jumpy bottom end. |
| [13. Points, handles and presets](13-curve-points-and-presets.html) | The three kinds of point close up, the two handle limits, the right-click menu, and the Start from list. |

## How it works

### The curve

A curve is a list of points, in order from left to right. Each point has an input and an output. The first point is always at input 0 and the last is always at the top of the range. You can move them up and down but not sideways, so the curve covers every possible input.

A point is one of three kinds:

- **Corner** (drawn as a square). Straight lines go in and out. It is the default for a new point.
- **Smooth** (a circle). The line bends gently through it. Patchbay works out the bend from the points on either side. It never goes past its own neighbors, so a smooth curve can't overshoot.
- **Handles** (a diamond appears at each handle). Two handles, one for each side of the point, can be dragged. Each side moves on its own.

Two limits keep any curve usable. A handle can't go past the next or previous point's input, so the curve always gives one answer for each input. A handle can't go above the top or below the bottom, so the curve never leaves the graph. A Bezier curve never strays outside the box its own control points make, so a curve held by those limits stays inside the graph too, and there is no later clamping to explain.

A curve may have at most 32 points, and a step at most 8 curves. Those are generous, and keep the graph and the engine small.

Points snap to whole steps (on by default). In 0 to 127 mode that is whole numbers, and in Percentage mode it is whole percents. Hold Alt while dragging to move freely.

### Adding, moving and removing

- Double-click empty graph to add a point there. Double-click a point to remove it.
- Drag to move. A point can't pass its neighbors.
- Tab moves from point to point. Arrow keys move the point one step, and Shift with an arrow moves ten. Delete removes it. Insert adds one halfway to the next point.
- The **In** and **Out** boxes and the **All points** table do the same job with numbers. Narrator reads a point as "Point 3 of 5, in 64, out 92".
- Right-click a point to pick Corner, Smooth or Handles, add a point after it, or remove it.

### Several curves in one step

A step starts with one curve for everything. **Add curve** adds another. Each curve has a name, a color and a number on its badge, so color is never the only clue, and it says which notes or controllers it is for.

- For notes, the choice reuses the Note filter's picker: a range, one note, or a list, with **White keys** and **Black keys** as shortcuts.
- For controllers, the choice is one controller, a list, or a range, with **Learn**. The Learn button listens to what feeds the step, as it does elsewhere in the app.
- A message uses the **first** curve in the list that covers it. A message no curve covers goes through unchanged. The list can be reordered.

### Show what I play

When this is on, the editor listens to whatever feeds the step. It draws faint bars for the last 200 values, and an orange dot where the last message came in and where it left. Dragging a point near the bars is how you tune a curve to your own playing. It never sends anything on while you listen. If nothing feeds the step yet, the editor says so, in the same words the Learn button uses.

### What each kind of value does

- **Note velocity.** Only Note On messages change. A MIDI 1.0 Note On with velocity 0 is a Note Off, so it is never touched, and a MIDI 1.0 result is never lower than 1. A MIDI 2.0 Note On may have velocity 0, and it is not a Note Off, so a curve can bring a velocity down to 0. This matches the rule the Velocity rescaler uses today.
- **Control change.** MIDI 2.0 values have 32 bits, and the curve is worked out at full size. MIDI 1.0 values have 7 bits, so the curve is a table of 128 answers.
- **Pressure.** Channel pressure and key pressure, as for the Aftertouch rescaler.
- **Pairs of controllers.** In MIDI 1.0 some controllers pair up to make one 14-bit value, such as 1 with 33. Each half is reshaped by itself, which is nearly never what you want, so the step warns when a curve covers one half and not the other.

The Value format choice (0 to 127, or Percentage) changes only what is shown on the graph and in the boxes. It doesn't change what is stored.

### The presets

Start from&hellip; lists shapes that open as ordinary points. They don't link back to a preset, so there is nothing to keep in step.

| Preset | What it does |
| --- | --- |
| Straight | Output equals input. |
| Heavier touch | `in² ÷ 127`. Two end points with a handle on each. |
| Lighter touch | `√(in × 127)`. Two end points with a handle on each. |
| S curve | Soft at both ends. |
| Invert | `127 − in`. |
| Narrow range | 40 to 100, as the Velocity rescaler's minimum and maximum do. |
| Wider range | More spread between soft and loud. |
| Fixed | One value for everything. |
| Trim the ends | 10 to 117 fills 0 to 127. For a pedal that doesn't reach the ends. |
| Switch at 64 | Off below 64 and on from 64. |

Heavier touch and Lighter touch are exact. A Bezier segment from (0, 0) to (127, 127) with its handles one third of the way along gives `in² ÷ 127` for one and `√(in × 127)` for the other. The comps' script checked both against the formulas at every value from 0 to 127. The largest difference was zero.

## Where it goes in the app

- **Palette**: a new **Response curve** tile in Transforms, next to Velocity rescaler and CC values.
- **Card on the canvas**: the name, one line in words, and a small copy of the curve in the corner. A patch can be read at a glance without opening each step.
- **Inspector**: a small editor that works while you play, with the same points and the same Show what I play dot. Changes apply at once, like the other inspector settings. It has **Start from&hellip;** and **Edit settings&hellip;**.
- **Dialog**: **Edit settings&hellip;** opens the large dialog, for several curves, the scope of each, the points table and handles. Nothing changes until **Apply**, and **Reset** puts the step back as it was when the dialog opened.

## The engine

- A curve is turned into a compiled form when it is edited, off the callback thread (the thread that handles each message as it arrives). The compiled curve is a value that is only ever read, and it is swapped in as a whole.
- MIDI 1.0 values use a table of 128 answers, so they are exact and cost one lookup.
- MIDI 2.0 values are worked out from the points. A curve has 32 segments at most, so that needs no memory to be set aside. A fine table with interpolation is the other choice, and it is a measurement to make before choosing.
- Everything on the callback thread is `noexcept` and allocates nothing, as the existing steps are.
- The engine is plain C++ with no UI, like `MessageTransform`, so it can be tested without a window. It goes in `midi-app-shared` so MIDI Sequencer can use it.

## The patch file

The step is written as a new kind, `responseCurve`. This sketch shows the shape only. When it is built, the key names follow the other steps, and the patch guide for agents (`docs\kb\midi-patchbay-patches-for-agents.md`) and its checking script are updated in the same change.

```json
{
  "kind": "responseCurve",
  "reshape": "velocity",
  "curves": [
    {
      "name": "Black keys",
      "applies": { "mode": "blackKeys" },
      "points": [
        { "in": 0, "out": 0 },
        { "in": 40, "out": 55, "line": "smooth" },
        { "in": 100, "out": 100 }
      ]
    }
  ]
}
```

Points are stored as percentages, the way the existing steps store their ranges, so a curve means the same thing for 7-bit, 14-bit, 16-bit and 32-bit values. A point with handles carries its two handle offsets. The app ignores a key it doesn't know, so a made-up key would do nothing and show no error. The checking script has to catch those.

## Accessibility

- Every point can be reached and moved from the keyboard, and the In and Out boxes do the same job with numbers.
- The graph has a plain-words description that is worked out from the curve, such as "A note played at 40 leaves at 66." The sentence at the bottom of comp 9 is that text.
- Color is never the only clue. Curves have numbers, points have shapes, and the live dot has a label.
- Tab enters the graph. Arrow keys and Tab then move among the points, not around the window.
- A picker list always holds named choices with real values, never plain strings, so two entries that read the same can't hang UI Automation.

## MIDI Sequencer, later

MIDI Sequencer has nothing like this today. The pieces are shared, so adding it is mostly placing them.

- **Where it lives:** a per-track **Input curves** setting, in Track setup under Recording, beside the existing Input monitoring choices. It is stored on the track's source settings next to `KeepNotes`.
- **Where it applies:** on the way in from the device, after clock handling, Learn and transposing, and before the echo, the recording, Capture and the arpeggiators. So what you hear while you play is what is recorded.
- **Undo:** the setting is an ordinary track edit, so it goes through the same undo as other Track setup changes.
- **Same editor:** the Track setup page uses the same editor control and the same engine as Patchbay, with the same points, handles and presets. There is no second set of curves to learn.
- **A second use, for existing notes:** a **Reshape velocity&hellip;** tool in the piano roll that applies a curve to the selected notes. It uses the same control and is a separate piece of work.

## What this design does not include

- **Pitch bend.** It has a center that matters, and it is 14 bits in MIDI 1.0. It deserves its own look. See the questions.
- **Curves over time.** A curve here maps one value to another. It doesn't change anything about timing.
- **Linking to a saved preset.** Presets are a starting place, not a reference.
- **Changing the existing steps.** They are as they are.
- **Anything that writes the MIDI configuration file.** None of this touches it.

## Phases

1. **The engine.** Pure code in `midi-app-shared` with tests: the curve, the compiled forms, the velocity rules, and the 128-entry table checked against the formulas. The file format, and the patch guide and its checker.
2. **The editor control.** Points, corner and smooth, snapping, the keyboard and UI Automation support, the points table.
3. **The step in Patchbay.** The palette tile, the card thumbnail, the inspector, the dialog, and Start from&hellip;.
4. **Several curves and Show what I play.** Scopes for notes and controllers, Learn, and the live dot with the histogram.
5. **Handles.** The third kind of point, the two limits, and the right-click menu.
6. **MIDI Sequencer input curves.** The per-track setting and the piano roll tool.
7. **Docs and screenshots.**

Phases 1 to 3 give a useful first release with one curve. Phase 4 matters for the white and black keys case. Phase 5 can follow, because the file format already has room for handles.

## Open questions

1. **The step's name.** I used **Response curve**. The other choices are **Curve** and **Value curve**. I'd keep Response curve, because it says what it is.
2. **Handles in the first release, or after?** I'd build them last (phase 5), and ship when ready. The file format doesn't change either way.
3. **Several curves in the first release?** I'd say yes for notes, because white keys and black keys is the example people ask for.
4. **Pitch bend.** I'd leave it out of the first release and look at it with real examples.
5. **Saving a curve to a file and opening one.** Comp 13 shows Save this curve and Open a saved curve so you can say yes or no. Copying the step already carries a curve between patches. I'd leave it out for now.
6. **Turning an old step into a curve.** A button on Velocity rescaler and CC values that says "Edit as curve" would open the same shape as points. It is possible, because every setting those steps have can be drawn. It is also a way for people to lose their link to the simple controls, so I'd wait.
7. **MIDI Sequencer: per track or per source.** I'd do it per track, the way `KeepNotes` works.
