// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiAppSettings.h"
#include "ClockSync.h"
#include "NoteSpelling.h"
#include "TransposeSource.h"

#include <memory>
#include <string>
#include <vector>
#include <winrt/base.h>

namespace midisequencer
{
    class AppearanceEditGate;

    struct InputScriptAssignment
    {
        std::wstring File{};
        bool PassThroughOnError{};
        bool operator==(InputScriptAssignment const&) const = default;
    };

    using midiapp::AppTheme;
    using midiapp::WindowBackdrop;
    using midiapp::WindowPlacementInfo;

    // A device that gets this sequencer's clock. Kept by id and by name, like the metronome.
    // Studio setup chooses these, one for each device and group.
    struct ClockOutputSetting
    {
        std::wstring EndpointId{};
        std::wstring EndpointName{};
        uint8_t Group{ 0 };

        // Nothing is sent until it's chosen in Studio setup.
        bool Clock{ false };
        bool StartStop{ false };
        bool SongPosition{ false };

        // A MIDI 2.0 Set Tempo message at each change. Only sent to a group that speaks MIDI 2.0.
        bool Tempo{ false };

        // Positive sends later, negative sends earlier.
        int32_t OffsetMilliseconds{ 0 };
    };

    // A device's group the sequencer leaves alone one way or both, chosen in Studio setup. Kept
    // by id and by name, like the clock outputs.
    struct PortSetting
    {
        std::wstring EndpointId{};
        std::wstring EndpointName{};
        uint8_t Group{ 0 };
        bool PlayTo{ true };
        bool RecordFrom{ true };
    };

    // Where MIDI Time Code goes, and the device whose clock the sequencer follows: TimeCodeSetting
    // and FollowClockSetting, in ClockSync.h.

    // How velocities are shown is the High-resolution values setting this app shares with the
    // other MIDI apps (HighResolutionValueSettings.h), started in Load. See VelocityValues.h.

    // Settings that belong to this PC rather than to a sequence, because they name a device or
    // describe how this person likes to work.
    class AppSettings : public midiapp::MidiAppSettings
    {
    public:
        static AppSettings& Current() noexcept;

        void Load() noexcept;

        // The metronome. The endpoint is kept by id and by name, so it can be found again after
        // the device is plugged into another port.
        bool MetronomeEnabled() const noexcept { return m_metronomeEnabled; }
        void MetronomeEnabled(bool value) noexcept;

        bool MetronomeOnlyWhileRecording() const noexcept { return m_metronomeOnlyWhileRecording; }
        void MetronomeOnlyWhileRecording(bool value) noexcept;

        std::wstring const& MetronomeEndpointId() const noexcept { return m_metronomeEndpointId; }
        std::wstring const& MetronomeEndpointName() const noexcept { return m_metronomeEndpointName; }
        void MetronomeEndpoint(_In_ std::wstring const& id, _In_ std::wstring const& name) noexcept;

        uint8_t MetronomeGroup() const noexcept { return m_metronomeGroup; }
        void MetronomeGroup(uint8_t value) noexcept;

        uint8_t MetronomeChannel() const noexcept { return m_metronomeChannel; }
        void MetronomeChannel(uint8_t value) noexcept;

        uint8_t MetronomeNote() const noexcept { return m_metronomeNote; }
        void MetronomeNote(uint8_t value) noexcept;

        bool ShowLauncher() const noexcept { return m_showLauncher; }
        void ShowLauncher(bool value) noexcept;

        // Roman numerals on the Key and chords row's chords, when they fit.
        bool ShowRomanNumerals() const noexcept { return m_showRomanNumerals; }
        void ShowRomanNumerals(_In_ bool value) noexcept;

        // Whether the Key and chords row plays its chords, and the device it, and anything else
        // without a device of its own, plays on. An empty output means the General MIDI Synth.
        bool PlayChords() const noexcept { return m_playChords; }
        void PlayChords(_In_ bool value) noexcept;

        // The Chords window's words for what a chord does: theory terms (Tonic, Predominant,
        // Dominant) when on, the default, and plain words (Home, Away, Tension) when off.
        bool ChordTheoryTerms() const noexcept { return m_chordTheoryTerms; }
        void ChordTheoryTerms(_In_ bool value) noexcept;

        // Whether pointing at a chord in the Chords window plays it. On by default.
        bool PlayChordsOnHover() const noexcept { return m_playChordsOnHover; }
        void PlayChordsOnHover(_In_ bool value) noexcept;

        // Whether File > New starts with the Key and chords row showing, in C major. On by default.
        bool KeyAndChordsInNewSequences() const noexcept { return m_keyAndChordsInNewSequences; }
        void KeyAndChordsInNewSequences(_In_ bool value) noexcept;

        // Shows Ask an AI assistant… on the Key and chords row. On by default, as in Windows
        // MIDI Glass and Windows MIDI Patchbay.
        bool ShowAssistant() const noexcept { return m_showAssistant; }
        void ShowAssistant(_In_ bool value) noexcept;

        // The piano roll's Scale highlight (on by default) and Scale snap (off), from the song's key.
        bool ScaleHighlight() const noexcept { return m_scaleHighlight; }
        void ScaleHighlight(_In_ bool value) noexcept;
        bool ScaleSnap() const noexcept { return m_scaleSnap; }
        void ScaleSnap(_In_ bool value) noexcept;
        std::wstring const& DefaultOutputName() const noexcept { return m_defaultOutputName; }
        std::wstring const& DefaultOutputId() const noexcept { return m_defaultOutputId; }
        void DefaultOutput(_In_ std::wstring const& name, _In_ std::wstring const& id) noexcept;

        bool ShowMixer() const noexcept { return m_showMixer; }
        void ShowMixer(bool value) noexcept;

        // The timeline's scroll bar: an overview of the sequence or a plain bar, under the
        // timeline or above the ruler (design section 31).
        bool TimelineOverview() const noexcept { return m_timelineOverview; }
        void TimelineOverview(bool value) noexcept;
        bool TimelineBarAtTop() const noexcept { return m_timelineBarAtTop; }
        void TimelineBarAtTop(bool value) noexcept;

        // A sequence with a file saves itself a moment after each change, and when the window
        // closes. Off, it's saved only when asked, and closing asks about unsaved changes.
        bool AutoSave() const noexcept { return m_autoSave; }
        void AutoSave(bool value) noexcept;

        // The piano roll shows the notes other unmuted tracks play at the same time, faintly,
        // behind the clip's own.
        bool GhostNotes() const noexcept { return m_ghostNotes; }
        void GhostNotes(bool value) noexcept;

        // The piano roll turns the page to keep the playhead in view while it plays. Off by
        // default, so the view stays where it's put.
        bool RollFollowPlayhead() const noexcept { return m_rollFollowPlayhead; }
        void RollFollowPlayhead(_In_ bool value) noexcept;

        // Pixels for one bar on the timeline, at 100% scaling.
        double BarWidth() const noexcept { return m_barWidth; }
        void BarWidth(double value) noexcept;

        // Snap and launch quantization, in ticks. 0 is off for snap and immediately for launch.
        uint32_t SnapTicks() const noexcept { return m_snapTicks; }
        void SnapTicks(uint32_t value) noexcept;

        uint32_t LaunchQuantizeTicks() const noexcept { return m_launchQuantizeTicks; }
        void LaunchQuantizeTicks(uint32_t value) noexcept;

        // How many bars a take recorded into a launcher slot lasts: 1, 2, 4, 8 or 16.
        uint32_t SlotRecordBars() const noexcept { return m_slotRecordBars; }
        void SlotRecordBars(uint32_t value) noexcept;

        double EditorHeight() const noexcept { return m_editorHeight; }
        void EditorHeight(double value) noexcept;

        // How wide the track list and the clip launcher are, in pixels at 100% scaling.
        double HeaderWidth() const noexcept { return m_headerWidth; }
        void HeaderWidth(double value) noexcept;

        double LauncherWidth() const noexcept { return m_launcherWidth; }
        void LauncherWidth(double value) noexcept;

        static constexpr double DefaultHeaderWidth = 268.0;
        static constexpr double MinimumHeaderWidth = 200.0;
        static constexpr double MaximumHeaderWidth = 640.0;
        static constexpr double DefaultLauncherWidth = 500.0;
        static constexpr double MinimumLauncherWidth = 120.0;
        static constexpr double MaximumLauncherWidth = 4000.0;

        // How note, chord and key names are spelled: follow the key (the default), always sharps
        // or always flats. Setting it also tells NoteSpelling.h, so every name follows at once.
        NoteSpelling NoteNames() const noexcept { return m_noteNames; }
        void NoteNames(_In_ NoteSpelling value) noexcept;

        // For Custom note names: one bit for each black key, set means flat (NoteSpelling.h). The
        // Common preset until the person picks their own.
        uint8_t CustomBlackKeys() const noexcept { return m_customBlackKeys; }
        void CustomBlackKeys(_In_ uint8_t flats) noexcept;

        std::wstring const& LastFolder() const noexcept { return m_lastFolder; }
        void LastFolder(_In_ std::wstring const& value) noexcept;

        // Whether the sequencer sends early by each device's offset from MIDI Settings. On by
        // default because the service in Windows doesn't; a service that does needs it off.
        bool ApplyDeviceOffsets() const noexcept { return m_applyDeviceOffsets; }
        void ApplyDeviceOffsets(bool value) noexcept;

        // Whether turning a pattern step on plays its note, so a drum can be heard as it's added.
        bool HearPatternSteps() const noexcept { return m_hearPatternSteps; }
        void HearPatternSteps(bool value) noexcept;

        // Whether clicking a note in the piano roll plays it, and dragging it to another pitch
        // plays the new pitch (#1377). Off by default.
        bool HearRollNotes() const noexcept { return m_hearRollNotes; }
        void HearRollNotes(_In_ bool value) noexcept;

        // Whether the piano roll also outlines where the notes of a clip that follows the song's
        // key really play, when that's a different note. On by default.
        bool ShowAsPlayed() const noexcept { return m_showAsPlayed; }
        void ShowAsPlayed(_In_ bool value) noexcept;

        // Whether playback stops where the song ends, unless the loop takes it back first. Off
        // by default, so playback runs on past the last clip as it always has.
        bool StopAtSongEnd() const noexcept { return m_stopAtSongEnd; }
        void StopAtSongEnd(_In_ bool value) noexcept;

        // Performance states (design section 80): a state recalled by hand or by a remote control
        // while playing waits for the next bar line, or is heard straight away. On by default.
        bool RecallStatesAtNextBar() const noexcept { return m_recallStatesAtNextBar; }
        void RecallStatesAtNextBar(_In_ bool value) noexcept;

        // Record performance (design section 68): where each recording goes, empty for
        // Documents\Windows MIDI Sequencer\Performances, and what kind of file it is.
        std::wstring const& PerformanceFolder() const noexcept { return m_performanceFolder; }
        void PerformanceFolder(_In_ std::wstring const& value) noexcept;

        bool PerformanceAsClipFile() const noexcept { return m_performanceAsClipFile; }
        void PerformanceAsClipFile(_In_ bool value) noexcept;

        // The devices that follow this sequencer's clock, and where time code goes.
        std::vector<ClockOutputSetting> const& ClockOutputs() const noexcept { return m_clockOutputs; }
        void ClockOutputs(_In_ std::vector<ClockOutputSetting> const& value) noexcept;

        // Device groups the sequencer doesn't play to, or doesn't record from, chosen in Studio
        // setup. Only groups with something turned off are kept.
        std::vector<PortSetting> const& PortsOff() const noexcept { return m_portsOff; }
        void PortsOff(_In_ std::vector<PortSetting> const& value) noexcept;
        InputScriptAssignment InputScript(_In_ std::wstring const& endpointId) const;
        void SetInputScript(_In_ std::wstring const& endpointId, _In_ InputScriptAssignment const& assignment);

        // The recent sequences and the pinned ones, as the list's own text. Read again each time,
        // because every sequencer window on the PC writes it.
        std::wstring RecentSequencesText() const noexcept;
        void RecentSequencesText(_In_ std::wstring const& value) const noexcept;
        std::wstring SavedProgressions() const noexcept;
        bool SaveProgressions(_In_ std::wstring const& value) const noexcept;

        // The setlists opened or saved on this PC (design section 79), in the same form.
        std::wstring RecentSetlistsText() const noexcept;
        void RecentSetlistsText(_In_ std::wstring const& value) const noexcept;

        TimeCodeSetting const& TimeCode() const noexcept { return m_timeCode; }
        void TimeCode(_In_ TimeCodeSetting const& value) noexcept;

        FollowClockSetting const& FollowClock() const noexcept { return m_followClock; }
        void FollowClock(_In_ FollowClockSetting const& value) noexcept;

        // The keyboard whose keys set live transpose, which of its keys do, and how they're
        // played (design section 67). No source until one is set.
        TransposeSourceSettings const& TransposeSource() const noexcept { return m_transposeSource; }
        void TransposeSource(_In_ TransposeSourceSettings const& value) noexcept;

        // Whether the sequencer makes its own MIDI endpoint for remote control. Off by default,
        // so a PC's device lists don't get an endpoint nobody asked for.
        bool RemoteControlEnabled() const noexcept { return m_remoteControlEnabled; }
        void RemoteControlEnabled(bool value) noexcept;

        // The look picked in Appearance: a theme's id ("night-drive", "tactile"). An id that isn't
        // a theme any more falls back to Night drive when the window applies it.
        std::wstring const& StyleId() const noexcept { return m_styleId; }
        void StyleId(_In_ std::wstring const& value) noexcept;

        // Shell appearance uses checked storage so a failed write cannot become an undo step.
        std::wstring WindowingAppearance() const;
        void WindowingAppearance(_In_ std::wstring const& value) const;

        // Permissions use checked storage and never enter the edit journal.
        bool McpEnabled() const;
        void McpEnabled(_In_ bool enabled) const;
        std::wstring McpApprovals() const;
        void McpApprovals(_In_ std::wstring const& value) const;

        // UI-thread notification after the main window has applied the settings. True means
        // theme resource keys changed, not just the colors of the existing brushes.
        winrt::event<winrt::delegate<bool>> AppearanceApplied;

        // UI-thread only, shared by every window; never persisted with the preferences.
        std::shared_ptr<AppearanceEditGate> AppearanceEdits();

        static constexpr wchar_t DefaultStyleId[] = L"night-drive";

        static constexpr size_t MaximumClockOutputs = 16;
        static constexpr int32_t MaximumClockOffsetMilliseconds = 1000;
        static constexpr size_t MaximumPortsOff = 256;

        static constexpr double DefaultBarWidth = 34.0;
        static constexpr double MinimumBarWidth = 6.0;
        static constexpr double MaximumBarWidth = 2400.0;

    private:
        AppSettings() noexcept;
        static constexpr wchar_t SettingsKeyPath[]{ LR"(Software\Microsoft\Windows MIDI Services\Tools\midisequencer)" };

        bool m_metronomeEnabled{ false };
        bool m_metronomeOnlyWhileRecording{ false };
        std::wstring m_metronomeEndpointId{};
        std::wstring m_metronomeEndpointName{};
        uint8_t m_metronomeGroup{ 0 };
        uint8_t m_metronomeChannel{ 9 };
        uint8_t m_metronomeNote{ 37 };

        bool m_showLauncher{ true };
        bool m_showRomanNumerals{ true };
        bool m_playChords{ false };
        bool m_chordTheoryTerms{ true };
        bool m_playChordsOnHover{ true };
        bool m_keyAndChordsInNewSequences{ true };
        bool m_showAssistant{ true };
        bool m_scaleHighlight{ true };
        bool m_scaleSnap{ false };
        std::wstring m_defaultOutputName{};
        std::wstring m_defaultOutputId{};
        bool m_showMixer{ false };
        bool m_timelineOverview{ true };
        bool m_timelineBarAtTop{ false };
        bool m_autoSave{ true };
        bool m_ghostNotes{ false };
        bool m_rollFollowPlayhead{ false };
        double m_barWidth{ DefaultBarWidth };
        uint32_t m_snapTicks{ 240 };
        uint32_t m_launchQuantizeTicks{ 3840 };
        uint32_t m_slotRecordBars{ 4 };
        double m_editorHeight{ 300 };
        double m_headerWidth{ DefaultHeaderWidth };
        double m_launcherWidth{ DefaultLauncherWidth };
        NoteSpelling m_noteNames{ NoteSpelling::FollowKey };
        uint8_t m_customBlackKeys{ CommonBlackKeys };
        std::wstring m_lastFolder{};
        bool m_applyDeviceOffsets{ true };
        bool m_hearPatternSteps{ true };
        bool m_hearRollNotes{ false };
        bool m_showAsPlayed{ true };
        bool m_stopAtSongEnd{ false };
        bool m_recallStatesAtNextBar{ true };
        std::wstring m_performanceFolder{};
        bool m_performanceAsClipFile{ false };
        std::vector<ClockOutputSetting> m_clockOutputs{};
        std::vector<PortSetting> m_portsOff{};
        TimeCodeSetting m_timeCode{};
        FollowClockSetting m_followClock{};
        TransposeSourceSettings m_transposeSource{};
        bool m_remoteControlEnabled{ false };
        std::wstring m_styleId{ DefaultStyleId };
        std::shared_ptr<AppearanceEditGate> m_appearanceEditGate{};
    };
}
