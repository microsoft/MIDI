// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pasting what Hooktheory copies (design section 43).
//
// - Hooktheory puts a melody, chords or both on the clipboard as JSON text. Ctrl+V and the Paste
//   menu items read the clipboard text with HooktheoryPaste.h first, wherever they paste, and
//   when it's Hooktheory's, that wins over pasting the text as UMP words or chord names.
// - The melody goes into the open notes clip at the roll's paste point when the roll has focus,
//   and otherwise into a new notes clip on the selected track at the playhead (or where the
//   Key and chords row's menu was opened).
// - Chords go on the Key and chords row at the same place, replacing the chords in the time they
//   cover, as a chord paste does. The keys come too when there are chords, or when the row is
//   already showing. The row is shown if it was hidden or not there.
// - Everything is one undo step, and the status line says what was pasted and what wasn't.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ChordClipboard.h"
#include "Harmony.h"
#include "HooktheoryPaste.h"
#include "NoteClipboard.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    // Where the open clip starts in the song: where it's first placed on its track.
    int64_t MainWindow::EditorClipSongTick() const noexcept
    {
        try
        {
            if (auto const track = EditorTrack(); track != nullptr)
            {
                for (auto const& placement : track->Timeline)
                {
                    if (placement.ClipId == m_editorClipId)
                    {
                        return placement.Tick;
                    }
                }
            }
        }
        catch (...)
        {
        }

        return std::max<int64_t>(0, m_position);
    }

    _Use_decl_annotations_
    bool MainWindow::PasteHooktheoryText(std::wstring_view text, std::optional<int64_t> clipTick, int64_t songTick,
        seq::CommandResult* result, std::optional<seq::CommandContext> context) noexcept
    {
        // Once the text is known to be Hooktheory's, nothing else pastes it, even after a failure.
        auto handled{ false };

        try
        {
            if (result) { *result = seq::CommandDone(); }
            auto pasted = seq::ReadHooktheoryText(text);

            if (pasted.Status == seq::HooktheoryStatus::NotThisFormat || pasted.Status == seq::HooktheoryStatus::TooLarge)
            {
                return false;
            }

            handled = true;
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, clipTick.has_value(), false);
                if (!applicable.IsDone())
                {
                    if (result) { *result = std::move(applicable); }
                    return true;
                }
                if (clipTick && (!context->Editor || !context->Editing->NotesEditable))
                {
                    if (result) { *result = seq::CommandStale(seq::StaleReason::ObjectGone); }
                    return true;
                }
            }

            if (!pasted.HasSomething())
            {
                ShowMessage(res::GetString(L"HooktheoryNothingToPaste"));
                if (result) { *result = seq::CommandNotAvailable(L"HooktheoryNothingToPaste"); }
                return true;
            }

            if (m_readOnly)
            {
                ShowMessage(res::GetString(L"ReadOnlyEdit"));
            }

            auto const at = std::clamp<int64_t>(songTick, 0, seq::SequenceLimits{}.MaximumTick);
            auto skipped = pasted.SkippedNotes + pasted.SkippedChords + pasted.SkippedKeys;
            auto const approximated = pasted.ApproximatedChords + pasted.ApproximatedKeys;

            seq::ChangeList changes{};
            auto const objects = result ? seq::CaptureCommandObjectIds(m_doc) : seq::CommandObjectIds{};

            // ---- the melody ----

            size_t notesPasted{ 0 };
            std::vector<seq::Note> rollSelection{};
            std::wstring newClipId{};
            std::wstring newClipTrackId{};
            size_t newClipPlacement{ SIZE_MAX };

            if (!pasted.Notes.empty())
            {
                auto const intoRoll = clipTick.has_value() && (context ? context->Editing->NotesEditable : RollTakesPaste());
                auto const clipId = context && context->Editor ? context->Editor->ClipId : m_editorClipId;
                auto const clip = intoRoll ? seq::FindClip(m_doc, clipId) : nullptr;
                if (context && clipTick && (clip == nullptr || clip->Kind != seq::ClipKind::Notes))
                {
                    if (result) { *result = seq::CommandStale(seq::StaleReason::ObjectGone); }
                    return true;
                }

                if (clip != nullptr)
                {
                    auto placed = seq::PlacePastedNotes(pasted.Notes, std::max<int64_t>(0, *clipTick));
                    skipped += pasted.Notes.size() - placed.size();

                    if (clip->Notes.size() + placed.size() > seq::SequenceLimits{}.MaximumNotesPerClip)
                    {
                        skipped += placed.size();
                        placed.clear();
                    }

                    if (!placed.empty())
                    {
                        // A clip grows to whole bars to hold notes pasted past its end.
                        int64_t end{ 0 };

                        for (auto const& note : placed)
                        {
                            end = std::max(end, note.Tick + note.Length);
                        }

                        if (end > clip->Length)
                        {
                            auto const bar = std::max<int64_t>(1, seq::TicksPerBar(m_doc.Meter.empty() ? seq::MeterChange{} : m_doc.Meter.front()));
                            auto longer = *clip;
                            longer.Length = std::min<int64_t>((end + bar - 1) / bar * bar, seq::SequenceLimits{}.MaximumTick);
                            auto change = seq::MakeClipSettingsChange(*clip, longer);
                            change->Apply(m_doc);
                            changes.push_back(std::move(change));
                        }

                        auto change = seq::MakeNoteChange(clipId, {}, placed);
                        change->Apply(m_doc);
                        changes.push_back(std::move(change));

                        notesPasted = placed.size();
                        rollSelection = std::move(placed);
                    }
                }
                else if (auto const target = seq::FindTrack(m_doc, context ? context->Editing->TrackId : m_selectedTrackId);
                    target != nullptr && !target->IsFolder)
                {
                    auto const trackId = target->Id;
                    auto const bar = std::max<int64_t>(1, seq::TicksPerBar(m_doc.Meter.empty() ? seq::MeterChange{} : seq::MeterAtTick(m_doc.Meter, at)));
                    auto const clipLength = std::clamp<int64_t>((std::max<int64_t>(1, pasted.Length) + bar - 1) / bar * bar, bar, seq::SequenceLimits{}.MaximumTick);

                    auto newClip = seq::MakeNotesClip(NextClipName(L"PastedClipName"), clipLength);
                    newClip.Origin = seq::ClipOrigin::Imported;
                    newClip.OriginDetail = std::wstring{ res::GetString(L"HooktheoryOriginDetail") };
                    newClip.Color = std::nullopt;
                    newClip.Notes = seq::PlacePastedNotes(pasted.Notes, 0);
                    skipped += pasted.Notes.size() - newClip.Notes.size();
                    notesPasted = newClip.Notes.size();
                    newClipId = newClip.Id;
                    newClipTrackId = trackId;

                    auto const before = TracksBeforeEdit();
                    changes.push_back(seq::MakeClipPresenceChange(newClip, true));
                    m_doc.Clips.push_back(std::move(newClip));

                    auto track = seq::FindTrack(m_doc, trackId);
                    track->Timeline.push_back(seq::Placement{ newClipId, at, 0 });
                    std::stable_sort(track->Timeline.begin(), track->Timeline.end(), [](seq::Placement const& a, seq::Placement const& b) { return a.Tick < b.Tick; });

                    for (size_t i = 0; i < track->Timeline.size(); ++i)
                    {
                        if (track->Timeline[i].ClipId == newClipId)
                        {
                            newClipPlacement = i;
                            break;
                        }
                    }

                    changes.push_back(TracksChange(before));
                }
                else
                {
                    // No track for the melody: the chords still go on the row.
                    skipped += pasted.Notes.size();
                }
            }

            // ---- the chords and keys ----

            auto const rowShowing = m_doc.Harmony.has_value() && !m_doc.Harmony->Hidden;
            auto const keysToRow = !pasted.Keys.empty() && (!pasted.Chords.empty() || rowShowing);
            std::vector<size_t> placedChords{};
            size_t keysPasted{ 0 };

            if (!pasted.Chords.empty() || keysToRow)
            {
                auto const before = m_doc.Harmony;
                auto after = m_doc.Harmony.value_or(seq::HarmonyTrack{});
                after.Hidden = false;

                // A new row starts in C major when the paste brings no key, as Show does.
                if (!before.has_value() && pasted.Keys.empty())
                {
                    after.Keys.push_back(seq::KeyChange{ 0, 0, seq::ScaleKind::Major });
                }

                if (keysToRow)
                {
                    seq::PasteKeys(after, pasted.Keys, pasted.Length, at);
                    keysPasted = pasted.Keys.size();
                }

                if (!pasted.Chords.empty())
                {
                    placedChords = seq::PasteChords(after, pasted.Chords, pasted.Length, at);
                }

                seq::NormalizeHarmony(after);
                changes.push_back(seq::MakeHarmonyChange(before, after));
                m_doc.Harmony = std::move(after);
            }

            if (changes.empty())
            {
                ShowMessage(res::GetString(L"PasteNoTrack"));
                if (result) { *result = seq::CommandNotAvailable(L"PasteNoTrack"); }
                return true;
            }

            auto const name = std::wstring{ res::GetString(L"UndoPasteHooktheory") };
            if (!Commit(name, std::move(changes)))
            {
                if (result) { *result = seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The Hooktheory paste was refused."); }
                return true;
            }

            if (!placedChords.empty())
            {
                SetChordSelection(placedChords, placedChords.front());
            }

            if (!rowShowing && (!pasted.Chords.empty() || keysToRow))
            {
                RebuildLayout();
            }

            InvalidateArrange();

            if (!rollSelection.empty() && (!context || context->Editor->ClipId == m_editorClipId))
            {
                m_roll.SetSelection(std::move(rollSelection));
                UpdateNoteInspector();
                InvalidateEditor();
            }
            else if (!newClipId.empty())
            {
                seq::ClipRef const selected{ newClipTrackId, newClipPlacement };
                SetClipSelection({ selected }, selected);
                FollowSelectionInInspector();
                OpenClipInEditor(newClipId, newClipTrackId);
            }

            if (skipped > 0 || approximated > 0 || pasted.IgnoredEvents > 0)
            {
                ShowMessage(res::FormatString(L"HooktheoryPastedDetailsFormat", notesPasted, placedChords.size(), keysPasted, skipped, approximated, pasted.IgnoredEvents));
            }
            else
            {
                ShowMessage(res::FormatString(L"HooktheoryPastedFormat", notesPasted, placedChords.size(), keysPasted));
            }

            if (result) { *result = seq::CommandDoneWithAdditions(name, objects, m_doc); }
            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (result) { *result = seq::CommandFailed(seq::ClipboardFailedMessageKey, L"Pasting Hooktheory data threw."); }
            return handled;
        }
    }
}
