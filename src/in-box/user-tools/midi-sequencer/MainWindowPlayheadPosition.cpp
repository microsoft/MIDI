// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Moving the playhead (#1376). Its handle on the ruler drags it, snapped to the snap grid, or
// freely with Alt held. Stopped, the playhead moves as it's dragged; playing, the music jumps there
// when it's let go, and what was sounding is turned off first, as for any jump. Ctrl+Left and
// Ctrl+Right on the timeline step it by the grid. Clicking the position display, or Ctrl+G, takes
// a typed bar.beat.tick. And with Stop at the end of the song on (Clock and sync), playback stops
// where the last clip ends, unless the loop takes it back first.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "AppCommand.h"
#include "SequenceRender.h"
#include "StringResources.h"
#include "TransportSteps.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double TicksPerFourFourBar = static_cast<double>(seq::TicksPerQuarterNote * 4);

        // How far either side of the playhead line its handle can be grabbed.
        constexpr double HandleReach = 6.0;

        // Longer than any position, and short enough to show in a message.
        constexpr int32_t MostPositionCharacters = 32;
    }

    _Use_decl_annotations_
    bool MainWindow::HitTestPlayheadHandle(foundation::Point point) const noexcept
    {
        try
        {
            if (m_rulerCanvas == nullptr || m_barWidth <= 0)
            {
                return false;
            }

            auto const x = static_cast<double>(m_position) * (m_barWidth / TicksPerFourFourBar) - m_scrollX;

            if (std::abs(static_cast<double>(point.X) - x) > HandleReach)
            {
                return false;
            }

            // The loop's band along the bottom of the ruler keeps its own ends and middle.
            return HitTestLoop(point) == LoopGrab::None;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::DragPlayhead(double x) noexcept
    {
        try
        {
            auto const tick = std::max<int64_t>(0, std::llround((x + m_scrollX) / (m_barWidth / TicksPerFourFourBar)));
            auto const grid = DragSnapGrid();
            auto const at = std::max<int64_t>(0, grid > 0 ? seq::SnapTick(tick, grid) : tick);

            if (at == m_position)
            {
                return;
            }

            if (m_engine != nullptr && m_engine->IsPlaying())
            {
                // The music jumps once, when the handle is let go (FinishPlayheadDrag).
                m_position = at;
                UpdateDisplays(m_position);
                UpdatePlayhead();
                return;
            }

            SetPosition(at);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to drag the playhead.")
    }

    void MainWindow::FinishPlayheadDrag() noexcept
    {
        try
        {
            m_playheadDragging = false;

            if (m_rulerMoved)
            {
                SetPosition(m_position);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish dragging the playhead.")
    }

    _Use_decl_annotations_
    void MainWindow::StepPlayhead(bool forward) noexcept
    {
        try
        {
            GoToTick(seq::StepTick(m_doc.Meter, m_position, SnapGrid(), forward));

            auto const label = seq::PositionLabel(m_doc.Meter, m_position);
            ShowMessage(res::FormatString(L"PositionEntryMovedFormat", label));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to step the playhead.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPositionDisplayClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const anchor = sender.try_as<xaml::FrameworkElement>();
            auto const root = anchor ? anchor.XamlRoot() : nullptr;
            if (!root)
            {
                MIDIAPP_LOG_WARNING(L"No host is available for Go to position.");
                return;
            }
            auto context = ReadApplicationCommandContext(root);
            InvokeApplicationCommandInContext(L"transport.positionDisplay", commandkit::Source::Button, std::move(context));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show Go to position.")
    }

    void MainWindow::ShowPositionEntry() noexcept
    {
        try
        {
            ShowPositionEntryImpl(Content().XamlRoot(), std::nullopt, {});
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show Go to position.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowPositionEntry(
        xaml::XamlRoot root, seq::CommandContext context, seq::CommandCompletion complete) noexcept
    {
        try
        {
            ShowPositionEntryImpl(root, std::move(context), complete);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try { complete(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting Go to position threw.")); }
            CATCH_LOG()
        }
    }

    _Use_decl_annotations_
    void MainWindow::ShowPositionEntryImpl(
        xaml::XamlRoot const& root, std::optional<seq::CommandContext> context, seq::CommandCompletion complete)
    {
        [](winrt::weak_ref<MainWindow> weak, xaml::XamlRoot root, std::optional<seq::CommandContext> context,
            seq::CommandContext fallback, seq::CommandCompletion complete) -> winrt::fire_and_forget
        {
            std::shared_ptr<bool> ended{};
            bool ownsOpenFlag{ false };
            try
            {
                auto const checkContext = [weak, weakRoot = root ? winrt::make_weak(root) : winrt::weak_ref<xaml::XamlRoot>{}, context, fallback]
                    (seq::DialogContextScope scope = seq::DialogContextScope::DocumentVersion)
                {
                    auto const window = weak.get();
                    if (!window || window->m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
                    auto const host = weakRoot.get();
                    if (context) { return window->CheckDialogCommandContext(*context, host, scope); }
                    if (!host || !host.Content()) { return seq::CommandNotAvailable(seq::CommandShellMessageKey); }
                    auto const stale = seq::CheckDialogDocumentContext(
                        window->m_doc, window->m_document.Id(), window->m_version, fallback, scope);
                    return stale == seq::StaleReason::None ? seq::CommandDone() : seq::CommandStale(stale);
                };
                auto applicable = checkContext();
                if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
                auto strong = weak.get();
                if (!strong) { complete(seq::CommandCanceled(seq::CanceledReason::Closing)); co_return; }
                if (strong->m_positionEntryOpen)
                {
                    complete(seq::CommandNotAvailable(L"CommandNotAvailablePositionEntryOpen"));
                    co_return;
                }
                ended = std::make_shared<bool>(false);
                strong->m_positionEntryOpen = true;
                ownsOpenFlag = true;

                controls::ContentDialog dialog{};
                auto const dismiss = [weak, weakDialog = winrt::make_weak(dialog), complete, ended](seq::CommandResult result) noexcept
                {
                    if (std::exchange(*ended, true)) { return; }
                    try
                    {
                        if (auto window = weak.get()) { window->m_positionEntryOpen = false; }
                        if (auto open = weakDialog.get()) { open.Hide(); }
                    }
                    CATCH_LOG()
                    try { complete(std::move(result)); }
                    CATCH_LOG()
                };
                controls::StackPanel panel{};
                panel.Spacing(8);
                panel.Width(300);

                controls::TextBox box{};
                automation::AutomationProperties::SetName(box, res::GetString(L"PositionEntryBoxName"));
                box.MaxLength(MostPositionCharacters);
                box.Text(winrt::hstring{ seq::PositionLabel(strong->m_doc.Meter, strong->m_position) });
                box.SelectAll();
                panel.Children().Append(box);

                controls::TextBlock help{};
                help.Text(res::GetString(L"PositionEntryHelp"));
                help.TextWrapping(xaml::TextWrapping::Wrap);
                help.Foreground(strong->BrushFor(strong->m_palette.Text2));
                panel.Children().Append(help);

                controls::TextBlock error{};
                error.TextWrapping(xaml::TextWrapping::Wrap);
                error.Foreground(strong->ThemeBrush(L"SeqWarnTextBrush"));
                error.Visibility(xaml::Visibility::Collapsed);
                panel.Children().Append(error);

                dialog.XamlRoot(root);
                dialog.Title(winrt::box_value(res::GetString(L"PositionEntryTitle")));
                dialog.Content(panel);
                dialog.PrimaryButtonText(res::GetString(L"PositionEntryGo"));
                dialog.CloseButtonText(res::GetString(L"DialogCancel"));
                dialog.DefaultButton(controls::ContentDialogButton::Primary);
                dialog.RequestedTheme(strong->RootGrid().ActualTheme());

                auto const chosen = std::make_shared<std::optional<std::wstring>>();
                auto const check = [weak, weakBox = winrt::make_weak(box), weakError = winrt::make_weak(error),
                    chosen, checkContext, dismiss, ended]() -> bool
                {
                    if (*ended) { return false; }
                    auto current = checkContext(seq::DialogContextScope::Document);
                    if (!current.IsDone()) { dismiss(std::move(current)); return false; }
                    auto const window = weak.get();
                    auto const shown = weakBox.get();
                    auto const message = weakError.get();
                    if (!window || !shown || !message)
                    {
                        dismiss(seq::CommandStale(seq::StaleReason::ObjectGone));
                        return false;
                    }
                    chosen->reset();
                    std::wstring const text{ shown.Text() };
                    if (!seq::ParsePosition(window->m_doc.Meter, text))
                    {
                        auto const bad = res::FormatString(L"PositionEntryBadFormat", text);
                        message.Text(bad);
                        message.Visibility(xaml::Visibility::Visible);
                        window->ShowMessage(bad);
                        shown.SelectAll();
                        return false;
                    }
                    *chosen = text;
                    return true;
                };

                box.KeyDown([check, dismiss, weakDialog = winrt::make_weak(dialog)](auto&&, input::KeyRoutedEventArgs const& args) noexcept
                {
                    try
                    {
                        if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                        {
                            args.Handled(true);
                            if (check())
                            {
                                if (auto const open = weakDialog.get()) { open.Hide(); }
                            }
                        }
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        try { dismiss(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Reading the position threw.")); }
                        CATCH_LOG()
                    }
                });
                dialog.PrimaryButtonClick([check, dismiss](auto&&, controls::ContentDialogButtonClickEventArgs const& args) noexcept
                {
                    try { if (!check()) { args.Cancel(true); } }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        try { args.Cancel(true); }
                        CATCH_LOG()
                        try { dismiss(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Reading the position threw.")); }
                        CATCH_LOG()
                    }
                });
                auto closed = strong->Closed(winrt::auto_revoke, [dismiss](auto&&, auto&&) noexcept
                {
                    try { dismiss(seq::CommandCanceled(seq::CanceledReason::Closing)); }
                    CATCH_LOG()
                });
                xaml::FrameworkElement::Unloaded_revoker unloaded{};
                if (auto content = root.Content().try_as<xaml::FrameworkElement>())
                {
                    unloaded = content.Unloaded(winrt::auto_revoke, [weak, dismiss](auto&&, auto&&) noexcept
                    {
                        try
                        {
                            auto window = weak.get();
                            dismiss(!window || window->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                                seq::CommandStale(seq::StaleReason::ObjectGone));
                        }
                        CATCH_LOG()
                    });
                    if (context) { dialog.RequestedTheme(content.ActualTheme()); }
                }
                applicable = checkContext();
                if (*ended) { co_return; }
                if (!applicable.IsDone()) { dismiss(std::move(applicable)); co_return; }
                strong = nullptr;
                co_await dialog.ShowAsync();
                applicable = checkContext(seq::DialogContextScope::Document);
                if (*ended) { co_return; }
                if (!applicable.IsDone()) { dismiss(std::move(applicable)); co_return; }
                strong = weak.get();
                if (!strong) { dismiss(seq::CommandCanceled(seq::CanceledReason::Closing)); co_return; }

                if (!chosen->has_value())
                {
                    dismiss(seq::CommandCanceled(seq::CanceledReason::Person));
                    co_return;
                }
                // A floating pane may change the meter while the dialog closes.
                auto const tick = seq::ParsePosition(strong->m_doc.Meter, **chosen);
                if (!tick)
                {
                    dismiss(seq::CommandStale(seq::StaleReason::VersionChanged));
                    co_return;
                }
                auto moved = strong->GoToTick(*tick);
                if (moved.IsDone())
                {
                    auto const label = seq::PositionLabel(strong->m_doc.Meter, strong->m_position);
                    strong->ShowMessage(res::FormatString(L"PositionEntryMovedFormat", label));
                }
                dismiss(std::move(moved));
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                if (ended && std::exchange(*ended, true)) { co_return; }
                try
                {
                    if (ownsOpenFlag)
                    {
                        if (auto window = weak.get()) { window->m_positionEntryOpen = false; }
                    }
                    auto result = seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Showing or applying Go to position threw.");
                    if (auto window = weak.get(); !window || window->m_closing)
                    {
                        result = seq::CommandCanceled(seq::CanceledReason::Closing);
                    }
                    complete(std::move(result));
                }
                CATCH_LOG()
            }
        }(get_weak(), root, std::move(context),
            seq::CommandContext{ .Document = m_document.Id(), .DocumentVersion = m_version }, complete);
    }

    _Use_decl_annotations_
    void MainWindow::PlayFromPlayhead(seq::CommandCompletion complete) noexcept
    {
        try
        {
            seq::PlayStartContext context{};
            context.SongEnd = seq::SequenceEndTick(m_doc);
            context.StopAtEnd = seq::AppSettings::Current().StopAtSongEnd();
            context.ClipsLaunched = std::any_of(m_launchViews.begin(), m_launchViews.end(), [](auto const& entry)
            {
                return entry.second.Rendered.Mode != seq::TrackPlayMode::Timeline;
            });
            context.LoopOn = LoopToggle().IsChecked().GetBoolean();
            context.LoopStart = m_loopStart;
            context.LoopEnd = m_loopEnd;

            // Following another clock, Play only says that clock starts playback (Play), so it
            // must not move the playhead first. Before MIDI is ready the setting is the answer.
            context.Following = seq::AppSettings::Current().FollowClock().IsOn() || (m_engine != nullptr && m_engine->IsFollowing());
            auto const start = seq::PlayStartTick(m_position, context);

            // Going back to the start brings it into view, the way Home does.
            if (start != m_position)
            {
                GoToTick(start);
            }

            Play(start, std::move(complete));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (complete) { complete(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting playback from the playhead threw.")); }
        }
    }

    _Use_decl_annotations_
    void MainWindow::StopAtSongEndIfDue(int64_t previous) noexcept
    {
        try
        {
            if (!seq::AppSettings::Current().StopAtSongEnd() || m_engine == nullptr || !m_engine->IsPlaying() ||
                m_engine->IsFollowing() || m_recording || m_slotTake.has_value())
            {
                return;
            }

            // A clip playing from the launcher plays on, on its own clock.
            auto const launched = std::any_of(m_launchViews.begin(), m_launchViews.end(), [](auto const& entry)
            {
                return entry.second.Rendered.Mode != seq::TrackPlayMode::Timeline;
            });

            auto const end = seq::SequenceEndTick(m_doc);

            // Only crossing the end stops playback: started past it, playback runs on.
            if (launched || end <= 0 || previous >= end || m_position < end)
            {
                return;
            }

            // A loop that playback is inside of goes round instead.
            if (LoopToggle().IsChecked().GetBoolean() && m_loopEnd > m_loopStart && previous < m_loopEnd)
            {
                return;
            }

            Stop();
            SetPosition(end);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop at the end of the song.")
    }
}
