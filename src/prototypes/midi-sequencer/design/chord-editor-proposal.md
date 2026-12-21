# Chords window for Windows MIDI Sequencer: proposal (Key and chords, revision 3)

Status: built in December 2026 (steps 1 to 6 of section 12), with the differences listed in [What the build does differently](#what-the-build-does-differently). Mockups: [14-chord-editor.html](14-chord-editor.html), captured in [shots/14-chord-editor.png](shots/14-chord-editor.png). The first draft called the window "Chord editor", and the file names keep that name. This builds on [key-and-chords.md](key-and-chords.md) (revision 2), which is still the record for the row itself. Where the two disagree about picking a chord or a key, this one wins.

## Pete's decisions (December 19 2026)

1. **Theory terms by default, with a toggle for plain words.** Chord functions are called **Tonic**, **Predominant** and **Dominant**, and reasons use the words a music theory class uses: resolve, common tones, secondary dominant, modal mixture. Turning off **Theory terms** shows plain words instead: **Home**, **Away** and **Tension**, and reasons like "sets up G7". People who want to learn see the real names every time they pick a chord. People who don't can switch them off.
2. **Functions follow Open Music Theory.** Only I is the tonic (i in minor). IV and ii are strong predominants (iv and ii° in minor). iii and vi are weak predominants (III, VI and VII in minor). V and vii° are dominants. See [Introduction to Harmony, Cadences, and Phrase Endings](https://pressbooks.nebraska.edu/openmusictheory/chapter/intro-to-harmony/).
3. **Name.** The window is called **Chords**. Its views are **Map**, **Builder** and **Progressions**.
4. **New sequences show the Key and chords row**, in C major. A setting turns that off, and it's on by default (section 11).
5. **Pointing plays** is on by default and easy to turn off: the **On hover** toggle in the window's **Preview** box switches it (section 7).
6. **Undo** works like today: one step per pick.
7. **Several chords selected.** The window covers itself with "Multiple chords selected" and allows no editing. It never changes the selection (section 1).
8. **Shortcut.** Ctrl+K is reserved for opening the window. Whether it becomes the default, and what it does when the window is already open, is decided after trying it.
9. **The Bold row** is in the first version.
10. **Labels** stay as they are.

## What the build does differently

Found while building, and kept unless Pete decides otherwise.

**Sequencer**

- **Two windows, not one.** **Chords** and **Key** are separate panes. They open as tabs in one floating window called **Key and Chords**, and each can be closed, moved or docked on its own. The key on the chord card opens the **Key** tab.
- **Save chords as progression…** is on the row's right-click menu, so it works even when the Chords window is covered by **Multiple chords selected**.
- **Wording.** The type box says "Reads as Dm7, ii7", not "Reads as D minor 7". **Find key** is a button called **Find**. With **Theory terms** on, the star is labeled **Chromatic**. Slash chord numerals are written in full. Blues numerals are joined with spaces. Both Pop progressions are called **Pop**.
- **The Key window** offers **Add key change** under **More options** when the row has no key.
- **Progressions** play one chord a beat. **Suggest** sits beside **Fill**, not on its own.
- **Cards** have solid borders, not dashed. Colorful and Bold chords that land on a key chord's place have no star.
- **Shared code.** The pads, the type chips and the type box stay in the Sequencer. The suggestion rules, the wheel, the chord pictures and the function words are shared.

**Multitool**

- **Plays on.** **Chords and scales** and **Circle of fifths** pick the output device once, in a card at the top of the page, so their Play buttons have no drop-down. Every Play in the app uses the same device. A new Play stops the one before it, and pointing at a chord stops a Play.
- **Theory terms** is only on the **What comes next** card, not in Settings (Pete, December 19 2026).
- **Pointing plays** whenever a device is picked. There's no switch to turn it off.
- **What comes next** shows triads only.
- **Copy for MIDI Sequencer** is part of **Copy chords**: the text form already pastes onto the Key and chords row, and a test checks that every progression pastes back the same.
- The key card on **Circle of fifths** shows the key signature on a staff.

## The idea in one paragraph

Today, double-clicking a chord on the **Key and chords** row opens a pop-up with suggestion buttons, twelve root buttons, a type list with a **More** menu, a bass list and a progression list. It works, but it's a wall of buttons, it closes after each pick, and it doesn't play anything. The **Chords** window replaces it with a small window that floats over the song and stays open. It always shows the chord that's selected on the row, so clicking another chord shows that one. The top of the window is for speed: type a chord name, or press 1 to 7 for the seven chords of the key. Below that are three views. **Map** is a circle of fifths with the chords that could go here laid out from safe to bold, each with a reason. **Builder** builds any chord the app knows in a few steps: root, type and bass. **Progressions** shows well-known progressions as rows of colored blocks you can hear and drop in. Every chord plays when you point at it, so you can explore by ear. The circle, the theory rules and the chord pictures move into code shared with Windows MIDI Multitool, so the Multitool gets better too.

## The four goals, and what meets each one

| Goal | What meets it |
| --- | --- |
| Quick for people who know the chord they want | The type box (type "F#m7b5", press Enter). Keys 1 to 7 for the chords of the key. **Step entry** moves on to the next chord after each pick, so a whole progression can be typed without touching the row. **MIDI input** names a chord played on a keyboard. |
| Easy for people with little or no music theory | The seven chords of the key are always on screen, and every one of them sounds good. Each chord's function is shown with a shape, a color and a word: **Tonic**, **Predominant** or **Dominant**, with what it means in plain words wherever you point. Turning off **Theory terms** shows **Home**, **Away** and **Tension** instead. Each suggestion says why in two or three words ("resolves to C", or "pulls home" with theory terms off). A star means "notes from outside the key", never "wrong". |
| Learning along the way | Theory terms are on by default, so people see the real names (tonic, dominant, common tones, secondary dominant) next to chords they can hear. The line at the bottom of **Map** explains each one in a sentence. Roman numerals already show by default on the row. |
| Inviting for the curious | The wheel shows how far a chord is from the one before, so distance on screen means how big a change sounds. The **Colorful** and **Bold** rows suggest chords most theory books would call adventurous, with a reason for each. **Variations** offers richer versions of the same chord. **Builder** has all 37 chord types, a family at a time, with the ones that leave the key marked. |
| Hear it while exploring | Pointing at a chord, or moving to it with the keyboard, plays it softly. Pressing and holding sustains it. **In context** plays the chord before, the one under the pointer, and the chord after. Progressions play at the song's tempo. |

## What's kept from today

Nothing the current pickers do is lost. Each part moves to a place in the new window.

| Today | In the Chords window |
| --- | --- |
| **Next chord** buttons at the top of the pop-up | The **Expected** row in **Map**, and the numbers on the wheel |
| **More chords** (borrowed chords, V7 of V, sus4) | The **Colorful** row in **Map** |
| Twelve **Root** buttons | One octave of keys in **Builder**, with dots on the notes in the key |
| Eight **Type** buttons plus the **More** menu | Every type in **Builder**, a family at a time, no menu |
| The **Bass** list | **Bass** in **Builder**: the chord's own notes first, then **Other note** |
| **Progression**, the rate and **Fill** | The **Progressions** view, with the same 12 progressions, the same 3 rates and **Fill** |
| **Suggest** (fill the empty bars) | Still on the row's header. **Progressions** gets the same command beside **Fill**. |
| The key pop-up (**Root**, **Scale**, **Transpose chords**) | The key view of the same window (section 6) |
| **Find key** on a clip's right-click menu | Still there. The key view offers it too. |
| One undo step per change | The same |
| Roman numerals, **Note names**, the star on chords outside the key | The same rules and the same spelling everywhere in the window |

## Not a copy of anyone else's

The ideas Pete pointed to are the circle of fifths and "proximity", meaning how close one chord is to another. Here's how this design uses them in its own way:

- **No grid of chord pads tied to keyboard keys.** The pads are the seven chords of the song's key at the current chord, and they change when the key does.
- **No complexity slider.** Instead there are four named rows, from **Expected** to **Bold**, each with a reason for every chord. People learn why a chord works, not only that it does.
- **Functions, not just colors.** Tonic, Predominant and Dominant (or Home, Away and Tension with theory terms off) are shown with a shape and a word as well as a color, and the same marks appear on the pads, the wheel, the suggestions and the progressions.
- **The wheel is the Multitool's.** Windows MIDI Multitool already has a circle of fifths. The Chords window uses that same control, with a mode for chords, so both apps look and work the same.

## 1. The window

### Opening it

- Double-click a chord on the row.
- Double-click empty space on the chord band. That adds a chord there, as it does today, and opens the window on it.
- Click **+ Add chord** after the last chord. It opens the window with no chord selected, ready to try suggestions. The first pick adds a chord. Dragging from the block still selects chords.
- Right-click a chord and select **Edit chord**, or press Enter with a chord selected on the row.
- Select **View**, then **Chords**. Ctrl+K is reserved for this (decision 8).

### Where it goes

- It's a pane, like the Mixer and Effects, with its own name in the layout (for example `pane.chords`). It floats by default, so it can sit over the song while you work.
- The first time, it floats under the row if there's room. Otherwise it tries above the row or beside the chord before making the window shorter. After that it opens where you left it, at the size you left it.
- It can be docked at the side or the bottom, like any other pane. Some people will want it docked all the time.

### Following the row

- It always edits the selected chord. Click another chord on the row, or move with Left and Right on the row, and the window changes to that chord. Focus stays where it was, so the row keeps the keyboard.
- **‹** and **›** in the window go to the chord before and after. Alt+Left and Alt+Right do the same from anywhere in the window, including the type box. They're keys for this pane only, the way Alt+Left and Alt+Right nudge clips only in the track view.
- The chord card shows where you are: "3 of 8".
- **No chord selected.** The card's name says "(No chord)", and **Position** shows the bar right after the last chord. Picking a chord adds one there, so a pick adds to the song instead of replacing the chord at the playhead. With only a key change selected, it's added at the key change. A new chord never covers one before it: after a chord that ends partway through a bar, it starts there and runs to the bar line.
- **A key change selected.** The window shows the key view (section 6).
- **Several chords selected.** The window doesn't touch the selection. Instead, everything under its title bar is covered by a message: **Multiple chords selected**, "3 chords are selected on the Key and chords row. Select one chord to edit it here." Nothing under it can be picked, typed or played, so the window can't change chords by surprise. The title bar still works, so the window can be moved, docked or closed. The chords can still be moved, copied or deleted together on the row. Selecting one chord brings the window back. It works the same way when the window opens with several chords selected, and when a key change is selected along with chords. Screen readers announce the message once. (Comp 14d.)
- **While the song plays**, the window doesn't jump around. It stays on the selected chord. The chord that's playing gets a thin ring on the wheel and the pads, so you can see where the song is.

### Changes happen right away

- Every pick changes the song at once, with one undo step, the same way the pop-up does today (decision 6). There's no **OK** button.
- Hearing a chord never changes anything.
- Esc or × closes the window. Closing it stops any chord it's playing.

## 2. The top of the window

The top stays the same in every view. It's three boxes, each with one job, so a first look tells you what's what:

| Box | Holds | What it's for |
| --- | --- | --- |
| **Chord card** (full width) | **‹ ›** and "3 of 8", the name and numeral, four labeled fields, **…** | Which chord this is, and moving to another |
| **Entry** (left) | Type box, **MIDI input**, **Step entry**, and a line for what was read | Putting in a chord you already know |
| **Preview** (right) | **Play**, **On hover**, **In context**, and the output previews play on | Hearing chords |

Under them, the pads keep their own heading, with **Triads**, **Sevenths** and **Theory terms** on the right.

Nothing in the top moves when the chord changes. Each value has a fixed place with a label, so going from **C** to **F♯m7♭5/C♯** changes the words, not the layout. Long chord names get a smaller size to fit, and they never wrap or push the fields over. A field with nothing to show says "(None)".

### Chord card

- **‹ ›** and **3 of 8.** The chord before and after, and where this chord is on the row.
- **Name.** The chord's name, large (**Dm7**), with its numeral (**ii7**) under it.
- **Function.** The function badge (**◆ Predominant**, or **◆ Away** with **Theory terms** off).
- **Position.** Where it is and how long it lasts: **Bar 3 · 1 bar**.
- **Notes.** The notes in the chord: **D F A C**.
- **Key.** The key at this chord: **C major ▾**. Clicking it opens the key view (section 6).
- **More (…).** **Delete chord**, **Split chord**, and **Follow playback** (a toggle that lets the window move with the playhead, for people who want it). Follow playback is here because it decides which chord the card shows.

### Entry

- **Type box.** It reads any chord name the row reads, using the same shared parser as the chord clipboard: Dm7, F#m7b5, Bb/D, C6/9. "N.C." removes the chord and leaves the bar empty. Enter uses it. Typing a letter from A to G anywhere in the window, outside another text box, starts typing here.
- **The line under the box.** Says what was read ("Reads as D minor 7"). A typo says so and offers the nearest name. The line always has room saved for it, so the boxes don't jump when it appears.
- **MIDI input.** A toggle. When it's on, a chord played on a MIDI keyboard is named in the type box. If more than one name fits (C6 or Am7/C), each one is offered. Enter uses the first.
- **Step entry.** A toggle. When it's on, every pick moves on to the next chord, and adds one the same length if there isn't one. Type "C Enter Am Enter F Enter G Enter" and you have four bars.

### Preview

- **Play.** Plays the chord on the card. With **In context** on, it plays the chords around it too.
- **On hover.** A toggle for **Play chords on hover** (section 7). It's on by default (decision 5).
- **In context.** A toggle. When it's on, hearing a chord plays the chord before it, the chord itself and the chord after it, so you hear how it fits.
- **The line under the buttons** names the output previews play on ("Plays on General MIDI Synth"), so people know where the sound goes.
- **Smooth voice leading** sits beside the **Preview** heading (section 7).

### Chords in the key

- **Chords in C major.** The seven chords of the key at this chord, as large pads. Each has its numeral and its function. Keys 1 to 7 use them when the type box doesn't have focus. **Triads** and **Sevenths** switch all seven, and the suggestions follow. Pentatonic, blues and chromatic keys use the major or minor key they sound like, the way the shared chord code already does.
- **Theory terms.** A switch on the right of the pads' heading, past **Triads** and **Sevenths**, on by default. It switches every function name and reason in the window between theory terms and plain words (section 8). It's an app setting, remembered like **Roman numerals**, and it's also in Settings under **Editing and display**. It's a switch, not a button like the others, because it's a lasting setting rather than a way of working.

## 3. Map view

- **The wheel.** The circle of fifths, with major chords on the outside ring, minor in the middle ring and diminished on the inside ring. The key's own chords are the colored slice at the top, in their function colors. The chord being edited is filled in. Chords next to each other share the most notes, so a short step on the wheel sounds smooth and a long jump sounds bold.
- **Numbers and stars on the wheel.** Numbers mark the **Expected** chords in order. Stars mark the chords in the **Colorful** and **Bold** rows.
- **Using the wheel.** Point at a chord to hear it. Click it to use it. Left and Right go around the circle, and Up and Down move between the rings, the same keys as the Multitool's wheel today.
- **What could go here.** Beside the wheel, four rows of chords for the selected chord's place, from safe to adventurous. Like today's picker, they're based on the chord before it, so picking one replaces the selected chord. That's also what makes **Step entry** work: after each pick, the next place's suggestions follow from the chord just picked. The mockup edits Dm7 at bar 3, after Am, with G7 after it.
  - **Expected.** What usually follows the chord before, from today's rules. After Am in C major: Fmaj7, Dm7, G7, Cmaj7. Dm7, the chord being edited, is second, so it's already an expected choice and its card is outlined.
  - **Colorful.** Today's **More chords**: chords borrowed from C minor (Fm, B♭), the secondary dominant of the top suggestion (C7, which leads to F), and a sus4 (Gsus4).
  - **Bold.** New rules for bigger moves that still work. These also look at the chord after, so here they're ways into G7: A♭ borrowed from C minor, D7 (the secondary dominant of G), A♭7 (a tritone substitute for D7), and E♭ (a chromatic mediant).
  - **Variations.** The same chord, dressed differently: Dm9, Dm, Dsus2, Dm7/F, Dm7♭5. Useful when the chord is right but the color isn't.
- **Each card** shows the chord, its numeral, its function and a short reason. With theory terms on: "3 common tones", "ii–V into G7", "secondary dominant", "tritone substitute", "1st inversion". With them off: "shares 3 notes", "sets up G7", "leads to G7", "slides to G7", "F in the bass".
- **The line at the bottom** explains the chord under the pointer. It names the notes it shares with the previous chord and the function of the next chord, when there is one. For example, Fmaj7 shares A, C and E with Am. With theory terms on, they're called common tones and the G7 that follows in C major is the dominant. With them off, they're shared notes and G7 adds tension.

## 4. Builder view

For building any chord, step by step. It's four boxes in two columns, so each part has one job:

| Column | Box | What it's for |
| --- | --- | --- |
| Left: which chord | **1 Root**, then **2 Type** | Picking the chord's name |
| Right: how it sounds and how to play it | **3 Bass**, then **Notes** | Picking the lowest note, and seeing the notes |

The numbers show the order to work in. Every pick changes the chord right away, like everywhere else in the window, so the steps can be done in any order.

- **1 Root.** One octave of keys instead of twelve buttons. Dots mark the notes of the key, so it's easy to stay in the key, or to leave it on purpose. Black keys are spelled the way the key spells them, following **Note names** in Settings. A short line beside the keys says so.
- **2 Type.** All 37 types the app knows, one family at a time. A switch at the top of the box picks the family: **Triads**, **Sixths and added**, **Sevenths** or **Ninths and up**. These are the families the shared chord code already defines. The box opens on the family of the chord being edited. Looking at another family doesn't change anything until a chip is picked.
  - Inside a family, the types are in two groups. **In C major** comes first: the types whose notes all stay in the key. **★ Outside C major** comes next: the types with at least one note from outside it. A star doesn't mean wrong. These are the colorful ones.
  - The chips sit in a grid of four even columns, so they line up and are easy to scan. Each is written out with the root ("Dm7", not "m7"), so you read the chord you'll get.
  - Showing one family at a time takes the most chips on screen from 37 to 13 (**Sevenths**). It's one click to see another family, and there's still no menu to dig through.
- **3 Bass.** **(Root)** first, then the chord's own notes (3rd, 5th, 7th), which is what most slash chords use. Any other note is under **Other note**. The **Notes** picture under it changes to match.
- **Notes.** One picture at a time, picked with **Keys**, **Guitar** or **Ukulele** at the top of the box. The choice is remembered for the app.
  - The picture sits in a frame that's the same size for all three, so switching never moves anything else. The keyboard and the chord shapes are drawn about the same height.
  - The line under the picture names the notes, low to high, in words a player of that instrument uses. **Keys**: "Left hand D, right hand D F A C". **Guitar**: "Strings, low to high: × × D A C F". **Ukulele**: "Strings G C E A: A D F C".
  - The keyboard and chord-shape pictures are the Multitool's, moved into shared code.

## 5. Progressions view

- **What fits.** When the chords before this one start a progression the app knows, a banner says so: "C – Am – Dm7 so far fits Jazz turnaround. Next would be G7." **Use G7** puts it in.
- **Filters.** **All**, **Pop**, **Jazz**, **Blues**, **Minor**, **Classical** and **Saved**, the same groups as today's list.
- **Cards.** Each of the 12 progressions is drawn in the song's key, as a row of blocks in the function colors, with stars on chords from outside the key. The play button plays it at the song's tempo. Pointing at a card plays it once.
- **Fill.** Pick a card, pick the rate (**2 per bar**, **1 per bar** or **1 per 2 bars**) and select **Fill**. It writes the progression from the chord being edited, as one undo step. This is today's **Progression** list and **Fill**, made visual.
- **Suggest.** The same as the light bulb on the row: fill the empty bars after this chord.
- **Save chords as progression…** on the row saves a name and up to 32 chords relative to the key at the first selected chord. The root and any slash bass move together. The chord types stay the same. **Rate** sets the timing when you use **Fill**. The app keeps up to 32 progressions in its settings, not in the song. The **All** and **Saved** filters show those cards. Each card's **…** menu lets you remove it.

## 6. Key changes in the same window

- Select a key change on the row, and the window shows the key instead of a chord. This replaces today's key pop-up and its two lists.
- **The key card.** The same card as a chord's, with the key's name in place of the chord's: **C major**, "Key change" under it, then **Position** (**Bar 1 · to the end**, or to the next key change) and **Signature** (**No sharps or flats**). **…** holds **Delete key change**.
- **The wheel in Keys mode.** Major keys outside, minor keys inside, the way the Multitool's wheel works today. Click a key to use it.
- **Nearby keys.** One click to the relative key (A minor for C major), the parallel key (C minor), and the keys a fifth up and a fifth down. These are the usual places a song changes key.
- **Scale.** The 11 scales the generators already use.
- **Transpose chords.** The same toggle as today: the chords after this key change move into the new key.
- **Find key.** The likeliest keys for the notes in the song's clips, from the same code as **Find key** on a clip's menu. Nothing changes until one is picked.

## 7. Hearing chords

- **Where it plays.** On the same output **Play chords** uses: **Default output** in Settings, which is the General MIDI Synth until someone picks something else. It plays a little softer than the tracks, like **Play chords** does.
- **Pointing plays.** Pointing at a pad, a card, a chip or a slice of the wheel plays that chord after a short pause (about 150 ms), so sweeping the pointer across doesn't play everything on the way. Moving to a chord with the keyboard plays it too. It plays for about a second.
- **Pressing holds.** Pressing and holding sustains the chord until you let go. Space does the same from the keyboard.
- **One at a time.** A new chord stops the one before it first, so chords never pile up. Closing the window, or the app losing focus, stops whatever is playing.
- **In context** plays the chord before, the candidate and the chord after, each for one beat at the song's tempo.
- **Smooth voice leading** is off by default. When it's on, each progression or **In context** preview starts with the usual voicing. The upper notes of the next chord move as little as possible. The bass stays as written, even in a slash chord. This never changes the song.
- **Play chords on hover** is the **On hover** toggle in the window's **Preview** box, and it's on by default (decision 5). One click turns pointing-plays off for people who find it distracting, and another turns it back on. **Play** still plays the chord on the card either way. It's an app setting, like **Play chords**, and it's also in Settings under **Editing and display**.
- **While the song plays or records**, pointing doesn't play anything, so previews never clash with the song.

## 8. Functions, stars and accessibility

- **Functions.** Each chord's function is shown as a shape, a word and a color, never color alone. The shapes and colors stay the same whichever words are shown:

  | Shape | Theory terms (default) | Plain words | What it means |
  | --- | --- | --- | --- |
  | ● | **Tonic** | **Home** | Sounds settled, like the end of a song |
  | ◆ | **Predominant** | **Away** | Moves away from the tonic and sets up the dominant |
  | ▲ | **Dominant** | **Tension** | Builds tension that wants to resolve to the tonic |

- **Which chord gets which function**, by scale degree, following Open Music Theory. In C major, C is the tonic; Dm, Em, F and Am are predominants (Dm and F strong, Em and Am weak); G and B° are dominants. In A minor, Am is the tonic; B° and Dm are strong predominants; C, F and G are weak predominants; and Em is the dominant, along with the E and E7 that minor keys borrow (today's suggestions already offer E7). Modes and other scales use the same degrees. The explanation line says "weak predominant" where it matters, but the badge just says **Predominant**.
- **Chords from outside the key** get the function they do: borrowed iv, ♭VI, ♭VII and ♭III are predominants, and secondary dominants and tritone substitutes are dominants of the chord they lead to.
- **★ means outside the key.** The same star and warm color the row already uses. It's never an error. With **Theory terms** on it's labeled **Chromatic**, the theory word for a chord with notes from outside the key, and the explanation line calls a chord in the key **diatonic**. "Accidental" isn't used: that's the sign on a single note, not a word for a chord.
- **Theory terms off** changes the words only. The suggestions, their order and the colors are the same either way.
- **Screen readers.** Every pad, card, chip and wheel slice has a full name in whichever words are on: "G7, five seven, dominant, expected, third suggestion, extends the V7". When the window follows the row to another chord, it announces the new chord once.
- **Keyboard.** Everything can be done without a mouse. Tab goes through the chord card, the **Entry** box, the **Preview** box, the pads, the view names, then the view itself. Arrow keys move inside each group.
- **High contrast.** The color tints are dropped, and the shapes and words carry the meaning.
- **Text size.** The window grows with the text, and the rows of cards wrap instead of cutting off.

## 9. New theory rules

These are fixed rules, not AI, so the same chord always gets the same suggestions. All of them go in the shared code (section 10), with tests.

- **Functions.** Tonic, predominant (strong or weak) and dominant for every chord in every scale, by scale degree as in section 8, plus the function of each borrowed or leading chord. Today these are only implied by the order of the suggestion tables.
- **Reasons.** Each suggestion carries why it's there, as a code with two wordings: the theory term and the plain words. For example: common tones ("shares 3 notes"), ii–V ("sets up G7"), back to tonic ("back home"), resolves to C ("pulls home"), modal mixture ("borrowed"), secondary dominant ("leads to G7"), tritone substitute ("slides to G7"), chromatic mediant ("surprise"), retrogression ("steps back"), suspension ("holds back"), cadence ("ends the phrase").
- **Bold.** Chords from the parallel key beyond iv and ♭VII (♭III and ♭VI), chromatic mediants, and a secondary dominant or tritone substitute into the chord after this one (D7 or A♭7 into G7).
- **Variations.** For any chord: added notes and extensions of the same type, the sus versions, the other quality (Dm and D), and the chord over its own 3rd, 5th or 7th (its inversions).
- **What fits.** Which known progressions the chords so far are the start of, and what comes next in each.
- **Common tones.** Both tools use the same list of notes two chords have in common. The Map names them and the suggestion rules use the count.
- **Smooth voice leading.** Sequencer's previews and its **Voicing** step share the same code for choosing notes close to those in the previous chord.

## 10. Code shared with Windows MIDI Multitool

Both apps already share `ChordTheory` in `midi-app-shared`: the chord types, their families, chord naming, the chords in a key, and the MIDI 2.0 Set Chord Name message. This proposal moves more into that shared folder, so each piece is written once and both apps get it.

### Moves into shared code

| Piece | From | Becomes |
| --- | --- | --- |
| Suggestion rules and the 12 progressions | The Sequencer's `HarmonySuggest` | Shared `ChordSuggest`, no user interface, with the new rules from section 9. Its tests move with it. |
| Circle of fifths | The Multitool's `FifthsWheel` | Shared `ChordWheel`, with Keys mode (as today) and a new Chords mode, and colors each app supplies |
| Keyboard and chord-shape pictures | The Multitool's `ChordPictures` | Shared, so the Sequencer gets guitar and ukulele shapes |
| The seven pads, the type chips and the type box | New | Shared `ChordPads`, `ChordBuilder` and `ChordNameBox` |

Shared controls get their words from each app's own `Resources.resw`, the way shared code does today, so each app has its own copy of the strings. Every function name and reason has two strings, one for theory terms and one for plain words, and each app has its own **Theory terms** setting.

### What the Multitool gets

- **Circle of fifths** gets a **Keys** and **Chords** switch. Keys works as it does now.
- **What comes next.** Pick a chord and see the **Expected** and **Colorful** next chords with the same reasons and marks, played on the Multitool's own output. The Multitool has no song, so these are the chords that usually come after the one picked.
- **Theory terms**, the same toggle, so the Multitool can teach the same names.
- **Progressions.** Pick one, hear it, and copy it as text ("Am | F | C | G"), as MIDI 2.0 Set Chord Name messages, or **Copy for MIDI Sequencer**, which pastes straight onto the Key and chords row. The Sequencer's chord clipboard already reads both of those forms, so no new format is needed.

### What stays in the Sequencer

The window and pane, following the row, undo, **Step entry**, the preview playback, **MIDI input** (which reuses the code that already names chords played on the keyboard for **Chords from the keyboard**), and the key view's **Transpose chords** and **Find key**.

## 11. Key and chords shown in new sequences

- **The change.** **File**, then **New**, gives a sequence with the **Key and chords** row showing, in C major, the same as selecting **Sequence**, then **Key and chords** does today. Hiding it still works the same: **Sequence**, then **Key and chords**, or **Hide** on the row's menu.
- **A setting.** **Key and chords in new sequences**, in Settings under **Editing and display**, on by default (decision 4). Turned off, new sequences start without the row, as they do today. It changes only sequences made after it's set.
- **Only new sequences.** Opening a saved sequence or importing a MIDI file is unchanged. A file without a key still opens without the row.
- **What else changes because a new sequence has a key:**
  - The piano roll's **Scale highlight** setting is on by default, so new sequences shade the notes of C major. Today its button is grayed out until there's a key, so nothing is shaded.
  - **Scale snap** and **Follow key** become available. Scale snap stays off by default.
  - New generator and melodic pattern clips follow the song's key (revision 2, decision 2). In C major that sounds the same as today.
  - Saved and exported files carry the key: a C major key signature in MIDI files and MusicXML. C major is what readers assume anyway.
  - A hidden row still keeps its key, and that key is still used. This is how it works today too.
- **Why C major, not "(No key)"** (decision 4). The row can exist without a key, but then the chord pads, the numerals and every suggestion have nothing to work from, and the first thing a beginner sees is an empty window. C major is a real key, shown on the row where it's one double-click to change, and the key view's **Find key** helps people who don't know theirs.

## 12. Order of work

1. **Key and chords shown in new sequences** (section 11), and its setting. Small and separate, so it can go first.
2. **Shared theory.** Move `HarmonySuggest` to shared `ChordSuggest` with no change in behavior, and keep its tests passing. Then add functions, reasons in both wordings, and the Bold rules.
3. **The Chords pane** with the top of the window, **Theory terms**, **Builder** and the key view. It replaces the chord and key pop-ups. Hearing (pointing, pressing, **In context**).
4. **Map** with the shared `ChordWheel`, and the **Expected**, **Colorful**, **Bold** and **Variations** rows.
5. **Progressions** view: cards, **What fits**, **Fill** and **Suggest**. **Step entry** and **MIDI input**.
6. **Multitool:** the wheel's Chords mode, **What comes next**, **Theory terms**, and the **Progressions** card with copying.
7. **Sequencer follow-up:** first-open placement, named common tones, **Save chords as progression…** and **Smooth voice leading**.

No servicing gate is needed: both apps live under `src/in-box/user-tools/`.

## 13. Files to update when it's built

- [docs/tools/midisequencer/index.md](../../../../docs/tools/midisequencer/index.md): the **Key and chords** section, mainly **Help picking chords** and the sentence about new sequences.
- [docs/kb/midi-sequencer-key-and-chords-for-agents.md](../../../../docs/kb/midi-sequencer-key-and-chords-for-agents.md): only if what's saved in the file changes. Saved progressions are kept in the app's settings, so nothing here should change the file.
- [docs/tools/midimultitool/index.md](../../../../docs/tools/midimultitool/index.md), for the wheel's Chords mode and the new cards.
- [key-and-chords.md](key-and-chords.md): point sections 1, 2 and 9 at this proposal, and note that new sequences now show the row.
- Settings: the new app settings (**Theory terms**, **Play chords on hover**, **Key and chords in new sequences**) each need a row on the Settings page. `settings.set` only accepts settings that have one, and the settings catalog tests check that every setting has a row, in order.
- The Sequencer's shortcut list, once Ctrl+K is decided. A default key lives in four places that must change together: `AppCommand.cpp`, `SequencerShortcuts.cpp`, the docs page, and the key table in `AppCommandTests`. Until then, nothing else should take Ctrl+K.

## Still open

1. **Ctrl+K.** Reserved for opening the window (decision 8). To decide after trying it: whether it's the default, and whether pressing it with the window open moves focus to the window, back to the row, or closes it.
