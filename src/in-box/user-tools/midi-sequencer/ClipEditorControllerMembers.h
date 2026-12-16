// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

// Included inside ClipEditorController; these methods and fields belong to one editor view.

        void OnEditorHeaderSizeChanged(_In_ foundation::IInspectable const& sender, _In_ xaml::SizeChangedEventArgs const& args);

        void OnEditorLengthClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorDrawClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorSelectClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorEraseClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorPreviewClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // The pattern editor's Select, Draw and Erase (MainWindowPatternTools.cpp).
        void OnPatternSelectClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnPatternDrawClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnPatternEraseClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void UsePatternTool(_In_ seq::PatternTool tool) noexcept;

        bool OnPatternToolKey(_In_ winrt::Windows::System::VirtualKey key) noexcept;

        void OnEditorGhostClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorFollowKeyClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorAsPlayedClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorScaleHighlightClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorScaleSnapClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // Gives the piano roll the song's key and chords where the clip is first placed, for
        // Scale highlight and Scale snap, and sets their buttons (MainWindowChordFollow.cpp).
        void UpdateRollScale(_In_ seq::Clip const& clip) noexcept;

        // Shows Follow key for a notes clip or a melodic pattern, on when it follows, and off
        // when the song has no key yet (MainWindowChordFollow.cpp).
        void UpdateFollowKeyToggle(_In_ seq::Clip const& clip) noexcept;

        void OnEditorAutomationClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorQuantizeClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnNoteToolsMenuOpening(_In_ foundation::IInspectable const& sender, _In_ foundation::IInspectable const& args);

        void OnNoteEditMenuOpening(_In_ foundation::IInspectable const& sender, _In_ foundation::IInspectable const& args);

        void OnNoteCleanUpClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnNoteOverlapClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnNoteStrumToggleClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorKeyboardClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnEditorCloseClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnPatternStepsChanged(_In_ controls::NumberBox const& sender, _In_ controls::NumberBoxValueChangedEventArgs const& args);

        void OnPatternStepSizeChanged(_In_ foundation::IInspectable const& sender, _In_ controls::SelectionChangedEventArgs const& args);

        void OnPatternSwingChanged(_In_ controls::NumberBox const& sender, _In_ controls::NumberBoxValueChangedEventArgs const& args);

        void OnPatternKeepLengthClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnPatternVaryClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnPatternMakeNotesClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnPatternHearClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnPatternTemplatesOpening(_In_ foundation::IInspectable const& sender, _In_ foundation::IInspectable const& args);

        void OnGeneratorBarsChanged(_In_ controls::NumberBox const& sender, _In_ controls::NumberBoxValueChangedEventArgs const& args);

        void OnGeneratorStepSizeChanged(_In_ foundation::IInspectable const& sender, _In_ controls::SelectionChangedEventArgs const& args);

        // The header's step sizes; an arpeggiator's list starts with the chip speeds.
        void FillGeneratorStepSizes(_In_ bool arpeggiator) noexcept;

        bool m_stepChoicesForArp{ false };

        void OnGeneratorSameClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnGeneratorChangesClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnGeneratorFreezeClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // Intensity and Variation (MainWindowIntensity.cpp, design section 75).
        void OnGeneratorVariationClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnGeneratorSeedKeyDown(_In_ foundation::IInspectable const& sender, _In_ input::KeyRoutedEventArgs const& args);

        void OnGeneratorSeedCommitted(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // The piano roll's note tools (MainWindowNoteTools.cpp), named here for its helpers.
        enum class NoteTool : uint8_t
        {
            Quantize,
            Humanize,
            Groove,
            TimeFeel,
            Ratchet,
            Legato,
            FixedLength,
            PercentLength,
            CleanUp,
            TransposeInKey,
            FitToChords,
            Mirror,
            Velocity,
            ReleaseVelocity,
            Chance,
            SelectVelocity,
            Strum,
            Glide,
            Vibrato,
            Trill,
        };

        enum class NoteMenu : uint8_t
        {
            Select,
            Timing,
            Length,
            Pitch,
            Velocity,
        };

        void SaveClipEditorView(_In_ bool afterReconcile = false);

        void RestoreClipEditorView();

        std::function<void(std::function<void(ClipEditorController&)>)> DeferClipEditorAction();

        std::function<bool()> CheckClipEditorDialog(_In_ bool checkNotes, _In_ std::shared_ptr<seq::ClipEditorInteraction> interaction = nullptr);

        std::function<void(std::function<void(seq::PatternSettings&)>)> DeferredPatternChange(_In_ std::wstring name);

        void RefreshEditor() noexcept;

        void UpdateEditorHeader() noexcept;

        void UpdateNoteInspector() noexcept;

        void OnEditorPressed(_In_ input::PointerRoutedEventArgs const& args);

        void OnEditorMoved(_In_ input::PointerRoutedEventArgs const& args);

        // The resize arrows over the end of a note, which a drag makes longer or shorter.
        void ShowEditorSizing(_In_ bool sizing) noexcept;

        void OnEditorReleased(_In_ input::PointerRoutedEventArgs const& args);

        void OnEditorWheel(_In_ input::PointerRoutedEventArgs const& args);

        void OnEditorKeyDown(_In_ input::KeyRoutedEventArgs const& args);

        void InvalidateEditor() noexcept;

        seq::Track const* EditorTrack() const noexcept;

        // Scrolling and zooming the piano roll, and the pattern editor's scroll bars
        // (MainWindowRollView.cpp).
        void SetUpRollView();
        // The roll view's own handlers on the editor's canvas: its scroll bars and pinch zoom.
        void WireRollViewCanvas(_In_ canvasXaml::CanvasControl const& editorCanvas);
        // The editor's canvas, with all its handlers; made again when it stops drawing.
        canvasXaml::CanvasControl MakeEditorCanvas();

        void OpenRollView() noexcept;

        void UpdateRollViewBars() noexcept;

        void FollowRollPlayhead(_In_ int64_t playhead) noexcept;

        bool OnRollViewWheel(_In_ input::PointerRoutedEventArgs const& args);

        bool OnRollViewKeyDown(_In_ winrt::Windows::System::VirtualKey key, _In_ bool control, _In_ bool shift);

        void ZoomRoll(_In_ double factor) noexcept;

        void ZoomRollRows(_In_ double factor) noexcept;

        void FitRoll() noexcept;

        primitives::ScrollBar m_editorAcrossBar{ nullptr };

        primitives::ScrollBar m_editorDownBar{ nullptr };

        controls::Slider m_rollZoomSlider{ nullptr };

        bool m_updatingRollBars{ false };

        bool m_rollBarsQueued{ false };

        // A notes clip's own automation, in lanes under the piano roll (MainWindowClipLanes.cpp).
        void DrawNotesEditor(_In_ canvas::CanvasDrawingSession const& ds, _In_ float width, _In_ float height);

        // The piano roll's ghost notes (MainWindowGhostNotes.cpp): worked out again only when the
        // sequence, the clip or where it's placed changes.
        void UpdateGhostNotes() noexcept;

        std::wstring m_ghostKey{};

        // Where the notes of a clip that follows the song's key really play (MainWindowAsPlayed.cpp):
        // worked out again only when the sequence, the clip, its placement or the pass shown
        // changes, never on every frame.
        void UpdatePlayedNotes() noexcept;

        void UpdatePlayedHover(_In_ foundation::Point point) noexcept;

        // "F♯3 at bar 9" for a selected note that plays as another note, for the inspector.
        // Nothing when it plays as written.
        std::optional<std::wstring> PlaysAsText(_In_ seq::Note const& note) noexcept;

        std::wstring m_playedKey{};

        std::vector<seq::PianoRoll::PlayedNote> m_playedNotes{};
        controls::TextBlock m_patternPlayedText{ nullptr };
        void UpdatePatternPlayedText();

        int64_t m_playedPassStart{ 0 };

        bool m_playedSeveral{ false };

        std::optional<seq::PianoRoll::PlayedNote> m_playedHover{};

        // While playing, the pass of the clip under the playhead and what it's heard with: the
        // live transpose, the chord from the keyboard, Fill, a launched clip's pass and the pass a
        // frozen generator played (MainWindowLivePreview.cpp, HeardRecord.h). Read from playback's
        // heard record once a frame, without waiting on playback. Nothing while stopped.
        void UpdateHeardPass() noexcept;

        // What the editor's clip is heard with on this pass, or null to show it as it plays with
        // nothing live.
        seq::LivePlayContext const* HeardContext(_In_ seq::Clip const& clip, _In_ uint64_t pass) const noexcept;

        // While playing, a generator that listens or plays the keys held makes its notes from
        // what's played in, which its drawings can't know. They say Input unavailable.
        bool GeneratorInputUnavailable(_In_ seq::Clip const& clip) const;

        seq::HeardWatch m_heardWatch{};
        std::wstring m_heardTrack{};
        std::optional<seq::HeardPass> m_heard{};
        std::optional<uint64_t> m_heardFrozen{};
        bool m_heardFrozenMore{ false };

        // Goes up each time what's heard changes, so the previews are worked out again only then.
        uint64_t m_heardStamp{ 0 };

        // The placement the editor shows: the selected one when it's the clip open, or else the
        // clip's first on its track. Nothing for a clip that's only in the launcher.
        std::optional<seq::Placement> EditorPlacement() const noexcept;

        float NotesEditorRollHeight() const noexcept;

        bool OnClipLanesPressed(_In_ input::PointerRoutedEventArgs const& args, _In_ foundation::Point position, _In_ bool right, _In_ bool control, _In_ bool doubleClick);

        bool OnClipLanesMoved(_In_ foundation::Point position);

        bool OnClipLanesReleased(_In_ foundation::Point position);

        bool DeleteSelectedClipLanePoint() noexcept;

        bool OnClipLanesKeyDown(_In_ winrt::Windows::System::VirtualKey key, _In_ bool shift, _In_ bool alt);

        void OnEditorContextRequested(_In_ input::ContextRequestedEventArgs const& args);

        void AnnounceClipLanePoint(_In_ seq::Clip const& clip, _In_ size_t lane, _In_ size_t point);

        // ---- the piano roll's note tools (MainWindowNoteTools.cpp, design section 34) ----
        void UpdateNoteToolbar() noexcept;

        void FillNoteMenu(_In_ NoteMenu menu, _In_ winrt::Windows::Foundation::Collections::IVector<controls::MenuFlyoutItemBase> const& items);

        void ShowNoteToolsContextMenu(_In_ foundation::Point position) noexcept;

        void ShowNoteTool(_In_ NoteTool tool) noexcept;

        seq::NoteToolContext NoteToolContextFor(_In_ seq::Clip const& clip, _Inout_ seq::TempoMap& tempo) const;

        std::vector<seq::Note> NoteToolTargets() const;

        seq::NoteToolResult RunNoteTool(_In_ NoteTool tool, _In_ std::vector<seq::Note> const& notes, _In_ seq::NoteToolContext const& context) const;

        void ApplyNoteToolResult(_In_ std::wstring name, _In_ seq::NoteToolResult result) noexcept;

        void PreviewNoteTool(_In_ NoteTool tool, _In_ controls::TextBlock const& summary) noexcept;

        void SelectNotesWith(_In_ seq::SelectSettings settings) noexcept;

        seq::ExpressionResult RunExpression(_In_ NoteTool tool) const;

        void ApplyExpression(_In_ std::wstring name, _In_ seq::ExpressionResult result) noexcept;

        void MoveSelectionToNewTrack() noexcept;

        // ---- clip editor editing (MainWindowNoteEdits.cpp, #1378) ----
        // Where the playhead is from the open clip's start, or nothing when the clip isn't on the
        // timeline and isn't playing in the launcher.
        std::optional<int64_t> RollPlayheadTick() const noexcept;

        void SelectNotesAroundPlayhead(_In_ bool before) noexcept;

        winrt::fire_and_forget ShowSelectPitchRangeAsync();

        winrt::fire_and_forget ShowChangeNotesAsync();

        winrt::fire_and_forget ShowMoveNotesToTrackAsync();

        void MoveSelectionToTrack(_In_ std::wstring const& trackId) noexcept;

        // ---- detect beat and insert tempo, and tap tempo (MainWindowBeatDetect.cpp, #1379) ----
        winrt::fire_and_forget ShowDetectBeatAsync();

        void ApplyBeatTempo(_In_ seq::BeatTempoSettings const& settings) noexcept;

        // Kept while the app runs, so each dialog opens as it was last used.
        seq::SelectSettings m_selectPitch{ seq::SelectKind::PitchRange, 2, 0, 36.0, 84.0 };

        seq::ChangeNotesSettings m_changeNotes{};

        bool RollHasFocus() const noexcept;

        bool RollTakesPaste() const noexcept;

        int64_t RollPasteTick() const noexcept;

        void AppendNoteClipboardItems(_In_ winrt::Windows::Foundation::Collections::IVector<controls::MenuFlyoutItemBase> const& items, _In_ std::optional<int64_t> clipTick);

        // Each tool's settings, kept while the app runs so a tool opens as it was last used.
        struct NoteToolSettings
        {
            seq::QuantizeSettings Quantize{};
            seq::HumanizeSettings Humanize{};
            std::wstring GrooveClipId{};
            int64_t GrooveGrid{ 240 };
            seq::GrooveSettings Groove{};
            seq::TimeFeelSettings TimeFeel{};
            seq::RatchetSettings Ratchet{};
            seq::TrillSettings Trill{};
            int64_t LegatoGap{ 0 };
            int64_t FixedLength{ 240 };
            double LengthPercent{ 50.0 };
            seq::CleanUpSettings CleanUp{};
            int32_t TransposeSteps{ 1 };
            seq::FitWhich Fit{ seq::FitWhich::All };
            int32_t MirrorAround{ 60 };
            bool MirrorInKey{ true };
            seq::ValueSettings Velocity{};
            seq::ValueSettings Release{ seq::ValueTarget::ReleaseVelocity, seq::ValueMode::Set, 50.0, 50.0 };
            seq::ValueSettings Chance{ seq::ValueTarget::Chance, seq::ValueMode::Set, 75.0, 25.0 };
            seq::SelectSettings SelectVelocity{ seq::SelectKind::VelocityRange };
            seq::StrumSettings Strum{};
            seq::GlideSettings Glide{};
            seq::VibratoSettings Vibrato{};
        };

        NoteToolSettings m_noteTools{};

        // The Strum tool's drag on a chord: right sets how long the strum takes, with its last note
        // under the pointer, and up makes it an up strum. Applied when it's let go.
        struct StrumDrag
        {
            bool Active{ false };
            std::vector<seq::Note> Targets{};
            int64_t ChordStart{ 0 };
            float PressY{ 0 };
            seq::NoteToolResult Result{};
            seq::StrumSettings Settings{};
        };

        StrumDrag m_strumDrag{};

        bool StrumDragPressed(_In_ foundation::Point position) noexcept;

        void StrumDragMoved(_In_ foundation::Point position) noexcept;

        void StrumDragReleased() noexcept;

        void UseRollTool(_In_ seq::RollTool tool) noexcept;

        // ---- pattern clips (MainWindowPattern.cpp) ----
        bool EditorShowsPattern() const noexcept;

        void InitializePatternEditor() noexcept;

        void UpdatePatternToolbar() noexcept;

        void UpdatePatternInspector() noexcept;

        void UpdatePatternFooter() noexcept;

        void EditSelectedStep(_In_ std::wstring const& name, _In_ std::function<void(seq::PatternStep&)> const& edit) noexcept;

        // One step of the open pattern, if it's still the clip named.
        void EditStep(_In_ std::wstring const& clipId, _In_ size_t lane, _In_ uint16_t index, _In_ std::wstring const& name, _In_ std::function<void(seq::PatternStep&)> const& edit) noexcept;

        std::wstring PatternLaneName(_In_ seq::PatternLane const& lane, _In_ seq::PatternMode mode) const;

        void ShowPatternLaneMenu(_In_ size_t lane, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point);

        void AddPatternLane() noexcept;

        void VaryPattern() noexcept;

        void MakeNotesFromPattern() noexcept;

        void OnPatternPressed(_In_ input::PointerRoutedEventArgs const& args);

        void OnPatternMoved(_In_ input::PointerRoutedEventArgs const& args);

        void OnPatternReleased(_In_ input::PointerRoutedEventArgs const& args);

        bool OnPatternKeyDown(_In_ winrt::Windows::System::VirtualKey key, _In_ bool shift) noexcept;

        // ---- starter patterns, and hearing steps as they go on (MainWindowPatternTemplates.cpp) ----
        void UsePatternTemplate(_In_ std::wstring const& id) noexcept;

        void UseNewAcidLine() noexcept;

        void UseMadePattern(
            _In_ std::shared_ptr<seq::PatternSettings const> const& made,
            _In_ std::wstring const& replaceName,
            _In_ std::wstring const& addName,
            _In_ winrt::hstring const& askTitle,
            _In_ winrt::hstring const& askText) noexcept;

        void HearPatternStep(_In_ uint8_t note, _In_ uint16_t velocity) noexcept;

        // ---- generator clips (MainWindowGenerator.cpp) ----
        bool EditorShowsGenerator() const noexcept;

        void InitializeGeneratorEditor() noexcept;

        void UpdateGeneratorToolbar() noexcept;

        // False when the panel couldn't be built, which can leave it empty or partly built. True
        // when it's built, or there's no generator to show. After a try at building it again
        // failed (RecoverGeneratorPanel), it's built as the next try would, so the words that try
        // kept go back in.
        bool UpdateGeneratorPanel() noexcept;

        // Builds the panel from the clip as it is now. The same results as UpdateGeneratorPanel.
        bool BuildGeneratorPanel() noexcept;

        void UpdateGeneratorFooter() noexcept;

        void UpdateGeneratorInspector() noexcept;

        seq::UndoStepHandle EditGenerator(_In_ std::wstring const& name, _In_ std::function<void(seq::GeneratorSettings&)> const& edit) noexcept;

        void SetGeneratorType(_In_ seq::GeneratorType type) noexcept;

        seq::CommandResult CommitGeneratorSeed() noexcept;

        seq::Color ClipColor(_In_ seq::Clip const& clip) const;

        // The layouts of comp 4, and the drawings in them: a Euclidean rhythm's rings and what it
        // plays, and a chance melody's first passes. The rings turn when dragged round.
        void AddEuclidSettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit);

        void AddMelodySettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit);

        canvasXaml::CanvasControl MakeGeneratorCanvas(_In_ std::function<void(canvas::CanvasDrawingSession const&, float, float)> draw);

        // A generator panel's drawing that stops drawing while it's shown builds the panel again,
        // where it was scrolled to, with the words still being typed in its fields. False when the
        // panel couldn't be built, or what it had couldn't be put back. Then what it had is kept in
        // m_generatorRecovery for the next try.
        void WatchGeneratorCanvas(_In_ canvasXaml::CanvasControl const& canvas, _In_z_ wchar_t const* what);
        bool RecoverGeneratorPanel() noexcept;

        // A drawing or picture tile in the panel, or one the panel had before a try at building it
        // again failed.
        bool HoldsGeneratorCanvas(_In_ canvasXaml::CanvasControl const& canvas) const;

        // Drawings out of the panel let go of the pointer and their Win2D resources, as a closed
        // editor's do (Retire).
        void ReleaseGeneratorCanvases(_In_ std::vector<canvasXaml::CanvasControl> const& canvases) noexcept;

        // The editor closes, or shows another clip, another kind of generator or no generator, so a
        // failed try's words and drawings aren't kept.
        void DropGeneratorRecovery() noexcept;

        controls::Slider MakeGeneratorSlider(_In_ winrt::hstring const& name, _In_ double maximum, _In_ double value, _In_ controls::TextBlock const& readout, _In_ std::function<void(double)> commit);

        void FitGeneratorPanel() noexcept;

        void UpdatePassCaption() noexcept;

        void RefreshRingRows() noexcept;

        void OnRingPressed(_In_ input::PointerRoutedEventArgs const& args);

        void OnRingMoved(_In_ input::PointerRoutedEventArgs const& args);

        void OnRingReleased();

        void OnRingWheel(_In_ input::PointerRoutedEventArgs const& args);

        // Design section 28's generators: the pieces their panels share (MainWindowGeneratorKit.cpp),
        // and a panel for each with a drawing to play with (MainWindowLife.cpp, MainWindowLearn.cpp,
        // MainWindowEvolve.cpp and MainWindowStreams.cpp).
        using GeneratorEdit = std::function<void(std::function<void(seq::GeneratorSettings&)>)>;

        void BuildGeneratorTypePicker();

        controls::NumberBox MakeGeneratorNumberBox(_In_ winrt::hstring const& name, _In_ double minimum, _In_ double maximum, _In_ double value, _In_ std::optional<bool> note);

        controls::MenuFlyoutSubItem MakeNewGeneratorMenu(_In_ winrt::hstring const& text, _In_ std::function<void(seq::GeneratorType)> const& create);

        controls::StackPanel AddGeneratorSection(_In_ controls::StackPanel const& panel, _In_ wchar_t const* titleKey);

        controls::StackPanel MakeChipRow(_In_ std::vector<winrt::hstring> const& labels, _In_ size_t selected, _In_ winrt::hstring const& name, _In_ std::function<void(size_t)> const& choose);

        primitives::ToggleButton MakeChip(_In_ winrt::hstring const& label, _In_ bool on, _In_ std::function<void(bool)> const& toggled);

        void AppendSeparateChip(_In_ controls::StackPanel const& row, _In_ primitives::ToggleButton const& chip);

        void AddKeyAndRange(_In_ controls::StackPanel const& panel, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit, _In_ bool rules);

        // Following the Key and chords row (MainWindowChordFollow.cpp). A generator's key picker
        // with Song key first, then the 12 roots; the scale picker beside it is off while it
        // follows the song.
        void FillGeneratorKeyPickers(
            _In_ controls::ComboBox const& key,
            _In_ controls::ComboBox const& scale,
            _In_ seq::Clip const& clip,
            _In_ GeneratorEdit const& edit);

        void AddKeyRules(_In_ controls::StackPanel const& panel, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        // How loud it plays: the ways it can set each note's velocity, and the range they play in
        // over the pass's notes (MainWindowVelocity.cpp).
        void AddVelocity(_In_ controls::StackPanel const& panel, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        void SetGeneratorVelocity(_In_ uint16_t low, _In_ uint16_t high) noexcept;

        // Listening to another clip or a track (MainWindowListen.cpp, design section 29): the list
        // of sources with Learn and Keep listening, learning from one, and the settings a pass
        // shown in the editor plays with, after what it heard. Life and Evolve carry what they
        // heard before every pass instead; the hearing they're drawn with uses the clip, so it's
        // used while the clip is.
        void AddListenSource(_In_ controls::StackPanel const& panel, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        void LearnFromSource(_In_ seq::ListenKind kind, _In_ std::wstring const& id) noexcept;

        seq::GeneratorSettings ShownPassSettings(_In_ seq::Clip const& clip, _In_ uint64_t pass) const;

        seq::PassHearing ShownPassHearing(_In_ seq::Clip const& clip, _In_ uint64_t pass) const;

        int64_t ListenPassStart(_In_ seq::Clip const& clip, _In_ uint64_t pass) const noexcept;

        controls::Border FrameGeneratorDrawing(_In_ xaml::FrameworkElement const& drawing);

        controls::Button MakeGeneratorNotesButton(_In_ std::wstring const& clipId);

        controls::Grid MakeGeneratorLayout(_In_ xaml::FrameworkElement const& drawing, _In_ controls::StackPanel const& settings, _In_ controls::StackPanel const& side);

        double GeneratorDrawingWidth(_In_ double least, _In_ double most) const noexcept;

        void EditGeneratorInPlace(_In_ std::function<void(seq::GeneratorSettings&)> const& change) noexcept;

        // The panel built again once the pointer event under way is over, if the clip is still
        // open: built inside it, what replaces the control under the pointer loses the next press.
        void QueueGeneratorPanelUpdate() noexcept;

        uint64_t ShownGeneratorPass(_In_ seq::Clip const& clip) const noexcept;
        uint64_t GeneratorTimelinePass(_In_ seq::Clip const& clip) const noexcept;
        uint64_t GeneratorDrawingVariation(_In_ seq::Clip const& clip, _In_ uint64_t pass) const;

        // The pass heard while playing is drawn with what it's heard with. like, when set, draws
        // it with that instead, so the pass before the heard one compares like for like.
        std::vector<seq::Note> const& GeneratorPassNotes(_In_ seq::Clip const& clip, _In_ uint64_t pass, _In_ uint64_t variation,
            _In_opt_ seq::LivePlayContext const* like = nullptr);
        canvasXaml::CanvasControl MakeGeneratorPassRoll(_In_ seq::Clip const& clip, _In_ controls::TextBlock const& caption,
            _In_ std::optional<uint64_t> row = std::nullopt, _In_ controls::TextBlock const& changes = nullptr);

        int64_t PlayingGeneratorStep(_In_ seq::Clip const& clip) const noexcept;

        void PickGeneratorPass(_In_ uint64_t pass) noexcept;
        void SetPickedGeneratorPass(_In_ uint64_t pass);

        void AddLifeSettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        void AddLearnSettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        void AddWordsSettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        void AddEvolveSettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        void AddInfinitySettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        void AddLSystemSettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        void AddRingingSettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        // The arpeggiator (MainWindowArpeggiator.cpp): its settings, Make notes, and the keys
        // played on the sources of tracks it plays from.
        void AddArpeggiatorSettings(_In_ controls::StackPanel const& body, _In_ seq::GeneratorSettings const& generator, _In_ std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit);

        // ---- Strum (MainWindowStrum.cpp) ----
        // The curve a strum's notes follow: dragging it sideways changes how long a strum takes,
        // in milliseconds or ticks, and keeps its shape. changed comes during the drag, committed
        // once at the end.
        struct StrumCurveState
        {
            seq::StrumShape Shape{ seq::StrumShape::SpeedingUp };
            double Bend{ 0.5 };
            double Spread{ 35.0 };
            double MostSpread{ 150.0 };
            bool Ticks{ false };
            size_t Strings{ 6 };
            bool Dragging{ false };
        };

        canvasXaml::CanvasControl MakeStrumCurve(_In_ std::shared_ptr<StrumCurveState> const& state, _In_ std::function<void(double)> const& changed, _In_ std::function<void(double)> const& committed);

        void AddStrumSettings(_In_ controls::StackPanel const& body, _In_ seq::GeneratorSettings const& generator, _In_ std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit);

        // The Strum panel's cards (comp 10): Voiced for with its neck (MainWindowStrumNeck.cpp),
        // the pattern lane (MainWindowStrumLane.cpp), and the strum curve with what lands on the
        // beat (MainWindowStrumCurve.cpp). An edit builds the panel again, so the panel keeps the
        // step with the focus, the stroke being painted, and whether the pattern shows as text.
        struct StrumPanelState
        {
            size_t LaneStep{ 0 };
            wchar_t Paint{ 0 };
            bool PatternAsText{ false };

            // Which drawing has the keyboard focus, so it draws its own outline.
            bool LaneFocused{ false };
            bool NeckFocused{ false };
            bool CurveFocused{ false };
        };

        controls::Border MakeStrumVoicedCard(_In_ seq::GeneratorSettings const& generator, _In_ GeneratorEdit const& edit);

        controls::Border MakeStrumPatternCard(_In_ seq::GeneratorSettings const& generator, _In_ GeneratorEdit const& edit);

        controls::Border MakeStrumCurveCard(_In_ seq::GeneratorSettings const& generator, _In_ GeneratorEdit const& edit);

        // A row of choices joined in one strip, a radio group: Tab reaches the chosen one and the
        // arrows move. focusKey brings the focus back after the panel is built again.
        xaml::FrameworkElement MakeSegmented(_In_ winrt::hstring const& name, _In_ std::vector<winrt::hstring> const& labels, _In_ size_t selected, _In_ std::wstring const& focusKey, _In_ std::function<void(size_t)> const& choose);

        // The lane of steps the Strum's pattern and Block chords' hits share (MainWindowStrokeLane.cpp,
        // comps 10 and 12). Each commit is one edit. A lane that isn't Editable shows what a rhythm
        // plays: only its levels and its Sounds row change.
        struct StrokeLaneSpec
        {
            bool Hits{ false };
            std::wstring Pattern{};
            int64_t StepTicks{ seq::TicksPerQuarterNote / 2 };
            uint16_t High{ 52000 };
            uint16_t Low{ 30000 };
            bool Ring{ true };              // strings ring, or hits hold to the next
            uint16_t NoteLength{ 50 };
            double UnitSteps{ 1.0 };        // hits: the steps a 100 percent note lasts; 0 for the gap to the next hit
            bool Editable{ true };
            StrumPanelState ClipEditorController::* Panel{ nullptr };
            std::wstring FocusKey{};
            std::function<void(std::wstring const&)> CommitPattern{};
            std::function<void(bool, uint16_t)> CommitLevel{};     // true for the louder level
            std::function<void(uint16_t)> CommitLength{};
        };

        canvasXaml::CanvasControl MakeStrokeLane(_In_ StrokeLaneSpec const& spec);

        xaml::FrameworkElement MakeLanePaint(_In_ bool hits, _In_ StrumPanelState ClipEditorController::* panel, _In_ bool enabled);

        // A radio group of picture tiles in rows (MainWindowGeneratorPictures.cpp, comp 12): Tab
        // reaches the chosen one, Left and Right move, Up and Down move a row.
        struct PictureTile
        {
            winrt::hstring Name{};
            winrt::hstring Help{};
            std::function<void(canvas::CanvasDrawingSession const&, ::midisequencer::Palette const&, float, float, bool)> Draw{};
        };

        xaml::FrameworkElement MakePictureTiles(
            _In_ winrt::hstring const& name,
            _In_ std::vector<PictureTile> const& tiles,
            _In_ size_t columns,
            _In_ size_t selected,
            _In_ foundation::Size picture,
            _In_ std::wstring const& focusKey,
            _In_ std::function<void(size_t)> const& choose);

        // ---- Block chords (MainWindowBlockChords.cpp, the Plays card in MainWindowBlockChordsPlays.cpp, comp 12) ----
        void AddBlockChordsSettings(_In_ controls::StackPanel const& body, _In_ seq::Clip const& clip, _In_ std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit);

        controls::Border MakeBlockPlaysCard(_In_ seq::Clip const& clip, _In_ GeneratorEdit const& edit);

        // One pass where the clip first plays, ticks from the pass's start. Without Humanize,
        // for the hits the lane shows.
        std::vector<seq::Note> BlockPassNotes(_In_ seq::Clip const& clip, _In_ bool humanize) const;

        // Whether a Block chords or Strum clip has a chord to play where it first plays.
        bool ChordsToPlay(_In_ seq::Clip const& clip) const;

        enum class ArpNotesKind : uint8_t
        {
            Held,
            Chord,
            Track,
            Example,
        };

        struct ArpNotesNow
        {
            ArpNotesKind Kind{ ArpNotesKind::Example };
            std::vector<seq::HeldNote> Notes{};

            // Where the chord's order starts, in steps from the shown pass's start, as playback counts it.
            int64_t OrderStep{ 0 };
        };

        ArpNotesNow ArpeggiatorNotesNow(_In_ seq::Clip const& clip) const;

        controls::Border MakeArpOctavesCard(_In_ seq::GeneratorSettings const& generator, _In_ GeneratorEdit const& edit);

        controls::Border MakeArpPreviewCard(_In_ seq::GeneratorSettings const& generator, _In_ GeneratorEdit const& edit);

        controls::Border MakeArpOrderCard(_In_ seq::GeneratorSettings const& generator, _In_ GeneratorEdit const& edit);

        std::vector<uint8_t> ArpeggiatorPlaysNow(_In_ seq::Clip const& clip, _In_ bool transposed) const;

        // Each frame: the texts that say what the preview plays from follow the keys and the playhead.
        void RefreshArpeggiatorPanel() noexcept;

        struct ArpPanelState
        {
            ArpNotesNow Shown{};
            uint64_t ShownPass{ 0 };
            winrt::weak_ref<controls::TextBlock> Title{};
            winrt::weak_ref<controls::TextBlock> Detail{};
            winrt::weak_ref<xaml::UIElement> Preview{};
        };

        ArpPanelState m_arpPanel{};

        // ---- the parts generator panels share (MainWindowGeneratorParts.cpp, comp 11 parts A and C) ----
        // A card with a title, and "when" at its right, such as why it's shown.
        controls::Border MakeGeneratorCard(_In_ winrt::hstring const& title, _In_ xaml::UIElement const& content, _In_ winrt::hstring const& when = {});

        // The four areas every generator panel has: Source and What it plays on the left (340
        // wide), The rhythm in the middle (820), How it plays and Output on the right. Below
        // about 1500 pixels the right column goes under the rhythm. Any area can be left out.
        struct GeneratorAreas
        {
            xaml::FrameworkElement Source{ nullptr };
            xaml::FrameworkElement WhatItPlays{ nullptr };
            xaml::FrameworkElement Rhythm{ nullptr };
            xaml::FrameworkElement HowItPlays{ nullptr };
            xaml::FrameworkElement Output{ nullptr };
        };

        controls::Grid MakeGeneratorAreas(_In_ GeneratorAreas const& areas);

        // "Chords from" or "Notes from": the three sources as tiles, then the chosen one's detail.
        struct GeneratorSourceText
        {
            wchar_t const* Title{ L"StrumChordsFrom" };
            wchar_t const* ChordsHelp{ nullptr };
            wchar_t const* ChordsNone{ nullptr };
            wchar_t const* TrackHelp{ nullptr };
            wchar_t const* HeldHelp{ nullptr };
        };

        controls::Border MakeSourceCard(_In_ seq::GeneratorSettings const& generator, _In_ GeneratorSourceText const& text, _In_ GeneratorEdit const& edit);

        // Transpose on a keyboard. playing gives the notes it plays now, transposed as saved; the
        // card lights them, and dragging them moves the transpose by semitones.
        // octaveBounce, when given, adds the Octave bounce check box (Block chords and the Arpeggiator).
        controls::Border MakeTransposeCard(_In_ int8_t transpose, _In_ std::function<std::vector<uint8_t>()> const& playing, _In_ GeneratorEdit const& edit,
            _In_ std::optional<bool> octaveBounce = std::nullopt);

        // The chord a Strum or Block chords plays at the playhead, or its first, as it sounds.
        std::vector<uint8_t> PlayingChordNotes(_In_ std::wstring const& clipId) const;

        // ---- the note field (MainWindowNoteField.cpp, comp 11 part B) ----
        xaml::FrameworkElement MakeNoteField(_In_ NoteFieldSpec const& spec);

        bool EditorPlaysDrums() const noexcept;

        void PreviewNote(_In_ uint8_t note) noexcept;

        // A control a rebuilt panel gives the focus back to, by name, for a short while.
        void AskToRefocus(_In_ std::wstring const& key) noexcept;

        void RefocusIfAsked(_In_ controls::Control const& control, _In_ std::wstring const& key) noexcept;

        // ---- Humanize on patterns and generators (MainWindowHumanize.cpp, design section 38) ----
        void AddHumanizeButtons() noexcept;

        void UpdateHumanizeButtons() noexcept;

        void EditHumanize(_In_ std::wstring const& clipId, _In_ std::function<void(seq::HumanizeAmount&)> const& change) noexcept;

        controls::Button m_patternHumanizeButton{ nullptr };

        controls::Button m_generatorHumanizeButton{ nullptr };

        // ---- drum pattern timing (MainWindowPatternTiming.cpp, design section 39) ----
        void AddPatternTimingButton() noexcept;

        void UpdatePatternTimingButton() noexcept;

        void SetPatternTimingStrings(_Inout_ seq::PatternStrings& strings);

        void ShowLaneTimingFlyout(_In_ size_t lane, _In_ foundation::Point point, _In_ bool events = false) noexcept;

        void EditLaneTiming(_In_ std::wstring const& clipId, _In_ std::wstring const& laneId, _In_ bool events, _In_ std::function<void(seq::PatternSettings&, size_t)> const& change) noexcept;

        void AddStepTimingSettings(
            _In_ seq::PatternStep const& step,
            _In_ std::function<void(xaml::UIElement const&, double)> const& section,
            _In_ std::function<void(std::wstring, std::function<void(seq::PatternStep&)>)> const& stepEdit);

        bool BeginPatternNudge(_In_ input::PointerRoutedEventArgs const& args, _In_ foundation::Point position) noexcept;

        bool OnPatternTimingKey(_In_ winrt::Windows::System::VirtualKey key, _In_ bool shift) noexcept;

        controls::Button m_patternTimingButton{ nullptr };

        // ---- drum pattern dynamics, fills and lane tools (MainWindowPatternDynamics.cpp, design section 40) ----
        void AddPatternDynamicsButtons() noexcept;

        void UpdatePatternDynamicsButtons() noexcept;

        void SetPatternDynamicsStrings(_Inout_ seq::PatternStrings& strings);

        void AddStepDynamicsSettings(
            _In_ seq::PatternStep const& step,
            _In_ std::function<void(xaml::UIElement const&, double)> const& section,
            _In_ std::function<void(std::wstring, std::function<void(seq::PatternStep&)>)> const& stepEdit);

        // ---- step locks (MainWindowPatternLocks.cpp) ----
        void AddStepLockSettings(
            _In_ seq::PatternSettings const& pattern,
            _In_ seq::PatternStep const& step,
            _In_ std::function<void(xaml::UIElement const&, double)> const& section,
            _In_ std::function<void(std::wstring, std::function<void(seq::PatternStep&)>)> const& stepEdit);

        void AddLaneEditingItems(_In_ controls::MenuFlyout const& menu, _In_ size_t lane);

        void EditPatternLane(_In_ std::wstring const& laneId, _In_ std::wstring const& name, _In_ std::function<bool(seq::PatternSettings&, size_t)> const& change) noexcept;

        bool OnPatternLevelClick(_In_ seq::PatternHit const& hit) noexcept;

        bool OnPatternDynamicsKey(_In_ winrt::Windows::System::VirtualKey key, _In_ bool shift) noexcept;

        controls::Button m_patternDynamicsButton{ nullptr };

        primitives::ToggleButton m_patternVelocityToggle{ nullptr };

        // ---- typed event lanes in a pattern (MainWindowPatternEvents.cpp, BL01) ----
        void SetPatternEventStrings(_Inout_ seq::PatternStrings& strings);

        std::wstring EventLaneName(_In_ seq::PatternEventLane const& lane) const;

        void AddPatternEventLane() noexcept;

        void ToggleEventLaneMute(_In_ size_t lane) noexcept;

        void ShowEventLaneMenu(_In_ size_t lane, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point);

        void EditEventLane(_In_ std::wstring const& laneId, _In_ std::wstring const& name, _In_ std::function<bool(seq::PatternSettings&, size_t)> const& change) noexcept;

        void EditEventStep(_In_ std::wstring const& clipId, _In_ std::wstring const& laneId, _In_ uint16_t index, _In_ std::wstring const& name, _In_ std::function<void(seq::PatternEventStep&)> const& change) noexcept;

        void CopyEventLaneSteps(_In_ size_t lane) noexcept;

        void PasteEventLaneSteps(_In_ size_t lane, _In_ bool asNewLane) noexcept;

        // Arrows, Space, Delete, Escape, the menu key and copy and paste, while an event step is selected.
        bool OnPatternEventKey(_In_ winrt::Windows::System::VirtualKey key, _In_ bool shift) noexcept;

        // The inspector for the selected event step (MainWindowPattern.cpp).
        void UpdatePatternEventInspector(_In_ seq::PatternSettings const& pattern) noexcept;

        // ---- melodic pattern slide styles (MainWindowPatternSlide.cpp, design section 52) ----
        void AddPatternSlideButton() noexcept;

        void UpdatePatternSlideButton() noexcept;

        controls::Button m_patternSlideButton{ nullptr };

        void MakeNotesFromArpeggiator() noexcept;

        // ---- the Preview tool and hearing notes as they're picked (MainWindowPreview.cpp, #1377) ----
        void StartEditorPreview(_In_ foundation::Point position) noexcept;

        void MoveEditorPreview(_In_ foundation::Point position) noexcept;

        void StopEditorPreview() noexcept;

        void HearHeldNote() noexcept;

        void AddHearNotesToggle(_In_ controls::StackPanel const& strip, _In_ xaml::Style const& toggleStyle);

        // The same for the clip editor's header: hides the words "Each pass", then on Freeze and
        // Variation when the header is too narrow, so the left side (Each step last) isn't cut off.
        // The controls keep their names and tooltips.
        void FitEditorHeader() noexcept;

        void UpdateVariationButton() noexcept;

        // Freeze, from the generator's header or the remote control.
        void UpdateFreezeButton() noexcept;

        // The generator editor's drawings, redrawn as the clip plays, and where the clip is.
        canvasXaml::CanvasControl m_ringCanvas{ nullptr };

        controls::TextBlock m_passCaption{ nullptr };

        controls::TextBlock m_generatorFooter{ nullptr };

        std::vector<canvasXaml::CanvasControl> m_generatorCanvases{};

        // The picture tiles (MakePictureTiles). They're watched like the drawings above, but kept
        // apart, since they don't change as the clip plays.
        std::vector<canvasXaml::CanvasControl> m_generatorTiles{};

        // The panel's text fields (BindGeneratorTextField), each with the text it last committed,
        // so words that couldn't be committed yet survive the panel being built again.
        struct GeneratorField
        {
            winrt::weak_ref<controls::TextBox> Box{};
            std::shared_ptr<winrt::hstring> Kept{};
        };

        std::vector<GeneratorField> m_generatorFields{};

        // What a panel being built again had (RecoverGeneratorPanel): where it was scrolled to, the
        // words not yet committed, which sections were open, its old drawings, and the clip and kind
        // of generator they belong to. Kept while tries fail, so the next one puts back the same
        // things.
        struct GeneratorDraft
        {
            size_t Index{};
            winrt::hstring Text{};
            int32_t Start{};
            int32_t Length{};
        };

        struct GeneratorRecovery
        {
            std::wstring Clip{};
            seq::GeneratorType Type{};
            double Across{};
            double Down{};
            size_t FieldCount{};
            std::vector<GeneratorDraft> Drafts{};
            std::vector<bool> Opened{};
            std::vector<canvasXaml::CanvasControl> Old{};
        };

        std::optional<GeneratorRecovery> m_generatorRecovery{};

        std::vector<controls::Grid> m_ringRows{};

        int64_t m_editorPlayhead{ -1 };

        uint64_t m_editorPass{ 0 };

        size_t m_selectedRing{ SIZE_MAX };

        // A Euclidean rhythm's roll, and its title, which go beside the rings table when there's
        // room and under it when there isn't.
        xaml::FrameworkElement m_ringsRollTitle{ nullptr };

        xaml::FrameworkElement m_ringsRoll{ nullptr };

        // A ring being turned: the rings as they'd be, kept as one edit when it's let go.
        struct RingDrag
        {
            bool Active{ false };
            bool Moved{ false };
            size_t Ring{ SIZE_MAX };
            double StartTurn{ 0 };
            uint8_t StartRotate{ 0 };
            std::vector<seq::EuclidRing> Rings{};
        };

        RingDrag m_ringDrag{};

        // Design section 28's panels. An edit the panel already shows doesn't build it again, so a
        // box keeps its caret while it's typed in.
        bool m_keepGeneratorPanel{ false };

        // The pass a generator's drawing shows while it isn't playing, picked by the person.
        std::optional<seq::GeneratorPassPick> m_pickedPass{};

        std::wstring m_pickedPassClip{};
        struct DrawnGeneratorPass
        {
            std::wstring ClipId;
            seq::PlacementId Placement{};
            seq::DocumentId Document{};
            uint64_t Version{}, Pass{}, Variation{};
            std::optional<seq::LivePlayContext> Heard{};
            std::vector<seq::Note> Notes;
        };
        std::deque<DrawnGeneratorPass> m_drawnPasses;

        std::vector<controls::RadioButton> m_generatorTypeChoices{};

        // The open panel's own sizing, run when the editor changes size.
        std::function<void()> m_fitGenerator{};

        // The room a generator's drawing has beside its settings and the key and range, or
        // beside its settings alone. MakeGeneratorLayout's fit works it out before the panel's own.
        double m_generatorRoomBeside{ 0 };

        double m_generatorRoomAlone{ 0 };

        // Cells being drawn on a Life board: on or off, kept as one edit when it's let go.
        struct LifePaint
        {
            bool Active{ false };
            bool On{ true };
            std::vector<seq::LifeCell> Cells{};
        };

        LifePaint m_lifePaint{};

        // An end of the key and range being dragged along its keyboard, or the whole range.
        struct RangeDrag
        {
            bool Active{ false };
            int32_t Grip{ 0 };              // 0 the lowest note, 1 the highest, 2 both
            int32_t From{ 0 };              // the key it was picked up on
            uint8_t StartLow{ 0 };
            uint8_t StartHigh{ 0 };
            uint8_t Low{ 0 };
            uint8_t High{ 0 };
        };

        RangeDrag m_rangeDrag{};

        // The last wheel notch the range keyboard took, so the same notch can't move it twice.
        uint64_t m_lastRangeWheel{ 0 };

        uint64_t m_lastRingWheel{ 0 };

        bool m_generatorPanelQueued{ false };

        // An edge of a generator's velocity range being dragged, or the whole band.
        struct VelocityDrag
        {
            bool Active{ false };
            int32_t Grip{ 0 };              // 0 the lowest, 1 the highest, 2 both
            uint16_t From{ 0 };             // the velocity it was picked up at
            uint16_t StartLow{ 0 };
            uint16_t StartHigh{ 0 };
            uint16_t Low{ 0 };
            uint16_t High{ 0 };
        };

        VelocityDrag m_velocityDrag{};

        uint64_t m_lastVelocityWheel{ 0 };

        // The velocity range's boxes. A change to the range is shown in place rather than by
        // building the panel again, so these are set to match, and their own change is ignored.
        controls::NumberBox m_velocityLowBox{ nullptr };

        controls::NumberBox m_velocityHighBox{ nullptr };

        bool m_settingVelocityBoxes{ false };

        // The list of clips and tracks to listen to, which gets the focus back after a pick
        // builds the panel again.
        controls::ComboBox m_listenSources{ nullptr };

        // Words typed into a generator, kept a moment after the last key: the text, and the clip it
        // was typed for. Anything that edits the generator, opens another clip or closes the
        // editor commits it first, so nothing typed is lost or lands in another clip. A words box
        // built again takes over from the one it replaces instead, so building the panel never
        // edits the clip in the middle of being built.
        xaml::DispatcherTimer m_generatorTextTimer{ nullptr };

        std::shared_ptr<std::wstring> m_generatorTextPending{};

        std::wstring m_generatorTextClip{};

        void FlushGeneratorText() noexcept;

        std::shared_ptr<std::wstring> WordsStillTyped(_In_ std::wstring const& clipId) const noexcept;

        void TrackTypedWords(_In_ xaml::DispatcherTimer const& timer, _In_ std::shared_ptr<std::wstring> pending, _In_ std::wstring const& clipId, _In_ bool waiting) noexcept;

        // The clip the header's Bars box had the focus for.
        std::wstring m_generatorBarsClip{};

        themeengine::SteadyCanvas m_steadyEditor{};

        themeengine::PlateLayer m_editorPlates{};

        seq::PianoRoll m_roll{};

        seq::ClipLaneStrip m_clipLanes{};

        bool m_clipLaneGesture{ false };

        seq::PatternEditor m_pattern{};

        bool m_updatingPatternUi{ false };

        bool m_patternGesture{ false };

        // The arrow keys picked the pattern's selected step, so Space turns it on or off
        // (MainWindowKeyRouting.cpp). A click on the pattern clears it.
        bool m_patternStepByKeys{ false };

        // The key a melodic template is put in, 0 (C) to 11 (B), until the window closes.
        uint8_t m_templateKey{ 0 };

        // Counts New acid line clicks, so each makes a different line.
        uint32_t m_acidLineCount{ 0 };

        std::optional<uint8_t> m_auditioning{};

        std::chrono::steady_clock::time_point m_lastEditorPressTime{};

        foundation::Point m_lastEditorPressPoint{};

        bool m_editorGesture{ false };

        bool m_editorSizing{ false };

        bool m_editorHand{ false };

        // The Preview tool (MainWindowPreview.cpp, #1377): the notes sounding under the pointer in
        // the clip editor, and on the track view's ruler with Ctrl held. Every one is stopped.
        seq::PreviewVoices m_editorPreview{};

        bool m_editorPreviewing{ false };

        // The pitch last heard while dragging a note, with Play notes when selecting or moving them.
        std::optional<uint8_t> m_heardNote{};

        canvasXaml::CanvasControl m_editorCanvas{ nullptr };

        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_previewTimer{ nullptr };

        int32_t m_previewNote{ -1 };

        std::wstring m_refocusKey{};

        std::chrono::steady_clock::time_point m_refocusAsked{};

        StrumPanelState m_strumPanel{};

        StrumPanelState m_blockPanel{};
