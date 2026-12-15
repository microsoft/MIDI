// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Several rows of the action list picked at once. The fields show the first picked row, a field
// the rows disagree on is left blank, and a change to one field goes to every picked row while
// leaving their other fields as they were. One undo puts them all back.

#include "pch.h"
#include "EditorWindow.xaml.h"

#include "StringResources.h"

#include <cmath>
#include <limits>

namespace resources = ::midiglass::resources;

namespace winrt::midiglass::implementation
{
    namespace
    {
        // Which end of its range the value box, or the second value box, sets on this row. The
        // same rule the inspector uses to label the boxes. False when the row has no such box.
        bool ValueBoxEnd(_In_ glass::ControlMessage const& message, _In_ bool secondBox, _Out_ bool& editsMaximum)
        {
            editsMaximum = false;

            auto const landsOn =
                (message.Position >= 0 && message.Trigger != glass::MessageTrigger::TurnsOff) ||
                message.Trigger == glass::MessageTrigger::TurnsOn ||
                message.Trigger == glass::MessageTrigger::Touched;

            auto const letsGo =
                message.Trigger == glass::MessageTrigger::TurnsOff ||
                message.Trigger == glass::MessageTrigger::Released;

            auto const hasSecond = !landsOn && !letsGo;

            if (secondBox)
            {
                if (!hasSecond)
                {
                    return false;
                }

                editsMaximum = message.Kind != glass::MessageKind::Note;
                return true;
            }

            if (message.Kind == glass::MessageKind::Note)
            {
                editsMaximum = !letsGo;
            }
            else
            {
                editsMaximum = landsOn;
            }

            return true;
        }

        void ShowMixed(_In_ controls::ComboBox const& combo, _In_ bool mixed)
        {
            if (mixed)
            {
                combo.SelectedIndex(-1);
                combo.PlaceholderText(resources::GetString(L"MessageFieldMixed"));
            }
            else
            {
                combo.PlaceholderText(winrt::hstring{});
            }
        }

        void ShowMixed(_In_ controls::NumberBox const& box, _In_ bool mixed)
        {
            if (mixed)
            {
                box.Value(std::numeric_limits<double>::quiet_NaN());
                box.PlaceholderText(resources::GetString(L"MessageFieldMixed"));
            }
            else
            {
                box.PlaceholderText(winrt::hstring{});
            }
        }
    }

    std::vector<size_t> EditorWindow::SelectedMessageIndexes() const
    {
        std::vector<size_t> indexes{};

        auto const* const control = SingleSelectedControl();

        if (control == nullptr || m_messageIndex < 0 || m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
        {
            return indexes;
        }

        auto const primary = static_cast<size_t>(m_messageIndex);

        // The picked rows belong to the control they were picked on, and only while the row
        // being shown is one of them. Anything else falls back to the one row.
        auto const stillValid =
            m_messageSelectionControlId == control->Id &&
            m_messageIndexes.size() > 1 &&
            std::find(m_messageIndexes.begin(), m_messageIndexes.end(), primary) != m_messageIndexes.end() &&
            std::all_of(m_messageIndexes.begin(), m_messageIndexes.end(),
                [control](size_t index) { return index < control->Messages.size(); });

        if (!stillValid)
        {
            indexes.push_back(primary);
            return indexes;
        }

        indexes = m_messageIndexes;
        return indexes;
    }

    bool EditorWindow::IsEditingSeveralMessages() const
    {
        return SelectedMessageIndexes().size() > 1;
    }

    void EditorWindow::ForgetMessageSelection() noexcept
    {
        m_messageIndexes.clear();
        m_messageSelectionControlId.clear();
    }

    void EditorWindow::ReadMessageSelection()
    {
        m_messageIndexes.clear();
        m_messageSelectionControlId.clear();

        auto const* const control = SingleSelectedControl();

        if (control == nullptr)
        {
            m_messageIndex = -1;
            return;
        }

        for (auto const& range : MessageList().SelectedRanges())
        {
            for (int32_t index = range.FirstIndex(); index <= range.LastIndex(); ++index)
            {
                if (index >= 0 && index < static_cast<int32_t>(control->Messages.size()))
                {
                    m_messageIndexes.push_back(static_cast<size_t>(index));
                }
            }
        }

        std::sort(m_messageIndexes.begin(), m_messageIndexes.end());
        m_messageIndexes.erase(std::unique(m_messageIndexes.begin(), m_messageIndexes.end()), m_messageIndexes.end());

        m_messageSelectionControlId = control->Id;

        // The fields show the first picked row.
        m_messageIndex = m_messageIndexes.empty() ? -1 : static_cast<int32_t>(m_messageIndexes.front());
    }

    void EditorWindow::RestoreMessageSelection()
    {
        auto const indexes = SelectedMessageIndexes();

        if (indexes.empty())
        {
            return;
        }

        MessageList().SelectedIndex(static_cast<int32_t>(indexes.front()));

        for (size_t i = 1; i < indexes.size(); ++i)
        {
            MessageList().SelectRange(xaml::Data::ItemIndexRange{ static_cast<int32_t>(indexes[i]), 1 });
        }

        MessageList().ScrollIntoView(MessageList().SelectedItem());
    }

    void EditorWindow::ShowMessageSelectionNote()
    {
        auto const count = SelectedMessageIndexes().size();

        MessageSelectionText().Text(count > 1
            ? resources::FormatString(L"MessageMultiSelectFormat", static_cast<int32_t>(count))
            : winrt::hstring{});

        MessageSelectionText().Visibility(count > 1 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

        UpdateLearnForMessageSelection();
    }

    _Use_decl_annotations_
    void EditorWindow::ShowMixedMessageFields(glass::Control const& control)
    {
        auto const indexes = SelectedMessageIndexes();
        auto const several = indexes.size() > 1;

        auto const differs = [&](auto const& field)
            {
                if (!several)
                {
                    return false;
                }

                auto const& first = control.Messages[indexes.front()];

                return std::any_of(indexes.begin() + 1, indexes.end(),
                    [&](size_t index) { return field(control.Messages[index]) != field(first); });
            };

        ShowMixed(TriggerCombo(), differs([](glass::ControlMessage const& m) { return m.Trigger; }));
        ShowMixed(KindMessageCombo(), differs([](glass::ControlMessage const& m)
            {
                // A Mackie Control row is its function, so two functions are two kinds.
                return std::make_pair(m.Kind, m.Kind == glass::MessageKind::MackieControl ? m.Number : 0u);
            }));
        ShowMixed(DeviceCombo(), differs([](glass::ControlMessage const& m) { return m.DeviceName; }));
        ShowMixed(GroupCombo(), differs([](glass::ControlMessage const& m) { return m.GroupIndex; }));
        ShowMixed(ChannelCombo(), differs([](glass::ControlMessage const& m) { return m.ChannelIndex; }));
        ShowMixed(SwitchPositionCombo(), differs([](glass::ControlMessage const& m) { return m.Position; }));
        ShowMixed(MessageNumberBox(), differs([](glass::ControlMessage const& m) { return m.Number; }));
        ShowMixed(ParameterBankBox(), differs([](glass::ControlMessage const& m) { return glass::ControllerBank(m.Number); }));
        ShowMixed(ParameterIndexBox(), differs([](glass::ControlMessage const& m) { return glass::ControllerIndex(m.Number); }));
        ShowMixed(PerNoteControllerBox(), differs([](glass::ControlMessage const& m) { return m.Controller; }));

        // The value boxes say which end of the range they set, so they are blank when the rows
        // would read different numbers into them.
        auto const valueOf = [](glass::ControlMessage const& m, bool second)
            {
                bool editsMaximum{ false };

                if (!ValueBoxEnd(m, second, editsMaximum))
                {
                    return std::numeric_limits<double>::quiet_NaN();
                }

                return (editsMaximum ? m.Maximum : m.Minimum).Value;
            };

        auto const valueDiffers = [&](bool second)
            {
                if (!several)
                {
                    return false;
                }

                auto const first = valueOf(control.Messages[indexes.front()], second);

                return std::any_of(indexes.begin() + 1, indexes.end(), [&](size_t index)
                    {
                        auto const other = valueOf(control.Messages[index], second);
                        return std::isnan(first) != std::isnan(other) || (!std::isnan(first) && first != other);
                    });
            };

        ShowMixed(MessageValueBox(), valueDiffers(false));
        ShowMixed(MessageSecondValueBox(), valueDiffers(true));

        if (several && differs([](glass::ControlMessage const& m) { return std::make_pair(m.AttributeType, m.AttributeData); }))
        {
            AttributeTypeBox().Text(winrt::hstring{});
            AttributeDataBox().Text(winrt::hstring{});
        }
    }

    _Use_decl_annotations_
    bool EditorWindow::EditSelectedMessages(
        std::function<bool(glass::ControlMessage&)> const& edit,
        bool refreshList)
    {
        auto const* const control = SingleSelectedControl();
        auto const indexes = SelectedMessageIndexes();

        if (control == nullptr || indexes.empty())
        {
            return false;
        }

        auto const id = control->Id;
        auto changed = false;

        if (indexes.size() == 1)
        {
            auto message = control->Messages[indexes.front()];

            changed = edit(message) && m_editor.SetMessage(id, indexes.front(), message);
        }
        else
        {
            std::vector<std::pair<size_t, glass::ControlMessage>> changes{};

            for (auto const index : indexes)
            {
                auto message = control->Messages[index];

                // A row the edit has nothing to say about keeps what it has.
                if (edit(message))
                {
                    changes.emplace_back(index, std::move(message));
                }
            }

            changed = !changes.empty() && m_editor.SetMessages(id, changes);
        }

        if (!changed)
        {
            return false;
        }

        if (refreshList)
        {
            RefreshMessageList();
        }
        else if (indexes.size() > 1)
        {
            // The list keeps focus while somebody types, but the blanks have to follow the edit.
            auto const previous = m_updatingInspector;
            m_updatingInspector = true;
            auto restore = wil::scope_exit([this, previous]() { m_updatingInspector = previous; });

            if (auto const* const updated = SingleSelectedControl(); updated != nullptr)
            {
                ShowMixedMessageFields(*updated);
            }
        }

        MarkChanged();

        return true;
    }

    _Use_decl_annotations_
    void EditorWindow::ApplyMessageFieldToSelection(
        foundation::IInspectable const& sender,
        glass::ControlMessage const& shown)
    {
        // Only the field that was changed goes to the other rows.
        std::function<bool(glass::ControlMessage&)> edit{};

        if (sender == TriggerCombo())
        {
            if (TriggerCombo().SelectedIndex() < 0) return;
            edit = [&shown](glass::ControlMessage& m) { m.Trigger = shown.Trigger; return true; };
        }
        else if (sender == DeviceCombo())
        {
            if (DeviceCombo().SelectedIndex() < 0) return;
            edit = [&shown](glass::ControlMessage& m) { m.DeviceName = shown.DeviceName; return true; };
        }
        else if (sender == GroupCombo())
        {
            if (GroupCombo().SelectedIndex() < 0) return;
            edit = [&shown](glass::ControlMessage& m) { m.GroupIndex = shown.GroupIndex; return true; };
        }
        else if (sender == ChannelCombo())
        {
            if (ChannelCombo().SelectedIndex() < 0) return;
            edit = [&shown](glass::ControlMessage& m) { m.ChannelIndex = shown.ChannelIndex; return true; };
        }
        else if (sender == SwitchPositionCombo())
        {
            if (SwitchPositionCombo().SelectedIndex() < 0) return;
            edit = [&shown](glass::ControlMessage& m) { m.Position = shown.Position; return true; };
        }
        else if (sender == KindMessageCombo())
        {
            if (KindMessageCombo().SelectedIndex() < 0) return;

            edit = [&shown](glass::ControlMessage& m)
                {
                    m.Kind = shown.Kind;

                    if (shown.Kind == glass::MessageKind::MackieControl)
                    {
                        // A function is the whole message, so it is sent whenever the control moves.
                        m.Number = shown.Number;
                        m.Trigger = glass::MessageTrigger::Changes;
                        m.ChannelIndex = 0;
                        m.Position = -1;
                    }
                    else if (!glass::HasBankAndIndex(m.Kind))
                    {
                        m.Number = (std::min)(m.Number, 127u);
                    }

                    return true;
                };
        }

        if (edit)
        {
            EditSelectedMessages(edit, true);
        }
    }

    _Use_decl_annotations_
    bool EditorWindow::SetSelectedMessageValues(double shown, bool secondBox)
    {
        auto const& document = m_editor.Document();

        return EditSelectedMessages([&document, shown, secondBox](glass::ControlMessage& m)
            {
                bool editsMaximum{ false };

                // A row whose boxes mean something else is left alone.
                if (!ValueBoxEnd(m, secondBox, editsMaximum))
                {
                    return false;
                }

                auto const value = glass::ValueFromShown(
                    shown,
                    m,
                    glass::SendsToADevice(m.Kind) ? document.ProtocolOf(m.DeviceName) : glass::DeviceProtocol::Midi2);

                (editsMaximum ? m.Maximum : m.Minimum) = value;
                return true;
            }, false);
    }
}
