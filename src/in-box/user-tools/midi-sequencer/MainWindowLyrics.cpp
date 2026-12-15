// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The lyrics track (design section 23): its row header, its menu, the editor, the words shown over
// the timeline as they're sung, and LRC export.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DocumentFiles.h"
#include "LyricStreamsEditor.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;
namespace documents = ::winrt::Microsoft::UI::Xaml::Documents;

namespace winrt::midisequencer::implementation
{
    using namespace documentfiles;

    namespace
    {
        constexpr double LyricsEditorWidth = 560.0;
        constexpr double LyricsBarMaximumWidth = 960.0;

        // The dialog that asks which words to export.
        constexpr double LyricChoiceWidth = 440.0;

        constexpr wchar_t LyricsGlyph[] = L"\uE8BD";

        xaml::GridLength Pixels(double value) noexcept
        {
            return xaml::GridLength{ value, xaml::GridUnitType::Pixel };
        }

        controls::TextBlock Caption(winrt::hstring const& text, media::Brush const& brush)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.Foreground(brush);
            return block;
        }
    }

    // ---------------------------------------------------------------- the row

    _Use_decl_annotations_
    xaml::UIElement MainWindow::MakeLyricsHeader(seq::ArrangeRow const& row)
    {
        controls::Grid grid{};
        grid.Width(m_headerWidth);
        grid.Height(row.Height);
        grid.BorderThickness(xaml::Thickness{ 0, 0, 1, 1 });
        grid.BorderBrush(BrushFor(m_palette.Divider));
        grid.Background(HeaderBackground(row));
        grid.ColumnSpacing(6);
        grid.Padding(xaml::Thickness{ 0, 0, 8, 0 });

        // strip, indent, chevron, icon, name, edit button, light: the same columns as the other
        // headers, so the icon and name line up with theirs.
        for (auto const width : { Pixels(4), Pixels(0), Pixels(14), xaml::GridLength{ 0, xaml::GridUnitType::Auto }, xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLength{ 0, xaml::GridUnitType::Auto }, Pixels(7) })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            grid.ColumnDefinitions().Append(column);
        }

        auto const place = [&grid](xaml::FrameworkElement const& element, int32_t column)
        {
            controls::Grid::SetColumn(element, column);
            grid.Children().Append(element);
        };

        auto const& lyrics = m_doc.Lyrics;
        seq::Track const* singer = lyrics ? seq::FindTrack(m_doc, lyrics->TrackId) : nullptr;

        shapes::Rectangle strip{};
        strip.Fill(BrushFor(singer != nullptr ? seq::FromRgb(singer->Color) : m_palette.Text3));
        place(strip, 0);

        controls::FontIcon icon{};
        icon.Glyph(LyricsGlyph);
        icon.FontSize(13);
        icon.Width(16);
        icon.Foreground(BrushFor(m_palette.Text2));
        place(icon, 3);

        controls::StackPanel info{};
        info.VerticalAlignment(xaml::VerticalAlignment::Center);

        controls::TextBlock name{};
        name.Text(res::GetString(L"LyricsTrackName"));
        name.FontSize(13);
        name.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        name.TextWrapping(xaml::TextWrapping::NoWrap);
        info.Children().Append(name);

        auto const count = lyrics ? seq::LyricSyllableCount(*lyrics) : 0;
        auto summary = res::FormatString(count == 1 ? L"LyricsSyllableCountOneFormat" : L"LyricsSyllableCountFormat", count);

        if (lyrics && !lyrics->Streams.empty())
        {
            summary = summary + L" \u00B7 " + res::FormatString(L"LyricsLanguageCountFormat", seq::LyricStreamCount(*lyrics));
        }

        summary = summary + L" \u00B7 " + (singer != nullptr ? res::FormatString(L"LyricsSungByFormat", singer->Name) : res::GetString(L"LyricsSungByNone"));

        controls::TextBlock sub{};
        sub.Text(summary);
        sub.FontSize(11);
        sub.Margin(xaml::Thickness{ 0, 1, 0, 0 });
        sub.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        sub.TextWrapping(xaml::TextWrapping::NoWrap);
        sub.Foreground(BrushFor(m_palette.Text3));
        info.Children().Append(sub);

        place(info, 4);

        controls::Button edit{};
        edit.Style(RootGrid().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>());

        controls::FontIcon pencil{};
        pencil.Glyph(L"\uE70F");
        pencil.FontSize(12);
        edit.Content(pencil);

        automation::AutomationProperties::SetName(edit, res::GetString(L"MenuEditLyrics"));
        controls::ToolTipService::SetToolTip(edit, winrt::box_value(res::GetString(L"MenuEditLyrics")));
        edit.Click([weak = get_weak()](auto&&, auto&&)
        {
            if (auto strong = weak.get())
            {
                strong->ShowLyricsEditor();
            }
        });
        place(edit, 5);

        grid.DoubleTapped([weak = get_weak()](auto&&, input::DoubleTappedRoutedEventArgs const& args)
        {
            args.Handled(true);

            if (auto strong = weak.get())
            {
                strong->ShowLyricsEditor();
            }
        });

        grid.RightTapped([weak = get_weak()](foundation::IInspectable const& sender, input::RightTappedRoutedEventArgs const& args)
        {
            try
            {
                auto strong = weak.get();
                auto const anchor = sender.try_as<xaml::FrameworkElement>();

                if (!strong || anchor == nullptr)
                {
                    return;
                }

                args.Handled(true);

                controls::MenuFlyout menu{};
                strong->AddLyricsMenuItems(menu);

                primitives::FlyoutShowOptions options{};
                options.Position(args.GetPosition(anchor));
                menu.ShowAt(anchor, options);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the lyrics menu.")
        });

        return grid;
    }

    _Use_decl_annotations_
    void MainWindow::AddLyricsMenuItems(controls::MenuFlyout const& menu)
    {
        auto weak = get_weak();

        auto const add = [&menu](winrt::hstring const& text, wchar_t const* glyph, std::function<void()> action)
        {
            controls::MenuFlyoutItem item{};
            item.Text(text);

            controls::FontIcon icon{};
            icon.Glyph(glyph);
            item.Icon(icon);

            item.Click([action](auto&&, auto&&) { action(); });
            menu.Items().Append(item);
        };

        add(res::GetString(L"MenuEditLyrics"), L"\uE70F", [weak]() { if (auto s = weak.get()) { s->ShowLyricsEditor(); } });

        controls::ToggleMenuFlyoutItem bar{};
        bar.Text(res::GetString(L"MenuShowLyricsBar"));
        bar.IsChecked(m_lyricsBarShown);
        bar.Click([weak](auto&&, auto&&)
        {
            if (auto s = weak.get())
            {
                s->m_lyricsBarShown = !s->m_lyricsBarShown;
                s->UpdateLyricsBar();
            }
        });
        menu.Items().Append(bar);

        // Which other sets of words show on the row and the bar. The main words always do.
        if (m_doc.Lyrics && !m_doc.Lyrics->Streams.empty())
        {
            auto const& lyrics = *m_doc.Lyrics;

            controls::MenuFlyoutSubItem languages{};
            languages.Text(res::GetString(L"MenuShowLyricLanguages"));

            for (size_t stream = 0; stream < seq::LyricStreamCount(lyrics); ++stream)
            {
                controls::ToggleMenuFlyoutItem item{};
                item.Text(LyricStreamDisplayName(lyrics, stream));

                if (stream == 0)
                {
                    item.IsChecked(true);
                    item.IsEnabled(false);
                    languages.Items().Append(item);
                    continue;
                }

                std::wstring id{ seq::LyricStreamId(lyrics, stream) };
                item.IsChecked(std::find(m_lyricStreamsShown.begin(), m_lyricStreamsShown.end(), id) != m_lyricStreamsShown.end());
                item.Click([weak, id](auto&&, auto&&)
                {
                    try
                    {
                        if (auto s = weak.get())
                        {
                            auto& shown = s->m_lyricStreamsShown;

                            if (std::erase(shown, id) == 0)
                            {
                                shown.push_back(id);
                            }

                            s->RebuildLayout();
                            s->UpdateLyricsBar();
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to show or hide a set of lyrics.")
                });
                languages.Items().Append(item);
            }

            menu.Items().Append(languages);
        }

        add(res::GetString(L"MenuSaveLyricsAsLrc"), L"\uE74E", [weak]() { if (auto s = weak.get()) { s->OnExportLyricsClick(nullptr, nullptr); } });

        menu.Items().Append(controls::MenuFlyoutSeparator{});
        add(res::GetString(L"MenuRemoveLyrics"), L"\uE74D", [weak]()
        {
            if (auto s = weak.get())
            {
                s->ApplyLyrics(std::nullopt, std::wstring{ res::GetString(L"UndoRemoveLyrics") });
            }
        });
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::ApplyLyrics(std::optional<seq::LyricsTrack> lyrics, std::wstring const& undoName)
    {
        try
        {
            if (!lyrics && !m_doc.Lyrics)
            {
                return seq::CommandDone();
            }

            if (lyrics)
            {
                seq::NormalizeLyrics(*lyrics, seq::SequenceLimits{});
            }

            seq::ChangeList changes{};
            changes.push_back(seq::MakeLyricsChange(m_doc.Lyrics, lyrics));
            m_doc.Lyrics = std::move(lyrics);
            auto const committed = Commit(undoName, std::move(changes));
            UpdateLyricsBar();

            if (!committed)
            {
                // Commit has already put the song back and said why.
                auto refused = seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The lyrics edit was refused.");
                refused.MessageShown = true;
                return refused;
            }

            return seq::CommandDone(undoName);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the lyrics.")

        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Changing the lyrics threw.");
    }

    // ---------------------------------------------------------------- the editor

    void MainWindow::ShowLyricsEditor()
    {
        try
        {
            // The menu item, the row's menu and a double-tap on the row predate command results.
            auto const root = Content() != nullptr ? Content().XamlRoot() : nullptr;
            ShowLyricsEditor(root, ReadApplicationCommandContext(root), seq::CommandCompletion{});
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to edit the lyrics.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowLyricsEditor(xaml::XamlRoot const& root, seq::CommandContext context, seq::CommandCompletion complete) noexcept
    {
        auto const show = [](winrt::weak_ref<MainWindow> weak, xaml::XamlRoot root, seq::CommandContext context, seq::CommandCompletion complete) -> winrt::fire_and_forget
        {
            try
            {
                auto strong = weak.get();

                if (strong == nullptr || strong->m_closing)
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                if (root == nullptr || root.Content() == nullptr)
                {
                    complete(seq::CommandNotAvailable(L"ShellHostUnavailable"));
                    co_return;
                }

                // The window or floating host the command came from has closed since.
                if (!strong->IsShellCommandTargetCurrent(context, root))
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                // The words belong to the song the command was for. An edit since then doesn't
                // matter yet, because the dialog reads them now.
                if (context.Document != strong->m_document.Id())
                {
                    complete(seq::CommandStale(seq::StaleReason::DocumentChanged));
                    co_return;
                }

                auto const& doc = strong->m_doc;
                auto const& existing = doc.Lyrics;
                auto const text2 = strong->BrushFor(strong->m_palette.Text2);

                controls::StackPanel panel{};
                panel.Spacing(12);
                panel.Width(LyricsEditorWidth);

                panel.Children().Append(Caption(res::GetString(L"LyricsEditorHelp"), text2));

                // Every set of words the song has, and what each one is for.
                auto const editor = LyricStreamsEditor::Create(doc, existing ? existing->TrackId : strong->m_selectedTrackId,
                    text2, strong->BrushFor(strong->m_palette.Caution));
                panel.Children().Append(editor->Element());

                controls::RadioButtons placement{};
                placement.Header(winrt::box_value(res::GetString(L"LyricsPlacementHeader")));
                automation::AutomationProperties::SetName(placement, res::GetString(L"LyricsPlacementHeader"));

                auto const keepable = existing && !existing->Syllables.empty();

                if (keepable)
                {
                    midiapp::AppendChoice(placement.Items(), res::GetString(L"LyricsPlaceKeep"));
                }

                midiapp::AppendChoice(placement.Items(), res::GetString(L"LyricsPlaceOnNotes"));
                midiapp::AppendChoice(placement.Items(), res::GetString(L"LyricsPlaceBeats"));
                placement.SelectedIndex(0);
                panel.Children().Append(placement);

                controls::ScrollViewer scroller{};
                scroller.Content(panel);
                scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);

                controls::ContentDialog dialog{};
                dialog.XamlRoot(root);
                dialog.Title(winrt::box_value(res::GetString(L"LyricsEditorTitle")));
                dialog.Content(scroller);
                dialog.PrimaryButtonText(res::GetString(L"DialogOk"));
                dialog.CloseButtonText(res::GetString(L"DialogCancel"));
                dialog.DefaultButton(controls::ContentDialogButton::Primary);
                dialog.RequestedTheme(strong->RootGrid().ActualTheme());
                dialog.Resources().Insert(winrt::box_value(L"ContentDialogMaxWidth"), winrt::box_value(LyricsEditorWidth + 64.0));

                if (keepable)
                {
                    dialog.SecondaryButtonText(res::GetString(L"MenuRemoveLyrics"));
                }

                // Words over a limit, or two sets on one channel, keep the dialog open and say why,
                // rather than being cut short or sent on top of each other.
                auto const checkWords = dialog.PrimaryButtonClick(winrt::auto_revoke,
                    [weakEditor = std::weak_ptr<LyricStreamsEditor>{ editor }](auto&&, controls::ContentDialogButtonClickEventArgs const& args) noexcept
                {
                    try
                    {
                        if (auto const shown = weakEditor.lock(); shown != nullptr && !shown->CheckAndShow())
                        {
                            args.Cancel(true);
                        }
                    }
                    CATCH_LOG()
                });

                // A host that closes under the dialog takes the dialog with it, so the command still
                // gets its answer.
                xaml::FrameworkElement::Unloaded_revoker hostUnloaded{};

                if (auto const host = root.Content().try_as<xaml::FrameworkElement>())
                {
                    hostUnloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
                    {
                        try
                        {
                            if (auto const shown = weakDialog.get())
                            {
                                shown.Hide();
                            }
                        }
                        CATCH_LOG()
                    });
                }

                auto const target = seq::EditPreconditions{ .Document = strong->m_document.Id(), .Version = strong->m_version };

                // The window can close while the dialog is up. The dialog doesn't keep it open.
                strong = nullptr;

                auto const result = co_await dialog.ShowAsync();
                hostUnloaded.revoke();

                strong = weak.get();

                if (strong == nullptr || !strong->IsShellCommandTargetCurrent(context, root))
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                if (result == controls::ContentDialogResult::None)
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Person));
                    co_return;
                }

                // The words were read for this song at this version. StillApplies says why not.
                if (seq::CommandResult stale{}; !strong->StillApplies(L"lyrics.edit", target, &stale))
                {
                    if (stale.Status == seq::CommandStatus::Stale) { stale.MessageShown = true; }
                    complete(std::move(stale));
                    co_return;
                }

                if (result == controls::ContentDialogResult::Secondary)
                {
                    complete(strong->ApplyLyrics(std::nullopt, std::wstring{ res::GetString(L"UndoRemoveLyrics") }));
                    co_return;
                }

                if (result != controls::ContentDialogResult::Primary)
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Person));
                    co_return;
                }

                // The sequence may have changed while the dialog was open, so read it again.
                auto const& now = strong->m_doc;
                auto const choice = static_cast<seq::LyricPlacement>(placement.SelectedIndex() + (keepable ? 0 : 1));
                auto const start = seq::SnapTick(strong->m_position, seq::TicksPerQuarterNote);
                auto lyrics = editor->Result(now, choice, start);

                if (seq::LyricSyllableCount(lyrics) == 0)
                {
                    complete(strong->ApplyLyrics(std::nullopt, std::wstring{ res::GetString(L"UndoRemoveLyrics") }));
                    co_return;
                }

                // The dialog checked already. This is for words it couldn't see change.
                if (auto const problem = CheckEditedLyricStreams(now, lyrics); problem != seq::LyricStreamsProblem::None)
                {
                    strong->ShowMessage(LyricStreamsProblemText(now, lyrics, problem));
                    auto refused = seq::CommandFailed(problem == seq::LyricStreamsProblem::TooManyWords ? L"LyricsTooManyWords" : L"LyricStreamsCantApply",
                        L"The edited lyrics are over a limit or two sets of words share a channel.");
                    refused.MessageShown = true;
                    complete(std::move(refused));
                    co_return;
                }

                // Setting another set as the main words swaps their IDs. The set that was the main
                // words was showing, so it stays shown.
                if (auto const& openedMain = editor->OpenedMainId(); !openedMain.empty() && lyrics.Id != openedMain)
                {
                    auto& shown = strong->m_lyricStreamsShown;
                    std::erase(shown, lyrics.Id);

                    if (std::find(shown.begin(), shown.end(), openedMain) == shown.end())
                    {
                        shown.push_back(openedMain);
                    }
                }

                complete(strong->ApplyLyrics(std::move(lyrics), std::wstring{ res::GetString(L"UndoEditLyrics") }));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to edit the lyrics.")

            // Every other way out has answered already, so a completion still waiting here means
            // something threw.
            if (complete)
            {
                try
                {
                    auto const window = weak.get();
                    complete(window == nullptr || window->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                        seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Editing the lyrics failed."));
                }
                CATCH_LOG()
            }
        };

        try
        {
            show(get_weak(), root, std::move(context), complete);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                    seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting the lyrics editor failed."));
            }
            CATCH_LOG()
        }
    }

    // ---------------------------------------------------------------- the words as they're sung

    std::vector<size_t> MainWindow::LyricBandsShown()
    {
        if (!m_doc.Lyrics)
        {
            return { 0 };
        }

        return seq::ShownLyricStreams(*m_doc.Lyrics, m_lyricStreamsShown);
    }

    _Use_decl_annotations_
    std::vector<winrt::hstring> MainWindow::LyricBandLabels(std::vector<size_t> const& bands)
    {
        std::vector<winrt::hstring> labels{};

        if (!m_doc.Lyrics || bands.size() < 2)
        {
            return labels;
        }

        labels.reserve(bands.size());

        for (auto const band : bands)
        {
            labels.push_back(LyricStreamDisplayName(*m_doc.Lyrics, band));
        }

        return labels;
    }

    void MainWindow::UpdateLyricsBar() noexcept
    {
        try
        {
            if (!m_doc.Lyrics || !m_lyricsBarShown)
            {
                if (m_lyricsBar) { m_lyricsBar.Visibility(xaml::Visibility::Collapsed); }
                if (!m_doc.Lyrics) { m_lyricLinesVersion = UINT64_MAX; }
                return;
            }

            auto const& lyrics = *m_doc.Lyrics;
            auto const bands = LyricBandsShown();
            auto const several = bands.size() > 1;
            bool changed = m_lyricLinesVersion != m_version || m_lyricsBarParts.size() != bands.size();

            // One part for each set of words shown, made the first time it's needed.
            if (m_lyricsBarParts.size() != bands.size())
            {
                // The parts come first and the next line last.
                if (m_lyricsBarLines != nullptr)
                {
                    auto const children = m_lyricsBarLines.Children();

                    while (children.Size() > 1)
                    {
                        children.RemoveAt(0);
                    }
                }

                m_lyricsBarParts.clear();
                m_lyricsBarParts.resize(bands.size());
            }

            std::vector<seq::LyricDisplayPosition> positions(bands.size());
            bool anyLine{ false };

            for (size_t i = 0; i < bands.size(); ++i)
            {
                auto& state = m_lyricsBarParts[i];
                auto const& syllables = seq::LyricStreamSyllables(lyrics, bands[i]);
                auto const data = syllables.data();

                if (m_lyricLinesVersion != m_version || state.Data != data)
                {
                    state.Lines = seq::LyricLines(syllables);
                    state.Data = data;
                    changed = true;
                }

                positions[i] = seq::LyricDisplayAt(syllables, state.Lines, m_position);
                changed |= positions[i] != state.Showing;
                anyLine |= positions[i].Line != SIZE_MAX;
            }

            m_lyricLinesVersion = m_version;

            if (!anyLine)
            {
                if (m_lyricsBar) { m_lyricsBar.Visibility(xaml::Visibility::Collapsed); }
                return;
            }

            if (!changed && m_lyricsBar && m_lyricsBar.Visibility() == xaml::Visibility::Visible)
            {
                return;
            }

            if (m_lyricsBar == nullptr)
            {
                m_lyricsBarNext = controls::TextBlock{};
                m_lyricsBarNext.FontSize(14);
                m_lyricsBarNext.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                m_lyricsBarNext.TextWrapping(xaml::TextWrapping::NoWrap);
                m_lyricsBarNext.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                m_lyricsBarLines = controls::StackPanel{};
                m_lyricsBarLines.Spacing(2);
                m_lyricsBarLines.Margin(xaml::Thickness{ 20, 8, 20, 10 });
                m_lyricsBarLines.Children().Append(m_lyricsBarNext);

                // A Rectangle, not a Border: a Border's rounded corners come out stepped at 125%
                // and 150% scaling.
                m_lyricsBarPlate = shapes::Rectangle{};
                m_lyricsBarPlate.RadiusX(8);
                m_lyricsBarPlate.RadiusY(8);
                m_lyricsBarPlate.StrokeThickness(1);
                m_lyricsBarPlate.UseLayoutRounding(false);

                m_lyricsBar = controls::Grid{};
                m_lyricsBar.Children().Append(m_lyricsBarPlate);
                m_lyricsBar.Children().Append(m_lyricsBarLines);
                m_lyricsBar.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                m_lyricsBar.VerticalAlignment(xaml::VerticalAlignment::Bottom);
                m_lyricsBar.Margin(xaml::Thickness{ 12, 0, 24, 28 });
                m_lyricsBar.MaxWidth(LyricsBarMaximumWidth);
                m_lyricsBar.IsHitTestVisible(false);
                automation::AutomationProperties::SetName(m_lyricsBar, res::GetString(L"LyricsTrackName"));

                ScrollLaneHost().Children().Append(m_lyricsBar);
            }

            // The parts go above the next line, in the order they're shown.
            uint32_t at{ 0 };

            for (auto& part : m_lyricsBarParts)
            {
                if (part.Words != nullptr)
                {
                    at += 3;
                    continue;
                }

                part.Label = controls::TextBlock{};
                part.Label.FontSize(11);
                part.Label.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                part.Label.TextWrapping(xaml::TextWrapping::NoWrap);
                part.Label.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                part.Words = controls::TextBlock{};
                part.Words.FontSize(22);
                part.Words.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                part.Words.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                part.Words.TextWrapping(xaml::TextWrapping::NoWrap);
                part.Words.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                part.Cells = controls::StackPanel{};
                part.Cells.Orientation(controls::Orientation::Horizontal);
                part.Cells.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                m_lyricsBarLines.Children().InsertAt(at++, part.Label);
                m_lyricsBarLines.Children().InsertAt(at++, part.Words);
                m_lyricsBarLines.Children().InsertAt(at++, part.Cells);
            }

            // Colors each time, so a change of theme shows at the next line.
            m_lyricsBarPlate.Fill(BrushFor(m_palette.Light ? seq::Rgba(255, 255, 255, 0.94) : seq::Rgba(32, 32, 32, 0.94)));
            m_lyricsBarPlate.Stroke(BrushFor(m_palette.StrokeStrong));
            m_lyricsBarNext.Foreground(BrushFor(m_palette.Text3));

            for (size_t i = 0; i < bands.size(); ++i)
            {
                auto& state = m_lyricsBarParts[i];

                // Labeled only when there's more than one set, so a reader knows which is which.
                if (several)
                {
                    state.Label.Text(LyricStreamDisplayName(lyrics, bands[i]));
                    state.Label.Foreground(BrushFor(m_palette.Text3));
                    automation::AutomationProperties::SetName(state.Words, state.Label.Text());
                }

                state.Label.Visibility(several && positions[i].Line != SIZE_MAX ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

                if (positions[i].Line != SIZE_MAX) { DrawLyricsBarPart(state, seq::LyricStreamSyllables(lyrics, bands[i]), positions[i]); }
                else
                {
                    state.Words.Visibility(xaml::Visibility::Collapsed);
                    state.Cells.Visibility(xaml::Visibility::Collapsed);
                }

                state.Showing = positions[i];
            }

            // The next line only fits under one set of words.
            auto const& primary = m_lyricsBarParts[0];
            auto const index = positions[0].Line;
            m_lyricsBarNext.Text(!several && index != SIZE_MAX && index + 1 < primary.Lines.size()
                ? winrt::hstring{ seq::LyricLineText(lyrics.Syllables, primary.Lines[index + 1], INT64_MIN).second }
                : winrt::hstring{});
            m_lyricsBarNext.Visibility(m_lyricsBarNext.Text().empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
            m_lyricsBar.Visibility(xaml::Visibility::Visible);

            if (m_pinnedLaneCanvas != nullptr) { m_pinnedLaneCanvas.Invalidate(); }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the lyrics bar.")
    }

    _Use_decl_annotations_
    void MainWindow::DrawLyricsBarPart(LyricsBarPart& part, std::vector<seq::Lyric> const& syllables, seq::LyricDisplayPosition position)
    {
        auto const& line = part.Lines[position.Line];
        auto const first = syllables.begin() + static_cast<ptrdiff_t>(line.First);
        auto const hasRuby = std::any_of(first, first + static_cast<ptrdiff_t>(line.Count), [](seq::Lyric const& syllable) { return !syllable.Ruby.empty(); });

        part.Words.Visibility(hasRuby ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        part.Cells.Visibility(hasRuby ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        part.Cells.Children().Clear();
        part.Words.Inlines().Clear();

        if (hasRuby)
        {
            for (size_t i = 0; i < line.Count; ++i)
            {
                auto const& syllable = syllables[line.First + i];
                auto const brush = BrushFor(i < position.Sung ? m_palette.Accent : m_palette.Text);

                controls::TextBlock ruby{};
                ruby.FontSize(11);
                ruby.Text(winrt::hstring{ syllable.Ruby });
                ruby.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                ruby.Foreground(brush);

                controls::TextBlock text{};
                text.FontSize(22);
                text.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                text.Text(winrt::hstring{ syllable.Text });
                text.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                text.Foreground(brush);

                controls::StackPanel cell{};
                cell.Children().Append(ruby);
                cell.Children().Append(text);
                if (syllable.End != seq::LyricEnd::None && i + 1 < line.Count)
                {
                    cell.Margin(xaml::Thickness{ 0, 0, 6, 0 });
                }
                part.Cells.Children().Append(cell);
            }
        }
        else
        {
            auto const [done, rest] = seq::LyricLineText(syllables, line, m_position);

            documents::Run sungRun{};
            sungRun.Text(winrt::hstring{ done });
            sungRun.Foreground(BrushFor(m_palette.Accent));
            part.Words.Inlines().Append(sungRun);

            documents::Run restRun{};
            restRun.Text(winrt::hstring{ rest });
            restRun.Foreground(BrushFor(m_palette.Text));
            part.Words.Inlines().Append(restRun);
        }
    }

    // ---------------------------------------------------------------- LRC

    _Use_decl_annotations_
    void MainWindow::OnExportLyricsClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        InvokeApplicationCommand(L"file.exportLyrics", commandkit::Source::Menu);
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::ExportLyrics(std::wstring const& path, seq::CommandContext const& context, size_t lyricStream) noexcept
    {
        try
        {
            auto const stale = seq::CheckPreconditions(m_doc, m_document.Id(), m_version,
                { .Document = context.Document, .Version = context.DocumentVersion });
            if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }

            if (m_doc.Lyrics && lyricStream >= seq::LyricStreamCount(*m_doc.Lyrics))
            {
                lyricStream = 0;
            }

            if (!m_doc.Lyrics || seq::LyricStreamSyllables(*m_doc.Lyrics, lyricStream).empty())
            {
                ShowMessage(res::GetString(L"LyricsNothingToExport"));
                return seq::CommandNotAvailable(L"LyricsNothingToExport");
            }

            // An LRC file holds one set of words.
            auto const lrc = seq::LyricsToLrc(seq::LyricsWithOnlyStream(*m_doc.Lyrics, lyricStream), m_doc.Tempo, m_doc.Name);

            if (!midiapp::WriteFileBytes(path, lrc.data(), lrc.size()).Succeeded())
            {
                ShowMessage(res::FormatString(L"ExportFailedFormat", FileStem(path)));
                return seq::CommandFailed(L"CommandFailedExport", L"Writing the lyrics file failed.");
            }

            std::wstring message{ res::FormatString(L"ExportedFormat", FileStem(path)) };

            if (auto const leftOut = LyricStreamsLeftOutText(lyricStream); !leftOut.empty())
            {
                message += L' ';
                message += leftOut;
            }

            ShowMessage(winrt::hstring{ message });
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to export the lyrics.")
        return seq::CommandFailed(L"CommandFailedExport", L"Exporting the lyrics threw.");
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::LyricStreamsLeftOutText(size_t lyricStream) const
    {
        if (!m_doc.Lyrics || m_doc.Lyrics->Streams.empty() || lyricStream >= seq::LyricStreamCount(*m_doc.Lyrics))
        {
            return {};
        }

        return res::FormatString(L"ExportLyricStreamsLeftOutFormat",
            LyricStreamDisplayName(*m_doc.Lyrics, lyricStream), LyricStreamNamesExcept(*m_doc.Lyrics, lyricStream));
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ExportWithLyricChoiceAsync(seq::ApplicationCommandRequest request, seq::CommandCompletion complete)
    {
        auto const weak = get_weak();

        try
        {
            using Operation = seq::ApplicationCommand;
            auto strong = weak.get();

            if (strong == nullptr || strong->m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            xaml::XamlRoot root{ nullptr };

            if (auto const content = strong->Content())
            {
                root = content.XamlRoot();
            }

            if (root == nullptr || !strong->m_doc.Lyrics || request.Context.Document != strong->m_document.Id())
            {
                complete(root == nullptr ? seq::CommandNotAvailable(L"ShellHostUnavailable") : seq::CommandStale(seq::StaleReason::DocumentChanged));
                co_return;
            }

            auto const& lyrics = *strong->m_doc.Lyrics;
            bool const score = request.Operation == Operation::ExportMusicXml;

            controls::StackPanel panel{};
            panel.Spacing(12);
            panel.MaxWidth(LyricChoiceWidth);

            controls::TextBlock intro{};
            intro.Text(res::GetString(score ? L"ExportLyricStreamsScoreIntro" : L"ExportLyricStreamIntro"));
            intro.TextWrapping(xaml::TextWrapping::Wrap);
            panel.Children().Append(intro);

            // A score can hold every set of words. A Standard MIDI File or LRC file holds one.
            controls::RadioButtons scoreChoice{ nullptr };
            controls::ComboBox streamChoice{ nullptr };

            if (score)
            {
                scoreChoice = controls::RadioButtons{};
                scoreChoice.Header(winrt::box_value(res::GetString(L"ExportLyricStreamsScoreHeader")));
                automation::AutomationProperties::SetName(scoreChoice, res::GetString(L"ExportLyricStreamsScoreHeader"));
                midiapp::AppendChoice(scoreChoice.Items(), res::GetString(L"ExportLyricStreamsMainOnly"));
                midiapp::AppendChoice(scoreChoice.Items(), res::GetString(L"ExportLyricStreamsAll"));
                scoreChoice.SelectedIndex(0);
                panel.Children().Append(scoreChoice);
            }
            else
            {
                streamChoice = controls::ComboBox{};
                streamChoice.Header(winrt::box_value(res::GetString(L"ExportLyricStreamHeader")));
                automation::AutomationProperties::SetName(streamChoice, res::GetString(L"ExportLyricStreamHeader"));
                streamChoice.MinWidth(LyricChoiceWidth / 2);

                for (size_t stream = 0; stream < seq::LyricStreamCount(lyrics); ++stream)
                {
                    midiapp::AppendChoice(streamChoice.Items(), LyricStreamDisplayName(lyrics, stream), static_cast<int32_t>(stream));
                }

                streamChoice.SelectedIndex(0);
                panel.Children().Append(streamChoice);
            }

            controls::ContentDialog dialog{};
            dialog.XamlRoot(root);
            dialog.Title(winrt::box_value(res::GetString(L"ExportLyricStreamsTitle")));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"ExportLyricStreamsContinue"));
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);
            dialog.RequestedTheme(strong->RootGrid().ActualTheme());

            // The window can close while the dialog is up. The dialog doesn't keep it open.
            strong = nullptr;

            auto const result = co_await dialog.ShowAsync();

            strong = weak.get();

            if (strong == nullptr || strong->m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            if (result != controls::ContentDialogResult::Primary)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Person));
                co_return;
            }

            size_t stream{ 0 };
            bool allStreams{ false };

            if (score)
            {
                allStreams = scoreChoice.SelectedIndex() == 1;
            }
            else
            {
                stream = static_cast<size_t>((std::max)(midiapp::SelectedChoiceValue(streamChoice, 0), 0));
            }

            auto const name = SafeFileName(strong->m_doc.Name.empty() ? std::wstring{ res::GetString(L"UntitledSequence") } : strong->m_doc.Name);
            std::wstring path{};

            switch (request.Operation)
            {
            case Operation::ExportStandardMidiFile:
                path = strong->ShowFileDialog(true, name + L".mid", { { std::wstring{ res::GetString(L"FileTypeStandardMidiFile") }, L"*.mid" } });
                break;
            case Operation::ExportMusicXml:
                path = strong->ShowFileDialog(true, name + L".musicxml", { { std::wstring{ res::GetString(L"FileTypeMusicXml") }, L"*.musicxml" } });
                break;
            default:
                path = strong->ShowFileDialog(true, name + L".lrc", { { std::wstring{ res::GetString(L"FileTypeLyrics") }, L"*.lrc" } });
                break;
            }

            if (path.empty())
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Person));
                co_return;
            }

            if (strong->m_closing || request.Context.Document != strong->m_document.Id())
            {
                complete(strong->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                    seq::CommandStale(seq::StaleReason::DocumentChanged));
                co_return;
            }

            // Each export checks the song is still the version the command was for.
            switch (request.Operation)
            {
            case Operation::ExportStandardMidiFile: complete(strong->ExportStandardMidiFile(path, request.Context, stream)); break;
            case Operation::ExportMusicXml: strong->ExportMusicXmlAsync(std::move(path), request.Context, complete, allStreams); break;
            default: complete(strong->ExportLyrics(path, request.Context, stream)); break;
            }

            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to choose which lyrics to export.")

        try
        {
            auto const window = weak.get();
            complete(window == nullptr || window->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Choosing which lyrics to export failed."));
        }
        CATCH_LOG()
    }
}
