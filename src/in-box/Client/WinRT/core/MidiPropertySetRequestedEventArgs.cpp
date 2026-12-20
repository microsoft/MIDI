// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiPropertySetRequestedEventArgs.h"
#include "CapabilityInquiry.MidiPropertySetRequestedEventArgs.g.cpp"

#include "MidiProfileChangeRequestedEventArgs.h"

#include "Feature_Servicing_MIDICIApiGapClosure.h"
#include "MidiCapabilityInquiryMessageBuilder.h"
#include "MidiCiPropertyData.h"

#include <atomic>
#include <chrono>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        namespace native = ::WindowsMidiServicesCapabilityInquiry;

        // Longest status message a handler can put in a reply, in bytes after escaping (M2-103-UM
        // Table 14).
        constexpr size_t MaximumStatusMessageByteCount{ 512 };

        bool StatusMessageFits(_In_ winrt::hstring const& statusMessage) noexcept
        {
            size_t byteCount{ 0 };

            return native::JsonStringSevenBitByteCount(
                    reinterpret_cast<char16_t const*>(statusMessage.c_str()),
                    statusMessage.size(),
                    byteCount) &&
                byteCount <= MaximumStatusMessageByteCount;
        }

        // Whether the reply header fits one chunk of the size the initiator can receive.
        bool ReplyFits(
            _In_ int32_t const status,
            _In_ winrt::hstring const& statusMessage,
            _In_ uint32_t const replyLimit) noexcept
        {
            try
            {
                json::JsonObject header{};

                header.SetNamedValue(L"status", json::JsonValue::CreateNumberValue(status));

                if (!statusMessage.empty())
                {
                    header.SetNamedValue(L"message", json::JsonValue::CreateStringValue(statusMessage));
                }

                return MidiCapabilityInquiryMessageBuilder::GetPropertyChunkCount(header, 0, replyLimit) != 0;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }
    }

    _Use_decl_annotations_
    bool MidiPropertySetRequestedEventArgs::TrySetResponse(
        int32_t const status,
        winrt::hstring const& statusMessage,
        bool const applyToResource) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        try
        {
            auto const hold = m_hold;

            if (hold == nullptr)
            {
                return false;
            }

            uint32_t replyLimit{ 0 };

            {
                std::lock_guard<std::mutex> guard(hold->Lock);
                replyLimit = hold->ReplyLimit;
            }

            // M2-103-UM Table 14: a status message is part of the reply header, which has to fit
            // the first chunk the initiator can receive.
            auto const fits = StatusMessageFits(statusMessage) && ReplyFits(status, statusMessage, replyLimit);

            std::lock_guard<std::mutex> guard(hold->Lock);

            auto const result = hold->Decision.Propose(
                status,
                applyToResource,
                fits,
                hold->CanApply);

            if (result != native::PropertySetProposalResult::Selected)
            {
                if (result == native::PropertySetProposalResult::Invalid ||
                    result == native::PropertySetProposalResult::Conflict)
                {
                    hold->Message = winrt::hstring{};
                }

                return false;
            }

            hold->Message = statusMessage;
            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    foundation::Deferral MidiPropertySetRequestedEventArgs::GetDeferral() noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return nullptr;
        }

        std::shared_ptr<DecisionHold> hold{};
        bool counted{ false };

        try
        {
            hold = m_hold;

            if (hold == nullptr)
            {
                return nullptr;
            }

            {
                std::lock_guard<std::mutex> guard(hold->Lock);

                if (hold->Decision.Closed)
                {
                    return nullptr;
                }

                hold->Outstanding++;
                counted = true;
            }

            auto const completed = std::make_shared<std::atomic<bool>>(false);

            return foundation::Deferral([hold, completed]()
            {
                // Completing twice counts once.
                if (completed->exchange(true))
                {
                    return;
                }

                ReleaseHold(hold);
            });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        // The count went up but no deferral reached the caller, so take it back down.
        if (counted)
        {
            ReleaseHold(hold);
        }

        return nullptr;
    }

    _Use_decl_annotations_
    void MidiPropertySetRequestedEventArgs::ReleaseHold(std::shared_ptr<DecisionHold> const& hold) noexcept
    {
        try
        {
            if (hold == nullptr)
            {
                return;
            }

            std::lock_guard<std::mutex> guard(hold->Lock);

            if (hold->Outstanding > 0)
            {
                hold->Outstanding--;
            }

            hold->Changed.notify_all();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiPropertySetRequestedEventArgs::InternalSetCanApply(bool const canApply) noexcept
    {
        try
        {
            auto const hold = m_hold;

            if (hold != nullptr)
            {
                std::lock_guard<std::mutex> guard(hold->Lock);
                hold->CanApply = canApply;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiPropertySetRequestedEventArgs::InternalSetReplyLimit(uint32_t const replyLimit) noexcept
    {
        try
        {
            auto const hold = m_hold;

            if (hold != nullptr)
            {
                std::lock_guard<std::mutex> guard(hold->Lock);
                hold->ReplyLimit = replyLimit;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void MidiPropertySetRequestedEventArgs::InternalBeginDispatch() noexcept
    {
        try
        {
            auto const hold = m_hold;

            if (hold != nullptr)
            {
                std::lock_guard<std::mutex> guard(hold->Lock);
                hold->Outstanding++;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MidiPropertySetRequestedEventArgs::InternalEndDispatch(bool const threw) noexcept
    {
        try
        {
            auto const hold = m_hold;

            if (hold == nullptr)
            {
                return;
            }

            if (threw)
            {
                std::lock_guard<std::mutex> guard(hold->Lock);
                hold->Decision.RecordHandlerFailure();

                if (hold->Decision.SdkRefusal == native::PropertySetSdkRefusal::HandlerFailed)
                {
                    hold->Message = winrt::hstring{};
                }
            }

            ReleaseHold(hold);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiPropertySetRequestedEventArgs::InternalWaitUntil(uint64_t const untilMilliseconds) noexcept
    {
        try
        {
            auto const hold = m_hold;

            if (hold == nullptr)
            {
                return true;
            }

            std::unique_lock<std::mutex> guard(hold->Lock);

            while (hold->Outstanding > 0)
            {
                auto const now = MidiProfileChangeRequestedEventArgs::InternalNowMilliseconds();

                if (now >= untilMilliseconds)
                {
                    return false;
                }

                hold->Changed.wait_for(guard, std::chrono::milliseconds(untilMilliseconds - now));
            }

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    bool MidiPropertySetRequestedEventArgs::InternalIsSettled() noexcept
    {
        try
        {
            auto const hold = m_hold;

            if (hold == nullptr)
            {
                return true;
            }

            std::lock_guard<std::mutex> guard(hold->Lock);
            return hold->Outstanding == 0;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    MidiPropertySetRequestedEventArgs::Outcome MidiPropertySetRequestedEventArgs::InternalFinish() noexcept
    {
        Outcome outcome{};

        try
        {
            auto const hold = m_hold;

            if (hold != nullptr)
            {
                std::lock_guard<std::mutex> guard(hold->Lock);

                hold->Decision.Closed = true;

                outcome.Decision = hold->Decision;
                outcome.Message = hold->Message;
                outcome.Unsettled = hold->Outstanding > 0;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            // Couldn't read the decision, so nothing is applied.
            outcome.Decision = native::PropertySetDecision{};
            outcome.Decision.Closed = true;
            outcome.Decision.RecordHandlerFailure();
        }

        return outcome;
    }
}