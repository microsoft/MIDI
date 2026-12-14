// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"

#include "ActionHints.h"
#include "CommandKitText.h"
#include "CommandRegistry.h"
#include "Shortcuts.h"

namespace commandkit
{
    struct ActionHints::State
    {
        struct Entered
        {
            int token{};
            size_t depth{};
            uint64_t order{};
            uint64_t pointerEvent{};
        };

        CommandRegistry* registry{ nullptr };
        Sink sink{};
        std::vector<std::pair<int, Provider>> providers{};
        std::vector<Entered> entered{};
        uint64_t nextOrder{ 1 };
        int nextToken{ 1 };
        int overridesListener{};
        int commandsListener{};
        std::wstring shown{};
        uint64_t shows{};
        bool closed{ false };

        Provider const* Find(_In_ int token) const noexcept
        {
            for (auto const& [id, provider] : providers)
            {
                if (id == token) { return &provider; }
            }
            return nullptr;
        }

        static std::wstring Alternatives(_In_ std::vector<std::wstring> const& presses)
        {
            std::wstring out{};
            for (auto const& press : presses)
            {
                out = out.empty() ? press : text::Format(L"ActionHintAlternatives", { out, press });
            }
            return out;
        }

        static std::wstring MakeText(_In_opt_ CommandRegistry const* registry, _In_ std::vector<ActionHint> const& hints)
        {
            std::wstring line{};
            size_t count{};
            for (auto const& hint : hints)
            {
                if (count == MaximumHints) { break; }

                std::vector<std::wstring> presses{};
                if (!hint.gesture.empty()) { presses.push_back(hint.gesture); }
                auto action = hint.action;
                if (!hint.commandId.empty())
                {
                    // Only what works now: a command that isn't there, or can't run, isn't an action.
                    auto const info = registry ? registry->Find(hint.commandId) : nullptr;
                    if (!info || !registry->WhyNot(hint.commandId).empty()) { continue; }
                    for (auto const& shortcut : registry->Effective(hint.commandId))
                    {
                        presses.push_back(DisplayText(shortcut));
                    }
                    if (action.empty()) { action = info->name; }
                }
                if (presses.empty() || action.empty()) { continue; }

                auto const item = text::Format(L"ActionHintItem", { Alternatives(presses), action });
                line = line.empty() ? item : text::Format(L"ActionHintSeparator", { line, item });
                ++count;
            }

            if (line.size() > MaximumText)
            {
                line.resize(MaximumText - 1);
                if (!line.empty() && IS_HIGH_SURROGATE(line.back())) { line.pop_back(); }
                line.push_back(L'\u2026');
            }
            return line;
        }

        void Show() noexcept
        {
            try
            {
                // A provider, or a command's canRun, can unregister an element, enter or leave one,
                // or close the service while it runs. That change calls Show itself, and that later
                // Show has already written what's true now, so this one's line is out of date.
                auto const call = ++shows;
                std::wstring line{};
                try
                {
                    if (!closed && !entered.empty())
                    {
                        auto const top = std::max_element(entered.begin(), entered.end(), [](Entered const& a, Entered const& b)
                        {
                            return a.depth != b.depth ? a.depth < b.depth : a.order < b.order;
                        });
                        if (auto const provider = Find(top->token); provider && *provider)
                        {
                            // A copy: the provider may unregister itself while it runs.
                            auto const ask = *provider;
                            auto const asked = ask();
                            if (call != shows) { return; }
                            line = MakeText(registry, asked);
                        }
                    }
                }
                catch (...)
                {
                    // A provider that fails shows nothing rather than another element's hints.
                    LOG_CAUGHT_EXCEPTION();
                    line.clear();
                }

                if (call != shows) { return; }
                if (line == shown) { return; }
                shown = line;
                if (sink)
                {
                    // Copies: the sink may change what's shown, or set another sink, while it runs.
                    auto const write = sink;
                    write(line);
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    };

    _Use_decl_annotations_
    ActionHints::ActionHints(CommandRegistry& registry) :
        m_state(std::make_shared<State>())
    {
        m_state->registry = &registry;

        // The listeners hold the state weakly, so one that's still in the registry's copied list
        // after Close does nothing.
        std::weak_ptr<State> const weak = m_state;
        auto const refresh = [weak]()
        {
            if (auto const state = weak.lock()) { state->Show(); }
        };
        m_state->overridesListener = registry.AddOverridesListener(refresh);
        m_state->commandsListener = registry.AddCommandsListener(refresh);
    }

    ActionHints::~ActionHints()
    {
        Close();
    }

    _Use_decl_annotations_
    void ActionHints::SetSink(Sink sink)
    {
        if (m_state->closed) { return; }
        m_state->sink = std::move(sink);
    }

    _Use_decl_annotations_
    int ActionHints::Register(Provider provider)
    {
        auto const state = m_state;
        if (state->closed || !provider) { return 0; }
        auto const token = state->nextToken++;
        state->providers.emplace_back(token, std::move(provider));
        return token;
    }

    _Use_decl_annotations_
    void ActionHints::Unregister(int token) noexcept
    {
        auto const state = m_state;
        if (state->closed || token == 0) { return; }
        try
        {
            std::erase_if(state->providers, [token](auto const& entry) { return entry.first == token; });
            std::erase_if(state->entered, [token](State::Entered const& entry) { return entry.token == token; });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
        state->Show();
    }

    _Use_decl_annotations_
    void ActionHints::Enter(int token, size_t depth, uint64_t pointerEvent) noexcept
    {
        auto const state = m_state;
        if (state->closed || !state->Find(token)) { return; }
        try
        {
            if (pointerEvent != 0)
            {
                std::erase_if(state->entered, [&](State::Entered const& entry)
                {
                    return entry.token != token && entry.depth >= depth && entry.pointerEvent != pointerEvent;
                });
            }

            auto const found = std::find_if(state->entered.begin(), state->entered.end(),
                [token](State::Entered const& entry) { return entry.token == token; });
            if (found != state->entered.end())
            {
                // Entering a child raises the parent's Entered again. It keeps its place.
                found->depth = depth;
                found->pointerEvent = pointerEvent;
            }
            else
            {
                state->entered.push_back({ token, depth, state->nextOrder++, pointerEvent });
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return;
        }
        state->Show();
    }

    _Use_decl_annotations_
    void ActionHints::Leave(int token) noexcept
    {
        auto const state = m_state;
        if (state->closed) { return; }
        try
        {
            std::erase_if(state->entered, [token](State::Entered const& entry) { return entry.token == token; });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
        state->Show();
    }

    void ActionHints::Refresh() noexcept
    {
        auto const state = m_state;
        if (state->closed) { return; }
        state->Show();
    }

    void ActionHints::Close() noexcept
    {
        auto const state = m_state;
        if (!state || state->closed) { return; }
        state->closed = true;
        try
        {
            if (state->registry)
            {
                state->registry->RemoveListener(state->overridesListener);
                state->registry->RemoveListener(state->commandsListener);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
        state->registry = nullptr;
        state->entered.clear();
        state->providers.clear();

        // Clears the line if something was on it, then lets the sink go.
        state->Show();
        state->sink = nullptr;
    }

    std::wstring const& ActionHints::Shown() const noexcept
    {
        return m_state->shown;
    }

    _Use_decl_annotations_
    std::wstring ActionHints::Text(std::vector<ActionHint> const& hints) const
    {
        return State::MakeText(m_state->registry, hints);
    }
}
