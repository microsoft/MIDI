// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ChordPictures.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace midiapp
{
    namespace
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        namespace controls = xaml::Controls;
        namespace shapes = xaml::Shapes;
        namespace media = xaml::Media;
        namespace automation = xaml::Automation;

        constexpr double BoxLeft = 14.0;
        constexpr double BoxTop = 20.0;
        constexpr double StringGap = 14.0;
        constexpr double FretGap = 18.0;
        constexpr int32_t BoxFrets = 5;

        constexpr double WhiteWidth = 12.0;
        constexpr double KeyHeight = 44.0;

        // The staff, in staff spaces (the gap between two lines). There's room above the top line
        // for the highest sharp, and below the bottom line for the clef's tail.
        constexpr double StaffSpace = 7.0;
        constexpr double StaffTop = StaffSpace * 2.1;
        constexpr double StaffBottom = StaffTop + StaffSpace * 4.0;
        constexpr double StaffHeight = StaffBottom + StaffSpace * 1.8;
        constexpr double ClefLeft = StaffSpace * 0.6;
        constexpr double SignatureLeft = StaffSpace * 4.6;
        constexpr double AccidentalStep = StaffSpace * 1.1;
        constexpr double StaffWidth = SignatureLeft + AccidentalStep * 7.0 + StaffSpace * 0.6;

        // Segoe UI Symbol draws its G clef (U+1D11E) with the baseline on the staff's bottom line,
        // a staff space of 0.148 em, and the ink starting 0.044 em right of where the glyph starts.
        constexpr double ClefFontSize = StaffSpace / 0.148;
        constexpr double ClefInkLeft = 0.044;

        // Where each sharp and flat goes, in half spaces up from the bottom line (E4): sharps on
        // F, C, G, D, A, E, B and flats on B, E, A, D, G, C, F, as a treble staff writes them.
        constexpr std::array<int32_t, 7> SharpSteps{ 8, 5, 9, 6, 3, 7, 4 };
        constexpr std::array<int32_t, 7> FlatSteps{ 4, 7, 3, 6, 2, 5, 1 };
        shapes::Line MakeLine(_In_ double x1, _In_ double y1, _In_ double x2, _In_ double y2, _In_ double thickness, _In_ media::Brush const& brush)
        {
            shapes::Line line{};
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

        winrt::Windows::Foundation::Point StaffPoint(_In_ double x, _In_ double y) noexcept
        {
            return { static_cast<float>(x), static_cast<float>(y) };
        }

        // A sharp centered on (x, y): two upright strokes, and two thick bars that rise to the right.
        void AddSharp(_In_ controls::Canvas const& drawing, _In_ double x, _In_ double y, _In_ media::Brush const& ink)
        {
            constexpr double s = StaffSpace;
            drawing.Children().Append(MakeLine(x - 0.24 * s, y - 1.15 * s, x - 0.24 * s, y + 1.4 * s, 0.16 * s, ink));
            drawing.Children().Append(MakeLine(x + 0.24 * s, y - 1.4 * s, x + 0.24 * s, y + 1.15 * s, 0.16 * s, ink));
            drawing.Children().Append(MakeLine(x - 0.5 * s, y - 0.32 * s, x + 0.5 * s, y - 0.62 * s, 0.34 * s, ink));
            drawing.Children().Append(MakeLine(x - 0.5 * s, y + 0.62 * s, x + 0.5 * s, y + 0.32 * s, 0.34 * s, ink));
        }

        // A flat whose bowl sits on y: a tall stem, and a bowl that's thin at the stem and thick on
        // the right.
        void AddFlat(_In_ controls::Canvas const& drawing, _In_ double x, _In_ double y, _In_ media::Brush const& ink)
        {
            constexpr double s = StaffSpace;
            auto const stem = x - 0.36 * s;
            drawing.Children().Append(MakeLine(stem, y - 1.75 * s, stem, y + 0.6 * s, 0.15 * s, ink));

            media::BezierSegment outside{};
            outside.Point1(StaffPoint(stem + 1.15 * s, y + 0.05 * s));
            outside.Point2(StaffPoint(stem + 1.05 * s, y - 0.9 * s));
            outside.Point3(StaffPoint(stem, y - 0.32 * s));

            media::LineSegment back{};
            back.Point(StaffPoint(stem, y - 0.08 * s));

            media::BezierSegment inside{};
            inside.Point1(StaffPoint(stem + 0.5 * s, y - 0.45 * s));
            inside.Point2(StaffPoint(stem + 0.62 * s, y + 0.02 * s));
            inside.Point3(StaffPoint(stem, y + 0.42 * s));

            media::PathFigure figure{};
            figure.StartPoint(StaffPoint(stem, y + 0.6 * s));
            figure.IsClosed(true);
            figure.IsFilled(true);
            figure.Segments().Append(outside);
            figure.Segments().Append(back);
            figure.Segments().Append(inside);

            media::PathGeometry geometry{};
            geometry.Figures().Append(figure);

            shapes::Path bowl{};
            bowl.Data(geometry);
            bowl.Fill(ink);
            drawing.Children().Append(bowl);
        }
    }

    _Use_decl_annotations_
    std::wstring ShapeText(Voicing const& voicing)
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
    xaml::FrameworkElement MakeChordBox(StringTuningInfo const& tuning, Voicing const& voicing, winrt::hstring const& name, BrushByKey const& brush)
    {
        auto const strings = static_cast<int32_t>(tuning.Count);
        auto const right = BoxLeft + StringGap * (strings - 1);
        auto const bottom = BoxTop + FretGap * BoxFrets;

        controls::Canvas drawing{};
        drawing.Width(right + 28.0);
        drawing.Height(bottom + 6.0);
        automation::AutomationProperties::SetName(drawing, name);

        auto const line = brush(L"TextFillColorSecondaryBrush");
        auto const ink = brush(L"TextFillColorPrimaryBrush");

        // from the nut, or from the lowest fret with its number beside it
        auto const highest = voicing.HighestFret();
        auto const first = highest <= BoxFrets ? 1 : voicing.LowestFret();

        drawing.Children().Append(MakeLine(BoxLeft, BoxTop, right, BoxTop, first == 1 ? 4.0 : 1.0, ink));

        for (int32_t fret = 1; fret <= BoxFrets; ++fret)
        {
            drawing.Children().Append(MakeLine(BoxLeft, BoxTop + FretGap * fret, right, BoxTop + FretGap * fret, 1.0, line));
        }

        if (first > 1)
        {
            drawing.Children().Append(SmallText(std::to_wstring(first) + L"fr", right + 4.0, BoxTop + 2.0, line));
        }

        for (int32_t s = 0; s < strings; ++s)
        {
            // low string on the left
            auto const column = strings - 1 - s;
            auto const x = BoxLeft + StringGap * column;
            drawing.Children().Append(MakeLine(x, BoxTop, x, bottom, 1.0, line));

            auto const fret = s < voicing.Count ? voicing.Frets[s] : -1;

            if (fret < 0)
            {
                drawing.Children().Append(SmallText(L"\u00D7", x - 3.5, 2.0, line));
            }
            else if (fret == 0)
            {
                drawing.Children().Append(SmallText(L"\u25CB", x - 4.0, 2.0, line));
            }
            else
            {
                shapes::Ellipse dot{};
                dot.Width(11);
                dot.Height(11);
                dot.Fill(ink);
                controls::Canvas::SetLeft(dot, x - 5.5);
                controls::Canvas::SetTop(dot, BoxTop + FretGap * (fret - first) + FretGap / 2.0 - 5.5);
                drawing.Children().Append(dot);
            }
        }

        return drawing;
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MakeMiniKeyboard(std::vector<uint8_t> const& notes, winrt::hstring const& name, BrushByKey const& brush)
    {
        auto const lowest = notes.empty() ? 48 : static_cast<int32_t>(*std::min_element(notes.begin(), notes.end()));
        auto const highest = notes.empty() ? 71 : static_cast<int32_t>(*std::max_element(notes.begin(), notes.end()));
        auto const from = lowest / 12 * 12;
        auto const octaves = std::clamp((highest - from) / 12 + 1, 2, 4);
        auto const whites = octaves * 7;

        controls::Canvas drawing{};
        drawing.Width(WhiteWidth * whites + 1.0);
        drawing.Height(KeyHeight + 1.0);
        automation::AutomationProperties::SetName(drawing, name);

        auto const lit = brush(L"AccentFillColorDefaultBrush");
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

                shapes::Rectangle key{};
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
                drawing.Children().Append(key);
            }
        }

        return drawing;
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MakeKeySignatureStaff(int32_t accidentals, winrt::hstring const& name, BrushByKey const& brush)
    {
        controls::Canvas drawing{};
        drawing.Width(StaffWidth);
        drawing.Height(StaffHeight);
        automation::AutomationProperties::SetName(drawing, name);

        auto const ink = brush(L"TextFillColorPrimaryBrush");
        auto const lines = brush(L"TextFillColorSecondaryBrush");

        for (int32_t line = 0; line < 5; ++line)
        {
            auto const y = StaffTop + StaffSpace * line;
            drawing.Children().Append(MakeLine(0, y, StaffWidth, y, 1.0, lines));
        }

        // The clef's baseline goes on the bottom line. Trimming the text to its baseline and
        // standing it on the bottom of a tall frame puts it there whatever the font's line height.
        controls::TextBlock clef{};
        clef.Text(L"\U0001D11E");
        clef.FontFamily(media::FontFamily{ L"Segoe UI Symbol" });
        clef.FontSize(ClefFontSize);
        clef.IsTextScaleFactorEnabled(false);
        clef.TextLineBounds(xaml::TextLineBounds::TrimToBaseline);
        clef.VerticalAlignment(xaml::VerticalAlignment::Bottom);
        clef.Foreground(ink);

        constexpr double frameHeight = 200.0;
        controls::Grid frame{};
        frame.Height(frameHeight);
        frame.IsHitTestVisible(false);
        frame.Children().Append(clef);
        controls::Canvas::SetLeft(frame, ClefLeft - ClefFontSize * ClefInkLeft);
        controls::Canvas::SetTop(frame, StaffBottom - frameHeight);
        drawing.Children().Append(frame);

        auto const count = static_cast<size_t>(std::min(std::abs(accidentals), 7));

        for (size_t i = 0; i < count; ++i)
        {
            auto const x = SignatureLeft + AccidentalStep * static_cast<double>(i) + StaffSpace * 0.5;
            auto const steps = accidentals > 0 ? SharpSteps[i] : FlatSteps[i];
            auto const y = StaffBottom - StaffSpace * 0.5 * steps;

            if (accidentals > 0)
            {
                AddSharp(drawing, x, y, ink);
            }
            else
            {
                AddFlat(drawing, x, y, ink);
            }
        }

        return drawing;
    }
}
