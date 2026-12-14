# Response curves in MIDI Patchbay: design proposal

Status: **built in MIDI Patchbay** (engine, step, editor, card picture, patch guide and user docs), December 2026. The screens are HTML mockups in this folder. Open `index.html` in a browser and look at pages 9 to 13. Where the built app differs from a mockup, see "What was built" under Phases. MIDI Sequencer input curves are not built.

This is for whoever decides whether to build it, and for whoever builds it. It assumes you know how MIDI Patchbay steps work today.

## The short version

1. **Add one new step, Response curve.** You draw a curve on a graph. The input value is along the bottom and the value that comes out is up the side. It can reshape note velocity, a controller (such as the mod wheel or an expression pedal) or pressure.
2. **The number of points is not fixed.** Double-click the graph to add a point, drag a point to move it, and double-click a point to remove it. The first and last points stay on the left and right edges.
3. **Each point is a corner, smooth, or has handles.** Corner and smooth need no dragging beyond the point itself. Handles are there for people who want to pull the line by hand, and they are held inside two limits so a curve can never break.
4. **One step can hold several curves**, each for some of the notes or controllers. The usual example is one curve for the white keys and another for the black keys.
5. **Nothing that works today changes.** Velocity rescaler, Aftertouch rescaler and CC values stay as they are, and patches that use them open the same way. Heavier touch and Lighter touch become presets of the new step, and they are exact.
6. **Numbers follow the app's High-resolution values setting**, the one Glass, Patchbay and Monitor already share (a default for all, and a choice for each app). The setting now has three ranges, 0-100% (the default), 0-127 and Raw values, and a number of decimal places (0 to 4, two by default). The curve has no Value format choice of its own, and the older steps no longer have one either. This is a view setting, so patch files don't change. MIDI Sequencer moves to the same setting. A value that is 7-bit by nature is always a whole number.
7. **The same drawing control and the same engine are shared with MIDI Sequencer**, which can use them later as an input curve on a track.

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

Every number on pages 9 to 13 follows the High-resolution values setting. Pages open with 0-100% and two decimal places, the default. Add `?values=127` to a page's address to see the same page in 0-127, `?decimals=0` to `?decimals=4` to change the decimal places, or open the `-127` pictures in `shots` (for example [9 in 0-127](9-curve-dialog.html?values=127)). Raw values aren't drawn: the graph and its boxes show 0-127 when the setting is Raw.

## How it works

### The curve

A curve is a list of points, in order from left to right. Each point has an input and an output. The first point is always at input 0 and the last is always at the top of the range. You can move them up and down but not sideways, so the curve covers every possible input.

A point is one of three kinds:

- **Corner** (drawn as a square). Straight lines go in and out. It is the default for a new point.
- **Smooth** (a circle). The line bends gently through it. Patchbay works out the bend from the points on either side. It never goes past its own neighbors, so a smooth curve can't overshoot.
- **Handles** (a diamond appears at each handle). Two handles, one for each side of the point, can be dragged. Each side moves on its own.

Two limits keep any curve usable. A handle can't go past the next or previous point's input, so the curve always gives one answer for each input. A handle can't go above the top or below the bottom, so the curve never leaves the graph. A Bezier curve never strays outside the box its own control points make, so a curve held by those limits stays inside the graph too, and there is no later clamping to explain.

A curve may have at most 32 points, and a step at most 8 curves. Those are generous, and keep the graph and the engine small.

Points snap to MIDI 1.0 steps (on by default), whichever way values are shown. Turn snapping off, or hold Alt while dragging, to place a point anywhere. See How values are shown.

### Adding, moving and removing

- Double-click empty graph to add a point there. Double-click a point to remove it.
- Drag to move. A point can't pass its neighbors.
- Tab moves from point to point. Arrow keys move the point one step, and Shift with an arrow moves ten. Delete removes it. Insert adds one halfway to the next point.
- The **In** and **Out** boxes and the **All points** table do the same job with numbers. Narrator reads a point as "Point 3 of 5, in 50.39%, out 72.44%", or "in 64.00, out 92.00" when values are shown as 0-127.
- Right-click a point to pick Corner, Smooth or Handles, add a point after it, or remove it.

### Several curves in one step

A step starts with one curve for everything. **Add curve** adds another. Each curve has a name, a color and a number on its badge, so color is never the only clue, and it says which notes or controllers it is for.

- For notes, the choice reuses the Note filter's picker: a range, one note, or a list, with **White keys** and **Black keys** as shortcuts.
- For controllers, the choice is one controller, a list, or a range, with **Learn**. The Learn button listens to what feeds the step, as it does elsewhere in the app.
- A message uses the **first** curve in the list that covers it. A message no curve covers goes through unchanged. The list can be reordered.

### Show what I play

When this is on, the editor listens to whatever feeds the step. It draws faint bars for the last 200 values, and an orange dot where the last message came in and where it left. Dragging a point near the bars is how you tune a curve to your own playing. It never sends anything on while you listen. If nothing feeds the step yet, the editor says so, in the same words the Learn button uses.

### How values are shown

Nothing here has a unit of its own. The curve and the older steps use the **High-resolution values** setting that Glass, Patchbay and Monitor share. That setting has a default for all of these apps (under the per-user `Tools` key) and an optional choice for just one app (under the app's own key), the same way Middle C works. Patchbay reads it with `midiapp::valuedisplay::Format()` and formats numbers with `FormatHighResolutionValue` or `FormatValueFraction`, so the curve editor does too, and its numbers match what the traffic windows show. The dialog has no Value format choice of its own. It has a line that says which setting is in use and where to change it (Appearance and settings, High-resolution values).

**The choices**

There are three ranges, and for two of them a number of decimal places.

| What you see | Example | Notes |
| --- | --- | --- |
| 0-100%, with 0 to 4 decimal places | `50.39%` | **The default, with 2 decimal places.** |
| 0-127, with 0 to 4 decimal places | `64.00` | The scale most MIDI people know. |
| Raw values | `41,287` for a MIDI 2.0 velocity, `4,294,967,295` for a full 32-bit controller | Whole numbers, grouped the way the person's region groups digits (`2.147.745.792` in German). It is there for people who debug MIDI. |
| A 7-bit value | `64`, always | Not a choice. It is a rule, described next. |

Cubase offers the same three things: a High Resolution Display Range, a format and a number of decimal places. The industry has settled on 0-127 with two decimals (familiar, awkward) and 0-100 with a choice of decimals (more exact).

**Registry values.** These are new in this change. All are `REG_DWORD`.

| Setting | Default (under `Tools`) | This app only (under the app's key) | Meaning |
| --- | --- | --- | --- |
| Range | `DefaultHighResolutionValueScale` | `OverrideHighResolutionValueScale` | 0 is 0-127, 1 is 0-100, 2 is Raw. A missing default means 0-100. |
| Decimal places | `DefaultHighResolutionValueDecimalPlaces` | `OverrideHighResolutionValueDecimalPlaces` | 0 to 4. A missing default means 2. |

A missing override follows the default. A value that isn't one of these is shown as a warning in the settings, and the app uses the default meanwhile. Apps read the setting once at startup, and an app's own Settings page applies a change at once. Other apps pick up a new default when they restart.

**7-bit values are always whole numbers.** A value that has only 128 steps by nature is shown as a whole number from 0 to 127, with no decimals and no percent sign, whichever choice is on. That means the value in a MIDI 1.0 message (velocity, controller value, pressure), and numbers that were never fractions: note numbers, controller numbers, program and bank numbers. A 14-bit value, such as MIDI 1.0 pitch bend, counts as high resolution and follows the setting. In Raw a 7-bit value is the same whole number, because that is what was sent. In short: a 7-bit value is whole 0-127, and a 16-bit or 32-bit value in 0-127 gets the decimal places the person chose.

**Raw only works where there is a message.** The traffic windows, live readouts and the orange dot's bubble have the real count in hand, so they can show it. The graph, the In and Out boxes, the All points table and the boxes in the older steps work on fractions of full scale, with no bit width to count in. So with Raw on, those screens show 0-127 instead (whole numbers in the older steps, as they always did). `FormatHighResolutionValue(raw, maximum, scale, decimals)` receives the count, so for Raw it returns the digits. `FormatValueFraction` only has a fraction, so it treats Raw as 0-127.

**On the graph:** the axis labels are 0, 32, 64, 96 and 127, or 0%, 25%, 50%, 75% and 100%. The grid lines are in the same places either way, so a curve looks the same whichever way it is labeled.

**In the curve's numbers:** the drag tooltip, the In and Out boxes, the All points table, the orange dot's bubble and the sentence at the bottom use the chosen decimal places (two by default), such as `64.00` or `50.39%`, because a point can sit between two MIDI 1.0 steps. Typing takes the same unit. A live reading from a MIDI 1.0 message is a whole number, by the rule above. **Snap to MIDI 1.0 steps** snaps to the 128 steps whichever way values are shown, so a point lands where a MIDI 1.0 device can also send it. In percentages those steps read as 0.00%, 0.79%, 1.57% and so on.

**Words that carry a number are unit-free** where they can be: the presets are named Heavier touch, Lighter touch and Switch at halfway, not Switch at 64.

**Nothing stored changes.** The patch always holds the same fractions, so changing the setting never changes what a patch does. It also means the existing rule in the docs still holds for everything else: raw hex, routed messages and saved patches don't change.

**The older steps follow the setting too, and this is built.** Velocity rescaler, Aftertouch rescaler, CC values, the velocity filter, the generators and the steps that take a value (the logic steps, Set tag, Memory, the controller steps and the message converter) each carried a **Value format** of their own, 0 to 127 or Percentage, saved in the patch as `scale` and used only to show and type the number. That picker is gone, and the number follows the app setting.

- **Files stay compatible.** The `scale` key stays in the file. A step reads it and writes back what it read, a new step writes `percent` as it does today, and nothing uses the key to decide how a number looks. An older build opens a newer patch the way it always did.
- **What a person sees changes in one case.** A patch built by someone who picked Percentage opens in 0-127 for someone whose setting is 0-127, and the other way around. The values are the same.
- **How fine a value can be.** These steps keep a value to one hundredth of a percent, which is 0.0127 on the 0-127 scale. A value typed with more precision than that is rounded to the nearest one, and decimal places beyond two in 0-100 only add zeros, so 0-100 stops at two. A stored MIDI 1.0 step always reads as that step: step 2 is stored as 1.57% and reads `2.00`, not `1.99`. Typing a whole number in 0-127 gives that exact step. The curve stores its points with four decimals of a percent, which holds every two-decimal value in either unit, so it can show up to four decimal places.
- **Raw falls back to 0-127 in whole numbers**, as above. A MIDI 1.0 value in a logic step's memory or trace reads as the whole number that was sent.
- **The docs changed with it.** The section on showing values is now How values are shown, and the High-resolution values paragraphs in the Patchbay, Glass and Monitor pages describe Raw and the decimal places.

### What each kind of value does

- **Note velocity.** Only Note On messages change. A MIDI 1.0 Note On with velocity 0 is a Note Off, so it is never touched, and a MIDI 1.0 result is never lower than 1. A MIDI 2.0 Note On may have velocity 0, and it is not a Note Off, so a curve can bring a velocity down to 0. This matches the rule the Velocity rescaler uses today.
- **Control change.** MIDI 2.0 values have 32 bits, and the curve is worked out at full size. MIDI 1.0 values have 7 bits, so the curve is a table of 128 answers.
- **Pressure.** Channel pressure and key pressure, as for the Aftertouch rescaler.
- **Pairs of controllers.** In MIDI 1.0 some controllers pair up to make one 14-bit value, such as 1 with 33. Each half is reshaped by itself, which is nearly never what you want, so the step warns when a curve covers one half and not the other.

### The presets

Start from&hellip; lists shapes that open as ordinary points. They don't link back to a preset, so there is nothing to keep in step. In the formulas, `in` is the value as a fraction of full scale, from 0 to 1.

| Preset | What it does |
| --- | --- |
| Straight | Output equals input. |
| Heavier touch | `in × in`. Two end points with a handle on each. |
| Lighter touch | `√in`. Two end points with a handle on each. |
| S curve | Soft at both ends. |
| Invert | `1 − in`. |
| Narrow range | Soft playing is raised and loud playing is held down, as the Velocity rescaler's minimum and maximum do. It opens from 40 to 100 on the 0 to 127 scale. |
| Wider range | More spread between soft and loud. |
| Fixed | One value for everything. |
| Trim the ends | The middle is stretched to fill the whole range. For a pedal that doesn't reach the ends. |
| Switch at halfway | Off below the middle and on from the middle. |

Heavier touch and Lighter touch are exact. A Bezier segment from the bottom left to the top right with its handles one third of the way along gives `in × in` for one and `√in` for the other. The comps' script checked both against the formulas at every MIDI 1.0 step from 0 to 127. The largest difference was zero.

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

Points are stored as percentages with up to four decimal places, the way the existing steps store their ranges (those use hundredths of a percent, which is coarser), so a curve means the same thing for 7-bit, 14-bit, 16-bit and 32-bit values, and every two-decimal number in either unit comes back as typed. A point with handles carries its two handle offsets. The app ignores a key it doesn't know, so a made-up key would do nothing and show no error. The checking script has to catch those.

## Accessibility

- Every point can be reached and moved from the keyboard, and the In and Out boxes do the same job with numbers.
- The graph has a plain-words description that is worked out from the curve, such as "A note played at 40.00 leaves at 67.42." The sentence at the bottom of comp 9 is that text, in whichever unit the app is set to.
- Color is never the only clue. Curves have numbers, points have shapes, and the live dot has a label.
- Tab enters the graph. Arrow keys and Tab then move among the points, not around the window.
- A picker list always holds named choices with real values, never plain strings, so two entries that read the same can't hang UI Automation.

## MIDI Sequencer, later

MIDI Sequencer has nothing like this today. The pieces are shared, so adding it is mostly placing them.

- **Where it lives:** a per-track **Input curves** setting, in Track setup under Recording, beside the existing Input monitoring choices. It is stored on the track's source settings next to `KeepNotes`.
- **Where it applies:** on the way in from the device, after clock handling, Learn and transposing, and before the echo, the recording, Capture and the arpeggiators. So what you hear while you play is what is recorded.
- **Undo:** the setting is an ordinary track edit, so it goes through the same undo as other Track setup changes.
- **Same editor:** the Track setup page uses the same editor control and the same engine as Patchbay, with the same points, handles and presets. There is no second set of curves to learn.
- **Numbers follow the shared setting.** The Sequencer moves to the High-resolution values setting that Glass, Patchbay and Monitor use, and its own **Value format** in the clip editor goes away, so there is one place to set it. The curve then reads it like every other screen. Raw is what the Sequencer's MIDI 2.0 choice shows today (the 16-bit count). Its Percent choice becomes 0-100%, and a 7-bit value is a whole number by rule. Its MIDI 1.0 choice, which shows a 16-bit value as a whole step, is 0-127 with no decimal places. The curve's graph and boxes show 0-127 when Raw is on, because a count up to 65,535 isn't a useful number to read on a graph. The shared code is built, so the Sequencer only has to adopt it; the steps are in the handoff for the Sequencer session.
- **A second use, for existing notes:** a **Reshape velocity&hellip;** tool in the piano roll that applies a curve to the selected notes. It uses the same control and is a separate piece of work.

## What this design does not include

- **Pitch bend.** It has a center that matters, and it is 14 bits in MIDI 1.0. It deserves its own look. See the questions.
- **Curves over time.** A curve here maps one value to another. It doesn't change anything about timing.
- **Linking to a saved preset.** Presets are a starting place, not a reference.
- **Changing what the existing steps do.** Only how their numbers are shown follows the setting. What they do, and what a patch holds, is as it is.
- **Anything that writes the MIDI configuration file.** None of this touches it.

## Phases

The value display work doesn't need the curve, so it went first. **Done:** Raw and the decimal places are in the shared setting (Glass, Patchbay and Monitor use them, and the default is now 0-100% with two decimals), and the older Patchbay steps follow it. **Still to do:** MIDI Sequencer moves onto it (a separate session, from the handoff). The curve phases below then read the setting the same way as everything else.

1. **The engine.** Pure code in `midi-app-shared` with tests: the curve, the compiled forms, the velocity rules, and the 128-entry table checked against the formulas. The file format, and the patch guide and its checker.
2. **The editor control.** Points, corner and smooth, snapping to MIDI 1.0 steps, the keyboard and UI Automation support, the points table, and every number read through the shared value formatter so it follows the High-resolution values setting.
3. **The step in Patchbay.** The palette tile, the card thumbnail, the inspector, the dialog, and Start from&hellip;.
4. **Several curves and Show what I play.** Scopes for notes and controllers, Learn, and the live dot with the histogram.
5. **Handles.** The third kind of point, the two limits, and the right-click menu.
6. **MIDI Sequencer input curves.** The per-track setting and the piano roll tool.
7. **Docs and screenshots.**

Phases 1 to 3 give a useful first release with one curve. Phase 4 matters for the white and black keys case. Phase 5 can follow, because the file format already has room for handles.

### What was built

Phases 1 to 5 and the patch guide are built in MIDI Patchbay, and phase 7's user docs are written. **Not built:** phase 6 (MIDI Sequencer, which is a separate session), screenshots of the built app, and the items below.

- **Engine and file.** `midi-app-shared\ResponseCurve.h`, the step in `midi-patchbay\ResponseCurveStep.h`, 20 tests, and the patch guide with its checker.
- **Editor.** The shared graph control (`CurveGraph.h`), the inspector editor, the dialog, the curve list, the scope card, the point card, the points table, Start from&hellip;, handles, Show what I play, Learn.
- **Card.** A small copy of the curve in the corner of the step's card. The palette tile and the card badge use a wave character (&#x223F;) where the comps draw a small curve.
- **Where it differs from the comps.**
  - The scope picker for notes is a range, one note, or a list typed as numbers (such as 36, 38, 42-46) with **Learn**, rather than the comp's piano keyboard. White keys and black keys are choices.
  - **Snap**, **Show the other curves** and **Show what I play** are not saved in the patch. They return to their defaults each time the editor opens.
  - A handle can be moved from the keyboard through the handle boxes in the point card, not with the arrow keys on the handle itself.
  - The graph's right-click menu has the point's kind, add after, and remove. Its keyboard hints are shown in the menu.
- **Left out on purpose.** Pitch bend, **Save this curve** and **Open a saved curve** (open questions 4 and 5), and **Edit as curve** on the older steps (open question 6).

## Open questions

1. **The step's name.** I used **Response curve**. The other choices are **Curve** and **Value curve**. I'd keep Response curve, because it says what it is.
2. **Handles in the first release, or after?** I'd build them last (phase 5), and ship when ready. The file format doesn't change either way.
3. **Several curves in the first release?** I'd say yes for notes, because white keys and black keys is the example people ask for.
4. **Pitch bend.** I'd leave it out of the first release and look at it with real examples.
5. **Saving a curve to a file and opening one.** Comp 13 shows Save this curve and Open a saved curve so you can say yes or no. Copying the step already carries a curve between patches. I'd leave it out for now.
6. **Turning an old step into a curve.** A button on Velocity rescaler and CC values that says "Edit as curve" would open the same shape as points. It is possible, because every setting those steps have can be drawn. It is also a way for people to lose their link to the simple controls, so I'd wait.
7. **MIDI Sequencer: per track or per source.** I'd do it per track, the way `KeepNotes` works.
8. **Decided and built: the existing steps follow the High-resolution values setting too.** The patch files stay as they are, because this only changes how a number is shown. The older steps show the chosen range and decimal places (0-100 stops at two, because they store hundredths of a percent). See How values are shown.
9. **Decided: the Sequencer moves to the shared setting.** Its own Value format goes away. A separate session does this, from a handoff document, and it is described in How values are shown and in the Sequencer section.
10. **Decided and built: Raw is a third shared choice.** The default is 0-100% with two decimal places, and 0-100 and 0-127 take 0 to 4 decimal places. Raw is a whole number grouped for the person's region. Where there is no count to show, Raw reads as 0-127.
11. **Decided: a 16-bit or 32-bit value follows the decimal places, and only 7-bit values are always whole.** A person who wants whole numbers picks 0-127 with no decimal places, or Raw. That covers the Sequencer's old MIDI 1.0 choice, so no fourth choice is needed.
