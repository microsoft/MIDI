// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <functional>
#include <memory>
#include <vector>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace commandkit::ui { class WrapRow; }

namespace midisequencer
{
    class SequencerControlRow
    {
    public:
        SequencerControlRow(
            _In_ winrt::Microsoft::UI::Xaml::Controls::Panel const& host,
            _In_ std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement> groups,
            _In_ double spacing,
            _In_ std::function<void()> const& changed,
            _In_ bool endLast = false);
        ~SequencerControlRow();
        void Add(_In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& group);
        void SetSpacing(_In_ double spacing);
        void Arrange(_In_ double width, _In_ bool force);

        // The size, in epx, of every shown group side by side on one row, as each one measures
        // with all the room it wants. Doesn't move the groups between rows.
        winrt::Windows::Foundation::Size OneRowSize() const;

    private:
        void Rebuild();
        void Watch(_In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& group);
        void DisconnectVisibility() noexcept;
        winrt::Microsoft::UI::Xaml::Controls::Panel m_host{ nullptr };
        std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement> m_groups;
        std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement::SizeChanged_revoker> m_sizeChanged;
        std::vector<std::pair<winrt::Microsoft::UI::Xaml::FrameworkElement, int64_t>> m_visibilityChanged;
        std::shared_ptr<bool> m_visibilityDirty{ std::make_shared<bool>(false) };
        std::unique_ptr<commandkit::ui::WrapRow> m_row;
        std::function<void()> m_changed;
        double m_spacing{};
        bool m_endLast{};
        bool m_dirty{};
    };

    std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement> TakeControlChildren(
        _In_ winrt::Microsoft::UI::Xaml::Controls::Panel const& panel);
    winrt::Microsoft::UI::Xaml::Controls::StackPanel GroupControls(
        _Inout_ std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement>& elements,
        _In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& first,
        _In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& last,
        _In_ double spacing);
    void PreserveControlFocus(
        _In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& scope,
        _In_ winrt::Microsoft::UI::Xaml::Window const& host,
        _In_ std::function<void()> const& arrange);
}
