// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "FifthsWheel.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace res = ::midimultitool::resources;
namespace theory = ::midiapp;
namespace automation = ::winrt::Microsoft::UI::Xaml::Automation;

namespace midimultitool::ui
{
    namespace
    {
        constexpr double Center = FifthsWheel::Size / 2.0;
        constexpr double OuterRadius = 210.0;
        constexpr double RingRadius = 145.0;
        constexpr double InnerRadius = 92.0;
        constexpr double Pi = 3.14159265358979323846;

        media::Brush Brush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }

        uint8_t MajorRoot(_In_ int32_t position) noexcept
        {
            return static_cast<uint8_t>((position * 7) % 12);
        }

        uint8_t MinorRoot(_In_ int32_t position) noexcept
        {
            return static_cast<uint8_t>((position * 7 + 9) % 12);
        }

        theory::MusicKey KeyAt(_In_ int32_t position, _In_ bool minor) noexcept
        {
            return minor
                ? theory::MusicKey{ MinorRoot(position), theory::ScaleKind::NaturalMinor }
                : theory::MusicKey{ MajorRoot(position), theory::ScaleKind::Major };
        }

        foundation::Point OnCircle(_In_ double radius, _In_ double degrees) noexcept
        {
            auto const radians = degrees * Pi / 180.0;
            return { static_cast<float>(Center + radius * std::cos(radians)), static_cast<float>(Center + radius * std::sin(radians)) };
        }

        // a twelfth of a ring, centered on the position, 0 at the top
        xaml::Shapes::Path Sector(_In_ int32_t position, _In_ double inner, _In_ double outer)
        {
            auto const middle = -90.0 + 30.0 * position;
            auto const from = middle - 15.0;
            auto const to = middle + 15.0;

            media::PathFigure figure{};
            figure.StartPoint(OnCircle(outer, from));
            figure.IsClosed(true);

            media::ArcSegment outerArc{};
            outerArc.Point(OnCircle(outer, to));
            outerArc.Size({ static_cast<float>(outer), static_cast<float>(outer) });
            outerArc.SweepDirection(media::SweepDirection::Clockwise);
            figure.Segments().Append(outerArc);

            media::LineSegment across{};
            across.Point(OnCircle(inner, to));
            figure.Segments().Append(across);

            media::ArcSegment innerArc{};
            innerArc.Point(OnCircle(inner, from));
            innerArc.Size({ static_cast<float>(inner), static_cast<float>(inner) });
            innerArc.SweepDirection(media::SweepDirection::Counterclockwise);
            figure.Segments().Append(innerArc);

            media::PathGeometry geometry{};
            geometry.Figures().Append(figure);

            xaml::Shapes::Path path{};
            path.Data(geometry);
            path.StrokeThickness(1);
            return path;
        }

        // text centered on a point, never in the way of a click
        controls::TextBlock Label(_In_ double size, _In_ foundation::Point at, _In_ double width)
        {
            controls::TextBlock text{};
            text.FontSize(size);
            text.Width(width);
            text.TextAlignment(xaml::TextAlignment::Center);
            text.IsHitTestVisible(false);
            controls::Canvas::SetLeft(text, at.X - width / 2.0);
            controls::Canvas::SetTop(text, at.Y - size * 0.7);
            return text;
        }

        // "C", or both names where the circle meets itself: "F♯/G♭". The suffix goes after each.
        std::wstring RootNames(_In_ int32_t position, _In_ bool minor, _In_ std::wstring_view suffix)
        {
            auto const key = KeyAt(position, minor);

            if (position == 6)
            {
                return theory::NoteName(key.Root, false) + std::wstring{ suffix } + L"/" + theory::NoteName(key.Root, true) + std::wstring{ suffix };
            }

            return theory::NoteNameInKey(key.Root, &key) + std::wstring{ suffix };
        }

        std::wstring KeyLabel(_In_ int32_t position, _In_ bool minor)
        {
            return RootNames(position, minor, minor ? L"m" : L"");
        }

        std::wstring SignatureLabel(_In_ int32_t position)
        {
            if (position == 6)
            {
                return L"6\u266F/6\u266D";
            }

            auto const accidentals = theory::KeySignatureAccidentals(KeyAt(position, false)).value_or(0);

            if (accidentals == 0)
            {
                return L"";
            }

            return std::to_wstring(std::abs(accidentals)) + (accidentals > 0 ? L"\u266F" : L"\u266D");
        }
    }

    _Use_decl_annotations_
    FifthsWheel::FifthsWheel(winrt::hstring const& name, std::function<void(theory::MusicKey const&)> const& changed) :
        m_changed(changed)
    {
        m_canvas = controls::Canvas{};
        m_canvas.Width(Size);
        m_canvas.Height(Size);

        for (int32_t position = 0; position < 12; ++position)
        {
            m_major[position] = Sector(position, RingRadius, OuterRadius);
            m_minor[position] = Sector(position, InnerRadius, RingRadius);

            m_major[position].PointerPressed([this, position](auto&&, auto&&) { Choose(position, false); });
            m_minor[position].PointerPressed([this, position](auto&&, auto&&) { Choose(position, true); });

            m_canvas.Children().Append(m_major[position]);
            m_canvas.Children().Append(m_minor[position]);
        }

        for (int32_t position = 0; position < 12; ++position)
        {
            auto const middle = -90.0 + 30.0 * position;

            m_majorText[position] = Label(position == 6 ? 13.0 : 17.0, OnCircle((OuterRadius + RingRadius) / 2.0 + 6.0, middle), 70);
            m_majorText[position].Text(KeyLabel(position, false));
            m_majorText[position].FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());

            m_majorSignature[position] = Label(11.0, OnCircle((OuterRadius + RingRadius) / 2.0 - 16.0, middle), 60);
            m_majorSignature[position].Text(SignatureLabel(position));

            m_minorText[position] = Label(position == 6 ? 10.0 : 13.0, OnCircle((RingRadius + InnerRadius) / 2.0, middle), 60);
            m_minorText[position].Text(KeyLabel(position, true));

            m_canvas.Children().Append(m_majorText[position]);
            m_canvas.Children().Append(m_majorSignature[position]);
            m_canvas.Children().Append(m_minorText[position]);
        }

        // the chosen key in the middle
        m_centerName = Label(20.0, { static_cast<float>(Center), static_cast<float>(Center - 12.0) }, InnerRadius * 2.0 - 16.0);
        m_centerName.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        m_centerName.TextWrapping(xaml::TextWrapping::Wrap);
        m_centerDetail = Label(12.0, { static_cast<float>(Center), static_cast<float>(Center + 18.0) }, InnerRadius * 2.0 - 16.0);
        m_centerDetail.TextWrapping(xaml::TextWrapping::Wrap);
        m_canvas.Children().Append(m_centerName);
        m_canvas.Children().Append(m_centerDetail);

        m_host = controls::ContentControl{};
        m_host.Content(m_canvas);
        m_host.IsTabStop(true);
        m_host.UseSystemFocusVisuals(true);
        m_host.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        automation::AutomationProperties::SetName(m_host, name);
        automation::AutomationProperties::SetHelpText(m_host, res::GetString(L"FifthsWheelKeysHelp"));

        m_host.KeyDown([this](auto&&, xaml::Input::KeyRoutedEventArgs const& args)
            {
                using winrt::Windows::System::VirtualKey;

                switch (args.Key())
                {
                case VirtualKey::Left: Choose((m_position + 11) % 12, m_minorRing); break;
                case VirtualKey::Right: Choose((m_position + 1) % 12, m_minorRing); break;
                case VirtualKey::Up: Choose(m_position, false); break;
                case VirtualKey::Down: Choose(m_position, true); break;
                default: return;
                }

                args.Handled(true);
            });

        // a click on the wheel takes the focus, so the arrow keys work after it
        m_canvas.PointerPressed([this](auto&&, auto&&) { m_host.Focus(xaml::FocusState::Pointer); });

        Paint();
    }

    theory::MusicKey FifthsWheel::Selected() const noexcept
    {
        return KeyAt(m_position, m_minorRing);
    }

    _Use_decl_annotations_
    void FifthsWheel::Select(theory::MusicKey const& key)
    {
        m_minorRing = theory::TonicChordType(key.Scale) == theory::ChordType::Minor;
        m_position = m_minorRing ? ((key.Root % 12 + 3) * 7) % 12 : (key.Root % 12 * 7) % 12;
        Paint();
    }

    _Use_decl_annotations_
    void FifthsWheel::Choose(int32_t position, bool minor)
    {
        if (position == m_position && minor == m_minorRing)
        {
            return;
        }

        m_position = position;
        m_minorRing = minor;
        Paint();

        if (m_changed)
        {
            m_changed(Selected());
        }
    }

    void FifthsWheel::Paint()
    {
        auto const accentBrush = Brush(L"AccentFillColorDefaultBrush");
        auto accent = winrt::Windows::UI::Color{ 0xFF, 0x60, 0xCD, 0xFF };

        if (auto const solid = accentBrush.try_as<media::SolidColorBrush>())
        {
            accent = solid.Color();
        }

        media::SolidColorBrush const soft{ winrt::Windows::UI::Color{ 0x60, accent.R, accent.G, accent.B } };
        auto const outerFill = Brush(L"ControlFillColorDefaultBrush");
        auto const innerFill = Brush(L"LayerFillColorDefaultBrush");
        auto const stroke = Brush(L"CardStrokeColorDefaultBrush");
        auto const text = Brush(L"TextFillColorPrimaryBrush");
        auto const onAccent = Brush(L"TextOnAccentFillColorPrimaryBrush");
        auto const quiet = Brush(L"TextFillColorTertiaryBrush");

        for (int32_t position = 0; position < 12; ++position)
        {
            auto const beside = position == (m_position + 1) % 12 || position == (m_position + 11) % 12;

            auto const majorChosen = !m_minorRing && position == m_position;
            auto const majorSoft = (!m_minorRing && beside) || (m_minorRing && position == m_position);
            auto const minorChosen = m_minorRing && position == m_position;
            auto const minorSoft = (m_minorRing && beside) || (!m_minorRing && position == m_position);

            m_major[position].Fill(majorChosen ? accentBrush : majorSoft ? media::Brush{ soft } : outerFill);
            m_minor[position].Fill(minorChosen ? accentBrush : minorSoft ? media::Brush{ soft } : innerFill);
            m_major[position].Stroke(stroke);
            m_minor[position].Stroke(stroke);

            m_majorText[position].Foreground(majorChosen ? onAccent : text);
            m_majorSignature[position].Foreground(majorChosen ? onAccent : quiet);
            m_minorText[position].Foreground(minorChosen ? onAccent : text);
        }

        auto const key = Selected();
        auto const accidentals = theory::KeySignatureAccidentals(key).value_or(0);

        winrt::hstring detail{};

        if (accidentals == 0)
        {
            detail = res::GetString(L"FifthsNoAccidentals");
        }
        else if (m_position == 6)
        {
            detail = res::GetString(L"FifthsSixEither");
        }
        else
        {
            auto const count = std::abs(accidentals);
            detail = accidentals > 0
                ? res::FormatString(count == 1 ? L"FifthsOneSharp" : L"FifthsSharps", count)
                : res::FormatString(count == 1 ? L"FifthsOneFlat" : L"FifthsFlats", count);
        }

        m_centerName.Text(res::FormatString(m_minorRing ? L"FifthsKeyMinor" : L"FifthsKeyMajor", RootNames(m_position, m_minorRing, L"")));
        m_centerName.Foreground(text);
        m_centerDetail.Text(detail);
        m_centerDetail.Foreground(Brush(L"TextFillColorSecondaryBrush"));

        automation::AutomationProperties::SetItemStatus(m_host, res::FormatString(L"FifthsWheelStatus", std::wstring_view{ m_centerName.Text() }, std::wstring_view{ detail }));
    }
}
