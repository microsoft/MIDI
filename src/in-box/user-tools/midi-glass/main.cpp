// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"

#include "CommandLine.h"
#include "DocumentHandoff.h"
#include "LayoutStore.h"
#include "SyncDialogs.h"
#include "ThemeModel.h"
#include "ThemeStore.h"
#include "ThumbnailLayout.h"
#include "ThumbnailRenderer.h"

#include <filesystem>
#include "MidiAppStartup.h"

namespace midiglass
{
    namespace
    {
        std::wstring g_pendingRunLayoutPath{};
    }

    std::wstring const& PendingRunLayoutPath() noexcept
    {
        return g_pendingRunLayoutPath;
    }

    _Use_decl_annotations_
    void SetPendingRunLayoutPath(std::wstring path) noexcept
    {
        g_pendingRunLayoutPath = std::move(path);
    }
}

namespace
{
    // midiglass --thumbnail <layout file> <output png> [width]
    //
    // Draws a card for a layout without starting the app. The library needs one for every layout
    // it lists, including layouts that have never been opened on this PC, so this path has to
    // work with no window, no compositor and no MIDI device.
    int RunThumbnail(_In_ std::vector<std::wstring> const& arguments)
    {
        // [0] is the executable and [1] is the switch itself, so the layout is [2].
        if (arguments.size() < 4)
        {
            return 2;
        }

        auto const width = arguments.size() > 4
            ? std::max(16, _wtoi(arguments[4].c_str()))
            : glass::LargeThumbnailWidth;

        auto const height = static_cast<int32_t>(
            std::lround(width * static_cast<double>(glass::LargeThumbnailHeight) / glass::LargeThumbnailWidth));

        auto const layout = glass::ReadLayoutFile(arguments[2]);

        if (!layout.Succeeded)
        {
            return 3;
        }

        auto const theme = glass::ResolveDocumentTheme(layout.Document);

        auto const plan = glass::PlanThumbnail(layout.Document, theme, width, height);

        return glass::RenderThumbnailToFile(plan, arguments[3]).Succeeded ? 0 : 4;
    }

    std::vector<std::wstring> CommandLineArguments()
    {
        std::vector<std::wstring> arguments{};

        int count{ 0 };
        auto** raw = ::CommandLineToArgvW(::GetCommandLineW(), &count);

        if (raw == nullptr)
        {
            return arguments;
        }

        for (int i = 0; i < count; ++i)
        {
            arguments.emplace_back(raw[i]);
        }

        ::LocalFree(raw);

        return arguments;
    }
}

int __stdcall wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    ::midiapp::XamlAppStartup startup{};

    // Filled in before the single instance check, so a launch that finds a running copy can hand
    // it the layout it was asked to run.
    std::wstring runPath{};

    startup.BeforeSingleInstance = [&runPath]() -> std::optional<int>
        {
            auto const arguments = CommandLineArguments();

            // This mode draws a file and exits, so it must not hand itself off to a running copy
            // or start a UI.
            if (arguments.size() > 1 && ::CompareStringOrdinal(
                arguments[1].c_str(), -1, L"--thumbnail", -1, TRUE) == CSTR_EQUAL)
            {
                return RunThumbnail(arguments);
            }

            // The elevated copy the Receive screen starts to let other PCs on this one's subnet
            // reach it. It changes one rule and exits without a window.
            if (::midiapp::firewall::IsAllowRequest(::midiglass::devicesync::FirewallAllowSwitch))
            {
                HRESULT result{ E_UNEXPECTED };
                long networks{ 0 };

                try
                {
                    ::midiapp::firewall::TryRunAllowRequest(::midiglass::devicesync::FirewallTarget(), result, networks);
                }
                catch (...)
                {
                    result = E_UNEXPECTED;
                }

                return static_cast<int>(result);
            }

            // midiglass --run "<layout file>" opens the layout beside the library. So does the
            // file on its own, which is what a double-click in Explorer sends.
            if (arguments.size() > 2 && ::CompareStringOrdinal(
                arguments[1].c_str(), -1, L"--run", -1, TRUE) == CSTR_EQUAL)
            {
                runPath = arguments[2];
            }
            else if (arguments.size() == 2 && glass::IsLayoutFileName(arguments[1]))
            {
                runPath = arguments[1];
            }

            if (!runPath.empty())
            {
                // The running copy has its own working folder, so a relative path would mean a
                // different file there.
                std::error_code ignored{};
                auto const absolute = std::filesystem::absolute(runPath, ignored);

                if (!ignored)
                {
                    runPath = absolute.wstring();
                }
            }

            return std::nullopt;
        };

    // One process, however many windows. Two copies would each open their own connection to the
    // same instrument and neither would know what the other had sent, so a running layout and a
    // Panic have to mean the same thing across all of them.
    startup.SingleInstanceKey = L"Glass";

    // A layout this launch was asked to run is handed to the running copy rather than lost.
    startup.HandOffToRunningCopy = [&runPath]()
        {
            if (!runPath.empty())
            {
                ::midiapp::SendDocumentsToExistingInstance(L"Glass", { runPath });
            }
        };

    startup.BeforeStart = [&runPath]() -> std::optional<int>
        {
            if (!runPath.empty())
            {
                ::midiglass::SetPendingRunLayoutPath(runPath);
            }

            return std::nullopt;
        };

    return ::midiapp::RunXamlApp<::winrt::midiglass::implementation::App>(startup);
}
