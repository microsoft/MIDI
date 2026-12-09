// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "AppCommand.h"

#include <map>
#include <winrt/Microsoft.UI.Xaml.h>

namespace midisequencer
{
    struct ShellCommandTarget;

    // UI-thread records for the host where a command was captured. A later menu never replaces
    // an earlier capture. Call ReleaseRoot before a host closes, and Clear at shell teardown.
    class ShellCommandTargets
    {
    public:
        ShellCommandTargets() = default;
        ~ShellCommandTargets();
        ShellCommandTargets(ShellCommandTargets const&) = delete;
        ShellCommandTargets& operator=(ShellCommandTargets const&) = delete;

        // Zero means the host is not loaded. A missing or expired capture resolves to null;
        // callers report the unavailable host instead of substituting another window.
        uint64_t Capture(
            _In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root,
            _In_ std::shared_ptr<ShellCommandTarget const> const& lease);
        winrt::Microsoft::UI::Xaml::XamlRoot Resolve(
            _In_ uint64_t id,
            _In_ std::shared_ptr<ShellCommandTarget const> const& lease) const;
        void ReleaseRoot(_In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root) noexcept;
        void Clear() noexcept;

    private:
        struct Target;
        uint64_t m_nextId{ 1 };
        std::map<uint64_t, std::shared_ptr<Target>> m_targets{};
    };
}
