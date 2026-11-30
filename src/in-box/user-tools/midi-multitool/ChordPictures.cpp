// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ChordPictures.h"
#include "ThemeBrushes.h"

namespace automation = ::winrt::Microsoft::UI::Xaml::Automation;

namespace midimultitool::ui
{
    namespace
    {
        constexpr double BoxLeft = 14.0;
        constexpr double BoxTop = 20.0;
        constexpr double StringGap = 14.0;
        constexpr double FretGap = 18.0;
        constexpr int32_t BoxFrets = 5;

        constexpr double WhiteWidth = 12.0;
        constexpr double KeyHeight = 44.0;

        media::Brush Brush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }

        xaml::Shapes::Line MakeLine(_In_ double x1, _In_ double y1, _In_ double x2, _In_ double y2, _In_ double thickness, _In_ media::Brush const& brush)
        {
            xaml::Shapes::Line line{};
            line.X1(x1);
            line.Y1(y1);
            line.X2(x2);
            line.Y2(y2);
            line.StrokeThickness(thickness);
            line.Stroke(brush);
            return line;
        }

        controls::TextBlock SmallText(_In_ std::wstring_view text, _In_ double x, _In_ double y, _In_ media::Brush const& brush)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(10);
            block.Foreground(brush);
            controls::Canvas::SetLeft(block, x);
            controls::Canvas::SetTop(block, y);
            return block;
        }

        bool IsBlack(_In_ int32_t note) noexcept
        {
            auto const pitchClass = note % 12;
            return pitchClass == 1 || pitchClass == 3 || pitchClass == 6 || pitchClass == 8 || pitchClass == 10;
        }

        // how many white keys come before a note in its octave
        int32_t WhiteIndex(_In_ int32_t pitchClass) noexcept
        {
            static constexpr std::array<int32_t, 12> Index{ 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
            return Index[pitchClass % 12];
        }
    }

    _Use_decl_annotations_
    std::wstring ShapeText(::midiapp::Voicing const& voicing)
    {
        auto const wide = voicing.HighestFret() >= 10;
        std::wstring text{};

        for (size_t i = voicing.Count; i-- > 0;)
        {
            if (wide && !text.empty())
            {
                text += L'-';
            }

            text += voicing.Frets[i] < 0 ? std::wstring{ L"x" } : std::to_wstring(voicing.Frets[i]);
        }

        return text;
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MakeChordBox(::midiapp::StringTuningInfo const& tuning, ::midiapp::Voicing const& voicing, winrt::hstring const& name)
    {
        auto const strings = static_cast<int32_t>(tuning.Count);
        auto const right = BoxLeft + StringGap * (strings - 1);
        auto const bottom = BoxTop + FretGap * BoxFrets;

        controls::Canvas canvas{};
        canvas.Width(right + 28.0);
        canvas.Height(bottom + 6.0);
        automation::AutomationProperties::SetName(canvas, name);

        auto const line = Brush(L"TextFillColorSecondaryBrush");
        auto const ink = Brush(L"TextFillColorPrimaryBrush");

        // from the nut, or from the lowest fret with its number beside it
        auto const highest = voicing.HighestFret();
        auto const first = highest <= BoxFrets ? 1 : voicing.LowestFret();

        canvas.Children().Append(MakeLine(BoxLeft, BoxTop, right, BoxTop, first == 1 ? 4.0 : 1.0, ink));

        for (int32_t fret = 1; fret <= BoxFrets; ++fret)
        {
            canvas.Children().Append(MakeLine(BoxLeft, BoxTop + FretGap * fret, right, BoxTop + FretGap * fret, 1.0, line));
        }

        if (first > 1)
        {
            canvas.Children().Append(SmallText(std::to_wstring(first) + L"fr", right + 4.0, BoxTop + 2.0, line));
        }

        for (int32_t s = 0; s < strings; ++s)
        {
            // low string on the left
            auto const column = strings - 1 - s;
            auto const x = BoxLeft + StringGap * column;
            canvas.Children().Append(MakeLine(x, BoxTop, x, bottom, 1.0, line));

            auto const fret = s < voicing.Count ? voicing.Frets[s] : -1;

            if (fret < 0)
            {
                canvas.Children().Append(SmallText(L"\u00D7", x - 3.5, 2.0, line));
            }
            else if (fret == 0)
            {
                canvas.Children().Append(SmallText(L"\u25CB", x - 4.0, 2.0, line));
            }
            else
            {
                xaml::Shapes::Ellipse dot{};
                dot.Width(11);
                dot.Height(11);
                dot.Fill(ink);
                controls::Canvas::SetLeft(dot, x - 5.5);
                controls::Canvas::SetTop(dot, BoxTop + FretGap * (fret - first) + FretGap / 2.0 - 5.5);
                canvas.Children().Append(dot);
            }
        }

        return canvas;
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MakeMiniKeyboard(std::vector<uint8_t> const& notes, winrt::hstring const& name)
    {
        auto const lowest = notes.empty() ? 48 : static_cast<int32_t>(*std::min_element(notes.begin(), notes.end()));
        auto const highest = notes.empty() ? 71 : static_cast<int32_t>(*std::max_element(notes.begin(), notes.end()));
        auto const from = lowest / 12 * 12;
        auto const octaves = std::clamp((highest - from) / 12 + 1, 2, 4);
        auto const whites = octaves * 7;

        controls::Canvas canvas{};
        canvas.Width(WhiteWidth * whites + 1.0);
        canvas.Height(KeyHeight + 1.0);
        automation::AutomationProperties::SetName(canvas, name);

        auto const lit = Brush(L"AccentFillColorDefaultBrush");
        media::SolidColorBrush const bass{ winrt::Windows::UI::Color{ 0xFF, 0xFF, 0xCF, 0x8A } };
        // a keyboard looks like one in either theme
        media::SolidColorBrush const white{ winrt::Windows::UI::Color{ 0xFF, 0xF4, 0xF4, 0xF4 } };
        media::SolidColorBrush const black{ winrt::Windows::UI::Color{ 0xFF, 0x22, 0x22, 0x22 } };
        media::SolidColorBrush const edge{ winrt::Windows::UI::Color{ 0xFF, 0x80, 0x80, 0x80 } };

        auto const fillFor = [&](int32_t note, media::Brush const& plain) -> media::Brush
            {
                if (std::find(notes.begin(), notes.end(), static_cast<uint8_t>(note)) == notes.end())
                {
                    return plain;
                }

                return note == lowest ? media::Brush{ bass } : lit;
            };

        // white keys first, then the black ones over them
        for (int32_t pass = 0; pass < 2; ++pass)
        {
            for (int32_t note = from; note < from + octaves * 12; ++note)
            {
                auto const isBlack = IsBlack(note);

                if ((pass == 0) == isBlack)
                {
                    continue;
                }

                xaml::Shapes::Rectangle key{};
                auto const octave = (note - from) / 12;
                auto const whiteX = WhiteWidth * (octave * 7 + WhiteIndex(note % 12));

                if (isBlack)
                {
                    key.Width(WhiteWidth * 0.62);
                    key.Height(KeyHeight * 0.6);
                    controls::Canvas::SetLeft(key, whiteX - WhiteWidth * 0.31);
                    key.Fill(fillFor(note, black));
                }
                else
                {
                    key.Width(WhiteWidth);
                    key.Height(KeyHeight);
                    controls::Canvas::SetLeft(key, whiteX);
                    key.Fill(fillFor(note, white));
                }

                key.Stroke(edge);
                key.StrokeThickness(0.5);
                key.RadiusX(1.5);
                key.RadiusY(1.5);
                canvas.Children().Append(key);
            }
        }

        return canvas;
    }
}
