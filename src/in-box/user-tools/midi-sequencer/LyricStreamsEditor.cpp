// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "LyricStreamsEditor.h"

#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double WordsHeight = 210.0;
        constexpr double RenameWidth = 280.0;
        constexpr double RemoveTextWidth = 280.0;
        constexpr int32_t LanguageMaximumLength = 35;
        constexpr int32_t DontSend = -1;
        constexpr int32_t ChannelCount = 16;

        std::wstring& NameOf(_Inout_ seq::LyricsTrack& lyrics, _In_ size_t stream) noexcept
        {
            return stream == 0 || stream > lyrics.Streams.size() ? lyrics.Name : lyrics.Streams[stream - 1].Name;
        }

        std::wstring& LanguageOf(_Inout_ seq::LyricsTrack& lyrics, _In_ size_t stream) noexcept
        {
            return stream == 0 || stream > lyrics.Streams.size() ? lyrics.Language : lyrics.Streams[stream - 1].Language;
        }

        std::wstring& RubyLanguageOf(_Inout_ seq::LyricsTrack& lyrics, _In_ size_t stream) noexcept
        {
            return stream == 0 || stream > lyrics.Streams.size() ? lyrics.RubyLanguage : lyrics.Streams[stream - 1].RubyLanguage;
        }

        std::wstring& TrackIdOf(_Inout_ seq::LyricsTrack& lyrics, _In_ size_t stream) noexcept
        {
            return stream == 0 || stream > lyrics.Streams.size() ? lyrics.TrackId : lyrics.Streams[stream - 1].TrackId;
        }

        std::optional<uint8_t>& ChannelOf(_Inout_ seq::LyricsTrack& lyrics, _In_ size_t stream) noexcept
        {
            return stream == 0 || stream > lyrics.Streams.size() ? lyrics.Channel : lyrics.Streams[stream - 1].Channel;
        }

        controls::TextBox LanguageBox(_In_ wchar_t const* header)
        {
            controls::TextBox box{};
            box.Header(winrt::box_value(res::GetString(header)));
            box.PlaceholderText(res::GetString(L"LyricsLanguagePlaceholder"));
            box.MaxLength(LanguageMaximumLength);
            automation::AutomationProperties::SetName(box, res::GetString(header));
            return box;
        }

        controls::Button TextButton(_In_ wchar_t const* key)
        {
            controls::Button button{};
            button.Content(winrt::box_value(res::GetString(key)));
            automation::AutomationProperties::SetName(button, res::GetString(key));
            return button;
        }

        winrt::hstring ClashText(_In_ seq::LyricsTrack const& lyrics, _In_ seq::LyricChannelClash const& clash)
        {
            return res::FormatString(L"LyricStreamsChannelClashFormat",
                LyricStreamDisplayName(lyrics, clash.First),
                LyricStreamDisplayName(lyrics, clash.Second),
                static_cast<int32_t>(clash.Channel) + 1);
        }

        // As the words would be applied: empty sets dropped, and the next set made the main words
        // when the main words are empty.
        seq::LyricsTrack AsApplied(_In_ seq::LyricsTrack lyrics)
        {
            seq::NormalizeLyrics(lyrics, seq::SequenceLimits{});
            return lyrics;
        }
    }

    _Use_decl_annotations_
    winrt::hstring LyricStreamDisplayName(seq::LyricsTrack const& lyrics, size_t stream)
    {
        if (auto const& name = seq::LyricStreamName(lyrics, stream); !name.empty())
        {
            return winrt::hstring{ name };
        }

        if (auto const& language = seq::LyricStreamLanguage(lyrics, stream); !language.empty())
        {
            return winrt::hstring{ language };
        }

        return stream == 0 ? res::GetString(L"LyricStreamMain") : res::FormatString(L"LyricStreamNumberFormat", stream + 1);
    }

    _Use_decl_annotations_
    winrt::hstring LyricStreamNamesExcept(seq::LyricsTrack const& lyrics, size_t kept)
    {
        std::wstring names{};
        auto const separator = res::GetString(L"ListSeparator");

        for (size_t stream = 0; stream < seq::LyricStreamCount(lyrics); ++stream)
        {
            if (stream == kept)
            {
                continue;
            }

            if (!names.empty())
            {
                names += separator;
            }

            names += LyricStreamDisplayName(lyrics, stream);
        }

        return winrt::hstring{ names };
    }

    _Use_decl_annotations_
    seq::LyricStreamsProblem CheckEditedLyricStreams(seq::Sequence const& song, seq::LyricsTrack const& lyrics)
    {
        seq::SequenceLimits const limits{};
        auto const problem = seq::CheckLyricStreams(song, lyrics, limits);

        // Anything before a clash is checked on the words as typed, since applying them would cut
        // it short. Nothing is cut once those pass, so the clash is checked on what's applied.
        if (problem != seq::LyricStreamsProblem::None && problem != seq::LyricStreamsProblem::ChannelClash)
        {
            return problem;
        }

        return seq::CheckLyricStreams(song, AsApplied(lyrics), limits);
    }

    _Use_decl_annotations_
    winrt::hstring LyricStreamsProblemText(seq::Sequence const& song, seq::LyricsTrack const& lyrics, seq::LyricStreamsProblem problem)
    {
        using Problem = seq::LyricStreamsProblem;

        switch (problem)
        {
        case Problem::TooManyStreams:
            return res::FormatString(L"LyricStreamsTooManyFormat", seq::MaximumLyricStreams);
        case Problem::TooManyWords:
            return res::GetString(L"LyricsTooManyWords");
        case Problem::TextTooLong:
            return res::FormatString(L"LyricStreamsTextTooLongFormat", seq::SequenceLimits{}.MaximumTextLength);
        case Problem::BadChannel:
            return res::GetString(L"LyricStreamsBadChannel");
        case Problem::ChannelClash:
        {
            auto const applied = AsApplied(lyrics);

            if (auto const clash = seq::FindLyricChannelClash(song, applied))
            {
                return ClashText(applied, *clash);
            }

            if (auto const clash = seq::FindLyricChannelClash(song, lyrics))
            {
                return ClashText(lyrics, *clash);
            }

            return {};
        }
        default:
            return {};
        }
    }

    // ---------------------------------------------------------------- the editor

    _Use_decl_annotations_
    std::shared_ptr<LyricStreamsEditor> LyricStreamsEditor::Create(
        seq::Sequence const& song,
        std::wstring const& newSinger,
        media::Brush const& captionBrush,
        media::Brush const& problemBrush)
    {
        std::shared_ptr<LyricStreamsEditor> editor{ new LyricStreamsEditor() };

        // Only what naming singers and finding clashes needs. The clips stay with the song.
        editor->m_song.Tracks = song.Tracks;
        editor->m_song.Lyrics = song.Lyrics;

        if (song.Lyrics)
        {
            editor->m_working = *song.Lyrics;
        }
        else if (auto const* track = seq::FindTrack(song, newSinger); track != nullptr && !track->IsFolder)
        {
            editor->m_working.TrackId = newSinger;
        }

        // Every set has its ID from the start, so swapping the main words can be followed.
        seq::EnsureLyricStreamIds(editor->m_working);
        editor->m_openedMainId = editor->m_working.Id;

        for (size_t stream = 0; stream < seq::LyricStreamCount(editor->m_working); ++stream)
        {
            winrt::hstring const text{ seq::LyricsToText(seq::LyricStreamSyllables(editor->m_working, stream)) };
            editor->m_texts.push_back(Words{ text, text });
        }

        editor->Build(captionBrush, problemBrush);
        editor->FillPicker();
        editor->Load(0);
        return editor;
    }

    xaml::UIElement LyricStreamsEditor::Element() const noexcept
    {
        return m_root;
    }

    std::wstring const& LyricStreamsEditor::OpenedMainId() const noexcept
    {
        return m_openedMainId;
    }

    _Use_decl_annotations_
    void LyricStreamsEditor::Build(media::Brush const& captionBrush, media::Brush const& problemBrush)
    {
        std::weak_ptr<LyricStreamsEditor> weak = weak_from_this();

        // Every handler runs only while the editor is still here, and none lets an exception out
        // into XAML.
        auto const handler = [weak](auto action)
        {
            return [weak, action](auto&&, auto&&)
            {
                try
                {
                    if (auto const self = weak.lock())
                    {
                        action(*self);
                    }
                }
                CATCH_LOG()
            };
        };

        m_root = controls::StackPanel{};
        m_root.Spacing(12);

        m_picker = controls::ComboBox{};
        m_picker.Header(winrt::box_value(res::GetString(L"LyricStreamPickerHeader")));
        m_picker.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        automation::AutomationProperties::SetName(m_picker, res::GetString(L"LyricStreamPickerHeader"));
        m_picker.SelectionChanged(handler([](LyricStreamsEditor& self)
        {
            auto const index = self.m_picker.SelectedIndex();

            if (!self.m_loading && index >= 0)
            {
                self.Load(static_cast<size_t>(index));
            }
        }));
        m_root.Children().Append(m_picker);

        winrt::midisequencer::WrapPanel buttons{};

        m_add = TextButton(L"LyricStreamAdd");
        m_add.Click(handler([](LyricStreamsEditor& self) { self.AddStream(); }));
        buttons.Children().Append(m_add);

        m_duplicate = TextButton(L"LyricStreamDuplicate");
        m_duplicate.Click(handler([](LyricStreamsEditor& self) { self.DuplicateStream(); }));
        buttons.Children().Append(m_duplicate);

        // Rename: a name of its own, shown instead of the language.
        m_renameBox = controls::TextBox{};
        m_renameBox.Header(winrt::box_value(res::GetString(L"LyricStreamNameHeader")));
        m_renameBox.PlaceholderText(res::GetString(L"LyricStreamNamePlaceholder"));
        m_renameBox.MaxLength(static_cast<int32_t>(seq::MaximumLyricStreamNameLength));
        m_renameBox.Width(RenameWidth);
        automation::AutomationProperties::SetName(m_renameBox, res::GetString(L"LyricStreamNameHeader"));

        auto const confirmRename = TextButton(L"LyricStreamRenameConfirm");
        auto const rename = [](LyricStreamsEditor& self)
        {
            self.Rename(self.m_renameBox.Text());
            self.m_renameFlyout.Hide();
        };
        confirmRename.Click(handler(rename));

        m_renameBox.KeyDown([weak, rename](auto&&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                if (args.Key() != winrt::Windows::System::VirtualKey::Enter)
                {
                    return;
                }

                args.Handled(true);

                if (auto const self = weak.lock())
                {
                    rename(*self);
                }
            }
            CATCH_LOG()
        });

        controls::StackPanel renamePanel{};
        renamePanel.Spacing(8);
        renamePanel.Children().Append(m_renameBox);
        renamePanel.Children().Append(confirmRename);

        m_renameFlyout = controls::Flyout{};
        m_renameFlyout.Content(renamePanel);
        m_renameFlyout.Opening(handler([](LyricStreamsEditor& self)
        {
            self.m_renameBox.Text(winrt::hstring{ seq::LyricStreamName(self.m_working, self.m_current) });
            self.m_renameBox.SelectAll();
        }));

        m_rename = TextButton(L"LyricStreamRename");
        m_rename.Flyout(m_renameFlyout);
        buttons.Children().Append(m_rename);

        // Remove: asks first when there are words to lose.
        m_removeText = controls::TextBlock{};
        m_removeText.TextWrapping(xaml::TextWrapping::Wrap);
        m_removeText.MaxWidth(RemoveTextWidth);

        auto const confirmRemove = TextButton(L"LyricStreamRemoveConfirm");
        confirmRemove.Click(handler([](LyricStreamsEditor& self)
        {
            self.m_removeFlyout.Hide();
            self.RemoveStream();
        }));

        controls::StackPanel removePanel{};
        removePanel.Spacing(8);
        removePanel.Children().Append(m_removeText);
        removePanel.Children().Append(confirmRemove);

        m_removeFlyout = controls::Flyout{};
        m_removeFlyout.Content(removePanel);

        m_remove = TextButton(L"LyricStreamRemove");
        m_remove.Click(handler([](LyricStreamsEditor& self)
        {
            if (!self.HasWords(self.m_current))
            {
                self.RemoveStream();
                return;
            }

            self.m_removeText.Text(res::FormatString(L"LyricStreamRemoveConfirmFormat", LyricStreamDisplayName(self.m_working, self.m_current)));
            self.m_removeFlyout.ShowAt(self.m_remove);
        }));
        buttons.Children().Append(m_remove);

        m_makeMain = TextButton(L"LyricStreamMakeMain");
        m_makeMain.Click(handler([](LyricStreamsEditor& self) { self.MakeMain(); }));
        buttons.Children().Append(m_makeMain);

        m_root.Children().Append(buttons);

        controls::TextBlock help{};
        help.Text(res::GetString(L"LyricStreamsHelp"));
        help.TextWrapping(xaml::TextWrapping::Wrap);
        help.Foreground(captionBrush);
        m_root.Children().Append(help);

        m_words = controls::TextBox{};
        m_words.AcceptsReturn(true);
        m_words.TextWrapping(xaml::TextWrapping::Wrap);
        m_words.Height(WordsHeight);
        m_words.FontSize(15);
        m_words.Header(winrt::box_value(res::GetString(L"LyricsWordsHeader")));
        m_words.PlaceholderText(res::GetString(L"LyricsWordsPlaceholder"));
        controls::ScrollViewer::SetVerticalScrollBarVisibility(m_words, controls::ScrollBarVisibility::Auto);
        automation::AutomationProperties::SetName(m_words, res::GetString(L"LyricsWordsHeader"));
        m_words.TextChanged(handler([](LyricStreamsEditor& self)
        {
            if (!self.m_loading && self.m_current < self.m_texts.size())
            {
                self.m_texts[self.m_current].Current = self.m_words.Text();
                self.ShowClash();
            }
        }));
        m_root.Children().Append(m_words);

        controls::Grid fields{};
        fields.ColumnSpacing(12);
        fields.RowSpacing(8);

        for (auto const width : { xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLength{ 160, xaml::GridUnitType::Pixel } })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            fields.ColumnDefinitions().Append(column);
        }

        for (int i = 0; i < 2; ++i)
        {
            controls::RowDefinition row{};
            row.Height(xaml::GridLength{ 0, xaml::GridUnitType::Auto });
            fields.RowDefinitions().Append(row);
        }

        auto const place = [&fields](xaml::FrameworkElement const& element, int32_t row, int32_t column)
        {
            controls::Grid::SetRow(element, row);
            controls::Grid::SetColumn(element, column);
            fields.Children().Append(element);
        };

        m_singer = controls::ComboBox{};
        m_singer.Header(winrt::box_value(res::GetString(L"LyricsSingerHeader")));
        m_singer.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        automation::AutomationProperties::SetName(m_singer, res::GetString(L"LyricsSingerHeader"));
        m_singer.SelectionChanged(handler([](LyricStreamsEditor& self)
        {
            auto const index = self.m_singer.SelectedIndex();

            if (self.m_loading || index < 0)
            {
                return;
            }

            TrackIdOf(self.m_working, self.m_current) = static_cast<size_t>(index) < self.m_singerIds.size() ? self.m_singerIds[static_cast<size_t>(index)] : std::wstring{};
            self.ShowClash();
        }));
        place(m_singer, 0, 0);

        m_language = LanguageBox(L"LyricsLanguageHeader");
        m_language.TextChanged(handler([](LyricStreamsEditor& self)
        {
            if (!self.m_loading)
            {
                LanguageOf(self.m_working, self.m_current) = std::wstring{ self.m_language.Text() };
                self.FillPicker();
            }
        }));
        place(m_language, 0, 1);

        m_channel = controls::ComboBox{};
        m_channel.Header(winrt::box_value(res::GetString(L"LyricStreamChannelHeader")));
        m_channel.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        automation::AutomationProperties::SetName(m_channel, res::GetString(L"LyricStreamChannelHeader"));
        m_channel.SelectionChanged(handler([](LyricStreamsEditor& self)
        {
            if (self.m_loading || self.m_channel.SelectedIndex() < 0)
            {
                return;
            }

            auto const value = midiapp::SelectedChoiceValue(self.m_channel, DontSend);
            auto& channel = ChannelOf(self.m_working, self.m_current);

            // The main words' first channel is the one they send on when nothing is set.
            if (value < 0 || value >= ChannelCount || (self.m_current == 0 && value == 0))
            {
                channel.reset();
            }
            else
            {
                channel = static_cast<uint8_t>(value);
            }

            self.ShowClash();
        }));
        place(m_channel, 1, 0);

        m_ruby = LanguageBox(L"LyricStreamRubyLanguageHeader");
        m_ruby.TextChanged(handler([](LyricStreamsEditor& self)
        {
            if (!self.m_loading)
            {
                RubyLanguageOf(self.m_working, self.m_current) = std::wstring{ self.m_ruby.Text() };
            }
        }));
        place(m_ruby, 1, 1);

        m_root.Children().Append(fields);

        m_problem = controls::TextBlock{};
        m_problem.TextWrapping(xaml::TextWrapping::Wrap);
        m_problem.Foreground(problemBrush);
        m_problem.Visibility(xaml::Visibility::Collapsed);
        midiapp::MakeLiveStatusRegion(m_problem, true);
        m_root.Children().Append(m_problem);
    }

    void LyricStreamsEditor::FillPicker()
    {
        auto const wasLoading = std::exchange(m_loading, true);
        auto restore = wil::scope_exit([this, wasLoading]() noexcept { m_loading = wasLoading; });

        auto const items = m_picker.Items();
        items.Clear();

        for (size_t stream = 0; stream < seq::LyricStreamCount(m_working); ++stream)
        {
            if (stream > 0)
            {
                midiapp::AppendChoice(items, LyricStreamDisplayName(m_working, stream));
            }
            else if (seq::LyricStreamName(m_working, 0).empty() && seq::LyricStreamLanguage(m_working, 0).empty())
            {
                midiapp::AppendChoice(items, res::GetString(L"LyricStreamMain"));
            }
            else
            {
                midiapp::AppendChoice(items, res::FormatString(L"LyricStreamMainFormat", LyricStreamDisplayName(m_working, 0)));
            }
        }

        m_picker.SelectedIndex(static_cast<int32_t>(m_current));
    }

    void LyricStreamsEditor::FillSingers()
    {
        auto const items = m_singer.Items();
        items.Clear();
        m_singerIds.assign(1, std::wstring{});
        midiapp::AppendChoice(items, res::GetString(m_current == 0 ? L"LyricsSingerNone" : L"LyricStreamSingerSame"));

        auto& wanted = TrackIdOf(m_working, m_current);
        int32_t selected{ 0 };

        seq::ForEachTrack(m_song, [&](seq::Track const& track, size_t)
        {
            if (!track.IsFolder)
            {
                if (!wanted.empty() && track.Id == wanted)
                {
                    selected = static_cast<int32_t>(m_singerIds.size());
                }

                m_singerIds.push_back(track.Id);
                midiapp::AppendChoice(items, winrt::hstring{ track.Name });
            }

            return true;
        });

        // A singer whose track is gone, or is a folder, is shown and kept as nobody.
        if (selected == 0)
        {
            wanted.clear();
        }

        m_singer.SelectedIndex(selected);
    }

    void LyricStreamsEditor::FillChannels()
    {
        auto const items = m_channel.Items();
        items.Clear();

        // One set of words is sent to the whole group, as it always has been.
        auto const several = seq::LyricStreamCount(m_working) > 1;
        m_channel.Visibility(several ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

        auto const othersSend = std::any_of(m_working.Streams.begin(), m_working.Streams.end(),
            [](seq::LyricStream const& stream) { return stream.Channel.has_value(); });

        if (m_current == 0 && !othersSend)
        {
            midiapp::AppendChoice(items, res::GetString(L"LyricStreamChannelWholeGroup"), DontSend);
            m_channel.SelectedIndex(0);
            m_channel.IsEnabled(false);
            return;
        }

        m_channel.IsEnabled(true);

        if (m_current > 0)
        {
            midiapp::AppendChoice(items, res::GetString(L"LyricStreamChannelNone"), DontSend);
        }

        for (int32_t channel = 0; channel < ChannelCount; ++channel)
        {
            midiapp::AppendChoice(items, res::FormatString(L"ChannelChoiceFormat", channel + 1), channel);
        }

        auto const& current = ChannelOf(m_working, m_current);
        auto const wanted = current ? static_cast<int32_t>(*current) : (m_current == 0 ? 0 : DontSend);

        if (!midiapp::SelectChoiceByValue(m_channel, wanted))
        {
            m_channel.SelectedIndex(0);
        }
    }

    _Use_decl_annotations_
    void LyricStreamsEditor::Load(size_t stream)
    {
        auto const wasLoading = std::exchange(m_loading, true);
        auto restore = wil::scope_exit([this, wasLoading]() noexcept { m_loading = wasLoading; });

        auto const count = seq::LyricStreamCount(m_working);
        m_current = std::min(stream, count - 1);
        m_picker.SelectedIndex(static_cast<int32_t>(m_current));

        m_words.Text(m_current < m_texts.size() ? m_texts[m_current].Current : winrt::hstring{});
        m_language.Text(winrt::hstring{ seq::LyricStreamLanguage(m_working, m_current) });
        m_ruby.Text(winrt::hstring{ seq::LyricStreamRubyLanguage(m_working, m_current) });
        FillSingers();
        FillChannels();

        auto const full = count >= seq::MaximumLyricStreams;
        m_add.IsEnabled(!full);
        m_duplicate.IsEnabled(!full);
        m_remove.IsEnabled(m_current > 0);
        m_makeMain.IsEnabled(m_current > 0);

        ShowClash();
    }

    _Use_decl_annotations_
    void LyricStreamsEditor::ShowProblem(winrt::hstring const& text)
    {
        if (m_problem.Text() != text)
        {
            m_problem.Text(text);
        }

        m_problem.Visibility(text.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    }

    void LyricStreamsEditor::ShowClash()
    {
        // Every set as it is now, including one still being typed.
        auto const clash = seq::FindLyricChannelClash(m_song, m_working);
        ShowProblem(clash ? ClashText(m_working, *clash) : winrt::hstring{});
    }

    bool LyricStreamsEditor::CheckAndShow()
    {
        auto const checked = Result(m_song, seq::LyricPlacement::BeatApart, 0);
        auto const problem = CheckEditedLyricStreams(m_song, checked);

        if (problem == seq::LyricStreamsProblem::None)
        {
            return true;
        }

        ShowProblem(LyricStreamsProblemText(m_song, checked, problem));
        return false;
    }

    _Use_decl_annotations_
    seq::LyricsTrack LyricStreamsEditor::Result(seq::Sequence const& song, seq::LyricPlacement placement, int64_t beatStart) const
    {
        std::vector<std::optional<std::wstring>> texts(m_texts.size());

        for (size_t stream = 0; stream < m_texts.size(); ++stream)
        {
            if (m_texts[stream].Current != m_texts[stream].Original)
            {
                texts[stream] = std::wstring{ m_texts[stream].Current };
            }
        }

        return seq::EditedLyricStreams(m_working, texts, song, placement, beatStart);
    }

    void LyricStreamsEditor::AddStream()
    {
        if (!seq::AddLyricStream(m_working, std::wstring{}))
        {
            ShowProblem(LyricStreamsProblemText(m_song, m_working, seq::LyricStreamsProblem::TooManyStreams));
            return;
        }

        m_texts.push_back(Words{});
        m_current = seq::LyricStreamCount(m_working) - 1;
        FillPicker();
        Load(m_current);
        m_language.Focus(xaml::FocusState::Programmatic);
    }

    void LyricStreamsEditor::DuplicateStream()
    {
        auto const copied = m_current;

        if (!seq::DuplicateLyricStream(m_working, copied, seq::SequenceLimits{}))
        {
            auto const problem = seq::LyricStreamCount(m_working) >= seq::MaximumLyricStreams ?
                seq::LyricStreamsProblem::TooManyStreams : seq::LyricStreamsProblem::TooManyWords;
            ShowProblem(LyricStreamsProblemText(m_song, m_working, problem));
            return;
        }

        // The copy has the words as typed, even before they're applied.
        m_texts.push_back(copied < m_texts.size() ? m_texts[copied] : Words{});
        m_current = seq::LyricStreamCount(m_working) - 1;
        FillPicker();
        Load(m_current);
    }

    void LyricStreamsEditor::RemoveStream()
    {
        auto const removed = m_current;

        if (removed == 0 || !seq::RemoveLyricStream(m_working, removed))
        {
            return;
        }

        if (removed < m_texts.size())
        {
            m_texts.erase(m_texts.begin() + static_cast<ptrdiff_t>(removed));
        }

        m_current = removed - 1;
        FillPicker();
        Load(m_current);
        m_picker.Focus(xaml::FocusState::Programmatic);
    }

    void LyricStreamsEditor::MakeMain()
    {
        auto const stream = m_current;

        if (stream == 0 || stream >= m_texts.size() || !seq::SetLyricStreamAsPrimary(m_working, stream, m_song))
        {
            return;
        }

        std::swap(m_texts[0], m_texts[stream]);
        m_current = 0;
        FillPicker();
        Load(0);
        m_picker.Focus(xaml::FocusState::Programmatic);
    }

    _Use_decl_annotations_
    void LyricStreamsEditor::Rename(winrt::hstring const& name)
    {
        NameOf(m_working, m_current) = std::wstring{ name };
        FillPicker();
    }

    _Use_decl_annotations_
    bool LyricStreamsEditor::HasWords(size_t stream) const
    {
        return !seq::LyricStreamSyllables(m_working, stream).empty() ||
            (stream < m_texts.size() && !m_texts[stream].Current.empty());
    }
}
