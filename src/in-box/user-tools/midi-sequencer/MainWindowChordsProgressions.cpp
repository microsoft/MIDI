// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Chords window's Progressions view (chord-editor-proposal.md, section 5): which progression
// the chords so far are the start of, and its next chord; the 12 progressions the app knows,
// each drawn in the song's key as a row of blocks in the functions' colors; and Fill and Suggest.
// Pointing at a card plays it, and clicking one picks it for Fill.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "MainWindowChordsParts.h"

#include "ChordWords.h"
#include "Harmony.h"
#include "HarmonySuggest.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;
namespace documents = ::winrt::Microsoft::UI::Xaml::Documents;

namespace winrt::midisequencer::implementation
{
    using namespace chordsparts;

    namespace
    {
        // What What fits reads: enough for the longest progression, the 12-bar blues.
        constexpr size_t SoFarCount = 12;

        constexpr double BlockHeight = 30.0;
        constexpr double CardGap = 8.0;

        // In ProgressionRate order.
        constexpr wchar_t const* RateNameKeys[]{ L"ProgressionRateTwoPerBar", L"ProgressionRateOnePerBar", L"ProgressionRateOnePerTwoBars" };

        // The filters, All first.
        struct ProgressionFilterChoice
        {
            std::optional<midiapp::ProgressionGroup> Group{};
            wchar_t const* Id{};
            bool SavedOnly{};
        };

        constexpr ProgressionFilterChoice FilterChoices[]{
            { std::nullopt, L"All" },
            { midiapp::ProgressionGroup::Pop, L"Pop" },
            { midiapp::ProgressionGroup::Jazz, L"Jazz" },
            { midiapp::ProgressionGroup::Blues, L"Blues" },
            { midiapp::ProgressionGroup::Minor, L"Minor" },
            { midiapp::ProgressionGroup::Classical, L"Classical" },
            { std::nullopt, L"Saved", true },
        };

        seq::ChordEvent EventOf(_In_ midiapp::ChordSymbol const& chord)
        {
            seq::ChordEvent event{};
            event.Root = chord.Root;
            event.Type = chord.Type;
            event.Bass = chord.Bass;
            return event;
        }

        // A format string's text with its {0}, {1} and so on filled in, the values in bold, as runs
        // added to a text block.
        void AddFormatted(
            _In_ controls::TextBlock const& block,
            _In_ std::wstring_view format,
            _In_ std::vector<std::wstring> const& values,
            _In_ seq::Color strong)
        {
            auto const add = [&block](std::wstring_view text, std::optional<seq::Color> bold)
            {
                if (text.empty())
                {
                    return;
                }

                documents::Run run{};
                run.Text(winrt::hstring{ text });

                if (bold)
                {
                    run.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
                    run.Foreground(media::SolidColorBrush{ *bold });
                }

                block.Inlines().Append(run);
            };

            size_t at{ 0 };

            while (at < format.size())
            {
                auto const open = format.find(L'{', at);
                auto const close = open == std::wstring_view::npos ? open : format.find(L'}', open);

                if (close == std::wstring_view::npos)
                {
                    add(format.substr(at), std::nullopt);
                    break;
                }

                auto const number = format.substr(open + 1, close - open - 1);
                auto const isIndex = !number.empty() && number.size() <= 2 &&
                    std::all_of(number.begin(), number.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
                auto const index = isIndex ? static_cast<size_t>(std::stoul(std::wstring{ number })) : SIZE_MAX;

                if (index >= values.size())
                {
                    add(format.substr(at, close + 1 - at), std::nullopt);
                }
                else
                {
                    add(format.substr(at, open - at), std::nullopt);
                    add(values[index], strong);
                }

                at = close + 1;
            }
        }
    }

    std::vector<seq::ChordEvent> MainWindow::ChordsSoFar() const
    {
        if (!m_doc.Harmony)
        {
            return {};
        }

        auto const& chords = m_doc.Harmony->Chords;
        auto const target = ChordsPaneTarget();
        size_t end{ 0 };

        if (target.Shows == seq::ChordsShows::Chord && target.Index < chords.size())
        {
            end = target.Index + 1;
        }
        else if (target.Shows == seq::ChordsShows::NoChord)
        {
            auto const place = ChordsPanePlace();

            while (end < chords.size() && chords[end].Tick < place)
            {
                ++end;
            }
        }

        auto const start = end > SoFarCount ? end - SoFarCount : 0;
        return { chords.begin() + static_cast<ptrdiff_t>(start), chords.begin() + static_cast<ptrdiff_t>(end) };
    }

    _Use_decl_annotations_
    void MainWindow::SaveSelectedProgression(xaml::XamlRoot const& root) noexcept
    {
        try
        {
            auto const selected = SelectedChordIndices();
            if (selected.empty() || !m_doc.Harmony) { return; }
            if (selected.size() > seq::MaximumProgressionSteps)
            {
                ShowMessage(res::FormatString(L"ProgressionTooLong", seq::MaximumProgressionSteps));
                return;
            }
            auto const& chords = m_doc.Harmony->Chords;
            auto const key = seq::KeyAt(*m_doc.Harmony, chords[selected.front()].Tick);
            if (!key)
            {
                ShowMessage(res::GetString(L"SuggestNeedsKeyMessage"));
                return;
            }

            std::vector<midiapp::ChordSymbol> degrees;
            for (auto const index : selected) { degrees.push_back(seq::ProgressionDegree(chords[index], *key)); }
            ShowTextPromptInRoot(root, res::GetString(L"ProgressionNamePrompt"), {},
                [weak = get_weak(), degrees = std::move(degrees)](std::wstring const& name)
            {
                auto const window = weak.get();
                if (!window || window->m_closing) { return; }
                if (!seq::ValidProgressionName(name))
                {
                    window->ShowMessage(res::FormatString(L"ProgressionNameInvalid", seq::MaximumProgressionName));
                    return;
                }
                auto const& settings = seq::AppSettings::Current();
                auto saved = seq::ReadSavedProgressions(settings.SavedProgressions());
                if (!saved)
                {
                    window->ShowMessage(res::GetString(L"ProgressionsUnreadable"));
                    return;
                }
                if (seq::HasProgressionName(*saved, name))
                {
                    window->ShowMessage(res::GetString(L"ProgressionNameTaken"));
                    return;
                }
                if (saved->size() >= seq::MaximumSavedProgressions)
                {
                    window->ShowMessage(res::FormatString(L"ProgressionsFull", seq::MaximumSavedProgressions));
                    return;
                }
                saved->push_back({ name, degrees });
                if (!settings.SaveProgressions(seq::SavedProgressionsText(*saved)))
                {
                    window->ShowMessage(res::GetString(L"ProgressionsWriteFailed"));
                    return;
                }
                window->m_lastProgression = midiapp::ProgressionCount + saved->size() - 1;
                if (window->m_chords) { window->m_chords->ProgressionFilter = std::size(FilterChoices) - 1; }
                window->QueueChordsPaneUpdate(true);
                window->ShowMessage(res::FormatString(L"ProgressionSavedFormat", name));
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the selected chords as a progression.")
    }

    xaml::FrameworkElement MainWindow::BuildChordsProgressions()
    {
        auto const pane = m_chords;
        auto const& palette = m_palette;
        auto const key = ChordsPaneKey();

        if (!key || !ChordsPaneChord() || !m_doc.Harmony)
        {
            controls::StackPanel none{};
            none.Children().Append(Hint(palette, res::GetString(L"ChordsProgressionsNoKey")));
            return none;
        }

        auto const songKey = *key;
        auto const musicKey = seq::MusicKeyOf(songKey);
        auto const highContrast = winrt::Windows::UI::ViewManagement::AccessibilitySettings{}.HighContrast();
        auto const nameOf = [songKey](midiapp::ChordSymbol const& chord) { return seq::ChordName(EventOf(chord), &songKey); };
        auto const numeralOf = [songKey](midiapp::ChordSymbol const& chord) { return seq::RomanNumeral(EventOf(chord), songKey); };

        auto const remember = [&pane](std::wstring const& id, controls::Control const& control)
        {
            automation::AutomationProperties::SetAutomationId(control, winrt::hstring{ id });
            pane->Focusable.emplace_back(id, winrt::make_weak(control));
        };

        // Where Fill and Suggest start: the chord being edited, or where a pick would add one.
        auto const target = ChordsPaneTarget();
        auto const& chords = m_doc.Harmony->Chords;
        auto const from = target.Shows == seq::ChordsShows::Chord && target.Index < chords.size() ? chords[target.Index].Tick : ChordsPanePlace();

        // A progression's chords as the song's chords, one a beat from where Fill would put them,
        // so they play at the tempo there.
        auto const playable = [from](std::vector<midiapp::ChordSuggestion> const& progression)
        {
            std::vector<seq::ChordEvent> steps{};

            for (auto const& step : progression)
            {
                auto event = EventOf(step.Chord);
                event.Tick = from;
                steps.push_back(event);
            }

            return steps;
        };

        controls::StackPanel view{};
        view.Spacing(10);

        // ---- What fits ----
        {
            std::vector<midiapp::ChordSymbol> soFar{};

            for (auto const& chord : ChordsSoFar())
            {
                soFar.push_back(seq::ChordSymbolOf(chord));
            }

            auto const fits = midiapp::ProgressionsThatFit(soFar, musicKey);

            if (!fits.empty() && fits.front().Matched <= soFar.size())
            {
                auto const& fit = fits.front();
                std::wstring matched{};

                for (auto i = soFar.size() - fit.Matched; i < soFar.size(); ++i)
                {
                    if (!matched.empty())
                    {
                        matched += L" \u2013 ";
                    }

                    matched += nameOf(soFar[i]);
                }

                auto const title = std::wstring{ res::GetString(midiapp::ProgressionNameKey(fit.Id)) };
                auto const next = nameOf(fit.Next.Chord);

                controls::Grid banner{};
                banner.ColumnSpacing(10);
                banner.Padding(xaml::Thickness{ 10, 8, 10, 8 });
                banner.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));
                banner.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
                banner.BorderBrush(media::SolidColorBrush{ seq::WithAlpha(palette.Accent, 0.4) });
                banner.Background(highContrast ? nullptr : media::SolidColorBrush{ seq::WithAlpha(palette.Accent, 0.08) });
                AddColumn(banner, 0);
                AddColumn(banner, -1);
                AddColumn(banner, 0);

                controls::FontIcon bulb{};
                bulb.Glyph(L"\uE82F");
                bulb.FontSize(14);
                bulb.Foreground(media::SolidColorBrush{ palette.Accent });
                bulb.VerticalAlignment(xaml::VerticalAlignment::Center);
                automation::AutomationProperties::SetAccessibilityView(bulb, automation::Peers::AccessibilityView::Raw);
                Place(banner, bulb, 0, 0);

                controls::TextBlock says{};
                says.FontSize(12);
                says.TextWrapping(xaml::TextWrapping::Wrap);
                says.VerticalAlignment(xaml::VerticalAlignment::Center);
                says.Foreground(media::SolidColorBrush{ palette.Text2 });
                AddFormatted(says, res::GetString(L"ChordsFitsFormat"), { matched, title, next }, palette.Text);
                Place(banner, says, 0, 1);

                controls::Button use{};
                use.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>());
                use.VerticalAlignment(xaml::VerticalAlignment::Center);
                use.Content(winrt::box_value(res::FormatString(L"ChordsUseFormat", next)));
                automation::AutomationProperties::SetName(use, res::FormatString(L"ChordsUseFormat", next));
                automation::AutomationProperties::SetHelpText(use, res::GetString(L"ChordsFitsUseHelp"));
                controls::ToolTipService::SetToolTip(use, winrt::box_value(res::GetString(L"ChordsFitsUseHelp")));
                remember(L"ChordsFitsUse", use);
                WireChordHearing(use, [chord = fit.Next.Chord]() -> std::optional<seq::ChordEvent> { return EventOf(chord); });
                use.Click([handler = ChordsHandler([chord = fit.Next.Chord](MainWindow& window)
                {
                    window.UseNextChordFromPane(EventOf(chord));
                })](auto&&, auto&&) { handler(); });
                Place(banner, use, 0, 2);
                view.Children().Append(banner);
            }
        }

        // ---- the filters ----
        {
            controls::StackPanel filters{};
            filters.Orientation(controls::Orientation::Horizontal);
            filters.Spacing(2);
            filters.TabFocusNavigation(input::KeyboardNavigationMode::Once);
            filters.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
            automation::AutomationProperties::SetName(filters, res::GetString(L"ProgressionGroupsName"));

            auto const segment = ResourceRoot().Resources().Lookup(winrt::box_value(L"SegmentStyle")).as<xaml::Style>();
            auto const group = winrt::hstring{ std::format(L"chords-progressions-{}", pane->Generation) };

            for (size_t i = 0; i < std::size(FilterChoices); ++i)
            {
                auto const& choice = FilterChoices[i];
                auto const name = res::GetString(choice.Group ? midiapp::ProgressionGroupKey(*choice.Group) :
                    std::wstring_view{ choice.SavedOnly ? L"ProgressionGroupSaved" : L"ProgressionGroupAll" });

                controls::RadioButton filter{};
                filter.Style(segment);
                filter.GroupName(group);
                filter.Content(winrt::box_value(name));
                filter.IsChecked(pane->ProgressionFilter == i);
                automation::AutomationProperties::SetName(filter, name);
                remember(std::format(L"ChordsProgressionFilter{}", choice.Id), filter);

                // The view is built again on a later turn, not inside the button's own event.
                filter.Checked([handler = ChordsHandler([wanted = i](MainWindow& window)
                {
                    if (window.m_chords->ProgressionFilter != wanted)
                    {
                        window.m_chords->ProgressionFilter = wanted;
                        window.QueueChordsPaneUpdate(true);
                    }
                })](auto&&, auto&&) { handler(); });
                filters.Children().Append(filter);
            }

            view.Children().Append(filters);
        }

        // ---- the cards ----
        auto const selectedSteps = std::make_shared<std::vector<midiapp::ChordSuggestion>>();
        {
            auto const& filter = FilterChoices[pane->ProgressionFilter];
            auto const saved = seq::ReadSavedProgressions(seq::AppSettings::Current().SavedProgressions());
            if (!saved) { view.Children().Append(Hint(palette, res::GetString(L"ProgressionsUnreadable"))); }
            auto const count = midiapp::ProgressionCount + (saved ? saved->size() : 0);
            auto const visible = [&](size_t index)
            {
                if (index >= count) { return false; }
                if (index >= midiapp::ProgressionCount) { return !filter.Group; }
                return !filter.SavedOnly && (!filter.Group || midiapp::ProgressionGroupOf(static_cast<midiapp::ProgressionId>(index)) == *filter.Group);
            };
            if (!visible(m_lastProgression)) { m_lastProgression = SIZE_MAX; }

            controls::Grid cards{};
            cards.ColumnSpacing(CardGap);
            cards.RowSpacing(CardGap);
            cards.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
            automation::AutomationProperties::SetName(cards, res::GetString(L"ChordsViewProgressions"));
            EvenColumns(cards, 2);

            // Picking a card changes the edges in place, so the view isn't built again.
            struct PickableCard
            {
                size_t Index{};
                winrt::weak_ref<controls::Button> Card{};
                winrt::weak_ref<controls::Border> Face{};
            };

            auto const pickable = std::make_shared<std::vector<PickableCard>>();
            size_t shown{ 0 };

            for (size_t index = 0; index < count; ++index)
            {
                if (!visible(index)) { continue; }
                auto const custom = index >= midiapp::ProgressionCount ? &saved->at(index - midiapp::ProgressionCount) : nullptr;
                std::vector<midiapp::ChordSuggestion> progression;
                winrt::hstring title;
                bool blues{};
                if (custom)
                {
                    progression = seq::ProgressionChords(*custom, songKey);
                    title = winrt::hstring{ custom->Name };
                }
                else
                {
                    auto const id = static_cast<midiapp::ProgressionId>(index);
                    progression = midiapp::ProgressionChords(id, musicKey);
                    title = res::GetString(midiapp::ProgressionNameKey(id));
                    blues = midiapp::ProgressionGroupOf(id) == midiapp::ProgressionGroup::Blues;
                }
                if (progression.empty()) { continue; }
                if (m_lastProgression == SIZE_MAX) { m_lastProgression = index; }
                if (m_lastProgression == index) { *selectedSteps = progression; }
                std::wstring numerals{};
                std::wstring names{};

                for (auto const& step : progression)
                {
                    if (!numerals.empty())
                    {
                        numerals += blues ? L" " : L"\u2013";
                        names += L", ";
                    }

                    numerals += numeralOf(step.Chord);
                    names += nameOf(step.Chord);
                }

                if (shown % 2 == 0)
                {
                    AddRow(cards, 0);
                }

                auto const row = static_cast<int32_t>(shown / 2);
                auto const column = static_cast<int32_t>(shown % 2);
                ++shown;

                auto const picked = m_lastProgression == index;

                // The card is a button with the play button over its corner, beside it rather
                // than inside it, so each can be pressed on its own.
                controls::Grid cell{};

                controls::Button card{};
                card.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                card.VerticalAlignment(xaml::VerticalAlignment::Stretch);
                card.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
                card.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
                card.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                card.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));

                controls::Border face{};
                face.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(5));
                face.Padding(xaml::Thickness{ 10, 8, 10, 8 });
                face.BorderThickness(xaml::ThicknessHelper::FromUniformLength(picked ? 2 : 1));
                face.BorderBrush(media::SolidColorBrush{ picked ? palette.Accent : palette.StrokeStrong });
                face.Background(media::SolidColorBrush{ seq::WithAlpha(palette.Text, palette.Light ? 0.03 : 0.05) });
                pickable->push_back({ index, winrt::make_weak(card), winrt::make_weak(face) });

                controls::StackPanel inside{};
                inside.Spacing(6);

                // Room on the right for the play button.
                controls::Grid head{};
                head.ColumnSpacing(8);
                head.Margin(xaml::Thickness{ 0, 0, custom ? 62.0 : 30.0, 0 });
                AddColumn(head, 0);
                AddColumn(head, -1);

                controls::TextBlock titleText{};
                titleText.Text(title);
                if (custom)
                {
                    titleText.MaxWidth(148);
                    titleText.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                    controls::ToolTipService::SetToolTip(card, winrt::box_value(res::FormatString(L"ProgressionCardNameFormat", title, numerals, names)));
                }
                titleText.FontSize(12);
                titleText.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
                Place(head, titleText, 0, 0);

                controls::TextBlock numeralText{};
                numeralText.Text(winrt::hstring{ numerals });
                numeralText.FontSize(12);
                numeralText.Foreground(media::SolidColorBrush{ palette.Text3 });
                numeralText.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                Place(head, numeralText, 0, 1);
                inside.Children().Append(head);

                controls::Grid blocks{};
                blocks.ColumnSpacing(3);
                auto const columns = custom ? std::min<size_t>(4, progression.size()) : progression.size();
                EvenColumns(blocks, columns);
                blocks.RowSpacing(3);

                for (size_t i = 0; i < progression.size(); ++i)
                {
                    auto const& step = progression[i];
                    auto const color = FunctionColor(step.Role.Function, palette.Light);

                    controls::Border block{};
                    block.Height(BlockHeight);
                    block.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(3));
                    block.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
                    block.BorderBrush(media::SolidColorBrush{ step.Borrowed ? palette.Caution : (highContrast ? palette.Text3 : seq::WithAlpha(color, 0.3)) });
                    block.Background(highContrast ? nullptr : media::SolidColorBrush{ seq::WithAlpha(color, 0.16) });

                    controls::TextBlock blockName{};
                    blockName.Text(winrt::hstring{ step.Borrowed ? nameOf(step.Chord) + L" " + OutsideStar : nameOf(step.Chord) });
                    blockName.FontSize(11);
                    blockName.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
                    blockName.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    blockName.VerticalAlignment(xaml::VerticalAlignment::Center);
                    blockName.TextTrimming(xaml::TextTrimming::Clip);
                    block.Child(blockName);
                    if (i % columns == 0) { AddRow(blocks, 0); }
                    Place(blocks, block, static_cast<int32_t>(i / columns), static_cast<int32_t>(i % columns));
                }

                inside.Children().Append(blocks);
                face.Child(inside);
                card.Content(face);

                automation::AutomationProperties::SetName(card, res::FormatString(L"ProgressionCardNameFormat", title, numerals, names));
                automation::AutomationProperties::SetHelpText(card, res::GetString(L"ProgressionCardHelp"));
                automation::AutomationProperties::SetItemStatus(card, picked ? res::GetString(L"ProgressionCardPickedStatus") : winrt::hstring{});
                remember(std::format(L"ChordsProgression{}", index), card);

                // Pointing plays it once; leaving stops it.
                card.PointerEntered([handler = ChordsHandler([steps = playable(progression)](MainWindow& window) { window.PointAtProgression(steps); })](auto&&, auto&&) { handler(); });
                card.PointerExited([handler = ChordsHandler([](MainWindow& window) { window.PointAtProgression({}); })](auto&&, auto&&) { handler(); });

                card.Click([handler = ChordsHandler([index, pickable, selectedSteps, progression](MainWindow& window)
                {
                    window.m_lastProgression = index;
                    *selectedSteps = progression;
                    auto const& colors = window.m_palette;

                    for (auto const& each : *pickable)
                    {
                        auto const isPicked = each.Index == index;

                        if (auto const face = each.Face.get())
                        {
                            face.BorderThickness(xaml::ThicknessHelper::FromUniformLength(isPicked ? 2 : 1));
                            face.BorderBrush(media::SolidColorBrush{ isPicked ? colors.Accent : colors.StrokeStrong });
                        }

                        if (auto const button = each.Card.get())
                        {
                            automation::AutomationProperties::SetItemStatus(button, isPicked ? res::GetString(L"ProgressionCardPickedStatus") : winrt::hstring{});
                        }
                    }

                    Announce(window.m_chords->Root, res::GetString(L"ProgressionCardPickedStatus"));
                })](auto&&, auto&&) { handler(); });
                cell.Children().Append(card);

                controls::Button play{};
                play.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>());
                play.Width(28);
                play.Height(24);
                play.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                play.Margin(xaml::Thickness{ 0, 4, 4, 0 });
                play.HorizontalAlignment(xaml::HorizontalAlignment::Right);
                play.VerticalAlignment(xaml::VerticalAlignment::Top);
                play.Background(media::SolidColorBrush{ winrt::Windows::UI::Colors::Transparent() });
                play.BorderThickness(xaml::ThicknessHelper::FromUniformLength(0));

                controls::FontIcon playGlyph{};
                playGlyph.Glyph(L"\uE768");
                playGlyph.FontSize(12);
                playGlyph.Foreground(media::SolidColorBrush{ palette.Text2 });
                play.Content(playGlyph);

                auto const playName = res::FormatString(L"ProgressionCardPlayFormat", title);
                automation::AutomationProperties::SetName(play, playName);
                controls::ToolTipService::SetToolTip(play, winrt::box_value(playName));
                remember(std::format(L"ChordsProgressionPlay{}", index), play);
                play.Click([handler = ChordsHandler([steps = playable(progression)](MainWindow& window) { window.HearProgression(steps); })](auto&&, auto&&) { handler(); });
                cell.Children().Append(play);

                if (custom)
                {
                    controls::Button more{};
                    more.Style(play.Style());
                    more.Width(28);
                    more.Height(24);
                    more.Padding(play.Padding());
                    more.Margin(xaml::Thickness{ 0, 4, 34, 0 });
                    more.HorizontalAlignment(xaml::HorizontalAlignment::Right);
                    more.VerticalAlignment(xaml::VerticalAlignment::Top);
                    controls::FontIcon dots{};
                    dots.Glyph(L"\uE712");
                    dots.FontSize(12);
                    more.Content(dots);
                    auto const options = res::FormatString(L"ProgressionOptionsFormat", title);
                    automation::AutomationProperties::SetName(more, options);
                    controls::ToolTipService::SetToolTip(more, winrt::box_value(options));
                    remember(std::format(L"ChordsProgressionOptions{}", index), more);
                    controls::MenuFlyout menu{};
                    controls::MenuFlyoutItem remove{};
                    remove.Text(res::FormatString(L"ProgressionRemoveFormat", title));
                    remove.Click([handler = ChordsHandler([item = *custom](MainWindow& window)
                    {
                        auto const& settings = seq::AppSettings::Current();
                        auto current = seq::ReadSavedProgressions(settings.SavedProgressions());
                        if (!current || !std::erase(*current, item) || !settings.SaveProgressions(seq::SavedProgressionsText(*current)))
                        {
                            window.ShowMessage(res::GetString(L"ProgressionsWriteFailed"));
                        }
                        window.StopChordsPreview();
                        window.m_lastProgression = SIZE_MAX;
                        window.QueueChordsPaneUpdate(true);
                    })](auto&&, auto&&) { handler(); });
                    menu.Items().Append(remove);
                    more.Flyout(menu);
                    cell.Children().Append(more);
                }
                Place(cards, cell, row, column);
            }

            view.Children().Append(cards);
            if (!shown && saved) { view.Children().Append(Hint(palette, res::GetString(L"ProgressionsEmpty"))); }
        }

        // ---- Fill and Suggest ----
        {
            controls::StackPanel bar{};
            bar.Orientation(controls::Orientation::Horizontal);
            bar.Spacing(8);

            controls::TextBlock fromText{};
            fromText.Text(res::FormatString(L"ChordsFillFromFormat", seq::BarPositionAtTick(m_doc.Meter, std::max<int64_t>(0, from)).Bar));
            fromText.FontSize(12);
            fromText.Foreground(media::SolidColorBrush{ palette.Text2 });
            fromText.VerticalAlignment(xaml::VerticalAlignment::Center);
            bar.Children().Append(fromText);

            controls::ComboBox rate{};
            rate.MinWidth(120);
            rate.VerticalAlignment(xaml::VerticalAlignment::Center);
            automation::AutomationProperties::SetName(rate, res::GetString(L"ChordSuggestRateHeader"));
            controls::ToolTipService::SetToolTip(rate, winrt::box_value(res::GetString(L"ChordSuggestRateHeader")));

            for (auto const nameKey : RateNameKeys)
            {
                midiapp::AppendChoice(rate.Items(), res::GetString(nameKey));
            }

            rate.SelectedIndex(static_cast<int32_t>(std::min(m_lastProgressionRate, std::size(RateNameKeys) - 1)));
            remember(L"ChordsProgressionRate", rate);
            rate.SelectionChanged([weak = get_weak(), rate](auto&&, auto&&)
            {
                try
                {
                    if (auto const window = weak.get(); window && rate.SelectedIndex() >= 0)
                    {
                        window->m_lastProgressionRate = static_cast<size_t>(rate.SelectedIndex());
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the rate of a progression.")
            });
            bar.Children().Append(rate);

            controls::Button fill{};
            fill.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"AccentButtonStyle")).as<xaml::Style>());
            fill.VerticalAlignment(xaml::VerticalAlignment::Center);
            fill.Content(winrt::box_value(res::GetString(L"ChordSuggestFill")));
            automation::AutomationProperties::SetHelpText(fill, res::GetString(L"ChordSuggestFillHelp"));
            controls::ToolTipService::SetToolTip(fill, winrt::box_value(res::GetString(L"ChordSuggestFillHelp")));
            remember(L"ChordsProgressionFill", fill);
            fill.IsEnabled(!selectedSteps->empty());
            fill.Click([handler = ChordsHandler([from, songKey, selectedSteps](MainWindow& window)
            {
                auto const here = window.ChordsPaneChord();
                auto const keyNow = window.ChordsPaneKey();
                if (!here || here->Tick != from || !keyNow || seq::MusicKeyOf(*keyNow) != seq::MusicKeyOf(songKey))
                {
                    window.QueueChordsPaneUpdate(true);
                    window.ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::VersionChanged)));
                    return;
                }
                window.FillProgression(from, *selectedSteps, window.m_lastProgressionRate);
            })](auto&&, auto&&) { handler(); });
            bar.Children().Append(fill);

            controls::Button suggest{};
            suggest.VerticalAlignment(xaml::VerticalAlignment::Center);
            suggest.Content(GlyphAndText(L"\uE82F", res::GetString(L"HarmonySuggest")));
            automation::AutomationProperties::SetName(suggest, res::GetString(L"HarmonySuggest"));
            automation::AutomationProperties::SetHelpText(suggest, res::GetString(L"ChordsSuggestHelp"));
            controls::ToolTipService::SetToolTip(suggest, winrt::box_value(res::GetString(L"ChordsSuggestHelp")));
            remember(L"ChordsProgressionSuggest", suggest);
            suggest.Click([handler = ChordsHandler([from](MainWindow& window) { window.SuggestChords(from); })](auto&&, auto&&) { handler(); });
            bar.Children().Append(suggest);

            view.Children().Append(bar);
        }

        return view;
    }
}
