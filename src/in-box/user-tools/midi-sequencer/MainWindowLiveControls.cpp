// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Live knobs, Freeze and New seed for generators (design section 72). Right-click a generator
// setting for Learn controller and Forget controller. A learned controller moves the setting
// while the music plays: the moves go into the sequence without an undo step each, and become one
// step, "Controller moves", when playback stops, when anything else is edited or undone, or, while
// stopped, once the controller rests. Freeze keeps a generator on the pass it's playing.
// LiveControls.h has the mapping rules and GeneratorControls.h the settings; the engine plays the
// settings as they change, so what was already handed over plays out with its own note offs.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "GeneratorControls.h"
#include "Intensity.h"
#include "LiveControls.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // Learn stops by itself if nothing moves.
        constexpr auto ControllerLearnTime = std::chrono::seconds{ 30 };

        // Enough for any studio. Learn listens to every device that sends.
        constexpr size_t MaximumLearnSources = 64;

        // While a controller moves, the engine, the panel and the timeline catch up this often.
        constexpr auto CatchUpEvery = std::chrono::milliseconds{ 100 };

        // Moves made while stopped become a step once the controller rests this long.
        constexpr auto RestBeforeStep = std::chrono::milliseconds{ 1000 };

        constexpr auto ControlTimerInterval = std::chrono::milliseconds{ 50 };

        // Moves waiting for the UI thread. Only the newest for each setting is kept, so this is
        // only reached by a sequence with a great many mappings.
        constexpr size_t MaximumWaitingMoves = 256;

        bool SameEndpoint(std::wstring const& left, std::wstring const& right) noexcept
        {
            try
            {
                return left == right || midiapp::EndpointIdsMatch(winrt::hstring{ left }, winrt::hstring{ right });
            }
            catch (...)
            {
                return false;
            }
        }

        winrt::hstring ControlName(std::wstring_view const target)
        {
            if (target == seq::GeneratorControlBusy) return res::GetString(L"LiveControlNameBusy");
            if (target == seq::GeneratorControlDensity) return res::GetString(L"LiveControlNameDensity");
            if (target == seq::GeneratorControlLifeRule) return res::GetString(L"LiveControlNameLifeRule");
            if (target == seq::GeneratorControlMutations) return res::GetString(L"LiveControlNameMutations");
            if (target == seq::GeneratorControlRate) return res::GetString(L"LiveControlNameRate");
            if (target == seq::GeneratorControlBlockRhythm) return res::GetString(L"LiveControlNameBlockRhythm");
            if (target == seq::GeneratorControlStrumShape) return res::GetString(L"LiveControlNameStrumShape");
            if (target == seq::GeneratorControlKey) return res::GetString(L"LiveControlNameKey");
            if (target == seq::GeneratorControlOctave) return res::GetString(L"LiveControlNameOctave");
            if (target == seq::SequenceControlIntensity) return res::GetString(L"IntensityName");
            if (target == seq::SequenceControlVariation) return res::GetString(L"VariationName");
            return winrt::hstring{ target };
        }

        // "Controller 74 on channel 1 of KeyStep", counted from 1 as people count them.
        winrt::hstring ControllerText(seq::ControllerMapping const* const mapping)
        {
            if (mapping == nullptr)
            {
                return res::GetString(L"LiveControlNone");
            }

            auto const number = static_cast<int32_t>(mapping->Controller);
            auto const channel = mapping->Channel + 1;

            if (mapping->Remote)
            {
                return res::FormatString(L"LiveControlRemoteFormat", number, channel);
            }

            auto const device = mapping->Endpoint.Name.empty() ? mapping->Endpoint.Id : mapping->Endpoint.Name;

            return mapping->Group == 0
                ? res::FormatString(L"LiveControlDeviceFormat", number, channel, device)
                : res::FormatString(L"LiveControlDeviceGroupFormat", number, mapping->Group + 1, channel, device);
        }
    }

    // ---------------------------------------------------------------- setting up

    void MainWindow::InitializeLiveControls() noexcept
    {
        try
        {
            // The history is the window's own, so it can't call this after the window is gone.
            m_undo.SetBeforeEdit([this]() { RecordLiveControlEdit(); });

            // Esc while Learn listens stops listening, before anything else takes the key.
            RootGrid().PreviewKeyDown([weak = get_weak()](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
            {
                try
                {
                    auto s = weak.get();

                    if (s && !s->m_shellInputReady && args.Key() == winrt::Windows::System::VirtualKey::Escape && !s->m_controlLearnTarget.empty())
                    {
                        s->StopControllerLearn(true);
                        args.Handled(true);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to stop listening for a controller.")
            });

            // The header's step, which every generator has.
            AttachControllerMenu(GeneratorStepSizeCombo(), seq::GeneratorControlRate);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up live controllers.")
    }

    _Use_decl_annotations_
    void MainWindow::AttachControllerMenu(xaml::UIElement const& element, std::wstring const& target, std::optional<ClipEditorWeak> pane)
    {
        controls::MenuFlyout menu{};

        // Filled as it opens, for the clip the editor shows then.
        menu.Opening([weak = get_weak(), target, pane](foundation::IInspectable const& sender, foundation::IInspectable const&)
        {
            try
            {
                auto s = weak.get();
                auto const flyout = sender.as<controls::MenuFlyout>();
                flyout.Items().Clear();

                auto const view = pane ? pane->get() : ClipEditorRef{};
                if (!s || (pane && !view))
                {
                    return;
                }

                // Intensity and Variation belong to the sequence, not to the clip the editor shows
                // (design section 75). Their mappings are the sequence's, and their clip id is empty.
                auto const forSequence = seq::SequenceControlRange(target).has_value();
                auto const clipId = forSequence ? std::wstring{} : (view ? view->ClipId() : s->m_editorClipId);
                std::vector<seq::ControllerMapping> const* mappings{ &s->m_doc.Controllers };

                if (!forSequence)
                {
                    auto const clip = seq::FindClip(s->m_doc, clipId);

                    if (clip == nullptr || !clip->Generator.has_value())
                    {
                        return;
                    }

                    mappings = &clip->Generator->Controllers;
                }

                auto const mapping = seq::FindMapping(*mappings, target);

                controls::MenuFlyoutItem what{};
                what.Text(ControllerText(mapping));
                what.IsEnabled(false);
                flyout.Items().Append(what);
                flyout.Items().Append(controls::MenuFlyoutSeparator{});

                controls::MenuFlyoutItem learn{};
                learn.Text(res::GetString(L"LiveControlLearn"));
                controls::FontIcon learnIcon{};
                learnIcon.Glyph(L"\uE7C9");
                learn.Icon(learnIcon);
                learn.Click([weak, clipId, target, pane](auto&&, auto&&)
                {
                    if (auto window = weak.get())
                    {
                        window->StartControllerLearn(clipId, target, pane);
                    }
                });
                flyout.Items().Append(learn);

                controls::MenuFlyoutItem forget{};
                forget.Text(res::GetString(L"LiveControlForget"));
                forget.IsEnabled(mapping != nullptr);
                forget.Click([weak, clipId, target, pane](auto&&, auto&&)
                {
                    if (auto window = weak.get(); window && (!pane || pane->get()))
                    {
                        window->ForgetController(clipId, target);
                    }
                });
                flyout.Items().Append(forget);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the controller menu.")
        });

        element.ContextFlyout(menu);
    }

    // ---------------------------------------------------------------- Learn

    _Use_decl_annotations_
    void MainWindow::StartControllerLearn(std::wstring const& clipId, std::wstring const& target, std::optional<ClipEditorWeak> pane) noexcept
    {
        try
        {
            if (pane && !pane->get()) { return; }
            StopControllerLearn(false);

            // An empty clip id is the sequence's Intensity or Variation (design section 75).
            if (clipId.empty())
            {
                if (!seq::SequenceControlRange(target).has_value())
                {
                    return;
                }
            }
            else if (auto const clip = seq::FindClip(m_doc, clipId);
                clip == nullptr || !clip->Generator.has_value() || !seq::GeneratorControlRange(*clip->Generator, target).has_value())
            {
                return;
            }

            // Every device that sends, as Set transpose source's Learn does, and the remote control.
            std::vector<std::wstring> ids{};

            if (m_directory != nullptr)
            {
                for (auto const& endpoint : m_directory->Snapshot())
                {
                    if (endpoint.Live.SourceGroupCount() > 0 && !endpoint.Live.EndpointDeviceId.empty() && ids.size() < MaximumLearnSources)
                    {
                        ids.push_back(endpoint.Live.EndpointDeviceId);
                    }
                }
            }

            {
                std::scoped_lock guard{ m_inputLock };
                m_controlLearnIds = std::move(ids);
                m_controlLearnRemote = m_remote != nullptr;
                ++m_controlLearnToken;
            }

            m_controlLearnClip = clipId;
            m_controlLearnTarget = target;
            m_controlLearnPane = std::move(pane);

            if (m_controlLearnTimer == nullptr)
            {
                m_controlLearnTimer = DispatcherQueue().CreateTimer();
                m_controlLearnTimer.IsRepeating(false);
                m_controlLearnTimer.Interval(ControllerLearnTime);
                m_controlLearnTimer.Tick([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->StopControllerLearn(false);
                        s->ShowMessage(res::GetString(L"LiveControlLearnTimedOut"));
                    }
                });
            }

            m_controlLearnTimer.Stop();
            m_controlLearnTimer.Start();
            ShowMessage(res::FormatString(L"LiveControlListeningFormat", ControlName(target)));
            PrepareConnectionsAsync();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to listen for a controller.")
    }

    _Use_decl_annotations_
    void MainWindow::StopControllerLearn(bool sayWhy) noexcept
    {
        try
        {
            auto listening{ false };

            {
                std::scoped_lock guard{ m_inputLock };
                listening = !m_controlLearnIds.empty() || m_controlLearnRemote;
                m_controlLearnIds.clear();
                m_controlLearnRemote = false;
                ++m_controlLearnToken;
            }

            if (m_controlLearnTimer != nullptr)
            {
                m_controlLearnTimer.Stop();
            }

            auto const wasLearning = !m_controlLearnTarget.empty();
            m_controlLearnClip.clear();
            m_controlLearnTarget.clear();
            m_controlLearnPane.reset();

            if (sayWhy && wasLearning)
            {
                ShowMessage(res::GetString(L"LiveControlLearnStopped"));
            }

            if (listening)
            {
                PrepareConnectionsAsync();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop listening for a controller.")
    }

    _Use_decl_annotations_
    void MainWindow::ControllerLearned(uint64_t token, std::wstring const& endpointId, bool remote, seq::HeardController heard) noexcept
    {
        try
        {
            {
                std::scoped_lock guard{ m_inputLock };

                if (token != m_controlLearnToken)
                {
                    return;
                }

                m_controlLearnIds.clear();
                m_controlLearnRemote = false;
                ++m_controlLearnToken;
            }

            if (m_controlLearnTimer != nullptr)
            {
                m_controlLearnTimer.Stop();
            }

            auto const clipId = std::exchange(m_controlLearnClip, {});
            auto const target = std::exchange(m_controlLearnTarget, {});
            auto const pane = std::exchange(m_controlLearnPane, std::nullopt);
            if (pane && !pane->get())
            {
                PrepareConnectionsAsync();
                return;
            }

            // The device by its name, so the sequence finds it on another PC, with its id as a hint.
            seq::EndpointRef endpoint{ std::wstring{}, endpointId };

            if (!remote && m_directory != nullptr)
            {
                if (auto const summary = m_directory->Resolve(endpoint); summary.has_value())
                {
                    endpoint.Name = summary->Live.Name;
                }
            }

            // Intensity or Variation: the sequence's own mappings (design section 75).
            if (clipId.empty())
            {
                if (!seq::SequenceControlRange(target).has_value())
                {
                    PrepareConnectionsAsync();
                    return;
                }

                auto after = m_doc.Controllers;

                if (!seq::SetMapping(after, seq::LearnedMapping(target, endpoint, remote, heard)))
                {
                    ShowMessage(res::GetString(L"LiveControlLearnFull"));
                    PrepareConnectionsAsync();
                    return;
                }

                seq::ChangeList changes{};
                changes.push_back(seq::MakeSequenceControllersChange(m_doc.Controllers, std::move(after)));
                m_undo.ApplyAndCommit(m_doc, std::wstring{ res::GetString(L"UndoLearnController") }, std::move(changes));
                DocumentChanged();

                ShowMessage(res::FormatString(L"LiveControlLearnedFormat", ControlName(target), static_cast<int32_t>(heard.Number), heard.Channel + 1));
                return;
            }

            auto const clip = seq::FindClip(m_doc, clipId);

            if (clip == nullptr || !clip->Generator.has_value() || !seq::GeneratorControlRange(*clip->Generator, target).has_value())
            {
                PrepareConnectionsAsync();
                return;
            }

            auto after = *clip->Generator;

            if (!seq::SetMapping(after.Controllers, seq::LearnedMapping(target, endpoint, remote, heard)))
            {
                ShowMessage(res::GetString(L"LiveControlLearnFull"));
                PrepareConnectionsAsync();
                return;
            }

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipGeneratorChange(clipId, *clip->Generator, std::move(after)));
            m_undo.ApplyAndCommit(m_doc, std::wstring{ res::GetString(L"UndoLearnController") }, std::move(changes));
            DocumentChanged();

            ShowMessage(res::FormatString(L"LiveControlLearnedFormat", ControlName(target), static_cast<int32_t>(heard.Number), heard.Channel + 1));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use the controller moved.")
    }

    _Use_decl_annotations_
    void MainWindow::ForgetController(std::wstring const& clipId, std::wstring const& target) noexcept
    {
        try
        {
            // Intensity or Variation (design section 75).
            if (clipId.empty())
            {
                auto after = m_doc.Controllers;

                if (!seq::ForgetMapping(after, target))
                {
                    return;
                }

                seq::ChangeList changes{};
                changes.push_back(seq::MakeSequenceControllersChange(m_doc.Controllers, std::move(after)));
                m_undo.ApplyAndCommit(m_doc, std::wstring{ res::GetString(L"UndoForgetController") }, std::move(changes));
                DocumentChanged();

                ShowMessage(res::FormatString(L"LiveControlForgottenFormat", ControlName(target)));
                return;
            }

            auto const clip = seq::FindClip(m_doc, clipId);

            if (clip == nullptr || !clip->Generator.has_value())
            {
                return;
            }

            auto after = *clip->Generator;

            if (!seq::ForgetMapping(after.Controllers, target))
            {
                return;
            }

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipGeneratorChange(clipId, *clip->Generator, std::move(after)));
            m_undo.ApplyAndCommit(m_doc, std::wstring{ res::GetString(L"UndoForgetController") }, std::move(changes));
            DocumentChanged();

            ShowMessage(res::FormatString(L"LiveControlForgottenFormat", ControlName(target)));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to forget the controller.")
    }

    std::vector<std::wstring> MainWindow::ControllerLearnSources()
    {
        std::scoped_lock guard{ m_inputLock };
        return m_controlLearnIds;
    }

    // ---------------------------------------------------------------- what comes in

    _Use_decl_annotations_
    bool MainWindow::HearControllerLearn(std::wstring const& endpointId, uint32_t const* words, uint8_t wordCount) noexcept
    {
        // On the input thread. Quick, and nothing here touches XAML.
        try
        {
            auto const heard = seq::ControllerIn(words, wordCount);

            if (!heard.has_value())
            {
                return false;
            }

            uint64_t token{ 0 };

            {
                std::scoped_lock guard{ m_inputLock };

                auto const matches = std::any_of(m_controlLearnIds.begin(), m_controlLearnIds.end(), [&endpointId](std::wstring const& id)
                {
                    return SameEndpoint(id, endpointId);
                });

                if (!matches)
                {
                    return false;
                }

                // Only the first controller counts.
                m_controlLearnIds.clear();
                m_controlLearnRemote = false;
                token = m_controlLearnToken;
            }

            if (m_uiQueue != nullptr)
            {
                m_uiQueue.TryEnqueue([weak = get_weak(), token, endpointId, heard = *heard]()
                {
                    if (auto s = weak.get())
                    {
                        s->ControllerLearned(token, endpointId, false, heard);
                    }
                });
            }

            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    bool MainWindow::HearLiveControls(std::wstring const& endpointId, uint32_t const* words, uint8_t wordCount) noexcept
    {
        // On the input thread. Quick, and nothing here touches XAML.
        try
        {
            auto const heard = seq::ControllerIn(words, wordCount);

            if (!heard.has_value())
            {
                return false;
            }

            auto heardOne{ false };
            auto queue{ false };

            {
                std::scoped_lock guard{ m_inputLock };

                for (auto const& route : m_controlRoutes)
                {
                    if (route.Mapping.Remote || route.SourceId.empty() || !seq::MappingHears(route.Mapping, false, *heard) || !SameEndpoint(route.SourceId, endpointId))
                    {
                        continue;
                    }

                    heardOne = true;

                    // Only the newest value for each setting waits.
                    auto const waiting = std::find_if(m_controlMoves.begin(), m_controlMoves.end(), [&route](LiveControlMove const& move)
                    {
                        return move.ClipId == route.ClipId && move.Target == route.Mapping.Target;
                    });

                    if (waiting != m_controlMoves.end())
                    {
                        waiting->Heard = *heard;
                    }
                    else if (m_controlMoves.size() < MaximumWaitingMoves)
                    {
                        m_controlMoves.push_back(LiveControlMove{ route.ClipId, route.Mapping.Target, *heard });
                    }
                }

                if (heardOne && !m_controlMovesQueued)
                {
                    m_controlMovesQueued = true;
                    queue = true;
                }
            }

            if (queue && m_uiQueue != nullptr)
            {
                auto const queued = m_uiQueue.TryEnqueue([weak = get_weak()]()
                {
                    if (auto s = weak.get())
                    {
                        s->ApplyLiveControls();
                    }
                });

                if (!queued)
                {
                    std::scoped_lock guard{ m_inputLock };
                    m_controlMovesQueued = false;
                }
            }

            return heardOne;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    bool MainWindow::HearRemoteControls(uint32_t const* words, uint8_t wordCount) noexcept
    {
        // On the UI thread, from the remote control endpoint.
        try
        {
            auto const heard = seq::ControllerIn(words, wordCount);

            if (!heard.has_value())
            {
                return false;
            }

            uint64_t token{ 0 };
            auto learned{ false };
            auto heardOne{ false };

            {
                std::scoped_lock guard{ m_inputLock };

                if (m_controlLearnRemote)
                {
                    m_controlLearnIds.clear();
                    m_controlLearnRemote = false;
                    token = m_controlLearnToken;
                    learned = true;
                }
                else
                {
                    for (auto const& route : m_controlRoutes)
                    {
                        if (!seq::MappingHears(route.Mapping, true, *heard))
                        {
                            continue;
                        }

                        heardOne = true;

                        auto const waiting = std::find_if(m_controlMoves.begin(), m_controlMoves.end(), [&route](LiveControlMove const& move)
                        {
                            return move.ClipId == route.ClipId && move.Target == route.Mapping.Target;
                        });

                        if (waiting != m_controlMoves.end())
                        {
                            waiting->Heard = *heard;
                        }
                        else if (m_controlMoves.size() < MaximumWaitingMoves)
                        {
                            m_controlMoves.push_back(LiveControlMove{ route.ClipId, route.Mapping.Target, *heard });
                        }
                    }
                }
            }

            if (learned)
            {
                ControllerLearned(token, std::wstring{}, true, *heard);
                return true;
            }

            if (heardOne)
            {
                ApplyLiveControls();
            }

            return heardOne;
        }
        catch (...)
        {
            return false;
        }
    }

    void MainWindow::UpdateLiveControlRoutes() noexcept
    {
        try
        {
            std::vector<LiveControlRoute> routes{};

            // Intensity and Variation, with no clip (design section 75).
            for (auto const& mapping : m_doc.Controllers)
            {
                LiveControlRoute route{};
                route.Mapping = mapping;

                if (!mapping.Remote && m_directory != nullptr)
                {
                    route.SourceId = m_directory->ResolveId(mapping.Endpoint);
                }

                routes.push_back(std::move(route));
            }

            for (auto const& clip : m_doc.Clips)
            {
                if (!clip.Generator.has_value())
                {
                    continue;
                }

                for (auto const& mapping : clip.Generator->Controllers)
                {
                    LiveControlRoute route{};
                    route.ClipId = clip.Id;
                    route.Mapping = mapping;

                    if (!mapping.Remote && m_directory != nullptr)
                    {
                        route.SourceId = m_directory->ResolveId(mapping.Endpoint);
                    }

                    routes.push_back(std::move(route));
                }
            }

            std::scoped_lock guard{ m_inputLock };
            m_controlRoutes = std::move(routes);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the live controllers.")
    }

    std::vector<std::pair<std::wstring, uint8_t>> MainWindow::LiveControlSources()
    {
        std::vector<std::pair<std::wstring, uint8_t>> sources{};

        if (m_directory == nullptr)
        {
            return sources;
        }

        for (auto const& mapping : m_doc.Controllers)
        {
            if (!mapping.Remote)
            {
                if (auto id = m_directory->ResolveId(mapping.Endpoint); !id.empty())
                {
                    sources.emplace_back(std::move(id), mapping.Group);
                }
            }
        }

        for (auto const& clip : m_doc.Clips)
        {
            if (!clip.Generator.has_value())
            {
                continue;
            }

            for (auto const& mapping : clip.Generator->Controllers)
            {
                if (mapping.Remote)
                {
                    continue;
                }

                if (auto id = m_directory->ResolveId(mapping.Endpoint); !id.empty())
                {
                    sources.emplace_back(std::move(id), mapping.Group);
                }
            }
        }

        return sources;
    }

    // ---------------------------------------------------------------- moving the settings

    void MainWindow::ApplyLiveControls() noexcept
    {
        try
        {
            std::vector<LiveControlMove> moves{};

            {
                std::scoped_lock guard{ m_inputLock };
                moves.swap(m_controlMoves);
                m_controlMovesQueued = false;
            }

            auto moved{ false };

            for (auto const& move : moves)
            {
                // Intensity or Variation (design section 75): the sequence's own, without a step.
                if (move.ClipId.empty())
                {
                    if (auto const range = seq::SequenceControlRange(move.Target); range.has_value())
                    {
                        SetSequenceControl(move.Target, seq::ScaleController(move.Heard, *range));
                    }

                    continue;
                }

                auto const clip = seq::FindClip(m_doc, move.ClipId);

                if (clip == nullptr || clip->Kind != seq::ClipKind::Generator || !clip->Generator.has_value())
                {
                    continue;
                }

                auto const range = seq::GeneratorControlRange(*clip->Generator, move.Target);

                if (!range.has_value())
                {
                    continue;
                }

                auto changed = *clip->Generator;

                if (!seq::SetGeneratorControl(changed, move.Target, seq::ScaleController(move.Heard, *range)))
                {
                    continue;
                }

                seq::NormalizeGenerator(changed);

                // The generator as it was before the first move since the last step, kept for Undo.
                auto& edit = m_controlEdits.try_emplace(move.ClipId, *clip->Generator, *clip->Generator).first->second;
                edit.second = changed;

                clip->Generator = std::move(changed);
                seq::RefreshGeneratorPreview(*clip);
                moved = true;
            }

            if (!moved)
            {
                return;
            }

            m_controlMovedAt = std::chrono::steady_clock::now();
            m_controlBehind = true;

            if (m_controlTimer == nullptr)
            {
                m_controlTimer = DispatcherQueue().CreateTimer();
                m_controlTimer.IsRepeating(true);
                m_controlTimer.Interval(ControlTimerInterval);
                m_controlTimer.Tick([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->CatchUpLiveControls();
                    }
                });
            }

            if (!m_controlTimer.IsRunning())
            {
                m_controlTimer.Start();
            }

            CatchUpLiveControls();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move a setting from a controller.")
    }

    void MainWindow::CatchUpLiveControls() noexcept
    {
        try
        {
            auto const now = std::chrono::steady_clock::now();

            // The engine takes a new snapshot, so it plays the setting from what it hands over next.
            // Notes already handed over keep their own ends.
            if (m_controlBehind && now - m_controlCaughtUpAt >= CatchUpEvery)
            {
                m_controlBehind = false;
                m_controlCaughtUpAt = now;
                m_dirty = true;

                if (m_engine != nullptr)
                {
                    m_engine->SetSequence(PlayableSequence());
                }

                m_renderer.InvalidateCaches();
                InvalidateArrange();
                UpdateTitle();
                UpdateSavedState();

                if (m_controlEdits.contains(m_editorClipId) && EditorShowsGenerator())
                {
                    UpdateGeneratorToolbar();
                    QueueGeneratorPanelUpdate();
                }
                ForEachClipEditorPane([this](auto& pane)
                {
                    if (m_controlEdits.contains(pane.ClipId()) && pane.EditorShowsGenerator()) { pane.RefreshEditor(); }
                });
            }

            auto const playing = m_engine != nullptr && m_engine->IsPlaying();

            if (!playing && !m_controlBehind && !m_controlEdits.empty() && now - m_controlMovedAt >= RestBeforeStep)
            {
                CommitLiveControlEdit();
            }

            if (!m_controlBehind && m_controlEdits.empty() && m_controlTimer != nullptr)
            {
                m_controlTimer.Stop();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to catch up with a controller.")
    }

    bool MainWindow::RecordLiveControlEdit() noexcept
    {
        try
        {
            if (m_controlEdits.empty())
            {
                return false;
            }

            auto edits = std::exchange(m_controlEdits, {});
            seq::ChangeList changes{};

            for (auto& [clipId, edit] : edits)
            {
                if (!seq::SameGeneratorSettings(edit.first, edit.second))
                {
                    changes.push_back(seq::MakeClipGeneratorChange(clipId, std::move(edit.first), std::move(edit.second)));
                }
            }

            if (changes.empty())
            {
                return false;
            }

            // Already in the sequence, so only the history takes them.
            m_undo.Commit(std::wstring{ res::GetString(L"UndoControllerMoves") }, std::move(changes));
            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to keep a controller's moves.")

        return false;
    }

    void MainWindow::CommitLiveControlEdit() noexcept
    {
        try
        {
            // The engine catches up first, if a move is still waiting for it.
            if (m_controlBehind)
            {
                m_controlBehind = false;

                if (m_engine != nullptr)
                {
                    m_engine->SetSequence(PlayableSequence());
                }
            }

            if (RecordLiveControlEdit())
            {
                DocumentChanged();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to keep a controller's moves.")
    }

    void MainWindow::ForgetLiveControls() noexcept
    {
        try
        {
            StopControllerLearn(false);

            {
                std::scoped_lock guard{ m_inputLock };
                m_controlMoves.clear();
                m_controlRoutes.clear();
            }

            m_controlEdits.clear();
            m_controlBehind = false;

            if (m_controlTimer != nullptr)
            {
                m_controlTimer.Stop();
            }

            if (m_engine != nullptr)
            {
                m_engine->ThawAllGenerators();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to forget the live controllers.")
    }

    // ---------------------------------------------------------------- Freeze

    _Use_decl_annotations_
    void ClipEditorController::OnGeneratorFreezeClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (App().m_engine != nullptr && !ClipId().empty())
            {
                auto const on = Widgets().GeneratorFreezeToggle.IsChecked() != nullptr && Widgets().GeneratorFreezeToggle.IsChecked().GetBoolean();
                App().m_engine->SetGeneratorFrozen(ClipId(), on);
            }

            UpdateFreezeButton();
            App().UpdateRemoteFeedback();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to freeze the generator.")
    }

    void ClipEditorController::UpdateFreezeButton() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());
            auto const shows = clip != nullptr && clip->Generator.has_value() && clip->Generator->ChangesEachPass;

            Widgets().GeneratorFreezeToggle.Visibility(shows ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            Widgets().GeneratorFreezeToggle.IsChecked(shows && App().m_engine != nullptr && App().m_engine->IsGeneratorFrozen(ClipId()));
        }
        catch (...)
        {
        }

        // The Variation switch beside it (MainWindowIntensity.cpp).
        UpdateVariationButton();
    }

    _Use_decl_annotations_
    std::vector<std::wstring> MainWindow::TrackGeneratorClips(std::wstring const& trackId) const
    {
        std::vector<std::wstring> clips{};
        auto const track = seq::FindTrack(m_doc, trackId);

        if (track == nullptr || track->IsFolder)
        {
            return clips;
        }

        auto const add = [this, &clips](std::wstring const& clipId)
        {
            auto const clip = seq::FindClip(m_doc, clipId);

            if (clip != nullptr && clip->Kind == seq::ClipKind::Generator && clip->Generator.has_value() &&
                std::find(clips.begin(), clips.end(), clipId) == clips.end())
            {
                clips.push_back(clipId);
            }
        };

        // What the track plays now: a clip launched on it, or the generators on its timeline. As
        // rendered, since that's what a Freeze pins.
        if (auto const view = m_launchViews.find(trackId); view != m_launchViews.end() && view->second.Rendered.Mode == seq::TrackPlayMode::Clip)
        {
            add(view->second.Rendered.ClipId);
            return clips;
        }

        for (auto const& placement : track->Timeline)
        {
            add(placement.ClipId);
        }

        return clips;
    }

    _Use_decl_annotations_
    void MainWindow::FreezeTrack(std::wstring const& trackId, bool frozen) noexcept
    {
        try
        {
            if (m_engine == nullptr)
            {
                return;
            }

            for (auto const& clipId : TrackGeneratorClips(trackId))
            {
                m_engine->SetGeneratorFrozen(clipId, frozen);
            }

            UpdateFreezeButton();
            ForEachClipEditorPane([](auto& pane) { pane.UpdateFreezeButton(); });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to freeze the track's generators.")
    }

    _Use_decl_annotations_
    bool MainWindow::TrackFrozen(std::wstring const& trackId) const
    {
        if (m_engine == nullptr)
        {
            return false;
        }

        auto const clips = TrackGeneratorClips(trackId);
        return std::any_of(clips.begin(), clips.end(), [this](std::wstring const& clipId) { return m_engine->IsGeneratorFrozen(clipId); });
    }
}
