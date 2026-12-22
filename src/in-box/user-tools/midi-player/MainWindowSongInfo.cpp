// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// About: the flyout beside the title, with the names and credits the file carries, a
// few basics, and how its text was read. Split from MainWindowPlayback.cpp.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "PlayQueue.h"
#include "StringResources.h"

namespace res = ::midiplayer::resources;

namespace winrt::midiplayer::implementation
{
    namespace
    {
        // A caption above a value, the way the rest of the window labels things. The value can be
        // selected and copied, and is labeled by its caption for a screen reader.
        void AddSongInfoField(
            _In_ controls::StackPanel const& fields,
            _In_ xaml::Style const& captionStyle,
            _In_ std::wstring_view captionKey,
            _In_ winrt::hstring const& value)
        {
            if (value.empty())
            {
                return;
            }

            controls::TextBlock caption{};
            caption.Text(res::GetString(captionKey));
            caption.Style(captionStyle);

            controls::TextBlock text{};
            text.Text(value);
            text.TextWrapping(xaml::TextWrapping::Wrap);
            text.IsTextSelectionEnabled(true);

            // One stop for a screen reader, "Title: 千本桜", rather than the caption and the value
            // as two. LabeledBy would replace the value with the caption, so the name is set.
            auto const captionText = res::GetString(captionKey);
            xaml::Automation::AutomationProperties::SetName(
                text, res::FormatString(L"SongInfoFieldAccessibleNameFormat", std::wstring{ captionText }, std::wstring{ value }));
            xaml::Automation::AutomationProperties::SetAccessibilityView(caption, xaml::Automation::Peers::AccessibilityView::Raw);

            controls::StackPanel field{};
            field.Spacing(0);
            field.Children().Append(caption);
            field.Children().Append(text);

            fields.Children().Append(field);
        }

        winrt::hstring FromUtf8(_In_ std::string const& value)
        {
            return value.empty() ? winrt::hstring{} : winrt::to_hstring(value);
        }

        std::wstring_view EncodingNameKey(_In_ midifile::TextEncoding encoding) noexcept
        {
            switch (encoding)
            {
            case midifile::TextEncoding::Utf8:        return L"SongInfoEncodingUtf8";
            case midifile::TextEncoding::Latin1:      return L"SongInfoEncodingLatin1";
            case midifile::TextEncoding::Windows1252: return L"SongInfoEncodingWindows1252";
            case midifile::TextEncoding::ShiftJis:    return L"SongInfoEncodingShiftJis";
            case midifile::TextEncoding::Gbk:         return L"SongInfoEncodingGbk";
            case midifile::TextEncoding::Big5:        return L"SongInfoEncodingBig5";
            case midifile::TextEncoding::Korean:      return L"SongInfoEncodingKorean";
            case midifile::TextEncoding::Unicode:     return L"SongInfoEncodingUnicode";
            default:                                  return {};
            }
        }

        std::wstring_view EncodingSourceKey(_In_ midifile::TextEncodingSource source) noexcept
        {
            switch (source)
            {
            case midifile::TextEncodingSource::CodeSetTag:    return L"SongInfoEncodingFromTag";
            case midifile::TextEncodingSource::ByteOrderMark: return L"SongInfoEncodingFromByteOrderMark";
            default:                                          return L"SongInfoEncodingDetected";
            }
        }

        // Explains how the file's text was read, so text that looks wrong has a reason next to it.
        winrt::hstring DescribeEncoding(_In_ midifile::TextEncodingInfo const& info)
        {
            auto const nameKey = EncodingNameKey(info.Encoding);

            if (nameKey.empty())
            {
                return res::GetString(L"SongInfoEncodingAsciiOnly");
            }

            std::wstring description{ res::FormatString(
                L"SongInfoEncodingFormat",
                std::wstring{ res::GetString(nameKey) },
                std::wstring{ res::GetString(EncodingSourceKey(info.Source)) }) };

            // Latin-1 is what the player falls back to when nothing else fits, so it is also what
            // text in an encoding the player doesn't know ends up as.
            if (info.Encoding == midifile::TextEncoding::Latin1 && info.Source == midifile::TextEncodingSource::Detected)
            {
                description += L" ";
                description += res::GetString(L"SongInfoEncodingLatin1Hint");
            }

            return winrt::hstring{ description };
        }

        std::wstring_view FormatKey(_In_ midifile::SequenceFormat format) noexcept
        {
            switch (format)
            {
            case midifile::SequenceFormat::SingleTrack:   return L"SongInfoFormatSingleTrack";
            case midifile::SequenceFormat::MultiSequence: return L"SongInfoFormatMultiSequence";
            default:                                      return L"SongInfoFormatMultiTrack";
            }
        }
    }

    void MainWindow::UpdateSongInfoButton() noexcept
    {
        try
        {
            // Shown for any file that can be read, whether or not it has been loaded to play: a
            // file added with --no-play, or before an output is chosen, has not been.
            auto const current = m_queue.Current();
            auto const visible = current.has_value() && current.value().IsPlayable()
                ? xaml::Visibility::Visible
                : xaml::Visibility::Collapsed;

            SongInfoButton().Visibility(visible);
            EventListButton().Visibility(visible);

            // An open event list follows the current file.
            RefreshEventListAsync();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the song information button.")
    }

    // The sequence the flyout describes: the one loaded to play when it is the current file,
    // otherwise the current file read on its own. The queue keeps only a summary of each file, so
    // this reads it again, once, and keeps it until the current file changes.
    std::shared_ptr<midifile::MidiSequence const> MainWindow::SongInfoSequence()
    {
        auto const current = m_queue.Current();

        if (!current.has_value() || !current.value().IsPlayable())
        {
            return {};
        }

        auto const& entry = current.value();

        if (m_currentSequence != nullptr && m_currentSequenceId == entry.Id)
        {
            return m_currentSequence;
        }

        if (m_songInfoSequence != nullptr && m_songInfoSequenceId == entry.Id)
        {
            return m_songInfoSequence;
        }

        auto sequence = std::make_shared<midifile::MidiSequence>();

        if (!midifile::ReadStandardMidiFile(entry.FilePath, *sequence).Succeeded())
        {
            return {};
        }

        m_songInfoSequence = std::move(sequence);
        m_songInfoSequenceId = entry.Id;

        return m_songInfoSequence;
    }

    void MainWindow::OnSongInfoShortcut(input::KeyboardAccelerator const&, input::KeyboardAcceleratorInvokedEventArgs const& args)
    {
        try
        {
            args.Handled(true);

            if (SongInfoButton().Visibility() == xaml::Visibility::Visible)
            {
                SongInfoFlyout().ShowAt(SongInfoButton());
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the song information.")
    }

    _Use_decl_annotations_
    void MainWindow::OnOpenInSequencerClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const filePath = winrt::unbox_value_or<winrt::hstring>(sender.as<controls::Button>().Tag(), {});
            SongInfoFlyout().Hide();

            if (!filePath.empty())
            {
                std::wstring self(MAX_PATH, L'\0');
                auto const length = ::GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size()));
                if (length != 0 && length < self.size())
                {
                    self.resize(length);

                    // Installed beside this app. A developer build has each tool in its own
                    // output folder: out\<tool>\<platform>\<configuration>.
                    auto const folder = std::filesystem::path{ self }.parent_path();
                    auto sequencer = folder / L"midisequencer.exe";
                    if (!std::filesystem::exists(sequencer) && folder.parent_path().has_parent_path())
                    {
                        sequencer = folder.parent_path().parent_path().parent_path() / L"midisequencer" /
                            folder.parent_path().filename() / folder.filename() / L"midisequencer.exe";
                    }

                    auto const file = std::filesystem::absolute(std::wstring{ filePath }).wstring();
                    if (std::filesystem::exists(sequencer) && file.find(L'"') == std::wstring::npos)
                    {
                        auto const arguments = std::format(L"\"{}\"", file);
                        SHELLEXECUTEINFOW info{};
                        info.cbSize = sizeof(info);
                        info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
                        info.lpVerb = L"open";
                        info.lpFile = sequencer.c_str();
                        info.lpParameters = arguments.c_str();
                        info.nShow = SW_SHOWNORMAL;

                        if (::ShellExecuteExW(&info))
                        {
                            return;
                        }
                        LOG_LAST_ERROR();
                    }
                }
                else
                {
                    LOG_LAST_ERROR();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the MIDI file in Windows MIDI Sequencer.")

        ShowStatus(res::GetString(L"OpenInSequencerFailed"), controls::InfoBarSeverity::Error);
    }

    // Filled in each time it opens, so it always describes the file playing now.
    _Use_decl_annotations_
    void MainWindow::OnSongInfoFlyoutOpening(foundation::IInspectable const&, foundation::IInspectable const&)
    {
        try
        {
            auto const fields = SongInfoFields();
            fields.Children().Clear();
            OpenInSequencerButton().Tag(nullptr);
            OpenInSequencerButton().IsEnabled(false);

            auto const entry = m_queue.Current();
            auto const sequence = SongInfoSequence();

            if (!entry || sequence == nullptr)
            {
                SongInfoEncodingText().Text(winrt::hstring{});
                return;
            }

            // The queue may advance while About is open. Launch the file described here.
            OpenInSequencerButton().Tag(winrt::box_value(winrt::hstring{ entry->FilePath }));
            OpenInSequencerButton().IsEnabled(true);

            auto const& info = sequence->SongInfo;

            // The title the file names as such, else the best name the reader found, else the
            // name the queue shows.
            auto title = FromUtf8(!info.Title.empty() ? info.Title : sequence->Title);

            if (title.empty())
            {
                if (auto const current = m_queue.Current(); current.has_value())
                {
                    title = winrt::hstring{ current.value().Title };
                }
            }

            auto const captionStyle = SongInfoPanel().Resources().Lookup(winrt::box_value(L"SongInfoCaptionStyle")).as<xaml::Style>();

            auto add = [&](std::wstring_view captionKey, winrt::hstring const& value)
                {
                    AddSongInfoField(fields, captionStyle, captionKey, value);
                };

            add(L"SongInfoTitleCaption", title);
            add(L"SongInfoComposerCaption", FromUtf8(info.Composer));
            add(L"SongInfoLyricistCaption", FromUtf8(info.Lyricist));
            add(L"SongInfoArtistCaption", FromUtf8(info.Artist));
            add(L"SongInfoCopyrightCaption", FromUtf8(sequence->Copyright));

            add(L"SongInfoFileTypeCaption", res::GetString(FormatKey(sequence->Format)));
            add(L"SongInfoTracksCaption", winrt::hstring{ std::to_wstring(sequence->Tracks.size()) });
            add(L"SongInfoNotesCaption", winrt::hstring{ std::to_wstring(sequence->Notes.size()) });
            add(L"SongInfoLengthCaption", winrt::hstring{ ::midiplayer::FormatDuration(sequence->DurationMicroseconds) });

            SongInfoEncodingText().Text(DescribeEncoding(sequence->TextEncoding));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the song information.")
    }
}
