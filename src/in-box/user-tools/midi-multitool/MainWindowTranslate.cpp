// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Translation: MIDI 1.0 bytes and the MIDI 1.0 UMP that carries them, and MIDI 1.0 Protocol UMP
// and MIDI 2.0 Protocol UMP. Type or paste either side and the other follows. Bytes and UMP go
// through the Windows MIDI Services SDK's converter; the protocols through libmidi2, by way of
// midi-app-shared's UmpProtocolTranslation.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"
#include "CalcMessages.h"
#include "MonitorLauncher.h"
#include "StringResources.h"
#include "UmpProtocolTranslation.h"

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;
namespace ui = ::midimultitool::ui;

namespace winrt::midimultitool::implementation
{
    namespace
    {
        // TextChanged is raised later, after a translation has finished, so a box remembers the text
        // the app put in it, and that change isn't translated back into the box the customer typed in.
        // The box changes \n to \r, so what's remembered is the text it reads back.
        void SetTranslatedText(_In_ controls::TextBox const& box, _In_ std::wstring_view text)
        {
            box.Text(winrt::hstring{ text });
            box.Tag(winrt::box_value(box.Text()));
        }

        bool IsTranslatedText(_In_ controls::TextBox const& box)
        {
            auto const tag = box.Tag();
            return tag != nullptr && winrt::unbox_value_or<winrt::hstring>(tag, L"") == box.Text();
        }

        media::Brush Brush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }

        controls::TextBox MakeHexBox(_In_ winrt::hstring const& label)
        {
            controls::TextBox box{};
            box.Header(ui::MakeFieldHeader(label));
            box.AcceptsReturn(true);
            box.TextWrapping(xaml::TextWrapping::Wrap);
            box.IsSpellCheckEnabled(false);
            box.Height(170);
            box.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
            box.FontSize(13);
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(box, label);
            return box;
        }

        // one message a line
        std::wstring WordLines(_In_ std::vector<::midiapp::TimedUmp> const& messages)
        {
            std::wstring text{};

            for (auto const& message : messages)
            {
                text += ::midicalc::FormatWords(std::span<uint32_t const>{ message.Words.data(), message.WordCount });
                text += L"\r\n";
            }

            return text;
        }

        void SetStatus(_In_ controls::TextBlock const& block, _In_ winrt::hstring const& text, _In_ bool problem)
        {
            block.Text(text);
            block.Foreground(Brush(problem ? L"SystemFillColorCriticalBrush" : L"TextFillColorSecondaryBrush"));
        }

        uint32_t MessageType(_In_ ::midiapp::TimedUmp const& message) noexcept
        {
            return message.WordCount > 0 ? message.Words[0] >> 28 : 0;
        }
    }

    void MainWindow::BuildTranslatePage()
    {
        auto const page = res::GetString(L"PageTranslate");
        auto const copy = CopyFor(page);
        auto columns = std::make_shared<ui::CardColumns>();

        // a box with Copy and Open in Scratch Pad under it
        auto const side = [copy](controls::TextBox const& box, winrt::hstring const& label, bool umpWords)
            {
                controls::StackPanel panel{};
                panel.Spacing(6);
                panel.Children().Append(box);

                controls::StackPanel buttons{};
                buttons.Orientation(controls::Orientation::Horizontal);
                buttons.Spacing(6);
                buttons.HorizontalAlignment(xaml::HorizontalAlignment::Right);

                auto copyButton = ui::MakeSmallButton(res::GetString(L"TrCopy"), L"\uE8C8", false, false);
                winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(copyButton, res::FormatString(L"CopyNameFormat", std::wstring_view{ label }));
                copyButton.Click([box, label, copy](auto&&, auto&&)
                    {
                        if (!box.Text().empty())
                        {
                            copy(label, box.Text());
                        }
                    });
                buttons.Children().Append(copyButton);

                auto scratchPad = ui::MakeSmallButton(res::GetString(L"MessagesOpenScratchPad"), L"\uE70F", false, false);
                scratchPad.Click([box, umpWords](auto&&, auto&&)
                    {
                        std::wstring const text{ box.Text() };

                        if (!text.empty())
                        {
                            ::midiapp::LaunchScratchPadWithMessages(text, umpWords);
                        }
                    });
                buttons.Children().Append(scratchPad);

                panel.Children().Append(buttons);
                return panel;
            };

        // the two sides with an arrow between
        auto const pair = [](xaml::FrameworkElement const& left, xaml::FrameworkElement const& right)
            {
                controls::Grid grid{};
                grid.ColumnSpacing(12);

                controls::ColumnDefinition a{};
                a.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                controls::ColumnDefinition arrow{};
                arrow.Width(xaml::GridLengthHelper::Auto());
                controls::ColumnDefinition b{};
                b.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                grid.ColumnDefinitions().Append(a);
                grid.ColumnDefinitions().Append(arrow);
                grid.ColumnDefinitions().Append(b);

                controls::FontIcon icon{};
                icon.Glyph(L"\uE8AB");
                icon.FontSize(16);
                icon.VerticalAlignment(xaml::VerticalAlignment::Center);
                winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAccessibilityView(icon, winrt::Microsoft::UI::Xaml::Automation::Peers::AccessibilityView::Raw);

                controls::Grid::SetColumn(icon, 1);
                controls::Grid::SetColumn(right, 2);
                grid.Children().Append(left);
                grid.Children().Append(icon);
                grid.Children().Append(right);
                return grid;
            };

        // ---- MIDI 1.0 bytes and UMP ----
        {
            auto card = ui::MakeCard(res::GetString(L"TrBytesTitle"), L"\uE8AB");
            card.Body.Children().Append(ui::MakeHelp(res::GetString(L"TrBytesHelp")));

            std::vector<winrt::hstring> groups{};

            for (int32_t i = 1; i <= 16; ++i)
            {
                groups.push_back(winrt::to_hstring(i));
            }

            m_trGroup = ui::MakeComboBox(res::GetString(L"TrGroupLabel"), groups, 0, 80);
            card.Body.Children().Append(m_trGroup);

            m_trBytes = MakeHexBox(res::GetString(L"TrBytesLabel"));
            m_trMidi1 = MakeHexBox(res::GetString(L"TrMidi1Label"));
            card.Body.Children().Append(pair(side(m_trBytes, res::GetString(L"TrBytesLabel"), false), side(m_trMidi1, res::GetString(L"TrMidi1Label"), true)));

            m_trBytesStatus = ui::MakeHelp(L"");
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(m_trBytesStatus, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Polite);
            card.Body.Children().Append(m_trBytesStatus);

            m_trBytes.TextChanged([weak = get_weak()](auto&&, auto&&) { if (auto s = weak.get(); s && !s->m_translating && !IsTranslatedText(s->m_trBytes)) s->TranslateBytes(true); });
            m_trMidi1.TextChanged([weak = get_weak()](auto&&, auto&&) { if (auto s = weak.get(); s && !s->m_translating && !IsTranslatedText(s->m_trMidi1)) s->TranslateBytes(false); });
            m_trGroup.SelectionChanged([weak = get_weak()](auto&&, auto&&) { if (auto s = weak.get(); s && !s->m_translating) s->TranslateBytes(true); });

            columns->Add(card, 0, true);
        }

        // ---- MIDI 1.0 and MIDI 2.0 Protocol ----
        {
            auto card = ui::MakeCard(res::GetString(L"TrProtocolTitle"), L"\uE943");
            card.Body.Children().Append(ui::MakeHelp(res::GetString(L"TrProtocolHelp")));

            m_trProtocol1 = MakeHexBox(res::GetString(L"TrProtocol1Label"));
            m_trProtocol2 = MakeHexBox(res::GetString(L"TrProtocol2Label"));
            card.Body.Children().Append(pair(side(m_trProtocol1, res::GetString(L"TrProtocol1Label"), true), side(m_trProtocol2, res::GetString(L"TrProtocol2Label"), true)));

            m_trProtocolStatus = ui::MakeHelp(L"");
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(m_trProtocolStatus, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Polite);
            card.Body.Children().Append(m_trProtocolStatus);

            m_trProtocol1.TextChanged([weak = get_weak()](auto&&, auto&&) { if (auto s = weak.get(); s && !s->m_translating && !IsTranslatedText(s->m_trProtocol1)) s->TranslateProtocol(true); });
            m_trProtocol2.TextChanged([weak = get_weak()](auto&&, auto&&) { if (auto s = weak.get(); s && !s->m_translating && !IsTranslatedText(s->m_trProtocol2)) s->TranslateProtocol(false); });

            columns->Add(card, 0, true);
        }

        TranslatePage().Children().Append(columns->Root());
        m_columns.push_back(columns);

        // examples to start from: a note, a bank and program, and pitch bend range by RPN
        m_trBytes.Text(L"90 3C 64\r\n80 3C 00\r\nB0 00 01\r\nB0 20 00\r\nC0 05");
        m_trProtocol1.Text(L"20B06500\r\n20B06400\r\n20B00602\r\n20B02600\r\n20903C64");
    }

    _Use_decl_annotations_
    void MainWindow::TranslateBytes(bool fromBytes) noexcept
    {
        try
        {
            m_translating = true;
            auto done = wil::scope_exit([&]() noexcept { m_translating = false; });

            if (fromBytes)
            {
                auto const parsed = ::midicalc::ParseHexBytes(m_trBytes.Text());

                if (!parsed.Succeeded())
                {
                    SetStatus(m_trBytesStatus, res::FormatString(L"TrBadByte", parsed.BadToken), true);
                    return;
                }

                if (parsed.Values.empty())
                {
                    SetTranslatedText(m_trMidi1, L"");
                    SetStatus(m_trBytesStatus, L"", false);
                    return;
                }

                std::vector<uint8_t> bytes{};
                bytes.reserve(parsed.Values.size());

                for (auto const value : parsed.Values)
                {
                    bytes.push_back(static_cast<uint8_t>(value));
                }
                auto const group = static_cast<uint8_t>((std::max)(m_trGroup.SelectedIndex(), 0));

                // running status is allowed, so a dump copied from a manual reads as it was written
                auto const words = midi2msg::MidiMessageConverter::ConvertMidi1CompleteMessageBytesToUmpWords(midi2::MidiGroup{ group }, std::move(bytes), true);

                std::vector<uint32_t> list{};

                if (words != nullptr)
                {
                    list.assign(begin(words), end(words));
                }

                auto const messages = ::midiapp::SplitUmpMessages(list);

                if (list.empty() || !messages)
                {
                    SetTranslatedText(m_trMidi1, L"");
                    SetStatus(m_trBytesStatus, res::GetString(L"TrBytesIncomplete"), true);
                    return;
                }

                SetTranslatedText(m_trMidi1, WordLines(*messages));
                SetStatus(m_trBytesStatus, res::FormatString(L"TrBytesDone", parsed.Values.size(), list.size()), false);
                return;
            }

            auto const parsed = ::midicalc::ParseHexWords(m_trMidi1.Text());

            if (!parsed.Succeeded())
            {
                SetStatus(m_trBytesStatus, res::FormatString(L"TrBadWord", parsed.BadToken), true);
                return;
            }

            if (parsed.Values.empty())
            {
                SetTranslatedText(m_trBytes, L"");
                SetStatus(m_trBytesStatus, L"", false);
                return;
            }

            auto split = ::midiapp::SplitUmpMessages(parsed.Values);

            if (!split)
            {
                SetStatus(m_trBytesStatus, res::GetString(L"TrWordsIncomplete"), true);
                return;
            }

            // MIDI 2.0 channel voice goes to MIDI 1.0 first; bytes can't carry it otherwise
            size_t dropped{ 0 };
            auto const messages = ::midiapp::DowngradeToMidi1(*split, dropped);

            // bytes have no group, so all the messages that have one must share it
            std::optional<uint32_t> group{};

            for (auto const& message : messages)
            {
                auto const type = MessageType(message);

                if (type >= 0x1 && type <= 0x3)
                {
                    auto const own = (message.Words[0] >> 24) & 0xF;

                    if (group && *group != own)
                    {
                        SetStatus(m_trBytesStatus, res::GetString(L"TrManyGroups"), true);
                        return;
                    }

                    group = own;
                }
            }

            std::wstring text{};
            std::wstring line{};
            size_t byteCount{ 0 };
            size_t skipped{ dropped };

            for (auto const& message : messages)
            {
                auto const type = MessageType(message);

                if (type < 0x1 || type > 0x3)
                {
                    ++skipped;
                    continue;
                }

                std::vector<uint32_t> words(message.Words.begin(), message.Words.begin() + message.WordCount);
                auto const bytes = midi2msg::MidiMessageConverter::ConvertSingleGroupCompleteMessageUmpWordsToMidi1Bytes(std::move(words));

                if (bytes == nullptr || bytes.Size() == 0)
                {
                    ++skipped;
                    continue;
                }

                std::vector<uint8_t> list(begin(bytes), end(bytes));
                byteCount += list.size();

                line += (line.empty() ? L"" : L" ") + ::midicalc::FormatBytes(list);

                // the packets of one system exclusive message stay on one line, until its end
                auto const sysExStatus = (message.Words[0] >> 20) & 0xF;

                if (type == 0x3 && (sysExStatus == 0x1 || sysExStatus == 0x2))
                {
                    continue;
                }

                text += line + L"\r\n";
                line.clear();
            }

            if (!line.empty())
            {
                text += line + L"\r\n";
            }

            SetTranslatedText(m_trBytes, text);

            if (group)
            {
                m_trGroup.SelectedIndex(static_cast<int32_t>(*group));
            }

            auto status = res::FormatString(L"TrWordsDone", parsed.Values.size(), byteCount);

            if (skipped > 0)
            {
                status = winrt::hstring{ std::wstring{ status } + L" " + std::wstring{ res::FormatString(L"TrSkipped", skipped) } };
            }

            SetStatus(m_trBytesStatus, status, false);
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to translate between bytes and UMP.")
    }

    _Use_decl_annotations_
    void MainWindow::TranslateProtocol(bool fromMidi1) noexcept
    {
        try
        {
            m_translating = true;
            auto done = wil::scope_exit([&]() noexcept { m_translating = false; });

            auto const& source = fromMidi1 ? m_trProtocol1 : m_trProtocol2;
            auto const& target = fromMidi1 ? m_trProtocol2 : m_trProtocol1;

            auto const parsed = ::midicalc::ParseHexWords(source.Text());

            if (!parsed.Succeeded())
            {
                SetStatus(m_trProtocolStatus, res::FormatString(L"TrBadWord", parsed.BadToken), true);
                return;
            }

            if (parsed.Values.empty())
            {
                SetTranslatedText(target, L"");
                SetStatus(m_trProtocolStatus, L"", false);
                return;
            }

            auto split = ::midiapp::SplitUmpMessages(parsed.Values);

            if (!split)
            {
                SetStatus(m_trProtocolStatus, res::GetString(L"TrWordsIncomplete"), true);
                return;
            }

            auto const before = split->size();

            if (fromMidi1)
            {
                ::midiapp::Midi2ProtocolUpgrade upgrade{};
                upgrade.Upgrade(*split);
                SetTranslatedText(target, WordLines(*split));

                auto status = std::wstring{ res::FormatString(L"TrUpgradeDone", before, split->size()) };

                if (split->size() < before)
                {
                    status += L" " + std::wstring{ res::GetString(L"TrUpgradeNote") };
                }

                SetStatus(m_trProtocolStatus, winrt::hstring{ status }, false);
                return;
            }

            size_t dropped{ 0 };
            auto const downgraded = ::midiapp::DowngradeToMidi1(*split, dropped);
            SetTranslatedText(target, WordLines(downgraded));

            auto status = std::wstring{ res::FormatString(L"TrDowngradeDone", before, downgraded.size()) };

            if (dropped > 0)
            {
                status += L" " + std::wstring{ res::FormatString(L"TrDropped", dropped) };
            }

            SetStatus(m_trProtocolStatus, winrt::hstring{ status }, false);
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to translate between the protocols.")
    }
}
