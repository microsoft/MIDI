// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include "ConformanceTests.h"

#include "ConformanceRunner.h"

#include <filesystem>
#include <string>
#include <vector>

extern "C" IMAGE_DOS_HEADER __ImageBase;

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;

namespace
{
    // The folder this test DLL is in.
    std::filesystem::path ModuleFolder()
    {
        std::wstring path(MAX_PATH, L'\0');

        for (;;)
        {
            DWORD const length = ::GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path.data(), static_cast<DWORD>(path.size()));

            if (length == 0)
            {
                return {};
            }

            if (length < path.size())
            {
                path.resize(length);
                return std::filesystem::path{ path }.parent_path();
            }

            path.resize(path.size() * 2);
        }
    }
}

void ConformanceTests::EveryCasePasses()
{
    std::filesystem::path target{};
    String parameter{};

    if (SUCCEEDED(RuntimeParameters::TryGetValue(L"ConformancePath", parameter)) && !parameter.IsEmpty())
    {
        target = static_cast<wchar_t const*>(parameter);
    }
    else
    {
        target = ModuleFolder() / L"MidiScriptConformance";
    }

    Log::Comment((L"Conformance tests: " + target.wstring()).c_str());

    std::vector<std::wstring> files{};

    if (std::filesystem::is_regular_file(target))
    {
        files.push_back(target.wstring());
    }
    else
    {
        files = conformance::FindFiles(target.wstring());
    }

    VERIFY_IS_FALSE(files.empty());

    uint32_t cases{ 0 };
    uint32_t passed{ 0 };
    size_t failures{ 0 };

    for (auto const& file : files)
    {
        auto const result = conformance::RunFile(file);
        cases += result.Cases;
        passed += result.Passed;
        failures += result.Failures.size();

        Log::Comment((result.File + L": " + std::to_wstring(result.Passed) + L" of " + std::to_wstring(result.Cases) + L" cases passed").c_str());

        for (auto const& failure : result.Failures)
        {
            Log::Comment((L"  FAILED " + failure).c_str());
        }
    }

    Log::Comment((std::to_wstring(files.size()) + L" files, " + std::to_wstring(passed) + L" of " + std::to_wstring(cases) + L" cases passed").c_str());

    VERIFY_ARE_EQUAL(size_t{ 0 }, failures);
}
