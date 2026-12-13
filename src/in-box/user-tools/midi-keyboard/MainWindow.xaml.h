// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MainWindow.g.h"

#include "AppSettings.h"
#include "Arpeggiator.h"
#include "KeyColors.h"
#include "KeyboardLayout.h"
#include "MidiCiPresence.h"
#include "MidiCiProgramList.h"
#include "../app-components/midi-app-shared/MidiCiDrumNoteMapQuery.h"
#include "MidiOutput.h"

namespace winrt::midikeyboard::implementation
{
    // One drawn key. The glow is a separate element so it can be faded out on release
    // without disturbing the key's own brushes.
    struct KeyVisual
    {
        controls::Border Body{ nullptr };
        shapes::Rectangle Glow{ nullptr };
        controls::TextBlock NoteLabel{ nullptr };
        controls::TextBlock ComputerKeyLabel{ nullptr };

        // The drum the key plays, when the channel uses the MIDI-CI Default Drum Note Map. The
        // text is turned to run up the key. The host is a canvas, which never clips, so the text
        // can be laid out as wide as the host is tall and then turned.
        controls::Canvas DrumLabelHost{ nullptr };
        controls::TextBlock DrumLabel{ nullptr };
        animation::Storyboard FadeOut{ nullptr };
    };

    // A finger, pen or mouse button currently holding a key down.
    struct ActivePointer
    {
        int32_t KeyIndex{ -1 };
        int32_t NoteNumber{ -1 };
        double PressY{ 0.0 };
        uint32_t Pressure{ 0 };
    };

    // One pitch or modulation ribbon. The glow is a composition drop shadow masked to the
    // light's own shape, hosted on an empty element that tracks the light's position.
    struct RibbonVisuals
    {
        controls::Canvas Track{ nullptr };
        shapes::Rectangle Light{ nullptr };
        controls::Border GlowHost{ nullptr };
        winrt::Microsoft::UI::Composition::SpriteVisual GlowVisual{ nullptr };
    };

    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        void OnRootLoaded(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnRootSizeChanged(foundation::IInspectable const& sender, xaml::SizeChangedEventArgs const& args);
        void OnRootFocusChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnRootPreviewKeyDown(foundation::IInspectable const& sender, input::KeyRoutedEventArgs const& args);
        void OnRootPreviewKeyUp(foundation::IInspectable const& sender, input::KeyRoutedEventArgs const& args);

        void OnSettingsToggleClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAlwaysOnTopToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAppearanceClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnOctaveDownClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnOctaveUpClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnPanicClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnPatchFlyoutOpened(foundation::IInspectable const& sender, foundation::IInspectable const& args);
        void OnProgramNumberChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnBankMsbChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnBankLsbChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnSendPatchOnStartupChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnSendPatchClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnProgramListSelectionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnProgramViewChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnProgramCategoryChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnCategoryProgramSelectionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);

        void OnArpModeChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnArpRateChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnArpBpmChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnLatchToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        void OnEndpointSelectionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnGroupSelectionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnChannelSelectionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);

        void OnBaseOctaveChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnOctaveCountChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnMinimumKeyWidthChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnTransposeChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnShowNoteNamesChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnShowDrumNamesChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnRetryProgramListChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnUseMidiCiChanged(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnSingleWindowChanged(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnShowComputerKeysChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnComputerKeyboardLayoutChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);

        void OnRibbonPositionChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnVelocityModeChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnVelocityMinimumChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnVelocityMaximumChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnFixedVelocityChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnKeyPressureChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnPerNoteControllerChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);

        void OnKeyboardSizeChanged(foundation::IInspectable const& sender, xaml::SizeChangedEventArgs const& args);
        void OnKeyboardScrollChanged(foundation::IInspectable const& sender, primitives::RangeBaseValueChangedEventArgs const& args);
        void OnKeyboardPointerPressed(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args);
        void OnKeyboardPointerMoved(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args);
        void OnKeyboardPointerReleased(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args);

        void OnRibbonSizeChanged(foundation::IInspectable const& sender, xaml::SizeChangedEventArgs const& args);
        void OnPitchRibbonPointerPressed(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args);
        void OnPitchRibbonPointerMoved(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args);
        void OnPitchRibbonPointerReleased(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args);
        void OnModRibbonPointerPressed(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args);
        void OnModRibbonPointerMoved(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args);
        void OnModRibbonPointerReleased(foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args);

        // called before Activate so the window never appears at the wrong size first
        void RestoreWindowPlacement() noexcept;

    private:
        void InitializeWindowChrome() noexcept;
        void InitializeChoiceLists() noexcept;
        void InitializeControlsFromSettings() noexcept;
        void InitializeSettingsPanelControls() noexcept;
        void ReleaseFlagWhenIdle(bool MainWindow::* flag) noexcept;
        void InitializeBrushes() noexcept;

        // recolors the keys from the appearance settings without rebuilding them
        void ApplyKeyColors() noexcept;

        void StartEndpointWatcher() noexcept;
        void StopEndpointWatcher() noexcept;
        void RefreshEndpointList() noexcept;
        void RefreshGroupList() noexcept;

        // Moves the notes to another group. Anything held is let go on the group it was played
        // on, and capability inquiry moves too, so the program list is the new group's.
        void ChangeTransmitGroup(_In_ uint32_t groupNumber) noexcept;

        winrt::fire_and_forget ReconnectAsync();
        winrt::fire_and_forget ShutdownAsync();

        void UpdateConnectionDisplay(::midikeyboard::ConnectResult result) noexcept;
        void ShowConnectingState() noexcept;
        void UpdateVelocityLayout() noexcept;
        void UpdateOctaveDisplay() noexcept;

        void UpdatePatchDisplay() noexcept;

        // The device's name for whatever bank and program are selected, or empty when it has not
        // been asked yet, would not answer, or does not list this combination.
        std::wstring CurrentProgramTitle() const noexcept;
        void SendPatchNow() noexcept;

        // Asks the connected device for its programs over MIDI-CI. Quietly does nothing when
        // there is no connection; the numeric controls stay usable either way.
        void StartProgramListQuery() noexcept;

        // Asks the device whether the transmitting channel plays drums laid out by the MIDI-CI
        // Default Drum Note Map, and which notes have a sound, so the keys can show drum names.
        // Runs after the program list query, which has found the device. In MainWindowDrumNames.cpp.
        void StartDrumNoteMapQuery() noexcept;
        void ResetDrumNoteMap() noexcept;
        void ApplyDrumNoteMap(_In_ ::midiapp::DrumNoteMap const& map) noexcept;

        // Sizes, places and fills in one key's drum name, in the room the key's other labels leave.
        // Call after those labels are laid out. Hidden when there's nothing to show.
        void LayoutDrumLabel(
            _Inout_ KeyVisual& key,
            _In_ ::midikeyboard::KeyGeometry const& geometry,
            _In_ int32_t note,
            _In_ bool roomForLabels,
            _In_ media::Brush const& textBrush) noexcept;

        // The note's name and number on one line, sized down to fit the key.
        void LayoutNoteLabel(
            _Inout_ KeyVisual& key,
            _In_ ::midikeyboard::KeyGeometry const& geometry,
            _In_ int32_t note,
            _In_ bool show,
            _In_ double fontSize) noexcept;

        // Starts answering and asking over MIDI-CI on the connection program names come from.
        // Only called while the MIDI-CI setting is on.
        void OpenMidiCi() noexcept;
        void ApplyProgramList(
            _In_ ::midikeyboard::ProgramListResult result,
            _In_ std::vector<::midikeyboard::ProgramListEntry> entries) noexcept;

        // Whether program names come from the device given with --programs-from rather than from
        // the one the notes go to. Only while the notes still go where they did at startup.
        bool ProgramsComeFromAnotherDevice() const noexcept;

        // The group MIDI-CI goes out on: the transmit group, or the one given with
        // --programs-group.
        uint8_t ProgramsGroupIndex() const noexcept;

        // Says which device the program names come from, beside the list.
        void UpdateProgramListHeader() noexcept;

        // moves the combo to whichever program matches the current bank and program numbers
        void SyncProgramListSelection() noexcept;

        // hides both ways of showing the list, for while there is nothing to show
        void HideProgramLists() noexcept;

        // Starts or stops asking again for a program list. Only runs while nothing has answered
        // at all, so a device that replied and simply has no programs is never asked twice.
        void UpdateProgramListRetry() noexcept;

        // fills whichever of the two views is showing and hides the other
        void RefreshProgramViews() noexcept;

        // fills the right hand list with the programs in one category
        void FillCategoryPrograms(_In_ int32_t categoryIndex) noexcept;

        // takes the patch from one entry of m_programList and sends it
        void SelectProgram(_In_ size_t index) noexcept;

        // index into m_programList of the current bank and program, or -1
        int32_t CurrentProgramIndex() const noexcept;

        // once per app run, after the first connection to the saved endpoint succeeds
        void SendStartupPatchIfRequested() noexcept;
        void UpdateRibbonLayout() noexcept;

        // ------------------------------------------------------------------ keyboard
        void RebuildKeyboard() noexcept;
        void LayoutKeyboard() noexcept;

        // Width the keys need at the customer's minimum key width. Wider than the canvas means
        // the keyboard scrolls.
        double KeyboardContentWidth(double viewportWidth) const noexcept;
        void UpdateKeyboardScrollBar(double viewportWidth, double contentWidth) noexcept;
        void RefreshKeyGlow(int32_t noteNumber) noexcept;
        void SetKeyGlow(KeyVisual& key, double opacity, bool fade) noexcept;
        int32_t KeyIndexForNote(int32_t noteNumber) const noexcept;

        int32_t FirstNoteNumber() const noexcept;
        int32_t TransposedNote(int32_t noteNumber) const noexcept;

        uint16_t VelocityForKey(::midikeyboard::KeyGeometry const& key, double y) const noexcept;

        // Every input path funnels through these, so a note held by two inputs at once only
        // sounds once and only stops when the last of them lets go.
        void BeginNote(int32_t noteNumber, uint16_t velocity) noexcept;
        void EndNote(int32_t noteNumber) noexcept;
        void EndAllNotes() noexcept;

        // A note sounds while an input is holding it down or the latch is keeping it on.
        bool IsNoteSounding(int32_t noteNumber) const noexcept;
        bool AnyNoteSounding() const noexcept;

        // Stops the notes the latch is holding. One still under a finger keeps sounding until
        // that finger lets go.
        void ReleaseLatchedNotes() noexcept;

        // Channel pressure and the mod wheel belong to the whole channel, so they go back to
        // zero once nothing at all is sounding.
        void ReleaseChannelExpressionIfIdle() noexcept;

        void SendNoteOnNow(int32_t noteNumber, uint16_t velocity) noexcept;
        void SendNoteOffNow(int32_t noteNumber) noexcept;
        void SendKeyPressure(int32_t noteNumber, uint32_t pressure, double normalized) noexcept;

        uint8_t TransmitGroupIndex() const noexcept;
        uint8_t TransmitChannelIndex() const noexcept;

        // ------------------------------------------------------------------ ribbons
        void UpdateRibbonVisual(RibbonVisuals& ribbon, double normalized) noexcept;
        void EnsureRibbonGlow(RibbonVisuals& ribbon) noexcept;
        void UpdateRibbonsFromValues() noexcept;
        double RibbonValueFromPoint(controls::Canvas const& canvas, double y, bool bipolar) const noexcept;
        void ApplyPitchValue(double value, bool send) noexcept;
        void ApplyModValue(double value, bool send) noexcept;

        bool IsTextInputFocused() noexcept;

        // Puts the focus back on the keys so the computer keyboard plays again.
        void FocusKeyboard() noexcept;

        // Lights the keyboard frame when the computer keys will play, and shows the hint when
        // they will not.
        void UpdateComputerKeyState() noexcept;

        // The layout whose letters go on the keys: the chosen one, or the one Windows is
        // using when the setting is automatic.
        uint32_t ResolveKeyLabelLayout() const noexcept;
        void RefreshKeyLabelsIfLayoutChanged() noexcept;

        midiapp::WindowChrome m_chrome{};

        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcherQueue{ nullptr };

        ::midikeyboard::MidiOutput m_output{};

        // A second connection, only for MIDI-CI, to the device given with --programs-from. Its
        // id, the group to ask on, and the device the notes went to when it was given.
        ::midikeyboard::MidiOutput m_programsConnection{};
        std::wstring m_programsEndpointId{};
        uint8_t m_programsGroupIndex{ 0 };
        std::wstring m_programsForEndpointId{};
        winrt::hstring m_programListHeader{};

        ::midikeyboard::Arpeggiator m_arpeggiator{};

        midi2enum::MidiEndpointDeviceWatcher m_watcher{ nullptr };
        winrt::event_token m_watcherAddedToken{};
        winrt::event_token m_watcherRemovedToken{};
        winrt::event_token m_watcherUpdatedToken{};
        winrt::event_token m_watcherEnumerationCompletedToken{};

        collections::IObservableVector<appshared::EndpointChoice> m_endpoints{ nullptr };
        collections::IObservableVector<appshared::NamedChoice> m_groups{ nullptr };
        std::vector<midi2enum::MidiEndpointDeviceInformation> m_endpointDevices{};

        std::vector<KeyVisual> m_keys{};
        std::vector<::midikeyboard::KeyGeometry> m_keyGeometry{};

        // how far the keyboard is scrolled, in canvas pixels. Always 0 when everything fits.
        double m_keyboardScrollOffset{ 0.0 };

        // set while the scroll bar's own properties are being written, because changing Maximum
        // or ViewportSize coerces Value and raises ValueChanged straight back at us
        bool m_suppressScrollHandler{ false };

        // how many separate inputs are holding each note down
        std::array<int32_t, 128> m_noteHoldCount{};

        // notes the latch is keeping on after the key that started them was released
        std::array<bool, 128> m_latchedNotes{};

        std::unordered_map<uint32_t, ActivePointer> m_activePointers{};
        std::unordered_map<uint32_t, int32_t> m_computerKeyNotes{};

        int32_t m_arpeggiatorSoundingNote{ -1 };

        double m_pitchValue{ 0.0 };
        double m_modValue{ 0.0 };

        // last value actually put on the wire, so holding a finger still on a ribbon does not
        // repeat the same controller message every pointer move. Empty forces the next send.
        std::optional<uint32_t> m_lastPitchSent{};
        std::optional<uint32_t> m_lastModSent{};

        uint32_t m_pitchPointerId{ 0 };
        uint32_t m_modPointerId{ 0 };
        bool m_pitchCaptured{ false };
        bool m_modCaptured{ false };

        RibbonVisuals m_pitchRibbon{};
        RibbonVisuals m_modRibbon{};

        media::LinearGradientBrush m_whiteKeyBrush{ nullptr };
        media::LinearGradientBrush m_blackKeyBrush{ nullptr };
        media::SolidColorBrush m_whiteKeyLineBrush{ nullptr };
        media::SolidColorBrush m_blackKeyLineBrush{ nullptr };
        media::Brush m_glowBrush{ nullptr };
        winrt::Windows::UI::Color m_glowColor{};
        media::SolidColorBrush m_whiteKeyTextBrush{ nullptr };
        media::SolidColorBrush m_blackKeyTextBrush{ nullptr };

        media::Brush m_keyboardFrameBrush{ nullptr };
        media::Brush m_keyboardFrameFocusBrush{ nullptr };

        // the keyboard layout the letters currently drawn on the keys came from
        uint32_t m_keyLabelLayout{ 0 };

        // the layouts offered in the settings panel, in the order they are listed there. The
        // first entry is automatic, which has no layout of its own.
        std::vector<::midikeyboard::InstalledKeyboardLayout> m_keyboardLayoutChoices{};

        bool m_initialized{ false };

        // Starts suppressed. The settings panel is collapsed at launch, and a collapsed control
        // has no template yet, so it raises its change events long after its value is set -
        // late enough to overwrite a saved setting with a coerced default. Its controls are
        // therefore populated the first time the panel is shown, and nothing is written back
        // until that has happened.
        bool m_suppressSettingHandlers{ true };
        bool m_settingsControlsInitialized{ false };

        // the arpeggiator controls live in the always visible strip, so they have their own
        bool m_suppressArpHandlers{ true };

        // and so do the destination, group and channel pickers above them
        bool m_suppressConnectionHandlers{ true };

        // the bank and program controls live in a flyout, which builds its content on first
        // open, so they raise their change events late in exactly the same way
        bool m_suppressPatchHandlers{ true };
        bool m_patchControlsInitialized{ false };
        bool m_startupPatchSendPending{ true };

        std::shared_ptr<::midikeyboard::MidiCiProgramListQuery> m_programListQuery{};

        // What the device said about drums on the transmitting channel, and the query asking.
        std::shared_ptr<::midiapp::MidiCiDrumNoteMapQuery> m_drumNoteMapQuery{};
        ::midiapp::DrumNoteMap m_drumNoteMap{};

        // One session for as long as a connection lasts, so the identifier this app is known by
        // on the wire does not change every time it asks a question.
        ::midikeyboard::MidiCiPresence m_ciPresence{};
        std::vector<::midikeyboard::ProgramListEntry> m_programList{};
        std::vector<::midikeyboard::ProgramCategoryGroup> m_programCategories{};
        ::midikeyboard::ProgramListResult m_programListResult{ ::midikeyboard::ProgramListResult::NoResponse };
        bool m_programListQueryRan{ false };

        // Runs only while nothing has answered a capability inquiry, and stops the moment
        // something does. MIDI-CI is rare enough today that this is a setting.
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_programListRetryTimer{ nullptr };

        // Each retry waits twice as long as the one before, up to the cap. Every Discovery is
        // SysEx on the destination, and on a shared loopback it can collide with another app's.
        static constexpr int32_t ProgramListRetrySeconds = 8;
        static constexpr int32_t ProgramListRetryMaximumSeconds = 240;
        int32_t m_programListRetrySeconds{ ProgramListRetrySeconds };

        bool m_startupOptionsApplied{ false };
        bool m_reconnectInProgress{ false };

        // lets the strip be redrawn once the endpoint list arrives, which is what turns the
        // raw device id into the device's name
        ::midikeyboard::ConnectResult m_lastConnectResult{ ::midikeyboard::ConnectResult::NoEndpointChosen };

        // The first refresh runs before the watcher has enumerated, so an empty list at that
        // point means "not known yet", not "device gone". Presence is only tracked after that.
        bool m_endpointListReady{ false };
        bool m_endpointWasPresent{ true };
        bool m_reconnectRequested{ false };
    };
}

namespace winrt::midikeyboard::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
