// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "SequencerControlRow.h"
#include "WrapRow.h"

namespace midisequencer
{
    namespace
    {
        bool Within(_In_opt_ xaml::DependencyObject child, _In_ xaml::DependencyObject const& root)
        {
            while (child)
            {
                if (child == root) { return true; }
                child = media::VisualTreeHelper::GetParent(child);
            }
            return false;
        }

        void Detach(_In_ xaml::FrameworkElement const& element)
        {
            if (auto const parent = element.Parent().try_as<controls::Panel>())
            {
                uint32_t index{};
                THROW_HR_IF(E_UNEXPECTED, !parent.Children().IndexOf(element, index));
                parent.Children().RemoveAt(index);
            }
            else
            {
                THROW_HR_IF(E_UNEXPECTED, element.Parent() != nullptr);
            }
        }
    }

    _Use_decl_annotations_
    std::vector<xaml::FrameworkElement> TakeControlChildren(controls::Panel const& panel)
    {
        std::vector<xaml::FrameworkElement> elements;
        for (auto const& child : panel.Children()) { elements.push_back(child.as<xaml::FrameworkElement>()); }
        panel.Children().Clear();
        return elements;
    }

    _Use_decl_annotations_
    controls::StackPanel GroupControls(std::vector<xaml::FrameworkElement>& elements,
        xaml::FrameworkElement const& first, xaml::FrameworkElement const& last, double spacing)
    {
        auto const begin = std::find(elements.begin(), elements.end(), first);
        auto const end = std::find(elements.begin(), elements.end(), last);
        THROW_HR_IF(E_UNEXPECTED, begin == elements.end() || end == elements.end() || end < begin);
        controls::StackPanel group;
        group.Orientation(controls::Orientation::Horizontal);
        group.Spacing(spacing);
        group.VerticalAlignment(xaml::VerticalAlignment::Center);
        for (auto item = begin; item != end + 1; ++item) { group.Children().Append(*item); }
        auto const next = elements.erase(begin, end + 1);
        elements.insert(next, group);
        return group;
    }

    _Use_decl_annotations_
    SequencerControlRow::SequencerControlRow(controls::Panel const& host,
        std::vector<xaml::FrameworkElement> groups, double spacing, std::function<void()> const& changed, bool endLast) :
        m_host(host), m_groups(std::move(groups)), m_changed(changed), m_spacing(spacing), m_endLast(endLast)
    {
        auto rollback = wil::scope_exit([&]() noexcept { DisconnectVisibility(); });
        Rebuild();
        for (auto const& group : m_groups) { Watch(group); }
        Watch(host);
        rollback.release();
    }

    SequencerControlRow::~SequencerControlRow()
    {
        DisconnectVisibility();
    }

    void SequencerControlRow::DisconnectVisibility() noexcept
    {
        for (auto const& [group, token] : m_visibilityChanged)
        {
            try { group.UnregisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), token); }
            MIDIAPP_CATCH_AND_LOG(L"Unable to disconnect a control group's visibility updates.")
        }
        m_visibilityChanged.clear();
    }

    _Use_decl_annotations_
    void SequencerControlRow::Watch(xaml::FrameworkElement const& group)
    {
        m_sizeChanged.push_back(group.SizeChanged(winrt::auto_revoke, [changed = m_changed](auto const&, auto const&) noexcept
        {
            try { changed(); }
            MIDIAPP_CATCH_AND_LOG(L"Unable to request a control row layout.")
        }));
        auto const token = group.RegisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(),
            [dirty = std::weak_ptr{ m_visibilityDirty }, changed = m_changed](auto const&, auto const&) noexcept
        {
            try
            {
                if (auto state = dirty.lock())
                {
                    *state = true;
                    changed();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to request a changed control group's layout.")
        });
        auto rollback = wil::scope_exit([&]() noexcept
        {
            try { group.UnregisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), token); }
            MIDIAPP_CATCH_AND_LOG(L"Unable to roll back a control group's visibility subscription.")
        });
        m_visibilityChanged.emplace_back(group, token);
        rollback.release();
    }

    _Use_decl_annotations_
    void SequencerControlRow::Add(xaml::FrameworkElement const& group)
    {
        m_groups.push_back(group);
        m_dirty = true;
        Watch(group);
        m_changed();
    }

    void SequencerControlRow::Rebuild()
    {
        if (m_row)
        {
            for (auto const& group : m_groups) { Detach(group); }
            Detach(m_row->Root());
        }
        m_row = std::make_unique<commandkit::ui::WrapRow>(m_spacing, 6);
        for (size_t i = 0; i < m_groups.size(); ++i)
        {
            if (m_groups[i].Visibility() == xaml::Visibility::Visible)
            {
                m_row->Add(m_groups[i], 0, false, m_endLast && i + 1 == m_groups.size());
            }
        }
        if (auto const grid = m_host.try_as<controls::Grid>())
        {
            controls::Grid::SetColumnSpan(m_row->Root(), static_cast<int32_t>(std::max(1u, grid.ColumnDefinitions().Size())));
        }
        m_host.Children().Append(m_row->Root());
        m_dirty = false;
        *m_visibilityDirty = false;
    }

    _Use_decl_annotations_
    void SequencerControlRow::SetSpacing(double spacing)
    {
        if (m_spacing != spacing)
        {
            m_spacing = spacing;
            Rebuild();
        }
    }

    _Use_decl_annotations_
    void SequencerControlRow::Arrange(double width, bool force)
    {
        if (m_dirty || *m_visibilityDirty) { Rebuild(); }
        m_row->Arrange(width, force);
    }

    _Use_decl_annotations_
    void PreserveControlFocus(xaml::FrameworkElement const& scope, xaml::Window const& host,
        std::function<void()> const& arrange)
    {
        auto const root = scope.XamlRoot();
        HWND handle{};
        xaml::UIElement focused{ nullptr };
        auto state = xaml::FocusState::Programmatic;
        if (root && host)
        {
            winrt::check_hresult(host.as<::IWindowNative>()->get_WindowHandle(&handle));
            if (handle && GetForegroundWindow() == handle)
            {
                focused = input::FocusManager::GetFocusedElement(root).try_as<xaml::UIElement>();
                if (focused && Within(focused, scope)) { state = focused.FocusState(); }
                else { focused = nullptr; }
            }
        }
        arrange();
        if (focused && focused.XamlRoot() == root && scope.XamlRoot() == root &&
            GetForegroundWindow() == handle && Within(focused, scope))
        {
            auto const current = input::FocusManager::GetFocusedElement(root).try_as<xaml::DependencyObject>();
            // Reparenting can move focus. Do not take it back from a dialog or another host.
            if (current != focused && (!current || Within(current, scope)))
            {
                THROW_HR_IF(E_FAIL, !focused.Focus(state));
            }
        }
    }
}
