// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"

#include "MidiCiDrumNoteMapQuery.h"
#include "MidiCiProgramListQuery.h"

#include <chrono>
#include <condition_variable>
#include <vector>

#include <winrt/Windows.System.Threading.h>

using namespace winrt::Windows::Devices::Midi2;
using namespace winrt::Windows::Devices::Midi2::CapabilityInquiry;

namespace midiapp
{
    namespace
    {
        // M2-125-UM table 4: standard defined, bank 0x20, number 0x03.
        constexpr uint8_t DrumNoteMapBank{ 0x20 };
        constexpr uint8_t DrumNoteMapNumber{ 0x03 };

        // byte 1 of the features, then nine bytes of notes
        constexpr size_t FeaturesByteCount{ 10 };

        // What the reply handler found. Shared with the handler, which can still be running for a
        // moment after the query stops listening.
        struct DetailsReply
        {
            std::mutex Lock{};
            std::condition_variable_any Arrived{};
            bool Done{ false };
            bool Answered{ false };
            std::vector<uint8_t> Data{};
        };
    }

    _Use_decl_annotations_
    bool DrumNoteMap::ShowsName(int32_t note) const noexcept
    {
        return Offered &&
            note >= DrumNoteMapFirstNote && note <= DrumNoteMapLastNote &&
            HasSound[static_cast<size_t>(note)];
    }

    _Use_decl_annotations_
    bool IsDrumNoteMapProfile(MidiProfileId const& profile) noexcept
    {
        try
        {
            return profile != nullptr &&
                profile.IsStandardDefined() &&
                profile.ProfileBank() == DrumNoteMapBank &&
                profile.ProfileNumber() == DrumNoteMapNumber;
        }
        catch (...)
        {
        }

        return false;
    }

    _Use_decl_annotations_
    bool ReadDrumNoteMapFeatures(std::span<uint8_t const> data, DrumNoteMap& map) noexcept
    {
        if (data.size() < FeaturesByteCount)
        {
            return false;
        }

        for (uint32_t note = DrumNoteMapFirstNote; note <= DrumNoteMapLastNote; note++)
        {
            auto const index = note - DrumNoteMapFirstNote;
            map.HasSound[note] = (data[1 + index / 7] & (1u << (index % 7))) != 0;
        }

        map.DetailsKnown = true;
        return true;
    }

    MidiCiDrumNoteMapQuery::~MidiCiDrumNoteMapQuery() noexcept
    {
        Cancel();
    }

    _Use_decl_annotations_
    std::shared_ptr<MidiCiDrumNoteMapQuery> MidiCiDrumNoteMapQuery::Start(
        MidiCapabilityInquirySession const& session,
        MidiEndpointConnection const& connection,
        uint8_t channel,
        CompletedHandler handler) noexcept
    {
        try
        {
            if (session == nullptr || connection == nullptr || handler == nullptr)
            {
                return nullptr;
            }

            auto query = std::make_shared<MidiCiDrumNoteMapQuery>();

            {
                std::lock_guard<std::mutex> guard(query->m_lock);

                query->m_session = session;
                query->m_connection = connection;
                query->m_channel = channel & 0x0F;
                query->m_handler = std::move(handler);
            }

            // Held for the length of the exchange, so a caller that drops its reference the moment
            // Start returns does not pull the object out from under the worker.
            query->m_self = query;

            auto const self = query;

            try
            {
                winrt::Windows::System::Threading::ThreadPool::RunAsync([self](auto&&) { self->Run(); });
            }
            catch (...)
            {
                query->m_self.reset();
                throw;
            }

            return query;
        }
        catch (winrt::hresult_error const& error)
        {
            ReportMidiCiError(L"Unable to start asking for the drum note map.", error.code());
        }
        catch (...)
        {
            ReportMidiCiError(L"Unable to start asking for the drum note map.", E_FAIL);
        }

        return nullptr;
    }

    void MidiCiDrumNoteMapQuery::Run() noexcept
    {
        DrumNoteMap map{};

        try
        {
            MidiCapabilityInquirySession session{ nullptr };
            MidiEndpointConnection connection{ nullptr };
            uint8_t channel{ 0 };

            {
                std::lock_guard<std::mutex> guard(m_lock);

                session = m_session;
                connection = m_connection;
                channel = m_channel;
            }

            if (session == nullptr || connection == nullptr || m_stop.stop_requested())
            {
                Complete(map);
                return;
            }

            auto const responders = session.GetResponders();
            THROW_HR_IF_NULL(E_FAIL, responders);

            for (auto const& responder : responders)
            {
                if (m_stop.stop_requested())
                {
                    break;
                }

                if (responder == nullptr || responder.Muid() == nullptr || !responder.SupportsProfiles())
                {
                    continue;
                }

                auto const muid = responder.Muid();
                auto const operation = session.GetProfilesAsync(muid, channel);
                THROW_HR_IF_NULL(E_FAIL, operation);
                auto const reply = operation.get();

                if (m_stop.stop_requested() || reply == nullptr || reply.Status() != MidiCapabilityInquiryStatus::Success)
                {
                    continue;
                }

                for (auto const& profile : reply.EnabledProfiles())
                {
                    if (!IsDrumNoteMapProfile(profile))
                    {
                        continue;
                    }

                    map.Offered = true;

                    if (!AskDetails(session, connection, muid, responder.FunctionBlockNumber(), profile, map))
                    {
                        // The details are optional. Without them every note the profile names is
                        // taken to have a sound, which is what turning the profile on promises.
                        for (uint32_t note = DrumNoteMapFirstNote; note <= DrumNoteMapLastNote; note++)
                        {
                            map.HasSound[note] = true;
                        }
                    }

                    break;
                }

                if (map.Offered)
                {
                    break;
                }
            }
        }
        catch (winrt::hresult_error const& error)
        {
            ReportMidiCiError(L"Unable to ask for the drum note map.", error.code());
            map = {};
        }
        catch (...)
        {
            ReportMidiCiError(L"Unable to ask for the drum note map.", E_FAIL);
            map = {};
        }

        Complete(map);
    }

    _Use_decl_annotations_
    bool MidiCiDrumNoteMapQuery::AskDetails(
        MidiCapabilityInquirySession const& session,
        MidiEndpointConnection const& connection,
        MidiUniqueId const& muid,
        uint8_t functionBlockNumber,
        MidiProfileId const& profile,
        DrumNoteMap& map) noexcept
    {
        switch (AskDetailsThroughSession(session, muid, functionBlockNumber, profile, map))
        {
        case ci::DetailsOutcome::Answered:
            return true;

        case ci::DetailsOutcome::NotAnswered:
            return false;

        case ci::DetailsOutcome::AskByHand:
            break;
        }

        winrt::event_token token{};

        try
        {
            auto const reply = std::make_shared<DetailsReply>();
            auto const muidValue = muid.AsCombined28BitValue();
            auto const ownMuid = session.SourceMuid();
            auto const ownMuidValue = ownMuid == nullptr ? 0u : ownMuid.AsCombined28BitValue();
            auto const channel = m_channel;

            token = session.MessageReceived(
                [reply, muidValue, ownMuidValue, channel](auto&&, MidiCapabilityInquiryMessageReceivedEventArgs const& args)
                {
                    try
                    {
                        auto const message = args == nullptr ? nullptr : args.Message();

                        if (message == nullptr || message.DeviceId() != channel ||
                            message.SourceMuid() == nullptr || message.SourceMuid().AsCombined28BitValue() != muidValue ||
                            message.DestinationMuid() == nullptr || message.DestinationMuid().AsCombined28BitValue() != ownMuidValue)
                        {
                            return;
                        }

                        auto const type = message.MessageType();
                        bool const isReply = type == MidiCapabilityInquiryMessageType::ProfileDetailsInquiryReply &&
                            message.HasProfileInquiryTarget() && message.ProfileInquiryTarget() == DrumNoteMapFeaturesTarget &&
                            IsDrumNoteMapProfile(message.ProfileId());
                        bool const isRefusal = type == MidiCapabilityInquiryMessageType::Nak &&
                            message.OriginalMessageType() == MidiCapabilityInquiryMessageType::ProfileDetailsInquiry;

                        if (!isReply && !isRefusal)
                        {
                            return;
                        }

                        std::vector<uint8_t> data{};

                        if (isReply && message.ProfileData() != nullptr)
                        {
                            for (auto const value : message.ProfileData())
                            {
                                data.push_back(value);
                            }
                        }

                        {
                            std::lock_guard<std::mutex> guard(reply->Lock);

                            if (reply->Done)
                            {
                                return;
                            }

                            reply->Done = true;
                            reply->Answered = isReply;
                            reply->Data = std::move(data);
                        }

                        reply->Arrived.notify_all();
                    }
                    catch (...)
                    {
                    }
                });

            auto const packets = MidiCapabilityInquiryMessageBuilder::BuildProfileDetailsInquiry(
                0, session.Group(), channel, ownMuid, muid, profile, DrumNoteMapFeaturesTarget);

            bool sent = packets != nullptr && packets.Size() > 0;

            if (sent)
            {
                for (auto const& packet : packets)
                {
                    if (MidiEndpointConnection::SendMessageFailed(connection.SendSingleMessagePacket(packet)))
                    {
                        sent = false;
                        break;
                    }
                }
            }

            bool answered{ false };

            if (sent)
            {
                // A caller can set a long timeout. Cancel must wake this wait even if the device is silent.
                auto const timeout = std::chrono::milliseconds{ session.ResponseTimeoutMilliseconds() };
                std::unique_lock<std::mutex> lock(reply->Lock);

                reply->Arrived.wait_for(lock, m_stop.get_token(), timeout, [&]() { return reply->Done; });

                answered = reply->Answered &&
                    ReadDrumNoteMapFeatures(std::span<uint8_t const>{ reply->Data }, map);
            }

            session.MessageReceived(token);
            return answered;
        }
        catch (winrt::hresult_error const& error)
        {
            ReportMidiCiError(L"Unable to ask which drums the device has.", error.code());
        }
        catch (...)
        {
            ReportMidiCiError(L"Unable to ask which drums the device has.", E_FAIL);
        }

        try
        {
            if (token.value != 0)
            {
                session.MessageReceived(token);
            }
        }
        catch (...)
        {
        }

        return false;
    }

    _Use_decl_annotations_
    ci::DetailsOutcome MidiCiDrumNoteMapQuery::AskDetailsThroughSession(
        MidiCapabilityInquirySession const& session,
        MidiUniqueId const& muid,
        uint8_t functionBlockNumber,
        MidiProfileId const& profile,
        DrumNoteMap& map) noexcept
    {
        try
        {
            if (!ci::CapabilityInquiryContract2Present() || !session.SupportsExtendedTransactions())
            {
                return ci::DetailsOutcome::AskByHand;
            }

            auto const address = MidiProfileAddress::CreateChannel(functionBlockNumber, session.Group(), MidiChannel(m_channel));

            if (address == nullptr)
            {
                return ci::DetailsOutcome::AskByHand;
            }

            auto const operation = session.GetProfileDetailsAsync(muid, address, profile, DrumNoteMapFeaturesTarget);

            if (operation == nullptr)
            {
                return ci::DetailsOutcome::AskByHand;
            }

            // A caller can set a long timeout. Cancel must end this wait even if the device is silent.
            std::stop_callback const cancel(m_stop.get_token(), [operation]() noexcept
                {
                    try
                    {
                        operation.Cancel();
                    }
                    catch (...)
                    {
                    }
                });

            MidiProfileDetailsResponse response{ nullptr };

            try
            {
                response = operation.get();
            }
            catch (winrt::hresult_canceled const&)
            {
                return ci::DetailsOutcome::NotAnswered;
            }

            auto const outcome = ci::ChooseDetailsOutcome(
                response != nullptr, response == nullptr ? 0 : static_cast<int32_t>(response.Status()));

            if (outcome != ci::DetailsOutcome::Answered)
            {
                return outcome;
            }

            std::vector<uint8_t> data{};

            if (auto const target = response.TargetData(); target != nullptr)
            {
                for (auto const value : target)
                {
                    data.push_back(value);
                }
            }

            return ReadDrumNoteMapFeatures(std::span<uint8_t const>{ data }, map) ?
                ci::DetailsOutcome::Answered : ci::DetailsOutcome::NotAnswered;
        }
        catch (winrt::hresult_error const& error)
        {
            ReportMidiCiError(L"Unable to ask which drums the device has.", error.code());
        }
        catch (...)
        {
            ReportMidiCiError(L"Unable to ask which drums the device has.", E_FAIL);
        }

        // The session asked and something broke reading the answer. Asking again by hand would
        // only send the same inquiry twice.
        return ci::DetailsOutcome::NotAnswered;
    }

    void MidiCiDrumNoteMapQuery::Cancel() noexcept
    {
        m_stop.request_stop();

        try
        {
            std::lock_guard<std::mutex> guard(m_lock);

            // borrowed, so only let go of them
            m_session = nullptr;
            m_connection = nullptr;
            m_handler = nullptr;
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void MidiCiDrumNoteMapQuery::Complete(DrumNoteMap map) noexcept
    {
        if (m_completed.exchange(true))
        {
            return;
        }

        CompletedHandler handler{};

        try
        {
            {
                std::lock_guard<std::mutex> guard(m_lock);
                handler = std::move(m_handler);
                m_handler = nullptr;
            }

            if (handler != nullptr && !m_stop.stop_requested())
            {
                handler(map);
            }
        }
        catch (...)
        {
        }

        // Last thing: this may be the only reference left.
        auto const self = std::move(m_self);
    }
}
