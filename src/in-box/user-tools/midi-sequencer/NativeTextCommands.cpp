// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "NativeTextCommands.h"

namespace midisequencer
{
    namespace xaml = winrt::Microsoft::UI::Xaml;
    namespace controls = xaml::Controls;

    struct NativeTextCommands::Target
    {
        winrt::weak_ref<controls::TextBox> Control{};
        winrt::weak_ref<xaml::XamlRoot> Root{};
        std::weak_ptr<NativeTextCommandTarget const> Lease{};
        winrt::hstring Text{};
        int32_t Start{};
        int32_t Length{};
        bool Changed{};
        winrt::event_token TextChanging{};
        winrt::event_token SelectionChanged{};
        winrt::event_token DataContextChanged{};
        winrt::event_token Unloaded{};

        ~Target()
        {
            try
            {
                if (auto control = Control.get())
                {
                    if (TextChanging)
                    {
                        try { control.TextChanging(TextChanging); }
                        CATCH_LOG()
                    }
                    if (SelectionChanged)
                    {
                        try { control.SelectionChanged(SelectionChanged); }
                        CATCH_LOG()
                    }
                    if (DataContextChanged)
                    {
                        try { control.DataContextChanged(DataContextChanged); }
                        CATCH_LOG()
                    }
                    if (Unloaded)
                    {
                        try { control.Unloaded(Unloaded); }
                        CATCH_LOG()
                    }
                }
            }
            CATCH_LOG()
        }
    };

    struct NativeTextCommands::Resolution
    {
        std::shared_ptr<Target> Record{};
        controls::TextBox Control{ nullptr };
        CommandResult Result{};
    };

    namespace
    {
        CommandResult TextTargetStale(_In_ StaleReason reason, _In_ std::wstring message)
        {
            auto result = CommandStale(reason);
            result.MessageKey = std::move(message);
            return result;
        }

        CommandEnablement TextCommandEnablement(_In_ NativeTextCommand command, _In_ controls::TextBox const& control)
        {
            if (!control.IsEnabled())
            {
                return { false, L"ShellTextTargetUnavailable" };
            }
            if (command != NativeTextCommand::Copy && command != NativeTextCommand::SelectAll && control.IsReadOnly())
            {
                return { false, L"ShellTextReadOnly" };
            }

            switch (command)
            {
            case NativeTextCommand::Undo:
                return control.CanUndo() ? CommandEnablement{} : CommandEnablement{ false, L"UndoNothing" };
            case NativeTextCommand::Redo:
                return control.CanRedo() ? CommandEnablement{} : CommandEnablement{ false, L"RedoNothing" };
            case NativeTextCommand::Cut:
            case NativeTextCommand::Copy:
            case NativeTextCommand::Delete:
                return control.SelectionLength() > 0 ? CommandEnablement{} : CommandEnablement{ false, L"ShellTextSelectionRequired" };
            case NativeTextCommand::Paste:
                return control.CanPasteClipboardContent() ? CommandEnablement{} : CommandEnablement{ false, L"ShellTextPasteUnavailable" };
            case NativeTextCommand::SelectAll:
                return !control.Text().empty() ? CommandEnablement{} : CommandEnablement{ false, L"ShellTextEmpty" };
            default:
                return { false, L"ShellTextTargetUnavailable" };
            }
        }
    }

    NativeTextCommands::~NativeTextCommands() = default;

    _Use_decl_annotations_
    uint64_t NativeTextCommands::Capture(xaml::XamlRoot const& root, std::shared_ptr<NativeTextCommandTarget const> const& lease)
    {
        if (!lease)
        {
            winrt::throw_hresult(E_INVALIDARG);
        }

        std::erase_if(m_targets, [](auto const& entry) { return entry.second->Lease.expired(); });
        auto const focused = root != nullptr ? xaml::Input::FocusManager::GetFocusedElement(root) : nullptr;
        auto const control = focused.try_as<controls::TextBox>();
        if (control == nullptr || !control.IsLoaded() || control.XamlRoot() != root)
        {
            return 0;
        }
        if (!m_nextId)
        {
            winrt::throw_hresult(E_BOUNDS);
        }

        auto target = std::make_shared<Target>();
        target->Control = winrt::make_weak(control);
        target->Root = winrt::make_weak(root);
        target->Lease = lease;
        target->Text = control.Text();
        target->Start = control.SelectionStart();
        target->Length = control.SelectionLength();
        auto invalidate = [weak = std::weak_ptr<Target>{ target }](auto&&, auto&&) noexcept
            {
                if (auto record = weak.lock())
                {
                    record->Changed = true;
                }
            };
        target->TextChanging = control.TextChanging(invalidate);
        target->SelectionChanged = control.SelectionChanged(invalidate);
        target->DataContextChanged = control.DataContextChanged(invalidate);
        target->Unloaded = control.Unloaded(invalidate);
        auto const id = m_nextId++;
        if (!m_targets.emplace(id, std::move(target)).second)
        {
            winrt::throw_hresult(E_UNEXPECTED);
        }
        return id;
    }

    _Use_decl_annotations_
    NativeTextCommands::Resolution NativeTextCommands::Resolve(
        uint64_t id, std::shared_ptr<NativeTextCommandTarget const> const& lease) const
    {
        auto const entry = m_targets.find(id);
        if (!id || !lease || entry == m_targets.end())
        {
            return { {}, nullptr, CommandNotAvailable(L"ShellTextTargetUnavailable") };
        }

        auto const record = entry->second;
        auto const heldLease = record->Lease.lock();
        auto const control = record->Control.get();
        auto const root = record->Root.get();
        if (heldLease != lease || root == nullptr || control == nullptr || !control.IsLoaded() || control.XamlRoot() != root)
        {
            return { {}, nullptr, TextTargetStale(StaleReason::ObjectGone, L"ShellTextTargetUnavailable") };
        }
        if (record->Changed || control.Text() != record->Text ||
            control.SelectionStart() != record->Start || control.SelectionLength() != record->Length)
        {
            return { {}, nullptr, TextTargetStale(StaleReason::VersionChanged, L"ShellTextTargetChanged") };
        }

        for (auto current = control.as<xaml::DependencyObject>(); current != nullptr;
            current = xaml::Media::VisualTreeHelper::GetParent(current))
        {
            if (auto element = current.try_as<xaml::UIElement>(); element != nullptr && element.Visibility() != xaml::Visibility::Visible)
            {
                return { {}, nullptr, CommandNotAvailable(L"ShellTextTargetUnavailable") };
            }
        }
        return { record, control, CommandDone() };
    }

    _Use_decl_annotations_
    CommandEnablement NativeTextCommands::Enablement(
        NativeTextCommand command, uint64_t id, std::shared_ptr<NativeTextCommandTarget const> const& lease) const
    {
        try
        {
            auto const target = Resolve(id, lease);
            return target.Result.IsDone() ? TextCommandEnablement(command, target.Control) :
                CommandEnablement{ false, target.Result.MessageKey };
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return { false, L"ShellTextCommandFailed" };
        }
    }

    _Use_decl_annotations_
    CommandResult NativeTextCommands::Run(
        NativeTextCommand command, uint64_t id, std::shared_ptr<NativeTextCommandTarget const> const& lease) const
    {
        try
        {
            auto const target = Resolve(id, lease);
            if (!target.Result.IsDone())
            {
                return target.Result;
            }
            auto const available = TextCommandEnablement(command, target.Control);
            if (!available.Enabled)
            {
                return CommandNotAvailable(available.ReasonKey);
            }

            switch (command)
            {
            case NativeTextCommand::Undo: target.Control.Undo(); break;
            case NativeTextCommand::Redo: target.Control.Redo(); break;
            case NativeTextCommand::Cut: target.Control.CutSelectionToClipboard(); break;
            case NativeTextCommand::Copy: target.Control.CopySelectionToClipboard(); break;
            case NativeTextCommand::Paste: target.Control.PasteFromClipboard(); break;
            case NativeTextCommand::Delete: target.Control.SelectedText(L""); break;
            case NativeTextCommand::SelectAll: target.Control.SelectAll(); break;
            default: return CommandNotAvailable(L"ShellTextTargetUnavailable");
            }
            return CommandDone();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return CommandFailed(L"ShellTextCommandFailed", L"Native text command failed.");
        }
    }

    void NativeTextCommands::Clear() noexcept
    {
        m_targets.clear();
    }
}
