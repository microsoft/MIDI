// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "NativeTextCommands.h"
#include "AppEditCommand.h"
#include "ClipboardAccess.h"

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

    struct NativeTextCommands::State
    {
        struct Observation
        {
            winrt::weak_ref<controls::TextBox> Control{};
            winrt::event_token Copying{};
            winrt::event_token Cutting{};

            ~Observation()
            {
                try
                {
                    if (auto control = Control.get())
                    {
                        if (Copying)
                        {
                            try { control.CopyingToClipboard(Copying); }
                            CATCH_LOG()
                        }
                        if (Cutting)
                        {
                            try { control.CuttingToClipboard(Cutting); }
                            CATCH_LOG()
                        }
                    }
                }
                CATCH_LOG()
            }
        };

        uint64_t NextId{ 1 };
        bool Closed{};
        std::map<uint64_t, std::shared_ptr<Target>> Targets{};
        std::vector<winrt::weak_ref<xaml::XamlRoot>> Roots{};
        std::vector<std::shared_ptr<Observation>> Observations{};
        std::function<void(CommandResult const&)> Report{};
        winrt::event_token FocusChanged{};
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

    _Use_decl_annotations_
    NativeTextCommands::NativeTextCommands(std::function<void(CommandResult const&)> report) : m_state(std::make_shared<State>())
    {
        if (!report) { winrt::throw_hresult(E_INVALIDARG); }
        m_state->Report = std::move(report);
    }

    NativeTextCommands::~NativeTextCommands()
    {
        Clear();
    }

    _Use_decl_annotations_
    bool NativeTextCommands::OwnsRoot(State const& state, xaml::XamlRoot const& root)
    {
        return !state.Closed && root != nullptr && std::any_of(state.Roots.begin(), state.Roots.end(),
            [&root](auto const& weak) { return weak.get() == root; });
    }

    _Use_decl_annotations_
    void NativeTextCommands::ObserveRoot(xaml::XamlRoot const& root)
    {
        auto const state = m_state;
        if (state->Closed) { winrt::throw_hresult(RO_E_CLOSED); }
        if (root == nullptr) { winrt::throw_hresult(E_INVALIDARG); }
        std::erase_if(state->Roots, [](auto const& weak) { return weak.get() == nullptr; });
        if (!OwnsRoot(*state, root))
        {
            state->Roots.push_back(winrt::make_weak(root));
        }
        if (!state->FocusChanged)
        {
            state->FocusChanged = xaml::Input::FocusManager::GotFocus(
                [weak = std::weak_ptr<State>{ state }](auto&&, xaml::Input::FocusManagerGotFocusEventArgs const& args) noexcept
                {
                    try
                    {
                        auto const held = weak.lock();
                        auto element = args.NewFocusedElement().try_as<xaml::FrameworkElement>();
                        if (!held || element == nullptr || !OwnsRoot(*held, element.XamlRoot())) { return; }
                        auto top = element.as<xaml::DependencyObject>();
                        while (auto parent = xaml::Media::VisualTreeHelper::GetParent(top)) { top = parent; }
                        // Popups are separate visual trees in the same XamlRoot.
                        ObserveTree(held, top);
                    }
                    CATCH_LOG()
                });
        }
        ObserveTree(state, root.Content());
    }

    _Use_decl_annotations_
    void NativeTextCommands::ObserveTree(std::shared_ptr<State> const& state, xaml::DependencyObject const& element)
    {
        if (element == nullptr || state->Closed) { return; }
        if (auto control = element.try_as<controls::TextBox>()) { ObserveControl(state, control); }
        auto const count = xaml::Media::VisualTreeHelper::GetChildrenCount(element);
        for (int32_t i = 0; i < count; ++i) { ObserveTree(state, xaml::Media::VisualTreeHelper::GetChild(element, i)); }
    }

    _Use_decl_annotations_
    void NativeTextCommands::ObserveControl(std::shared_ptr<State> const& state, controls::TextBox const& control)
    {
        if (!OwnsRoot(*state, control.XamlRoot())) { return; }
        std::erase_if(state->Observations, [](auto const& item) { return item->Control.get() == nullptr; });
        if (std::any_of(state->Observations.begin(), state->Observations.end(),
            [&control](auto const& item) { return item->Control.get() == control; })) { return; }

        auto observation = std::make_shared<State::Observation>();
        observation->Control = winrt::make_weak(control);
        auto const intercept = [weak = std::weak_ptr<State>{ state }](controls::TextBox const& sender, auto const& args, bool cut) noexcept
        {
            auto const held = weak.lock();
            if (!held || held->Closed) { return; }
            try
            {
                args.Handled(true);
                if (!OwnsRoot(*held, sender.XamlRoot()))
                {
                    args.Handled(false);
                    return;
                }
                auto lease = CaptureControl(held, sender);
                Invoke(held, cut ? NativeTextCommand::Cut : NativeTextCommand::Copy, std::move(lease), {});
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                Complete(held, ClipboardPublicationFailed(cut), {});
            }
        };
        observation->Copying = control.CopyingToClipboard([intercept](auto const& sender, auto const& args) noexcept { intercept(sender, args, false); });
        observation->Cutting = control.CuttingToClipboard([intercept](auto const& sender, auto const& args) noexcept { intercept(sender, args, true); });
        state->Observations.push_back(std::move(observation));
    }

    _Use_decl_annotations_
    std::shared_ptr<NativeTextCommandTarget const> NativeTextCommands::Capture(xaml::XamlRoot const& root)
    {
        auto const focused = root != nullptr ? xaml::Input::FocusManager::GetFocusedElement(root) : nullptr;
        auto const control = focused.try_as<controls::TextBox>();
        return control != nullptr && control.XamlRoot() == root ? CaptureControl(m_state, control) : nullptr;
    }

    _Use_decl_annotations_
    std::shared_ptr<NativeTextCommandTarget const> NativeTextCommands::CaptureControl(
        std::shared_ptr<State> const& state, controls::TextBox const& control)
    {
        std::erase_if(state->Targets, [](auto const& entry) { return entry.second->Lease.expired(); });
        auto const root = control != nullptr ? control.XamlRoot() : nullptr;
        if (control == nullptr || root == nullptr || !control.IsLoaded())
        {
            return {};
        }
        if (!OwnsRoot(*state, root)) { return {}; }
        if (!state->NextId)
        {
            winrt::throw_hresult(E_BOUNDS);
        }

        auto const id = state->NextId++;
        auto const lease = std::make_shared<NativeTextCommandTarget const>(NativeTextCommandTarget{ id });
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
        if (!state->Targets.emplace(id, std::move(target)).second)
        {
            winrt::throw_hresult(E_UNEXPECTED);
        }
        return lease;
    }

    _Use_decl_annotations_
    NativeTextCommands::Resolution NativeTextCommands::Resolve(
        std::shared_ptr<State> const& state, std::shared_ptr<NativeTextCommandTarget const> const& lease)
    {
        if (state->Closed) { return { {}, nullptr, CommandCanceled(CanceledReason::Closing) }; }
        if (!lease || !lease->Id)
        {
            return { {}, nullptr, CommandNotAvailable(L"ShellTextTargetUnavailable") };
        }
        auto const entry = state->Targets.find(lease->Id);
        if (entry == state->Targets.end()) { return { {}, nullptr, TextTargetStale(StaleReason::ObjectGone, L"ShellTextTargetUnavailable") }; }

        auto const record = entry->second;
        auto const heldLease = record->Lease.lock();
        auto const control = record->Control.get();
        auto const root = record->Root.get();
        if (heldLease != lease || root == nullptr || !OwnsRoot(*state, root) ||
            control == nullptr || !control.IsLoaded() || control.XamlRoot() != root)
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
        NativeTextCommand command, std::shared_ptr<NativeTextCommandTarget const> const& lease) const
    {
        try
        {
            auto const target = Resolve(m_state, lease);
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
    void NativeTextCommands::Run(
        NativeTextCommand command, std::shared_ptr<NativeTextCommandTarget const> lease, CommandCompletion complete) const noexcept
    {
        Invoke(m_state, command, std::move(lease), std::move(complete));
    }

    _Use_decl_annotations_
    void NativeTextCommands::Complete(std::shared_ptr<State> const& state, CommandResult result, CommandCompletion const& complete) noexcept
    {
        if (!result.IsDone())
        {
            try { state->Report(result); }
            MIDIAPP_CATCH_AND_LOG(L"Unable to report a native text command result.")
        }
        if (complete)
        {
            try { complete(std::move(result)); }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish a native text command.")
        }
    }

    _Use_decl_annotations_
    void NativeTextCommands::Invoke(
        std::shared_ptr<State> state, NativeTextCommand command, std::shared_ptr<NativeTextCommandTarget const> lease, CommandCompletion complete) noexcept
    {
        CommandResult result{};
        try
        {
            auto const target = Resolve(state, lease);
            if (!target.Result.IsDone())
            {
                Complete(state, target.Result, complete);
                return;
            }
            auto const available = TextCommandEnablement(command, target.Control);
            if (!available.Enabled)
            {
                Complete(state, CommandNotAvailable(available.ReasonKey), complete);
                return;
            }

            if (command == NativeTextCommand::Cut || command == NativeTextCommand::Copy)
            {
                PublishSelectionAsync(state, command == NativeTextCommand::Cut, std::move(lease), complete);
                return;
            }
            switch (command)
            {
            case NativeTextCommand::Undo: target.Control.Undo(); break;
            case NativeTextCommand::Redo: target.Control.Redo(); break;
            case NativeTextCommand::Paste: target.Control.PasteFromClipboard(); break;
            case NativeTextCommand::Delete: target.Control.SelectedText(L""); break;
            case NativeTextCommand::SelectAll: target.Control.SelectAll(); break;
            default:
                Complete(state, CommandNotAvailable(L"ShellTextTargetUnavailable"), complete);
                return;
            }
            result = CommandDone();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            result = command == NativeTextCommand::Cut || command == NativeTextCommand::Copy ?
                ClipboardPublicationFailed(command == NativeTextCommand::Cut) :
                CommandFailed(L"ShellTextCommandFailed", L"Native text command failed.");
        }
        Complete(state, std::move(result), complete);
    }

    _Use_decl_annotations_
    winrt::fire_and_forget NativeTextCommands::PublishSelectionAsync(
        std::shared_ptr<State> state, bool cut, std::shared_ptr<NativeTextCommandTarget const> lease, CommandCompletion complete)
    {
        bool published{ false };
        CommandResult result{};
        try
        {
            winrt::Windows::ApplicationModel::DataTransfer::DataPackage package{};
            {
                auto const initial = Resolve(state, lease);
                if (!initial.Result.IsDone())
                {
                    Complete(state, initial.Result, complete);
                    co_return;
                }
                package.SetText(initial.Control.SelectedText());
            }
            published = co_await clipboard::PublishAsync(package);
            result = FinishClipboardCommand(published, cut,
                [&]()
                {
                    auto const target = Resolve(state, lease);
                    if (!target.Result.IsDone()) { return target.Result; }
                    auto const enabled = TextCommandEnablement(cut ? NativeTextCommand::Cut : NativeTextCommand::Copy, target.Control);
                    return enabled.Enabled ? CommandDone() : CommandNotAvailable(enabled.ReasonKey);
                },
                [&]()
                {
                    if (cut)
                    {
                        auto const target = Resolve(state, lease);
                        if (!target.Result.IsDone()) { return target.Result; }
                        target.Control.SelectedText(L"");
                    }
                    return CommandDone();
                });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            result = published ? CommandFailed(L"ShellTextCommandFailed", L"Native text command failed after clipboard publication.") :
                ClipboardPublicationFailed(cut);
        }
        Complete(state, std::move(result), complete);
    }

    _Use_decl_annotations_
    void NativeTextCommands::ReleaseRoot(xaml::XamlRoot const& root) noexcept
    {
        auto const state = m_state;
        auto const matches = [&root](auto const& weak) noexcept
        {
            try
            {
                auto const held = weak.get();
                return held == nullptr || held == root;
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); return true; }
        };
        std::erase_if(state->Roots, matches);
        std::erase_if(state->Targets, [&matches](auto const& entry) { return matches(entry.second->Root); });
        std::erase_if(state->Observations, [&root](auto const& observation) noexcept
        {
            try
            {
                auto const control = observation->Control.get();
                return control == nullptr || control.XamlRoot() == root;
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); return true; }
        });
    }

    void NativeTextCommands::Clear() noexcept
    {
        auto const state = m_state;
        state->Closed = true;
        if (auto const token = std::exchange(state->FocusChanged, {}))
        {
            try { xaml::Input::FocusManager::GotFocus(token); }
            CATCH_LOG()
        }
        state->Roots.clear();
        state->Observations.clear();
        state->Targets.clear();
    }
}
