// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Profile Builder's Profile check tab, which decides what apps are told, and its Patchbay
// preview tab.

#include "pch.h"
#include "MidiCiProfileBuilderPaneState.h"
#include "MidiAppStrings.h"

#include <algorithm>
#include <cmath>

namespace wux = ::winrt::Microsoft::UI::Xaml;
namespace wuxc = ::winrt::Microsoft::UI::Xaml::Controls;

namespace midiapp::ci::builder
{
    namespace
    {
        constexpr std::array<Claim, 3> SupportOrder{ Claim::Full, Claim::Partial, Claim::None };

        std::wstring_view ProblemKey(_In_ ProblemKind kind) noexcept
        {
            switch (kind)
            {
            case ProblemKind::SharedInput: return L"CiBuilderProblemSharedInput";
            case ProblemKind::DuplicateInput: return L"CiBuilderProblemDuplicateInput";
            case ProblemKind::ProtocolNumber: return L"CiBuilderProblemProtocolNumber";
            case ProblemKind::FineNumber: return L"CiBuilderProblemFineNumber";
            case ProblemKind::MixedKinds: return L"CiBuilderProblemMixedKinds";
            case ProblemKind::PerNoteChanged: return L"CiBuilderProblemPerNoteChanged";
            case ProblemKind::StandardNotControlChange: return L"CiBuilderProblemStandardNotControlChange";
            case ProblemKind::StandardNumberTaken: return L"CiBuilderProblemStandardNumberTaken";
            default: return L"CiBuilderProblemTooManyParameters";
            }
        }

        std::wstring TitleOfRow(_In_ BuilderState const& state, _In_ uint32_t id)
        {
            auto const* row = FindRow(state.Work, id);
            return row != nullptr ? pane::RowTitle(state, *row) : std::wstring{};
        }

        winrt::hstring ProblemText(_In_ BuilderState const& state, _In_ Problem const& problem)
        {
            auto const direction = pane::Text(problem.Way == Direction::FromInstrument ? L"CiBuilderDirectionFrom" : L"CiBuilderDirectionTo");

            return ::midiapp::resources::FormatString(
                ProblemKey(problem.Kind),
                TitleOfRow(state, problem.RowId),
                TitleOfRow(state, problem.OtherRowId),
                pane::Label(state, problem.Number),
                MaximumParameterSteps,
                direction);
        }

        void AddFinding(_In_ BuilderState& state, _In_ winrt::hstring const& text)
        {
            auto block = pane::MakeText(text);
            block.IsTextSelectionEnabled(true);
            state.CheckFindings.Children().Append(block);
        }

        void AddProblem(_In_ BuilderState& state, _In_ Problem const& problem)
        {
            auto const text = ProblemText(state, problem);

            if (problem.RowId == 0)
            {
                AddFinding(state, text);
                return;
            }

            // Each problem takes the person to the control that has it.
            wuxc::TextBlock wrapped{};
            wrapped.Text(text);
            wrapped.TextWrapping(wux::TextWrapping::Wrap);

            wuxc::HyperlinkButton link{};
            link.Content(wrapped);
            link.Padding(wux::ThicknessHelper::FromLengths(0.0, 2.0, 0.0, 2.0));
            pane::SetName(link, text);

            std::weak_ptr<BuilderState> weak = state.weak_from_this();
            auto const way = problem.Way;
            auto const id = problem.RowId;

            link.Click([weak, way, id](auto&&, auto&&)
            {
                try
                {
                    if (auto const self = weak.lock())
                    {
                        pane::SelectRow(*self, way, id);

                        if (self->OuterIndex != nullptr)
                        {
                            self->OuterIndex.Focus(wux::FocusState::Programmatic);
                        }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to show a Profile Builder problem.")
            });

            state.CheckFindings.Children().Append(link);
        }

        std::wstring HeldBackList(_In_ BuilderState const& state)
        {
            std::wstring list{};

            for (auto const number : state.Checked.HeldBack)
            {
                if (!list.empty())
                {
                    list += pane::Text(L"CiBuilderListSeparator");
                }

                list += pane::Label(state, ControlChange(number));
            }

            return list;
        }

        winrt::hstring Reason(_In_ BuilderState const& state)
        {
            auto const& check = state.Checked;

            if (!check.Problems.empty())
            {
                return pane::Text(L"CiBuilderReasonProblems");
            }

            if (check.StandardNotChecked > 0)
            {
                return ::midiapp::resources::FormatString(L"CiBuilderReasonUnchecked", check.StandardNotChecked);
            }

            if (check.ProgramBlocksClaim)
            {
                return pane::Text(L"CiBuilderReasonPrograms");
            }

            if (check.Effective != check.Allowed)
            {
                return pane::Text(L"CiBuilderReasonChosen");
            }

            if (check.Allowed == Claim::Partial)
            {
                return ::midiapp::resources::FormatString(L"CiBuilderReasonMissing", check.StandardNotAvailable);
            }

            return pane::Text(L"CiBuilderReasonAllConfirmed");
        }

        void RefreshPrograms(_In_ BuilderState& state)
        {
            UpdateScope const updating{ state };

            auto const checkedOn = state.Work.CheckedProgram.has_value();

            state.CheckedProgramBox.IsChecked(checkedOn);
            state.CheckedProgramNumber.IsEnabled(checkedOn);
            state.CheckedProgramNumber.Value(checkedOn ? *state.Work.CheckedProgram + 1.0 : 1.0);

            state.OtherProgramsBox.IsChecked(state.Work.OtherProgramsDiffer);

            auto const blocked = state.Work.OtherProgramsDiffer && !state.Host.CanPauseClaim;
            state.ProgramWarning.IsOpen(blocked);
            pane::Show(state.ProgramWarning, blocked);
        }

        void ProgramsEdited(_In_ BuilderState& state)
        {
            state.Dirty = true;
            pane::Changed(state, false);
        }

        wux::UIElement MakePrograms(_In_ std::shared_ptr<BuilderState> const& state)
        {
            std::weak_ptr<BuilderState> weak = state;

            wuxc::StackPanel panel{};
            panel.Spacing(8.0);

            panel.Children().Append(pane::MakeHeading(pane::Text(L"CiBuilderProgramsHeading")));
            panel.Children().Append(pane::MakeText(pane::Text(L"CiBuilderProgramsNote")));

            wuxc::Grid checkedRow{};
            checkedRow.ColumnSpacing(8.0);
            checkedRow.ColumnDefinitions().Append(wuxc::ColumnDefinition{});
            wuxc::ColumnDefinition numberColumn{};
            numberColumn.Width(wux::GridLengthHelper::Auto());
            checkedRow.ColumnDefinitions().Append(numberColumn);
            checkedRow.MaxWidth(320.0);
            checkedRow.HorizontalAlignment(wux::HorizontalAlignment::Left);

            state->CheckedProgramBox = wuxc::CheckBox{};
            state->CheckedProgramBox.Content(pane::MakeText(pane::Text(L"CiBuilderCheckedOn")));
            state->CheckedProgramBox.VerticalAlignment(wux::VerticalAlignment::Center);
            pane::SetName(state->CheckedProgramBox, pane::Text(L"CiBuilderCheckedOn"));

            auto const onCheckedOn = [weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    auto const on = self->CheckedProgramBox.IsChecked() != nullptr && self->CheckedProgramBox.IsChecked().Value();
                    auto const value = self->CheckedProgramNumber.Value();

                    self->Work.CheckedProgram = on ?
                        std::optional<uint8_t>{ static_cast<uint8_t>(std::isnan(value) ? 0.0 : std::clamp(std::round(value), 1.0, 128.0) - 1.0) } :
                        std::nullopt;

                    ProgramsEdited(*self);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the checked program in the Profile Builder.")
            };

            state->CheckedProgramBox.Checked(onCheckedOn);
            state->CheckedProgramBox.Unchecked(onCheckedOn);
            checkedRow.Children().Append(state->CheckedProgramBox);

            state->CheckedProgramNumber = pane::MakeNumberBox(L"CiBuilderCheckedProgramName", 1.0, 128.0);
            state->CheckedProgramNumber.Value(1.0);

            state->CheckedProgramNumber.ValueChanged([weak](auto&&, wuxc::NumberBoxValueChangedEventArgs const& args)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    if (std::isnan(args.NewValue()) || !self->Work.CheckedProgram.has_value())
                    {
                        RefreshPrograms(*self);
                        return;
                    }

                    self->Work.CheckedProgram = static_cast<uint8_t>(std::clamp(std::round(args.NewValue()), 1.0, 128.0) - 1.0);
                    ProgramsEdited(*self);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the checked program in the Profile Builder.")
            });

            wuxc::Grid::SetColumn(state->CheckedProgramNumber, 1);
            checkedRow.Children().Append(state->CheckedProgramNumber);
            panel.Children().Append(checkedRow);

            state->OtherProgramsBox = wuxc::CheckBox{};
            state->OtherProgramsBox.Content(pane::MakeText(pane::Text(L"CiBuilderOtherPrograms")));
            pane::SetName(state->OtherProgramsBox, pane::Text(L"CiBuilderOtherPrograms"));

            auto const onOtherPrograms = [weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    self->Work.OtherProgramsDiffer = self->OtherProgramsBox.IsChecked() != nullptr && self->OtherProgramsBox.IsChecked().Value();
                    ProgramsEdited(*self);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the program setting in the Profile Builder.")
            };

            state->OtherProgramsBox.Checked(onOtherPrograms);
            state->OtherProgramsBox.Unchecked(onOtherPrograms);
            panel.Children().Append(state->OtherProgramsBox);

            state->ProgramWarning = wuxc::InfoBar{};
            state->ProgramWarning.Severity(wuxc::InfoBarSeverity::Warning);
            state->ProgramWarning.IsClosable(false);
            state->ProgramWarning.Message(pane::Text(state->Host.CanPauseClaim ? L"CiBuilderProgramPauses" : L"CiBuilderProgramCantPause"));
            pane::SetName(state->ProgramWarning, pane::Text(L"CiBuilderProgramWarningName"));
            panel.Children().Append(state->ProgramWarning);

            return panel;
        }

        wux::UIElement MakeSupport(_In_ std::shared_ptr<BuilderState> const& state)
        {
            std::weak_ptr<BuilderState> weak = state;

            wuxc::StackPanel panel{};
            panel.Spacing(8.0);

            panel.Children().Append(pane::MakeHeading(pane::Text(L"CiBuilderToldHeading")));

            state->ToldText = pane::MakeText({});
            state->ToldText.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            panel.Children().Append(state->ToldText);

            state->ToldReason = pane::MakeText({});
            panel.Children().Append(state->ToldReason);

            wuxc::StackPanel choices{};
            choices.Spacing(4.0);
            pane::SetName(choices, pane::Text(L"CiBuilderSupportName"));

            constexpr std::array<std::wstring_view, 3> keys{ L"CiBuilderSupportFull", L"CiBuilderSupportPartial", L"CiBuilderSupportNone" };

            for (size_t i = 0; i < SupportOrder.size(); i++)
            {
                wuxc::RadioButton choice{};
                choice.GroupName(L"CiBuilderSupport");
                choice.Content(winrt::box_value(pane::Text(keys[i])));
                pane::SetName(choice, pane::Text(keys[i]));

                auto const claim = SupportOrder[i];

                choice.Checked([weak, claim](auto&&, auto&&)
                {
                    try
                    {
                        auto const self = weak.lock();

                        if (self == nullptr || self->Updating || self->Work.Wanted == claim)
                        {
                            return;
                        }

                        self->Work.Wanted = claim;
                        self->Dirty = true;
                        pane::Changed(*self, false);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to change what the Profile Builder claims.")
                });

                state->SupportChoices[i] = choice;
                choices.Children().Append(choice);
            }

            panel.Children().Append(choices);
            panel.Children().Append(pane::MakeText(pane::Text(L"CiBuilderSaveWithoutClaim")));

            return panel;
        }
    }

    namespace pane
    {
        _Use_decl_annotations_
        wux::UIElement MakeCheckPage(std::shared_ptr<BuilderState> const& state)
        {
            wuxc::StackPanel page{};
            page.Spacing(20.0);
            page.Padding(wux::ThicknessHelper::FromLengths(0.0, 0.0, 12.0, 12.0));

            page.Children().Append(MakeSupport(state));

            wuxc::StackPanel findings{};
            findings.Spacing(8.0);
            findings.Children().Append(MakeHeading(Text(L"CiBuilderFindingsHeading")));

            state->CheckFindings = wuxc::StackPanel{};
            state->CheckFindings.Spacing(6.0);
            findings.Children().Append(state->CheckFindings);
            page.Children().Append(findings);

            page.Children().Append(MakePrograms(state));

            wuxc::ScrollViewer scroller{};
            scroller.Content(page);
            scroller.VerticalScrollBarVisibility(wuxc::ScrollBarVisibility::Auto);
            SetName(scroller, Text(L"CiBuilderTabCheck"));
            return scroller;
        }

        _Use_decl_annotations_
        wux::UIElement MakePreviewPage(std::shared_ptr<BuilderState> const& state)
        {
            wuxc::StackPanel page{};
            page.Spacing(8.0);
            page.Padding(wux::ThicknessHelper::FromLengths(0.0, 0.0, 12.0, 12.0));

            page.Children().Append(MakeHeading(Text(L"CiBuilderPreviewHeading")));

            state->PreviewLines = wuxc::StackPanel{};
            state->PreviewLines.Spacing(6.0);
            page.Children().Append(state->PreviewLines);

            auto note = MakeText(Text(L"CiBuilderPreviewNote"));
            note.Opacity(0.8);
            page.Children().Append(note);

            wuxc::ScrollViewer scroller{};
            scroller.Content(page);
            scroller.VerticalScrollBarVisibility(wuxc::ScrollBarVisibility::Auto);
            SetName(scroller, Text(L"CiBuilderTabPreview"));
            return scroller;
        }

        _Use_decl_annotations_
        void RefreshCheck(BuilderState& state) noexcept
        {
            try
            {
                if (state.CheckFindings == nullptr)
                {
                    return;
                }

                auto const& check = state.Checked;

                switch (check.Effective)
                {
                case Claim::Full: state.ToldText.Text(Text(L"CiBuilderToldFull")); break;
                case Claim::Partial: state.ToldText.Text(Text(L"CiBuilderToldPartial")); break;
                default: state.ToldText.Text(Text(L"CiBuilderToldNone")); break;
                }

                state.ToldReason.Text(Reason(state));

                {
                    UpdateScope const updating{ state };

                    for (size_t i = 0; i < SupportOrder.size(); i++)
                    {
                        auto const claim = SupportOrder[i];
                        auto& choice = state.SupportChoices[i];

                        // The checks set the most that can be claimed. Less is always allowed.
                        choice.IsEnabled(static_cast<uint8_t>(claim) <= static_cast<uint8_t>(check.Allowed));
                        choice.IsChecked(claim == check.Effective);
                    }
                }

                auto children = state.CheckFindings.Children();
                children.Clear();

                AddFinding(state, ::midiapp::resources::FormatString(
                    L"CiBuilderFindingCounts",
                    check.StandardConfirmed,
                    check.StandardNotChecked,
                    check.StandardNotAvailable));

                if (check.StandardMoved > 0)
                {
                    AddFinding(state, ::midiapp::resources::FormatString(L"CiBuilderFindingMoved", check.StandardMoved));
                }

                if (check.Captured > 0)
                {
                    AddFinding(state, ::midiapp::resources::FormatString(L"CiBuilderFindingCaptured", check.Captured));
                }

                for (auto const& problem : check.Problems)
                {
                    AddProblem(state, problem);
                }

                if (!check.HeldBack.empty())
                {
                    AddFinding(state, Fill(L"CiBuilderFindingHeldBack", HeldBackList(state)));
                }

                if (state.Work.OtherProgramsDiffer && state.Host.CanPauseClaim)
                {
                    AddFinding(state, Text(L"CiBuilderFindingPauses"));
                }

                AddFinding(state, Text(L"CiBuilderFindingProtocol"));
                AddFinding(state, Text(L"CiBuilderFindingReset"));

                RefreshPrograms(state);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the Profile Builder's check.")
        }

        _Use_decl_annotations_
        void RefreshPreview(BuilderState& state) noexcept
        {
            try
            {
                if (state.PreviewLines == nullptr)
                {
                    return;
                }

                auto lines = state.PreviewLines.Children();
                lines.Clear();

                auto const addLine = [&lines](winrt::hstring const& text)
                {
                    auto block = MakeText(text);
                    block.IsTextSelectionEnabled(true);
                    lines.Append(block);
                };

                auto const* instrument = Instrument(state);

                if (instrument == nullptr)
                {
                    addLine(Text(L"CiBuilderPreviewNoInstrument"));
                    return;
                }

                auto const plan = PlanFor(state);

                if (!plan.has_value())
                {
                    addLine(Text(L"CiBuilderPreviewFixFirst"));
                    return;
                }

                auto const changes = state.Host.Preview ? state.Host.Preview(*instrument, *plan) : std::vector<std::wstring>{};

                if (changes.empty())
                {
                    addLine(Text(L"CiBuilderPreviewNothing"));
                    return;
                }

                for (auto const& change : changes)
                {
                    addLine(winrt::hstring{ change });
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the Profile Builder's preview.")
        }

        _Use_decl_annotations_
        std::optional<ApplyPlan> PlanFor(BuilderState const& state)
        {
            return MakeApplyPlan(state.Work, state.Existing, state.Host.CanPauseClaim, std::wstring{ Text(L"CiBuilderProfileName") }, state.Text);
        }
    }
}
