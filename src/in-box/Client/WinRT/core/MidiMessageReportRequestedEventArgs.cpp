// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiMessageReportRequestedEventArgs.h"
#include "CapabilityInquiry.MidiMessageReportRequestedEventArgs.g.cpp"

#include "MidiProfileChangeRequestedEventArgs.h"

#include "Feature_Servicing_MIDICIApiGapClosure.h"

#include <atomic>
#include <chrono>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        namespace native = ::WindowsMidiServicesCapabilityInquiry;

        // At most 512 KiB of packed state words in one report.
        constexpr size_t MaximumReportWordCount{ (512 * 1024) / sizeof(uint32_t) };
    }

    foundation::Collections::IVectorView<ci::MidiMessageReportGroup> MidiMessageReportRequestedEventArgs::ReportGroups() const noexcept
    {
        try
        {
            return winrt::single_threaded_vector<ci::MidiMessageReportGroup>(
                std::vector<ci::MidiMessageReportGroup>(m_reportGroups)).GetView();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    _Use_decl_annotations_
    bool MidiMessageReportRequestedEventArgs::TrySetMessages(
        foundation::Collections::IIterable<midi2::IMidiUniversalPacket> const& messages) noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return false;
        }

        auto const hold = m_hold;

        if (hold == nullptr)
        {
            return false;
        }

        // Claim the one submission before enumerating, so a second, reentrant or late call fails
        // without touching the first.
        try
        {
            std::lock_guard<std::mutex> guard(hold->Lock);

            if (hold->Closed || hold->Reserved || hold->Aborted)
            {
                return false;
            }

            hold->Reserved = true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }

        bool overLimit{ false };
        bool valid{ false };
        std::vector<uint32_t> words{};
        std::vector<uint8_t> wordCounts{};

        // Enumerated once, outside the lock. Only the words are kept, never the caller's objects.
        try
        {
            if (messages != nullptr)
            {
                native::ReportPacketValidator validator{ m_scope };
                valid = true;

                for (auto const& packet : messages)
                {
                    if (packet == nullptr)
                    {
                        valid = false;
                        break;
                    }

                    if (wordCounts.size() >= m_maximumMessageCount)
                    {
                        overLimit = true;
                        valid = false;
                        break;
                    }

                    auto const packetWords = packet.GetAllWords();

                    if (packetWords == nullptr || packetWords.Size() == 0 || packetWords.Size() > 4)
                    {
                        valid = false;
                        break;
                    }

                    uint32_t copy[4]{};
                    auto const count = packetWords.GetMany(0, copy);

                    if (count != packetWords.Size() || !validator.Accept(copy, count))
                    {
                        valid = false;
                        break;
                    }

                    if (words.size() + count > MaximumReportWordCount)
                    {
                        overLimit = true;
                        valid = false;
                        break;
                    }

                    words.insert(words.end(), copy, copy + count);
                    wordCounts.push_back(static_cast<uint8_t>(count));
                }

                if (valid && !validator.Finish())
                {
                    valid = false;
                }

                // An empty list means nothing differs from the defaults. A full report with
                // something in scope always has state to report.
                if (valid && wordCounts.empty() && m_dataControl != native::MessageDataControlNonDefault)
                {
                    valid = false;
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            valid = false;
        }

        try
        {
            std::lock_guard<std::mutex> guard(hold->Lock);

            if (hold->Closed)
            {
                return false;
            }

            if (!valid)
            {
                hold->Invalid = true;
                hold->OverLimit = hold->OverLimit || overLimit;
                return false;
            }

            hold->Words = std::move(words);
            hold->WordCounts = std::move(wordCounts);
            hold->Submitted = true;

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    bool MidiMessageReportRequestedEventArgs::Abort() noexcept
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

            std::lock_guard<std::mutex> guard(hold->Lock);

            if (hold->Closed || hold->Aborted)
            {
                return false;
            }

            // Wins over a submission that was already taken.
            hold->Aborted = true;
            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    foundation::Deferral MidiMessageReportRequestedEventArgs::GetDeferral() noexcept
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

                if (hold->Closed)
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
    void MidiMessageReportRequestedEventArgs::ReleaseHold(std::shared_ptr<DecisionHold> const& hold) noexcept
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

    void MidiMessageReportRequestedEventArgs::InternalBeginDispatch() noexcept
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
    void MidiMessageReportRequestedEventArgs::InternalEndDispatch(bool const threw) noexcept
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
                hold->HandlerFailed = true;
            }

            ReleaseHold(hold);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    bool MidiMessageReportRequestedEventArgs::InternalWaitUntil(uint64_t const untilMilliseconds) noexcept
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

    MidiMessageReportRequestedEventArgs::Outcome MidiMessageReportRequestedEventArgs::InternalFinish() noexcept
    {
        Outcome outcome{};

        try
        {
            auto const hold = m_hold;

            if (hold != nullptr)
            {
                std::lock_guard<std::mutex> guard(hold->Lock);

                hold->Closed = true;

                outcome.Aborted = hold->Aborted;
                outcome.OverLimit = hold->OverLimit;
                outcome.Invalid = hold->Invalid;
                outcome.HandlerFailed = hold->HandlerFailed;
                outcome.Submitted = hold->Submitted;
                outcome.Unsettled = hold->Outstanding > 0;
                outcome.Words = std::move(hold->Words);
                outcome.WordCounts = std::move(hold->WordCounts);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            // Couldn't read the decision, so nothing is sent.
            outcome = Outcome{};
            outcome.HandlerFailed = true;
        }

        return outcome;
    }
}
