// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <algorithm>
#include <mutex>
#include <utility>
#include <vector>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    // The handlers of an event whose handlers make a decision. winrt::event swallows a handler's
    // exception, but a handler that fails has to count as a refusal, so these are kept by hand.
    template<typename TSender, typename TArgs>
    class MidiCiDecisionHandlers
    {
    public:
        using Handler = foundation::TypedEventHandler<TSender, TArgs>;

        winrt::event_token Add(_In_ Handler const& handler) noexcept
        {
            if (handler == nullptr)
            {
                return {};
            }

            try
            {
                std::lock_guard<std::mutex> guard(m_lock);

                auto const token = m_nextToken++;
                m_handlers.emplace_back(token, handler);

                return winrt::event_token{ token };
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return {};
            }
        }

        void Remove(_In_ winrt::event_token const& token) noexcept
        {
            try
            {
                std::lock_guard<std::mutex> guard(m_lock);

                std::erase_if(m_handlers, [&](auto const& entry) { return entry.first == token.value; });
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }

        bool HasHandlers() const noexcept
        {
            try
            {
                std::lock_guard<std::mutex> guard(m_lock);
                return !m_handlers.empty();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }

        // Calls every handler, outside the lock, in the order they were added. Returns true when
        // any handler threw. A handler in a process that has gone away isn't a failure: it's
        // removed, as winrt::event removes it.
        bool Invoke(_In_ TSender const& sender, _In_ TArgs const& args) noexcept
        {
            bool threw{ false };

            try
            {
                std::vector<std::pair<int64_t, Handler>> handlers{};

                {
                    std::lock_guard<std::mutex> guard(m_lock);
                    handlers = m_handlers;
                }

                std::vector<int64_t> gone{};

                for (auto const& [token, handler] : handlers)
                {
                    try
                    {
                        handler(sender, args);
                    }
                    catch (winrt::hresult_error const& error)
                    {
                        auto const code = error.code();

                        if (code == RPC_E_DISCONNECTED ||
                            code == HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE) ||
                            code == static_cast<HRESULT>(0x89020001)) // JSCRIPT_E_CANTEXECUTE
                        {
                            gone.push_back(token);
                        }
                        else
                        {
                            LOG_CAUGHT_EXCEPTION();
                            threw = true;
                        }
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        threw = true;
                    }
                }

                if (!gone.empty())
                {
                    std::lock_guard<std::mutex> guard(m_lock);

                    std::erase_if(m_handlers, [&](auto const& entry)
                    {
                        return std::find(gone.begin(), gone.end(), entry.first) != gone.end();
                    });
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                threw = true;
            }

            return threw;
        }

    private:
        mutable std::mutex m_lock{};
        std::vector<std::pair<int64_t, Handler>> m_handlers{};
        int64_t m_nextToken{ 1 };
    };
}
