// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"
#include "MidiCapabilityInquiryHelperTests.h"

#include <vector>

namespace ci = winrt::Windows::Devices::Midi2::CapabilityInquiry;
namespace collections = winrt::Windows::Foundation::Collections;

namespace
{
    constexpr uint64_t TestTimestamp{ 0x0123456789ABCDEF };

    // A source that fails as soon as it's read.
    struct UnreadableBytes : winrt::implements<UnreadableBytes, collections::IIterable<uint8_t>>
    {
        collections::IIterator<uint8_t> First()
        {
            throw winrt::hresult_changed_state();
        }
    };

    collections::IVector<uint8_t> ToByteVector(
        _In_ std::vector<uint8_t> const& bytes)
    {
        return winrt::single_threaded_vector<uint8_t>(std::vector<uint8_t>(bytes));
    }

    std::vector<uint8_t> ToStdVector(
        _In_ collections::IVectorView<uint8_t> const& bytes)
    {
        VERIFY_IS_NOT_NULL(bytes);

        std::vector<uint8_t> result(bytes.Size());

        if (!result.empty())
        {
            bytes.GetMany(0, result);
        }

        return result;
    }

    // Both words of every packet, in order.
    std::vector<uint32_t> ToWords(
        _In_ collections::IVector<MidiMessage64> const& messages)
    {
        VERIFY_IS_NOT_NULL(messages);

        std::vector<uint32_t> words{};

        for (auto const& message : messages)
        {
            VERIFY_ARE_EQUAL(message.Timestamp(), TestTimestamp);

            words.push_back(message.Word0());
            words.push_back(message.Word1());
        }

        return words;
    }

    void VerifyWords(
        _In_ collections::IVector<MidiMessage64> const& messages,
        _In_ std::vector<uint32_t> const& expected)
    {
        auto const actual = ToWords(messages);

        VERIFY_ARE_EQUAL(actual.size(), expected.size());

        for (size_t i = 0; i < actual.size() && i < expected.size(); i++)
        {
            VERIFY_ARE_EQUAL(actual[i], expected[i]);
        }
    }

    void VerifyEncodes(
        _In_ std::vector<uint8_t> const& data,
        _In_ std::vector<uint8_t> const& expected)
    {
        collections::IVectorView<uint8_t> encoded{ nullptr };

        VERIFY_IS_TRUE(ci::MidiPropertyExchangeCodec::TryEncodeMcoded7(ToByteVector(data), encoded));
        VERIFY_IS_TRUE(ToStdVector(encoded) == expected);
    }

    void VerifyDecodes(
        _In_ std::vector<uint8_t> const& encoded,
        _In_ std::vector<uint8_t> const& expected)
    {
        collections::IVectorView<uint8_t> data{ nullptr };

        VERIFY_IS_TRUE(ci::MidiPropertyExchangeCodec::TryDecodeMcoded7(ToByteVector(encoded), data));
        VERIFY_IS_TRUE(ToStdVector(data) == expected);
    }

    void VerifyDecodeFails(
        _In_ std::vector<uint8_t> const& encoded)
    {
        collections::IVectorView<uint8_t> data{ nullptr };

        VERIFY_IS_FALSE(ci::MidiPropertyExchangeCodec::TryDecodeMcoded7(ToByteVector(encoded), data));
        VERIFY_IS_NOT_NULL(data);
        VERIFY_ARE_EQUAL(data.Size(), 0u);
    }

    ci::MidiCapabilityInquiryMessage Decode(
        _In_ collections::IVector<MidiMessage64> const& messages)
    {
        auto const message = ci::MidiCapabilityInquiryMessage::FromUmpMessages(messages);

        VERIFY_IS_NOT_NULL(message);
        VERIFY_IS_TRUE(message.IsValid());

        return message;
    }
}


void MidiCapabilityInquiryHelperTests::TestProfileAddressChannel()
{
    auto const address = ci::MidiProfileAddress::CreateChannel(0x02, MidiGroup((uint8_t)1), MidiChannel((uint8_t)3));

    VERIFY_IS_NOT_NULL(address);
    VERIFY_ARE_EQUAL(address.Kind(), ci::MidiProfileAddressKind::Channel);
    VERIFY_ARE_EQUAL(address.FunctionBlockNumber(), (uint8_t)0x02);
    VERIFY_IS_NOT_NULL(address.Group());
    VERIFY_ARE_EQUAL(address.Group().Index(), (uint8_t)1);
    VERIFY_IS_NOT_NULL(address.Channel());
    VERIFY_ARE_EQUAL(address.Channel().Index(), (uint8_t)3);

    // A channel address carries the channel index as its Device ID.
    VERIFY_ARE_EQUAL(address.DeviceId(), (uint8_t)0x03);

    VERIFY_IS_FALSE(address.ToString().empty());
}

void MidiCapabilityInquiryHelperTests::TestProfileAddressGroupAndFunctionBlock()
{
    auto const group = ci::MidiProfileAddress::CreateGroup(0x1F, MidiGroup((uint8_t)15));

    VERIFY_IS_NOT_NULL(group);
    VERIFY_ARE_EQUAL(group.Kind(), ci::MidiProfileAddressKind::Group);
    VERIFY_ARE_EQUAL(group.FunctionBlockNumber(), (uint8_t)0x1F);
    VERIFY_ARE_EQUAL(group.Group().Index(), (uint8_t)15);
    VERIFY_IS_NULL(group.Channel());
    VERIFY_ARE_EQUAL(group.DeviceId(), (uint8_t)0x7E);
    VERIFY_IS_FALSE(group.ToString().empty());

    auto const block = ci::MidiProfileAddress::CreateFunctionBlock(0x00);

    VERIFY_IS_NOT_NULL(block);
    VERIFY_ARE_EQUAL(block.Kind(), ci::MidiProfileAddressKind::FunctionBlock);
    VERIFY_ARE_EQUAL(block.FunctionBlockNumber(), (uint8_t)0x00);
    VERIFY_IS_NULL(block.Group());
    VERIFY_IS_NULL(block.Channel());
    VERIFY_ARE_EQUAL(block.DeviceId(), (uint8_t)0x7F);
    VERIFY_IS_FALSE(block.ToString().empty());
}

void MidiCapabilityInquiryHelperTests::TestProfileAddressImplicitFunctionBlock()
{
    auto const block = ci::MidiProfileAddress::CreateImplicitFunctionBlock(MidiGroup((uint8_t)2));

    VERIFY_IS_NOT_NULL(block);
    VERIFY_ARE_EQUAL(block.Kind(), ci::MidiProfileAddressKind::FunctionBlock);
    VERIFY_ARE_EQUAL(block.FunctionBlockNumber(), (uint8_t)0x7F);
    VERIFY_IS_NOT_NULL(block.Group());
    VERIFY_ARE_EQUAL(block.Group().Index(), (uint8_t)2);
    VERIFY_IS_NULL(block.Channel());
    VERIFY_ARE_EQUAL(block.DeviceId(), (uint8_t)0x7F);

    // Channels and groups on the implicit block use 0x7F as the block number.
    auto const channel = ci::MidiProfileAddress::CreateChannel(0x7F, MidiGroup((uint8_t)2), MidiChannel((uint8_t)0));

    VERIFY_IS_NOT_NULL(channel);
    VERIFY_ARE_EQUAL(channel.FunctionBlockNumber(), (uint8_t)0x7F);
    VERIFY_ARE_EQUAL(channel.DeviceId(), (uint8_t)0x00);

    auto const group = ci::MidiProfileAddress::CreateGroup(0x7F, MidiGroup((uint8_t)2));

    VERIFY_IS_NOT_NULL(group);
    VERIFY_ARE_EQUAL(group.FunctionBlockNumber(), (uint8_t)0x7F);
    VERIFY_ARE_EQUAL(group.DeviceId(), (uint8_t)0x7E);
}

void MidiCapabilityInquiryHelperTests::TestProfileAddressRejectsInvalidInput()
{
    MidiGroup const group((uint8_t)0);
    MidiChannel const channel((uint8_t)0);

    // 0x7F names the implicit block, which only CreateImplicitFunctionBlock can address.
    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateFunctionBlock(0x7F));
    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateFunctionBlock(0x20));
    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateFunctionBlock(0x7E));

    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateChannel(0x20, group, channel));
    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateChannel(0x7E, group, channel));
    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateChannel(0x00, nullptr, channel));
    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateChannel(0x00, group, nullptr));

    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateGroup(0x20, group));
    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateGroup(0x00, nullptr));

    VERIFY_IS_NULL(ci::MidiProfileAddress::CreateImplicitFunctionBlock(nullptr));
}

void MidiCapabilityInquiryHelperTests::TestProfileAddressValuesAreCopies()
{
    MidiGroup group((uint8_t)4);
    MidiChannel channel((uint8_t)5);

    auto const address = ci::MidiProfileAddress::CreateChannel(0x01, group, channel);

    VERIFY_IS_NOT_NULL(address);

    group.Index(6);
    channel.Index(7);

    VERIFY_ARE_EQUAL(address.Group().Index(), (uint8_t)4);
    VERIFY_ARE_EQUAL(address.Channel().Index(), (uint8_t)5);

    auto returnedGroup = address.Group();
    auto returnedChannel = address.Channel();

    returnedGroup.Index(8);
    returnedChannel.Index(9);

    VERIFY_ARE_EQUAL(address.Group().Index(), (uint8_t)4);
    VERIFY_ARE_EQUAL(address.Channel().Index(), (uint8_t)5);
    VERIFY_ARE_EQUAL(address.DeviceId(), (uint8_t)5);
}

void MidiCapabilityInquiryHelperTests::TestProfileAddressComparison()
{
    auto const channel = ci::MidiProfileAddress::CreateChannel(0x01, MidiGroup((uint8_t)0), MidiChannel((uint8_t)0));

    VERIFY_IS_NOT_NULL(channel);
    VERIFY_IS_FALSE(channel.IsSameAddressAs(nullptr));
    VERIFY_IS_TRUE(channel.IsSameAddressAs(channel));
    VERIFY_IS_TRUE(channel.IsSameAddressAs(
        ci::MidiProfileAddress::CreateChannel(0x01, MidiGroup((uint8_t)0), MidiChannel((uint8_t)0))));

    VERIFY_IS_FALSE(channel.IsSameAddressAs(
        ci::MidiProfileAddress::CreateChannel(0x01, MidiGroup((uint8_t)0), MidiChannel((uint8_t)1))));
    VERIFY_IS_FALSE(channel.IsSameAddressAs(
        ci::MidiProfileAddress::CreateChannel(0x01, MidiGroup((uint8_t)1), MidiChannel((uint8_t)0))));
    VERIFY_IS_FALSE(channel.IsSameAddressAs(
        ci::MidiProfileAddress::CreateChannel(0x7F, MidiGroup((uint8_t)0), MidiChannel((uint8_t)0))));
    VERIFY_IS_FALSE(channel.IsSameAddressAs(
        ci::MidiProfileAddress::CreateGroup(0x01, MidiGroup((uint8_t)0))));

    // A numbered block and the implicit block of a group aren't the same place.
    auto const block = ci::MidiProfileAddress::CreateFunctionBlock(0x00);
    auto const implicitBlock = ci::MidiProfileAddress::CreateImplicitFunctionBlock(MidiGroup((uint8_t)0));

    VERIFY_IS_TRUE(block.IsSameAddressAs(ci::MidiProfileAddress::CreateFunctionBlock(0x00)));
    VERIFY_IS_FALSE(block.IsSameAddressAs(ci::MidiProfileAddress::CreateFunctionBlock(0x01)));
    VERIFY_IS_FALSE(block.IsSameAddressAs(implicitBlock));
    VERIFY_IS_FALSE(implicitBlock.IsSameAddressAs(block));
    VERIFY_IS_TRUE(implicitBlock.IsSameAddressAs(ci::MidiProfileAddress::CreateImplicitFunctionBlock(MidiGroup((uint8_t)0))));
    VERIFY_IS_FALSE(implicitBlock.IsSameAddressAs(ci::MidiProfileAddress::CreateImplicitFunctionBlock(MidiGroup((uint8_t)1))));
}

void MidiCapabilityInquiryHelperTests::TestProfileIdIgnoringLevel()
{
    ci::MidiProfileId const requested(0x7E, 0x21, 0x00, 0x01, 0x7F);
    ci::MidiProfileId const partial(0x7E, 0x21, 0x00, 0x01, 0x01);

    // A standard profile is the same profile at any level, but not at another version.
    VERIFY_IS_TRUE(requested.IsSameProfileIgnoringLevel(partial));
    VERIFY_IS_TRUE(partial.IsSameProfileIgnoringLevel(requested));
    VERIFY_IS_FALSE(requested.IsSameProfileAs(partial));
    VERIFY_IS_FALSE(requested.IsSameProfileIgnoringLevel(ci::MidiProfileId(0x7E, 0x21, 0x00, 0x02, 0x7F)));
    VERIFY_IS_FALSE(requested.IsSameProfileIgnoringLevel(ci::MidiProfileId(0x7E, 0x22, 0x00, 0x01, 0x7F)));
    VERIFY_IS_FALSE(requested.IsSameProfileIgnoringLevel(nullptr));

    // A manufacturer profile has no level byte, so all five bytes have to agree.
    ci::MidiProfileId const manufacturer(0x01, 0x02, 0x03, 0x04, 0x05);

    VERIFY_IS_TRUE(manufacturer.IsSameProfileIgnoringLevel(ci::MidiProfileId(0x01, 0x02, 0x03, 0x04, 0x05)));
    VERIFY_IS_FALSE(manufacturer.IsSameProfileIgnoringLevel(ci::MidiProfileId(0x01, 0x02, 0x03, 0x04, 0x06)));
    VERIFY_IS_FALSE(manufacturer.IsSameProfileIgnoringLevel(nullptr));
}

void MidiCapabilityInquiryHelperTests::TestMcoded7EncodeBytes()
{
    // M2-103-UM section 6.1.7.
    VerifyEncodes({ 0x80, 0x01, 0xFF }, { 0x50, 0x00, 0x01, 0x7F });

    // A full group of seven, then a group of one.
    VerifyEncodes(
        { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x81 },
        { 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x40, 0x01 });

    VerifyEncodes({ 0x00, 0x7F }, { 0x00, 0x00, 0x7F });
}

void MidiCapabilityInquiryHelperTests::TestMcoded7DecodeBytes()
{
    VerifyDecodes({ 0x50, 0x00, 0x01, 0x7F }, { 0x80, 0x01, 0xFF });

    VerifyDecodes(
        { 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x40, 0x01 },
        { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x81 });

    // JSON 42 sent as Mcoded7.
    VerifyDecodes({ 0x00, 0x34, 0x32 }, { 0x34, 0x32 });
}

void MidiCapabilityInquiryHelperTests::TestMcoded7RoundTripsEveryByteValue()
{
    std::vector<uint8_t> all(256);

    for (size_t i = 0; i < all.size(); i++)
    {
        all[i] = static_cast<uint8_t>(i);
    }

    collections::IVectorView<uint8_t> encoded{ nullptr };

    VERIFY_IS_TRUE(ci::MidiPropertyExchangeCodec::TryEncodeMcoded7(ToByteVector(all), encoded));

    // 37 groups: 36 of seven bytes and one of four.
    VERIFY_ARE_EQUAL(encoded.Size(), 256u + 37u);

    for (auto const value : encoded)
    {
        VERIFY_ARE_EQUAL(value & 0x80, 0);
    }

    collections::IVectorView<uint8_t> decoded{ nullptr };

    VERIFY_IS_TRUE(ci::MidiPropertyExchangeCodec::TryDecodeMcoded7(encoded, decoded));
    VERIFY_IS_TRUE(ToStdVector(decoded) == all);
}

void MidiCapabilityInquiryHelperTests::TestMcoded7EmptyInput()
{
    VerifyEncodes({}, {});
    VerifyDecodes({}, {});
}

void MidiCapabilityInquiryHelperTests::TestMcoded7NullOrUnreadableInput()
{
    collections::IVectorView<uint8_t> output{ nullptr };

    VERIFY_IS_FALSE(ci::MidiPropertyExchangeCodec::TryEncodeMcoded7(nullptr, output));
    VERIFY_IS_NOT_NULL(output);
    VERIFY_ARE_EQUAL(output.Size(), 0u);

    output = nullptr;
    VERIFY_IS_FALSE(ci::MidiPropertyExchangeCodec::TryDecodeMcoded7(nullptr, output));
    VERIFY_IS_NOT_NULL(output);
    VERIFY_ARE_EQUAL(output.Size(), 0u);

    auto const unreadable = winrt::make<UnreadableBytes>();

    output = nullptr;
    VERIFY_IS_FALSE(ci::MidiPropertyExchangeCodec::TryEncodeMcoded7(unreadable, output));
    VERIFY_IS_NOT_NULL(output);
    VERIFY_ARE_EQUAL(output.Size(), 0u);

    output = nullptr;
    VERIFY_IS_FALSE(ci::MidiPropertyExchangeCodec::TryDecodeMcoded7(unreadable, output));
    VERIFY_IS_NOT_NULL(output);
    VERIFY_ARE_EQUAL(output.Size(), 0u);
}

void MidiCapabilityInquiryHelperTests::TestMcoded7DecodeRejectsInvalidData()
{
    // A byte with its high bit set, as data and as a prefix.
    VerifyDecodeFails({ 0x00, 0x80 });
    VerifyDecodeFails({ 0x80, 0x00 });

    // A prefix with no data after it, alone and after a full group of seven.
    VerifyDecodeFails({ 0x00 });
    VerifyDecodeFails({ 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x00 });

    // High bits for bytes a short final group doesn't have.
    VerifyDecodeFails({ 0x41, 0x00 });
    VerifyDecodeFails({ 0x48, 0x00, 0x00, 0x00 });

    // The same lengths with clean prefixes are fine.
    VerifyDecodes({ 0x40, 0x00 }, { 0x80 });
    VerifyDecodes({ 0x70, 0x00, 0x00, 0x00 }, { 0x80, 0x80, 0x80 });
}

void MidiCapabilityInquiryHelperTests::TestProcessInquiryCapabilitiesBytes()
{
    auto const messages = ci::MidiCapabilityInquiryMessageBuilder::BuildProcessInquiryCapabilities(
        TestTimestamp, MidiGroup((uint8_t)0), ci::MidiUniqueId(1), ci::MidiUniqueId(2));

    // Always to the function block. Thirteen bytes: six, six, then one.
    VerifyWords(messages, {
        0x30167E7F, 0x0D400201,
        0x30260000, 0x00020000,
        0x30310000, 0x00000000 });

    auto const decoded = Decode(messages);

    VERIFY_ARE_EQUAL(decoded.MessageType(), ci::MidiCapabilityInquiryMessageType::ProcessInquiryCapabilities);
    VERIFY_ARE_EQUAL(decoded.DeviceId(), (uint8_t)0x7F);
    VERIFY_IS_FALSE(decoded.HasProcessInquiryFeatures());
    VERIFY_IS_FALSE(decoded.HasMidiMessageReportFields());

    // On another group, only the group nibble of each packet changes.
    VerifyWords(
        ci::MidiCapabilityInquiryMessageBuilder::BuildProcessInquiryCapabilities(
            TestTimestamp, MidiGroup((uint8_t)5), ci::MidiUniqueId(1), ci::MidiUniqueId(2)),
        {
            0x35167E7F, 0x0D400201,
            0x35260000, 0x00020000,
            0x35310000, 0x00000000 });
}

void MidiCapabilityInquiryHelperTests::TestProcessInquiryCapabilitiesReplyBytes()
{
    auto const supported = ci::MidiCapabilityInquiryMessageBuilder::BuildProcessInquiryCapabilitiesReply(
        TestTimestamp, MidiGroup((uint8_t)0), ci::MidiUniqueId(2), ci::MidiUniqueId(1), true);

    VerifyWords(supported, {
        0x30167E7F, 0x0D410202,
        0x30260000, 0x00010000,
        0x30320001, 0x00000000 });

    auto const decodedSupported = Decode(supported);

    VERIFY_ARE_EQUAL(decodedSupported.MessageType(), ci::MidiCapabilityInquiryMessageType::ProcessInquiryCapabilitiesReply);
    VERIFY_IS_TRUE(decodedSupported.HasProcessInquiryFeatures());
    VERIFY_ARE_EQUAL(decodedSupported.ProcessInquiryFeatures(), (uint8_t)0x01);

    auto const unsupported = ci::MidiCapabilityInquiryMessageBuilder::BuildProcessInquiryCapabilitiesReply(
        TestTimestamp, MidiGroup((uint8_t)0), ci::MidiUniqueId(2), ci::MidiUniqueId(1), false);

    VerifyWords(unsupported, {
        0x30167E7F, 0x0D410202,
        0x30260000, 0x00010000,
        0x30320000, 0x00000000 });

    auto const decodedUnsupported = Decode(unsupported);

    VERIFY_IS_TRUE(decodedUnsupported.HasProcessInquiryFeatures());
    VERIFY_ARE_EQUAL(decodedUnsupported.ProcessInquiryFeatures(), (uint8_t)0x00);
}

void MidiCapabilityInquiryHelperTests::TestMidiMessageReportExchangeBytes()
{
    auto const families =
        ci::MidiMessageReportChannelControllerMessages::ControlChange |
        ci::MidiMessageReportChannelControllerMessages::ProgramChange;

    // The framing of the complete example: initiator MUID 1, responder MUID 2, group index 0,
    // channel index 0, controller mask 0x12.
    VerifyWords(
        ci::MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportInquiry(
            TestTimestamp, MidiGroup((uint8_t)0), 0x00, ci::MidiUniqueId(1), ci::MidiUniqueId(2),
            ci::MidiMessageReportDataControl::Full,
            ci::MidiMessageReportSystemMessages::None,
            families,
            ci::MidiMessageReportNoteDataMessages::None),
        {
            0x30167E00, 0x0D420201,
            0x30260000, 0x00020000,
            0x3036007F, 0x00001200 });

    VerifyWords(
        ci::MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportReply(
            TestTimestamp, MidiGroup((uint8_t)0), 0x00, ci::MidiUniqueId(2), ci::MidiUniqueId(1),
            ci::MidiMessageReportSystemMessages::None,
            families,
            ci::MidiMessageReportNoteDataMessages::None),
        {
            0x30167E00, 0x0D430202,
            0x30260000, 0x00010000,
            0x30350000, 0x00120000 });

    VerifyWords(
        ci::MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportEnd(
            TestTimestamp, MidiGroup((uint8_t)0), 0x00, ci::MidiUniqueId(2), ci::MidiUniqueId(1)),
        {
            0x30167E00, 0x0D440202,
            0x30260000, 0x00010000,
            0x30310000, 0x00000000 });
}

void MidiCapabilityInquiryHelperTests::TestMidiMessageReportFieldsAreRead()
{
    auto const inquiry = Decode(ci::MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportInquiry(
        TestTimestamp, MidiGroup((uint8_t)0), 0x7F, ci::MidiUniqueId(1), ci::MidiUniqueId(2),
        ci::MidiMessageReportDataControl::NonDefaultValuesOnly,
        ci::MidiMessageReportSystemMessages::MtcQuarterFrame | ci::MidiMessageReportSystemMessages::SongSelect,
        ci::MidiMessageReportChannelControllerMessages::PitchBend | ci::MidiMessageReportChannelControllerMessages::ChannelPressure,
        ci::MidiMessageReportNoteDataMessages::Notes | ci::MidiMessageReportNoteDataMessages::AssignablePerNoteController));

    VERIFY_ARE_EQUAL(inquiry.MessageType(), ci::MidiCapabilityInquiryMessageType::MidiMessageReport);
    VERIFY_ARE_EQUAL(inquiry.DeviceId(), (uint8_t)0x7F);
    VERIFY_IS_TRUE(inquiry.HasMidiMessageReportFields());
    VERIFY_IS_FALSE(inquiry.HasProcessInquiryFeatures());
    VERIFY_ARE_EQUAL(inquiry.MessageReportDataControl(), ci::MidiMessageReportDataControl::NonDefaultValuesOnly);
    VERIFY_ARE_EQUAL(inquiry.SystemMessages(),
        ci::MidiMessageReportSystemMessages::MtcQuarterFrame | ci::MidiMessageReportSystemMessages::SongSelect);
    VERIFY_ARE_EQUAL(inquiry.ChannelControllerMessages(),
        ci::MidiMessageReportChannelControllerMessages::PitchBend | ci::MidiMessageReportChannelControllerMessages::ChannelPressure);
    VERIFY_ARE_EQUAL(inquiry.NoteDataMessages(),
        ci::MidiMessageReportNoteDataMessages::Notes | ci::MidiMessageReportNoteDataMessages::AssignablePerNoteController);

    auto const reply = Decode(ci::MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportReply(
        TestTimestamp, MidiGroup((uint8_t)3), 0x7E, ci::MidiUniqueId(2), ci::MidiUniqueId(1),
        ci::MidiMessageReportSystemMessages::None,
        ci::MidiMessageReportChannelControllerMessages::RegisteredController,
        ci::MidiMessageReportNoteDataMessages::PolyPressure));

    VERIFY_ARE_EQUAL(reply.MessageType(), ci::MidiCapabilityInquiryMessageType::MidiMessageReportReply);
    VERIFY_ARE_EQUAL(reply.DeviceId(), (uint8_t)0x7E);
    VERIFY_IS_TRUE(reply.HasMidiMessageReportFields());
    VERIFY_ARE_EQUAL(reply.SystemMessages(), ci::MidiMessageReportSystemMessages::None);
    VERIFY_ARE_EQUAL(reply.ChannelControllerMessages(), ci::MidiMessageReportChannelControllerMessages::RegisteredController);
    VERIFY_ARE_EQUAL(reply.NoteDataMessages(), ci::MidiMessageReportNoteDataMessages::PolyPressure);

    auto const end = Decode(ci::MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportEnd(
        TestTimestamp, MidiGroup((uint8_t)3), 0x0F, ci::MidiUniqueId(2), ci::MidiUniqueId(1)));

    VERIFY_ARE_EQUAL(end.MessageType(), ci::MidiCapabilityInquiryMessageType::MidiMessageReportEnd);
    VERIFY_ARE_EQUAL(end.DeviceId(), (uint8_t)0x0F);
    VERIFY_IS_FALSE(end.HasMidiMessageReportFields());
    VERIFY_IS_FALSE(end.HasProcessInquiryFeatures());
}

void MidiCapabilityInquiryHelperTests::TestProcessInquiryBuildersRejectInvalidInput()
{
    using builder = ci::MidiCapabilityInquiryMessageBuilder;

    MidiGroup const group((uint8_t)0);
    ci::MidiUniqueId const source(1);
    ci::MidiUniqueId const destination(2);

    auto const none = ci::MidiMessageReportSystemMessages::None;
    auto const noController = ci::MidiMessageReportChannelControllerMessages::None;
    auto const noNotes = ci::MidiMessageReportNoteDataMessages::None;
    auto const full = ci::MidiMessageReportDataControl::Full;

    VERIFY_ARE_EQUAL(builder::BuildProcessInquiryCapabilities(TestTimestamp, nullptr, source, destination).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildProcessInquiryCapabilities(TestTimestamp, group, nullptr, destination).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildProcessInquiryCapabilities(TestTimestamp, group, source, nullptr).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildProcessInquiryCapabilitiesReply(TestTimestamp, nullptr, source, destination, true).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildProcessInquiryCapabilitiesReply(TestTimestamp, group, nullptr, destination, true).Size(), 0u);

    // Device IDs between the channels and the group.
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportInquiry(TestTimestamp, group, 0x10, source, destination, full, none, noController, noNotes).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportInquiry(TestTimestamp, group, 0x7D, source, destination, full, none, noController, noNotes).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportReply(TestTimestamp, group, 0x10, source, destination, none, noController, noNotes).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportEnd(TestTimestamp, group, 0x10, source, destination).Size(), 0u);

    // A data control the specification doesn't define.
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportInquiry(TestTimestamp, group, 0x00, source, destination,
        static_cast<ci::MidiMessageReportDataControl>(0x02), none, noController, noNotes).Size(), 0u);

    // Bits the specification doesn't define.
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportInquiry(TestTimestamp, group, 0x7F, source, destination, full,
        static_cast<ci::MidiMessageReportSystemMessages>(0x08), noController, noNotes).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportInquiry(TestTimestamp, group, 0x00, source, destination, full,
        none, static_cast<ci::MidiMessageReportChannelControllerMessages>(0x40), noNotes).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportReply(TestTimestamp, group, 0x00, source, destination,
        none, noController, static_cast<ci::MidiMessageReportNoteDataMessages>(0x20)).Size(), 0u);

    // System messages belong to the function block, not to a channel or a group.
    auto const quarterFrame = ci::MidiMessageReportSystemMessages::MtcQuarterFrame;

    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportInquiry(TestTimestamp, group, 0x00, source, destination, full, quarterFrame, noController, noNotes).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportInquiry(TestTimestamp, group, 0x7E, source, destination, full, quarterFrame, noController, noNotes).Size(), 0u);
    VERIFY_ARE_EQUAL(builder::BuildMidiMessageReportReply(TestTimestamp, group, 0x0F, source, destination, quarterFrame, noController, noNotes).Size(), 0u);
    VERIFY_ARE_NOT_EQUAL(builder::BuildMidiMessageReportInquiry(TestTimestamp, group, 0x7F, source, destination, full, quarterFrame, noController, noNotes).Size(), 0u);
    VERIFY_ARE_NOT_EQUAL(builder::BuildMidiMessageReportReply(TestTimestamp, group, 0x7F, source, destination, quarterFrame, noController, noNotes).Size(), 0u);
}
