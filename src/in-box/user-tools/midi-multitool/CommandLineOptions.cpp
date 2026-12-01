// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandLineOptions.h"

namespace midimultitool
{
    namespace
    {
        std::wstring Lower(_In_ std::wstring value) noexcept
        {
            while (!value.empty() && (value[0] == L'-' || value[0] == L'/'))
            {
                value.erase(0, 1);
            }

            std::transform(value.begin(), value.end(), value.begin(),
                [](wchar_t ch) { return static_cast<wchar_t>(::towlower(ch)); });

            return value;
        }

        std::optional<MultitoolPage> PageFromName(_In_ std::wstring const& name) noexcept
        {
            if (name == L"tempo" || name == L"beats") return MultitoolPage::Tempo;
            if (name == L"pitch" || name == L"notes" || name == L"note") return MultitoolPage::Pitch;
            if (name == L"chords" || name == L"chord" || name == L"scales") return MultitoolPage::Chords;
            if (name == L"timecode" || name == L"smpte" || name == L"samples") return MultitoolPage::Timecode;
            if (name == L"midi2" || name == L"ump") return MultitoolPage::Midi2;
            if (name == L"time" || name == L"timestamp" || name == L"windows") return MultitoolPage::WindowsTime;
            if (name == L"translate" || name == L"translation" || name == L"convert") return MultitoolPage::Translate;
            if (name == L"fifths" || name == L"circle" || name == L"keys") return MultitoolPage::Fifths;
            if (name == L"strings" || name == L"guitar" || name == L"fretboard" || name == L"tab") return MultitoolPage::Strings;
            if (name == L"chart" || name == L"chordchart") return MultitoolPage::ChordChart;
            if (name == L"history") return MultitoolPage::History;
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
                    if (auto const page = PageFromName(Lower(argument)); page.has_value())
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
        try
        {
            int count{ 0 };
            wil::unique_hlocal_ptr<LPWSTR> argv{ ::CommandLineToArgvW(::GetCommandLineW(), &count) };

            std::vector<std::wstring> arguments{};

            for (int i = 1; argv && i < count; ++i)
            {
                arguments.emplace_back(argv.get()[i]);
            }

            return Parse(arguments);
        }
        catch (...)
        {
            return {};
        }
    }
}
