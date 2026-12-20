// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Circle of fifths page's Progressions (chord-editor-proposal.md, section 10): chord
// progressions songs use again and again, in the key chosen on the wheel, each chord in the color
// of its job. Play goes through one a chord a beat. Copy chords copies it as a line of a chord
// chart, which Windows MIDI Sequencer pastes onto its Key and chords row a chord a bar. The
// progressions are midi-app-shared's ChordSuggest, the same ones the Sequencer's Chords window has.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"
#include "CalcMessages.h"
#include "ChordLook.h"
#include "StringResources.h"

#include <winrt/Windows.UI.ViewManagement.h>

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;
namespace ui = ::midimultitool::ui;
namespace theory = ::midiapp;
namespace automation = ::winrt::Microsoft::UI::Xaml::Automation;
namespace input = ::winrt::Microsoft::UI::Xaml::Input;

namespace winrt::midimultitool::implementation
{
    namespace
    {
        // Each chord's block, and the room the name and numerals get beside them.
        constexpr double BlockWidth = 70.0;
        constexpr double BlockHeight = 42.0;
        constexpr double TitleWidth = 190.0;

        // The Play button sits over the row's right end.
        constexpr double PlayRoom = 44.0;

        // A chord's notes stop a moment before the next chord, so the same note sounds again.
        constexpr uint32_t MaximumNoteGapMilliseconds = 40;

        // Used when the theme has no caution color.
        constexpr winrt::Windows::UI::Color FallbackCaution{ 0xFF, 0x9D, 0x5D, 0x00 };

        struct FilterChoice
        {
            wchar_t const* NameKey{};
            std::optional<theory::ProgressionGroup> Group{};
        };

        constexpr FilterChoice FilterChoices[]{
            { L"ProgressionGroupAll", std::nullopt },
            { L"ProgressionGroupPop", theory::ProgressionGroup::Pop },
            { L"ProgressionGroupJazz", theory::ProgressionGroup::Jazz },
            { L"ProgressionGroupBlues", theory::ProgressionGroup::Blues },
            { L"ProgressionGroupMinor", theory::ProgressionGroup::Minor },
            { L"ProgressionGroupClassical", theory::ProgressionGroup::Classical },
        };

        // A row in the list, so selecting one changes the edges in place and keeps the focus.
        struct ProgressionRow
        {
            theory::ProgressionId Id{};
            winrt::weak_ref<controls::Button> Button{};
            winrt::weak_ref<controls::Border> Face{};
        };

        media::Brush Brush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }

        winrt::Windows::UI::Color ColorOf(_In_ wchar_t const* key, _In_ winrt::Windows::UI::Color fallback)
        {
            if (auto const solid = Brush(key).try_as<media::SolidColorBrush>())
            {
                return solid.Color();
            }

            return fallback;
        }

        winrt::hstring ProgressionTitle(_In_ theory::ProgressionId id)
        {
            return res::GetString(theory::ProgressionNameKey(id));
        }

        void MarkRows(_In_ std::vector<ProgressionRow> const& rows, _In_ theory::ProgressionId selected)
        {
            auto const accent = Brush(L"AccentFillColorDefaultBrush");
            auto const stroke = Brush(L"CardStrokeColorDefaultBrush");
            auto const status = res::GetString(L"ProgressionRowSelectedStatus");

            for (auto const& row : rows)
            {
                auto const on = row.Id == selected;

                // The thicker edge takes its width from the padding, so nothing inside moves.
                if (auto face = row.Face.get())
                {
                    face.BorderThickness(xaml::ThicknessHelper::FromUniformLength(on ? 2 : 1));
                    face.BorderBrush(on ? accent : stroke);
                    face.Padding(on ? xaml::Thickness{ 11, 7, 11, 7 } : xaml::Thickness{ 12, 8, 12, 8 });
                }

                if (auto button = row.Button.get())
                {
                    automation::AutomationProperties::SetItemStatus(button, on ? status : winrt::hstring{});
                }
            }
        }
    }

    ui::Card MainWindow::BuildProgressionsCard()
    {
        auto const page = res::GetString(L"PageFifths");
        auto card = ui::MakeCard(res::GetString(L"ProgressionsTitle"), L"\uEC4F");

        m_progressionsHelp = ui::MakeHelp(winrt::hstring{});
        card.Body.Children().Append(m_progressionsHelp);

        std::vector<winrt::hstring> filters{};

        for (auto const& choice : FilterChoices)
        {
            filters.push_back(res::GetString(choice.NameKey));
        }

        m_progressionFilter = std::make_shared<ui::Segmented>(filters, 0, res::GetString(L"ProgressionGroupsName"));
        m_progressionFilter->Changed([weak = get_weak()](int32_t)
            {
                if (auto s = weak.get())
                {
                    s->UpdateProgressions();
                }
            });
        card.Body.Children().Append(m_progressionFilter->Root());

        m_progressionList = controls::StackPanel{};
        m_progressionList.Spacing(6);
        m_progressionList.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
        automation::AutomationProperties::SetName(m_progressionList, res::GetString(L"ProgressionsListName"));
        card.Body.Children().Append(m_progressionList);

        // Copy chords, with what it's for beside it.
        controls::Grid copyRow{};
        copyRow.ColumnSpacing(12);
        {
            controls::ColumnDefinition button{};
            button.Width(xaml::GridLengthHelper::Auto());
            controls::ColumnDefinition words{};
            words.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
            copyRow.ColumnDefinitions().Append(button);
            copyRow.ColumnDefinitions().Append(words);
        }

        auto const copyHelp = res::GetString(L"ProgressionsCopyHelp");
        m_progressionCopy = ui::MakeSmallButton(res::GetString(L"ProgressionsCopy"), L"\uE8C8", false, false);
        m_progressionCopy.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetHelpText(m_progressionCopy, copyHelp);
        m_progressionCopy.Click([weak = get_weak(), page](auto&&, auto&&)
            {
                if (auto s = weak.get())
                {
                    auto const key = s->m_fifthsKey;
                    auto const id = s->m_progression;
                    s->CopyAnswer(page, res::FormatString(L"ProgressionCopyLabelFormat", ProgressionTitle(id), s->FifthsKeyName(key)),
                        winrt::hstring{ theory::ProgressionText(id, key) });
                }
            });
        copyRow.Children().Append(m_progressionCopy);

        auto help = ui::MakeHelp(copyHelp);
        help.VerticalAlignment(xaml::VerticalAlignment::Center);
        help.Margin(xaml::Thickness{ 0, 0, 0, 0 });
        controls::Grid::SetColumn(help, 1);
        copyRow.Children().Append(help);
        card.Body.Children().Append(copyRow);

        m_progressionMessages = MakeMessagePanel(page, res::GetString(L"ProgressionMessagesName"),
            [weak = get_weak()](::midicalc::MessageFormat format)
            {
                auto s = weak.get();
                return s ? s->ProgressionMessages(s->m_progression, s->m_fifthsKey, format) : std::vector<::midicalc::MidiMessage>{};
            }, true);
        card.Body.Children().Append(m_progressionMessages->Root());

        return card;
    }

    void MainWindow::UpdateProgressions() noexcept
    {
        try
        {
            if (!m_progressionList)
            {
                return;
            }

            auto const key = m_fifthsKey;
            auto const keyName = FifthsKeyName(key);
            auto const light = LightTheme();
            auto const highContrast = winrt::Windows::UI::ViewManagement::AccessibilitySettings{}.HighContrast();
            auto const caution = ColorOf(L"SystemFillColorCautionBrush", FallbackCaution);

            m_progressionsHelp.Text(res::FormatString(L"ProgressionsHelpFormat", keyName));

            auto const filter = m_progressionFilter
                ? std::clamp<int32_t>(m_progressionFilter->Selected(), 0, static_cast<int32_t>(std::size(FilterChoices)) - 1)
                : 0;
            auto const group = FilterChoices[filter].Group;
            auto const shows = [group](theory::ProgressionId id) { return !group || theory::ProgressionGroupOf(id) == *group; };

            // The selected one stays selected while the filter shows it; otherwise it's the first.
            if (!shows(m_progression))
            {
                for (size_t index = 0; index < theory::ProgressionCount; ++index)
                {
                    if (auto const id = static_cast<theory::ProgressionId>(index); shows(id))
                    {
                        m_progression = id;
                        break;
                    }
                }
            }

            m_progressionList.Children().Clear();
            auto const rows = std::make_shared<std::vector<ProgressionRow>>();

            for (size_t index = 0; index < theory::ProgressionCount; ++index)
            {
                auto const id = static_cast<theory::ProgressionId>(index);

                if (!shows(id))
                {
                    continue;
                }

                auto const progression = theory::ProgressionChords(id, key);

                if (progression.empty())
                {
                    continue;
                }

                auto const title = ProgressionTitle(id);
                auto const blues = theory::ProgressionGroupOf(id) == theory::ProgressionGroup::Blues;
                std::wstring numerals{};
                std::wstring names{};

                for (auto const& step : progression)
                {
                    if (!numerals.empty())
                    {
                        numerals += blues ? L" " : L"\u2013";
                        names += L", ";
                    }

                    numerals += theory::RomanNumeral(step.Chord, key);
                    names += theory::ChordName(step.Chord, &key);
                }

                // The row is a button with Play over its right end, beside it rather than inside
                // it, so each can be pressed on its own.
                controls::Grid cell{};

                controls::Button row{};
                row.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                row.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
                row.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                row.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));

                controls::Border face{};
                face.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(5));
                rows->push_back({ id, winrt::make_weak(row), winrt::make_weak(face) });

                controls::Grid inside{};
                inside.ColumnSpacing(12);
                inside.Margin(xaml::Thickness{ 0, 0, PlayRoom, 0 });
                {
                    controls::ColumnDefinition words{};
                    words.Width(xaml::GridLengthHelper::FromPixels(TitleWidth));
                    controls::ColumnDefinition chords{};
                    chords.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                    inside.ColumnDefinitions().Append(words);
                    inside.ColumnDefinitions().Append(chords);
                }

                controls::StackPanel words{};
                words.VerticalAlignment(xaml::VerticalAlignment::Center);
                words.Spacing(2);

                controls::TextBlock titleText{};
                titleText.Text(title);
                titleText.FontSize(14);
                titleText.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                titleText.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                words.Children().Append(titleText);

                controls::TextBlock numeralText{};
                numeralText.Text(winrt::hstring{ numerals });
                numeralText.FontSize(12);
                numeralText.TextWrapping(xaml::TextWrapping::Wrap);
                numeralText.Foreground(Brush(L"TextFillColorTertiaryBrush"));
                words.Children().Append(numeralText);
                inside.Children().Append(words);

                // Each chord in the color of its job, with its shape, so color isn't the only
                // sign. A chord from outside the key has the caution edge and a star.
                controls::VariableSizedWrapGrid blocks{};
                blocks.Orientation(controls::Orientation::Horizontal);
                blocks.ItemWidth(BlockWidth);
                blocks.ItemHeight(BlockHeight);
                blocks.VerticalAlignment(xaml::VerticalAlignment::Center);
                controls::Grid::SetColumn(blocks, 1);

                for (auto const& step : progression)
                {
                    auto const function = step.Role.Function;
                    auto const color = ui::FunctionColor(function, light);

                    controls::Border block{};
                    block.Margin(xaml::Thickness{ 0, 2, 4, 2 });
                    block.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(4));
                    block.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
                    block.BorderBrush(media::SolidColorBrush{ step.Borrowed ? ui::WithAlpha(caution, 0.8) : ui::WithAlpha(color, highContrast ? 1.0 : 0.3) });

                    if (!highContrast)
                    {
                        block.Background(media::SolidColorBrush{ ui::WithAlpha(color, 0.14) });
                    }

                    controls::StackPanel lines{};
                    lines.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    lines.VerticalAlignment(xaml::VerticalAlignment::Center);

                    controls::TextBlock name{};
                    name.Text(theory::ChordName(step.Chord, &key));
                    name.FontSize(13);
                    name.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                    name.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    name.TextTrimming(xaml::TextTrimming::Clip);
                    lines.Children().Append(name);

                    std::wstring marks{ ui::FunctionShape(function) };

                    if (step.Borrowed)
                    {
                        marks += L" ";
                        marks += theory::ChordOutsideStar;
                    }

                    controls::TextBlock mark{};
                    mark.Text(winrt::hstring{ marks });
                    mark.FontSize(9);
                    mark.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    mark.Foreground(media::SolidColorBrush{ step.Borrowed ? caution : color });
                    lines.Children().Append(mark);

                    block.Child(lines);
                    blocks.Children().Append(block);
                }

                inside.Children().Append(blocks);
                face.Child(inside);
                row.Content(face);

                automation::AutomationProperties::SetName(row, res::FormatString(L"ProgressionRowNameFormat", title, numerals, names));
                automation::AutomationProperties::SetHelpText(row, res::GetString(L"ProgressionRowHelp"));

                row.Click([weak = get_weak(), rows, id](auto&&, auto&&)
                    {
                        if (auto s = weak.get())
                        {
                            s->m_progression = id;
                            MarkRows(*rows, id);
                            s->ShowProgressionMessages();
                        }
                    });
                cell.Children().Append(row);

                auto const playName = res::FormatString(L"ProgressionPlayFormat", title);
                controls::Button play{};
                play.Content(winrt::box_value(winrt::hstring{ L"\uE768" }));
                play.FontFamily(media::FontFamily{ L"Segoe Fluent Icons,Segoe MDL2 Assets" });
                play.FontSize(14);
                play.Width(32);
                play.Height(32);
                play.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                play.HorizontalAlignment(xaml::HorizontalAlignment::Right);
                play.VerticalAlignment(xaml::VerticalAlignment::Center);
                play.Margin(xaml::Thickness{ 0, 0, 8, 0 });
                automation::AutomationProperties::SetName(play, playName);
                controls::ToolTipService::SetToolTip(play, winrt::box_value(playName));
                play.Click([weak = get_weak(), rows, id](auto&&, auto&&)
                    {
                        if (auto s = weak.get())
                        {
                            s->m_progression = id;
                            MarkRows(*rows, id);
                            s->ShowProgressionMessages();

                            auto const key = s->m_fifthsKey;
                            s->Play([weak, id, key](::midicalc::MessageFormat format)
                                {
                                    auto window = weak.get();
                                    return window ? window->ProgressionMessages(id, key, format) : std::vector<::midicalc::MidiMessage>{};
                                });
                        }
                    });
                cell.Children().Append(play);

                m_progressionList.Children().Append(cell);
            }

            MarkRows(*rows, m_progression);
            ShowProgressionMessages();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the progressions.")
    }

    void MainWindow::ShowProgressionMessages() noexcept
    {
        try
        {
            if (!m_progressionMessages)
            {
                return;
            }

            auto const key = m_fifthsKey;
            m_progressionMessages->Show(ProgressionMessages(m_progression, key, std::nullopt),
                res::FormatString(L"ProgressionMessagesCopyLabel", ProgressionTitle(m_progression), FifthsKeyName(key)));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the progression's messages.")
    }

    _Use_decl_annotations_
    std::vector<::midicalc::MidiMessage> MainWindow::ProgressionMessages(
        theory::ProgressionId id,
        theory::MusicKey const& key,
        std::optional<::midicalc::MessageFormat> formatOverride)
    {
        auto const& settings = native::AppSettings::Current();
        auto const format = formatOverride.value_or(settings.MessageFormat());
        auto const address = settings.OutputAddress();
        auto const beat = static_cast<uint32_t>(std::lround(60000.0 / std::max(settings.Tempo(), 1.0)));
        auto const gap = std::min(MaximumNoteGapMilliseconds, beat / 4);

        std::vector<::midicalc::MidiMessage> messages{};
        uint32_t at{ 0 };

        for (auto const& step : theory::ProgressionChords(id, key))
        {
            auto const& chord = step.Chord;

            ::midicalc::MidiMessage name{};
            name.Label = std::wstring{ res::FormatString(L"MessageLabelChordName", theory::ChordName(chord, &key)) };
            auto const words = theory::SetChordNameMessage(chord, &key, address.Group, address.Channel);
            name.Words.assign(words.begin(), words.end());
            name.AtMilliseconds = at;
            messages.push_back(std::move(name));

            auto const notes = theory::ChordNotes(chord);
            auto const label = [&](wchar_t const* labelKey, uint8_t note)
                {
                    return std::wstring{ res::FormatString(labelKey, ChordNoteName(note, chord), note) };
                };

            for (auto const note : notes)
            {
                auto on = ::midicalc::NoteOnMessage(format, address, note, settings.Velocity(), std::nullopt, label(L"MessageLabelNoteOn", note));
                on.AtMilliseconds = at;
                messages.push_back(std::move(on));
            }

            for (auto const note : notes)
            {
                auto off = ::midicalc::NoteOffMessage(format, address, note, label(L"MessageLabelNoteOff", note));
                off.AtMilliseconds = at + beat - gap;
                messages.push_back(std::move(off));
            }

            at += beat;
        }

        return messages;
    }
}
