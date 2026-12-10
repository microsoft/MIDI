// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "StringResources.h"

#include <limits>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double MinimumEditorHeight = 140.0;
        constexpr double MinimumArrangeHeight = 220.0;
        constexpr auto DoubleClickTime = std::chrono::milliseconds{ 450 };

        // "41,287 (63%)": the value as stored or as MIDI 1.0, with how loud that is.
        std::wstring VelocityText(uint16_t velocity, seq::ValueDisplay display)
        {
            auto const percent = static_cast<int32_t>(std::lround(static_cast<double>(velocity) * 100.0 / 65535.0));

            switch (display)
            {
            case seq::ValueDisplay::Midi1:
                return std::format(L"{} ({}%)", seq::ScaleDown(velocity, 16, 7), percent);

            case seq::ValueDisplay::Percent:
                return std::format(L"{:.1f}%", static_cast<double>(velocity) * 100.0 / 65535.0);

            default:
            {
                auto digits = std::to_wstring(velocity);

                for (auto at = static_cast<int32_t>(digits.size()) - 3; at > 0; at -= 3)
                {
                    digits.insert(static_cast<size_t>(at), 1, L',');
                }

                return std::format(L"{} ({}%)", digits, percent);
            }
            }
        }
    }

    _Use_decl_annotations_
    void MainWindow::OpenClipInEditor(std::wstring clipId, std::wstring trackId, seq::PlacementId placement) noexcept
    {
        auto stage = L"finishPreviousEdit";
        seq::TraceOperation(L"clip.openEditor", L"begin");
        try
        {
            auto const owner = get_strong();
            // Words still being typed into the clip that's open now are kept before it changes.
            if (m_editorClipId != clipId)
            {
                FlushGeneratorText();
            }

            if (m_clipEditors.Document() != m_document.Id())
            {
                m_clipEditors.Reset(m_document.Id());
            }
            auto const changed = m_editorClipId != clipId;
            if (changed) { SaveClipEditorView(); }

            stage = L"openTarget";
            auto const problem = m_clipEditors.Open(m_doc, { m_document.Id(), clipId, trackId, placement });
            if (problem != seq::StaleReason::None)
            {
                auto const result = seq::CommandStale(problem);
                MIDIAPP_LOG_INFO(seq::DescribeForLog(L"clip.openEditor", result).c_str());
                ShowMessage(res::GetString(result.MessageKey));
                return;
            }
            auto const navigation = m_editorNavigation;
            if (changed) { StopEditorPreview(); }
            auto const opened = m_clipEditors.Capture(m_document.Id(), clipId);
            trackId = opened.Context.TrackId;

            // Replacing shell content can synchronously navigate again. The legacy widgets still show
            // the previous clip, so its ids stay until those widgets show this one.
            stage = L"reconcilePanes";
            ReconcileClipEditorPanes();
            if (navigation != m_editorNavigation || !m_clipEditors.FindTarget(opened)) { return; }

            // Only publishing a target supersedes an outer navigation. An aborted Open must not
            // suppress an outer Close's widget cleanup.
            m_editorClipId = std::move(clipId);
            m_editorTrackId = std::move(trackId);
            auto const publishedNavigation = ++m_editorNavigation;

            stage = L"refreshLegacyView";
            EditorPanel().Visibility(xaml::Visibility::Visible);

            if (changed)
            {
                RestoreClipEditorView();
            }
            else
            {
                RefreshEditor();
            }

            if (m_closing || publishedNavigation != m_editorNavigation || !m_clipEditors.FindTarget(opened)) { return; }
            try
            {
                stage = L"publishTarget";
                auto publish = m_publishClipEditorPane;
                if (publish) { publish(opened); }
                seq::TraceOperation(L"clip.openEditor", L"publicationReturned");
            }
            catch (winrt::hresult_error const& ex)
            {
                seq::TraceOperationFailure(L"clip.openEditor", stage, static_cast<HRESULT>(ex.code()));
                MIDIAPP_LOG_HRESULT_EXCEPTION(ex, L"Unable to publish a clip editor target to the shell.");
            }
            catch (...)
            {
                seq::TraceOperationFailure(L"clip.openEditor", stage, LOG_CAUGHT_EXCEPTION());
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            seq::TraceOperationFailure(L"clip.openEditor", stage, static_cast<HRESULT>(ex.code()));
            MIDIAPP_LOG_HRESULT_EXCEPTION(ex, L"Unable to open a clip in the editor.");
        }
        catch (...)
        {
            seq::TraceOperationFailure(L"clip.openEditor", stage, LOG_CAUGHT_EXCEPTION());
        }
    }

    void MainWindow::CloseEditor() noexcept
    {
        try
        {
            FlushGeneratorText();
            StopEditorPreview();

            if (m_auditioning.has_value())
            {
                AuditionNote(*m_auditioning, false);
                m_auditioning.reset();
            }

            // Clear the ids first, so no save during the shell update can write the closed widgets to
            // a tab, including one reopened for the same clip.
            auto const closed = m_clipEditors.Close(m_document.Id(), m_editorClipId);
            m_editorClipId.clear();
            m_editorTrackId.clear();
            auto const navigation = ++m_editorNavigation;
            if (closed) { ReconcileClipEditorPanes(); }
            if (navigation != m_editorNavigation) { return; }
            m_roll.SetClip(nullptr, seq::Color{});
            m_pattern.SetClip(nullptr, seq::Color{});
            m_clipLanes.SetClip(nullptr, seq::Color{});

            // The mixer keeps the panel while it's shown.
            EditorPanel().Visibility(MixerShown() ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the editor.")
    }

    void ClipEditorController::RefreshEditor() noexcept
    {
        try
        {
            if (ClipId().empty())
            {
                return;
            }

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr)
            {
                CloseEditor();
                return;
            }

            auto const track = EditorTrack();
            auto const color = clip->Color.has_value() ? seq::FromRgb(*clip->Color) : seq::FromRgb(track != nullptr ? track->Color : 0x60CDFF);

            // The clip list may have moved since the last edit, so the editor always gets the
            // clip again from the sequence.
            m_roll.SetClip(clip, color);
            if (m_owner && m_selectionVersion != App().m_version)
            {
                m_selectionVersion = App().m_version;
                auto notes = m_roll.Selection();
                seq::KeepExistingEditorNotes(notes, clip->Notes);
                if (notes.size() != m_roll.Selection().size()) { m_roll.SetSelection(std::move(notes)); }
            }
            m_roll.SetMeter(&App().m_doc.Meter);
            UpdateRollScale(*clip);
            m_pattern.SetClip(clip, color);

            // The lanes under the roll too, so a key pressed before the next drawing finds the clip
            // as it is now, with a selection that's still there.
            m_clipLanes.SetClip(clip->Kind == seq::ClipKind::Notes ? clip : nullptr, color);

            // A change elsewhere in the song can move the clip in memory. Rebind the canvases
            // above, but do not replace a text box while the user is still typing into it.
            if (m_owner && HasFocusedField())
            {
                m_refreshAfterField = true;
                InvalidateEditor();
                return;
            }
            m_refreshAfterField = false;
            UpdateEditorHeader();

            // A generator's drawings go with it.
            if (!EditorShowsGenerator() && (!m_generatorCanvases.empty() || !m_generatorTiles.empty() || m_generatorRecovery.has_value()))
            {
                DropGeneratorRecovery();
                Widgets().GeneratorBody.Children().Clear();
                m_generatorCanvases.clear();
                m_generatorTiles.clear();
                m_generatorFields.clear();
                m_ringRows.clear();
                m_ringCanvas = nullptr;
                m_passCaption = nullptr;
                m_generatorFooter = nullptr;
                m_ringsRoll = nullptr;
                m_ringsRollTitle = nullptr;
            }

            if (EditorShowsPattern())
            {
                UpdatePatternToolbar();
                UpdatePatternInspector();
                UpdatePatternFooter();
            }
            else if (EditorShowsGenerator())
            {
                UpdateGeneratorToolbar();
                UpdateGeneratorPanel();
                UpdateGeneratorInspector();
            }
            else
            {
                UpdateNoteInspector();
            }

            InvalidateEditor();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the editor.")
    }

    seq::Track const* ClipEditorController::EditorTrack() const noexcept
    {
        if (TrackId().empty())
        {
            return nullptr;
        }

        return seq::FindTrack(App().m_doc, TrackId());
    }

    void ClipEditorController::UpdateEditorHeader() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr)
            {
                return;
            }

            auto const track = EditorTrack();
            auto const color = clip->Color.has_value() ? seq::FromRgb(*clip->Color) : seq::FromRgb(track != nullptr ? track->Color : 0x60CDFF);

            Widgets().EditorClipName.Text(winrt::hstring{ clip->Name });

            // The clip's kind in its color: the same symbol as its slot in the launcher.
            auto kindIcon = seq::MakeClipIcon(seq::IconFor(*clip));

            if (auto const font = kindIcon.try_as<controls::FontIcon>())
            {
                font.FontSize(16);
            }

            kindIcon.Foreground(App().BrushFor(color));
            Widgets().EditorKindMark.Content(kindIcon);

            switch (clip->Kind)
            {
            case seq::ClipKind::Pattern:
                Widgets().EditorKindChip.Text(res::GetString(clip->Pattern.has_value() && clip->Pattern->Mode == seq::PatternMode::Melodic ? L"ClipKindPatternMelodic" : L"ClipKindPattern"));
                break;

            case seq::ClipKind::Generator:
                Widgets().EditorKindChip.Text(res::GetString(L"ClipKindGenerator"));
                break;

            default:
                Widgets().EditorKindChip.Text(res::GetString(L"ClipKindNotes"));
                break;
            }

            // A pattern or a generator has its own settings where the notes tools are.
            auto const pattern = clip->Kind == seq::ClipKind::Pattern && clip->Pattern.has_value();
            auto const generator = clip->Kind == seq::ClipKind::Generator && clip->Generator.has_value();
            auto const visible = [](bool show) { return show ? xaml::Visibility::Visible : xaml::Visibility::Collapsed; };

            Widgets().NotesTools.Visibility(visible(!pattern && !generator));
            Widgets().NoteToolbar.Visibility(visible(!pattern && !generator));
            Widgets().PatternTools.Visibility(visible(pattern));
            Widgets().PatternToolbar.Visibility(visible(pattern));
            Widgets().GeneratorTools.Visibility(visible(generator));
            Widgets().PatternActions.Visibility(visible(pattern || generator));

            // A generator has its seed on the right with its own new seed button (comp 4), and its
            // length is in the header already. An arpeggiator only uses a seed for a random order.
            auto const seeded = generator && (clip->Generator->Type != seq::GeneratorType::Arpeggiator || clip->Generator->ArpOrder == seq::ArpeggiatorOrder::Random) &&
                (clip->Generator->Type != seq::GeneratorType::BlockChords || seq::GeneratorUsesSeed(*clip->Generator));
            Widgets().GeneratorSeedTools.Visibility(visible(seeded));
            Widgets().PatternVaryButton.Visibility(visible(pattern));
            Widgets().PatternTemplatesButton.Visibility(visible(pattern));
            Widgets().EditorLengthChipFrame.Visibility(visible(!generator));

            // A pattern's length comes from its steps, so only a notes clip's opens to change.
            Widgets().EditorLengthButton.IsEnabled(!pattern);

            // A Strum's and Block chords' step sits with their patterns. An arpeggiator's is its
            // rate, here in the header next to the length (comp 12).
            auto const arpeggiator = generator && clip->Generator->Type == seq::GeneratorType::Arpeggiator;
            auto const ownStep = generator && (clip->Generator->Type == seq::GeneratorType::Strum || clip->Generator->Type == seq::GeneratorType::BlockChords);
            Widgets().GeneratorStepSizeText.Visibility(visible(!ownStep));
            Widgets().GeneratorStepSizeCombo.Visibility(visible(!ownStep));
            Widgets().GeneratorStepSizeText.Text(res::GetString(arpeggiator ? L"ArpRate" : L"GeneratorEachStep"));
            automation::AutomationProperties::SetName(Widgets().GeneratorStepSizeCombo, res::GetString(arpeggiator ? L"ArpRateName" : L"GeneratorEachStepName"));

            // A generator's settings take the canvas's place. The panel's background lets the
            // canvas show through, so the canvas goes away rather than sitting under it.
            Widgets().GeneratorPanel.Visibility(visible(generator));
            Widgets().EditorCanvasHost.Visibility(visible(!generator));

            // Everything a generator has is in its own panel (comp 4), so it gets the width.
            Widgets().EditorInspector.Visibility(visible(!generator));
            Widgets().EditorInspectorColumn.Width(xaml::GridLength{ generator ? 0.0 : 236.0, xaml::GridUnitType::Pixel });

            // Their headers are full. Their inspectors still show velocity the way chosen here.
            Widgets().ValuesAsLabel.Visibility(visible(!pattern && !generator));
            Widgets().ValuesAsCombo.Visibility(visible(!pattern && !generator));

            if (m_editorCanvas != nullptr)
            {
                automation::AutomationProperties::SetName(m_editorCanvas, res::GetString(pattern ? L"PatternCanvasName" : L"EditorCanvasName"));
                automation::AutomationProperties::SetHelpText(m_editorCanvas, pattern ? winrt::hstring{} : res::GetString(L"EditorCanvasHelp"));
            }

            // Bars and beats, in the meter at the start.
            auto const& meter = App().m_doc.Meter.empty() ? seq::MeterChange{} : App().m_doc.Meter.front();
            auto const perBar = seq::TicksPerBar(meter);
            auto const perBeat = seq::TicksPerBeat(meter);
            auto const bars = clip->Length / perBar;
            auto const beats = (clip->Length % perBar) / perBeat;

            winrt::hstring length{};

            if (beats == 0)
            {
                length = res::FormatString(bars == 1 ? L"ClipLengthOneBarFormat" : L"ClipLengthBarsFormat", bars);
            }
            else
            {
                length = res::FormatString(L"ClipLengthBarsBeatsFormat", bars, beats);
            }

            if (clip->Loop)
            {
                length = res::FormatString(L"ClipLoopsFormat", std::wstring{ length });
            }

            Widgets().EditorLengthChip.Text(length);

            UpdateFollowKeyToggle(*clip);

            auto const uses = seq::CountClipUses(App().m_doc, clip->Id);
            Widgets().EditorUsesChip.Visibility(uses > 1 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            Widgets().EditorUsesText.Text(res::FormatString(L"ClipUsesFormat", uses));

            Widgets().EditorSelectToggle.IsChecked(m_roll.Tool() == seq::RollTool::Select);
            Widgets().EditorDrawToggle.IsChecked(m_roll.Tool() == seq::RollTool::Draw);
            Widgets().EditorEraseToggle.IsChecked(m_roll.Tool() == seq::RollTool::Erase);
            Widgets().EditorPreviewToggle.IsChecked(m_roll.Tool() == seq::RollTool::Preview);
            Widgets().NoteStrumToggle.IsChecked(m_roll.Tool() == seq::RollTool::Strum);

            auto const grid = App().SnapGrid();
            Widgets().EditorQuantizeButton.Content(winrt::box_value(grid > 0 ? res::GetString(L"EditorQuantizeToGrid") : res::GetString(L"EditorQuantizeSixteenths")));

            auto const destination = track != nullptr ? App().DescribeDestination(*track) : std::wstring{};
            auto const keyboardName = res::FormatString(L"EditorKeyboardNameFormat", destination);
            automation::AutomationProperties::SetName(Widgets().EditorKeyboardButton, keyboardName);
            controls::ToolTipService::SetToolTip(Widgets().EditorKeyboardButton, winrt::box_value(keyboardName));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the editor header.")
    }

    void ClipEditorController::UpdateNoteInspector() noexcept
    {
        try
        {
            // The toolbar above the roll says how many notes its tools will change.
            UpdateNoteToolbar();

            auto const body = Widgets().NoteInspectorBody;
            body.Children().Clear();

            auto const display = seq::AppSettings::Current().ValuesAs();
            auto const& selection = m_roll.Selection();

            // Positions in the song, as the roll's ruler counts them.
            auto const placement = EditorPlacement();
            auto const songStart = placement.has_value() ? placement->Tick : int64_t{ 0 };

            auto const addRow = [&](winrt::hstring const& key, std::wstring const& value)
            {
                controls::StackPanel row{};
                row.Orientation(controls::Orientation::Horizontal);
                row.Margin(xaml::Thickness{ 0, 2, 0, 2 });

                controls::TextBlock name{};
                name.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"InspectorKeyStyle")).as<xaml::Style>());
                name.Text(key);
                name.Width(92);
                row.Children().Append(name);

                controls::TextBlock text{};
                text.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"InspectorValueStyle")).as<xaml::Style>());
                text.Text(winrt::hstring{ value });
                row.Children().Append(text);

                body.Children().Append(row);
            };

            auto const addNote = [&](winrt::hstring const& text)
            {
                controls::TextBlock note{};
                note.Text(text);
                note.FontSize(12);
                note.TextWrapping(xaml::TextWrapping::Wrap);
                note.Foreground(App().BrushFor(App().m_palette.Text3));
                note.Margin(xaml::Thickness{ 0, 2, 0, 8 });
                body.Children().Append(note);
            };

            if (selection.empty())
            {
                Widgets().NoteInspectorTitle.Text(res::GetString(L"NoteInspectorNone"));
                addNote(res::GetString(L"NoteInspectorHint"));

                if (auto const clip = seq::FindClip(App().m_doc, ClipId()); clip != nullptr)
                {
                    addNote(App().ClipCountsText(*clip));
                }

                return;
            }

            if (selection.size() == 1)
            {
                auto const& note = selection.front();

                Widgets().NoteInspectorTitle.Text(res::GetString(L"NoteInspectorOne"));
                addRow(res::GetString(L"NoteFieldNote"), seq::NoteLabel(note.Number));

                // Where the song's key moves it, for a clip that follows the key (MainWindowAsPlayed.cpp).
                if (auto const plays = PlaysAsText(note); plays.has_value())
                {
                    addRow(res::GetString(L"NoteFieldPlaysAs"), *plays);
                }
                addRow(res::GetString(L"NoteFieldStart"), seq::PositionLabel(App().m_doc.Meter, songStart + note.Tick));
                addRow(res::GetString(L"NoteFieldLength"), seq::LengthLabel(note.Length));
                addRow(res::GetString(L"NoteFieldVelocity"), VelocityText(note.Velocity, display));
                addRow(res::GetString(L"NoteFieldRelease"), VelocityText(note.ReleaseVelocity, display));
                addRow(res::GetString(L"NoteFieldChannel"), std::to_wstring(static_cast<uint32_t>(note.Channel) + 1));
                addRow(res::GetString(L"NoteFieldChance"), std::to_wstring(note.Chance) + L"%");

                if (note.AttributeType != 0)
                {
                    addRow(res::GetString(L"NoteFieldAttribute"), std::format(L"{} \u00B7 0x{:04X}", note.AttributeType, note.AttributeData));
                }

                return;
            }

            Widgets().NoteInspectorTitle.Text(res::FormatString(L"NoteInspectorManyFormat", selection.size()));

            auto lowest = selection.front().Number;
            auto highest = selection.front().Number;
            auto quietest = selection.front().Velocity;
            auto loudest = selection.front().Velocity;
            auto start = selection.front().Tick;
            auto end = selection.front().Tick + selection.front().Length;

            for (auto const& note : selection)
            {
                lowest = std::min(lowest, note.Number);
                highest = std::max(highest, note.Number);
                quietest = std::min(quietest, note.Velocity);
                loudest = std::max(loudest, note.Velocity);
                start = std::min(start, note.Tick);
                end = std::max(end, note.Tick + note.Length);
            }

            addRow(res::GetString(L"NoteFieldRange"), seq::NoteLabel(lowest) + L" \u2013 " + seq::NoteLabel(highest));
            addRow(res::GetString(L"NoteFieldStart"), seq::PositionLabel(App().m_doc.Meter, songStart + start));
            addRow(res::GetString(L"NoteFieldLength"), seq::LengthLabel(end - start));
            addRow(res::GetString(L"NoteFieldVelocity"), quietest == loudest ? VelocityText(quietest, display) : VelocityText(quietest, display) + L" \u2013 " + VelocityText(loudest, display));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the selected notes.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::ApplyRollEdit(std::optional<seq::RollEdit> edit, std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            auto clipId = m_editorClipId;
            if (context)
            {
                auto const stale = seq::CheckPreconditions(m_doc, m_document.Id(), m_version,
                    { .Document = context->Document, .Version = context->DocumentVersion });
                if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }
                if (!context->Editor) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                if (context->Editor->Document != context->Document) { return seq::CommandStale(seq::StaleReason::DocumentChanged); }

                clipId = context->Editor->ClipId;
                auto const clip = seq::FindClip(m_doc, clipId);
                if (!clip || clip->Kind != seq::ClipKind::Notes ||
                    (!context->Editor->TrackId.empty() && !seq::FindTrack(m_doc, context->Editor->TrackId)))
                {
                    return seq::CommandStale(seq::StaleReason::ObjectGone);
                }
                if (context->Editor->Placement != seq::NoPlacementId)
                {
                    auto const placed = seq::ResolvePlacement(m_doc, m_document.Id(),
                        { context->Document, context->Editor->Placement }, context->Editor->TrackId);
                    if (!placed.Resolved()) { return seq::CommandStale(placed.Problem); }
                    auto const track = seq::FindTrack(m_doc, placed.Where.TrackId);
                    if (track->Timeline[placed.Where.Index].ClipId != clipId) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                }
            }

            if (!edit.has_value() || (edit->Removed.empty() && edit->Added.empty()) || clipId.empty())
            {
                if (clipId == m_editorClipId) { InvalidateEditor(); }
                return seq::CommandDone();
            }

            if (m_readOnly)
            {
                ShowMessage(res::GetString(L"ReadOnlyEdit"));
            }

            auto added = edit->Added;
            auto const name = edit->Name.empty() ? std::wstring{ res::GetString(L"UndoEditNotes") } : edit->Name;

            seq::ChangeList changes{};
            changes.push_back(seq::MakeNoteChange(clipId, std::move(edit->Removed), std::move(edit->Added)));

            m_undo.ApplyAndCommit(m_doc, name, std::move(changes));
            if (ShowRefusedEdit())
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The note edit was refused.");
            }
            DocumentChanged();

            SelectEditedNotes(clipId, std::move(added), context ? context->Editing.get() : nullptr);
            return seq::CommandDone(name);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the notes.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Applying the note edit threw.");
    }

    void ClipEditorController::InvalidateEditor() noexcept
    {
        try
        {
            if (m_editorCanvas == nullptr || ClipId().empty())
            {
                return;
            }

            // The playhead in the clip: where the timeline is inside a placement of it on this
            // track, or how far a launched copy has got. The pass is how many times it went round.
            int64_t playhead{ -1 };
            uint64_t pass{ 0 };

            if (auto const clip = seq::FindClip(App().m_doc, ClipId()); clip != nullptr && clip->Length > 0)
            {
                auto view = App().m_launchViews.find(TrackId());

                if (view != App().m_launchViews.end() && view->second.Mode == seq::TrackPlayMode::Clip)
                {
                    if (view->second.ClipId == ClipId())
                    {
                        playhead = static_cast<int64_t>(view->second.Progress * static_cast<double>(clip->Length));
                        pass = view->second.Pass;
                    }
                }
                else if (auto const tab = App().m_clipEditors.Find(App().m_document.Id(), ClipId()))
                {
                    if (auto const placement = tab->PlaybackPlacement(App().m_doc); placement && App().m_position >= placement->Tick)
                    {
                        auto const offset = App().m_position - placement->Tick;
                        if (offset < (placement->Length > 0 ? placement->Length : clip->Length))
                        {
                            playhead = offset % clip->Length;
                            pass = static_cast<uint64_t>(offset / clip->Length);
                        }
                    }
                }
            }

            m_roll.SetPlayhead(playhead);
            FollowRollPlayhead(playhead);

            // The pattern editor marks the playing step only while it plays.
            m_pattern.SetPlayhead(App().m_engine != nullptr && App().m_engine->IsPlaying() ? playhead : -1, pass);
            m_editorCanvas.Invalidate();

            // So do a generator's drawings.
            m_editorPlayhead = playhead;
            m_editorPass = pass;

            for (auto const& canvas : m_generatorCanvases)
            {
                canvas.Invalidate();
            }

            UpdatePassCaption();
        }
        catch (...)
        {
        }
    }

    // ---------------------------------------------------------------- pointer and keys

    _Use_decl_annotations_
    void ClipEditorController::OnEditorPressed(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (EditorShowsPattern())
            {
                OnPatternPressed(args);
                return;
            }

            if (!m_roll.HasClip())
            {
                return;
            }

            using winrt::Windows::System::VirtualKeyModifiers;

            m_editorCanvas.Focus(xaml::FocusState::Pointer);

            // Delete now means the notes, not a point picked on the timeline.
            if (App().m_selectedLanePoint != SIZE_MAX || App().m_selectedTempoPoint != SIZE_MAX)
            {
                App().ClearAutomationSelection();
                App().InvalidateArrange();
            }

            auto const point = args.GetCurrentPoint(m_editorCanvas);
            auto const position = point.Position();
            auto const properties = point.Properties();
            auto const modifiers = args.KeyModifiers();
            auto const shift = (modifiers & VirtualKeyModifiers::Shift) == VirtualKeyModifiers::Shift;
            auto const control = (modifiers & VirtualKeyModifiers::Control) == VirtualKeyModifiers::Control;
            auto const right = properties.IsRightButtonPressed();

            auto const now = std::chrono::steady_clock::now();
            auto const doubleClick = !right && now - m_lastEditorPressTime < DoubleClickTime &&
                std::abs(position.X - m_lastEditorPressPoint.X) < 4 && std::abs(position.Y - m_lastEditorPressPoint.Y) < 4;

            m_lastEditorPressTime = doubleClick ? std::chrono::steady_clock::time_point{} : now;
            m_lastEditorPressPoint = position;

            // The Preview tool plays what's under the pointer, over the clip's lanes too, and never
            // edits (MainWindowPreview.cpp).
            if (!right && m_roll.Tool() == seq::RollTool::Preview && position.X >= seq::PianoRoll::KeysWidth)
            {
                args.Handled(true);
                StartEditorPreview(position);
                m_editorCanvas.CapturePointer(args.Pointer());
                return;
            }

            // The clip's own lanes, under the roll.
            if (OnClipLanesPressed(args, position, right, control, doubleClick))
            {
                return;
            }

            // The keys on the left play the note.
            if (!right && position.X < seq::PianoRoll::KeysWidth)
            {
                if (auto const key = m_roll.KeyAt(position); key.has_value())
                {
                    m_auditioning = *key;
                    AuditionNote(*key, true);
                    m_editorCanvas.CapturePointer(args.Pointer());
                    args.Handled(true);
                    return;
                }
            }

            // With Preview, a right click still opens the note tools, but never takes a note out.
            if (right && m_roll.Tool() == seq::RollTool::Preview && position.X >= seq::PianoRoll::KeysWidth)
            {
                args.Handled(true);

                if (m_roll.IsInNotesArea(position))
                {
                    ShowNoteToolsContextMenu(position);
                }

                return;
            }

            // A right click on empty space or on a selected note opens the note tools. On a note
            // that isn't selected it still deletes that note, as it always has.
            if (right && m_roll.IsInNotesArea(position))
            {
                auto const note = m_roll.NoteAt(position);

                if (!note.has_value() || m_roll.IsNoteSelected(*note))
                {
                    args.Handled(true);
                    ShowNoteToolsContextMenu(position);
                    return;
                }
            }

            // The Strum tool: a drag on a chord strums it.
            if (!right && m_roll.Tool() == seq::RollTool::Strum && m_roll.IsInNotesArea(position))
            {
                if (StrumDragPressed(position))
                {
                    m_editorCanvas.CapturePointer(args.Pointer());
                }

                args.Handled(true);
                return;
            }

            // Alt turns Scale snap off for this note.
            m_roll.SetScaleSnapBypass((args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Menu) == winrt::Windows::System::VirtualKeyModifiers::Menu);

            if (m_roll.PointerPressed(position, shift, control, right, doubleClick))
            {
                InvalidateEditor();
            }

            // With Play notes when selecting or moving them on, the note clicked is heard.
            m_heardNote.reset();

            if (!right)
            {
                HearHeldNote();
            }

            m_editorGesture = true;
            m_editorCanvas.CapturePointer(args.Pointer());
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a click in the editor.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorMoved(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (EditorShowsPattern())
            {
                ShowEditorSizing(false);
                OnPatternMoved(args);
                return;
            }

            auto const position = args.GetCurrentPoint(m_editorCanvas).Position();

            // "Plays as" by a note the song's key moves (MainWindowAsPlayed.cpp).
            UpdatePlayedHover(position);

            if (m_editorPreviewing)
            {
                MoveEditorPreview(position);
                return;
            }

            if (OnClipLanesMoved(position))
            {
                ShowEditorSizing(false);
                return;
            }

            if (m_strumDrag.Active)
            {
                StrumDragMoved(position);
                return;
            }

            if (m_auditioning.has_value())
            {
                // Sliding along the keys plays each one.
                auto const key = m_roll.KeyAt(position);

                if (key.has_value() && *key != *m_auditioning)
                {
                    AuditionNote(*m_auditioning, false);
                    m_auditioning = *key;
                    AuditionNote(*key, true);
                }

                return;
            }

            if (m_editorGesture)
            {
                // Shift keeps the notes on their pitch while they move.
                auto const keepPitch = (args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Shift) == winrt::Windows::System::VirtualKeyModifiers::Shift;
                m_roll.SetScaleSnapBypass((args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Menu) == winrt::Windows::System::VirtualKeyModifiers::Menu);

                if (m_roll.PointerMoved(position, keepPitch))
                {
                    InvalidateEditor();
                }

                HearHeldNote();
                return;
            }

            // The Preview tool shows its own pointer everywhere, the ruler too.
            if (m_roll.Tool() == seq::RollTool::Preview)
            {
                ShowEditorSizing(false);
                return;
            }

            // A press there with Ctrl selects instead. Along the ruler, a drag scrolls.
            auto const control = (args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Control) == winrt::Windows::System::VirtualKeyModifiers::Control;
            auto const overRuler = m_roll.HasClip() && position.Y < seq::PianoRoll::RulerHeight && position.X >= seq::PianoRoll::KeysWidth;
            ShowEditorSizing(overRuler || (!control && m_roll.IsOverNoteEdge(position)));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a drag in the editor.")
    }

    _Use_decl_annotations_
    void ClipEditorController::ShowEditorSizing(bool sizing) noexcept
    {
        try
        {
            // The Preview tool's pointer is a hand, so it doesn't look like one that edits.
            auto const hand = !sizing && m_roll.Tool() == seq::RollTool::Preview && !EditorShowsPattern();

            if ((m_editorSizing == sizing && m_editorHand == hand) || m_editorCanvas == nullptr)
            {
                return;
            }

            m_editorSizing = sizing;
            m_editorHand = hand;

            if (auto const element = m_editorCanvas.try_as<xaml::IUIElementProtected>())
            {
                element.ProtectedCursor(winrt::Microsoft::UI::Input::InputSystemCursor::Create(sizing
                    ? winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeWestEast
                    : hand ? winrt::Microsoft::UI::Input::InputSystemCursorShape::Hand
                    : winrt::Microsoft::UI::Input::InputSystemCursorShape::Arrow));
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorReleased(input::PointerRoutedEventArgs const& args)
    {
        // First, so a preview stops whatever else goes wrong here.
        if (m_editorPreviewing)
        {
            StopEditorPreview();

            try
            {
                m_editorCanvas.ReleasePointerCaptures();
            }
            catch (...)
            {
            }

            return;
        }

        try
        {
            if (EditorShowsPattern())
            {
                OnPatternReleased(args);
                return;
            }

            if (OnClipLanesReleased(args.GetCurrentPoint(m_editorCanvas).Position()))
            {
                return;
            }

            if (m_strumDrag.Active)
            {
                StrumDragMoved(args.GetCurrentPoint(m_editorCanvas).Position());
                m_editorCanvas.ReleasePointerCaptures();
                StrumDragReleased();
                return;
            }

            if (m_auditioning.has_value())
            {
                AuditionNote(*m_auditioning, false);
                m_auditioning.reset();
                m_editorCanvas.ReleasePointerCaptures();
                return;
            }

            if (!m_editorGesture)
            {
                return;
            }

            m_editorGesture = false;
            m_heardNote.reset();

            auto const position = args.GetCurrentPoint(m_editorCanvas).Position();
            auto const keepPitch = (args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Shift) == winrt::Windows::System::VirtualKeyModifiers::Shift;
            auto edit = m_roll.PointerReleased(position, keepPitch);
            m_editorCanvas.ReleasePointerCaptures();

            if (edit.has_value())
            {
                ApplyRollEdit(std::move(edit));
            }
            else
            {
                UpdateNoteInspector();
                InvalidateEditor();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish a gesture in the editor.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorWheel(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            // MainWindowRollView.cpp.
            if (OnRollViewWheel(args))
            {
                args.Handled(true);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to scroll the editor.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorKeyDown(input::KeyRoutedEventArgs const& args)
    {
        try
        {
            using winrt::Windows::System::VirtualKey;
            using winrt::Windows::System::VirtualKeyModifiers;

            if (EditorShowsPattern())
            {
                auto const shiftKey = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Shift);
                auto const key = args.Key();
                auto const handled = OnPatternKeyDown(key, (shiftKey & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down);

                // A step picked with the arrow keys takes Space, until a click (MainWindowKeyRouting.cpp).
                if (handled && (key == VirtualKey::Left || key == VirtualKey::Right || key == VirtualKey::Up || key == VirtualKey::Down))
                {
                    m_patternStepByKeys = true;
                }

                args.Handled(handled);
                return;
            }

            if (!m_roll.HasClip())
            {
                return;
            }

            auto const window = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Control);
            auto const control = (window & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;
            auto const shiftState = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Shift);
            auto const shift = (shiftState & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;
            auto const altState = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Menu);
            auto const alt = (altState & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;

            // Ctrl+plus, Ctrl+minus and Ctrl+0 zoom (MainWindowRollView.cpp).
            if (OnRollViewKeyDown(args.Key(), control, shift))
            {
                args.Handled(true);
                return;
            }

            if (OnClipLanesKeyDown(args.Key(), shift, alt))
            {
                args.Handled(true);
                return;
            }

            auto const grid = std::max<int64_t>(App().SnapGrid(), 1);
            std::optional<seq::RollEdit> edit{};
            auto handled = true;

            switch (args.Key())
            {
            case VirtualKey::Delete:
            case VirtualKey::Back:
                // A point picked on one of the clip's lanes goes first.
                if (!DeleteSelectedClipLanePoint())
                {
                    edit = m_roll.DeleteSelection();
                }
                break;

            case VirtualKey::Left:
                edit = m_roll.MoveSelection(-grid, 0);
                break;

            case VirtualKey::Right:
                edit = m_roll.MoveSelection(grid, 0);
                break;

            case VirtualKey::Up:
                edit = m_roll.MoveSelection(0, shift ? 12 : 1);
                break;

            case VirtualKey::Down:
                edit = m_roll.MoveSelection(0, shift ? -12 : -1);
                break;

            case VirtualKey::A:
                if (control)
                {
                    m_roll.SelectAll();
                    UpdateNoteInspector();
                    InvalidateEditor();
                }
                else
                {
                    handled = false;
                }
                break;

            case VirtualKey::Escape:
                m_roll.ClearSelection();
                m_clipLanes.ClearSelection();
                UpdateNoteInspector();
                InvalidateEditor();
                break;

            case VirtualKey::Q:
                edit = m_roll.QuantizeSelection(App().SnapGrid() > 0 ? App().SnapGrid() : 240);
                break;

            case VirtualKey::B:
                UseRollTool(seq::RollTool::Draw);
                break;

            // V selects and moves, E erases (B draws, above).
            case VirtualKey::V:
                handled = !control && !alt;

                if (handled)
                {
                    UseRollTool(seq::RollTool::Select);
                }
                break;

            case VirtualKey::E:
                handled = !control && !alt;

                if (handled)
                {
                    UseRollTool(m_roll.Tool() == seq::RollTool::Erase ? seq::RollTool::Draw : seq::RollTool::Erase);
                }
                break;

            // P previews: hold and drag to hear the notes under the pointer.
            case VirtualKey::P:
                handled = !control && !alt;

                if (handled)
                {
                    UseRollTool(seq::RollTool::Preview);
                }
                break;

            default:
                handled = false;
                break;
            }

            if (edit.has_value())
            {
                ApplyRollEdit(std::move(edit));
            }

            args.Handled(handled);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to handle a key in the editor.")
    }

    // ---------------------------------------------------------------- header buttons

    _Use_decl_annotations_
    void ClipEditorController::OnEditorDrawClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        // One of the group is always on, so a click on the one that's on leaves it on.
        UseRollTool(seq::RollTool::Draw);
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorSelectClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        UseRollTool(seq::RollTool::Select);
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorEraseClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        UseRollTool(seq::RollTool::Erase);
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorQuantizeClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_roll.Selection().empty())
            {
                m_roll.SelectAll();
            }

            ApplyRollEdit(m_roll.QuantizeSelection(App().SnapGrid() > 0 ? App().SnapGrid() : 240));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to quantize.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorKeyboardClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const track = EditorTrack();

            if (track == nullptr)
            {
                return;
            }

            App().LaunchKeyboard(App().m_directory->ResolveId(track->Destination.Endpoint), track->Destination.Group, track->Destination.Channel);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open MIDI Keyboard.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnValuesAsChanged(foundation::IInspectable const&, controls::SelectionChangedEventArgs const&)
    {
        try
        {
            auto const index = Widgets().ValuesAsCombo.SelectedIndex();

            if (index < 0 || m_syncingValuesAs)
            {
                return;
            }

            auto const value = static_cast<seq::ValueDisplay>(index);
            seq::AppSettings::Current().ValuesAs(value);
            App().ApplyValuesAs(value);
            App().ForEachClipEditorPane([value](auto& pane) { pane.ApplyValuesAs(value); });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change how values are shown.")
    }

    _Use_decl_annotations_
    void ClipEditorController::ApplyValuesAs(seq::ValueDisplay value)
    {
        m_syncingValuesAs = true;
        auto reset = wil::scope_exit([this]() noexcept { m_syncingValuesAs = false; });
        Widgets().ValuesAsCombo.SelectedIndex(static_cast<int32_t>(value));
        m_roll.SetValuesAs(value);
        if (EditorShowsPattern()) { UpdatePatternInspector(); }
        else { UpdateNoteInspector(); }
        InvalidateEditor();
    }

    _Use_decl_annotations_
    void ClipEditorController::OnEditorCloseClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        CloseEditor();
    }

    // ---------------------------------------------------------------- the splitter

    _Use_decl_annotations_
    void MainWindow::OnSplitterPressed(foundation::IInspectable const&, input::PointerRoutedEventArgs const& args)
    {
        try
        {
            m_splitterDragging = true;
            m_splitterStartY = args.GetCurrentPoint(RootGrid()).Position().Y;
            m_splitterStartHeight = EditorPanel().ActualHeight();
            EditorSplitter().CapturePointer(args.Pointer());
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start resizing the editor.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSplitterMoved(foundation::IInspectable const&, input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (!m_splitterDragging)
            {
                return;
            }

            auto const y = args.GetCurrentPoint(RootGrid()).Position().Y;
            auto const maximum = std::max(MinimumEditorHeight, RootGrid().ActualHeight() - MinimumArrangeHeight - 120.0);
            auto const height = std::clamp(m_splitterStartHeight - (y - m_splitterStartY), MinimumEditorHeight, maximum);

            EditorPanel().Height(height);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to resize the editor.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSplitterReleased(foundation::IInspectable const&, input::PointerRoutedEventArgs const&)
    {
        try
        {
            if (!m_splitterDragging)
            {
                return;
            }

            m_splitterDragging = false;
            EditorSplitter().ReleasePointerCaptures();
            seq::AppSettings::Current().EditorHeight(EditorPanel().Height());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish resizing the editor.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSplitterCaptureLost(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
    {
        OnSplitterReleased(sender, args);
    }

    // ---------------------------------------------------------------- fitting the header

    _Use_decl_annotations_
    void ClipEditorController::OnEditorHeaderSizeChanged(foundation::IInspectable const&, xaml::SizeChangedEventArgs const&)
    {
        FitEditorHeader();
    }

    void ClipEditorController::FitEditorHeader() noexcept
    {
        if (m_owner)
        {
            QueueControlRows();
            return;
        }
        try
        {
            auto const header = Widgets().EditorHeader;
            auto const padding = header.Padding();
            auto const available = header.ActualWidth() - padding.Left - padding.Right;

            if (available <= 0)
            {
                return;
            }

            // In the order they give way. Each control keeps its own name and tooltip.
            xaml::UIElement const words[]{ Widgets().GeneratorEachPassText, Widgets().GeneratorFreezeLabel, Widgets().GeneratorVariationLabel };

            for (auto const& word : words)
            {
                word.Visibility(xaml::Visibility::Visible);
            }

            auto const unlimited = std::numeric_limits<float>::infinity();
            foundation::Size const room{ unlimited, unlimited };

            auto const needed = [&room, this]()
            {
                Widgets().EditorHeaderLeft.Measure(room);
                Widgets().EditorHeaderRight.Measure(room);
                return static_cast<double>(Widgets().EditorHeaderLeft.DesiredSize().Width) + Widgets().EditorHeaderRight.DesiredSize().Width;
            };

            for (auto const& word : words)
            {
                if (needed() <= available)
                {
                    break;
                }

                word.Visibility(xaml::Visibility::Collapsed);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to fit the clip editor's header.")
    }
}