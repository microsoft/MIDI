// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Asking panes whether they may close (PaneSpec::mayClose), for every way a pane closes: its tab's
// close button, the Close pane command and Ctrl+F4, the pane and group menus, a group's close
// button, and a floating window's close button. Plain code, so DockingTests can drive it.

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace docking
{
    using PaneId = std::wstring;

    // The answer to "may this pane close?". The first call counts; later ones are ignored.
    using CloseAnswer = std::function<void(bool mayClose)>;

    // Asks one pane, which answers now or later (after a Save, Discard, or Cancel question).
    using CloseQuestion = std::function<void(PaneId const& pane, CloseAnswer answer)>;

    class CloseAsker
    {
    public:
        CloseAsker();

        // Answers that come after this is gone do nothing, and their done is never called.
        ~CloseAsker();

        CloseAsker(CloseAsker const&) = delete;
        CloseAsker& operator=(CloseAsker const&) = delete;

        // Asks the panes that have a question, one at a time and in order, and stops at the first
        // that says no. done(true) when they all said yes (at once when none has a question),
        // done(false) at the first no. Returns false, asks nothing, and never calls done when one of
        // those panes is being asked already (a second close while the first one waits).
        bool Ask(_In_ std::vector<std::pair<PaneId, CloseQuestion>> panes, _In_ std::function<void(bool)> done);

        // True while the pane is waiting in an Ask: its own question, or one before it.
        bool Asking(_In_ PaneId const& pane) const;

    private:
        struct State;
        struct Job;
        static void Next(_In_ std::shared_ptr<Job> const& job);
        static void End(_Inout_ Job& job, _In_ bool mayClose);
        std::shared_ptr<State> m_state;
    };
}
