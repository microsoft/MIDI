// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

// Process Inquiry for an initiator: the capabilities inquiry and collecting a MIDI Message Report.

#include "pch.h"
#include "MidiCapabilityInquirySession.h"

#include "MidiUniqueId.h"
#include "MidiCapabilityInquiryMessage.h"
#include "MidiCapabilityInquiryMessageBuilder.h"
#include "MidiGroup.h"
#include "MidiProcessInquiryCapabilitiesResponse.h"
#include "MidiMessageReportResponse.h"

#include "MidiCiReport.h"

#include "Feature_Servicing_MIDICIApiGapClosure.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        namespace native = ::WindowsMidiServicesCapabilityInquiry;

        // Keys for report and capability requests, apart from every other key in the map.
        constexpr uint64_t ProcessInquiryKeyBase{ 0x2000000000000000ull };

        // Connections with a report being collected. Only one collection runs on a connection at
        // a time, whichever session started it, because state messages carry no MUID and two
        // collections on one connection couldn't tell their messages apart.
        std::mutex g_reportConnectionsLock;
        std::vector<winrt::guid> g_reportConnections;

        bool TryReserveReportConnection(_In_ winrt::guid const& connectionId) noexcept
        {
            try
            {
                std::lock_guard<std::mutex> guard(g_reportConnectionsLock);

                if (std::find(g_reportConnections.begin(), g_reportConnections.end(), connectionId) != g_reportConnections.end())
                {
                    return false;
                }

                g_reportConnections.push_back(connectionId);
                return true;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }

        void ReleaseReportConnection(_In_ winrt::guid const& connectionId) noexcept
        {
            std::lock_guard<std::mutex> guard(g_reportConnectionsLock);

            auto const entry = std::find(g_reportConnections.begin(), g_reportConnections.end(), connectionId);

            if (entry != g_reportConnections.end())
            {
                g_reportConnections.erase(entry);
            }
        }

        class ReportConnectionReservation
        {
        public:
            explicit ReportConnectionReservation(_In_ winrt::guid const& connectionId) noexcept :
                m_connectionId{ connectionId },
                m_isHeld{ TryReserveReportConnection(connectionId) }
            {
            }

            ~ReportConnectionReservation() noexcept
            {
                if (m_isHeld)
                {
                    ReleaseReportConnection(m_connectionId);
                }
            }

            ReportConnectionReservation(ReportConnectionReservation const&) = delete;
            ReportConnectionReservation& operator=(ReportConnectionReservation const&) = delete;

            bool IsHeld() const noexcept { return m_isHeld; }

        private:
            winrt::guid m_connectionId{};
            bool m_isHeld{ false };
        };

        bool IsChannelVoice(_In_ native::ReportPacketKind const kind) noexcept
        {
            return kind == native::ReportPacketKind::Midi1ChannelVoice ||
                kind == native::ReportPacketKind::Midi2ChannelVoice;
        }

        // A coroutine's frame and owned arguments are allocated before its first statement.
        // This call must be synchronous so the caller's references never cross a suspension.
        template<typename Start>
        auto StartReportOperation(_In_ Start const& start) noexcept -> decltype(start())
        {
            try
            {
                return start();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return nullptr;
            }
        }

        template<typename TResponse>
        foundation::IAsyncOperation<typename TResponse::class_type> FailedReportResponseAsync()
        {
            typename TResponse::class_type response{ nullptr };

            try
            {
                response = winrt::make<TResponse>();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }

            co_return response;
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProcessInquiryCapabilitiesResponse> MidiCapabilityInquirySession::GetProcessInquiryCapabilitiesAsync(
        ci::MidiUniqueId const& destinationMuid) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return StartReportOperation([] { return FailedReportResponseAsync<MidiProcessInquiryCapabilitiesResponse>(); });
        }

        return StartReportOperation([&] { return GetProcessInquiryCapabilitiesInternalAsync(destinationMuid); });
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiMessageReportResponse> MidiCapabilityInquirySession::GetMidiMessageReportAsync(
        ci::MidiUniqueId const& destinationMuid,
        uint8_t const deviceId,
        ci::MidiMessageReportDataControl const dataControl,
        ci::MidiMessageReportSystemMessages const systemMessages,
        ci::MidiMessageReportChannelControllerMessages const channelControllerMessages,
        ci::MidiMessageReportNoteDataMessages const noteDataMessages) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return StartReportOperation([] { return FailedReportResponseAsync<MidiMessageReportResponse>(); });
        }

        return StartReportOperation([&]
        {
            return GetMidiMessageReportInternalAsync(destinationMuid, deviceId, dataControl,
                systemMessages, channelControllerMessages, noteDataMessages);
        });
    }

    _Use_decl_annotations_
    uint64_t MidiCapabilityInquirySession::AddProcessInquiryRequest(
        uint32_t const destinationValue,
        PendingRequest const& request)
    {
        std::lock_guard<std::mutex> guard(m_lock);

        auto key = ProcessInquiryKeyBase | (static_cast<uint64_t>(destinationValue) << 8);

        while (m_pendingRequests.find(key) != m_pendingRequests.end())
        {
            key++;
        }

        m_pendingRequests[key] = request;

        return key;
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiProcessInquiryCapabilitiesResponse> MidiCapabilityInquirySession::GetProcessInquiryCapabilitiesInternalAsync(
        ci::MidiUniqueId destinationMuid)
    {
        auto lifetime = get_strong();

        winrt::com_ptr<MidiProcessInquiryCapabilitiesResponse> response;

        try
        {
            response = winrt::make_self<MidiProcessInquiryCapabilitiesResponse>();
            response->InternalSetResponderMuid(destinationMuid);
            co_await winrt::resume_background();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (!response)
            {
                co_return nullptr;
            }

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }

        try
        {
            if (destinationMuid == nullptr || destinationMuid.IsBroadcast() || !m_isOpen)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            auto const destinationValue = destinationMuid.AsCombined28BitValue();

            PendingRequest request{};

            request.ExpectedReply = ci::MidiCapabilityInquiryMessageType::ProcessInquiryCapabilitiesReply;
            request.DestinationMuid = destinationValue;
            request.OriginalType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::ProcessInquiryCapabilities);

            auto const key = AddProcessInquiryRequest(destinationValue, request);

            auto const sent = Send(MidiCapabilityInquiryMessageBuilder::BuildProcessInquiryCapabilities(
                0, Group(), m_sourceMuid, destinationMuid));

            if (!sent)
            {
                RemoveRequest(key);

                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            (void)WaitForRequest(key);

            ci::MidiCapabilityInquiryMessage reply{ nullptr };
            TransactionOutcome outcome{ TransactionOutcome::Pending };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_pendingRequests.find(key);

                if (entry != m_pendingRequests.end())
                {
                    reply = entry->second.FirstMessage;
                    outcome = entry->second.Outcome;
                }
            }

            RemoveRequest(key);

            if (outcome == TransactionOutcome::Canceled)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Canceled);
                co_return *response;
            }

            if (outcome != TransactionOutcome::Answered || reply == nullptr)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NoResponse);
                co_return *response;
            }

            if (reply.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                response->InternalSetNak(reply);
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                co_return *response;
            }

            if (!reply.HasProcessInquiryFeatures())
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse);
                co_return *response;
            }

            response->InternalSetSupportsMidiMessageReport((reply.ProcessInquiryFeatures() & 0x01) != 0);
            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);

            co_return *response;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
        co_return *response;
    }

    _Use_decl_annotations_
    foundation::IAsyncOperation<ci::MidiMessageReportResponse> MidiCapabilityInquirySession::GetMidiMessageReportInternalAsync(
        ci::MidiUniqueId destinationMuid,
        uint8_t deviceId,
        ci::MidiMessageReportDataControl dataControl,
        ci::MidiMessageReportSystemMessages systemMessages,
        ci::MidiMessageReportChannelControllerMessages channelControllerMessages,
        ci::MidiMessageReportNoteDataMessages noteDataMessages)
    {
        auto lifetime = get_strong();

        winrt::com_ptr<MidiMessageReportResponse> response;

        try
        {
            response = winrt::make_self<MidiMessageReportResponse>();
            response->InternalSetResponderMuid(destinationMuid);
            co_await winrt::resume_background();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            if (!response)
            {
                co_return nullptr;
            }

            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
            co_return *response;
        }

        try
        {
            native::ReportRequest asked{};

            asked.DeviceId = deviceId;
            asked.DataControl = static_cast<uint8_t>(dataControl);
            asked.System = static_cast<uint8_t>(systemMessages);
            asked.ChannelController = static_cast<uint8_t>(channelControllerMessages);
            asked.NoteData = static_cast<uint8_t>(noteDataMessages);

            // The same request the builder refuses is refused here, before anything is reserved.
            bool const isValidRequest =
                native::IsReportDeviceId(deviceId) &&
                native::IsReportDataControl(asked.DataControl) &&
                static_cast<uint32_t>(systemMessages) <= native::ReportSystemBits &&
                static_cast<uint32_t>(channelControllerMessages) <= native::ReportChannelControllerBits &&
                static_cast<uint32_t>(noteDataMessages) <= native::ReportNoteDataBits &&
                (asked.System == 0 || deviceId == native::DeviceIdFunctionBlock);

            auto const group = Group();

            if (destinationMuid == nullptr || destinationMuid.IsBroadcast() || !m_isOpen ||
                !isValidRequest || group == nullptr || m_connection == nullptr)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            // Nothing is collected without the reservation, and the reservation is held until the
            // report ends, so another collection can't mistake the rest of this one for its own.
            ReportConnectionReservation reservation{ m_connection.ConnectionId() };

            if (!reservation.IsHeld())
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            auto const messages = MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportInquiry(
                0, group, deviceId, m_sourceMuid, destinationMuid,
                dataControl, systemMessages, channelControllerMessages, noteDataMessages);

            if (messages == nullptr || messages.Size() == 0)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            auto const destinationValue = destinationMuid.AsCombined28BitValue();

            auto collection = std::make_shared<ReportCollection>();
            collection->Request = asked;
            collection->InquiryGroup = group.Index();

            PendingRequest request{};

            // Begin and End are taken by TryCollectReportFraming. Nothing else is expected, and an
            // ACK never completes a request through the reply path, so nothing else completes it.
            request.ExpectedReply = ci::MidiCapabilityInquiryMessageType::Ack;
            request.DestinationMuid = destinationValue;
            request.DeviceId = deviceId;
            request.OriginalType = static_cast<uint8_t>(ci::MidiCapabilityInquiryMessageType::MidiMessageReport);
            request.GroupToMatch = collection->InquiryGroup;
            request.Report = collection;

            auto const key = AddProcessInquiryRequest(destinationValue, request);

            m_reportCollections++;

            auto const finish = [&]()
            {
                RemoveRequest(key);
                m_reportCollections--;
            };

            if (!Send(messages))
            {
                finish();

                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            (void)WaitForRequest(key);

            ci::MidiCapabilityInquiryMessage reply{ nullptr };
            TransactionOutcome outcome{ TransactionOutcome::Pending };
            bool begun{ false };
            bool limitExceeded{ false };
            uint8_t beginSystem{ 0 };
            uint8_t beginChannelController{ 0 };
            uint8_t beginNoteData{ 0 };
            std::vector<MidiMessageReportPacket> collected{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const entry = m_pendingRequests.find(key);

                if (entry != m_pendingRequests.end())
                {
                    reply = entry->second.FirstMessage;
                    outcome = entry->second.Outcome;
                }

                begun = collection->Begun;
                limitExceeded = collection->LimitExceeded;
                beginSystem = collection->BeginSystem;
                beginChannelController = collection->BeginChannelController;
                beginNoteData = collection->BeginNoteData;
                collected = std::move(collection->Messages);
            }

            finish();

            response->InternalSetReportFields(group, deviceId,
                ci::MidiMessageReportSystemMessages::None,
                ci::MidiMessageReportChannelControllerMessages::None,
                ci::MidiMessageReportNoteDataMessages::None);

            if (outcome == TransactionOutcome::Canceled)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Canceled);
                co_return *response;
            }

            if (limitExceeded)
            {
                response->InternalSetWasLimitExceeded(true);
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
                co_return *response;
            }

            if (outcome == TransactionOutcome::InvalidResponse)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse);
                co_return *response;
            }

            if (outcome != TransactionOutcome::Answered || reply == nullptr)
            {
                // Begin without End is a broken report, not a silent device.
                response->InternalSetStatus(begun
                    ? ci::MidiCapabilityInquiryStatus::InvalidResponse
                    : ci::MidiCapabilityInquiryStatus::NoResponse);
                co_return *response;
            }

            if (reply.MessageType() == ci::MidiCapabilityInquiryMessageType::Nak)
            {
                response->InternalSetNak(reply);
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::NegativeAcknowledgment);
                co_return *response;
            }

            if (!begun || reply.MessageType() != ci::MidiCapabilityInquiryMessageType::MidiMessageReportEnd)
            {
                response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::InvalidResponse);
                co_return *response;
            }

            response->InternalSetReportFields(group, deviceId,
                static_cast<ci::MidiMessageReportSystemMessages>(beginSystem),
                static_cast<ci::MidiMessageReportChannelControllerMessages>(beginChannelController),
                static_cast<ci::MidiMessageReportNoteDataMessages>(beginNoteData));
            response->InternalSetMessages(collected);
            response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Success);

            co_return *response;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        response->InternalSetStatus(ci::MidiCapabilityInquiryStatus::Failed);
        co_return *response;
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquirySession::TryCollectReportFraming(
        ci::MidiCapabilityInquiryMessage const& message,
        uint8_t const arrivalGroup) noexcept
    {
        try
        {
            if (m_reportCollections.load() == 0 || message == nullptr)
            {
                return false;
            }

            auto const messageType = message.MessageType();
            bool const isBegin = messageType == ci::MidiCapabilityInquiryMessageType::MidiMessageReportReply;
            bool const isEnd = messageType == ci::MidiCapabilityInquiryMessageType::MidiMessageReportEnd;

            if (!isBegin && !isEnd)
            {
                return false;
            }

            auto const sourceMuid = message.SourceMuid();

            if (sourceMuid == nullptr)
            {
                return false;
            }

            // Read before taking the lock, because reading a message's fields can allocate.
            auto const sourceValue = sourceMuid.AsCombined28BitValue();
            auto const deviceId = message.DeviceId();
            bool const hasFields = isBegin && message.HasMidiMessageReportFields();
            uint8_t const system = hasFields ? static_cast<uint8_t>(message.SystemMessages()) : 0;
            uint8_t const channelController = hasFields ? static_cast<uint8_t>(message.ChannelControllerMessages()) : 0;
            uint8_t const noteData = hasFields ? static_cast<uint8_t>(message.NoteDataMessages()) : 0;
            auto const timeout = static_cast<uint64_t>(ResponseTimeoutMilliseconds());

            bool consumed{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                for (auto& entry : m_pendingRequests)
                {
                    auto& request = entry.second;

                    if (!request.Report || request.IsComplete || request.DestinationMuid != sourceValue ||
                        request.Report->Request.DeviceId != deviceId || request.Report->InquiryGroup != arrivalGroup)
                    {
                        continue;
                    }

                    auto& report = *request.Report;

                    consumed = true;

                    if (isBegin)
                    {
                        if (report.Begun || !hasFields ||
                            !native::IsReportBeginWithinRequest(report.Request, system, channelController, noteData))
                        {
                            request.Outcome = TransactionOutcome::InvalidResponse;
                            request.IsComplete = true;
                            report.Messages.clear();
                            break;
                        }

                        report.Begun = true;
                        report.BeginSystem = system;
                        report.BeginChannelController = channelController;
                        report.BeginNoteData = noteData;
                        request.Deadline = native::AddMillisecondsSaturating(NowMilliseconds(), timeout);
                    }
                    else if (!report.Begun)
                    {
                        request.Outcome = TransactionOutcome::InvalidResponse;
                        request.IsComplete = true;
                    }
                    else
                    {
                        request.FirstMessage = message;
                        request.Outcome = TransactionOutcome::Answered;
                        request.IsComplete = true;
                    }

                    break;
                }
            }

            if (consumed)
            {
                m_requestCompleted.notify_all();
            }

            return consumed;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquirySession::CollectReportPacket(
        uint32_t const* const words,
        uint32_t const wordCount,
        uint64_t const timestamp) noexcept
    {
        try
        {
            if (words == nullptr || wordCount == 0 || wordCount > 4)
            {
                return;
            }

            auto const info = native::ClassifyReportPacket(words, wordCount);

            if (info.Kind == native::ReportPacketKind::Invalid)
            {
                return;
            }

            auto const timeout = static_cast<uint64_t>(ResponseTimeoutMilliseconds());

            std::lock_guard<std::mutex> guard(m_lock);

            for (auto& entry : m_pendingRequests)
            {
                auto& request = entry.second;

                if (!request.Report || request.IsComplete || !request.Report->Begun)
                {
                    continue;
                }

                auto& report = *request.Report;

                // No Data asks only for Begin and End.
                if (report.Request.DataControl == native::MessageDataControlNone)
                {
                    continue;
                }

                bool eligible{ false };

                if (report.Request.DeviceId <= 0x0F)
                {
                    eligible = IsChannelVoice(info.Kind) &&
                        info.Group == report.InquiryGroup && info.Channel == report.Request.DeviceId;
                }
                else if (report.Request.DeviceId == native::ReportDeviceIdGroup)
                {
                    eligible = IsChannelVoice(info.Kind) && info.Group == report.InquiryGroup;
                }
                else
                {
                    eligible = info.Group == report.InquiryGroup ||
                        GroupIsMemberLocked(info.Group, request.DestinationMuid);
                }

                if (!eligible ||
                    !native::IsReportPacketAllowed(info, report.BeginSystem, report.BeginChannelController, report.BeginNoteData))
                {
                    continue;
                }

                // After the limit, the rest of the report is ignored until End, a NAK or the wait
                // runs out, and it doesn't keep the wait going.
                if (report.LimitExceeded)
                {
                    return;
                }

                if (report.Messages.size() >= native::MaximumReportMessageCount)
                {
                    report.LimitExceeded = true;
                    report.Messages.clear();
                    report.Messages.shrink_to_fit();
                    return;
                }

                MidiMessageReportPacket packet{};

                packet.Timestamp = timestamp;
                packet.WordCount = static_cast<uint8_t>(wordCount);

                for (uint32_t i = 0; i < wordCount; i++)
                {
                    packet.Words[i] = words[i];
                }

                report.Messages.push_back(packet);
                request.Deadline = native::AddMillisecondsSaturating(NowMilliseconds(), timeout);

                return;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }
}
