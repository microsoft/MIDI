// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The trace: messages followed through the patch without a device, and shown on the canvas one
// at a time. Nothing is sent anywhere, so it works on a patch that isn't routing and on devices
// that aren't plugged in.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DialogParts.h"
#include "LogicSteps.h"
#include "MessageText.h"
#include "StringResources.h"

using namespace winrt::Microsoft::UI::Xaml;

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        using patchbay::parts::Check;
        using patchbay::parts::Hint;

        // The kinds in the order the list shows them. Words is the last, after the kinds that
        // MakeTraceMessage makes.
        constexpr int32_t TraceKindWordsIndex = 6;

        // Often enough that a key press lights up as it's played.
        constexpr int32_t LiveRoutingIntervalMilliseconds = 40;

        // While nobody can see the window, just often enough to notice it's back.
        constexpr int32_t LiveRoutingPausedIntervalMilliseconds = 500;

        // What a trace starts with when nothing has been traced yet: a note played and let go.
        std::vector<patchbay::TraceMessage> FirstTraceMessages()
        {
            return {
                patchbay::MakeTraceMessage(patchbay::TraceMessageKind::NoteOn, 0, 0, 60, 100, false),
                patchbay::MakeTraceMessage(patchbay::TraceMessageKind::NoteOff, 0, 0, 60, 0, false) };
        }

        std::wstring WordsText(_In_ patchbay::TraceMessage const& message)
        {
            std::wstring text{};

            for (uint8_t i = 0; i < message.WordCount && i < patchbay::MaximumUmpWords; i++)
            {
                wchar_t buffer[12]{};
                swprintf_s(buffer, L"%08X", message.Words[i]);

                if (!text.empty())
                {
                    text += L' ';
                }

                text += buffer;
            }

            return text;
        }

        patchbay::LogicValue PartOf(_In_ patchbay::TraceMessage const& message, _In_ patchbay::MessagePart part) noexcept
        {
            patchbay::PartPlace place{};
            place.Part = part;

            return patchbay::ReadPart(place, message.Words.data(), message.WordCount);
        }

        // "Note on C4, velocity 100, channel 1", the way a musician says it.
        winrt::hstring DescribeTraceMessage(_In_ patchbay::TraceMessage const& message)
        {
            if (message.WordCount == 0)
            {
                return {};
            }

            auto const type = message.Words[0] >> 28;

            if (type == 0x1)
            {
                return patchbay::DescribeSystemMessage(static_cast<uint8_t>((message.Words[0] >> 16) & 0xFF));
            }

            if (type != 0x2 && type != 0x4)
            {
                return resources::FormatString(L"TraceWordsFormat", WordsText(message));
            }

            auto const status = static_cast<uint8_t>((message.Words[0] >> 20) & 0x0F);
            auto const name = patchbay::DescribeChannelVoiceStatus(status);
            auto const channel = static_cast<int32_t>((message.Words[0] >> 16) & 0x0F) + 1;

            auto const value = [&message](patchbay::MessagePart part)
                {
                    return patchbay::DescribeLogicValue(PartOf(message, part), patchbay::LogicUnit::Value);
                };

            auto const whole = [&message](patchbay::MessagePart part)
                {
                    return patchbay::WholeOf(PartOf(message, part));
                };

            switch (status)
            {
            case 0x8:
            case 0x9:
                return resources::FormatString(L"TraceNoteFormat", name,
                    patchbay::DescribeNote(static_cast<uint8_t>(whole(patchbay::MessagePart::Note) & 0x7F)),
                    value(patchbay::MessagePart::Velocity), channel);

            case 0xB:
                return resources::FormatString(L"TraceControlFormat", name,
                    whole(patchbay::MessagePart::ControllerNumber), value(patchbay::MessagePart::ControllerValue), channel);

            case 0xC:
                return resources::FormatString(L"TraceNumberFormat", name, whole(patchbay::MessagePart::Program), channel);

            case 0xD:
                return resources::FormatString(L"TraceNumberFormat", name, value(patchbay::MessagePart::Pressure), channel);

            case 0xE:
                if (type == 0x4 && message.WordCount >= 2)
                {
                    return resources::FormatString(L"TraceNumberFormat", name,
                        patchbay::DescribeHighResolutionValue(message.Words[1], UINT32_MAX), channel);
                }

                return resources::FormatString(L"TraceNumberFormat", name,
                    patchbay::FieldValueOf(PartOf(message, patchbay::MessagePart::PitchBend), 14), channel);

            default:
                return resources::FormatString(L"TraceChannelFormat", name, channel);
            }
        }

        controls::Grid Pair(_In_ xaml::FrameworkElement const& left, _In_ xaml::FrameworkElement const& right)
        {
            controls::Grid grid{};

            grid.ColumnSpacing(8);
            grid.ColumnDefinitions().Append(controls::ColumnDefinition{});
            grid.ColumnDefinitions().Append(controls::ColumnDefinition{});

            controls::Grid::SetColumn(right, 1);

            grid.Children().Append(left);
            grid.Children().Append(right);

            return grid;
        }

        controls::ComboBox Choices(
            _In_ winrt::hstring const& header,
            _In_ std::vector<winrt::hstring> const& items,
            _In_ int32_t selected)
        {
            controls::ComboBox box{};

            box.Header(winrt::box_value(header));
            box.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            for (auto const& item : items)
            {
                ::midiapp::AppendChoice(box.Items(), item);
            }

            box.SelectedIndex(selected);

            return box;
        }

        std::vector<winrt::hstring> Sixteen(_In_ wchar_t const* itemFormat)
        {
            std::vector<winrt::hstring> items{};

            for (int32_t i = 0; i < 16; i++)
            {
                items.push_back(resources::FormatString(itemFormat, i + 1));
            }

            return items;
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnTraceBarCloseClick(controls::InfoBar const& sender, foundation::IInspectable const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        ClearTrace();
    }

    _Use_decl_annotations_
    void MainWindow::OnTracePreviousClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_traceIndex > 0)
        {
            m_traceIndex--;
            ShowTraceStep();
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnTraceNextClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_traceIndex + 1 < m_trace.Steps.size())
        {
            m_traceIndex++;
            ShowTraceStep();
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnTraceAgainClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        ShowTraceDialogAsync();
    }

    _Use_decl_annotations_
    std::function<void()> MainWindow::BuildTraceChoices(
        controls::StackPanel const& content,
        std::function<void(bool)> canRun,
        bool live)
    {
        content.Children().Clear();

        auto const* patch = CurrentPatch();

        if (patch == nullptr)
        {
            return {};
        }

        // Messages come in from an endpoint with a link out of it.
        std::vector<patchbay::PatchEndpoint> sources{};

        for (auto const& endpoint : patch->Endpoints)
        {
            auto const linked = std::any_of(patch->Connections.begin(), patch->Connections.end(),
                [&endpoint](patchbay::PatchConnection const& link) { return link.SourceId == endpoint.Id; });

            if (linked)
            {
                sources.push_back(endpoint);
            }
        }

        if (sources.empty())
        {
            return {};
        }

        if (m_traceMessages.empty())
        {
            m_traceMessages = FirstTraceMessages();
        }

        auto const messages = std::make_shared<std::vector<patchbay::TraceMessage>>(m_traceMessages);
        auto const weak = get_weak();

        auto intro = Hint(resources::GetString(L"TraceIntro"));
        intro.FontSize(12);
        content.Children().Append(intro);

        // ------------------------------------------------- where they come in
        auto from = Choices(resources::GetString(L"TraceFrom"), {}, -1);
        int32_t selectedSource{ 0 };

        for (size_t i = 0; i < sources.size(); i++)
        {
            auto const& source = sources[i];
            auto const resolved = patchbay::ResolveEndpoint(source);

            // An OSC connection isn't an endpoint, and neither is a device that isn't here and
            // was saved by name only, so those are keyed by their id in the patch.
            std::wstring endpointDeviceId{};
            std::wstring imagePath{};

            if (resolved)
            {
                endpointDeviceId = resolved->EndpointDeviceId;
                imagePath = resolved->ImagePath;
            }
            else if (!source.IsOsc())
            {
                endpointDeviceId = source.Match.EndpointDeviceId;
            }

            ::midiapp::AppendEndpointOrNamedChoice(from.Items(), source.DisplayName, endpointDeviceId, imagePath, source.Id);

            if (source.Id == m_traceSourceId)
            {
                selectedSource = static_cast<int32_t>(i);
            }
        }

        from.SelectedIndex(selectedSource);

        auto group = Choices(resources::GetString(L"TraceGroup"), Sixteen(L"FilterGroupFormat"), m_traceGroup);

        content.Children().Append(Pair(from, group));

        // The pane keeps each choice as it's made, so it's still there when the pane is made
        // again for a changed patch.
        if (live)
        {
            from.SelectionChanged([weak, sources](foundation::IInspectable const& sender, auto&&)
                {
                    auto const strong = weak.get();
                    auto const box = sender.try_as<controls::ComboBox>();

                    if (strong == nullptr || box == nullptr)
                    {
                        return;
                    }

                    auto const index = box.SelectedIndex();

                    if (index >= 0 && static_cast<size_t>(index) < sources.size())
                    {
                        strong->m_traceSourceId = sources[static_cast<size_t>(index)].Id;
                    }
                });

            group.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
                {
                    auto const strong = weak.get();
                    auto const box = sender.try_as<controls::ComboBox>();

                    if (strong != nullptr && box != nullptr && box.SelectedIndex() >= 0)
                    {
                        strong->m_traceGroup = static_cast<uint8_t>(std::clamp(box.SelectedIndex(), 0, 15));
                    }
                });
        }

        // ------------------------------------------------- the messages, in order
        content.Children().Append(patchbay::parts::Heading(resources::GetString(L"TraceMessagesHeading")));

        controls::StackPanel list{};
        list.Spacing(2);
        content.Children().Append(list);

        auto const showList = std::make_shared<std::function<void()>>();

        // Weak inside, so the list's own buttons don't keep it alive.
        *showList = [list, messages, canRun, live, weak, weakShow = std::weak_ptr<std::function<void()>>{ showList }]()
            {
                list.Children().Clear();

                if (messages->empty())
                {
                    list.Children().Append(Hint(resources::GetString(L"TraceNoMessages")));
                }

                for (size_t i = 0; i < messages->size(); i++)
                {
                    controls::Grid row{};
                    row.ColumnDefinitions().Append(controls::ColumnDefinition{});

                    controls::ColumnDefinition removeColumn{};
                    removeColumn.Width(xaml::GridLengthHelper::Auto());
                    row.ColumnDefinitions().Append(removeColumn);

                    controls::TextBlock text{};
                    text.Text(resources::FormatString(L"TraceListItemFormat", static_cast<int32_t>(i) + 1, DescribeTraceMessage((*messages)[i])));
                    text.VerticalAlignment(xaml::VerticalAlignment::Center);
                    text.TextWrapping(xaml::TextWrapping::Wrap);
                    row.Children().Append(text);

                    controls::HyperlinkButton remove{};
                    remove.Content(winrt::box_value(resources::GetString(L"TransformRemove")));
                    remove.Padding(xaml::ThicknessHelper::FromLengths(6, 2, 6, 2));
                    controls::Grid::SetColumn(remove, 1);

                    xaml::Automation::AutomationProperties::SetName(remove,
                        resources::FormatString(L"TraceRemoveMessageFormat", static_cast<int32_t>(i) + 1));

                    remove.Click([messages, i, weakShow](auto&&, auto&&)
                        {
                            if (i < messages->size())
                            {
                                messages->erase(messages->begin() + static_cast<std::ptrdiff_t>(i));
                            }

                            if (auto const show = weakShow.lock())
                            {
                                (*show)();
                            }
                        });

                    row.Children().Append(remove);
                    list.Children().Append(row);
                }

                if (canRun)
                {
                    canRun(!messages->empty());
                }

                if (live)
                {
                    if (auto const strong = weak.get())
                    {
                        strong->m_traceMessages = *messages;
                    }
                }
            };

        (*showList)();

        // ------------------------------------------------- one more
        controls::StackPanel adder{};
        adder.Spacing(8);

        auto kind = Choices(resources::GetString(L"TraceKind"),
            { resources::GetString(L"TraceKindNoteOn"), resources::GetString(L"TraceKindNoteOff"),
              resources::GetString(L"TraceKindControlChange"), resources::GetString(L"TraceKindProgramChange"),
              resources::GetString(L"TraceKindPitchBend"), resources::GetString(L"TraceKindChannelPressure"),
              resources::GetString(L"TraceKindWords") },
            0);

        auto channel = Choices(resources::GetString(L"TraceChannel"), Sixteen(L"FilterChannelFormat"), 0);

        adder.Children().Append(Pair(kind, channel));

        auto number = patchbay::parts::NumberBox(resources::GetString(L"TraceNote"), 0, 127, 60, 12);
        number.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

        auto value = patchbay::parts::NumberBox(resources::GetString(L"TraceVelocity"), 0, 127, 100, 10);
        value.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

        adder.Children().Append(Pair(number, value));

        auto midi2 = Check(resources::GetString(L"TraceMidi2"), false);
        adder.Children().Append(midi2);

        controls::TextBox words{};
        words.Header(winrt::box_value(resources::GetString(L"TraceWords")));
        words.PlaceholderText(L"20903C64");
        words.FontFamily(media::FontFamily{ L"Consolas" });
        adder.Children().Append(words);

        auto wordsHint = Hint(resources::GetString(L"TraceWordsHint"));
        adder.Children().Append(wordsHint);

        controls::Button add{};
        add.Content(winrt::box_value(resources::GetString(L"TraceAdd")));
        adder.Children().Append(add);

        // The fields follow the kind. Not the kind box itself, which would keep itself alive.
        auto const fitFields = [channel, number, value, midi2, words, wordsHint](int32_t index)
            {
                auto const isWords = index == TraceKindWordsIndex;
                auto const shows = [](bool on) { return on ? xaml::Visibility::Visible : xaml::Visibility::Collapsed; };

                auto const numberKey = index == 2 ? L"TraceController" : index == 3 ? L"TraceProgram" : L"TraceNote";
                auto const valueKey = index == 2 ? L"TraceValue" : index == 4 ? L"TraceBend" : index == 5 ? L"TracePressure" : L"TraceVelocity";

                number.Header(winrt::box_value(resources::GetString(numberKey)));
                number.Visibility(shows(index >= 0 && index <= 3));

                auto const bend = index == 4;

                value.Header(winrt::box_value(resources::GetString(valueKey)));
                value.Maximum(bend ? 16383.0 : 127.0);

                // A bend starts in the middle, where it does nothing.
                if (bend && (std::isnan(value.Value()) || value.Value() <= 127.0))
                {
                    value.Value(8192);
                }
                else if (!bend && (std::isnan(value.Value()) || value.Value() > 127.0))
                {
                    value.Value(100);
                }

                value.Visibility(shows(index == 0 || index == 1 || index == 2 || index == 4 || index == 5));
                channel.Visibility(shows(!isWords));
                midi2.Visibility(shows(!isWords));
                words.Visibility(shows(isWords));
                wordsHint.Visibility(shows(isWords));
            };

        kind.SelectionChanged([fitFields](foundation::IInspectable const& sender, auto&&)
            {
                if (auto const box = sender.try_as<controls::ComboBox>())
                {
                    fitFields(box.SelectedIndex());
                }
            });

        fitFields(0);

        add.Click([kind, channel, number, value, midi2, words, wordsHint, messages, weakShow = std::weak_ptr<std::function<void()>>{ showList }](auto&&, auto&&)
            {
                if (messages->size() >= patchbay::MaximumTraceMessages)
                {
                    return;
                }

                auto const index = kind.SelectedIndex();

                if (index < 0)
                {
                    return;
                }

                if (index == TraceKindWordsIndex)
                {
                    auto const read = patchbay::ReadTraceWords(std::wstring_view{ words.Text() });

                    if (!read.has_value())
                    {
                        wordsHint.Text(resources::GetString(L"TraceWordsNotUnderstood"));
                        return;
                    }

                    wordsHint.Text(resources::GetString(L"TraceWordsHint"));
                    messages->push_back(*read);
                }
                else
                {
                    auto const whole = [](double shown, long top)
                        {
                            return std::isnan(shown) ? 0u : static_cast<uint32_t>(std::clamp(std::lround(shown), 0L, top));
                        };

                    messages->push_back(patchbay::MakeTraceMessage(
                        static_cast<patchbay::TraceMessageKind>(index),
                        0,
                        static_cast<uint8_t>(std::clamp(channel.SelectedIndex(), 0, 15)),
                        whole(number.Value(), 127),
                        whole(value.Value(), 16383),
                        midi2.IsChecked() != nullptr && midi2.IsChecked().Value()));
                }

                if (auto const show = weakShow.lock())
                {
                    (*show)();
                }
            });

        content.Children().Append(patchbay::parts::Card(adder));

        // Holds the list, so its own buttons can draw it again for as long as the choices are shown.
        return [weak, sources, from, group, messages, showList]()
            {
                auto const strong = weak.get();
                auto const index = from.SelectedIndex();

                if (strong == nullptr || strong->m_closing || index < 0 || static_cast<size_t>(index) >= sources.size())
                {
                    return;
                }

                strong->RunTrace(sources[static_cast<size_t>(index)].Id,
                    static_cast<uint8_t>(std::clamp(group.SelectedIndex(), 0, 15)), *messages);
            };
    }

    winrt::fire_and_forget MainWindow::ShowTraceDialogAsync()
    {
        auto strong = get_strong();

        try
        {
            // With docking, the choices are in a pane beside the patch.
            if (m_dockManager != nullptr && !m_closing)
            {
                OpenTracePane();
                co_return;
            }

            auto const dialog = TraceDialog();
            auto const run = BuildTraceChoices(TraceDialogContent(),
                [dialog](bool any) { dialog.IsPrimaryButtonEnabled(any); }, false);

            if (!run)
            {
                if (CurrentPatch() != nullptr)
                {
                    ShowStatus(resources::GetString(L"TraceNothingToTrace"), controls::InfoBarSeverity::Informational);
                }

                co_return;
            }

            dialog.XamlRoot(Content().XamlRoot());

            auto const result = co_await dialog.ShowAsync();

            if (result != controls::ContentDialogResult::Primary || m_closing)
            {
                co_return;
            }

            run();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to trace the messages.")
    }

    _Use_decl_annotations_
    void MainWindow::RunTrace(
        std::wstring const& sourceId,
        uint8_t group,
        std::vector<patchbay::TraceMessage> const& messages) noexcept
    {
        try
        {
            m_traceSourceId = sourceId;
            m_traceGroup = group;
            m_traceMessages = messages;

            // Looked up now: the patch can change while the choices are open.
            auto const* current = CurrentPatch();

            if (current == nullptr)
            {
                return;
            }

            std::vector<patchbay::TraceMessage> grouped{};

            for (auto const& message : m_traceMessages)
            {
                grouped.push_back(patchbay::WithTraceGroup(message, m_traceGroup));
            }

            m_trace = patchbay::TracePatch(*current, m_traceSourceId, grouped);
            m_traceIndex = 0;

            FeedTraceToWatchWindows();
            ShowTraceStep();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to trace the messages.")
    }

    void MainWindow::ShowTraceStep() noexcept
    {
        try
        {
            auto const* patch = CurrentPatch();

            if (patch == nullptr)
            {
                ClearTrace();
                return;
            }

            TraceBar().Severity(controls::InfoBarSeverity::Informational);

            if (m_trace.Outcome != patchbay::TraceOutcome::Traced || m_trace.Steps.empty())
            {
                m_canvas.ClearTrace();

                TraceBar().Title(resources::GetString(L"TraceTitle"));
                TraceBar().Message(resources::GetString(m_trace.Outcome == patchbay::TraceOutcome::DoesNotRoute
                    ? L"TraceDoesNotRoute"
                    : L"TraceNothingFromSource"));
                TraceBar().Severity(controls::InfoBarSeverity::Warning);
                TracePreviousButton().IsEnabled(false);
                TraceNextButton().IsEnabled(false);
                TraceBar().IsOpen(true);
                return;
            }

            m_traceIndex = (std::min)(m_traceIndex, m_trace.Steps.size() - 1);

            auto const& step = m_trace.Steps[m_traceIndex];

            m_canvas.ShowTrace(step.Nodes, step.Links, step.KeptOut);

            patchbay::TraceMessage sent{};

            if (m_traceIndex < m_traceMessages.size())
            {
                sent = patchbay::WithTraceGroup(m_traceMessages[m_traceIndex], m_traceGroup);
            }

            TraceBar().Title(resources::FormatString(L"TraceTitleFormat",
                static_cast<int32_t>(m_traceIndex) + 1,
                static_cast<int32_t>(m_trace.Steps.size()),
                DescribeTraceMessage(sent)));

            auto const endpointName = [patch](std::wstring const& id)
                {
                    auto const* endpoint = patch->FindEndpoint(id);

                    return endpoint == nullptr ? id : endpoint->DisplayName;
                };

            std::wstring keptOut{};

            for (auto const& id : step.KeptOut)
            {
                if (auto const* block = patch->FindBlock(id))
                {
                    if (!keptOut.empty())
                    {
                        keptOut += L", ";
                    }

                    keptOut += patchbay::BlockDisplayName(*block);
                }
            }

            std::wstring text{};

            auto const add = [&text](winrt::hstring const& line)
                {
                    if (!text.empty())
                    {
                        text += L'\n';
                    }

                    text += line;
                };

            for (auto const& arrival : step.Arrivals)
            {
                auto const type = arrival.Message.WordCount == 0 ? 0u : arrival.Message.Words[0] >> 28;

                if (type == 0x0 || type == 0xF)
                {
                    add(resources::FormatString(L"TraceArrivalNoGroupFormat",
                        endpointName(arrival.EndpointId), DescribeTraceMessage(arrival.Message)));
                }
                else
                {
                    add(resources::FormatString(L"TraceArrivalFormat",
                        endpointName(arrival.EndpointId),
                        static_cast<int32_t>((arrival.Message.Words[0] >> 24) & 0x0F) + 1,
                        DescribeTraceMessage(arrival.Message)));
                }
            }

            if (step.Arrivals.empty())
            {
                add(keptOut.empty()
                    ? resources::GetString(L"TraceReachesNothing")
                    : resources::FormatString(L"TraceKeptOutFormat", keptOut));
            }
            else if (!keptOut.empty())
            {
                add(resources::FormatString(L"TraceAlsoKeptOutFormat", keptOut));
            }

            for (auto const& [name, memory] : step.Memories)
            {
                add(resources::FormatString(L"LogicMemoryNowFormat", name,
                    patchbay::DescribeLogicValue(memory, patchbay::LogicUnit::Number)));
            }

            TraceBar().Message(winrt::hstring{ text });
            TracePreviousButton().IsEnabled(m_traceIndex > 0);
            TraceNextButton().IsEnabled(m_traceIndex + 1 < m_trace.Steps.size());
            TraceBar().IsOpen(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the trace.")
    }

    void MainWindow::ClearTrace() noexcept
    {
        try
        {
            m_trace = {};
            m_traceIndex = 0;
            m_canvas.ClearTrace();

            if (auto const bar = TraceBar())
            {
                bar.IsOpen(false);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to put the canvas back after a trace.")
    }

    // ---------------------------------------------------------------- live routing

    _Use_decl_annotations_
    void MainWindow::ShowLiveRouting(bool shown) noexcept
    {
        try
        {
            m_showingLiveRouting = shown;
            m_liveRoutingPaused = false;
            m_liveRoutingCounts.clear();

            if (!shown)
            {
                if (m_liveRoutingTimer != nullptr)
                {
                    m_liveRoutingTimer.Stop();
                }

                return;
            }

            if (m_liveRoutingTimer == nullptr)
            {
                m_liveRoutingTimer = xaml::DispatcherTimer{};
                m_liveRoutingTimer.Tick([weak = get_weak()](auto&&, auto&&)
                    {
                        if (auto strong = weak.get())
                        {
                            strong->OnLiveRoutingTick();
                        }
                    });
            }

            m_liveRoutingTimer.Interval(std::chrono::milliseconds{ LiveRoutingIntervalMilliseconds });

            // What has gone through already is where it starts from, so nothing lights up at once.
            OnLiveRoutingTick();
            m_liveRoutingTimer.Start();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the live routing.")
    }

    void MainWindow::OnLiveRoutingTick() noexcept
    {
        try
        {
            if (m_closing || !m_showingLiveRouting || m_patchKey.empty())
            {
                return;
            }

            // Nobody can see a minimized window, or one put away in the notification area. The
            // timer slows down until it's back, and then starts again from what has gone through
            // by then, so everything that went through meanwhile doesn't light up at once.
            auto const window = m_chrome.WindowHandle();
            auto const hidden = ::IsIconic(window) || !::IsWindowVisible(window);

            if (hidden != m_liveRoutingPaused)
            {
                m_liveRoutingPaused = hidden;
                m_liveRoutingCounts.clear();

                if (m_liveRoutingTimer != nullptr)
                {
                    m_liveRoutingTimer.Interval(std::chrono::milliseconds{
                        hidden ? LiveRoutingPausedIntervalMilliseconds : LiveRoutingIntervalMilliseconds });
                }
            }

            if (hidden)
            {
                return;
            }

            auto const first = m_liveRoutingCounts.empty();
            auto const prefix = m_patchKey + L'|';

            std::vector<std::wstring> lit{};

            for (auto const& [cell, stats] : patchbay::RouteEngine::Current().Stats())
            {
                if (cell.size() <= prefix.size() || cell.compare(0, prefix.size(), prefix) != 0)
                {
                    continue;
                }

                auto const reached = stats.MessagesForwarded + stats.MessagesKeptOut;
                auto const [entry, added] = m_liveRoutingCounts.try_emplace(cell.substr(prefix.size()), reached);

                // A link or step that's new since the last look lights up if anything reached it.
                if (added ? (!first && reached > 0) : reached > entry->second)
                {
                    lit.push_back(entry->first);
                }

                // Counts start again from nothing when the routing is applied again, so this can
                // go down.
                entry->second = reached;
            }

            if (!lit.empty())
            {
                m_canvas.LightUp(lit);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to light up the live routing.")
    }
}
