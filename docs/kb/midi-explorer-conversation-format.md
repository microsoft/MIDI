---
layout: kb
title: The MIDI Explorer conversation file
audience: developers
description: What's in the JSON file Windows MIDI Explorer saves from its MIDI-CI page, and in the "whole message" JSON it shows, so device makers and support staff can read a customer's file.
categories:
  - Developer Guidance
---

The MIDI-CI page in [Windows MIDI Explorer]({{ site.baseurl }}/tools/midiexplorer/) can save everything on it to a JSON file with **Save conversation**. The **JSON** tab shows the same thing for one message, under **The whole message**. **Open** reads a saved file back in. This article explains what's in that JSON, so you can read a file a customer sends you, or write a tool that reads it.

The file is plain text. Any text editor can open it.

## Three kinds of JSON on the page

The **JSON** tab can show three blocks. Only one of them is MIDI Explorer's own format.

| Block | What it is |
|---|---|
| **Header** | The Property Exchange header exactly as the device sent it. Its keys, such as `resource`, `status` and `totalCount`, come from the MIDI Association's Property Exchange specification, not from MIDI Explorer. |
| **Body** | The Property Exchange body as the device sent it, put back together from all its chunks and decoded from Mcoded7, or from zlib and Mcoded7, if the device used them. For a standard resource such as ProgramList, its layout is the MIDI Association's schema for that resource. |
| **The whole message** | MIDI Explorer's description of one MIDI-CI message: every field, its bytes and what they mean. This is the format this article describes. |

**Formatted** spreads JSON over several lines so it's easy to read. **As sent** shows the header and body exactly as the device wrote them, spacing and all, which matters when a device sends JSON that isn't valid.

## The saved file

```json
{
  "$comment": "A MIDI-CI conversation saved by Windows MIDI Explorer. ...",
  "conversationFormat": 1,
  "savedAt": "2026-12-06T22:14:03Z",
  "startedAt": "2026-12-06T22:11:40.518Z",
  "catalogVersion": "1.0",
  "catalogDescribes": "MIDI-CI 1.2.1",
  "endpoint": "Windows MIDI Sound Module",
  "group": 1,
  "thisAppMuid": "0x0A3B5C1D",
  "timestampFrequency": 10000000,
  "rows": [ ... ]
}
```

| Key | What it is |
|---|---|
| `conversationFormat` | The version of this format. It's `1`. A future version may add keys; a reader should ignore keys it doesn't know. |
| `savedAt` | When the file was saved, in UTC. |
| `startedAt` | When the first message went out or came in, in UTC, to the millisecond. Files saved before this was added don't have it. |
| `catalogVersion`, `catalogDescribes` | Which built-in [MIDI-CI catalog]({{ site.baseurl }}/kb/midi-ci-catalog-format/) read the messages, and which MIDI-CI specification it follows. Field names come from the catalog. |
| `endpoint` | The MIDI device the conversation was with, as Windows names it. |
| `group` | The group the messages traveled on, counted from 1. |
| `thisAppMuid` | MIDI Explorer's own MUID in this conversation, so you can tell its messages from the device's. |
| `timestampFrequency` | How many timestamp ticks there are in a second. Divide a difference between two `timestamp` values by this to get seconds. |
| `rows` | The rows of the conversation, in order. |

The order of keys inside an object isn't fixed. Read them by name.

## Rows

A row is one line of the **Conversation** list: a request, a reply, a report from the device, or a message nobody asked for. A reply in chunks is one row with several messages.

| Key | What it is |
|---|---|
| `row` | The row's number, counted from 1, as the list shows it. |
| `title` | The row's name, such as `Reply: ProgramList`. |
| `kind` | `request`, `reply`, `report` (a device reporting a change on its own) or `unasked` (a message that doesn't answer anything this app sent). |
| `state` | `waiting`, `answered`, `noReply`, `incomplete` (a reply missing some of its chunks) or `done`. |
| `answers` | For a reply, the `row` of the request it answers. |
| `pairingGuessed` | `true` when the reply doesn't say what it answers, as with a format 1 NAK, so the pairing is a best guess. |
| `messages` | Every MIDI-CI message in the row, each in the format below. |
| `header`, `body` | For a Property Exchange row: the header, and the body joined from all chunks. A body that isn't valid JSON is in `bodyText` instead, as text. |

## Messages

Each message, in a row's `messages` and under **The whole message** on the JSON tab, looks like this:

```json
{
  "direction": "received",
  "group": 1,
  "timestamp": 1622729651419,
  "messageType": { "subId2": "0x71", "id": "DiscoveryReply" },
  "answers": 1,
  "fields": [
    { "field": "universalSysEx", "offset": 1, "bytes": "7E", "value": 126, "meaning": "Non-real time" },
    { "field": "sourceMuid", "offset": 6, "bytes": "6C 39 57 2A", "value": 89513196, "meaning": "Windows MIDI Sound Module" },
    { "field": "maxSysExSize", "offset": 26, "bytes": "00 08 00 00", "value": 1024 },
    { "field": "functionBlock", "offset": 31, "bytes": "00", "value": 0, "meaning": "Block 1" }
  ],
  "sysex": "F0 7E 7F 0D 71 02 ... F7",
  "ump": [ "30167E7F 0D71026C", "..." ]
}
```

| Key | What it is |
|---|---|
| `direction` | `sent` by this app, or `received` from the device. |
| `group` | The group, counted from 1. |
| `timestamp` | When the message went out or came in, as a Windows MIDI Services timestamp. See `timestampFrequency`. |
| `messageType` | `subId2` is the MIDI-CI message's Sub-ID #2 in hex. `id` is the catalog's name for the message, or empty when the catalog doesn't know it. |
| `answers` | The `row` of the request this message answers, when it answers one. |
| `fields` | Every field, in the order it's sent. See the next table. |
| `sysex` | The whole message as hex bytes, from F0 to F7. |
| `ump` | The Universal MIDI Packets it traveled in, one per entry, as two 32-bit words in hex. |

A field:

| Key | What it is |
|---|---|
| `field` | The field's `id` from the catalog, such as `sourceMuid`. These names don't change between releases, so a tool can rely on them. |
| `offset` | Where the field starts, counting F0 as byte 0. |
| `bytes` | The field's bytes, in hex. |
| `value` | The field as a number, for a field that is one. Multi-byte numbers are already put together from their 7-bit bytes. |
| `text` | The field as text, for text and JSON fields. |
| `meaning` | What the value means in words, when the catalog or the manufacturer list knows: a manufacturer's name, a status, the device a MUID belongs to. |
| `items` | For a list, such as the profiles in a profile reply, each item as a field of its own. Also for each bit that's set in a bitmap, and for the fields of profile details the catalog knows how to read. |
| `present` | `false` for a field this message doesn't have, because its message format is older than the one that added the field. |

A message the catalog doesn't know still has every field that every MIDI-CI message shares: Universal SysEx, Device ID, Sub-ID #1, Sub-ID #2, the message format and both MUIDs. The rest is in `sysex`.

## Opening a file

**Open** reads back only five keys from each message: `direction`, `group`, `timestamp`, `ump` and `sysex`. It uses the `ump` packets when they're there, so a problem with the packets shows again, and `sysex` when they aren't. Everything else, such as the fields, rows and replies, is worked out again with the catalog the app has now. So a file written by another tool, or changed by hand, opens as long as those keys are right. `thisAppMuid` tells the app which messages were its own, and `startedAt` or `savedAt` sets the times shown.

## Other files MIDI Explorer saves

- **Save .syx** on the **SysEx** tab writes one message's raw bytes, F0 to F7, as a standard SysEx file.
- **Save for MIDI Patchbay** writes a `.midici` file for MIDI Patchbay's MIDI-CI responder. Its format is in [Windows MIDI Patchbay patch files, a guide for AI agents]({{ site.baseurl }}/kb/midi-patchbay-patches-for-agents/).
