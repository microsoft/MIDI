// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Slide styles for melodic patterns (design section 52). A Slide button in a melodic pattern's
// header picks how a step with Slide on slides into the next one: overlapping notes, portamento
// controllers or MIDI 2.0 per-note pitch bend, with the slide time and the bend range. The model
// is in SequencePatternSlide.h.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "SequencePattern.h"
#include "SequencePatternSlide.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        struct SlideChoice
        {
            seq::PatternSlide Style{ seq::PatternSlide::Overlap };
            wchar_t const* NameKey{ nullptr };
            wchar_t const* HelpKey{ nullptr };
            wchar_t const* ButtonKey{ nullptr };
        };

        constexpr std::array<SlideChoice, 3> SlideChoices{ {
            { seq::PatternSlide::Overlap, L"PatternSlideOverlap", L"PatternSlideOverlapHelp", L"PatternSlideButtonOverlap" },
            { seq::PatternSlide::Portamento, L"PatternSlidePortamento", L"PatternSlidePortamentoHelp", L"PatternSlideButtonPortamento" },
            { seq::PatternSlide::PerNoteBend, L"PatternSlideBend", L"PatternSlideBendHelp", L"PatternSlideButtonBend" },
        } };

        SlideChoice const& ChoiceFor(seq::PatternSlide style) noexcept
        {
            for (auto const& choice : SlideChoices)
            {
                if (choice.Style == style)
                {
                    return choice;
                }
            }

            return SlideChoices[0];
        }

        controls::TextBlock Text(winrt::hstring const& text, double size = 12)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(size);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.MaxWidth(320);
            return block;
        }

        void Describe(xaml::UIElement const& element, winrt::hstring const& name, winrt::hstring const& help)
        {
            automation::AutomationProperties::SetName(element, name);
            automation::AutomationProperties::SetHelpText(element, help);
            controls::ToolTipService::SetToolTip(element, winrt::box_value(help));
        }

        controls::NumberBox Number(wchar_t const* headerKey, wchar_t const* helpKey, double minimum, double maximum, double value)
        {
            controls::NumberBox box{};
            box.Header(winrt::box_value(res::GetString(headerKey)));
            box.Minimum(minimum);
            box.Maximum(maximum);
            box.SmallChange(1);
            box.LargeChange(10);
            box.Value(value);
            box.Width(200);
            box.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            midiapp::UseTouchSpinButtons(box);
            Describe(box, res::GetString(headerKey), res::GetString(helpKey));
            return box;
        }

        // The label between the button's icon and its chevron.
        controls::TextBlock ButtonLabel(controls::Button const& button)
        {
            if (button == nullptr)
            {
                return nullptr;
            }

            auto const content = button.Content().try_as<controls::StackPanel>();
            return content != nullptr && content.Children().Size() > 1 ? content.Children().GetAt(1).try_as<controls::TextBlock>() : nullptr;
        }
    }

    void MainWindow::AddPatternSlideButton() noexcept
    {
        try
        {
            auto const style = RootGrid().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>();

            controls::FontIcon icon{};
            icon.Glyph(L"\uE8AB");
            icon.FontSize(12);

            controls::FontIcon chevron{};
            chevron.Glyph(L"\uE70D");
            chevron.FontSize(9);

            controls::StackPanel content{};
            content.Orientation(controls::Orientation::Horizontal);
            content.Spacing(6);
            content.Children().Append(icon);
            content.Children().Append(Text(res::GetString(SlideChoices[0].ButtonKey)));
            content.Children().Append(chevron);

            controls::Button button{};
            button.Style(style);
            button.Content(content);
            button.Visibility(xaml::Visibility::Collapsed);
            Describe(button, res::GetString(L"PatternSlideTitle"), res::GetString(L"PatternSlideButtonHelp"));

            // Built as it opens, from the pattern open then.
            controls::Flyout flyout{};
            flyout.Placement(controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
            flyout.Opening([weak = get_weak()](foundation::IInspectable const& sender, foundation::IInspectable const&)
            {
                try
                {
                    auto strong = weak.get();

                    if (strong == nullptr)
                    {
                        return;
                    }

                    auto const clip = seq::FindClip(strong->m_doc, strong->m_editorClipId);

                    if (clip == nullptr || !clip->Pattern.has_value() || clip->Pattern->Mode != seq::PatternMode::Melodic)
                    {
                        return;
                    }

                    auto const& pattern = *clip->Pattern;
                    auto const clipId = clip->Id;

                    // Each change is one undo step, after the control's event, on the pattern it was opened for.
                    auto const edit = [weak, clipId](std::function<void(seq::PatternSettings&)> change)
                    {
                        if (auto s = weak.get())
                        {
                            s->DispatcherQueue().TryEnqueue([weak, clipId, change]()
                            {
                                try
                                {
                                    if (auto t = weak.get(); t && t->m_editorClipId == clipId)
                                    {
                                        t->EditPattern(std::wstring{ res::GetString(L"UndoPatternSlide") }, change);
                                        t->UpdatePatternSlideButton();
                                    }
                                }
                                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change the pattern's slide.")
                            });
                        }
                    };

                    controls::StackPanel panel{};
                    panel.Spacing(10);
                    panel.MaxWidth(340);

                    auto heading = Text(res::GetString(L"PatternSlideTitle"), 14);
                    heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                    panel.Children().Append(heading);
                    panel.Children().Append(Text(res::GetString(L"PatternSlideHelp")));

                    // The three styles, each with what it does under its name.
                    controls::RadioButtons styles{};
                    styles.Header(winrt::box_value(res::GetString(L"PatternSlideStyle")));
                    automation::AutomationProperties::SetName(styles, res::GetString(L"PatternSlideStyle"));
                    int32_t selected{ 0 };

                    for (size_t i = 0; i < SlideChoices.size(); ++i)
                    {
                        auto const& choice = SlideChoices[i];

                        controls::StackPanel text{};
                        text.Children().Append(Text(res::GetString(choice.NameKey)));

                        auto help = Text(res::GetString(choice.HelpKey), 11);
                        help.Foreground(strong->BrushFor(strong->m_palette.Text3));
                        text.Children().Append(help);

                        controls::RadioButton item{};
                        item.Content(text);
                        Describe(item, res::GetString(choice.NameKey), res::GetString(choice.HelpKey));
                        styles.Items().Append(item);

                        if (choice.Style == pattern.SlideStyle)
                        {
                            selected = static_cast<int32_t>(i);
                        }
                    }

                    styles.SelectedIndex(selected);
                    panel.Children().Append(styles);

                    auto time = Number(L"PatternSlideTime", L"PatternSlideTimeHelp", seq::MinimumSlideMs, seq::MaximumSlideMs, pattern.SlideMs);
                    auto range = Number(L"PatternSlideRange", L"PatternSlideRangeHelp", seq::MinimumSlideBendRange, seq::MaximumSlideBendRange, pattern.SlideBendRange);
                    panel.Children().Append(time);
                    panel.Children().Append(range);

                    // The time is for portamento and bends, and the range only for bends.
                    auto const showFor = [time, range](seq::PatternSlide style)
                    {
                        time.Visibility(style == seq::PatternSlide::Overlap ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
                        range.Visibility(style == seq::PatternSlide::PerNoteBend ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                    };

                    showFor(pattern.SlideStyle);

                    styles.SelectionChanged([edit, showFor](foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const&)
                    {
                        try
                        {
                            auto const index = sender.as<controls::RadioButtons>().SelectedIndex();

                            if (index < 0 || static_cast<size_t>(index) >= SlideChoices.size())
                            {
                                return;
                            }

                            auto const style = SlideChoices[static_cast<size_t>(index)].Style;
                            showFor(style);
                            edit([style](seq::PatternSettings& edited) { edited.SlideStyle = style; });
                        }
                        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change the slide style.")
                    });

                    time.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                    {
                        try
                        {
                            auto const value = args.NewValue();

                            if (std::isfinite(value) && value != args.OldValue())
                            {
                                auto const ms = static_cast<uint16_t>(std::clamp<long>(std::lround(value), seq::MinimumSlideMs, seq::MaximumSlideMs));
                                edit([ms](seq::PatternSettings& edited) { edited.SlideMs = ms; });
                            }
                        }
                        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change the slide time.")
                    });

                    range.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                    {
                        try
                        {
                            auto const value = args.NewValue();

                            if (std::isfinite(value) && value != args.OldValue())
                            {
                                auto const semitones = static_cast<uint8_t>(std::clamp<long>(std::lround(value), seq::MinimumSlideBendRange, seq::MaximumSlideBendRange));
                                edit([semitones](seq::PatternSettings& edited) { edited.SlideBendRange = semitones; });
                            }
                        }
                        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change the bend range.")
                    });

                    sender.as<controls::Flyout>().Content(panel);
                }
                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to show the pattern's slide.")
            });

            button.Flyout(flyout);
            m_patternSlideButton = button;
            PatternToolbarItems().Children().Append(button);
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to add the slide button.")
    }

    void MainWindow::UpdatePatternSlideButton() noexcept
    {
        try
        {
            if (m_patternSlideButton == nullptr)
            {
                return;
            }

            auto const clip = seq::FindClip(m_doc, m_editorClipId);
            auto const melodic = clip != nullptr && clip->Pattern.has_value() && clip->Pattern->Mode == seq::PatternMode::Melodic;

            // Only a melodic pattern's steps slide.
            m_patternSlideButton.Visibility(melodic ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (!melodic)
            {
                return;
            }

            if (auto const label = ButtonLabel(m_patternSlideButton); label != nullptr)
            {
                auto const text = res::GetString(ChoiceFor(clip->Pattern->SlideStyle).ButtonKey);
                label.Text(text);
                automation::AutomationProperties::SetItemStatus(m_patternSlideButton, text);
            }
        }
        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to show the pattern's slide.")
    }
}
