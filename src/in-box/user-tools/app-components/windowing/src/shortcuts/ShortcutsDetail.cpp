// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The shortcuts view's right half: the picked command's name, group, description, the app's own
// details, and its shortcuts, with Add shortcut (which takes the next key presses), Reset, and Run.

#include "pch.h"
#include "ShortcutsView.h"
#include "ShortcutsParts.h"
#include "ShortcutsText.h"

namespace commandkit::ui
{
    using namespace parts;

    namespace
    {
        bool Has(_In_ std::vector<commandkit::Shortcut> const& list, _In_ commandkit::Shortcut const& s)
        {
            return std::find(list.begin(), list.end(), s) != list.end();
        }
    }

    void ShortcutsView::ShowDetail()
    {
        if (!m_detail)
        {
            return;
        }

        auto children = m_detail.Children();
        children.Clear();
        m_captureBox = nullptr;
        m_conflictBox = nullptr;
        m_noteBox = nullptr;

        if (m_noCommand)
        {
            m_noCommand.Visibility(xaml::Visibility::Collapsed);
        }

        if (auto page = ShownPage())
        {
            if (page->showDetail)
            {
                page->showDetail(m_detail);
            }

            return;
        }

        auto registry = m_host.registry;
        auto info = registry && !m_selected.empty() ? registry->Find(m_selected) : nullptr;

        if (!info)
        {
            if (m_noCommand)
            {
                m_noCommand.Visibility(xaml::Visibility::Visible);
            }

            return;
        }

        auto title = Text(info->name, L"ShortcutsTitle");
        automation::AutomationProperties::SetHeadingLevel(title, peers::AutomationHeadingLevel::Level2);
        children.Append(title);
        children.Append(Text(info->group, L"ShortcutsSubtleText"));

        if (!info->description.empty())
        {
            auto description = Paragraph(info->description);
            description.Margin(xaml::ThicknessHelper::FromLengths(0, 8, 0, 0));
            children.Append(description);
        }

        if (m_host.addDetails)
        {
            m_host.addDetails(m_detail, *info);
        }

        children.Append(Text(text::Get(L"ShortcutsHeading"), L"ShortcutsHeading"));
        auto effective = registry->Effective(info->id);
        bool overridden = registry->IsOverridden(info->id);
        bool changeable = CanChangeShortcuts(m_host.policy, *registry, info->id);
        auto shortcutRow = [&](commandkit::Shortcut const& s, std::wstring const& note, bool removable, bool faint)
        {
            auto keysId = commandkit::ToText(s);
            controls::Grid line;
            SetAutomationId(line, AutomationId(L"ShortcutsShortcutLine", { keysId }));
            line.ColumnSpacing(10);
            line.Margin(xaml::ThicknessHelper::FromLengths(0, 2, 0, 2));
            controls::ColumnDefinition keysColumn;
            keysColumn.Width(xaml::GridLengthHelper::Auto());
            controls::ColumnDefinition removeColumn;
            removeColumn.Width(xaml::GridLengthHelper::Auto());
            line.ColumnDefinitions().Append(keysColumn);
            line.ColumnDefinitions().Append(controls::ColumnDefinition());
            line.ColumnDefinitions().Append(removeColumn);
            auto keysText = commandkit::DisplayText(s);
            line.Children().Append(Keycaps(keysText));
            auto noteText = Text(note, faint ? L"ShortcutsFaintText" : L"ShortcutsSubtleText");
            controls::Grid::SetColumn(noteText, 1);
            line.Children().Append(noteText);

            if (removable)
            {
                controls::Button remove;
                SetAutomationId(remove, AutomationId(L"ShortcutsRemoveShortcutButton", { keysId }));
                remove.Style(PartStyle(L"ShortcutsQuietButton"));
                remove.Content(Icon(glyph::Close, 11));
                automation::AutomationProperties::SetName(remove, text::Format(L"RemoveName", { keysText }));
                controls::ToolTipService::SetToolTip(remove, winrt::box_value(text::Format(L"RemoveToolTip", { keysText, info->name })));
                std::wstring id = info->id;
                remove.Click([this, id, s](auto&&, auto&&)
                    {
                        // Asked again: the policy is the app's, and may have changed since.
                        if (RemoveShortcut(m_host.policy, *m_host.registry, id, s))
                        {
                            NotifyShortcutsChanged();
                        }
                    });
                controls::Grid::SetColumn(remove, 2);
                line.Children().Append(remove);
            }

            automation::AutomationProperties::SetName(line, text::Format(L"ShortcutRowName", { keysText, note }));
            children.Append(line);
        };

        for (auto const& s : effective)
        {
            shortcutRow(s, text::Get(!overridden || Has(info->defaults, s) ? L"NoteDefault" : L"NoteCustom"), changeable, false);
        }

        if (overridden)
        {
            for (auto const& s : info->defaults)
            {
                if (!Has(effective, s))
                {
                    shortcutRow(s, text::Get(L"NoteDefaultRemoved"), false, true);
                }
            }
        }

        if (effective.empty())
        {
            children.Append(Text(text::Get(L"NoShortcuts"), L"ShortcutsSubtleText"));
        }

        if (!changeable)
        {
            auto fixedNote = Paragraph(text::Get(L"FixedNote"), L"ShortcutsSubtleText");
            fixedNote.Margin(xaml::ThicknessHelper::FromLengths(0, 4, 0, 0));
            children.Append(fixedNote);
        }

        m_captureBox = controls::Border();
        m_captureBox.Style(PartStyle(L"ShortcutsNotice"));
        controls::StackPanel captureRow;
        captureRow.Orientation(controls::Orientation::Horizontal);
        captureRow.Spacing(8);
        captureRow.Children().Append(Icon(glyph::Keyboard, 14));
        m_captureText = Paragraph(L"");
        SetAutomationId(m_captureText, L"ShortcutsCaptureText");
        captureRow.Children().Append(m_captureText);
        m_captureBox.Child(captureRow);
        children.Append(m_captureBox);

        m_conflictBox = controls::Border();
        m_conflictBox.Style(PartStyle(L"ShortcutsWarningNotice"));
        controls::Grid conflictRow;
        conflictRow.ColumnSpacing(8);
        controls::ColumnDefinition iconColumn;
        iconColumn.Width(xaml::GridLengthHelper::Auto());
        conflictRow.ColumnDefinitions().Append(iconColumn);
        conflictRow.ColumnDefinitions().Append(controls::ColumnDefinition());
        conflictRow.Children().Append(Icon(glyph::Warning, 14));
        m_conflictText = Paragraph(L"");
        SetAutomationId(m_conflictText, L"ShortcutsConflictText");
        controls::Grid::SetColumn(m_conflictText, 1);
        conflictRow.Children().Append(m_conflictText);
        m_conflictBox.Child(conflictRow);
        children.Append(m_conflictBox);

        m_noteBox = controls::Border();
        m_noteBox.Style(PartStyle(L"ShortcutsInfoNotice"));
        controls::Grid noteRow;
        noteRow.ColumnSpacing(8);
        controls::ColumnDefinition noteIconColumn;
        noteIconColumn.Width(xaml::GridLengthHelper::Auto());
        noteRow.ColumnDefinitions().Append(noteIconColumn);
        noteRow.ColumnDefinitions().Append(controls::ColumnDefinition());
        noteRow.Children().Append(Icon(glyph::Info, 14));
        m_noteText = Paragraph(L"");
        SetAutomationId(m_noteText, L"ShortcutsNoteText");
        controls::Grid::SetColumn(m_noteText, 1);
        noteRow.Children().Append(m_noteText);
        m_noteBox.Child(noteRow);
        children.Append(m_noteBox);

        controls::StackPanel buttons;
        buttons.Orientation(controls::Orientation::Horizontal);
        buttons.Spacing(8);
        buttons.Margin(xaml::ThicknessHelper::FromLengths(0, 12, 0, 0));
        auto add = IconButton(text::Get(L"AddShortcut"), glyph::Add);
        SetAutomationId(add, L"ShortcutsAddShortcutButton");
        controls::ToolTipService::SetToolTip(add, winrt::box_value(text::Get(L"AddShortcutToolTip")));
        add.Click([this](auto&&, auto&&) { StartCapture(); });
        add.IsEnabled(changeable);
        auto reset = IconButton(text::Get(L"Reset"), nullptr);
        SetAutomationId(reset, L"ShortcutsResetShortcutsButton");
        reset.IsEnabled(overridden);
        controls::ToolTipService::SetToolTip(reset, winrt::box_value(text::Get(L"ResetToolTip")));
        std::wstring id = info->id;
        reset.Click([this, id](auto&&, auto&&)
            {
                m_host.registry->ClearOverride(id);
                NotifyShortcutsChanged();
            });
        buttons.Children().Append(add);
        buttons.Children().Append(reset);

        if (m_host.run)
        {
            auto run = IconButton(text::Get(L"Run"), glyph::Run);
            SetAutomationId(run, L"ShortcutsRunCommandButton");
            controls::ToolTipService::SetToolTip(run, winrt::box_value(m_host.runToolTip.empty() ? text::Get(L"RunToolTip") : m_host.runToolTip));
            run.Click([this, id](auto&&, auto&&)
                {
                    if (m_host.run)
                    {
                        m_host.run(id);
                    }
                });
            buttons.Children().Append(run);
        }

        children.Append(buttons);

        auto idLine = Text(text::Format(L"IdLine", { info->id }), L"ShortcutsFaintText");
        idLine.IsTextSelectionEnabled(true);
        idLine.Margin(xaml::ThicknessHelper::FromLengths(0, 12, 0, 0));
        children.Append(idLine);

        UpdateCapture();
    }

    void ShortcutsView::StartCapture()
    {
        auto registry = m_host.registry;

        if (!registry || m_selected.empty() || !CanChangeShortcuts(m_host.policy, *registry, m_selected))
        {
            return;
        }

        m_capture.clear();
        m_capturing = true;
        registry->SetKeyCapture([this](commandkit::KeyChord chord) { OnCapturedKey(chord); });
        UpdateCapture();
    }

    _Use_decl_annotations_
    void ShortcutsView::OnCapturedKey(commandkit::KeyChord chord)
    {
        bool plain = chord.modifiers == commandkit::None;

        if (plain && chord.key == VK_ESCAPE)
        {
            EndCapture(false);
            return;
        }

        if (plain && chord.key == VK_RETURN)
        {
            if (!m_capture.empty())
            {
                // Keys that can't be kept aren't: the capture goes on, and says why again.
                if (m_host.registry &&
                    CheckNewShortcut(m_host.policy, *m_host.registry, m_selected, commandkit::Shortcut{ m_capture }).kind != ShortcutRefusal::Kind::None)
                {
                    UpdateCapture();
                    return;
                }

                EndCapture(true);
            }

            return;
        }

        // A third press starts again: shortcuts are one chord or two.
        if (m_capture.size() >= 2)
        {
            m_capture.clear();
        }

        m_capture.push_back(chord);
        UpdateCapture();
    }

    void ShortcutsView::UpdateCapture()
    {
        if (!m_captureBox || !m_conflictBox || !m_noteBox)
        {
            return;
        }

        m_captureBox.Visibility(m_capturing ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        m_conflictBox.Visibility(xaml::Visibility::Collapsed);
        m_noteBox.Visibility(xaml::Visibility::Collapsed);

        if (!m_capturing)
        {
            ShowShortcutNotes();
            return;
        }

        auto registry = m_host.registry;
        auto info = registry->Find(m_selected);

        if (m_capture.empty())
        {
            auto prompt = text::Get(L"CapturePrompt");
            m_captureText.Text(prompt);
            Announce(m_captureText, prompt);
            return;
        }

        commandkit::Shortcut shortcut{ m_capture };
        auto keys = commandkit::DisplayText(shortcut);
        auto refusal = CheckNewShortcut(m_host.policy, *registry, m_selected, shortcut);

        if (refusal.kind != ShortcutRefusal::Kind::None)
        {
            auto refused = text::Format(L"CaptureRefused", { keys });
            auto why = RefusalText(refusal, keys);
            m_captureText.Text(refused);
            m_conflictText.Text(why);
            m_conflictBox.Visibility(xaml::Visibility::Visible);
            Announce(m_captureText, text::Format(L"CaptureSpoken", { refused, why }));
            return;
        }

        auto pressed = text::Format(L"CapturePressed", { keys });
        m_captureText.Text(pressed);
        std::wstring conflicts;

        for (auto const& c : registry->ConflictsFor(shortcut, info ? info->scope : std::wstring{}, m_selected))
        {
            conflicts += (conflicts.empty() ? L"" : L" ") + c.reason;

            if (c.kind == commandkit::Conflict::Kind::App)
            {
                auto other = registry->Find(c.otherCommandId);
                conflicts += L" " + text::Format(L"CaptureTakes", { other ? other->name : c.otherCommandId, keys });
            }
        }

        if (!conflicts.empty())
        {
            m_conflictText.Text(conflicts);
            m_conflictBox.Visibility(xaml::Visibility::Visible);
        }

        Announce(m_captureText, conflicts.empty() ? pressed : text::Format(L"CaptureSpoken", { pressed, conflicts }));
    }

    // Why the picked command's own shortcuts are marked in the tree, a reason to a line: clashes
    // with other commands in the warning box, and keys Windows keeps or every app uses in the note.
    void ShortcutsView::ShowShortcutNotes()
    {
        auto registry = m_host.registry;

        if (!registry || m_selected.empty() || !m_conflictBox || !m_noteBox)
        {
            return;
        }

        std::wstring clashes;
        std::wstring notes;

        for (auto const& c : ConflictsOfCommand(registry->FindConflicts(), m_selected))
        {
            auto& lines = c.kind == commandkit::Conflict::Kind::App ? clashes : notes;

            if (!c.reason.empty() && lines.find(c.reason) == std::wstring::npos)
            {
                lines += (lines.empty() ? L"" : L"\n") + c.reason;
            }
        }

        if (!clashes.empty())
        {
            m_conflictText.Text(clashes);
            m_conflictBox.Visibility(xaml::Visibility::Visible);
        }

        if (!notes.empty())
        {
            m_noteText.Text(notes);
            m_noteBox.Visibility(xaml::Visibility::Visible);
        }
    }

    _Use_decl_annotations_
    void ShortcutsView::EndCapture(bool keep)
    {
        auto registry = m_host.registry;

        if (!registry)
        {
            return;
        }

        registry->SetKeyCapture({});
        m_capturing = false;
        auto captured = std::move(m_capture);
        m_capture.clear();

        if (!keep || captured.empty() || m_selected.empty())
        {
            UpdateCapture();
            return;
        }

        commandkit::Shortcut shortcut{ captured };
        auto info = registry->Find(m_selected);
        std::wstring name = info ? info->name : m_selected;

        // Keys this command takes from another command come off that one.
        auto refusal = AddShortcut(m_host.policy, *registry, m_selected, shortcut);

        if (refusal.kind != ShortcutRefusal::Kind::None)
        {
            // The app's rules changed after the keys were pressed. Nothing was changed.
            UpdateCapture();

            if (m_root)
            {
                Announce(m_root, RefusalText(refusal, commandkit::DisplayText(shortcut)));
            }

            return;
        }

        NotifyShortcutsChanged();

        if (m_root)
        {
            Announce(m_root, text::Format(L"CaptureKept", { commandkit::DisplayText(shortcut), name }));
        }
    }

    _Use_decl_annotations_
    std::wstring ShortcutsView::RefusalText(ShortcutRefusal const& refusal, std::wstring const& keys) const
    {
        switch (refusal.kind)
        {
        case ShortcutRefusal::Kind::Fixed:
            return text::Get(L"FixedNote");
        case ShortcutRefusal::Kind::Reason:
            return refusal.reason;
        case ShortcutRefusal::Kind::TakesFixed:
        {
            auto other = m_host.registry ? m_host.registry->Find(refusal.otherCommandId) : nullptr;
            return text::Format(L"CaptureKeptByFixed", { other ? other->name : refusal.otherCommandId, keys });
        }
        case ShortcutRefusal::Kind::None:
            break;
        }

        return {};
    }

    void ShortcutsView::NotifyShortcutsChanged()
    {
        if (m_host.shortcutsChanged)
        {
            m_host.shortcutsChanged();
        }
    }
}
