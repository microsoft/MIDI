// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Puts the response curve editor in the details pane. The editor does the work; this only connects
// it to the selected step.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ResponseCurveEditor.h"
#include "StringResources.h"

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    void MainWindow::StopCurveEditor() noexcept
    {
        try
        {
            if (m_inspectorCurveEditor != nullptr)
            {
                m_inspectorCurveEditor->Stop();
                m_inspectorCurveEditor = nullptr;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the response curve editor.")
    }

    _Use_decl_annotations_
    void MainWindow::BuildResponseCurveInspector(patchbay::PatchBlock const& block, controls::StackPanel const& body) noexcept
    {
        try
        {
            StopCurveEditor();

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

            m_inspectorCurveEditor = patchbay::ResponseCurveEditor::Create(block.Settings.ResponseCurve, std::move(host));

            body.Children().Append(m_inspectorCurveEditor->Element());

            // A double-click on the step goes to the graph.
            m_stepSettingsFocus = m_inspectorCurveEditor->FocusTarget();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the response curve settings.")
    }
}
