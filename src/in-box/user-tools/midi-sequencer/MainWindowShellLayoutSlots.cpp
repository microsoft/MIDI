// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerLayout.h"
#include "StringResources.h"
#include "DockManager.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void MainWindow::RegisterShellLayoutSlots(docking::Layout const& layout)
    {
        auto const owner = get_strong();
        auto const manager = m_dockManager.get();
        THROW_HR_IF(RO_E_CLOSED, m_closing || m_shellLayoutFinalized);
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !manager);

        for (auto const& id : layout.AllPanes())
        {
            if (!seq::IsClipEditorLayoutSlot(id)) { continue; }
            if (manager->Pane(id))
            {
                THROW_HR_IF(E_UNEXPECTED, !m_shellLayoutSlots.contains(id));
                continue;
            }

            docking::ui::PaneSpec spec{};
            spec.id = id;
            spec.title = res::GetString(L"ShortcutPlaceClipEditor");
            spec.defaultPlace = seq::PlaceNewClipEditor;
            ConfigureShellPaneEscape(spec);
            spec.create = [weak = get_weak(), expected = std::weak_ptr{ m_dockManager }, id]() -> xaml::UIElement
            {
                auto const window = weak.get();
                THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing || !window->IsShellManager(expected));

                controls::Grid root;
                xaml::Automation::AutomationProperties::SetAutomationId(root, L"ClipEditorSlotPane:" + id);
                xaml::Automation::AutomationProperties::SetName(root, res::GetString(L"ShortcutPlaceClipEditor"));
                controls::TextBlock hint;
                hint.Text(res::GetString(L"ShellClipEditorSlotHint"));
                hint.TextWrapping(xaml::TextWrapping::Wrap);
                hint.Margin(xaml::ThicknessHelper::FromUniformLength(16));
                hint.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                hint.VerticalAlignment(xaml::VerticalAlignment::Center);
                xaml::Automation::AutomationProperties::SetAutomationId(hint, L"ClipEditorSlotHint:" + id);
                root.Children().Append(hint);
                return root;
            };
            // These document-independent registrations also serve older layout-history entries.
            m_shellLayoutSlots.insert(id);
            manager->RegisterPane(std::move(spec));
            THROW_HR_IF(RO_E_CLOSED, m_closing || m_shellLayoutFinalized || m_dockManager.get() != manager);
        }
    }
}
