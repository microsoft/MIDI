// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ChordWheel.h"
#include "MidiAppStrings.h"

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>

#include <algorithm>
#include <cmath>

namespace midiapp
{
    namespace
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        namespace controls = xaml::Controls;
        namespace shapes = xaml::Shapes;
        namespace media = xaml::Media;
        namespace input = xaml::Input;
        namespace automation = xaml::Automation;
        namespace foundation = winrt::Windows::Foundation;
        namespace res = ::midiapp::resources;

        constexpr double Pi = 3.14159265358979323846;

        // At the default size. Keys mode's rings are the Multitool's wheel as it was.
        constexpr double OuterRadius = 210.0;
        constexpr double KeysRingRadius = 145.0;
        constexpr double KeysInnerRadius = 92.0;

        // Chords mode, as fractions of the outer radius.
        constexpr double ChordsMajorInner = 0.72;
        constexpr double ChordsMinorInner = 0.50;
        constexpr double ChordsDiminishedInner = 0.30;

        // The tint on the key's own chords.
        constexpr uint8_t FunctionTintAlpha = 0x48;

        struct RingBounds
        {
            double Inner{ 0 };
            double Outer{ 0 };
        };

        size_t RingIndex(_In_ CircleRing ring) noexcept
        {
            return static_cast<size_t>(ring);
        }

        foundation::Point OnCircle(_In_ double center, _In_ double radius, _In_ double degrees) noexcept
        {
            auto const radians = degrees * Pi / 180.0;
            return { static_cast<float>(center + radius * std::cos(radians)), static_cast<float>(center + radius * std::sin(radians)) };
        }

        double MiddleOf(_In_ int32_t position) noexcept
        {
            return -90.0 + 30.0 * position;
        }

        // A twelfth of a ring, centered on the position, 0 at the top. inset pulls it in from
        // every side, for an outline drawn inside a sector.
        media::PathGeometry SectorGeometry(_In_ double center, _In_ int32_t position, _In_ double inner, _In_ double outer, _In_ double inset)
        {
            auto const middle = MiddleOf(position);
            auto const spread = 15.0 - (inset > 0 ? std::min(4.0, inset * 180.0 / (Pi * std::max(inner + inset, 1.0))) : 0.0);
            auto const from = middle - spread;
            auto const to = middle + spread;
            auto const innerEdge = inner + inset;
            auto const outerEdge = outer - inset;

            media::PathFigure figure{};
            figure.StartPoint(OnCircle(center, outerEdge, from));
            figure.IsClosed(true);

            media::ArcSegment outerArc{};
            outerArc.Point(OnCircle(center, outerEdge, to));
            outerArc.Size({ static_cast<float>(outerEdge), static_cast<float>(outerEdge) });
            outerArc.SweepDirection(media::SweepDirection::Clockwise);
            figure.Segments().Append(outerArc);

            media::LineSegment across{};
            across.Point(OnCircle(center, innerEdge, to));
            figure.Segments().Append(across);

            media::ArcSegment innerArc{};
            innerArc.Point(OnCircle(center, innerEdge, from));
            innerArc.Size({ static_cast<float>(innerEdge), static_cast<float>(innerEdge) });
            innerArc.SweepDirection(media::SweepDirection::Counterclockwise);
            figure.Segments().Append(innerArc);

            media::PathGeometry sectorGeometry{};
            sectorGeometry.Figures().Append(figure);
            return sectorGeometry;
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

        uint8_t MajorRoot(_In_ int32_t position) noexcept
        {
            return static_cast<uint8_t>((position * 7) % 12);
        }

        uint8_t MinorRoot(_In_ int32_t position) noexcept
        {
            return static_cast<uint8_t>((position * 7 + 9) % 12);
        }

        MusicKey KeyAt(_In_ int32_t position, _In_ bool minor) noexcept
        {
            return minor
                ? MusicKey{ MinorRoot(position), ScaleKind::NaturalMinor }
                : MusicKey{ MajorRoot(position), ScaleKind::Major };
        }

        // "C", or both names where the circle meets itself: "F♯/G♭". The suffix goes after each.
        std::wstring RootNames(_In_ int32_t position, _In_ bool minor, _In_ std::wstring_view suffix)
        {
            auto const key = KeyAt(position, minor);

            if (position == 6)
            {
                return NoteName(key.Root, false) + std::wstring{ suffix } + L"/" + NoteName(key.Root, true) + std::wstring{ suffix };
            }

            return NoteNameInKey(key.Root, &key) + std::wstring{ suffix };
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

            auto const accidentals = KeySignatureAccidentals(KeyAt(position, false)).value_or(0);

            if (accidentals == 0)
            {
                return L"";
            }

            return std::to_wstring(std::abs(accidentals)) + (accidentals > 0 ? L"\u266F" : L"\u266D");
        }

        winrt::Windows::UI::Color WithAlpha(_In_ winrt::Windows::UI::Color color, _In_ uint8_t alpha) noexcept
        {
            color.A = alpha;
            return color;
        }
    }

    _Use_decl_annotations_
    std::shared_ptr<ChordWheel> ChordWheel::Create(winrt::hstring const& name, ChordWheelColors const& colors, ChordWheelMode mode, double size)
    {
        std::shared_ptr<ChordWheel> wheel{ new ChordWheel(colors, mode, size) };
        wheel->Attach(name);
        wheel->Build();
        return wheel;
    }

    _Use_decl_annotations_
    ChordWheel::ChordWheel(ChordWheelColors const& colors, ChordWheelMode mode, double size) :
        m_mode(mode),
        m_colors(colors),
        m_size(std::max(size, 120.0))
    {
    }

    _Use_decl_annotations_
    void ChordWheel::Attach(winrt::hstring const& name)
    {
        m_canvas = controls::Canvas{};
        m_canvas.Width(m_size);
        m_canvas.Height(m_size);

        m_host = controls::ContentControl{};
        m_host.Content(m_canvas);
        m_host.IsTabStop(true);
        m_host.UseSystemFocusVisuals(true);
        m_host.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        automation::AutomationProperties::SetName(m_host, name);

        auto const weak = weak_from_this();

        m_host.KeyDown([weak](auto&&, input::KeyRoutedEventArgs const& args)
            {
                if (auto const self = weak.lock())
                {
                    self->KeyPressed(args);
                }
            });

        m_host.KeyUp([weak](auto&&, input::KeyRoutedEventArgs const& args)
            {
                if (auto const self = weak.lock(); self && self->m_mode == ChordWheelMode::Chords && args.Key() == winrt::Windows::System::VirtualKey::Space)
                {
                    self->Hold(std::nullopt);
                    args.Handled(true);
                }
            });

        m_host.GotFocus([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->PaintOutline();
                }
            });

        m_host.LostFocus([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->Hold(std::nullopt);
                    self->PaintOutline();
                }
            });

        // a click on the wheel takes the focus, so the arrow keys work after it
        m_canvas.PointerPressed([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->m_host.Focus(xaml::FocusState::Pointer);
                }
            });
    }

    void ChordWheel::Build()
    {
        m_canvas.Children().Clear();
        m_signatures.clear();

        for (size_t ring = 0; ring < RingCount; ++ring)
        {
            m_sectors[ring].clear();
            m_labels[ring].clear();
        }

        auto const scale = Scale();
        auto const fontScale = std::sqrt(scale);
        auto const center = m_size / 2.0;
        auto const outer = OuterRadius * scale;
        auto const chords = m_mode == ChordWheelMode::Chords;

        std::array<RingBounds, RingCount> const rings = chords
            ? std::array<RingBounds, RingCount>{ RingBounds{ outer * ChordsMajorInner, outer }, RingBounds{ outer * ChordsMinorInner, outer * ChordsMajorInner }, RingBounds{ outer * ChordsDiminishedInner, outer * ChordsMinorInner } }
            : std::array<RingBounds, RingCount>{ RingBounds{ KeysRingRadius * scale, outer }, RingBounds{ KeysInnerRadius * scale, KeysRingRadius * scale }, RingBounds{} };

        auto const ringCount = chords ? RingCount : size_t{ 2 };
        auto const weak = weak_from_this();

        for (size_t ring = 0; ring < ringCount; ++ring)
        {
            for (int32_t position = 0; position < 12; ++position)
            {
                xaml::Shapes::Path sector{};
                sector.Data(SectorGeometry(center, position, rings[ring].Inner, rings[ring].Outer, 0));
                sector.StrokeThickness(1);

                if (!chords)
                {
                    auto const minor = ring == 1;
                    sector.PointerPressed([weak, position, minor](auto&&, auto&&)
                        {
                            if (auto const self = weak.lock())
                            {
                                self->Choose(position, minor);
                            }
                        });
                }
                else
                {
                    CirclePlace const place{ position, static_cast<CircleRing>(ring) };

                    sector.PointerEntered([weak, place](auto&&, auto&&)
                        {
                            if (auto const self = weak.lock())
                            {
                                self->Point(place, false);
                            }
                        });

                    sector.PointerExited([weak, place](auto&&, auto&&)
                        {
                            if (auto const self = weak.lock(); self && self->m_hover == place)
                            {
                                self->m_hover.reset();
                                self->PaintOutline();

                                if (self->ChordPointed)
                                {
                                    self->ChordPointed(std::nullopt);
                                }
                            }
                        });

                    sector.PointerPressed([weak, place](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
                        {
                            if (auto const self = weak.lock())
                            {
                                self->m_cursor = place;

                                // the release comes here even when the pointer moves off
                                if (auto const element = sender.try_as<xaml::UIElement>())
                                {
                                    element.CapturePointer(args.Pointer());
                                }

                                self->Hold(place);
                            }
                        });

                    auto const letGo = [weak](auto&&, auto&&)
                        {
                            if (auto const self = weak.lock())
                            {
                                self->Hold(std::nullopt);
                            }
                        };

                    sector.PointerReleased(letGo);
                    sector.PointerCanceled(letGo);
                    sector.PointerCaptureLost(letGo);

                    sector.Tapped([weak, place](auto&&, auto&&)
                        {
                            if (auto const self = weak.lock(); self && self->ChordPicked)
                            {
                                self->ChordPicked(self->ChordAt(place));
                            }
                        });
                }

                m_sectors[ring].push_back(sector);
                m_canvas.Children().Append(sector);
            }
        }

        // labels over the sectors
        for (size_t ring = 0; ring < ringCount; ++ring)
        {
            auto const middleRadius = (rings[ring].Inner + rings[ring].Outer) / 2.0;

            for (int32_t position = 0; position < 12; ++position)
            {
                auto const middle = MiddleOf(position);
                controls::TextBlock label{ nullptr };

                if (chords)
                {
                    static constexpr std::array<double, RingCount> FontSizes{ 15.0, 13.0, 11.0 };
                    auto const width = middleRadius * Pi / 6.0 + 4.0;
                    label = Label(FontSizes[ring] * fontScale, OnCircle(center, middleRadius, middle), width);
                }
                else if (ring == 0)
                {
                    label = Label((position == 6 ? 13.0 : 17.0) * fontScale, OnCircle(center, middleRadius + 6.0 * scale, middle), 70.0 * scale);
                    label.Text(KeyLabel(position, false));
                    label.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());

                    auto signature = Label(11.0 * fontScale, OnCircle(center, middleRadius - 16.0 * scale, middle), 60.0 * scale);
                    signature.Text(SignatureLabel(position));
                    m_signatures.push_back(signature);
                }
                else
                {
                    label = Label((position == 6 ? 10.0 : 13.0) * fontScale, OnCircle(center, middleRadius, middle), 60.0 * scale);
                    label.Text(KeyLabel(position, true));
                }

                m_labels[ring].push_back(label);
                m_canvas.Children().Append(label);

                if (!chords && ring == 0)
                {
                    m_canvas.Children().Append(m_signatures.back());
                }
            }
        }

        // numbers, stars, the pointer's outline and the playing ring, over everything
        m_badges = controls::Canvas{};
        m_badges.IsHitTestVisible(false);
        m_canvas.Children().Append(m_badges);

        m_outline = xaml::Shapes::Path{};
        m_outline.IsHitTestVisible(false);
        m_outline.StrokeThickness(2);
        m_canvas.Children().Append(m_outline);

        m_playingRing = xaml::Shapes::Path{};
        m_playingRing.IsHitTestVisible(false);
        m_playingRing.StrokeThickness(2.5);
        m_canvas.Children().Append(m_playingRing);

        // the key, or the chosen key, in the middle
        auto const innermost = chords ? rings[2].Inner : rings[1].Inner;
        m_centerName = Label((chords ? 15.0 : 20.0) * fontScale, { static_cast<float>(center), static_cast<float>(center - 12.0 * fontScale) }, innermost * 2.0 - 16.0 * scale);
        m_centerName.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        m_centerName.TextWrapping(xaml::TextWrapping::Wrap);
        m_centerDetail = Label(12.0 * fontScale, { static_cast<float>(center), static_cast<float>(center + 18.0 * fontScale) }, innermost * 2.0 - 16.0 * scale);
        m_centerDetail.TextWrapping(xaml::TextWrapping::Wrap);
        m_canvas.Children().Append(m_centerName);
        m_canvas.Children().Append(m_centerDetail);

        automation::AutomationProperties::SetHelpText(m_host, res::GetString(chords ? L"ChordWheelChordsHelp" : L"FifthsWheelKeysHelp"));

        Paint();
    }

    _Use_decl_annotations_
    void ChordWheel::SetMode(ChordWheelMode mode)
    {
        if (mode == m_mode)
        {
            return;
        }

        m_mode = mode;
        m_hover.reset();
        Hold(std::nullopt);
        Build();
    }

    _Use_decl_annotations_
    void ChordWheel::SetColors(ChordWheelColors const& colors)
    {
        m_colors = colors;
        Paint();
    }

    void ChordWheel::Paint()
    {
        if (m_mode == ChordWheelMode::Chords)
        {
            PaintChords();
        }
        else
        {
            PaintKeys();
        }

        PaintOutline();
    }

    // ---- Keys mode ----

    MusicKey ChordWheel::Selected() const noexcept
    {
        return KeyAt(m_position, m_minorRing);
    }

    _Use_decl_annotations_
    void ChordWheel::Select(MusicKey const& key)
    {
        m_minorRing = TonicChordType(key.Scale) == ChordType::Minor;
        m_position = m_minorRing ? ((key.Root % 12 + 3) * 7) % 12 : (key.Root % 12 * 7) % 12;

        if (m_mode == ChordWheelMode::Keys)
        {
            Paint();
        }
    }

    _Use_decl_annotations_
    void ChordWheel::Choose(int32_t position, bool minor)
    {
        if (position == m_position && minor == m_minorRing)
        {
            return;
        }

        m_position = position;
        m_minorRing = minor;
        Paint();

        if (KeyChosen)
        {
            KeyChosen(Selected());
        }
    }

    _Use_decl_annotations_
    void ChordWheel::KeyPressed(input::KeyRoutedEventArgs const& args)
    {
        using winrt::Windows::System::VirtualKey;

        if (m_mode == ChordWheelMode::Keys)
        {
            switch (args.Key())
            {
            case VirtualKey::Left: Choose((m_position + 11) % 12, m_minorRing); break;
            case VirtualKey::Right: Choose((m_position + 1) % 12, m_minorRing); break;
            case VirtualKey::Up: Choose(m_position, false); break;
            case VirtualKey::Down: Choose(m_position, true); break;
            default: return;
            }

            args.Handled(true);
            return;
        }

        auto cursor = m_cursor;
        auto const ring = RingIndex(cursor.Ring);

        switch (args.Key())
        {
        case VirtualKey::Left:
            cursor.Position = (cursor.Position + 11) % 12;
            break;
        case VirtualKey::Right:
            cursor.Position = (cursor.Position + 1) % 12;
            break;
        case VirtualKey::Up:
            cursor.Ring = static_cast<CircleRing>(ring == 0 ? 0 : ring - 1);
            break;
        case VirtualKey::Down:
            cursor.Ring = static_cast<CircleRing>(std::min(ring + 1, RingCount - 1));
            break;
        case VirtualKey::Enter:
            if (ChordPicked)
            {
                ChordPicked(ChordAt(m_cursor));
            }

            args.Handled(true);
            return;
        case VirtualKey::Space:
            if (!args.KeyStatus().WasKeyDown)
            {
                Hold(m_cursor);
            }

            args.Handled(true);
            return;
        default:
            return;
        }

        args.Handled(true);

        if (!(cursor == m_cursor))
        {
            Hold(std::nullopt);
            Point(cursor, true);
        }
    }

    void ChordWheel::PaintKeys()
    {
        auto const accentBrush = BrushFor(L"AccentFillColorDefaultBrush");
        auto accent = winrt::Windows::UI::Color{ 0xFF, 0x60, 0xCD, 0xFF };

        if (auto const solid = accentBrush.try_as<media::SolidColorBrush>())
        {
            accent = solid.Color();
        }

        media::SolidColorBrush const soft{ WithAlpha(accent, 0x60) };
        auto const outerFill = BrushFor(L"ControlFillColorDefaultBrush");
        auto const innerFill = BrushFor(L"LayerFillColorDefaultBrush");
        auto const stroke = BrushFor(L"CardStrokeColorDefaultBrush");
        auto const text = BrushFor(L"TextFillColorPrimaryBrush");
        auto const onAccent = BrushFor(L"TextOnAccentFillColorPrimaryBrush");
        auto const quiet = BrushFor(L"TextFillColorTertiaryBrush");

        for (int32_t position = 0; position < 12; ++position)
        {
            auto const beside = position == (m_position + 1) % 12 || position == (m_position + 11) % 12;

            auto const majorChosen = !m_minorRing && position == m_position;
            auto const majorSoft = (!m_minorRing && beside) || (m_minorRing && position == m_position);
            auto const minorChosen = m_minorRing && position == m_position;
            auto const minorSoft = (m_minorRing && beside) || (!m_minorRing && position == m_position);

            m_sectors[0][position].Fill(majorChosen ? accentBrush : majorSoft ? media::Brush{ soft } : outerFill);
            m_sectors[1][position].Fill(minorChosen ? accentBrush : minorSoft ? media::Brush{ soft } : innerFill);
            m_sectors[0][position].Stroke(stroke);
            m_sectors[1][position].Stroke(stroke);

            m_labels[0][position].Foreground(majorChosen ? onAccent : text);
            m_signatures[position].Foreground(majorChosen ? onAccent : quiet);
            m_labels[1][position].Foreground(minorChosen ? onAccent : text);
        }

        auto const key = Selected();
        auto const accidentals = KeySignatureAccidentals(key).value_or(0);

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
        m_centerDetail.Foreground(BrushFor(L"TextFillColorSecondaryBrush"));

        automation::AutomationProperties::SetItemStatus(m_host, res::FormatString(L"FifthsWheelStatus", std::wstring_view{ m_centerName.Text() }, std::wstring_view{ detail }));
    }

    // ---- Chords mode ----

    _Use_decl_annotations_
    void ChordWheel::ShowChords(MusicKey const& key, std::vector<ChordWheelMark> const& marks, std::optional<CirclePlace> const& current, winrt::hstring const& centerName, winrt::hstring const& centerDetail)
    {
        m_key = key;
        m_marks = marks;
        m_current = current;
        m_centerNameText = centerName;
        m_centerDetailText = centerDetail;

        if (current.has_value())
        {
            m_cursor = *current;
        }

        if (m_mode == ChordWheelMode::Chords)
        {
            Paint();
        }
    }

    _Use_decl_annotations_
    void ChordWheel::ShowPlaying(std::optional<CirclePlace> const& place)
    {
        if (place == m_playing)
        {
            return;
        }

        m_playing = place;

        if (m_mode == ChordWheelMode::Chords)
        {
            PaintOutline();
        }
    }

    _Use_decl_annotations_
    ChordWheelMark const* ChordWheel::MarkAt(CirclePlace const& place) const noexcept
    {
        for (auto const& mark : m_marks)
        {
            if (mark.Place == place)
            {
                return &mark;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    ChordSymbol ChordWheel::ChordAt(CirclePlace const& place) const
    {
        if (auto const mark = MarkAt(place); mark && mark->Chord.has_value())
        {
            return *mark->Chord;
        }

        return ChordAtPlace(place);
    }

    _Use_decl_annotations_
    std::wstring ChordWheel::LabelAt(CirclePlace const& place) const
    {
        return ChordName(ChordAt(place), &m_key);
    }

    _Use_decl_annotations_
    std::wstring ChordWheel::DescriptionAt(CirclePlace const& place) const
    {
        if (auto const mark = MarkAt(place); mark && !mark->Description.empty())
        {
            return mark->Description;
        }

        return LabelAt(place);
    }

    void ChordWheel::PaintChords()
    {
        auto const scale = Scale();
        auto const fontScale = std::sqrt(scale);
        auto const center = m_size / 2.0;
        auto const outer = OuterRadius * scale;

        std::array<media::Brush, RingCount> const fills{ BrushFor(L"ControlFillColorDefaultBrush"), BrushFor(L"LayerFillColorDefaultBrush"), BrushFor(L"ControlFillColorSecondaryBrush") };
        auto const accent = BrushFor(L"AccentFillColorDefaultBrush");
        auto const stroke = BrushFor(L"CardStrokeColorDefaultBrush");
        auto const text = BrushFor(L"TextFillColorPrimaryBrush");
        auto const quiet = BrushFor(L"TextFillColorSecondaryBrush");
        auto const onAccent = BrushFor(L"TextOnAccentFillColorPrimaryBrush");
        auto const badgeBack = BrushFor(L"TextFillColorPrimaryBrush");
        auto const badgeText = BrushFor(L"SolidBackgroundFillColorBaseBrush");
        media::SolidColorBrush const star{ m_colors.Star };

        m_badges.Children().Clear();

        for (size_t ring = 0; ring < RingCount; ++ring)
        {
            for (int32_t position = 0; position < 12; ++position)
            {
                CirclePlace const place{ position, static_cast<CircleRing>(ring) };
                auto const mark = MarkAt(place);
                auto const current = m_current == place;
                auto const own = mark != nullptr && mark->Function.has_value();

                media::Brush fill = fills[ring];

                if (current)
                {
                    fill = accent;
                }
                else if (own)
                {
                    fill = media::SolidColorBrush{ WithAlpha(m_colors.Functions[static_cast<size_t>(*mark->Function) % 3], FunctionTintAlpha) };
                }

                m_sectors[ring][position].Fill(fill);
                m_sectors[ring][position].Stroke(stroke);

                // a long name gets a smaller size to fit its slice
                auto const label = LabelAt(place);
                static constexpr std::array<double, RingCount> FontSizes{ 15.0, 13.0, 11.0 };
                auto const shrink = label.size() > 4 ? std::max(0.7, 4.5 / static_cast<double>(label.size())) : 1.0;

                auto& block = m_labels[ring][position];
                block.Text(label);
                block.FontSize(FontSizes[ring] * fontScale * shrink);
                block.FontWeight(current || own ? winrt::Windows::UI::Text::FontWeights::SemiBold() : winrt::Windows::UI::Text::FontWeights::Normal());
                block.Foreground(current ? onAccent : own ? text : quiet);

                if (mark == nullptr)
                {
                    continue;
                }

                auto const ringOuter = ring == 0 ? outer : ring == 1 ? outer * ChordsMajorInner : outer * ChordsMinorInner;
                auto const badgeRadius = ringOuter - 8.0 * fontScale;

                if (mark->Rank > 0)
                {
                    auto const at = OnCircle(center, badgeRadius, MiddleOf(position) + 11.0);
                    auto const diameter = 15.0 * fontScale;

                    controls::Border badge{};
                    badge.Width(diameter);
                    badge.Height(diameter);
                    badge.CornerRadius(xaml::CornerRadius{ diameter / 2.0, diameter / 2.0, diameter / 2.0, diameter / 2.0 });
                    badge.Background(badgeBack);

                    controls::TextBlock number{};
                    number.Text(std::to_wstring(mark->Rank));
                    number.FontSize(9.0 * fontScale);
                    number.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
                    number.Foreground(badgeText);
                    number.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    number.VerticalAlignment(xaml::VerticalAlignment::Center);
                    badge.Child(number);

                    controls::Canvas::SetLeft(badge, at.X - diameter / 2.0);
                    controls::Canvas::SetTop(badge, at.Y - diameter / 2.0);
                    m_badges.Children().Append(badge);
                }

                if (mark->Star)
                {
                    auto const at = OnCircle(center, badgeRadius, MiddleOf(position) + (mark->Rank > 0 ? -11.0 : 11.0));
                    auto const size = 12.0 * fontScale;

                    controls::TextBlock starText{};
                    starText.Text(L"\u2605");
                    starText.FontSize(size);
                    starText.Foreground(star);
                    starText.Width(size * 1.4);
                    starText.TextAlignment(xaml::TextAlignment::Center);
                    controls::Canvas::SetLeft(starText, at.X - size * 0.7);
                    controls::Canvas::SetTop(starText, at.Y - size * 0.7);
                    m_badges.Children().Append(starText);
                }
            }
        }

        m_centerName.Text(m_centerNameText);
        m_centerName.Foreground(text);
        m_centerDetail.Text(m_centerDetailText);
        m_centerDetail.Foreground(quiet);

        automation::AutomationProperties::SetItemStatus(m_host, winrt::hstring{ DescriptionAt(m_cursor) });
    }

    // The pointer's chord, or the keyboard's when the wheel has the focus, outlined; and the
    // chord the song is playing, ringed.
    void ChordWheel::PaintOutline()
    {
        if (!m_outline || !m_playingRing)
        {
            return;
        }

        auto const chords = m_mode == ChordWheelMode::Chords;
        auto const focused = m_host.FocusState() != xaml::FocusState::Unfocused;
        auto const outlined = m_hover.has_value() ? m_hover : (focused ? std::optional<CirclePlace>{ m_cursor } : std::nullopt);

        auto const scale = Scale();
        auto const center = m_size / 2.0;
        auto const outer = OuterRadius * scale;
        std::array<RingBounds, RingCount> const rings{ RingBounds{ outer * ChordsMajorInner, outer }, RingBounds{ outer * ChordsMinorInner, outer * ChordsMajorInner }, RingBounds{ outer * ChordsDiminishedInner, outer * ChordsMinorInner } };

        if (chords && outlined.has_value())
        {
            auto const& bounds = rings[RingIndex(outlined->Ring)];
            m_outline.Data(SectorGeometry(center, outlined->Position, bounds.Inner, bounds.Outer, 2.0));
            m_outline.Stroke(BrushFor(L"TextFillColorPrimaryBrush"));
            m_outline.Visibility(xaml::Visibility::Visible);
        }
        else
        {
            m_outline.Visibility(xaml::Visibility::Collapsed);
        }

        if (chords && m_playing.has_value())
        {
            auto const& bounds = rings[RingIndex(m_playing->Ring)];
            m_playingRing.Data(SectorGeometry(center, m_playing->Position, bounds.Inner, bounds.Outer, 4.5));
            m_playingRing.Stroke(media::SolidColorBrush{ m_colors.Playing });
            m_playingRing.Visibility(xaml::Visibility::Visible);
        }
        else
        {
            m_playingRing.Visibility(xaml::Visibility::Collapsed);
        }
    }

    _Use_decl_annotations_
    void ChordWheel::Point(std::optional<CirclePlace> const& place, bool fromKeyboard)
    {
        if (fromKeyboard && place.has_value())
        {
            m_cursor = *place;
        }
        else
        {
            m_hover = place;
        }

        PaintOutline();

        if (fromKeyboard && place.has_value())
        {
            auto const description = winrt::hstring{ DescriptionAt(*place) };
            automation::AutomationProperties::SetItemStatus(m_host, description);
            Announce(description);
        }

        if (ChordPointed)
        {
            ChordPointed(place.has_value() ? std::optional<ChordSymbol>{ ChordAt(*place) } : std::nullopt);
        }
    }

    _Use_decl_annotations_
    void ChordWheel::Hold(std::optional<CirclePlace> const& place)
    {
        if (place == m_held)
        {
            return;
        }

        auto const before = m_held;
        m_held = place;

        if (!ChordHeld)
        {
            return;
        }

        if (before.has_value())
        {
            ChordHeld(ChordAt(*before), false);
        }

        if (place.has_value())
        {
            ChordHeld(ChordAt(*place), true);
        }
    }

    // Narrator says the chord the arrow keys moved to; ItemStatus alone isn't read when it changes.
    _Use_decl_annotations_
    void ChordWheel::Announce(winrt::hstring const& text) const noexcept
    {
        try
        {
            namespace peers = automation::Peers;

            auto peer = peers::FrameworkElementAutomationPeer::FromElement(m_host);

            if (peer == nullptr)
            {
                peer = peers::FrameworkElementAutomationPeer::CreatePeerForElement(m_host);
            }

            if (peer != nullptr)
            {
                peer.RaiseNotificationEvent(peers::AutomationNotificationKind::ActionCompleted, peers::AutomationNotificationProcessing::ImportantMostRecent, text, L"ChordWheel");
            }
        }
        catch (...)
        {
            // A missing announcement leaves ItemStatus, which a screen reader can still ask for.
        }
    }

    _Use_decl_annotations_
    winrt::Microsoft::UI::Xaml::Media::Brush ChordWheel::BrushFor(wchar_t const* key) const
    {
        return m_colors.Brush ? m_colors.Brush(key) : media::Brush{ nullptr };
    }
}
