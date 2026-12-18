// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "BitRangePicker.h"

#include "StringResources.h"
#include "ThemeBrushes.h"

namespace resources = ::midipatchbay::resources;

namespace midipatchbay::parts
{
    namespace
    {
        constexpr int32_t BitsPerRow = 16;
        constexpr double CellHeight = 24.0;
        constexpr double RowGap = 4.0;

        media::Brush BrushOr(_In_ std::wstring_view name, _In_ winrt::Windows::UI::Color fallback) noexcept
        {
            if (auto brush = ::midiapp::ThemeBrushes::Current().TryGet(name))
            {
                return brush;
            }

            try
            {
                return media::SolidColorBrush{ fallback };
            }
            catch (...)
            {
            }

            return nullptr;
        }
    }

    _Use_decl_annotations_
    std::shared_ptr<BitRangePicker> BitRangePicker::Create(uint8_t highBit, uint8_t lowBit, Picked const& picked)
    {
        std::shared_ptr<BitRangePicker> picker{ new BitRangePicker() };

        picker->m_highBit = (std::min)(highBit, uint8_t{ 31 });
        picker->m_lowBit = (std::min)(lowBit, picker->m_highBit);
        picker->m_picked = picked;
        picker->Build();
        picker->Paint();

        return picker;
    }

    void BitRangePicker::Build()
    {
        m_root = controls::Grid{};
        m_root.ColumnSpacing(2);
        m_root.RowSpacing(RowGap);

        // Transparent rather than null, so the gaps between the bits still take a press.
        m_root.Background(media::SolidColorBrush{ winrt::Windows::UI::Color{ 0, 0, 0, 0 } });

        xaml::Automation::AutomationProperties::SetName(m_root, resources::GetString(L"LogicBitPickerName"));
        controls::ToolTipService::SetToolTip(m_root, winrt::box_value(resources::GetString(L"LogicBitPickerTip")));

        for (int32_t column = 0; column < BitsPerRow; column++)
        {
            controls::ColumnDefinition definition{};
            definition.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
            m_root.ColumnDefinitions().Append(definition);
        }

        for (int32_t row = 0; row < 2; row++)
        {
            controls::RowDefinition definition{};
            definition.Height(xaml::GridLengthHelper::FromPixels(CellHeight));
            m_root.RowDefinitions().Append(definition);
        }

        auto const secondary = BrushOr(L"TextFillColorSecondaryBrush", { 0xC0, 0x80, 0x80, 0x80 });

        for (int32_t bit = 31; bit >= 0; bit--)
        {
            auto const row = bit >= BitsPerRow ? 0 : 1;
            auto const column = BitsPerRow - 1 - (bit % BitsPerRow);

            controls::Border cell{};
            cell.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(3));
            cell.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
            cell.IsHitTestVisible(false);

            // a little more room between groups of four bits, the way hex digits split them
            cell.Margin(xaml::ThicknessHelper::FromLengths(column % 4 == 0 && column != 0 ? 3 : 0, 0, 0, 0));

            controls::TextBlock number{};
            number.Text(winrt::to_hstring(bit));
            number.FontSize(10);
            number.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            number.VerticalAlignment(xaml::VerticalAlignment::Center);
            number.Foreground(secondary);
            cell.Child(number);

            controls::Grid::SetRow(cell, row);
            controls::Grid::SetColumn(cell, column);
            m_root.Children().Append(cell);

            m_cells.push_back(cell);
        }

        auto const weak = weak_from_this();

        m_root.PointerPressed([weak](winrt::Windows::Foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
            {
                auto self = weak.lock();
                auto const element = sender.try_as<xaml::UIElement>();

                if (self == nullptr || element == nullptr)
                {
                    return;
                }

                auto const point = args.GetCurrentPoint(element);

                if (!point.Properties().IsLeftButtonPressed())
                {
                    return;
                }

                auto const bit = self->BitAt(point.Position());

                if (!bit.has_value())
                {
                    return;
                }

                args.Handled(true);
                element.CapturePointer(args.Pointer());

                self->m_anchor = bit;
                self->m_highBit = bit.value();
                self->m_lowBit = bit.value();
                self->Paint();
            });

        m_root.PointerMoved([weak](winrt::Windows::Foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
            {
                auto self = weak.lock();
                auto const element = sender.try_as<xaml::UIElement>();

                if (self == nullptr || element == nullptr || !self->m_anchor.has_value())
                {
                    return;
                }

                if (auto const bit = self->BitAt(args.GetCurrentPoint(element).Position()); bit.has_value())
                {
                    auto const high = (std::max)(bit.value(), self->m_anchor.value());
                    auto const low = (std::min)(bit.value(), self->m_anchor.value());

                    if (high != self->m_highBit || low != self->m_lowBit)
                    {
                        self->m_highBit = high;
                        self->m_lowBit = low;
                        self->Paint();
                    }
                }

                args.Handled(true);
            });

        // The settings are shown again once the bits are kept, which replaces this picker, so
        // that happens after the pointer event is over.
        auto const finish = [weak]()
            {
                auto self = weak.lock();

                if (self == nullptr || !self->m_anchor.has_value())
                {
                    return;
                }

                self->m_anchor.reset();

                auto const picked = self->m_picked;
                auto const high = self->m_highBit;
                auto const low = self->m_lowBit;

                if (!picked)
                {
                    return;
                }

                auto const queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();

                if (queue == nullptr || !queue.TryEnqueue([picked, high, low]()
                    {
                        try
                        {
                            picked(high, low);
                        }
                        catch (...)
                        {
                            LOG_CAUGHT_EXCEPTION();
                        }
                    }))
                {
                    picked(high, low);
                }
            };

        m_root.PointerReleased([weak, finish](winrt::Windows::Foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
            {
                auto self = weak.lock();
                auto const element = sender.try_as<xaml::UIElement>();

                if (self == nullptr || element == nullptr || !self->m_anchor.has_value())
                {
                    return;
                }

                // Moves are coalesced, so a quick drag can deliver none near its end.
                if (auto const bit = self->BitAt(args.GetCurrentPoint(element).Position()); bit.has_value())
                {
                    self->m_highBit = (std::max)(bit.value(), self->m_anchor.value());
                    self->m_lowBit = (std::min)(bit.value(), self->m_anchor.value());
                    self->Paint();
                }

                args.Handled(true);
                element.ReleasePointerCapture(args.Pointer());
                finish();
            });

        m_root.PointerCaptureLost([finish](auto&&, auto&&)
            {
                finish();
            });
    }

    _Use_decl_annotations_
    std::optional<uint8_t> BitRangePicker::BitAt(winrt::Windows::Foundation::Point const& point) const noexcept
    {
        try
        {
            auto const width = m_root.ActualWidth();
            auto const height = m_root.ActualHeight();

            if (width <= 0.0 || height <= 0.0)
            {
                return std::nullopt;
            }

            auto const row = point.Y < height / 2.0 ? 0 : 1;
            auto const column = std::clamp(static_cast<int32_t>(point.X / (width / BitsPerRow)), 0, BitsPerRow - 1);

            return static_cast<uint8_t>((row == 0 ? 31 : 15) - column);
        }
        catch (...)
        {
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    void BitRangePicker::Show(uint8_t highBit, uint8_t lowBit) noexcept
    {
        if (m_anchor.has_value())
        {
            return;
        }

        m_highBit = (std::min)(highBit, uint8_t{ 31 });
        m_lowBit = (std::min)(lowBit, uint8_t{ 31 });

        if (m_lowBit > m_highBit)
        {
            std::swap(m_lowBit, m_highBit);
        }

        Paint();
    }

    void BitRangePicker::Paint() noexcept
    {
        try
        {
            auto const accent = BrushOr(L"AccentFillColorDefaultBrush", { 0xFF, 0x00, 0x78, 0xD4 });
            auto const onAccent = BrushOr(L"TextOnAccentFillColorPrimaryBrush", { 0xFF, 0xFF, 0xFF, 0xFF });
            auto const plain = BrushOr(L"ControlAltFillColorSecondaryBrush", { 0x10, 0x80, 0x80, 0x80 });
            auto const stroke = BrushOr(L"DividerStrokeColorDefaultBrush", { 0x24, 0x80, 0x80, 0x80 });
            auto const secondary = BrushOr(L"TextFillColorSecondaryBrush", { 0xC0, 0x80, 0x80, 0x80 });

            for (size_t index = 0; index < m_cells.size(); index++)
            {
                auto const bit = static_cast<uint8_t>(31 - index);
                auto const chosen = bit <= m_highBit && bit >= m_lowBit;
                auto const& cell = m_cells[index];

                cell.Background(chosen ? accent : plain);
                cell.BorderBrush(chosen ? accent : stroke);

                if (auto const number = cell.Child().try_as<controls::TextBlock>())
                {
                    number.Foreground(chosen ? onAccent : secondary);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }
}
