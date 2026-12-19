---
layout: sdk_reference_page
title: MidiResourceList
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: Everything a device offers through property exchange, from its ResourceList resource
---

Read this before you make a request, so you don't send a request the device will only refuse.

The list never includes `ResourceList` itself, but a device that supports property exchange still answers a request for it. Don't treat its absence from `Entries` as a sign that a device can't send the list. On a PC with the Windows update that adds version 2 of `MidiCapabilityInquiryApiContract`, a virtual device responder follows this rule too, and lists each resource once.

## Constructors

| Constructor | Description |
| ----------- | ----------- |
| `MidiResourceList()` | Creates an empty list |

## Properties

| Property | Description |
| -------- | ----------- |
| `Entries` | The resources the device listed |

## Methods

| Method | Description |
| ------ | ----------- |
| `GetEntry(resource)` | The entry for a named resource, or null if the device doesn't offer it |
| `SupportsResource(resource)` | True if the device lists that resource. It only looks at `Entries`, so `SupportsResource("ResourceList")` returns false for a device that follows the rule above, even though the device sent you this list |
| `GetJson()` | The list as JSON. The ResourceList resource is a JSON array of entries |

## Static Methods

| Static Method | Description |
| ------------- | ----------- |
| `FromJson(json)` | Reads a list from the resource's JSON array |
