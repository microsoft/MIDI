// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandLineOptions.h"
#include "MidiAppCommandLine.h"

namespace midimultitool
{
    namespace
    {
        // The page is named with or without a leading -, -- or /, in any case.
        std::optional<MultitoolPage> PageFromName(_In_ std::wstring_view argument) noexcept
        {
            using ::midiapp::commandline::EqualsIgnoreCase;

            auto const name = ::midiapp::commandline::IsSwitch(argument)
                ? ::midiapp::commandline::SwitchName(argument)
                : argument;

            auto const is = [name](std::wstring_view const candidate) { return EqualsIgnoreCase(name, candidate); };

            if (is(L"tempo") || is(L"beats")) return MultitoolPage::Tempo;
            if (is(L"pitch") || is(L"notes") || is(L"note")) return MultitoolPage::Pitch;
            if (is(L"chords") || is(L"chord") || is(L"scales")) return MultitoolPage::Chords;
            if (is(L"timecode") || is(L"smpte") || is(L"samples")) return MultitoolPage::Timecode;
            if (is(L"midi2") || is(L"ump")) return MultitoolPage::Midi2;
            if (is(L"umpfields") || is(L"fields") || is(L"bits")) return MultitoolPage::UmpFields;
            if (is(L"time") || is(L"timestamp") || is(L"windows")) return MultitoolPage::WindowsTime;
            if (is(L"translate") || is(L"translation") || is(L"convert")) return MultitoolPage::Translate;
            if (is(L"fifths") || is(L"circle") || is(L"keys")) return MultitoolPage::Fifths;
            if (is(L"strings") || is(L"guitar") || is(L"fretboard") || is(L"tab")) return MultitoolPage::Strings;
            if (is(L"chart") || is(L"chordchart")) return MultitoolPage::ChordChart;
            if (is(L"history")) return MultitoolPage::History;
            return std::nullopt;
        }
    }

    _Use_decl_annotations_
    CommandLineOptions CommandLineOptions::Parse(std::vector<std::wstring> const& arguments) noexcept
    {
        CommandLineOptions options{};

        try
        {
            for (auto const& argument : arguments)
            {
                if (!options.Page.has_value())
                {
                    if (auto const page = PageFromName(argument); page.has_value())
                    {
                        options.Page = page;
                        continue;
                    }
                }

                if (!options.Value.empty())
                {
                    options.Value += L' ';
                }

                options.Value += argument;
            }

            // a value without a page means nothing to fill in
            if (!options.Page.has_value())
            {
                options.Value.clear();
            }
        }
        catch (...)
        {
            options = {};
        }

        return options;
    }

    CommandLineOptions CommandLineOptions::ParseProcessCommandLine() noexcept
    {
        return Parse(::midiapp::commandline::ProcessArguments());
    }
}
