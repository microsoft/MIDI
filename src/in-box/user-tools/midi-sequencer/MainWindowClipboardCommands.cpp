// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "AppEditCommand.h"
#include "CaptureImport.h"
#include "ChordClipboard.h"
#include "ClipboardAccess.h"
#include "HooktheoryPaste.h"
#include "NoteClipboard.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::PrepareClipboardCommandContextAsync(
        seq::CommandContext context, std::function<void(seq::CommandContext)> complete)
    {
        auto strong = get_strong();
        std::shared_ptr<seq::ClipboardAvailability> clipboard{};
        try
        {
            if (!context.Editing || !context.Editing->HasSelections)
            {
                if (complete)
                {
                    auto callback = std::exchange(complete, {});
                    callback(std::move(context));
                }
                co_return;
            }
            clipboard = std::make_shared<seq::ClipboardAvailability>();
            clipboard->Sequence = context.Editing->ClipboardSequence;
            namespace transfer = winrt::Windows::ApplicationModel::DataTransfer;
            auto const content = transfer::Clipboard::GetContent();
            auto const unchanged = [&]()
            {
                clipboard->Changed = clipboard->Sequence != ::GetClipboardSequenceNumber();
                return !m_closing && !clipboard->Changed;
            };
            if (content != nullptr && unchanged())
            {
                clipboard->ClipOffered = content.Contains(seq::NoteClipboardFormat::ClipFile);
                clipboard->StandardMidiOffered = content.Contains(seq::NoteClipboardFormat::StandardMidiFile);
                clipboard->TextOffered = content.Contains(transfer::StandardDataFormats::Text());
                if (clipboard->ClipOffered)
                {
                    try
                    {
                        auto data = co_await content.GetDataAsync(seq::NoteClipboardFormat::ClipFile);
                        if (unchanged())
                        {
                            auto const buffer = co_await seq::clipboard::ReadBytesAsync(std::move(data),
                                static_cast<uint32_t>(seq::MaximumNoteClipboardBytes));
                            if (unchanged())
                            {
                                auto const bytes = seq::clipboard::BytesOf(buffer);
                                auto const notes = buffer == nullptr ? seq::PastedNotes{ seq::PastedNotesStatus::TooLarge } :
                                    seq::ReadNotesClipFile(bytes);
                                clipboard->ClipNotes = notes.HasNotes();
                                clipboard->ClipTooLarge = notes.Status == seq::PastedNotesStatus::TooLarge;
                                clipboard->ClipChords = !clipboard->ClipTooLarge && seq::ReadChordsClipFile(bytes).HasChords();
                            }
                        }
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        clipboard->ClipFailed = true;
                    }
                }
                if (clipboard->StandardMidiOffered && unchanged())
                {
                    try
                    {
                        auto data = co_await content.GetDataAsync(seq::NoteClipboardFormat::StandardMidiFile);
                        if (unchanged())
                        {
                            auto const buffer = co_await seq::clipboard::ReadBytesAsync(std::move(data),
                                static_cast<uint32_t>(seq::MaximumNoteClipboardBytes));
                            if (unchanged())
                            {
                                auto const notes = buffer == nullptr ? seq::PastedNotes{ seq::PastedNotesStatus::TooLarge } :
                                    seq::ReadNotesStandardMidiFile(seq::clipboard::BytesOf(buffer));
                                clipboard->StandardMidiNotes = notes.HasNotes();
                                clipboard->StandardMidiTooLarge = notes.Status == seq::PastedNotesStatus::TooLarge;
                            }
                        }
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        clipboard->StandardMidiFailed = true;
                    }
                }
                if (clipboard->TextOffered && unchanged())
                {
                    try
                    {
                        auto const text = co_await content.GetTextAsync();
                        if (unchanged())
                        {
                            auto const value = std::wstring_view{ text };
                            clipboard->HasText = !value.empty();
                            auto const hooktheory = seq::ReadHooktheoryText(value);
                            clipboard->Hooktheory = hooktheory.HasSomething();
                            clipboard->HooktheoryNotes = !hooktheory.Notes.empty();
                            clipboard->HooktheoryHarmony = !hooktheory.Chords.empty() ||
                                (!hooktheory.Keys.empty() && context.Editing->HarmonyShown);
                            clipboard->TextNotes = seq::ReadNotesText(value,
                                std::max<int64_t>(context.Editing->GridTicks, seq::TicksPerQuarterNote / 4)).HasNotes();
                            size_t skipped{ 0 };
                            clipboard->TextMessages = !seq::ReadUmpWordText(value, skipped).empty();
                            clipboard->TextChords = seq::ReadChordsText(value, context.Editing->ChordTicks).HasChords();
                        }
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                        clipboard->TextFailed = true;
                    }
                }
                unchanged();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (clipboard) { clipboard->ClipFailed = clipboard->StandardMidiFailed = clipboard->TextFailed = true; }
            else { context.Editing.reset(); }
        }
        try
        {
            if (clipboard && context.Editing)
            {
                clipboard->Ready = true;
                auto edit = std::make_shared<seq::EditCommandContext>(*context.Editing);
                edit->Clipboard = std::move(clipboard);
                context.Editing = std::move(edit);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            context.Editing.reset();
        }
        try
        {
            if (complete)
            {
                auto callback = std::exchange(complete, {});
                callback(std::move(context));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to report clipboard command availability.")
    }
}
