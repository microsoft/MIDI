// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MonitorLauncher.h"

#include <pathcch.h>
#include <shlobj.h>
#include <filesystem>

namespace midiapp
{
    namespace
    {
        constexpr wchar_t MonitorExecutableName[] = L"midi2monitor.exe";
        constexpr wchar_t ExplorerExecutableName[] = L"midiexplorer.exe";
        constexpr wchar_t MultitoolExecutableName[] = L"midimultitool.exe";

        // The folder under %ProgramFiles%\Windows MIDI Services\Tools where earlier previews
        // installed a tool. The installers now put every tool in Tools itself, which the sibling
        // lookup finds.
        std::wstring_view LegacyInstalledFolder(_In_ std::wstring_view executableName) noexcept
        {
            if (executableName == MonitorExecutableName)
            {
                return L"Monitor";
            }

            return {};
        }

        bool FileExists(std::wstring const& path) noexcept
        {
            return !path.empty() && ::PathFileExistsW(path.c_str());
        }

        std::wstring GetExecutableFolder() noexcept
        {
            try
            {
                wchar_t modulePath[MAX_PATH]{};

                if (::GetModuleFileNameW(nullptr, modulePath, ARRAYSIZE(modulePath)) == 0)
                {
                    return {};
                }

                ::PathCchRemoveFileSpec(modulePath, ARRAYSIZE(modulePath));

                return std::wstring{ modulePath };
            }
            catch (...)
            {
            }

            return {};
        }

        std::wstring GetInstalledPath(_In_ std::wstring_view executableName) noexcept
        {
            try
            {
                auto const legacy = LegacyInstalledFolder(executableName);

                if (legacy.empty())
                {
                    return {};
                }

                wil::unique_cotaskmem_string folder;

                // KF_FLAG_DEFAULT gives the native Program Files for this process bitness
                if (FAILED(::SHGetKnownFolderPath(FOLDERID_ProgramFiles, KF_FLAG_DEFAULT, nullptr, folder.put())))
                {
                    return {};
                }

                return std::wstring{ folder.get() } + LR"(\Windows MIDI Services\Tools\)" +
                    std::wstring{ legacy } + L"\\" + std::wstring{ executableName };
            }
            catch (...)
            {
            }

            return {};
        }

        // Development layout: every tool builds to
        // vsfiles-sdk\out\<tool>\<platform>\<configuration>\<tool>.exe, so a sibling tool is
        // this app's own path with the tool name swapped in.
        std::wstring GetBuildOutputSiblingPath(_In_ std::wstring_view executableName) noexcept
        {
            try
            {
                auto const folder = GetExecutableFolder();

                if (folder.empty())
                {
                    return {};
                }

                std::filesystem::path const here{ folder };

                auto const configuration = here.filename();
                auto const platform = here.parent_path().filename();
                auto const outRoot = here.parent_path().parent_path().parent_path();

                if (configuration.empty() || platform.empty() || outRoot.empty())
                {
                    return {};
                }

                auto const toolName = std::filesystem::path{ executableName }.stem();

                return (outRoot / toolName / platform / configuration / executableName).wstring();
            }
            catch (...)
            {
            }

            return {};
        }

        std::wstring ResolveTool(_In_ std::wstring_view executableName) noexcept
        {
            auto const installed = GetInstalledPath(executableName);

            if (FileExists(installed))
            {
                return installed;
            }

            auto const folder = GetExecutableFolder();

            if (!folder.empty())
            {
                auto const sibling = folder + L"\\" + std::wstring{ executableName };

                if (FileExists(sibling))
                {
                    return sibling;
                }
            }

            auto const buildOutput = GetBuildOutputSiblingPath(executableName);

            if (FileExists(buildOutput))
            {
                return buildOutput;
            }

            return {};
        }

        bool StartProcess(std::wstring const& path, std::wstring const& arguments) noexcept
        {
            try
            {
                if (!FileExists(path))
                {
                    return false;
                }

                std::wstring commandLine{ L"\"" + path + L"\"" };

                if (!arguments.empty())
                {
                    commandLine += L" ";
                    commandLine += arguments;
                }

                std::wstring workingDirectory{ path };
                workingDirectory.resize(workingDirectory.find_last_of(L'\\'));

                STARTUPINFOW startupInfo{};
                startupInfo.cb = sizeof(startupInfo);

                PROCESS_INFORMATION processInfo{};

                // CreateProcess writes to the command line buffer, so it cannot be a literal
                if (!::CreateProcessW(
                    path.c_str(),
                    commandLine.data(),
                    nullptr,
                    nullptr,
                    FALSE,
                    0,
                    nullptr,
                    workingDirectory.c_str(),
                    &startupInfo,
                    &processInfo))
                {
                    LOG_LAST_ERROR();
                    return false;
                }

                ::CloseHandle(processInfo.hThread);
                ::CloseHandle(processInfo.hProcess);

                return true;
            }
            catch (...)
            {
            }

            return false;
        }
    }

    bool IsMonitorAvailable() noexcept
    {
        // Deliberately re-resolved every time, so installing the tools while this app is open
        // does not need a restart to make the button work.
        return !ResolveTool(MonitorExecutableName).empty();
    }

    _Use_decl_annotations_
    bool LaunchMonitorForEndpoint(winrt::hstring const& endpointDeviceId) noexcept
    {
        if (endpointDeviceId.empty())
        {
            return false;
        }

        // The monitor takes the endpoint device id as its one positional argument.
        return StartProcess(ResolveTool(MonitorExecutableName), L"\"" + std::wstring{ endpointDeviceId } + L"\"");
    }

    namespace
    {
        // One argument quoted the way CommandLineToArgvW reads it back: backslashes are doubled
        // only before a quote, and a quote is escaped.
        std::wstring QuoteArgument(_In_ std::wstring_view argument)
        {
            std::wstring quoted{ L"\"" };
            size_t backslashes{ 0 };

            for (auto const c : argument)
            {
                if (c == L'\\')
                {
                    ++backslashes;
                    continue;
                }

                if (c == L'"')
                {
                    quoted.append(backslashes * 2 + 1, L'\\');
                }
                else
                {
                    quoted.append(backslashes, L'\\');
                }

                backslashes = 0;
                quoted.push_back(c);
            }

            quoted.append(backslashes * 2, L'\\');
            quoted.push_back(L'"');
            return quoted;
        }
    }

    bool IsExplorerAvailable() noexcept
    {
        return !ResolveTool(ExplorerExecutableName).empty();
    }

    bool IsMultitoolAvailable() noexcept
    {
        return !ResolveTool(MultitoolExecutableName).empty();
    }

    _Use_decl_annotations_
    bool LaunchMultitoolPage(std::wstring_view page) noexcept
    {
        try
        {
            return StartProcess(ResolveTool(MultitoolExecutableName), QuoteArgument(page));
        }
        CATCH_LOG()

        return false;
    }

    _Use_decl_annotations_
    bool LaunchExplorerWithMessages(std::wstring_view messages, bool umpWords) noexcept
    {
        try
        {
            // MIDI Explorer reads "\n" as a line break
            std::wstring text{};
            text.reserve(messages.size() + 16);

            for (auto const c : messages)
            {
                if (c == L'\r')
                {
                    continue;
                }

                if (c == L'\n')
                {
                    text += L"\\n";
                }
                else
                {
                    text.push_back(c);
                }
            }

            if (text.size() > MaximumExplorerMessagesLength)
            {
                return false;
            }

            auto const arguments = std::wstring{ L"--mode " } + (umpWords ? L"ump" : L"bytes") + L" --messages " + QuoteArgument(text);
            return StartProcess(ResolveTool(ExplorerExecutableName), arguments);
        }
        CATCH_LOG()

        return false;
    }
}
