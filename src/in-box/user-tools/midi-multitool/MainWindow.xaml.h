// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MainWindow.g.h"

#include "AppSettings.h"
#include "CardBuilder.h"
#include "ChordTheory.h"
#include "ChordWheel.h"
#include "ChordWords.h"
#include "FretboardView.h"
#include "MessagePanel.h"
#include "NavIcons.h"
#include "TapTempo.h"

namespace winrt::midimultitool::implementation
{
    // Each page's cards are built in code from CardBuilder, in its own MainWindow<Page>.cpp, so
    // they all look the same and the XAML stays small.
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        void OnRootLoaded(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnRootSizeChanged(foundation::IInspectable const& sender, xaml::SizeChangedEventArgs const& args);
        void OnPageHostSizeChanged(foundation::IInspectable const& sender, xaml::SizeChangedEventArgs const& args);
        void OnNavigationSelectionChanged(controls::NavigationView const& sender, controls::NavigationViewSelectionChangedEventArgs const& args);

        void OnAlwaysOnTopChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnSettingsClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCompactClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnSessionTempoChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnSessionSampleRateChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnSessionReferenceChanged(controls::NumberBox const& sender, controls::NumberBoxValueChangedEventArgs const& args);
        void OnSessionFrameRateChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args);
        void OnSessionMeterLostFocus(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnSessionMeterKeyDown(foundation::IInspectable const& sender, xaml::Input::KeyRoutedEventArgs const& args);
        void OnSessionResetClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // called before Activate so the window never appears at the wrong size first
        void RestoreWindowPlacement() noexcept;

    private:
        void InitializeWindowChrome() noexcept;
        void ShowPage(_In_ ::midimultitool::MultitoolPage page) noexcept;
        void ApplyStartupOptions() noexcept;

        // the colored pictures in the left menu (MainWindowNav.cpp)
        void SetUpNavIcons() noexcept;

        // Copies to the clipboard, keeps it in History, and says so in the status line.
        void CopyAnswer(_In_ winrt::hstring const& page, _In_ winrt::hstring const& label, _In_ winrt::hstring const& value) noexcept;
        ::midimultitool::ui::CopyHandler CopyFor(_In_ winrt::hstring const& page) noexcept;
        void ShowStatus(_In_ winrt::hstring const& text) noexcept;

        // ---- session values (MainWindowSession.cpp) ----
        void LoadSessionControls() noexcept;
        void ApplySessionMeter() noexcept;
        void UseAsSessionTempo(_In_ double tempo, _In_ winrt::hstring const& page, _In_ winrt::hstring const& question) noexcept;
        // every page that reads a session value recalculates
        void SessionChanged() noexcept;
        void UpdateReferenceLabel() noexcept;

        // ---- Tempo and beats (MainWindowTempo.cpp) ----
        void BuildTempoPage();
        void UpdateTempoPage() noexcept;
        void UpdateBeatCalculator() noexcept;
        void UpdateNoteLengths() noexcept;
        void UpdateTempoChange(_In_ bool fromPercent) noexcept;
        void Tap() noexcept;

        // ---- Notes and pitch (MainWindowPitch.cpp) ----
        void BuildPitchPage();
        void UpdatePitchPage() noexcept;
        void UpdateNoteTable() noexcept;

        // ---- Chords and scales (MainWindowChords.cpp) ----
        void BuildChordsPage();
        void UpdateChordsPage() noexcept;
        void UpdateChordToNotes() noexcept;
        void UpdateNamedChord() noexcept;
        void UpdateKeyChords() noexcept;
        void ShowChordInPickers(_In_ ::midiapp::ChordSymbol const& chord) noexcept;
        void HighlightKeyChord() noexcept;
        // "G♭3", spelled the way the chord's own notes are, or with the usual names without one
        std::wstring ChordNoteName(_In_ uint8_t note, _In_ std::optional<::midiapp::ChordSymbol> const& chord);
        // "A C E G", the chord's notes spelled the way the chord spells them
        std::wstring ChordPitchClassNames(_In_ ::midiapp::ChordSymbol const& chord);

        // ---- Timecode and samples (MainWindowTimecode.cpp) ----
        void BuildTimecodePage();
        void UpdateTimecodePage() noexcept;
        void UpdateTimecodeCalculator() noexcept;
        void UpdateTimecodeConvert() noexcept;
        void UpdateSamples() noexcept;
        void AddToTape(_In_ winrt::hstring const& question, _In_ winrt::hstring const& answer) noexcept;

        // ---- MIDI 2.0 values (MainWindowMidi2.cpp) ----
        void BuildMidi2Page();
        void UpdateMidi2Page() noexcept;
        void UpdateNotePitch() noexcept;
        void UpdatePitchBend() noexcept;
        void UpdateScaling() noexcept;
        void UpdateUmpTiming() noexcept;
        void UpdateDecoder() noexcept;

        // ---- UMP fields (MainWindowUmpFields.cpp) ----
        // Builds the table the first time; does nothing after that.
        void BuildUmpFieldsPage() noexcept;
        bool m_umpFieldsBuilt{ false };

        // ---- Chord chart (MainWindowChart.cpp) ----
        void BuildChordChartPage();
        void UpdateChordChart() noexcept;

        // ---- Guitar and strings (MainWindowStrings.cpp) ----
        void BuildStringsPage();
        void StringsTuningChanged() noexcept;
        void UpdateFretboard() noexcept;
        void UpdateShapes() noexcept;
        void UpdateTab() noexcept;
        void UpdateCapo() noexcept;
        // the tab's columns one after another
        std::vector<::midicalc::MidiMessage> TabMessages(_In_ std::optional<::midicalc::MessageFormat> format);

        // ---- Circle of fifths (MainWindowFifths.cpp) ----
        void BuildFifthsPage();
        void UpdateFifths() noexcept;
        // the key signature, then the tonic chord
        std::vector<::midicalc::MidiMessage> KeyMessages(_In_ ::midiapp::MusicKey const& key, _In_ std::optional<::midicalc::MessageFormat> format);
        // Chooses the key in Chords in a key and, with a chord, puts it in Chord to notes.
        void ShowKeyOnChordsPage(_In_ ::midiapp::MusicKey const& key, _In_ std::optional<::midiapp::ChordSymbol> const& chord) noexcept;
        // Another key on the circle: the wheel, the key's card, What comes next from the start,
        // and Progressions.
        void ChooseFifthsKey(_In_ ::midiapp::MusicKey const& key) noexcept;
        // "C major" or "A minor".
        static winrt::hstring FifthsKeyName(_In_ ::midiapp::MusicKey const& key);

        // ---- the wheel's chords and What comes next (MainWindowFifthsChords.cpp) ----
        ::midimultitool::ui::Card BuildNextChordsCard();
        // Keys or chords on the wheel, and the help, key and sentence that go with them.
        void ShowFifthsMode(_In_ ::midiapp::ChordWheelMode mode) noexcept;
        // The chords after m_fifthsChord in m_fifthsKey: the wheel's marks in Chords mode, and
        // What comes next.
        void UpdateNextChords() noexcept;
        // The chord What comes next follows, or nothing for the start.
        void PickFifthsChord(_In_ std::optional<::midiapp::ChordSymbol> const& chord) noexcept;
        ::midiapp::ChordWheelColors FifthsWheelColors();
        // How the Circle of fifths page names chords: spelled in the key, in theory or plain words.
        ::midiapp::ChordWording FifthsWording() const;
        // Why a chord fits after m_fifthsChord, or whether it's in the key.
        winrt::hstring ExplainFifthsChord(_In_ ::midiapp::ChordSymbol const& chord) const;
        // After the Theory terms switch on the What comes next card changes.
        void TheoryTermsChanged() noexcept;
        bool LightTheme() noexcept;

        // Sounds a chord on Play's output: the notes it shares with the chord before keep
        // sounding, and the rest change. A chord ends whatever Play is playing. It stops after
        // holdMilliseconds, or with nothing. Silent with no output chosen, so pointing at chords
        // never reports an error.
        void SoundChord(_In_ std::optional<::midiapp::ChordSymbol> const& chord, _In_ uint32_t holdMilliseconds) noexcept;
        winrt::fire_and_forget SendChordSoundAsync(_In_ std::wstring endpointId, _In_ std::vector<uint32_t> words, _In_ uint64_t start);

        // How long a chord sounds: while it's pointed at (in case the pointer leaves unnoticed),
        // after it's picked, and while it's pressed.
        static constexpr uint32_t PointHoldMilliseconds = 4000;
        static constexpr uint32_t PickHoldMilliseconds = 1200;
        static constexpr uint32_t HeldHoldMilliseconds = 10000;

        // ---- Progressions (MainWindowProgressions.cpp) ----
        ::midimultitool::ui::Card BuildProgressionsCard();
        void UpdateProgressions() noexcept;
        // The selected progression's messages, under the list.
        void ShowProgressionMessages() noexcept;
        // A progression in a key, a chord a beat at the session's tempo: each chord's Set Chord
        // Name and its notes.
        std::vector<::midicalc::MidiMessage> ProgressionMessages(
            _In_ ::midiapp::ProgressionId id,
            _In_ ::midiapp::MusicKey const& key,
            _In_ std::optional<::midicalc::MessageFormat> format);

        // ---- Translation (MainWindowTranslate.cpp) ----
        void BuildTranslatePage();
        void TranslateBytes(_In_ bool fromBytes) noexcept;
        void TranslateProtocol(_In_ bool fromMidi1) noexcept;

        // ---- Windows timestamps (MainWindowTime.cpp) ----
        void BuildTimePage();
        void UpdateTimePage() noexcept;
        void UpdateLiveClock() noexcept;
        void UpdateTimestamp() noexcept;
        void UpdateBetween(_In_ bool fromOffset) noexcept;
        void UpdateOtherTimes() noexcept;
        void StartLiveClock() noexcept;
        void StopLiveClock() noexcept;

        // ---- History (MainWindowHistory.cpp) ----
        void BuildHistoryPage();
        void RefreshHistory() noexcept;

        // ---- listening to MIDI (MainWindowListen.cpp) ----
        std::shared_ptr<::midimultitool::ui::OutputPicker> MakeInputPicker();
        ::midimultitool::ui::Card BuildMidiClockCard(_In_ winrt::hstring const& page);
        void ShowMeasuredTempo(_In_ std::optional<double> tempo) noexcept;
        void OnMidiInput(_In_ ::midicalc::InputMessage const& message, _In_ double seconds) noexcept;

        // ---- MIDI messages under the answers (MainWindowMessages.cpp) ----
        using MessageBuilder = std::function<std::vector<::midicalc::MidiMessage>(::midicalc::MessageFormat format)>;

        // With build, the panel has Play, which sends what build gives for the format Play uses.
        // With pagePicksDevice, Play has no drop-down, as the page has its own device picker.
        std::shared_ptr<::midimultitool::ui::MessagePanel> MakeMessagePanel(
            _In_ winrt::hstring const& page,
            _In_ winrt::hstring const& name,
            _In_ MessageBuilder const& build = {},
            _In_ bool pagePicksDevice = false);
        std::shared_ptr<::midimultitool::ui::OutputPicker> MakeOutputPicker(_In_ bool oneRow = false);

        // The card at the top of a page that picks where every Play on it sends. help says
        // what plays there.
        ::midimultitool::ui::Card MakeOutputCard(_In_ winrt::hstring const& help);
        void Play(_In_ MessageBuilder const& build) noexcept;
        winrt::fire_and_forget SendAndReportAsync(
            _In_ std::wstring endpointId,
            _In_ std::wstring endpointName,
            _In_ std::vector<std::pair<uint32_t, std::vector<uint32_t>>> schedule,
            _In_ uint64_t start,
            _In_ bool report);

        // Play hands the service only what's due in the next moment and keeps the rest, so it can
        // stop: pressing Play again, or pointing at a chord, ends what's playing.
        struct PlaybackStep
        {
            uint32_t At{ 0 };
            std::vector<uint32_t> Words{};
            // the Note Offs among the words, sent at once if Play stops before they're due
            std::vector<uint32_t> Releases{};
        };

        struct Playback
        {
            std::wstring EndpointId{};
            std::wstring EndpointName{};
            uint64_t Start{ 0 };
            std::vector<PlaybackStep> Steps{};
            size_t Next{ 0 };
            uint32_t SentThrough{ 0 };
            bool Reported{ false };
        };

        void SendDuePlayback() noexcept;
        void StopPlayback() noexcept;

        // When a new sound can start, as a MIDI clock timestamp: now, or just after the Note Offs
        // of a Play that stopped, which can be a moment ahead.
        uint64_t NextSoundStart() const noexcept;

        // notes going on then off, low to high, after the chord's Set Chord Name when there is one,
        // in the format chosen, or this one
        std::vector<::midicalc::MidiMessage> NoteMessages(
            _In_ std::vector<uint8_t> const& notes,
            _In_ std::optional<::midiapp::ChordSymbol> const& chord,
            _In_ std::optional<::midicalc::MessageFormat> format = std::nullopt);
        // one note on then off; with exactNote, a MIDI 2.0 Note On carries it as Pitch 7.9
        std::vector<::midicalc::MidiMessage> PitchedNoteMessages(
            _In_ uint8_t note,
            _In_ std::optional<double> exactNote,
            _In_ std::optional<::midicalc::MessageFormat> format = std::nullopt);
        void MessageFormatChanged() noexcept;

        midiapp::WindowChrome m_chrome{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcherQueue{ nullptr };

        ::midiapp::NavIcons m_navIcons{};

        bool m_initialized{ false };
        bool m_suppressSession{ false };
        ::midimultitool::MultitoolPage m_page{ ::midimultitool::MultitoolPage::Tempo };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_statusTimer{ nullptr };

        std::vector<std::shared_ptr<::midimultitool::ui::CardColumns>> m_columns{};

        // ---- Tempo and beats ----
        midiapp::TapTempo m_tapTempo{ 1.0, 1000.0, 0.0 };
        std::optional<double> m_tappedTempo{};
        controls::TextBlock m_tapValue{ nullptr };
        controls::TextBlock m_tapDetail{ nullptr };

        std::shared_ptr<::midimultitool::ui::Segmented> m_beatFind{};
        controls::ComboBox m_beatMeter{ nullptr };
        controls::NumberBox m_beatBars{ nullptr };
        controls::NumberBox m_beatBeats{ nullptr };
        controls::TextBox m_beatLength{ nullptr };
        controls::ComboBox m_beatLengthUnit{ nullptr };
        controls::NumberBox m_beatTempo{ nullptr };
        ::midimultitool::ui::BigResult m_beatResult{};
        std::optional<double> m_beatAnswerTempo{};

        controls::TextBlock m_noteLengthsTitle{ nullptr };
        std::shared_ptr<::midimultitool::ui::Segmented> m_noteUnit{};
        controls::TextBlock m_oneBarLabel{ nullptr };
        controls::TextBlock m_preDelay{ nullptr };
        controls::StackPanel m_tapDots{ nullptr };
        std::array<std::array<controls::TextBlock, 3>, 7> m_noteCells{};
        controls::TextBlock m_oneBar{ nullptr };
        controls::TextBlock m_sixteenBars{ nullptr };

        controls::NumberBox m_changeFrom{ nullptr };
        controls::NumberBox m_changeTo{ nullptr };
        controls::NumberBox m_changePercent{ nullptr };
        controls::TextBlock m_changeSpeed{ nullptr };
        controls::TextBlock m_changeLength{ nullptr };
        controls::TextBlock m_changePitch{ nullptr };
        bool m_suppressChange{ false };

        // ---- Notes and pitch ----
        controls::TextBox m_pitchNote{ nullptr };
        controls::NumberBox m_pitchCents{ nullptr };
        ::midimultitool::ui::BigResult m_pitchFrequency{};
        controls::TextBlock m_pitchNumber{ nullptr };
        controls::TextBlock m_pitchPeriod{ nullptr };
        controls::TextBlock m_pitchSamples{ nullptr };
        controls::TextBlock m_pitchSamplesLabel{ nullptr };
        controls::TextBlock m_pitchOtherNames{ nullptr };
        controls::Grid m_gauge{ nullptr };
        xaml::Shapes::Rectangle m_gaugeNeedle{ nullptr };
        controls::HyperlinkButton m_frequencyLink{ nullptr };
        controls::NumberBox m_intervalMove{ nullptr };
        bool m_suppressInterval{ false };
        std::array<controls::TextBlock, 12> m_tableNumbers{};

        controls::NumberBox m_frequency{ nullptr };
        ::midimultitool::ui::BigResult m_frequencyNote{};
        controls::TextBlock m_frequencyFraction{ nullptr };
        controls::TextBlock m_frequencyPitch79{ nullptr };

        controls::TextBox m_intervalFrom{ nullptr };
        controls::TextBox m_intervalTo{ nullptr };
        controls::TextBlock m_intervalName{ nullptr };
        controls::TextBlock m_intervalDistance{ nullptr };
        controls::TextBlock m_intervalRatio{ nullptr };
        controls::TextBlock m_intervalFrequencies{ nullptr };

        controls::ComboBox m_temperament{ nullptr };
        controls::ComboBox m_temperamentRoot{ nullptr };
        controls::NumberBox m_tableOctave{ nullptr };
        std::array<controls::TextBlock, 12> m_tableNames{};
        std::array<controls::TextBlock, 12> m_tableHertz{};

        // ---- Chords and scales ----
        controls::TextBox m_chordText{ nullptr };
        controls::ComboBox m_chordRoot{ nullptr };
        controls::ComboBox m_chordType{ nullptr };
        controls::ComboBox m_chordBass{ nullptr };
        std::shared_ptr<::midimultitool::ui::PianoKeyboard> m_chordKeys{};
        controls::StackPanel m_chordNotes{ nullptr };
        controls::TextBlock m_chordProblem{ nullptr };
        controls::Button m_chordCopy{ nullptr };
        std::optional<::midiapp::ChordSymbol> m_chord{};
        bool m_suppressChord{ false };

        std::shared_ptr<::midimultitool::ui::PianoKeyboard> m_nameKeys{};
        std::vector<uint8_t> m_heldNotes{};
        controls::StackPanel m_nameResults{ nullptr };

        std::shared_ptr<::midimultitool::ui::MessagePanel> m_chordMessages{};
        std::shared_ptr<::midimultitool::ui::MessagePanel> m_nameMessages{};
        std::shared_ptr<::midimultitool::ui::MessagePanel> m_pitchMessages{};
        std::shared_ptr<::midimultitool::ui::MessagePanel> m_frequencyMessages{};

        // what the pitch cards' Play sends: a key, and the exact note when it's between keys
        std::optional<std::pair<uint8_t, std::optional<double>>> m_pitchPlay{};
        std::optional<std::pair<uint8_t, std::optional<double>>> m_frequencyPlay{};
        std::vector<std::weak_ptr<::midimultitool::ui::MessagePanel>> m_messagePanels{};
        std::shared_ptr<::midimultitool::MidiOutput> m_output{};
        std::vector<std::shared_ptr<::midimultitool::ui::OutputPicker>> m_outputPickers{};
        std::optional<Playback> m_playback{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_playbackTimer{ nullptr };
        uint64_t m_quietAt{ 0 };
        std::shared_ptr<::midimultitool::MidiOutput::InputHandler> m_inputHandler{};

        // ---- listening ----
        ::midicalc::MidiClockTempo m_clockTempo{};
        ::midimultitool::ui::BigResult m_clockResult{};
        controls::ToggleSwitch m_tapFromNotes{ nullptr };
        controls::Button m_clockUse{ nullptr };
        std::optional<double> m_measuredTempo{};
        uint32_t m_clocksShown{ 0 };
        std::vector<uint8_t> m_pressedNotes{};
        double m_lastNoteOnSeconds{ -100.0 };

        controls::ComboBox m_keyRoot{ nullptr };
        controls::ComboBox m_keyScale{ nullptr };
        std::shared_ptr<::midimultitool::ui::Segmented> m_keySevenths{};
        controls::TextBlock m_keyNotes{ nullptr };
        controls::Grid m_keyChords{ nullptr };
        std::vector<::midiapp::ChordSymbol> m_keyChordList{};

        // ---- Chord chart ----
        controls::ComboBox m_chartRoot{ nullptr };
        controls::ComboBox m_chartTuning{ nullptr };
        controls::StackPanel m_chartFamilies{ nullptr };
        bool m_chartStale{ true };

        // ---- compact view ----
        void SetCompact(_In_ bool compact) noexcept;
        void ShowCompactButtonState() noexcept;
        bool m_compact{ false };

        // ---- Guitar and strings ----
        controls::ComboBox m_stringTuning{ nullptr };
        controls::NumberBox m_stringCapo{ nullptr };
        std::shared_ptr<::midimultitool::ui::FretboardView> m_fretboard{};
        controls::TextBlock m_fretboardNames{ nullptr };
        controls::TextBlock m_fretboardNotes{ nullptr };
        controls::TextBlock m_fretboardShape{ nullptr };
        controls::TextBlock m_fretboardTab{ nullptr };
        std::shared_ptr<::midimultitool::ui::MessagePanel> m_fretboardMessages{};
        controls::TextBox m_shapeChord{ nullptr };
        controls::VariableSizedWrapGrid m_shapeList{ nullptr };
        controls::TextBlock m_shapeProblem{ nullptr };
        controls::TextBox m_tabInput{ nullptr };
        controls::TextBlock m_tabResult{ nullptr };
        std::shared_ptr<::midimultitool::ui::MessagePanel> m_tabMessages{};
        controls::ComboBox m_capoShapes{ nullptr };
        controls::TextBlock m_capoResult{ nullptr };
        controls::NumberBox m_scaleLength{ nullptr };
        std::array<controls::TextBlock, 12> m_fretDistances{};

        // ---- Circle of fifths ----
        std::shared_ptr<::midiapp::ChordWheel> m_fifths{};
        ::midiapp::MusicKey m_fifthsKey{ 0, ::midiapp::ScaleKind::Major };
        controls::TextBlock m_fifthsName{ nullptr };
        controls::Border m_fifthsStaff{ nullptr };
        controls::TextBlock m_fifthsSignature{ nullptr };
        controls::TextBlock m_fifthsRelative{ nullptr };
        controls::TextBlock m_fifthsNotes{ nullptr };
        controls::TextBlock m_fifthsNeighbors{ nullptr };
        controls::VariableSizedWrapGrid m_fifthsChords{ nullptr };
        std::shared_ptr<::midimultitool::ui::MessagePanel> m_fifthsMessages{};

        // the wheel's Keys and Chords, the help for each, and in Chords mode the legend and the
        // line that says why a chord fits
        std::shared_ptr<::midimultitool::ui::Segmented> m_fifthsMode{};
        controls::TextBlock m_fifthsWheelHelp{ nullptr };
        controls::StackPanel m_fifthsLegend{ nullptr };
        controls::TextBlock m_fifthsExplain{ nullptr };

        // What comes next: the chord picked, and nothing at the start
        std::optional<::midiapp::ChordSymbol> m_fifthsChord{};
        controls::TextBlock m_nextAfter{ nullptr };
        controls::ToggleSwitch m_nextTheoryTerms{ nullptr };
        controls::Button m_nextStartOver{ nullptr };
        controls::StackPanel m_nextLanes{ nullptr };
        controls::TextBlock m_nextExplain{ nullptr };
        // a chord was picked from the keyboard, so the first new card gets the focus
        bool m_nextFocusFirst{ false };

        // Progressions
        std::shared_ptr<::midimultitool::ui::Segmented> m_progressionFilter{};
        controls::TextBlock m_progressionsHelp{ nullptr };
        controls::StackPanel m_progressionList{ nullptr };
        ::midiapp::ProgressionId m_progression{ ::midiapp::ProgressionId::PopOneFiveSixFour };
        controls::Button m_progressionCopy{ nullptr };
        std::shared_ptr<::midimultitool::ui::MessagePanel> m_progressionMessages{};

        // a chord sounding from pointing at it, where it's sounding, and when it stops
        std::vector<uint8_t> m_chordSounding{};
        std::wstring m_chordSoundingEndpoint{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_chordSoundTimer{ nullptr };

        // ---- Translation ----
        controls::TextBox m_trBytes{ nullptr };
        controls::TextBox m_trMidi1{ nullptr };
        controls::ComboBox m_trGroup{ nullptr };
        controls::TextBlock m_trBytesStatus{ nullptr };
        controls::TextBox m_trProtocol1{ nullptr };
        controls::TextBox m_trProtocol2{ nullptr };
        controls::TextBlock m_trProtocolStatus{ nullptr };
        bool m_translating{ false };

        // ---- Timecode and samples ----
        controls::ComboBox m_tcRate{ nullptr };
        std::shared_ptr<::midimultitool::ui::Segmented> m_tcMode{};
        controls::TextBox m_tcA{ nullptr };
        controls::TextBox m_tcB{ nullptr };
        std::array<controls::Primitives::ToggleButton, 4> m_tcOperators{};
        int32_t m_tcOperator{ 0 };
        bool m_tcUpdatingOperators{ false };
        ::midimultitool::ui::BigResult m_tcResult{};
        controls::StackPanel m_tcTape{ nullptr };
        std::optional<int64_t> m_tcAnswer{};
        winrt::hstring m_tcQuestion{};
        winrt::hstring m_tcAnswerText{};

        controls::TextBox m_cvTimecode{ nullptr };
        controls::ComboBox m_cvRate{ nullptr };
        controls::TextBlock m_cvFrames{ nullptr };
        controls::TextBlock m_cvRealTime{ nullptr };
        controls::TextBlock m_cvSamples{ nullptr };
        controls::TextBlock m_cvSamplesLabel{ nullptr };
        controls::TextBlock m_cvBars{ nullptr };
        controls::TextBlock m_cvBarsLabel{ nullptr };
        controls::ComboBox m_cvTargetRate{ nullptr };
        controls::TextBlock m_cvTarget{ nullptr };

        controls::TextBlock m_samplesTitle{ nullptr };
        controls::TextBox m_samples{ nullptr };
        controls::TextBlock m_samplesResult{ nullptr };
        std::array<controls::TextBlock, 2> m_bufferRates{};
        std::array<std::array<controls::TextBlock, 6>, 2> m_bufferCells{};

        // ---- MIDI 2.0 values ----
        controls::TextBox m_m2Note{ nullptr };
        controls::NumberBox m_m2Cents{ nullptr };
        controls::NumberBox m_m2Hertz{ nullptr };
        controls::Grid m_m2Bits{ nullptr };
        controls::TextBlock m_m2Step{ nullptr };
        controls::TextBlock m_m2Pitch79{ nullptr };
        controls::TextBlock m_m2SoundsAs{ nullptr };
        controls::TextBlock m_m2Pitch725{ nullptr };
        controls::TextBlock m_m2Widened{ nullptr };
        controls::TextBox m_m2Read{ nullptr };
        controls::TextBlock m_m2ReadResult{ nullptr };
        bool m_suppressNotePitch{ false };

        controls::NumberBox m_bendRange{ nullptr };
        controls::NumberBox m_bendRangeCents{ nullptr };
        controls::NumberBox m_bendCents{ nullptr };
        controls::TextBlock m_bend32{ nullptr };
        controls::TextBlock m_bend14{ nullptr };
        controls::TextBlock m_bend14In32{ nullptr };
        controls::TextBlock m_bendRpn2{ nullptr };
        controls::TextBlock m_bendRpn1{ nullptr };

        controls::TextBox m_scaleValue{ nullptr };
        controls::ComboBox m_scaleBits{ nullptr };
        controls::ComboBox m_scaleMethod{ nullptr };
        std::array<std::array<controls::TextBlock, 3>, 4> m_scaleCells{};
        std::array<controls::Border, 4> m_scaleHighlights{};

        controls::TextBox m_jrTicks{ nullptr };
        controls::TextBlock m_jrResult{ nullptr };
        controls::NumberBox m_dctpq{ nullptr };
        controls::NumberBox m_dcTicks{ nullptr };
        controls::TextBlock m_dcResult{ nullptr };
        controls::TextBlock m_dcResultLabel{ nullptr };

        controls::TextBox m_umpWords{ nullptr };
        controls::TextBlock m_umpName{ nullptr };
        controls::TextBlock m_umpDetail{ nullptr };
        controls::Grid m_umpBits{ nullptr };
        controls::TextBlock m_umpMidi1{ nullptr };
        controls::TextBox m_mfrId{ nullptr };
        controls::TextBlock m_mfrResult{ nullptr };

        // ---- Windows timestamps ----
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_liveTimer{ nullptr };
        controls::TextBlock m_liveNow{ nullptr };
        controls::TextBlock m_liveFrequency{ nullptr };
        controls::TextBlock m_liveSinceStart{ nullptr };
        controls::TextBlock m_liveTimerPeriod{ nullptr };
        controls::Primitives::ToggleButton m_liveFreeze{ nullptr };

        controls::TextBox m_timestamp{ nullptr };
        controls::NumberBox m_ticksPerSecond{ nullptr };
        controls::TextBlock m_tsSeconds{ nullptr };
        controls::TextBlock m_tsMilliseconds{ nullptr };
        controls::TextBlock m_tsMicroseconds{ nullptr };
        controls::TextBlock m_tsSinceStart{ nullptr };
        controls::TextBlock m_tsClock{ nullptr };

        controls::TextBox m_betweenFrom{ nullptr };
        controls::TextBox m_betweenTo{ nullptr };
        ::midimultitool::ui::BigResult m_betweenResult{};
        controls::NumberBox m_betweenAdd{ nullptr };
        controls::TextBlock m_betweenAdded{ nullptr };

        controls::ComboBox m_otherKind{ nullptr };
        controls::TextBox m_otherInput{ nullptr };
        controls::TextBlock m_otherLocal{ nullptr };
        controls::TextBlock m_otherIso{ nullptr };
        controls::TextBlock m_otherFileTime{ nullptr };
        controls::TextBlock m_otherFileTimeHex{ nullptr };
        controls::TextBlock m_otherDotNet{ nullptr };
        controls::TextBlock m_otherUnixSeconds{ nullptr };
        controls::TextBlock m_otherUnixMilliseconds{ nullptr };
        controls::TextBlock m_otherTimestamp{ nullptr };
        controls::TextBlock m_otherWinRt{ nullptr };
        controls::TextBlock m_otherSinceStart{ nullptr };
        controls::NumberBox m_lengthTicks{ nullptr };
        controls::ComboBox m_lengthUnit{ nullptr };
        controls::TextBlock m_lengthResult{ nullptr };
        void UpdateLength() noexcept;

        // ---- History ----
        controls::TextBox m_historySearch{ nullptr };
        controls::StackPanel m_historyList{ nullptr };
        controls::TextBlock m_historyEmpty{ nullptr };
        controls::StackPanel m_historyTools{ nullptr };
        std::shared_ptr<::midimultitool::ui::CardColumns> m_historyColumns{};
        void SaveHistoryAsText() noexcept;
    };
}

namespace winrt::midimultitool::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
