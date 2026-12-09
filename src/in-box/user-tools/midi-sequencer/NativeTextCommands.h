// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "AppCommand.h"

#include <map>
#include <memory>
#include <winrt/Microsoft.UI.Xaml.h>

namespace midisequencer
{
    struct NativeTextCommandTarget;

    enum class NativeTextCommand
    {
        Undo,
        Redo,
        Cut,
        Copy,
        Paste,
        Delete,
        SelectAll,
    };

    // UI-thread shell state. A command keeps only its lease and id, never a control.
    // Moving focus to a menu is allowed; changing or unloading its target is not.
    class NativeTextCommands
    {
    public:
        NativeTextCommands() = default;
        ~NativeTextCommands();
        NativeTextCommands(NativeTextCommands const&) = delete;
        NativeTextCommands& operator=(NativeTextCommands const&) = delete;

        // Zero means the focused control has no supported native text operations.
        uint64_t Capture(
            _In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root,
            _In_ std::shared_ptr<NativeTextCommandTarget const> const& lease);
        CommandEnablement Enablement(
            _In_ NativeTextCommand command,
            _In_ uint64_t id,
            _In_ std::shared_ptr<NativeTextCommandTarget const> const& lease) const;
        CommandResult Run(
            _In_ NativeTextCommand command,
            _In_ uint64_t id,
            _In_ std::shared_ptr<NativeTextCommandTarget const> const& lease) const;
        void Clear() noexcept;

    private:
        struct Target;
        struct Resolution;
        Resolution Resolve(
            _In_ uint64_t id,
            _In_ std::shared_ptr<NativeTextCommandTarget const> const& lease) const;

        uint64_t m_nextId{ 1 };
        std::map<uint64_t, std::shared_ptr<Target>> m_targets{};
    };
}
