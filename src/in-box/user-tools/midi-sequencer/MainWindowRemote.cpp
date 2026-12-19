// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BackgroundWork.h"
#include "DialogParts.h"
#include "GlassLayoutWriter.h"
#include "Intensity.h"
#include "RemoteControl.h"
#include "SettingsStatePage.h"
#include "StringResources.h"

#include <fstream>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace dialogparts;

    namespace
    {
        constexpr auto RemoteInterval = std::chrono::milliseconds{ 100 };

        // A surface whose SDK can't say it connected gets everything this often, in timer ticks.
        constexpr uint32_t RemoteResendTicks = 40;

        std::wstring NewGuidText()
        {
            GUID guid{};

            if (FAILED(::CoCreateGuid(&guid)))
            {
                return {};
            }

            return std::format(L"{:08x}-{:04x}-{:04x}-{:02x}{:02x}-{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}",
                guid.Data1, guid.Data2, guid.Data3,
                guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3], guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);
        }

        std::wstring UtcNowText()
        {
            auto const now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
            return std::format(L"{:%Y-%m-%dT%H:%M:%SZ}", now);
        }

        // A file name can't hold some characters a sequence name can.
        std::wstring SafeFileName(std::wstring name)
        {
            for (auto& c : name)
            {
                if (c < 0x20 || std::wstring_view{ L"<>:\"/\\|?*" }.find(c) != std::wstring_view::npos)
                {
                    c = L'_';
                }
            }

            return name;
        }
    }

    // ---------------------------------------------------------------- the endpoint

    winrt::fire_and_forget MainWindow::StartRemoteControlAsync()
    {
        auto strong = get_strong();

        try
        {
            if (m_session == nullptr || m_remote != nullptr || m_remoteStarting || m_closing)
            {
                co_return;
            }

            m_remoteStarting = true;

            // The endpoint turned off just before has to be gone first: the new one has its id.
            if (auto closing = std::exchange(m_remoteClosing, nullptr); closing != nullptr)
            {
                try
                {
                    co_await closing;
                }
                catch (...)
                {
                }

                if (m_closing || !seq::AppSettings::Current().RemoteControlEnabled())
                {
                    m_remoteStarting = false;
                    co_return;
                }
            }

            auto remote = std::make_shared<seq::RemoteEndpoint>(m_session);
            auto const name = std::wstring{ res::GetString(L"RemoteEndpointName") };
            auto const description = std::wstring{ res::GetString(L"RemoteEndpointDescription") };
            auto const blockName = std::wstring{ res::GetString(L"RemoteBlockName") };
            auto const weak = get_weak();
            auto const queue = DispatcherQueue();
            auto opened = false;

            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                opened = remote->Open(name, description, blockName,
                    [weak, queue](uint32_t const* words, uint8_t count)
                    {
                        std::array<uint32_t, 4> copy{};
                        std::copy_n(words, std::min<uint8_t>(count, 4), copy.begin());

                        queue.TryEnqueue([weak, copy, count]()
                        {
                            if (auto window = weak.get())
                            {
                                window->OnRemoteMessage(copy.data(), count);
                            }
                        });
                    },
                    [weak, queue]()
                    {
                        queue.TryEnqueue([weak]()
                        {
                            if (auto window = weak.get())
                            {
                                window->m_remoteShown.reset();
                            }
                        });
                    });
            });

            m_remoteStarting = false;

            // Turned off, or closing, while it was being made.
            if (m_closing || !seq::AppSettings::Current().RemoteControlEnabled())
            {
                co_await ::midisequencer::RunOnBackgroundAsync([remote]() { remote->Close(); });
                co_return;
            }

            if (!opened)
            {
                ShowMessage(res::GetString(L"RemoteUnavailable"));
                co_return;
            }

            m_remote = remote;
            m_remoteShown.reset();
            m_remoteTicks = 0;

            if (m_remoteTimer == nullptr)
            {
                m_remoteTimer = xaml::DispatcherTimer{};
                m_remoteTimer.Interval(RemoteInterval);
                m_remoteTimer.Tick([weak](auto&&, auto&&)
                {
                    if (auto window = weak.get())
                    {
                        window->UpdateRemoteFeedback();
                    }
                });
            }

            m_remoteTimer.Start();
            UpdateRemoteFeedback();
            ShowMessage(res::FormatString(L"RemoteOnFormat", name));
        }
        catch (...)
        {
            m_remoteStarting = false;
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void MainWindow::StopRemoteControl(bool inBackground) noexcept
    {
        try
        {
            if (m_remoteTimer != nullptr)
            {
                m_remoteTimer.Stop();
            }

            if (auto remote = std::exchange(m_remote, nullptr); remote != nullptr)
            {
                if (inBackground)
                {
                    m_remoteClosing = ::midisequencer::RunOnBackgroundAsync([remote]() { remote->Close(); });
                }
                else
                {
                    remote->Close();
                }
            }

            m_remoteShown.reset();

            // A surface that goes away can't let go of an effect, a mute or a solo it holds.
            if (!m_closing)
            {
                ReleaseEffects(seq::EffectSource::Remote);
                ReleaseHeldMuteSolo(seq::MomentarySource::Remote);
            }
        }
        catch (...)
        {
        }
    }

    // ---------------------------------------------------------------- what comes in

    _Use_decl_annotations_
    void MainWindow::OnRemoteMessage(uint32_t const* words, uint8_t wordCount) noexcept
    {
        try
        {
            // A controller learned for a generator's setting, or one Learn is waiting for, before the
            // map (MainWindowLiveControls.cpp).
            if (!m_closing && m_remote != nullptr && HearRemoteControls(words, wordCount))
            {
                return;
            }

            auto const command = seq::ParseRemoteMessage(words, wordCount);

            if (!command.has_value() || m_closing || m_remote == nullptr)
            {
                return;
            }

            auto const order = seq::RemoteTrackOrder(m_doc);
            auto const trackId = command->Track < order.size() ? order[command->Track] : std::wstring{};

            auto const forTrack =
                command->Action == seq::RemoteAction::LaunchSlot || command->Action == seq::RemoteAction::StopTrack ||
                command->Action == seq::RemoteAction::TrackToTimeline || command->Action == seq::RemoteAction::Mute ||
                command->Action == seq::RemoteAction::Solo || command->Action == seq::RemoteAction::Arm ||
                command->Action == seq::RemoteAction::Transpose || command->Action == seq::RemoteAction::Freeze;

            if (forTrack && trackId.empty())
            {
                return;
            }

            switch (command->Action)
            {
            case seq::RemoteAction::LaunchSlot:
                LaunchSlot(trackId, command->Scene);
                break;

            case seq::RemoteAction::StopTrack:
                if (m_engine != nullptr)
                {
                    m_engine->StopTrack(trackId, LaunchQuantize());
                    RefreshLaunchViews();
                }
                break;

            case seq::RemoteAction::TrackToTimeline:
                if (m_engine != nullptr)
                {
                    m_engine->ReturnToTimeline(trackId, LaunchQuantize());
                    RefreshLaunchViews();
                }
                break;

            case seq::RemoteAction::Mute:
            case seq::RemoteAction::Solo:
            {
                auto const track = seq::FindTrack(m_doc, trackId);
                auto const mute = command->Action == seq::RemoteAction::Mute;

                // A surface sends its switch's state; only a change is an edit to undo.
                if (track != nullptr && (mute ? track->Muted : track->Soloed) != command->On)
                {
                    ToggleTrackFlag(trackId, mute ? L'M' : L'S', command->On);
                }
                break;
            }

            case seq::RemoteAction::MomentaryMute:
            case seq::RemoteAction::MomentarySolo:
                // Held while 64 and up (design section 76, MainWindowMuteGroups.cpp).
                HoldTrackFlag(trackId, command->Action == seq::RemoteAction::MomentaryMute ? L'M' : L'S', seq::MomentarySource::Remote, command->On);
                break;

            case seq::RemoteAction::Arm:
                if (m_armed.contains(trackId) != command->On)
                {
                    ToggleTrackFlag(trackId, L'R', command->On);
                }
                break;

            case seq::RemoteAction::Transpose:
                // Like mute and solo, only a change is an edit to undo.
                if (auto const track = seq::FindTrack(m_doc, trackId); track != nullptr && !track->IsFolder && track->Transpose != command->On)
                {
                    ToggleTrackFlag(trackId, L'T', command->On);
                }
                break;

            case seq::RemoteAction::Freeze:
                // The generators the track plays now (design section 72). A surface sends its switch's state.
                if (TrackFrozen(trackId) != command->On)
                {
                    FreezeTrack(trackId, command->On);
                }
                break;

            case seq::RemoteAction::LiveTranspose:
                SetLiveTransposeOn(!m_doc.LiveTranspose);
                break;

            case seq::RemoteAction::Intensity:
            case seq::RemoteAction::Variation:
            {
                // Intensity and Variation (design section 75), from the bottom of the travel to the top.
                auto const target = command->Action == seq::RemoteAction::Intensity ? seq::SequenceControlIntensity : seq::SequenceControlVariation;
                seq::HeardController const heard{ 0, seq::RemoteSequenceChannel, 0, command->Value, command->Wide };
                SetSequenceControl(target, seq::ScaleController(heard, *seq::SequenceControlRange(target)));
                break;
            }

            case seq::RemoteAction::Effect:
                // Held while the note is on (MainWindowEffects.cpp).
                if (command->Effect < seq::PerformanceEffectCount)
                {
                    HoldEffect(static_cast<seq::PerformanceEffect>(command->Effect), seq::EffectSource::Remote, command->On);
                }
                break;

            case seq::RemoteAction::LaunchScene:
                LaunchScene(command->Scene);
                break;

            case seq::RemoteAction::StopAll:
                if (m_engine != nullptr)
                {
                    for (auto const& id : order)
                    {
                        m_engine->StopTrack(id, LaunchQuantize());
                    }

                    RefreshLaunchViews();
                }
                break;

            case seq::RemoteAction::AllToTimeline:
                if (m_engine != nullptr)
                {
                    m_engine->ReturnToTimeline(std::wstring{}, LaunchQuantize());
                    RefreshLaunchViews();
                }
                break;

            case seq::RemoteAction::Play:
                if (m_engine != nullptr && !m_engine->IsPlaying())
                {
                    InvokeApplicationCommand(L"transport.playStop", commandkit::Source::Other,
                        seq::ApplicationCommandArguments{ .On = true });
                }
                break;

            case seq::RemoteAction::Stop:
                InvokeApplicationCommand(L"transport.stop", commandkit::Source::Other);
                break;

            case seq::RemoteAction::Record:
                InvokeApplicationCommand(L"record.record", commandkit::Source::Other);
                break;

            case seq::RemoteAction::Loop:
                LoopToggle().IsChecked(!(LoopToggle().IsChecked() != nullptr && LoopToggle().IsChecked().GetBoolean()));
                ApplyEngineSettings();
                InvalidateArrange();
                break;

            case seq::RemoteAction::Metronome:
            {
                auto const on = !(MetronomeToggle().IsChecked() != nullptr && MetronomeToggle().IsChecked().GetBoolean());
                MetronomeToggle().IsChecked(on);
                seq::AppSettings::Current().MetronomeEnabled(on);
                ApplyEngineSettings();
                PrepareConnectionsAsync();
                UpdateTransport();
                CheckSettingsStatePages();
                break;
            }

            case seq::RemoteAction::GoToStart:
                SetPosition(0);
                ScrollToTick(0);
                break;

            case seq::RemoteAction::SetlistNext:
            case seq::RemoteAction::SetlistPrevious:
                // The setlist (MainWindowSetlist.cpp, design section 79).
                StepSetlist(command->Action == seq::RemoteAction::SetlistNext);
                break;

            case seq::RemoteAction::RecallState:
                // Performance states 1 to 8 (MainWindowPerformanceStates.cpp, design section 80).
                RecallStateByNumber(command->State);
                break;

            default:
                break;
            }

            UpdateRemoteFeedback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to act on a remote control message.")
    }

    // ---------------------------------------------------------------- what goes back

    seq::RemoteState MainWindow::CurrentRemoteState()
    {
        seq::RemoteState state{};

        auto const order = seq::RemoteTrackOrder(m_doc);
        auto const scenes = std::min(m_doc.Scenes.size(), seq::RemoteMaximumScenes);

        for (auto const& id : order)
        {
            auto const track = seq::FindTrack(m_doc, id);
            std::vector<bool> slots(scenes, false);

            if (track != nullptr)
            {
                auto const view = m_launchViews.find(id);

                for (size_t scene = 0; scene < scenes && scene < track->Slots.size(); ++scene)
                {
                    auto const& clipId = track->Slots[scene];
                    auto const playing = view != m_launchViews.end() && view->second.Rendered.Plays(clipId, scene);
                    auto const recording = m_slotTake.has_value() && m_slotTake->TrackId == id && m_slotTake->Scene == scene;
                    slots[scene] = playing || recording;
                }
            }

            state.SlotsLit.push_back(std::move(slots));
            state.Muted.push_back(track != nullptr && track->Muted);
            state.Soloed.push_back(track != nullptr && track->Soloed);
            state.Armed.push_back(m_armed.contains(id));
            state.Transpose.push_back(track != nullptr && track->Transpose);
            state.Frozen.push_back(TrackFrozen(id));
            state.MuteHeld.push_back(m_heldMutes.IsHeld(id));
            state.SoloHeld.push_back(m_heldSolos.IsHeld(id));
        }

        state.Playing = m_engine != nullptr && m_engine->IsPlaying();
        state.Recording = m_recording || m_slotRecording;
        state.Loop = LoopToggle().IsChecked() != nullptr && LoopToggle().IsChecked().GetBoolean();
        state.Metronome = MetronomeToggle().IsChecked() != nullptr && MetronomeToggle().IsChecked().GetBoolean();
        state.LiveTranspose = m_doc.LiveTranspose;

        for (size_t effect = 0; effect < state.Effects.size() && effect < seq::PerformanceEffectCount; ++effect)
        {
            state.Effects[effect] = m_effectsHeld.IsHeld(static_cast<seq::PerformanceEffect>(effect));
        }

        state.Intensity = seq::ControllerPosition(*seq::SequenceControlRange(seq::SequenceControlIntensity), m_doc.Intensity);
        state.Variation = seq::ControllerPosition(*seq::SequenceControlRange(seq::SequenceControlVariation), m_doc.Variation);

        return state;
    }

    void MainWindow::UpdateRemoteFeedback() noexcept
    {
        try
        {
            if (m_remote == nullptr)
            {
                return;
            }

            if (!m_remote->KnowsWhenAppsConnect() && ++m_remoteTicks % RemoteResendTicks == 0)
            {
                m_remoteShown.reset();
            }

            auto state = CurrentRemoteState();
            auto const feedback = seq::RemoteFeedback(m_remoteShown.has_value() ? &*m_remoteShown : nullptr, state);

            // All at once, so a surface catching up gets them in as few calls as fit.
            if (!feedback.empty())
            {
                m_remote->Send(feedback.data(), static_cast<uint32_t>(feedback.size()));
            }

            m_remoteShown = std::move(state);
        }
        catch (...)
        {
        }
    }

    // ---------------------------------------------------------------- a dialog's command

    _Use_decl_annotations_
    seq::CommandResult MainWindow::CheckDialogCommandContext(
        seq::CommandContext const& context, xaml::XamlRoot const& root, seq::DialogContextScope scope)
    {
        try
        {
            if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!context.ShellTarget || context.ShellTarget->Id == 0)
            {
                return seq::CommandNotAvailable(seq::CommandShellMessageKey);
            }
            if (root == nullptr || !IsShellCommandTargetCurrent(context, root))
            {
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }
            auto const stale = seq::CheckDialogDocumentContext(m_doc, m_document.Id(), m_version, context, scope);
            return stale == seq::StaleReason::None ? seq::CommandDone() : seq::CommandStale(stale);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check the captured dialog target.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Checking the dialog target threw.");
    }

    // ---------------------------------------------------------------- the Settings page

    namespace
    {
        // The page keeps each choice as it's made, so nothing ever waits to be kept.
        struct RemotePage final : ::midisequencer::SettingsStateContent
        {
            std::shared_ptr<void> Settle() override { return nullptr; }
            bool HasUnkept() const override { return false; }
        };

        // What a surface sends, and what it does.
        struct RemoteMapRow
        {
            winrt::hstring Sent{};
            winrt::hstring Does{};
        };

        winrt::hstring NoteText(_In_ size_t note)
        {
            return res::FormatString(L"RemoteMapNoteFormat", note);
        }

        winrt::hstring NotesText(_In_ size_t first, _In_ size_t last)
        {
            return res::FormatString(L"RemoteMapNotesFormat", first, last);
        }

        winrt::hstring ControllerText(_In_ size_t controller)
        {
            return res::FormatString(L"RemoteMapControllerFormat", controller);
        }

        // Two columns under their headings. What it does wraps at the page's edge.
        controls::Grid MapTable(_In_ winrt::hstring const& name, _In_ std::vector<RemoteMapRow> const& rows, _In_ media::Brush const& secondary)
        {
            controls::Grid table{};
            table.ColumnSpacing(24);
            table.RowSpacing(6);
            table.Margin(xaml::Thickness{ 0, 4, 0, 4 });
            automation::AutomationProperties::SetName(table, name);

            controls::ColumnDefinition sent{};
            sent.Width(xaml::GridLengthHelper::Auto());
            table.ColumnDefinitions().Append(sent);

            controls::ColumnDefinition does{};
            does.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
            table.ColumnDefinitions().Append(does);

            auto const cell = [&table](winrt::hstring const& text, int32_t row, int32_t column)
            {
                controls::TextBlock block{};
                block.Text(text);
                block.TextWrapping(xaml::TextWrapping::Wrap);
                controls::Grid::SetRow(block, row);
                controls::Grid::SetColumn(block, column);
                table.Children().Append(block);
                return block;
            };

            for (size_t i = 0; i <= rows.size(); ++i)
            {
                controls::RowDefinition row{};
                row.Height(xaml::GridLengthHelper::Auto());
                table.RowDefinitions().Append(row);
            }

            for (auto const& [key, column] : { std::pair{ L"RemoteMapSentHeader", 0 }, std::pair{ L"RemoteMapDoesHeader", 1 } })
            {
                auto const heading = cell(res::GetString(key), 0, column);
                heading.FontSize(12);
                heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                heading.Foreground(secondary);
            }

            for (size_t i = 0; i < rows.size(); ++i)
            {
                auto const row = static_cast<int32_t>(i) + 1;
                cell(rows[i].Sent, row, 0);
                cell(rows[i].Does, row, 1);
            }

            return table;
        }
    }

    // Remote control's page in Settings: the switch, a MIDI Glass layout, then what each note and
    // controller does, a table for the tracks and one for the whole sequence. The numbers come from
    // RemoteControl.h, so the tables say what the sequencer reads.
    _Use_decl_annotations_
    std::shared_ptr<seq::SettingsStateContent> MainWindow::BuildRemoteSettingsPage(controls::StackPanel const& body, std::function<void()> saved)
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);

        auto const weak = get_weak();
        auto const secondary = BrushFor(m_palette.Text2);
        auto const page = std::make_shared<RemotePage>();

        controls::StackPanel panel{};
        panel.Spacing(8);
        panel.Padding(xaml::Thickness{ 0, 0, 0, 12 });
        automation::AutomationProperties::SetName(panel, res::GetString(L"RemoteDialogTitle"));

        panel.Children().Append(Note(res::FormatString(L"RemoteDialogIntroFormat", res::GetString(L"RemoteEndpointName")), secondary));

        // ---- on or off ----

        controls::ToggleSwitch enabled{};
        enabled.Header(winrt::box_value(res::GetString(L"RemoteSwitchHeader")));
        enabled.IsOn(seq::AppSettings::Current().RemoteControlEnabled());
        enabled.Toggled([weak, saved](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                auto const window = weak.get();
                auto const toggle = sender.try_as<controls::ToggleSwitch>();

                if (!window || window->m_closing || !toggle)
                {
                    return;
                }

                auto const on = toggle.IsOn();

                if (on == seq::AppSettings::Current().RemoteControlEnabled())
                {
                    return;
                }

                seq::AppSettings::Current().RemoteControlEnabled(on);

                if (on)
                {
                    window->StartRemoteControlAsync();
                }
                else
                {
                    window->StopRemoteControl(true);
                    window->ShowMessage(res::GetString(L"RemoteOff"));
                }

                // The page doesn't draw itself again for its own change.
                if (saved)
                {
                    saved();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to turn remote control on or off.")
        });
        panel.Children().Append(enabled);
        panel.Children().Append(Note(res::GetString(L"RemoteOneWindow"), secondary));

        // ---- MIDI Glass ----

        panel.Children().Append(Heading(res::GetString(L"RemoteGlassHeading")));

        controls::Button makeLayout{};
        makeLayout.Content(winrt::box_value(res::GetString(L"RemoteMakeLayout")));
        makeLayout.Click([weak](auto&&, auto&&)
        {
            try
            {
                if (auto const window = weak.get(); window && !window->m_closing)
                {
                    window->MakeGlassLayoutAsync();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to start making a MIDI Glass layout.")
        });
        panel.Children().Append(makeLayout);
        panel.Children().Append(Note(res::GetString(L"RemoteMakeLayoutHelp"), secondary));

        // ---- the tracks ----

        auto const tracksHeading = res::GetString(L"RemoteTracksHeading");
        panel.Children().Append(Heading(tracksHeading));
        panel.Children().Append(Note(res::FormatString(L"RemoteTracksIntroFormat", seq::RemoteTracksPerGroup), secondary));

        auto const lastScene = seq::RemoteMaximumScenes - 1;

        panel.Children().Append(MapTable(tracksHeading, {
            { NotesText(0, lastScene), res::FormatString(L"RemoteMapLaunchClipsFormat", 1, seq::RemoteMaximumScenes) },
            { NoteText(seq::RemoteNoteStop), res::GetString(L"RemoteMapStopTrack") },
            { NoteText(seq::RemoteNoteToTimeline), res::GetString(L"RemoteMapTrackToTimeline") },
            { ControllerText(seq::RemoteControllerMute), res::GetString(L"RemoteMapMute") },
            { ControllerText(seq::RemoteControllerSolo), res::GetString(L"RemoteMapSolo") },
            { ControllerText(seq::RemoteControllerArm), res::GetString(L"RemoteMapArm") },
            { ControllerText(seq::RemoteControllerTranspose), res::GetString(L"RemoteMapTranspose") },
            { ControllerText(seq::RemoteControllerFreeze), res::GetString(L"RemoteMapFreeze") },
            { ControllerText(seq::RemoteControllerMomentaryMute), res::GetString(L"RemoteMapMomentaryMute") },
            { ControllerText(seq::RemoteControllerMomentarySolo), res::GetString(L"RemoteMapMomentarySolo") },
        }, secondary));

        panel.Children().Append(Note(res::FormatString(L"RemoteTracksSwitchesFormat", seq::RemoteControllerMute, seq::RemoteControllerFreeze,
            seq::RemoteControllerMomentaryMute, seq::RemoteControllerMomentarySolo), secondary));

        // ---- the whole sequence ----

        auto const sequenceHeading = res::GetString(L"RemoteSequenceHeading");
        panel.Children().Append(Heading(sequenceHeading));
        panel.Children().Append(Note(res::FormatString(L"RemoteSequenceIntroFormat", seq::RemoteSequenceChannel + 1), secondary));

        std::vector<RemoteMapRow> sequenceRows{
            { NotesText(0, lastScene), res::FormatString(L"RemoteMapLaunchScenesFormat", 1, seq::RemoteMaximumScenes) },
            { NoteText(seq::RemoteNoteStop), res::GetString(L"RemoteMapStopAll") },
            { NoteText(seq::RemoteNoteToTimeline), res::GetString(L"RemoteMapAllToTimeline") },
            { NoteText(seq::RemoteNotePlay), res::GetString(L"RemoteMapPlay") },
            { NoteText(seq::RemoteNoteStopTransport), res::GetString(L"RemoteMapStop") },
            { NoteText(seq::RemoteNoteRecord), res::GetString(L"RemoteMapRecord") },
            { NoteText(seq::RemoteNoteLoop), res::GetString(L"RemoteMapLoop") },
            { NoteText(seq::RemoteNoteMetronome), res::GetString(L"RemoteMapMetronome") },
            { NoteText(seq::RemoteNoteGoToStart), res::GetString(L"RemoteMapGoToStart") },
            { NoteText(seq::RemoteNoteLiveTranspose), res::GetString(L"RemoteMapLiveTranspose") },
        };

        // The performance effects, in PerformanceEffect order.
        constexpr wchar_t const* EffectKeys[]{ L"EffectRepeat4", L"EffectRepeat8", L"EffectRepeat16", L"EffectHalfTime", L"EffectFill" };
        static_assert(std::size(EffectKeys) == seq::RemoteEffectCount);

        for (size_t effect = 0; effect < seq::RemoteEffectCount; ++effect)
        {
            sequenceRows.push_back({ NoteText(seq::RemoteNoteFirstEffect + effect), res::FormatString(L"RemoteMapEffectFormat", res::GetString(EffectKeys[effect])) });
        }

        sequenceRows.push_back({ NoteText(seq::RemoteNoteSetlistNext), res::GetString(L"RemoteMapSetlistNext") });
        sequenceRows.push_back({ NoteText(seq::RemoteNoteSetlistPrevious), res::GetString(L"RemoteMapSetlistPrevious") });
        sequenceRows.push_back({ NotesText(seq::RemoteNoteFirstState, seq::RemoteNoteFirstState + seq::RemoteStateCount - 1),
            res::FormatString(L"RemoteMapStatesFormat", 1, seq::RemoteStateCount) });
        sequenceRows.push_back({ ControllerText(seq::RemoteControllerIntensity), res::GetString(L"RemoteMapIntensity") });
        sequenceRows.push_back({ ControllerText(seq::RemoteControllerVariation), res::GetString(L"RemoteMapVariation") });

        panel.Children().Append(MapTable(sequenceHeading, sequenceRows, secondary));
        panel.Children().Append(Note(res::GetString(L"RemoteMidi1"), secondary));

        body.Children().Append(panel);
        return page;
    }

    // ---------------------------------------------------------------- MIDI Glass

    winrt::fire_and_forget MainWindow::MakeGlassLayoutAsync()
    {
        auto strong = get_strong();

        try
        {
            seq::GlassLayoutText text{};
            auto const sequenceName = m_doc.Name.empty() ? std::wstring{ res::GetString(L"UntitledSequence") } : m_doc.Name;

            text.Name = res::FormatString(L"GlassLayoutNameFormat", sequenceName);
            text.Description = res::FormatString(L"GlassLayoutDescriptionFormat", sequenceName);
            text.EndpointName = res::GetString(L"RemoteEndpointName");
            text.Tool = res::GetString(L"AppDisplayName");
            text.Id = NewGuidText();
            text.Created = UtcNowText();

            if (m_doc.Provenance.has_value())
            {
                text.Author = m_doc.Provenance->Author;
                text.License = m_doc.Provenance->License;
            }

            text.Play = res::GetString(L"GlassPlay");
            text.Stop = res::GetString(L"GlassStop");
            text.Record = res::GetString(L"GlassRecord");
            text.Loop = res::GetString(L"GlassLoop");
            text.Metronome = res::GetString(L"GlassMetronome");
            text.LiveTranspose = res::GetString(L"GlassLiveTranspose");
            text.GoToStart = res::GetString(L"GlassGoToStart");
            text.StopAll = res::GetString(L"GlassStopAll");
            text.BackToTimeline = res::GetString(L"GlassBackToTimeline");
            text.Mute = res::GetString(L"GlassMute");
            text.Solo = res::GetString(L"GlassSolo");
            text.Arm = res::GetString(L"GlassArm");
            text.Transpose = res::GetString(L"GlassTranspose");
            text.StopTrack = res::GetString(L"GlassStopTrack");
            text.EmptySlot = res::GetString(L"GlassEmptySlot");
            text.SceneName = [](size_t scene) { return std::wstring{ res::FormatString(L"SceneNumberFormat", scene + 1) }; };
            text.TrackName = [](size_t track) { return std::wstring{ res::FormatString(L"GlassTrackFormat", track + 1) }; };
            text.PageName = [](size_t firstTrack, size_t lastTrack, size_t firstScene, size_t lastScene)
            {
                return std::wstring{ res::FormatString(L"GlassPageFormat", firstTrack + 1, lastTrack + 1, firstScene + 1, lastScene + 1) };
            };
            text.PageTabName = [](size_t page) { return std::wstring{ res::FormatString(L"GlassPageTabFormat", page + 1) }; };

            auto const layout = seq::MakeGlassLayout(m_doc, text);
            auto const [tracks, scenes] = seq::GlassLayoutCoverage(m_doc);

            // Where MIDI Glass looks for layouts, so it's in the library straight away.
            auto const folder = DocumentsFolder(L"MIDI Layouts");

            auto const path = ShowFileDialog(true, SafeFileName(text.Name) + L".midilayout",
                { { std::wstring{ res::GetString(L"GlassLayoutFilter") }, L"*.midilayout" } }, false, folder);

            if (path.empty())
            {
                co_return;
            }

            auto written = false;
            auto const bytes = seq::ToUtf8(layout);

            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                std::ofstream file{ std::filesystem::path{ path }, std::ios::binary | std::ios::trunc };
                file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                written = file.good();
            });

            if (!written)
            {
                ShowMessage(res::GetString(L"GlassLayoutNotSaved"));
                co_return;
            }

            auto const all = tracks == seq::RemoteTrackOrder(m_doc).size() && scenes == m_doc.Scenes.size();
            ShowMessage(all ? res::GetString(L"GlassLayoutSaved") : res::FormatString(L"GlassLayoutSavedPartFormat", tracks, scenes));

            // The layout only works with remote control on.
            if (!seq::AppSettings::Current().RemoteControlEnabled())
            {
                seq::AppSettings::Current().RemoteControlEnabled(true);
                StartRemoteControlAsync();

                // Its page in Settings shows the switch on.
                CheckSettingsStatePages();
            }

            // Open it in MIDI Glass, which runs it: nothing is sent until a control is touched.
            auto const glass = SiblingToolPath(L"midiglass");
            auto const arguments = L"--run \"" + path + L"\"";

            SHELLEXECUTEINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = SEE_MASK_NOASYNC;
            info.lpVerb = L"open";
            info.nShow = SW_SHOWNORMAL;

            auto const glassPath = glass.wstring();

            if (!glassPath.empty())
            {
                info.lpFile = glassPath.c_str();
                info.lpParameters = arguments.c_str();
            }
            else
            {
                info.lpFile = path.c_str();
            }

            ::ShellExecuteExW(&info);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to make a MIDI Glass layout.")
    }
}
