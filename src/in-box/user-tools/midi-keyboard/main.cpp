// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "AppSettings.h"
#include "CommandLineOptions.h"
#include "MidiAppStartup.h"
#include "KeyboardInstance.h"

int __stdcall wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    ::midiapp::XamlAppStartup startup{};

    // The keyboard has its own single instance rules, because whether to open another window
    // depends on its settings and on what this launch asked for.
    startup.BeforeStart = []() -> std::optional<int>
        {
            ::midikeyboard::AppSettings::Current().Load();

            if (!::midikeyboard::KeyboardInstance::AcquireOrActivateExisting(
                    ::midikeyboard::CommandLineOptions::ParseProcessCommandLine()))
            {
                return 0;
            }

            return std::nullopt;
        };

    startup.AfterExit = []()
        {
            ::midikeyboard::KeyboardInstance::Release();
        };

    return ::midiapp::RunXamlApp<::winrt::midikeyboard::implementation::App>(startup);
}
