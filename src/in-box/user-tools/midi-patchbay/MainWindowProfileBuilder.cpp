// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The MIDI-CI Profile Builder pane. The pane itself is shared with MIDI Explorer and lives in
// midi-app-shared. This file gives it the patch's instruments, listens to one for Learn, sends
// one message for Try a value, and puts a finished plan into the patch with Apply to patch.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BackgroundWork.h"
#include "CiFileStore.h"
#include "CiProxyHub.h"
#include "DockManager.h"
#include "MessageText.h"
#include "MidiAppFileIo.h"
#include "MidiCiDocument.h"
#include "ProfileBuilderApply.h"
#include "StringResources.h"

#include <filesystem>

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;
namespace builder = ::midiapp::ci::builder;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        // Long enough for any instrument's name, short enough to leave room for " (99).midici".
        constexpr size_t MaximumFileStemLength = 80;

        // Steps between a responder and the instrument it answers for.
        constexpr size_t MaximumStepsToInstrument = 8;

        constexpr wchar_t const* CiFileExtension = L".midici";

        std::vector<builder::BuilderEndpoint> BuilderEndpointsOf(_In_opt_ patchbay::PatchDocument const* patch)
        {
            std::vector<builder::BuilderEndpoint> list{};

            if (patch == nullptr)
            {
                return list;
            }

            for (auto const& endpoint : patch->Endpoints)
            {
                // An OSC connection or a MIDI-CI proxy has no device to answer for.
                if (endpoint.IsHosted())
                {
                    continue;
                }

                builder::BuilderEndpoint item{};
                item.Key = endpoint.Id;
                item.Name = endpoint.DisplayName;

                if (auto const live = patchbay::ResolveEndpoint(endpoint))
                {
                    item.EndpointDeviceId = live->EndpointDeviceId;
                    item.ImagePath = live->ImagePath;
                    item.Midi2 = live->SupportsMidi2Protocol;

                    if (!live->Name.empty())
                    {
                        item.Name = live->Name;
                    }
                }

                list.push_back(std::move(item));
            }

            return list;
        }

        // The instrument's name, made safe for a file name.
        std::wstring FileStemFor(_In_ std::wstring const& instrumentName)
        {
            std::wstring stem{};

            for (auto const c : instrumentName)
            {
                if (stem.size() >= MaximumFileStemLength)
                {
                    break;
                }

                auto const unsafe = c < 0x20 || c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' ||
                    c == L'"' || c == L'<' || c == L'>' || c == L'|';

                stem += unsafe ? L'-' : c;
            }

            while (!stem.empty() && (stem.back() == L' ' || stem.back() == L'.'))
            {
                stem.pop_back();
            }

            while (!stem.empty() && stem.front() == L' ')
            {
                stem.erase(stem.begin());
            }

            return stem;
        }

        bool NameInUse(_In_ patchbay::PatchDocument const& patch, _In_ std::wstring const& name) noexcept
        {
            for (auto const& block : patch.Blocks)
            {
                if (block.Kind == patchbay::BlockKind::CiResponder &&
                    _wcsicmp(block.Settings.CiResponder.FileName.c_str(), name.c_str()) == 0)
                {
                    return true;
                }
            }

            for (auto const& endpoint : patch.Endpoints)
            {
                if (endpoint.IsCiProxy() && _wcsicmp(endpoint.CiProxy->FileName.c_str(), name.c_str()) == 0)
                {
                    return true;
                }
            }

            return false;
        }

        // A name nothing in the patch folder has, and no step in the patch uses. Empty when there's
        // none.
        std::wstring UnusedFileName(_In_ patchbay::PatchDocument const& patch, _In_ std::wstring const& instrumentName)
        {
            auto const stem = FileStemFor(instrumentName);
            auto const base = stem.empty()
                ? std::wstring{ resources::GetString(L"ProfileBuilderFileNameDefault") }
                : std::wstring{ resources::FormatString(L"ProfileBuilderFileName", stem) };

            std::filesystem::path const folder{ patchbay::PatchStore::Current().FolderPath() };

            for (int i = 1; i < 100; i++)
            {
                auto const name = i == 1
                    ? base + CiFileExtension
                    : base + L" (" + std::to_wstring(i) + L")" + CiFileExtension;

                if (!patchbay::IsCiFileName(name))
                {
                    return {};
                }

                std::error_code ec{};

                if (!std::filesystem::exists(folder / name, ec) && !ec && !NameInUse(patch, name))
                {
                    return name;
                }
            }

            return {};
        }

        winrt::hstring DescribeStepChange(_In_ patchbay::BuilderStepNote const& note, _In_ std::wstring const& instrumentName)
        {
            auto const into = note.Way == builder::Direction::ToInstrument;
            wchar_t const* key{};

            switch (note.Change)
            {
            case patchbay::BuilderStepChange::Added:
                key = into ? L"ProfileBuilderPreviewAddInto" : L"ProfileBuilderPreviewAddOutOf";
                break;

            case patchbay::BuilderStepChange::Updated:
                key = into ? L"ProfileBuilderPreviewChangeInto" : L"ProfileBuilderPreviewChangeOutOf";
                break;

            default:
                key = into ? L"ProfileBuilderPreviewResetInto" : L"ProfileBuilderPreviewResetOutOf";
                break;
            }

            return resources::FormatString(key, patchbay::BlockKindName(note.Kind), instrumentName);
        }

        // Why Apply can't go ahead. Empty for Applied.
        winrt::hstring DescribeStatus(
            _In_ patchbay::BuilderApplyStatus status,
            _In_ std::wstring const& instrumentName,
            _In_ uint8_t group)
        {
            auto const groupText = std::to_wstring(group + 1);

            switch (status)
            {
            case patchbay::BuilderApplyStatus::Applied:
                return {};
            case patchbay::BuilderApplyStatus::NoInstrument:
                return resources::GetString(L"ProfileBuilderNoInstrument");
            case patchbay::BuilderApplyStatus::NotConnectedIn:
                return resources::FormatString(L"ProfileBuilderNotConnectedIn", instrumentName, groupText);
            case patchbay::BuilderApplyStatus::NotConnectedOut:
                return resources::FormatString(L"ProfileBuilderNotConnectedOut", instrumentName, groupText);
            case patchbay::BuilderApplyStatus::StepLimit:
                return resources::GetString(L"StatusStepLimit");
            case patchbay::BuilderApplyStatus::ConnectionLimit:
                return resources::GetString(L"ProfileBuilderConnectionLimit");
            case patchbay::BuilderApplyStatus::ProxyLimit:
                return resources::GetString(L"CiProxyLimit");
            default:
                return resources::GetString(L"ProfileBuilderNoFileName");
            }
        }
    }

    xaml::UIElement MainWindow::MakeProfileBuilderPane()
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);

        if (m_builderPane)
        {
            // Made once and kept, so the draft lives in this window rather than in whichever
            // window shows the pane.
            auto const root = m_builderPane.Root();
            ::midiapp::DetachFromParent(root);
            return root;
        }

        builder::BuilderHost host{};
        auto weak = get_weak();

        host.WindowHandle = [weak]() -> HWND
            {
                auto const window = weak.get();
                return window != nullptr ? window->m_chrome.WindowHandle() : nullptr;
            };

        host.Endpoints = [weak]()
            {
                auto const window = weak.get();
                return window != nullptr && !window->m_closing
                    ? BuilderEndpointsOf(window->CurrentPatch())
                    : std::vector<builder::BuilderEndpoint>{};
            };

        host.StartLearn = [weak](builder::BuilderEndpoint const& instrument)
            {
                auto const window = weak.get();

                if (window == nullptr || window->m_closing || instrument.EndpointDeviceId.empty())
                {
                    return false;
                }

                window->StartBuilderLearningAsync(instrument.EndpointDeviceId);
                return true;
            };

        host.StopLearn = [weak]()
            {
                if (auto const window = weak.get())
                {
                    window->StopBuilderLearning();
                }
            };

        host.SendOnce = [weak](builder::BuilderEndpoint const& instrument, std::vector<uint32_t> const& words)
            {
                auto const window = weak.get();

                if (window == nullptr || window->m_closing || instrument.EndpointDeviceId.empty() || words.empty())
                {
                    return false;
                }

                window->SendBuilderMessageAsync(instrument.EndpointDeviceId, words);
                return true;
            };

        host.DefaultFolder = []()
            {
                return patchbay::PatchStore::Current().FolderPath();
            };

        host.CurrentFile = [weak](builder::BuilderEndpoint const& instrument, uint8_t group) -> std::wstring
            {
                auto const window = weak.get();
                auto const* patch = window != nullptr && !window->m_closing ? window->CurrentPatch() : nullptr;

                if (patch == nullptr)
                {
                    return {};
                }

                std::wstring fileName{};

                if (auto const* proxy = patchbay::FindCiProxy(*patch, instrument.Key, group); proxy != nullptr)
                {
                    fileName = proxy->CiProxy->FileName;
                }
                else
                {
                    auto const steps = patchbay::FindBuilderSteps(*patch, instrument.Key, group);

                    if (auto const* responder = patch->FindBlock(steps.Responder); responder != nullptr)
                    {
                        fileName = responder->Settings.CiResponder.FileName;
                    }
                }

                if (fileName.empty())
                {
                    return {};
                }

                auto path = patchbay::CiFileStore::Current().PathOf(fileName);
                std::error_code ec{};

                return !path.empty() && std::filesystem::exists(path, ec) ? path : std::wstring{};
            };

        host.CurrentRoutes = [weak](builder::BuilderEndpoint const& instrument, uint8_t group,
            builder::DirectionPlan& fromInstrument, builder::DirectionPlan& toInstrument)
            {
                auto const window = weak.get();
                auto const* patch = window != nullptr && !window->m_closing ? window->CurrentPatch() : nullptr;

                if (patch == nullptr)
                {
                    return false;
                }

                auto const* proxy = patchbay::FindCiProxy(*patch, instrument.Key, group);
                auto const steps = patchbay::FindBuilderSteps(*patch, instrument.Key, group, proxy != nullptr ? proxy->Id : std::wstring{});
                patchbay::ReadBuilderRoutes(*patch, steps, fromInstrument, toInstrument);
                return true;
            };

        host.Preview = [weak](builder::BuilderEndpoint const& instrument, builder::ApplyPlan const& plan)
            {
                auto const window = weak.get();
                return window != nullptr ? window->PreviewProfileBuilderPlan(instrument, plan) : std::vector<std::wstring>{};
            };

        host.Apply = [weak](builder::BuilderEndpoint const& instrument, builder::ApplyPlan const& plan)
            {
                auto const window = weak.get();
                return window != nullptr ? window->ApplyProfileBuilderPlan(instrument, plan) : builder::ApplyOutcome{};
            };

        // A MIDI-CI proxy can turn the claim off and on as programs change. A responder step can't,
        // so without managed profiles the option stays off.
        host.CanPauseClaim = patchbay::CiProxyHub::ContractPresent() && patchbay::CiProxyHub::Current().ManagedProfilesAvailable();

        m_builderPane = builder::BuilderPane::Create(std::move(host));
        THROW_HR_IF(E_OUTOFMEMORY, !m_builderPane);

        auto const root = m_builderPane.Root();
        xaml::Automation::AutomationProperties::SetAutomationId(root, winrt::hstring{ patchbay::ProfileBuilderPaneId });

        return root;
    }

    void MainWindow::OpenProfileBuilderPane() noexcept
    {
        try
        {
            std::wstring const paneId{ patchbay::ProfileBuilderPaneId };

            if (m_closing || m_dockManager == nullptr)
            {
                return;
            }

            ShowDockedPane(paneId);

            if (m_closing || m_dockManager == nullptr || !IsDockedPaneOpen(paneId))
            {
                return;
            }

            RefreshProfileBuilderPane();
            m_dockManager->FocusPane(paneId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the Profile Builder.")
    }

    _Use_decl_annotations_
    void MainWindow::OpenProfileBuilderOn(std::wstring const& blockId) noexcept
    {
        try
        {
            // The file name may still be waiting to go into the step.
            FlushStepEdits();

            std::wstring fileName{};
            std::wstring instrumentId{};
            int32_t groupIndex{ patchbay::AllGroups };

            {
                auto const* patch = CurrentPatch();
                auto const* block = patch != nullptr ? patch->FindBlock(blockId) : nullptr;

                if (block == nullptr || block->Kind != patchbay::BlockKind::CiResponder)
                {
                    return;
                }

                fileName = block->Settings.CiResponder.FileName;

                // The instrument is where the single line out of the responder ends.
                auto current = blockId;

                for (size_t hops = 0; hops < MaximumStepsToInstrument && instrumentId.empty(); hops++)
                {
                    patchbay::PatchConnection const* next{ nullptr };
                    size_t count{ 0 };

                    for (auto const& connection : patch->Connections)
                    {
                        if (connection.SourceId == current)
                        {
                            next = &connection;
                            count++;
                        }
                    }

                    if (count != 1)
                    {
                        break;
                    }

                    if (patch->FindEndpoint(next->DestinationId) != nullptr)
                    {
                        instrumentId = next->DestinationId;
                        groupIndex = next->DestinationGroupIndex;
                    }
                    else if (patch->IsBlock(next->DestinationId))
                    {
                        current = next->DestinationId;
                    }
                    else
                    {
                        break;
                    }
                }
            }

            OpenProfileBuilderPane();

            if (m_closing || !m_builderPane || !IsDockedPaneOpen(std::wstring{ patchbay::ProfileBuilderPaneId }))
            {
                return;
            }

            // Switching would lose the draft. The customer saves or applies it first.
            if (m_builderPane.HasUnsavedWork())
            {
                ShowStatus(resources::GetString(L"ProfileBuilderHasUnsavedWork"), controls::InfoBarSeverity::Informational);
                return;
            }

            if (groupIndex >= 0 && groupIndex < 16)
            {
                m_builderPane.SelectGroup(static_cast<uint8_t>(groupIndex));
            }

            if (!instrumentId.empty())
            {
                m_builderPane.SelectEndpoint(instrumentId);
            }

            auto const path = fileName.empty() ? std::wstring{} : patchbay::CiFileStore::Current().PathOf(fileName);
            std::error_code ec{};

            if (!path.empty() && std::filesystem::exists(path, ec))
            {
                m_builderPane.OpenFile(path);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the Profile Builder on a MIDI-CI step.")
    }

    void MainWindow::RefreshProfileBuilderPane() noexcept
    {
        try
        {
            if (m_closing || !m_builderPane)
            {
                return;
            }

            // Nothing listens for a pane nobody can see.
            if (!IsDockedPaneOpen(std::wstring{ patchbay::ProfileBuilderPaneId }))
            {
                m_builderPane.StopLearning();
                return;
            }

            // The device list changed. An instrument that couldn't be reached is asked again.
            std::erase_if(m_builderProbes, [](auto const& entry) { return entry.second == patchbay::CiResponderProbeResult::Unreachable; });

            if (!patchbay::CiProxyHub::Current().ManagedProfilesAvailable())
            {
                m_builderPane.SetCanPauseClaim(false);
            }

            m_builderPane.RefreshEndpoints();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the Profile Builder.")
    }

    _Use_decl_annotations_
    MainWindow::BuilderTarget MainWindow::ChooseBuilderTarget(builder::BuilderEndpoint const& instrument, uint8_t group) noexcept
    {
        try
        {
            if (!patchbay::CiProxyHub::ContractPresent() || !patchbay::CiProxyHub::Current().ManagedProfilesAvailable())
            {
                return BuilderTarget::ResponderStep;
            }

            auto const* patch = m_closing ? nullptr : CurrentPatch();

            if (patch == nullptr)
            {
                return BuilderTarget::ResponderStep;
            }

            // A proxy was only put in front of an instrument that didn't answer for itself.
            if (patchbay::FindCiProxy(*patch, instrument.Key, group) != nullptr)
            {
                return BuilderTarget::Proxy;
            }

            // A responder step the Builder added before is kept, and keeps working the same way.
            if (!patchbay::FindBuilderSteps(*patch, instrument.Key, group).Responder.empty())
            {
                return BuilderTarget::ResponderStep;
            }

            // An instrument that isn't connected now can't be asked.
            if (instrument.EndpointDeviceId.empty())
            {
                return BuilderTarget::ResponderStep;
            }

            auto const key = instrument.EndpointDeviceId + L"|" + std::to_wstring(group);

            if (auto const found = m_builderProbes.find(key); found != m_builderProbes.end())
            {
                switch (found->second)
                {
                case patchbay::CiResponderProbeResult::Found:
                    return BuilderTarget::FileOnly;
                case patchbay::CiResponderProbeResult::NoneFound:
                    return BuilderTarget::Proxy;
                default:
                    return BuilderTarget::ResponderStep;
                }
            }

            ProbeBuilderInstrumentAsync(instrument.EndpointDeviceId, group);
            return BuilderTarget::Checking;
        }
        catch (...)
        {
            return BuilderTarget::ResponderStep;
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ProbeBuilderInstrumentAsync(std::wstring endpointDeviceId, uint8_t group)
    {
        auto strong = get_strong();

        try
        {
            auto const key = endpointDeviceId + L"|" + std::to_wstring(group);

            if (!m_builderProbesRunning.insert(key).second)
            {
                co_return;
            }

            auto result = patchbay::CiResponderProbeResult::Unreachable;

            // A Discovery waits for replies, so it never runs on this thread.
            co_await patchbay::RunOnBackgroundAsync([&result, endpointDeviceId, group]()
                {
                    result = patchbay::ProbeCiResponder(endpointDeviceId, group);
                });

            m_builderProbesRunning.erase(key);

            if (!m_closing)
            {
                m_builderProbes.insert_or_assign(key, result);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check whether an instrument answers MIDI-CI.")
    }

    void MainWindow::LowerBuilderPauseClaim() noexcept
    {
        try
        {
            // Not from inside the pane's own Apply, which is where this is noticed.
            DispatcherQueue().TryEnqueue([weak = get_weak()]()
                {
                    if (auto const window = weak.get(); window != nullptr && !window->m_closing && window->m_builderPane)
                    {
                        window->m_builderPane.SetCanPauseClaim(false);
                    }
                });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn off the Profile Builder's program pause.")
    }

    _Use_decl_annotations_
    std::vector<std::wstring> MainWindow::PreviewProfileBuilderPlan(
        builder::BuilderEndpoint const& instrument,
        builder::ApplyPlan const& plan) noexcept
    {
        std::vector<std::wstring> lines{};

        try
        {
            auto const* patch = m_closing ? nullptr : CurrentPatch();

            if (patch == nullptr)
            {
                lines.emplace_back(resources::GetString(L"CommandWhyNotNoPatch"));
                return lines;
            }

            auto const groupText = std::to_wstring(plan.Group + 1);
            auto const target = ChooseBuilderTarget(instrument, plan.Group);

            switch (target)
            {
            case BuilderTarget::Checking:
                lines.emplace_back(resources::FormatString(L"CiProxyPreviewChecking", instrument.Name, groupText));
                return lines;

            case BuilderTarget::FileOnly:
                lines.emplace_back(resources::FormatString(L"CiProxyPreviewFileOnly", instrument.Name, groupText));
                return lines;

            case BuilderTarget::ResponderStep:
                if (plan.PauseOnOtherPrograms)
                {
                    LowerBuilderPauseClaim();
                    lines.emplace_back(resources::GetString(L"CiProxyCantPause"));
                    return lines;
                }
                break;

            default:
                break;
            }

            // A trial run on a copy, so nothing changes until Apply.
            auto trial = *patch;
            auto const newFileName = [&trial, &instrument]() { return UnusedFileName(trial, instrument.Name); };
            auto const proxyName = std::wstring{ resources::FormatString(L"CiProxyName", instrument.Name) };

            auto const result = target == BuilderTarget::Proxy
                ? patchbay::ApplyBuilderProxyPlan(trial, instrument.Key, plan, proxyName, newFileName)
                : patchbay::ApplyBuilderPlan(trial, instrument.Key, plan, newFileName);

            if (result.Status != patchbay::BuilderApplyStatus::Applied)
            {
                lines.emplace_back(DescribeStatus(result.Status, instrument.Name, plan.Group));
                return lines;
            }

            if (target == BuilderTarget::Proxy)
            {
                auto const* proxy = trial.FindEndpoint(result.ProxyId);
                auto const name = proxy != nullptr ? proxy->DisplayName : proxyName;

                lines.emplace_back(result.ProxyAdded
                    ? resources::FormatString(L"CiProxyPreviewAdd", name, instrument.Name)
                    : resources::FormatString(L"CiProxyPreviewKeep", name, instrument.Name));
            }

            lines.emplace_back(resources::FormatString(L"ProfileBuilderPreviewFile", result.FileName));

            for (auto const& note : result.Steps)
            {
                lines.emplace_back(DescribeStepChange(note, instrument.Name));
            }

            if (result.Steps.empty() && !result.ProxyAdded)
            {
                lines.emplace_back(resources::GetString(L"ProfileBuilderPreviewNoSteps"));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to preview the Profile Builder's changes.")

        return lines;
    }

    _Use_decl_annotations_
    builder::ApplyOutcome MainWindow::ApplyProfileBuilderPlan(
        builder::BuilderEndpoint const& instrument,
        builder::ApplyPlan const& plan) noexcept
    {
        builder::ApplyOutcome outcome{};

        try
        {
            FlushStepEdits();

            auto* patch = m_closing ? nullptr : CurrentPatch();

            if (patch == nullptr)
            {
                outcome.Message = resources::GetString(L"CommandWhyNotNoPatch");
                return outcome;
            }

            if (!patchbay::PatchStore::Current().EnsureFolder())
            {
                outcome.Message = resources::GetString(L"ProfileBuilderNoFolder");
                return outcome;
            }

            auto const groupText = std::to_wstring(plan.Group + 1);
            auto const target = ChooseBuilderTarget(instrument, plan.Group);

            // Writes the plan's document. False, with the outcome's message set, when it can't.
            auto const writeDocument = [&outcome, &plan](std::wstring const& fileName)
                {
                    auto const path = patchbay::CiFileStore::Current().PathOf(fileName);

                    if (path.empty())
                    {
                        outcome.Message = resources::GetString(L"ProfileBuilderNoFileName");
                        return false;
                    }

                    std::string bytes{};
                    std::vector<::midiapp::ci::CiFileProblem> problems{};

                    if (!::midiapp::ci::WriteCiDocument(plan.Document, bytes, problems))
                    {
                        outcome.Message = resources::GetString(L"CiBuilderStatusSaveNotValid");
                        return false;
                    }

                    if (!::midiapp::WriteFileBytes(path, bytes).Succeeded())
                    {
                        outcome.Message = resources::FormatString(L"CiBuilderStatusSaveFailed", fileName);
                        return false;
                    }

                    return true;
                };

            switch (target)
            {
            case BuilderTarget::Checking:
                outcome.Message = resources::FormatString(L"CiProxyStillChecking", instrument.Name, groupText);
                return outcome;

            case BuilderTarget::FileOnly:
            {
                // The instrument keeps answering for itself. The file is there to look at.
                auto const fileName = UnusedFileName(*patch, instrument.Name);

                if (fileName.empty())
                {
                    outcome.Message = resources::GetString(L"ProfileBuilderNoFileName");
                    return outcome;
                }

                if (!writeDocument(fileName))
                {
                    return outcome;
                }

                outcome.Succeeded = true;
                outcome.Message = resources::FormatString(L"CiProxyFileOnlySaved", instrument.Name, groupText, fileName);
                return outcome;
            }

            case BuilderTarget::ResponderStep:
                if (plan.PauseOnOtherPrograms)
                {
                    LowerBuilderPauseClaim();
                    outcome.Message = resources::GetString(L"CiProxyCantPause");
                    return outcome;
                }
                break;

            default:
                break;
            }

            auto changed = *patch;
            auto const newFileName = [&changed, &instrument]() { return UnusedFileName(changed, instrument.Name); };
            auto const proxyName = std::wstring{ resources::FormatString(L"CiProxyName", instrument.Name) };

            auto const result = target == BuilderTarget::Proxy
                ? patchbay::ApplyBuilderProxyPlan(changed, instrument.Key, plan, proxyName, newFileName)
                : patchbay::ApplyBuilderPlan(changed, instrument.Key, plan, newFileName);

            if (result.Status != patchbay::BuilderApplyStatus::Applied)
            {
                outcome.Message = DescribeStatus(result.Status, instrument.Name, plan.Group);
                return outcome;
            }

            // The file first, so the responder answers from it as soon as the patch routes.
            if (!writeDocument(result.FileName))
            {
                return outcome;
            }

            *patch = std::move(changed);

            // Built first, so each new node's real size is known before it's moved clear of the
            // others, and the move is part of the same undo step.
            RebuildCanvas();

            if (result.ProxyAdded)
            {
                m_canvas.MoveClearOfOtherNodes(result.ProxyId);
            }

            for (auto const& note : result.Steps)
            {
                if (note.Change == patchbay::BuilderStepChange::Added)
                {
                    m_canvas.MoveClearOfOtherNodes(note.BlockId);
                }
            }

            CommitChange(true);

            if (target == BuilderTarget::Proxy)
            {
                // Applying again is how the person confirms the profile after another program.
                patchbay::CiProxyHub::Current().Confirm(patchbay::CiProxyDeviceId(m_patchKey, result.ProxyId));

                auto const* proxy = CurrentPatch() != nullptr ? CurrentPatch()->FindEndpoint(result.ProxyId) : nullptr;
                auto const name = proxy != nullptr ? proxy->DisplayName : proxyName;

                outcome.Succeeded = true;
                outcome.Message = resources::FormatString(L"CiProxyApplied", instrument.Name, name, result.FileName);
                return outcome;
            }

            outcome.Succeeded = true;
            outcome.Message = resources::FormatString(L"ProfileBuilderApplied", instrument.Name, result.FileName);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the Profile Builder's plan to the patch.")

        return outcome;
    }
    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::StartBuilderLearningAsync(std::wstring endpointDeviceId)
    {
        auto strong = get_strong();

        try
        {
            StopBuilderLearning();

            auto const generation = ++m_builderLearnGeneration;
            auto const queue = DispatcherQueue();
            auto weak = get_weak();

            midi2::MidiSession session{ nullptr };
            bool listening{ false };

            // Opening a connection waits on the service, so it never happens on this thread. What
            // the instrument sends arrives on the service's thread and is handed back here.
            co_await patchbay::RunOnBackgroundAsync([&session, &listening, endpointDeviceId, queue, weak, generation]()
                {
                    session = midi2::MidiSession::Create(resources::GetString(L"ProfileBuilderSessionName"));

                    if (session == nullptr)
                    {
                        MIDIAPP_LOG_WARNING(L"The Profile Builder couldn't create a MIDI session.");
                        return;
                    }

                    auto connection = session.CreateEndpointConnection(winrt::hstring{ endpointDeviceId });

                    if (connection == nullptr)
                    {
                        MIDIAPP_LOG_INFO_WITH_ENDPOINT(L"The Profile Builder couldn't create a connection.", endpointDeviceId.c_str());
                        return;
                    }

                    connection.MessageReceived([queue, weak, generation](auto&&, midi2::MidiMessageReceivedEventArgs const& args)
                        {
                            try
                            {
                                std::array<uint32_t, 4> words{};
                                auto const count = static_cast<size_t>(args.FillWords(words[0], words[1], words[2], words[3]));
                                auto const type = (words[0] >> 28) & 0x0F;

                                // Only channel voice messages can be learned. The rest, such as
                                // clock, never reach the UI thread.
                                if (count == 0 || queue == nullptr || (type != 0x2 && type != 0x4))
                                {
                                    return;
                                }

                                queue.TryEnqueue([weak, generation, words, count]()
                                    {
                                        auto const s = weak.get();

                                        if (s != nullptr && !s->m_closing && s->m_builderLearnGeneration == generation && s->m_builderPane)
                                        {
                                            s->m_builderPane.Feed(std::span<uint32_t const>{ words.data(), count });
                                        }
                                    });
                            }
                            MIDIAPP_CATCH_AND_LOG(L"Unable to hand a learned control to the Profile Builder.")
                        });

                    if (!connection.Open())
                    {
                        MIDIAPP_LOG_INFO_WITH_ENDPOINT(L"The Profile Builder couldn't open a connection.", endpointDeviceId.c_str());
                        session.DisconnectEndpointConnection(connection.ConnectionId());
                        return;
                    }

                    listening = true;
                });

            // Stopped, or another instrument picked, while the connection was opening. Or it
            // couldn't be opened, so nothing would ever arrive.
            if (generation != m_builderLearnGeneration || m_closing || !listening)
            {
                if (session != nullptr)
                {
                    patchbay::RunOnBackgroundAsync([session]()
                        {
                            try
                            {
                                session.Close();
                            }
                            catch (...)
                            {
                            }
                        });
                }

                if (!listening && generation == m_builderLearnGeneration && !m_closing && m_builderPane)
                {
                    m_builderPane.CouldNotListen();
                }

                co_return;
            }

            m_builderLearnSession = session;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start the Profile Builder's Learn.")
    }

    void MainWindow::StopBuilderLearning() noexcept
    {
        try
        {
            m_builderLearnGeneration++;

            auto session = m_builderLearnSession;
            m_builderLearnSession = nullptr;

            // Closing waits on the service, so it never happens on this thread.
            if (session != nullptr)
            {
                patchbay::RunOnBackgroundAsync([session]()
                    {
                        try
                        {
                            session.Close();
                        }
                        catch (...)
                        {
                        }
                    });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the Profile Builder's Learn.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::SendBuilderMessageAsync(std::wstring endpointDeviceId, std::vector<uint32_t> words)
    {
        auto strong = get_strong();

        try
        {
            bool sent{ false };

            // The SDK calls wait on the service, so none of this happens on the UI thread.
            co_await patchbay::RunOnBackgroundAsync([&sent, endpointDeviceId, words]()
                {
                    try
                    {
                        auto session = midi2::MidiSession::Create(resources::GetString(L"ProfileBuilderSessionName"));

                        if (session == nullptr)
                        {
                            return;
                        }

                        auto const close = wil::scope_exit([&session]()
                            {
                                try
                                {
                                    session.Close();
                                }
                                catch (...)
                                {
                                }
                            });

                        auto connection = session.CreateEndpointConnection(winrt::hstring{ endpointDeviceId });

                        if (connection == nullptr || !connection.Open())
                        {
                            return;
                        }

                        auto copy = words;
                        auto const result = connection.SendMultipleMessagesWordList(
                            midi2::MidiClock::TimestampConstantSendImmediately(), copy);

                        sent = midi2::MidiEndpointConnection::SendMessageSucceeded(result);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to send the Profile Builder's message.")
                });

            if (!sent && !m_closing)
            {
                ShowStatus(resources::GetString(L"ProfileBuilderSendFailed"), controls::InfoBarSeverity::Warning);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to send the Profile Builder's message.")
    }
}
