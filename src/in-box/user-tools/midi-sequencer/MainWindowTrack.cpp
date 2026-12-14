// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DeviceListChoices.h"
#include "SequenceSerializer.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double InspectorWidth = 300.0;

        // The loopback pair Windows MIDI Services sets up. These are endpoint names, matched the
        // way every other saved endpoint is, not text shown by this app.
        constexpr wchar_t const* DefaultLoopbackA = L"Default App Loopback (A)";
        constexpr wchar_t const* DefaultLoopbackB = L"Default App Loopback (B)";

        struct RecordKind
        {
            uint8_t Bit{ 0 };
            wchar_t const* Key{ nullptr };
        };

        // System exclusive has its own flag rather than a bit in Record.
        constexpr uint8_t SystemExclusiveChip = 0;

        constexpr std::array<RecordKind, 6> RecordKindChoices{ {
            { seq::RecordNotes, L"RecordKindNotes" },
            { seq::RecordControllers, L"RecordKindControllers" },
            { seq::RecordPitchBend, L"RecordKindPitchBend" },
            { seq::RecordPressure, L"RecordKindPressure" },
            { seq::RecordProgram, L"RecordKindProgram" },
            { SystemExclusiveChip, L"RecordKindSystemExclusive" } } };

        int32_t FirstChannel(uint16_t channels) noexcept
        {
            if (channels == seq::AllChannels || channels == 0)
            {
                return -1;
            }

            for (int32_t channel = 0; channel < 16; ++channel)
            {
                if ((channels & (1u << channel)) != 0)
                {
                    return channel;
                }
            }

            return -1;
        }
    }

    _Use_decl_annotations_
    void MainWindow::ShowInspector(std::wstring const& trackId) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || track->IsFolder)
            {
                return;
            }

            m_inspectorTrackId = trackId;
            InspectorColumn().Width(xaml::GridLength{ InspectorWidth, xaml::GridUnitType::Pixel });
            TrackInspector().Visibility(xaml::Visibility::Visible);

            RefreshInspector();
            OnArrangeSizeChanged();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the track setup.")
    }

    // Track setup, while it's open, shows the track selected last, by its name or by one of its
    // clips, so what's changed there is that track's. A name being typed for the track it showed
    // goes to that track first.
    void MainWindow::FollowSelectionInInspector() noexcept
    {
        try
        {
            if (m_inspectorTrackId.empty() || m_selectedTrackId.empty() || m_selectedTrackId == m_inspectorTrackId ||
                TrackInspector().Visibility() != xaml::Visibility::Visible)
            {
                return;
            }

            auto const track = seq::FindTrack(m_doc, m_selectedTrackId);

            if (track == nullptr || track->IsFolder)
            {
                return;
            }

            if (input::FocusManager::GetFocusedElement(Content().XamlRoot()) == TrackNameBox())
            {
                OnTrackNameCommitted(nullptr, nullptr);
            }

            ShowInspector(m_selectedTrackId);

            // The box keeps what's typed while it has focus; it shows the new track's name, so
            // losing focus later doesn't rename it.
            m_inspectorUpdating = true;
            TrackNameBox().Text(winrt::hstring{ track->Name });
            m_inspectorUpdating = false;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the selected track's setup.")
    }

    void MainWindow::HideInspector() noexcept
    {
        try
        {
            m_inspectorTrackId.clear();
            TrackInspector().Visibility(xaml::Visibility::Collapsed);
            InspectorColumn().Width(xaml::GridLength{ 0, xaml::GridUnitType::Pixel });
            OnArrangeSizeChanged();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hide the track setup.")
    }

    void MainWindow::RefreshInspector() noexcept
    {
        if (m_inspectorTrackId.empty())
        {
            return;
        }

        try
        {
            auto const track = seq::FindTrack(m_doc, m_inspectorTrackId);

            if (track == nullptr || track->IsFolder)
            {
                HideInspector();
                return;
            }

            m_inspectorUpdating = true;

            InspectorTitle().Text(winrt::hstring{ track->Name });

            // Don't fight the person typing.
            if (input::FocusManager::GetFocusedElement(Content().XamlRoot()) != TrackNameBox())
            {
                TrackNameBox().Text(winrt::hstring{ track->Name });
            }

            TrackPinToggle().IsChecked(track->Pinned);

            // Swatches. The ten and the custom color, 20 wide and 4 apart, are 260 across: inside
            // the body's 271, clear of the scroll bar that draws over its right edge.
            TrackSwatches().Children().Clear();
            TrackSwatches().Spacing(4);

            auto const& swatches = seq::TrackColorSwatches();

            for (size_t i = 0; i < swatches.size(); ++i)
            {
                auto const swatch = swatches[i];
                auto const selected = swatch == track->Color;

                controls::Button button{};
                button.Width(20);
                button.Height(20);
                button.MinWidth(0);
                button.MinHeight(0);
                button.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                button.CornerRadius(xaml::CornerRadius{ 10, 10, 10, 10 });
                button.Background(BrushFor(seq::FromRgb(swatch)));
                button.BorderThickness(xaml::Thickness{ selected ? 2.0 : 1.0, selected ? 2.0 : 1.0, selected ? 2.0 : 1.0, selected ? 2.0 : 1.0 });
                button.BorderBrush(BrushFor(selected ? m_palette.Text : m_palette.StrokeStrong));

                auto const name = res::GetString(std::wstring{ L"SwatchName" } + std::to_wstring(i));
                automation::AutomationProperties::SetName(button, name);
                controls::ToolTipService::SetToolTip(button, winrt::box_value(name));

                button.Click([weak = get_weak(), swatch](auto&&, auto&&)
                {
                    auto strong = weak.get();

                    if (!strong)
                    {
                        return;
                    }

                    auto const id = strong->m_inspectorTrackId;

                    strong->EditTracks(std::wstring{ res::GetString(L"UndoColor") }, [&](seq::Sequence& doc)
                    {
                        if (auto t = seq::FindTrack(doc, id); t != nullptr)
                        {
                            t->Color = swatch;
                        }
                    });
                });

                TrackSwatches().Children().Append(button);
            }

            // Any other color: shown filled when the track has one of its own.
            {
                auto const own = std::find(swatches.begin(), swatches.end(), track->Color) == swatches.end();

                controls::Button button{};
                button.Width(20);
                button.Height(20);
                button.MinWidth(0);
                button.MinHeight(0);
                button.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                button.CornerRadius(xaml::CornerRadius{ 10, 10, 10, 10 });
                button.BorderThickness(xaml::Thickness{ own ? 2.0 : 1.0, own ? 2.0 : 1.0, own ? 2.0 : 1.0, own ? 2.0 : 1.0 });
                button.BorderBrush(BrushFor(own ? m_palette.Text : m_palette.StrokeStrong));

                if (own)
                {
                    button.Background(BrushFor(seq::FromRgb(track->Color)));
                }
                else
                {
                    controls::FontIcon plus{};
                    plus.Glyph(L"\uE710");
                    plus.FontSize(10);
                    button.Content(plus);
                }

                auto const name = res::GetString(L"MenuCustomColor");
                automation::AutomationProperties::SetName(button, name);
                controls::ToolTipService::SetToolTip(button, winrt::box_value(name));

                button.Click([weak = get_weak()](foundation::IInspectable const& sender, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->ShowTrackColorPicker(strong->m_inspectorTrackId, sender.as<xaml::UIElement>(), std::nullopt);
                    }
                });

                TrackSwatches().Children().Append(button);
            }

            // Recording
            FillEndpointCombo(SourceEndpointCombo(), true, track->Source.Endpoint);
            FillGroupCombo(SourceGroupCombo(), true, track->Source.Endpoint, track->Source.Group, true);
            FillChannelCombo(SourceChannelCombo(), FirstChannel(track->Source.Channels), true);

            // Built once and then only updated, so a chip keeps keyboard focus when it's toggled.
            if (RecordKinds().Children().Size() == 0)
            {
                auto const style = RootGrid().Resources().Lookup(winrt::box_value(L"ChipToggleStyle")).as<xaml::Style>();

                for (auto const& kind : RecordKindChoices)
                {
                    primitives::ToggleButton chip{};
                    chip.Style(style);
                    chip.Content(winrt::box_value(res::GetString(kind.Key)));
                    chip.Tag(winrt::box_value(static_cast<int32_t>(kind.Bit)));

                    auto const changed = [weak = get_weak(), bit = kind.Bit](foundation::IInspectable const& sender, auto&&)
                    {
                        auto strong = weak.get();
                        auto const toggle = sender.try_as<primitives::ToggleButton>();

                        if (!strong || toggle == nullptr || strong->m_inspectorUpdating)
                        {
                            return;
                        }

                        auto const on = toggle.IsChecked() != nullptr && toggle.IsChecked().GetBoolean();
                        auto const id = strong->m_inspectorTrackId;

                        strong->EditTracks(std::wstring{ res::GetString(L"UndoChangeSource") }, [&](seq::Sequence& doc)
                        {
                            if (auto t = seq::FindTrack(doc, id); t != nullptr)
                            {
                                if (bit == SystemExclusiveChip)
                                {
                                    t->Source.SystemExclusive = on;
                                }
                                else
                                {
                                    t->Source.Record = on ? static_cast<uint8_t>(t->Source.Record | bit) : static_cast<uint8_t>(t->Source.Record & ~bit);
                                }
                            }
                        });
                    };

                    chip.Checked(changed);
                    chip.Unchecked(changed);
                    RecordKinds().Children().Append(chip);
                }
            }

            for (auto const& child : RecordKinds().Children())
            {
                if (auto const chip = child.try_as<primitives::ToggleButton>(); chip != nullptr)
                {
                    auto const bit = static_cast<uint8_t>(winrt::unbox_value_or<int32_t>(chip.Tag(), 0));
                    chip.IsChecked(bit == SystemExclusiveChip ? track->Source.SystemExclusive : (track->Source.Record & bit) != 0);
                }
            }

            EchoSwitch().IsOn(track->Source.Echo);
            FillKeepNotesChoices(track->Source.KeepNotes);

            // Playing
            FillEndpointCombo(DestinationEndpointCombo(), false, track->Destination.Endpoint);
            FillGroupCombo(DestinationGroupCombo(), false, track->Destination.Endpoint, track->Destination.Group, false);
            FillChannelCombo(DestinationChannelCombo(), track->Destination.Channel, true);

            UpdateDeviceDescriptions();
            UpdateProtocolNote();
            UpdatePlaybackOffset(*track);
            FollowsIntensitySwitch().IsOn(track->FollowsIntensity);
            TrackEffectsSwitch().IsOn(track->Effects);
            FillMuteGroupChoices(MuteGroupCombo(), track->MuteGroup);

            // The sound, and the other start-up messages in words.
            UpdateSoundSection();

            m_inspectorUpdating = false;
        }
        catch (...)
        {
            m_inspectorUpdating = false;
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MainWindow::FillEndpointCombo(controls::ComboBox const& combo, bool sources, seq::EndpointRef const& selected)
    {
        auto const items = winrt::single_threaded_observable_vector<foundation::IInspectable>();

        items.Append(midiapp::MakeChoice(res::GetString(sources ? L"NoSourceChoice" : L"NoDestinationChoice"), seq::NoEndpointChoice));

        int32_t selectedIndex{ 0 };
        auto const selectedId = selected.IsEmpty() ? std::wstring{} : m_directory->ResolveId(selected);
        auto found = selected.IsEmpty();

        for (auto const& summary : m_directory->Snapshot())
        {
            auto const& live = summary.Live;
            auto const count = sources ? live.SourceGroupCount() : live.DestinationGroupCount();

            if (count <= 0 || live.EndpointDeviceId.empty())
            {
                continue;
            }

            if (!selectedId.empty() && midiapp::EndpointIdsMatch(winrt::hstring{ selectedId }, winrt::hstring{ live.EndpointDeviceId }))
            {
                selectedIndex = static_cast<int32_t>(items.Size());
                found = true;
            }

            midiapp::AppendEndpointChoice(items, live.Name, live.EndpointDeviceId, summary.PicturePath);
            m_deviceDescriptions[live.EndpointDeviceId] = live.Description;
        }

        // A saved device that isn't here still shows, so the choice isn't lost by looking at it.
        if (!found)
        {
            auto const name = selected.Name.empty() ? std::wstring{ res::GetString(L"UnknownEndpoint") } : selected.Name;
            selectedIndex = static_cast<int32_t>(items.Size());
            items.Append(midiapp::MakeKeyedChoice(name + L" " + std::wstring{ res::GetString(L"NotConnectedSuffix") }, selected.Name, seq::SavedEndpointChoice));
        }

        // Once for each list, the first time it's filled.
        if (combo.ItemsSource() == nullptr)
        {
            ShowDeviceDescriptions(combo);
        }

        combo.ItemsSource(items);
        combo.SelectedIndex(selectedIndex);
    }

    // The shared EndpointChoice carries no description, so the list's items get theirs as
    // tooltips when it opens, once their containers are made.
    _Use_decl_annotations_
    void MainWindow::ShowDeviceDescriptions(controls::ComboBox const& combo) noexcept
    {
        try
        {
            combo.DropDownOpened([weak = get_weak()](foundation::IInspectable const& sender, foundation::IInspectable const&)
            {
                try
                {
                    auto const list = sender.as<controls::ComboBox>();

                    list.DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak, weakList = winrt::make_weak(list)]()
                    {
                        try
                        {
                            auto const strong = weak.get();
                            auto const current = weakList.get();

                            if (!strong || !current)
                            {
                                return;
                            }

                            auto const items = current.Items();

                            for (uint32_t index = 0; index < items.Size(); ++index)
                            {
                                auto const choice = items.GetAt(index).try_as<appshared::EndpointChoice>();
                                auto const container = choice != nullptr ? current.ContainerFromIndex(static_cast<int32_t>(index)) : nullptr;

                                if (container == nullptr)
                                {
                                    continue;
                                }

                                auto const found = strong->m_deviceDescriptions.find(std::wstring{ choice.EndpointDeviceId() });
                                auto const description = found != strong->m_deviceDescriptions.end() ? found->second : std::wstring{};

                                // Null rather than empty, so no empty tooltip shows.
                                controls::ToolTipService::SetToolTip(container, description.empty() ? nullptr : winrt::box_value(winrt::hstring{ description }));
                            }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to show the device descriptions.")
                    });
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to show the device descriptions.")
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the device descriptions.")
    }

    _Use_decl_annotations_
    void MainWindow::FillGroupCombo(controls::ComboBox const& combo, bool sources, seq::EndpointRef const& endpoint, int32_t selected, bool allowAny)
    {
        auto const items = winrt::single_threaded_observable_vector<foundation::IInspectable>();
        int32_t selectedIndex{ 0 };

        if (allowAny)
        {
            items.Append(midiapp::MakeChoice(res::GetString(L"AnyGroup"), -1));
        }

        auto const live = m_directory->Resolve(endpoint);
        auto const off = GroupsTurnedOff(endpoint, !sources);

        for (int32_t group = 0; group < 16; ++group)
        {
            auto present = true;
            std::wstring name{};

            if (live.has_value())
            {
                present = sources ? live->Live.SourceGroups[group] : live->Live.DestinationGroups[group];
                name = live->Live.GroupName(group, sources);
            }

            // Only the groups the device has, and whatever was saved.
            if (!present && group != selected)
            {
                continue;
            }

            if (group == selected)
            {
                selectedIndex = static_cast<int32_t>(items.Size());
            }

            auto text = std::wstring{ res::FormatString(L"GroupChoiceFormat", group + 1) };

            if (!name.empty())
            {
                text += L" \u00B7 " + name;
            }

            if ((off & (1u << group)) != 0)
            {
                text += L" " + std::wstring{ res::GetString(L"TurnedOffSuffix") };
            }

            items.Append(midiapp::MakeChoice(winrt::hstring{ text }, group));
        }

        combo.ItemsSource(items);
        combo.SelectedIndex(items.Size() > 0 ? selectedIndex : -1);
    }

    _Use_decl_annotations_
    void MainWindow::FillChannelCombo(controls::ComboBox const& combo, int32_t selected, bool allowAny)
    {
        auto const items = winrt::single_threaded_observable_vector<foundation::IInspectable>();
        int32_t selectedIndex{ 0 };

        // The destination's box shares a row with the group, so it gets the short names.
        auto const format = combo == DestinationChannelCombo() ? L"ChannelShortFormat" : L"ChannelChoiceFormat";

        if (allowAny)
        {
            auto const key = combo == SourceChannelCombo() ? L"AnyChannel" : L"KeepChannel";
            items.Append(midiapp::MakeChoice(res::GetString(key), -1));
        }

        for (int32_t channel = 0; channel < 16; ++channel)
        {
            if (channel == selected)
            {
                selectedIndex = static_cast<int32_t>(items.Size());
            }

            items.Append(midiapp::MakeChoice(res::FormatString(format, channel + 1), channel));
        }

        combo.ItemsSource(items);
        combo.SelectedIndex(selectedIndex);
    }

    void MainWindow::UpdateProtocolNote() noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, m_inspectorTrackId);

            if (track == nullptr || track->Destination.Endpoint.IsEmpty())
            {
                ProtocolNote().Text(L"");
                return;
            }

            auto const summary = m_directory->Resolve(track->Destination.Endpoint);

            if (!summary.has_value())
            {
                ProtocolNote().Text(res::GetString(L"ProtocolNoteMissing"));
                return;
            }

            auto const info = m_directory->Lookup(track->Destination.Endpoint, track->Destination.Group);
            auto midi2 = info.SpeaksMidi2;

            if (track->Destination.Protocol == seq::ProtocolChoice::Midi1)
            {
                midi2 = false;
            }
            else if (track->Destination.Protocol == seq::ProtocolChoice::Midi2)
            {
                midi2 = true;
            }

            std::wstring note{ res::GetString(midi2 ? L"ProtocolNoteMidi2" : L"ProtocolNoteMidi1") };

            if (summary->OffsetMicroseconds > 0)
            {
                auto milliseconds = std::format(L"{:.1f}", summary->OffsetMicroseconds / 1000.0);

                if (milliseconds.ends_with(L".0"))
                {
                    milliseconds.resize(milliseconds.size() - 2);
                }

                note += L" ";
                note += res::FormatString(m_directory->ApplyOffsets() ? L"ProtocolNoteOffsetFormat" : L"ProtocolNoteOffsetOffFormat", milliseconds);
            }

            ProtocolNote().Text(winrt::hstring{ note });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to describe the protocol.")
    }

    // ---------------------------------------------------------------- inspector events

    _Use_decl_annotations_
    void MainWindow::OnInspectorCloseClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        HideInspector();
    }

    _Use_decl_annotations_
    void MainWindow::OnTrackNameCommitted(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_inspectorUpdating || m_inspectorTrackId.empty())
            {
                return;
            }

            std::wstring text{ TrackNameBox().Text() };
            auto const first = text.find_first_not_of(L" \t");
            auto const last = text.find_last_not_of(L" \t");
            text = first == std::wstring::npos ? std::wstring{} : text.substr(first, last - first + 1);

            auto const track = seq::FindTrack(m_doc, m_inspectorTrackId);

            if (track == nullptr || text.empty() || text == track->Name)
            {
                if (track != nullptr)
                {
                    TrackNameBox().Text(winrt::hstring{ track->Name });
                }

                return;
            }

            auto const id = m_inspectorTrackId;

            EditTracks(std::wstring{ res::GetString(L"UndoRenameTrack") }, [&](seq::Sequence& doc)
            {
                if (auto t = seq::FindTrack(doc, id); t != nullptr)
                {
                    t->Name = text.substr(0, 100);
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to rename the track.")
    }

    _Use_decl_annotations_
    void MainWindow::OnTrackNameKeyDown(foundation::IInspectable const& sender, input::KeyRoutedEventArgs const& args)
    {
        if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
        {
            OnTrackNameCommitted(sender, nullptr);
            args.Handled(true);
        }
        else if (args.Key() == winrt::Windows::System::VirtualKey::Escape)
        {
            if (auto const track = seq::FindTrack(m_doc, m_inspectorTrackId); track != nullptr)
            {
                TrackNameBox().Text(winrt::hstring{ track->Name });
            }

            args.Handled(true);
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnTrackPinClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        if (m_inspectorUpdating)
        {
            return;
        }

        auto const id = m_inspectorTrackId;
        auto const pinned = TrackPinToggle().IsChecked().GetBoolean();

        EditTracks(std::wstring{ res::GetString(L"UndoPin") }, [&](seq::Sequence& doc)
        {
            if (auto t = seq::FindTrack(doc, id); t != nullptr)
            {
                t->Pinned = pinned;
            }
        });
    }

    _Use_decl_annotations_
    void MainWindow::OnSourceChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_inspectorUpdating || m_inspectorTrackId.empty())
            {
                return;
            }

            auto const track = seq::FindTrack(m_doc, m_inspectorTrackId);

            if (track == nullptr)
            {
                return;
            }

            auto source = track->Source;

            if (auto const choice = SourceEndpointCombo().SelectedItem(); choice != nullptr)
            {
                // The not-connected entry keeps the saved device.
                source.Endpoint = seq::EndpointFromChoice(choice, track->Source.Endpoint);
            }

            // A new device starts on any group.
            if (sender == SourceEndpointCombo())
            {
                source.Group = -1;
            }
            else if (auto const group = SourceGroupCombo().SelectedItem().try_as<appshared::NamedChoice>(); group != nullptr)
            {
                source.Group = static_cast<int8_t>(std::clamp(group.Value(), -1, 15));
            }

            if (auto const channel = SourceChannelCombo().SelectedItem().try_as<appshared::NamedChoice>(); channel != nullptr)
            {
                source.Channels = channel.Value() < 0 ? seq::AllChannels : static_cast<uint16_t>(1u << std::clamp(channel.Value(), 0, 15));
            }

            if (source == track->Source)
            {
                return;
            }

            auto const id = m_inspectorTrackId;

            EditTracks(std::wstring{ res::GetString(L"UndoChangeSource") }, [&](seq::Sequence& doc)
            {
                if (auto t = seq::FindTrack(doc, id); t != nullptr)
                {
                    t->Source = source;
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change where the track records from.")
    }

    _Use_decl_annotations_
    void MainWindow::OnEchoToggled(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        if (m_inspectorUpdating || m_inspectorTrackId.empty())
        {
            return;
        }

        auto const id = m_inspectorTrackId;
        auto const echo = EchoSwitch().IsOn();

        auto const track = seq::FindTrack(m_doc, id);

        if (track == nullptr || track->Source.Echo == echo)
        {
            return;
        }

        EditTracks(std::wstring{ res::GetString(L"UndoChangeSource") }, [&](seq::Sequence& doc)
        {
            if (auto t = seq::FindTrack(doc, id); t != nullptr)
            {
                t->Source.Echo = echo;
            }
        });
    }

    _Use_decl_annotations_
    void MainWindow::OnRecordFromKeyboardClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, m_inspectorTrackId);

            if (track == nullptr)
            {
                return;
            }

            // Record from side B, and play MIDI Keyboard into side A (design section 6).
            std::optional<midiapp::LiveEndpoint> sideA{};
            std::optional<midiapp::LiveEndpoint> sideB{};

            for (auto const& summary : m_directory->Snapshot())
            {
                if (_wcsicmp(summary.Live.Name.c_str(), DefaultLoopbackA) == 0)
                {
                    sideA = summary.Live;
                }
                else if (_wcsicmp(summary.Live.Name.c_str(), DefaultLoopbackB) == 0)
                {
                    sideB = summary.Live;
                }
            }

            if (!sideA.has_value() || !sideB.has_value())
            {
                ShowMessage(res::GetString(L"LoopbackMissing"));
                return;
            }

            auto const id = m_inspectorTrackId;
            auto const channel = track->Destination.Channel;

            // The keyboard plays into the loopback, but its program names come from the device
            // the track plays to.
            auto const programsFrom = m_directory->ResolveId(track->Destination.Endpoint);
            auto const programsGroup = track->Destination.Group;

            EditTracks(std::wstring{ res::GetString(L"UndoChangeSource") }, [&](seq::Sequence& doc)
            {
                if (auto t = seq::FindTrack(doc, id); t != nullptr)
                {
                    t->Source.Endpoint = seq::EndpointDirectory::MakeRef(*sideB);
                    t->Source.Group = -1;
                    t->Source.Channels = seq::AllChannels;
                }
            });

            m_armed.insert(id);
            UpdateEchoRoutes();
            PrepareConnectionsAsync();
            RebuildHeaders();

            LaunchKeyboard(sideA->EndpointDeviceId, 0, channel, programsFrom, programsGroup);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to record from MIDI Keyboard.")
    }

    _Use_decl_annotations_
    void MainWindow::OnDestinationChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const&)
    {
        try
        {
            if (m_inspectorUpdating || m_inspectorTrackId.empty())
            {
                return;
            }

            auto const track = seq::FindTrack(m_doc, m_inspectorTrackId);

            if (track == nullptr)
            {
                return;
            }

            auto destination = track->Destination;

            if (auto const choice = DestinationEndpointCombo().SelectedItem(); choice != nullptr)
            {
                destination.Endpoint = seq::EndpointFromChoice(choice, track->Destination.Endpoint);
            }

            if (sender == DestinationEndpointCombo())
            {
                // A new device starts on its first group, on a channel nothing else there uses.
                destination.Group = 0;

                if (auto const live = m_directory->Resolve(destination.Endpoint); live.has_value())
                {
                    for (uint8_t group = 0; group < 16; ++group)
                    {
                        if (live->Live.DestinationGroups[group])
                        {
                            destination.Group = group;
                            break;
                        }
                    }
                }

                if (!(destination.Endpoint == track->Destination.Endpoint))
                {
                    destination.Channel = destination.Endpoint.IsEmpty() ? 0 : seq::NextFreeChannel(m_doc, destination.Endpoint, destination.Group);
                }
            }
            else
            {
                if (auto const group = DestinationGroupCombo().SelectedItem().try_as<appshared::NamedChoice>(); group != nullptr)
                {
                    destination.Group = static_cast<uint8_t>(std::clamp(group.Value(), 0, 15));
                }

                if (auto const channel = DestinationChannelCombo().SelectedItem().try_as<appshared::NamedChoice>(); channel != nullptr)
                {
                    destination.Channel = static_cast<int8_t>(std::clamp(channel.Value(), -1, 15));
                }
            }

            if (destination == track->Destination)
            {
                return;
            }

            auto const id = m_inspectorTrackId;

            EditTracks(std::wstring{ res::GetString(L"UndoChangeDestination") }, [&](seq::Sequence& doc)
            {
                if (auto t = seq::FindTrack(doc, id); t != nullptr)
                {
                    t->Destination = destination;
                }
            });

            RefreshEndpoints();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change where the track plays.")
    }

    _Use_decl_annotations_
    void MainWindow::OnTrySoundClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, m_inspectorTrackId);

            if (track == nullptr)
            {
                return;
            }

            LaunchKeyboard(m_directory->ResolveId(track->Destination.Endpoint), track->Destination.Group, track->Destination.Channel);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open MIDI Keyboard.")
    }
}
