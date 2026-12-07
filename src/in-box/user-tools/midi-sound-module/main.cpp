// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "MidiAppStartup.h"
#include "SingleInstance.h"
#include "SynthHost.h"
#include "SynthListProblemDialog.h"
#include "SynthStore.h"

int __stdcall wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    ::midiapp::XamlAppStartup startup{};

    // One copy only. A second would try to create the same endpoints, and with the window
    // hidden in the notification area, launching again is the natural way to ask for it back.
    startup.SingleInstanceKey = L"SoundModule";

    // Read before there is a window, because the window saves the list when it closes. A list that
    // can't be used as it is stays exactly as it is: the app says why and doesn't start, rather
    // than save an empty list over the customer's synths. This happens before XAML starts because
    // a XAML app with no window doesn't end when it is told to.
    startup.BeforeStart = []() -> std::optional<int>
        {
            auto synthList = ::midisoundmodule::SynthStore::Load();

            if (synthList.Problem != ::midisoundmodule::SynthListProblem::None)
            {
                ::midisoundmodule::ShowSynthListProblem(synthList, ::midisoundmodule::SynthStore::FilePath());
                return 0;
            }

            ::winrt::midisoundmodule::implementation::App::SetStartupSynths(std::move(synthList.Synths));

            return std::nullopt;
        };

    // The window is gone. Every synth is taken out of Windows and the audio device let go
    // before the process ends, so no app is left talking to an endpoint that has no sound.
    startup.AfterExit = []()
        {
            ::midisoundmodule::SynthHost::Current().Shutdown();
        };

    return ::midiapp::RunXamlApp<::winrt::midisoundmodule::implementation::App>(startup);
}
