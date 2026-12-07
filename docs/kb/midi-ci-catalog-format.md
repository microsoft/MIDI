---
layout: kb
title: The MIDI-CI catalog format
audience: developers
description: How Windows MIDI Explorer describes MIDI-CI messages, Property Exchange resources and profiles in a JSON catalog, and how to add your own without changing the app.
categories:
  - Developer Guidance
---

The MIDI-CI page in [Windows MIDI Explorer]({{ site.baseurl }}/tools/midiexplorer/) doesn't have MIDI-CI messages written into its code. It reads them from a **catalog**: a JSON file that lists each message, the fields in it, what their values mean, the Property Exchange resources it can show as a table, and the published profiles. The app uses the catalog both ways. It reads replies with it, and it builds the request forms from it.

So when the MIDI Association publishes a new MIDI-CI message, resource or profile, you can describe it in a catalog file of your own. You don't have to wait for a new version of the app.

> The catalog format is new and may still change. A file says which version of the format it uses, and the app tells you when it can't read one.

## Where catalog files go

The app always reads its built-in catalog first. Then it reads your own catalog files from the **MIDI-CI Catalogs** folder in your Documents folder. A file there needs a name ending in `.midicatalog.json`, such as `my-synth.midicatalog.json`.

Your files add to the built-in catalog. They can't replace anything in it: a message, resource or profile that's already built in is left out, and the app says so.

In MIDI Explorer, **Settings** shows which catalogs are loaded and every problem it found, with the file name and line number. **Open the folder** opens the catalog folder, and **Reload catalogs** reads the files again without restarting the app.

## A whole file

This file adds a name for one profile and a table view for one Property Exchange resource. The profile and the resource are made up for the example. It's a good place to start.

```json
{
  "catalogFormat": 1,
  "id": "contoso.synths",
  "version": "1.0",
  "title": "Contoso synth additions",
  "profiles": [
    { "bank": "0x30", "number": "0x01", "title": "Split keyboard", "spec": "Example only" }
  ],
  "resources": [
    {
      "resource": "X-ContosoPatchList",
      "title": "Contoso patches",
      "view": "table",
      "columns": [
        { "path": "name", "title": "Name" },
        { "path": "slot", "title": "Slot" }
      ]
    }
  ]
}
```

Numbers can be written as JSON numbers, such as `112`, or as text in hex, such as `"0x70"`. Hex is easier to check against the MIDI-CI specification.

Every object can have a `"$comment"` key, which the app ignores. Any other key the app doesn't know is reported as a problem, with its line number, so a misspelled key doesn't fail silently.

## The top of the file

| Key | What it's for |
|---|---|
| `catalogFormat` | Required. The version of this format. It's `1`. |
| `id` | A name for the catalog that won't clash with anyone else's, such as your company and product. |
| `version` | Your own version of the file. |
| `title`, `description` | Shown in Settings. |
| `describes` | Which version of the MIDI-CI specification the file follows, such as `"MIDI-CI 1.2.1"`. |
| `valueSets` | Named lists of values and what they mean, which fields can share. |
| `messages` | MIDI-CI messages. |
| `resources` | Property Exchange resources with a friendly view. |
| `profiles` | Profile names. |

Only the built-in catalog has `header`, the fields every MIDI-CI message starts with: Universal SysEx, Device ID, Sub-ID #1, Sub-ID #2, message format, and the source and destination MUIDs. A message lists only the fields that come after those.

## Fields

A field is one part of a message, in the order it's sent.

| Key | What it's for |
|---|---|
| `id` | Required. A name other fields can refer to. |
| `title`, `description` | What the app shows. |
| `type` | Required. What the bytes are. See the next table. |
| `kind` | What the field is about, which sets its color: `frame`, `address`, `muid`, `identity`, `value` (the default), `json` or `body`. |
| `display` | How to show a number: `decimal` (the default), `hex`, `oneBased` for things people count from 1, such as channels, or `decimalAndMeaning` to show the number and then its name, such as a note number and its drum. |
| `length` | The number of bytes, for `bytes`, `text` and `bitmap`. |
| `lengthFrom` | The `id` of an earlier field that holds the number of bytes. |
| `countFrom` | The `id` of an earlier field that holds the number of items, for `list`. |
| `lengthOf`, `countOf` | When the app builds a message, it fills this field with the length or count of the field named here. |
| `sinceVersion` | The message format version that added this field. Older formats don't have it. |
| `mapList` | What the values mean: the name of a value set, or a list right here. See [Value sets](#value-sets). |
| `unit` | A unit to show after the value. Today that's `bytes`. |
| `prominent` | `true` to show the field near the top. |
| `default` | The value a request form starts with. It can also be `"$app.muid"`, `"$device.muid"` or `"$session.nextRequestId"`, which the app fills in. |
| `item` | For `list`: the field each item is. For `bitmap`: the number each set bit stands for, a `uint7`, `uint14` or `uint28` with its own `title` and `mapList`. |
| `first` | For `bitmap`: the number that bit 0 of the first byte stands for. The default is 0. |
| `layoutFrom` | For `bytes`: read the bytes with a layout from somewhere else in the catalog. Today the only one is `profileDetails`. See [Profiles](#profiles). |

A `bytes` or `text` field with no `length` and no `lengthFrom` takes the rest of the message.

| `type` | Bytes | What it holds |
|---|---|---|
| `uint7` | 1 | A number from 0 to 127. |
| `uint14` | 2 | Seven bits in each byte, lowest first. |
| `uint28` | 4 | Seven bits in each byte, lowest first. |
| `muid` | 4 | A MUID, the number a MIDI-CI device uses in a conversation. |
| `manufacturerId` | 3 | A SysEx manufacturer ID. The app shows the maker's name. |
| `profileId` | 5 | A profile ID. The app shows the profile's name. |
| `flags7` | 1 | Bits that each mean something, named by a value set with `"flags": true`. |
| `messageRef` | 1 | A Sub-ID #2 that names another MIDI-CI message. |
| `bytes` | any | Bytes. |
| `text` | any | ASCII text. |
| `json` | any | ASCII JSON, such as a Property Exchange header. |
| `propertyBody` | any | A Property Exchange body, in the encoding its header names. |
| `list` | any | `countFrom` items, each one the field in `item`. |
| `bitmap` | `length` | Seven bits in each byte, lowest bit first, one bit for each number counted up from `first`. The app lists each bit that's set as an `item`. |

## Value sets

A value set says what the values of a field mean. Put it under `valueSets` with a name, and use that name as a field's `mapList`. Or put the list right on the field.

```json
"valueSets": {
  "contosoMode": {
    "mapList": [
      { "value": "0x00", "title": "Single" },
      { "value": "0x01", "title": "Split" },
      { "from": "0x10", "to": "0x1F", "title": "User mode {0}" }
    ]
  }
}
```

An entry has `value`, or a `from` and `to` range, and a `title`. In a range, `{0}` in the title is the value's place in the range, counted from 1, so `0x10` reads "User mode 1". To show the value itself instead, add `"rangeFormat": "value"` to the set. A value that matches an exact entry uses it before any range.

Add `"flags": true` to a set for a `flags7` field. Each entry's `value` is then one bit.

## Messages

| Key | What it's for |
|---|---|
| `id` | Required. A name for the message. |
| `subId2` | Required. Its Sub-ID #2. |
| `category` | `management`, `profiles`, `propertyExchange` or `processInquiry`. |
| `title`, `description` | What the app shows. |
| `deviceIds` | Which Device IDs it may use: any of `channel`, `group` and `functionBlock`. |
| `mayBroadcast` | `true` if it can go to every device at once. |
| `request` | `true` to offer it on the list of requests to send. |
| `report` | `true` if a device sends it on its own, to report a change. |
| `changesDevice` | `true` if sending it changes something on the device. The app marks it. |
| `chunked` | `true` if it can be split into chunks, like Property Exchange messages. |
| `form` | `propertyExchange` to use the Property Exchange request form. Leave it out for a form built from the fields. |
| `icon` | The icon shown beside a request in the list: a code from the Segoe Fluent Icons font, in hex, such as `"E721"`. Leave it out for the icon of the message's category. |
| `answers` | The `id`s of the requests this message answers, or `"*"` for any. |
| `matchBy` | How a reply is paired with its request: `muidAndMessage`, `muidAndRequestId`, `muidMessageAndDeviceId` or `muidAndOriginalMessage`. |
| `followUps` | The `id`s of requests worth offering from this reply, already filled in. |
| `fields` | Required. The fields after the header. |

This is how the built-in catalog describes the profile inquiry reply. It's a list of the profiles turned on, then a list of those turned off:

```json
{
  "id": "ProfileInquiryReply",
  "subId2": "0x21",
  "category": "profiles",
  "title": "Reply: profiles",
  "deviceIds": [ "channel", "group", "functionBlock" ],
  "answers": [ "ProfileInquiry" ],
  "matchBy": "muidMessageAndDeviceId",
  "followUps": [ "SetProfileOn", "SetProfileOff", "ProfileDetailsInquiry" ],
  "fields": [
    { "id": "enabledCount", "title": "Profiles turned on", "type": "uint14", "countOf": "enabled" },
    { "id": "enabled", "title": "Turned on", "type": "list", "kind": "identity", "countFrom": "enabledCount", "item": { "type": "profileId", "kind": "identity" } },
    { "id": "disabledCount", "title": "Profiles turned off", "type": "uint14", "countOf": "disabled" },
    { "id": "disabled", "title": "Turned off", "type": "list", "kind": "identity", "countFrom": "disabledCount", "item": { "type": "profileId", "kind": "identity" } }
  ]
}
```

A message the catalog doesn't have still shows: the app reads the header every MIDI-CI message shares and shows the rest as bytes. The same happens with fields a newer message format added after the ones the catalog knows.

## Resources

A resource entry gives a Property Exchange resource a friendly view. Without one, the app still shows the resource's JSON.

| Key | What it's for |
|---|---|
| `resource` | Required. The resource name, exactly as the device uses it. |
| `title` | What the app shows. |
| `view` | `table` for a resource that's a list, or `properties` for one object. |
| `columns` | For `table`: one entry for each column. |
| `properties` | For `properties`: one entry for each row. |
| `schema` | The name of the MIDI Association schema that defines the resource. |
| `sdkType`, `checks` | Used by the built-in catalog to compare a reply with what the Windows MIDI Services API reads. Leave them out. |

A column or property has a `path`, the JSON key to show, and a `title`. Add `"optional": true` if the key can be missing, and a `default` to show when it is. `bytesFrom` names a key that holds bytes, such as a manufacturer ID, to show as hex.

## Profiles

A profile entry gives a standard profile a name. A standard profile ID starts with `7E`, then the bank, number, version and level. The entry has the profile's `bank` and `number`, a `title`, and `spec`, the document that defines it. The app adds the version and level from the profile ID itself.

A profile can also say how to read the reply to a Profile Details Inquiry. Each profile's specification decides what that reply holds, so without help the app can only show its bytes. Add `details`, with one entry for each inquiry target the profile defines. Each entry has the `target` and the `fields` its data holds. The reply's `data` field in the built-in catalog has `"layoutFrom": "profileDetails"`, which tells the app to look up the profile and target the reply names and read the data with those fields.

This is how the built-in catalog reads the Default Drum Note Map profile (M2-125-UM). Target `0x01` returns one byte of features, then one bit for each note from 27 to 88 that has a sound right now. The app lists those notes by number and drum name:

```json
{
  "bank": "0x20",
  "number": "0x03",
  "title": "Default Drum Note Map",
  "spec": "M2-125-UM",
  "details": [
    {
      "target": "0x01",
      "fields": [
        { "id": "features", "title": "Features", "type": "flags7", "mapList": "drumNoteMapFeatures" },
        { "id": "notes", "title": "Notes with a sound", "type": "bitmap", "length": 9, "first": 27,
          "item": { "title": "Note", "type": "uint7", "display": "decimalAndMeaning", "mapList": "drumNoteMap" } }
      ]
    }
  ]
}
```

A manufacturer's own profile starts with the manufacturer's SysEx ID instead. The catalog can't name those yet, so the app shows its bytes.

## Titles in other languages

The built-in catalog also has `titleResource` and `descriptionResource` keys, which name a string in the app's own resources so titles and descriptions can be translated. Your own files don't need them. A title or description is shown as you wrote it.
