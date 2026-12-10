// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Humanize on patterns and generators (design section 38; Pete, November 28 2026: "For each of the
// generators and even the patterns, a "humanize" amount would also be useful. This controls how
// sloppy the generated notes timings are."). A Humanize button in the pattern's and the
// generator's header, for every type, opens the timing, the velocity and Tighter on the beat.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "SequenceArpeggiator.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        winrt::hstring ButtonText(seq::HumanizeAmount const& amount)
        {
            if (amount.TimingMs > 0)
            {
                return res::FormatString(L"HumanizeButtonFormat", static_cast<uint32_t>(amount.TimingMs));
            }

            if (amount.VelocityPercent > 0)
            {
                return res::FormatString(L"HumanizeButtonVelocityFormat", static_cast<uint32_t>(amount.VelocityPercent));
            }

            return res::GetString(L"HumanizeButtonOff");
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

        controls::NumberBox Number(wchar_t const* headerKey, wchar_t const* helpKey, double maximum, double value)
        {
            controls::NumberBox box{};
            box.Header(winrt::box_value(res::GetString(headerKey)));
            box.Minimum(0);
            box.Maximum(maximum);
            box.SmallChange(1);
            box.LargeChange(5);
            box.Value(value);
            box.Width(150);
            box.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            midiapp::UseTouchSpinButtons(box);
            automation::AutomationProperties::SetName(box, res::GetString(headerKey));
            automation::AutomationProperties::SetHelpText(box, res::GetString(helpKey));
            controls::ToolTipService::SetToolTip(box, winrt::box_value(res::GetString(helpKey)));
            return box;
        }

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

    void ClipEditorController::AddHumanizeButtons() noexcept
    {
        try
        {
            auto const style = ResourceRoot().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>();

            auto const make = [&]()
            {
                controls::FontIcon icon{};
                icon.Glyph(L"\uE916");
                icon.FontSize(12);

                controls::FontIcon chevron{};
                chevron.Glyph(L"\uE70D");
                chevron.FontSize(9);

                controls::StackPanel content{};
                content.Orientation(controls::Orientation::Horizontal);
                content.Spacing(6);
                content.Children().Append(icon);
                content.Children().Append(Text(res::GetString(L"HumanizeButtonOff")));
                content.Children().Append(chevron);

                controls::Button button{};
                button.Style(style);
                button.Content(content);
                automation::AutomationProperties::SetName(button, res::GetString(L"HumanizeTitle"));
                automation::AutomationProperties::SetHelpText(button, res::GetString(L"HumanizeButtonHelp"));
                controls::ToolTipService::SetToolTip(button, winrt::box_value(res::GetString(L"HumanizeButtonHelp")));

                // Built as it opens, from the clip open then.
                controls::Flyout flyout{};
                flyout.Placement(controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
                flyout.Opening([weak = WeakEditor()](foundation::IInspectable const& sender, foundation::IInspectable const&)
                {
                    try
                    {
                        auto strong = weak.get();

                        if (strong == nullptr)
                        {
                            return;
                        }

                        auto const clip = seq::FindClip(strong->App().m_doc, strong->ClipId());

                        if (clip == nullptr || (!clip->Pattern.has_value() && !clip->Generator.has_value()))
                        {
                            return;
                        }

                        auto const amount = clip->Pattern.has_value() ? clip->Pattern->Humanize : clip->Generator->Humanize;
                        auto const clipId = clip->Id;
                        auto const edit = [defer = strong->DeferClipEditorAction(), clipId](std::function<void(seq::HumanizeAmount&)> change)
                        {
                            defer([clipId, change = std::move(change)](ClipEditorController& window) { window.EditHumanize(clipId, change); });
                        };

                        controls::StackPanel panel{};
                        panel.Spacing(10);
                        panel.MaxWidth(340);

                        auto title = Text(res::GetString(L"HumanizeTitle"), 14);
                        title.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                        panel.Children().Append(title);
                        panel.Children().Append(Text(res::GetString(L"HumanizeHelp")));

                        auto timing = Number(L"NoteToolTimingMs", L"HumanizeTimingHelp", seq::MaximumHumanizeMs, amount.TimingMs);
                        timing.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                        {
                            auto const value = args.NewValue();

                            if (std::isfinite(value) && value != args.OldValue())
                            {
                                auto const ms = static_cast<uint8_t>(std::clamp<long>(std::lround(value), 0L, seq::MaximumHumanizeMs));
                                edit([ms](seq::HumanizeAmount& edited) { edited.TimingMs = ms; });
                            }
                        });
                        panel.Children().Append(timing);

                        auto velocity = Number(L"NoteToolVelocityPercent", L"HumanizeVelocityHelp", seq::MaximumHumanizeVelocity, amount.VelocityPercent);
                        velocity.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                        {
                            auto const value = args.NewValue();

                            if (std::isfinite(value) && value != args.OldValue())
                            {
                                auto const percent = static_cast<uint8_t>(std::clamp<long>(std::lround(value), 0L, seq::MaximumHumanizeVelocity));
                                edit([percent](seq::HumanizeAmount& edited) { edited.VelocityPercent = percent; });
                            }
                        });
                        panel.Children().Append(velocity);

                        controls::CheckBox tighter{};
                        tighter.Content(winrt::box_value(res::GetString(L"NoteToolTighterOnBeat")));
                        tighter.IsChecked(amount.TighterOnBeat);
                        automation::AutomationProperties::SetHelpText(tighter, res::GetString(L"HumanizeTighterHelp"));
                        controls::ToolTipService::SetToolTip(tighter, winrt::box_value(res::GetString(L"HumanizeTighterHelp")));
                        tighter.Click([edit](foundation::IInspectable const& box, xaml::RoutedEventArgs const&)
                        {
                            auto const checked = box.as<controls::CheckBox>().IsChecked();
                            auto const on = checked != nullptr && checked.Value();

                            edit([on](seq::HumanizeAmount& edited) { edited.TighterOnBeat = on; });
                        });
                        panel.Children().Append(tighter);

                        // What changes from pass to pass, and what keys held live can't do.
                        auto const secondary = strong->App().BrushFor(strong->App().m_palette.Text3);
                        auto passes = Text(res::GetString(clip->Pattern.has_value() ? L"HumanizeEachPassPattern" : L"HumanizeEachPassGenerator"), 11);
                        passes.Foreground(secondary);
                        panel.Children().Append(passes);

                        if (clip->Generator.has_value() && seq::PlaysHeldKeys(*clip))
                        {
                            auto held = Text(res::GetString(L"HumanizeHeldKeys"), 11);
                            held.Foreground(secondary);
                            panel.Children().Append(held);
                        }

                        sender.as<controls::Flyout>().Content(panel);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to show the humanize settings.")
                });

                button.Flyout(flyout);
                return button;
            };

            m_patternHumanizeButton = make();
            AppendControlGroup(Widgets().PatternToolbarItems, m_patternHumanizeButton);

            m_generatorHumanizeButton = make();
            AppendControlGroup(Widgets().GeneratorTools, m_generatorHumanizeButton);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add the humanize buttons.")
    }

    void ClipEditorController::UpdateHumanizeButtons() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr)
            {
                return;
            }

            auto const show = [](controls::Button const& button, seq::HumanizeAmount const& amount)
            {
                if (auto const label = ButtonLabel(button); label != nullptr)
                {
                    auto const text = ButtonText(amount);
                    label.Text(text);
                    automation::AutomationProperties::SetItemStatus(button, text);
                }
            };

            if (clip->Pattern.has_value())
            {
                show(m_patternHumanizeButton, clip->Pattern->Humanize);
            }

            if (clip->Generator.has_value())
            {
                show(m_generatorHumanizeButton, clip->Generator->Humanize);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the humanize amount.")
    }

    _Use_decl_annotations_
    void ClipEditorController::EditHumanize(std::wstring const& clipId, std::function<void(seq::HumanizeAmount&)> const& change) noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, clipId);
            std::wstring const name{ res::GetString(L"UndoHumanize") };
            if (clip && clip->Pattern)
            {
                EditPattern(name, [&](seq::PatternSettings& pattern) { change(pattern.Humanize); });
            }
            else if (clip && clip->Generator)
            {
                EditGenerator(name, [&](seq::GeneratorSettings& generator) { change(generator.Humanize); });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change humanize.")
    }
}
