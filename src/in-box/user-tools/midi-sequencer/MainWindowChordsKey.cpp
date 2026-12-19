// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Key window (chord-editor-proposal.md, section 6): the wheel in Keys mode, the keys a song
// usually moves to, the scale, Transpose chords, and Find key, for the key change selected on the
// row or the one at the Chords window's chord. It replaces the key pop-up the row used to open. Its
// frame is made in MainWindowChords.cpp, with the Chords window's.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "MainWindowChordsParts.h"
#include "ChordPictures.h"

#include "HarmonyFollow.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace chordsparts;

    namespace
    {
        // The nearby keys' pads: two across, each with a staff about 98 by 60.
        constexpr double NearbyPadWidth = 150.0;
        constexpr double NearbyPadGap = 8.0;
        constexpr double NearbyStaffHeight = 60.0;

        constexpr wchar_t const* ScaleKeys[]{
            L"ScaleMajor", L"ScaleMinor", L"ScaleDorian", L"ScalePhrygian", L"ScaleLydian", L"ScaleMixolydian",
            L"ScaleHarmonicMinor", L"ScaleMajorPentatonic", L"ScaleMinorPentatonic", L"ScaleBlues", L"ScaleChromatic",
        };
    }

    xaml::FrameworkElement MainWindow::BuildChordsKeyView()
    {
        auto const pane = m_keyPane;
        auto const& palette = m_palette;
        auto const target = pane->Target;

        if (!m_doc.Harmony || target.Index >= m_doc.Harmony->Keys.size())
        {
            return controls::Grid{};
        }

        auto const key = m_doc.Harmony->Keys[target.Index];
        auto const smallButton = ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>();
        auto const smallToggle = ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallToggleStyle")).as<xaml::Style>();

        if (pane->FoundFor != key.Tick)
        {
            pane->Found.reset();
            pane->FoundFor = key.Tick;
        }

        auto const remember = [&pane](std::wstring const& id, controls::Control const& control)
        {
            automation::AutomationProperties::SetAutomationId(control, winrt::hstring{ id });
            pane->Focusable.emplace_back(id, winrt::make_weak(control));
        };

        auto const useKey = [this](uint8_t root, seq::ScaleKind scale)
        {
            return ChordsHandler([root, scale](MainWindow& window) { window.UseKeyFromPane(root, scale); }, ChordsPaneKind::Key);
        };

        controls::StackPanel view{};
        view.Spacing(10);

        // ---- the wheel, and the keys a song usually moves to ----
        {
            controls::Grid row{};
            row.ColumnSpacing(16);
            AddColumn(row, 0);
            AddColumn(row, 0);
            AddColumn(row, -1);

            midiapp::ChordWheelColors colors{};
            colors.Brush = [weak = get_weak()](wchar_t const* brushKey) -> media::Brush
            {
                auto const window = weak.get();
                return window ? window->ChordsBrush(brushKey) : media::Brush{ nullptr };
            };
            colors.Functions = { FunctionColor(midiapp::ChordFunction::Tonic, palette.Light), FunctionColor(midiapp::ChordFunction::Predominant, palette.Light),
                FunctionColor(midiapp::ChordFunction::Dominant, palette.Light) };
            colors.Star = palette.Caution;
            colors.Playing = palette.Play;

            pane->KeyWheel = midiapp::ChordWheel::Create(res::GetString(L"ChordsKeyWheelName"), colors, midiapp::ChordWheelMode::Keys, 250);
            pane->KeyWheel->Select(seq::MusicKeyOf(key));
            pane->KeyWheel->KeyChosen = [weak = get_weak(), generation = pane->Generation](midiapp::MusicKey const& chosen)
            {
                try
                {
                    auto const window = weak.get();

                    if (window && window->m_keyPane && window->m_keyPane->Generation == generation)
                    {
                        window->UseKeyFromPane(chosen.Root, chosen.Scale);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to use the key picked on the wheel.")
            };

            if (auto const wheel = pane->KeyWheel->Root().try_as<controls::Control>())
            {
                remember(L"ChordsKeyWheel", wheel);
            }

            // The wheel grows with the window (FitChordsWheel), starting at the size it had last.
            auto const wheelSize = pane->WheelRoom > 0 ? pane->WheelRoom : ChordsWheelSmallest;
            controls::Viewbox wheelHost{};
            wheelHost.Stretch(media::Stretch::Uniform);
            wheelHost.Width(wheelSize);
            wheelHost.Height(wheelSize);
            wheelHost.VerticalAlignment(xaml::VerticalAlignment::Top);
            wheelHost.Child(pane->KeyWheel->Root());
            wheelHost.SizeChanged([handler = ChordsHandler([](MainWindow& window) { window.FitChordsWheel(ChordsPaneKind::Key); }, ChordsPaneKind::Key)](auto&&, auto&&) { handler(); });
            pane->WheelHost = wheelHost;
            Place(row, wheelHost, 0, 0);

            // The keys a song usually moves to, as pads, each with its key signature on a staff, so
            // how many sharps or flats change shows at a glance.
            controls::StackPanel nearby{};
            nearby.Spacing(6);
            nearby.VerticalAlignment(xaml::VerticalAlignment::Center);
            nearby.Children().Append(SectionHead(palette, res::GetString(L"ChordsNearbyKeys")));

            controls::Grid pads{};
            pads.ColumnSpacing(NearbyPadGap);
            pads.RowSpacing(NearbyPadGap);
            pads.TabFocusNavigation(input::KeyboardNavigationMode::Once);
            pads.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
            automation::AutomationProperties::SetName(pads, res::GetString(L"ChordsNearbyKeys"));
            AddColumn(pads, NearbyPadWidth);
            AddColumn(pads, NearbyPadWidth);
            AddRow(pads, 0);
            AddRow(pads, 0);

            auto const theory = seq::AppSettings::Current().ChordTheoryTerms();
            auto const keys = seq::NearbyKeysOf(key);
            auto const major = [](seq::KeyChange const& nearbyKey) { return nearbyKey.Scale == seq::ScaleKind::Major; };

            // In plain words the relative key is "the same notes" only when it is: a mode's
            // relative major or minor has a note or two of its own.
            auto const sameNotes = midiapp::ScalePitchClasses(seq::MusicKeyOf(key)) == midiapp::ScalePitchClasses(seq::MusicKeyOf(keys.Relative));

            struct NearbyPad
            {
                wchar_t const* Relation{};
                wchar_t const* Help{};
                seq::KeyChange Key{};
            };

            NearbyPad const choices[]{
                { theory ? (major(keys.Relative) ? L"ChordsNearbyRelativeMajor" : L"ChordsNearbyRelativeMinor") :
                    (sameNotes ? L"ChordsNearbySameNotes" : L"ChordsNearbyRelated"), L"ChordsNearbyRelativeHelp", keys.Relative },
                { theory ? (major(keys.Parallel) ? L"ChordsNearbyParallelMajor" : L"ChordsNearbyParallelMinor") : L"ChordsNearbySameHome",
                    L"ChordsNearbyParallelHelp", keys.Parallel },
                { theory ? L"ChordsNearbyFifthUp" : L"ChordsNearbyBrighter", L"ChordsNearbyFifthUpHelp", keys.FifthUp },
                { theory ? L"ChordsNearbyFifthDown" : L"ChordsNearbyDarker", L"ChordsNearbyFifthDownHelp", keys.FifthDown },
            };

            std::wstring const keyName{ KeyDisplayName(key) };

            for (size_t i = 0; i < std::size(choices); ++i)
            {
                auto const& choice = choices[i];
                auto const relation = res::GetString(choice.Relation);
                auto const nearbyName = KeyDisplayName(choice.Key);
                auto const nearbyKey = seq::MusicKeyOf(choice.Key);
                auto const signature = KeySignatureWords(nearbyKey);

                // Like the chord pads: the face fills the button, so the button's own pointer-over
                // look still shows around it.
                controls::Button pad{};
                pad.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                pad.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
                pad.Padding(xaml::Thickness{ 8, 6, 8, 8 });
                pad.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));

                controls::StackPanel face{};
                face.Spacing(2);

                auto const centered = [](controls::TextBlock const& text)
                {
                    text.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    text.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                    return text;
                };

                controls::TextBlock relationText{};
                relationText.Text(relation);
                relationText.FontSize(11);
                relationText.Foreground(media::SolidColorBrush{ palette.Text3 });
                face.Children().Append(centered(relationText));

                controls::Viewbox staff{};
                staff.Height(NearbyStaffHeight);
                staff.Margin(xaml::Thickness{ 0, 2, 0, 2 });
                staff.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                staff.Child(midiapp::MakeKeySignatureStaff(midiapp::KeySignatureAccidentals(nearbyKey).value_or(0), signature, colors.Brush));
                face.Children().Append(staff);

                controls::TextBlock nameText{};
                nameText.Text(nearbyName);
                nameText.FontSize(15);
                nameText.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
                face.Children().Append(centered(nameText));

                controls::TextBlock signatureText{};
                signatureText.Text(signature);
                signatureText.FontSize(11);
                signatureText.Foreground(media::SolidColorBrush{ palette.Text3 });
                face.Children().Append(centered(signatureText));
                pad.Content(face);

                auto const help = res::FormatString(choice.Help, std::wstring{ nearbyName }, keyName);
                automation::AutomationProperties::SetName(pad, res::FormatString(L"ChordsNearbyPadNameFormat",
                    std::wstring{ relation }, std::wstring{ nearbyName }, std::wstring{ signature }));
                automation::AutomationProperties::SetHelpText(pad, help);
                automation::AutomationProperties::SetPositionInSet(pad, static_cast<int32_t>(i) + 1);
                automation::AutomationProperties::SetSizeOfSet(pad, static_cast<int32_t>(std::size(choices)));
                controls::ToolTipService::SetToolTip(pad, winrt::box_value(help));
                remember(std::format(L"ChordsNearbyPad{}", i + 1), pad);
                pad.Click([handler = useKey(choice.Key.Root, choice.Key.Scale)](auto&&, auto&&) { handler(); });

                controls::Grid::SetRow(pad, static_cast<int32_t>(i / 2));
                controls::Grid::SetColumn(pad, static_cast<int32_t>(i % 2));
                pads.Children().Append(pad);
            }

            nearby.Children().Append(pads);

            auto hint = Hint(palette, res::GetString(L"ChordsNearbyKeysHint"));
            hint.MaxWidth(NearbyPadWidth * 2 + NearbyPadGap);
            nearby.Children().Append(hint);

            pane->WheelSide = nearby;
            Place(row, nearby, 0, 1);
            view.Children().Append(Box(palette, row));
        }

        // ---- the scale, and whether the chords move with the key ----
        {
            controls::StackPanel box{};
            box.Spacing(6);
            box.Children().Append(SectionHead(palette, res::GetString(L"ChordsScaleCaption")));

            controls::Grid grid{};
            grid.ColumnSpacing(4);
            grid.RowSpacing(4);
            grid.TabFocusNavigation(input::KeyboardNavigationMode::Once);
            grid.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
            automation::AutomationProperties::SetName(grid, res::GetString(L"ChordsScaleCaption"));
            EvenColumns(grid, 4);

            for (size_t i = 0; i < std::size(ScaleKeys); ++i)
            {
                if (i % 4 == 0)
                {
                    AddRow(grid, 0);
                }

                auto const scale = static_cast<seq::ScaleKind>(i);
                auto const selected = key.Scale == scale;
                auto const text = res::GetString(ScaleKeys[i]);

                primitives::ToggleButton chip{};
                chip.Style(smallToggle);
                chip.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                chip.Content(winrt::box_value(text));
                chip.IsChecked(selected);
                automation::AutomationProperties::SetName(chip, text);
                remember(std::format(L"ChordsScale{}", i), chip);
                chip.Click([selected, handler = useKey(key.Root, scale)](foundation::IInspectable const& sender, auto&&)
                {
                    sender.as<primitives::ToggleButton>().IsChecked(selected);
                    handler();
                });

                controls::Grid::SetRow(chip, static_cast<int32_t>(i / 4));
                controls::Grid::SetColumn(chip, static_cast<int32_t>(i % 4));
                grid.Children().Append(chip);
            }

            box.Children().Append(grid);

            // Transpose chords: off, a new key only changes what the generators and the pads use.
            controls::Grid transpose{};
            transpose.ColumnSpacing(10);
            transpose.Margin(xaml::Thickness{ 0, 4, 0, 0 });
            AddColumn(transpose, 0);
            AddColumn(transpose, -1);

            controls::ToggleSwitch toggle{};
            toggle.MinWidth(0);
            toggle.OnContent(winrt::box_value(res::GetString(L"KeyPickerTranspose")));
            toggle.OffContent(winrt::box_value(res::GetString(L"KeyPickerTranspose")));
            toggle.IsOn(pane->TransposeChords);
            toggle.VerticalAlignment(xaml::VerticalAlignment::Center);
            automation::AutomationProperties::SetName(toggle, res::GetString(L"KeyPickerTranspose"));
            remember(L"ChordsTranspose", toggle);

            auto const span = seq::KeySpanOf(*m_doc.Harmony, m_doc.Meter, target.Index);
            auto const hintText = span.Chords == 0 ? res::GetString(L"ChordsTransposeHintNone") :
                res::FormatCount(L"ChordsTransposeHintOne", L"ChordsTransposeHintFormat", static_cast<uint32_t>(span.Chords));
            automation::AutomationProperties::SetHelpText(toggle, hintText);
            toggle.Toggled([weak = get_weak(), generation = pane->Generation](foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    auto const window = weak.get();

                    if (window && window->m_keyPane && window->m_keyPane->Generation == generation)
                    {
                        window->m_keyPane->TransposeChords = sender.as<controls::ToggleSwitch>().IsOn();
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change Transpose chords.")
            });
            Place(transpose, toggle, 0, 0);

            auto hint = Hint(palette, hintText);
            hint.VerticalAlignment(xaml::VerticalAlignment::Center);
            Place(transpose, hint, 0, 1);
            box.Children().Append(transpose);
            view.Children().Append(Box(palette, box));
        }

        // ---- Find key: the likeliest keys for the song's notes, changing nothing until one is picked ----
        {
            controls::StackPanel box{};
            box.Spacing(6);

            controls::Grid head{};
            AddColumn(head, -1);
            AddColumn(head, 0);
            Place(head, SectionHead(palette, res::GetString(L"MenuFindKey")), 0, 0);

            controls::Button find{};
            find.Style(smallButton);
            find.Content(GlyphAndText(L"\uE721", res::GetString(L"ChordsFindKeyButton")));
            automation::AutomationProperties::SetName(find, res::GetString(L"ChordsFindKeyButton"));
            automation::AutomationProperties::SetHelpText(find, res::GetString(L"ChordsFindKeyHelp"));
            remember(L"ChordsFindKey", find);
            find.Click([handler = ChordsHandler([](MainWindow& window) { window.FindKeysForChordsPane(); }, ChordsPaneKind::Key)](auto&&, auto&&) { handler(); });
            Place(head, find, 0, 1);
            box.Children().Append(head);
            box.Children().Append(Hint(palette, res::GetString(L"ChordsFindKeyHelp")));

            pane->FoundKeys = controls::StackPanel{};
            pane->FoundKeys.Orientation(controls::Orientation::Horizontal);
            pane->FoundKeys.Spacing(6);
            box.Children().Append(pane->FoundKeys);
            view.Children().Append(Box(palette, box));
        }

        if (pane->Found)
        {
            FindKeysForChordsPane();
        }

        return view;
    }

    // Shows what Find key found: worked out when the button's clicked, and shown again from the
    // saved list each time the view is built, until another key change is shown.
    void MainWindow::FindKeysForChordsPane() noexcept
    {
        try
        {
            auto const pane = m_keyPane;

            if (!pane || !pane->FoundKeys || !m_doc.Harmony)
            {
                return;
            }

            auto const fresh = !pane->Found.has_value();

            if (fresh)
            {
                std::vector<seq::KeyChange> keys{};

                for (auto const& candidate : seq::FindKeys(seq::NotesForFindKey(m_doc), 3))
                {
                    keys.push_back(candidate.Key);
                }

                pane->Found = std::move(keys);
            }

            pane->FoundKeys.Children().Clear();
            auto const smallButton = ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>();
            auto const& found = *pane->Found;

            if (found.empty())
            {
                pane->FoundKeys.Children().Append(Hint(m_palette, res::GetString(L"ChordsFindKeyNone")));
            }

            for (size_t i = 0; i < found.size(); ++i)
            {
                auto const& key = found[i];
                auto const name = std::wstring{ KeyDisplayName(key) };
                auto const text = i == 0 ? res::FormatString(L"MenuFindKeyLikeliestFormat", name) : winrt::hstring{ name };

                controls::Button button{};
                button.Style(smallButton);
                button.Content(winrt::box_value(text));
                automation::AutomationProperties::SetName(button, text);
                automation::AutomationProperties::SetAutomationId(button, winrt::hstring{ std::format(L"ChordsFoundKey{}", i) });
                pane->Focusable.emplace_back(std::format(L"ChordsFoundKey{}", i), winrt::make_weak(button.as<controls::Control>()));
                button.Click([handler = ChordsHandler([root = key.Root, scale = key.Scale](MainWindow& window) { window.UseKeyFromPane(root, scale); }, ChordsPaneKind::Key)](auto&&, auto&&) { handler(); });
                pane->FoundKeys.Children().Append(button);
            }

            if (fresh)
            {
                Announce(pane->Root, found.empty() ? res::GetString(L"ChordsFindKeyNone") :
                    res::FormatString(L"ChordsFindKeyFoundFormat", std::wstring{ KeyDisplayName(found.front()) }));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find the key in the Chords window.")
    }

    // The key change shown, with another root or scale. With Transpose chords on, the chords up to
    // the next key change move with the root, the nearer way round, as the key pop-up did.
    _Use_decl_annotations_
    void MainWindow::UseKeyFromPane(uint8_t root, seq::ScaleKind scale) noexcept
    {
        try
        {
            auto const pane = m_keyPane;
            auto const target = KeyPaneTarget();

            if (!pane || !m_doc.Harmony || target.Shows != seq::ChordsShows::Key || target.Index >= m_doc.Harmony->Keys.size())
            {
                return;
            }

            auto const& current = m_doc.Harmony->Keys[target.Index];

            if (current.Root == root % 12 && current.Scale == scale)
            {
                return;
            }

            auto const tick = current.Tick;
            auto const newRoot = static_cast<uint8_t>(root % 12);
            auto const moveChords = pane->TransposeChords;

            EditHarmony(res::GetString(L"UndoEditKey"), [tick, newRoot, scale, moveChords](seq::HarmonyTrack& harmony)
            {
                for (size_t i = 0; i < harmony.Keys.size(); ++i)
                {
                    auto& key = harmony.Keys[i];

                    if (key.Tick != tick)
                    {
                        continue;
                    }

                    if (moveChords && key.Root != newRoot)
                    {
                        auto const until = i + 1 < harmony.Keys.size() ? harmony.Keys[i + 1].Tick : INT64_MAX;
                        auto semitones = static_cast<int>(newRoot) - static_cast<int>(key.Root);

                        if (semitones > 6) { semitones -= 12; }
                        if (semitones < -6) { semitones += 12; }

                        seq::TransposeChords(harmony, tick, until, semitones);
                    }

                    key.Root = newRoot;
                    key.Scale = scale;
                    break;
                }
            });

            Announce(pane->Root, KeyDisplayName(seq::KeyChange{ .Tick = tick, .Root = newRoot, .Scale = scale }));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the key from the Chords window.")
    }

    // With no key change on the row: what a key is for, and a button that adds one at the start.
    xaml::FrameworkElement MainWindow::BuildNoKeyView()
    {
        controls::StackPanel box{};
        box.Spacing(8);
        box.Children().Append(SectionHead(m_palette, res::GetString(L"KeyNoKeyCaption")));
        box.Children().Append(Hint(m_palette, res::GetString(L"KeyNoKeyHelp")));

        controls::Button add{};
        add.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>());
        add.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        add.Content(GlyphAndText(L"\uE710", res::GetString(L"MenuAddKey")));
        automation::AutomationProperties::SetName(add, res::GetString(L"MenuAddKey"));
        automation::AutomationProperties::SetAutomationId(add, L"KeyAddKey");
        m_keyPane->Focusable.emplace_back(L"KeyAddKey", winrt::make_weak(add.as<controls::Control>()));
        add.Click([handler = ChordsHandler([](MainWindow& window) { window.AddKeyAt(0); }, ChordsPaneKind::Key)](auto&&, auto&&) { handler(); });
        box.Children().Append(add);

        return Box(m_palette, box);
    }

    // The key change before or after the one shown, selected on the row so the row and the window
    // agree. With no key change shown, nothing.
    _Use_decl_annotations_
    void MainWindow::StepKeyPane(bool forward) noexcept
    {
        try
        {
            auto const target = KeyPaneTarget();

            if (!m_doc.Harmony || target.Shows != seq::ChordsShows::Key)
            {
                return;
            }

            auto const& keys = m_doc.Harmony->Keys;
            auto const next = forward ? target.Index + 1 : (target.Index > 0 ? target.Index - 1 : SIZE_MAX);

            if (next >= keys.size())
            {
                return;
            }

            ClearChordSelection();
            m_selectedKey = next;
            m_harmonyRowActive = true;
            ScrollToTick(keys[next].Tick);
            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to go to another key change from the Key window.")
    }

    void MainWindow::DeleteKeyFromPane() noexcept
    {
        try
        {
            auto const target = KeyPaneTarget();

            if (!m_doc.Harmony || target.Shows != seq::ChordsShows::Key)
            {
                return;
            }

            auto const tick = m_doc.Harmony->Keys[target.Index].Tick;

            if (m_selectedKey == target.Index)
            {
                m_selectedKey = SIZE_MAX;
            }

            EditHarmony(res::GetString(L"UndoDeleteKey"), [tick](seq::HarmonyTrack& harmony)
            {
                std::erase_if(harmony.Keys, [tick](seq::KeyChange const& key) { return key.Tick == tick; });
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete the key change from the Key window.")
    }
}
