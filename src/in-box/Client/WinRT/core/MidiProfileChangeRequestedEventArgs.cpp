// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiProfileChangeRequestedEventArgs.h"
#include "CapabilityInquiry.MidiProfileChangeRequestedEventArgs.g.cpp"

#include "Feature_Servicing_MIDICIApiGapClosure.h"

#include <chrono>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    uint64_t MidiProfileChangeRequestedEventArgs::InternalNowMilliseconds() noexcept
    {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }

    _Use_decl_annotations_
    void MidiProfileChangeRequestedEventArgs::Accept(bool const value) noexcept
    {
        if (value)
        {
            return;
        }

        try
        {
            auto const hold = m_hold;

            if (hold == nullptr)
            {
                return;
            }

            std::lock_guard<std::mutex> guard(hold->Lock);

            if (!hold->Closed)
            {
                m_accept.store(false);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    foundation::Deferral MidiProfileChangeRequestedEventArgs::GetDeferral() noexcept
    {
        if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            return nullptr;
        }

        std::shared_ptr<DecisionHold> hold{};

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
            }

            auto const completed = std::make_shared<std::atomic<bool>>(false);

            return foundation::Deferral([hold, completed]()
            {
                // Completing twice counts once.
                if (completed->exchange(true))
                {
                    return;
                }

                try
                {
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
            });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        // The count went up but no deferral reached the caller, so take it back down.
        try
        {
            if (hold != nullptr)
            {
                std::lock_guard<std::mutex> guard(hold->Lock);

                if (!hold->Closed && hold->Outstanding > 0)
                {
                    hold->Outstanding--;
                }

                hold->Changed.notify_all();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return nullptr;
    }

    _Use_decl_annotations_
    bool MidiProfileChangeRequestedEventArgs::InternalWaitForDeferrals(uint64_t const deadlineMilliseconds) noexcept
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
                auto const now = InternalNowMilliseconds();

                if (now >= deadlineMilliseconds)
                {
                    return false;
                }

                hold->Changed.wait_for(guard, std::chrono::milliseconds(deadlineMilliseconds - now));
            }

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    bool MidiProfileChangeRequestedEventArgs::InternalFinish() noexcept
    {
        try
        {
            auto const hold = m_hold;

            if (hold != nullptr)
            {
                std::lock_guard<std::mutex> guard(hold->Lock);
                hold->Closed = true;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            m_accept.store(false);
        }

        return m_accept.load();
    }
}