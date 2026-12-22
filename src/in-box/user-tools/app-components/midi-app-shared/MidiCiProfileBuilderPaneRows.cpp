// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Profile Builder's Controls tab: the direction, the list of controls, MIDI Learn, and the
// selected control's details.

#include "pch.h"
#include "MidiCiProfileBuilderPaneState.h"
#include "ChoiceList.h"
#include "MidiAppStrings.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <limits>

namespace wux = ::winrt::Microsoft::UI::Xaml;
namespace wuxc = ::winrt::Microsoft::UI::Xaml::Controls;
namespace wuxp = ::winrt::Microsoft::UI::Xaml::Controls::Primitives;

namespace midiapp::ci::builder
{
    namespace
    {
        // The list and the details sit side by side from this width, one above the other below it.
        constexpr double WideLayoutWidth{ 760.0 };
        constexpr double DetailWidth{ 360.0 };
        constexpr double TableWidth{ 540.0 };

        constexpr std::array<double, 4> ColumnStars{ 2.0, 1.2, 1.2, 1.2 };

        std::array<std::wstring_view, 4> HeadingKeys(_In_ Direction way) noexcept
        {
            if (way == Direction::FromInstrument)
            {
                return { L"CiBuilderColumnFunction", L"CiBuilderColumnInstrumentSends", L"CiBuilderColumnAppReceives", L"CiBuilderColumnSource" };
            }

            return { L"CiBuilderColumnFunction", L"CiBuilderColumnAppSends", L"CiBuilderColumnSynthReceives", L"CiBuilderColumnResponse" };
        }

        bool HasProblem(_In_ CheckResult const& check, _In_ uint32_t id) noexcept
        {
            return std::any_of(check.Problems.begin(), check.Problems.end(), [id](Problem const& problem)
            {
                return problem.RowId == id || problem.OtherRowId == id;
            });
        }

        winrt::hstring SourceName(_In_ RowSource source) noexcept
        {
            switch (source)
            {
            case RowSource::Learned: return pane::Text(L"CiBuilderSourceNameLearned");
            case RowSource::Captured: return pane::Text(L"CiBuilderSourceNameCaptured");
            default: return pane::Text(L"CiBuilderSourceNameManual");
            }
        }

        winrt::hstring ResponseName(_In_ Response answer) noexcept
        {
            switch (answer)
            {
            case Response::Confirmed: return pane::Text(L"CiBuilderResponseConfirmed");
            case Response::NotAvailable: return pane::Text(L"CiBuilderResponseNotAvailable");
            default: return pane::Text(L"CiBuilderResponseNotChecked");
            }
        }

        std::array<std::wstring, 4> CellsOf(_In_ BuilderState const& state, _In_ ControlRow const& row)
        {
            std::array<std::wstring, 4> cells{};
            cells[0] = pane::RowTitle(state, row);

            if (row.Way == Direction::FromInstrument)
            {
                cells[1] = pane::Label(state, row.Outer);
                cells[2] = pane::Label(state, row.Inner);
                cells[3] = SourceName(row.Source);
            }
            else
            {
                cells[1] = pane::Label(state, row.Inner);
                cells[2] = pane::Label(state, row.Outer);
                cells[3] = row.Standard ? ResponseName(row.Answer) : SourceName(row.Source);
            }

            if (HasProblem(state.Checked, row.Id))
            {
                cells[3] = pane::Text(L"CiBuilderNeedsFix");
            }

            return cells;
        }

        std::wstring Lowered(_In_ std::wstring_view text)
        {
            std::wstring lowered{ text };

            for (auto& c : lowered)
            {
                c = static_cast<wchar_t>(std::towlower(c));
            }

            return lowered;
        }

        bool Matches(_In_ BuilderState const& state, _In_ ControlRow const& row)
        {
            if (state.Filter.empty())
            {
                return true;
            }

            auto const cells = CellsOf(state, row);
            auto const haystack = Lowered(cells[0] + L"\n" + cells[1] + L"\n" + cells[2]);

            return haystack.find(Lowered(state.Filter)) != std::wstring::npos;
        }

        std::vector<ControlRow const*> VisibleRows(_In_ BuilderState const& state)
        {
            std::vector<ControlRow const*> rows{};

            for (auto const& row : state.Work.Rows)
            {
                if (row.Way == state.Way && Matches(state, row))
                {
                    rows.push_back(&row);
                }
            }

            return rows;
        }

        ControlRow* SelectedRow(_In_ BuilderState& state) noexcept
        {
            auto* row = FindRow(state.Work, state.SelectedRowId);
            return row != nullptr && row->Way == state.Way ? row : nullptr;
        }

        uint32_t ItemRowId(_In_ winrt::Windows::Foundation::IInspectable const& item) noexcept
        {
            try
            {
                if (auto const listItem = item.try_as<wuxc::ListViewItem>())
                {
                    return winrt::unbox_value_or<uint32_t>(listItem.Tag(), 0);
                }
            }
            catch (...)
            {
            }

            return 0;
        }

        wuxc::Grid MakeColumns()
        {
            wuxc::Grid grid{};
            grid.ColumnSpacing(8.0);

            for (auto const stars : ColumnStars)
            {
                wuxc::ColumnDefinition column{};
                column.Width(wux::GridLength{ stars, wux::GridUnitType::Star });
                grid.ColumnDefinitions().Append(column);
            }

            return grid;
        }

        void FillItem(_In_ wuxc::ListViewItem const& item, _In_ BuilderState const& state, _In_ ControlRow const& row)
        {
            auto const cells = CellsOf(state, row);
            auto const keys = HeadingKeys(row.Way);
            pane::SetName(item, ::midiapp::resources::FormatString(
                L"CiBuilderRowItemName",
                cells[0],
                pane::Text(keys[1]),
                cells[1],
                pane::Text(keys[2]),
                cells[2],
                cells[3]));

            if (state.CompactList)
            {
                auto text = item.Content().try_as<wuxc::TextBlock>();
                if (text == nullptr)
                {
                    text = pane::MakeText({}, false);
                    text.TextTrimming(wux::TextTrimming::CharacterEllipsis);
                    item.Content(text);
                }

                text.Text(::midiapp::resources::FormatString(L"CiBuilderCompactRow", cells[0], cells[1], cells[2], cells[3]));
                return;
            }

            auto grid = item.Content().try_as<wuxc::Grid>();
            if (grid == nullptr)
            {
                grid = MakeColumns();

                for (int32_t column = 0; column < 4; column++)
                {
                    auto text = pane::MakeText({}, false);
                    text.TextTrimming(wux::TextTrimming::CharacterEllipsis);
                    wuxc::Grid::SetColumn(text, column);
                    grid.Children().Append(text);
                }

                item.Content(grid);
            }

            for (uint32_t column = 0; column < 4; column++)
            {
                if (auto const text = grid.Children().GetAt(column).try_as<wuxc::TextBlock>())
                {
                    if (std::wstring_view{ text.Text() } != cells[column])
                    {
                        text.Text(cells[column]);
                    }
                }
            }
        }

        wuxc::ListViewItem MakeItem(_In_ BuilderState const& state, _In_ ControlRow const& row)
        {
            wuxc::ListViewItem item{};
            item.Tag(winrt::box_value(row.Id));
            item.HorizontalContentAlignment(wux::HorizontalAlignment::Stretch);
            FillItem(item, state, row);
            return item;
        }

        // Turns off Learn on one row when the person moves on to another.
        void StopRowLearn(_In_ BuilderState& state)
        {
            if (state.Learning == LearnMode::OneRow && state.LearnRowId != state.SelectedRowId)
            {
                pane::SetLearning(state, LearnMode::Off, 0);
            }
        }

        void Edited(_In_ BuilderState& state, _In_ bool rowsChanged)
        {
            state.Dirty = true;
            pane::Changed(state, rowsChanged);
        }

        Controller Normalized(_In_ Controller controller) noexcept
        {
            if (!IsParameter(controller.Kind))
            {
                controller.Bank = 0;
            }
            else
            {
                controller.Bank &= 0x7F;
            }

            if (!IsPerNote(controller.Kind))
            {
                controller.Index &= 0x7F;
            }

            return controller;
        }

        // Changes the selected row's instrument side or app side.
        template <typename TChange>
        void EditController(_In_ BuilderState& state, _In_ bool outer, _In_ TChange const& change)
        {
            auto* row = SelectedRow(state);

            if (row == nullptr)
            {
                return;
            }

            auto& controller = outer ? row->Outer : row->Inner;
            auto const before = controller;

            change(controller);
            controller = Normalized(controller);

            if (controller == before)
            {
                return;
            }

            if (outer)
            {
                // What Learn saw was for the old number.
                row->Seen = ObservedValues{};

                if (row->Source == RowSource::Learned)
                {
                    row->Source = RowSource::Manual;
                }

                if (row->Standard)
                {
                    row->Answer = Response::NotChecked;
                    state.TriedRowId = 0;
                }
            }

            Edited(state, true);
        }

        // NaN when the person clears the box. The refresh puts the number back.
        std::optional<uint8_t> BoxNumber(_In_ double value, _In_ double maximum) noexcept
        {
            if (std::isnan(value))
            {
                return std::nullopt;
            }

            return static_cast<uint8_t>(std::clamp(std::round(value), 0.0, maximum));
        }

        wuxc::ComboBox MakeKindBox(_In_ std::wstring_view nameKey)
        {
            wuxc::ComboBox box{};
            box.FontSize(pane::TextSize);
            box.Header(winrt::box_value(pane::Text(L"CiBuilderKindHeader")));
            pane::SetName(box, pane::Text(nameKey));

            auto items = box.Items();
            AppendChoice(items, std::wstring_view{ pane::Text(L"CiBuilderKindCc") }, static_cast<int32_t>(ControllerKind::ControlChange));
            AppendChoice(items, std::wstring_view{ pane::Text(L"CiBuilderKindRpn") }, static_cast<int32_t>(ControllerKind::Registered));
            AppendChoice(items, std::wstring_view{ pane::Text(L"CiBuilderKindNrpn") }, static_cast<int32_t>(ControllerKind::Assignable));
            AppendChoice(items, std::wstring_view{ pane::Text(L"CiBuilderKindPerNoteRegistered") }, static_cast<int32_t>(ControllerKind::PerNoteRegistered));
            AppendChoice(items, std::wstring_view{ pane::Text(L"CiBuilderKindPerNoteAssignable") }, static_cast<int32_t>(ControllerKind::PerNoteAssignable));

            return box;
        }

        // The type, bank and number for one side of the selected row.
        wuxc::StackPanel MakeControllerEditors(
            _In_ std::shared_ptr<BuilderState> const& state,
            _In_ bool outer,
            _Out_ wuxc::ComboBox& kind,
            _Out_ wuxc::NumberBox& bank,
            _Out_ wuxc::NumberBox& index)
        {
            std::weak_ptr<BuilderState> weak = state;

            wuxc::StackPanel panel{};
            panel.Spacing(8.0);

            kind = MakeKindBox(outer ? L"CiBuilderOuterKindName" : L"CiBuilderInnerKindName");
            kind.HorizontalAlignment(wux::HorizontalAlignment::Stretch);

            kind.SelectionChanged([weak, outer](winrt::Windows::Foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    auto const value = SelectedChoiceValue(sender.as<wuxc::ComboBox>(), -1);

                    if (value < 0)
                    {
                        return;
                    }

                    EditController(*self, outer, [value](Controller& controller)
                    {
                        controller.Kind = static_cast<ControllerKind>(value);
                    });
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change a control's type in the Profile Builder.")
            });

            panel.Children().Append(kind);

            wuxc::StackPanel numbers{};
            numbers.Orientation(wuxc::Orientation::Horizontal);
            numbers.Spacing(8.0);

            bank = pane::MakeNumberBox(outer ? L"CiBuilderOuterBankName" : L"CiBuilderInnerBankName", 0.0, 127.0);
            bank.Header(winrt::box_value(pane::Text(L"CiBuilderBankHeader")));

            index = pane::MakeNumberBox(outer ? L"CiBuilderOuterNumberName" : L"CiBuilderInnerNumberName", 0.0, 127.0);
            index.Header(winrt::box_value(pane::Text(L"CiBuilderNumberHeader")));

            bank.ValueChanged([weak, outer](wuxc::NumberBox const& sender, wuxc::NumberBoxValueChangedEventArgs const& args)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    if (auto const number = BoxNumber(args.NewValue(), sender.Maximum()))
                    {
                        EditController(*self, outer, [number](Controller& controller)
                        {
                            controller.Bank = *number;
                        });
                    }
                    else
                    {
                        pane::RefreshDetail(*self);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change a control's bank in the Profile Builder.")
            });

            index.ValueChanged([weak, outer](wuxc::NumberBox const& sender, wuxc::NumberBoxValueChangedEventArgs const& args)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    if (auto const number = BoxNumber(args.NewValue(), sender.Maximum()))
                    {
                        EditController(*self, outer, [number](Controller& controller)
                        {
                            controller.Index = *number;
                        });
                    }
                    else
                    {
                        pane::RefreshDetail(*self);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change a control's number in the Profile Builder.")
            });

            numbers.Children().Append(bank);
            numbers.Children().Append(index);
            panel.Children().Append(numbers);

            return panel;
        }

        void ShowController(
            _In_ Controller const& controller,
            _In_ wuxc::ComboBox const& kind,
            _In_ wuxc::NumberBox const& bank,
            _In_ wuxc::NumberBox const& index)
        {
            SelectChoiceByValue(kind, static_cast<int32_t>(controller.Kind));

            pane::Show(bank, IsParameter(controller.Kind));
            bank.Value(controller.Bank);

            index.Maximum(IsPerNote(controller.Kind) ? 255.0 : 127.0);
            index.Value(controller.Index);
        }

        bool CanListen(_In_ BuilderState const& state) noexcept
        {
            auto const* instrument = pane::Instrument(state);
            return instrument != nullptr && !instrument->EndpointDeviceId.empty() && static_cast<bool>(state.Host.StartLearn);
        }

        bool CanSend(_In_ BuilderState const& state) noexcept
        {
            auto const* instrument = pane::Instrument(state);
            return instrument != nullptr && !instrument->EndpointDeviceId.empty() && static_cast<bool>(state.Host.SendOnce);
        }

        // The lowest number the profile leaves free that this direction doesn't use yet.
        std::optional<uint8_t> FreeNumber(_In_ BuilderState const& state)
        {
            std::array<bool, 128> used{};

            for (auto const& row : state.Work.Rows)
            {
                if (row.Way != state.Way)
                {
                    continue;
                }

                for (auto const* controller : { &row.Outer, &row.Inner })
                {
                    if (controller->Kind == ControllerKind::ControlChange)
                    {
                        used[controller->Index & 0x7F] = true;
                    }
                }
            }

            for (uint8_t number = 0; number < 128; number++)
            {
                if (CcCatalog(number).Role == CcRole::Free && !used[number])
                {
                    return number;
                }
            }

            return std::nullopt;
        }

        void AddControl(_In_ BuilderState& state)
        {
            auto const number = FreeNumber(state);
            auto* added = number.has_value() ? AddRow(state.Work, state.Way, ControlChange(*number)) : nullptr;

            if (added == nullptr)
            {
                pane::SetStatus(state, pane::Text(L"CiBuilderStatusFull"));
                return;
            }

            auto const id = added->Id;

            state.Dirty = true;
            pane::Changed(state, true);
            pane::SelectRow(state, state.Way, id);

            if (state.OuterIndex != nullptr)
            {
                state.OuterIndex.Focus(wux::FocusState::Programmatic);
            }
        }

        void SendTryValue(_In_ BuilderState& state)
        {
            auto const* row = SelectedRow(state);
            auto const* instrument = pane::Instrument(state);

            if (row == nullptr || instrument == nullptr || !CanSend(state))
            {
                pane::SetStatus(state, pane::Text(L"CiBuilderStatusCantSend"));
                return;
            }

            auto const maximum = TestValueMaximum(row->Outer, instrument->Midi2);
            auto const boxValue = state.TryValue.Value();
            auto const value = std::isnan(boxValue) ?
                (maximum / 2 + 1) :
                static_cast<uint32_t>(std::clamp(std::round(boxValue), 0.0, static_cast<double>(maximum)));

            auto const words = TestMessage(row->Outer, state.Work.Group, state.Work.Channel, value, instrument->Midi2);

            if (words.empty())
            {
                pane::SetStatus(state, pane::Text(L"CiBuilderStatusCantTryPerNote"));
                return;
            }

            if (!state.Host.SendOnce(*instrument, words))
            {
                pane::SetStatus(state, pane::Text(L"CiBuilderStatusCantSend"));
                return;
            }

            state.TriedRowId = row->Id;
            pane::SetStatus(state, pane::Fill(L"CiBuilderStatusSent", pane::Label(state, row->Outer), std::to_wstring(value)));
            pane::RefreshDetail(state);

            if (state.TryAnswer.Children().Size() > 1)
            {
                if (auto const yes = state.TryAnswer.Children().GetAt(1).try_as<wuxc::Control>())
                {
                    yes.Focus(wux::FocusState::Programmatic);
                }
            }
        }

        wux::UIElement MakeTryPanel(_In_ std::shared_ptr<BuilderState> const& state)
        {
            std::weak_ptr<BuilderState> weak = state;

            state->TryPanel = wuxc::StackPanel{};
            state->TryPanel.Spacing(8.0);

            auto heading = pane::MakeText(pane::Text(L"CiBuilderTryHeading"));
            heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            wux::Automation::AutomationProperties::SetHeadingLevel(heading, wux::Automation::Peers::AutomationHeadingLevel::Level3);
            state->TryPanel.Children().Append(heading);

            state->TryContext = pane::MakeText({});
            state->TryPanel.Children().Append(state->TryContext);

            wuxc::StackPanel sendRow{};
            sendRow.Orientation(wuxc::Orientation::Horizontal);
            sendRow.Spacing(8.0);

            state->TryValue = pane::MakeNumberBox(L"CiBuilderTryValueName", 0.0, 127.0);
            state->TryValue.Header(winrt::box_value(pane::Text(L"CiBuilderTryValueHeader")));
            state->TryValue.MinWidth(140.0);
            sendRow.Children().Append(state->TryValue);

            auto send = pane::MakeButton(L"CiBuilderTrySend");
            send.VerticalAlignment(wux::VerticalAlignment::Bottom);
            send.Click([weak](auto&&, auto&&)
            {
                try
                {
                    if (auto const self = weak.lock())
                    {
                        SendTryValue(*self);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to send a test value from the Profile Builder.")
            });
            sendRow.Children().Append(send);
            state->TryPanel.SizeChanged([sendRow, send](auto&&, wux::SizeChangedEventArgs const& args)
            {
                try
                {
                    auto const fits = args.NewSize().Width >= 140.0 + sendRow.Spacing() + send.DesiredSize().Width;
                    sendRow.Orientation(fits ? wuxc::Orientation::Horizontal : wuxc::Orientation::Vertical);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to arrange the Profile Builder test value.")
            });

            state->TryPanel.Children().Append(sendRow);

            auto warning = pane::MakeText(pane::Text(L"CiBuilderTryWarning"));
            warning.Opacity(0.8);
            state->TryPanel.Children().Append(warning);

            state->TryAnswer = wuxc::StackPanel{};
            state->TryAnswer.Spacing(8.0);

            state->TryQuestion = pane::MakeText({});
            state->TryAnswer.Children().Append(state->TryQuestion);

            auto yes = pane::MakeButton(L"CiBuilderTryYes");
            yes.Click([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();
                    auto* row = self != nullptr ? SelectedRow(*self) : nullptr;

                    if (row == nullptr)
                    {
                        return;
                    }

                    row->Answer = Response::Confirmed;
                    self->TriedRowId = 0;
                    Edited(*self, false);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to confirm a control in the Profile Builder.")
            });

            auto no = pane::MakeButton(L"CiBuilderTryNo");
            no.Click([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr)
                    {
                        return;
                    }

                    self->TriedRowId = 0;
                    pane::RefreshDetail(*self);
                    self->OuterIndex.Focus(wux::FocusState::Programmatic);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to go back to a control in the Profile Builder.")
            });

            wuxc::StackPanel answers{};
            answers.Orientation(wuxc::Orientation::Horizontal);
            answers.Spacing(8.0);
            answers.Children().Append(yes);
            answers.Children().Append(no);
            state->TryAnswer.Children().Append(answers);
            state->TryPanel.Children().Append(state->TryAnswer);

            return state->TryPanel;
        }

        wux::UIElement MakeDetail(_In_ std::shared_ptr<BuilderState> const& state)
        {
            std::weak_ptr<BuilderState> weak = state;

            state->Detail = wuxc::StackPanel{};
            state->Detail.Spacing(12.0);
            state->Detail.Padding(wux::ThicknessHelper::FromLengths(0.0, 0.0, 12.0, 12.0));

            state->DetailHeading = pane::MakeHeading({});
            state->Detail.Children().Append(state->DetailHeading);

            state->DetailEmpty = pane::MakeText(pane::Text(L"CiBuilderDetailEmpty"));
            state->Detail.Children().Append(state->DetailEmpty);

            state->DetailBody = wuxc::StackPanel{};
            state->DetailBody.Spacing(12.0);
            auto body = state->DetailBody.Children();

            state->TitleBox = wuxc::TextBox{};
            state->TitleBox.FontSize(pane::TextSize);
            state->TitleBox.Header(winrt::box_value(pane::Text(L"CiBuilderTitleHeader")));
            state->TitleBox.MaxLength(static_cast<int32_t>(MaximumTitleLength));
            pane::SetName(state->TitleBox, pane::Text(L"CiBuilderTitleHeader"));

            state->TitleBox.TextChanged([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    auto* row = SelectedRow(*self);

                    if (row == nullptr || row->Standard)
                    {
                        return;
                    }

                    row->Title = std::wstring{ self->TitleBox.Text() };
                    self->Dirty = true;
                    self->DetailHeading.Text(pane::RowTitle(*self, *row));
                    pane::RefreshSelectedItem(*self);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to rename a control in the Profile Builder.")
            });

            body.Append(state->TitleBox);

            // The instrument side.
            state->OuterHeading = pane::MakeText({});
            state->OuterHeading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            wux::Automation::AutomationProperties::SetHeadingLevel(state->OuterHeading, wux::Automation::Peers::AutomationHeadingLevel::Level3);
            body.Append(state->OuterHeading);

            body.Append(MakeControllerEditors(state, true, state->OuterKind, state->OuterBank, state->OuterIndex));

            state->RowLearnButton = wuxc::Button{};
            state->RowLearnButton.FontSize(pane::TextSize);
            state->RowLearnButton.Click([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || SelectedRow(*self) == nullptr)
                    {
                        return;
                    }

                    if (self->Learning == LearnMode::OneRow && self->LearnRowId == self->SelectedRowId)
                    {
                        pane::SetLearning(*self, LearnMode::Off, 0);
                    }
                    else
                    {
                        pane::SetLearning(*self, LearnMode::OneRow, self->SelectedRowId);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to learn a control in the Profile Builder.")
            });
            body.Append(state->RowLearnButton);

            state->ObservedText = pane::MakeText({});
            body.Append(state->ObservedText);

            // The app side.
            state->InnerHeading = pane::MakeText({});
            state->InnerHeading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            wux::Automation::AutomationProperties::SetHeadingLevel(state->InnerHeading, wux::Automation::Peers::AutomationHeadingLevel::Level3);
            body.Append(state->InnerHeading);

            state->InnerEditors = MakeControllerEditors(state, false, state->InnerKind, state->InnerBank, state->InnerIndex);
            body.Append(state->InnerEditors);

            state->InnerFixed = pane::MakeText({});
            body.Append(state->InnerFixed);

            state->RangeNote = pane::MakeText(pane::Text(L"CiBuilderRangeNote"));
            body.Append(state->RangeNote);

            state->SourceText = pane::MakeText({});
            state->SourceText.Opacity(0.8);
            body.Append(state->SourceText);

            // A control MIDI Learn found that nobody has accepted yet.
            state->CapturedActions = wuxc::StackPanel{};
            state->CapturedActions.Orientation(wuxc::Orientation::Horizontal);
            state->CapturedActions.Spacing(8.0);

            auto accept = pane::MakeButton(L"CiBuilderCapturedAccept");
            accept.Click([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();
                    auto* row = self != nullptr ? SelectedRow(*self) : nullptr;

                    if (row == nullptr)
                    {
                        return;
                    }

                    row->Source = RowSource::Learned;
                    Edited(*self, true);
                    self->TitleBox.Focus(wux::FocusState::Programmatic);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to accept a captured control in the Profile Builder.")
            });

            auto discard = pane::MakeButton(L"CiBuilderCapturedDiscard");
            discard.Click([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || !RemoveRow(self->Work, self->SelectedRowId))
                    {
                        return;
                    }

                    self->SelectedRowId = 0;
                    Edited(*self, true);
                    self->List.Focus(wux::FocusState::Programmatic);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to discard a captured control in the Profile Builder.")
            });

            state->CapturedActions.Children().Append(accept);
            state->CapturedActions.Children().Append(discard);
            body.Append(state->CapturedActions);

            // What the synth does with a standard function.
            state->ResponseBox = wuxc::ComboBox{};
            state->ResponseBox.FontSize(pane::TextSize);
            state->ResponseBox.Header(winrt::box_value(pane::Text(L"CiBuilderResponseHeader")));
            pane::SetName(state->ResponseBox, pane::Text(L"CiBuilderResponseHeader"));
            AppendChoice(state->ResponseBox.Items(), std::wstring_view{ pane::Text(L"CiBuilderResponseNotChecked") }, static_cast<int32_t>(Response::NotChecked));
            AppendChoice(state->ResponseBox.Items(), std::wstring_view{ pane::Text(L"CiBuilderResponseConfirmed") }, static_cast<int32_t>(Response::Confirmed));
            AppendChoice(state->ResponseBox.Items(), std::wstring_view{ pane::Text(L"CiBuilderResponseNotAvailable") }, static_cast<int32_t>(Response::NotAvailable));

            state->ResponseBox.SelectionChanged([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    auto* row = SelectedRow(*self);
                    auto const value = SelectedChoiceValue(self->ResponseBox, -1);

                    if (row == nullptr || !row->Standard || value < 0 || static_cast<Response>(value) == row->Answer)
                    {
                        return;
                    }

                    row->Answer = static_cast<Response>(value);
                    Edited(*self, false);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change a control's response in the Profile Builder.")
            });

            body.Append(state->ResponseBox);
            body.Append(MakeTryPanel(state));

            state->RemoveButton = pane::MakeButton(L"CiBuilderRemoveButton");
            state->RemoveButton.Click([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || !RemoveRow(self->Work, self->SelectedRowId))
                    {
                        return;
                    }

                    StopRowLearn(*self);
                    self->SelectedRowId = 0;
                    Edited(*self, true);
                    self->List.Focus(wux::FocusState::Programmatic);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to remove a control in the Profile Builder.")
            });
            body.Append(state->RemoveButton);

            state->Detail.Children().Append(state->DetailBody);

            wuxc::ScrollViewer scroller{};
            scroller.Content(state->Detail);
            scroller.VerticalScrollBarVisibility(wuxc::ScrollBarVisibility::Auto);
            pane::SetName(scroller, pane::Text(L"CiBuilderDetailName"));
            return scroller;
        }

        wux::UIElement MakeToolbar(_In_ std::shared_ptr<BuilderState> const& state, _In_ wuxc::Grid const& page)
        {
            std::weak_ptr<BuilderState> weak = state;

            wuxc::StackPanel toolbar{};
            toolbar.Spacing(8.0);

            state->Search = wuxc::TextBox{};
            state->Search.FontSize(pane::TextSize);
            state->Search.PlaceholderText(pane::Text(L"CiBuilderSearchPlaceholder"));
            pane::SetName(state->Search, pane::Text(L"CiBuilderSearchName"));

            state->Search.TextChanged([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    self->Filter = std::wstring{ self->Search.Text() };
                    pane::RebuildList(*self);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to search the Profile Builder's controls.")
            });

            toolbar.Children().Append(state->Search);

            wuxc::StackPanel actions{};
            actions.Orientation(wuxc::Orientation::Horizontal);
            actions.Spacing(8.0);
            toolbar.Children().Append(actions);

            auto add = pane::MakeButton(L"CiBuilderAddButton");
            add.Click([weak](auto&&, auto&&)
            {
                try
                {
                    if (auto const self = weak.lock())
                    {
                        AddControl(*self);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to add a control in the Profile Builder.")
            });
            actions.Children().Append(add);

            state->LearnButton = wuxp::ToggleButton{};
            state->LearnButton.FontSize(pane::TextSize);
            state->LearnButton.Content(winrt::box_value(pane::Text(L"CiBuilderLearnToggle")));
            pane::SetName(state->LearnButton, pane::Text(L"CiBuilderLearnToggle"));
            wuxc::ToolTipService::SetToolTip(state->LearnButton, winrt::box_value(pane::Text(L"CiBuilderLearnToggleTip")));

            auto const onLearnToggled = [weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    auto const on = self->LearnButton.IsChecked() != nullptr && self->LearnButton.IsChecked().Value();
                    pane::SetLearning(*self, on ? LearnMode::NewRows : LearnMode::Off, 0);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to turn MIDI Learn on or off in the Profile Builder.")
            };

            state->LearnButton.Checked(onLearnToggled);
            state->LearnButton.Unchecked(onLearnToggled);
            actions.Children().Append(state->LearnButton);

            // Measure the page, not the horizontal stack. The stack can keep its full width
            // when the pane moves into a narrower window and clips it.
            page.SizeChanged([toolbar, search = state->Search, actions](auto&&, wux::SizeChangedEventArgs const& args)
            {
                try
                {
                    constexpr double searchWidth = 260.0;
                    auto const fits = args.NewSize().Width >= searchWidth + toolbar.Spacing() + actions.DesiredSize().Width;
                    if (fits != (toolbar.Orientation() == wuxc::Orientation::Horizontal))
                    {
                        toolbar.Orientation(fits ? wuxc::Orientation::Horizontal : wuxc::Orientation::Vertical);
                        search.Width(fits ? searchWidth : std::numeric_limits<double>::quiet_NaN());
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to arrange the Profile Builder toolbar.")
            });

            return toolbar;
        }

        wux::UIElement MakeListArea(_In_ std::shared_ptr<BuilderState> const& state)
        {
            std::weak_ptr<BuilderState> weak = state;

            wuxc::Grid area{};
            area.RowSpacing(4.0);

            for (auto const height : { wux::GridLengthHelper::Auto(), wux::GridLength{ 1.0, wux::GridUnitType::Star } })
            {
                wuxc::RowDefinition row{};
                row.Height(height);
                area.RowDefinitions().Append(row);
            }

            // The headings line up with the item's columns, inside the item's padding.
            auto headings = MakeColumns();
            headings.Padding(wux::ThicknessHelper::FromLengths(16.0, 0.0, 12.0, 0.0));

            for (int32_t column = 0; column < 4; column++)
            {
                auto text = pane::MakeText({}, false);
                text.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                text.TextTrimming(wux::TextTrimming::CharacterEllipsis);
                wuxc::Grid::SetColumn(text, column);
                headings.Children().Append(text);
                state->ColumnHeadings[static_cast<size_t>(column)] = text;
            }

            area.Children().Append(headings);

            state->List = wuxc::ListView{};
            state->List.SelectionMode(wuxc::ListViewSelectionMode::Single);
            pane::SetName(state->List, pane::Text(L"CiBuilderListName"));
            wuxc::Grid::SetRow(state->List, 1);

            state->List.SelectionChanged([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    auto const id = ItemRowId(self->List.SelectedItem());

                    if (id == 0 || id == self->SelectedRowId)
                    {
                        return;
                    }

                    self->SelectedRowId = id;
                    StopRowLearn(*self);
                    pane::RefreshDetail(*self);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to select a control in the Profile Builder.")
            });

            area.Children().Append(state->List);
            area.SizeChanged([weak, headings](auto&&, wux::SizeChangedEventArgs const& args)
            {
                try
                {
                    auto const compact = args.NewSize().Width < TableWidth;
                    if (auto const self = weak.lock(); self && self->CompactList != compact)
                    {
                        self->CompactList = compact;
                        pane::Show(headings, !compact);
                        pane::RebuildList(*self);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to arrange the Profile Builder list.")
            });

            return area;
        }
    }

    namespace pane
    {
        _Use_decl_annotations_
        wux::UIElement MakeControlsPage(std::shared_ptr<BuilderState> const& state)
        {
            std::weak_ptr<BuilderState> weak = state;

            wuxc::Grid page{};
            page.RowSpacing(8.0);

            for (auto const height : { wux::GridLengthHelper::Auto(), wux::GridLengthHelper::Auto(), wux::GridLengthHelper::Auto(), wux::GridLength{ 1.0, wux::GridUnitType::Star }, wux::GridLengthHelper::Auto() })
            {
                wuxc::RowDefinition row{};
                row.Height(height);
                page.RowDefinitions().Append(row);
            }

            state->DirectionChoice = wuxc::RadioButtons{};
            state->DirectionChoice.Header(MakeText(Text(L"CiBuilderDirectionHeader")));
            state->DirectionChoice.MaxColumns(2);
            state->DirectionChoice.Loaded([](winrt::Windows::Foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    auto const directions = sender.as<wuxc::RadioButtons>();
                    for (uint32_t i = 0; i < directions.Items().Size(); ++i)
                    {
                        if (auto const choice = directions.ContainerFromIndex(static_cast<int32_t>(i)).try_as<wuxc::RadioButton>())
                        {
                            choice.FontSize(TextSize);
                        }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to size the Profile Builder direction labels.")
            });
            state->DirectionChoice.SizeChanged([](winrt::Windows::Foundation::IInspectable const& sender, wux::SizeChangedEventArgs const& args)
            {
                try
                {
                    sender.as<wuxc::RadioButtons>().MaxColumns(args.NewSize().Width < 260.0 ? 1 : 2);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to arrange the Profile Builder directions.")
            });
            SetName(state->DirectionChoice, Text(L"CiBuilderDirectionHeader"));
            AppendChoice(state->DirectionChoice.Items(), std::wstring_view{ Text(L"CiBuilderDirectionFrom") }, static_cast<int32_t>(Direction::FromInstrument));
            AppendChoice(state->DirectionChoice.Items(), std::wstring_view{ Text(L"CiBuilderDirectionTo") }, static_cast<int32_t>(Direction::ToInstrument));

            state->DirectionChoice.SelectionChanged([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    auto const value = SelectedChoiceValue(self->DirectionChoice, -1);

                    if (value < 0 || static_cast<Direction>(value) == self->Way)
                    {
                        return;
                    }

                    if (self->Learning == LearnMode::OneRow)
                    {
                        SetLearning(*self, LearnMode::Off, 0);
                    }

                    self->Way = static_cast<Direction>(value);
                    self->SelectedRowId = 0;

                    RefreshDirection(*self);
                    RebuildList(*self);
                    RefreshDetail(*self);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change direction in the Profile Builder.")
            });

            page.Children().Append(state->DirectionChoice);

            state->DirectionNote = MakeText({});
            state->DirectionNote.Opacity(0.8);
            state->DirectionNote.MaxLines(2);
            state->DirectionNote.TextTrimming(wux::TextTrimming::CharacterEllipsis);
            wuxc::Grid::SetRow(state->DirectionNote, 1);
            page.Children().Append(state->DirectionNote);

            auto toolbar = MakeToolbar(state, page);
            wuxc::Grid::SetRow(toolbar.as<wux::FrameworkElement>(), 2);
            page.Children().Append(toolbar);

            // The list beside its details when there's room, above them when there isn't.
            wuxc::Grid body{};
            wuxc::Grid::SetRow(body, 3);

            wuxc::ColumnDefinition listColumn{};
            listColumn.Width(wux::GridLength{ 1.0, wux::GridUnitType::Star });
            wuxc::ColumnDefinition detailColumn{};
            detailColumn.Width(wux::GridLength{ 0.0, wux::GridUnitType::Pixel });
            body.ColumnDefinitions().Append(listColumn);
            body.ColumnDefinitions().Append(detailColumn);

            wuxc::RowDefinition listRow{};
            listRow.Height(wux::GridLength{ 1.0, wux::GridUnitType::Star });
            wuxc::RowDefinition detailRow{};
            detailRow.Height(wux::GridLength{ 1.5, wux::GridUnitType::Star });
            body.RowDefinitions().Append(listRow);
            body.RowDefinitions().Append(detailRow);

            auto listArea = MakeListArea(state);
            body.Children().Append(listArea);

            auto detail = MakeDetail(state).as<wux::FrameworkElement>();
            wuxc::Grid::SetRow(detail, 1);
            body.Children().Append(detail);

            body.SizeChanged([detailColumn, detailRow, detail](winrt::Windows::Foundation::IInspectable const& sender, wux::SizeChangedEventArgs const& args)
            {
                try
                {
                    auto const grid = sender.as<wuxc::Grid>();
                    auto const wide = args.NewSize().Width >= WideLayoutWidth;

                    grid.ColumnSpacing(wide ? 12.0 : 0.0);
                    grid.RowSpacing(wide ? 0.0 : 8.0);
                    detailColumn.Width(wux::GridLength{ wide ? DetailWidth : 0.0, wux::GridUnitType::Pixel });
                    detailRow.Height(wux::GridLength{ wide ? 0.0 : 1.5, wux::GridUnitType::Star });
                    wuxc::Grid::SetColumn(detail, wide ? 1 : 0);
                    wuxc::Grid::SetRow(detail, wide ? 0 : 1);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to lay out the Profile Builder.")
            });

            page.Children().Append(body);

            state->ListSummary = MakeText({});
            state->ListSummary.Opacity(0.8);
            wuxc::Grid::SetRow(state->ListSummary, 4);
            page.Children().Append(state->ListSummary);

            return page;
        }

        _Use_decl_annotations_
        void RebuildList(BuilderState& state) noexcept
        {
            try
            {
                if (state.List == nullptr)
                {
                    return;
                }

                auto const visible = VisibleRows(state);
                auto items = state.List.Items();

                int32_t selected{ -1 };

                {
                    UpdateScope const updating{ state };

                    auto same = items.Size() == visible.size();

                    for (uint32_t i = 0; same && i < items.Size(); i++)
                    {
                        same = ItemRowId(items.GetAt(i)) == visible[i]->Id;
                    }

                    if (same)
                    {
                        for (uint32_t i = 0; i < items.Size(); i++)
                        {
                            FillItem(items.GetAt(i).as<wuxc::ListViewItem>(), state, *visible[i]);
                        }
                    }
                    else
                    {
                        items.Clear();

                        for (auto const* row : visible)
                        {
                            items.Append(MakeItem(state, *row));
                        }
                    }

                    for (size_t i = 0; i < visible.size(); i++)
                    {
                        if (visible[i]->Id == state.SelectedRowId)
                        {
                            selected = static_cast<int32_t>(i);
                        }
                    }

                    state.List.SelectedIndex(selected);
                }

                if (selected >= 0)
                {
                    state.List.ScrollIntoView(items.GetAt(static_cast<uint32_t>(selected)));
                }

                if (state.Way == Direction::FromInstrument)
                {
                    auto const count = static_cast<uint32_t>(std::count_if(state.Work.Rows.begin(), state.Work.Rows.end(), [](ControlRow const& row)
                    {
                        return row.Way == Direction::FromInstrument;
                    }));

                    state.ListSummary.Text(::midiapp::resources::FormatCount(L"CiBuilderSummaryFromOne", L"CiBuilderSummaryFromMany", count));
                }
                else
                {
                    state.ListSummary.Text(::midiapp::resources::FormatString(
                        L"CiBuilderSummaryTo",
                        state.Checked.StandardConfirmed,
                        state.Checked.StandardNotChecked,
                        state.Checked.StandardNotAvailable));
                }

                state.LearnButton.IsEnabled(CanListen(state) || state.Learning != LearnMode::Off);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the Profile Builder's controls.")
        }

        _Use_decl_annotations_
        void RefreshSelectedItem(BuilderState& state) noexcept
        {
            try
            {
                auto const* row = SelectedRow(state);

                if (row == nullptr || state.List == nullptr)
                {
                    return;
                }

                auto const items = state.List.Items();

                for (uint32_t i = 0; i < items.Size(); i++)
                {
                    if (ItemRowId(items.GetAt(i)) == row->Id)
                    {
                        FillItem(items.GetAt(i).as<wuxc::ListViewItem>(), state, *row);
                        return;
                    }
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to refresh a Profile Builder control.")
        }

        _Use_decl_annotations_
        void RefreshDirection(BuilderState& state) noexcept
        {
            try
            {
                if (state.DirectionChoice == nullptr)
                {
                    return;
                }

                UpdateScope const updating{ state };

                SelectChoiceByValue(state.DirectionChoice, static_cast<int32_t>(state.Way));

                auto const keys = HeadingKeys(state.Way);

                for (size_t column = 0; column < keys.size(); column++)
                {
                    state.ColumnHeadings[column].Text(Text(keys[column]));
                }

                auto const* instrument = Instrument(state);
                auto const name = instrument != nullptr ? instrument->Name : std::wstring{ Text(L"CiBuilderTheInstrument") };

                state.DirectionNote.Text(Fill(state.Way == Direction::FromInstrument ? L"CiBuilderDirectionFromNote" : L"CiBuilderDirectionToNote", name));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change direction in the Profile Builder.")
        }

        _Use_decl_annotations_
        void RefreshDetail(BuilderState& state) noexcept
        {
            try
            {
                if (state.Detail == nullptr)
                {
                    return;
                }

                UpdateScope const updating{ state };

                auto const* row = SelectedRow(state);

                Show(state.DetailEmpty, row == nullptr);
                Show(state.DetailBody, row != nullptr);

                if (row == nullptr)
                {
                    state.DetailHeading.Text(Text(L"CiBuilderDetailNone"));
                    state.DetailRowId = 0;
                    return;
                }

                auto const* instrument = Instrument(state);
                auto const from = row->Way == Direction::FromInstrument;
                auto const captured = row->Source == RowSource::Captured;
                auto const title = RowTitle(state, *row);
                auto const newRow = state.DetailRowId != row->Id;

                state.DetailRowId = row->Id;
                state.DetailHeading.Text(title);

                // A standard function keeps the profile's name.
                state.TitleBox.IsReadOnly(row->Standard);

                auto unnamed = *row;
                unnamed.Title.clear();
                state.TitleBox.PlaceholderText(RowTitle(state, unnamed));

                auto const shown = row->Standard ? title : row->Title;

                if (std::wstring_view{ state.TitleBox.Text() } != shown)
                {
                    state.TitleBox.Text(shown);
                }

                state.OuterHeading.Text(Text(from ? L"CiBuilderOuterHeadingFrom" : L"CiBuilderOuterHeadingTo"));
                ShowController(row->Outer, state.OuterKind, state.OuterBank, state.OuterIndex);

                // A standard function reaches the synth as a control change.
                state.OuterKind.IsEnabled(!row->Standard);

                auto const learningThis = state.Learning == LearnMode::OneRow && state.LearnRowId == row->Id;
                auto const learnKey =
                    learningThis ? L"CiBuilderRowLearnStop" :
                    !from ? L"CiBuilderRowLearnOutput" :
                    row->Seen.Any ? L"CiBuilderRowLearnAgain" :
                    L"CiBuilderRowLearn";

                state.RowLearnButton.Content(winrt::box_value(Text(learnKey)));
                SetName(state.RowLearnButton, Text(learnKey));
                state.RowLearnButton.IsEnabled(learningThis || CanListen(state));

                Show(state.ObservedText, row->Seen.Any);

                if (row->Seen.Any)
                {
                    state.ObservedText.Text(::midiapp::resources::FormatString(
                        L"CiBuilderObserved",
                        row->Seen.Last,
                        row->Seen.Lowest,
                        row->Seen.Highest,
                        row->Seen.Bits));
                }

                state.InnerHeading.Text(Text(from ? L"CiBuilderInnerHeadingFrom" : L"CiBuilderInnerHeadingTo"));

                Show(state.InnerEditors, !row->Standard);
                Show(state.InnerFixed, row->Standard);

                if (row->Standard)
                {
                    state.InnerFixed.Text(Fill(L"CiBuilderInnerFixed", Label(state, row->Inner)));
                }
                else
                {
                    ShowController(row->Inner, state.InnerKind, state.InnerBank, state.InnerIndex);
                }

                Show(state.RangeNote, from && row->Seen.Any);

                auto const instrumentName = instrument != nullptr ? instrument->Name : std::wstring{ Text(L"CiBuilderTheInstrument") };

                switch (row->Source)
                {
                case RowSource::Captured:
                    state.SourceText.Text(Fill(L"CiBuilderSourceCaptured", instrumentName));
                    break;
                case RowSource::Learned:
                    state.SourceText.Text(Fill(L"CiBuilderSourceLearned", instrumentName));
                    break;
                default:
                    state.SourceText.Text(Text(L"CiBuilderSourceManual"));
                    break;
                }

                Show(state.CapturedActions, captured);

                Show(state.ResponseBox, row->Standard);

                if (row->Standard)
                {
                    SelectChoiceByValue(state.ResponseBox, static_cast<int32_t>(row->Answer));
                }

                auto const canTry = row->Standard && static_cast<bool>(state.Host.SendOnce);
                Show(state.TryPanel, canTry);

                if (canTry)
                {
                    auto const midi2 = instrument != nullptr && instrument->Midi2;
                    auto const maximum = TestValueMaximum(row->Outer, midi2);

                    state.TryContext.Text(::midiapp::resources::FormatString(
                        L"CiBuilderTryContext",
                        instrumentName,
                        state.Work.Group + 1,
                        state.Work.Channel + 1,
                        Label(state, row->Outer)));

                    state.TryValue.Maximum(static_cast<double>(maximum));

                    if (newRow || std::isnan(state.TryValue.Value()) || state.TryValue.Value() > maximum)
                    {
                        state.TryValue.Value(static_cast<double>(maximum / 2 + 1));
                    }

                    state.TryValue.LargeChange(midi2 ? static_cast<double>(maximum / 16) : 16.0);
                    state.TryValue.IsEnabled(CanSend(state));

                    Show(state.TryAnswer, state.TriedRowId == row->Id);
                    state.TryQuestion.Text(Fill(L"CiBuilderTryQuestion", title));
                }

                Show(state.RemoveButton, !row->Standard && !captured);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show a Profile Builder control.")
        }
    }
}
