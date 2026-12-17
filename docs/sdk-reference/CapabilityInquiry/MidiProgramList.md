---
layout: sdk_reference_page
title: MidiProgramList
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: The programs a device offers, from its ProgramList resource
---

A workstation keyboard can have thousands of programs, so a device may send its list one page at a time. The offset and the total don't come from the list itself. The offset is what was asked for, and the total is what the device reported in the header of its reply.

A device that sends its whole list at once doesn't report a total. In that case, `TotalCount` is the number of entries and `Offset` is zero.

`MidiCapabilityInquirySession.GetProgramListAsync` requests 100 entries at a time, up to 2,000 pages. It returns null if it can't get the first page. If a later request fails or returns an empty page, the method returns the entries it collected so far. Check `HasMoreEntries` before treating the list as complete. Use `GetProgramListPageAsync` to request a page yourself.

## Constructors

| Constructor | Description |
| ----------- | ----------- |
| `MidiProgramList()` | Creates an empty list |

## Properties

| Property | Description |
| -------- | ----------- |
| `Entries` | The programs in this list, or in this page of it |
| `Offset` | Where this page starts |
| `TotalCount` | How many entries the device says it has in all. If no total was supplied, this is `Offset` plus the number of entries in this list |
| `HasMoreEntries` | True when `NextOffset` is greater than zero |
| `NextOffset` | The offset to ask for next. Zero if this page is empty or the entries reach the reported total |

## Methods

| Method | Description |
| ------ | ----------- |
| `GetJson()` | The list as JSON. The ProgramList resource is a JSON array of entries, not an object |

## Static Methods

| Static Method | Description |
| ------------- | ----------- |
| `FromJson(json)` | Reads a list from the resource's JSON array |

## Examples

These ask for the General MIDI synthesizer's program lists a page at a time with `GetProgramListPageAsync`, following `HasMoreEntries` and `NextOffset`, and group the entries by category.

* [C++ Sample: reading channel and program lists](https://github.com/microsoft/MIDI/blob/main/samples/cpp-winrt/capability-inquiry-program-list/main_capability_inquiry_program_list.cpp)
* [C# Sample: reading channel and program lists](https://github.com/microsoft/MIDI/blob/main/samples/csharp-net/capability-inquiry-program-list/Program.cs)
