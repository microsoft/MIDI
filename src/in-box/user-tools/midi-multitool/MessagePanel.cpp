// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MessagePanel.h"
#include "AppSettings.h"
#include "MonitorLauncher.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace res = ::midimultitool::resources;
namespace automation = ::winrt::Microsoft::UI::Xaml::Automation;

namespace midimultitool::ui
{
    namespace
    {
        media::Brush Brush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }
    }

    _Use_decl_annotations_
    MessagePanel::MessagePanel(winrt::hstring const& name, CopyHandler const& copy, std::function<void()> const& formatChanged) :
        m_copyHandler(copy),
        m_formatChanged(formatChanged)
    {
        m_root = controls::StackPanel{};
        m_root.Spacing(8);
        automation::AutomationProperties::SetName(m_root, name);

        // "MIDI messages", with the format choice on its own line under it so it never runs past
        // the card's edge
        m_root.Children().Append(MakeFieldHeader(res::GetString(L"MessagesHeader")));

        m_format = std::make_shared<Segmented>(
            std::vector<winrt::hstring>{ res::GetString(L"MessageFormatMidi2"), res::GetString(L"MessageFormatMidi1Ump"), res::GetString(L"MessageFormatMidi1Bytes") },
            static_cast<int32_t>(AppSettings::Current().MessageFormat()),
            res::GetString(L"MessagesFormatName"));

        m_format->Changed([this](int32_t index)
            {
                AppSettings::Current().MessageFormat(static_cast<midicalc::MessageFormat>(index));

                if (m_formatChanged)
                {
                    m_formatChanged();
                }
            });

        m_root.Children().Append(m_format->Root());

        // the messages: label, then the words or bytes, which can be selected
        m_list = controls::Grid{};
        m_list.ColumnSpacing(12);
        m_list.RowSpacing(2);
        {
            controls::ColumnDefinition label{};
            label.Width(xaml::GridLengthHelper::Auto());
            controls::ColumnDefinition data{};
            data.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
            m_list.ColumnDefinitions().Append(label);
            m_list.ColumnDefinitions().Append(data);
        }

        automation::AutomationProperties::SetName(m_list, name);
        m_root.Children().Append(m_list);

        m_empty = MakeHelp(res::GetString(L"MessagesNone"));
        m_empty.Visibility(xaml::Visibility::Collapsed);
        m_root.Children().Append(m_empty);

        // Play, Copy and Open in MIDI Explorer, on the right
        controls::StackPanel buttons{};
        buttons.Orientation(controls::Orientation::Horizontal);
        buttons.Spacing(6);
        buttons.HorizontalAlignment(xaml::HorizontalAlignment::Right);

        m_play = controls::SplitButton{};
        m_playPlain = controls::Button{};

        auto const playContent = []()
            {
                controls::StackPanel content{};
                content.Orientation(controls::Orientation::Horizontal);
                content.Spacing(6);

                controls::FontIcon icon{};
                icon.Glyph(L"\uE768");
                icon.FontSize(12);
                content.Children().Append(icon);

                controls::TextBlock label{};
                label.Text(res::GetString(L"MessagesPlay"));
                label.FontSize(12);
                content.Children().Append(label);

                return content;
            };

        auto const play = [this](auto&&, auto&&)
            {
                if (m_playHandler)
                {
                    m_playHandler();
                }
            };

        // With a picker Play has a drop-down for the device; on a page that picks it, Play is
        // a plain button.
        auto const setUp = [&](auto const& button, wchar_t const* tipKey)
            {
                button.Content(playContent());
                button.MinHeight(28);
                button.Padding(xaml::Thickness{ 10, 4, 10, 5 });
                button.Visibility(xaml::Visibility::Collapsed);
                automation::AutomationProperties::SetName(button, res::GetString(L"MessagesPlay"));
                controls::ToolTipService::SetToolTip(button, winrt::box_value(res::GetString(tipKey)));
                button.Click(play);
                buttons.Children().Append(button);
            };

        setUp(m_play, L"MessagesPlayTip");
        setUp(m_playPlain, L"MessagesPlayPlainTip");

        m_copy = MakeSmallButton(res::GetString(L"MessagesCopy"), L"\uE8C8", false, false);
        m_copy.Click([this](auto&&, auto&&)
            {
                auto const text = midicalc::ScratchPadText(m_messages, Format());

                if (!text.empty() && m_copyHandler)
                {
                    m_copyHandler(m_copyLabel, winrt::hstring{ text });
                }
            });
        buttons.Children().Append(m_copy);

        m_scratchPad = MakeSmallButton(res::GetString(L"MessagesOpenScratchPad"), L"\uE70F", false, false);
        m_scratchPad.Click([this](auto&&, auto&&)
            {
                auto const format = Format();
                auto const text = midicalc::ScratchPadText(m_messages, format);

                if (!text.empty() && !::midiapp::LaunchExplorerWithMessages(text, format != midicalc::MessageFormat::Midi1Bytes))
                {
                    m_empty.Text(res::GetString(L"MessagesScratchPadFailed"));
                    m_empty.Visibility(xaml::Visibility::Visible);
                }
            });
        buttons.Children().Append(m_scratchPad);

        m_root.Children().Append(buttons);
    }

    midicalc::MessageFormat MessagePanel::Format() const noexcept
    {
        return static_cast<midicalc::MessageFormat>(m_format->Selected());
    }

    void MessagePanel::SyncFormat()
    {
        m_format->Select(static_cast<int32_t>(AppSettings::Current().MessageFormat()));
    }

    _Use_decl_annotations_
    void MessagePanel::SetPlay(std::function<void()> const& play, std::shared_ptr<OutputPicker> const& picker)
    {
        m_playHandler = play;
        m_picker = picker;
        m_play.Visibility(play && m_picker ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        m_playPlain.Visibility(play && !m_picker ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

        if (m_picker)
        {
            controls::Flyout flyout{};
            flyout.Content(m_picker->Root());

            // The buttons sit at the card's right edge, so the flyout opens under Play and runs
            // left to right across them, rather than centered past the edge of the window.
            flyout.Placement(controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
            flyout.Opening([weak = std::weak_ptr<OutputPicker>{ m_picker }](auto&&, auto&&)
                {
                    if (auto picker = weak.lock())
                    {
                        picker->Sync();
                    }
                });
            m_play.Flyout(flyout);
        }
    }

    _Use_decl_annotations_
    void MessagePanel::Show(std::vector<midicalc::MidiMessage> const& messages, winrt::hstring const& copyLabel)
    {
        m_messages = messages;
        m_copyLabel = copyLabel;

        m_list.Children().Clear();
        m_list.RowDefinitions().Clear();

        auto const format = Format();
        int32_t row{ 0 };

        for (auto const& message : m_messages)
        {
            auto const data = format == midicalc::MessageFormat::Midi1Bytes
                ? midicalc::FormatBytes(message.Bytes)
                : midicalc::FormatWords(message.Words);

            if (data.empty())
            {
                continue;
            }

            controls::RowDefinition definition{};
            definition.Height(xaml::GridLengthHelper::Auto());
            m_list.RowDefinitions().Append(definition);

            controls::TextBlock label{};
            label.Text(message.Label);
            label.FontSize(12);
            label.Foreground(Brush(L"TextFillColorSecondaryBrush"));
            label.VerticalAlignment(xaml::VerticalAlignment::Center);
            controls::Grid::SetRow(label, row);

            controls::TextBlock value{};
            value.Text(data);
            value.FontSize(13);
            value.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
            value.IsTextSelectionEnabled(true);
            value.TextWrapping(xaml::TextWrapping::Wrap);
            value.VerticalAlignment(xaml::VerticalAlignment::Center);
            automation::AutomationProperties::SetName(value, res::FormatString(L"MessageAccessibleName", message.Label, data));
            controls::Grid::SetRow(value, row);
            controls::Grid::SetColumn(value, 1);

            m_list.Children().Append(label);
            m_list.Children().Append(value);
            ++row;
        }

        auto const any = row > 0;
        m_empty.Text(res::GetString(m_messages.empty() ? L"MessagesNothing" : L"MessagesNone"));
        m_empty.Visibility(any ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        m_copy.IsEnabled(any);
        m_scratchPad.IsEnabled(any && ::midiapp::IsExplorerAvailable());
        m_play.IsEnabled(any);
        m_playPlain.IsEnabled(any);
    }
}
