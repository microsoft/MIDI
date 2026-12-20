// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"
#include "MidiCiReportTests.h"

#include "MidiCiReport.h"

namespace native = ::WindowsMidiServicesCapabilityInquiry;

namespace
{
    // The inquiry from the specification's example: Device ID 00, Full, CC plus Program Change,
    // initiator MUID 1 and responder MUID 2.
    std::vector<uint8_t> ExampleInquiry()
    {
        return {
            0x7E, 0x00, 0x0D, 0x42, 0x02,
            0x01, 0x00, 0x00, 0x00,
            0x02, 0x00, 0x00, 0x00,
            0x7F, 0x00, 0x00, 0x12, 0x00 };
    }

    native::ReportRegistration Registration(
        uint8_t const group, uint16_t const channels, uint8_t const system, uint8_t const cc, uint8_t const note)
    {
        native::ReportRegistration registration{};
        registration.Group = group;
        registration.Channels = channels;
        registration.System = system;
        registration.ChannelController = cc;
        registration.NoteData = note;
        return registration;
    }

    native::ReportRequest Request(uint8_t const deviceId, uint8_t const system, uint8_t const cc, uint8_t const note)
    {
        native::ReportRequest request{};
        request.DeviceId = deviceId;
        request.DataControl = native::MessageDataControlFull;
        request.System = system;
        request.ChannelController = cc;
        request.NoteData = note;
        return request;
    }

    native::ReportScope OneGroupScope(uint8_t const group, uint16_t const channels, uint8_t const system, uint8_t const cc, uint8_t const note)
    {
        native::ReportScope scope{};
        scope.Groups[0].Group = group;
        scope.Groups[0].Channels = channels;
        scope.Groups[0].System = system;
        scope.Groups[0].ChannelController = cc;
        scope.Groups[0].NoteData = note;
        scope.GroupCount = 1;
        scope.System = system;
        scope.ChannelController = cc;
        scope.NoteData = note;
        return scope;
    }

    bool Accept(native::ReportPacketValidator& validator, std::initializer_list<uint32_t> const words)
    {
        std::vector<uint32_t> const copy{ words };
        return validator.Accept(copy.data(), copy.size());
    }
}

void MidiCiReportTests::TestMidiCiReportInquiryReading()
{
    auto data = ExampleInquiry();
    native::ReportRequest request{};

    VERIFY_IS_TRUE(native::TryReadReportRequest(data.data(), data.size(), request));
    VERIFY_ARE_EQUAL((uint8_t)0x00, request.DeviceId);
    VERIFY_ARE_EQUAL(native::MessageDataControlFull, request.DataControl);
    VERIFY_ARE_EQUAL((uint8_t)0x00, request.System);
    VERIFY_ARE_EQUAL((uint8_t)0x12, request.ChannelController);
    VERIFY_ARE_EQUAL((uint8_t)0x00, request.NoteData);

    // The reserved byte is ignored on receive.
    data[15] = 0x55;
    VERIFY_IS_TRUE(native::TryReadReportRequest(data.data(), data.size(), request));

    // Short.
    data = ExampleInquiry();
    VERIFY_IS_FALSE(native::TryReadReportRequest(data.data(), data.size() - 1, request));
    VERIFY_IS_FALSE(native::TryReadReportRequest(nullptr, 0, request));

    // Reserved data control values.
    for (uint8_t const control : { (uint8_t)0x02, (uint8_t)0x10, (uint8_t)0x7E })
    {
        data = ExampleInquiry();
        data[13] = control;
        VERIFY_IS_FALSE(native::TryReadReportRequest(data.data(), data.size(), request));
    }

    // Reserved bitmap bits.
    data = ExampleInquiry();
    data[1] = 0x7F;
    data[14] = 0x08;
    VERIFY_IS_FALSE(native::TryReadReportRequest(data.data(), data.size(), request));

    data = ExampleInquiry();
    data[16] = 0x40;
    VERIFY_IS_FALSE(native::TryReadReportRequest(data.data(), data.size(), request));

    data = ExampleInquiry();
    data[17] = 0x20;
    VERIFY_IS_FALSE(native::TryReadReportRequest(data.data(), data.size(), request));

    // Device IDs between the channels and the group are reserved.
    data = ExampleInquiry();
    data[1] = 0x10;
    VERIFY_IS_FALSE(native::TryReadReportRequest(data.data(), data.size(), request));

    // System messages only with Device ID 7F.
    for (uint8_t const deviceId : { (uint8_t)0x00, (uint8_t)0x0F, (uint8_t)0x7E })
    {
        data = ExampleInquiry();
        data[1] = deviceId;
        data[14] = native::SystemMessageSongPosition;
        VERIFY_IS_FALSE(native::TryReadReportRequest(data.data(), data.size(), request));
    }

    data = ExampleInquiry();
    data[1] = 0x7F;
    data[14] = native::SystemMessageSongPosition;
    VERIFY_IS_TRUE(native::TryReadReportRequest(data.data(), data.size(), request));
    VERIFY_ARE_EQUAL(native::SystemMessageSongPosition, request.System);

    // NoData is a valid data control.
    data = ExampleInquiry();
    data[13] = native::MessageDataControlNone;
    VERIFY_IS_TRUE(native::TryReadReportRequest(data.data(), data.size(), request));
    VERIFY_ARE_EQUAL(native::MessageDataControlNone, request.DataControl);
}

void MidiCiReportTests::TestMidiCiReportRegistrationRules()
{
    VERIFY_IS_TRUE(native::IsValidReportRegistration(0x0001, 0, 0x12, 0));
    VERIFY_IS_TRUE(native::IsValidReportRegistration(0x0000, native::SystemMessageSongSelect, 0, 0));

    // Channels in use without promising any values.
    VERIFY_IS_TRUE(native::IsValidReportRegistration(0x0009, 0, 0, 0));

    // Channel families need a channel.
    VERIFY_IS_FALSE(native::IsValidReportRegistration(0x0000, 0, native::ChannelControllerPitchBend, 0));
    VERIFY_IS_FALSE(native::IsValidReportRegistration(0x0000, 0, 0, native::NoteDataNotes));

    // Reserved bits.
    VERIFY_IS_FALSE(native::IsValidReportRegistration(0x0001, 0x08, 0, 0));
    VERIFY_IS_FALSE(native::IsValidReportRegistration(0x0001, 0, 0x40, 0));
    VERIFY_IS_FALSE(native::IsValidReportRegistration(0x0001, 0, 0, 0x20));
    VERIFY_IS_FALSE(native::IsValidReportRegistration(0x0001, 0x100, 0, 0));

    VERIFY_IS_TRUE(native::IsReportRegistrationRemoval(0, 0, 0, 0));
    VERIFY_IS_FALSE(native::IsReportRegistrationRemoval(1, 0, 0, 0));
}

void MidiCiReportTests::TestMidiCiReportScopeForChannelGroupAndBlock()
{
    // The specification's group example: channels 1 and 4 on group 2, channel 1 on group 3.
    std::vector<native::ReportRegistration> const registrations{
        Registration(1, 0x0009, 0, 0x02, 0),
        Registration(2, 0x0001, native::SystemMessageSongPosition, 0x02, 0) };

    native::ReportScope scope{};

    // A channel on the inquiry group.
    VERIFY_IS_TRUE(native::SelectReportScope(registrations.data(), registrations.size(), 1, Request(0x03, 0, 0x02, 0), scope) ==
        native::ReportScopeResult::Selected);
    VERIFY_ARE_EQUAL((size_t)1, scope.GroupCount);
    VERIFY_ARE_EQUAL((uint8_t)1, scope.Groups[0].Group);
    VERIFY_ARE_EQUAL((uint16_t)0x0008, scope.Groups[0].Channels);
    VERIFY_ARE_EQUAL((uint8_t)0x02, scope.ChannelController);

    // A channel not in use, even for NoData.
    auto noData = Request(0x01, 0, 0x02, 0);
    noData.DataControl = native::MessageDataControlNone;
    VERIFY_IS_TRUE(native::SelectReportScope(registrations.data(), registrations.size(), 1, noData, scope) ==
        native::ReportScopeResult::NotInUse);

    // 7E covers only the inquiry group.
    VERIFY_IS_TRUE(native::SelectReportScope(registrations.data(), registrations.size(), 1, Request(0x7E, 0, 0x02, 0), scope) ==
        native::ReportScopeResult::Selected);
    VERIFY_ARE_EQUAL((size_t)1, scope.GroupCount);
    VERIFY_ARE_EQUAL((uint8_t)1, scope.Groups[0].Group);
    VERIFY_ARE_EQUAL((uint16_t)0x0009, scope.Groups[0].Channels);

    // 7E on a group with nothing registered.
    VERIFY_IS_TRUE(native::SelectReportScope(registrations.data(), registrations.size(), 0, Request(0x7E, 0, 0x02, 0), scope) ==
        native::ReportScopeResult::NotInUse);

    // 7F covers every registered group, ascending, with one set of Begin masks.
    VERIFY_IS_TRUE(native::SelectReportScope(registrations.data(), registrations.size(), 1,
        Request(0x7F, native::SystemMessageSongPosition | native::SystemMessageSongSelect, 0x03, 0), scope) ==
        native::ReportScopeResult::Selected);
    VERIFY_ARE_EQUAL((size_t)2, scope.GroupCount);
    VERIFY_ARE_EQUAL((uint8_t)1, scope.Groups[0].Group);
    VERIFY_ARE_EQUAL((uint16_t)0x0009, scope.Groups[0].Channels);
    VERIFY_ARE_EQUAL((uint8_t)0, scope.Groups[0].System);
    VERIFY_ARE_EQUAL((uint8_t)2, scope.Groups[1].Group);
    VERIFY_ARE_EQUAL((uint16_t)0x0001, scope.Groups[1].Channels);
    VERIFY_ARE_EQUAL(native::SystemMessageSongPosition, scope.Groups[1].System);
    VERIFY_ARE_EQUAL(native::SystemMessageSongPosition, scope.System);
    VERIFY_ARE_EQUAL((uint8_t)0x02, scope.ChannelController);
    VERIFY_ARE_EQUAL((uint8_t)0, scope.NoteData);

    // 7F on a block with nothing registered.
    VERIFY_IS_TRUE(native::SelectReportScope(nullptr, 0, 1, Request(0x7F, 0, 0x02, 0), scope) ==
        native::ReportScopeResult::NotInUse);
}

void MidiCiReportTests::TestMidiCiReportScopeIntersection()
{
    std::vector<native::ReportRegistration> const registrations{
        Registration(0, 0x0001, 0, 0x12, 0),
        Registration(1, 0x0000, native::SystemMessageSongSelect, 0, 0) };

    native::ReportScope scope{};

    // Asked for families the device doesn't report: the channel is in use, the scope is empty.
    VERIFY_IS_TRUE(native::SelectReportScope(registrations.data(), registrations.size(), 0, Request(0x00, 0, 0x01, native::NoteDataNotes), scope) ==
        native::ReportScopeResult::Selected);
    VERIFY_IS_TRUE(scope.IsEmpty());
    VERIFY_ARE_EQUAL((uint8_t)0, scope.ChannelController);
    VERIFY_ARE_EQUAL((uint8_t)0, scope.NoteData);

    // Only what was asked for, even when more is supported.
    VERIFY_IS_TRUE(native::SelectReportScope(registrations.data(), registrations.size(), 0, Request(0x00, 0, 0x03, 0), scope) ==
        native::ReportScopeResult::Selected);
    VERIFY_ARE_EQUAL((size_t)1, scope.GroupCount);
    VERIFY_ARE_EQUAL((uint8_t)0x02, scope.Groups[0].ChannelController);

    // A group that only reports System state has no channels in its selection.
    VERIFY_IS_TRUE(native::SelectReportScope(registrations.data(), registrations.size(), 0,
        Request(0x7F, native::SystemMessageSongSelect, 0x10, 0), scope) == native::ReportScopeResult::Selected);
    VERIFY_ARE_EQUAL((size_t)2, scope.GroupCount);
    VERIFY_ARE_EQUAL((uint16_t)0x0001, scope.Groups[0].Channels);
    VERIFY_ARE_EQUAL((uint8_t)0x10, scope.Groups[0].ChannelController);
    VERIFY_ARE_EQUAL((uint8_t)1, scope.Groups[1].Group);
    VERIFY_ARE_EQUAL((uint16_t)0x0000, scope.Groups[1].Channels);
    VERIFY_ARE_EQUAL(native::SystemMessageSongSelect, scope.Groups[1].System);
}

void MidiCiReportTests::TestMidiCiReportBeginWithinRequest()
{
    auto const request = Request(0x7F, native::SystemMessageSongPosition, 0x12, native::NoteDataNotes);

    VERIFY_IS_TRUE(native::IsReportBeginWithinRequest(request, 0, 0, 0));
    VERIFY_IS_TRUE(native::IsReportBeginWithinRequest(request, native::SystemMessageSongPosition, 0x12, native::NoteDataNotes));
    VERIFY_IS_TRUE(native::IsReportBeginWithinRequest(request, 0, 0x10, 0));
    VERIFY_IS_FALSE(native::IsReportBeginWithinRequest(request, native::SystemMessageSongSelect, 0, 0));
    VERIFY_IS_FALSE(native::IsReportBeginWithinRequest(request, 0, 0x13, 0));
    VERIFY_IS_FALSE(native::IsReportBeginWithinRequest(request, 0, 0, native::NoteDataPolyPressure));
}

void MidiCiReportTests::TestMidiCiReportPacketClassification()
{
    auto classify = [](std::initializer_list<uint32_t> const words)
    {
        std::vector<uint32_t> const copy{ words };
        return native::ClassifyReportPacket(copy.data(), copy.size());
    };

    // System Common with state.
    auto info = classify({ 0x13F21020 });
    VERIFY_IS_TRUE(info.Kind == native::ReportPacketKind::System);
    VERIFY_ARE_EQUAL((uint8_t)3, info.Group);
    VERIFY_ARE_EQUAL(native::SystemMessageSongPosition, info.System);
    VERIFY_IS_TRUE(classify({ 0x10F10100 }).System == native::SystemMessageMtcQuarterFrame);
    VERIFY_IS_TRUE(classify({ 0x10F30500 }).System == native::SystemMessageSongSelect);

    // Clocks, transport and tune request carry no state.
    VERIFY_IS_TRUE(classify({ 0x10F80000 }).Kind == native::ReportPacketKind::Invalid);
    VERIFY_IS_TRUE(classify({ 0x10FA0000 }).Kind == native::ReportPacketKind::Invalid);
    VERIFY_IS_TRUE(classify({ 0x10F60000 }).Kind == native::ReportPacketKind::Invalid);

    // MIDI 1.0 Channel Voice.
    info = classify({ 0x2193407F });
    VERIFY_IS_TRUE(info.Kind == native::ReportPacketKind::Midi1ChannelVoice);
    VERIFY_ARE_EQUAL((uint8_t)1, info.Group);
    VERIFY_ARE_EQUAL((uint8_t)3, info.Channel);
    VERIFY_IS_TRUE(info.IsNoteOn);
    VERIFY_ARE_EQUAL((uint8_t)0x40, info.Note);

    info = classify({ 0x20904000 });
    VERIFY_IS_TRUE(info.IsNoteOff);
    VERIFY_IS_FALSE(info.IsNoteOn);

    VERIFY_ARE_EQUAL(native::ChannelControllerControlChange, classify({ 0x20B00764 }).ChannelController);
    VERIFY_ARE_EQUAL((uint8_t)(native::ChannelControllerControlChange | native::ChannelControllerProgramChange), classify({ 0x20B00000 }).ChannelController);
    VERIFY_ARE_EQUAL((uint8_t)(native::ChannelControllerControlChange | native::ChannelControllerRegistered), classify({ 0x20B06500 }).ChannelController);
    VERIFY_ARE_EQUAL((uint8_t)(native::ChannelControllerControlChange | native::ChannelControllerAssignable), classify({ 0x20B06300 }).ChannelController);
    VERIFY_ARE_EQUAL(native::ChannelControllerProgramChange, classify({ 0x20C00500 }).ChannelController);
    VERIFY_ARE_EQUAL(native::ChannelControllerChannelPressure, classify({ 0x20D04000 }).ChannelController);
    VERIFY_ARE_EQUAL(native::ChannelControllerPitchBend, classify({ 0x20E00040 }).ChannelController);
    VERIFY_ARE_EQUAL(native::NoteDataPolyPressure, classify({ 0x20A04020 }).NoteData);

    // Data bytes above seven bits, and the wrong size.
    VERIFY_IS_TRUE(classify({ 0x20B08000 }).Kind == native::ReportPacketKind::Invalid);
    VERIFY_IS_TRUE(classify({ 0x20B00764, 0 }).Kind == native::ReportPacketKind::Invalid);

    // MIDI 2.0 Channel Voice, values at full width.
    info = classify({ 0x40B00700, 0xFFFFFFFF });
    VERIFY_IS_TRUE(info.Kind == native::ReportPacketKind::Midi2ChannelVoice);
    VERIFY_ARE_EQUAL(native::ChannelControllerControlChange, info.ChannelController);
    VERIFY_ARE_EQUAL(native::ChannelControllerProgramChange, classify({ 0x40C00000, 0x05000000 }).ChannelController);
    VERIFY_ARE_EQUAL(native::ChannelControllerRegistered, classify({ 0x40200000, 0x80000000 }).ChannelController);
    VERIFY_ARE_EQUAL(native::ChannelControllerAssignable, classify({ 0x40300000, 0x80000000 }).ChannelController);
    VERIFY_ARE_EQUAL(native::NoteDataRegisteredPerNoteController, classify({ 0x40003C01, 0x80000000 }).NoteData);
    VERIFY_ARE_EQUAL(native::NoteDataAssignablePerNoteController, classify({ 0x40103C01, 0x80000000 }).NoteData);
    VERIFY_ARE_EQUAL(native::NoteDataPerNotePitchBend, classify({ 0x40603C00, 0x80000000 }).NoteData);
    VERIFY_IS_TRUE(classify({ 0x40903C00, 0x00000000 }).IsNoteOn);

    // Relative controllers, per-note management, other message types and the wrong size.
    VERIFY_IS_TRUE(classify({ 0x40400000, 0x80000000 }).Kind == native::ReportPacketKind::Invalid);
    VERIFY_IS_TRUE(classify({ 0x40500000, 0x80000000 }).Kind == native::ReportPacketKind::Invalid);
    VERIFY_IS_TRUE(classify({ 0x40F03C00, 0x00000000 }).Kind == native::ReportPacketKind::Invalid);
    VERIFY_IS_TRUE(classify({ 0x40B00700 }).Kind == native::ReportPacketKind::Invalid);
    VERIFY_IS_TRUE(classify({ 0x30167E00, 0x0D430202 }).Kind == native::ReportPacketKind::Invalid);
    VERIFY_IS_TRUE(classify({ 0x00100000 }).Kind == native::ReportPacketKind::Invalid);
    VERIFY_IS_TRUE(classify({ 0xF0000000, 0, 0, 0 }).Kind == native::ReportPacketKind::Invalid);
}

void MidiCiReportTests::TestMidiCiReportValidatorAcceptsTheExample()
{
    native::ReportPacketValidator validator{ OneGroupScope(0, 0x0001, 0, 0x12, 0) };

    VERIFY_IS_TRUE(Accept(validator, { 0x40B00700, 0xFFFFFFFF }));
    VERIFY_IS_TRUE(Accept(validator, { 0x40B00A00, 0x80000000 }));
    VERIFY_IS_TRUE(Accept(validator, { 0x40C00000, 0x05000000 }));
    VERIFY_IS_TRUE(validator.Finish());
}

void MidiCiReportTests::TestMidiCiReportValidatorRejectsOutOfScope()
{
    auto const scope = OneGroupScope(0, 0x0001, 0, native::ChannelControllerControlChange, 0);

    {
        // Another channel.
        native::ReportPacketValidator validator{ scope };
        VERIFY_IS_FALSE(Accept(validator, { 0x40B10700, 0xFFFFFFFF }));
        VERIFY_IS_FALSE(validator.Finish());
    }
    {
        // Another group.
        native::ReportPacketValidator validator{ scope };
        VERIFY_IS_FALSE(Accept(validator, { 0x41B00700, 0xFFFFFFFF }));
    }
    {
        // A family that wasn't selected.
        native::ReportPacketValidator validator{ scope };
        VERIFY_IS_FALSE(Accept(validator, { 0x40C00000, 0x05000000 }));
    }
    {
        // System state without System selected.
        native::ReportPacketValidator validator{ scope };
        VERIFY_IS_FALSE(Accept(validator, { 0x10F21020 }));
    }
    {
        // The two Channel Voice protocols in one group. Once refused, nothing more is accepted.
        native::ReportPacketValidator validator{ scope };
        VERIFY_IS_TRUE(Accept(validator, { 0x40B00700, 0xFFFFFFFF }));
        VERIFY_IS_FALSE(Accept(validator, { 0x20B00A40 }));
        VERIFY_IS_FALSE(Accept(validator, { 0x40B00A00, 0x80000000 }));
        VERIFY_IS_FALSE(validator.Finish());
    }
    {
        // Each group has its own protocol.
        native::ReportScope two{};
        two.Groups[0] = OneGroupScope(0, 0x0001, 0, native::ChannelControllerControlChange, 0).Groups[0];
        two.Groups[1] = OneGroupScope(1, 0x0001, 0, native::ChannelControllerControlChange, 0).Groups[0];
        two.GroupCount = 2;

        native::ReportPacketValidator validator{ two };
        VERIFY_IS_TRUE(Accept(validator, { 0x40B00700, 0xFFFFFFFF }));
        VERIFY_IS_TRUE(Accept(validator, { 0x21B00740 }));
        VERIFY_IS_TRUE(validator.Finish());
    }
}

void MidiCiReportTests::TestMidiCiReportValidatorNeedsPairedNotes()
{
    auto const scope = OneGroupScope(0, 0x0003, 0, 0, native::NoteDataNotes);

    {
        native::ReportPacketValidator validator{ scope };
        VERIFY_IS_TRUE(Accept(validator, { 0x40903C00, 0x80000000 }));
        VERIFY_IS_FALSE(validator.Finish());
        VERIFY_IS_TRUE(Accept(validator, { 0x40803C00, 0x00000000 }));
        VERIFY_IS_TRUE(validator.Finish());
    }
    {
        // A Note Off on another channel doesn't release it.
        native::ReportPacketValidator validator{ scope };
        VERIFY_IS_TRUE(Accept(validator, { 0x20903C40 }));
        VERIFY_IS_TRUE(Accept(validator, { 0x20813C00 }));
        VERIFY_IS_FALSE(validator.Finish());
    }
    {
        // MIDI 1.0 velocity 0 is a Note Off.
        native::ReportPacketValidator validator{ scope };
        VERIFY_IS_TRUE(Accept(validator, { 0x20903C40 }));
        VERIFY_IS_TRUE(Accept(validator, { 0x20903C00 }));
        VERIFY_IS_TRUE(validator.Finish());
    }
}

void MidiCiReportTests::TestMidiCiReportValidatorAllowsCompoundSequences()
{
    {
        // Bank Select MSB and LSB with a Program Change, without the ordinary CC family.
        native::ReportPacketValidator validator{ OneGroupScope(0, 0x0001, 0, native::ChannelControllerProgramChange, 0) };
        VERIFY_IS_TRUE(Accept(validator, { 0x20B00001 }));
        VERIFY_IS_TRUE(Accept(validator, { 0x20B02002 }));
        VERIFY_IS_TRUE(Accept(validator, { 0x20C00500 }));
        VERIFY_IS_FALSE(Accept(validator, { 0x20B00764 }));
    }
    {
        // An RPN selection, data entry and null selection.
        native::ReportPacketValidator validator{ OneGroupScope(0, 0x0001, 0, native::ChannelControllerRegistered, 0) };
        VERIFY_IS_TRUE(Accept(validator, { 0x20B06500 }));
        VERIFY_IS_TRUE(Accept(validator, { 0x20B06400 }));
        VERIFY_IS_TRUE(Accept(validator, { 0x20B00602 }));
        VERIFY_IS_TRUE(Accept(validator, { 0x20B02600 }));
        VERIFY_IS_TRUE(Accept(validator, { 0x20B0657F }));
        VERIFY_IS_TRUE(Accept(validator, { 0x20B0647F }));
        VERIFY_IS_TRUE(validator.Finish());
    }
    {
        // NRPN selectors aren't allowed for a registered-only request.
        native::ReportPacketValidator validator{ OneGroupScope(0, 0x0001, 0, native::ChannelControllerRegistered, 0) };
        VERIFY_IS_FALSE(Accept(validator, { 0x20B06300 }));
    }
}

void MidiCiReportTests::TestMidiCiReportCallPlanning()
{
    constexpr uint32_t FramingWords{ 6 };
    std::vector<uint32_t> calls{};

    // 336 two-word state messages fit in one 684-word call with Begin and End.
    std::vector<uint8_t> units(336, 2);
    VERIFY_IS_TRUE(native::PlanReportCalls(684, FramingWords, units.data(), units.size(), FramingWords, calls));
    VERIFY_ARE_EQUAL((size_t)1, calls.size());
    VERIFY_ARE_EQUAL((uint32_t)684, calls[0]);

    // 337 need two. End goes alone rather than splitting a message.
    units.assign(337, 2);
    VERIFY_IS_TRUE(native::PlanReportCalls(684, FramingWords, units.data(), units.size(), FramingWords, calls));
    VERIFY_ARE_EQUAL((size_t)2, calls.size());
    VERIFY_ARE_EQUAL((uint32_t)680, calls[0]);
    VERIFY_ARE_EQUAL((uint32_t)6, calls[1]);

    // The specification's seven-call case: 2,048 two-word messages.
    units.assign(2048, 2);
    VERIFY_IS_TRUE(native::PlanReportCalls(684, FramingWords, units.data(), units.size(), FramingWords, calls));
    std::vector<uint32_t> const expected{ 684, 684, 684, 684, 684, 682, 6 };
    VERIFY_ARE_EQUAL(expected.size(), calls.size());
    for (size_t i = 0; i < expected.size(); i++)
    {
        VERIFY_ARE_EQUAL(expected[i], calls[i]);
    }

    // A smaller limit never splits a two-word message.
    units.assign(5, 2);
    VERIFY_IS_TRUE(native::PlanReportCalls(7, FramingWords, units.data(), units.size(), FramingWords, calls));
    std::vector<uint32_t> const smallSplit{ 6, 6, 4, 6 };
    VERIFY_ARE_EQUAL(smallSplit.size(), calls.size());
    for (size_t i = 0; i < smallSplit.size(); i++)
    {
        VERIFY_ARE_EQUAL(smallSplit[i], calls[i]);
    }

    // Mixed sizes.
    std::vector<uint8_t> const mixed{ 1, 2, 1, 1, 2 };
    VERIFY_IS_TRUE(native::PlanReportCalls(9, FramingWords, mixed.data(), mixed.size(), FramingWords, calls));
    std::vector<uint32_t> const mixedExpected{ 9, 4, 6 };
    VERIFY_ARE_EQUAL(mixedExpected.size(), calls.size());
    for (size_t i = 0; i < mixedExpected.size(); i++)
    {
        VERIFY_ARE_EQUAL(mixedExpected[i], calls[i]);
    }

    // An empty report is Begin and End.
    VERIFY_IS_TRUE(native::PlanReportCalls(684, FramingWords, nullptr, 0, FramingWords, calls));
    VERIFY_ARE_EQUAL((size_t)1, calls.size());
    VERIFY_ARE_EQUAL((uint32_t)12, calls[0]);

    // A framing message that can't fit fails before anything is planned.
    VERIFY_IS_FALSE(native::PlanReportCalls(5, FramingWords, nullptr, 0, FramingWords, calls));
    VERIFY_IS_TRUE(calls.empty());
    VERIFY_IS_FALSE(native::PlanReportCalls(0, FramingWords, nullptr, 0, FramingWords, calls));

    units.assign(3, 2);
    units[1] = 8;
    VERIFY_IS_FALSE(native::PlanReportCalls(7, FramingWords, units.data(), units.size(), FramingWords, calls));
    VERIFY_IS_TRUE(calls.empty());
}

void MidiCiReportTests::TestMidiCiReportDecisionBudget()
{
    VERIFY_ARE_EQUAL((uint64_t)2000, native::ReportDecisionBudgetMilliseconds);
    VERIFY_ARE_EQUAL((uint64_t)12000, native::ReportDecisionDeadline(10000));
    VERIFY_ARE_EQUAL(UINT64_MAX, native::ReportDecisionDeadline(UINT64_MAX - 5));

    VERIFY_IS_FALSE(native::ReportDecisionExpired(11999, native::ReportDecisionDeadline(10000)));
    VERIFY_IS_TRUE(native::ReportDecisionExpired(12000, native::ReportDecisionDeadline(10000)));

    VERIFY_ARE_EQUAL((uint32_t)65536, native::MaximumReportMessageCount);
}
