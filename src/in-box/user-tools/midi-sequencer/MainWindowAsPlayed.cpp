// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The piano roll outlines moved notes; melodic pattern cells show the moved pitch below the
// written one. Both use the pass under the playhead in the editor's placement.

#include "pch.h"
#include "MiddleC.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "HarmonyFollow.h"
#include "GeneratorView.h"
#include "NoteSpelling.h"
#include "SequenceMerge.h"
#include "StringResources.h"
#include <tuple>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        bool SamePlayed(std::optional<seq::PianoRoll::PlayedNote> const& a, std::optional<seq::PianoRoll::PlayedNote> const& b) noexcept
        {
            if (a.has_value() != b.has_value())
            {
                return false;
            }

            return !a.has_value() || (a->Tick == b->Tick && a->Length == b->Length && a->Written == b->Written && a->Number == b->Number);
        }

        // The note's name spelled in the key where it plays, with the octave the roll uses (C3 = 60).
        std::wstring PlayedName(seq::Sequence const& sequence, uint8_t number, int64_t songTick)
        {
            auto const key = seq::SongKeyAt(sequence, songTick);
            return seq::SpellPitchClass(static_cast<uint8_t>(number % 12), key.has_value() ? &*key : nullptr) + std::to_wstring(midiapp::middlec::NoteOctave(number));
        }

        int64_t PlayedBar(seq::Sequence const& sequence, int64_t songTick)
        {
            static std::vector<seq::MeterChange> const fallback{ seq::MeterChange{} };
            return seq::BarPositionAtTick(sequence.Meter.empty() ? fallback : sequence.Meter, songTick).Bar;
        }
    }

    void ClipEditorController::UpdatePlayedNotes() noexcept
    {
        try
        {
            auto const clip = ClipId().empty() ? nullptr : seq::FindClip(App().m_doc, ClipId());
            auto const follows = clip != nullptr && seq::ClipFollowsKey(*clip);
            auto const on = seq::AppSettings::Current().ShowAsPlayed();

            auto const visibility = follows ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;

            if (Widgets().EditorAsPlayedToggle.Visibility() != visibility)
            {
                Widgets().EditorAsPlayedToggle.Visibility(visibility);
            }

            if (follows && Widgets().EditorAsPlayedToggle.IsChecked().GetBoolean() != on)
            {
                Widgets().EditorAsPlayedToggle.IsChecked(on);
            }

            auto const where = follows && on ? EditorPlacement() : std::nullopt;
            int64_t length{ 0 };
            uint64_t pass{ 0 };

            if (where.has_value())
            {
                length = seq::PlacementLength(App().m_doc, *where);
                pass = seq::ShownPlacementPass(*clip, where->Tick, length, App().m_position);
            }

            // While playing, the pass heard, as it's heard (MainWindowLivePreview.cpp). A launched
            // clip shows its own pass, placed or not.
            auto const heard = follows && on && m_heard.has_value() ? &*m_heard : nullptr;
            auto shown = where;

            if (heard != nullptr && heard->Launched && !shown.has_value())
            {
                shown.emplace();
                shown->ClipId = clip->Id;
            }

            if (heard != nullptr && shown.has_value())
            {
                pass = heard->Pass;
            }

            auto const live = heard != nullptr && shown.has_value() ? &heard->Context : nullptr;

            auto key = !shown.has_value() ? std::wstring{} :
                std::to_wstring(App().m_version) + L"|" + ClipId() + L"|" + TrackId() + L"|" + std::to_wstring(shown->Tick) + L"|" +
                std::to_wstring(length) + L"|" + std::to_wstring(pass) + (live != nullptr ? L"|heard " + std::to_wstring(m_heardStamp) : std::wstring{});

            if (key == m_playedKey)
            {
                return;
            }

            auto const hadNotes = !m_playedKey.empty();
            m_playedKey = std::move(key);
            m_playedNotes.clear();
            m_playedHover.reset();
            m_playedSeveral = false;
            m_roll.SetPlayedLabel(std::nullopt, {});

            std::vector<std::wstring> labels;
            if (shown && clip->Kind == seq::ClipKind::Pattern && !clip->Pattern->Lanes.empty())
            {
                auto const pitches = seq::PlayedPatternSteps(App().m_doc, *clip, *shown, pass, live);
                for (auto const& step : clip->Pattern->Lanes.front().Steps)
                {
                    if (step.Index >= pitches.size()) { continue; }
                    auto const& played = pitches[step.Index];
                    if (played.empty() || (played.size() == 1 && played.front() == step.Note)) { continue; }
                    labels.resize(pitches.size());
                    auto& label = labels[step.Index];
                    for (auto number : played)
                    {
                        if (!label.empty()) { label += L", "; }
                        label += seq::PlainNoteName(number % 12) + std::to_wstring(midiapp::middlec::NoteOctave(number));
                    }
                }
            }
            else if (shown && clip->Kind == seq::ClipKind::Notes)
            {
                m_playedPassStart = live != nullptr && live->PassStart.has_value() ? *live->PassStart :
                    shown->Tick + static_cast<int64_t>(pass) * clip->Length;
                auto const numbers = seq::PlayedNumbers(App().m_doc, *clip, m_playedPassStart, live);

                for (size_t i = 0; i < numbers.size() && i < clip->Notes.size(); ++i)
                {
                    auto const& note = clip->Notes[i];

                    if (numbers[i] != note.Number)
                    {
                        m_playedNotes.push_back(seq::PianoRoll::PlayedNote{ note.Tick, note.Length, note.Number, numbers[i] });
                    }
                }

                // The bar goes in the label when the clip plays in more than one place.
                size_t placements{ 0 };

                seq::ForEachTrack(App().m_doc, [&](seq::Track const& track, size_t)
                {
                    for (auto const& placement : track.Timeline)
                    {
                        if (placement.ClipId == clip->Id)
                        {
                            ++placements;
                        }
                    }

                    return placements < 2;
                });

                m_playedSeveral = placements > 1 || (clip->Loop && length > clip->Length);
            }

            m_roll.SetPlayed(m_playedNotes);
            m_pattern.SetPlayedLabels(std::move(labels));
            UpdatePatternPlayedText();

            // The inspector says how a selected note plays, so it follows a new pass while playing.
            if (hadNotes && clip && clip->Kind == seq::ClipKind::Notes && m_roll.Selection().size() == 1)
            {
                EditorQueue().TryEnqueue([weak = WeakEditor()]()
                {
                    if (auto s = weak.get(); s && !s->EditorShowsPattern() && !s->EditorShowsGenerator())
                    {
                        s->UpdateNoteInspector();
                    }
                });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to work out how the notes play.")
    }

    void ClipEditorController::UpdatePatternPlayedText()
    {
        if (!m_patternPlayedText) { return; }
        auto const label = m_pattern.PlayedLabel(m_pattern.SelectedStep());
        m_patternPlayedText.Visibility(label.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        if (!label.empty()) { m_patternPlayedText.Text(res::FormatString(L"RollPlaysAsFormat", std::wstring{ label })); }
    }

    _Use_decl_annotations_
    uint64_t ClipEditorController::GeneratorDrawingVariation(seq::Clip const& clip, uint64_t pass) const
    {
        if (App().m_engine && App().m_engine->IsPlaying())
        {
            // The pass heard plays what a frozen generator played then, from the heard record,
            // unless more were frozen than the record keeps.
            if (HeardContext(clip, pass) != nullptr && !m_heardFrozenMore)
            {
                return m_heardFrozen.value_or(pass);
            }

            return App().m_engine->FrozenPass(clip.Id).value_or(pass);
        }
        return pass;
    }

    _Use_decl_annotations_
    std::vector<seq::Note> const& ClipEditorController::GeneratorPassNotes(seq::Clip const& clip, uint64_t pass, uint64_t variation,
        seq::LivePlayContext const* like)
    {
        if (GeneratorInputUnavailable(clip))
        {
            static std::vector<seq::Note> const none{};
            return none;
        }

        auto const where = EditorPlacement();
        auto const id = where ? where->RuntimeId : seq::NoPlacementId;
        auto const live = like != nullptr ? like : HeardContext(clip, pass);
        auto const heard = live != nullptr ? std::optional<seq::LivePlayContext>{ *live } : std::nullopt;
        for (auto const& drawn : m_drawnPasses)
        {
            if (drawn.Document == App().m_document.Id() && drawn.Version == App().m_version && drawn.ClipId == clip.Id && drawn.Placement == id &&
                drawn.Pass == pass && drawn.Variation == variation && drawn.Heard == heard) { return drawn.Notes; }
        }
        auto notes = seq::GeneratorDrawingNotes(App().m_doc, clip, where, pass, variation, live);
        // The four visible chance-melody passes and their predecessor.
        if (m_drawnPasses.size() >= 5) { m_drawnPasses.pop_front(); }
        m_drawnPasses.push_back({ clip.Id, id, App().m_document.Id(), App().m_version, pass, variation, heard, std::move(notes) });
        return m_drawnPasses.back().Notes;
    }

    _Use_decl_annotations_
    canvasXaml::CanvasControl ClipEditorController::MakeGeneratorPassRoll(seq::Clip const& clip, controls::TextBlock const& caption,
        std::optional<uint64_t> row, controls::TextBlock const& changes)
    {
        auto const color = ClipColor(clip);
        auto roll = MakeGeneratorCanvas([weak = WeakEditor(), clipId = clip.Id, color, caption, changes, row,
            key = std::optional<std::tuple<uint64_t, seq::PlacementId, uint64_t, uint64_t, uint64_t, uint64_t, bool>>{}, notes = std::vector<seq::RollNote>{},
            low = uint8_t{}, high = uint8_t{}](canvas::CanvasDrawingSession const& ds, float width, float height) mutable
        {
            auto s = weak.get();
            auto const found = s && s->ClipId() == clipId ? seq::FindClip(s->App().m_doc, clipId) : nullptr;
            if (!found || !found->Generator) { return; }
            auto const current = s->GeneratorTimelinePass(*found);
            auto const pass = row ? current - current % 4 + *row : current;
            auto const where = s->EditorPlacement();
            auto const span = where ? seq::PlacementDrawingPass(*found, *where, pass) : std::nullopt;
            auto const variation = s->GeneratorDrawingVariation(*found, pass);
            auto const previousVariation = row && pass ? s->GeneratorDrawingVariation(*found, pass - 1) : 0;
            auto const unavailable = s->GeneratorInputUnavailable(*found);

            // The pass heard is drawn as it's heard, and the one before it with the same live
            // transpose and chord, so New notes counts only what the generator changed.
            auto const live = s->HeardContext(*found, pass);
            auto before = live != nullptr ? std::optional<seq::LivePlayContext>{ *live } : std::nullopt;
            if (before && before->PassStart) { *before->PassStart -= found->Length; }

            auto const next = std::tuple{ s->App().m_version, where ? where->RuntimeId : seq::NoPlacementId, pass, variation, previousVariation,
                live != nullptr ? s->m_heardStamp : 0, unavailable };
            if (key != next)
            {
                std::vector<std::pair<int64_t, uint8_t>> previous;
                if (row && pass && (!where || span))
                {
                    for (auto const& n : s->GeneratorPassNotes(*found, pass - 1, previousVariation, before ? &*before : nullptr))
                    {
                        previous.emplace_back(n.Tick, n.Number);
                    }
                    std::sort(previous.begin(), previous.end());
                }
                notes.clear();
                low = found->Generator->LowNote;
                high = found->Generator->HighNote;
                size_t fresh{};
                for (auto const& n : s->GeneratorPassNotes(*found, pass, variation))
                {
                    auto const changed = row && pass && !std::binary_search(previous.begin(), previous.end(), std::pair{ n.Tick, n.Number });
                    notes.push_back({ n.Tick, n.Length, n.Number, n.Velocity, changed });
                    fresh += changed ? 1 : 0;
                    low = std::min(low, n.Number);
                    high = std::max(high, n.Number);
                }
                low = static_cast<uint8_t>(std::max(0, low - 1));
                high = static_cast<uint8_t>(std::min(127, high + 1));
                caption.Text(unavailable ? res::GetString(L"GeneratorInputUnavailable") :
                    span ? res::FormatString(L"GeneratorPlacedPassFormat", pass + 1, PlayedBar(s->App().m_doc, span->Start)) :
                    res::FormatString(where ? L"GeneratorMissingPassFormat" : L"GeneratorUnplacedPassFormat", pass + 1));
                if (changes)
                {
                    changes.Text(unavailable || !row || (where && !span) || !pass ? winrt::hstring{} :
                        res::FormatString(fresh == 1 ? L"GeneratorNewNoteOne" : L"GeneratorNewNotesFormat", fresh));
                }
                key = next;
            }
            auto const& meter = seq::MeterAtTick(s->App().m_doc.Meter, span ? span->Start : 0);
            auto const pos = s->App().m_position;
            auto const head = s->PlayingGeneratorStep(*found) >= 0 && current == pass ?
                (span ? (pos >= span->Start && pos - span->Start < span->Length ? pos - span->Start : -1) :
                    (!where ? s->m_editorPlayhead : -1)) : -1;
            seq::DrawRoll(ds, width, height, notes, found->Length, seq::TicksPerBar(meter), seq::TicksPerBeat(meter),
                low, high, found->Generator->Type == seq::GeneratorType::Words ? 0.0f : 34.0f, color, head, s->App().m_palette);
        });
        automation::AutomationProperties::SetName(roll, res::GetString(L"GeneratorPassNotes"));
        automation::AutomationProperties::SetLabeledBy(roll, caption);
        return roll;
    }

    _Use_decl_annotations_
    std::optional<std::wstring> ClipEditorController::PlaysAsText(seq::Note const& note) noexcept
    {
        try
        {
            UpdatePlayedNotes();

            for (auto const& played : m_playedNotes)
            {
                if (played.Tick == note.Tick && played.Length == note.Length && played.Written == note.Number)
                {
                    auto const songTick = m_playedPassStart + played.Tick;
                    auto const name = PlayedName(App().m_doc, played.Number, songTick);
                    auto const bar = PlayedBar(App().m_doc, songTick);
                    return std::wstring{ res::FormatString(L"NotePlaysAtFormat", name, bar) };
                }
            }
        }
        catch (...)
        {
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    void ClipEditorController::UpdatePlayedHover(foundation::Point point) noexcept
    {
        try
        {
            auto const hit = m_roll.HasClip() ? m_roll.PlayedNoteAt(point) : std::nullopt;

            if (SamePlayed(hit, m_playedHover))
            {
                return;
            }

            m_playedHover = hit;

            if (!hit.has_value())
            {
                m_roll.SetPlayedLabel(std::nullopt, {});
            }
            else
            {
                auto const songTick = m_playedPassStart + hit->Tick;
                auto const name = PlayedName(App().m_doc, hit->Number, songTick);
                auto const bar = PlayedBar(App().m_doc, songTick);

                // Which placement, by the bar it plays in, when the clip plays in more than one.
                m_roll.SetPlayedLabel(hit, m_playedSeveral ? res::FormatString(L"RollPlaysAsAtFormat", name, bar) : res::FormatString(L"RollPlaysAsFormat", name));
            }

            if (m_editorCanvas != nullptr)
            {
                m_editorCanvas.Invalidate();
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorAsPlayedClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const checked = Widgets().EditorAsPlayedToggle.IsChecked();
            seq::AppSettings::Current().ShowAsPlayed(checked != nullptr && checked.GetBoolean());
            m_playedKey = L"-";
            UpdatePlayedNotes();
            if (!EditorShowsPattern()) { UpdateNoteInspector(); }
            InvalidateEditor();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show or hide the notes as played.")
    }
}
