// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

// Process Inquiry and MIDI Message Reports for the device responder (M2-101-UM section 9).

#include "pch.h"
#include "MidiCapabilityInquiryDeviceResponder.h"

#include "MidiCapabilityInquiryMessageBuilder.h"
#include "MidiMessageReportGroup.h"
#include "MidiMessageReportRequestedEventArgs.h"
#include "MidiProfileChangeRequestedEventArgs.h"

#include "MidiCiMessage.h"
#include "MidiCiReport.h"

#include "Feature_Servicing_MIDICIApiGapClosure.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        namespace native = ::WindowsMidiServicesCapabilityInquiry;

        // Reports being decided or sent at once. More get NAK 0x40.
        constexpr size_t MaximumOutstandingReports{ 4 };

        // Function blocks are numbered 0 to 31.
        constexpr uint8_t LastFunctionBlockNumber{ 31 };

        bool ReportBlockIncludesGroup(
            _In_ uint8_t const firstGroup,
            _In_ uint8_t const groupCount,
            _In_ uint8_t const group) noexcept
        {
            return group >= firstGroup && group < static_cast<uint32_t>(firstGroup) + groupCount;
        }

        bool HasFamilies(_In_ native::ReportRegistration const& registration) noexcept
        {
            return (registration.System | registration.ChannelController | registration.NoteData) != 0;
        }

        // The words of framing packets, in order.
        bool AppendWords(
            _In_ foundation::Collections::IVector<midi2::MidiMessage64> const& packets,
            _Inout_ std::vector<uint32_t>& words)
        {
            if (packets == nullptr || packets.Size() == 0)
            {
                return false;
            }

            for (auto const& packet : packets)
            {
                words.push_back(packet.Word0());
                words.push_back(packet.Word1());
            }

            return true;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::SetMidiMessageReportSupport(
        uint8_t const functionBlockNumber,
        midi2::MidiGroup const& group,
        uint16_t const channelsInUse,
        ci::MidiMessageReportSystemMessages const systemMessages,
        ci::MidiMessageReportChannelControllerMessages const channelControllerMessages,
        ci::MidiMessageReportNoteDataMessages const noteDataMessages) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        try
        {
            if (group == nullptr || functionBlockNumber > LastFunctionBlockNumber)
            {
                return false;
            }

            auto const system = static_cast<uint32_t>(systemMessages);
            auto const channelController = static_cast<uint32_t>(channelControllerMessages);
            auto const noteData = static_cast<uint32_t>(noteDataMessages);

            if (!native::IsValidReportRegistration(channelsInUse, system, channelController, noteData))
            {
                return false;
            }

            auto const groupIndex = static_cast<uint8_t>(group.Index() & 0x0F);
            bool const isRemoval = native::IsReportRegistrationRemoval(
                channelsInUse,
                static_cast<uint8_t>(system),
                static_cast<uint8_t>(channelController),
                static_cast<uint8_t>(noteData));

            // Support is only promised while something can supply it.
            if (!isRemoval && !m_midiMessageReportRequestedHandlers.HasHandlers())
            {
                return false;
            }

            std::lock_guard<std::mutex> guard(m_lock);

            // Before the blocks are known, any block number is taken as given.
            if (!isRemoval && !m_functionBlocks.empty())
            {
                bool member{ false };

                for (auto const& declared : m_functionBlocks)
                {
                    if (declared.Number == functionBlockNumber &&
                        ReportBlockIncludesGroup(declared.FirstGroup, declared.GroupCount, groupIndex))
                    {
                        member = true;
                        break;
                    }
                }

                if (!member)
                {
                    return false;
                }
            }

            auto const key = ReportRegistrationKey(functionBlockNumber, groupIndex);

            if (isRemoval)
            {
                m_reportRegistrations.erase(key);
            }
            else
            {
                native::ReportRegistration registration{};
                registration.Group = groupIndex;
                registration.Channels = channelsInUse;
                registration.System = static_cast<uint8_t>(system);
                registration.ChannelController = static_cast<uint8_t>(channelController);
                registration.NoteData = static_cast<uint8_t>(noteData);

                m_reportRegistrations.insert_or_assign(key, registration);
            }

            // Changing support ends the reports made under the old support, without a reply.
            for (auto entry = m_pendingReports.begin(); entry != m_pendingReports.end(); )
            {
                bool const affected = entry->second.IsImplicit
                    ? entry->second.BlockKey == groupIndex
                    : entry->second.BlockKey == functionBlockNumber;

                entry = affected ? m_pendingReports.erase(entry) : std::next(entry);
            }

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    std::vector<native::ReportRegistration> MidiCapabilityInquiryDeviceResponder::ReportRegistrationsForLocked(
        LocalBlock const& block) const
    {
        std::vector<native::ReportRegistration> registrations{};

        if (block.IsImplicit)
        {
            // An implicit block is one group, and any block number registered for that group
            // applies to it.
            native::ReportRegistration merged{};
            merged.Group = static_cast<uint8_t>(block.Key & 0x0F);
            bool found{ false };

            for (auto const& entry : m_reportRegistrations)
            {
                if (entry.second.Group == merged.Group)
                {
                    merged.Channels |= entry.second.Channels;
                    merged.System |= entry.second.System;
                    merged.ChannelController |= entry.second.ChannelController;
                    merged.NoteData |= entry.second.NoteData;
                    found = true;
                }
            }

            if (found)
            {
                registrations.push_back(merged);
            }

            return registrations;
        }

        for (auto const& entry : m_reportRegistrations)
        {
            if ((entry.first >> 8) == block.Key &&
                ReportBlockIncludesGroup(block.FirstGroup, block.GroupCount, entry.second.Group))
            {
                registrations.push_back(entry.second);
            }
        }

        return registrations;
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::HasReportableSupportLocked(
        LocalBlock const& block) const
    {
        for (auto const& registration : ReportRegistrationsForLocked(block))
        {
            if (HasFamilies(registration))
            {
                return true;
            }
        }

        return false;
    }

    bool MidiCapabilityInquiryDeviceResponder::HasAnyReportableSupportLocked() const
    {
        for (auto const& entry : m_reportRegistrations)
        {
            if (HasFamilies(entry.second))
            {
                return true;
            }
        }

        return false;
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::HandleProcessInquiryCapabilities(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        LocalBlock const& block) noexcept
    {
        try
        {
            bool registered{ false };
            bool reportable{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                registered = !ReportRegistrationsForLocked(block).empty();
                reportable = HasReportableSupportLocked(block);
            }

            // Without support, the inquiry is left to the application as it always was.
            if (!registered)
            {
                return false;
            }

            // M2-101-UM section 9.2: the inquiry is about the whole block.
            if (message.DeviceId() != native::DeviceIdFunctionBlock)
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusMessageMalformed);
                return true;
            }

            bool const supports = reportable && m_midiMessageReportRequestedHandlers.HasHandlers();

            Send(MidiCapabilityInquiryMessageBuilder::BuildProcessInquiryCapabilitiesReply(
                0, group, block.Muid, message.SourceMuid(), supports));

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return true;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::HandleMidiMessageReportInquiry(
        ci::MidiCapabilityInquiryMessage const& message,
        midi2::MidiGroup const& group,
        LocalBlock const& block) noexcept
    {
        try
        {
            auto const arrived = MidiProfileChangeRequestedEventArgs::InternalNowMilliseconds();

            std::vector<native::ReportRegistration> registrations{};

            {
                std::lock_guard<std::mutex> guard(m_lock);
                registrations = ReportRegistrationsForLocked(block);
            }

            if (registrations.empty())
            {
                return false;
            }

            std::vector<uint8_t> bytes{};
            auto const data = message.Data();

            if (data != nullptr)
            {
                bytes.resize(data.Size());

                if (!bytes.empty())
                {
                    data.GetMany(0, bytes);
                }
            }

            native::ReportRequest request{};

            if (!native::TryReadReportRequest(bytes.data(), bytes.size(), request))
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusMessageMalformed);
                return true;
            }

            native::ReportScope scope{};

            if (native::SelectReportScope(
                registrations.data(),
                registrations.size(),
                static_cast<uint8_t>(group.Index() & 0x0F),
                request,
                scope) == native::ReportScopeResult::NotInUse)
            {
                // Even for NoData: there is nothing at that address to report on.
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusNotInUse);
                return true;
            }

            ReportJob job{};
            job.Request = message;
            job.Group = group;
            job.Block = block;
            job.Parsed = request;
            job.Scope = scope;
            job.Arrived = arrived;
            job.AsksApplication = request.DataControl != native::MessageDataControlNone && !scope.IsEmpty();

            if (job.AsksApplication && !m_midiMessageReportRequestedHandlers.HasHandlers())
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusErrorRetrySuggested);
                return true;
            }

            bool accepted{ false };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (m_pendingReports.size() < MaximumOutstandingReports)
                {
                    job.Id = m_nextReportId++;

                    PendingReport pending{};
                    pending.Peer = message.SourceMuid() == nullptr ? 0 : message.SourceMuid().AsCombined28BitValue();
                    pending.Local = block.Muid == nullptr ? 0 : block.Muid.AsCombined28BitValue();
                    pending.BlockKey = block.Key;
                    pending.IsImplicit = block.IsImplicit;

                    m_pendingReports.insert_or_assign(job.Id, pending);
                    accepted = true;
                }
            }

            if (!accepted)
            {
                SendNegativeAcknowledgment(message, group, block.Muid, native::NakStatusErrorRetrySuggested);
                return true;
            }

            RunMidiMessageReport(std::move(job));
            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return true;
        }
    }

    _Use_decl_annotations_
    bool MidiCapabilityInquiryDeviceResponder::IsReportCurrent(
        uint64_t const id) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            auto const entry = m_pendingReports.find(id);

            if (entry == m_pendingReports.end() || m_connection == nullptr || !m_isEnabled)
            {
                return false;
            }

            auto const muid = m_muids.find(entry->second.BlockKey);

            return muid != m_muids.end() &&
                muid->second != nullptr &&
                muid->second.AsCombined28BitValue() == entry->second.Local;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MidiCapabilityInquiryDeviceResponder::RemovePendingReport(
        uint64_t const id) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);
            m_pendingReports.erase(id);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MidiCapabilityInquiryDeviceResponder::RaiseMidiMessageReportRequested(
        winrt::com_ptr<MidiMessageReportRequestedEventArgs> args)
    {
        auto strongThis{ get_strong() };

        bool threw{ false };

        try
        {
            co_await winrt::resume_background();

            threw = m_midiMessageReportRequestedHandlers.Invoke(*this, *args);
        }
        catch (...)
        {
            // A handler that fails fails the report.
            LOG_CAUGHT_EXCEPTION();
            threw = true;
        }

        args->InternalEndDispatch(threw);
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MidiCapabilityInquiryDeviceResponder::RunMidiMessageReport(ReportJob job)
    {
        auto strongThis{ get_strong() };

        try
        {
            co_await winrt::resume_background();

            std::vector<uint32_t> stateWords{};
            std::vector<uint8_t> stateWordCounts{};
            uint8_t nakStatus{ 0 };

            if (job.AsksApplication)
            {
                std::vector<ci::MidiMessageReportGroup> groups{};

                for (size_t i = 0; i < job.Scope.GroupCount; i++)
                {
                    auto const& selection = job.Scope.Groups[i];
                    auto reportGroup = winrt::make_self<MidiMessageReportGroup>();

                    reportGroup->InternalInitialize(
                        midi2::MidiGroup(selection.Group),
                        selection.Channels,
                        static_cast<ci::MidiMessageReportSystemMessages>(selection.System),
                        static_cast<ci::MidiMessageReportChannelControllerMessages>(selection.ChannelController),
                        static_cast<ci::MidiMessageReportNoteDataMessages>(selection.NoteData));

                    groups.push_back(*reportGroup);
                }

                auto args = winrt::make_self<MidiMessageReportRequestedEventArgs>();

                args->InternalInitialize(
                    job.Request,
                    job.Group,
                    job.Block.IsImplicit ? native::DeviceIdFunctionBlock : job.Block.Key,
                    groups,
                    native::MaximumReportMessageCount);

                args->InternalSetScope(job.Scope, job.Parsed.DataControl);

                if (!IsReportCurrent(job.Id))
                {
                    args->InternalFinish();
                    RemovePendingReport(job.Id);
                    co_return;
                }

                auto const deadline = native::ReportDecisionDeadline(job.Arrived);

                // Held until every handler returns, so a deferral taken in a handler is counted in time.
                args->InternalBeginDispatch();
                RaiseMidiMessageReportRequested(args);

                bool const settled = args->InternalWaitUntil(deadline);
                auto outcome = args->InternalFinish();

                // M2-101-UM section 9.8.1: an abort or a report over the limit ends with 0x20, and
                // anything else that leaves no valid report with 0x40.
                if (outcome.Aborted)
                {
                    nakStatus = native::NakStatusTerminateInquiry;
                }
                else if (!settled || outcome.Unsettled)
                {
                    nakStatus = native::NakStatusErrorRetrySuggested;
                }
                else if (outcome.OverLimit)
                {
                    nakStatus = native::NakStatusTerminateInquiry;
                }
                else if (outcome.HandlerFailed || outcome.Invalid || !outcome.Submitted)
                {
                    nakStatus = native::NakStatusErrorRetrySuggested;
                }
                else
                {
                    stateWords = std::move(outcome.Words);
                    stateWordCounts = std::move(outcome.WordCounts);
                }
            }

            if (nakStatus == 0)
            {
                auto const result = SendReport(job, stateWords, stateWordCounts);

                if (result == ReportSendResult::Failed)
                {
                    nakStatus = native::NakStatusErrorRetrySuggested;
                }
            }

            // Nothing goes out under an identity or for support that has gone away.
            if (nakStatus != 0 && IsReportCurrent(job.Id))
            {
                SendNegativeAcknowledgment(job.Request, job.Group, job.Block.Muid, nakStatus);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        RemovePendingReport(job.Id);
    }

    _Use_decl_annotations_
    MidiCapabilityInquiryDeviceResponder::ReportSendResult MidiCapabilityInquiryDeviceResponder::SendReport(
        ReportJob const& job,
        std::vector<uint32_t> const& stateWords,
        std::vector<uint8_t> const& stateWordCounts) noexcept
    {
        try
        {
            auto const initiator = job.Request.SourceMuid();

            std::vector<uint32_t> words{};

            if (!AppendWords(MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportReply(
                    0,
                    job.Group,
                    job.Parsed.DeviceId,
                    job.Block.Muid,
                    initiator,
                    static_cast<ci::MidiMessageReportSystemMessages>(job.Scope.System),
                    static_cast<ci::MidiMessageReportChannelControllerMessages>(job.Scope.ChannelController),
                    static_cast<ci::MidiMessageReportNoteDataMessages>(job.Scope.NoteData)),
                words))
            {
                return ReportSendResult::Failed;
            }

            auto const beginWords = static_cast<uint32_t>(words.size());

            words.insert(words.end(), stateWords.begin(), stateWords.end());

            auto const endStart = words.size();

            if (!AppendWords(MidiCapabilityInquiryMessageBuilder::BuildMidiMessageReportEnd(
                    0, job.Group, job.Parsed.DeviceId, job.Block.Muid, initiator),
                words))
            {
                return ReportSendResult::Failed;
            }

            auto const endWords = static_cast<uint32_t>(words.size() - endStart);

            // One report at a time, so two reports never interleave. Only report threads wait here.
            std::lock_guard<std::mutex> writer(m_reportWriter);

            midi2::MidiEndpointConnection connection{ nullptr };

            {
                std::lock_guard<std::mutex> guard(m_lock);
                connection = m_connection;
            }

            if (connection == nullptr || !IsReportCurrent(job.Id))
            {
                return ReportSendResult::Stale;
            }

            // Everything is planned before the first word goes out.
            std::vector<uint32_t> calls{};

            if (!native::PlanReportCalls(
                connection.GetSupportedMaxMidiWordsPerTransmission(),
                beginWords,
                stateWordCounts.data(),
                stateWordCounts.size(),
                endWords,
                calls))
            {
                return ReportSendResult::Failed;
            }

            uint32_t start{ 0 };

            for (auto const callWords : calls)
            {
                if (!IsReportCurrent(job.Id))
                {
                    return ReportSendResult::Stale;
                }

                if (!midi2::MidiEndpointConnection::SendMessageSucceeded(
                    connection.SendMultipleMessagesWordArray(MIDI_TIMESTAMP_SEND_IMMEDIATELY, start, callWords, words)))
                {
                    return ReportSendResult::Failed;
                }

                start += callWords;
            }

            return ReportSendResult::Sent;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return ReportSendResult::Failed;
        }
    }
}
