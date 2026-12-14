// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The shortcuts view: setting up, the app's pages, and the two halves (the tree at the left, the
// picked command at the right, or under the tree when the view is narrow).

#include "pch.h"
#include "ShortcutsView.h"
#include "ShortcutsParts.h"
#include "ShortcutsText.h"

namespace commandkit::ui
{
    using namespace parts;

    _Use_decl_annotations_
    ShortcutsView::ShortcutsView(ShortcutsHost host) : m_host(std::move(host))
    {
        if (m_host.registry)
        {
            m_overridesListener = m_host.registry->AddOverridesListener([this] { QueueRebuild(); });

            // Commands can come and go while the view is open.
            m_commandsListener = m_host.registry->AddCommandsListener([this] { QueueRebuild(); });
        }
    }

    ShortcutsView::~ShortcutsView()
    {
        if (m_host.registry)
        {
            if (m_capturing)
            {
                m_host.registry->SetKeyCapture({});
            }

            m_host.registry->RemoveListener(m_overridesListener);
            m_host.registry->RemoveListener(m_commandsListener);
        }
    }

    _Use_decl_annotations_
    size_t ShortcutsView::AddPage(ShortcutsPage page)
    {
        m_pages.push_back(std::move(page));
        return m_pages.size() - 1;
    }

    xaml::UIElement ShortcutsView::MakeRoot()
    {
        InstallResources();
        m_root = controls::Grid();
        m_root.Style(PartStyle(L"ShortcutsPane"));
        SetAutomationId(m_root, L"ShortcutsPane");
        automation::AutomationProperties::SetName(m_root, m_host.name.empty() ? text::Get(L"ViewName") : m_host.name);
        m_narrow = -1;
        m_detailWidth = 0;
        m_tier = -1;

        m_left = MakeLeft();
        m_root.Children().Append(m_left);

        m_divider = controls::Border();
        m_divider.Style(PartStyle(L"ShortcutsDivider"));
        controls::ScrollViewer scroll;
        scroll.HorizontalScrollMode(controls::ScrollMode::Disabled);
        m_detail = controls::StackPanel();
        SetAutomationId(m_detail, L"ShortcutsDetailPanel");
        m_detail.Padding(xaml::ThicknessHelper::FromLengths(16, 12, 16, 16));
        automation::AutomationProperties::SetName(m_detail, text::Get(L"DetailName"));
        scroll.Content(m_detail);

        // With nothing picked, a short line in the middle of the half, not a paragraph at the top.
        controls::Grid detailHalf;
        detailHalf.Children().Append(scroll);
        m_noCommand = controls::TextBlock();
        SetAutomationId(m_noCommand, L"ShortcutsNoCommandText");
        m_noCommand.Text(text::Get(L"NoCommandSelected"));
        m_noCommand.Style(PartStyle(L"ShortcutsSubtleText"));
        m_noCommand.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        m_noCommand.VerticalAlignment(xaml::VerticalAlignment::Center);
        m_noCommand.IsHitTestVisible(false);
        detailHalf.Children().Append(m_noCommand);
        m_divider.Child(detailHalf);
        m_root.Children().Append(m_divider);

        m_root.SizeChanged([this](auto&&, auto&&) { RunLater(m_alive, [this] { ArrangeHalves(); }); });
        m_root.Loaded([this](auto&&, auto&&) { RunLater(m_alive, [this] { ArrangeHalves(); }); });
        m_root.Unloaded([this](auto&&, auto&&)
            {
                if (m_capturing)
                {
                    EndCapture(false);
                }
            });

        ArrangeHalves();
        Rebuild();
        ShowDetail();
        ApplyShow();
        return m_root;
    }

    void ShortcutsView::ArrangeHalves()
    {
        if (!m_root)
        {
            return;
        }

        // The details sit beside the tree, at most 380 px wide, or under it when the view is narrow.
        double width = m_root.ActualWidth();
        int narrow = width > 0 && width < 700 ? 1 : 0;
        double detailWidth = narrow ? 0 : std::clamp(std::floor(width * 0.4), 280.0, 380.0);

        if (narrow != m_narrow || detailWidth != m_detailWidth)
        {
            m_narrow = narrow;
            m_detailWidth = detailWidth;
            m_root.RowDefinitions().Clear();
            m_root.ColumnDefinitions().Clear();

            if (narrow)
            {
                controls::RowDefinition treeRow;
                treeRow.Height(xaml::GridLengthHelper::FromValueAndType(3, xaml::GridUnitType::Star));
                controls::RowDefinition detailRow;
                detailRow.Height(xaml::GridLengthHelper::FromValueAndType(2, xaml::GridUnitType::Star));
                m_root.RowDefinitions().Append(treeRow);
                m_root.RowDefinitions().Append(detailRow);
                controls::Grid::SetRow(m_divider, 1);
                controls::Grid::SetColumn(m_divider, 0);
                m_divider.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 1, 0, 0));
            }
            else
            {
                m_root.ColumnDefinitions().Append(controls::ColumnDefinition());
                controls::ColumnDefinition detailColumn;
                detailColumn.Width(xaml::GridLengthHelper::FromPixels(detailWidth));
                m_root.ColumnDefinitions().Append(detailColumn);
                controls::Grid::SetRow(m_divider, 0);
                controls::Grid::SetColumn(m_divider, 1);
                m_divider.BorderThickness(xaml::ThicknessHelper::FromLengths(1, 0, 0, 0));
            }
        }

        double treeWidth = width > 0 ? width - detailWidth : 900;
        SetColumns(treeWidth);
    }

    _Use_decl_annotations_
    void ShortcutsView::Select(std::wstring const& commandId)
    {
        if (m_capturing)
        {
            EndCapture(false);
        }

        m_selected = commandId;
        Rebuild();
        ShowDetail();
    }

    _Use_decl_annotations_
    void ShortcutsView::ShowPage(size_t index)
    {
        if (index >= m_pages.size())
        {
            return;
        }

        // A shortcut being captured for the command that was showing stops; its keys would
        // otherwise still be taken, with nothing on screen saying so.
        if (m_capturing)
        {
            EndCapture(false);
        }

        m_show = ShowFirstPage + index;
        UpdateChips();
        ApplyShow();

        if (m_pages[index].shown)
        {
            m_pages[index].shown();
        }

        ShowDetail();
    }

    _Use_decl_annotations_
    bool ShortcutsView::IsPageShown(size_t index) const
    {
        return index < m_pages.size() && m_show == ShowFirstPage + index;
    }

    ShortcutsPage const* ShortcutsView::ShownPage() const
    {
        return m_show >= ShowFirstPage && m_show - ShowFirstPage < m_pages.size() ? &m_pages[m_show - ShowFirstPage] : nullptr;
    }

    _Use_decl_annotations_
    controls::TextBlock ShortcutsView::PageBadge(size_t index) const
    {
        return index < m_badges.size() ? m_badges[index] : nullptr;
    }

    void ShortcutsView::ChipsChanged()
    {
        if (m_chipWrap)
        {
            m_chipWrap->Rearrange();
        }
    }
}
