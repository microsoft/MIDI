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
#include "StringResources.h"

namespace res = ::midisequencer::resources;
namespace documents = ::winrt::Microsoft::UI::Xaml::Documents;

namespace winrt::midisequencer::implementation
{
    using namespace documentfiles;

    namespace
    {
        constexpr double LyricsEditorWidth = 560.0;
        constexpr double LyricsEditorTextHeight = 210.0;
        constexpr double LyricsBarMaximumWidth = 960.0;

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

        auto const count = lyrics ? lyrics->Syllables.size() + (lyrics->Translation ? lyrics->Translation->Syllables.size() : 0) : 0;
        auto summary = res::FormatString(count == 1 ? L"LyricsSyllableCountOneFormat" : L"LyricsSyllableCountFormat", count);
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

                auto const wordBox = [](wchar_t const* header, std::vector<seq::Lyric> const* part)
                {
                    controls::TextBox box{};
                    box.AcceptsReturn(true);
                    box.TextWrapping(xaml::TextWrapping::Wrap);
                    box.Height(LyricsEditorTextHeight);
                    box.FontSize(15);
                    box.Header(winrt::box_value(res::GetString(header)));
                    box.PlaceholderText(res::GetString(L"LyricsWordsPlaceholder"));
                    if (part != nullptr) { box.Text(winrt::hstring{ seq::LyricsToText(*part) }); }
                    controls::ScrollViewer::SetVerticalScrollBarVisibility(box, controls::ScrollBarVisibility::Auto);
                    automation::AutomationProperties::SetName(box, res::GetString(header));
                    return box;
                };
                auto const words = wordBox(L"LyricsWordsHeader", existing ? &existing->Syllables : nullptr);
                auto const originalWords = words.Text();
                panel.Children().Append(words);

                // Who sings them: any track that plays notes.
                controls::Grid row{};
                row.ColumnSpacing(12);

                for (auto const width : { xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLength{ 160, xaml::GridUnitType::Pixel } })
                {
                    controls::ColumnDefinition column{};
                    column.Width(width);
                    row.ColumnDefinitions().Append(column);
                }

                controls::ComboBox singer{};
                singer.Header(winrt::box_value(res::GetString(L"LyricsSingerHeader")));
                singer.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                automation::AutomationProperties::SetName(singer, res::GetString(L"LyricsSingerHeader"));
                midiapp::AppendChoice(singer.Items(), res::GetString(L"LyricsSingerNone"));

                std::vector<std::wstring> singerIds{ std::wstring{} };
                auto const wanted = existing ? existing->TrackId : strong->m_selectedTrackId;
                int32_t selected{ 0 };

                seq::ForEachTrack(doc, [&](seq::Track const& track, size_t)
                {
                    if (!track.IsFolder)
                    {
                        if (track.Id == wanted)
                        {
                            selected = static_cast<int32_t>(singerIds.size());
                        }

                        singerIds.push_back(track.Id);
                        midiapp::AppendChoice(singer.Items(), winrt::hstring{ track.Name });
                    }

                    return true;
                });

                singer.SelectedIndex(selected);
                controls::Grid::SetColumn(singer, 0);
                row.Children().Append(singer);

                auto const languageBox = [](wchar_t const* header, std::wstring_view tag)
                {
                    controls::TextBox box{};
                    box.Header(winrt::box_value(res::GetString(header)));
                    box.PlaceholderText(res::GetString(L"LyricsLanguagePlaceholder"));
                    box.MaxLength(35);
                    box.Text(winrt::hstring{ tag });
                    automation::AutomationProperties::SetName(box, res::GetString(header));
                    return box;
                };
                auto const language = languageBox(L"LyricsLanguageHeader", existing ? std::wstring_view{ existing->Language } : std::wstring_view{});
                controls::Grid::SetColumn(language, 1);
                row.Children().Append(language);

                panel.Children().Append(row);

                auto const second = existing && existing->Translation ? &*existing->Translation : nullptr;
                auto const secondWords = wordBox(L"LyricsTranslationWords", second ? &second->Syllables : nullptr);
                auto const originalSecondWords = secondWords.Text();
                auto const secondLanguage = languageBox(L"LyricsTranslationLanguage", second ? std::wstring_view{ second->Language } : std::wstring_view{});
                controls::StackPanel secondPanel{};
                secondPanel.Spacing(8);
                secondPanel.Children().Append(Caption(res::GetString(L"LyricsTranslationHelp"), text2));
                secondPanel.Children().Append(secondWords);
                secondPanel.Children().Append(secondLanguage);

                controls::Expander translation{};
                translation.Header(winrt::box_value(res::GetString(L"LyricsTranslationHeader")));
                translation.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                translation.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
                translation.Content(secondPanel);
                translation.IsExpanded(second != nullptr);
                panel.Children().Append(translation);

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
                auto const singerIndex = singer.SelectedIndex();
                auto const trackId = singerIndex > 0 && static_cast<size_t>(singerIndex) < singerIds.size() ? singerIds[static_cast<size_t>(singerIndex)] : std::wstring{};
                auto const choice = static_cast<seq::LyricPlacement>(placement.SelectedIndex() + (keepable ? 0 : 1));
                auto const start = seq::SnapTick(strong->m_position, seq::TicksPerQuarterNote);
                auto const editWords = [&](controls::TextBox const& box, winrt::hstring const& original, std::vector<seq::Lyric> const& before)
                {
                    auto const text = box.Text();
                    std::optional<std::wstring_view> edited{};
                    if (text != original) { edited = std::wstring_view{ text }; }
                    return seq::EditedLyricWords(edited, before, now, trackId, choice, start);
                };

                auto lyrics = now.Lyrics.value_or(seq::LyricsTrack{});
                lyrics.Language = std::wstring{ language.Text() };
                lyrics.TrackId = trackId;
                lyrics.Syllables = editWords(words, originalWords, lyrics.Syllables);
                auto& translated = lyrics.Translation ? *lyrics.Translation : lyrics.Translation.emplace();
                translated.Language = std::wstring{ secondLanguage.Text() };
                translated.Syllables = editWords(secondWords, originalSecondWords, translated.Syllables);

                if (translated.Syllables.empty()) { lyrics.Translation.reset(); }
                if (!lyrics.Translation && lyrics.Syllables.empty())
                {
                    complete(strong->ApplyLyrics(std::nullopt, std::wstring{ res::GetString(L"UndoRemoveLyrics") }));
                    co_return;
                }
                if (lyrics.Translation && lyrics.Syllables.size() + lyrics.Translation->Syllables.size() > seq::SequenceLimits{}.MaximumLyrics)
                {
                    strong->ShowMessage(res::GetString(L"LyricsTooManyWords"));
                    auto refused = seq::CommandFailed(L"LyricsTooManyWords", L"The two languages exceed the song's lyric limit.");
                    refused.MessageShown = true;
                    complete(std::move(refused));
                    co_return;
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
            std::array<std::vector<seq::Lyric> const*, 2> const parts{
                &lyrics.Syllables, lyrics.Translation ? &lyrics.Translation->Syllables : nullptr };
            std::array<seq::LyricDisplayPosition, 2> positions{};
            bool changed = m_lyricLinesVersion != m_version;
            for (size_t i = 0; i < parts.size(); ++i)
            {
                auto& state = m_lyricsBarParts[i];
                auto const data = parts[i] ? parts[i]->data() : nullptr;
                if (m_lyricLinesVersion != m_version || state.Data != data)
                {
                    if (parts[i]) { state.Lines = seq::LyricLines(*parts[i]); }
                    else { state.Lines.clear(); }
                    state.Data = data;
                    changed = true;
                }
                if (parts[i]) { positions[i] = seq::LyricDisplayAt(*parts[i], state.Lines, m_position); }
                changed |= positions[i] != state.Showing;
            }
            m_lyricLinesVersion = m_version;

            if (positions[0].Line == SIZE_MAX && positions[1].Line == SIZE_MAX)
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

                controls::StackPanel lines{};
                lines.Spacing(2);
                lines.Margin(xaml::Thickness{ 20, 8, 20, 10 });
                for (auto& part : m_lyricsBarParts)
                {
                    part.Words = controls::TextBlock{};
                    part.Words.FontSize(22);
                    part.Words.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                    part.Words.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                    part.Words.TextWrapping(xaml::TextWrapping::NoWrap);
                    part.Words.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    part.Cells = controls::StackPanel{};
                    part.Cells.Orientation(controls::Orientation::Horizontal);
                    part.Cells.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    lines.Children().Append(part.Words);
                    lines.Children().Append(part.Cells);
                }
                lines.Children().Append(m_lyricsBarNext);

                // A Rectangle, not a Border: a Border's rounded corners come out stepped at 125%
                // and 150% scaling.
                m_lyricsBarPlate = shapes::Rectangle{};
                m_lyricsBarPlate.RadiusX(8);
                m_lyricsBarPlate.RadiusY(8);
                m_lyricsBarPlate.StrokeThickness(1);
                m_lyricsBarPlate.UseLayoutRounding(false);

                m_lyricsBar = controls::Grid{};
                m_lyricsBar.Children().Append(m_lyricsBarPlate);
                m_lyricsBar.Children().Append(lines);
                m_lyricsBar.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                m_lyricsBar.VerticalAlignment(xaml::VerticalAlignment::Bottom);
                m_lyricsBar.Margin(xaml::Thickness{ 12, 0, 24, 28 });
                m_lyricsBar.MaxWidth(LyricsBarMaximumWidth);
                m_lyricsBar.IsHitTestVisible(false);
                automation::AutomationProperties::SetName(m_lyricsBar, res::GetString(L"LyricsTrackName"));

                ScrollLaneHost().Children().Append(m_lyricsBar);
            }

            // Colors each time, so a change of theme shows at the next line.
            m_lyricsBarPlate.Fill(BrushFor(m_palette.Light ? seq::Rgba(255, 255, 255, 0.94) : seq::Rgba(32, 32, 32, 0.94)));
            m_lyricsBarPlate.Stroke(BrushFor(m_palette.StrokeStrong));
            m_lyricsBarNext.Foreground(BrushFor(m_palette.Text3));

            for (size_t i = 0; i < parts.size(); ++i)
            {
                auto& state = m_lyricsBarParts[i];
                if (positions[i].Line != SIZE_MAX) { DrawLyricsBarPart(state, *parts[i], positions[i]); }
                else
                {
                    state.Words.Visibility(xaml::Visibility::Collapsed);
                    state.Cells.Visibility(xaml::Visibility::Collapsed);
                }
                state.Showing = positions[i];
            }

            auto const& primary = m_lyricsBarParts[0];
            auto const index = positions[0].Line;
            m_lyricsBarNext.Text(!lyrics.Translation && index != SIZE_MAX && index + 1 < primary.Lines.size()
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
    seq::CommandResult MainWindow::ExportLyrics(std::wstring const& path, seq::CommandContext const& context) noexcept
    {
        try
        {
            auto const stale = seq::CheckPreconditions(m_doc, m_document.Id(), m_version,
                { .Document = context.Document, .Version = context.DocumentVersion });
            if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }
            if (!m_doc.Lyrics || m_doc.Lyrics->Syllables.empty())
            {
                ShowMessage(res::GetString(L"LyricsNothingToExport"));
                return seq::CommandNotAvailable(L"LyricsNothingToExport");
            }

            auto const lrc = seq::LyricsToLrc(*m_doc.Lyrics, m_doc.Tempo, m_doc.Name);

            if (!midiapp::WriteFileBytes(path, lrc.data(), lrc.size()).Succeeded())
            {
                ShowMessage(res::FormatString(L"ExportFailedFormat", FileStem(path)));
                return seq::CommandFailed(L"CommandFailedExport", L"Writing the lyrics file failed.");
            }

            ShowMessage(res::FormatString(L"ExportedFormat", FileStem(path)));
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to export the lyrics.")
        return seq::CommandFailed(L"CommandFailedExport", L"Exporting the lyrics threw.");
    }
}
