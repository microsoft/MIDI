// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Clip editor editing (#1378), in the piano roll's Select menu:
//
// - Notes before the playhead, and notes after it. A note counts by where it starts: one that
//   starts before the playhead is before it, even when it's still sounding there, and one that
//   starts right on the playhead is after it. Both look at the whole clip and replace the
//   selection.
// - By pitch range: the notes from one note number to another, picked from the selection when
//   there is one, the way By velocity picks.
// - Change selected notes: velocity, length, start and pitch, each kept, set, added to, scaled
//   or randomized, as one undo step. The math is seq::ChangeNotes in NoteTools.cpp.
// - Move to another track: the selected notes keep their place in the song, in a clip the other
//   track already plays there or in a new one (seq::PlanNoteMove). One undo step for both tracks.
//
// Dragging a note's left edge, the other part of #1378, is in PianoRoll.cpp.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "DialogParts.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        controls::TextBlock HelpText(winrt::hstring const& text, media::Brush const& brush)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.FontSize(12);
            block.Foreground(brush);
            return block;
        }

        void Describe(xaml::FrameworkElement const& element, winrt::hstring const& name, winrt::hstring const& tip)
        {
            automation::AutomationProperties::SetName(element, name);
            controls::ToolTipService::SetToolTip(element, winrt::box_value(tip));
        }

        double BoxValue(controls::NumberBox const& box, double fallback) noexcept
        {
            auto const value = box.Value();
            return std::isfinite(value) ? value : fallback;
        }

        // The limits and the first amount of each way to change each value, in the order of
        // ChangeNotesSettings: velocity, length, start, pitch.
        struct AmountRange
        {
            double Minimum;
            double Maximum;
            double Start;
        };

        AmountRange RangeFor(size_t field, seq::ChangeHow how, int64_t clipLength) noexcept
        {
            auto const clip = static_cast<double>(std::max<int64_t>(1, clipLength));
            constexpr double Bar = static_cast<double>(seq::TicksPerQuarterNote * 4);

            switch (field)
            {
            case 0:
                switch (how)
                {
                case seq::ChangeHow::Set: return { 1, 127, 100 };
                case seq::ChangeHow::Add: return { -126, 126, 10 };
                case seq::ChangeHow::Scale: return { 0, 400, 100 };
                default: return { 0, 127, 10 };
                }
            case 1:
                switch (how)
                {
                case seq::ChangeHow::Set: return { 1, Bar * 64, 240 };
                case seq::ChangeHow::Add: return { -Bar * 16, Bar * 16, 120 };
                case seq::ChangeHow::Scale: return { 1, 1000, 100 };
                default: return { 0, Bar * 4, 60 };
                }
            case 2:
                switch (how)
                {
                case seq::ChangeHow::Set: return { 0, clip - 1, 0 };
                case seq::ChangeHow::Add: return { -clip, clip, 240 };
                case seq::ChangeHow::Scale: return { 0, 1000, 100 };
                default: return { 0, Bar, 30 };
                }
            default:
                switch (how)
                {
                case seq::ChangeHow::Set: return { 0, 127, 60 };
                case seq::ChangeHow::Add: return { -127, 127, 12 };
                case seq::ChangeHow::Scale: return { 0, 400, 100 };
                default: return { 0, 24, 2 };
                }
            }
        }
    }

    // ---------------------------------------------------------------- before and after the playhead

    std::optional<int64_t> ClipEditorController::RollPlayheadTick() const noexcept
    {
        try
        {
            if (auto const playhead = m_roll.Playhead(); playhead >= 0)
            {
                return playhead;
            }

            // Outside the clip: from where the clip starts on the timeline, so everything can be
            // before or after it.
            if (auto const where = EditorPlacement(); where.has_value())
            {
                return App().m_position - where->Tick;
            }
        }
        catch (...)
        {
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    void ClipEditorController::SelectNotesAroundPlayhead(bool before) noexcept
    {
        try
        {
            auto const playhead = RollPlayheadTick();

            if (!playhead.has_value())
            {
                return;
            }

            seq::SelectSettings settings{};
            settings.Kind = before ? seq::SelectKind::StartsBefore : seq::SelectKind::StartsFrom;
            settings.Tick = *playhead;
            SelectNotesWith(settings);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select the notes around the playhead.")
    }

    // ---------------------------------------------------------------- by pitch range

    winrt::fire_and_forget ClipEditorController::ShowSelectPitchRangeAsync()
    {
        auto strong = KeepEditor();

        try
        {
            if (seq::FindClip(App().m_doc, ClipId()) == nullptr)
            {
                co_return;
            }

            controls::StackPanel panel{};
            panel.Spacing(10);
            panel.Children().Append(HelpText(res::GetString(L"SelectPitchHelp"), App().BrushFor(App().m_palette.Text2)));

            auto const noteBox = [&](wchar_t const* headerKey, wchar_t const* tipKey, double value)
            {
                controls::StackPanel row{};
                row.Orientation(controls::Orientation::Horizontal);
                row.Spacing(12);

                controls::NumberBox box{};
                box.Header(winrt::box_value(res::GetString(headerKey)));
                Describe(box, res::GetString(headerKey), res::GetString(tipKey));
                box.Minimum(0);
                box.Maximum(127);
                box.SmallChange(1);
                box.LargeChange(12);
                box.Value(std::clamp(value, 0.0, 127.0));
                box.Width(130);
                midiapp::UseTouchSpinButtons(box);

                controls::TextBlock name{};
                name.VerticalAlignment(xaml::VerticalAlignment::Bottom);
                name.Margin(xaml::Thickness{ 0, 0, 0, 6 });
                name.Text(winrt::hstring{ seq::NoteLabel(static_cast<uint8_t>(std::clamp(std::lround(box.Value()), 0L, 127L))) });

                box.ValueChanged([name](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                {
                    try
                    {
                        auto const value = std::isfinite(args.NewValue()) ? std::lround(args.NewValue()) : 0L;
                        name.Text(winrt::hstring{ seq::NoteLabel(static_cast<uint8_t>(std::clamp(value, 0L, 127L))) });
                    }
                    catch (...)
                    {
                    }
                });

                row.Children().Append(box);
                row.Children().Append(name);
                panel.Children().Append(row);
                return box;
            };

            auto const from = noteBox(L"SelectPitchFrom", L"SelectPitchFromTip", m_selectPitch.Low);
            auto const to = noteBox(L"SelectPitchTo", L"SelectPitchToTip", m_selectPitch.High);

            controls::ContentDialog dialog{};
            auto const checkTarget = CheckClipEditorDialog(false);
            dialog.XamlRoot(Widgets().EditorPanel.XamlRoot());
            dialog.Title(winrt::box_value(res::GetString(L"SelectPitchTitle")));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"NoteToolSelect"));
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);

            if (co_await dialog.ShowAsync() != controls::ContentDialogResult::Primary)
            {
                co_return;
            }

            if (!checkTarget()) { co_return; }
            m_selectPitch.Kind = seq::SelectKind::PitchRange;
            m_selectPitch.Low = std::round(std::clamp(BoxValue(from, 0.0), 0.0, 127.0));
            m_selectPitch.High = std::round(std::clamp(BoxValue(to, 127.0), 0.0, 127.0));
            SelectNotesWith(m_selectPitch);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select notes by pitch.")
    }

    // ---------------------------------------------------------------- change selected notes

    winrt::fire_and_forget ClipEditorController::ShowChangeNotesAsync()
    {
        auto strong = KeepEditor();

        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || m_roll.Selection().empty())
            {
                co_return;
            }

            auto const clipLength = clip->Length;
            auto settings = m_changeNotes;

            std::array<seq::ChangeField*, 4> const fields{ &settings.Velocity, &settings.Length, &settings.Start, &settings.Pitch };
            std::array<wchar_t const*, 4> const fieldKeys{ L"ChangeNotesVelocity", L"ChangeNotesLength", L"ChangeNotesStart", L"ChangeNotesPitch" };
            std::array<wchar_t const*, 5> const howKeys{ L"ChangeHowKeep", L"ChangeHowSet", L"ChangeHowAdd", L"ChangeHowScale", L"ChangeHowRandomize" };

            controls::StackPanel panel{};
            panel.Spacing(10);
            panel.Children().Append(HelpText(res::GetString(L"ChangeNotesHelp"), App().BrushFor(App().m_palette.Text2)));

            std::array<controls::ComboBox, 4> hows{ nullptr, nullptr, nullptr, nullptr };
            std::array<controls::NumberBox, 4> amounts{ nullptr, nullptr, nullptr, nullptr };

            for (size_t i = 0; i < fields.size(); ++i)
            {
                std::wstring const fieldName{ res::GetString(fieldKeys[i]) };

                controls::Grid row{};
                row.ColumnSpacing(12);

                for (auto const width : { 120.0, 150.0, 130.0, 80.0 })
                {
                    controls::ColumnDefinition column{};
                    column.Width(xaml::GridLength{ width, xaml::GridUnitType::Pixel });
                    row.ColumnDefinitions().Append(column);
                }

                controls::TextBlock label{};
                label.Text(winrt::hstring{ fieldName });
                label.VerticalAlignment(xaml::VerticalAlignment::Center);
                label.TextWrapping(xaml::TextWrapping::Wrap);
                dialogparts::PlaceIn(row, label, 0);

                controls::ComboBox how{};
                how.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                Describe(how, res::FormatString(L"ChangeNotesHowFormat", fieldName), res::GetString(L"ChangeNotesHowTip"));

                for (auto const key : howKeys)
                {
                    midiapp::AppendChoice(how.Items(), res::GetString(key));
                }

                controls::NumberBox amount{};
                Describe(amount, res::FormatString(L"ChangeNotesAmountFormat", fieldName), res::GetString(L"ChangeNotesAmountTip"));
                amount.SmallChange(1);
                amount.LargeChange(i == 0 || i == 3 ? 12 : static_cast<double>(seq::TicksPerQuarterNote));
                midiapp::UseTouchSpinButtons(amount);

                // The note's name beside a pitch, so a number like 60 reads as C3.
                controls::TextBlock name{};
                name.VerticalAlignment(xaml::VerticalAlignment::Center);
                dialogparts::PlaceIn(row, name, 3);

                auto const field = *fields[i];
                auto const range = RangeFor(i, field.How, clipLength);
                amount.Minimum(range.Minimum);
                amount.Maximum(range.Maximum);
                amount.Value(field.How == seq::ChangeHow::Keep ? range.Start : std::clamp(field.Amount, range.Minimum, range.Maximum));
                amount.IsEnabled(field.How != seq::ChangeHow::Keep);
                how.SelectedIndex(static_cast<int32_t>(field.How));

                auto const isPitch = i == 3;

                // The list and the box hold each other and the name only weakly, so none of them
                // keeps the others alive after the dialog closes.
                auto const showName = [isPitch](controls::ComboBox const& list, controls::NumberBox const& box, controls::TextBlock const& shown)
                {
                    auto const setTo = list.SelectedIndex() == static_cast<int32_t>(seq::ChangeHow::Set);
                    auto const value = std::isfinite(box.Value()) ? std::lround(box.Value()) : 0L;
                    shown.Text(isPitch && setTo ? winrt::hstring{ seq::NoteLabel(static_cast<uint8_t>(std::clamp(value, 0L, 127L))) } : winrt::hstring{});
                };

                showName(how, amount, name);

                how.SelectionChanged([i, clipLength, showName, weakAmount = winrt::make_weak(amount), weakName = winrt::make_weak(name)](foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const&)
                {
                    try
                    {
                        auto const box = weakAmount.get();
                        auto const shown = weakName.get();

                        if (box == nullptr || shown == nullptr)
                        {
                            return;
                        }

                        auto const list = sender.as<controls::ComboBox>();
                        auto const chosen = static_cast<seq::ChangeHow>(std::clamp(list.SelectedIndex(), 0, 4));
                        auto const limits = RangeFor(i, chosen, clipLength);
                        box.Minimum(limits.Minimum);
                        box.Maximum(limits.Maximum);
                        box.Value(limits.Start);
                        box.IsEnabled(chosen != seq::ChangeHow::Keep);
                        showName(list, box, shown);
                    }
                    catch (...)
                    {
                    }
                });

                amount.ValueChanged([showName, weakHow = winrt::make_weak(how), weakName = winrt::make_weak(name)](controls::NumberBox const& box, controls::NumberBoxValueChangedEventArgs const&)
                {
                    try
                    {
                        auto const list = weakHow.get();
                        auto const shown = weakName.get();

                        if (list != nullptr && shown != nullptr)
                        {
                            showName(list, box, shown);
                        }
                    }
                    catch (...)
                    {
                    }
                });

                dialogparts::PlaceIn(row, how, 1);
                dialogparts::PlaceIn(row, amount, 2);
                panel.Children().Append(row);

                hows[i] = how;
                amounts[i] = amount;
            }

            controls::ContentDialog dialog{};
            auto const checkTarget = CheckClipEditorDialog(true);
            dialog.XamlRoot(Widgets().EditorPanel.XamlRoot());
            dialog.Title(winrt::box_value(res::GetString(L"ChangeNotesTitle")));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"ChangeNotesApply"));
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);

            auto const result = co_await dialog.ShowAsync();

            if (result != controls::ContentDialogResult::Primary || !checkTarget())
            {
                co_return;
            }

            for (size_t i = 0; i < fields.size(); ++i)
            {
                auto const index = std::clamp(hows[i].SelectedIndex(), 0, 4);
                fields[i]->How = static_cast<seq::ChangeHow>(index);
                fields[i]->Amount = BoxValue(amounts[i], 0.0);
            }

            // The clip as it is now, in case it changed while the dialog was open.
            auto const now = seq::FindClip(App().m_doc, ClipId());

            if (now == nullptr || m_roll.Selection().empty())
            {
                co_return;
            }

            settings.ClipLength = now->Length;
            m_changeNotes = settings;

            // A new seed each time, like Try again in Humanize, so randomizing twice changes the
            // notes twice. The same seed and settings always give the same result.
            ++m_changeNotes.Seed;

            ApplyNoteToolResult(std::wstring{ res::GetString(L"UndoChangeNotes") }, seq::ChangeNotes(m_roll.Selection(), settings));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the selected notes.")
    }

    // ---------------------------------------------------------------- move to another track

    winrt::fire_and_forget ClipEditorController::ShowMoveNotesToTrackAsync()
    {
        auto strong = KeepEditor();

        try
        {
            if (seq::FindClip(App().m_doc, ClipId()) == nullptr || m_roll.Selection().empty())
            {
                co_return;
            }

            if (!EditorPlacement().has_value())
            {
                App().ShowMessage(res::GetString(L"MoveNotesNeedsTimeline"));
                co_return;
            }

            std::vector<std::wstring> ids{};
            controls::ComboBox tracks{};
            Describe(tracks, res::GetString(L"MoveNotesTrack"), res::GetString(L"MoveNotesTrackTip"));
            tracks.Header(winrt::box_value(res::GetString(L"MoveNotesTrack")));
            tracks.MinWidth(260);

            seq::ForEachTrack(App().m_doc, [&](seq::Track const& track, size_t)
            {
                if (!track.IsFolder && track.Id != TrackId())
                {
                    ids.push_back(track.Id);
                    midiapp::AppendChoice(tracks.Items(), winrt::hstring{ track.Name });
                }

                return true;
            });

            if (ids.empty())
            {
                App().ShowMessage(res::GetString(L"MoveNotesNoTracks"));
                co_return;
            }

            tracks.SelectedIndex(0);

            controls::StackPanel panel{};
            panel.Spacing(10);
            panel.Children().Append(HelpText(res::GetString(L"MoveNotesHelp"), App().BrushFor(App().m_palette.Text2)));
            panel.Children().Append(tracks);

            controls::ContentDialog dialog{};
            auto const checkTarget = CheckClipEditorDialog(true);
            dialog.XamlRoot(Widgets().EditorPanel.XamlRoot());
            dialog.Title(winrt::box_value(res::GetString(L"MoveNotesTitle")));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"MoveNotesApply"));
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);

            if (co_await dialog.ShowAsync() != controls::ContentDialogResult::Primary)
            {
                co_return;
            }

            if (!checkTarget()) { co_return; }
            auto const index = tracks.SelectedIndex();

            if (index >= 0 && static_cast<size_t>(index) < ids.size())
            {
                MoveSelectionToTrack(ids[static_cast<size_t>(index)]);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to choose a track for the notes.")
    }

    _Use_decl_annotations_
    void ClipEditorController::MoveSelectionToTrack(std::wstring const& trackId) noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());
            auto const target = seq::FindTrack(App().m_doc, trackId);
            auto const where = EditorPlacement();
            auto const selection = m_roll.Selection();

            if (clip == nullptr || target == nullptr || target->IsFolder || trackId == TrackId() || selection.empty())
            {
                return;
            }

            if (!where.has_value())
            {
                App().ShowMessage(res::GetString(L"MoveNotesNeedsTimeline"));
                return;
            }

            auto plan = seq::PlanNoteMove(App().m_doc, *target, selection, where->Tick);
            std::wstring const targetName{ target->Name };
            std::wstring const newName{ res::FormatString(L"MovedNotesClipNameFormat", clip->Name) };
            auto const origin = clip->Origin;

            // The pointers into the sequence aren't used after this: it's about to change.
            seq::ChangeList changes{};
            auto notesOut = seq::MakeNoteChange(ClipId(), selection, {});
            notesOut->Apply(App().m_doc);
            changes.push_back(std::move(notesOut));

            if (!plan.ClipId.empty())
            {
                auto notesIn = seq::MakeNoteChange(plan.ClipId, {}, plan.Notes);
                notesIn->Apply(App().m_doc);
                changes.push_back(std::move(notesIn));
            }
            else
            {
                auto made = seq::MakeNotesClip(newName, plan.NewClipLength);
                made.Origin = origin;
                made.Notes = std::move(plan.Notes);
                seq::SortClip(made);

                auto const tracksBefore = App().TracksBeforeEdit();
                changes.push_back(seq::MakeClipPresenceChange(made, true));

                seq::Placement placement{};
                placement.ClipId = made.Id;
                placement.Tick = plan.ClipSongTick;
                App().m_doc.Clips.push_back(std::move(made));

                if (auto const track = seq::FindTrack(App().m_doc, trackId); track != nullptr)
                {
                    auto const at = std::upper_bound(track->Timeline.begin(), track->Timeline.end(), placement.Tick,
                        [](int64_t tick, seq::Placement const& other) { return tick < other.Tick; });
                    track->Timeline.insert(at, std::move(placement));
                }

                changes.push_back(App().TracksChange(tracksBefore));
            }

            m_roll.ClearSelection();
            if (!App().Commit(std::wstring{ res::GetString(L"UndoMoveNotesToOtherTrack") }, std::move(changes)))
            {
                m_roll.SetSelection(selection);
                UpdateNoteInspector();
                InvalidateEditor();
                return;
            }

            RefreshEditor();
            App().InvalidateArrange();
            App().ShowMessage(selection.size() == 1 ? res::FormatString(L"MovedNoteToOtherTrackFormat", targetName)
                : res::FormatString(L"MovedNotesToOtherTrackFormat", selection.size(), targetName));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to move the notes to another track.")
    }
}
