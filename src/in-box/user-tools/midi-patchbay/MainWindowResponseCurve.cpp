// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Puts the response curve editor in the inspector and in the step's dialog. The editor does the work;
// this only connects it to the step being edited.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ResponseCurveEditor.h"
#include "StringResources.h"

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    _Use_decl_annotations_
    void MainWindow::StopCurveEditors(bool dialogToo) noexcept
    {
        try
        {
            if (m_inspectorCurveEditor != nullptr)
            {
                m_inspectorCurveEditor->Stop();
                m_inspectorCurveEditor = nullptr;
            }

            if (dialogToo && m_dialogCurveEditor != nullptr)
            {
                m_dialogCurveEditor->Stop();
                m_dialogCurveEditor = nullptr;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the response curve editors.")
    }

    _Use_decl_annotations_
    void MainWindow::BuildResponseCurveInspector(patchbay::PatchBlock const& block, controls::StackPanel const& body) noexcept
    {
        try
        {
            StopCurveEditors(false);

            auto weak = get_weak();
            auto const blockId = block.Id;

            patchbay::CurveEditorHost host{};

            host.Queue = DispatcherQueue();

            host.Sources = [weak, blockId]()
                {
                    auto strong = weak.get();

                    return strong == nullptr ? std::vector<std::wstring>{} : strong->SourcesFeeding(blockId);
                };

            // The route is rebuilt when a change is done, not for every pixel of a drag.
            host.Changed = [weak, blockId](patchbay::ResponseCurveSettings const& settings, bool final)
                {
                    auto strong = weak.get();

                    if (!final || strong == nullptr || strong->m_updatingStepSettings)
                    {
                        return;
                    }

                    strong->ChangeStepSettings(blockId, [settings](patchbay::BlockSettings& changed)
                        {
                            changed.ResponseCurve = settings;
                        });
                };

            m_inspectorCurveEditor = patchbay::ResponseCurveEditor::Create(
                patchbay::CurveEditorLayout::Inspector, block.Settings.ResponseCurve, std::move(host));

            body.Children().Append(m_inspectorCurveEditor->Element());

            // A double-click on the step goes to the graph.
            m_stepSettingsFocus = m_inspectorCurveEditor->FocusTarget();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the response curve settings.")
    }

    void MainWindow::BuildResponseCurveDialog() noexcept
    {
        try
        {
            // One editor listens at a time. In the pane, the details pane's curve stays, since both
            // are on screen together.
            if (m_stepEditorInPane)
            {
                if (m_dialogCurveEditor != nullptr)
                {
                    m_dialogCurveEditor->Stop();
                    m_dialogCurveEditor = nullptr;
                }
            }
            else
            {
                StopCurveEditors(true);
            }

            auto weak = get_weak();
            auto const blockId = m_editingBlockId;

            patchbay::CurveEditorHost host{};

            host.Queue = DispatcherQueue();

            host.Sources = [weak, blockId]()
                {
                    auto strong = weak.get();

                    return strong == nullptr ? std::vector<std::wstring>{} : strong->SourcesFeeding(blockId);
                };

            // The dialog works on a copy, so nothing reaches the step until Apply.
            host.Changed = [weak](patchbay::ResponseCurveSettings const& settings, bool final)
                {
                    auto strong = weak.get();

                    if (strong == nullptr)
                    {
                        return;
                    }

                    strong->m_editingSettings.ResponseCurve = settings;

                    if (final)
                    {
                        strong->UpdateBlockSummary();
                    }
                };

            m_dialogCurveEditor = patchbay::ResponseCurveEditor::Create(
                patchbay::CurveEditorLayout::Dialog, m_editingSettings.ResponseCurve, std::move(host));

            BlockDialogContent().Children().Append(m_dialogCurveEditor->Element());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the response curve dialog.")
    }
}
