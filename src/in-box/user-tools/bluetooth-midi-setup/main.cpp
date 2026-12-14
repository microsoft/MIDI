// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "MidiAppStartup.h"

int __stdcall wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    ::midiapp::XamlAppStartup startup{};

    // A second copy of a setup tool would show the customer two views of one machine-wide
    // configuration, which can disagree.
    startup.SingleInstanceKey = L"BluetoothSetup";

    return ::midiapp::RunXamlApp<::winrt::midibluetoothsetup::implementation::App>(startup);
}
