---
layout: sdk_reference_page
title: MidiPropertyExchangeCodec
namespace: Windows.Devices.Midi2.CapabilityInquiry
type: runtimeclass
description: Converts property exchange data to and from Mcoded7
---

Added in version 2 of `MidiCapabilityInquiryApiContract`.

System Exclusive messages can only carry 7-bit bytes. Mcoded7 is how property exchange sends 8-bit data anyway. It takes up to seven bytes, puts their top bits together into one extra byte in front of them, and sends all eight bytes with the top bit clear. The bytes `80 01 FF` become `50 00 01 7F`.

Use these methods when you send a resource with a `mutualEncoding` of `Mcoded7`, or when you need to read the raw `Body` of a reply or a request yourself. Encode the whole value once, before it's split into pieces. Decode it once, after every piece has arrived. `SetPropertyDataAsync` doesn't encode the body for you.

This is a static class. You don't create it. It works on version 2 of the contract even on a PC that doesn't have the Windows update with the new behavior, because it doesn't talk to a device.

> **Note:** Built-in support for `zlib+Mcoded7` is not available until we assess security of specific zlib releases.

## Static Methods

| Static Method | Description |
| ------------- | ----------- |
| `TryEncodeMcoded7(data, out encoded)` | Encodes 8-bit bytes as Mcoded7. Returns true and the encoded bytes. Returns true and an empty list for empty input. Returns false and an empty list if `data` is null or the bytes can't be read |
| `TryDecodeMcoded7(encoded, out data)` | Decodes Mcoded7 back to 8-bit bytes. Returns true and the decoded bytes. Returns true and an empty list for empty input. Returns false and an empty list if the input isn't valid Mcoded7, for example a byte with its top bit set, or a group with no data after its first byte. It never returns part of the data |

## Examples

### Encode and decode

```csharp
byte[] original = { 0x80, 0x01, 0xFF };

if (MidiPropertyExchangeCodec.TryEncodeMcoded7(original, out var encoded))
{
    // encoded is 50 00 01 7F

    if (MidiPropertyExchangeCodec.TryDecodeMcoded7(encoded, out var decoded))
    {
        // decoded is 80 01 FF
    }
}
```

```cpp
std::vector<uint8_t> original{ 0x80, 0x01, 0xFF };

winrt::Windows::Foundation::Collections::IVectorView<uint8_t> encoded{ nullptr };
if (MidiPropertyExchangeCodec::TryEncodeMcoded7(winrt::single_threaded_vector(std::move(original)), encoded))
{
    // encoded is 50 00 01 7F

    winrt::Windows::Foundation::Collections::IVectorView<uint8_t> decoded{ nullptr };
    if (MidiPropertyExchangeCodec::TryDecodeMcoded7(encoded, decoded))
    {
        // decoded is 80 01 FF
    }
}
```
