// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What a command asks for: its parameters, their types, defaults, and limits, and turning an
// answer (typed text, a script's value, a node's output) into the value the command expects.

#pragma once

#include "Value.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace commandkit
{
    enum class ParamKind
    {
        Bool,    // Yes or No
        Int,     // a whole number
        Number,
        Text,
        Choice,  // one of choices
        Ref,     // something in the app (refKind says what), or one of choices ("Selected")
        Time,    // a position or length; kept as text unless the app resolves it
        File,
        Folder,
        Any,
    };

    struct ParamInfo
    {
        std::wstring name;   // one word, like "Semitones"; what the command line and scripts use
        std::wstring prompt; // "How far, in semitones"; empty uses the name
        ParamKind kind = ParamKind::Text;
        std::wstring refKind;              // for Ref: "track", "clip", "notes", "pane"...
        std::vector<std::wstring> choices; // for Choice, and words a Ref also takes, like "Selected". Always English: saved text and scripts use these
        std::vector<std::wstring> choiceNames; // the same choices in the app's language, in the same order; empty when the app isn't translated
        std::vector<std::wstring> choiceEnglishNames; // the names the English app shows for them ("Window title bars"), in the same order; taken in any language, never shown. Setting it opts into the name rules in MatchChoice; leave it empty to keep the original ones
        std::optional<double> min;         // for Int and Number
        std::optional<double> max;
        std::wstring unit;                 // for Int and Number: a word the command line may write after the number, like "ms" or "%"
        bool list = false;                 // takes a list of these
        bool optional = false;             // never asked for; the default is used when not given
        bool asOption = false;             // shown as an option on the command's other prompts, not asked for on its own
        Value defaultValue;                // Nothing means there's no default

        // The app's say on an answer: turns text like "Piano" into Ref{"track", "7"}, or a time
        // like "9.1.1" into whatever the app keeps. Returns the value, or sets why and returns
        // Nothing. Called after the built-in checks, and only for answers that passed them.
        std::function<Value(Value const& answer, std::wstring& why)> resolve;

        // The default as it is right now, for prompts ("Selected: 24 notes"). Optional.
        std::function<std::wstring()> describeDefault;

        // How an answer is written on a command line, when the value itself isn't what people
        // type: a pane Ref{"pane", "inspector"} is written as its title, "Inspector", which resolve
        // turns back into the same pane. Return nothing to write the value as it is. Optional.
        std::function<std::wstring(Value const& answer)> describe;

        // For Any: the one kind the command takes, when it checks the value itself. Nothing
        // converts an answer to it, as with Any ("Yes" stays text), but the request catalog lists
        // this kind and its constraints. A request is checked against them without changing
        // its arguments (CommandRequests.h). Any means anything.
        ParamKind exactKind = ParamKind::Any;
    };

    // The words for a kind, for prompts, errors, the command browser, and scripts' types:
    // "whole number", "yes or no", "track".
    std::wstring KindText(_In_ ParamInfo const& param);

    // Checks an answer and turns it into the kind the parameter wants. Text answers are read the
    // way the command line writes them: "12", "Yes", "On", "-4.5", a choice or enough of its start
    // to be clear. Returns the value, or Nothing with why set in plain words that name the
    // parameter. A Nothing answer isn't accepted.
    Value Coerce(_In_ ParamInfo const& param, _In_ Value const& answer, _Out_ std::wstring& why);

    // The choice that text names: the whole word, or a start only one choice has, ignoring case.
    std::optional<std::wstring> MatchChoice(_In_ std::vector<std::wstring> const& choices, _In_ std::wstring_view text);

    // The same for a parameter, which also takes its choices in the app's language (choiceNames).
    // Always gives the English choice. A leading _ means the English choices only, as on the
    // command line (_Selected).
    //
    // Without choiceEnglishNames: a whole choice wins; a start of one counts only if it doesn't
    // also start a translated name; otherwise a translated name, whole or a start only one has.
    // Translated names that aren't one for each choice aren't taken.
    //
    // With choiceEnglishNames, which also takes the names the English app shows: a whole choice
    // wins; then a whole name, the app's language first; then a start that only one choice has,
    // counting a start of a choice only if it doesn't also start a name. A name in both lists
    // counts once.
    std::optional<std::wstring> MatchChoice(_In_ ParamInfo const& param, _In_ std::wstring_view text);

    // A choice as it's shown in the app's language: the translated name, or the choice itself.
    std::wstring ChoiceName(_In_ ParamInfo const& param, _In_ std::wstring const& choice);
}
