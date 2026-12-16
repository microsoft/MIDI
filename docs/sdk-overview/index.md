---
layout: doc
title: Windows MIDI Services WinRT API Overview
---

# WinRT API Types

The [namespaces and types in the metadata are documented here]({{"/sdk-reference/" | relative_url}}).

## Get started

To get started, you will need the compiler of your choice, until the types are in the official Windows SDK, the NuGet package for `Windows.Devices.Midi2` and if you are using C++, the `C++/WinRT` 3.x package. The latter is used to ingest the metadata and generate the necessary header files. C# developers will need the `C#/WinRT` package. Developers in other languages will need to speak to their compiler vendor to understand what tools they provide for generating WinRT projections.

Once set up, I recommend going to the samples area of the repo and learning how API and Service initialization happen, and then how to use the basic features of the WinRT API. The samples are all available [here](https://aka.ms/midisamples). The `cpp-winrt` folder contains the majority of the C++ code.

Before you get far into your own implementation, read [Best practices and performance optimizations]({{"/kb/best-practices/" | relative_url}}). It covers the things which are easy to get wrong early and expensive to change later, including how to send and receive messages efficiently, how many connections and sessions to open, and how to present endpoints, groups and function blocks to your users.

## Porting from WinMM, DirectMusic or WinRT MIDI 1.0

If you have an existing MIDI 1.0 codebase, start with the article which matches what you are building.

| You are building | Start here |
| ---------------- | ---------- |
| An application that uses WinMM | [Moving from WinMM to Windows MIDI Services]({{"/kb/moving-from-winmm-to-wms/" | relative_url}}) |
| An application that uses DirectMusic | [Moving from DirectMusic to Windows MIDI Services]({{"/kb/moving-from-directmusic-to-wms/" | relative_url}}), after the WinMM article |
| An application that uses WinRT MIDI 1.0 (`Windows.Devices.Midi`) | [Moving from WinRT MIDI 1.0 to Windows MIDI Services]({{"/kb/moving-from-winrt-midi1-to-wms/" | relative_url}}), after the WinMM article |
| A library, language binding or app framework that other people build on | [Porting a MIDI Library or Framework to Windows MIDI Services]({{"/kb/porting-midi-libraries/" | relative_url}}) ([aka.ms/MidiLibraryPorting](https://aka.ms/MidiLibraryPorting)) |

The application article explains how WinMM and WinRT MIDI 1.0 concepts map onto UMP endpoints, groups and channels. The library article assumes you have read it, and then covers what is different when you have a port-based public API you cannot break, including the WinMM habits which are now defects.

In both cases, read [Windows MIDI Services identifiers]({{"/kb/identifiers/" | relative_url}}) as well. Names are no longer durable identifiers, because customers can rename endpoints and MIDI 1.0 ports, so anything you persist needs to key off something else.

More developer articles, including transport plugin development, configuration files and troubleshooting, are in the [Knowledge Base]({{"/kb/" | relative_url}}).

## Using an AI coding assistant

If you are building a MIDI app, library, plug-in, or device, point your coding agent to the [official MIDI 2.0 skill for agents](https://github.com/midi2-dev/MIDI2.0-Skill/blob/main/SKILL.md). It covers supported MIDI APIs on Windows, macOS, and Linux. Older MIDI examples may not follow current guidance.

If you are contributing to Windows MIDI Services itself, use this repository's own guidance. Agents may not find these files on their own, so name them in your prompt or workspace configuration:

| File | What it covers |
| ---- | -------------- |
| [`AGENTS.md`](https://github.com/microsoft/MIDI/blob/main/AGENTS.md) | Entry point. Points at everything below. |
| [`.github/skills/midi-contributing/SKILL.md`](https://github.com/microsoft/MIDI/blob/main/.github/skills/midi-contributing/SKILL.md) | Writing or reviewing a code change to this repository, including when a change needs a servicing gate |
| [`.github/skills/midi-bug-reports/SKILL.md`](https://github.com/microsoft/MIDI/blob/main/.github/skills/midi-bug-reports/SKILL.md) | Scoping a defect, writing repro steps, and designing a test plan |
| [`.github/instructions/en-us-spelling.instructions.md`](https://github.com/microsoft/MIDI/blob/main/.github/instructions/en-us-spelling.instructions.md) | This project ships in en-US; en-GB spellings are defects |

If you are building an application or a library rather than contributing here, the two porting articles above are written to be read by an agent as well as by a person. [aka.ms/MidiLibraryPorting](https://aka.ms/MidiLibraryPorting) is a stable link you can hand to a coding assistant directly.

## API provenance

The Windows MIDI Services WinRT API was written by Pete Brown with partner input. It has since been updated using GitHub Copilot, to add support for new transports and features, and fix bugs.
