---
layout: tools_page
title: Windows MIDI Patchbay
tool: midipatchbay
description: Route MIDI between endpoints on a canvas you draw yourself
icon: /assets/images/midipatchbay.png
categories:
  - General Purpose MIDI Tools
---

> This page covers information about a Windows MIDI Services feature and application that will be released in 2027. It's currently available in preview at [https://aka.ms/midireleases](https://aka.ms/midireleases).

Windows MIDI Patchbay connects MIDI endpoints to each other. You drop the devices you care about onto a canvas, draw connections from one device's **Out** to another device's **In**, and from then on everything arriving on that connection point is passed along. Steps along the way can keep some messages out or change them, so one keyboard can play two instruments split at middle C, or a pedal that works backwards can be turned around.

It's the software version of the patchbay in a studio rack: keys into a sound module, a drum machine into your DAW, one controller split across three instruments.

## Quick start

![The main Windows MIDI Patchbay window with five patch tiles and a New patch tile, and numbered callouts on the New patch and New quick patch buttons, a patch tile, the filter, the search box with the sort list and view buttons, the Ask an AI assistant and Import patch buttons, the Appearance and settings and keep on top buttons, and the status bar]({{ site.baseurl }}/assets/images/midipatchbay-quick-start.png)

1. **New patch** starts a blank patch, and **New quick patch** connects one device to another in two steps. The **New patch** tile at the end of your patches offers both.
2. **Each tile is a patch.** It shows a map of the patch and says whether its devices are here. Turn on the switch to start it routing. A routing patch has a green edge and shows how many messages go through it each second. Select a tile to open the patch in a window of its own.
3. **All**, **Routing**, **Not routing**, and **Needs attention** show only some of your patches. Each one says how many patches it would show.
4. **The search box** finds a patch by its name, its description, or the devices on it. The list next to it sorts your patches, and the two buttons after that show them as tiles or as a list.
5. **Ask an AI assistant…** helps an AI assistant build a patch for you, and **Import patch…** adds a patch file that somebody sent you. **…** has **Open patch folder**, which shows your patch files in File Explorer.
6. **Settings** opens the Settings window, where you change how the app starts, how it looks, and its keyboard shortcuts. See [Settings](#settings). The pin keeps the window on top of other windows.
7. **The status bar** shows where your patches are, how many are routing, how many messages go through each second, and whether the MIDI service is running.

Routing happens only while Windows MIDI Patchbay is running. [Routing only runs while Windows MIDI Patchbay is running](#routing-only-runs-while-patchbay-is-running) explains how to keep it going in the background.

## The patch window

![A patch open in a window of its own, with numbered callouts on the Steps and Endpoints panel, a connection, the details panel, the Routing button and Start automatically switch, the toolbar, the zoom controls, and the Test button]({{ site.baseurl }}/assets/images/midipatchbay-editor.png)

1. **Steps and Endpoints.** The panel on the left has everything you can add. Drag a device from **Endpoints** onto the canvas. Connected devices flow across the pane in columns, so a wider pane shows more of them at once. **Create loopback…** at the top of **Endpoints** makes a new loopback. Each device shows the picture set for it in MIDI Settings, or an empty square when it has none. Drag a step from **Steps** onto a connection to put it in the way, or anywhere on the canvas to connect it yourself. **Steps** groups the steps by what they do. It shows them as large icons, small icons, or a list that says what each step does. Pick one with **Steps pane** in [Settings](#settings), under **Appearance** > **Window**. A wider pane fits more icons in a row.
2. **Draw a connection** by dragging from an **Out** point to an **In** point.
3. **The details panel** shows whatever you've selected. It opens when you click something on the canvas. Dragging something or right-clicking it selects it without opening the panel, so the panel doesn't pop up over what you're moving. Once the panel is open, it follows what you select. For a step, it has all of the step's settings.
4. **Routing** turns the patch on and off. **Start automatically** starts it each time Windows MIDI Patchbay starts.
5. **The toolbar** has **Cut**, **Copy**, **Paste**, and **Remove**, and buttons to add an endpoint, create a loopback, or arrange the canvas for you. **Undo** and **Redo** are in the title bar, after the menus.
6. **The zoom controls**, at the bottom right of the canvas, change how much of the canvas you see. **Fit** shows all of it. The overview above them shows the whole patch.
7. **Tools** > **Test an endpoint** opens a monitor, a keyboard, or MIDI Explorer pointed at an endpoint on the patch, and **Tools** > **Trace messages…** traces messages through the patch. See [Testing a route](#testing-a-route). To save the patch, select **File** > **Save**, or press **Ctrl+S**.

### Moving the panes

**Steps**, **Endpoints**, the patch, **Details**, and **Memories and tags** are each a pane. The patch fills the middle of the window, and the status bar runs along the bottom. Steps and Endpoints share the left side as two tabs. Details is on the right, and Memories and tags opens beside it. **Trace messages** opens in a small window of its own, so the patch stays in view. Drag its tab into the patch window if you'd rather have it docked. You can tear panes off too, so a step's settings in **Details** can sit on another screen while you watch the patch.

- **To resize a pane**, drag the bar between it and the patch.
- **To move a pane**, drag its tab to another side of the window, or onto another pane to share its space.
- **To tear a pane off**, drag its tab out of the window. It opens in a window of its own, which you can put on another screen. Drag its tab back to dock it again.
- **To hide or show a pane**, use **Window** > **Steps**, **Endpoints**, **Details**, or **Memories and tags**. You can also close a pane with the **X** on its tab. The patch pane can't be closed.
- **To put everything back**, select **Window** > **Reset pane layout**.
- **To move between panes** with the keyboard, press **F6**. **Ctrl+Tab** lists every pane and window to pick from.

Windows MIDI Patchbay remembers where you put the panes. The next patch window you open uses the same layout.

### Menus and the command palette

The menu bar at the top of the patch window has everything the toolbar and the buttons do: **File**, **Edit**, **Patch**, **Tools**, **Window**, and **Help**. **Patch** also has the items that add an endpoint or a loopback to the patch, and the zoom items. **Window** shows or hides each pane. Each menu item shows its keyboard shortcut, if it has one. An item that's dimmed can't run right now. Point at it to see why.

**Help** > **About Windows MIDI Patchbay** says what the app is and shows the notices for the third-party software it uses.

If you'd rather type than hunt through menus, open the **command palette**. Select **Window** > **Command palette**, or press **Ctrl+Shift+P**. Type part of a command's name, then pick it from the list. The palette is hidden until you open it.

These keys work in the patch window. They don't work while you're typing in a box, so the box gets them instead. Cut, copy, paste, duplicate, remove and select everything act on the patch only while the patch pane has focus. In another pane, such as the endpoint list, those keys do that pane's usual job.

| Keys | What they do |
| --- | --- |
| Ctrl+S | Save the patch |
| Ctrl+Z | Undo |
| Ctrl+Y or Ctrl+Shift+Z | Redo |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, paste |
| Ctrl+D | Duplicate |
| Delete | Remove what's selected |
| Ctrl+A | Select everything |
| Ctrl+M | Watch messages on the selected connection, step, or endpoint |
| Ctrl+Plus, Ctrl+Minus | Zoom in, zoom out |
| Ctrl+0 | Fit the whole patch on the screen |
| Ctrl+Shift+P | Command palette |
| Ctrl+Comma | Settings |
| F6 | Go to the next pane |
| Ctrl+Tab | Pick a pane or window to go to |
| F1 | Open this help page |

These are the keys a new install uses. You can change any of them in [Settings](#settings).

## Your patches

A **patch** is one canvas: the endpoints on it, the steps, the connections between them, and a name. Patches are saved as files in **Documents &rsaquo; MIDI Patches**, one file per patch, so you can back one up or copy it to another PC.

The main Windows MIDI Patchbay window shows each patch as a tile. A tile has a map of the patch, its name and description, and words that say whether its devices are here, such as **4 devices ready** or **1 device missing**. A missing device is dashed and red on the map. A routing patch has a green edge, and the number in its corner is how many messages go through it each second. The power mark beside the device count means the patch starts automatically, and **Not saved** means the patch is temporary.

Turn on the switch on a tile to start that patch. To open a patch, select its tile, or point at the tile and select **Edit**. Right-click a tile, or select **…** on it, to duplicate the patch, find its file, or delete it.

**All**, **Routing**, **Not routing**, and **Needs attention** show only some of your patches. **Needs attention** is any patch with a missing device, a loop, or a problem that keeps it from routing. The search box finds a patch by its name, its description, or the devices on it. The sort list puts your patches in order by when they last changed or by name. The two buttons beside it switch between tiles and a list. The list fits more patches on the screen, and it also shows how many steps and connections each one has.

Patch files end in `.midipatch`. To add one that somebody sent you, or one an AI assistant saved in another folder, select **Import patch…** and pick the file. You can also double-click it in File Explorer. The first time you do, Windows asks which app to open it with, so pick Windows MIDI Patchbay. Either way, the patch is copied into your patches. It doesn't route, and it doesn't start automatically, until you turn those on. A file from somewhere else shouldn't connect your devices before you've looked at it.

To have an AI assistant build a patch for you, select **Ask an AI assistant…** next to **Import patch…**. It shows a starting prompt to paste into the AI assistant you use, such as a chat in your web browser. The prompt has the link to [Windows MIDI Patchbay patch files, a guide for AI agents]({{ site.baseurl }}/kb/midi-patchbay-patches-for-agents/), and the names of your MIDI devices and the groups they use, so the patch the assistant makes can find them. Windows MIDI Patchbay doesn't send anything itself. If you'd rather not see it, turn off **AI assistant** in the appearance and settings flyout.

Older versions of Windows MIDI Patchbay named patch files `.midipatch.json`. The current version renames them to `.midipatch` the next time it starts. If a file with the new name is already there, the old one is left alone.

Older versions also kept patches in **Documents &rsaquo; MIDI Patchbay**. The current version moves them to **MIDI Patches** the first time it starts. If **MIDI Patches** already has a file with the same name, that file stays, and the older one is left in **MIDI Patchbay**. If another app has a file in the old folder open, the move waits until the next time Windows MIDI Patchbay starts, and the app uses the old folder until then.

You can have as many patches as you like, and more than one can be routing at the same time. Each patch opens in a window of its own, and a patch keeps routing after you close its window.

When a patch isn't routing, a warning bar across the top of its window says so. Select **Start routing** on the bar to turn it on, and the bar goes away.

To have a saved patch start routing by itself every time Windows MIDI Patchbay starts, turn on **Start automatically** next to the routing button. While it's off, another bar reminds you that you'll need to start the patch yourself each time. You can close that reminder. A temporary patch can't start by itself, so turning the switch on for one asks you to save it first. Turn off the **Start patches automatically** setting to stop every patch from starting by itself.

A patch you don't name is **temporary**: it routes right now and disappears when Windows MIDI Patchbay closes. Nothing is written to disk. Give it a name and it sticks around.

**New quick patch** is the fastest way to get going: pick a source, pick a destination, and you have a patch with one connection in it. **New patch** gives you a blank canvas to build on instead.

### Patches from earlier versions

Earlier versions of Windows MIDI Patchbay kept the filters, the changes, and the sending speed of a connection on the connection itself. Now each of those is a step on the canvas. When you open a patch made with an earlier version, Windows MIDI Patchbay turns them into steps, and the patch routes exactly the way it did. A bar across the top of the patch says so.

Windows MIDI Patchbay keeps a copy of the original file in **Documents &rsaquo; MIDI Patches &rsaquo; Earlier versions**. Select **Show original** on the bar to find it. Earlier versions of Windows MIDI Patchbay can't open the new files, so keep that copy if you might go back.

In a few rare cases, a note mapping next to a transpose can't be carried over exactly, because the transpose would push the note past the top or bottom of the keyboard. The bar lists any note that's affected.

### Patches from a newer version

A patch made by a newer version of Windows MIDI Patchbay can have steps this version doesn't know. It still opens, and you can look at it and route it, but the steps it doesn't know are left out, along with their connections. A bar across the top of the patch says so, and its tile says **From a newer version**.

Windows MIDI Patchbay never saves a patch like that, because saving would lose what it couldn't read. Changes you make to it are lost when the app closes, and it doesn't start by itself when the app starts. Update Windows MIDI Services to change it.

A newer version can also save a patch that this version can't read at all. That patch isn't shown in the library. A bar above the patches says it was made with a newer version, and importing it shows the same message. Update Windows MIDI Patchbay and the patch opens.

## Connection points

Each endpoint on the canvas has two columns.

- **In** is what Windows MIDI Patchbay sends *to* that device.
- **Out** is what Windows MIDI Patchbay receives *from* it.

There's a row for each group the endpoint declares, labeled with the group's number and the name the device gives that group. The name comes from the device's function blocks, or from its group terminal blocks when no function block names the group. Each endpoint grows wide enough to show its longest name. If a name is longer still, point at the row to see all of it. Above them is an **All groups** row: connect that and everything passes through with its group untouched, which is usually what you want when you just mean "send this device to that one".

Connect a specific group to a different specific group and Windows MIDI Patchbay rewrites the group as the message goes past. That's how you fold four groups of one device onto one group of another.

A step has one **In** and one **Out**, and both carry every group. A **Branch** and a **Switch** are different: they have an **Out** for each of their outputs. See [Logic steps](#logic-steps).

You can draw a connection by dragging from an Out point to an In point, or by clicking the Out point and then clicking the In point. The second way also works from the keyboard. You don't have to land exactly on the point &mdash; get close and the connection snaps to it.

To change where an existing connection goes, drag the end of the cord onto a different point. Drag an endpoint or a step by its title bar to move it out of the way. Select a connection, an endpoint, or a step and press **Delete** to remove it. The first time, Windows MIDI Patchbay asks, and offers to stop asking.

The zoom controls at the bottom right of the canvas go from 10% to 400%. **Fit** shows everything on the patch at once, as large as the window allows. To type a zoom level, click the percentage. The overview above the zoom controls shows the whole patch, with a box around the part on screen. Drag the box to move around, or click anywhere in the overview to jump there.

## Undo, copy, and paste

Every change to a patch can be undone. **Undo** (Ctrl+Z) and **Redo** (Ctrl+Y) are in the title bar of the patch window, after the menus. Each patch window keeps its own list of changes, back to when you opened it.

To work with more than one endpoint or step at once, hold Ctrl or Shift and click each one, or drag a box around them, starting on an empty part of the canvas. Anything the box touches is selected. Hold Ctrl or Shift as you start the box to add to what's already selected. The connections between the selected endpoints and steps are highlighted too. Then you can move them together, or **Copy** (Ctrl+C), **Cut** (Ctrl+X), and **Paste** (Ctrl+V) them, in the same patch or in another one. The connections between them come along. **Duplicate** (Ctrl+D) copies and pastes in one go, and Ctrl+A selects everything. Pasted steps are new copies, with settings of their own. A pasted endpoint that's already on the patch isn't added twice: the pasted connections use the one that's there.

## Steps

Steps sit between the endpoints and do something to the messages that pass through them. Drag one from the **Steps** tab on the left, or select a connection and choose **Insert step**. Drop a step on a connection and the connection is split in two, with the step in the middle. A generator, a game controller step, or an annotation is never put into a connection, so it's added on its own instead.

There are eight kinds:

- **Filters** keep some messages out and let the rest through.
- **Transforms** change messages on the way past.
- The **message throttler** slows messages down for a device that can't keep up.
- **Distribution** steps decide which connection out a message takes. See [Distribution steps](#distribution-steps).
- **Logic** steps send a message one way or another by what's in it, and remember things from one message to the next. See [Logic steps](#logic-steps).
- **MIDI-CI** steps answer MIDI-CI for a MIDI 1.0 device that can't, or keep MIDI-CI away from a device. See [MIDI-CI steps](#midi-ci-steps).
- **Generators** make messages of their own: MIDI clock, MIDI Time Code, and an LFO. See [Generators](#generators).
- **Game controllers** turn the buttons, sticks, and triggers of an Xbox controller, a joystick, or a gamepad into MIDI messages. See [Game controllers](#game-controllers).

The **Steps** tab also has **Annotation**, a note on the canvas. It isn't a step. See [Annotations](#annotations).

Messages go through the steps in the order the connections lead them, and each step only sees what the steps before it let through. When an **Out** leads to more than one place, each one gets its own copy of every message, so a step on one path never changes what another path carries. When more than one connection leads into the same **In**, their messages are merged.

Select a step to see what it does, in a sentence, under **Behavior**. All of the step's settings are right under that, in the details panel, and a change takes effect as soon as you make it. A running patch follows along, so you can hear each change. If you type a number, the change is kept a moment after you stop typing. **Undo** takes back a change, one at a time. **Reset to defaults** puts back the settings a new step of that kind starts with, and **Undo** takes that back too. Double-click a step, or use **Edit** > **Edit step settings**, and the panel is ready for you to change it. Some steps have a lot of settings. To give them more room, make the details panel wider, or tear it off into a window of its own. Under **Name**, you can give a step a name of its own, such as "Bass side".

**Bypass** lets everything through a step unchanged, so you can hear the patch with and without it. A bypassed generator or game controller step sends nothing.

Steps can't be connected in a circle, because nothing would ever leave it. Windows MIDI Patchbay won't draw a connection that would close one.

### Filter steps

- **Message type filter** is the coarsest switch. **Message types** works at the UMP message type level. **Channel messages** applies to both MIDI 1.0 and MIDI 2.0 channel voice messages, so you can drop program changes or keep only notes. **System messages** is where you stop a device flooding everything downstream with timing clock or active sensing. **Message types** comes first: a message type you clear there is dropped whatever the other sections say. So **Channel messages** is turned off until **MIDI 1.0 channel voice** or **MIDI 2.0 channel voice** is on, and **System messages** is turned off until **System** is on.
- **Channel filter** limits which of the sixteen channels get through. Messages without a channel, such as clock, always get through.
- **Group filter** limits which of the sixteen groups get through.
- **Note filter** picks out a range of notes, one note, or a list of notes, and either lets only those through or keeps them out. Click keys on the keyboard to pick them. For a range, click the lowest key, then hold Shift and click the highest. It applies to note on, note off, poly pressure and the MIDI 2.0 per note messages, so a held note can't be stranded. Everything else goes through.
- **Control change filter** does the same for controllers: a range, one controller, or a list, picked from a grid of numbers. Everything that isn't a control change goes through.
- **Velocity filter** picks out notes by how hard they're played, which is how you send soft playing to one sound and hard playing to another. It only looks at note on. Note off always goes through, so no note is left sounding.
- **(N)RPN filter** picks out RPNs and NRPNs by bank and index, such as RPN 0/0, pitch bend range, and lets only those through or keeps them out. Leave a bank or an index empty to match any. A MIDI 1.0 device sends a parameter as several control changes: the bank and index always go through, and the values that follow are let through or kept out. Everything that isn't an RPN or NRPN goes through.
- **Message mask filter** is for anything the others don't cover. It looks at the bits in messages of one size, such as "word 1, bits 14 down to 8", and lets the matching ones through or keeps them out. Messages of other sizes go through. Its settings show the message as a row of bits for each word. Drag across the bits to pick where a condition looks, or click a name under them, such as **Channel**. Type a message in hex under **Try a message** to see its bits and whether the step lets it through.

The note filter and the control change filter can also **Learn**. Turn it on and play the notes, or move the controls, on your device. Learn listens to the devices connected to the step's **In**, through any steps before it, so connect the step first.

![The settings of a note filter named Upper keys. It lets notes C3 (60) to G8 (127) through, and the keyboard shows that range]({{ site.baseurl }}/assets/images/midipatchbay-note-range.png)

To split a keyboard across two instruments, connect the keyboard to two note filters, one for the notes below the split and one for the notes above it, and connect each filter to its instrument.

### Transform steps

Transforms change messages on the way past. Between them they do everything the old Windows MIDI Mapper did, and quite a lot it couldn't.

- **Channel mapper** moves everything on one channel to another. Each of the sixteen channels has a list beside it: pick where its messages go, or leave it at **Unchanged**. **Reset** puts every channel back to **Unchanged**. Only messages that carry a channel are affected.
- **Group mapper** moves everything in one group to another. It works the same way as the channel mapper, with a list for each of the sixteen groups.
- **Transpose** shifts every note, including aftertouch and the MIDI 2.0 per note messages. A note pushed past either end is clamped rather than wrapped, so nothing lands an octave out.
- **Note mapper** sends one note as another. Notes you don't list go through unchanged. **Play** sends the new note so you can hear where it lands.
- **Velocity rescaler** reshapes the ramp. **Heavier touch** makes it harder to play loud, and **Lighter touch** makes it easier. It can rescale into a narrower range so a light touch still speaks and a heavy one doesn't max out, or send every note at the same fixed velocity. Only note on messages are touched, and a MIDI 1.0 note on with velocity zero is a note off, so it's always left alone.
- **Aftertouch rescaler** reshapes channel pressure and poly pressure. Input low is how hard you have to press before anything is sent, input high is how hard counts as full, and the output range sets what comes out. Slow rise makes full pressure harder to reach, and fast rise makes it easier. A pressure of zero means you let go of the key, so zero always goes out as zero and no sound is left bent.
- **Response curve** reshapes velocity, a controller, or pressure with a curve you draw. See [Drawing a response curve](#drawing-a-response-curve) below.
- **Control change mapper** moves a controller to a different number. Controllers you don't list are passed through.
- **Control change values** changes what a controller's value does on its way out. See [Shaping controller values](#shaping-controller-values) below.
- **Program and bank mapper** picks a different sound on the destination, for an instrument whose programs aren't laid out the way the music expects. The program numbers are the ones on the wire, 0 to 127, with the General MIDI name beside each one. It can also remap the bank, as controller 0 and controller 32 on MIDI 1.0 and as the bank a MIDI 2.0 program change carries. Most instruments only use the MSB half.
- **Clock divider** lets one MIDI clock pulse in every so many through, so a device that follows it runs at half the tempo, a third, and so on. Start sets the count back, so the first pulse after it always goes through. A song position is divided to match, and everything else goes through untouched.
- **(N)RPN transform** sends one RPN or NRPN as another, and can reshape its value with a curve, an output range, and **Invert**. The first row that matches is used. A small graph beside each row shows its curve, the same way it does for **Control change values**. A MIDI 2.0 value is reshaped across its whole range. For a MIDI 1.0 device, the new bank and index are sent once both halves have arrived, and the coarse and fine values are reshaped together.
- **Message converter** turns one kind of message into another, such as a pad's note into the control change a DAW listens for. See [Converting one kind of message to another](#converting-one-kind-of-message-to-another) below.

### Shaping controller values

Each rule in a **Control change values** step names one controller and says what happens to its value. A small graph beside the rule shows the result: the dashed line is the value going in, and the solid line is what comes out. Some everyday fixes:

- **A sustain pedal that works backwards.** Add a rule for CC 64 and check **Invert**.
- **An expression pedal that never reaches the ends.** If it only goes from 10 to 117, set input low to 10 and input high to 117. It then covers the whole range.
- **A mod wheel that's too strong.** Set output high to 60, and the top of the wheel sends 60.
- **A volume pedal that jumps too fast near the bottom.** Choose **Slow rise**, which gives you finer control at the quiet end. **Fast rise** does the opposite.

Invert happens before the curve, so a backwards pedal is put the right way round first and then shaped like any other pedal. If you type the ends of a range high to low, that range runs backwards, so the numbers always mean what they say.

A rule applies to the controller number as it arrives at the step. If a control change mapper before it moves CC 1 to CC 11, the rule for CC 11 is the one that shapes it. MIDI 2.0 controllers are shaped at their full resolution.

Rules work on one message at a time. Some controllers split a value across two controller numbers for extra detail, such as CC 1 with CC 33. Those are best left without a rule, because each half would be shaped on its own.

### Drawing a response curve

A **Response curve** step reshapes a value with a graph you draw. The horizontal side is the value coming in. The vertical side is what goes out. A straight diagonal line changes nothing. Pull the line up in the middle and soft playing comes out louder. Pull it down and the same playing comes out softer.

Under **What it reshapes**, pick **Velocity** (how hard each note is played), **Controller** (a pedal, a slider, the mod wheel), or **Pressure** (how hard a key or a pad is pressed after it goes down).

To shape the curve:

- **Drag a point** to move it. The first and last points can only move up and down, so every possible value has an answer.
- **Double-click empty graph** to add a point. **Double-click a point** to take it away. A curve can have up to 32 points.
- **Right-click a point** to pick its kind. A **Corner** is a sharp bend. **Smooth** rounds the line through the point. **Handles** gives the point two handles, one for each side, and you drag each one on its own.
- **From the keyboard,** Tab moves from point to point, the arrow keys move the point one step, Shift with an arrow moves it ten, Insert adds a point after it, and Delete removes it. You can also type exact numbers in the **In** and **Out** boxes, or in the points table.
- **Start from…** replaces the points with a shape to begin from, such as **Heavier touch**, **Lighter touch**, **S curve**, **Invert**, **Narrow range**, **Fixed**, **Trim the ends**, or **Switch at halfway**. The points open as ordinary points you can keep changing.

Points snap to the 128 steps of MIDI 1.0 by default, so a point lands where a MIDI 1.0 device can also send it. Turn off **Snap to MIDI 1.0 steps**, or hold Alt while you drag, to place a point anywhere.

Under the graph, a sentence says what the curve does in words, such as how a note played at one level comes out. Turn on **Show what I play** and the graph listens to whatever feeds the step. It shows faint bars for the last 200 values and a dot where the last message came in. Then you can tune the curve to your own playing. It only listens. It never sends anything on.

One step can hold up to eight curves. Use **Add a curve** to add one. Each curve says which notes or controllers it is for, under **This curve is for**:

- For notes: every note, the white keys, the black keys, a range of notes, one note, or a list of notes.
- For controllers: one controller, a range, or a list. **Learn** listens to what feeds the step and fills the controller in from the one you move.

A message uses the first curve in the list that covers it. A message that no curve covers goes through unchanged, so you can shape just the black keys and leave the white keys alone. **Move up** and **Move down** change the order.

Some things to know:

- **Velocity** works on note on messages only. A MIDI 1.0 note on with velocity zero is a note off, so it's left alone, and a MIDI 1.0 note is never shaped to velocity zero. A MIDI 2.0 note on can be shaped to zero, because there it isn't a note off.
- **Pressure** of zero means you let go, so zero always goes out as zero. A step that shapes pressure has one curve.
- **MIDI 2.0 values** are shaped at their full resolution. MIDI 1.0 values come out as the exact step, from 0 to 127.
- Some controllers pair up for extra detail, such as CC 1 with CC 33. Each half is shaped on its own, so it's best to leave a pair without a curve.
- The numbers in the editor are shown the way **High-resolution values** is set in the app's settings. See [How values are shown](#how-values-are-shown). Changing that choice never changes your patch. The curve keeps its points to four decimal places of a percent.

### Converting one kind of message to another

Some DAW controllers send a note from a pad where the DAW wants a control change, or the other way around. A **Message converter** step fixes that. Each row says what to listen for, under **Input**, and what to send instead, under **Output**. The first row that matches a message is used. A message that no row matches goes through unchanged.

To turn note 27 on channel 3 into control change 27 with a value of 50 on channel 4:

1. Put a **Message converter** step between the controller and the DAW, and select **Add row**.
2. Under **Input**, pick **Note** and **Channel 3**. Type 27 as both the lowest and the highest note.
3. Under **Output**, pick **Control change** and **Channel 4**. Leave **Same number** checked, so note 27 becomes CC 27.
4. Clear **Same value**, and type 50 as the value.

**What it listens for.** A note, a control change, a program change, pitch bend, channel pressure, poly pressure, a timing clock, Start, Continue, or Stop. A channel message can be on any channel or on one. For notes, controllers, and programs, a row can listen for one number or a range of them.

**What it sends.** A note, a control change, a program change, pitch bend, channel pressure, poly pressure, an RPN, an NRPN, a timing clock, Start, Continue, Stop, or a message typed in hex. **Same channel**, **Same number**, and **Same value** copy that part from the message that came in, so one row can turn a whole range of notes into the controllers with the same numbers. A value keeps its share of the range, so a note played at full velocity sends a controller at full value. **Message format** keeps the format the message came in with, or always sends MIDI 1.0 or MIDI 2.0. An RPN or an NRPN always goes out as MIDI 2.0, and Windows converts it for a MIDI 1.0 device.

**Letting go.** A note off, or a MIDI 1.0 note on with velocity 0, means you let go of the pad. When a row turns a note into a note or into a value, such as a control change, pick what letting go does under **On release**:

- **Note off**, or **Value**. A value starts at 0, and you can change it under **Release value**.
- **Send nothing**, for a DAW button that only wants the press.
- **Toggle**. One press sends the "on" message, the next press sends the "off" one, and letting go sends nothing. That turns a pad into a latching switch.

**A controller as a button.** A control change, pitch bend, or pressure usually moves smoothly. Under **Interpret as**, pick **A button** to treat it as one. **Pressed at** and above counts as pressed, and anything below it counts as let go. Only a change from one to the other sends anything, so a sustain pedal can play a note. **Pressed at** is shown the way **High-resolution values** is set in the app's settings.

**Something that never lets go.** A program change, a timing clock, Start, Continue, Stop, or a value read as **Continuous value**, has no release. When a row turns one into a note, the note off is sent right after the note on, so no note is left sounding.

**Clock, Start, Continue, and Stop.** Some music software can't send MIDI clock, but it can play a note over and over. To turn that note into the clock, pick **Note** under **Input**, with its channel and number, and pick **Timing clock** under **Output**. Each note on sends one clock tick, and the note off sends nothing. A device that follows MIDI clock expects 24 ticks for each quarter note, so the note has to repeat that often. Turn other notes into **Start**, **Continue**, and **Stop** the same way.

It works the other way too: a clock tick, Start, Continue, or Stop can become a note or a control change. These messages have no channel, number, or value to copy, so the **Same** choices aren't offered. Pick the channel, the number, the value, and the format to send.

> **Note:** Converting to or from system real-time messages like Clock will likely introduce jitter due to the size and priority of the messages. It's here for convenience for when there are no other reasonable options.

**Program changes.** Under **Program**, a row can send one program, or the next or the previous one in a range you set. Check **Wrap** to start over at the other end. The step keeps one place in the range for each group and channel, and every row in the step shares it, so one footswitch can go up and another down.

What the message converter can't do:

- **It can't listen for RPN, NRPN, system exclusive, or other system messages** such as Song Position or Active Sensing. Of the system messages, it only listens for timing clock, Start, Continue, and Stop.
- **No math.** It copies a number or a value, or sends one you pick. It doesn't add an offset or squeeze a range. To reshape a value, add a **Control change values** step after it.
- **A message keeps its group.** To move it to another group, add a **Group mapper**.

### How values are shown

MIDI 2.0 carries velocity in sixteen bits and controller values in thirty-two, so a share of the whole range is what those values really mean, and that's how Windows MIDI Patchbay stores them. But plenty of controllers give each of the 128 MIDI 1.0 steps its own meaning, such as a pad color, and typing 0.79% when you mean step 1 is no fun.

So there is one choice for the whole app, and every step follows it. It's **High-resolution values**, under **Appearance** in [Settings](#settings). The velocity rescaler, the aftertouch rescaler, control change values, the controller and message converter steps, the logic steps, the velocity filter, and the response curve all show and read their values the way it says. See [Watching a connection](#watching-a-connection) for what the choice offers.

- With **0-100%**, you type a percentage, like 63.52.
- With **0-127**, you type a number on the MIDI 1.0 scale. A whole number is that exact MIDI 1.0 step. Type 63.5 for the middle.
- With **Raw values**, these steps show 0-127 as whole numbers. They hold a share of the range rather than a count, so there's no raw number to show.

Steps remember a value to one hundredth of a percent. That is about 0.013 on the 0-127 scale, so a value you type with more precision is rounded to the nearest one. The response curve is finer. It keeps its points to four decimal places of a percent. The choice of decimal places only changes how the number is shown. Changing it never changes a patch. A patch saved before this choice existed opens the same way, and an older version of the app still reads the files these steps save.

### MIDI 2.0 notes that carry an exact pitch

A MIDI 2.0 note on can say exactly which pitch to play, down to a fraction of a semitone. That makes its note number an address rather than a pitch, and moving one without moving the other would produce a message asking for one note and the pitch of another.

Leave **Bypass exact-pitch notes** clear and the pitch moves with the note, so the transpose and note mapper steps both stay honest. Check it and those notes are passed through untouched, which is what you want when the note number means a drum pad or a key on a controller rather than a pitch.

## Distribution steps

These decide where a message goes, rather than changing it.

- **Note distributor** plays several one-note synths as one bigger synth. Connect one synth to its **Out** for each voice you want. Each connection is a voice, in the order you connected them, and each new note goes to one of them. Its note off, poly pressure, and MIDI 2.0 per-note messages follow it there. **Take turns** moves on to the next voice for each note. **First free voice** uses the first one that isn't playing. When every voice is playing, both cut the oldest note short. **Highest notes** and **Lowest notes** only cut a note short for a higher or a lower one. Control changes, channel pressure, and pitch bend go to every voice, or, with their box under **Send to all voices** cleared, only to the voice that played the latest note. All notes off, program changes, and everything else always go to every voice.

## Logic steps

Logic steps look at what's in a message and decide what happens to it. They can also remember something from one message for the messages that come after it. That's how a footswitch can pick which synth a keyboard plays, or how hard notes and soft notes can go to different places with one step.

- **Branch** sends each message to one of two outputs, **Yes** or **No**, by a test. It can test a part of the message, such as its channel, note, velocity, or a controller's value, or a tag or a memory. The tests are **Is**, **Is not**, **Is at least**, **Is below**, **Is between**, **Is one of**, **Is empty**, and **Is not empty**. A new Branch sends everything Yes until you give it a test.
- **Switch** sends each message to one of several outputs. Each output has a test, and a message goes out the first output it matches, from the top. A message that matches none of them goes out **Default**. **Add output per channel**, or **Add output per group**, fills in sixteen outputs at once. A Switch can have up to 64 outputs.
- **Set tag** gives each message a value to carry through the rest of the patch, such as the channel it came in on before a channel mapper moved it. A step further along can test the tag, or put it back into the message. A tag lasts only for that message's trip through the patch. Devices never see it.
- **Set memory** remembers a value for the messages that come later. It can remember a part of the message, such as the last program change, or a number. It can also switch between two numbers each time, step up or down through a range, or empty the memory. It can change on every message that reaches it, or only on one kind, such as a control change from a footswitch. You can keep the messages that change it out, or send them on.
- **Put value** writes a number, a tag, or a memory into one part of each message, such as its channel or its velocity. A value keeps its share of the range, so 50% of a velocity becomes 50% of a controller value.
- **Gate** lets messages through only between one message and another. Pick what opens it and what closes it: a note on or off, a control change with a value at or above or below a number, a program change, Start, Continue, Stop, or an exact message typed in hex. When the same message opens and closes it, each one turns it the other way, like a footswitch. You can keep the opening and closing messages out or send them on, and choose whether it starts open. Note offs always get through, so no note is left sounding.

To play notes only while a sequencer is playing, connect the sequencer's clock and the keyboard into a gate left as it starts: it opens on Start and closes on Stop.

**Picking bits.** Where a logic step reads or writes a part of the message, **Bit field** picks any bits of one word. Type the word and the bits in **Word**, **From bit** and **To bit**, or drag across the numbered bits under them. The link under them opens the **UMP fields** page of [Windows MIDI Multitool]({{ site.baseurl }}/tools/midimultitool/), which shows every message's fields bit by bit.

**Tags and memories have names.** Type a name, such as **Scene**, in the step that sets it, and pick the same name in the steps that read it. Capital letters don't matter. A patch can have up to 64 tags and 64 memories.

- A tag belongs to one message. It starts empty, and a message that leaves a message throttler leaves its tags behind.
- A memory belongs to the patch. It starts empty and keeps its value until Windows MIDI Patchbay closes, even while the patch isn't routing. It isn't saved in the patch. Select a step that uses a memory to see its value under **Activity**.

**Seeing where each name is used.** Select **Memories and tags** on the toolbar. The list beside the canvas shows every memory and tag in the patch, the steps that set it, and the steps that read it. Point at a name to light up its steps on the canvas, and select a step to go to it. Each memory shows what it holds now, and **Reset** empties it without stopping the routing. A name that no step sets is marked, because it's almost always a name spelled two ways. So is a name that no step reads.

**Notes stay together.** A Branch or a Switch sends a note off out the same output as its note on, even when the note off wouldn't pass the test on its own. A sustain pedal let go reaches every output it went down on, and the rest of a long message, such as system exclusive, follows its first packet.

**Missing value.** A Branch that tests the note can get a control change, and a memory can be empty. Under **Missing value**, choose what happens to those messages: send them to **All outputs**, send them to one output, or **Block** them. **All outputs** is the default, the same as two filters side by side would do.

**Bypass.** A bypassed Branch or Switch sends messages to **All outputs**, or only to its first output (**Yes** or **Output 1**), as you choose under **Bypass behavior**.

What logic steps can't do:

- **No math.** They compare values and copy them. They don't add, subtract, or multiply.
- **They don't compare two tags or memories with each other.** A test compares one value with numbers you type.
- **Put value doesn't change what kind of message it is.** It can move a program number into the channel, but it can't turn a note into a controller. A [Message converter](#converting-one-kind-of-message-to-another) can.

## MIDI-CI steps

MIDI-CI lets an app ask a device what it is and what it can do. A MIDI 2.0 device answers for itself. A MIDI 1.0 device can't, so Windows MIDI Patchbay can answer for it.

- **MIDI-CI responder** answers MIDI-CI for the device it leads to. Put it on the path from the app to the device, usually right after a MIDI 2.0 loopback pair: the patch uses one side, and the app opens the other. When the app looks for MIDI-CI devices, it finds one with the manufacturer ID, family, model, and software version you give the step. Use the numbers from the device's manual if it has them. Everything that isn't MIDI-CI, such as notes, goes on to the device as usual. MIDI-CI doesn't, unless you check **Enable MIDI-CI pass-through**, because most MIDI 1.0 devices don't understand it.
- **MIDI-CI filter** keeps MIDI-CI away from a device, or lets only MIDI-CI through. Pick which kinds: discovery and management, profiles, Property Exchange, and Process Inquiry. System exclusive that isn't MIDI-CI goes through when MIDI-CI is kept out, and is kept out when only MIDI-CI is let through.

**Where the answers go.** A responder's answers don't go out its **Out**. They go straight back to the endpoint the question came in from, on the group the question came in on. The steps between that endpoint and the responder don't touch them, so a filter or a group mapper on the way in doesn't change an answer. On the canvas, a dashed line runs from the dot at the bottom of the responder back to that endpoint's **In**, on its **Any group** row. Select the responder to see the endpoint under **Answer destination**. A responder answers even while the device it leads to isn't plugged in.

**Use a loopback pair, not a basic loopback.** A basic loopback sends everything that goes into it back out to every app that has it open, and that includes Windows MIDI Patchbay. So the app hears everything it sends, and the notes and controllers in a MIDI message report come back into the patch and go on to the device again. With a MIDI 2.0 loopback pair, what goes into one side comes out of the other, so nothing comes back. When a basic loopback feeds a responder, the responder's details panel says so.

With **MIDI Message Report** on, a responder tells an app which notes are playing, and where each channel's controllers, program, pitch bend, and channel pressure are. It only knows what went through it since the patch started routing, so a change made on the device itself doesn't show.

**Profiles and properties.** A MIDI-CI file tells the responder which profiles the device follows, such as one for drawbar organs, and gives an app properties to read, such as the device's program list. Put the file in the patch folder, then type its name under **MIDI-CI file**, or select **Choose…**. A file from somewhere else is copied into the patch folder first. **Open patch folder** opens the folder in File Explorer. While the patch routes, changes to the file are picked up straight away.

The `.midici` file is JSON. You can make one from a device's replies with [Windows MIDI Explorer]({{ site.baseurl }}/tools/midiexplorer/#saving-for-midi-patchbay). [Windows MIDI Patchbay patch files, a guide for AI agents]({{ site.baseurl }}/kb/midi-patchbay-patches-for-agents/#the-midi-ci-file) describes the format, and an AI assistant can write one for you from the device's manual.

Under **Activity**, a responder shows what its file adds, any problems in the file, its MUID, and the last questions it answered. For example, if a profile ID has a byte larger than 127, the responder skips that profile but still uses the others.

Things a responder can't do:

- **It only answers.** It never asks other devices anything.
- **It can't change the device.** When an app turns a profile on or off, the responder says how the profile already is. An app can read properties, but can't change them or ask to hear when they change.
- **It can't answer what comes through a message throttler or from a generator,** because it doesn't know where to send the answer.
- **It doesn't answer MIDI 2.0 endpoint discovery.** That uses UMP stream messages, which don't belong to a group, and Windows MIDI Patchbay doesn't route those.
- **It stands for one device.** To answer for two devices, put a responder on each path.
- **It stops answering when routing stops.** An app that found it may still list it until the app looks again.

### The Profile Builder

The Default Control Change Mapping profile is a MIDI-CI profile that says a synth uses the standard controller numbers for its functions. For example, CC 1 is modulation, CC 7 is volume, and CC 64 is the sustain pedal. When a synth claims the profile, an app knows what each control does without a custom map. Many MIDI 1.0 synths use most of these numbers but have no way to say so. The Profile Builder helps you check your synth one control at a time, then adds the steps that answer for it.

To open it, select **Tools** > **MIDI-CI Profile Builder**. It opens beside the details panel. If you've selected a MIDI-CI responder, select **Open in Profile Builder** in its details to open its file in the Builder.

At the top, pick the **Instrument** from the endpoints in the patch, then the **Group** and **Channel** it plays on. **Open…** loads a `.midici` file, and **Save…** saves one. Nothing in the patch changes until you select **Apply to patch**.

The Builder has three tabs.

- **Controls** lists the controls in each direction. **To instrument** lists every standard function in the profile, with the number apps send and the number your synth receives. If your synth uses another number for a function, type it, or select **Learn from output** and move that control on the synth. Then use **Try a value** and **Send once** to send one message to the synth, and answer whether it changed. Set **Synth response** to **Not available** for a function the synth doesn't have. **From instrument** lists what your instrument sends. Turn on **MIDI Learn** and move a control, and it's added to the list as a captured control. Select **Use this mapping** to keep it. You can always type a control in instead with **Add control**.
- **Profile check** shows what apps will be told, and why. You can pick **Full**, **Partial**, or **Don't claim**, as far as the checks allow.
- **Preview** lists each step that **Apply to patch** would add or change.

How the claim is decided:

- **Full** when every standard function is confirmed.
- **Partial** when every standard function is checked, and some are marked **Not available**.
- **No claim** while a function isn't checked yet, or while two controls clash. You can still save and apply the mappings without a claim.

**Apply to patch** saves the profile to a MIDI-CI file in the patch folder. What it does next depends on your version of Windows and on the instrument.

- **With a MIDI-CI proxy.** When Windows can manage MIDI-CI profiles for an app, Apply adds a MIDI-CI proxy next to the instrument. The proxy is a virtual device that Windows MIDI Patchbay makes while routing runs. It's named after the instrument, such as "Synth (MIDI-CI)", and other apps see it in their device lists. Connect your apps to the proxy instead of the instrument. Apply connects the proxy both ways to the instrument, and adds the steps between them: a **Control change filter** that stops other controls from reaching a number that a function was moved to, a **Control change mapper**, and an **(N)RPN transform**. The proxy answers MIDI-CI for the instrument, and it says the profile is on only while all of those steps are running as you applied them. Mute or bypass a step, or change it, and the proxy says the profile is off until you select **Apply to patch** again.
- **When the instrument already answers MIDI-CI.** Windows MIDI Patchbay checks first. If the instrument says it supports MIDI-CI, or answers a MIDI-CI question, Apply only saves the file. It doesn't add a proxy, so nothing hides what the instrument says about itself. You can still open the file to look at it. An instrument that doesn't answer once might still support MIDI-CI, so this isn't a final answer about the device.
- **With a MIDI-CI responder step.** When Windows can't manage profiles for an app, or the instrument isn't connected, Apply adds or updates these steps next to the instrument instead: a MIDI-CI responder, a **Control change filter**, a **Control change mapper**, and an **(N)RPN transform**.

Apps can ask the proxy for the names of the controls on the channel you checked. The proxy shares that list (`AllCtrlList`) even if you chose **Don't claim**. It doesn't share other channels or other resources from the file.

Steps that are already there are reused. A responder you added yourself keeps its identity. **Undo** takes the proxy and the steps back out, but the file stays.

When an app turns the profile off on the proxy, it stays off while the proxy is running. It isn't saved in the patch, and it doesn't count as a change to the patch, because an app did it, not you. The profile comes back on when an app turns it on, when you select **Apply to patch** again, or when the proxy starts again, such as when the patch starts routing again or Windows MIDI Patchbay restarts.

Some things to know:

- **Learn keeps the full value.** A MIDI 2.0 control keeps its 32-bit value, and a MIDI 1.0 RPN or NRPN is put back together from its parts. An RPN, an NRPN, or a per-note controller is never taken as a control change, because it doesn't prove the synth follows the profile.
- **The steps change every channel.** They work on every channel that goes through them, not just the one you checked.
- **Program changes.** On some synths, a program change moves controls around. If yours does, check **Other programs use different controls**, with the synth on the program you checked. With a MIDI-CI proxy, the proxy turns the profile off when an app sends it a Bank Select or a Program Change on that channel. It turns it back on when an app picks the program you checked again, in the first bank, or when you select **Apply to patch** again. The proxy only sees what apps send through it, so a program you pick on the synth itself isn't noticed. Without a proxy, the claim stays off, because a responder step can't turn the claim off and on again when the program changes.
- **Only the Default Control Change Mapping profile.** The Builder doesn't make other profiles, such as General MIDI 2 or MPE.

## Generators

Generators make messages of their own. MIDI clock and MIDI Time Code only have an **Out**. An LFO also has an **In**, for a clock to follow. A generator runs for as long as its patch is routing: it starts when you start the patch and stops when you stop it. Connect it to everything that should get what it sends, straight or through other steps.

- **MIDI clock** sends 24 timing clock pulses for every beat, at the tempo you set. With **Send Start/Stop** on, it sends Start as routing starts and Stop as it stops, so a sequencer or drum machine plays along. It can swing eighth notes or sixteenth notes, up to 75%. Select the step to change its tempo right in the panel on the right.
- **MIDI Time Code** sends quarter frame messages at 24, 25, 29.97 drop frame, or 30 frames per second, counting from the start time you set. It starts from that time each time the patch starts routing. With **Send full frame on start/stop** on, a device finds its place at once.
- **LFO** sweeps a value up and down in the same shapes as an LFO control in Windows MIDI Glass: sine, triangle, square, a ramp up or down, or one of four kinds of noise. Set its **Cycle length**, the beats one pass takes at a tempo you set, and how much of the range it covers. It can send a control change, pitch bend, channel pressure, poly pressure on one note, or an RPN or NRPN, on the channel and group you pick. **Return to center on stop** sends the value halfway between the two ends as it stops, so a pitch bend that sweeps its whole range ends up back in the middle.

**Keeping an LFO in step with a clock.** Connect a clock to the LFO's **In**: a device that sends MIDI clock, a MIDI clock step, or a clock divider. The LFO then follows that clock instead of its own tempo. One pass takes that many beats of the clock, a Start from the clock puts the LFO back at the beginning of a pass, and when the clock stops, the LFO stops moving. Only timing clock, Start, Continue, Stop and Song Position reach the LFO. Anything else that comes in stops there. With nothing connected to its **In**, an LFO keeps its own tempo. A muted connection still counts, so muting the clock holds the LFO still.

With **Sync to clock** checked, the LFO waits for a Start or Continue before it moves, and a Stop holds it until the next one. It goes back to the middle on Stop if **Return to center on stop** is checked. Without it, the LFO moves with every timing clock, whether the music is playing or not.

The clock and the time code go out on the group you pick. A connection to one group or port of an endpoint sends them there instead.

**One clock for a whole setup.** Put a MIDI clock step on a patch and connect it to every device that should follow it. A device that should run at half speed gets its clock through a **Clock divider** set to 2. An LFO connected to the same clock sweeps in time with it. Make a patch like this for each project, each with its own tempo, and start the one you need.

Changing a generator while its patch is routing doesn't start it again. A new tempo, more or less swing, and every change to an LFO take effect right away. Changing the clock's group, its **Swing note value**, or **Send Start/Stop**, or anything about the time code, starts it again from the top. So does connecting a clock to an LFO, or taking it away.

MIDI clock and MIDI Time Code don't follow a clock that comes in from a device, and messages don't start or stop them. They run whenever their patch routes.

## Game controllers

Game controller steps turn a game controller into a MIDI controller. Press a button to play a note or hold the sustain pedal, run through programs with the D-pad, bend pitch with a stick, or set the volume with a joystick's throttle. They work with Xbox controllers, including the Xbox Adaptive Controller, and with the joysticks, flight sticks, wheels, and gamepads that Windows lists in **Game Controllers** in Control Panel.

- **Controller button** sends a message when you press a button, and can send another when you hold it down. It can use any button, the D-pad or hat switch, a trigger pulled past halfway, or a stick pushed more than halfway in one direction.
- **Controller stick or trigger** sends a value that follows a stick, a trigger, a slider, or a pedal as it moves: a control change, pitch bend, channel pressure, poly pressure on one note, or an RPN or NRPN.

Each step uses one control, so add a step for each control you want to use. Like a generator, a game controller step only has an **Out**, and it runs for as long as its patch is routing. It keeps working while another app, such as a game or a DAW, is in front.

**Which controller.** Pick an Xbox controller by its number, or any other controller by its name. Windows numbers Xbox controllers 1 to 4 in the order they were plugged in, so if you plug them in again in a different order, a step can follow a different controller. Any other controller is found by its name and the USB port it's plugged into. Plug it into another port and it's still found, unless you have two of the same. Select the step to see whether its controller is connected.

**Joysticks and other controllers.** Their buttons have numbers, the same numbers Windows shows in **Game Controllers** in Control Panel. Their axes have the names Windows gives them. On most joysticks, **X axis** and **Y axis** are the stick, **Z rotation** is twisting it, and **Slider** is the throttle lever. The hat switch, the small thumb pad on top of many joysticks, works like a D-pad. In a **Controller button** step, either end of an axis can be a button too.

**Learn.** Select **Learn**, then press the button, or move the stick or trigger, that you want. The step picks the controller and the control for you.

**What a button sends.** Pick a message under **On press**:

- A **note**, which plays while the button is down. Clear **Note off on release** for a sound that should ring on, such as a drum.
- A **control change**, **pitch bend**, **channel pressure**, **poly pressure**, **RPN**, or **NRPN**, with a value for when you press, and if you like, another for when you let go. A new control change is a sustain pedal: controller 64, all the way down while you hold the button, and up when you let go.
- A **program change**: one program, or the next or the previous program in a range you choose. Every step in the patch that sends the next or previous program on the same group and channel keeps one place in the range, so one button can go up and another down.
- **Start**, **Continue**, or **Stop**.
- **Custom message**: any one message, typed as 1 to 4 words in hexadecimal.

Messages go out as MIDI 2.0, with the finest steps, and Windows converts them for a MIDI 1.0 device. To send MIDI 1.0 messages instead, choose **MIDI 1.0** under **Message format**. An RPN or an NRPN always goes as MIDI 2.0.

**Holding a button.** Under **On hold**, pick a second message. It goes once you've held the button for the time you set. With **Auto-repeat**, it goes again and again until you let go. That's handy on the D-pad: tap it to move one program, and hold it to run through them. With **Separate tap and hold**, a short press sends only the pressed message, and a long press sends only the held message. The pressed message then waits until you let go, so it comes a little later.

**On and off.** With **Toggle**, one press sends the pressed message and the next press ends it, like a latching pedal. The held message isn't used.

**Sticks and triggers.** A stick or trigger step only sends when the control moves, so nothing goes out when the patch starts.

- **Dead zone** is how far the control moves from where it rests before its value starts to change. A stick never comes back to exactly the middle, so without one, a stick you aren't touching could keep sending.
- A joystick's twist turns a little whenever you push the stick hard, so a twist step changes too. If that gets in the way, raise its dead zone, or use the twist for something that can take small changes.
- **Range and curve** shape the value with the input and output ranges, the curve, and **Invert**, the same way as in [Shaping controller values](#shaping-controller-values).
- **Minimum interval** limits how many messages a quick move sends. Where the control stops is always sent.
- A stick rests in the middle, the same as pitch bend, so the two are a good fit. A trigger rests at the bottom, which suits a control change.
- A slider, a throttle, or a dial stays where you leave it. It has no dead zone, and nothing is sent for it when routing stops.

**When it stops.** When the patch stops routing or the controller goes away, a note a button started gets its note off, a value gets its value for letting go, and a button that's switched on is switched off. A stick or trigger step with **Send rest value on stop** checked sends where the control rests, so a pitch bend isn't left bent.

**The Xbox Adaptive Controller.** A switch in one of its jacks works like the button the jack is named for, so a switch in the A jack is the A button. The X1 and X2 jacks are different. A joystick in X1 is the left stick, and one in X2 is the right stick. A switch in X1 is left stick up, and one in X2 is left stick down, unless you changed them in the Xbox Accessories app. To use those switches, pick **Left stick up** or **Left stick down** in a **Controller button** step, or use **Learn**.

Things game controller steps can't do:

- **Up to four Xbox controllers,** numbered by Windows in the order they were plugged in.
- **Only the controls every Xbox controller has.** Extra buttons, such as the paddles on an Elite controller, aren't seen unless the Xbox Accessories app maps them to one of the standard buttons.
- **Two of the same joystick are told apart by USB port.** Plug each one back into the port it was in, or the steps for the two can swap.
- **No force feedback, rumble, or lights.** The steps only read controllers.

## Annotations

An annotation is a note on the canvas about the patch, such as which keyboard is which or what a split is for. Drag **Annotation** from the **Steps** tab onto the canvas, and type the text in the details panel on the right. The canvas shows it as you type. Press Enter to start a new line. Lines break only where you press Enter, so a long line stays on one line. An annotation can hold up to 1,000 characters.

The details panel also sets the font, its size, bold, italic, and underline, and the color. The font list has the fonts every Windows PC has. To list every font on your PC, turn on **Show all fonts for notes** in [Settings](#settings). If you share the patch, though, a PC without that font shows the annotation in the standard font.

An annotation has no **In** or **Out**, so nothing connects to it, and it doesn't change what routes. It isn't counted with the steps in the status bar, and **Auto arrange** leaves it where you put it. To change the text later, double-click the annotation, or right-click it and choose **Edit text**.

## Slowing messages down

A USB or network connection can carry MIDI many times faster than the 5-pin DIN cable most MIDI hardware was built around. Some devices can't keep up when a lot of data arrives at once. A synth taking a long SysEx dump, a device with a small buffer, or one with a slow processor can lose messages, play notes late, or stop responding.

Filters are often the first fix. Keeping out messages a device doesn't use, such as clock, active sensing, or aftertouch, leaves more room for the ones it needs. When that isn't enough, put a **Message throttler** step in front of the device and pick its speed:

- **Unlimited** sends messages as fast as they arrive.
- **MIDI 1.0 wire speed** is the speed of a 5-pin DIN MIDI cable, 31,250 bits a second. A new throttler starts here.
- **2×** to **32× MIDI 1.0 wire speed** are that many times faster. 32× is about a megabit a second.

Start with MIDI 1.0 wire speed for a device that was built for a DIN cable, and go faster if it copes. These are the same choices Network MIDI Setup offers for network MIDI devices.

Put the throttler last, right before the device, so its speed is spent only on the messages that actually go there. Speed is counted in the bytes the same messages would take on a MIDI 1.0 cable.

**A single note or knob turn is never held back.** After a quiet moment, a short burst goes out right away: 64 bytes at MIDI 1.0 wire speed, and twice that at twice the speed. Only what comes after that is spaced out. So playing a keyboard feels the same, while a 3,000-byte SysEx dump at MIDI 1.0 wire speed takes about a second, just as it would over a cable.

**Windows MIDI Patchbay holds the messages that are waiting** and sends them as fast as the speed allows. It never slows down the device or app that's sending to it. Select the throttler to see how many messages are waiting, under **Activity**. A throttler can hold minutes' worth of messages at MIDI 1.0 wire speed. If even more arrives, the newest messages are dropped, and **Activity** says how many.

**A throttler that falls behind thins out fast moves.** When more than about a tenth of a second of messages is waiting, it skips some of the steps in the middle of each control change, pressure or pitch bend move, so the device catches up. Where each move starts, every point where it turns around, and where it ends are always sent, and so is the value right before and after each note. Notes, program changes and SysEx are never skipped. **Activity** says how many in-between values were skipped. Short moves are always sent in full, so an endless knob that sends how far it turned, rather than where it is, keeps working in nearly every case. To be sure every message gets through, turn off **Skip intermediate values** for that throttler.

Everything connected into one throttler shares its speed. Connect everything that goes to a slow device through one throttler, and the device never gets more than that. Two throttlers in front of the same device each send at their own speed, so together they can send it twice as much. A patch from an earlier version gets a throttler for each connection that had a sending speed, so it works the way it did.

When the routing changes, such as when you edit a step or a connection, Windows MIDI Patchbay keeps its connections to devices open, but messages that are still waiting to be sent are dropped. Let a long transfer finish before you change things.

### Waiting for each send to complete

When an app sends MIDI, it can ask Windows to wait until the device's driver has taken each message before the app sends the next one. That keeps a fast app from piling messages up in front of a slow device. Older apps that use the Windows multimedia MIDI API (WinMM) always wait like this.

That waiting stops at a loopback, though. An app sending to a loopback only waits for the loopback, and Windows MIDI Patchbay then passes the messages on to the device as fast as they come. To put the waiting back, select **Patch** > **Wait for send complete**. Windows MIDI Patchbay then waits until the device's driver has taken each message before it sends the next one.

It applies to every connection in the patch, because it changes how Windows MIDI Patchbay connects to each device. Like a throttler, it never holds up the device or app that's sending to Windows MIDI Patchbay. The app holds the messages that are waiting, and **Activity** shows how many there are.

You can use both together. The throttler sets the most it sends in a second, and waiting makes sure the device has taken each message before the next one goes.

## Settings

All of Windows MIDI Patchbay's settings are in one window. To open it, do any of these:

- Select **Settings** (the gear) at the top of the main Windows MIDI Patchbay window.
- In a patch window, select **Edit** > **Settings**.
- Press **Ctrl+Comma**, or pick **Settings** in the command palette.

Only one Settings window opens at a time. Opening it again brings it to the front. It opens where you last left it, at the same size, along with any part of it you dragged into a window of its own. A change takes effect as soon as you make it, in every open window, and stays after you close the app. Use the search box to find a setting by name.

### General

**Startup** has the settings that keep your patches running. See [Routing only runs while Windows MIDI Patchbay is running](#routing-only-runs-while-patchbay-is-running).

- **Start with Windows** starts the app when you sign in to Windows. It's for your account only.
- **Start minimized** opens the main window minimized. It's handy with **Start with Windows**.
- **Start patches automatically** turns on the patches that were on when you last closed the app. Turn it off if you want nothing to route until you turn a patch on.
- **Run in notification area** keeps the app, and your routes, running after you close or minimize the main window.

**Editing** has the rest:

- **Feedback loop warnings** tells you when a patch could send messages back to where they came from. See [Loops](#loops).
- **Ask before removing from the canvas** asks before a step or an endpoint is removed from a patch. This is the only place to turn the question off.
- **Show all fonts for notes** lists every font on your PC when you style a note on the canvas. See [Annotations](#annotations).
- **AI assistant** shows the **Ask an AI assistant…** button.

### Appearance

- **Window** sets the theme (light, dark, or the one Windows uses), the window background, a custom window color, and whether the main window stays on top of other windows. These change every Windows MIDI Patchbay window, including Settings. The pin in a patch window's title bar changes **Always on top** too. **Steps pane** sets how a patch window shows the steps you can add: **Large icons**, **Small icons**, or **List**.
- **High-resolution values** sets how MIDI 2.0 values are shown. See [How values are shown](#how-values-are-shown).
- **Middle C** sets which octave number middle C has, so note names match your other apps.

### Keyboard shortcuts

**Keyboard** > **Keyboard shortcuts** lists every command in a patch window and its keys. To give a command new keys, select it, select **Add shortcut**, press the keys, then press Enter. Esc cancels. To take keys away, select the remove button next to them. If the keys are already used by another command, or Windows keeps them for itself, it tells you, so you can pick something else. **Reset** puts back the keys a new install uses.

Your keys are saved for your Windows account, and every open patch window picks them up right away.

### MCP clients

**Assistance** > **MCP clients** lets an AI app on your PC work with your patches, using the Model Context Protocol (MCP). It's off until you turn it on here.

When it's on, an app connects through **MidiAppMcpBridge.exe**, which installs next to Windows MIDI Patchbay. The page shows the command to put in the AI app's settings. The first time an app connects, Windows MIDI Patchbay asks whether to let it in. If the app is minimized or in the notification area, its window comes forward so you can see the question. You can clear one saved approval, or all of them, on the same page. Only apps running as you on this PC can connect.

An MCP client can do much less than you can:

- It can make a new, empty patch. A patch it makes doesn't route until you turn routing on.
- It can list your patches, and open one. Each patch has an id, which the app uses to say which patch a command is for, so one AI app can work on several patches. The ids change each time Windows MIDI Patchbay starts.
- A patch's commands only run while its window is open. A minimized window counts as open.
- It can read a summary of the patch: its name, how many endpoints, steps and links it has, and whether it's routing.
- It can only make changes you can undo: **Undo**, **Redo**, **Duplicate**, **Auto arrange** and **Wait for send complete**.
- **Assistance** > **MCP commands** has a switch for each command an MCP client may run. At first it can read the patch summary and make the changes above, but not move the view. Turn a switch off to stop it running that command, or turn on a view command such as **Zoom to fit** to let it.
- It can't delete patches, turn routing on or off, change your settings, or read or write files.
- It can't make a change while you're typing in a box or a dialog box is open in that patch window. It's told why, and it can try again.

If the patch is routing, a change it makes, including **Undo**, changes the routes right away, the same as when you make it yourself.

## Scripts

A script is a short piece of JavaScript that runs commands in a patch window for you. To run one, open the patch, select **Tools** > **Run script…**, paste the script into the box, and select **Run**. Only run scripts you trust.

A script can use these:

- `midi.list()` lists the commands it can run.
- `yield midi.run(id, args)` runs a command and gives back its result, such as `yield midi.run('view.zoomToFit')`. Put `yield` in front of each `midi.run`, or the script stops with an error.
- `midi.print(text)` writes a line in the **Script output** box.

A script can change the view and read the patch summary. It can only change the patch if you check **Let this script edit the patch** before you select **Run**, and then only with the same commands an MCP client gets. The box clears after each run, so you have to check it each time.

**Assistance** > **Script commands** has a switch for each command a script may run. They're all on at first. Turning one off stops every script from running it, even with **Let this script edit the patch** checked.

A script stops after 10 seconds, or after 32 commands. To stop it sooner, select **Stop script** in the script pane, or **Tools** > **Stop script**. It also stops if you close the patch window. Changes it already made stay in the patch, and you can undo them.

## Routing only runs while Windows MIDI Patchbay is running {#routing-only-runs-while-patchbay-is-running}

This is the important limitation. Windows MIDI Patchbay routes by receiving messages in its own process and sending them back out, so the routes exist only while the app is open. Two settings in [Settings](#settings), under **General** > **Startup**, deal with that:

- **Start with Windows** launches Windows MIDI Patchbay when you sign in.
- **Run in notification area** means closing or minimizing the main window puts Windows MIDI Patchbay in the notification area with the routes still up. Click the icon to bring the window back, or right-click it for the list of patches, to stop everything, or to exit properly.

Both are off unless you turn them on. Windows MIDI Patchbay doesn't put itself in the notification area uninvited.

Closing a patch's own window never stops it routing. Closing the main window with **Run in notification area** off closes Windows MIDI Patchbay, so it asks first when a patch is routing.

## Loopbacks

Because Windows MIDI Patchbay works inside its own process, it can only route *from* a message source *to* a message destination. It can't reach inside another app. A **loopback** is how you bridge that gap: it's a real MIDI endpoint on the PC that any app can open, so your DAW connects to the loopback and Windows MIDI Patchbay feeds the loopback.

**Create loopback** on the toolbar of a patch window, at the top of the **Endpoints** tab, or in the **Patch** menu, makes one without leaving the canvas, and drops it straight onto the patch. There are two kinds:

- A **MIDI 1.0 basic loopback** is one endpoint. Whatever goes into it comes back out to every app that has it open. It's the simplest choice for most apps.
- A **MIDI 2.0 loopback pair** is two endpoints, A and B. What goes into one comes out of the other. The patch gets A, so connect your app to B. Use a pair for a [MIDI-CI responder](#midi-ci-steps), so its answers reach the app and nothing comes back.

**Create loopback** uses the same Windows MIDI Services feature that [MIDI Loopback Setup]({{ site.baseurl }}/tools/midiloopbacksetup/) does, so a loopback made here is a normal endpoint that every app sees, and it can stick around after Windows MIDI Patchbay closes.

> **Tip:** Some apps remember a device by its name. To filter what one of those apps receives from a device without breaking that, give a loopback the device's name. First rename the device with **Customize** in [MIDI Settings]({{ site.baseurl }}/tools/settings/). Older apps see the device's MIDI 1.0 ports rather than the device itself, so rename those too, with **Edit port names**. New port names take effect when the MIDI service restarts. Then create a **MIDI 1.0 basic loopback** with the device's original name, connect the device's **Out** to the loopback's **In**, and put the filter steps you want between them. The app finds the loopback under the name it remembers, and gets only what your filters let through.
>
> This works best for a device the app only listens to. A basic loopback sends whatever it's given straight back out, so anything the app sends to that name comes back to the app instead of reaching the device.

## OSC connections

Open Sound Control (OSC) is a way for music apps and devices to send each other messages over a network. Apps like REAPER, TouchOSC, TouchDesigner, and Open Stage Control use it. An **OSC connection** lets a patch send and receive MIDI as OSC messages, so an app on a phone, a tablet, another computer, or this PC can play your synths, and your keyboards can play it.

For step-by-step setup with REAPER, TouchOSC, and other apps, see [Using OSC with Windows MIDI Patchbay]({{ site.baseurl }}/kb/using-osc-with-midi-patchbay/). This section explains each setting.

### Adding an OSC connection

To add one, open the **Endpoints** tab of a patch window and drag **OSC connection** onto the canvas, or click it. Pick a preset, the port to listen on, and where to send. **Browse network** fills in where to send for an app that announces itself, like TouchOSC. **Test note** sends middle C, so you can check the other app hears it before you finish. An OSC connection sits on the canvas like a device, with an **In** and an **Out**, and you connect to it the same way.

### Rows and formats

Each row of an OSC connection is an OSC address, like `/midi` or `/vkb_midi`, and acts like a MIDI group. Messages that arrive under that address come into the patch on that row's group, and messages connected into the row go out under its address. A connection can have up to 16 rows. **Add row** in the details panel, or right-click the connection and choose **Add row**.

There's no single standard for MIDI in OSC, so each row picks one of three ways to write it, or uses rules of its own. Presets set everything for the apps they're named after.

| Preset | What the messages look like | Use it with |
| --- | --- | --- |
| **REAPER virtual keyboard** | `/vkb_midi/0/note/60` with the velocity | REAPER, to play its virtual keyboard input |
| **Paths** | `/midi/1/note/60` with the velocity | Most apps you set up yourself, such as TouchOSC |
| **MIDI type tag** | `/midi` with one argument of OSC's own MIDI type | TouchDesigner and other apps that read OSC's MIDI type |
| **Open Stage Control** | `/note` with the channel, note, and velocity | Open Stage Control |
| **OSC_MIDI_OSC** | `/noteOn` with the note and velocity, and no channel | OSC_MIDI_OSC |
| **TouchOSC** | `/1/fader1` with a value from 0 to 1 | TouchOSC's own layouts, as they come |

The **Paths** format covers every MIDI 1.0 message: `note`, `noteoff`, `polyaftertouch`, `cc`, `program`, `channelpressure`, and `pitch` under each channel, and `sysex`, `clock`, `start`, `continue`, `stop`, `songposition`, `songselect`, `tunerequest`, `timecode`, `activesensing`, and `reset` under the row's address. Each row also says whether channels count from 1 or from 0, whether numbers go out as whole numbers, decimal numbers, or 0 to 1, how pitch bend is written, and how a note off is sent. Numbers that arrive are read however they come: whole numbers, decimals, and on and off (true and false) all work.

In the **MIDI type tag** format, each message also carries a port number. Ports count from 0, so the row on group 1 uses port 0, the row on group 2 uses port 1, and so on.

### Custom rules

Some apps send addresses of their own that aren't MIDI at all, like a TouchOSC fader at `/1/fader3` with a value from 0 to 1. A row with the **Custom rules** format has rules instead. Each rule turns one OSC address into one MIDI message: a control change, a note, a program change, pitch bend, or pressure, on the channel and number you pick. It works the other way too, so a MIDI message the patch sends moves the control on the app. Put a part in braces where the address has a number, like `/1/fader{n}`, and use it in the channel or number, like `{n}+70`. Then one rule covers a whole set of faders: fader 1 is controller 71, fader 2 is controller 72, and so on. Each rule also says which OSC values stand for the bottom and the top of the MIDI range, and whether it works both ways or one way only. **Argument** says which value to read when an OSC message that comes in has more than one. It doesn't apply to MIDI going out: each MIDI message becomes one OSC message with one value, sent by the first rule that fits it. A second rule for the same MIDI message never sends, and the details panel says so. The **TouchOSC** preset is a row with rules ready for TouchOSC's own layouts: faders `/1/fader1` to `/1/fader5` are controllers 71 to 75, toggles `/1/toggle1` to `/1/toggle4` are controllers 80 to 83, and push buttons play notes from middle C.

### Recently heard

Select an OSC connection to see the last 50 messages that arrived, newest first, and whether a row took each one. If you don't know what an app sends, this shows you. When an address looks like one of the formats, **Add a row for this** adds a row that takes it. When it doesn't, **Add a rule for this** adds a rule, with a guess at what it should be: a control with a number at the end, like `/1/fader3`, gets a rule for the whole set, `/1/fader{n}`. Buttons become notes, toggles and switches become on/off controllers, and anything else becomes a controller, on numbers no other rule uses. Change the rule in the details panel if the guess isn't what you want.

### MIDI 2.0

MIDI 2.0 messages go out as their MIDI 1.0 versions, the way the MIDI specification says to translate them. A few MIDI 2.0 messages, such as per-note controllers, have no MIDI 1.0 version, so they aren't sent. The details panel counts them. Coming in, a row can make MIDI 2.0: check **MIDI 2.0 messages** on the row. Then a value from 0 to 1, like a TouchOSC fader's, sets a controller with 32-bit precision instead of 128 steps, and a note's velocity with 16 bits. Whole numbers are scaled up the way the MIDI 2.0 specification says. Turn it on only when what the row connects to takes MIDI 2.0.

### UDP or TCP

Almost every OSC app uses UDP, where each message travels on its own. Some apps, like TouchOSC, can also use TCP, which never loses a message and keeps them in order, so it suits big SysEx. Under **Network**, pick **TCP client** to connect to the app at the address under **Sending**, or **TCP server** to let up to 8 apps connect to the port under **Receiving**. Messages go both ways on each connection. A connection that drops is made again every 2 seconds. Pick the **TCP framing** the other app uses: **SLIP (OSC 1.1)** for most apps, or **Size first (OSC 1.0)**.

### Finding apps on the network

**Browse network**, under where to send, lists the OSC apps that announce themselves on your network. Pick one to fill in its address and port. TouchOSC on a phone shows up as the phone's name and model, followed by `(TouchOSC)`, like `iPhone [iPhone] (TouchOSC)`. Set to connect over TCP, the list shows the apps that wait for TCP connections instead.

It works the other way too. Apps that look for OSC devices, like TouchOSC, list each OSC connection by its name and this PC's name, like `Patchbay OSC (STUDIO-PC)`. In TouchOSC, picking it fills in the address and port. That only happens while the connection listens on every network and Windows Firewall lets Windows MIDI Patchbay in, because before then no other device could reach it. Clear **Discoverable on network** to stop it.

Some apps and some networks don't pass these announcements along. When an app isn't listed, type its address and port.

### Windows Firewall

Windows Firewall keeps other devices out until it lets Windows MIDI Patchbay in. Until then, an OSC connection set to listen on every network hears apps on this PC only, so Windows never has to ask about it. Apps on this PC can always reach it, and sending works either way.

When that's holding a routing patch back, a bar at the top of the patch window says so, with the same choices as the Firewall page in [Network MIDI Setup]({{ site.baseurl }}/tools/midinetworksetup/). Pick the kinds of networks to allow, then select **Allow through Windows Firewall**. It asks for administrator permission and adds two rules for Windows MIDI Patchbay, one for UDP and one for TCP, so you won't be asked again if you switch a connection to TCP later. Within a few seconds, the bar goes away, the OSC connections listen on every network, and other apps can find them.

### Who can send to it

OSC has no passwords, so anyone who can reach this PC can send to the port. By default, an OSC connection only takes messages from the computer it sends to. **Accept from** can change that to anyone, or to a list of addresses. **Listen for** can keep it to apps on this PC only.

### Timing

Messages play when they arrive. OSC can also say when a message should play, and an OSC connection can follow that instead, if both computers' clocks are set to the same time, or keep the spacing between messages the sender gave them, which takes out the network's uneven timing. Messages a patch sends ahead of time, like those from the clock and LFO steps, are held until their time and then sent.

### Opening it from other apps

Check **Virtual MIDI device** on an OSC connection, and while its patch routes, apps on this PC like your DAW can open it by its name, without a [loopback](#loopbacks). What arrives over OSC goes to them, and what they send goes out over OSC. Each row shows as a block of its own, named for its address, on its group. The same connection keeps the same device from one day to the next, so your DAW remembers it. The device is only there while the patch routes.

## When a device isn't there

Gear gets unplugged. That's a normal state, not an error.

An endpoint that isn't connected right now is drawn with a dashed outline and a warning badge, its patch's tile says a device is missing, and the connections to it sit idle. Everything else in the patch keeps routing. The moment the device comes back, its connections start carrying messages again without you doing anything.

If the device came back with a different identity &mdash; a USB device with no serial number moved to another port, for example &mdash; Windows MIDI Patchbay notices a likely match and offers it. It never binds to a different device on its own.

Selecting an endpoint shows **Match by** in the details panel:

- **Device ID** is the default, and the safest.
- **USB model** matches the USB vendor and product ID, so it finds the same model in any port.
- **Name** is a last resort, because two identical devices look the same.

## Loops

Sending a device's output back to its own input, directly or the long way around, floods every device on the path within a second. Windows MIDI Patchbay walks the patch after every change and looks for that.

When the circle is certain &mdash; when every endpoint on it is a loopback, so it's known that what goes in comes back out &mdash; the connection that closes it is left in place but held muted, and the whole circle is drawn in red. The message names the hops in order so you can see which one to remove.

When the circle only closes *if* a piece of hardware echoes what it receives, which Windows MIDI Patchbay can't see from outside, it says so and mutes nothing.

Windows MIDI Patchbay only knows about the connections it routes itself. A DIN cable between two devices, or another routing app, can close a circle it can't see. That's why the status bar says "no loops detected" rather than "no loops".

Steps can't be connected in a circle at all. Windows MIDI Patchbay won't draw a connection that would close one, and a patch file that has one doesn't route until it's fixed.

## Testing a route

Right-click an endpoint, or select **Tools** > **Test an endpoint**, to open [MIDI Monitor]({{ site.baseurl }}/tools/midi2monitor/), the MIDI keyboard or [MIDI Explorer]({{ site.baseurl }}/tools/midiexplorer/) already pointed at that endpoint. Right-clicking one of its groups opens the same menu without selecting the endpoint, so the details panel stays as it was, and the menu leaves out copy, cut, duplicate and remove. Selecting a connection shows a running count of what it has forwarded, and selecting a step shows how much it let through and kept out. That's how you tell "nothing is arriving" apart from "arriving and going nowhere".

### Showing live routing

**Show live routing**, on the toolbar or in the **Tools** menu, lights up each connection and step as messages go through it, and then fades it out. Play a few notes on a keyboard and watch where they go. When a MIDI-CI responder answers, its dashed line back to the endpoint lights up too.

It only shows a patch that's routing, and it waits while a trace is on the canvas or the window is minimized. It's off each time you open a patch.

### Tracing messages

**Trace messages…**, in the **Tools** menu, shows where messages go in the patch, one step at a time, without sending anything to a device. It works on a patch that isn't routing, and on devices that aren't plugged in. The choices open in a small window of their own, where you last left it. They stay open while you work, so you can change a message and trace again without starting over.

1. Pick the endpoint the messages come in from, and the group.
2. Make a list of messages, in order, such as a note on and its note off. Pick the kind, the channel, and the numbers, then select **Add**. Check **MIDI 2.0** for a MIDI 2.0 device, or type the words in hex for any other message.
3. Select **Trace**. The patch shows the trace.

The canvas shows where the first message went. The connections and steps it went through are drawn in green, a step that kept it out has a red edge, and everything else fades. The bar at the top says which devices it reached, and what it looked like when it got there. **Next** and **Previous** step through the list, and **Change messages** opens the list again. Close the bar to put the canvas back. Any change to the patch puts the canvas back too.

The messages in a trace go through the patch one after another, the same way they would while it routes. A note off goes where its note on went, and memories start empty and carry from one message to the next. So to see how a footswitch changes where notes go, trace the footswitch message, then a note.

A trace doesn't run generators, and it doesn't wait for a message throttler. What comes after a throttler is shown at once.

### Watching a connection

Right-click a connection and select **Watch messages**, or select it and press **Ctrl+M**. A small window opens and lists every message that goes along that connection, as it goes. It shows the time, the message in hex with its name, its channel (1–16) for channel voice messages, and a description. Messages from **Trace messages…** show up there too, marked **Test**, so you can watch a test without a device plugged in.

In [Settings](#settings), **Appearance** > **High-resolution values** chooses how MIDI 2.0 velocity, pressure, controller, and pitch bend values appear, and how the number boxes in the steps show them.

- **0-100%** is the default. It shows a percentage.
- **0-127** shows the same value on the MIDI 1.0 scale.
- **Raw values** shows the exact whole number that was sent, such as 4,294,967,295 for a full 32-bit value. The digits are grouped the way your region groups them. It's the best choice when you're debugging.

For **0-100%** and **0-127**, a second choice sets the decimal places, from 0 to 4. The default is 2. MIDI 1.0 values are 7 bits, so they always show as whole numbers from 0 to 127 whatever you pick. Traffic windows, copied descriptions, traces, live value readouts, and the number boxes in the steps use this preference. Controller numbers, note numbers, relative controller changes, and note attributes keep their own units. Raw hex, routed messages, and saved patches do not change.

**Default for these MIDI apps** sets the shared choices for Windows MIDI Glass, Windows MIDI Patchbay, and Windows MIDI Monitor. Under **In this app**, choose **Use default** or pick a range and decimal places just for Patchbay. Changes apply here right away. Other open apps use a new shared default after you restart them.

Right-click a step or an endpoint and select **Watch output** to watch all of its connections out at once. That window has a **Destination** column, so you can tell where each message went.

- Open as many as you like. Each window has a number and a color, and its connection shows a dot with the same number. Click the dot to bring that window to the front.
- The windows stay on top of everything else, so they don't get lost behind the editor. Select the pin in a window's title bar to turn that off.
- **Pause** stops adding messages so you can read them, but keeps counting. **Clear** empties the list. **Clock** and **Active Sensing** messages are hidden until you turn them on, because they'd crowd out everything else.
- The count says how many messages went along the connection. If messages came faster than the window could keep up, some are dropped and counted. Routing never slows down for a window.
- A window keeps the last 5,000 messages. Right-click a message to copy it.
- Muting or removing the connection doesn't close its window, so you keep what it already showed. Undo brings the connection back, and the window picks up again.
- The windows close when you close the patch's editor window, and they aren't saved with the patch.

## App provenance

This app was coded by AI using GitHub Copilot, guided by Pete Brown.
