// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerLayout.h"
#include "DockManager.h"
#include "DockText.h"

namespace winrt::midisequencer::implementation
{
    struct ShellClipEditorSlot
    {
        std::wstring Id{};
        seq::ClipEditorTarget Target{};
        xaml::FrameworkElement Child{ nullptr };
        controls::Border Container{ nullptr };
        std::weak_ptr<docking::ui::DockManager> Manager{};
        docking::PaneRegistration Registration{};
        bool Registering{};
        bool Retiring{};
        bool Withdrawn{};
        bool Waiting{};
        bool RetirementRunning{};
        bool FactoryUsed{};
        bool Removed{};
        uint64_t AttachRequest{};
        std::function<void()> AttachAfterRemoval{};
    };

    namespace
    {
        bool SameTab(_In_ seq::ClipEditorTarget const& left, _In_ seq::ClipEditorTarget const& right) noexcept
        {
            return left.Instance == right.Instance && left.Context.Document == right.Context.Document &&
                left.Context.ClipId == right.Context.ClipId;
        }

        bool SameTarget(_In_ seq::ClipEditorTarget const& left, _In_ seq::ClipEditorTarget const& right) noexcept
        {
            return left.Instance == right.Instance && left.Context == right.Context;
        }
    }

    void MainWindow::InitializeShellEditorCallbacks()
    {
        THROW_HR_IF(E_UNEXPECTED, !m_dockManager || !m_shellLayoutStore || m_reconcileClipEditorPane ||
            m_publishClipEditorPane || m_requestClipEditorPaneClose || !m_shellClipEditors.empty() || !m_retiringShellClipEditors.empty());
        auto rollback = wil::scope_exit([&]() noexcept
        {
            m_reconcileClipEditorPane = {};
            m_publishClipEditorPane = {};
            m_requestClipEditorPaneClose = {};
        });
        auto const weak = get_weak();
        m_reconcileClipEditorPane = [weak](auto const& child, auto const& oldTarget, auto const& replacement)
        {
            if (auto window = weak.get()) { window->ReconcileShellClipEditor(child, oldTarget, replacement); }
        };
        m_publishClipEditorPane = [weak](auto const& target)
        {
            if (auto window = weak.get()) { window->PublishShellClipEditor(target); }
        };
        m_requestClipEditorPaneClose = [weak](auto const& child)
        {
            if (auto window = weak.get()) { window->RequestCloseShellClipEditor(child); }
        };
        rollback.release();
    }

    _Use_decl_annotations_
    bool MainWindow::ShellClipEditorCurrent(std::shared_ptr<ShellClipEditorSlot> const& slot) const noexcept
    {
        if (!slot || m_closing || slot->Retiring || !IsShellManager(slot->Manager)) { return false; }
        auto const found = m_shellClipEditors.find(slot->Id);
        return found != m_shellClipEditors.end() && found->second == slot && m_clipEditors.FindTarget(slot->Target);
    }

    _Use_decl_annotations_
    void MainWindow::RememberShellClipEditorOpening(std::shared_ptr<ShellClipEditorSlot> const& slot)
    {
        if (slot->Retiring || (!slot->Registration && !slot->Registering)) { return; }
        THROW_HR_IF(RO_E_CLOSED, !IsShellManager(slot->Manager));
        auto const manager = m_dockManager.get();
        auto current = manager->Registration(slot->Id);
        THROW_HR_IF(RO_E_CLOSED, !current || (slot->Registration && current.registration != slot->Registration.registration));
        slot->Registration = std::move(current);
    }

    _Use_decl_annotations_
    void MainWindow::PublishShellClipEditor(seq::ClipEditorTarget const& target) noexcept
    {
        auto stage = L"validateTarget";
        seq::TraceOperation(L"clip.editor.publish", L"begin");
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            if (m_closing || !manager || !m_clipEditors.FindTarget(target)) { return; }
            auto const id = L"pane.clipEditor:" + target.Context.ClipId;
            auto const existing = m_shellClipEditors.find(id);
            if (existing != m_shellClipEditors.end())
            {
                stage = L"attachExisting";
                auto const slot = existing->second;
                THROW_HR_IF(RO_E_CLOSED, !SameTarget(slot->Target, target));
                AttachShellClipEditor(slot);
                return;
            }

            stage = L"createSlot";
            auto slot = std::make_shared<ShellClipEditorSlot>();
            slot->Id = id;
            slot->Target = target;
            slot->Manager = m_dockManager;
            slot->Container = controls::Border{};
            stage = L"createPane";
            auto const child = CreateClipEditorPane(target);
            slot->Child = child;
            auto rollback = wil::scope_exit([&]() noexcept { RetireClipEditorPane(child); });
            THROW_HR_IF(RO_E_CLOSED, m_closing || m_dockManager.get() != manager || !m_clipEditors.FindTarget(target));
            stage = L"rememberSlot";
            auto const inserted = m_shellClipEditors.emplace(id, slot).second;
            THROW_HR_IF(RO_E_CLOSED, !inserted);
            auto remove = wil::scope_exit([&]() noexcept
            {
                auto const found = m_shellClipEditors.find(id);
                if (found != m_shellClipEditors.end() && found->second == slot &&
                    slot->Child == child && SameTarget(slot->Target, target)) { m_shellClipEditors.erase(found); }
            });
            stage = L"setChild";
            slot->Container.Child(child);
            THROW_HR_IF(RO_E_CLOSED, !ShellClipEditorCurrent(slot) || slot->Child != child || !SameTarget(slot->Target, target));
            remove.release();
            rollback.release();

            // A new tab has a live presenter now, even while the old same-ID registration is Busy.
            stage = L"queueAttachment";
            AttachShellClipEditor(slot);
            seq::TraceOperation(L"clip.editor.publish", L"attachmentReturned");
        }
        catch (...)
        {
            seq::TraceOperationFailure(L"clip.editor.publish", stage, LOG_CAUGHT_EXCEPTION());
            ReportShellEditorFailure();
        }
    }

    _Use_decl_annotations_
    void MainWindow::ReconcileShellClipEditor(xaml::FrameworkElement const& child,
        seq::ClipEditorTarget const& oldTarget, std::optional<seq::ClipEditorTarget> const& replacement) noexcept
    {
        std::shared_ptr<ShellClipEditorSlot> slot{};
        xaml::FrameworkElement created{ nullptr };
        try
        {
            auto const owner = get_strong();
            auto const id = L"pane.clipEditor:" + oldTarget.Context.ClipId;
            auto const found = m_shellClipEditors.find(id);
            if (found == m_shellClipEditors.end() || found->second->Child != child || !SameTab(found->second->Target, oldTarget)) { return; }
            slot = found->second;
            RememberShellClipEditorOpening(slot);
            if (!replacement || m_closing)
            {
                RetireShellClipEditor(slot);
                return;
            }

            THROW_HR_IF(RO_E_CLOSED, slot->Retiring || !SameTab(slot->Target, *replacement) || !m_clipEditors.FindTarget(*replacement));
            created = CreateClipEditorPane(*replacement);
            auto const current = m_shellClipEditors.find(id);
            THROW_HR_IF(RO_E_CLOSED, m_closing || current == m_shellClipEditors.end() || current->second != slot ||
                slot->Retiring || slot->Child != child || !SameTab(slot->Target, oldTarget) || !m_clipEditors.FindTarget(*replacement));
            slot->Target = *replacement;
            slot->Child = created;
            slot->Container.Child(created);
            created = nullptr;
            if (ShellClipEditorCurrent(slot))
            {
                auto const manager = m_dockManager.get();
                if (!slot->Registration || !manager->Current().Contains(slot->Id)) { AttachShellClipEditor(slot); }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (created) { RetireClipEditorPane(created); }
            if (slot)
            {
                auto const found = m_shellClipEditors.find(slot->Id);
                if (found != m_shellClipEditors.end() && found->second == slot &&
                    (slot->Child == child || (created && slot->Child == created)))
                {
                    RetireShellClipEditor(slot);
                }
            }
            ReportShellEditorFailure();
        }
    }

    _Use_decl_annotations_
    xaml::UIElement MainWindow::CreateShellClipEditorContainer(std::shared_ptr<ShellClipEditorSlot> slot)
    {
        auto const owner = get_strong();
        THROW_HR_IF(RO_E_CLOSED, !ShellClipEditorCurrent(slot));
        RememberShellClipEditorOpening(slot);
        if (!std::exchange(slot->FactoryUsed, true)) { return slot->Container; }

        // WinUI can refuse cross-window reparenting. The replacement keeps the exact logical tab.
        auto const target = slot->Target;
        auto const oldChild = slot->Child;
        auto finished = FinishClipEditorPaneEdit(oldChild);
        if (!finished.IsDone())
        {
            ReportShellDialogResult(finished);
            winrt::throw_hresult(E_ILLEGAL_METHOD_CALL);
        }
        THROW_HR_IF(RO_E_CLOSED, !ShellClipEditorCurrent(slot) || slot->Child != oldChild || !SameTarget(slot->Target, target));
        controls::Border container{};
        auto const child = CreateClipEditorPane(target);
        auto rollback = wil::scope_exit([&]() noexcept { RetireClipEditorPane(child); });
        THROW_HR_IF(RO_E_CLOSED, !ShellClipEditorCurrent(slot) || slot->Child != oldChild || !SameTarget(slot->Target, target));
        container.Child(child);
        THROW_HR_IF(RO_E_CLOSED, !ShellClipEditorCurrent(slot) || slot->Child != oldChild || !SameTarget(slot->Target, target));
        RetireClipEditorPane(oldChild);
        try
        {
            if (slot->Container.Child() == oldChild) { slot->Container.Child(nullptr); }
            THROW_HR_IF(RO_E_CLOSED, !ShellClipEditorCurrent(slot) || slot->Child != oldChild || !SameTarget(slot->Target, target));
            slot->Container = container;
            slot->Child = child;
        }
        catch (...)
        {
            if (slot->Child == oldChild && SameTarget(slot->Target, target)) { RetireShellClipEditor(slot); }
            throw;
        }
        rollback.release();
        return container;
    }

    _Use_decl_annotations_
    void MainWindow::AttachShellClipEditor(std::shared_ptr<ShellClipEditorSlot> slot) noexcept
    {
        auto stage = L"captureRequest";
        seq::TraceOperation(L"clip.editor.attach", L"begin");
        try
        {
            auto const owner = get_strong();
            if (!ShellClipEditorCurrent(slot)) { return; }
            auto const manager = m_dockManager.get();
            auto const old = m_retiringShellClipEditors.find(slot->Id);
            auto const retiring = old != m_retiringShellClipEditors.end() ? old->second : nullptr;
            auto const request = ++slot->AttachRequest;
            auto const work = [weak = get_weak(), expected = std::weak_ptr{ slot }, request,
                retiring = std::weak_ptr<ShellClipEditorSlot>{ retiring },
                navigation = m_editorNavigation, target = slot->Target, child = winrt::make_weak(slot->Child),
                focusedPane = manager->FocusedPane(), focusedWindow = manager->FocusedWindow()]() noexcept
            {
                try
                {
                    auto const window = weak.get();
                    auto const current = expected.lock();
                    if (!window || !current || current->AttachRequest != request ||
                        !window->ShellClipEditorCurrent(current) || !SameTarget(current->Target, target) ||
                        current->Child != child.get())
                    {
                        MIDIAPP_LOG_INFO(L"A superseded clip editor attachment was discarded.");
                        return;
                    }
                    if (auto previous = retiring.lock(); previous && !previous->Removed)
                    {
                        if (!previous->Waiting && !previous->RetirementRunning)
                        {
                            window->RetryShellClipEditorRetirement(previous);
                        }
                        return;
                    }
                    seq::TraceOperation(L"clip.editor.attach", L"dispatch");
                    window->AttachShellClipEditorNow(current, navigation, focusedPane, focusedWindow);
                }
                catch (winrt::hresult_error const& ex)
                {
                    seq::TraceOperationFailure(L"clip.editor.attach", L"dispatch", static_cast<HRESULT>(ex.code()));
                    MIDIAPP_LOG_HRESULT_EXCEPTION(ex, L"Unable to continue a pending clip editor attachment.");
                }
                catch (...)
                {
                    seq::TraceOperationFailure(L"clip.editor.attach", L"dispatch", LOG_CAUGHT_EXCEPTION());
                }
            };
            auto post = [weak = get_weak(), work]() noexcept
            {
                auto const window = weak.get();
                if (!window || window->m_closing) { return; }
                try
                {
                    THROW_HR_IF(E_UNEXPECTED, !window->DispatcherQueue().TryEnqueue(
                        winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, work));
                }
                catch (...)
                {
                    seq::TraceOperationFailure(L"clip.editor.attach", L"enqueue", LOG_CAUGHT_EXCEPTION());
                    window->ReportShellEditorFailure();
                }
            };
            if (retiring)
            {
                stage = L"waitForRetirement";
                THROW_HR_IF(E_UNEXPECTED, slot->Registration);
                // This continuation belongs to the new request, not the old retirement's pane ID.
                retiring->AttachAfterRemoval = post;
                // A new request may retry a past refusal once; only Busy has an automatic retry.
                if (!retiring->Waiting && !retiring->RetirementRunning) { post(); }
                return;
            }
            // Navigation can publish from a transition hook or a factory. Attach after it returns.
            stage = L"enqueue";
            post();
        }
        catch (...)
        {
            seq::TraceOperationFailure(L"clip.editor.attach", stage, LOG_CAUGHT_EXCEPTION());
            ReportShellEditorFailure();
        }
    }

    _Use_decl_annotations_
    void MainWindow::AttachShellClipEditorNow(std::shared_ptr<ShellClipEditorSlot> slot, uint64_t navigation,
        std::wstring const& focusedPane, docking::WindowId focusedWindow) noexcept
    {
        auto stage = L"validateTarget";
        seq::TraceOperation(L"clip.editor.attachNow", L"begin");
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            if (!ShellClipEditorCurrent(slot) || !manager) { return; }
            THROW_HR_IF(E_UNEXPECTED, slot->Registering || m_retiringShellClipEditors.contains(slot->Id));
            auto const target = slot->Target;
            auto const child = slot->Child;
            if (!slot->Registration)
            {
                stage = L"buildPaneSpec";
                THROW_HR_IF(E_UNEXPECTED, manager->Pane(slot->Id) != nullptr);
                docking::ui::PaneSpec spec{};
                spec.id = slot->Id;
                auto const clip = seq::FindClip(m_doc, slot->Target.Context.ClipId);
                THROW_HR_IF(RO_E_CLOSED, !clip);
                spec.title = clip->Name;
                spec.defaultPlace = seq::PlaceNewClipEditor;
                spec.contentMinHeight = [weak = get_weak(), expected = std::weak_ptr{ slot }]()
                {
                    auto const window = weak.get();
                    auto const current = expected.lock();
                    if (!window || !current || !window->ShellClipEditorCurrent(current)) { return 0.0; }
                    for (auto const& pane : window->m_editorPanes)
                    {
                        if (pane->Root() == current->Child) { return pane->m_contentMinHeight; }
                    }
                    return 0.0;
                };
                ConfigureShellPaneEscape(spec);
                spec.create = [weak = get_weak(), expected = std::weak_ptr{ slot }]() -> xaml::UIElement
                {
                    auto const window = weak.get();
                    auto const current = expected.lock();
                    THROW_HR_IF(RO_E_CLOSED, !window || !current);
                    return seq::HostPaneContent(window->CreateShellClipEditorContainer(current), winrt::hstring{ current->Id });
                };
                spec.mayClose = [weak = get_weak(), expected = std::weak_ptr{ slot }](auto const&, auto answer)
                {
                    auto const window = weak.get();
                    auto const current = expected.lock();
                    auto result = window && current ? window->PrepareShellClipEditorClose(current) : seq::CommandStale(seq::StaleReason::ObjectGone);
                    if (window) { window->ReportShellDialogResult(result); }
                    answer(result.IsDone());
                };
                slot->Registering = true;
                try
                {
                    stage = L"registerPane";
                    manager->RegisterPane(std::move(spec));
                    if (m_closing || m_dockManager.get() != manager)
                    {
                        slot->Registering = false;
                        return;
                    }
                    stage = L"captureRegistration";
                    if (!slot->Removed && !slot->Registration) { slot->Registration = manager->Registration(slot->Id); }
                }
                catch (...)
                {
                    slot->Registering = false;
                    if (!slot->Removed && !m_closing && m_dockManager.get() == manager)
                    {
                        if (!slot->Registration) { slot->Registration = manager->Registration(slot->Id); }
                        RetireShellClipEditor(slot);
                    }
                    throw;
                }
                slot->Registering = false;
            }
            if (slot->Removed) { return; }
            if (slot->Retiring)
            {
                RetryShellClipEditorRetirement(slot);
                return;
            }
            if (!ShellClipEditorCurrent(slot) || !SameTarget(slot->Target, target) || slot->Child != child) { return; }
            auto result = seq::CommandDone();
            if (navigation == m_editorNavigation && m_editorClipId == target.Context.ClipId &&
                manager->FocusedPane() == focusedPane && manager->FocusedWindow() == focusedWindow)
            {
                stage = L"openPane";
                result = OpenShellPane(slot->Id);
            }
            else if (!manager->Current().Contains(slot->Id))
            {
                stage = L"changeLayout";
                // A delayed tab must not replace the tab or focus selected by a later navigation.
                auto const fallback = manager->Pane(slot->Id)->defaultPlace;
                ShellTransitionOperation operation{ *this };
                auto const opened = manager->ChangeLayout([&](docking::Layout& layout)
                {
                    auto const before = layout;
                    if (!layout.Open(slot->Id, fallback)) { return false; }
                    auto const place = layout.Find(slot->Id);
                    auto const previous = place ? before.FindNode(place->group) : nullptr;
                    if (previous && previous->ActivePane()) { layout.Activate(*previous->ActivePane()); }
                    return true;
                }, docking::ui::text::Format(L"PaneOpened", { manager->PaneTitle(slot->Id) }));
                if (m_closing) { result = seq::CommandCanceled(seq::CanceledReason::Closing); }
                else if (manager != m_dockManager.get()) { result = seq::CommandCanceled(seq::CanceledReason::Superseded); }
                else if (!m_shellTransitionResult.IsDone()) { result = m_shellTransitionResult; }
                else if (!opened) { result = seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            }
            stage = L"rememberOpening";
            if (result.IsDone() && !slot->Retiring) { RememberShellClipEditorOpening(slot); }
            stage = L"reportResult";
            ReportShellDialogResult(result);
            seq::TraceOperation(L"clip.editor.attachNow", L"resultReported");
        }
        catch (...)
        {
            seq::TraceOperationFailure(L"clip.editor.attachNow", stage, LOG_CAUGHT_EXCEPTION());
            ReportShellEditorFailure();
        }
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::PrepareShellClipEditorClose(std::shared_ptr<ShellClipEditorSlot> slot) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const retired = m_retiringShellClipEditors.find(slot->Id);
            if (slot->Withdrawn && IsShellManager(slot->Manager) &&
                retired != m_retiringShellClipEditors.end() && retired->second == slot) { return seq::CommandDone(); }
            if (!ShellClipEditorCurrent(slot)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
            auto const target = slot->Target;
            auto const child = slot->Child;
            auto const finished = FinishClipEditorPaneEdit(child);
            if (!finished.IsDone()) { return finished; }
            if (!ShellClipEditorCurrent(slot) || slot->Child != child || !SameTarget(slot->Target, target))
            {
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }
            return seq::CommandDone();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed };
        }
    }

    _Use_decl_annotations_
    void MainWindow::RequestCloseShellClipEditor(xaml::FrameworkElement const& child) noexcept
    {
        try
        {
            auto const owner = get_strong();
            auto const manager = m_dockManager.get();
            if (m_closing || !manager) { return; }
            auto const found = std::find_if(m_shellClipEditors.begin(), m_shellClipEditors.end(),
                [&](auto const& item) { return item.second->Child == child; });
            THROW_HR_IF(RO_E_CLOSED, found == m_shellClipEditors.end());
            auto const slot = found->second;
            RememberShellClipEditorOpening(slot);
            auto const target = slot->Target;
            auto const registration = slot->Registration;
            THROW_HR_IF(RO_E_CLOSED, !ShellClipEditorCurrent(slot) || !registration);
            auto const started = manager->AskPanesMayClose({ slot->Id },
                [weak = get_weak(), expected = std::weak_ptr{ slot }, target, registration](bool yes) noexcept
                {
                    if (!yes) { return; }
                    auto const window = weak.get();
                    if (!window) { return; }
                    try
                    {
                        auto const current = expected.lock();
                        THROW_HR_IF(RO_E_CLOSED, !current || !window->ShellClipEditorCurrent(current) ||
                            !SameTarget(current->Target, target) || current->Registration.registration != registration.registration ||
                            current->Registration.opening != registration.opening);
                        auto result = window->HideShellPane(current->Id);
                        window->ReportShellDialogResult(result);
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        window->ReportShellEditorFailure();
                    }
                });
            if (!started) { ReportShellEditorFailure(); }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportShellEditorFailure();
        }
    }

    _Use_decl_annotations_
    void MainWindow::StageShellClipEditorRetirement(std::shared_ptr<ShellClipEditorSlot> const& slot)
    {
        if (slot->Retiring) { return; }
        auto const found = m_shellClipEditors.find(slot->Id);
        THROW_HR_IF(RO_E_CLOSED, found == m_shellClipEditors.end() || found->second != slot);
        if (slot->Registration || slot->Registering)
        {
            THROW_HR_IF(E_UNEXPECTED, m_retiringShellClipEditors.contains(slot->Id));
            auto node = m_shellClipEditors.extract(found);
            m_retiringShellClipEditors.insert(std::move(node));
        }
        else
        {
            m_shellClipEditors.erase(found);
        }
        slot->Retiring = true;
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::RetireShellClipEditor(std::shared_ptr<ShellClipEditorSlot> slot) noexcept
    {
        try
        {
            auto const owner = get_strong();
            if (slot->Removed) { return seq::CommandDone(); }
            if (!slot->Retiring) { RememberShellClipEditorOpening(slot); }
            StageShellClipEditorRetirement(slot);
            if (auto const child = slot->Child)
            {
                RetireClipEditorPane(child);
                auto const attached = slot->Container.Child();
                THROW_HR_IF(E_UNEXPECTED, attached && attached != child);
                if (attached == child) { slot->Container.Child(nullptr); }
                THROW_HR_IF(E_UNEXPECTED, slot->Container.Child() != nullptr);
                slot->Child = nullptr;
            }
            if (!slot->Registration || slot->Waiting) { return seq::CommandDone(); }
            return RetryShellClipEditorRetirement(slot);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportShellEditorFailure();
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed, .MessageShown = true };
        }
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::RetryShellClipEditorRetirement(std::shared_ptr<ShellClipEditorSlot> slot) noexcept
    {
        try
        {
            auto const owner = get_strong();
            if (slot->Removed) { return seq::CommandDone(); }
            auto const manager = m_dockManager.get();
            auto const found = m_retiringShellClipEditors.find(slot->Id);
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!IsShellManager(slot->Manager) || found == m_retiringShellClipEditors.end() ||
                found->second != slot || !slot->Retiring || !slot->Registration)
            {
                auto result = seq::CommandStale(seq::StaleReason::ObjectGone);
                ReportShellDialogResult(result);
                return result;
            }
            if (slot->Waiting || slot->RetirementRunning) { return seq::CommandDone(); }
            std::function<void()> ready = [weak = get_weak(), expected = std::weak_ptr{ slot }]() noexcept
            {
                if (auto window = weak.get())
                {
                    if (auto current = expected.lock())
                    {
                        current->Waiting = false;
                        window->RetryShellClipEditorRetirement(current);
                    }
                }
            };
            ShellTransitionOperation operation{ *this };
            slot->RetirementRunning = true;
            auto endRetirement = wil::scope_exit([&]() noexcept { slot->RetirementRunning = false; });
            slot->Withdrawn = true;
            auto const result = manager->RetirePane(slot->Registration, std::move(ready));
            if (result == docking::ui::PaneRetirement::Busy)
            {
                slot->Waiting = true;
                return seq::CommandDone();
            }
            if (result != docking::ui::PaneRetirement::Retired && result != docking::ui::PaneRetirement::Incomplete)
            {
                if (result == docking::ui::PaneRetirement::Stale) { slot->Withdrawn = false; }
                MIDIAPP_LOG_WARNING(L"The exact clip editor registration could not be retired.");
                auto failed = result == docking::ui::PaneRetirement::Stale ? seq::CommandStale(seq::StaleReason::ObjectGone) :
                    result == docking::ui::PaneRetirement::Refused && !m_shellTransitionResult.IsDone() ? m_shellTransitionResult :
                    seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The exact clip editor registration could not be retired.");
                ReportShellDialogResult(failed);
                return failed;
            }

            slot->Removed = true;
            auto attach = std::exchange(slot->AttachAfterRemoval, {});
            auto const retired = m_retiringShellClipEditors.find(slot->Id);
            if (retired != m_retiringShellClipEditors.end() && retired->second == slot) { m_retiringShellClipEditors.erase(retired); }
            auto saved = SaveShellLayout();
            ReportShellDialogResult(saved);
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (m_dockManager.get() != manager) { return seq::CommandCanceled(seq::CanceledReason::Superseded); }
            if (attach) { attach(); }
            return m_shellTransitionResult.IsDone() ? saved : m_shellTransitionResult;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportShellEditorFailure();
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed, .MessageShown = true };
        }
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::FinishShellClipEditor(std::wstring const& id, docking::DockTransition const& transition)
    {
        auto const retired = m_retiringShellClipEditors.find(id);
        if (retired != m_retiringShellClipEditors.end() && IsShellManager(retired->second->Manager))
        {
            auto const slot = retired->second;
            if (slot->Withdrawn) { return seq::CommandDone(); }
            if (transition.kind == docking::DockTransitionKind::Retire && slot->Retiring &&
                !m_clipEditors.FindTarget(slot->Target))
            {
                // A real retirement transition may also rebuild another old tab from a song reset.
                // Withdraw that exact tab while this gate is Busy; never finish its retired input.
                auto result = RetireShellClipEditor(slot);
                if (!result.IsDone()) { return result; }
                if (slot->Withdrawn || slot->Removed) { return seq::CommandDone(); }
            }
            return seq::CommandStale(seq::StaleReason::ObjectGone);
        }
        auto const found = m_shellClipEditors.find(id);
        if (found == m_shellClipEditors.end()) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
        auto const slot = found->second;
        return ShellClipEditorCurrent(slot) ? FinishClipEditorPaneEdit(slot->Child) : seq::CommandStale(seq::StaleReason::ObjectGone);
    }

    seq::CommandResult MainWindow::RememberShellClipEditorOpenings() noexcept
    {
        try
        {
            for (auto const& [id, slot] : m_shellClipEditors) { RememberShellClipEditorOpening(slot); }
            return seq::CommandDone();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportShellEditorFailure();
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed, .MessageShown = true };
        }
    }

    _Use_decl_annotations_
    void MainWindow::FinishShellClipEditorTransition(docking::DockTransition const& transition,
        docking::DockTransitionOutcome outcome) noexcept
    {
        try
        {
            auto const owner = get_strong();
            if (m_closing || outcome == docking::DockTransitionOutcome::RolledBack) { return; }
            auto openings = RememberShellClipEditorOpenings();
            if (!openings.IsDone())
            {
                RecordShellTransitionResult(std::move(openings));
                return;
            }
            struct ClosedSlot
            {
                std::shared_ptr<ShellClipEditorSlot> Slot;
                seq::ClipEditorTarget Target;
                xaml::FrameworkElement Child;
                docking::PaneRegistration Registration;
            };
            std::vector<ClosedSlot> panes{};
            for (auto const& [id, slot] : m_shellClipEditors)
            {
                if (slot->Registration && ShellClipEditorCurrent(slot) && id != transition.retired &&
                    transition.before.Contains(id) && !transition.after.Contains(id))
                {
                    panes.push_back({ slot, slot->Target, slot->Child, slot->Registration });
                }
            }
            for (auto const& pane : panes)
            {
                auto const& slot = pane.Slot;
                auto const& target = pane.Target;
                if (!ShellClipEditorCurrent(slot) || slot->Child != pane.Child || !SameTarget(slot->Target, target) ||
                    slot->Registration.registration != pane.Registration.registration || slot->Registration.opening != pane.Registration.opening) { continue; }
                if (m_editorClipId == target.Context.ClipId)
                {
                    CloseEditor();
                }
                else if (m_clipEditors.Close(target.Context.Document, target.Context.ClipId))
                {
                    ReconcileClipEditorPanes();
                }
                if (m_clipEditors.FindTarget(target))
                {
                    ReportShellEditorFailure();
                    RecordShellTransitionResult(seq::CommandResult{ .Status = seq::CommandStatus::Failed, .MessageShown = true });
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportShellEditorFailure();
            RecordShellTransitionResult(seq::CommandResult{ .Status = seq::CommandStatus::Failed, .MessageShown = true });
        }
    }

    seq::CommandResult MainWindow::RetireShellClipEditors() noexcept
    {
        try
        {
            if (m_shellClipEditors.empty()) { return seq::CommandDone(); }
            auto const owner = get_strong();
            struct CapturedSlot
            {
                std::shared_ptr<ShellClipEditorSlot> Slot;
                seq::ClipEditorTarget Target;
                xaml::FrameworkElement Child;
                controls::Border Container;
                std::weak_ptr<docking::ui::DockManager> Manager;
                docking::PaneRegistration Registration;
            };
            std::vector<CapturedSlot> panes{};
            panes.reserve(m_shellClipEditors.size());
            for (auto const& [id, slot] : m_shellClipEditors)
            {
                RememberShellClipEditorOpening(slot);
                THROW_HR_IF(E_UNEXPECTED, (slot->Registration || slot->Registering) && m_retiringShellClipEditors.contains(id));
                panes.push_back({ slot, slot->Target, slot->Child, slot->Container, slot->Manager, slot->Registration });
            }

            // Remove every old slot from the live map before detaching a child can raise an event.
            for (auto const& pane : panes) { StageShellClipEditorRetirement(pane.Slot); }
            auto result = seq::CommandDone();
            for (auto const& pane : panes)
            {
                auto const& slot = pane.Slot;
                if (slot->Removed || (slot->Retiring && !slot->Child)) { continue; }
                if (!SameTarget(slot->Target, pane.Target) || slot->Child != pane.Child || slot->Container != pane.Container ||
                    slot->Manager.owner_before(pane.Manager) || pane.Manager.owner_before(slot->Manager) ||
                    slot->Registration.registration != pane.Registration.registration ||
                    slot->Registration.opening != pane.Registration.opening)
                {
                    MIDIAPP_LOG_WARNING(L"A captured clip editor changed before its old child could be detached.");
                    ReportShellEditorFailure();
                    if (result.IsDone()) { result = seq::CommandResult{ .Status = seq::CommandStatus::Failed, .MessageShown = true }; }
                    continue;
                }
                auto retired = RetireShellClipEditor(slot);
                if (result.IsDone() && !retired.IsDone()) { result = std::move(retired); }
            }
            return result;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            ReportShellEditorFailure();
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed, .MessageShown = true };
        }
    }

    _Use_decl_annotations_
    void MainWindow::ReportShellEditorFailure(std::source_location source) noexcept
    {
        seq::TraceOperation(L"clip.editor", L"reportFailure", source);
        try
        {
            auto result = seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The shell could not update a clip editor pane.");
            ReportShellDialogResult(result);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to report a clip editor pane failure.")
    }
}
