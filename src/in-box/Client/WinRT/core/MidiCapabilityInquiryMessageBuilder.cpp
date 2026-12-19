// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiCapabilityInquiryMessageBuilder.h"

// Everything below is consumed here, so the implementation headers are needed as well as the
// projections.
#include "MidiSystemExclusive7MessageBuilder.h"

#include "MidiCiMessage.h"
#include "MidiCiPropertyData.h"
#include "Feature_Servicing_MIDICIApiGapClosure.h"

#include "CapabilityInquiry.MidiCapabilityInquiryMessageBuilder.g.cpp"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        namespace native = ::WindowsMidiServicesCapabilityInquiry;

        // Big enough for the largest message any builder here produces in one piece. Property
        // exchange chunks are sized against what the destination declared it can receive, which is
        // checked against this before anything is written.
        constexpr size_t MaximumMessageByteCount = 0x4100;

        foundation::Collections::IVector<midi2::MidiMessage64> EmptyMessageList() noexcept
        {
            try
            {
                return winrt::single_threaded_vector<midi2::MidiMessage64>();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }

        uint32_t MuidValue(_In_ ci::MidiUniqueId const& id) noexcept
        {
            return id == nullptr ? 0 : id.AsCombined28BitValue();
        }

        // An empty body can be valid. Let the builder reject a failed read, even if the
        // bytes already read would make a valid message on their own.
        std::vector<uint8_t> ToByteVector(
            _In_ foundation::Collections::IIterable<uint8_t> const& source)
        {
            std::vector<uint8_t> bytes{};

            try
            {
                if (source != nullptr)
                {
                    for (auto const value : source)
                    {
                        bytes.push_back(value);
                    }
                }
            }
            catch (...)
            {
                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    throw;
                }
                else
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            }

            return bytes;
        }

        // A header travels as seven bit text. JSON's own structural characters are all ASCII, so
        // anything above that can only be inside a string, where a six character escape is both
        // valid JSON and within the range a system exclusive message can carry. Escaping each UTF-16
        // unit separately is correct for a surrogate pair too.
        std::vector<uint8_t> ToHeaderBytes(_In_ json::JsonObject const& header)
        {
            std::vector<uint8_t> bytes{};

            try
            {
                if (header == nullptr)
                {
                    return bytes;
                }

                auto const text = header.Stringify();

                for (auto const character : std::wstring_view{ text })
                {
                    if (character < 0x80)
                    {
                        bytes.push_back(static_cast<uint8_t>(character));
                    }
                    else
                    {
                        auto const escape = std::format("\\u{:04x}", static_cast<uint16_t>(character));

                        for (auto const escapeCharacter : escape)
                        {
                            bytes.push_back(static_cast<uint8_t>(escapeCharacter));
                        }
                    }
                }
            }
            catch (...)
            {
                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    throw;
                }
                else
                {
                    LOG_CAUGHT_EXCEPTION();
                    return {};
                }
            }

            return bytes;
        }

        foundation::Collections::IVector<midi2::MidiMessage64> ToUmpMessages(
            _In_ internal::MidiTimestamp const timestamp,
            _In_ midi2::MidiGroup const& group,
            _In_reads_(byteCount) uint8_t const* const payload,
            _In_ size_t const byteCount) noexcept
        {
            try
            {
                if (payload == nullptr || byteCount == 0)
                {
                    return EmptyMessageList();
                }

                auto data = winrt::single_threaded_vector<uint8_t>();

                for (size_t i = 0; i < byteCount; i++)
                {
                    data.Append(payload[i]);
                }

                return msgs::implementation::MidiSystemExclusive7MessageBuilder::
                    BuildSystemExclusive7Messages(timestamp, group, data);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return EmptyMessageList();
            }
        }

        // Fills in the parts of a discovery message that a discovery and its reply share.
        void FillDiscoveryFields(
            _Inout_ native::DiscoveryReplyFields& fields,
            _In_ midi2enum::MidiDeclaredDeviceIdentity const& identity,
            _In_ ci::MidiCapabilityInquiryCategories const supportedCategories,
            _In_ uint32_t const receivableMaximumSystemExclusiveSize,
            _In_ uint8_t const outputPathId) noexcept
        {
            if (identity != nullptr)
            {
                auto const systemExclusiveId = identity.SystemExclusiveId();

                if (systemExclusiveId.size() >= 3)
                {
                    fields.ManufacturerSysExId[0] = systemExclusiveId[0];
                    fields.ManufacturerSysExId[1] = systemExclusiveId[1];
                    fields.ManufacturerSysExId[2] = systemExclusiveId[2];
                }

                fields.DeviceFamily = static_cast<uint16_t>(
                    identity.DeviceFamilyLsb() | (identity.DeviceFamilyMsb() << 7));

                fields.DeviceFamilyModelNumber = static_cast<uint16_t>(
                    identity.DeviceFamilyModelNumberLsb() | (identity.DeviceFamilyModelNumberMsb() << 7));

                auto const revision = identity.SoftwareRevisionLevel();

                if (revision.size() >= 4)
                {
                    fields.SoftwareRevisionLevel[0] = revision[0];
                    fields.SoftwareRevisionLevel[1] = revision[1];
                    fields.SoftwareRevisionLevel[2] = revision[2];
                    fields.SoftwareRevisionLevel[3] = revision[3];
                }
            }

            fields.CapabilityCategories = static_cast<uint8_t>(supportedCategories) & 0x7F;
            fields.ReceivableMaximumSysExSize = receivableMaximumSystemExclusiveSize;
            fields.OutputPathId = outputPathId;
        }

        void FillProfileId(
            _Out_writes_(5) uint8_t* const destination,
            _In_ ci::MidiProfileId const& profileId) noexcept
        {
            if (profileId == nullptr)
            {
                destination[0] = 0;
                destination[1] = 0;
                destination[2] = 0;
                destination[3] = 0;
                destination[4] = 0;

                return;
            }

            destination[0] = profileId.IdByte1();
            destination[1] = profileId.IdByte2();
            destination[2] = profileId.IdByte3();
            destination[3] = profileId.IdByte4();
            destination[4] = profileId.IdByte5();
        }

        // The profile messages that differ only in which fields they carry all go through here.
        foundation::Collections::IVector<midi2::MidiMessage64> BuildProfileMessageInternal(
            _In_ internal::MidiTimestamp const timestamp,
            _In_ midi2::MidiGroup const& group,
            _In_ native::MessageType const messageType,
            _In_ uint8_t const deviceId,
            _In_ ci::MidiUniqueId const& sourceMuid,
            _In_ uint32_t const destinationMuid,
            _In_ ci::MidiProfileId const& profileId,
            _In_ uint16_t const channelCount,
            _In_ uint8_t const inquiryTarget,
            _In_ std::vector<uint8_t> const& data) noexcept
        {
            try
            {
                native::ProfileMessageFields fields{};

                fields.Type = messageType;
                fields.DeviceId = deviceId;
                fields.SourceMuid = MuidValue(sourceMuid);
                fields.DestinationMuid = destinationMuid;
                fields.ChannelCount = channelCount;
                fields.InquiryTarget = inquiryTarget;
                fields.Data = data.empty() ? nullptr : data.data();
                fields.DataByteCount = static_cast<uint32_t>(data.size());

                FillProfileId(fields.ProfileId, profileId);

                std::vector<uint8_t> buffer(
                    native::CommonHeaderByteCount + native::ProfileIdByteCount + 8 + data.size());

                auto const written = native::BuildProfileMessage(fields, buffer.data(), buffer.size());

                return ToUmpMessages(timestamp, group, buffer.data(), written);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return EmptyMessageList();
            }
        }

        foundation::Collections::IVector<midi2::MidiMessage64> BuildAcknowledgmentInternal(
            _In_ internal::MidiTimestamp const timestamp,
            _In_ midi2::MidiGroup const& group,
            _In_ native::MessageType const messageType,
            _In_ uint8_t const deviceId,
            _In_ ci::MidiUniqueId const& sourceMuid,
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ ci::MidiCapabilityInquiryMessageType const originalMessageType,
            _In_ uint8_t const statusCode,
            _In_ uint8_t const statusData,
            _In_ foundation::Collections::IIterable<uint8_t> const& statusDetails,
            _In_ winrt::hstring const& statusMessage,
            _In_ uint32_t const maximumSystemExclusiveSize = 0) noexcept
        {
            try
            {
                native::AcknowledgmentFields fields{};

                fields.OriginalMessageType = static_cast<uint8_t>(originalMessageType);
                fields.StatusCode = statusCode;
                fields.StatusData = statusData;

                auto const details = ToByteVector(statusDetails);

                for (size_t i = 0; i < details.size() && i < 5; i++)
                {
                    fields.Details[i] = details[i];
                }

                std::vector<uint8_t> text{};

                if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
                {
                    // Escaped as M2-101-UM section 5.10.4 describes, and cut short at a whole
                    // character when it doesn't fit, either in the field or in what the receiver
                    // can take.
                    auto limit = static_cast<size_t>(0x3FFF);

                    if (maximumSystemExclusiveSize != 0)
                    {
                        limit = native::AcknowledgmentMessageTextByteLimit(maximumSystemExclusiveSize);
                    }

                    std::vector<char> escaped(limit);

                    auto const escapedCount = native::EscapeAcknowledgmentMessageText(
                        reinterpret_cast<char16_t const*>(statusMessage.c_str()),
                        statusMessage.size(),
                        escaped.data(),
                        escaped.size());

                    text.assign(escaped.begin(), escaped.begin() + escapedCount);
                }
                else
                {
                    // Text goes on the wire as seven bit bytes. A character outside that range is
                    // refused rather than truncated, because a garbled explanation of a failure is
                    // worse than none.
                    for (auto const character : std::wstring_view{ statusMessage })
                    {
                        if (character > 0x7F)
                        {
                            return EmptyMessageList();
                        }

                        text.push_back(static_cast<uint8_t>(character));
                    }

                    if (text.size() > 0x3FFF)
                    {
                        return EmptyMessageList();
                    }
                }

                std::vector<uint8_t> buffer(native::AcknowledgmentFixedByteCount + text.size());

                auto const written = native::BuildAcknowledgment(
                    messageType,
                    deviceId,
                    MuidValue(sourceMuid),
                    MuidValue(destinationMuid),
                    fields,
                    text.empty() ? nullptr : text.data(),
                    static_cast<uint16_t>(text.size()),
                    buffer.data(),
                    buffer.size());

                return ToUmpMessages(timestamp, group, buffer.data(), written);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return EmptyMessageList();
            }
        }

        // Sets up the chunker both the builder and the chunk count use, so the two can never
        // disagree about how many chunks a transfer takes.
        bool PlanPropertyChunks(
            _In_ native::PropertyReplyChunker& chunker,
            _In_ std::vector<uint8_t> const& header,
            _In_ std::vector<uint8_t> const& body,
            _In_ uint32_t const destinationMaximumSystemExclusiveSize) noexcept
        {
            auto maximumSize = static_cast<size_t>(destinationMaximumSystemExclusiveSize);

            // A device which said nothing still has to accept the minimum the specification
            // requires of anything doing property exchange.
            if (maximumSize == 0)
            {
                maximumSize = MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize();
            }

            if (maximumSize > MaximumMessageByteCount)
            {
                maximumSize = MaximumMessageByteCount;
            }

            if (header.size() > 0x3FFF)
            {
                return false;
            }

            chunker.Resource = body.empty() ? nullptr : body.data();
            chunker.ResourceByteCount = body.size();
            chunker.Header = header.empty() ? nullptr : header.data();
            chunker.HeaderByteCount = static_cast<uint16_t>(header.size());

            return chunker.Plan(maximumSize);
        }
    }


    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildDiscovery(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        midi2enum::MidiDeclaredDeviceIdentity const& identity,
        ci::MidiCapabilityInquiryCategories const supportedCategories,
        uint32_t const receivableMaximumSystemExclusiveSize,
        uint8_t const outputPathId) noexcept
    {
        try
        {
            native::DiscoveryReplyFields fields{};

            fields.SourceMuid = MuidValue(sourceMuid);

            FillDiscoveryFields(
                fields, identity, supportedCategories,
                receivableMaximumSystemExclusiveSize, outputPathId);

            uint8_t buffer[native::DiscoveryByteCount]{};

            auto const written = native::BuildDiscovery(fields, buffer, sizeof(buffer));

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildDiscoveryReply(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        midi2enum::MidiDeclaredDeviceIdentity const& identity,
        ci::MidiCapabilityInquiryCategories const supportedCategories,
        uint32_t const receivableMaximumSystemExclusiveSize,
        uint8_t const outputPathId,
        uint8_t const functionBlockNumber) noexcept
    {
        try
        {
            native::DiscoveryReplyFields fields{};

            fields.SourceMuid = MuidValue(sourceMuid);
            fields.DestinationMuid = MuidValue(destinationMuid);
            fields.FunctionBlockNumber = functionBlockNumber;

            FillDiscoveryFields(
                fields, identity, supportedCategories,
                receivableMaximumSystemExclusiveSize, outputPathId);

            uint8_t buffer[native::DiscoveryReplyByteCount]{};

            auto const written = native::BuildDiscoveryReply(fields, buffer, sizeof(buffer));

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildInvalidateMuid(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& muidToInvalidate) noexcept
    {
        try
        {
            uint8_t buffer[native::InvalidateMuidByteCount]{};

            auto const written = native::BuildInvalidateMuid(
                MuidValue(sourceMuid), MuidValue(muidToInvalidate), buffer, sizeof(buffer));

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildEndpointInquiry(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const status) noexcept
    {
        try
        {
            uint8_t buffer[native::EndpointInquiryByteCount]{};

            auto const written = native::BuildEndpointInquiry(
                MuidValue(sourceMuid), MuidValue(destinationMuid), status, buffer, sizeof(buffer));

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildEndpointReply(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const status,
        foundation::Collections::IIterable<uint8_t> const& information) noexcept
    {
        try
        {
            auto const data = ToByteVector(information);

            if (data.size() > 0x3FFF)
            {
                return EmptyMessageList();
            }

            if (status == native::EndpointStatusProductInstanceId &&
                !native::ProductInstanceIdIsValid(data.data(), data.size()))
            {
                return EmptyMessageList();
            }

            std::vector<uint8_t> buffer(native::EndpointReplyFixedByteCount + data.size());

            auto const written = native::BuildEndpointReply(
                MuidValue(sourceMuid), MuidValue(destinationMuid), status,
                data.data(), static_cast<uint16_t>(data.size()), buffer.data(), buffer.size());

            return ToUmpMessages(timestamp, group, buffer.data(), written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildAck(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiCapabilityInquiryMessageType const originalMessageType,
        uint8_t const statusCode,
        uint8_t const statusData,
        foundation::Collections::IIterable<uint8_t> const& statusDetails,
        winrt::hstring const& statusMessage) noexcept
    {
        return BuildAcknowledgmentInternal(
            timestamp, group, native::MessageType::Ack, deviceId, sourceMuid, destinationMuid,
            originalMessageType, statusCode, statusData, statusDetails, statusMessage);
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildNak(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiCapabilityInquiryMessageType const originalMessageType,
        uint8_t const statusCode,
        uint8_t const statusData,
        foundation::Collections::IIterable<uint8_t> const& statusDetails,
        winrt::hstring const& statusMessage) noexcept
    {
        return BuildAcknowledgmentInternal(
            timestamp, group, native::MessageType::Nak, deviceId, sourceMuid, destinationMuid,
            originalMessageType, statusCode, statusData, statusDetails, statusMessage);
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::InternalBuildAcknowledgmentForReceiver(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        bool const isNegative,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiCapabilityInquiryMessageType const originalMessageType,
        uint8_t const statusCode,
        uint8_t const statusData,
        foundation::Collections::IIterable<uint8_t> const& statusDetails,
        winrt::hstring const& statusMessage,
        uint32_t const receiverMaximumSystemExclusiveSize) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return EmptyMessageList();
        }

        auto maximumSize = receiverMaximumSystemExclusiveSize;

        // A receiver that declared nothing still has to take the minimum MIDI-CI requires.
        if (maximumSize == 0)
        {
            maximumSize = MinimumReceivableSystemExclusiveSize();
        }

        return BuildAcknowledgmentInternal(
            timestamp, group, isNegative ? native::MessageType::Nak : native::MessageType::Ack,
            deviceId, sourceMuid, destinationMuid,
            originalMessageType, statusCode, statusData, statusDetails, statusMessage, maximumSize);
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildPropertyExchangeCapabilitiesInquiry(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const maximumSimultaneousRequests,
        uint8_t const messageVersion) noexcept
    {
        try
        {
            // The inquiry and its reply are the same shape, so the builder for the reply writes
            // both and only the sub id differs.
            uint8_t buffer[native::PropertyExchangeCapabilitiesByteCount]{};

            auto const written = native::BuildPropertyExchangeCapabilitiesReply(
                MuidValue(sourceMuid), MuidValue(destinationMuid),
                maximumSimultaneousRequests, buffer, sizeof(buffer), messageVersion);

            if (written == 0)
            {
                return EmptyMessageList();
            }

            buffer[native::OffsetSubId2] =
                static_cast<uint8_t>(native::MessageType::PropertyExchangeCapabilitiesInquiry);

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildPropertyExchangeCapabilitiesReply(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const maximumSimultaneousRequests,
        uint8_t const messageVersion) noexcept
    {
        try
        {
            uint8_t buffer[native::PropertyExchangeCapabilitiesByteCount]{};

            auto const written = native::BuildPropertyExchangeCapabilitiesReply(
                MuidValue(sourceMuid), MuidValue(destinationMuid),
                maximumSimultaneousRequests, buffer, sizeof(buffer), messageVersion);

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildPropertyGetDataInquiry(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const requestId,
        json::JsonObject const& header) noexcept
    {
        // A get carries no body, so it is always one chunk and the destination's size never
        // matters.
        return BuildPropertyMessage(
            timestamp, group, ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiry,
            sourceMuid, destinationMuid, requestId, header, nullptr, 0);
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildPropertyMessage(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiCapabilityInquiryMessageType const messageType,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const requestId,
        json::JsonObject const& header,
        foundation::Collections::IIterable<uint8_t> const& body,
        uint32_t const destinationMaximumSystemExclusiveSize) noexcept
    {
        try
        {
            auto const nativeType = static_cast<native::MessageType>(messageType);

            if (!native::MessageTypeCarriesPropertyExchangeData(nativeType))
            {
                return EmptyMessageList();
            }

            auto const headerBytes = ToHeaderBytes(header);
            auto const bodyBytes = ToByteVector(body);

            native::PropertyReplyChunker chunker{};

            chunker.Type = nativeType;

            if (!PlanPropertyChunks(chunker, headerBytes, bodyBytes, destinationMaximumSystemExclusiveSize))
            {
                return EmptyMessageList();
            }

            auto messages = winrt::single_threaded_vector<midi2::MidiMessage64>();

            std::vector<uint8_t> buffer(MaximumMessageByteCount);

            for (uint16_t chunkNumber = 1; chunkNumber <= chunker.ChunkCount; chunkNumber++)
            {
                auto const written = chunker.BuildChunk(
                    chunkNumber,
                    MuidValue(sourceMuid),
                    MuidValue(destinationMuid),
                    requestId,
                    buffer.data(),
                    buffer.size());

                if (written == 0)
                {
                    return EmptyMessageList();
                }

                // Each chunk is its own system exclusive transfer, so the packets of one chunk
                // start and end within it and the chunks can simply follow one another.
                auto const chunkMessages = ToUmpMessages(timestamp, group, buffer.data(), written);

                if (chunkMessages == nullptr || chunkMessages.Size() == 0)
                {
                    return EmptyMessageList();
                }

                for (auto const& message : chunkMessages)
                {
                    messages.Append(message);
                }
            }

            return messages;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    uint16_t MidiCapabilityInquiryMessageBuilder::GetPropertyChunkCount(
        json::JsonObject const& header,
        uint32_t const bodyByteCount,
        uint32_t const destinationMaximumSystemExclusiveSize) noexcept
    {
        try
        {
            auto const headerBytes = ToHeaderBytes(header);

            // Only the size of the body matters here, so it is not worth asking the caller for the
            // bytes themselves just to count them.
            std::vector<uint8_t> body(bodyByteCount);

            native::PropertyReplyChunker chunker{};

            if (!PlanPropertyChunks(chunker, headerBytes, body, destinationMaximumSystemExclusiveSize))
            {
                return 0;
            }

            return chunker.ChunkCount;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return 0;
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProfileInquiry(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        return BuildProfileMessageInternal(
            timestamp, group, native::MessageType::ProfileInquiry, deviceId,
            sourceMuid, MuidValue(destinationMuid), nullptr, 0, 0, {});
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProfileInquiryReply(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        foundation::Collections::IIterable<ci::MidiProfileId> const& enabledProfiles,
        foundation::Collections::IIterable<ci::MidiProfileId> const& disabledProfiles) noexcept
    {
        try
        {
            auto flatten = [](foundation::Collections::IIterable<ci::MidiProfileId> const& source)
            {
                std::vector<uint8_t> bytes{};

                if (source != nullptr)
                {
                    for (auto const& profileId : source)
                    {
                        if (profileId == nullptr)
                        {
                            continue;
                        }

                        uint8_t id[native::ProfileIdByteCount]{};

                        FillProfileId(id, profileId);

                        bytes.insert(bytes.end(), std::begin(id), std::end(id));
                    }
                }

                return bytes;
            };

            auto const enabled = flatten(enabledProfiles);
            auto const disabled = flatten(disabledProfiles);

            auto const enabledCount = enabled.size() / native::ProfileIdByteCount;
            auto const disabledCount = disabled.size() / native::ProfileIdByteCount;

            if (enabledCount > 0x3FFF || disabledCount > 0x3FFF)
            {
                return EmptyMessageList();
            }

            std::vector<uint8_t> buffer(
                native::CommonHeaderByteCount + 4 + enabled.size() + disabled.size());

            auto const written = native::BuildProfileInquiryReply(
                deviceId,
                MuidValue(sourceMuid),
                MuidValue(destinationMuid),
                enabled.empty() ? nullptr : enabled.data(),
                static_cast<uint16_t>(enabledCount),
                disabled.empty() ? nullptr : disabled.data(),
                static_cast<uint16_t>(disabledCount),
                buffer.data(),
                buffer.size());

            return ToUmpMessages(timestamp, group, buffer.data(), written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildSetProfileOn(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiProfileId const& profileId,
        uint16_t const channelCount) noexcept
    {
        return BuildProfileMessageInternal(
            timestamp, group, native::MessageType::SetProfileOn, deviceId,
            sourceMuid, MuidValue(destinationMuid), profileId, channelCount, 0, {});
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildSetProfileOff(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiProfileId const& profileId) noexcept
    {
        // The two bytes where Set Profile On asks for channels are reserved here, and zero.
        return BuildProfileMessageInternal(
            timestamp, group, native::MessageType::SetProfileOff, deviceId,
            sourceMuid, MuidValue(destinationMuid), profileId, 0, 0, {});
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProfileEnabledReport(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiProfileId const& profileId,
        uint16_t const channelCount) noexcept
    {
        return BuildProfileMessageInternal(
            timestamp, group, native::MessageType::ProfileEnabledReport, deviceId,
            sourceMuid, native::MuidBroadcast, profileId, channelCount, 0, {});
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProfileDisabledReport(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiProfileId const& profileId,
        uint16_t const channelCount) noexcept
    {
        return BuildProfileMessageInternal(
            timestamp, group, native::MessageType::ProfileDisabledReport, deviceId,
            sourceMuid, native::MuidBroadcast, profileId, channelCount, 0, {});
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProfileAddedReport(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiProfileId const& profileId) noexcept
    {
        return BuildProfileMessageInternal(
            timestamp, group, native::MessageType::ProfileAddedReport, deviceId,
            sourceMuid, native::MuidBroadcast, profileId, 0, 0, {});
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProfileRemovedReport(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiProfileId const& profileId) noexcept
    {
        return BuildProfileMessageInternal(
            timestamp, group, native::MessageType::ProfileRemovedReport, deviceId,
            sourceMuid, native::MuidBroadcast, profileId, 0, 0, {});
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProfileDetailsInquiry(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiProfileId const& profileId,
        uint8_t const inquiryTarget) noexcept
    {
        return BuildProfileMessageInternal(
            timestamp, group, native::MessageType::ProfileDetailsInquiry, deviceId,
            sourceMuid, MuidValue(destinationMuid), profileId, 0, inquiryTarget, {});
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProfileDetailsReply(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiProfileId const& profileId,
        uint8_t const inquiryTarget,
        foundation::Collections::IIterable<uint8_t> const& inquiryTargetData) noexcept
    {
        try
        {
            auto const data = ToByteVector(inquiryTargetData);

            if (data.size() > 0x3FFF)
            {
                return EmptyMessageList();
            }

            return BuildProfileMessageInternal(
                timestamp, group, native::MessageType::ProfileDetailsInquiryReply, deviceId,
                sourceMuid, MuidValue(destinationMuid), profileId, 0, inquiryTarget, data);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProfileSpecificData(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiProfileId const& profileId,
        foundation::Collections::IIterable<uint8_t> const& data) noexcept
    {
        try
        {
            return BuildProfileMessageInternal(
                timestamp, group, native::MessageType::ProfileSpecificData, deviceId,
                sourceMuid, MuidValue(destinationMuid), profileId, 0, 0, ToByteVector(data));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildFromSystemExclusiveData(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        foundation::Collections::IIterable<uint8_t> const& data) noexcept
    {
        try
        {
            return msgs::implementation::MidiSystemExclusive7MessageBuilder::
                BuildSystemExclusive7Messages(timestamp, group, data);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }


    // ------------------------------------------------------------------------------------ process inquiry

    namespace
    {
        constexpr uint32_t SystemMessageBits{ 0x07 };
        constexpr uint32_t ChannelControllerMessageBits{ 0x3F };
        constexpr uint32_t NoteDataMessageBits{ 0x1F };

        constexpr uint8_t DeviceIdGroup{ 0x7E };
        constexpr uint8_t DeviceIdHighestChannel{ 0x0F };

        bool IsUsableMuid(_In_ ci::MidiUniqueId const& id) noexcept
        {
            if (id == nullptr)
            {
                return false;
            }

            try
            {
                return id.AsCombined28BitValue() <= native::MuidMaxValue;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }

        bool AreUsableAddresses(
            _In_ midi2::MidiGroup const& group,
            _In_ ci::MidiUniqueId const& sourceMuid,
            _In_ ci::MidiUniqueId const& destinationMuid) noexcept
        {
            return group != nullptr && IsUsableMuid(sourceMuid) && IsUsableMuid(destinationMuid);
        }

        bool IsMidiMessageReportDeviceId(_In_ uint8_t const deviceId) noexcept
        {
            return deviceId <= DeviceIdHighestChannel ||
                deviceId == DeviceIdGroup ||
                deviceId == native::DeviceIdFunctionBlock;
        }

        // Every bit has to be one the specification defines, and system messages belong to the
        // whole function block rather than a channel or group.
        bool TryGetMidiMessageReportFields(
            _In_ uint8_t const deviceId,
            _In_ ci::MidiMessageReportSystemMessages const systemMessages,
            _In_ ci::MidiMessageReportChannelControllerMessages const channelControllerMessages,
            _In_ ci::MidiMessageReportNoteDataMessages const noteDataMessages,
            _Out_ native::MidiMessageReportFields& fields) noexcept
        {
            fields = {};

            auto const system = static_cast<uint32_t>(systemMessages);
            auto const channelController = static_cast<uint32_t>(channelControllerMessages);
            auto const noteData = static_cast<uint32_t>(noteDataMessages);

            if (!IsMidiMessageReportDeviceId(deviceId) ||
                (system & ~SystemMessageBits) != 0 ||
                (channelController & ~ChannelControllerMessageBits) != 0 ||
                (noteData & ~NoteDataMessageBits) != 0)
            {
                return false;
            }

            if (system != 0 && deviceId != native::DeviceIdFunctionBlock)
            {
                return false;
            }

            fields.SystemMessages = static_cast<uint8_t>(system);
            fields.ChannelControllerMessages = static_cast<uint8_t>(channelController);
            fields.NoteDataMessages = static_cast<uint8_t>(noteData);

            return true;
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProcessInquiryCapabilities(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        try
        {
            if (!AreUsableAddresses(group, sourceMuid, destinationMuid))
            {
                return EmptyMessageList();
            }

            uint8_t buffer[native::ProcessInquiryCapabilitiesByteCount]{};

            auto const written = native::BuildProcessInquiryCapabilities(
                MuidValue(sourceMuid), MuidValue(destinationMuid), buffer, sizeof(buffer));

            if (written != sizeof(buffer))
            {
                return EmptyMessageList();
            }

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildProcessInquiryCapabilitiesReply(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        bool const supportsMidiMessageReport) noexcept
    {
        try
        {
            if (!AreUsableAddresses(group, sourceMuid, destinationMuid))
            {
                return EmptyMessageList();
            }

            uint8_t buffer[native::ProcessInquiryCapabilitiesReplyByteCount]{};

            auto const features = supportsMidiMessageReport ?
                native::ProcessInquiryFeatureMidiMessageReport :
                static_cast<uint8_t>(0);

            auto const written = native::BuildProcessInquiryCapabilitiesReply(
                MuidValue(sourceMuid), MuidValue(destinationMuid), features, buffer, sizeof(buffer));

            if (written != sizeof(buffer))
            {
                return EmptyMessageList();
            }

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportInquiry(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiMessageReportDataControl const dataControl,
        ci::MidiMessageReportSystemMessages const systemMessages,
        ci::MidiMessageReportChannelControllerMessages const channelControllerMessages,
        ci::MidiMessageReportNoteDataMessages const noteDataMessages) noexcept
    {
        try
        {
            if (!AreUsableAddresses(group, sourceMuid, destinationMuid))
            {
                return EmptyMessageList();
            }

            if (dataControl != ci::MidiMessageReportDataControl::NoData &&
                dataControl != ci::MidiMessageReportDataControl::NonDefaultValuesOnly &&
                dataControl != ci::MidiMessageReportDataControl::Full)
            {
                return EmptyMessageList();
            }

            native::MidiMessageReportFields fields{};

            if (!TryGetMidiMessageReportFields(deviceId, systemMessages, channelControllerMessages, noteDataMessages, fields))
            {
                return EmptyMessageList();
            }

            fields.MessageDataControl = static_cast<uint8_t>(dataControl);

            uint8_t buffer[native::MidiMessageReportByteCount]{};

            auto const written = native::BuildMidiMessageReport(
                deviceId, MuidValue(sourceMuid), MuidValue(destinationMuid), fields, buffer, sizeof(buffer));

            if (written != sizeof(buffer))
            {
                return EmptyMessageList();
            }

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportReply(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid,
        ci::MidiMessageReportSystemMessages const systemMessages,
        ci::MidiMessageReportChannelControllerMessages const channelControllerMessages,
        ci::MidiMessageReportNoteDataMessages const noteDataMessages) noexcept
    {
        try
        {
            if (!AreUsableAddresses(group, sourceMuid, destinationMuid))
            {
                return EmptyMessageList();
            }

            native::MidiMessageReportFields fields{};

            if (!TryGetMidiMessageReportFields(deviceId, systemMessages, channelControllerMessages, noteDataMessages, fields))
            {
                return EmptyMessageList();
            }

            uint8_t buffer[native::MidiMessageReportReplyByteCount]{};

            auto const written = native::BuildMidiMessageReportReply(
                deviceId, MuidValue(sourceMuid), MuidValue(destinationMuid), fields, buffer, sizeof(buffer));

            if (written != sizeof(buffer))
            {
                return EmptyMessageList();
            }

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }

    _Use_decl_annotations_
    foundation::Collections::IVector<midi2::MidiMessage64>
    MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportEnd(
        internal::MidiTimestamp const timestamp,
        midi2::MidiGroup const& group,
        uint8_t const deviceId,
        ci::MidiUniqueId const& sourceMuid,
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        try
        {
            if (!AreUsableAddresses(group, sourceMuid, destinationMuid) ||
                !IsMidiMessageReportDeviceId(deviceId))
            {
                return EmptyMessageList();
            }

            uint8_t buffer[native::MidiMessageReportEndByteCount]{};

            auto const written = native::BuildMidiMessageReportEnd(
                deviceId, MuidValue(sourceMuid), MuidValue(destinationMuid), buffer, sizeof(buffer));

            if (written != sizeof(buffer))
            {
                return EmptyMessageList();
            }

            return ToUmpMessages(timestamp, group, buffer, written);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return EmptyMessageList();
        }
    }
}
