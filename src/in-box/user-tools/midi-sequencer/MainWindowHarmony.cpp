// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Key and chords row (Pete's proposal of November 1 2026, revision 2): showing and hiding it,
// its header, picking and dragging chords and keys the way clips are, adding them with a double
// click, and the chord and key pickers. Suggestions are in MainWindowChordSuggest.cpp and hearing
// the chords in MainWindowChordPlayback.cpp. Following the key comes in a later phase.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "AppEditCommand.h"

#include "Harmony.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double HarmonyDragThreshold = 4.0;
        constexpr double HarmonyResizeEdge = 6.0;
        constexpr double TicksPerFourFourBar = static_cast<double>(seq::TicksPerQuarterNote * 4);

        constexpr wchar_t const* KeyScaleNameKeys[]{
            L"KeyScaleMajor", L"KeyScaleMinor", L"KeyScaleDorian", L"KeyScalePhrygian", L"KeyScaleLydian", L"KeyScaleMixolydian",
            L"KeyScaleHarmonicMinor", L"KeyScaleMajorPentatonic", L"KeyScaleMinorPentatonic", L"KeyScaleBlues", L"KeyScaleChromatic",
        };

        double PixelsPerTick(double barWidth) noexcept
        {
            return barWidth / TicksPerFourFourBar;
        }
    }

    // ---------------------------------------------------------------- showing the row

    std::vector<winrt::hstring> const& MainWindow::KeyScaleNames()
    {
        if (m_keyScaleNames.empty())
        {
            for (auto const key : KeyScaleNameKeys)
            {
                m_keyScaleNames.push_back(res::GetString(key));
            }
        }

        return m_keyScaleNames;
    }

    xaml::UIElement MainWindow::MakeRomanNumeralsSetting()
    {
        controls::ToggleSwitch toggle{};
        toggle.Header(winrt::box_value(res::GetString(L"RomanNumeralsHeader")));
        toggle.OnContent(winrt::box_value(res::GetString(L"AutoSaveOn")));
        toggle.OffContent(winrt::box_value(res::GetString(L"AutoSaveOff")));
        toggle.IsOn(seq::AppSettings::Current().ShowRomanNumerals());
        toggle.Margin(xaml::Thickness{ 0, 4, 0, 0 });
        controls::ToolTipService::SetToolTip(toggle, winrt::box_value(res::GetString(L"RomanNumeralsHelp")));
        automation::AutomationProperties::SetHelpText(toggle, res::GetString(L"RomanNumeralsHelp"));

        toggle.Toggled([weak = get_weak()](foundation::IInspectable const& sender, auto&&)
        {
            if (auto strong = weak.get())
            {
                seq::AppSettings::Current().ShowRomanNumerals(sender.as<controls::ToggleSwitch>().IsOn());
                strong->InvalidateArrange();
            }
        });

        return toggle;
    }

    seq::CommandResult MainWindow::ShowHarmonyRow() noexcept
    {
        try
        {
            if (m_doc.Harmony && !m_doc.Harmony->Hidden)
            {
                return seq::CommandDone();
            }

            auto after = m_doc.Harmony.value_or(seq::NewHarmonyTrack());
            after.Hidden = false;

            seq::ChangeList changes{};
            changes.push_back(seq::MakeHarmonyChange(m_doc.Harmony, after));
            m_doc.Harmony = std::move(after);
            auto const name = std::wstring{ res::GetString(L"UndoShowKeyAndChords") };
            if (!Commit(name, std::move(changes)))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The Key and chords row edit was refused.");
            }
            RebuildLayout();
            InvalidateArrange();
            return seq::CommandDone(name);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the Key and chords row.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Showing the Key and chords row threw.");
    }

    seq::CommandResult MainWindow::HideHarmonyRow() noexcept
    {
        try
        {
            if (!m_doc.Harmony || m_doc.Harmony->Hidden)
            {
                return seq::CommandDone();
            }

            // Only Hidden changes: the row's keys and chords stay in the song.
            auto after = *m_doc.Harmony;
            after.Hidden = true;

            seq::ChangeList changes{};
            changes.push_back(seq::MakeHarmonyChange(m_doc.Harmony, after));
            m_doc.Harmony = std::move(after);
            m_selectedChord = SIZE_MAX;
            m_selectedKey = SIZE_MAX;
            auto const name = std::wstring{ res::GetString(L"UndoHideKeyAndChords") };
            if (!Commit(name, std::move(changes)))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The Key and chords row edit was refused.");
            }
            RebuildLayout();
            InvalidateArrange();
            return seq::CommandDone(name);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hide the Key and chords row.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Hiding the Key and chords row threw.");
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::EditHarmony(winrt::hstring const& undoName,
        std::function<void(seq::HarmonyTrack&)> const& edit, std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, false, false);
                if (!applicable.IsDone()) { return applicable; }
            }
            if (!m_doc.Harmony)
            {
                return seq::CommandNotAvailable(seq::EditTargetMessageKey);
            }

            auto before = m_doc.Harmony;
            auto after = *m_doc.Harmony;
            edit(after);
            seq::NormalizeHarmony(after);

            seq::ChangeList changes{};
            changes.push_back(seq::MakeHarmonyChange(std::move(before), after));
            m_doc.Harmony = std::move(after);
            if (!Commit(std::wstring{ undoName }, std::move(changes)))
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The harmony edit was refused.");
            }
            InvalidateArrange();
            return seq::CommandDone(std::wstring{ undoName });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the Key and chords row.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Editing harmony threw.");
    }

    // ---------------------------------------------------------------- the header

    _Use_decl_annotations_
    xaml::UIElement MainWindow::MakeHarmonyHeader(seq::ArrangeRow const& row)
    {
        controls::Grid grid{};
        grid.Width(m_headerWidth);
        grid.Height(row.Height);
        grid.BorderThickness(xaml::Thickness{ 0, 0, 1, 1 });
        grid.BorderBrush(BrushFor(m_palette.Divider));
        grid.Background(HeaderBackground(row));
        grid.ColumnSpacing(6);
        grid.Padding(xaml::Thickness{ 0, 0, 8, 0 });

        // strip, indent, chevron, icon, name, buttons, light: the same columns as the other
        // headers, so the icon and name line up with theirs.
        for (auto const width : { xaml::GridLength{ 4, xaml::GridUnitType::Pixel }, xaml::GridLength{ 0, xaml::GridUnitType::Pixel },
                 xaml::GridLength{ 14, xaml::GridUnitType::Pixel }, xaml::GridLength{ 0, xaml::GridUnitType::Auto },
                 xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLength{ 0, xaml::GridUnitType::Auto }, xaml::GridLength{ 7, xaml::GridUnitType::Pixel } })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            grid.ColumnDefinitions().Append(column);
        }

        auto const place = [&grid](xaml::FrameworkElement const& element, int32_t column)
        {
            controls::Grid::SetColumn(element, column);
            grid.Children().Append(element);
        };

        shapes::Rectangle strip{};
        strip.Fill(BrushFor(m_palette.Accent));
        place(strip, 0);

        controls::FontIcon icon{};
        icon.Glyph(L"\uE8D6");
        icon.FontSize(13);
        icon.Width(16);
        icon.Foreground(BrushFor(m_palette.Text2));
        place(icon, 3);

        controls::StackPanel info{};
        info.VerticalAlignment(xaml::VerticalAlignment::Center);

        controls::TextBlock name{};
        name.Text(res::GetString(L"KeyAndChordsRowName"));
        name.FontSize(13);
        name.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        name.TextWrapping(xaml::TextWrapping::NoWrap);
        info.Children().Append(name);

        // The key at the playhead, and how many chords there are.
        winrt::hstring keyText = res::GetString(L"KeyAndChordsNoKey");
        size_t chordCount{ 0 };

        if (m_doc.Harmony)
        {
            chordCount = m_doc.Harmony->Chords.size();

            if (auto const key = seq::KeyAt(*m_doc.Harmony, m_position); key != nullptr)
            {
                keyText = HarmonyHeaderKeyText(*key);
            }
        }

        controls::TextBlock sub{};
        sub.Text(keyText + L" \u00B7 " + res::FormatString(chordCount == 1 ? L"KeyAndChordsOneChord" : L"KeyAndChordsChordCountFormat", chordCount));

        // A chord played on the transpose keyboard replaces the row's (MainWindowLiveChords.cpp).
        if (auto const live = LiveChordHeaderText(); !live.empty())
        {
            sub.Text(live);
        }

        sub.FontSize(11);
        sub.Margin(xaml::Thickness{ 0, 1, 0, 0 });
        sub.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        sub.TextWrapping(xaml::TextWrapping::NoWrap);
        sub.Foreground(BrushFor(m_palette.Text3));
        info.Children().Append(sub);

        place(info, 4);

        // Suggest: fills empty bars with suggested chords (MainWindowChordSuggest.cpp). Sized like
        // the M, S and R buttons on the track headers.
        controls::Button suggest{};
        suggest.Width(22);
        suggest.Height(20);
        suggest.MinWidth(0);
        suggest.MinHeight(0);
        suggest.Padding(xaml::Thickness{ 0, 0, 0, 0 });
        suggest.CornerRadius(xaml::CornerRadius{ 3, 3, 3, 3 });
        suggest.VerticalAlignment(xaml::VerticalAlignment::Center);
        suggest.BorderBrush(BrushFor(m_palette.StrokeStrong));
        suggest.Background(BrushFor(m_palette.Light ? seq::Rgba(0, 0, 0, 0.03) : seq::Rgba(255, 255, 255, 0.04)));

        controls::FontIcon bulb{};
        bulb.Glyph(L"\uE82F");
        bulb.FontSize(11);
        bulb.Foreground(BrushFor(m_palette.Text2));
        suggest.Content(bulb);

        controls::ToolTipService::SetToolTip(suggest, winrt::box_value(res::GetString(L"HarmonySuggest") + L"\n" + res::GetString(L"HarmonySuggestHelp")));
        automation::AutomationProperties::SetName(suggest, res::GetString(L"HarmonySuggest"));
        automation::AutomationProperties::SetHelpText(suggest, res::GetString(L"HarmonySuggestHelp"));
        suggest.IsEnabled(m_doc.Harmony && !m_doc.Harmony->Keys.empty());
        suggest.Click([weak = get_weak()](auto&&, auto&&)
        {
            if (auto s = weak.get())
            {
                s->SuggestChords(s->SuggestStartTick());
            }
        });
        place(suggest, 5);

        automation::AutomationProperties::SetName(grid, res::GetString(L"KeyAndChordsRowName"));
        return grid;
    }

    // ---------------------------------------------------------------- picking and dragging

    _Use_decl_annotations_
    MainWindow::HarmonyHit MainWindow::HitTestHarmony(seq::ArrangeRow const&, float top, foundation::Point point) const
    {
        HarmonyHit hit{};

        if (!m_doc.Harmony)
        {
            return hit;
        }

        auto const& harmony = *m_doc.Harmony;
        auto const pixelsPerTick = PixelsPerTick(m_barWidth);
        auto const x = static_cast<double>(point.X);
        auto const xAt = [this, pixelsPerTick](int64_t tick) { return static_cast<double>(tick) * pixelsPerTick - m_scrollX; };

        if (point.Y < top + static_cast<float>(seq::HarmonyKeyBandHeight))
        {
            hit.KeyBand = true;

            for (size_t i = harmony.Keys.size(); i-- > 0;)
            {
                if (x >= xAt(harmony.Keys[i].Tick) - 2.0)
                {
                    hit.Index = i;
                    break;
                }
            }

            return hit;
        }

        for (size_t i = 0; i < harmony.Chords.size(); ++i)
        {
            auto const& chord = harmony.Chords[i];
            auto const left = xAt(chord.Tick);
            auto const right = xAt(chord.Tick + chord.Length);

            if (x >= left && x < right)
            {
                hit.Index = i;
                hit.OnRightEdge = right - x <= HarmonyResizeEdge && right - left > HarmonyResizeEdge * 2;
                return hit;
            }
        }

        if (auto const add = ChordPlaceholder())
        {
            hit.OnAddChord = add->Contains(point.X, point.Y - top);
        }

        return hit;
    }

    _Use_decl_annotations_
    bool MainWindow::IsOverChordEnd(bool pinned, seq::ArrangeRow const& row, foundation::Point point, winrt::Windows::System::VirtualKeyModifiers modifiers) const
    {
        using winrt::Windows::System::VirtualKeyModifiers;

        // With Shift or Ctrl a press picks chords instead (OnChordRowPressed).
        if ((modifiers & (VirtualKeyModifiers::Shift | VirtualKeyModifiers::Control)) != VirtualKeyModifiers::None)
        {
            return false;
        }

        // The same test a press makes (OnHarmonyPressed), so the pointer and the drag agree.
        auto const top = static_cast<float>(row.Top - (pinned ? 0.0 : m_scrollY));
        auto const hit = HitTestHarmony(row, top, point);
        return !hit.KeyBand && hit.Index != SIZE_MAX && hit.OnRightEdge;
    }

    _Use_decl_annotations_
    void MainWindow::OnHarmonyPressed(bool pinned, seq::ArrangeRow const& row, input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
            auto const position = args.GetCurrentPoint(canvas).Position();
            auto const top = static_cast<float>(row.Top - (pinned ? 0.0 : m_scrollY));
            auto const hit = HitTestHarmony(row, top, position);

            ClearAutomationSelection();
            m_selectedPlacement = SIZE_MAX;

            // Shift, Ctrl and a drag along empty space pick several chords (MainWindowChordClipboard.cpp).
            if (OnChordRowPressed(pinned, hit, position, args))
            {
                InvalidateArrange();
                args.Handled(true);
                return;
            }

            auto group = ChordDragGroup(hit);
            m_selectedChord = SIZE_MAX;
            m_selectedKey = SIZE_MAX;

            if (hit.Index != SIZE_MAX && m_doc.Harmony)
            {
                HarmonyDrag drag{};
                drag.Pinned = pinned;
                drag.Index = hit.Index;
                drag.StartX = position.X;
                drag.Before = m_doc.Harmony;

                if (hit.KeyBand)
                {
                    m_selectedKey = hit.Index;
                    drag.Kind = HarmonyDragKind::MoveKey;
                    drag.OriginalTick = m_doc.Harmony->Keys[hit.Index].Tick;
                }
                else
                {
                    m_selectedChord = hit.Index;
                    auto const& chord = m_doc.Harmony->Chords[hit.Index];
                    drag.Kind = hit.OnRightEdge ? HarmonyDragKind::ResizeChord : HarmonyDragKind::MoveChord;
                    drag.OriginalTick = chord.Tick;
                    drag.OriginalLength = chord.Length;

                    // A chord in a selection of several takes them all with it.
                    if (!group.empty())
                    {
                        SetChordSelection(group, hit.Index);
                        drag.Group = std::move(group);
                    }
                }

                m_harmonyDrag = std::move(drag);
                canvas.CapturePointer(args.Pointer());
            }

            InvalidateArrange();
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a click on the Key and chords row.")
    }

    _Use_decl_annotations_
    void MainWindow::OnHarmonyDragMoved(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto& drag = m_harmonyDrag;

            if (!m_doc.Harmony)
            {
                drag = HarmonyDrag{};
                return;
            }

            auto const canvas = drag.Pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
            auto const dx = static_cast<double>(args.GetCurrentPoint(canvas).Position().X) - drag.StartX;

            if (!drag.Moved && std::abs(dx) < HarmonyDragThreshold)
            {
                return;
            }

            drag.Moved = true;

            // On the Snap grid, or free with Snap off or Alt held.
            auto const grid = DragSnapGrid();
            auto const ticks = static_cast<int64_t>(std::llround(dx / PixelsPerTick(m_barWidth)));
            auto& harmony = *m_doc.Harmony;

            switch (drag.Kind)
            {
            case HarmonyDragKind::MoveChord:
            case HarmonyDragKind::SweepChords:
                if (!drag.Group.empty() || drag.Kind == HarmonyDragKind::SweepChords)
                {
                    DragChordRow(drag, ticks, grid);
                }
                else if (drag.Index < harmony.Chords.size())
                {
                    harmony.Chords[drag.Index].Tick = std::max<int64_t>(0, seq::SnapTick(drag.OriginalTick + ticks, grid));
                }
                break;

            case HarmonyDragKind::ResizeChord:
                if (drag.Index < harmony.Chords.size())
                {
                    harmony.Chords[drag.Index].Length = seq::SnapLength(drag.OriginalLength + ticks, grid);
                }
                break;

            case HarmonyDragKind::MoveKey:
                if (drag.Index < harmony.Keys.size())
                {
                    harmony.Keys[drag.Index].Tick = std::max<int64_t>(0, seq::SnapTick(drag.OriginalTick + ticks, grid));
                }
                break;

            default:
                break;
            }

            InvalidateArrange();
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to drag on the Key and chords row.")
    }

    void MainWindow::OnHarmonyDragReleased()
    {
        try
        {
            // Finished first: letting go of the capture comes straight back here.
            auto drag = std::exchange(m_harmonyDrag, HarmonyDrag{});

            // Several chords, or a drag along empty space (MainWindowChordClipboard.cpp).
            if (FinishChordRowDrag(drag))
            {
                return;
            }

            if (!drag.Moved || !m_doc.Harmony || !drag.Before)
            {
                return;
            }

            auto after = *m_doc.Harmony;
            winrt::hstring undoName{};

            if (drag.Kind == HarmonyDragKind::MoveKey)
            {
                undoName = res::GetString(L"UndoMoveKey");
                auto const moved = drag.Index < after.Keys.size() ? std::optional<seq::KeyChange>{ after.Keys[drag.Index] } : std::nullopt;
                seq::NormalizeHarmony(after);

                if (moved)
                {
                    auto const found = std::find(after.Keys.begin(), after.Keys.end(), *moved);
                    m_selectedKey = found != after.Keys.end() ? static_cast<size_t>(found - after.Keys.begin()) : SIZE_MAX;
                }
            }
            else
            {
                undoName = res::GetString(drag.Kind == HarmonyDragKind::ResizeChord ? L"UndoResizeChord" : L"UndoMoveChord");

                // The chord goes back on the row as if newly placed, so whatever it now covers gives way.
                if (drag.Index < after.Chords.size())
                {
                    auto const chord = after.Chords[drag.Index];
                    after.Chords.erase(after.Chords.begin() + static_cast<ptrdiff_t>(drag.Index));
                    m_selectedChord = seq::PlaceChord(after, chord);
                }

                seq::NormalizeHarmony(after);
            }

            seq::ChangeList changes{};
            changes.push_back(seq::MakeHarmonyChange(std::move(drag.Before), after));
            m_doc.Harmony = std::move(after);
            Commit(std::wstring{ undoName }, std::move(changes));
            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish a drag on the Key and chords row.")
    }

    // ---------------------------------------------------------------- adding and deleting

    _Use_decl_annotations_
    void MainWindow::OnHarmonyDoubleTapped(bool pinned, seq::ArrangeRow const& row, foundation::Point point, int64_t tick)
    {
        try
        {
            auto const top = static_cast<float>(row.Top - (pinned ? 0.0 : m_scrollY));
            auto const hit = HitTestHarmony(row, top, point);

            if (hit.KeyBand)
            {
                // On a key: change it in the Key window. Before the first key, or with none: add
                // one, and change that.
                if (hit.Index != SIZE_MAX)
                {
                    ClearChordSelection();
                    m_selectedKey = hit.Index;
                    InvalidateArrange();
                }
                else
                {
                    AddKeyAt(tick);
                }

                OpenKeyPane();
                return;
            }

            // A second click on the picker isn't a request to insert at the tick under its label.
            if (hit.OnAddChord) { return; }

            // On a chord: just that one, in the Chords window. In a gap: a new chord there.
            if (hit.Index != SIZE_MAX)
            {
                m_selectedKey = SIZE_MAX;
                SetChordSelection({ hit.Index }, hit.Index);
                InvalidateArrange();
            }
            else
            {
                AddChordAt(tick);
            }

            OpenChordsPane();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a double click on the Key and chords row.")
    }

    _Use_decl_annotations_
    void MainWindow::AddChordAt(int64_t tick, std::optional<seq::ChordEvent> const& use, std::optional<int64_t> length) noexcept
    {
        try
        {
            if (!m_doc.Harmony)
            {
                return;
            }

            auto const grid = std::max<int64_t>(SnapGrid(), seq::TicksPerQuarterNote);
            auto const& meter = m_doc.Meter.empty() ? seq::MeterChange{} : m_doc.Meter.front();
            auto const bar = seq::TicksPerBar(meter);

            // In the bar it's in, a bar long, after any chord ending partway through that bar,
            // and on the key's root: a place to start from. With a length, a "bar" one tick long
            // puts it exactly at the tick.
            auto chord = length ? seq::NewChordAt(*m_doc.Harmony, tick, 1, *length) : seq::NewChordAt(*m_doc.Harmony, tick, bar, std::max<int64_t>(grid, bar));

            if (use)
            {
                // A chord picked in the Chords window with nothing selected.
                chord.Root = use->Root;
                chord.Type = use->Type;
                chord.Bass = use->Bass;
            }
            else if (auto const key = seq::KeyAt(*m_doc.Harmony, chord.Tick); key != nullptr)
            {
                chord.Root = key->Root;
                chord.Type = seq::TonicChordType(key->Scale);
            }

            size_t index{ SIZE_MAX };

            EditHarmony(res::GetString(L"UndoAddChord"), [&chord, &index](seq::HarmonyTrack& harmony)
            {
                index = seq::PlaceChord(harmony, chord);
            });

            if (m_doc.Harmony && index < m_doc.Harmony->Chords.size())
            {
                // Normalizing keeps the order, so the index is still the chord's.
                SetChordSelection({ index }, index);
                m_selectedKey = SIZE_MAX;
                InvalidateArrange();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a chord.")
    }

    _Use_decl_annotations_
    void MainWindow::AddKeyAt(int64_t tick) noexcept
    {
        try
        {
            if (!m_doc.Harmony)
            {
                return;
            }

            auto const grid = SnapGrid();
            seq::KeyChange key{};
            key.Tick = m_doc.Harmony->Keys.empty() ? 0 : std::max<int64_t>(0, seq::SnapTick(tick, grid));

            // A new key starts as the one before it, so changing it is one step.
            if (auto const before = seq::KeyAt(*m_doc.Harmony, key.Tick); before != nullptr)
            {
                key.Root = before->Root;
                key.Scale = before->Scale;
            }

            EditHarmony(res::GetString(L"UndoAddKey"), [&key](seq::HarmonyTrack& harmony)
            {
                harmony.Keys.push_back(key);
            });

            if (m_doc.Harmony)
            {
                auto const found = std::find(m_doc.Harmony->Keys.begin(), m_doc.Harmony->Keys.end(), key);
                m_selectedKey = found != m_doc.Harmony->Keys.end() ? static_cast<size_t>(found - m_doc.Harmony->Keys.begin()) : SIZE_MAX;
                ClearChordSelection();
                InvalidateArrange();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a key change.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::DeleteSelectedHarmony(std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, false, false);
                if (!applicable.IsDone()) { return applicable; }
            }
            if (!m_doc.Harmony)
            {
                return seq::CommandNotAvailable(seq::EditTargetMessageKey);
            }

            auto const chords = context ? context->Editing->Chords : SelectedChordIndices();
            if (chords.size() > 1)
            {
                return DeleteSelectedChords(context);
            }

            auto const chord = context ? context->Editing->Arrangement.Chord : m_selectedChord;
            auto const key = context ? context->Editing->Arrangement.Key : m_selectedKey;
            if (chord < m_doc.Harmony->Chords.size())
            {
                if (m_selectedChord == chord) { m_selectedChord = SIZE_MAX; }
                return EditHarmony(res::GetString(L"UndoDeleteChord"), [chord](seq::HarmonyTrack& harmony)
                {
                    harmony.Chords.erase(harmony.Chords.begin() + static_cast<ptrdiff_t>(chord));
                }, context);
            }
            if (key < m_doc.Harmony->Keys.size())
            {
                if (m_selectedKey == key) { m_selectedKey = SIZE_MAX; }
                return EditHarmony(res::GetString(L"UndoDeleteKey"), [key](seq::HarmonyTrack& harmony)
                {
                    harmony.Keys.erase(harmony.Keys.begin() + static_cast<ptrdiff_t>(key));
                }, context);
            }
            return seq::CommandStale(seq::StaleReason::ObjectGone);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete from the Key and chords row.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Deleting a chord or key change threw.");
    }

    // ---------------------------------------------------------------- the menu

    _Use_decl_annotations_
    void MainWindow::AddHarmonyMenuItems(controls::MenuFlyout const& menu, seq::ArrangeRow const& row, bool pinned, foundation::Point point, int64_t tick)
    {
        auto weak = get_weak();
        auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
        auto const top = static_cast<float>(row.Top - (pinned ? 0.0 : m_scrollY));
        auto const hit = HitTestHarmony(row, top, point);

        auto const add = [&menu](winrt::hstring const& text, wchar_t const* glyph, std::function<void()> action)
        {
            controls::MenuFlyoutItem item{};
            item.Text(text);

            if (glyph != nullptr)
            {
                controls::FontIcon icon{};
                icon.Glyph(glyph);
                item.Icon(icon);
            }

            item.Click([action](auto&&, auto&&) { action(); });
            menu.Items().Append(item);
        };

        m_harmonyRowActive = true;

        if (!hit.KeyBand)
        {
            if (hit.Index != SIZE_MAX)
            {
                SelectChordForMenu(hit.Index);
            }

            // Cut, Copy and Paste here (MainWindowChordClipboard.cpp).
            AddChordClipboardMenuItems(menu, tick);
        }

        if (hit.KeyBand && hit.Index != SIZE_MAX)
        {
            m_selectedKey = hit.Index;
            m_selectedChord = SIZE_MAX;
            auto const index = hit.Index;
            add(res::GetString(L"MenuEditKey"), L"\uE70F", [weak, index]()
            {
                if (auto s = weak.get(); s && s->m_doc.Harmony && index < s->m_doc.Harmony->Keys.size())
                {
                    s->ClearChordSelection();
                    s->m_selectedKey = index;
                    s->InvalidateArrange();
                    s->OpenKeyPane();
                }
            });
            add(res::GetString(L"MenuDeleteKey"), L"\uE74D", [weak]() { if (auto s = weak.get()) { s->DeleteSelectedHarmony(); } });
        }
        else if (!hit.KeyBand && hit.Index != SIZE_MAX)
        {
            m_selectedKey = SIZE_MAX;
            auto const index = hit.Index;
            add(res::GetString(L"MenuEditChord"), L"\uE70F", [weak, index]()
            {
                // Editing one chord picks just that one, so the Chords window shows it.
                if (auto s = weak.get(); s && s->m_doc.Harmony && index < s->m_doc.Harmony->Chords.size())
                {
                    s->m_selectedKey = SIZE_MAX;
                    s->SetChordSelection({ index }, index);
                    s->InvalidateArrange();
                    s->OpenChordsPane();
                }
            });
            add(res::GetString(L"MenuSaveProgression"), L"\uE74E", [weak, target = winrt::make_weak(canvas)]()
            {
                try
                {
                    auto const host = target.get();
                    if (auto s = weak.get(); s && !s->m_closing && host && host.IsLoaded()) { s->SaveSelectedProgression(host.XamlRoot()); }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to open the progression prompt.")
            });
            add(res::GetString(SelectedChordIndices().size() > 1 ? L"MenuDeleteChords" : L"MenuDeleteChord"), L"\uE74D", [weak]() { if (auto s = weak.get()) { s->DeleteSelectedHarmony(); } });
        }
        else
        {
            add(res::GetString(L"MenuAddChord"), L"\uE710", [weak, tick]() { if (auto s = weak.get()) { s->AddChordAt(tick); } });
        }

        add(res::GetString(L"MenuAddKey"), L"\uE710", [weak, tick]() { if (auto s = weak.get()) { s->AddKeyAt(tick); } });

        if (m_doc.Harmony && !m_doc.Harmony->Keys.empty())
        {
            auto const from = (!hit.KeyBand && hit.Index != SIZE_MAX) ? m_doc.Harmony->Chords[hit.Index].Tick : tick;
            add(res::GetString(L"MenuSuggestChords"), L"\uE82F", [weak, from]() { if (auto s = weak.get()) { s->SuggestChords(from); } });
        }

        if (m_doc.Harmony && !m_doc.Harmony->Chords.empty())
        {
            add(res::GetString(L"MenuCopyChordsToTrack"), L"\uE8C8", [weak]() { if (auto s = weak.get()) { s->CopyChordsToNewTrack(); } });
        }

        // Hidden for people who don't want AI help, in Settings. The same command as the Sequence
        // menu, shown in the window the row is in.
        if (seq::AppSettings::Current().ShowAssistant())
        {
            add(res::GetString(L"MenuAskAssistant"), L"\uE99A", [weak, target = winrt::make_weak(canvas)]()
            {
                try
                {
                    auto const s = weak.get();
                    auto const host = target.get();

                    if (s && host && !s->m_closing)
                    {
                        s->InvokeApplicationCommandInContext(L"harmony.askAssistant", commandkit::Source::Menu,
                            s->ReadApplicationCommandContext(host.XamlRoot()));
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to ask an AI assistant from the Key and chords row.")
            });
        }

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        controls::ToggleMenuFlyoutItem numerals{};
        numerals.Text(res::GetString(L"MenuRomanNumerals"));
        numerals.IsChecked(seq::AppSettings::Current().ShowRomanNumerals());
        numerals.Click([weak](foundation::IInspectable const& sender, auto&&)
        {
            if (auto s = weak.get())
            {
                s->InvokeApplicationCommand(L"harmony.romanNumerals", commandkit::Source::Menu,
                    { .On = sender.as<controls::ToggleMenuFlyoutItem>().IsChecked() });
            }
        });
        menu.Items().Append(numerals);

        controls::ToggleMenuFlyoutItem play{};
        play.Text(res::GetString(L"MenuPlayChords"));
        play.IsChecked(seq::AppSettings::Current().PlayChords());
        controls::ToolTipService::SetToolTip(play, winrt::box_value(res::GetString(L"MenuPlayChordsHelp")));
        play.Click([weak](foundation::IInspectable const& sender, auto&&)
        {
            if (auto s = weak.get())
            {
                seq::AppSettings::Current().PlayChords(sender.as<controls::ToggleMenuFlyoutItem>().IsChecked());
                s->Publish();
            }
        });
        menu.Items().Append(play);

        add(res::GetString(L"MenuHideKeyAndChords"), L"\uED1A", [weak]()
        {
            try
            {
                // The same command as Sequence > Key and chords, so hiding keeps the row's keys and chords.
                if (auto s = weak.get()) { s->InvokeApplicationCommand(L"harmony.keyAndChords", commandkit::Source::Menu, { .On = false }); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to hide the Key and chords row from its menu.")
        });
        menu.Items().Append(controls::MenuFlyoutSeparator{});

        InvalidateArrange();
    }
}
