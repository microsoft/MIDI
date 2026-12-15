// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The editors that used to be dialogs, in panes beside the patch that can be torn off.
//
// The step editor shows a step's full settings. It edits a copy, as the dialog did: nothing
// reaches the step until Apply, so a running patch is left alone while the settings are tried out.
// The same sections are built for the pane as for the dialog.
//
// The trace pane picks the messages to trace. Its choices are kept as they're made.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DialogParts.h"
#include "DialogSizing.h"
#include "DockManager.h"
#include "MessageText.h"
#include "ResponseCurveEditor.h"
#include "StringResources.h"

#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        // Through the file format and back, so what is compared and kept is exactly what a saved
        // patch reads back as.
        patchbay::BlockSettings RoundTrip(_In_ patchbay::BlockKind kind, _In_ patchbay::BlockSettings const& settings)
        {
            return patchbay::BlockSettingsFromJson(kind, patchbay::BlockSettingsToJson(kind, settings));
        }

        std::wstring Signature(_In_ patchbay::BlockKind kind, _In_ patchbay::BlockSettings const& settings)
        {
            return patchbay::BlockSettingsSignature(kind, RoundTrip(kind, settings));
        }

        // Out of whatever holds it, so it can go into the pane's next host.
        void Unparent(_In_ xaml::UIElement const& element)
        {
            auto const parent = media::VisualTreeHelper::GetParent(element);

            if (auto const panel = parent.try_as<controls::Panel>())
            {
                uint32_t index{};

                if (panel.Children().IndexOf(element, index))
                {
                    panel.Children().RemoveAt(index);
                }
            }
            else if (auto const border = parent.try_as<controls::Border>())
            {
                border.Child(nullptr);
            }
            else if (auto const presenter = parent.try_as<controls::ContentPresenter>())
            {
                presenter.Content(nullptr);
            }
            else if (auto const content = parent.try_as<controls::ContentControl>())
            {
                content.Content(nullptr);
            }
        }

        // The endpoints a trace can start from, by id and name, to tell when the choices are out of
        // date. The same endpoints BuildTraceChoices lists.
        std::wstring TraceSourcesSignature(_In_opt_ patchbay::PatchDocument const* patch)
        {
            std::wstring signature{};

            if (patch == nullptr)
            {
                return signature;
            }

            for (auto const& endpoint : patch->Endpoints)
            {
                auto const linked = std::any_of(patch->Connections.begin(), patch->Connections.end(),
                    [&endpoint](patchbay::PatchConnection const& link) { return link.SourceId == endpoint.Id; });

                if (linked)
                {
                    signature += endpoint.Id;
                    signature += L'\n';
                    signature += endpoint.DisplayName;
                    signature += L'\n';
                }
            }

            return signature;
        }

        controls::Grid PaneWithFooter(_In_ xaml::FrameworkElement const& body, _In_ controls::StackPanel const& footer)
        {
            controls::Grid pane{};

            controls::RowDefinition fill{};
            fill.Height(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
            pane.RowDefinitions().Append(fill);

            controls::RowDefinition footerRow{};
            footerRow.Height(xaml::GridLengthHelper::Auto());
            pane.RowDefinitions().Append(footerRow);

            controls::Grid::SetRow(body, 0);
            pane.Children().Append(body);

            footer.Orientation(controls::Orientation::Horizontal);
            footer.Spacing(8);
            footer.HorizontalAlignment(xaml::HorizontalAlignment::Right);
            footer.Margin(xaml::ThicknessHelper::FromLengths(16, 12, 16, 16));
            controls::Grid::SetRow(footer, 1);
            pane.Children().Append(footer);

            return pane;
        }

        void UseAccentStyle(_In_ controls::Button const& button)
        {
            button.Style(xaml::Application::Current().Resources()
                .Lookup(winrt::box_value(L"AccentButtonStyle")).as<xaml::Style>());
        }

        controls::Button FooterButton(_In_ wchar_t const* textKey, _In_ wchar_t const* automationId)
        {
            controls::Button button{};
            button.Content(winrt::box_value(resources::GetString(textKey)));
            button.MinWidth(96);
            xaml::Automation::AutomationProperties::SetAutomationId(button, automationId);

            return button;
        }
    }

    xaml::UIElement MainWindow::MakeStepEditorPane()
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);

        // Made once. When the library asks again, it's because WinUI wouldn't move it.
        if (m_stepEditorPane != nullptr)
        {
            Unparent(m_stepEditorPane);
            return m_stepEditorPane;
        }

        auto const body = BlockDialogBody();

        Unparent(body);

        body.Margin(xaml::ThicknessHelper::FromLengths(16, 12, 16, 0));

        controls::StackPanel footer{};

        auto apply = FooterButton(L"StepEditorApply", L"StepEditorApplyButton");
        UseAccentStyle(apply);

        auto revert = FooterButton(L"StepEditorRevert", L"StepEditorRevertButton");
        auto reset = FooterButton(L"StepEditorReset", L"StepEditorResetButton");

        auto const weak = get_weak();

        apply.Click([weak](auto&&, auto&&) noexcept
            {
                if (auto const strong = weak.get(); strong != nullptr && !strong->m_closing)
                {
                    strong->ApplyStepEditor();
                }
            });

        // Back to the step as it is now.
        revert.Click([weak](auto&&, auto&&) noexcept
            {
                try
                {
                    if (auto const strong = weak.get(); strong != nullptr && !strong->m_closing && !strong->m_editingBlockId.empty())
                    {
                        auto const blockId = strong->m_editingBlockId;
                        strong->LoadStepEditor(blockId, false);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to load the step's settings into the editor.")
            });

        // The kind's own settings, in the editor only. Apply keeps them.
        reset.Click([weak](auto&&, auto&&) noexcept
            {
                try
                {
                    if (auto const strong = weak.get(); strong != nullptr && !strong->m_closing && !strong->m_editingBlockId.empty())
                    {
                        auto const blockId = strong->m_editingBlockId;
                        strong->LoadStepEditor(blockId, true);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to load the step's settings into the editor.")
            });

        footer.Children().Append(reset);
        footer.Children().Append(revert);
        footer.Children().Append(apply);

        auto pane = PaneWithFooter(body, footer);

        xaml::Automation::AutomationProperties::SetAutomationId(pane, winrt::hstring{ patchbay::StepEditorPaneId });
        xaml::Automation::AutomationProperties::SetName(pane, resources::GetString(L"StepEditorPaneTitle"));

        m_stepEditorPane = pane;
        m_stepEditorInPane = true;

        return pane;
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OpenStepEditorAsync(std::wstring blockId)
    {
        auto strong = get_strong();

        try
        {
            std::wstring const paneId{ patchbay::StepEditorPaneId };

            if (m_closing || m_dockManager == nullptr || m_stepEditorAsking)
            {
                co_return;
            }

            // The same step again: its editor is brought forward, edits and all.
            if (m_editingBlockId == blockId && IsDockedPaneOpen(paneId))
            {
                ShowDockedPane(paneId);

                if (m_dockManager != nullptr && !m_closing)
                {
                    m_dockManager->FocusPane(paneId);
                }

                co_return;
            }

            // One editor per window, so another step's edits are asked about first.
            if (!m_editingBlockId.empty() && StepEditorDirty())
            {
                auto const moveOn = co_await AskToKeepStepEditsAsync();

                if (!moveOn || m_closing || m_dockManager == nullptr)
                {
                    co_return;
                }
            }

            // Looked up again: the patch can change while the question is open.
            auto const* patch = CurrentPatch();
            auto const* block = patch == nullptr ? nullptr : patch->FindBlock(blockId);

            if (block == nullptr)
            {
                co_return;
            }

            auto const title = patchbay::BlockDisplayName(*block);

            if (!LoadStepEditor(blockId, false))
            {
                co_return;
            }

            ShowDockedPane(paneId);

            if (m_closing || m_dockManager == nullptr || !IsDockedPaneOpen(paneId))
            {
                EndStepEditing();
                co_return;
            }

            m_dockManager->SetPaneTitle(paneId, std::wstring{ title });
            m_dockManager->FocusPane(paneId);
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to open the step's settings.");
        }
    }

    _Use_decl_annotations_
    bool MainWindow::LoadStepEditor(std::wstring const& blockId, bool defaults) noexcept
    {
        try
        {
            auto const* patch = CurrentPatch();
            auto const* block = patch == nullptr ? nullptr : patch->FindBlock(blockId);

            if (block == nullptr || patchbay::IsAnnotation(block->Kind) || EditsInInspector(block->Kind))
            {
                return false;
            }

            auto const sameStep = m_editingBlockId == blockId && m_editingKind == block->Kind;

            StopLearning();

            // Only the editor's own curve: the details pane keeps its own while this one is open.
            if (m_dialogCurveEditor != nullptr)
            {
                m_dialogCurveEditor->Stop();
                m_dialogCurveEditor = nullptr;
            }

            m_editingBlockId = blockId;
            m_editingKind = block->Kind;
            m_editingSettings = defaults ? patchbay::DefaultBlockSettings(block->Kind) : block->Settings;
            m_maskActiveCondition = 0;
            m_editingFilter = m_editingSettings.Filter;
            m_editingTransform = m_editingSettings.Transform;
            m_learnedLow = false;

            // Captured now, so a change behind the editor cannot move where a test note plays.
            FindTestDestination(blockId);

            PrepareTransformRows();
            BuildBlockDialog();

            BlockDialogIntroText().Text(patchbay::BlockKindHint(block->Kind));

            // Defaults are a change to the step, so they count as unapplied until Apply.
            if (!defaults || !sameStep)
            {
                m_stepEditorBase = Signature(m_editingKind, EditedSettings());
                m_stepEditorStepBase = Signature(block->Kind, block->Settings);
            }

            return true;
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to load the step's settings into the editor.");
        }

        return false;
    }

    bool MainWindow::StepEditorDirty() noexcept
    {
        try
        {
            if (m_editingBlockId.empty() || !m_stepEditorInPane)
            {
                return false;
            }

            return Signature(m_editingKind, EditedSettings()) != m_stepEditorBase;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to tell whether the step's settings changed.")

        return false;
    }

    void MainWindow::ApplyStepEditor() noexcept
    {
        try
        {
            if (m_editingBlockId.empty() || m_closing)
            {
                return;
            }

            // Looked up again: the step can go while the editor is open.
            auto* patch = CurrentPatch();
            auto* target = patch == nullptr ? nullptr : patch->FindBlock(m_editingBlockId);

            if (target == nullptr || target->Kind != m_editingKind)
            {
                CloseStepEditor();
                return;
            }

            auto settings = RoundTrip(target->Kind, EditedSettings());
            auto const signature = patchbay::BlockSettingsSignature(target->Kind, settings);

            m_stepEditorBase = signature;
            m_stepEditorStepBase = signature;

            if (signature == patchbay::BlockSettingsSignature(target->Kind, target->Settings))
            {
                return;
            }

            target->Settings = std::move(settings);

            CommitChange(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the step's settings.")
    }

    void MainWindow::EndStepEditing() noexcept
    {
        try
        {
            if (m_editingBlockId.empty())
            {
                return;
            }

            StopLearning();

            if (m_dialogCurveEditor != nullptr)
            {
                m_dialogCurveEditor->Stop();
                m_dialogCurveEditor = nullptr;
            }

            m_editingBlockId.clear();
            m_stepEditorBase.clear();
            m_stepEditorStepBase.clear();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish editing the step.")
    }

    void MainWindow::CloseStepEditor() noexcept
    {
        try
        {
            EndStepEditing();

            // Not from inside whatever is changing the patch or the panes.
            if (auto const queue = DispatcherQueue(); queue != nullptr && !m_closing && m_dockManager != nullptr)
            {
                queue.TryEnqueue([weak = get_weak()]() noexcept
                    {
                        try
                        {
                            if (auto const window = weak.get(); window != nullptr && !window->m_closing &&
                                window->m_editingBlockId.empty())
                            {
                                window->CloseDockedPane(std::wstring{ patchbay::StepEditorPaneId });
                            }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to close the step's settings.")
                    });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the step's settings.")
    }

    void MainWindow::FollowPatchInStepEditor() noexcept
    {
        try
        {
            if (m_editingBlockId.empty() || !m_stepEditorInPane || m_closing || m_stepEditorAsking)
            {
                return;
            }

            auto const* patch = CurrentPatch();
            auto const* block = patch == nullptr ? nullptr : patch->FindBlock(m_editingBlockId);

            // The step was deleted, or undone away.
            if (block == nullptr || block->Kind != m_editingKind)
            {
                CloseStepEditor();
                return;
            }

            if (m_dockManager != nullptr)
            {
                m_dockManager->SetPaneTitle(std::wstring{ patchbay::StepEditorPaneId },
                    std::wstring{ patchbay::BlockDisplayName(*block) });
            }

            // Changed from somewhere else. Unapplied edits are kept; otherwise the editor follows.
            if (Signature(block->Kind, block->Settings) != m_stepEditorStepBase && !StepEditorDirty())
            {
                auto const blockId = m_editingBlockId;
                LoadStepEditor(blockId, false);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to follow the patch in the step's settings.")
    }

    _Use_decl_annotations_
    void MainWindow::AskStepEditorMayClose(std::function<void(bool)> answer) noexcept
    {
        try
        {
            if (m_closing || !StepEditorDirty())
            {
                answer(true);
                return;
            }

            if (m_stepEditorAsking)
            {
                answer(false);
                return;
            }

            [](winrt::com_ptr<MainWindow> window, std::function<void(bool)> reply) -> winrt::fire_and_forget
                {
                    auto mayClose = false;

                    try
                    {
                        mayClose = co_await window->AskToKeepStepEditsAsync();
                    }
                    catch (...)
                    {
                        MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to ask about the step's unapplied settings.");
                    }

                    try
                    {
                        reply(mayClose);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to close the step's settings.")
                }(get_strong(), std::move(answer));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to ask whether the step's settings may close.")
    }

    winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::AskToKeepStepEditsAsync()
    {
        auto strong = get_strong();

        if (m_stepEditorAsking || m_closing)
        {
            co_return false;
        }

        m_stepEditorAsking = true;
        auto const done = wil::scope_exit([this]() noexcept { m_stepEditorAsking = false; });

        try
        {
            auto const* patch = CurrentPatch();
            auto const* block = patch == nullptr ? nullptr : patch->FindBlock(m_editingBlockId);

            // Nothing left to apply them to.
            if (block == nullptr)
            {
                co_return true;
            }

            controls::ContentDialog dialog{};
            dialog.XamlRoot(DialogRootFor(std::wstring{ patchbay::StepEditorPaneId }));

            if (auto const style = xaml::Application::Current().Resources().TryLookup(winrt::box_value(L"DefaultContentDialogStyle")))
            {
                dialog.Style(style.as<xaml::Style>());
            }

            dialog.RequestedTheme(RootGrid().ActualTheme());
            dialog.Title(winrt::box_value(resources::FormatString(L"StepEditorAskTitleFormat",
                std::wstring{ patchbay::BlockDisplayName(*block) })));

            controls::TextBlock text{};
            text.Text(resources::GetString(L"StepEditorAskText"));
            text.TextWrapping(xaml::TextWrapping::Wrap);
            dialog.Content(text);

            dialog.PrimaryButtonText(resources::GetString(L"StepEditorAskApply"));
            dialog.SecondaryButtonText(resources::GetString(L"StepEditorAskDiscard"));
            dialog.CloseButtonText(resources::GetString(L"StepEditorAskCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);

            auto const result = co_await dialog.ShowAsync();

            if (m_closing)
            {
                co_return false;
            }

            if (result == controls::ContentDialogResult::Primary)
            {
                ApplyStepEditor();
                co_return true;
            }

            co_return result == controls::ContentDialogResult::Secondary;
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to ask about the step's unapplied settings.");
        }

        co_return false;
    }

    xaml::UIElement MainWindow::MakeTracePane()
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);

        if (m_tracePane != nullptr)
        {
            Unparent(m_tracePane);
            return m_tracePane;
        }

        controls::StackPanel content{};
        content.Spacing(12);
        content.Padding(xaml::ThicknessHelper::FromLengths(16, 12, 16, 0));
        content.MaxWidth(720);
        content.HorizontalAlignment(xaml::HorizontalAlignment::Left);

        controls::ScrollViewer scroller{};
        scroller.Content(content);
        scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
        scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);

        controls::StackPanel footer{};

        auto run = FooterButton(L"TracePaneRun", L"TracePaneRunButton");
        UseAccentStyle(run);
        run.IsEnabled(false);

        run.Click([weak = get_weak()](auto&&, auto&&) noexcept
            {
                try
                {
                    auto const strong = weak.get();

                    if (strong == nullptr || strong->m_closing || !strong->m_tracePaneRunTrace)
                    {
                        return;
                    }

                    // Held while it runs: running it can make the choices again.
                    auto const runTrace = strong->m_tracePaneRunTrace;
                    runTrace();

                    // The trace is shown on the patch, so the patch comes forward.
                    if (strong->m_dockManager != nullptr && !strong->m_closing)
                    {
                        std::wstring const patchPane{ patchbay::PatchPaneId };

                        strong->m_dockManager->ActivatePane(patchPane);
                        strong->m_dockManager->FocusPane(patchPane);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to trace the messages.")
            });

        footer.Children().Append(run);

        auto pane = PaneWithFooter(scroller, footer);

        xaml::Automation::AutomationProperties::SetAutomationId(pane, winrt::hstring{ patchbay::TracePaneId });
        xaml::Automation::AutomationProperties::SetName(pane, resources::GetString(L"PaneTraceTitle"));

        m_tracePane = pane;
        m_tracePaneContent = content;
        m_tracePaneRun = run;
        m_tracePaneSources.clear();
        m_tracePaneRunTrace = nullptr;

        // Filled once the library has put it in place, which is also how a trace pane kept from
        // last time gets its choices.
        if (auto const queue = DispatcherQueue())
        {
            queue.TryEnqueue([weak = get_weak()]() noexcept
                {
                    if (auto const window = weak.get(); window != nullptr && !window->m_closing)
                    {
                        window->RefreshTracePane(true);
                    }
                });
        }

        return pane;
    }

    void MainWindow::OpenTracePane() noexcept
    {
        try
        {
            std::wstring const paneId{ patchbay::TracePaneId };

            if (m_closing || m_dockManager == nullptr)
            {
                return;
            }

            ShowDockedPane(paneId);

            if (m_closing || m_dockManager == nullptr || !IsDockedPaneOpen(paneId))
            {
                return;
            }

            RefreshTracePane(true);
            m_dockManager->FocusPane(paneId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the trace's choices.")
    }

    _Use_decl_annotations_
    void MainWindow::RefreshTracePane(bool force) noexcept
    {
        try
        {
            if (m_closing || m_tracePaneContent == nullptr || m_tracePaneRun == nullptr ||
                !IsDockedPaneOpen(std::wstring{ patchbay::TracePaneId }))
            {
                return;
            }

            auto signature = TraceSourcesSignature(CurrentPatch());

            if (!force && signature == m_tracePaneSources)
            {
                return;
            }

            m_tracePaneSources = std::move(signature);
            m_tracePaneRun.IsEnabled(false);

            m_tracePaneRunTrace = BuildTraceChoices(m_tracePaneContent,
                [weak = get_weak()](bool any)
                {
                    if (auto const strong = weak.get(); strong != nullptr && strong->m_tracePaneRun != nullptr)
                    {
                        strong->m_tracePaneRun.IsEnabled(any);
                    }
                },
                true);

            if (!m_tracePaneRunTrace)
            {
                m_tracePaneContent.Children().Clear();
                m_tracePaneContent.Children().Append(patchbay::parts::Hint(resources::GetString(L"TraceNothingToTrace")));
                m_tracePaneRun.IsEnabled(false);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the trace's choices.")
    }

    _Use_decl_annotations_
    xaml::XamlRoot MainWindow::DialogRootFor(std::wstring const& paneId) noexcept
    {
        try
        {
            xaml::UIElement element{ nullptr };

            if (m_dockManager != nullptr && !m_closing)
            {
                if (paneId == patchbay::StepEditorPaneId) { element = m_stepEditorPane; }
                else if (paneId == patchbay::TracePaneId) { element = m_tracePane; }
                else if (paneId == patchbay::ScriptPaneId) { element = m_scriptPane; }
                else if (paneId == patchbay::PatchPaneId) { element = PatchPanePanel(); }
                else if (paneId == patchbay::InspectorPaneId) { element = InspectorPanel(); }
                else if (paneId == patchbay::StepsPaneId) { element = StepsPanel(); }
                else if (paneId == patchbay::EndpointsPaneId) { element = EndpointsPanel(); }
                else if (paneId == patchbay::MemoriesPaneId) { element = LogicNamesPanel(); }
            }

            // Over the pane's own window when it's torn off and showing.
            if (element != nullptr && element.XamlRoot() != nullptr &&
                media::VisualTreeHelper::GetParent(element) != nullptr)
            {
                return element.XamlRoot();
            }

            return Content().XamlRoot();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find where to show a question.")

        return nullptr;
    }

    xaml::XamlRoot MainWindow::AskingRoot() noexcept
    {
        try
        {
            auto const main = Content().XamlRoot();
            auto const foreground = ::GetForegroundWindow();

            if (m_closing || foreground == nullptr)
            {
                return main;
            }

            for (auto const& [id, weak] : m_hostRoots)
            {
                auto const root = weak.get();

                if (root == nullptr || root.XamlRoot() == nullptr || root.XamlRoot() == main)
                {
                    continue;
                }

                auto const xamlRoot = root.XamlRoot();

                if (winrt::Microsoft::UI::GetWindowFromWindowId(xamlRoot.ContentIslandEnvironment().AppWindowId()) == foreground)
                {
                    return xamlRoot;
                }
            }

            return main;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find where to show a question.")

        return nullptr;
    }

    _Use_decl_annotations_
    winrt::Windows::Foundation::IAsyncOperation<controls::ContentDialogResult> MainWindow::ShowDialogOnAsync(
        controls::ContentDialog declared, xaml::XamlRoot root)
    {
        auto strong = get_strong();

        auto const main = Content().XamlRoot();

        if (root == nullptr || root == main)
        {
            declared.XamlRoot(main);
            co_return co_await declared.ShowAsync();
        }

        // The declared dialog belongs to this window, so a new one shows its content over the other.
        controls::ContentDialog dialog{};
        dialog.XamlRoot(root);

        if (auto const style = xaml::Application::Current().Resources().TryLookup(winrt::box_value(L"DefaultContentDialogStyle")))
        {
            dialog.Style(style.try_as<xaml::Style>());
        }

        if (auto const content = root.Content().try_as<xaml::FrameworkElement>())
        {
            dialog.RequestedTheme(content.ActualTheme());
        }

        for (auto const& resource : declared.Resources())
        {
            dialog.Resources().Insert(resource.Key(), resource.Value());
        }

        dialog.Title(declared.Title());
        dialog.PrimaryButtonText(declared.PrimaryButtonText());
        dialog.SecondaryButtonText(declared.SecondaryButtonText());
        dialog.CloseButtonText(declared.CloseButtonText());
        dialog.DefaultButton(declared.DefaultButton());
        dialog.IsPrimaryButtonEnabled(declared.IsPrimaryButtonEnabled());
        dialog.IsSecondaryButtonEnabled(declared.IsSecondaryButtonEnabled());
        xaml::Automation::AutomationProperties::SetAutomationId(dialog,
            xaml::Automation::AutomationProperties::GetAutomationId(declared));
        xaml::Automation::AutomationProperties::SetName(dialog,
            xaml::Automation::AutomationProperties::GetName(declared));

        // The code that checks what's typed turns the declared dialog's buttons on and off.
        auto const primaryToken = declared.RegisterPropertyChangedCallback(
            controls::ContentDialog::IsPrimaryButtonEnabledProperty(),
            [weakDialog = winrt::make_weak(dialog)](xaml::DependencyObject const& sender, xaml::DependencyProperty const&)
            {
                if (auto const shown = weakDialog.get())
                {
                    shown.IsPrimaryButtonEnabled(sender.as<controls::ContentDialog>().IsPrimaryButtonEnabled());
                }
            });

        // A torn-off window can be much smaller than the patch window, so the content is made to
        // fit across it and scrolls down. Its own width comes back with it.
        auto const content = declared.Content();
        auto const element = content.try_as<xaml::FrameworkElement>();
        auto const ownWidth = element != nullptr ? element.Width() : std::numeric_limits<double>::quiet_NaN();
        auto const space = ::midiapp::DialogContentSpace(root);

        declared.Content(nullptr);

        if (element != nullptr && !std::isnan(ownWidth) && ownWidth > space.Width)
        {
            element.Width(space.Width);
        }

        controls::ScrollViewer scroller{};
        scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
        scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        scroller.MaxHeight(space.Height);
        scroller.Content(content);
        dialog.Content(scroller);

        auto putBack = wil::scope_exit([declared, dialog, scroller, content, element, ownWidth, primaryToken]() noexcept
            {
                try
                {
                    declared.UnregisterPropertyChangedCallback(controls::ContentDialog::IsPrimaryButtonEnabledProperty(), primaryToken);
                    dialog.Content(nullptr);
                    scroller.Content(nullptr);

                    if (element != nullptr)
                    {
                        element.Width(ownWidth);
                    }

                    declared.Content(content);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to put a dialog's content back.")
            });

        co_return co_await dialog.ShowAsync();
    }
}
