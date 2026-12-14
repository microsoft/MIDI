// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StatusHints.h"

namespace winrt::midisequencer::implementation
{
    using seq::status::Gesture;
    using seq::status::Hints;

    _Use_decl_annotations_
    void ClipEditorController::AttachEditorStatusHints(xaml::UIElement const& element, docking::ui::ActionHintAttachment::ContextProvider provider, bool clipBound)
    {
        if (!App().m_actionHints || !element || m_retired) { return; }
        std::erase_if(m_editorHintAttachments, [](auto const& attachment) { return !attachment.Attached(); });
        m_editorHintAttachments.emplace_back(App().m_actionHints, element,
            [weak = WeakEditor(), provider = std::move(provider), clipBound, document = App().m_document.Id(), clip = ClipId(), track = TrackId()](auto const& context)
        {
            auto view = weak.get();
            if (!view || view->m_retired) { return Hints{}; }
            if (clipBound && (view->App().m_document.Id() != document || view->ClipId() != clip || view->TrackId() != track)) { return Hints{}; }
            return provider(context);
        });
    }

    _Use_decl_annotations_
    void ClipEditorController::BindEditorStatusHints(xaml::UIElement const& element)
    {
        AttachEditorStatusHints(element, [weak = WeakEditor()](auto const& context)
        {
            auto view = weak.get();
            if (!view || !seq::FindClip(view->App().m_doc, view->ClipId())) { return Hints{}; }
            auto hints = view->EditorStatusHints(context);
            if (context.Focused)
            {
                if (!context.Control && !context.Alt)
                {
                    hints.insert(hints.begin(), Gesture(view->EditorShowsPattern() ? L"ActionHintPatternTools" : L"ActionHintNoteToolsKeys",
                        view->EditorShowsPattern() ? L"ActionHintChoosePatternTool" : L"ActionHintChooseTool"));
                }
                if (!view->EditorShowsPattern() && !context.Control && !context.Alt &&
                    !view->m_clipLanes.HasSelection() && !view->m_roll.Selection().empty())
                {
                    hints.insert(hints.begin(), Gesture(context.Shift ? L"ActionHintShiftUpDown" : L"ActionHintArrows",
                        context.Shift ? L"ActionHintMoveNotesOctave" : L"ActionHintMoveNotesByKeys"));
                }
            }
            return hints;
        }, false);
    }

    _Use_decl_annotations_
    Hints ClipEditorController::EditorStatusHints(seq::status::Context const& context)
    {
        auto const clip = seq::FindClip(App().m_doc, ClipId());
        if (!clip) { return {}; }
        auto const at = context.Position;
        Hints hints;
        if (EditorShowsPattern())
        {
            if (!clip->Pattern) { return {}; }
            auto const hit = m_pattern.HitTest(at);
            switch (hit.Target)
            {
            case seq::PatternTarget::LaneMute: return { Gesture(L"ActionHintClick", L"ActionHintMuteLane") };
            case seq::PatternTarget::LaneSolo: return { Gesture(L"ActionHintClick", L"ActionHintSoloLane") };
            case seq::PatternTarget::AddLane: return { Gesture(L"ActionHintClick", L"ActionHintAddLane") };
            case seq::PatternTarget::LanePush: return { Gesture(L"ActionHintClick", L"ActionHintLaneTiming") };
            case seq::PatternTarget::LaneName:
                hints.push_back(Gesture(L"ActionHintRightClick", L"ActionHintOpenMenu"));
                if (clip->Pattern->Mode != seq::PatternMode::Melodic)
                {
                    hints.push_back(Gesture(L"ActionHintClick", L"ActionHintOpenMenu"));
                    hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintMoveLane"));
                }
                return hints;
            case seq::PatternTarget::AccentRow: return { Gesture(L"ActionHintClick", L"ActionHintAccentStep") };
            case seq::PatternTarget::Accent: return { Gesture(L"ActionHintClick", L"ActionHintAccentStep") };
            case seq::PatternTarget::Slide: return { Gesture(L"ActionHintClick", L"ActionHintSlideStep") };
            case seq::PatternTarget::Step:
            {
                if (hit.Lane >= clip->Pattern->Lanes.size()) { return {}; }
                auto const step = seq::FindStep(clip->Pattern->Lanes[hit.Lane], hit.Step);
                if (context.Control && step) { hints.push_back(Gesture(L"ActionHintCtrlDrag", L"ActionHintNudgeStep")); }
                else if (context.Shift && !context.Control) { hints.push_back(Gesture(L"ActionHintShiftClick", L"ActionHintStepLevel")); }
                else
                {
                    auto const tool = m_pattern.Tool();
                    hints.push_back(Gesture(L"ActionHintClick", tool == seq::PatternTool::Erase ? L"ActionHintEraseStep" : tool == seq::PatternTool::Draw ? L"ActionHintDrawStep" : L"ActionHintSelectStep"));
                    if (step && tool != seq::PatternTool::Erase) { hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintStepVelocity")); }
                }
                hints.push_back(Gesture(L"ActionHintRightClick", L"ActionHintSelectStep"));
                if (context.Focused && m_pattern.SelectedLane() == hit.Lane && m_pattern.SelectedStep() == hit.Step && m_pattern.HasSelection())
                {
                    hints.push_back({ L"edit.delete" });
                }
                return hints;
            }
            default:
                if (m_pattern.CanDrawVelocityAt(at)) { return { Gesture(L"ActionHintDrag", L"ActionHintDrawVelocity") }; }
                return {};
            }
        }
        if (!m_roll.HasClip()) { return {}; }
        if (m_roll.Tool() == seq::RollTool::Preview && at.X >= seq::PianoRoll::KeysWidth)
        {
            hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintPreviewNotes"));
            if (m_roll.IsInNotesArea(at)) { hints.push_back(Gesture(L"ActionHintRightClick", L"ActionHintNoteTools")); }
            return hints;
        }
        if (clip->Kind == seq::ClipKind::Notes && at.Y >= NotesEditorRollHeight())
        {
            auto const hit = m_clipLanes.HitTest(at, m_roll);
            if (hit.What == seq::ClipLaneHit::Kind::AddButton) { return { Gesture(L"ActionHintClick", L"ActionHintAddLane") }; }
            if (hit.Lane >= clip->Lanes.size()) { return {}; }
            if (hit.What == seq::ClipLaneHit::Kind::Header)
            {
                return { Gesture(L"ActionHintDoubleClick", L"ActionHintRenameLane"), Gesture(L"ActionHintRightClick", L"ActionHintOpenMenu") };
            }
            hints.push_back(Gesture(context.Control ? L"ActionHintCtrlDrag" : context.Shift ? L"ActionHintShiftDrag" : L"ActionHintDrag",
                context.Control ? L"ActionHintDrawPoints" : hit.What == seq::ClipLaneHit::Kind::Point ? context.Shift ? L"ActionHintMovePointInTime" : L"ActionHintMovePoint" : L"ActionHintAddPoint"));
            hints.push_back(Gesture(L"ActionHintRightClick", L"ActionHintOpenMenu"));
            if (context.Focused && hit.Lane == m_clipLanes.SelectedLane() && hit.Point == m_clipLanes.SelectedPoint() && m_clipLanes.HasSelection())
            {
                hints.push_back({ L"edit.delete" });
            }
            return hints;
        }
        if (at.X < seq::PianoRoll::KeysWidth)
        {
            return m_roll.KeyAt(at) ? Hints{ Gesture(L"ActionHintPress", L"ActionHintAuditionNote") } : Hints{};
        }
        if (at.Y < seq::PianoRoll::RulerHeight) { return { Gesture(L"ActionHintDrag", L"ActionHintScrollTime") }; }
        if (m_roll.IsInVelocityLane(at))
        {
            if (context.Control) { return { Gesture(L"ActionHintCtrlDrag", L"ActionHintDrawVelocity") }; }
            return m_roll.IsOverVelocityStem(at) ? Hints{ Gesture(L"ActionHintDrag", L"ActionHintNoteVelocity") } : Hints{};
        }
        if (!m_roll.IsInNotesArea(at)) { return {}; }
        auto const note = m_roll.NoteAt(at);
        auto const selected = note && m_roll.IsNoteSelected(*note);
        if (m_roll.Tool() == seq::RollTool::Strum)
        {
            if (note) { hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintStrumChord")); }
        }
        else if (m_roll.Tool() == seq::RollTool::Erase) { hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintEraseNotes")); }
        else if (note)
        {
            hints.push_back(Gesture(context.Control ? L"ActionHintCtrlClick" : context.Shift ? L"ActionHintShiftClick" : L"ActionHintClick", L"ActionHintSelectNotes"));
            auto const edge = !context.Control && m_roll.IsOverNoteEdge(at);
            hints.push_back(Gesture(context.Control ? context.Alt ? L"ActionHintCtrlAltDrag" : L"ActionHintCtrlDrag" :
                context.Shift ? L"ActionHintShiftDrag" : context.Alt ? L"ActionHintAltDrag" : L"ActionHintDrag",
                context.Control ? context.Alt ? L"ActionHintCopyNotesNoScale" : L"ActionHintCopyNotes" :
                edge ? L"ActionHintResizeNote" : context.Shift ? L"ActionHintMoveNotesInTime" :
                context.Alt ? L"ActionHintMoveNotesNoScale" : L"ActionHintMoveNotes"));
        }
        else if (m_roll.Tool() == seq::RollTool::Draw)
        {
            hints.push_back(Gesture(context.Alt ? L"ActionHintAltDrag" : L"ActionHintDrag",
                context.Alt ? L"ActionHintDrawNoteNoScale" : L"ActionHintDrawNote"));
        }
        else
        {
            hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintBoxNotes"));
            hints.push_back(Gesture(L"ActionHintDoubleClick", L"ActionHintDrawNote"));
        }
        hints.push_back(Gesture(L"ActionHintRightClick", note && !selected ? L"ActionHintDeleteNote" : L"ActionHintNoteTools"));
        if (context.Focused && selected)
        {
            hints.push_back({ L"edit.copy" });
            hints.push_back({ L"edit.delete" });
        }
        return hints;
    }
}
