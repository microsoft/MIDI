// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "AppEditCommand.h"
#include "PixelSnap.h"

#include "GeneratorNames.h"
#include "HarmonyFollow.h"
#include "SequenceRender.h"
#include "StringResources.h"
#include "ThemeCanvas.h"

namespace res = ::midisequencer::resources;
namespace documents = ::winrt::Microsoft::UI::Xaml::Documents;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double SceneWidth = 100.0;

        // The button after the last scene, which adds one.
        constexpr double AddSceneWidth = 32.0;
        constexpr double TicksPerFourFourBar = 3840.0;

        // Pixels from a clip's right end that resize it rather than move it.
        constexpr double ResizeEdge = 6.0;

        // How far a press has to move before it's a drag rather than a click.
        constexpr double DragThreshold = 4.0;

        xaml::GridLength Pixels(double value) noexcept
        {
            return xaml::GridLength{ value, xaml::GridUnitType::Pixel };
        }

        xaml::GridLength Star() noexcept
        {
            return xaml::GridLength{ 1, xaml::GridUnitType::Star };
        }

        xaml::GridLength Auto() noexcept
        {
            return xaml::GridLength{ 1, xaml::GridUnitType::Auto };
        }

        int64_t EffectiveLength(seq::Sequence const& doc, seq::Placement const& placement) noexcept
        {
            if (placement.Length > 0)
            {
                return placement.Length;
            }

            auto const clip = seq::FindClip(doc, placement.ClipId);
            return clip != nullptr ? std::max<int64_t>(1, clip->Length) : seq::TicksPerQuarterNote * 4;
        }

        // Every track's slots, in every folder, so a scene can be added or removed everywhere.
        void ForEachTrackMutable(std::vector<seq::Track>& tracks, std::function<void(seq::Track&)> const& visit)
        {
            for (auto& track : tracks)
            {
                visit(track);

                if (track.IsFolder)
                {
                    ForEachTrackMutable(track.Children, visit);
                }
            }
        }
    }

    // ---------------------------------------------------------------- helpers

    _Use_decl_annotations_
    media::SolidColorBrush MainWindow::BrushFor(seq::Color color) const
    {
        return media::SolidColorBrush{ color };
    }

    _Use_decl_annotations_
    media::Brush MainWindow::ThemeBrush(wchar_t const* key)
    {
        try
        {
            auto const dictionaries = RootGrid().Resources().ThemeDictionaries();
            auto const theme = RootGrid().ActualTheme() == xaml::ElementTheme::Light ? L"Light" : L"Default";
            auto const dictionary = dictionaries.Lookup(winrt::box_value(theme)).try_as<xaml::ResourceDictionary>();

            if (dictionary != nullptr && dictionary.HasKey(winrt::box_value(key)))
            {
                return dictionary.Lookup(winrt::box_value(key)).try_as<media::Brush>();
            }
        }
        catch (...)
        {
        }

        return media::SolidColorBrush{ m_palette.Text2 };
    }

    int64_t MainWindow::SnapGrid() const noexcept
    {
        return static_cast<int64_t>(seq::AppSettings::Current().SnapTicks());
    }

    int64_t MainWindow::DragSnapGrid() const noexcept
    {
        try
        {
            using winrt::Windows::UI::Core::CoreVirtualKeyStates;

            auto const alt = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(winrt::Windows::System::VirtualKey::Menu);

            if ((alt & CoreVirtualKeyStates::Down) == CoreVirtualKeyStates::Down)
            {
                return 0;
            }
        }
        catch (...)
        {
        }

        return SnapGrid();
    }

    _Use_decl_annotations_
    media::SolidColorBrush MainWindow::HeaderBackground(seq::ArrangeRow const& row) const
    {
        if (row.Kind == seq::ArrangeRowKind::Lane)
        {
            auto parent = row;
            parent.Kind = seq::ArrangeRowKind::Track;
            return HeaderBackground(parent);
        }
        // A style that draws the headers draws them behind the row (PlateHeaderRow).
        if ((row.Kind == seq::ArrangeRowKind::Track || row.Kind == seq::ArrangeRowKind::Folder || row.Kind == seq::ArrangeRowKind::Tempo) && HeadersPlated())
        {
            return media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() };
        }

        // A theme can color the headers as plates of its own (Aluminum).
        auto const themed = [this](std::wstring_view token) -> std::optional<winrt::Windows::UI::Color>
        {
            if (m_palette.Theme != nullptr && m_palette.Theme->HasToken(token))
            {
                return seq::ToUiColor(m_palette.Theme->Token(token));
            }

            return std::nullopt;
        };

        auto const selected = row.Kind != seq::ArrangeRowKind::Tempo && !row.TrackId.empty() && (row.TrackId == m_selectedTrackId || IsTrackSelected(row.TrackId));

        if (auto const color = themed(row.Kind == seq::ArrangeRowKind::Lane ? L"headerLane"
            : selected ? L"headerSelected"
            : row.Kind == seq::ArrangeRowKind::Folder ? L"headerFolder" : L"headerTrack"); color.has_value())
        {
            return media::SolidColorBrush{ *color };
        }

        if (row.Kind == seq::ArrangeRowKind::Lane)
        {
            return media::SolidColorBrush{ m_palette.Light ? seq::Rgba(0, 0, 0, 0.025) : seq::Rgba(0, 0, 0, 0.10) };
        }

        if (row.Kind != seq::ArrangeRowKind::Tempo && !row.TrackId.empty() && (row.TrackId == m_selectedTrackId || IsTrackSelected(row.TrackId)))
        {
            return media::SolidColorBrush{ seq::WithAlpha(m_palette.Accent, 0.06) };
        }

        if (row.Kind == seq::ArrangeRowKind::Folder)
        {
            return media::SolidColorBrush{ seq::WithAlpha(m_palette.Light ? seq::Rgba(0, 0, 0) : seq::Rgba(255, 255, 255), m_palette.Light ? 0.025 : 0.03) };
        }

        // Transparent still takes clicks; no background at all wouldn't.
        return media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() };
    }

    _Use_decl_annotations_
    std::wstring MainWindow::NextClipName(wchar_t const* stemKey) const
    {
        std::wstring const stem{ res::GetString(stemKey) };
        std::set<int64_t> used{};

        for (auto const& clip : m_doc.Clips)
        {
            if (clip.Name.size() > stem.size() + 1 && clip.Name.starts_with(stem) && clip.Name[stem.size()] == L' ')
            {
                try
                {
                    size_t consumed{ 0 };
                    auto const number = std::stoll(clip.Name.substr(stem.size() + 1), &consumed);

                    if (consumed == clip.Name.size() - stem.size() - 1)
                    {
                        used.insert(number);
                    }
                }
                catch (...)
                {
                }
            }
        }

        int64_t next{ 1 };

        while (used.contains(next))
        {
            ++next;
        }

        return stem + L" " + std::to_wstring(next);
    }

    // ---------------------------------------------------------------- canvases

    void MainWindow::CreateCanvases()
    {
        m_textPlayingLaunchedClip = res::GetString(L"PlayingLaunchedClip");
        m_textStoppedFromLauncher = res::GetString(L"StoppedFromLauncher");
        m_textBackToTimeline = res::GetString(L"BackToTimelineCaption");
        m_textBarFormat = res::GetString(L"BarFormat");
        m_textRecording = res::GetString(L"RecordingCaption");
        m_textGenerated = res::GetString(L"GeneratedAsItPlays");
        m_textEmptyLane = res::GetString(L"EmptyLaneHint");
        m_textClipLane = res::GetString(L"ClipLaneCaption");
        m_textEmptyLyrics = res::GetString(L"LyricsEmptyHint");
        m_textHarmonyEmpty = res::GetString(L"HarmonyEmptyHint");
        m_textAddChordBlock = res::GetString(L"HarmonyAddChordBlock");
        m_textHarmonyNoKey = res::GetString(L"HarmonyNoKeyHint");

        auto const make = [](controls::Grid const& host, bool underOthers)
        {
            canvasXaml::CanvasControl canvas{};
            canvas.ClearColor(winrt::Microsoft::UI::Colors::Transparent());

            // These are drawn again many times a second while a sequence plays; a size that isn't a
            // whole number of DIPs and pixels makes Win2D shake them by a pixel (ThemeCanvas.h).
            themeengine::KeepWholePixels(canvas);

            if (underOthers)
            {
                host.Children().InsertAt(0, canvas);
            }
            else
            {
                host.Children().Append(canvas);
            }

            return canvas;
        };

        m_rulerCanvas = MakeArrangeCanvas(ArrangeCanvas::Ruler);
        RulerHost().Children().Append(m_rulerCanvas);
        m_pinnedLaneCanvas = MakeArrangeCanvas(ArrangeCanvas::PinnedLanes);
        PinnedLaneHost().Children().Append(m_pinnedLaneCanvas);
        m_scrollLaneCanvas = MakeArrangeCanvas(ArrangeCanvas::ScrollLanes);
        ScrollLaneHost().Children().InsertAt(0, m_scrollLaneCanvas);
        m_pinnedLauncherCanvas = MakeArrangeCanvas(ArrangeCanvas::PinnedLauncher);
        PinnedLauncherHost().Children().Append(m_pinnedLauncherCanvas);
        m_scrollLauncherCanvas = MakeArrangeCanvas(ArrangeCanvas::ScrollLauncher);
        ScrollLauncherHost().Children().Append(m_scrollLauncherCanvas);
        m_editorCanvas = make(EditorCanvasHost(), false);
        m_editorCanvas.IsTabStop(true);
        automation::AutomationProperties::SetName(m_editorCanvas, res::GetString(L"EditorCanvasName"));

        auto weak = get_weak();

        m_editorCanvas.Draw([weak](canvasXaml::CanvasControl const& sender, canvasXaml::CanvasDrawEventArgs const& args)
        {
            if (auto strong = weak.get())
            {
                try
                {
                    strong->m_steadyEditor.Draw(sender, args, [&](canvas::CanvasDrawingSession const& ds)
                    {
                        if (strong->EditorShowsPattern())
                        {
                            strong->m_pattern.Draw(ds, static_cast<float>(sender.ActualWidth()), static_cast<float>(sender.ActualHeight()));
                        }
                        else
                        {
                            strong->DrawNotesEditor(ds, static_cast<float>(sender.ActualWidth()), static_cast<float>(sender.ActualHeight()));
                        }
                    });
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to draw the clip editor.")
            }
        });

        m_editorCanvas.PointerPressed([weak](auto&&, input::PointerRoutedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnEditorPressed(args); }
        });

        m_editorCanvas.PointerMoved([weak](auto&&, input::PointerRoutedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnEditorMoved(args); }
        });

        m_editorCanvas.PointerReleased([weak](auto&&, input::PointerRoutedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnEditorReleased(args); }
        });

        m_editorCanvas.PointerCaptureLost([weak](auto&&, input::PointerRoutedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnEditorReleased(args); }
        });

        m_editorCanvas.PointerExited([weak](auto&&, input::PointerRoutedEventArgs const&)
        {
            if (auto strong = weak.get()) { strong->UpdatePlayedHover(foundation::Point{ -1.0f, -1.0f }); }
        });

        m_editorCanvas.PointerWheelChanged([weak](auto&&, input::PointerRoutedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnEditorWheel(args); }
        });

        m_editorCanvas.KeyDown([weak](auto&&, input::KeyRoutedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnEditorKeyDown(args); }
        });

        m_editorCanvas.ContextRequested([weak](auto&&, input::ContextRequestedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnEditorContextRequested(args); }
        });

        HookArrangeKeyboard();
        SetUpTimelineBar();
        SetUpRollView();

        m_editorCanvas.SizeChanged([weak](auto&&, xaml::SizeChangedEventArgs const& args)
        {
            if (auto strong = weak.get())
            {
                // The first time the editor has a size, show the clip as it opens.
                if (args.PreviousSize().Height <= 1 && strong->m_roll.HasClip())
                {
                    strong->OpenRollView();
                }

                strong->InvalidateEditor();
            }
        });

        ScrollLaneHost().SizeChanged([weak](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->OnArrangeSizeChanged(); }
        });

        ScrollHeaderCanvas().SizeChanged([weak](auto&&, xaml::SizeChangedEventArgs const& args)
        {
            if (auto strong = weak.get())
            {
                // A canvas doesn't clip what it holds, and a header scrolled up would sit on the
                // pinned rows.
                media::RectangleGeometry clip{};
                clip.Rect(foundation::Rect{ 0, 0, args.NewSize().Width, args.NewSize().Height });
                strong->ScrollHeaderCanvas().Clip(clip);
                strong->PositionHeaders();
            }
        });

        SceneHeaderHost().SizeChanged([weak](auto&&, xaml::SizeChangedEventArgs const& args)
        {
            if (auto strong = weak.get())
            {
                media::RectangleGeometry clip{};
                clip.Rect(foundation::Rect{ 0, 0, args.NewSize().Width, args.NewSize().Height });
                strong->SceneHeaderHost().Clip(clip);
            }
        });

        ScrollHeaderCanvas().PointerWheelChanged([weak](auto&&, input::PointerRoutedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnLaneWheel(args); }
        });

        SceneHeaderHost().PointerWheelChanged([weak](auto&&, input::PointerRoutedEventArgs const& args)
        {
            if (auto strong = weak.get()) { strong->OnLauncherWheel(args, true); }
        });

    }

    _Use_decl_annotations_
    canvasXaml::CanvasControl& MainWindow::ArrangeCanvasSlot(ArrangeCanvas kind) noexcept
    {
        switch (kind)
        {
        case ArrangeCanvas::Ruler: return m_rulerCanvas;
        case ArrangeCanvas::PinnedLanes: return m_pinnedLaneCanvas;
        case ArrangeCanvas::ScrollLanes: return m_scrollLaneCanvas;
        case ArrangeCanvas::PinnedLauncher: return m_pinnedLauncherCanvas;
        default: return m_scrollLauncherCanvas;
        }
    }

    // One of the arrangement's canvases, with every handler it needs. It's made again when it
    // stops drawing while it's shown (ThemeCanvas.h), so nothing else may add handlers to it.
    _Use_decl_annotations_
    canvasXaml::CanvasControl MainWindow::MakeArrangeCanvas(ArrangeCanvas kind)
    {
        auto const weak = get_weak();
        auto const pinned = kind == ArrangeCanvas::PinnedLanes || kind == ArrangeCanvas::PinnedLauncher;
        auto const lanes = kind == ArrangeCanvas::PinnedLanes || kind == ArrangeCanvas::ScrollLanes;
        auto const launcher = kind == ArrangeCanvas::PinnedLauncher || kind == ArrangeCanvas::ScrollLauncher;

        canvasXaml::CanvasControl canvas{};
        canvas.ClearColor(winrt::Microsoft::UI::Colors::Transparent());

        // These are drawn again many times a second while a sequence plays; a size that isn't a
        // whole number of DIPs and pixels makes Win2D shake them by a pixel (ThemeCanvas.h).
        themeengine::KeepWholePixels(canvas);

        if (kind == ArrangeCanvas::ScrollLanes)
        {
            automation::AutomationProperties::SetName(canvas, res::GetString(L"TimelineCanvasName"));
        }
        else if (kind == ArrangeCanvas::ScrollLauncher)
        {
            automation::AutomationProperties::SetName(canvas, res::GetString(L"LauncherCanvasName"));
        }

        if (lanes)
        {
            canvas.Draw([weak, pinned](canvasXaml::CanvasControl const& sender, canvasXaml::CanvasDrawEventArgs const& args)
            {
                if (auto strong = weak.get())
                {
                    try
                    {
                        auto const& rows = pinned ? strong->m_layout.Pinned : strong->m_layout.Scrolling;
                        auto context = strong->DrawContext();
                        context.Creator = sender;
                        strong->m_steadyLanes[pinned ? 0 : 1].Draw(sender, args, [&](canvas::CanvasDrawingSession const& ds)
                        {
                            strong->m_renderer.DrawLanes(ds, static_cast<float>(sender.ActualWidth()), static_cast<float>(sender.ActualHeight()),
                                rows, pinned ? 0.0 : strong->m_scrollY, !pinned, context);
                            strong->DrawClipBox(ds, pinned);
                            strong->DrawKeyboardFocus(ds, sender);
                        });
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to draw the timeline.")
                }
            });

            canvas.PointerPressed([weak, pinned](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLanePressed(pinned, args); }
            });

            canvas.PointerMoved([weak, pinned](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLaneMoved(pinned, args); }
            });

            // The razor's line goes when the mouse leaves the lanes.
            canvas.PointerExited([weak](auto&&, auto&&)
            {
                if (auto strong = weak.get(); strong && strong->m_razor && !strong->m_razorTrackId.empty())
                {
                    strong->m_razorTrackId.clear();
                    strong->InvalidateArrange();
                }
            });

            canvas.PointerReleased([weak, pinned](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLaneReleased(pinned, args); }
            });

            canvas.PointerCaptureLost([weak, pinned](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLaneCaptureLost(pinned, args); }
            });

            canvas.PointerWheelChanged([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLaneWheel(args); }
            });

            canvas.DoubleTapped([weak, pinned](auto&&, input::DoubleTappedRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLaneDoubleTapped(pinned, args); }
            });

            canvas.RightTapped([weak, pinned](auto&&, input::RightTappedRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLaneRightTapped(pinned, args); }
            });
        }
        else if (launcher)
        {
            canvas.Draw([weak, pinned](canvasXaml::CanvasControl const& sender, canvasXaml::CanvasDrawEventArgs const& args)
            {
                if (auto strong = weak.get())
                {
                    try
                    {
                        auto const& rows = pinned ? strong->m_layout.Pinned : strong->m_layout.Scrolling;
                        auto context = strong->DrawContext();
                        context.Creator = sender;
                        strong->m_steadyLaunchers[pinned ? 0 : 1].Draw(sender, args, [&](canvas::CanvasDrawingSession const& ds)
                        {
                            strong->m_renderer.DrawLauncher(ds, static_cast<float>(sender.ActualWidth()), static_cast<float>(sender.ActualHeight()),
                                rows, pinned ? 0.0 : strong->m_scrollY, !pinned, context);
                            strong->DrawKeyboardFocus(ds, sender);
                        });
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to draw the clip launcher.")
                }
            });

            canvas.PointerPressed([weak, pinned](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLauncherPressed(pinned, args); }
            });

            canvas.DoubleTapped([weak, pinned](auto&&, input::DoubleTappedRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLauncherDoubleTapped(pinned, args); }
            });

            canvas.RightTapped([weak, pinned](auto&&, input::RightTappedRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLauncherRightTapped(pinned, args); }
            });

            canvas.PointerWheelChanged([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLauncherWheel(args, false); }
            });

            HookLauncherDrag(canvas, pinned);
        }
        else
        {
            canvas.Draw([weak](canvasXaml::CanvasControl const& sender, canvasXaml::CanvasDrawEventArgs const& args)
            {
                if (auto strong = weak.get())
                {
                    try
                    {
                        auto context = strong->DrawContext();
                        context.Creator = sender;
                        strong->m_steadyRuler.Draw(sender, args, [&](canvas::CanvasDrawingSession const& ds)
                        {
                            strong->m_renderer.DrawRuler(ds, static_cast<float>(sender.ActualWidth()), static_cast<float>(sender.ActualHeight()), context);
                        });
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to draw the ruler.")
                }
            });

            canvas.PointerPressed([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnRulerPressed(args); }
            });

            canvas.PointerMoved([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnRulerMoved(args); }
            });

            canvas.PointerReleased([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnRulerReleased(args); }
            });

            // Lost part way through a drag, say to Alt+Tab: what was dragged so far stays, and the drag
            // ends, so the pointer passing over later changes nothing.
            canvas.PointerCaptureLost([weak](auto&&, auto&&)
            {
                // A preview stops too: no note is left sounding.
                if (auto strong = weak.get())
                {
                    strong->StopSongPreview();
                }

                try
                {
                    if (auto strong = weak.get(); strong && strong->m_rulerDragging)
                    {
                        strong->m_rulerDragging = false;
                        strong->m_loopGrab = LoopGrab::None;

                        if (strong->m_playheadDragging)
                        {
                            strong->FinishPlayheadDrag();
                        }
                        else if (strong->m_rulerMoved)
                        {
                            strong->ApplyEngineSettings();
                        }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to end a drag on the ruler.")
            });

            canvas.PointerWheelChanged([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnLaneWheel(args); }
            });
        }

        if (kind == ArrangeCanvas::ScrollLanes || kind == ArrangeCanvas::ScrollLauncher)
        {
            HookArrangeCanvasKeyboard(canvas, launcher);
        }

        if (!launcher)
        {
            HookTimelinePinch(canvas);
        }

        // A wider launcher may show every scene, and a narrower one fewer.
        if (kind == ArrangeCanvas::ScrollLauncher)
        {
            canvas.SizeChanged([weak](auto&&, xaml::SizeChangedEventArgs const&)
            {
                if (auto strong = weak.get()) { strong->ScrollScenes(strong->m_sceneScrollX); }
            });
        }

        std::wstring what{ L"launcher" };

        switch (kind)
        {
        case ArrangeCanvas::Ruler: what = L"ruler"; break;
        case ArrangeCanvas::PinnedLanes: what = L"pinnedLanes"; break;
        case ArrangeCanvas::ScrollLanes: what = L"lanes"; break;
        case ArrangeCanvas::PinnedLauncher: what = L"pinnedLauncher"; break;
        default: break;
        }

        themeengine::WatchCanvas(canvas, std::move(what), [weak, kind](canvasXaml::CanvasControl const& stale)
        {
            try
            {
                auto const strong = weak.get();

                if (!strong || strong->m_closing)
                {
                    return themeengine::CanvasReplacement::NotNeeded;
                }

                auto& slot = strong->ArrangeCanvasSlot(kind);

                if (stale != slot)
                {
                    return themeengine::CanvasReplacement::NotNeeded;
                }

                // A new canvas would lose a clip, launcher or selection drag that's under way.
                if (strong->GestureActive())
                {
                    return themeengine::CanvasReplacement::Deferred;
                }

                auto const fresh = strong->MakeArrangeCanvas(kind);

                if (!themeengine::ReplaceCanvas(stale, fresh))
                {
                    return themeengine::CanvasReplacement::Failed;
                }

                slot = fresh;
                strong->InvalidateArrange();
                strong->InvalidateLaunchers();
                return themeengine::CanvasReplacement::Replaced;
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to replace a timeline canvas.")
            return themeengine::CanvasReplacement::Failed;
        });

        AttachArrangeStatusHints(canvas, kind);
        return canvas;
    }

    void MainWindow::OnArrangeSizeChanged() noexcept
    {
        try
        {
            UpdateScrollBars();
            PositionHeaders();
            InvalidateArrange();
            InvalidateLaunchers();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to lay out the timeline.")
    }

    seq::ArrangeDrawContext MainWindow::DrawContext()
    {
        seq::ArrangeDrawContext context{};
        context.Doc = &m_doc;
        context.Colors = &m_palette;
        context.View.PixelsPerTick = m_barWidth / TicksPerFourFourBar;
        context.View.ScrollX = m_scrollX;

        if (m_selectedPlacement != SIZE_MAX)
        {
            context.SelectedTrackId = m_selectedTrackId;
            context.SelectedPlacement = m_selectedPlacement;

            for (auto const& clip : SelectedClips())
            {
                if (!(clip.TrackId == m_selectedTrackId && clip.Placement == m_selectedPlacement))
                {
                    context.MoreClips.push_back(clip);
                }
            }
        }

        if (m_razor)
        {
            context.RazorTrackId = m_razorTrackId;
            context.RazorTick = m_razorTick;
        }

        context.SelectedSlotTrackId = m_selectedSlotTrackId;
        context.SelectedSlot = m_selectedSlot;

        context.LoopEnabled = LoopToggle().IsChecked().GetBoolean();
        context.LoopStart = m_loopStart;
        context.LoopEnd = m_loopEnd;

        context.Launch = &m_launchViews;
        context.Armed = &m_armed;

        if (m_recording && !m_recordingPreviewTrackId.empty())
        {
            context.RecordingTrackId = m_recordingPreviewTrackId;
            context.RecordingStartTick = m_recordingPreviewStart;
            context.RecordingNotes = &m_recordingPreview;
        }

        context.RecordingSlot = SlotRecordingView();

        context.NowTick = m_position;
        context.SceneWidth = SceneWidth;
        context.SceneScrollX = m_sceneScrollX;

        context.PlayingLaunchedClip = m_textPlayingLaunchedClip;
        context.StoppedFromLauncher = m_textStoppedFromLauncher;
        context.BackToTimeline = m_textBackToTimeline;
        context.BarFormat = m_textBarFormat;
        context.RecordingCaption = m_textRecording;
        context.GeneratedAsItPlays = m_textGenerated;
        context.EmptyLaneHint = m_textEmptyLane;
        context.ClipLaneCaption = m_textClipLane;
        context.EmptyLyricsHint = m_textEmptyLyrics;
        context.LyricBands = LyricBandsShown();
        context.LyricBandLabels = LyricBandLabels(context.LyricBands);

        context.SelectedLaneTrackId = m_selectedLaneTrackId;
        context.SelectedLaneId = m_selectedLaneId;
        context.SelectedLanePoint = m_selectedLanePoint;
        context.SelectedTempoPoint = m_selectedTempoPoint;

        context.SelectedChord = m_selectedChord;
        context.SelectedChords = SelectedChordIndices();

        if (m_harmonyDrag.Kind == HarmonyDragKind::SweepChords && m_harmonyDrag.Moved)
        {
            context.ChordSweep = std::pair{ m_harmonyDrag.SweepFrom, m_harmonyDrag.SweepTo };
        }

        context.SelectedKey = m_selectedKey;
        context.SelectedMeter = m_selectedMeter;
        context.DraggedMeter = m_meterDrag.Active && m_meterDrag.Moved ? m_meterDrag.Index : SIZE_MAX;
        context.DraggedMeterTick = m_meterDrag.ToTick;
        context.ScaleNames = &KeyScaleNames();
        context.ShowNumerals = seq::AppSettings::Current().ShowRomanNumerals();
        context.EmptyHarmonyHint = m_textHarmonyEmpty;
        context.AddChord = ChordPlaceholder();
        context.AddChordLabel = m_textAddChordBlock;
        context.NoKeyHint = m_textHarmonyNoKey;

        if (m_clipDrag.Active)
        {
            context.ClipDrag = m_clipDrag.View;
            context.ClipDragGroup = m_clipDrag.GroupViews;
        }

        if (m_pointDrag.What == PointDrag::Kind::TempoPoint)
        {
            context.TempoScale = m_pointDrag.Range;
        }

        return context;
    }

    double MainWindow::LaneWidth() noexcept
    {
        try
        {
            return std::max(1.0, ScrollLaneHost().ActualWidth());
        }
        catch (...)
        {
            return 1.0;
        }
    }

    double MainWindow::ScrollViewportHeight() noexcept
    {
        try
        {
            return std::max(1.0, ScrollLaneHost().ActualHeight());
        }
        catch (...)
        {
            return 1.0;
        }
    }

    void MainWindow::InvalidateArrange() noexcept
    {
        try
        {
            if (m_rulerCanvas != nullptr) { m_rulerCanvas.Invalidate(); }
            if (m_pinnedLaneCanvas != nullptr) { m_pinnedLaneCanvas.Invalidate(); }
            if (m_scrollLaneCanvas != nullptr) { m_scrollLaneCanvas.Invalidate(); }

            UpdatePlayhead();

            // The row's selection or its chords may have changed (MainWindowChords.cpp).
            QueueChordsPaneUpdate();
        }
        catch (...)
        {
        }
    }

    void MainWindow::InvalidateLaunchers() noexcept
    {
        try
        {
            if (LauncherColumn().Width().Value <= 0)
            {
                return;
            }

            if (m_pinnedLauncherCanvas != nullptr) { m_pinnedLauncherCanvas.Invalidate(); }
            if (m_scrollLauncherCanvas != nullptr) { m_scrollLauncherCanvas.Invalidate(); }
        }
        catch (...)
        {
        }
    }

    // ---------------------------------------------------------------- layout and headers

    void MainWindow::RebuildLayout() noexcept
    {
        try
        {
            m_layout = seq::BuildArrangeLayout(m_doc, LyricBandsShown().size());
            PinnedRow().Height(Pixels(m_layout.PinnedHeight));

            // A selection that no longer exists goes.
            if (!m_selectedTrackId.empty() && seq::FindTrack(m_doc, m_selectedTrackId) == nullptr)
            {
                m_selectedTrackId.clear();
                m_selectedPlacement = SIZE_MAX;
            }

            std::erase_if(m_selectedTrackIds, [this](std::wstring const& id) { return seq::FindTrack(m_doc, id) == nullptr; });

            if (!m_selectedTrackId.empty() && !IsTrackSelected(m_selectedTrackId))
            {
                m_selectedTrackIds.push_back(m_selectedTrackId);
            }

            if (m_selectedPlacement != SIZE_MAX)
            {
                auto const track = seq::FindTrack(m_doc, m_selectedTrackId);

                if (track == nullptr || m_selectedPlacement >= track->Timeline.size())
                {
                    m_selectedPlacement = SIZE_MAX;
                }
            }

            for (auto it = m_armed.begin(); it != m_armed.end();)
            {
                it = seq::FindTrack(m_doc, *it) == nullptr ? m_armed.erase(it) : std::next(it);
            }

            RebuildHeaders();
            RebuildSceneHeaders();
            UpdateScrollBars();
            InvalidateArrange();
            InvalidateLaunchers();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to lay out the tracks.")
    }

    void MainWindow::RebuildHeaders() noexcept
    {
        try
        {
            m_headerPlates.Remove(L"rows");
            PinnedHeaderCanvas().Children().Clear();
            ScrollHeaderCanvas().Children().Clear();
            m_pinnedHeaders.clear();
            m_scrollHeaders.clear();
            m_leds.clear();
            m_laneChips.clear();

            for (auto const& row : m_layout.Pinned)
            {
                auto element = MakeHeaderRow(row);
                PinnedHeaderCanvas().Children().Append(element);
                m_pinnedHeaders.emplace_back(row, element);
            }

            for (auto const& row : m_layout.Scrolling)
            {
                auto element = MakeHeaderRow(row);
                ScrollHeaderCanvas().Children().Append(element);
                m_scrollHeaders.emplace_back(row, element);
            }

            PositionHeaders();
            UpdateLaneChips(m_position);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the track headers.")
    }

    void MainWindow::PositionHeaders() noexcept
    {
        try
        {
            for (auto const& [row, element] : m_pinnedHeaders)
            {
                controls::Canvas::SetTop(element, row.Top);
            }

            auto const viewport = ScrollViewportHeight();

            for (auto const& [row, element] : m_scrollHeaders)
            {
                auto const top = row.Top - m_scrollY;
                auto const visible = top + row.Height >= 0 && top <= viewport;

                element.Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

                if (visible)
                {
                    controls::Canvas::SetTop(element, top);
                }
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    xaml::UIElement MainWindow::MakeHeaderRow(seq::ArrangeRow const& row)
    {
        if (row.Kind == seq::ArrangeRowKind::Lane)
        {
            return MakeLaneHeader(row);
        }

        if (row.Kind == seq::ArrangeRowKind::Lyrics)
        {
            return MakeLyricsHeader(row);
        }

        if (row.Kind == seq::ArrangeRowKind::Harmony)
        {
            return MakeHarmonyHeader(row);
        }

        if (row.Kind == seq::ArrangeRowKind::Meter)
        {
            return MakeMeterHeader(row);
        }

        controls::Grid grid{};
        grid.Width(m_headerWidth);
        grid.Height(row.Height);
        grid.BorderThickness(xaml::Thickness{ 0, 0, 1, 1 });
        grid.BorderBrush(BrushFor(m_palette.Divider));
        grid.Background(BrushFor(winrt::Microsoft::UI::Colors::Transparent()));
        grid.ColumnSpacing(6);
        grid.Padding(xaml::Thickness{ 0, 0, 8, 0 });

        // A short row has room for its name only, and a compact one for smaller buttons too.
        auto const oneLine = row.Height < seq::OneLineRowHeight;
        auto const compact = row.Height < 30.0;

        auto const columns = grid.ColumnDefinitions();

        auto const addColumn = [&columns](xaml::GridLength width)
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            columns.Append(column);
        };

        // strip, indent, chevron, icon, name, buttons, light
        addColumn(Pixels(4));
        addColumn(Pixels(row.Depth > 0 ? 14.0 * static_cast<double>(row.Depth) - 6.0 : 0.0));
        addColumn(Pixels(14));
        addColumn(Auto());
        addColumn(Star());
        addColumn(Auto());
        addColumn(Pixels(7));

        auto const place = [&grid](xaml::FrameworkElement const& element, int32_t column)
        {
            controls::Grid::SetColumn(element, column);
            grid.Children().Append(element);
        };

        auto const text3 = BrushFor(m_palette.Text3);

        if (row.Kind == seq::ArrangeRowKind::AddTrack)
        {
            controls::Button add{};
            add.Style(RootGrid().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>());
            add.Margin(xaml::Thickness{ 4, 0, 0, 0 });

            controls::StackPanel content{};
            content.Orientation(controls::Orientation::Horizontal);
            content.Spacing(6);

            controls::FontIcon plus{};
            plus.Glyph(L"\uE710");
            plus.FontSize(12);
            plus.Foreground(text3);
            content.Children().Append(plus);

            controls::TextBlock label{};
            label.Text(res::GetString(L"AddTrackRowText"));
            label.Foreground(BrushFor(m_palette.Text2));
            content.Children().Append(label);

            add.Content(content);
            automation::AutomationProperties::SetName(add, res::GetString(L"AddTrackRowText"));
            add.Click([weak = get_weak()](auto&&, auto&&)
            {
                if (auto strong = weak.get()) { strong->AddTrack(false); }
            });

            controls::Grid::SetColumnSpan(add, 4);
            place(add, 2);
            grid.BorderThickness(xaml::Thickness{ 0, 0, 1, 0 });

            return grid;
        }

        seq::Track const* track = row.Kind == seq::ArrangeRowKind::Tempo ? nullptr : seq::FindTrack(m_doc, row.TrackId);

        if (row.Kind != seq::ArrangeRowKind::Tempo && track == nullptr)
        {
            return grid;
        }

        auto const color = track != nullptr ? seq::FromRgb(track->Color) : seq::FromRgb(0xBDBDBD);
        grid.Background(HeaderBackground(row));

        // What a style draws behind the row (PlateHeaderRow).
        std::vector<std::pair<primitives::ToggleButton, std::wstring_view>> toggles{};
        shapes::Ellipse light{ nullptr };

        shapes::Rectangle strip{};
        strip.Fill(BrushFor(color));
        place(strip, 0);

        if (row.Depth > 0)
        {
            shapes::Rectangle guide{};
            guide.Width(1);
            guide.HorizontalAlignment(xaml::HorizontalAlignment::Right);
            guide.Margin(xaml::Thickness{ 0, 0, 1, 0 });
            guide.Fill(BrushFor(m_palette.Divider));
            place(guide, 1);
        }

        // Folders open and close with the chevron, and a track with automation shows or hides it.
        if (track != nullptr && (row.Kind == seq::ArrangeRowKind::Folder || (row.Kind == seq::ArrangeRowKind::Track && !track->Lanes.empty())))
        {
            auto const open = track->IsFolder ? track->Open : track->LanesOpen;

            controls::Button chevron{};
            chevron.Width(18);
            chevron.Height(compact ? 18 : 22);
            chevron.Padding(xaml::Thickness{ 0, 0, 0, 0 });
            chevron.MinWidth(0);
            chevron.MinHeight(0);
            chevron.Background(BrushFor(winrt::Microsoft::UI::Colors::Transparent()));
            chevron.BorderThickness(xaml::Thickness{ 0, 0, 0, 0 });
            chevron.Margin(xaml::Thickness{ -2, 0, -2, 0 });

            controls::FontIcon glyph{};
            glyph.Glyph(open ? L"\uE70D" : L"\uE76C");
            glyph.FontSize(9);
            glyph.Foreground(text3);
            chevron.Content(glyph);

            auto const nameKey = track->IsFolder
                ? (open ? L"CloseFolderFormat" : L"OpenFolderFormat")
                : (open ? L"HideAutomationFormat" : L"ShowAutomationFormat");

            automation::AutomationProperties::SetName(chevron, res::FormatString(nameKey, track->Name));
            controls::ToolTipService::SetToolTip(chevron, winrt::box_value(res::FormatString(nameKey, track->Name)));
            chevron.Click([weak = get_weak(), id = track->Id, folder = track->IsFolder](auto&&, auto&&)
            {
                if (auto strong = weak.get())
                {
                    if (folder)
                    {
                        strong->ToggleFolder(id);
                    }
                    else
                    {
                        strong->ToggleLanes(id);
                    }
                }
            });

            place(chevron, 2);
        }

        if (row.Kind == seq::ArrangeRowKind::Tempo || row.Kind == seq::ArrangeRowKind::Folder)
        {
            controls::FontIcon icon{};
            icon.Glyph(row.Kind == seq::ArrangeRowKind::Tempo ? L"\uE916" : L"\uE8B7");
            icon.FontSize(13);
            icon.Width(16);
            icon.Foreground(row.Kind == seq::ArrangeRowKind::Tempo ? BrushFor(m_palette.Text2) : BrushFor(color));
            place(icon, 3);
        }
        else if (track != nullptr && !oneLine)
        {
            // The picture of the device it plays to, from MIDI Settings or its transport, or of the
            // one it records from while it's armed, when the row has room for two lines. A track
            // without one keeps the space, so the names still line up.
            auto const& endpoint = m_armed.contains(track->Id) ? track->Source.Endpoint : track->Destination.Endpoint;
            auto const size = std::min(28.0, row.Height - 16.0);

            if (auto const picture = DevicePictureFor(endpoint, size); picture != nullptr)
            {
                place(picture, 3);
            }
            else
            {
                controls::Border space{};
                space.Width(size);
                place(space, 3);
            }
        }

        // name and what it plays to
        controls::StackPanel info{};
        info.VerticalAlignment(xaml::VerticalAlignment::Center);

        controls::TextBlock name{};
        name.FontSize(13);
        name.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());

        // A style can name the tracks in a face of its own (Vellum's Candara).
        if (m_palette.Theme != nullptr)
        {
            if (auto const face = m_palette.Theme->Font(L"names", {}); !face.empty())
            {
                name.FontFamily(media::FontFamily{ winrt::hstring{ face } });
                name.FontSize(14);
            }
        }
        name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        name.TextWrapping(xaml::TextWrapping::NoWrap);

        auto const addRun = [&name](std::wstring_view text, media::Brush const& brush, bool regular, double size, bool glyph)
        {
            documents::Run run{};
            run.Text(winrt::hstring{ text });

            if (brush != nullptr)
            {
                run.Foreground(brush);
            }

            if (regular)
            {
                run.FontWeight(winrt::Microsoft::UI::Text::FontWeights::Normal());
            }

            if (size > 0)
            {
                run.FontSize(size);
            }

            if (glyph)
            {
                run.FontFamily(media::FontFamily{ L"Segoe Fluent Icons,Segoe MDL2 Assets" });
            }

            name.Inlines().Append(run);
        };

        if (row.Kind == seq::ArrangeRowKind::Tempo)
        {
            addRun(res::GetString(L"TempoTrackName"), nullptr, false, 0, false);
            addRun(L"  ", nullptr, true, 0, false);
            addRun(L"\uE718", text3, true, 10, true);
        }
        else
        {
            if (!row.FolderName.empty())
            {
                addRun(row.FolderName + L" \u203A ", text3, true, 0, false);
            }

            addRun(track->Name, nullptr, false, 0, false);

            if (track->Pinned)
            {
                addRun(L"  ", nullptr, true, 0, false);
                addRun(L"\uE718", text3, true, 10, true);
            }

            if (track->IsFolder)
            {
                size_t count{ 0 };

                std::function<void(std::vector<seq::Track> const&)> countTracks = [&](std::vector<seq::Track> const& children)
                {
                    for (auto const& child : children)
                    {
                        if (child.IsFolder)
                        {
                            countTracks(child.Children);
                        }
                        else
                        {
                            ++count;
                        }
                    }
                };

                countTracks(track->Children);
                addRun(L"  " + std::wstring{ res::FormatString(count == 1 ? L"FolderCountOneFormat" : L"FolderCountFormat", count) }, text3, true, 11, false);
            }
        }

        info.Children().Append(name);

        if (track != nullptr && !track->IsFolder && row.Kind != seq::ArrangeRowKind::Tempo)
        {
            SetTrackCountsToolTip(name, track->Id);
        }

        if (!oneLine && (row.Kind == seq::ArrangeRowKind::Tempo || (track != nullptr && !track->IsFolder)))
        {
            controls::TextBlock sub{};
            sub.Tag(winrt::box_value(L"sub"));
            sub.FontSize(11);
            sub.Margin(xaml::Thickness{ 0, 1, 0, 0 });
            sub.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
            sub.TextWrapping(xaml::TextWrapping::NoWrap);
            sub.Foreground(text3);

            if (row.Kind == seq::ArrangeRowKind::Tempo)
            {
                auto const bpm = m_doc.Tempo.empty() ? 120.0 : m_doc.Tempo.front().BeatsPerMinute;
                auto const& meter = m_doc.Meter.empty() ? seq::MeterChange{} : m_doc.Meter.front();
                auto text = res::FormatString(L"TempoTrackSubFormat", std::format(L"{:g}", std::round(bpm * 100.0) / 100.0), meter.Numerator, meter.Denominator);

                if (!m_doc.Tags.empty())
                {
                    text = text + L" \u00B7 " + res::FormatString(m_doc.Tags.size() == 1 ? L"TagCountOneFormat" : L"TagCountFormat", m_doc.Tags.size());
                }

                sub.Text(text);
            }
            else
            {
                auto const missing = !track->Destination.Endpoint.IsEmpty() && !m_directory->Resolve(track->Destination.Endpoint).has_value();

                documents::Run glyph{};
                glyph.Text(m_armed.contains(track->Id) ? L"\uE720 " : L"\uE72A ");
                glyph.FontFamily(media::FontFamily{ L"Segoe Fluent Icons,Segoe MDL2 Assets" });
                glyph.FontSize(9);
                sub.Inlines().Append(glyph);

                documents::Run text{};
                text.Text(winrt::hstring{ m_armed.contains(track->Id) ? DescribeSource(*track) : HeaderDestinationText(*track) });
                sub.Inlines().Append(text);

                SetHeaderSubToolTip(sub, *track, m_armed.contains(track->Id));

                if (missing)
                {
                    sub.Foreground(ThemeBrush(L"SeqWarnTextBrush"));
                }
                else if (m_armed.contains(track->Id))
                {
                    sub.Foreground(ThemeBrush(L"SeqRecordTextBrush"));
                }
            }

            info.Children().Append(sub);
        }

        place(info, 4);

        // M, S, R and T
        if (row.Kind != seq::ArrangeRowKind::Tempo && track != nullptr)
        {
            controls::StackPanel buttons{};
            buttons.Orientation(controls::Orientation::Horizontal);
            buttons.Spacing(3);
            buttons.VerticalAlignment(xaml::VerticalAlignment::Center);

            auto const makeFlag = [&](wchar_t flag, bool on, seq::Color onFill, seq::Color onText, seq::Color offText, std::wstring_view nameKey, std::wstring_view kind)
            {
                primitives::ToggleButton toggle{};
                toggle.Width(compact ? 20 : 22);
                toggle.Height(compact ? 18 : 20);
                toggle.MinWidth(0);
                toggle.MinHeight(0);
                toggle.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                toggle.CornerRadius(xaml::CornerRadius{ 3, 3, 3, 3 });
                toggle.FontSize(compact ? 9 : 10);
                toggle.FontWeight(winrt::Microsoft::UI::Text::FontWeights::Bold());
                toggle.Content(winrt::box_value(winrt::hstring{ std::wstring(1, flag) }));
                toggle.IsChecked(on);

                auto const resources = toggle.Resources();
                auto const fill = BrushFor(onFill);
                auto const text = BrushFor(onText);
                auto const off = BrushFor(offText);
                auto const offFill = BrushFor(m_palette.Light ? seq::Rgba(0, 0, 0, 0.03) : seq::Rgba(255, 255, 255, 0.04));
                auto const stroke = BrushFor(m_palette.StrokeStrong);

                resources.Insert(winrt::box_value(L"ToggleButtonBackground"), offFill);
                resources.Insert(winrt::box_value(L"ToggleButtonBackgroundPointerOver"), BrushFor(m_palette.Light ? seq::Rgba(0, 0, 0, 0.06) : seq::Rgba(255, 255, 255, 0.08)));
                resources.Insert(winrt::box_value(L"ToggleButtonBackgroundPressed"), offFill);
                resources.Insert(winrt::box_value(L"ToggleButtonBorderBrush"), stroke);
                resources.Insert(winrt::box_value(L"ToggleButtonBorderBrushPointerOver"), stroke);
                resources.Insert(winrt::box_value(L"ToggleButtonBorderBrushPressed"), stroke);
                resources.Insert(winrt::box_value(L"ToggleButtonForeground"), off);
                resources.Insert(winrt::box_value(L"ToggleButtonForegroundPointerOver"), off);
                resources.Insert(winrt::box_value(L"ToggleButtonForegroundPressed"), off);
                resources.Insert(winrt::box_value(L"ToggleButtonBackgroundChecked"), fill);
                resources.Insert(winrt::box_value(L"ToggleButtonBackgroundCheckedPointerOver"), fill);
                resources.Insert(winrt::box_value(L"ToggleButtonBackgroundCheckedPressed"), fill);
                resources.Insert(winrt::box_value(L"ToggleButtonBorderBrushChecked"), fill);
                resources.Insert(winrt::box_value(L"ToggleButtonBorderBrushCheckedPointerOver"), fill);
                resources.Insert(winrt::box_value(L"ToggleButtonBorderBrushCheckedPressed"), fill);
                resources.Insert(winrt::box_value(L"ToggleButtonForegroundChecked"), text);
                resources.Insert(winrt::box_value(L"ToggleButtonForegroundCheckedPointerOver"), text);
                resources.Insert(winrt::box_value(L"ToggleButtonForegroundCheckedPressed"), text);

                automation::AutomationProperties::SetName(toggle, res::FormatString(nameKey, track->Name));
                controls::ToolTipService::SetToolTip(toggle, winrt::box_value(res::FormatString(nameKey, track->Name)));

                if (flag == L'M' || flag == L'S')
                {
                    // A click toggles; held longer, it holds (MainWindowMuteGroups.cpp).
                    AttachMomentaryFlag(toggle, track->Id, flag, seq::MomentarySource::Header);
                }
                else
                {
                    PassSpaceToTransport(toggle);

                    toggle.Click([weak = get_weak(), id = track->Id, flag](foundation::IInspectable const& sender, auto&&)
                    {
                        if (auto strong = weak.get())
                        {
                            auto const button = sender.try_as<primitives::ToggleButton>();
                            auto const value = button != nullptr && button.IsChecked() != nullptr && button.IsChecked().GetBoolean();
                            strong->ToggleTrackFlag(id, flag, value);
                        }
                    });
                }

                buttons.Children().Append(toggle);
                toggles.emplace_back(toggle, kind);
            };

            auto const dark = seq::FromRgb(0x1A1A1A);

            makeFlag(L'M', track->Muted, m_palette.Mute, dark, m_palette.Text3, L"MuteTrackFormat", L"mute");
            makeFlag(L'S', track->Soloed, m_palette.Solo, dark, m_palette.Text3, L"SoloTrackFormat", L"solo");

            if (!track->IsFolder)
            {
                makeFlag(L'R', m_armed.contains(track->Id), m_palette.Record, seq::FromRgb(0xFFFFFF), m_palette.Light ? m_palette.RecordText : seq::FromRgb(0xFF8A8E), L"ArmTrackFormat", L"record");

                // Live transpose (design section 66). Its name says the amount while it's moving notes.
                makeFlag(L'T', track->Transpose, m_palette.Transpose, m_palette.Light ? seq::FromRgb(0xFFFFFF) : dark, m_palette.Text3, L"LiveTransposeTrackFormat", L"transpose");

                if (auto const named = toggles.back().first; named != nullptr)
                {
                    auto const transposeName = TransposeFlagName(*track);
                    automation::AutomationProperties::SetName(named, transposeName);
                    controls::ToolTipService::SetToolTip(named, winrt::box_value(transposeName));
                }
            }
            else
            {
                // Folders have no R and no T.
                for (int32_t blanks = 0; blanks < 2; ++blanks)
                {
                    controls::Border blank{};
                    blank.Width(compact ? 20 : 22);
                    buttons.Children().Append(blank);
                }
            }

            place(buttons, 5);

            shapes::Ellipse led{};
            led.Width(7);
            led.Height(7);
            led.VerticalAlignment(xaml::VerticalAlignment::Center);
            led.Fill(BrushFor(m_palette.Light ? seq::Rgba(0, 0, 0, 0.12) : seq::Rgba(255, 255, 255, 0.14)));
            place(led, 6);

            m_leds.emplace(track->Id, led);
            light = led;
        }

        // Selecting, opening the setup, the track menu, and dragging it somewhere else.
        if (track != nullptr)
        {
            grid.Tapped([weak = get_weak(), id = track->Id](auto&&, input::TappedRoutedEventArgs const& args)
            {
                if (auto strong = weak.get())
                {
                    auto const control = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    auto const shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;

                    strong->ClickTrack(id, control, shift);

                    if (!control && !shift && strong->TrackInspector().Visibility() == xaml::Visibility::Visible)
                    {
                        strong->ShowInspector(id);
                    }

                    args.Handled(true);
                }
            });

            grid.DoubleTapped([weak = get_weak(), id = track->Id, folder = track->IsFolder](auto&&, input::DoubleTappedRoutedEventArgs const& args)
            {
                if (auto strong = weak.get())
                {
                    if (folder)
                    {
                        strong->ToggleFolder(id);
                    }
                    else
                    {
                        strong->ShowInspector(id);
                    }

                    args.Handled(true);
                }
            });

            grid.RightTapped([weak = get_weak(), id = track->Id, element = winrt::make_weak(grid)](auto&&, input::RightTappedRoutedEventArgs const& args)
            {
                auto strong = weak.get();
                auto anchor = element.get();

                if (strong && anchor)
                {
                    // A track among several selected keeps them selected, so the menu acts on all.
                    if (!strong->IsTrackSelected(id))
                    {
                        strong->SelectTrack(id);
                    }

                    strong->ShowTrackMenu(id, anchor, args.GetPosition(anchor));
                    args.Handled(true);
                }
            });

            grid.PointerPressed([weak = get_weak(), id = track->Id, pinned = row.Pinned](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnHeaderPressed(id, pinned, args); }
            });

            grid.PointerMoved([weak = get_weak(), pinned = row.Pinned](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto strong = weak.get()) { strong->OnHeaderMoved(pinned, args); }
            });

            automation::AutomationProperties::SetName(grid, winrt::hstring{ track->Name });
        }
        else
        {
            automation::AutomationProperties::SetName(grid, res::GetString(L"TempoTrackName"));
        }

        AddRowGrip(grid, row);
        PlateHeaderRow(row, track, grid, strip, toggles, light);
        AttachStatusHints(grid, [weak = get_weak(), trackId = row.TrackId, document = m_document.Id()](auto const& context)
        {
            auto window = weak.get();
            if (!window || window->m_document.Id() != document) { return seq::status::Hints{}; }
            if (auto native = seq::status::Native(context)) { return *native; }
            if (!seq::FindTrack(window->m_doc, trackId)) { return seq::status::Hints{}; }
            using seq::status::Gesture;
            return seq::status::Hints{
                Gesture(context.Control ? L"ActionHintCtrlClick" : context.Shift ? L"ActionHintShiftClick" : L"ActionHintClick", L"ActionHintSelectTracks"),
                Gesture(L"ActionHintDrag", L"ActionHintMoveTracks"),
                Gesture(L"ActionHintRightClick", L"ActionHintOpenMenu")
            };
        });

        return grid;
    }

    _Use_decl_annotations_
    xaml::UIElement MainWindow::MakeLaneHeader(seq::ArrangeRow const& row)
    {
        controls::Grid grid{};
        grid.Width(m_headerWidth);
        grid.Height(row.Height);
        grid.BorderThickness(xaml::Thickness{ 0, 0, 1, 1 });
        grid.BorderBrush(BrushFor(m_palette.Divider));
        grid.Background(HeaderBackground(row));
        grid.ColumnSpacing(6);
        grid.Padding(xaml::Thickness{ 0, 0, 8, 0 });

        auto const track = seq::FindTrack(m_doc, row.TrackId);

        if (track == nullptr)
        {
            return grid;
        }

        auto const found = std::find_if(track->Lanes.begin(), track->Lanes.end(), [&row](seq::AutomationLane const& lane) { return lane.Id == row.LaneId; });

        if (found == track->Lanes.end())
        {
            return grid;
        }

        auto const& lane = *found;
        auto const columns = grid.ColumnDefinitions();

        auto const addColumn = [&columns](xaml::GridLength width)
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            columns.Append(column);
        };

        auto capWidth = 4.0;
        if (auto const theme = m_headerPlates.Theme(); theme && theme->HasPart(L"header.cap"))
        {
            auto const cap = theme->Part(L"header.cap", {}, theme->TrackColor(track->Color));
            capWidth = cap->Width.value_or(4.0) + cap->Margin[1] + cap->Margin[3];
        }
        // Keep the track's nesting and device-picture space, then indent the child by 16 pixels.
        auto const indent = row.Depth > 0 ? 14.0 * static_cast<double>(row.Depth) - 6.0 : 0.0;
        addColumn(Pixels(capWidth + indent + 76.0));
        addColumn(Star());
        addColumn(Auto());
        addColumn(Auto());

        auto const place = [&grid](xaml::FrameworkElement const& element, int32_t column)
        {
            controls::Grid::SetColumn(element, column);
            grid.Children().Append(element);
        };

        PlateHeaderRow(row, track, grid, nullptr, {}, nullptr);
        shapes::Rectangle shade{};
        shade.Fill(BrushFor(seq::Rgba(0, 0, 0, m_palette.Light ? 0.06 : 0.14)));
        shade.IsHitTestVisible(false);
        controls::Grid::SetColumnSpan(shade, 4);
        grid.Children().Append(shade);

        controls::StackPanel info{};
        info.VerticalAlignment(xaml::VerticalAlignment::Center);

        controls::TextBlock name{};
        auto const label = LaneName(lane, track);
        name.Text(winrt::hstring{ label });
        name.FontSize(12);
        name.Foreground(BrushFor(m_palette.Text2));
        name.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        name.TextWrapping(xaml::TextWrapping::NoWrap);
        info.Children().Append(name);

        controls::TextBlock sub{};
        sub.Text(winrt::hstring{ LaneDescription(*track, lane) });
        sub.FontSize(11);
        sub.Margin(xaml::Thickness{ 0, 1, 0, 0 });
        sub.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        sub.TextWrapping(xaml::TextWrapping::NoWrap);
        sub.Foreground(BrushFor(m_palette.Text3));

        if (auto const tip = LaneIntervalToolTip(*track); !tip.empty())
        {
            controls::ToolTipService::SetToolTip(sub, winrt::box_value(tip));
        }

        info.Children().Append(sub);

        place(info, 1);

        // The value at the playhead, in a chip like the comps'.
        controls::Grid chip{};
        chip.Height(20);
        chip.VerticalAlignment(xaml::VerticalAlignment::Center);

        shapes::Rectangle pill{};
        pill.RadiusX(9.5);
        pill.RadiusY(9.5);
        pill.StrokeThickness(1);
        pill.UseLayoutRounding(false);
        pill.Stroke(BrushFor(m_palette.StrokeStrong));
        pill.Fill(BrushFor(m_palette.Light ? seq::Rgba(0, 0, 0, 0.03) : seq::Rgba(255, 255, 255, 0.04)));
        chip.Children().Append(pill);

        controls::TextBlock value{};
        value.FontSize(11);
        value.Margin(xaml::Thickness{ 7, 0, 7, 1 });
        value.VerticalAlignment(xaml::VerticalAlignment::Center);
        value.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        value.Foreground(BrushFor(m_palette.Text2));
        chip.Children().Append(value);
        place(chip, 2);

        m_laneChips.push_back(LaneChip{ track->Id, lane.Id, value });

        controls::Button add{};
        add.Style(RootGrid().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>());
        add.Width(24);
        add.Height(24);
        add.MinWidth(0);
        add.MinHeight(0);
        add.Padding(xaml::Thickness{ 0, 0, 0, 0 });
        add.VerticalAlignment(xaml::VerticalAlignment::Center);

        controls::FontIcon plus{};
        plus.Glyph(L"\uE710");
        plus.FontSize(11);
        add.Content(plus);

        auto const addName = res::FormatString(L"AddLaneToTrackFormat", track->Name);
        automation::AutomationProperties::SetName(add, addName);
        controls::ToolTipService::SetToolTip(add, winrt::box_value(addName));
        add.Click([weak = get_weak(), id = track->Id](auto&&, auto&&)
        {
            if (auto strong = weak.get()) { strong->ShowAddLaneDialog(id); }
        });

        place(add, 3);

        grid.Tapped([weak = get_weak(), id = track->Id](auto&&, input::TappedRoutedEventArgs const& args)
        {
            if (auto strong = weak.get())
            {
                strong->SelectTrack(id);
                args.Handled(true);
            }
        });

        // Only the name renames, so a quick double click on the add button doesn't.
        info.DoubleTapped([weak = get_weak(), id = track->Id, laneId = lane.Id](auto&&, input::DoubleTappedRoutedEventArgs const& args)
        {
            if (auto strong = weak.get())
            {
                strong->RenameLane(id, laneId);
                args.Handled(true);
            }
        });

        grid.RightTapped([weak = get_weak(), id = track->Id, laneId = lane.Id, element = winrt::make_weak(grid)](auto&&, input::RightTappedRoutedEventArgs const& args)
        {
            auto strong = weak.get();
            auto anchor = element.get();

            if (strong && anchor)
            {
                strong->ShowLaneRowMenu(id, laneId, std::nullopt, anchor, args.GetPosition(anchor));
                args.Handled(true);
            }
        });

        automation::AutomationProperties::SetName(grid, res::FormatString(L"LaneRowNameFormat", label, track->Name));
        return grid;
    }

    void MainWindow::UpdateLeds() noexcept
    {
        try
        {
            if (m_leds.empty())
            {
                return;
            }

            auto const playing = m_engine != nullptr && m_engine->IsPlaying();
            auto const lit = BrushFor(m_palette.Play);
            auto const dim = BrushFor(m_palette.Light ? seq::Rgba(0, 0, 0, 0.12) : seq::Rgba(255, 255, 255, 0.14));

            // A style that draws the lights reads whether each is on from its tag.
            auto const plated = HeaderLedsPlated();
            auto relight = false;

            for (auto const& [id, led] : m_leds)
            {
                auto on = false;

                if (playing)
                {
                    if (auto const track = seq::FindTrack(m_doc, id); track != nullptr && !track->Muted)
                    {
                        if (auto view = m_launchViews.find(id); view != m_launchViews.end() && view->second.Mode == seq::TrackPlayMode::Clip)
                        {
                            on = true;
                        }
                        else if (track->IsFolder)
                        {
                            on = false;
                        }
                        else
                        {
                            for (auto const& placement : track->Timeline)
                            {
                                if (m_position >= placement.Tick && m_position < placement.Tick + EffectiveLength(m_doc, placement))
                                {
                                    on = true;
                                    break;
                                }
                            }
                        }
                    }
                }

                if (plated)
                {
                    if (winrt::unbox_value_or<bool>(led.Tag(), false) != on)
                    {
                        led.Tag(winrt::box_value(on));
                        relight = true;
                    }

                    continue;
                }

                auto const current = led.Fill().try_as<media::SolidColorBrush>();
                auto const want = on ? lit.Color() : dim.Color();

                if (current == nullptr || current.Color() != want)
                {
                    led.Fill(on ? lit : dim);
                }
            }

            if (relight)
            {
                m_headerPlates.Invalidate();
            }
        }
        catch (...)
        {
        }
    }

    void MainWindow::RebuildSceneHeaders() noexcept
    {
        try
        {
            m_headerPlates.Remove(L"scenes");
            SceneHeaderHost().Children().Clear();
            m_sceneThenParts.clear();
            m_sceneThenShown.reset();

            m_sceneHeaderPanel = controls::StackPanel{};
            m_sceneHeaderPanel.Orientation(controls::Orientation::Horizontal);
            m_sceneHeaderPanel.HorizontalAlignment(xaml::HorizontalAlignment::Left);

            // Scenes deleted, or a narrower launcher, can leave it scrolled past the last scene.
            auto const shown = m_scrollLauncherCanvas != nullptr ? m_scrollLauncherCanvas.ActualWidth() : 0.0;
            m_sceneScrollX = std::clamp(m_sceneScrollX, 0.0, std::max(0.0, static_cast<double>(m_doc.Scenes.size()) * SceneWidth + AddSceneWidth - shown));

            media::TranslateTransform shift{};
            shift.X(-m_sceneScrollX);
            m_sceneHeaderPanel.RenderTransform(shift);

            for (size_t scene = 0; scene < m_doc.Scenes.size(); ++scene)
            {
                auto const& value = m_doc.Scenes[scene];

                controls::Button button{};
                button.Width(SceneWidth);
                button.Height(32);
                button.MinHeight(0);
                button.Padding(xaml::Thickness{ 8, 0, 6, 0 });
                button.CornerRadius(xaml::CornerRadius{ 0, 0, 0, 0 });
                button.BorderThickness(xaml::Thickness{ 0, 0, 1, 0 });
                button.BorderBrush(BrushFor(m_palette.Divider));
                button.Background(BrushFor(winrt::Microsoft::UI::Colors::Transparent()));
                button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);

                // seq.css .scene: the number and name, and the play triangle at the right.
                controls::Grid content{};
                content.ColumnSpacing(6);

                controls::ColumnDefinition labelColumn{};
                labelColumn.Width(Star());
                content.ColumnDefinitions().Append(labelColumn);

                controls::ColumnDefinition playColumn{};
                playColumn.Width(Auto());
                content.ColumnDefinitions().Append(playColumn);

                controls::TextBlock label{};
                label.FontSize(12);
                label.VerticalAlignment(xaml::VerticalAlignment::Center);
                label.TextTrimming(xaml::TextTrimming::CharacterEllipsis);

                documents::Run number{};
                number.Text(winrt::hstring{ std::to_wstring(scene + 1) });
                number.Foreground(BrushFor(m_palette.Text3));
                label.Inlines().Append(number);

                if (!value.Name.empty())
                {
                    documents::Run text{};
                    text.Text(L"  " + value.Name);
                    label.Inlines().Append(text);
                }

                content.Children().Append(label);

                controls::FontIcon play{};
                play.Glyph(L"\uE768");
                play.FontSize(10);
                play.VerticalAlignment(xaml::VerticalAlignment::Center);
                play.Foreground(BrushFor(m_palette.Text2));
                controls::Grid::SetColumn(play, 1);
                content.Children().Append(play);

                button.Content(content);
                PlateScene(button, label, number, play);

                auto const accessible = value.Name.empty()
                    ? res::FormatString(L"LaunchSceneFormat", scene + 1)
                    : res::FormatString(L"LaunchNamedSceneFormat", scene + 1, value.Name);

                automation::AutomationProperties::SetName(button, accessible);
                controls::ToolTipService::SetToolTip(button, winrt::box_value(accessible));
                AddSceneThenParts(content, play, button, accessible);

                button.Click([weak = get_weak(), scene](auto&&, auto&&)
                {
                    if (auto strong = weak.get()) { strong->LaunchScene(scene); }
                });

                // The scene's menu (MainWindowSceneThen.cpp): a right-click, a long press,
                // Shift+F10 or the Menu key, so Then and Recall a state work from the keyboard too.
                button.ContextRequested([weak = get_weak(), scene, element = winrt::make_weak(button)](auto&&, input::ContextRequestedEventArgs const& args)
                {
                    try
                    {
                        auto strong = weak.get();
                        auto anchor = element.get();

                        if (!strong || !anchor)
                        {
                            return;
                        }

                        args.Handled(true);

                        foundation::Point point{};
                        std::optional<foundation::Point> at{};

                        if (args.TryGetPosition(anchor, point))
                        {
                            at = point;
                        }

                        strong->ShowSceneMenu(scene, anchor, at);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to show a scene's menu.")
                });

                m_sceneHeaderPanel.Children().Append(button);
            }

            UpdateSceneThen();

            // The stage view's pads are the same scenes (MainWindowStage.cpp); they're made again
            // only when the scenes or the colors changed.
            UpdateStageView();

            controls::Button add{};
            add.Width(AddSceneWidth);
            add.Height(32);
            add.MinHeight(0);
            add.MinWidth(0);
            add.Padding(xaml::Thickness{ 0, 0, 0, 0 });
            add.CornerRadius(xaml::CornerRadius{ 0, 0, 0, 0 });
            add.BorderThickness(xaml::Thickness{ 0, 0, 0, 0 });
            add.Background(BrushFor(winrt::Microsoft::UI::Colors::Transparent()));

            controls::FontIcon plus{};
            plus.Glyph(L"\uE710");
            plus.FontSize(11);
            plus.Foreground(BrushFor(m_palette.Text3));
            add.Content(plus);

            automation::AutomationProperties::SetName(add, res::GetString(L"MenuAddScene"));
            controls::ToolTipService::SetToolTip(add, winrt::box_value(res::GetString(L"MenuAddScene")));
            add.Click([weak = get_weak()](auto&&, auto&&)
            {
                if (auto strong = weak.get()) { strong->AddScene(); }
            });

            m_sceneHeaderPanel.Children().Append(add);
            SceneHeaderHost().Children().Append(m_sceneHeaderPanel);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the scene headers.")
    }

    void MainWindow::UpdateScrollBars() noexcept
    {
        try
        {
            m_updatingScrollBars = true;

            auto const viewport = ScrollViewportHeight();
            auto const content = m_layout.ScrollingHeight;
            auto const maximumY = std::max(0.0, content - viewport + 8.0);

            m_scrollY = std::clamp(m_scrollY, 0.0, maximumY);

            VerticalScroll().Maximum(maximumY);
            VerticalScroll().ViewportSize(viewport);
            VerticalScroll().LargeChange(std::max(1.0, viewport * 0.9));
            VerticalScroll().Value(m_scrollY);
            VerticalScroll().Visibility(maximumY > 0 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            // Across, the timeline's own scroll bar (MainWindowTimelineBar.cpp) shows where it is.
            auto const pixelsPerTick = m_barWidth / TicksPerFourFourBar;
            auto const view = TimelineView();
            auto const limits = TimelineLimits();
            m_scrollX = std::clamp(m_scrollX, 0.0, std::max(0.0, (limits.End - view.Span) * pixelsPerTick));
            m_timelineBar.Invalidate();

            m_updatingScrollBars = false;
        }
        catch (...)
        {
            m_updatingScrollBars = false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnVerticalScrollChanged(foundation::IInspectable const&, primitives::RangeBaseValueChangedEventArgs const& args)
    {
        if (m_updatingScrollBars)
        {
            return;
        }

        m_scrollY = args.NewValue();
        PositionHeaders();
        InvalidateArrange();
        InvalidateLaunchers();
    }



    _Use_decl_annotations_
    void MainWindow::SetZoom(double barWidth, double anchorX) noexcept
    {
        try
        {
            // Through the scroll bar's limits, so zooming out stops at the whole sequence.
            auto const tick = (anchorX + m_scrollX) / (m_barWidth / TicksPerFourFourBar);
            SetTimelineView(seq::ZoomAbout(TimelineView(), barWidth / m_barWidth, tick, TimelineLimits()));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to zoom the timeline.")
    }

    _Use_decl_annotations_
    void MainWindow::ScrollToTick(int64_t tick) noexcept
    {
        m_scrollX = std::max(0.0, static_cast<double>(tick) * (m_barWidth / TicksPerFourFourBar) - LaneWidth() * 0.1);
        UpdateScrollBars();
        InvalidateArrange();
    }

    void MainWindow::UpdatePlayhead() noexcept
    {
        try
        {
            UpdateLyricsBar();
            m_timelineBar.PlayheadMoved(m_position);
            MovePlayheadLine();
        }
        catch (...)
        {
        }
    }

    // Only the line and its marker: cheap enough for every refresh of the display (OnDisplayFrame).
    void MainWindow::MovePlayheadLine() noexcept
    {
        try
        {
            auto const x = static_cast<double>(m_position) * (m_barWidth / TicksPerFourFourBar) - m_scrollX;
            auto const width = LaneWidth();

            if (x < -1.0 || x > width)
            {
                PlayheadGroup().Visibility(xaml::Visibility::Collapsed);
                return;
            }

            PlayheadGroup().Visibility(xaml::Visibility::Visible);

            // The line and its marker sit in one group, placed once in whole physical pixels around
            // the group's origin; each frame only moves the group, also to a whole pixel. So the
            // line keeps its width, and the marker stays centered on it (#1324).
            auto const scale = Content().XamlRoot() != nullptr ? Content().XamlRoot().RasterizationScale() : 1.0;
            auto const lineWidth = seq::WholePixels(1.5, scale);
            auto const lineLeft = seq::SnapToPixel(-lineWidth / 2.0, scale);
            auto const markerLeft = seq::SnapToPixel(lineLeft + lineWidth / 2.0 - 5.5, scale);
            auto const height = std::max(0.0, PlayheadLayer().ActualHeight());

            if (PlayheadLine().Width() != lineWidth || PlayheadLine().Height() != height || controls::Canvas::GetLeft(PlayheadLine()) != lineLeft)
            {
                PlayheadLine().Width(lineWidth);
                PlayheadLine().Height(height);
                controls::Canvas::SetLeft(PlayheadLine(), lineLeft);
                controls::Canvas::SetTop(PlayheadLine(), 0);
                controls::Canvas::SetLeft(PlayheadMarker(), markerLeft);
                controls::Canvas::SetTop(PlayheadMarker(), 24);
                controls::Canvas::SetLeft(PlayheadHandle(), seq::SnapToPixel(lineLeft + lineWidth / 2.0 - 4.5, scale));
                controls::Canvas::SetTop(PlayheadHandle(), 0);
            }

            PlayheadShift().X(seq::SnapToPixel(x, scale));
        }
        catch (...)
        {
        }
    }

    // ---------------------------------------------------------------- tracks

    _Use_decl_annotations_
    void MainWindow::SelectTrack(std::wstring const& trackId) noexcept
    {
        try
        {
            if (m_selectedTrackId == trackId)
            {
                // Already the one selected: only the others go.
                if (m_selectedTrackIds.size() > 1)
                {
                    m_selectedTrackIds.assign(1, trackId);
                    m_selectionAnchorId = trackId;
                    RefreshHeaderBackgrounds();
                }

                return;
            }

            m_selectedTrackId = trackId;
            m_selectedPlacement = SIZE_MAX;
            m_selectedTrackIds.clear();

            if (!trackId.empty())
            {
                m_selectedTrackIds.push_back(trackId);
            }

            m_selectionAnchorId = trackId;

            // In place: rebuilding the headers here would remove the one being double-clicked.
            RefreshHeaderBackgrounds();
            FollowSelectionInInspector();

            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select a track.")
    }

    _Use_decl_annotations_
    void MainWindow::ToggleFolder(std::wstring const& trackId) noexcept
    {
        try
        {
            auto const folder = seq::FindTrack(m_doc, trackId);

            if (folder == nullptr || !folder->IsFolder)
            {
                return;
            }

            // Kept in the file so the sequence opens the way it was left, but not an edit to undo.
            folder->Open = !folder->Open;
            m_dirty = true;
            ++m_version;

            RebuildLayout();
            UpdateTitle();
            UpdateSavedState();

            if (m_autosaveTimer != nullptr && !m_path.empty() && !m_readOnly)
            {
                m_autosaveTimer.Stop();
                m_autosaveTimer.Start();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open or close a folder.")
    }

    _Use_decl_annotations_
    void MainWindow::ToggleTrackFlag(std::wstring const& trackId, wchar_t flag, bool value) noexcept
    {
        try
        {
            if (flag == L'T')
            {
                SetTrackTranspose(trackId, value);
                return;
            }

            if (flag == L'I')
            {
                SetTrackFollowsIntensity(trackId, value);
                return;
            }

            if (flag == L'E')
            {
                SetTrackEffects(trackId, value);
                return;
            }

            if (flag == L'R')
            {
                if (value)
                {
                    m_armed.insert(trackId);
                }
                else
                {
                    m_armed.erase(trackId);
                }

                UpdateEchoRoutes();
                PrepareConnectionsAsync();
                RebuildHeaders();
                InvalidateLaunchers();

                if (value)
                {
                    if (auto const track = seq::FindTrack(m_doc, trackId); track != nullptr && track->Source.Endpoint.IsEmpty())
                    {
                        ShowMessage(res::GetString(L"ArmedWithoutSource"));
                    }
                }

                return;
            }

            auto const name = std::wstring{ res::GetString(flag == L'M' ? (value ? L"UndoMute" : L"UndoUnmute") : (value ? L"UndoSolo" : L"UndoUnsolo")) };

            EditTracks(name, [&](seq::Sequence& doc)
            {
                if (flag == L'M')
                {
                    // Unmuting a track in a mute group mutes the rest of the group (design section 76).
                    seq::SetTrackMuted(doc, trackId, value);
                }
                else if (auto track = seq::FindTrack(doc, trackId); track != nullptr)
                {
                    track->Soloed = value;
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change a track.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowTrackMenu(std::wstring const& trackId, xaml::UIElement const& anchor, foundation::Point point)
    {
        auto const track = seq::FindTrack(m_doc, trackId);

        if (track == nullptr)
        {
            return;
        }

        controls::MenuFlyout menu{};
        auto weak = get_weak();

        auto const add = [&menu](winrt::hstring const& text, wchar_t const* glyph, std::function<void()> action, bool enabled = true)
        {
            controls::MenuFlyoutItem item{};
            item.Text(text);
            item.IsEnabled(enabled);

            if (glyph != nullptr)
            {
                controls::FontIcon icon{};
                icon.Glyph(glyph);
                item.Icon(icon);
            }

            item.Click([action](auto&&, auto&&) { action(); });
            menu.Items().Append(item);
        };

        if (!track->IsFolder)
        {
            add(res::GetString(L"MenuTrackSetup"), L"\uE713", [weak, trackId]() { if (auto s = weak.get()) { s->ShowInspector(trackId); } });
            add(res::GetString(L"MenuAddLane"), L"\uE9D2", [weak, trackId]() { if (auto s = weak.get()) { s->ShowAddLaneDialog(trackId); } });
            add(res::GetString(L"MenuAskControllerNames"), nullptr, [weak, trackId]()
            {
                if (auto s = weak.get()) { s->AskDeviceForControllerNames(trackId); }
            }, !m_ciAsking && !m_soundQuery && !track->Destination.Endpoint.IsEmpty());

            if (!track->Lanes.empty())
            {
                add(res::GetString(track->LanesOpen ? L"MenuHideAutomation" : L"MenuShowAutomation"), nullptr, [weak, trackId]()
                {
                    if (auto s = weak.get()) { s->ToggleLanes(trackId); }
                });
            }

            AddMergeTrackMenu(menu, trackId);
            add(res::GetString(L"MenuDuplicateTrack"), L"\uE8C8", [weak, trackId]() { if (auto s = weak.get()) { s->DuplicateTrack(trackId); } });
        }

        add(res::GetString(L"MenuRename"), L"\uE8AC", [weak, trackId]() { if (auto s = weak.get()) { s->BeginRenameTrack(trackId); } });

        add(res::GetString(track->Pinned ? L"MenuUnpin" : L"MenuPin"), L"\uE718", [weak, trackId]()
        {
            if (auto s = weak.get())
            {
                s->EditTracks(std::wstring{ res::GetString(L"UndoPin") }, [&](seq::Sequence& doc)
                {
                    if (auto t = seq::FindTrack(doc, trackId); t != nullptr)
                    {
                        t->Pinned = !t->Pinned;
                    }
                });
            }
        });

        // Compact rows are one line of the name tall. Every selected track changes when this is
        // one of them.
        {
            auto const targets = IsTrackSelected(trackId) ? SelectedTrackIds() : std::vector<std::wstring>{ trackId };
            auto allCompact{ true };
            auto anyChanged{ false };

            for (auto const& id : targets)
            {
                if (auto const target = seq::FindTrack(m_doc, id); target != nullptr)
                {
                    allCompact = allCompact && target->Height == seq::MinimumTrackRowHeight;
                    anyChanged = anyChanged || target->Height != 0;
                }
            }

            controls::ToggleMenuFlyoutItem compact{};
            compact.Text(res::GetString(targets.size() > 1 ? L"MenuCompactTracks" : L"MenuCompact"));
            compact.IsChecked(allCompact);
            compact.Click([weak, targets, allCompact](auto&&, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->SetTracksHeight(targets, allCompact ? uint16_t{ 0 } : seq::MinimumTrackRowHeight);
                }
            });
            menu.Items().Append(compact);

            if (anyChanged && !allCompact)
            {
                add(res::GetString(L"MenuStandardHeight"), nullptr, [weak, targets]()
                {
                    if (auto s = weak.get()) { s->SetTracksHeight(targets, 0); }
                });
            }
        }

        // Colors
        {
            controls::MenuFlyoutSubItem colors{};
            colors.Text(res::GetString(L"MenuColor"));

            controls::FontIcon icon{};
            icon.Glyph(L"\uE790");
            colors.Icon(icon);

            auto const& swatches = seq::TrackColorSwatches();

            for (size_t i = 0; i < swatches.size(); ++i)
            {
                auto const swatch = swatches[i];

                controls::MenuFlyoutItem item{};
                item.Text(res::GetString(std::wstring{ L"SwatchName" } + std::to_wstring(i)));

                controls::FontIcon dot{};
                dot.Glyph(L"\uEA3B");
                dot.Foreground(BrushFor(seq::FromRgb(swatch)));
                item.Icon(dot);

                item.Click([weak, trackId, swatch](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->EditTracks(std::wstring{ res::GetString(L"UndoColor") }, [&](seq::Sequence& doc)
                        {
                            if (auto t = seq::FindTrack(doc, trackId); t != nullptr)
                            {
                                t->Color = swatch;
                            }
                        });
                    }
                });

                colors.Items().Append(item);
            }

            // Any color, with the picker the Appearance settings use.
            {
                controls::MenuFlyoutItem custom{};
                custom.Text(res::GetString(L"MenuCustomColor"));

                controls::FontIcon dot{};
                dot.Glyph(L"\uE790");
                custom.Icon(dot);

                auto const anchorCopy = anchor;
                custom.Click([weak, trackId, anchorCopy, point](auto&&, auto&&)
                {
                    if (auto s = weak.get()) { s->ShowTrackColorPicker(trackId, anchorCopy, point); }
                });

                colors.Items().Append(controls::MenuFlyoutSeparator{});
                colors.Items().Append(custom);
            }

            menu.Items().Append(colors);
        }

        // Score notation: whether a MusicXML export writes the track as drums or as pitched notes.
        // Auto writes channel 10 as drums. Only the score changes: the track's channel, routing
        // and playback stay the same.
        if (!track->IsFolder)
        {
            controls::MenuFlyoutSubItem notation{};
            notation.Text(res::GetString(L"MenuScoreNotation"));
            controls::ToolTipService::SetToolTip(notation, winrt::box_value(res::GetString(L"MenuScoreNotationToolTip")));

            struct NotationChoice
            {
                seq::TrackNotation Value;
                wchar_t const* Key;
            };

            static constexpr NotationChoice choices[]{
                { seq::TrackNotation::Auto, L"MenuScoreNotationAuto" },
                { seq::TrackNotation::Pitched, L"MenuScoreNotationPitched" },
                { seq::TrackNotation::Percussion, L"MenuScoreNotationPercussion" },
            };

            auto const document = m_document.Id();

            for (auto const& choice : choices)
            {
                controls::RadioMenuFlyoutItem item{};
                item.Text(res::GetString(choice.Key));
                item.GroupName(L"TrackNotation");
                item.IsChecked(track->Notation == choice.Value);
                item.Click([weak, trackId, document, value = choice.Value](auto&&, auto&&)
                {
                    try
                    {
                        if (auto s = weak.get())
                        {
                            if (s->m_document.Id() != document)
                            {
                                auto const stale = seq::CommandStale(seq::StaleReason::DocumentChanged);
                                MIDIAPP_LOG_INFO(seq::DescribeForLog(L"track.scoreNotation", stale).c_str());
                                s->ShowMessage(res::GetString(stale.MessageKey));
                                return;
                            }

                            // Picking the one already chosen changes nothing, so it isn't an undo step.
                            if (auto const current = seq::FindTrack(s->m_doc, trackId); current == nullptr || current->IsFolder || current->Notation == value)
                            {
                                return;
                            }

                            s->EditTracks(std::wstring{ res::GetString(L"UndoScoreNotation") }, [&](seq::Sequence& doc)
                            {
                                if (auto t = seq::FindTrack(doc, trackId); t != nullptr && !t->IsFolder)
                                {
                                    t->Notation = value;
                                }
                            });
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to change the track's score notation.")
                });
                notation.Items().Append(item);
            }

            menu.Items().Append(notation);
        }

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        add(res::GetString(L"MenuMoveUp"), L"\uE74A", [weak, trackId]()
        {
            if (auto s = weak.get())
            {
                s->EditTracks(std::wstring{ res::GetString(L"UndoMoveTrack") }, [&](seq::Sequence& doc) { seq::MoveTrackBy(doc, trackId, -1); });
            }
        });

        add(res::GetString(L"MenuMoveDown"), L"\uE74B", [weak, trackId]()
        {
            if (auto s = weak.get())
            {
                s->EditTracks(std::wstring{ res::GetString(L"UndoMoveTrack") }, [&](seq::Sequence& doc) { seq::MoveTrackBy(doc, trackId, 1); });
            }
        });

        // Into a folder, or out to the top level.
        {
            controls::MenuFlyoutSubItem move{};
            move.Text(res::GetString(L"MenuMoveToFolder"));

            controls::FontIcon icon{};
            icon.Glyph(L"\uE8DE");
            move.Icon(icon);

            auto const parent = seq::ParentFolder(m_doc, trackId);

            if (parent != nullptr)
            {
                controls::MenuFlyoutItem top{};
                top.Text(res::GetString(L"MenuTopLevel"));
                top.Click([weak, trackId](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->EditTracks(std::wstring{ res::GetString(L"UndoMoveTrack") }, [&](seq::Sequence& doc) { seq::MoveTrackToFolder(doc, trackId, L""); });
                    }
                });
                move.Items().Append(top);
            }

            seq::ForEachTrack(m_doc, [&](seq::Track const& candidate, size_t)
            {
                if (candidate.IsFolder && candidate.Id != trackId && !seq::IsInside(m_doc, candidate.Id, trackId) &&
                    (parent == nullptr || parent->Id != candidate.Id))
                {
                    controls::MenuFlyoutItem item{};
                    item.Text(winrt::hstring{ candidate.Name });
                    item.Click([weak, trackId, folderId = candidate.Id](auto&&, auto&&)
                    {
                        if (auto s = weak.get())
                        {
                            s->EditTracks(std::wstring{ res::GetString(L"UndoMoveTrack") }, [&](seq::Sequence& doc) { seq::MoveTrackToFolder(doc, trackId, folderId); });
                        }
                    });
                    move.Items().Append(item);
                }

                return true;
            });

            move.IsEnabled(move.Items().Size() > 0);
            menu.Items().Append(move);
        }

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        add(res::GetString(track->IsFolder ? L"MenuDeleteFolder" : L"MenuDeleteTrack"), L"\uE74D", [weak, trackId]()
        {
            if (auto s = weak.get()) { s->DeleteTrack(trackId); }
        });

        primitives::FlyoutShowOptions options{};
        options.Position(point);
        menu.ShowAt(anchor, options);
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::AddTrack(bool folder, std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                if (m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
                auto const stale = seq::CheckPreconditions(m_doc, m_document.Id(), m_version,
                    { .Document = context->Document, .Version = context->DocumentVersion });
                if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }
                if (!context->Editing) { return seq::CommandNotAvailable(seq::EditTargetMessageKey); }
            }
            auto const after = context ? context->Editing->Arrangement.TrackId : m_selectedTrackId;
            if (!after.empty() && !seq::FindTrack(m_doc, after))
            {
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }
            auto const stem = std::wstring{ res::GetString(folder ? L"DefaultFolderName" : L"DefaultTrackName") };
            auto track = seq::MakeTrack(m_doc, seq::NextName(m_doc, stem), folder);
            track.Slots.resize(m_doc.Scenes.size());

            if (!folder)
            {
                // Plays to what the selected track plays to, on the next free channel, so adding
                // a part for the same synth is one click.
                seq::EndpointRef endpoint{};
                uint8_t group{ 0 };

                if (auto const selected = seq::FindTrack(m_doc, after); selected != nullptr && !selected->IsFolder && !selected->Destination.Endpoint.IsEmpty())
                {
                    endpoint = selected->Destination.Endpoint;
                    group = selected->Destination.Group;
                }
                else if (auto const synth = m_directory->Resolve(seq::EndpointRef{ L"", m_directory->SynthEndpointId() }); synth.has_value())
                {
                    endpoint = seq::EndpointDirectory::MakeRef(synth->Live);
                }

                track.Destination.Endpoint = endpoint;
                track.Destination.Group = group;
                track.Destination.Channel = endpoint.IsEmpty() ? 0 : seq::NextFreeChannel(m_doc, endpoint, group);
            }

            auto const id = track.Id;

            auto result = EditTracks(std::wstring{ res::GetString(folder ? L"UndoAddFolder" : L"UndoAddTrack") }, [&](seq::Sequence& doc)
            {
                // A new track goes after the selected one; inside a folder that's selected and open,
                // unless that's deeper than a sequence file keeps.
                seq::InsertTrackAfter(doc, after, std::move(track));
            });
            if (!result.IsDone()) { return result; }

            SelectTrack(id);

            if (auto const row = m_layout.FindRow(id); row != nullptr && !row->Pinned)
            {
                if (row->Top < m_scrollY || row->Top + row->Height > m_scrollY + ScrollViewportHeight())
                {
                    m_scrollY = std::max(0.0, row->Top + row->Height - ScrollViewportHeight() + 8.0);
                    UpdateScrollBars();
                    PositionHeaders();
                    InvalidateArrange();
                    InvalidateLaunchers();
                }
            }
            result.CreatedIds.push_back(id);
            return result;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a track.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Adding a track threw.");
    }

    _Use_decl_annotations_
    void MainWindow::DeleteTrack(std::wstring const& trackId) noexcept
    {
        try
        {
            auto const before = TracksBeforeEdit();

            if (!seq::RemoveTrack(m_doc, trackId).has_value())
            {
                return;
            }

            seq::ChangeList changes{};
            changes.push_back(TracksChange(before));

            for (auto& clip : seq::RemoveUnusedClips(m_doc))
            {
                changes.push_back(seq::MakeClipPresenceChange(std::move(clip), false));
            }

            m_armed.erase(trackId);

            if (m_inspectorTrackId == trackId)
            {
                HideInspector();
            }

            if (!m_editorClipId.empty() && seq::FindClip(m_doc, m_editorClipId) == nullptr)
            {
                CloseEditor();
            }

            Commit(std::wstring{ res::GetString(L"UndoDeleteTrack") }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete a track.")
    }

    _Use_decl_annotations_
    void MainWindow::BeginRenameTrack(std::wstring const& trackId) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr)
            {
                return;
            }

            ShowTextPrompt(res::GetString(track->IsFolder ? L"RenameFolderTitle" : L"RenameTrackTitle"), winrt::hstring{ track->Name },
                [weak = get_weak(), trackId](std::wstring const& text)
            {
                auto strong = weak.get();

                if (!strong || text.empty())
                {
                    return;
                }

                strong->EditTracks(std::wstring{ res::GetString(L"UndoRenameTrack") }, [&](seq::Sequence& doc)
                {
                    if (auto t = seq::FindTrack(doc, trackId); t != nullptr)
                    {
                        t->Name = text.substr(0, 100);
                    }
                });
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to rename a track.")
    }

    _Use_decl_annotations_
    void MainWindow::OnAddTrackClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"track.addTrack", commandkit::Source::Button);
    }

    _Use_decl_annotations_
    void MainWindow::OnAddFolderClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        AddTrack(true);
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::SetLauncherVisible(bool visible) noexcept
    {
        try
        {
            // View > Launcher and a shortcut change the button too, so all three agree.
            if (LauncherShown() != visible) { LauncherToggle().IsChecked(visible); }
            SceneHeaderHost().Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            seq::AppSettings::Current().ShowLauncher(visible);
            ApplyArrangeColumns();
            InvalidateLaunchers();
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show or hide the clip launcher.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Showing or hiding the clip launcher threw.");
    }

    bool MainWindow::LauncherShown() noexcept
    {
        try
        {
            auto const checked = LauncherToggle().IsChecked();
            return checked != nullptr && checked.Value();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnLauncherToggleClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            // The same command as View > Launcher. The button has already turned, so it gives that state.
            auto const requested = LauncherShown();
            auto const invocation = InvokeApplicationCommand(L"arrange.launcher", commandkit::Source::Button,
                seq::ApplicationCommandArguments{ .On = requested });
            if (!invocation->Result || !invocation->Result->IsDone())
            {
                // Refused, as during a drag: the launcher didn't change, so the button goes back.
                LauncherToggle().IsChecked(!requested);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to run the clip launcher button.")
    }

    // ---------------------------------------------------------------- the timeline

    _Use_decl_annotations_
    MainWindow::LaneHit MainWindow::HitTestLane(bool pinned, foundation::Point point) noexcept
    {
        LaneHit hit{};

        try
        {
            auto const row = pinned ? m_layout.PinnedRowAt(point.Y) : m_layout.ScrollingRowAt(point.Y + m_scrollY);

            if (row == nullptr)
            {
                return hit;
            }

            hit.Row = row;

            auto const pixelsPerTick = m_barWidth / TicksPerFourFourBar;
            hit.Tick = std::max<int64_t>(0, static_cast<int64_t>(std::floor((point.X + m_scrollX) / pixelsPerTick)));

            if (row->Kind != seq::ArrangeRowKind::Track)
            {
                return hit;
            }

            auto const top = static_cast<float>(row->Top - (pinned ? 0.0 : m_scrollY));

            // A track playing a launched clip, or stopped from the launcher, has its lane covered,
            // with a button to go back. Both draw the button (ArrangeRenderer), so both take it. A
            // track the render has already taken back has nothing more to go back from.
            if (auto view = m_launchViews.find(row->TrackId); view != m_launchViews.end() && view->second.Mode != seq::TrackPlayMode::Timeline)
            {
                auto const bounds = m_renderer.BackToTimelineButtonBounds(top, static_cast<float>(row->Height));

                if (view->second.Rendered.Mode != seq::TrackPlayMode::Timeline &&
                    point.X >= bounds.X && point.X <= bounds.X + bounds.Width && point.Y >= bounds.Y && point.Y <= bounds.Y + bounds.Height)
                {
                    hit.OnBackButton = true;
                }

                return hit;
            }

            auto const track = seq::FindTrack(m_doc, row->TrackId);

            if (track == nullptr)
            {
                return hit;
            }

            // Last placement wins, which is the one drawn on top.
            for (size_t i = track->Timeline.size(); i-- > 0;)
            {
                auto const& placement = track->Timeline[i];
                auto const left = static_cast<double>(placement.Tick) * pixelsPerTick - m_scrollX;
                auto const right = static_cast<double>(placement.Tick + EffectiveLength(m_doc, placement)) * pixelsPerTick - m_scrollX;

                if (point.X >= left && point.X < right)
                {
                    hit.Placement = i;
                    hit.OnRightEdge = right - point.X <= ResizeEdge && right - left > ResizeEdge * 2;
                    break;
                }
            }
        }
        catch (...)
        {
        }

        return hit;
    }

    _Use_decl_annotations_
    void MainWindow::OnLanePressed(bool pinned, input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
            auto const point = args.GetCurrentPoint(canvas);

            if (!point.Properties().IsLeftButtonPressed())
            {
                return;
            }

            auto const hit = HitTestLane(pinned, point.Position());
            m_harmonyRowActive = hit.Row != nullptr && hit.Row->Kind == seq::ArrangeRowKind::Harmony;

            if (hit.Row == nullptr)
            {
                m_selectedPlacement = SIZE_MAX;
                ClearAutomationSelection();
                InvalidateArrange();
                return;
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Lane)
            {
                OnAutomationPressed(pinned, *hit.Row, args);
                return;
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Harmony)
            {
                OnHarmonyPressed(pinned, *hit.Row, args);
                return;
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Meter)
            {
                OnMeterPressed(pinned, args);
                return;
            }

            m_selectedMeter = SIZE_MAX;

            m_selectedChord = SIZE_MAX;
            m_selectedKey = SIZE_MAX;

            auto const rowTop = static_cast<float>(hit.Row->Top - (pinned ? 0.0 : m_scrollY));

            // Tags sit on top of everything else in their row.
            if (hit.Row->Kind == seq::ArrangeRowKind::Tempo || (hit.Row->Kind == seq::ArrangeRowKind::Track && !hit.OnBackButton))
            {
                if (auto const tag = HitTestTag(*hit.Row, rowTop, point.Position()); tag.Valid())
                {
                    BeginTagDrag(pinned, tag, args);
                    return;
                }
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Tempo)
            {
                // The band along the top holds tags, and the tempo line is under it. A double click
                // in the band adds a tag.
                if (point.Position().Y < rowTop + seq::TempoTagBandHeight)
                {
                    ClearAutomationSelection();
                    m_selectedPlacement = SIZE_MAX;
                    InvalidateArrange();
                    args.Handled(true);
                    return;
                }

                if (OnTempoPressed(pinned, *hit.Row, args))
                {
                    return;
                }
            }

            ClearAutomationSelection();

            if (hit.OnBackButton)
            {
                if (m_engine != nullptr)
                {
                    m_engine->ReturnToTimeline(hit.Row->TrackId, LaunchQuantize());
                    RefreshLaunchViews();
                }

                args.Handled(true);
                return;
            }

            // The razor cuts the clip under it, and does nothing else.
            if (m_razor)
            {
                RazorPressed(pinned, point.Position());
                args.Handled(true);
                return;
            }

            // Ctrl on another clip picks it too, and Shift picks the clips from the selected one to
            // it (#1375). Either is still a drag, so what it does is decided when it's let go.
            using winrt::Windows::System::VirtualKeyModifiers;
            auto const control = (args.KeyModifiers() & VirtualKeyModifiers::Control) == VirtualKeyModifiers::Control;
            auto const shift = (args.KeyModifiers() & VirtualKeyModifiers::Shift) == VirtualKeyModifiers::Shift;
            auto const onClip = hit.Placement != SIZE_MAX && hit.Row->Kind == seq::ArrangeRowKind::Track;
            seq::ClipRef const hitRef{ hit.Row->TrackId, hit.Placement };
            auto const selection = onClip ? SelectedClips() : std::vector<seq::ClipRef>{};
            auto const inSelection = std::find(selection.begin(), selection.end(), hitRef) != selection.end();
            auto const press = seq::SelectionForClipPress(control, shift, hit.Row->Kind == seq::ArrangeRowKind::Track, hit.Placement, m_selectedPlacement);
            auto const picking = press.Pick;
            auto const ranging = press.Range;
            auto const boxAdding = press.AddBox;
            auto const keep = press.Keep();
            auto const grouped = inSelection && selection.size() > 1 && !hit.OnRightEdge;

            if ((hit.Row->Kind == seq::ArrangeRowKind::Track || hit.Row->Kind == seq::ArrangeRowKind::Folder) && !keep && !grouped)
            {
                SelectTrack(hit.Row->TrackId);
            }

            // A pinned track is drawn on a canvas that can't take focus, so the timeline's takes the
            // keys, as it does for a click on a track that scrolls.
            if (pinned && m_scrollLaneCanvas != nullptr && (hit.Row->Kind == seq::ArrangeRowKind::Track || hit.Row->Kind == seq::ArrangeRowKind::Folder))
            {
                m_scrollLaneCanvas.Focus(xaml::FocusState::Pointer);
            }

            if (hit.Placement == SIZE_MAX)
            {
                // Dragging over empty space draws a box that picks the clips it touches.
                if (!boxAdding)
                {
                    m_selectedPlacement = SIZE_MAX;
                }

                if (hit.Row->Kind == seq::ArrangeRowKind::Track || hit.Row->Kind == seq::ArrangeRowKind::Folder)
                {
                    BeginClipBox(pinned, point.Position(), boxAdding);
                }

                InvalidateArrange();
                return;
            }

            auto const track = seq::FindTrack(m_doc, hit.Row->TrackId);

            if (track == nullptr)
            {
                return;
            }

            if (grouped && !keep)
            {
                // One of several selected: it leads, and the rest stay selected to move with it.
                SetClipSelection(selection, hitRef);
            }
            else if (!keep)
            {
                m_selectedPlacement = hit.Placement;
            }

            auto const& placement = track->Timeline[hit.Placement];

            if (hit.OnRightEdge && !keep)
            {
                m_laneDrag = LaneDrag::Resize;
                m_lanePinned = pinned;
                m_dragStart = point.Position();
                m_dragOriginalLength = EffectiveLength(m_doc, placement);
                m_dragLength = m_dragOriginalLength;
                m_dragTracksBefore = TracksBeforeEdit();
            }
            else
            {
                // Picked up: it can go anywhere on the timeline or into a launcher slot.
                ClipDrag drag{};
                drag.Pressed = true;
                drag.Pinned = pinned;
                drag.Start = args.GetCurrentPoint(ArrangeGrid()).Position();
                drag.ClipId = placement.ClipId;
                drag.FromTrackId = track->Id;
                drag.FromPlacement = hit.Placement;
                drag.GrabOffset = std::max<int64_t>(0, hit.Tick - placement.Tick);
                drag.Length = placement.Length;
                drag.ToggleOnClick = picking;
                drag.RangeOnClick = ranging;
                drag.CollapseOnClick = grouped && !keep;

                if (inSelection && selection.size() > 1)
                {
                    for (auto const& other : selection)
                    {
                        if (!(other == hitRef))
                        {
                            drag.Group.push_back(other);
                        }
                    }
                }

                m_clipDrag = std::move(drag);
            }

            canvas.CapturePointer(args.Pointer());

            auto const editor = m_clipEditors.Find(m_document.Id(), m_editorClipId);
            if (!keep && (m_editorClipId != placement.ClipId || !editor || editor->Context.Placement != placement.RuntimeId))
            {
                OpenClipInEditor(placement.ClipId, track->Id, placement.RuntimeId);
            }

            InvalidateArrange();
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a click on the timeline.")
    }

    _Use_decl_annotations_
    void MainWindow::OnLaneMoved(bool pinned, input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (m_pointDrag.What != PointDrag::Kind::None)
            {
                if (pinned == m_pointDrag.Pinned)
                {
                    OnPointDragMoved(args);
                }

                return;
            }

            if (m_tagDrag.Active)
            {
                if (pinned == m_tagDrag.Pinned)
                {
                    OnTagDragMoved(args);
                }

                return;
            }

            if (m_harmonyDrag.Kind != HarmonyDragKind::None)
            {
                if (pinned == m_harmonyDrag.Pinned)
                {
                    OnHarmonyDragMoved(args);
                }

                return;
            }

            if (m_meterDrag.Active)
            {
                if (pinned == m_meterDrag.Pinned)
                {
                    OnMeterDragMoved(args);
                }

                return;
            }

            if (m_clipBox.Pressed)
            {
                if (pinned == m_clipBox.Pinned)
                {
                    UpdateClipBox(pinned, args);
                }

                return;
            }

            if (m_razor && !m_clipDrag.Pressed)
            {
                UpdateRazor(pinned, args.GetCurrentPoint(pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas).Position());
                return;
            }

            if (m_clipDrag.Pressed)
            {
                if (pinned != m_clipDrag.Pinned)
                {
                    return;
                }

                auto const point = args.GetCurrentPoint(ArrangeGrid()).Position();

                if (!m_clipDrag.Active)
                {
                    auto const dx = static_cast<double>(point.X) - static_cast<double>(m_clipDrag.Start.X);
                    auto const dy = static_cast<double>(point.Y) - static_cast<double>(m_clipDrag.Start.Y);

                    if (std::hypot(dx, dy) < DragThreshold)
                    {
                        return;
                    }

                    m_clipDrag.Active = true;
                    StartDragScroll();
                }

                m_dragPoint = point;
                m_dragCopy = (args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Control) == winrt::Windows::System::VirtualKeyModifiers::Control;
                m_dragKeepTrack = (args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Shift) == winrt::Windows::System::VirtualKeyModifiers::Shift;
                UpdateClipDrop(m_dragPoint, m_dragCopy, m_dragKeepTrack);
                args.Handled(true);
                return;
            }

            if (m_laneDrag == LaneDrag::None)
            {
                // Pointing at a clip's end, or a chord's, shows that it can be dragged to change its length.
                auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
                auto const position = args.GetCurrentPoint(canvas).Position();
                auto const hit = HitTestLane(pinned, position);
                auto const sizing = hit.Row != nullptr && hit.Row->Kind == seq::ArrangeRowKind::Harmony
                    ? IsOverChordEnd(pinned, *hit.Row, position, args.KeyModifiers())
                    : hit.OnRightEdge;
                auto& shown = m_laneCursorSizing[pinned ? 0 : 1];

                if (shown != static_cast<int8_t>(sizing))
                {
                    shown = static_cast<int8_t>(sizing);

                    if (auto const element = canvas.try_as<xaml::IUIElementProtected>())
                    {
                        element.ProtectedCursor(winrt::Microsoft::UI::Input::InputSystemCursor::Create(sizing
                            ? winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeWestEast
                            : winrt::Microsoft::UI::Input::InputSystemCursorShape::Arrow));
                    }
                }

                return;
            }

            if (pinned != m_lanePinned)
            {
                return;
            }

            auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
            auto const position = args.GetCurrentPoint(canvas).Position();
            auto const dx = static_cast<double>(position.X) - static_cast<double>(m_dragStart.X);

            if (std::abs(dx) < DragThreshold && m_dragLength == m_dragOriginalLength)
            {
                return;
            }

            auto const ticks = static_cast<int64_t>(std::llround(dx / (m_barWidth / TicksPerFourFourBar)));

            // Lengths change on the Snap grid, or freely with Snap off or Alt held.
            auto const grid = DragSnapGrid();
            auto const track = seq::FindTrack(m_doc, m_selectedTrackId);

            if (track == nullptr || m_selectedPlacement >= track->Timeline.size())
            {
                return;
            }

            auto& placement = track->Timeline[m_selectedPlacement];
            m_dragLength = seq::SnapLength(m_dragOriginalLength + ticks, grid);
            placement.Length = m_dragLength;

            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to drag a clip.")
    }

    // The pointer was taken away mid-gesture, by Settings or a dialog opening, say. A clip being
    // dragged goes back where it was, as one dragged from a launcher slot does, rather than
    // dropping wherever the pointer happened to be.
    _Use_decl_annotations_
    void MainWindow::OnLaneCaptureLost(bool pinned, input::PointerRoutedEventArgs const& args)
    {
        if (m_clipDrag.Pressed && m_pointDrag.What == PointDrag::Kind::None && !m_tagDrag.Active &&
            m_harmonyDrag.Kind == HarmonyDragKind::None && !m_meterDrag.Active && !m_clipBox.Pressed)
        {
            FinishClipDrag(false);
            return;
        }

        m_harmonyDrag.AddChordPointer.reset();
        OnLaneReleased(pinned, args);
    }

    _Use_decl_annotations_
    void MainWindow::OnLaneReleased(bool pinned, input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (m_pointDrag.What != PointDrag::Kind::None)
            {
                // Finished first: letting go of the capture comes straight back here.
                OnPointDragReleased();
                (pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas).ReleasePointerCaptures();
                return;
            }

            if (m_tagDrag.Active)
            {
                FinishTagDrag();
                return;
            }

            if (m_harmonyDrag.Kind != HarmonyDragKind::None)
            {
                auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
                bool openChords{ false };
                if (m_harmonyDrag.AddChordPointer && !m_harmonyDrag.Moved && pinned == m_harmonyDrag.Pinned &&
                    args.Pointer().PointerId() == *m_harmonyDrag.AddChordPointer)
                {
                    auto const point = args.GetCurrentPoint(canvas);
                    auto const hit = HitTestLane(pinned, point.Position());
                    openChords = !point.Properties().IsCanceled() && hit.Row && hit.Row->Kind == seq::ArrangeRowKind::Harmony &&
                        HitTestHarmony(*hit.Row, static_cast<float>(hit.Row->Top), point.Position()).OnAddChord;
                }

                OnHarmonyDragReleased();
                canvas.ReleasePointerCaptures();
                // The empty-space press cleared the selection. The first pick adds the chord.
                if (openChords) { OpenChordsPane(); }
                return;
            }

            if (m_meterDrag.Active)
            {
                OnMeterDragReleased();
                (pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas).ReleasePointerCaptures();
                return;
            }

            if (m_clipBox.Pressed)
            {
                // Finished first: letting go of the capture comes straight back here.
                FinishClipBox();
                (pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas).ReleasePointerCaptures();
                return;
            }

            if (m_clipDrag.Pressed)
            {
                FinishClipDrag(true);
                return;
            }

            if (m_laneDrag == LaneDrag::None)
            {
                return;
            }

            m_laneDrag = LaneDrag::None;

            auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
            canvas.ReleasePointerCaptures();

            auto const changed = m_dragLength != m_dragOriginalLength;

            if (!changed)
            {
                m_dragTracksBefore.clear();
                return;
            }

            // Keep the timeline in order, and the moved placement selected.
            if (auto track = seq::FindTrack(m_doc, m_selectedTrackId); track != nullptr && m_selectedPlacement < track->Timeline.size())
            {
                auto const moved = track->Timeline[m_selectedPlacement];
                std::stable_sort(track->Timeline.begin(), track->Timeline.end(), [](seq::Placement const& a, seq::Placement const& b) { return a.Tick < b.Tick; });

                for (size_t i = 0; i < track->Timeline.size(); ++i)
                {
                    if (track->Timeline[i].RuntimeId == moved.RuntimeId)
                    {
                        m_selectedPlacement = i;
                        break;
                    }
                }
            }

            // A clip that doesn't loop takes the new length itself (MainWindowClipLength.cpp).
            if (FinishClipResize(m_dragTracksBefore))
            {
                m_dragTracksBefore.clear();
                return;
            }

            // The tracks as they were when the drag began, and as they are now.
            seq::ChangeList changes{};
            changes.push_back(TracksChange(std::move(m_dragTracksBefore)));
            m_dragTracksBefore.clear();

            Commit(std::wstring{ res::GetString(L"UndoResizeClip") }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish dragging a clip.")
    }

    _Use_decl_annotations_
    void MainWindow::OnLaneWheel(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            using winrt::Windows::System::VirtualKeyModifiers;

            auto const point = args.GetCurrentPoint(m_scrollLaneCanvas);
            auto const delta = point.Properties().MouseWheelDelta();
            auto const modifiers = args.KeyModifiers();
            auto const control = (modifiers & VirtualKeyModifiers::Control) == VirtualKeyModifiers::Control;
            auto const shift = (modifiers & VirtualKeyModifiers::Shift) == VirtualKeyModifiers::Shift;

            if (control)
            {
                // A touchpad's pinch comes as Ctrl and the wheel, in small steps.
                m_timelineBar.ForgetFit();
                SetZoom(m_barWidth * std::pow(1.25, static_cast<double>(delta) / 120.0), std::clamp(static_cast<double>(point.Position().X), 0.0, LaneWidth()));
            }
            else if (shift || point.Properties().IsHorizontalMouseWheel())
            {
                auto const direction = point.Properties().IsHorizontalMouseWheel() ? 1.0 : -1.0;
                m_scrollX = std::max(0.0, m_scrollX + direction * static_cast<double>(delta) * 0.5);
                UpdateScrollBars();
                InvalidateArrange();
            }
            else
            {
                m_scrollY = m_scrollY - static_cast<double>(delta) * 0.5;
                UpdateScrollBars();
                PositionHeaders();
                InvalidateArrange();
                InvalidateLaunchers();
            }

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to scroll the timeline.")
    }

    _Use_decl_annotations_
    void MainWindow::OnLauncherWheel(input::PointerRoutedEventArgs const& args, bool sceneNames)
    {
        try
        {
            using winrt::Windows::System::VirtualKeyModifiers;

            auto const properties = args.GetCurrentPoint(m_scrollLauncherCanvas).Properties();
            auto const modifiers = args.KeyModifiers();
            auto const control = (modifiers & VirtualKeyModifiers::Control) == VirtualKeyModifiers::Control;
            auto const shift = (modifiers & VirtualKeyModifiers::Shift) == VirtualKeyModifiers::Shift;

            // Sideways, the launcher goes through its scenes; up and down, it goes with the tracks.
            // Over the scene names there's only sideways.
            if (!control && (shift || sceneNames || properties.IsHorizontalMouseWheel()))
            {
                auto const direction = properties.IsHorizontalMouseWheel() ? 1.0 : -1.0;
                ScrollScenes(m_sceneScrollX + direction * static_cast<double>(properties.MouseWheelDelta()) * 0.5);
                args.Handled(true);
                return;
            }

            OnLaneWheel(args);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to scroll the clip launcher.")
    }

    _Use_decl_annotations_
    void MainWindow::ScrollScenes(double x) noexcept
    {
        try
        {
            auto const shown = m_scrollLauncherCanvas != nullptr ? m_scrollLauncherCanvas.ActualWidth() : 0.0;
            auto const furthest = std::max(0.0, static_cast<double>(m_doc.Scenes.size()) * SceneWidth + AddSceneWidth - shown);
            auto const scrolled = std::clamp(x, 0.0, furthest);

            if (scrolled == m_sceneScrollX)
            {
                return;
            }

            m_sceneScrollX = scrolled;

            if (m_sceneHeaderPanel != nullptr)
            {
                if (auto const moved = m_sceneHeaderPanel.RenderTransform().try_as<media::TranslateTransform>())
                {
                    moved.X(-m_sceneScrollX);
                }
            }

            // Moving them isn't a layout, so their plates are drawn again here.
            m_headerPlates.Invalidate();
            InvalidateLaunchers();
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void MainWindow::ShowScene(size_t scene) noexcept
    {
        try
        {
            auto const shown = m_scrollLauncherCanvas != nullptr ? m_scrollLauncherCanvas.ActualWidth() : 0.0;
            auto const left = static_cast<double>(scene) * SceneWidth;

            if (left < m_sceneScrollX)
            {
                ScrollScenes(left);
            }
            else if (left + SceneWidth > m_sceneScrollX + shown)
            {
                ScrollScenes(left + SceneWidth - shown);
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnLaneDoubleTapped(bool pinned, input::DoubleTappedRoutedEventArgs const& args)
    {
        try
        {
            auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
            auto const position = args.GetPosition(canvas);
            auto const hit = HitTestLane(pinned, position);

            if (hit.Row == nullptr || hit.OnBackButton)
            {
                return;
            }

            auto const top = static_cast<float>(hit.Row->Top - (pinned ? 0.0 : m_scrollY));
            auto const height = static_cast<float>(hit.Row->Height);

            // A double click on a point that was already there deletes it. One whose first press
            // added the point keeps it.
            auto const justAdded = std::chrono::steady_clock::now() - m_pointAddedAt < std::chrono::milliseconds{ ::GetDoubleClickTime() + 100 };

            if (hit.Row->Kind == seq::ArrangeRowKind::Lane)
            {
                args.Handled(true);

                auto const track = seq::FindTrack(m_doc, hit.Row->TrackId);
                auto const lane = track != nullptr ? seq::FindLane(track->Lanes, hit.Row->LaneId) : nullptr;

                if (!justAdded && lane != nullptr)
                {
                    if (auto const index = HitTestLanePoint(*lane, top, height, position); index != SIZE_MAX)
                    {
                        ClearAutomationSelection();
                        m_selectedLaneTrackId = hit.Row->TrackId;
                        m_selectedLaneId = hit.Row->LaneId;
                        m_selectedLanePoint = index;
                        DeleteSelectedAutomationPoint();
                    }
                }

                return;
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Tempo || hit.Row->Kind == seq::ArrangeRowKind::Track)
            {
                if (auto const tag = HitTestTag(*hit.Row, top, position); tag.Valid())
                {
                    args.Handled(true);
                    RenameTag(tag);
                    return;
                }
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Lyrics)
            {
                args.Handled(true);
                ShowLyricsEditor();
                return;
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Harmony)
            {
                args.Handled(true);
                OnHarmonyDoubleTapped(pinned, *hit.Row, position, hit.Tick);
                return;
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Meter)
            {
                args.Handled(true);
                OnMeterDoubleTapped(position, hit.Tick);
                return;
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Tempo)
            {
                args.Handled(true);

                if (position.Y < top + seq::TempoTagBandHeight)
                {
                    AddTagAt(std::wstring{}, seq::SnapTick(hit.Tick, std::max<int64_t>(SnapGrid(), seq::TicksPerQuarterNote)));
                    return;
                }

                auto const point = HitTestTempoPoint(top, height, position);

                if (point == SIZE_MAX || justAdded)
                {
                    return;
                }

                // The first tempo can't go, so a double click there asks for a new one instead.
                if (point == 0)
                {
                    PromptForTempo(m_doc.Tempo[point].Tick, point);
                    return;
                }

                ClearAutomationSelection();
                m_selectedTempoPoint = point;
                DeleteSelectedAutomationPoint();
                return;
            }

            if (hit.Row->Kind != seq::ArrangeRowKind::Track)
            {
                return;
            }

            if (hit.Placement == SIZE_MAX)
            {
                CreateClipAt(hit.Row->TrackId, hit.Tick);
            }
            else if (m_editorCanvas != nullptr)
            {
                if (!ShellPanesReady()) { ShowMixer(false); }
                m_editorCanvas.Focus(xaml::FocusState::Programmatic);
            }

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a double click on the timeline.")
    }

    _Use_decl_annotations_
    void MainWindow::OnLaneRightTapped(bool pinned, input::RightTappedRoutedEventArgs const& args)
    {
        try
        {
            auto const canvas = pinned ? m_pinnedLaneCanvas : m_scrollLaneCanvas;
            auto const position = args.GetPosition(canvas);
            auto const hit = HitTestLane(pinned, position);

            if (hit.Row == nullptr)
            {
                return;
            }

            if (hit.Row->Kind == seq::ArrangeRowKind::Tempo || (hit.Row->Kind == seq::ArrangeRowKind::Track && !hit.OnBackButton))
            {
                auto const top = static_cast<float>(hit.Row->Top - (pinned ? 0.0 : m_scrollY));

                if (auto const tag = HitTestTag(*hit.Row, top, position); tag.Valid())
                {
                    ShowTagMenu(tag, canvas, position);
                    args.Handled(true);
                    return;
                }
            }

            if ((hit.Row->Kind == seq::ArrangeRowKind::Lane || hit.Row->Kind == seq::ArrangeRowKind::Tempo) && OnAutomationRightTapped(pinned, *hit.Row, args))
            {
                return;
            }

            if (hit.Placement != SIZE_MAX)
            {
                // A right click on one of several selected keeps them all selected.
                auto const selected = SelectedClips();
                auto const picked = std::find(selected.begin(), selected.end(), seq::ClipRef{ hit.Row->TrackId, hit.Placement }) != selected.end();

                if (!picked)
                {
                    SelectTrack(hit.Row->TrackId);
                    m_selectedPlacement = hit.Placement;
                }

                InvalidateArrange();
                ShowPlacementMenu(hit.Row->TrackId, hit.Placement, canvas, position, hit.Tick);
            }
            else
            {
                ShowLaneMenu(*hit.Row, hit.Tick, canvas, position);
            }

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the timeline menu.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowPlacementMenu(std::wstring const& trackId, size_t placement, xaml::UIElement const& anchor, foundation::Point point, int64_t tick)
    {
        auto const track = seq::FindTrack(m_doc, trackId);

        if (track == nullptr || placement >= track->Timeline.size())
        {
            return;
        }

        auto const clipId = track->Timeline[placement].ClipId;
        auto const document = m_document.Id();
        auto const placementId = track->Timeline[placement].RuntimeId;
        auto const uses = seq::CountClipUses(m_doc, clipId);

        controls::MenuFlyout menu{};
        auto weak = get_weak();

        auto const add = [&menu](winrt::hstring const& text, wchar_t const* glyph, std::function<void()> action, bool enabled = true)
        {
            controls::MenuFlyoutItem item{};
            item.Text(text);
            item.IsEnabled(enabled);

            if (glyph != nullptr)
            {
                controls::FontIcon icon{};
                icon.Glyph(glyph);
                item.Icon(icon);
            }

            item.Click([action](auto&&, auto&&) { action(); });
            menu.Items().Append(item);
        };

        add(res::GetString(L"MenuEditClip"), L"\uE70F", [weak, clipId, trackId, document, placementId]()
        {
            try
            {
                if (auto s = weak.get())
                {
                    if (s->m_document.Id() != document)
                    {
                        auto const stale = seq::CommandStale(seq::StaleReason::DocumentChanged);
                        MIDIAPP_LOG_INFO(seq::DescribeForLog(L"clip.openEditor", stale).c_str());
                        s->ShowMessage(res::GetString(stale.MessageKey));
                        return;
                    }
                    if (!s->ShellPanesReady()) { s->ShowMixer(false); }
                    s->OpenClipInEditor(clipId, trackId, placementId);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to open the captured clip in the editor.")
        });
        add(res::GetString(L"MenuRenameClip"), L"\uE8AC", [weak, clipId]() { if (auto s = weak.get()) { s->RenameClip(clipId); } });
        auto const selectedCount = static_cast<uint32_t>(SelectedClips().size());
        add(selectedCount > 1 ? res::FormatString(L"MenuDuplicateClipsFormat", selectedCount) : res::GetString(L"MenuDuplicateClip"), L"\uE8C8", [weak]() { if (auto s = weak.get()) { s->DuplicateSelectedPlacement(); } });
        add(res::GetString(L"MenuMakeUnique"), L"\uE71B", [weak, trackId, placement]() { if (auto s = weak.get()) { s->MakePlacementUnique(trackId, placement); } }, uses > 1);

        // Whether dragging its end repeats it or makes the clip itself longer (#1326): the same
        // as Loop in the clip editor's length, here so it's easy to find.
        if (auto const clip = seq::FindClip(m_doc, clipId); clip != nullptr && clip->Kind == seq::ClipKind::Notes)
        {
            for (auto const loop : { true, false })
            {
                controls::RadioMenuFlyoutItem item{};
                item.Text(res::GetString(loop ? L"MenuClipLoop" : L"MenuClipLinear"));
                item.GroupName(L"ClipLoop");
                item.IsChecked(clip->Loop == loop);
                item.Click([weak, clipId, loop](auto&&, auto&&) { if (auto s = weak.get()) { s->SetClipLoop(clipId, loop); } });
                menu.Items().Append(item);
            }
        }

        // Find key (Key and chords proposal, section 4): the likeliest keys for the clip's notes.
        // Nothing changes unless one is picked.
        if (auto const clip = seq::FindClip(m_doc, clipId); clip != nullptr && !clip->Notes.empty() &&
            (clip->Kind == seq::ClipKind::Notes || (clip->Kind == seq::ClipKind::Pattern && clip->Pattern.has_value() && clip->Pattern->Mode == seq::PatternMode::Melodic)))
        {
            auto const found = seq::FindKeys(clip->Notes, 3);

            if (!found.empty())
            {
                controls::MenuFlyoutSubItem findKey{};
                findKey.Text(res::GetString(L"MenuFindKey"));
                controls::FontIcon icon{};
                icon.Glyph(L"\uE8D6");
                findKey.Icon(icon);

                auto const at = track->Timeline[placement].Tick;

                for (size_t i = 0; i < found.size(); ++i)
                {
                    auto const key = found[i].Key;
                    auto const name = std::wstring{ KeyDisplayName(key) };

                    controls::MenuFlyoutItem choice{};
                    choice.Text(i == 0 ? res::FormatString(L"MenuFindKeyLikeliestFormat", name) : winrt::hstring{ name });
                    choice.Click([weak, at, key](auto&&, auto&&) { if (auto s = weak.get()) { s->UseFoundKey(at, key); } });
                    findKey.Items().Append(choice);
                }

                auto const tip = res::GetString(L"MenuFindKeyHelp");
                controls::ToolTipService::SetToolTip(findKey, winrt::box_value(tip));
                automation::AutomationProperties::SetHelpText(findKey, tip);
                menu.Items().Append(findKey);
            }
        }

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        // Split where it was right-clicked, on the snap grid when that's still inside the clip.
        if (tick >= 0)
        {
            auto const& placed = track->Timeline[placement];
            auto const end = placed.Tick + EffectiveLength(m_doc, placed);
            auto at = seq::SnapTick(tick, SnapGrid());

            if (at <= placed.Tick || at >= end)
            {
                at = tick;
            }

            add(res::GetString(L"MenuSplitHere"), L"\uE8C6", [weak, trackId, placement, at]() { if (auto s = weak.get()) { s->SplitPlacementAt(trackId, placement, at); } },
                at > placed.Tick && at < end);
        }

        auto const picked = MorePlacements().size() + 1;
        add(picked > 1 ? res::FormatString(L"MenuMergeClipsFormat", static_cast<uint32_t>(picked)) : res::GetString(L"MenuMergeClips"), L"\uEA3C",
            [weak]() { if (auto s = weak.get()) { s->MergeSelectedPlacements(); } }, picked > 1);

        if (picked <= 1)
        {
            auto const merge = menu.Items().GetAt(menu.Items().Size() - 1);
            auto const tip = res::GetString(L"MenuMergeClipsTip");
            controls::ToolTipService::SetToolTip(merge, winrt::box_value(tip));
            automation::AutomationProperties::SetHelpText(merge, tip);
        }

        menu.Items().Append(controls::MenuFlyoutSeparator{});
        add(selectedCount > 1 ? res::FormatString(L"MenuDeleteClipsFormat", selectedCount) : res::GetString(L"MenuDeleteClip"), L"\uE74D", [weak]() { if (auto s = weak.get()) { s->DeleteSelectedPlacement(); } });

        primitives::FlyoutShowOptions options{};
        options.Position(point);
        menu.ShowAt(anchor, options);
    }

    _Use_decl_annotations_
    void MainWindow::ShowLaneMenu(seq::ArrangeRow const& row, int64_t tick, xaml::UIElement const& anchor, foundation::Point point)
    {
        controls::MenuFlyout menu{};
        auto weak = get_weak();
        auto const trackId = row.TrackId;
        auto const snapped = seq::SnapTick(tick, std::max<int64_t>(SnapGrid(), seq::TicksPerQuarterNote));

        auto const add = [&menu](winrt::hstring const& text, wchar_t const* glyph, std::function<void()> action)
        {
            controls::MenuFlyoutItem item{};
            item.Text(text);

            if (glyph != nullptr)
            {
                controls::FontIcon icon{};
                icon.Glyph(glyph);
                item.Icon(icon);
            }

            item.Click([action](auto&&, auto&&) { action(); });
            menu.Items().Append(item);
        };

        // A new clip, pattern or generator shows the same symbol its slot will (design section 27).
        auto const addKind = [&menu](winrt::hstring const& text, seq::ClipIcon kind, std::function<void()> action)
        {
            controls::MenuFlyoutItem item{};
            item.Text(text);
            item.Icon(seq::MakeClipIcon(kind));
            item.Click([action](auto&&, auto&&) { action(); });
            menu.Items().Append(item);
        };

        if (row.Kind == seq::ArrangeRowKind::Track)
        {
            addKind(res::GetString(L"MenuNewClipHere"), seq::ClipIcon::Notes, [weak, trackId, tick]() { if (auto s = weak.get()) { s->CreateClipAt(trackId, tick); } });
            addKind(res::GetString(L"MenuNewDrumPatternHere"), seq::ClipIcon::DrumPattern, [weak, trackId, tick]() { if (auto s = weak.get()) { s->CreateClipAt(trackId, tick, seq::PatternMode::Drums); } });
            addKind(res::GetString(L"MenuNewMelodicPatternHere"), seq::ClipIcon::MelodicPattern, [weak, trackId, tick]() { if (auto s = weak.get()) { s->CreateClipAt(trackId, tick, seq::PatternMode::Melodic); } });

            // Every generator, in groups, with the symbol its clip will have (design section 28).
            menu.Items().Append(MakeNewGeneratorMenu(res::GetString(L"MenuNewGeneratorHere"), [weak, trackId, tick](seq::GeneratorType type)
            {
                if (auto s = weak.get()) { s->CreateClipAt(trackId, tick, std::nullopt, type); }
            }));
        }

        if (row.Kind == seq::ArrangeRowKind::Track || row.Kind == seq::ArrangeRowKind::Tempo)
        {
            add(res::GetString(L"MenuAddTagHere"), L"\uE8EC", [weak, trackId, snapped]() { if (auto s = weak.get()) { s->AddTagAt(trackId, snapped); } });
        }

        if (row.Kind == seq::ArrangeRowKind::Tempo)
        {
            AddTempoMenuItems(menu, tick);
        }

        if (row.Kind == seq::ArrangeRowKind::Lyrics)
        {
            AddLyricsMenuItems(menu);
        }

        if (row.Kind == seq::ArrangeRowKind::Harmony)
        {
            AddHarmonyMenuItems(menu, row, true, point, tick);
        }
        else if (row.Kind == seq::ArrangeRowKind::Tempo && (!m_doc.Harmony || m_doc.Harmony->Hidden))
        {
            add(res::GetString(L"MenuShowKeyAndChords"), L"\uE8D6", [weak]()
            {
                try
                {
                    // The same command as Sequence > Key and chords.
                    if (auto s = weak.get()) { s->InvokeApplicationCommand(L"harmony.keyAndChords", commandkit::Source::Menu, { .On = true }); }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to show the Key and chords row from the lane menu.")
            });
        }

        if (row.Kind == seq::ArrangeRowKind::Meter)
        {
            AddMeterMenuItems(menu, point, tick);
        }
        else if (row.Kind == seq::ArrangeRowKind::Tempo && !m_doc.ShowMeterRow)
        {
            add(res::GetString(L"MenuShowMeterRow"), L"\uE7C1", [weak]() { if (auto s = weak.get()) { s->ShowMeterRow(true); } });
        }

        add(res::GetString(L"MenuPlayFromHere"), L"\uE768", [weak, snapped]() { if (auto s = weak.get()) { s->Play(snapped); } });

        if (menu.Items().Size() == 0)
        {
            return;
        }

        primitives::FlyoutShowOptions options{};
        options.Position(point);
        menu.ShowAt(anchor, options);
    }

    // ---------------------------------------------------------------- the ruler

    _Use_decl_annotations_
    void MainWindow::OnRulerPressed(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const point = args.GetCurrentPoint(m_rulerCanvas);

            if (!point.Properties().IsLeftButtonPressed())
            {
                return;
            }

            // Ctrl+drag plays the notes under the pointer on every track that can be heard, and changes
            // nothing (MainWindowPreview.cpp). Not Alt: Alt drags the playhead off the grid.
            if ((args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Control) == winrt::Windows::System::VirtualKeyModifiers::Control)
            {
                StartSongPreview(point.Position().X);
                m_rulerCanvas.CapturePointer(args.Pointer());
                args.Handled(true);
                return;
            }

            m_rulerDragging = true;
            m_rulerMoved = false;
            m_rulerPressX = point.Position().X;

            // On the loop: its ends change its length, and its middle moves it. On the playhead's
            // handle, a drag moves the playhead (MainWindowPlayheadPosition.cpp).
            m_loopGrab = HitTestLoop(point.Position());
            m_playheadDragging = HitTestPlayheadHandle(point.Position());

            if (m_playheadDragging)
            {
                m_loopGrab = LoopGrab::None;
            }

            m_loopGrabStart = m_loopStart;
            m_loopGrabEnd = m_loopEnd;

            auto const tick = std::max<int64_t>(0, static_cast<int64_t>((point.Position().X + m_scrollX) / (m_barWidth / TicksPerFourFourBar)));
            m_loopDragStart = seq::SnapTick(tick, seq::TicksPerQuarterNote);

            m_rulerCanvas.CapturePointer(args.Pointer());
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a click on the ruler.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRulerMoved(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (m_songPreviewing)
            {
                MoveSongPreview(args.GetCurrentPoint(m_rulerCanvas).Position().X);
                return;
            }

            if (!m_rulerDragging)
            {
                // Pointing at the loop or the playhead's handle shows what dragging it does. With
                // Ctrl held, a hand: a drag plays the notes under it.
                auto const position = args.GetCurrentPoint(m_rulerCanvas).Position();
                auto const grab = HitTestLoop(position);
                auto const playhead = HitTestPlayheadHandle(position);
                auto const preview = (args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Control) == winrt::Windows::System::VirtualKeyModifiers::Control;

                if (auto const element = m_rulerCanvas.try_as<xaml::IUIElementProtected>())
                {
                    using winrt::Microsoft::UI::Input::InputSystemCursorShape;

                    auto const shape = preview ? InputSystemCursorShape::Hand :
                        playhead || grab == LoopGrab::Start || grab == LoopGrab::End ? InputSystemCursorShape::SizeWestEast :
                        grab == LoopGrab::Whole ? InputSystemCursorShape::SizeAll : InputSystemCursorShape::Arrow;

                    element.ProtectedCursor(winrt::Microsoft::UI::Input::InputSystemCursor::Create(shape));
                }

                return;
            }

            auto const x = args.GetCurrentPoint(m_rulerCanvas).Position().X;

            if (!m_rulerMoved && std::abs(x - m_rulerPressX) < DragThreshold)
            {
                return;
            }

            m_rulerMoved = true;

            if (m_playheadDragging)
            {
                DragPlayhead(x);
                return;
            }

            if (m_loopGrab != LoopGrab::None)
            {
                auto const delta = seq::SnapTick(static_cast<int64_t>(std::llround((x - m_rulerPressX) / (m_barWidth / TicksPerFourFourBar))), seq::TicksPerQuarterNote);

                switch (m_loopGrab)
                {
                case LoopGrab::Start:
                    m_loopStart = std::clamp<int64_t>(m_loopGrabStart + delta, 0, m_loopGrabEnd - seq::TicksPerQuarterNote);
                    break;

                case LoopGrab::End:
                    m_loopEnd = std::max<int64_t>(m_loopGrabEnd + delta, m_loopGrabStart + seq::TicksPerQuarterNote);
                    break;

                default:
                {
                    auto const moved = std::max<int64_t>(-m_loopGrabStart, delta);
                    m_loopStart = m_loopGrabStart + moved;
                    m_loopEnd = m_loopGrabEnd + moved;
                    break;
                }
                }

                InvalidateArrange();
                return;
            }

            // Dragging along the ruler sets the loop, in whole beats.
            auto const tick = std::max<int64_t>(0, static_cast<int64_t>((x + m_scrollX) / (m_barWidth / TicksPerFourFourBar)));
            auto const snapped = seq::SnapTick(tick, seq::TicksPerQuarterNote);

            m_loopStart = std::min(m_loopDragStart, snapped);
            m_loopEnd = std::max(m_loopDragStart, snapped);

            if (m_loopEnd - m_loopStart < seq::TicksPerQuarterNote)
            {
                m_loopEnd = m_loopStart + seq::TicksPerQuarterNote;
            }

            LoopToggle().IsChecked(true);
            InvalidateArrange();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to drag on the ruler.")
    }

    _Use_decl_annotations_
    void MainWindow::OnRulerReleased(input::PointerRoutedEventArgs const& args)
    {
        // First, so a preview stops whatever else goes wrong here.
        if (m_songPreviewing)
        {
            StopSongPreview();

            try
            {
                m_rulerCanvas.ReleasePointerCaptures();
            }
            catch (...)
            {
            }

            return;
        }

        try
        {
            if (!m_rulerDragging)
            {
                return;
            }

            m_rulerDragging = false;
            m_loopGrab = LoopGrab::None;
            m_rulerCanvas.ReleasePointerCaptures();

            if (m_playheadDragging)
            {
                FinishPlayheadDrag();
                return;
            }

            if (m_rulerMoved)
            {
                ApplyEngineSettings();
                return;
            }

            // A click moves the playhead, snapped to the grid.
            auto const x = args.GetCurrentPoint(m_rulerCanvas).Position().X;
            auto const tick = std::max<int64_t>(0, static_cast<int64_t>((x + m_scrollX) / (m_barWidth / TicksPerFourFourBar)));
            SetPosition(seq::SnapTick(tick, std::max<int64_t>(SnapGrid(), 1)));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish a click on the ruler.")
    }

    // ---------------------------------------------------------------- clips on the timeline

    _Use_decl_annotations_
    void MainWindow::CreateClipAt(std::wstring trackId, int64_t tick, std::optional<seq::PatternMode> pattern, std::optional<seq::GeneratorType> generator) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || track->IsFolder)
            {
                return;
            }

            // A new clip starts on the bar it was asked for, and lasts a bar.
            auto const position = seq::BarPositionAtTick(m_doc.Meter, std::max<int64_t>(0, tick));
            auto const start = seq::TickAtBar(m_doc.Meter, position.Bar);
            auto const length = seq::TicksPerBar(seq::MeterAtTick(m_doc.Meter, start));

            // A chance melody gets two bars, as in comp 4, and so does Learn.
            auto const melody = generator.has_value() && seq::StartsTwoBarsLong(*generator);
            auto const generatorName = generator.has_value() ? seq::GeneratorClipNameKey(*generator) : L"DefaultEuclidName";

            auto clip = generator.has_value() ? seq::MakeGeneratorClip(NextClipName(generatorName), *generator, melody ? 2 * length : length) :
                pattern.has_value() ? seq::MakePatternClip(NextClipName(L"DefaultPatternName"), *pattern) : seq::MakeNotesClip(NextClipName(), length);
            clip.Origin = generator.has_value() ? seq::ClipOrigin::Generated : seq::ClipOrigin::Drawn;
            clip.Color = std::nullopt;

            if (clip.Pattern.has_value())
            {
                seq::SetPatternStepCount(*clip.Pattern, static_cast<uint16_t>(std::clamp<int64_t>(length / std::max<int64_t>(1, clip.Pattern->StepTicks), 1, seq::MaximumPatternSteps)));
                seq::RefreshPatternPreview(clip);
            }

            // In the song's key, where there is one (HarmonyFollow.h).
            seq::StartInSongKey(clip, m_doc, start);

            auto const clipId = clip.Id;
            auto const before = TracksBeforeEdit();

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipPresenceChange(clip, true));
            m_doc.Clips.push_back(std::move(clip));

            auto target = seq::FindTrack(m_doc, trackId);
            target->Timeline.push_back(seq::Placement{ clipId, start, 0 });
            std::stable_sort(target->Timeline.begin(), target->Timeline.end(), [](seq::Placement const& a, seq::Placement const& b) { return a.Tick < b.Tick; });

            changes.push_back(TracksChange(before));

            for (size_t i = 0; i < target->Timeline.size(); ++i)
            {
                if (target->Timeline[i].ClipId == clipId)
                {
                    m_selectedPlacement = i;
                    break;
                }
            }

            m_selectedTrackId = trackId;
            if (!Commit(std::wstring{ res::GetString(L"UndoNewClip") }, std::move(changes)))
            {
                return;
            }
            FollowSelectionInInspector();
            OpenClipInEditor(clipId, trackId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to make a clip.")
    }

    void MainWindow::DeleteSelectedPlacement() noexcept
    {
        try
        {
            if (SelectedClips().size() > 1)
            {
                DeleteSelectedClips(std::wstring{ res::GetString(L"UndoDeleteClips") });
                return;
            }

            auto const track = seq::FindTrack(m_doc, m_selectedTrackId);

            if (track == nullptr || m_selectedPlacement >= track->Timeline.size())
            {
                return;
            }

            auto const before = TracksBeforeEdit();
            auto target = seq::FindTrack(m_doc, m_selectedTrackId);
            target->Timeline.erase(target->Timeline.begin() + static_cast<ptrdiff_t>(m_selectedPlacement));

            seq::ChangeList changes{};
            changes.push_back(TracksChange(before));

            for (auto& clip : seq::RemoveUnusedClips(m_doc))
            {
                changes.push_back(seq::MakeClipPresenceChange(std::move(clip), false));
            }

            m_selectedPlacement = SIZE_MAX;

            if (!m_editorClipId.empty() && seq::FindClip(m_doc, m_editorClipId) == nullptr)
            {
                CloseEditor();
            }

            Commit(std::wstring{ res::GetString(L"UndoDeleteClip") }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete a clip.")
    }

    void MainWindow::DuplicateSelectedPlacement() noexcept
    {
        try
        {
            if (SelectedClips().size() > 1)
            {
                DuplicateSelectedClips();
                return;
            }

            auto const track = seq::FindTrack(m_doc, m_selectedTrackId);

            if (track == nullptr || m_selectedPlacement >= track->Timeline.size())
            {
                return;
            }

            // The copy is the same clip, placed again right after: edit one and both change.
            auto const placement = track->Timeline[m_selectedPlacement];
            auto const length = EffectiveLength(m_doc, placement);

            seq::Placement copy{ placement.ClipId, placement.Tick + length, placement.Length };

            size_t index{ SIZE_MAX };

            EditTracks(std::wstring{ res::GetString(L"UndoDuplicateClip") }, [&](seq::Sequence& doc)
            {
                if (auto t = seq::FindTrack(doc, m_selectedTrackId); t != nullptr)
                {
                    t->Timeline.push_back(copy);
                    std::stable_sort(t->Timeline.begin(), t->Timeline.end(), [](seq::Placement const& a, seq::Placement const& b) { return a.Tick < b.Tick; });

                    for (size_t i = 0; i < t->Timeline.size(); ++i)
                    {
                        if (t->Timeline[i] == copy)
                        {
                            index = i;
                        }
                    }
                }
            });

            if (index != SIZE_MAX)
            {
                m_selectedPlacement = index;
                InvalidateArrange();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to duplicate a clip.")
    }

    _Use_decl_annotations_
    void MainWindow::MakePlacementUnique(std::wstring const& trackId, size_t placement) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || placement >= track->Timeline.size())
            {
                return;
            }

            auto const original = seq::FindClip(m_doc, track->Timeline[placement].ClipId);

            if (original == nullptr)
            {
                return;
            }

            auto copy = *original;
            copy.Id = seq::NewId(L"c");
            copy.Name = res::FormatString(L"UniqueClipNameFormat", original->Name);
            copy.Settings = original->Settings != nullptr ? json::JsonObject::Parse(original->Settings.Stringify()) : nullptr;
            copy.Unknown = original->Unknown != nullptr ? json::JsonObject::Parse(original->Unknown.Stringify()) : nullptr;

            auto const copyId = copy.Id;
            auto const before = TracksBeforeEdit();

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipPresenceChange(copy, true));
            m_doc.Clips.push_back(std::move(copy));

            seq::FindTrack(m_doc, trackId)->Timeline[placement].ClipId = copyId;
            changes.push_back(TracksChange(before));

            if (!Commit(std::wstring{ res::GetString(L"UndoMakeUnique") }, std::move(changes)))
            {
                return;
            }
            OpenClipInEditor(copyId, trackId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to make a clip unique.")
    }

    _Use_decl_annotations_
    void MainWindow::AddTagAt(std::wstring const& trackId, int64_t tick) noexcept
    {
        try
        {
            ShowTextPrompt(res::GetString(L"AddTagTitle"), winrt::hstring{}, [weak = get_weak(), trackId, tick](std::wstring const& text)
            {
                auto strong = weak.get();

                if (!strong || text.empty())
                {
                    return;
                }

                seq::Tag tag{ tick, text.substr(0, 200), std::nullopt };
                auto const name = std::wstring{ res::GetString(L"UndoAddTag") };

                if (trackId.empty())
                {
                    auto tags = strong->m_doc.Tags;
                    tags.push_back(tag);
                    std::stable_sort(tags.begin(), tags.end(), [](seq::Tag const& a, seq::Tag const& b) { return a.Tick < b.Tick; });

                    seq::ChangeList changes{};
                    changes.push_back(seq::MakeSequenceTagsChange(strong->m_doc.Tags, tags));
                    strong->m_doc.Tags = std::move(tags);
                    strong->Commit(name, std::move(changes));
                }
                else
                {
                    strong->EditTracks(name, [&](seq::Sequence& doc)
                    {
                        if (auto t = seq::FindTrack(doc, trackId); t != nullptr)
                        {
                            t->Tags.push_back(tag);
                            std::stable_sort(t->Tags.begin(), t->Tags.end(), [](seq::Tag const& a, seq::Tag const& b) { return a.Tick < b.Tick; });
                        }
                    });
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a tag.")
    }

    _Use_decl_annotations_
    void MainWindow::RenameClip(std::wstring const& clipId) noexcept
    {
        try
        {
            auto const clip = seq::FindClip(m_doc, clipId);

            if (clip == nullptr)
            {
                return;
            }

            ShowTextPrompt(res::GetString(L"RenameClipTitle"), winrt::hstring{ clip->Name }, [weak = get_weak(), clipId](std::wstring const& text)
            {
                auto strong = weak.get();

                if (!strong || text.empty())
                {
                    return;
                }

                auto const current = seq::FindClip(strong->m_doc, clipId);

                if (current == nullptr)
                {
                    return;
                }

                auto renamed = *current;
                renamed.Name = text.substr(0, 100);

                seq::ChangeList changes{};
                changes.push_back(seq::MakeClipSettingsChange(*current, renamed));
                strong->m_undo.ApplyAndCommit(strong->m_doc, std::wstring{ res::GetString(L"UndoRenameClip") }, std::move(changes));
                strong->DocumentChanged();
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to rename a clip.")
    }

    // ---------------------------------------------------------------- scenes and the launcher

    void MainWindow::AddScene() noexcept
    {
        try
        {
            auto scenes = m_doc.Scenes;
            scenes.push_back(seq::Scene{ seq::NewId(L"s"), std::wstring{}, nullptr });

            auto const before = TracksBeforeEdit();
            seq::ChangeList changes{};
            changes.push_back(seq::MakeScenesChange(m_doc.Scenes, scenes));
            m_doc.Scenes = std::move(scenes);

            ForEachTrackMutable(m_doc.Tracks, [&](seq::Track& track) { track.Slots.resize(m_doc.Scenes.size()); });
            changes.push_back(TracksChange(before));

            if (!Commit(std::wstring{ res::GetString(L"UndoAddScene") }, std::move(changes)))
            {
                return;
            }

            // The new scene is the last, so the end of the launcher shows it and the button again.
            ScrollScenes(std::numeric_limits<double>::max());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a scene.")
    }

    _Use_decl_annotations_
    void MainWindow::DeleteScene(size_t scene) noexcept
    {
        try
        {
            if (scene >= m_doc.Scenes.size() || m_doc.Scenes.size() <= 1)
            {
                return;
            }

            auto scenes = m_doc.Scenes;
            scenes.erase(scenes.begin() + static_cast<ptrdiff_t>(scene));

            auto const before = TracksBeforeEdit();
            seq::ChangeList changes{};
            changes.push_back(seq::MakeScenesChange(m_doc.Scenes, scenes));
            m_doc.Scenes = std::move(scenes);

            ForEachTrackMutable(m_doc.Tracks, [&](seq::Track& track)
            {
                if (scene < track.Slots.size())
                {
                    track.Slots.erase(track.Slots.begin() + static_cast<ptrdiff_t>(scene));
                }

                track.Slots.resize(m_doc.Scenes.size());
            });

            changes.push_back(TracksChange(before));

            for (auto& clip : seq::RemoveUnusedClips(m_doc))
            {
                changes.push_back(seq::MakeClipPresenceChange(std::move(clip), false));
            }

            if (!m_editorClipId.empty() && seq::FindClip(m_doc, m_editorClipId) == nullptr)
            {
                CloseEditor();
            }

            m_selectedSlot = SIZE_MAX;
            Commit(std::wstring{ res::GetString(L"UndoDeleteScene") }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete a scene.")
    }

    _Use_decl_annotations_
    void MainWindow::LaunchScene(size_t scene) noexcept
    {
        try
        {
            if (WaitForMidi([weak = get_weak(), scene]()
                {
                    if (auto strong = weak.get()) { strong->LaunchScene(scene); }
                }))
            {
                return;
            }

            if (m_engine == nullptr || scene >= m_doc.Scenes.size())
            {
                return;
            }

            // A scene that starts playback has its performance state in first, so it's heard from
            // the first note (MainWindowPerformanceStates.cpp).
            if (!m_engine->IsPlaying())
            {
                if (auto const state = seq::SceneRecallsState(m_doc, static_cast<int32_t>(scene)); state != nullptr)
                {
                    ApplyState(state->Id);
                }
            }

            // Every track takes part: an empty slot in the scene stops its track.
            std::vector<seq::PlaybackEngine::SceneLaunch> launches{};

            seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
            {
                if (!track.IsFolder)
                {
                    launches.push_back({ track.Id, scene < track.Slots.size() ? track.Slots[scene] : std::wstring{} });
                }

                return true;
            });

            auto const name = !m_doc.Scenes[scene].Name.empty()
                ? m_doc.Scenes[scene].Name
                : std::wstring{ res::FormatString(L"SceneNumberFormat", scene + 1) };

            StopChordsPreview();
            m_engine->LaunchScene(launches, LaunchQuantize(), static_cast<int32_t>(scene), name);
            RefreshLaunchViews();
            WatchStateRecalls();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to launch a scene.")
    }

    _Use_decl_annotations_
    void MainWindow::LaunchSlot(std::wstring const& trackId, size_t scene) noexcept
    {
        try
        {
            if (WaitForMidi([weak = get_weak(), trackId, scene]()
                {
                    if (auto strong = weak.get()) { strong->LaunchSlot(trackId, scene); }
                }))
            {
                return;
            }

            auto const track = seq::FindTrack(m_doc, trackId);

            if (m_engine == nullptr || track == nullptr || scene >= track->Slots.size())
            {
                return;
            }

            auto const& clipId = track->Slots[scene];
            auto const quantize = LaunchQuantize();

            if (clipId.empty())
            {
                m_engine->StopTrack(trackId, quantize);
            }
            else
            {
                // A second click on the playing clip stops it. While playback is stopped, a click
                // plays it, even on the clip a track was left playing. What's rendered counts here,
                // so a click goes with the launch the engine already made.
                auto view = m_launchViews.find(trackId);

                if (m_engine->IsPlaying() && view != m_launchViews.end() && view->second.Rendered.Plays(clipId, scene) && !view->second.Rendered.Pending)
                {
                    m_engine->StopTrack(trackId, quantize);
                }
                else
                {
                    StopChordsPreview();
                    m_engine->LaunchClip(trackId, clipId, quantize, static_cast<int32_t>(scene));
                }
            }

            RefreshLaunchViews();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to launch a clip.")
    }

    _Use_decl_annotations_
    void MainWindow::CreateClipInSlot(std::wstring const& trackId, size_t scene, std::optional<seq::PatternMode> pattern, std::optional<seq::GeneratorType> generator) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || track->IsFolder || scene >= m_doc.Scenes.size())
            {
                return;
            }

            auto const length = seq::TicksPerBar(m_doc.Meter.empty() ? seq::MeterChange{} : m_doc.Meter.front());
            auto const melody = generator.has_value() && seq::StartsTwoBarsLong(*generator);
            auto const generatorName = generator.has_value() ? seq::GeneratorClipNameKey(*generator) : L"DefaultEuclidName";

            auto clip = generator.has_value() ? seq::MakeGeneratorClip(NextClipName(generatorName), *generator, melody ? 2 * length : length) :
                pattern.has_value() ? seq::MakePatternClip(NextClipName(L"DefaultPatternName"), *pattern) : seq::MakeNotesClip(NextClipName(), length);
            clip.Origin = generator.has_value() ? seq::ClipOrigin::Generated : seq::ClipOrigin::Drawn;

            // A clip made in the launcher goes round while it's launched, as launcher clips do.
            clip.Loop = true;

            if (clip.Pattern.has_value())
            {
                seq::SetPatternStepCount(*clip.Pattern, static_cast<uint16_t>(std::clamp<int64_t>(length / std::max<int64_t>(1, clip.Pattern->StepTicks), 1, seq::MaximumPatternSteps)));
                seq::RefreshPatternPreview(clip);
            }

            // In the song's key at the start, where there is one (HarmonyFollow.h).
            seq::StartInSongKey(clip, m_doc, 0);

            auto const clipId = clip.Id;
            auto const before = TracksBeforeEdit();

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipPresenceChange(clip, true));
            m_doc.Clips.push_back(std::move(clip));

            auto target = seq::FindTrack(m_doc, trackId);
            target->Slots.resize(m_doc.Scenes.size());
            target->Slots[scene] = clipId;

            changes.push_back(TracksChange(before));

            m_selectedSlotTrackId = trackId;
            m_selectedSlot = scene;

            if (!Commit(std::wstring{ res::GetString(L"UndoNewClip") }, std::move(changes)))
            {
                return;
            }
            OpenClipInEditor(clipId, trackId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to make a clip in a slot.")
    }

    _Use_decl_annotations_
    void MainWindow::PlaceSlotClipOnTimeline(std::wstring const& trackId, size_t scene) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || scene >= track->Slots.size() || track->Slots[scene].empty())
            {
                return;
            }

            auto const clipId = track->Slots[scene];
            auto const bar = seq::BarPositionAtTick(m_doc.Meter, m_position).Bar;
            auto const tick = seq::TickAtBar(m_doc.Meter, bar);

            EditTracks(std::wstring{ res::GetString(L"UndoPlaceClip") }, [&](seq::Sequence& doc)
            {
                if (auto t = seq::FindTrack(doc, trackId); t != nullptr)
                {
                    t->Timeline.push_back(seq::Placement{ clipId, tick, 0 });
                    std::stable_sort(t->Timeline.begin(), t->Timeline.end(), [](seq::Placement const& a, seq::Placement const& b) { return a.Tick < b.Tick; });
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to place a clip on the timeline.")
    }

    _Use_decl_annotations_
    void MainWindow::DeleteSlotClip(std::wstring const& trackId, size_t scene) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr || scene >= track->Slots.size() || track->Slots[scene].empty())
            {
                return;
            }

            auto const before = TracksBeforeEdit();
            seq::FindTrack(m_doc, trackId)->Slots[scene].clear();

            seq::ChangeList changes{};
            changes.push_back(TracksChange(before));

            for (auto& clip : seq::RemoveUnusedClips(m_doc))
            {
                changes.push_back(seq::MakeClipPresenceChange(std::move(clip), false));
            }

            if (!m_editorClipId.empty() && seq::FindClip(m_doc, m_editorClipId) == nullptr)
            {
                CloseEditor();
            }

            Commit(std::wstring{ res::GetString(L"UndoDeleteClip") }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete a clip from a slot.")
    }

    _Use_decl_annotations_
    std::optional<std::pair<std::wstring, size_t>> MainWindow::HitTestSlot(bool pinned, foundation::Point point) noexcept
    {
        try
        {
            auto const row = pinned ? m_layout.PinnedRowAt(point.Y) : m_layout.ScrollingRowAt(point.Y + m_scrollY);

            if (row == nullptr || row->Kind != seq::ArrangeRowKind::Track)
            {
                return std::nullopt;
            }

            auto const scene = SceneAtLauncherX(point.X);

            if (!scene.has_value())
            {
                return std::nullopt;
            }

            return std::make_pair(row->TrackId, *scene);
        }
        catch (...)
        {
            return std::nullopt;
        }
    }

    _Use_decl_annotations_
    std::optional<size_t> MainWindow::SceneAtLauncherX(double x) const noexcept
    {
        auto const scrolled = x + m_sceneScrollX;

        if (scrolled < 0)
        {
            return std::nullopt;
        }

        auto const scene = static_cast<size_t>(scrolled / SceneWidth);

        if (scene >= m_doc.Scenes.size())
        {
            return std::nullopt;
        }

        return scene;
    }

    _Use_decl_annotations_
    void MainWindow::OnLauncherPressed(bool pinned, input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const canvas = pinned ? m_pinnedLauncherCanvas : m_scrollLauncherCanvas;
            auto const point = args.GetCurrentPoint(canvas);

            if (!point.Properties().IsLeftButtonPressed())
            {
                return;
            }

            auto const hit = HitTestSlot(pinned, point.Position());

            if (!hit.has_value())
            {
                return;
            }

            auto const& [trackId, scene] = *hit;
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr)
            {
                return;
            }

            m_selectedSlotTrackId = trackId;
            m_selectedSlot = scene;
            SelectTrack(trackId);

            auto const clipId = scene < track->Slots.size() ? track->Slots[scene] : std::wstring{};

            if (m_slotTake.has_value() && m_slotTake->TrackId == trackId && m_slotTake->Scene == scene)
            {
                // The slot being recorded into: the take ends at the end of this bar. The second
                // press of a double click that started it doesn't count.
                auto const sinceStart = std::chrono::steady_clock::now() - m_slotTake->StartedAt;

                if (sinceStart > std::chrono::milliseconds(::GetDoubleClickTime()))
                {
                    FinishSlotRecording(SlotTakeEnd::Early);
                }
            }
            else if (clipId.empty())
            {
                if (m_armed.contains(trackId) && !track->IsFolder)
                {
                    StartSlotRecording(trackId, scene);
                }
            }
            else
            {
                if (IsSlotLaunchHit(scene, point.Position()))
                {
                    LaunchSlot(trackId, scene);
                }
                else
                {
                    if (m_editorClipId != clipId || m_editorTrackId != trackId)
                    {
                        OpenClipInEditor(clipId, trackId);
                    }

                    // Dragged, it goes to another slot or onto the timeline.
                    BeginSlotDrag(pinned, trackId, scene, args);
                }
            }

            InvalidateLaunchers();
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a click in the clip launcher.")
    }

    _Use_decl_annotations_
    bool MainWindow::IsSlotLaunchHit(size_t scene, foundation::Point position) const noexcept
    {
        auto const xInSlot = static_cast<double>(position.X) + m_sceneScrollX - static_cast<double>(scene) * SceneWidth;
        return xInSlot < 22.0;
    }

    _Use_decl_annotations_
    void MainWindow::OnLauncherDoubleTapped(bool pinned, input::DoubleTappedRoutedEventArgs const& args)
    {
        try
        {
            auto const canvas = pinned ? m_pinnedLauncherCanvas : m_scrollLauncherCanvas;
            auto const hit = HitTestSlot(pinned, args.GetPosition(canvas));

            if (!hit.has_value())
            {
                return;
            }

            auto const& [trackId, scene] = *hit;
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr)
            {
                return;
            }

            // The first press already started or ended a recording here.
            if (m_slotTake.has_value() && m_slotTake->TrackId == trackId && m_slotTake->Scene == scene)
            {
                args.Handled(true);
                return;
            }

            if (scene >= track->Slots.size() || track->Slots[scene].empty())
            {
                CreateClipInSlot(trackId, scene);
            }

            // A clip's two presses already did what each does, opened it or started or stopped
            // it; the double click itself does nothing more, or it would undo the second.
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a double click in the clip launcher.")
    }

    _Use_decl_annotations_
    void MainWindow::OnLauncherRightTapped(bool pinned, input::RightTappedRoutedEventArgs const& args)
    {
        try
        {
            auto const canvas = pinned ? m_pinnedLauncherCanvas : m_scrollLauncherCanvas;
            auto const position = args.GetPosition(canvas);
            auto const hit = HitTestSlot(pinned, position);

            if (!hit.has_value())
            {
                return;
            }

            m_selectedSlotTrackId = hit->first;
            m_selectedSlot = hit->second;
            InvalidateLaunchers();

            ShowSlotMenu(hit->first, hit->second, canvas, position);
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the clip launcher menu.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowSlotMenu(std::wstring const& trackId, size_t scene, xaml::UIElement const& anchor, foundation::Point point)
    {
        auto const track = seq::FindTrack(m_doc, trackId);

        if (track == nullptr)
        {
            return;
        }

        auto const clipId = scene < track->Slots.size() ? track->Slots[scene] : std::wstring{};

        controls::MenuFlyout menu{};
        auto weak = get_weak();

        auto const add = [&menu](winrt::hstring const& text, wchar_t const* glyph, std::function<void()> action)
        {
            controls::MenuFlyoutItem item{};
            item.Text(text);

            if (glyph != nullptr)
            {
                controls::FontIcon icon{};
                icon.Glyph(glyph);
                item.Icon(icon);
            }

            item.Click([action](auto&&, auto&&) { action(); });
            menu.Items().Append(item);
        };

        if (clipId.empty())
        {
            if (m_armed.contains(trackId) && !track->IsFolder)
            {
                add(res::GetString(L"MenuRecordIntoSlot"), L"\uE7C8", [weak, trackId, scene]() { if (auto s = weak.get()) { s->StartSlotRecording(trackId, scene); } });

                controls::MenuFlyoutSubItem length{};
                length.Text(res::GetString(L"MenuRecordLength"));

                for (uint32_t const bars : { 1u, 2u, 4u, 8u, 16u })
                {
                    controls::RadioMenuFlyoutItem item{};
                    item.Text(bars == 1 ? res::GetString(L"RecordLengthOneBar") : res::FormatString(L"RecordLengthBarsFormat", bars));
                    item.GroupName(L"SlotRecordLength");
                    item.IsChecked(seq::AppSettings::Current().SlotRecordBars() == bars);
                    item.Click([bars](auto&&, auto&&) { seq::AppSettings::Current().SlotRecordBars(bars); });
                    length.Items().Append(item);
                }

                menu.Items().Append(length);
                menu.Items().Append(controls::MenuFlyoutSeparator{});
            }

            // A new clip, pattern or generator shows the same symbol its slot will (design section 27).
            auto const addKind = [&menu](winrt::hstring const& text, seq::ClipIcon kind, std::function<void()> action)
            {
                controls::MenuFlyoutItem item{};
                item.Text(text);
                item.Icon(seq::MakeClipIcon(kind));
                item.Click([action](auto&&, auto&&) { action(); });
                menu.Items().Append(item);
            };

            addKind(res::GetString(L"MenuNewClip"), seq::ClipIcon::Notes, [weak, trackId, scene]() { if (auto s = weak.get()) { s->CreateClipInSlot(trackId, scene); } });
            addKind(res::GetString(L"MenuNewDrumPattern"), seq::ClipIcon::DrumPattern, [weak, trackId, scene]() { if (auto s = weak.get()) { s->CreateClipInSlot(trackId, scene, seq::PatternMode::Drums); } });
            addKind(res::GetString(L"MenuNewMelodicPattern"), seq::ClipIcon::MelodicPattern, [weak, trackId, scene]() { if (auto s = weak.get()) { s->CreateClipInSlot(trackId, scene, seq::PatternMode::Melodic); } });

            menu.Items().Append(MakeNewGeneratorMenu(res::GetString(L"MenuNewGenerator"), [weak, trackId, scene](seq::GeneratorType type)
            {
                if (auto s = weak.get()) { s->CreateClipInSlot(trackId, scene, std::nullopt, type); }
            }));

            add(res::GetString(L"MenuStopTrack"), L"\uE71A", [weak, trackId, scene]() { if (auto s = weak.get()) { s->LaunchSlot(trackId, scene); } });
        }
        else
        {
            add(res::GetString(L"MenuLaunchClip"), L"\uE768", [weak, trackId, scene]() { if (auto s = weak.get()) { s->LaunchSlot(trackId, scene); } });
            add(res::GetString(L"MenuEditClip"), L"\uE70F", [weak, trackId, clipId]()
            {
                if (auto s = weak.get())
                {
                    if (!s->ShellPanesReady()) { s->ShowMixer(false); }
                    s->OpenClipInEditor(clipId, trackId);
                }
            });
            add(res::GetString(L"MenuRenameClip"), L"\uE8AC", [weak, clipId]() { if (auto s = weak.get()) { s->RenameClip(clipId); } });
            add(res::GetString(L"MenuPlaceOnTimeline"), L"\uE8A5", [weak, trackId, scene]() { if (auto s = weak.get()) { s->PlaceSlotClipOnTimeline(trackId, scene); } });
            menu.Items().Append(controls::MenuFlyoutSeparator{});
            add(res::GetString(L"MenuDeleteClip"), L"\uE74D", [weak, trackId, scene]() { if (auto s = weak.get()) { s->DeleteSlotClip(trackId, scene); } });
        }

        primitives::FlyoutShowOptions options{};
        options.Position(point);
        menu.ShowAt(anchor, options);
    }

    // ---------------------------------------------------------------- prompts

    _Use_decl_annotations_
    void MainWindow::ShowTextPrompt(winrt::hstring const& title, winrt::hstring const& initial, std::function<void(std::wstring const&)> done)
    {
        ShowTextPromptInRoot(Content() ? Content().XamlRoot() : nullptr, title, initial, std::move(done));
    }
}
