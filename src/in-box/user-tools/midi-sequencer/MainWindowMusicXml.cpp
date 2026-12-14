// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Importing MusicXML scores (design section 44).
//
// - File > Import > MusicXML score, the Open picker, and dropping a .musicxml, .mxl or .xml file
//   all come here. The file is read away from the window, because a score can be large.
// - The score lands the way a Standard MIDI File does: a part becomes a track with one clip, the
//   tracks play to the synth, and an untouched new sequence gives way to the score. Tempo and
//   meter come in when the sequence still has the default ones; lyrics when it has none; keys
//   and chord symbols when it has no keys or chords. One undo step.
// - When anything was changed or left out, a dialog lists it after the import.
//
// Exporting them: File > Export > MusicXML score writes the whole sequence as a score
// (MusicXmlExport.h). It's written away from the window from a copy, and the sequence isn't
// changed. When the score had to write anything another way or leave it out, a dialog lists it.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BackgroundWork.h"
#include "DocumentFiles.h"
#include "Harmony.h"
#include "Lyrics.h"
#include "LyricStreamsEditor.h"
#include "MusicXmlExport.h"
#include "MusicXmlImport.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace documentfiles;

    namespace
    {
        constexpr double SummaryDialogWidth = 520;

        // One line for each thing a score wrote another way or left out.
        std::vector<winrt::hstring> ExportSummaryLines(_In_ seq::MusicXmlLeftOut const& leftOut)
        {
            std::vector<winrt::hstring> lines{};

            auto add = [&lines](size_t count, std::wstring_view key)
            {
                if (count > 0)
                {
                    lines.push_back(res::FormatString(key, count));
                }
            };

            add(leftOut.PartsWrittenOctaveUp, L"MusicXmlExportOctaveUpFormat");
            add(leftOut.NotesOutOfRange, L"MusicXmlExportOutOfRangeFormat");
            add(leftOut.UnwrittenLengths, L"MusicXmlExportLengthsFormat");

            if (leftOut.CrowdedParts > 0)
            {
                lines.push_back(res::FormatString(L"MusicXmlExportCrowdedFormat", leftOut.CrowdedParts, seq::MusicXmlReadableVoices));
            }

            add(leftOut.NoteDetails, L"MusicXmlExportNoteDetailsFormat");
            add(leftOut.SkippedMessages, L"MusicXmlExportMessagesFormat");
            add(leftOut.SkippedStartupMessages, L"MusicXmlExportStartupFormat");
            add(leftOut.SkippedLanes, L"MusicXmlExportLanesFormat");
            add(leftOut.TempoRamps, L"MusicXmlExportTempoRampsFormat");
            add(leftOut.TempoRampsAsJumps, L"MusicXmlExportTempoJumpsFormat");
            add(leftOut.KeyScalesNotNamed, L"MusicXmlExportKeyScalesFormat");
            add(leftOut.LooseSyllables, L"MusicXmlExportSyllablesFormat");
            add(leftOut.RubyLeftOut, L"MusicXmlExportRubyFormat");
            add(leftOut.LyricsNotExported, L"MusicXmlExportLyricsFormat");
            add(leftOut.UnwritableCharacters, L"MusicXmlExportCharactersFormat");

            if (leftOut.CutShort)
            {
                lines.push_back(res::GetString(L"MusicXmlExportCutShort"));
            }

            return lines;
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ImportMusicXmlAsync(std::wstring path, seq::CommandCompletion complete)
    {
        auto strong = get_strong();

        try
        {
            auto const song = m_document.Id();
            seq::ImportedMusicXml imported{};

            co_await ::midisequencer::RunOnBackgroundAsync([&]() { imported = seq::ImportMusicXmlFile(std::filesystem::path{ path }); });

            if (m_closing)
            {
                complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            switch (imported.Status)
            {
            case seq::MusicXmlStatus::Read:
                break;

            case seq::MusicXmlStatus::Damaged:
                ShowMessage(res::FormatString(L"DawProjectDamagedFormat", FileStem(path)));
                complete(seq::CommandFailed(L"CommandFailedOpen", L"The score is damaged."));
                co_return;

            case seq::MusicXmlStatus::TooLarge:
                ShowMessage(res::FormatString(L"DawProjectTooLargeFormat", FileStem(path)));
                complete(seq::CommandFailed(L"CommandFailedOpen", L"The score is too large."));
                co_return;

            default:
                ShowMessage(res::FormatString(L"MusicXmlNotAScoreFormat", FileStem(path)));
                complete(seq::CommandFailed(L"CommandFailedOpen", L"The file is not a score."));
                co_return;
            }

            if (imported.Tracks.empty() && imported.Tags.empty())
            {
                ShowMessage(res::FormatString(L"ImportNothingFormat", FileStem(path)));
                complete(seq::CommandNotAvailable(L"CommandNotAvailableNothingToImport"));
                co_return;
            }

            // It goes in the song it was asked for, which may not be open any more.
            seq::CommandResult applicable{};
            if (!StillApplies(L"file.importMusicXml", seq::EditPreconditions{ .Document = song }, &applicable))
            {
                complete(std::move(applicable));
                co_return;
            }

            seq::CommandResult applied{};
            auto const lines = AddMusicXml(std::move(imported), path, applied);

            if (!applied.IsDone() || lines.empty() || m_closing)
            {
                complete(std::move(applied));
                co_return;
            }

            controls::StackPanel panel{};
            panel.Spacing(8);
            panel.MaxWidth(SummaryDialogWidth);

            controls::TextBlock intro{};
            intro.Text(res::FormatString(L"MusicXmlSummaryIntroFormat", FileStem(path)));
            intro.TextWrapping(xaml::TextWrapping::Wrap);
            panel.Children().Append(intro);

            std::wstring text{};

            for (auto const& line : lines)
            {
                text += text.empty() ? L"" : L"\n";
                text += line;
            }

            controls::TextBlock list{};
            list.Text(text);
            list.TextWrapping(xaml::TextWrapping::Wrap);
            list.IsTextSelectionEnabled(true);
            automation::AutomationProperties::SetName(list, res::GetString(L"MusicXmlSummaryTitle"));
            panel.Children().Append(list);

            controls::ScrollViewer scroller{};
            scroller.Content(panel);
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);

            controls::ContentDialog dialog{};
            dialog.XamlRoot(Content().XamlRoot());
            dialog.Resources().Insert(winrt::box_value(L"ContentDialogMaxWidth"), winrt::box_value(SummaryDialogWidth + 80));
            dialog.Title(winrt::box_value(res::GetString(L"MusicXmlSummaryTitle")));
            dialog.Content(scroller);
            dialog.CloseButtonText(res::GetString(L"DialogOk"));
            dialog.DefaultButton(controls::ContentDialogButton::Close);
            dialog.RequestedTheme(RootGrid().ActualTheme());

            co_await dialog.ShowAsync();
            complete(std::move(applied));
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to import a MusicXML score.")
        complete(seq::CommandFailed(L"CommandFailedOpen", L"Importing the score threw."));
    }

    // Like a Standard MIDI File: the score's parts become tracks, with one undo step.
    _Use_decl_annotations_
    std::vector<winrt::hstring> MainWindow::AddMusicXml(
        seq::ImportedMusicXml imported, std::wstring const& path, seq::CommandResult& commandResult) noexcept
    {
        std::vector<winrt::hstring> lines{};

        try
        {
            commandResult = PrepareSongTransition();
            if (!commandResult.IsDone())
            {
                return lines;
            }

            seq::ChangeList changes{};
            auto const tracksBefore = TracksBeforeEdit();
            auto const objectsBefore = seq::CaptureCommandObjectIds(m_doc);

            if (IsDefaultTempo(m_doc) && m_doc.Tags.empty())
            {
                if (!imported.Tempo.empty())
                {
                    changes.push_back(seq::MakeTempoChange(m_doc.Tempo, imported.Tempo));
                    m_doc.Tempo = imported.Tempo;
                }

                if (!imported.Meter.empty())
                {
                    changes.push_back(seq::MakeMeterChange(m_doc.Meter, imported.Meter));
                    m_doc.Meter = imported.Meter;
                }
            }

            // A brand new sequence whose only track is the untouched starting one gives way to the score.
            if (CanReplaceDocument() && !imported.Tracks.empty())
            {
                m_doc.Tracks.clear();
                auto removed = seq::RemoveUnusedClips(m_doc);

                for (auto& clip : removed)
                {
                    changes.push_back(seq::MakeClipPresenceChange(std::move(clip), false));
                }

                if (m_doc.Name.empty())
                {
                    m_doc.Name = imported.Title.empty() ? FileStem(path) : imported.Title;
                }

                if (m_doc.Copyright.empty())
                {
                    m_doc.Copyright = midiapp::SanitizeProvenanceText(imported.Copyright, midiapp::MaximumProvenanceNameLength);
                }
            }

            // Each clip keeps the score's copyright notice with its name (design section 13).
            auto const fileCopyright = midiapp::SanitizeProvenanceText(imported.Copyright, midiapp::MaximumProvenanceNameLength);

            auto const& swatches = seq::TrackColorSwatches();
            size_t colorIndex{ seq::CountTracks(m_doc) };
            size_t number{ 0 };

            for (auto& track : imported.Tracks)
            {
                ++number;

                if (track.Name.empty())
                {
                    track.Name = std::wstring{ res::FormatString(L"MusicXmlPartNameFormat", number) };
                }

                track.Slots.resize(m_doc.Scenes.size());
                track.Color = swatches[colorIndex++ % swatches.size()];

                // Each track plays to the synth until it's given a device; a score names none.
                PlayOnSynth(track);
            }

            for (auto& clip : imported.Clips)
            {
                // The clip has its track's name, which may have just been made up.
                for (auto const& track : imported.Tracks)
                {
                    if (!track.Timeline.empty() && track.Timeline.front().ClipId == clip.Id)
                    {
                        clip.Name = track.Name;
                    }
                }

                if (!fileCopyright.empty())
                {
                    clip.OriginDetail = std::wstring{ res::FormatString(L"ImportedWithCopyrightFormat", clip.OriginDetail, fileCopyright) };
                }
            }

            auto const added = imported.Tracks.size();
            seq::AppendMusicXmlParts(m_doc, imported, changes);

            // A sequence has one lyrics track, so a score's lyrics come in only when it has none.
            if (imported.Lyrics)
            {
                if (!m_doc.Lyrics)
                {
                    if (!imported.Lyrics->Streams.empty())
                    {
                        std::wstring languages{};
                        auto const separator = res::GetString(L"ListSeparator");

                        for (auto const& stream : imported.Lyrics->Streams)
                        {
                            if (!stream.Language.empty())
                            {
                                if (!languages.empty())
                                {
                                    languages += separator;
                                }

                                languages += stream.Language;
                            }
                        }

                        lines.push_back(languages.empty() ?
                            res::FormatString(L"MusicXmlLyricStreamsCountFormat", imported.Lyrics->Streams.size()) :
                            res::FormatString(L"MusicXmlLyricStreamsFormat", imported.Lyrics->Streams.size(), languages));
                    }

                    changes.push_back(seq::MakeLyricsChange(std::nullopt, imported.Lyrics));
                    m_doc.Lyrics = std::move(imported.Lyrics);
                }
                else
                {
                    lines.push_back(res::GetString(L"MusicXmlLyricsKept"));
                }
            }

            // Keys and chord symbols go on the Key and chords row when it has neither yet.
            if (imported.Harmony)
            {
                if (!m_doc.Harmony || (m_doc.Harmony->Keys.empty() && m_doc.Harmony->Chords.empty()))
                {
                    auto after = m_doc.Harmony.value_or(seq::HarmonyTrack{});
                    after.Keys = imported.Harmony->Keys;
                    after.Chords = imported.Harmony->Chords;
                    changes.push_back(seq::MakeHarmonyChange(m_doc.Harmony, after));
                    m_doc.Harmony = std::move(after);
                }
                else
                {
                    lines.push_back(res::GetString(L"MusicXmlHarmonyKept"));
                }
            }

            changes.push_back(TracksChange(tracksBefore));

            if (!Commit(std::wstring{ res::GetString(L"UndoImport") }, std::move(changes)))
            {
                commandResult = seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The imported score was refused.");
                return {};
            }
            ShowMessage(res::FormatString(L"ImportedFormat", FileStem(path), added));
            PrepareConnectionsAsync();

            // What was changed or left out, for the dialog.
            auto const& counts = imported.Changes;
            std::vector<winrt::hstring> found{};

            if (counts.RepeatsPlayed > 0 || counts.JumpsFollowed > 0) found.push_back(res::FormatString(L"MusicXmlRepeatsFormat", counts.RepeatsPlayed, counts.JumpsFollowed));
            if (counts.JumpsSkipped > 0) found.push_back(res::FormatString(L"MusicXmlJumpsSkippedFormat", counts.JumpsSkipped));
            if (counts.GraceNotes > 0) found.push_back(res::FormatString(L"MusicXmlGraceNotesFormat", counts.GraceNotes));
            if (counts.CueNotes > 0) found.push_back(res::FormatString(L"MusicXmlCueNotesFormat", counts.CueNotes));
            if (counts.RoundedMicrotones > 0) found.push_back(res::FormatString(L"MusicXmlMicrotonesFormat", counts.RoundedMicrotones));
            if (counts.NotesOutOfRange > 0) found.push_back(res::FormatString(L"MusicXmlOutOfRangeFormat", counts.NotesOutOfRange));
            if (counts.NotesOverLimit > 0) found.push_back(res::FormatString(L"MusicXmlNotesOverLimitFormat", counts.NotesOverLimit));
            if (counts.PartsOverLimit > 0) found.push_back(res::FormatString(L"MusicXmlPartsOverLimitFormat", counts.PartsOverLimit));
            if (counts.TagsOverLimit > 0) found.push_back(res::FormatString(L"MusicXmlTagsOverLimitFormat", counts.TagsOverLimit));
            if (counts.ApproximatedChords > 0) found.push_back(res::FormatString(L"MusicXmlChordsApproximatedFormat", counts.ApproximatedChords));
            if (counts.SkippedChords > 0) found.push_back(res::FormatString(L"MusicXmlChordsSkippedFormat", counts.SkippedChords));
            if (counts.ChangedKeys > 0) found.push_back(res::FormatString(L"MusicXmlKeysChangedFormat", counts.ChangedKeys));
            if (counts.SkippedMeters > 0) found.push_back(res::FormatString(L"MusicXmlMetersSkippedFormat", counts.SkippedMeters));
            if (counts.LyricsLeftOut > 0) found.push_back(res::FormatString(L"MusicXmlLyricsLeftOutFormat", counts.LyricsLeftOut));
            if (counts.CutShort) found.push_back(res::GetString(L"MusicXmlCutShort"));

            // Written-out repeats alone aren't worth a dialog.
            commandResult = seq::CommandDoneWithAdditions(std::wstring{ res::GetString(L"UndoImport") }, objectsBefore, m_doc);
            if (counts.Any() || !lines.empty())
            {
                found.insert(found.end(), lines.begin(), lines.end());
                return found;
            }

            return {};
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a MusicXML score.")

        commandResult = seq::CommandFailed(L"CommandFailedOpen", L"Adding the imported score threw.");
        return {};
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ExportMusicXmlAsync(std::wstring path, seq::CommandContext context, seq::CommandCompletion complete, bool allLyricStreams)
    {
        auto strong = get_strong();

        try
        {
            auto const stale = seq::CheckPreconditions(m_doc, m_document.Id(), m_version,
                { .Document = context.Document, .Version = context.DocumentVersion });
            if (stale != seq::StaleReason::None)
            {
                complete(seq::CommandStale(stale));
                co_return;
            }

            seq::MusicXmlText text{};
            text.Title = m_doc.Name;
            text.Copyright = m_doc.Copyright;
            text.Software = std::wstring{ res::GetString(L"AppDisplayName") };
            text.DrumNames = DrumNames();
            text.AllLyricStreams = allLyricStreams;

            if (m_doc.Provenance.has_value())
            {
                text.Composer = m_doc.Provenance->Author;
            }

            // The sequence as it is now. Edits made while the score is written don't change it.
            seq::Sequence const snapshot{ m_doc };
            seq::MusicXmlExport exported{};
            bool written{ false };

            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                exported = seq::ExportMusicXml(snapshot, {}, text);
                written = exported.Succeeded && midiapp::WriteFileBytes(path, exported.Bytes.data(), exported.Bytes.size()).Succeeded();
            });

            if (!written)
            {
                if (!m_closing)
                {
                    ShowMessage(res::FormatString(L"ExportFailedFormat", FileStem(path)));
                }

                complete(seq::CommandFailed(L"CommandFailedExport", L"The MusicXML score could not be exported."));
                co_return;
            }

            auto lines = ExportSummaryLines(exported.LeftOut);

            // Only the main words were asked for, so the other languages didn't go in.
            if (!allLyricStreams && snapshot.Lyrics && !snapshot.Lyrics->Streams.empty())
            {
                lines.push_back(res::FormatString(L"MusicXmlExportLyricStreamsFormat", LyricStreamNamesExcept(*snapshot.Lyrics, 0)));
            }

            if (m_closing || lines.empty())
            {
                if (!m_closing)
                {
                    ShowMessage(res::FormatString(L"ExportedFormat", FileStem(path)));
                }

                complete(seq::CommandDone());
                co_return;
            }

            ShowMessage(res::FormatString(L"ExportedFormat", FileStem(path)));

            controls::StackPanel panel{};
            panel.Spacing(8);
            panel.MaxWidth(SummaryDialogWidth);

            controls::TextBlock intro{};
            intro.Text(res::FormatString(L"MusicXmlExportSummaryIntroFormat", FileStem(path)));
            intro.TextWrapping(xaml::TextWrapping::Wrap);
            panel.Children().Append(intro);

            std::wstring list{};

            for (auto const& line : lines)
            {
                list += list.empty() ? L"" : L"\n";
                list += line;
            }

            controls::TextBlock details{};
            details.Text(list);
            details.TextWrapping(xaml::TextWrapping::Wrap);
            details.IsTextSelectionEnabled(true);
            automation::AutomationProperties::SetName(details, res::GetString(L"MusicXmlExportSummaryTitle"));
            panel.Children().Append(details);

            controls::ScrollViewer scroller{};
            scroller.Content(panel);
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);

            controls::ContentDialog dialog{};
            dialog.XamlRoot(Content().XamlRoot());
            dialog.Resources().Insert(winrt::box_value(L"ContentDialogMaxWidth"), winrt::box_value(SummaryDialogWidth + 80));
            dialog.Title(winrt::box_value(res::GetString(L"MusicXmlExportSummaryTitle")));
            dialog.Content(scroller);
            dialog.CloseButtonText(res::GetString(L"DialogOk"));
            dialog.DefaultButton(controls::ContentDialogButton::Close);
            dialog.RequestedTheme(RootGrid().ActualTheme());

            co_await dialog.ShowAsync();
            complete(seq::CommandDone());
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to export a MusicXML score.")
        complete(seq::CommandFailed(L"CommandFailedExport", L"Exporting the score threw."));
    }
}
