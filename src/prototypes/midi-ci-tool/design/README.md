# MIDI-CI in MIDI Explorer: design proposal

Status: **first version built**, December 6, 2026. The screens are HTML mockups in this folder. Open `index.html` in a browser. The mockups still show the first proposal; where the build differs, [Decisions](#decisions) and the customer docs (`docs\tools\midiexplorer\index.md`) win.

This is for whoever decides whether to build it, and for whoever builds it. It assumes you know what MIDI-CI is and roughly how Discovery, Profiles and Property Exchange work. It doesn't explain the MIDI-CI spec itself (M2-101-UM, version 1.2.1 is the one used here).

## Decisions

These were settled after the first proposal.

- **The Scratch Pad is renamed Windows MIDI Explorer** (`midiexplorer.exe`, in `src\in-box\user-tools\midi-explorer`). The Scratch Pad is its **Messages** page, and **MIDI-CI** is the second page. Settings move over once from the old registry key. The old docs URL points to the new page.
- **The tab is called Fields**, not Readable.
- **API gaps stay a proposal.** The SDK isn't changed. The code that fills the gaps is in `midi-app-shared`, written as plain C++ in the shape the API would have, with the proposed API type named in each header, so it can move into the SDK later.
- **Extra catalog files** go in `Documents\MIDI-CI Catalogs`, named `*.midicatalog.json`. The format is in `docs\kb\midi-ci-catalog-format.md`.
- **Manufacturer names**: the app ships a snapshot of the MIDI Association's SysEx ID list (`MidiSysExIds.json`). `build\update-midi-sysex-ids.ps1` refreshes it before a release. **Refresh SysEx ID list** in Settings downloads the newest list only when the customer asks, so they choose when a firewall prompt appears. The MIDI Association may offer a lookup service later.
- **Model number 6** in `MidiDefs.h` (`MIDI_DEVICE_FAMILY_MODEL_NUMBER_MIDI_EXPLORER`).
- **Save for MIDI Patchbay**: a reply, such as a ProgramList, can be edited and saved as a MIDI Patchbay `.midici` file, with checks as you type.
- **Replies on the Messages page are on by default.**
- **Backlog for version 2**: building the Set a property body from the resource's schema (open question 5).
- **The catalog's key names follow the MIDI Association's UMP JSON work where it has one** (`title`, `description`, `mapList`), so the catalog could be offered to the MIDI Association as a starting point for a shared format.

## What customers asked for

People want to see how a device answers MIDI-CI without writing code. Specifically:

- Press a button to send a MIDI-CI message, filling in a few values when the message needs them.
- For every reply, see:
  - the MIDI-CI result in plain words, with every header field labeled,
  - the raw JSON, when there is any,
  - the raw SysEx.
- Cover every MIDI-CI message, profile and Property Exchange resource we already know about.
- Adding a new message or resource later shouldn't mean rewriting the app.

Two more requirements came with the request: use the Windows MIDI Services API wherever it can do the job, without changing it, and share the MIDI-CI code with the other tools where that makes sense.

## The short version

1. **Grow the MIDI Scratch Pad instead of making a new app.** It gets a second page, **MIDI-CI**, and the existing **Messages** page gets a **Replies** pane so you can finally see what a device sends back.
2. **Describe MIDI-CI in a data file, the MIDI-CI catalog.** Every message, field, named value, profile and Property Exchange resource the app understands lives there. The request forms, the Fields view and the JSON field names are all generated from it. A new message is a catalog edit, not a code change.
3. **Use the API for everything it already does**: building messages, owning this app's MUID, answering Discovery, reading MIDI-CI messages, and parsing the known Property Exchange resources. The catalog only adds what the API doesn't expose, mainly where each field sits in the bytes.
4. **Put the new MIDI-CI code in `midi-app-shared`**, so MIDI Monitor, MIDI Patchbay and the console can describe MIDI-CI the same way later.

## Why the Scratch Pad

I looked at a separate app (call it "MIDI-CI Explorer") and at the Scratch Pad. I recommend the Scratch Pad, for four reasons:

- **It already does half the job.** It picks a device and a group, sends hand-made messages, and refuses to send something malformed. A MIDI-CI tool needs all of that.
- **It's missing the other half for its own sake.** Today it can't show a reply. Its own documentation suggests sending an Identity Request, and then you need MIDI Monitor to see the answer. A Replies pane fixes that for every message, not only MIDI-CI.
- **Hand-made bytes are part of MIDI-CI testing.** Device makers need to send a broken request on purpose (wrong length, old message format, chunk out of order) and watch what the device does. With both pages in one app, the MIDI-CI form can hand its bytes to the hex editor (page 2, "Edit on the Messages page"), and anything sent from the hex editor shows up in the MIDI-CI conversation.
- **One less app in the Start menu.** We already ship a lot of tools.

The case for a separate app is that the MIDI-CI page is much bigger than the rest of the Scratch Pad, and someone who only wants to type `90 3C 40` doesn't need it. The page switch keeps it out of their way, and the Messages page doesn't change unless you turn on Replies. Because all the MIDI-CI code goes in `midi-app-shared` and the page is its own set of files, moving it into its own app later would be cheap if we change our minds.

## The screens

| Page | What it shows |
| --- | --- |
| [1. The MIDI-CI page](1-ci-page.html) | The whole page after Discovery: devices, requests, the conversation, and one reply on the Fields tab. |
| [2. Filling out a request](2-request-form.html) | A Get request form built from the catalog, with the device's own resource list and the exact bytes before sending. |
| [3. Fields and JSON](3-reply-fields-and-json.html) | A Property Exchange reply in plain words and as JSON, and the whole message as JSON for bug reports. |
| [4. SysEx and UMP](4-sysex-and-ump.html) | The same bytes colored by field, and the UMP packets as they arrived. |
| [5. Profiles, and a NAK](5-profiles-and-nak.html) | Profile lists by name, and a NAK that leads with the device's own explanation. |
| [6. Replies on the Messages page](6-messages-page-replies.html) | The existing page, plus a Replies pane and a MIDI-CI section in Insert. |
| [7. The catalog](7-catalog-and-unknown-messages.html) | A message the catalog doesn't know, a catalog entry, and extra catalog files for device makers. |

The example device on most pages is the in-box Windows MIDI Sound Module, because it answers Discovery and Property Exchange and anyone can test against it. Contoso Expressive Keys is made up, to show Profiles. Every byte on pages 1 to 4 was computed from the MIDI-CI spec's layouts, not typed by hand. Values a device picks for itself, such as MUIDs and the software revision, are made up.

## How it fits together

```mermaid
flowchart TB
    subgraph app["MIDI Scratch Pad"]
        msg["Messages page<br>(hex editor, Insert, Replies)"]
        ci["MIDI-CI page<br>(devices, requests, conversation, inspector)"]
    end
    subgraph shared["midi-app-shared (new pieces in bold)"]
        presence["MidiCiPresence<br>(exists: MUID, answers Discovery)"]
        catalog["<b>MidiCiCatalog</b><br>loads and checks catalog files"]
        codec["<b>MidiCiFieldCodec</b><br>bytes to labeled fields and back"]
        sysex["<b>SysEx7Assembler</b><br>joins UMP packets per group"]
        convo["<b>MidiCiConversation</b><br>pairs replies with requests"]
        describer["UmpDescriber<br>(exists)"]
    end
    subgraph sdk["Windows MIDI Services API (unchanged)"]
        builder["MidiCapabilityInquiryMessageBuilder"]
        message["MidiCapabilityInquiryMessage"]
        session["MidiCapabilityInquirySession"]
        resources["MidiDeviceInfo, MidiResourceList,<br>MidiChannelList, MidiProgramList, MidiProfileId"]
        conn["MidiEndpointConnection"]
    end
    file[("midi-ci-catalog.json<br>+ extra catalog files")]
    msg --> sysex
    msg --> describer
    msg --> codec
    ci --> convo
    ci --> codec
    ci --> presence
    convo --> sysex
    convo --> codec
    codec --> catalog
    catalog --> file
    codec --> message
    ci --> builder
    ci --> resources
    presence --> session
    sysex --> conn
    ci --> conn
```

### What the API already does, and where the app uses it

| The app needs to | It uses |
| --- | --- |
| Pick a device and group, and open it | What the Scratch Pad does today (`MidiSession`, `MidiEndpointConnection`) |
| Own a MUID, keep it for as long as the app is open, withdraw it on exit, and answer other devices' Discovery | `midiapp::MidiCiPresence` from `midi-app-shared`, which owns a `MidiCapabilityInquirySession` |
| Build the bytes for a known message | `MidiCapabilityInquiryMessageBuilder` (23 builders, Discovery through Profile Specific Data) |
| Build bytes for a message the builder has no method for (Process Inquiry, a custom message) | The catalog encodes the payload, then `MidiCapabilityInquiryMessageBuilder.BuildFromSystemExclusiveData` turns it into UMP |
| Decide whether a SysEx is MIDI-CI, and read the strong fields | `MidiCapabilityInquiryMessage.IsCapabilityInquiryData`, `FromSystemExclusiveData`, `IsValid` and its properties |
| Read a Property Exchange header | `MidiCapabilityInquiryMessage.Header` and `HeaderText` |
| Show DeviceInfo, ResourceList, ChannelList and ProgramList | `MidiDeviceInfo.FromJson`, `MidiResourceList.FromJson`, `MidiChannelList.FromJson`, `MidiProgramList.FromJson` |
| Name profiles and tell standard from manufacturer profiles | `MidiProfileId` (`IsStandardDefined`, `ProfileBank`, `ProfileNumber`) |
| Know a device's MIDI-CI version, categories and largest SysEx | The reply to Discovery, read by `MidiCapabilityInquiryMessage` and the catalog. The session's `MidiCapabilityInquiryResponder` has the same values for devices it found. |

**The app sends every request itself.** It builds the message, shows the bytes, sends exactly those bytes, and tracks the transaction. It does not call the session's `GetPropertyDataAsync` and friends, because those choose their own request IDs, join chunks out of sight and return only the result. That's what an ordinary app wants, and the opposite of what a diagnostic tool wants. The session is still there, owning the MUID and answering Discovery, and the app never sends a Property Exchange request through it, so the two can't hand out the same request ID.

### What the app adds, and why

- **Where each field is.** `MidiCapabilityInquiryMessage` gives values, not positions. Lighting up a field's bytes (page 4), labeling every header field (page 1) and showing a field that's missing because of an older message format all need the layout. The catalog has it.
- **Messages the API has no strong type for.** Process Inquiry (0x40 to 0x44) has message types in `MidiCapabilityInquiryMessageType` but no builder methods or properties, and the reply to Discovery's identity, category and size fields are only on `MidiCapabilityInquiryResponder`, not on the message. The catalog covers both. Anything newer than the catalog still shows its shared header and bytes (page 7).
- **Its own SysEx joining.** To show the UMP packets as they arrived and to report packet problems (page 4), the app joins SysEx7 packets per group itself instead of relying on anything that hides them.
- **Pairing replies with requests**, including replies that never come.

### API gaps to file as issues

None of these block the design. Each is something an app other than this one would want too, so they're worth filing for a later SDK version (it needs a new interface and contract version, since the SDK is locked for this release):

1. Builders and message properties for Process Inquiry (0x40 to 0x44).
2. The reply to Discovery's identity, categories, largest SysEx, output path and function block on `MidiCapabilityInquiryMessage`, not only on `MidiCapabilityInquiryResponder`.
3. Field positions (offset and length) on `MidiCapabilityInquiryMessage`, so a tool doesn't need its own layout tables.
4. Typed Property Exchange resources for the newer resource specs (Mode, Local On, External Sync, controller resources, State), alongside the four that exist.

## The MIDI-CI catalog

This is what makes "add a message without rewriting the app" true. [catalog-example.json](catalog-example.json) shows the format with a few real entries.

**What's in it**

- `messages`: one entry per Sub-ID #2. Its name, category, which Device IDs it may use, whether it may be broadcast, which messages it answers or expects back, how a reply is matched to it, which builder in the API makes it (if any), the follow-up requests to offer on its reply, and its fields in order.
- `valueSets`: named values that fields point at, such as Device IDs, the category bits, and NAK status codes with their ranges.
- `resources`: Property Exchange resources that get a friendly view. Each says whether it shows as a list of properties or a table, which JSON paths to show under which labels, which API type parses it (if any), and checks to run, such as "DeviceInfo matches the reply to Discovery".
- `profiles`: profile names by bank and number, and the spec each comes from.

**Fields are built from a short list of building blocks.** These are the only part that's code: `uint7`, `uint14`, `uint28` (7 bits per byte, lowest first), `muid`, `manufacturerId`, `profileId`, `bytes` (fixed length, a length from another field, or the rest), `text`, `json`, `propertyBody` (decodes `Mcoded7` and the other Property Exchange encodings), `flags7`, `messageRef`, and `list` (a count from another field, of any building block). A field can say `sinceVersion`, so one entry covers every message format and shows "Not sent. Added in message format 2." for the parts an older device leaves out. A field can also say `default`, which may be a value or one of a few names the app fills in, like `$app.muid`, `$device.muid` and `$session.nextRequestId`.

**Adding something new** goes like this:

| To add | You change |
| --- | --- |
| A new message, or new fields on an existing message in a new MIDI-CI version | The catalog |
| A new NAK or ACK status code, Device ID meaning or category bit | The catalog |
| A new profile | The catalog |
| A new Property Exchange resource with a friendly view | The catalog. If it later gets a typed class in the API, add its `sdkType` |
| A new way of putting a number or text into bytes | Code: one new building block in `MidiCiFieldCodec`, with tests |

**Labels are translated; field IDs aren't.** Each entry has an `id` that never changes (it's what the saved-conversation JSON uses), a plain English `name`, and a `nameResource` key. The built-in catalog's names come from the app's `.resw`, like every other string the app shows, so they're translated with the app. An extra catalog file from a device maker uses its plain `name`.

**Extra catalog files** (page 7) are for device makers. Drop a `.midicatalog.json` file into a folder and the app adds what it describes: their own resources, profiles, status codes, even a message of their own. Every problem is reported in Settings with its line number, and a bad file never stops the app. Unknown keys are reported rather than ignored, because a misspelled key that does nothing is the hardest mistake to find. The built-in catalog wins when both describe the same thing.

**The built-in catalog ships inside the app** as a resource, versioned with the app. Updates come with app updates. The app never downloads anything.

## Matching replies to requests

- Property Exchange: same MUID pair and request ID. Chunks are collected under the request and joined, and the conversation shows one reply row with "9 chunks".
- Everything else: same MUID pair and the message type the catalog says answers it. Profile replies also match on Device ID.
- ACK and NAK: the original Sub-ID #2 they carry. A version 1 NAK doesn't carry it, so it's matched to the most recent open request to that device, and the row says it was a guess.
- A request with no reply says *Waiting*, then *No reply* after the timeout (3 seconds by default, in Settings).
- A message nobody asked for gets an orange marker. A profile report that arrives right after a profile request is shown under that request, labeled as a report.

## Being a good MIDI-CI citizen

The app is a diagnostic tool, so it lets you send things a normal app shouldn't. It still behaves well by default:

- **One MUID for as long as the app is open**, owned by `MidiCiPresence`, withdrawn with Invalidate MUID when the app closes or the device changes. A **New MUID** command lets you test how a device handles one disappearing.
- **It answers Discovery**, as the spec requires of every MIDI-CI device. The Windows MIDI Services apps each have their own model number in `MidiDefs.h`; MIDI Explorer uses 6 (adding a new `#define` there needs no servicing gate).
- **It writes to each device in that device's own message format** by default (page 2), because a version 1 device may drop a longer version 2 message. You can choose another format on purpose.
- **It honors the device's limits** by default: its largest SysEx size, and how many Property Exchange requests it accepts at once. Going over either needs the custom message or the hex editor, and the conversation marks the request as over the limit.
- **Broadcast only where the spec allows it**, and the request form only offers *Everyone* for those messages.
- **Requests that change the device** (Set a property, Turn a profile on or off) are marked on the request list. No confirmation dialog; this is a tool for people who mean it.

## Saving a conversation

**Save conversation** writes one JSON file: the app and catalog versions, the device and group, every message in order with its direction, timestamp, the request it answers, every field (ID, bytes and value), the Property Exchange header and body, the SysEx and the UMP words (page 3 shows one entry). Field IDs come from the catalog and are stable, so a device maker can read a customer's file with a text editor. The app can open a saved conversation to read it again, but not to resend it, at least in the first version.

## Sharing with the other tools

| Tool | What it could share | When |
| --- | --- | --- |
| MIDI Monitor | Show a MIDI-CI SysEx as "MIDI-CI: Reply to Discovery from 0x05D21E74" instead of raw SysEx, with the same Fields tab in its details pane | After MIDI Explorer ships |
| MIDI Patchbay | Replace its own MIDI-CI message names (`DescribeCiMessage` in `MessageText`) with the catalog | When someone next touches that code |
| midi console | `midi endpoint ci send discovery` and friends, with `--json` output from the same codec | Optional, later |
| MIDI Keyboard, MIDI Sequencer | Already share `MidiCiPresence` and `MidiCiProgramListQuery`; nothing changes | |

## Not in this design

- **Acting as a MIDI-CI device.** MIDI Patchbay already answers MIDI-CI for a device with its `.midici` files. This tool asks; it doesn't pretend to be a device.
- **Automatic conformance testing.** A "run every check" button is a natural next step once the catalog exists, but it's a separate design.
- **Resending a saved conversation.**
- **MIDI 1.0 bytestream anywhere in the MIDI-CI code.** Everything is UMP, as in the API. MIDI 1.0 devices still work, because the service turns their SysEx into UMP.

## Building it

Each step is useful on its own and can ship by itself.

1. **Replies on the Messages page.** `SysEx7Assembler` in `midi-app-shared`, the Replies pane, `UmpDescriber` for the descriptions. No MIDI-CI yet.
2. **The catalog and codec**, as plain C++ with no XAML so the unit tests compile them as shipped. The full built-in catalog for every message in `MidiCapabilityInquiryMessageType`, with tests that decode real captured messages, and a test that encodes every catalog message and checks the result against the API's builder where one exists.
3. **The MIDI-CI page, read-only:** Discover, the conversation and the inspector with all four tabs.
4. **Request forms** generated from the catalog, the hex preview and "Edit on the Messages page".
5. **Profiles and Process Inquiry views, saving conversations, extra catalog files.**
6. **MIDI Monitor** uses the same decoder.

Following the repository's habits: the MIDI-CI page lives in its own files (`CiPage*.cpp`, `MainWindowExplorer.cpp`), not in the already large `MainWindow.xaml.cpp`; every string the app shows is in `Strings\en-US\Resources.resw`; and nothing under `src\in-box\user-tools` needs a servicing gate.

**Testing.** Offline unit tests for the codec and catalog (every building block, version-dependent fields, truncated messages, bad JSON, unknown messages). Live tests against the Windows MIDI Sound Module, which answers Discovery, the endpoint inquiry, Process Inquiry and Property Exchange. Profiles need a device that offers them, so that part needs real hardware or a MIDI Patchbay `.midici` responder. A short accessibility pass on the inspector tabs and the generated forms, since those are new kinds of controls for these tools.

## Open questions (all answered, see Decisions)

1. **Scratch Pad or a separate app?** I recommend the Scratch Pad (see above). The code is laid out so either works.
2. **Where do extra catalog files live?** I'd use a `MIDI-CI Catalogs` folder under the user's Documents, so a device maker can find it. Per user, not per machine.
3. **Manufacturer names.** Showing "Microsoft" for `00 00 41` needs a table of SysEx IDs. The MIDI Association publishes the list; is it OK to ship a copy, and who keeps it current? Without it, the app shows the bytes and names only the manufacturers in the catalog.
4. **The Scratch Pad's model number.** The next free one in `MidiDefs.h` is 6.
5. **Request forms for Set a property.** For a resource with a known schema, the form could build the body JSON for you. I left that out of the first version: the body is a JSON editor, prefilled with the current value from a Get.
