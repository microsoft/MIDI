// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Deliberately free of pch.h and XAML, like the rest of the document layer.

#include "LayoutSerializer.h"
#include "JsonText.h"
#include "Fretboard.h"
#include "MackieControl.h"
#include "PadGrid.h"
#include "ThemeStore.h"
#include "RemoteControlFile.h"

#include <algorithm>

namespace glass
{
    namespace
    {
        namespace mjson = winrt::Windows::Data::Json;

        constexpr wchar_t CommentText[] =
            L"Windows MIDI Glass layout. Written by the Windows MIDI Glass app. The MIDI service does not read this file.";

        constexpr wchar_t KeyComment[] = L"_comment";
        constexpr wchar_t KeyFileVersion[] = L"fileVersion";
        constexpr wchar_t KeyName[] = L"name";
        constexpr wchar_t KeyDescription[] = L"description";
        constexpr wchar_t KeyCreated[] = L"created";
        constexpr wchar_t KeyModified[] = L"modified";
        constexpr wchar_t KeyPageWidth[] = L"pageWidth";
        constexpr wchar_t KeyPageHeight[] = L"pageHeight";
        constexpr wchar_t KeyCanvasWidth[] = L"canvasWidth";
        constexpr wchar_t KeyCanvasHeight[] = L"canvasHeight";
        constexpr wchar_t KeyTheme[] = L"theme";
        constexpr wchar_t KeyThemeColors[] = L"themeColors";
        constexpr wchar_t KeyBackgroundImage[] = L"backgroundImage";
        constexpr wchar_t KeyBackgroundFit[] = L"backgroundFit";
        constexpr wchar_t KeyBackgroundOpacity[] = L"backgroundOpacity";
        constexpr wchar_t KeyScaleMode[] = L"scaleMode";
        constexpr wchar_t KeyCustomScalePercent[] = L"customScalePercent";
        constexpr wchar_t KeyCornerButton[] = L"fullScreenButtonCorner";
        constexpr wchar_t KeySuppressStartup[] = L"suppressAllStartupValues";
        constexpr wchar_t KeyVirtualDevice[] = L"publishesVirtualDevice";
        constexpr wchar_t KeyToolbarWindow[] = L"toolbarWindow";
        constexpr wchar_t KeyAlwaysOnTop[] = L"alwaysOnTop";
        constexpr wchar_t KeySeeThrough[] = L"seeThrough";
        constexpr wchar_t KeyFavorite[] = L"isFavorite";
        constexpr wchar_t KeyTempo[] = L"tempo";
        constexpr wchar_t KeyDevices[] = L"devices";
        constexpr wchar_t KeyPages[] = L"pages";
        constexpr wchar_t KeySequences[] = L"sequences";
        constexpr wchar_t KeyRemoteControl[] = L"remoteControl";
        constexpr wchar_t KeyOpenSequence[] = L"openSequence";
        constexpr wchar_t KeyStartsDisabled[] = L"startsDisabled";
        constexpr wchar_t KeyStartsHidden[] = L"startsHidden";

        constexpr wchar_t KeyId[] = L"id";
        constexpr wchar_t KeyHueSlot[] = L"hueSlot";
        constexpr wchar_t KeySharedBand[] = L"sharedBand";
        constexpr wchar_t KeyControls[] = L"controls";
        constexpr wchar_t KeyControlGroups[] = L"controlGroups";

        constexpr wchar_t KeyKind[] = L"kind";
        constexpr wchar_t KeyLabel[] = L"label";
        constexpr wchar_t KeyX[] = L"x";
        constexpr wchar_t KeyY[] = L"y";
        constexpr wchar_t KeyWidth[] = L"width";
        constexpr wchar_t KeyHeight[] = L"height";
        constexpr wchar_t KeyLiteralColor[] = L"literalColor";
        constexpr wchar_t KeyAspectLocked[] = L"aspectLocked";
        constexpr wchar_t KeyLocked[] = L"locked";
        constexpr wchar_t KeyControlGroup[] = L"controlGroup";
        constexpr wchar_t KeyStyle[] = L"style";
        constexpr wchar_t KeyLabelPlaced[] = L"labelPlaced";
        constexpr wchar_t KeyLabelStyle[] = L"labelStyle";
        constexpr wchar_t KeyFontFamily[] = L"fontFamily";
        constexpr wchar_t KeyFontSize[] = L"fontSize";
        constexpr wchar_t KeyFontWeight[] = L"fontWeight";
        constexpr wchar_t KeyItalic[] = L"italic";
        constexpr wchar_t KeyUnderline[] = L"underline";
        constexpr wchar_t KeyColor[] = L"color";
        constexpr wchar_t KeyWrap[] = L"wrap";
        constexpr wchar_t KeyWidthPercent[] = L"widthPercent";
        constexpr wchar_t KeyBoxX[] = L"boxX";
        constexpr wchar_t KeyBoxY[] = L"boxY";
        constexpr wchar_t KeyBoxWidth[] = L"boxWidth";
        constexpr wchar_t KeyBoxHeight[] = L"boxHeight";
        constexpr wchar_t KeyShowValue[] = L"showValue";
        constexpr wchar_t KeyKeyboardOrder[] = L"keyboardOrder";
        constexpr wchar_t KeyPickup[] = L"pickup";
        constexpr wchar_t KeyDrag[] = L"drag";
        constexpr wchar_t KeyVelocityFromTouch[] = L"velocityFromTouch";
        constexpr wchar_t KeyTicks[] = L"ticks";
        constexpr wchar_t KeyShow[] = L"show";
        constexpr wchar_t KeyCount[] = L"count";
        constexpr wchar_t KeyShowDetentValues[] = L"showDetentValues";
        constexpr wchar_t KeyPicture[] = L"picture";
        constexpr wchar_t KeyFile[] = L"file";
        constexpr wchar_t KeyFit[] = L"fit";
        constexpr wchar_t KeyOpacity[] = L"opacity";
        constexpr wchar_t KeyLoops[] = L"loops";
        constexpr wchar_t KeyZoom[] = L"zoom";
        constexpr wchar_t KeyCenterX[] = L"centerX";
        constexpr wchar_t KeyCenterY[] = L"centerY";
        constexpr wchar_t KeyTint[] = L"tint";
        constexpr wchar_t KeyTintStrength[] = L"tintStrength";
        constexpr wchar_t KeyStartSeconds[] = L"startSeconds";
        constexpr wchar_t KeyEndSeconds[] = L"endSeconds";
        constexpr wchar_t KeyAutoPlays[] = L"autoPlays";
        constexpr wchar_t KeyClickToPlay[] = L"clickToPlay";
        constexpr wchar_t KeyShowsScrubber[] = L"showsScrubber";
        constexpr wchar_t KeyKeyboard[] = L"keyboard";
        constexpr wchar_t KeyKeyCount[] = L"keyCount";
        constexpr wchar_t KeyLowestNote[] = L"lowestNote";
        constexpr wchar_t KeyWhiteKeyColor[] = L"whiteKeyColor";
        constexpr wchar_t KeyBlackKeyColor[] = L"blackKeyColor";
        constexpr wchar_t KeyPressedKeyColor[] = L"pressedKeyColor";
        constexpr wchar_t KeyShowNoteNames[] = L"showNoteNames";
        constexpr wchar_t KeyVelocityFromKeyPosition[] = L"velocityFromKeyPosition";
        constexpr wchar_t KeyClock[] = L"clock";
        constexpr wchar_t KeyLfo[] = L"lfo";
        constexpr wchar_t KeyWave[] = L"wave";
        constexpr wchar_t KeyBeatsPerCycle[] = L"beatsPerCycle";
        constexpr wchar_t KeyLowest[] = L"lowest";
        constexpr wchar_t KeyHighest[] = L"highest";
        constexpr wchar_t KeyUpdateMilliseconds[] = L"updateMilliseconds";
        constexpr wchar_t KeyLatching[] = L"latching";
        constexpr wchar_t KeyReturnsToRestWhenStopped[] = L"returnsToRestWhenStopped";
        constexpr wchar_t KeyTurntable[] = L"turntable";
        constexpr wchar_t KeyDegreesForFullRange[] = L"degreesForFullRange";
        constexpr wchar_t KeyShowsGrip[] = L"showsGrip";
        constexpr wchar_t KeyLine[] = L"line";
        constexpr wchar_t KeySwitch[] = L"switch";
        constexpr wchar_t KeyPositions[] = L"positions";
        constexpr wchar_t KeyPicks[] = L"picks";
        constexpr wchar_t KeyScales[] = L"scales";
        constexpr wchar_t KeyPosition[] = L"position";

        // A Steps control's sequence. Not "steps": a sequence of actions already uses that name
        // for its list, and one word meaning two things in one file is how files get misread.
        constexpr wchar_t KeySequencer[] = L"sequencer";
        constexpr wchar_t KeyPattern[] = L"pattern";
        constexpr wchar_t KeyOn[] = L"on";
        constexpr wchar_t KeyNote[] = L"note";
        constexpr wchar_t KeyVelocity[] = L"velocity";
        constexpr wchar_t KeyStepsPerBeat[] = L"stepsPerBeat";
        constexpr wchar_t KeyGate[] = L"gate";
        constexpr wchar_t KeySwing[] = L"swing";
        constexpr wchar_t KeyDirection[] = L"direction";
        constexpr wchar_t KeyThickness[] = L"thickness";
        constexpr wchar_t KeyEnds[] = L"ends";
        constexpr wchar_t KeyPads[] = L"pads";
        constexpr wchar_t KeyPadCount[] = L"padCount";
        constexpr wchar_t KeyPadSize[] = L"padSize";
        constexpr wchar_t KeyStartNote[] = L"startNote";
        constexpr wchar_t KeyRightInterval[] = L"rightInterval";
        constexpr wchar_t KeyRowInterval[] = L"rowInterval";
        constexpr wchar_t KeyMusicalKey[] = L"key";
        constexpr wchar_t KeyScale[] = L"scale";
        constexpr wchar_t KeyNoteNames[] = L"noteNames";
        constexpr wchar_t KeyNoteNameSize[] = L"noteNameSize";
        constexpr wchar_t KeyRootColor[] = L"rootColor";
        constexpr wchar_t KeyInKeyColor[] = L"inKeyColor";
        constexpr wchar_t KeyOutOfKeyColor[] = L"outOfKeyColor";
        constexpr wchar_t KeyPressedColor[] = L"pressedColor";
        constexpr wchar_t KeyGlide[] = L"glide";
        constexpr wchar_t KeyBendRange[] = L"bendRange";
        constexpr wchar_t KeyPadNotes[] = L"notes";
        constexpr wchar_t KeyRightSteps[] = L"rightSteps";
        constexpr wchar_t KeyRowSteps[] = L"rowSteps";
        constexpr wchar_t KeyArrangement[] = L"arrangement";
        constexpr wchar_t KeyRows[] = L"rows";
        constexpr wchar_t KeyPadsPerRow[] = L"padsPerRow";
        constexpr wchar_t KeyHighlightHeld[] = L"highlightHeld";
        constexpr wchar_t KeyFretboard[] = L"fretboard";
        constexpr wchar_t KeyTuning[] = L"tuning";
        constexpr wchar_t KeyStrings[] = L"strings";
        constexpr wchar_t KeyStartFret[] = L"startFret";
        constexpr wchar_t KeyFrets[] = L"frets";
        constexpr wchar_t KeyFirstFret[] = L"firstFret";
        constexpr wchar_t KeyLastFret[] = L"lastFret";
        constexpr wchar_t KeyCapo[] = L"capo";
        constexpr wchar_t KeyStrumSide[] = L"strumSide";
        constexpr wchar_t KeyPlayMode[] = L"playMode";
        constexpr wchar_t KeySustain[] = L"sustain";
        constexpr wchar_t KeyOutOfKeyFrets[] = L"outOfKeyFrets";
        constexpr wchar_t KeySlide[] = L"slide";
        constexpr wchar_t KeyHammerOns[] = L"hammerOns";
        constexpr wchar_t KeyOutput[] = L"output";
        constexpr wchar_t KeyTargets[] = L"targets";
        constexpr wchar_t KeyReadout[] = L"readout";
        constexpr wchar_t KeySource[] = L"source";
        constexpr wchar_t KeyTempoControl[] = L"tempoControl";
        constexpr wchar_t KeyLowestBeatsPerMinute[] = L"lowestBeatsPerMinute";
        constexpr wchar_t KeyHighestBeatsPerMinute[] = L"highestBeatsPerMinute";
        constexpr wchar_t KeyStartsRunning[] = L"startsRunning";
        constexpr wchar_t KeySendsTransport[] = L"sendsTransport";
        constexpr wchar_t KeyMatchesChannel[] = L"matchesChannel";
        constexpr wchar_t KeyHoldMilliseconds[] = L"holdMilliseconds";
        constexpr wchar_t KeyAxis[] = L"axis";
        constexpr wchar_t KeyDefaultValue[] = L"defaultValue";
        constexpr wchar_t KeyDefaultValueY[] = L"defaultValueY";
        constexpr wchar_t KeyReturnsToDefault[] = L"returnsToDefault";
        constexpr wchar_t KeyLightsFromCenter[] = L"lightsFromCenter";
        constexpr wchar_t KeySendsValueOnStart[] = L"sendsValueOnStart";
        constexpr wchar_t KeySendInterval[] = L"sendIntervalMilliseconds";
        constexpr wchar_t KeyMessages[] = L"messages";
        constexpr wchar_t KeyFeedback[] = L"feedback";

        constexpr wchar_t KeyTrigger[] = L"trigger";
        constexpr wchar_t KeyDevice[] = L"device";
        constexpr wchar_t KeyGroup[] = L"group";
        constexpr wchar_t KeyChannel[] = L"channel";
        constexpr wchar_t KeyNumber[] = L"number";
        constexpr wchar_t KeyController[] = L"controller";
        constexpr wchar_t KeyAttributeType[] = L"attributeType";
        constexpr wchar_t KeyAttributeData[] = L"attributeData";
        constexpr wchar_t KeyOnValue[] = L"onValue";
        constexpr wchar_t KeyOffValue[] = L"offValue";
        constexpr wchar_t KeyMinimum[] = L"minimum";
        constexpr wchar_t KeyMaximum[] = L"maximum";
        constexpr wchar_t KeyValue[] = L"value";
        constexpr wchar_t KeyDetents[] = L"detents";
        constexpr wchar_t KeyMode[] = L"mode";
        constexpr wchar_t KeyStep[] = L"step";
        constexpr wchar_t KeyStops[] = L"stops";
        constexpr wchar_t KeySystemExclusive[] = L"systemExclusive";
        constexpr wchar_t KeyMidi1Protocol[] = L"midi1Protocol";
        constexpr wchar_t KeyScaling[] = L"scaling";
        constexpr wchar_t KeyWords[] = L"words";
        constexpr wchar_t KeySequence[] = L"sequence";
        constexpr wchar_t KeyTargetPage[] = L"targetPage";
        constexpr wchar_t KeyFunction[] = L"function";

        constexpr wchar_t KeyEnabled[] = L"enabled";
        constexpr wchar_t KeyMatch[] = L"match";
        constexpr wchar_t KeyMatchMode[] = L"matchMode";
        constexpr wchar_t KeyProtocol[] = L"protocol";

        constexpr wchar_t KeySteps[] = L"steps";
        constexpr wchar_t KeyMessage[] = L"message";
        constexpr wchar_t KeyWaitMilliseconds[] = L"waitMilliseconds";
        constexpr wchar_t KeyDurationMilliseconds[] = L"durationMilliseconds";
        constexpr wchar_t KeyRepeatCount[] = L"repeatCount";
        constexpr wchar_t KeyTargetControl[] = L"targetControl";
        constexpr wchar_t KeyTargetValue[] = L"targetValue";
        constexpr wchar_t KeyBeatsPerMinute[] = L"beatsPerMinute";

        // Older builds wrote these and never acted on them. Dropped on read, not kept as unknown.
        constexpr wchar_t RetiredPreferredDisplay[] = L"preferredDisplayId";
        constexpr wchar_t RetiredSendsBeatClock[] = L"sendsBeatClock";
        constexpr wchar_t RetiredTargetLayer[] = L"targetLayer";

        // A row or a step of this kind did nothing. Read as any other kind, it would send.
        constexpr std::wstring_view RetiredHoldLayer{ L"holdLayer" };

        // Enums travel as names rather than numbers. A number in a file is unreadable, and it
        // silently means something different the day somebody inserts a value in the middle.
        template <typename TEnum>
        struct EnumName
        {
            TEnum Value{};
            std::wstring_view Name{};
        };

        constexpr EnumName<ControlKind> ControlKindNames[]
        {
            { ControlKind::Knob, L"knob" },
            { ControlKind::Fader, L"fader" },
            { ControlKind::Pad, L"pad" },
            { ControlKind::Button, L"button" },
            { ControlKind::Toggle, L"toggle" },
            { ControlKind::XYPad, L"xyPad" },
            { ControlKind::Meter, L"meter" },
            { ControlKind::Lamp, L"lamp" },
            { ControlKind::Readout, L"readout" },
            { ControlKind::Label, L"label" },
            { ControlKind::Image, L"image" },
            { ControlKind::PageTab, L"pageTab" },
            { ControlKind::Panel, L"panel" },
            { ControlKind::Joystick, L"joystick" },
            { ControlKind::Ribbon, L"ribbon" },
            { ControlKind::PianoKeyboard, L"pianoKeyboard" },
            { ControlKind::BeatClock, L"beatClock" },
            { ControlKind::TimeDisplay, L"timeDisplay" },
            { ControlKind::Lfo, L"lfo" },
            { ControlKind::Turntable, L"turntable" },
            { ControlKind::Wheel, L"wheel" },
            { ControlKind::Switch, L"switch" },
            { ControlKind::Steps, L"steps" },
            { ControlKind::Line, L"line" },
            { ControlKind::NotePads, L"notePads" },
            { ControlKind::HexPads, L"hexPads" },
            { ControlKind::Fretboard, L"fretboard" },

            // Read only. An encoder was a knob under another name, so the writer, which takes
            // the first name a kind has, writes it back as a knob.
            { ControlKind::Knob, L"encoder" },
        };

        constexpr EnumName<MusicalScale> ScaleNames[]
        {
            { MusicalScale::Major, L"major" },
            { MusicalScale::Minor, L"minor" },
            { MusicalScale::HarmonicMinor, L"harmonicMinor" },
            { MusicalScale::MelodicMinor, L"melodicMinor" },
            { MusicalScale::Dorian, L"dorian" },
            { MusicalScale::Phrygian, L"phrygian" },
            { MusicalScale::Lydian, L"lydian" },
            { MusicalScale::Mixolydian, L"mixolydian" },
            { MusicalScale::Locrian, L"locrian" },
            { MusicalScale::MajorPentatonic, L"majorPentatonic" },
            { MusicalScale::MinorPentatonic, L"minorPentatonic" },
            { MusicalScale::Blues, L"blues" },
            { MusicalScale::WholeTone, L"wholeTone" },
        };

        // A key's root travels as a name for the same reason an enum does: a number in a file
        // is unreadable. Sharps throughout, because this is an identity and not something shown.
        constexpr EnumName<int32_t> KeyRootNames[]
        {
            { NoKey, L"none" },
            { 0, L"c" },
            { 1, L"cSharp" },
            { 2, L"d" },
            { 3, L"dSharp" },
            { 4, L"e" },
            { 5, L"f" },
            { 6, L"fSharp" },
            { 7, L"g" },
            { 8, L"gSharp" },
            { 9, L"a" },
            { 10, L"aSharp" },
            { 11, L"b" },
        };

        constexpr EnumName<PadNoteNames> NoteNamesNames[]
        {
            { PadNoteNames::Hidden, L"hidden" },
            { PadNoteNames::Center, L"center" },
            { PadNoteNames::Top, L"top" },
            { PadNoteNames::Bottom, L"bottom" },
            { PadNoteNames::TopLeft, L"topLeft" },
            { PadNoteNames::TopRight, L"topRight" },
            { PadNoteNames::BottomLeft, L"bottomLeft" },
            { PadNoteNames::BottomRight, L"bottomRight" },
        };

        constexpr EnumName<PadGlide> GlideNames[]
        {
            { PadGlide::Off, L"off" },
            { PadGlide::Portamento, L"portamento" },
            { PadGlide::PerNoteBend, L"perNoteBend" },
        };

        constexpr EnumName<PadNotes> PadNotesNames[]
        {
            { PadNotes::Chromatic, L"chromatic" },
            { PadNotes::InKey, L"inKey" },
        };

        constexpr EnumName<SwitchPicks> SwitchPicksNames[]
        {
            { SwitchPicks::Nothing, L"nothing" },
            { SwitchPicks::RootNote, L"rootNote" },
            { SwitchPicks::Scale, L"scale" },
            { SwitchPicks::InKeyOnly, L"inKeyOnly" },
            { SwitchPicks::RowOffset, L"rowOffset" },
            { SwitchPicks::Octave, L"octave" },
            { SwitchPicks::Tuning, L"tuning" },
        };

        constexpr EnumName<PadArrangement> PadArrangementNames[]
        {
            { PadArrangement::Flow, L"flow" },
            { PadArrangement::Rows, L"rows" },
            { PadArrangement::Columns, L"columns" },
        };

        constexpr EnumName<PadGridFunction> PadGridFunctionNames[]
        {
            { PadGridFunction::OctaveUp, L"octaveUp" },
            { PadGridFunction::OctaveDown, L"octaveDown" },
            { PadGridFunction::RowUp, L"rowUp" },
            { PadGridFunction::RowDown, L"rowDown" },
            { PadGridFunction::ShiftLeft, L"shiftLeft" },
            { PadGridFunction::ShiftRight, L"shiftRight" },
            { PadGridFunction::SemitoneUp, L"semitoneUp" },
            { PadGridFunction::SemitoneDown, L"semitoneDown" },
            { PadGridFunction::InKeyOnlyOn, L"inKeyOnlyOn" },
            { PadGridFunction::InKeyOnlyOff, L"inKeyOnlyOff" },
            { PadGridFunction::InKeyOnlyToggle, L"inKeyOnlyToggle" },
            { PadGridFunction::NextRoot, L"nextRoot" },
            { PadGridFunction::PreviousRoot, L"previousRoot" },
            { PadGridFunction::NextScale, L"nextScale" },
            { PadGridFunction::PreviousScale, L"previousScale" },
            { PadGridFunction::NextRowOffset, L"nextRowOffset" },
            { PadGridFunction::Reset, L"reset" },
            { PadGridFunction::CapoUp, L"capoUp" },
            { PadGridFunction::CapoDown, L"capoDown" },
            { PadGridFunction::UpTheNeck, L"upTheNeck" },
            { PadGridFunction::DownTheNeck, L"downTheNeck" },
            { PadGridFunction::MuteStrings, L"muteStrings" },
        };

        constexpr EnumName<ReadoutSource> ReadoutSourceNames[]
        {
            { ReadoutSource::Value, L"value" },
            { ReadoutSource::PadKey, L"padKey" },
            { ReadoutSource::Octave, L"octave" },
            { ReadoutSource::RowOffset, L"rowOffset" },
            { ReadoutSource::PadSummary, L"padSummary" },
            { ReadoutSource::Capo, L"capo" },
            { ReadoutSource::Tuning, L"tuning" },
        };

        constexpr EnumName<FretTuning> FretTuningNames[]
        {
            { FretTuning::Standard, L"standard" },
            { FretTuning::DropD, L"dropD" },
            { FretTuning::HalfStepDown, L"halfStepDown" },
            { FretTuning::WholeStepDown, L"wholeStepDown" },
            { FretTuning::Dadgad, L"dadgad" },
            { FretTuning::OpenG, L"openG" },
            { FretTuning::OpenD, L"openD" },
            { FretTuning::OpenE, L"openE" },
            { FretTuning::SevenString, L"sevenString" },
            { FretTuning::Bass, L"bass" },
            { FretTuning::FiveStringBass, L"fiveStringBass" },
            { FretTuning::Ukulele, L"ukulele" },
            { FretTuning::BaritoneUkulele, L"baritoneUkulele" },
            { FretTuning::Mandolin, L"mandolin" },
            { FretTuning::Banjo, L"banjo" },
            { FretTuning::Custom, L"custom" },
        };

        constexpr EnumName<StrumSide> StrumSideNames[]
        {
            { StrumSide::Right, L"right" },
            { StrumSide::Left, L"left" },
            { StrumSide::None, L"none" },
        };

        constexpr EnumName<FretPlayMode> FretPlayModeNames[]
        {
            { FretPlayMode::Tap, L"tap" },
            { FretPlayMode::Strum, L"strum" },
        };

        constexpr EnumName<FretSustain> FretSustainNames[]
        {
            { FretSustain::UntilReplayed, L"untilReplayed" },
            { FretSustain::WhileHeld, L"whileHeld" },
        };

        constexpr EnumName<OutOfKeyFrets> OutOfKeyFretsNames[]
        {
            { OutOfKeyFrets::Play, L"play" },
            { OutOfKeyFrets::Dim, L"dim" },
            { OutOfKeyFrets::Mute, L"mute" },
        };

        constexpr EnumName<FretSlide> FretSlideNames[]
        {
            { FretSlide::Stepped, L"stepped" },
            { FretSlide::Smooth, L"smooth" },
            { FretSlide::Off, L"off" },
        };

        constexpr EnumName<FretOutput> FretOutputNames[]
        {
            { FretOutput::ChannelPerString, L"channelPerString" },
            { FretOutput::PerNoteBend, L"perNoteBend" },
            { FretOutput::Mpe, L"mpe" },
        };

        constexpr EnumName<LineEnds> LineEndsNames[]
        {
            { LineEnds::UseTheme, L"useTheme" },
            { LineEnds::Square, L"square" },
            { LineEnds::Faded, L"faded" },
        };

        constexpr EnumName<StepDirection> StepDirectionNames[]
        {
            { StepDirection::Forward, L"forward" },
            { StepDirection::Backward, L"backward" },
            { StepDirection::PingPong, L"pingPong" },
            { StepDirection::Random, L"random" },
        };

        constexpr EnumName<LfoWave> LfoWaveNames[]
        {
            { LfoWave::Sine, L"sine" },
            { LfoWave::Triangle, L"triangle" },
            { LfoWave::Square, L"square" },
            { LfoWave::RampUp, L"rampUp" },
            { LfoWave::RampDown, L"rampDown" },
            { LfoWave::WhiteNoise, L"whiteNoise" },
            { LfoWave::PinkNoise, L"pinkNoise" },
            { LfoWave::BrownNoise, L"brownNoise" },
            { LfoWave::BlueNoise, L"blueNoise" },
        };

        constexpr EnumName<ValueAxis> AxisNames[]
        {
            { ValueAxis::X, L"x" },
            { ValueAxis::Y, L"y" },
        };

        constexpr EnumName<DragAxis> DragNames[]
        {
            { DragAxis::Vertical, L"vertical" },
            { DragAxis::Horizontal, L"horizontal" },
            { DragAxis::Circular, L"circular" },
        };

        constexpr EnumName<FeedbackMode> FeedbackModeNames[]
        {
            { FeedbackMode::Message, L"message" },
            { FeedbackMode::AnyActivity, L"anyActivity" },
            { FeedbackMode::Tempo, L"tempo" },
            { FeedbackMode::Notes, L"notes" },
            { FeedbackMode::ControlChanges, L"controlChanges" },
            { FeedbackMode::Transport, L"transport" },
        };

        constexpr EnumName<SequenceRunMode> RunModeNames[]
        {
            { SequenceRunMode::Once, L"once" },
            { SequenceRunMode::WhileHeld, L"whileHeld" },
            { SequenceRunMode::Toggle, L"toggle" },
        };

        constexpr EnumName<MessageTrigger> TriggerNames[]
        {
            { MessageTrigger::TurnsOn, L"turnsOn" },
            { MessageTrigger::TurnsOff, L"turnsOff" },
            { MessageTrigger::Changes, L"changes" },
            { MessageTrigger::Touched, L"touched" },
            { MessageTrigger::Released, L"released" },
        };

        constexpr EnumName<MessageKind> MessageKindNames[]
        {
            { MessageKind::Note, L"note" },
            { MessageKind::ControlChange, L"controlChange" },
            { MessageKind::ProgramChange, L"programChange" },
            { MessageKind::PitchBend, L"pitchBend" },
            { MessageKind::ChannelPressure, L"channelPressure" },
            { MessageKind::PerNoteController, L"perNoteController" },
            { MessageKind::RegisteredController, L"registeredController" },
            { MessageKind::AssignedController, L"assignedController" },
            { MessageKind::SystemExclusive, L"systemExclusive" },
            { MessageKind::RawUmp, L"rawUmp" },
            { MessageKind::Sequence, L"sequence" },
            { MessageKind::GoToPage, L"goToPage" },
            { MessageKind::MackieControl, L"mackieControl" },
            { MessageKind::AssignablePerNoteController, L"assignablePerNoteController" },
            { MessageKind::PadGrid, L"padGrid" },
        };

        constexpr EnumName<DeviceProtocol> DeviceProtocolNames[]
        {
            { DeviceProtocol::Midi2, L"midi2" },
            { DeviceProtocol::Midi1, L"midi1" },
            { DeviceProtocol::MackieControl, L"mackieControl" },
        };

        constexpr EnumName<PickupMode> PickupNames[]
        {
            { PickupMode::Jump, L"jump" },
            { PickupMode::Catch, L"catch" },
            { PickupMode::Relative, L"relative" },
        };

        // "useTheme" is never written: an override that defers to the theme is the absence of
        // an override, and writing it would put three dead keys on every control in the file.
        constexpr EnumName<ControlStyleOverride> StyleNames[]
        {
            { ControlStyleOverride::UseTheme, L"useTheme" },
            { ControlStyleOverride::Plate, L"plate" },
            { ControlStyleOverride::Outline, L"outline" },
            { ControlStyleOverride::Solid, L"solid" },
            { ControlStyleOverride::Bare, L"bare" },
        };

        constexpr EnumName<LabelPlacementOverride> LabelPlacedNames[]
        {
            { LabelPlacementOverride::UseTheme, L"useTheme" },
            { LabelPlacementOverride::Inside, L"inside" },
            { LabelPlacementOverride::Below, L"below" },
            { LabelPlacementOverride::None, L"none" },
            { LabelPlacementOverride::Above, L"above" },
            { LabelPlacementOverride::InsideTop, L"insideTop" },
            { LabelPlacementOverride::InsideCenter, L"insideCenter" },
            { LabelPlacementOverride::InsideBottom, L"insideBottom" },
            { LabelPlacementOverride::VerticalLeft, L"verticalLeft" },
            { LabelPlacementOverride::VerticalRight, L"verticalRight" },
            { LabelPlacementOverride::Custom, L"custom" },
            { LabelPlacementOverride::InsideTopLeft, L"insideTopLeft" },
        };

        constexpr EnumName<ShowValueOverride> ShowValueNames[]
        {
            { ShowValueOverride::UseTheme, L"useTheme" },
            { ShowValueOverride::Always, L"always" },
            { ShowValueOverride::WhileTouched, L"whileTouched" },
            { ShowValueOverride::Never, L"never" },
        };

        constexpr EnumName<ValueScaling> ScalingNames[]
        {
            { ValueScaling::Fraction, L"fraction" },
            { ValueScaling::Absolute, L"absolute" },
        };

        constexpr EnumName<DetentMode> DetentModeNames[]
        {
            { DetentMode::Continuous, L"continuous" },
            { DetentMode::EvenSteps, L"evenSteps" },
            { DetentMode::ExplicitValues, L"explicitValues" },
        };

        constexpr EnumName<ScaleMode> ScaleModeNames[]
        {
            { ScaleMode::ActualSize, L"actualSize" },
            { ScaleMode::FitToScreen, L"fitToScreen" },
            { ScaleMode::Custom, L"custom" },
        };

        constexpr EnumName<BackgroundFit> BackgroundFitNames[]
        {
            { BackgroundFit::Centered, L"centered" },
            { BackgroundFit::Uniform, L"uniform" },
            { BackgroundFit::Stretch, L"stretch" },
            { BackgroundFit::Tiled, L"tiled" },
            { BackgroundFit::Fill, L"fill" },
        };

        constexpr EnumName<ScreenCorner> CornerNames[]
        {
            { ScreenCorner::TopLeft, L"topLeft" },
            { ScreenCorner::TopRight, L"topRight" },
            { ScreenCorner::BottomLeft, L"bottomLeft" },
            { ScreenCorner::BottomRight, L"bottomRight" },
        };

        constexpr EnumName<TempoSourceKind> TempoKindNames[]
        {
            { TempoSourceKind::Internal, L"internal" },
            { TempoSourceKind::FollowIncomingClock, L"followIncomingClock" },
        };

        constexpr EnumName<SequenceStepKind> StepKindNames[]
        {
            { SequenceStepKind::SendMidiMessage, L"sendMessage" },
            { SequenceStepKind::SendSystemExclusive, L"sendSystemExclusive" },
            { SequenceStepKind::Wait, L"wait" },
            { SequenceStepKind::SetControlValue, L"setControlValue" },
            { SequenceStepKind::GoToPage, L"goToPage" },
            { SequenceStepKind::RepeatBlockStart, L"repeatStart" },
            { SequenceStepKind::RepeatBlockEnd, L"repeatEnd" },
        };

        constexpr EnumName<midiapp::EndpointMatchMode> MatchModeNames[]
        {
            { midiapp::EndpointMatchMode::EndpointDeviceId, L"endpointDeviceId" },
            { midiapp::EndpointMatchMode::UsbVendorAndProduct, L"usbVendorAndProduct" },
            { midiapp::EndpointMatchMode::EndpointName, L"endpointName" },
        };

        template <typename TEnum, size_t N>
        std::wstring_view NameOf(_In_ EnumName<TEnum> const (&table)[N], _In_ TEnum value) noexcept
        {
            for (auto const& entry : table)
            {
                if (entry.Value == value)
                {
                    return entry.Name;
                }
            }

            return table[0].Name;
        }

        template <typename TEnum, size_t N>
        TEnum ValueOf(
            _In_ EnumName<TEnum> const (&table)[N],
            _In_ std::wstring_view name,
            _In_ TEnum fallback) noexcept
        {
            for (auto const& entry : table)
            {
                if (entry.Name == name)
                {
                    return entry.Value;
                }
            }

            return fallback;
        }

        // Set while a file is read when it names a kind of control or message this build does
        // not have. A file is read on one thread from start to finish.
        thread_local bool t_readUnknownKind{ false };

        // ValueOf for a kind. A name this build doesn't know means a newer build wrote the file,
        // and what it stands in for would be lost if the layout were written back.
        template <typename TEnum, size_t N>
        TEnum KindOf(
            _In_ EnumName<TEnum> const (&table)[N],
            _In_ std::wstring_view name,
            _In_ TEnum fallback) noexcept
        {
            for (auto const& entry : table)
            {
                if (entry.Name == name)
                {
                    return entry.Value;
                }
            }

            if (!name.empty())
            {
                t_readUnknownKind = true;
            }

            return fallback;
        }

        template <typename TEnum, size_t N>
        bool HasName(_In_ EnumName<TEnum> const (&table)[N], _In_ std::wstring_view name) noexcept
        {
            return std::any_of(std::begin(table), std::end(table),
                [name](EnumName<TEnum> const& entry) { return entry.Name == name; });
        }

        // ---- reading helpers. None of these trust the file. ----

        std::wstring ReadString(_In_ mjson::JsonObject const& object, _In_ std::wstring_view key) noexcept
        {
            try
            {
                winrt::hstring const name{ key };

                if (!object.HasKey(name))
                {
                    return {};
                }

                auto const value = object.Lookup(name);

                if (value == nullptr || value.ValueType() != mjson::JsonValueType::String)
                {
                    return {};
                }

                return midiapp::SanitizeStoredString(std::wstring{ value.GetString() });
            }
            catch (...)
            {
                return {};
            }
        }

        double ReadNumber(
            _In_ mjson::JsonObject const& object,
            _In_ std::wstring_view key,
            _In_ double fallback) noexcept
        {
            try
            {
                winrt::hstring const name{ key };

                if (!object.HasKey(name))
                {
                    return fallback;
                }

                auto const value = object.Lookup(name);

                if (value == nullptr || value.ValueType() != mjson::JsonValueType::Number)
                {
                    return fallback;
                }

                auto const number = value.GetNumber();

                return std::isfinite(number) ? number : fallback;
            }
            catch (...)
            {
                return fallback;
            }
        }

        int32_t ReadInt(
            _In_ mjson::JsonObject const& object,
            _In_ std::wstring_view key,
            _In_ int32_t fallback,
            _In_ int32_t lowest,
            _In_ int32_t highest) noexcept
        {
            auto const number = ReadNumber(object, key, static_cast<double>(fallback));

            if (number < static_cast<double>(lowest) || number > static_cast<double>(highest))
            {
                return fallback;
            }

            return static_cast<int32_t>(number);
        }

        bool ReadBool(
            _In_ mjson::JsonObject const& object,
            _In_ std::wstring_view key,
            _In_ bool fallback) noexcept
        {
            try
            {
                winrt::hstring const name{ key };

                if (!object.HasKey(name))
                {
                    return fallback;
                }

                auto const value = object.Lookup(name);

                if (value == nullptr || value.ValueType() != mjson::JsonValueType::Boolean)
                {
                    return fallback;
                }

                return value.GetBoolean();
            }
            catch (...)
            {
                return fallback;
            }
        }

        mjson::JsonObject ReadObject(_In_ mjson::JsonObject const& object, _In_ std::wstring_view key) noexcept
        {
            try
            {
                winrt::hstring const name{ key };

                if (!object.HasKey(name))
                {
                    return nullptr;
                }

                auto const value = object.Lookup(name);

                if (value == nullptr || value.ValueType() != mjson::JsonValueType::Object)
                {
                    return nullptr;
                }

                return value.GetObject();
            }
            catch (...)
            {
                return nullptr;
            }
        }

        mjson::JsonArray ReadArray(_In_ mjson::JsonObject const& object, _In_ std::wstring_view key) noexcept
        {
            try
            {
                winrt::hstring const name{ key };

                if (!object.HasKey(name))
                {
                    return nullptr;
                }

                auto const value = object.Lookup(name);

                if (value == nullptr || value.ValueType() != mjson::JsonValueType::Array)
                {
                    return nullptr;
                }

                return value.GetArray();
            }
            catch (...)
            {
                return nullptr;
            }
        }

        // One end of a message's range. An absolute end is whatever the device documentation
        // said, up to the widest field anything here has; a fraction is a fraction.
        MessageValue ReadMessageValue(
            _In_ mjson::JsonObject const& object,
            _In_ std::wstring_view key,
            _In_ MessageValue const& fallback) noexcept
        {
            auto const nested = ReadObject(object, key);

            if (nested == nullptr)
            {
                return fallback;
            }

            MessageValue result{};

            result.Scaling = ValueOf(ScalingNames, ReadString(nested, KeyScaling), ValueScaling::Fraction);

            auto const highest = result.Scaling == ValueScaling::Absolute ? 4294967295.0 : 1.0;

            result.Value = std::clamp(ReadNumber(nested, KeyValue, fallback.Value), 0.0, highest);

            return result;
        }

        void WriteMessageValue(
            _Inout_ JsonTextWriter& writer,
            _In_ std::wstring_view key,
            _In_ MessageValue const& value) noexcept
        {
            writer.BeginObject(key);
            writer.Write(KeyValue, value.Value);
            writer.Write(KeyScaling, NameOf(ScalingNames, value.Scaling));
            writer.EndObject();
        }

        MessageDetents ReadDetents(_In_ mjson::JsonObject const& object) noexcept
        {
            MessageDetents detents{};

            auto const nested = ReadObject(object, KeyDetents);

            if (nested == nullptr)
            {
                return detents;
            }

            detents.Mode = ValueOf(DetentModeNames, ReadString(nested, KeyMode), DetentMode::Continuous);
            detents.Scaling = ValueOf(ScalingNames, ReadString(nested, KeyScaling), ValueScaling::Fraction);

            auto const highest = detents.Scaling == ValueScaling::Absolute ? 4294967295.0 : 1.0;

            detents.Step = std::clamp(ReadNumber(nested, KeyStep, 0.0), 0.0, highest);

            if (auto const stops = ReadArray(nested, KeyStops))
            {
                for (uint32_t i = 0; i < stops.Size() && detents.Stops.size() < MaximumDetentStops; ++i)
                {
                    auto const value = stops.GetAt(i);

                    if (value != nullptr && value.ValueType() == mjson::JsonValueType::Number)
                    {
                        auto const number = value.GetNumber();

                        if (std::isfinite(number))
                        {
                            detents.Stops.push_back(std::clamp(number, 0.0, highest));
                        }
                    }
                }
            }

            return detents;
        }

        void WriteDetents(_Inout_ JsonTextWriter& writer, _In_ MessageDetents const& detents) noexcept
        {
            if (detents.Mode == DetentMode::Continuous)
            {
                return;
            }

            writer.BeginObject(KeyDetents);
            writer.Write(KeyMode, NameOf(DetentModeNames, detents.Mode));
            writer.Write(KeyScaling, NameOf(ScalingNames, detents.Scaling));

            if (detents.Mode == DetentMode::EvenSteps)
            {
                writer.Write(KeyStep, detents.Step);
            }
            else
            {
                writer.BeginArray(KeyStops);

                for (auto const stop : detents.Stops)
                {
                    writer.WriteArrayNumber(stop);
                }

                writer.EndArray();
            }

            writer.EndObject();
        }

        // System exclusive travels as hex rather than an array of numbers. A firmware dump is
        // tens of thousands of bytes, and one number per line would make the file unreadable and
        // enormous for no gain.
        std::wstring ToHex(_In_ std::vector<uint8_t> const& bytes) noexcept
        {
            constexpr wchar_t digits[] = L"0123456789ABCDEF";

            std::wstring text{};
            text.reserve(bytes.size() * 2);

            for (auto const value : bytes)
            {
                text += digits[(value >> 4) & 0x0F];
                text += digits[value & 0x0F];
            }

            return text;
        }

        std::vector<uint8_t> FromHex(_In_ std::wstring_view text) noexcept
        {
            std::vector<uint8_t> bytes{};

            if (text.size() % 2 != 0 || text.size() / 2 > MaximumSystemExclusiveBytes)
            {
                return bytes;
            }

            auto const nibble = [](wchar_t ch) noexcept -> int32_t
                {
                    if (ch >= L'0' && ch <= L'9') { return ch - L'0'; }
                    if (ch >= L'A' && ch <= L'F') { return ch - L'A' + 10; }
                    if (ch >= L'a' && ch <= L'f') { return ch - L'a' + 10; }
                    return -1;
                };

            bytes.reserve(text.size() / 2);

            for (size_t i = 0; i < text.size(); i += 2)
            {
                auto const high = nibble(text[i]);
                auto const low = nibble(text[i + 1]);

                if (high < 0 || low < 0)
                {
                    // one bad character means the whole blob is untrustworthy
                    return {};
                }

                bytes.push_back(static_cast<uint8_t>((high << 4) | low));
            }

            return bytes;
        }
    }

    // ================================ reading ================================

    namespace
    {
        // No key means every grid. A list, even an empty one, means only the grids it names.
        PadGridTargets ReadTargets(_In_ mjson::JsonObject const& object) noexcept
        {
            PadGridTargets targets{};

            auto const list = ReadArray(object, KeyTargets);

            if (list == nullptr)
            {
                return targets;
            }

            targets.AllGrids = false;

            for (uint32_t i = 0; i < list.Size() && targets.ControlIds.size() < MaximumControlsPerPage; ++i)
            {
                auto const value = list.GetAt(i);

                if (value == nullptr || value.ValueType() != mjson::JsonValueType::String)
                {
                    continue;
                }

                std::wstring id{ value.GetString() };

                if (!id.empty() && std::find(targets.ControlIds.begin(), targets.ControlIds.end(), id) == targets.ControlIds.end())
                {
                    targets.ControlIds.push_back(std::move(id));
                }
            }

            return targets;
        }

        ControlMessage ReadMessage(_In_ mjson::JsonObject const& object) noexcept
        {
            ControlMessage message{};

            message.Trigger = ValueOf(TriggerNames, ReadString(object, KeyTrigger), MessageTrigger::Changes);

            auto const kindName = ReadString(object, KeyKind);

            // Guessing at a kind this build doesn't know would send a message nobody asked for.
            if (!kindName.empty() && !HasName(MessageKindNames, kindName))
            {
                t_readUnknownKind = true;

                message.Kind = MessageKind::Unrecognized;
                message.Original = object;

                return message;
            }

            message.Kind = KindOf(MessageKindNames, kindName, MessageKind::ControlChange);
            message.DeviceName = ReadString(object, KeyDevice);
            message.GroupIndex = ReadInt(object, KeyGroup, 0, AllGroups, MaximumGroupCount - 1);
            message.ChannelIndex = ReadInt(object, KeyChannel, 0, 0, 15);
            message.Number = static_cast<uint32_t>(ReadInt(object, KeyNumber, 0, 0, 0x7FFFFFFF));
            message.Controller = static_cast<uint32_t>(
                ReadInt(object, KeyController, 0, 0, static_cast<int32_t>(MaximumPerNoteController)));
            message.AttributeType = static_cast<uint32_t>(
                ReadInt(object, KeyAttributeType, 0, 0, static_cast<int32_t>(MaximumAttributeType)));
            message.AttributeData = static_cast<uint32_t>(
                ReadInt(object, KeyAttributeData, 0, 0, static_cast<int32_t>(MaximumAttributeData)));
            message.Minimum = ReadMessageValue(object, KeyMinimum, { 0.0, ValueScaling::Fraction });
            message.Maximum = ReadMessageValue(object, KeyMaximum, { 1.0, ValueScaling::Fraction });
            message.Detents = ReadDetents(object);
            message.Axis = ValueOf(AxisNames, ReadString(object, KeyAxis), ValueAxis::X);
            message.SystemExclusive = FromHex(ReadString(object, KeySystemExclusive));
            message.UseMidi1Protocol = ReadBool(object, KeyMidi1Protocol, false);
            message.SequenceName = ReadString(object, KeySequence);
            message.TargetPageId = ReadString(object, KeyTargetPage);
            message.Position = ReadInt(object, KeyPosition, -1, -1, MaximumSwitchPositions - 1);

            if (auto const words = ReadArray(object, KeyWords))
            {
                for (uint32_t i = 0; i < words.Size() && i < 4; ++i)
                {
                    auto const value = words.GetAt(i);

                    if (value != nullptr && value.ValueType() == mjson::JsonValueType::Number)
                    {
                        auto const number = value.GetNumber();

                        if (number >= 0 && number <= 4294967295.0)
                        {
                            message.RawWords.push_back(static_cast<uint32_t>(number));
                        }
                    }
                }
            }

            message.Unknown = CaptureUnknown(object,
                { KeyTrigger, KeyKind, KeyDevice, KeyGroup, KeyChannel, KeyNumber, KeyMinimum,
                  KeyMaximum, KeySystemExclusive, KeyWords, KeySequence, KeyTargetPage,
                  RetiredTargetLayer, KeyMidi1Protocol, KeyDetents, KeyAxis, KeyPosition,
                  KeyController, KeyAttributeType, KeyAttributeData });

            // A function this build does not know stays in the file for the build that does,
            // and the row sends nothing until somebody picks one.
            if (message.Kind == MessageKind::MackieControl)
            {
                message.Number = MackieFunctionFromFileName(ReadString(object, KeyFunction));

                if (message.Number != MackieNoFunction)
                {
                    message.Unknown = CaptureUnknown(object,
                        { KeyTrigger, KeyKind, KeyDevice, KeyGroup, KeyChannel, KeyNumber, KeyMinimum,
                          KeyMaximum, KeySystemExclusive, KeyWords, KeySequence, KeyTargetPage,
                          RetiredTargetLayer, KeyMidi1Protocol, KeyDetents, KeyAxis, KeyPosition, KeyFunction,
                          KeyController, KeyAttributeType, KeyAttributeData });
                }
            }

            // A change this build cannot make is kept as it came, and the row does nothing.
            if (message.Kind == MessageKind::PadGrid)
            {
                auto const function = ReadString(object, KeyFunction);

                if (!HasName(PadGridFunctionNames, function))
                {
                    t_readUnknownKind = true;

                    ControlMessage unknown{};
                    unknown.Trigger = message.Trigger;
                    unknown.Kind = MessageKind::Unrecognized;
                    unknown.Original = object;

                    return unknown;
                }

                message.PadFunction = ValueOf(PadGridFunctionNames, function, PadGridFunction::OctaveUp);
                message.PadTargets = ReadTargets(object);
                message.Unknown = CaptureUnknown(object,
                    { KeyTrigger, KeyKind, KeyDevice, KeyGroup, KeyChannel, KeyNumber, KeyMinimum,
                      KeyMaximum, KeySystemExclusive, KeyWords, KeySequence, KeyTargetPage,
                      RetiredTargetLayer, KeyMidi1Protocol, KeyDetents, KeyAxis, KeyPosition, KeyFunction,
                      KeyController, KeyAttributeType, KeyAttributeData, KeyTargets });
            }

            return message;
        }

        FeedbackBinding ReadFeedback(_In_ mjson::JsonObject const& object) noexcept
        {
            FeedbackBinding feedback{};

            auto const kindName = ReadString(object, KeyKind);

            // What a newer version listens for is kept as it came, and nothing here listens for it.
            if (!kindName.empty() && !HasName(MessageKindNames, kindName))
            {
                t_readUnknownKind = true;

                feedback.Kind = MessageKind::Unrecognized;
                feedback.Original = object;

                return feedback;
            }

            feedback.Enabled = ReadBool(object, KeyEnabled, false);
            feedback.Mode = ValueOf(FeedbackModeNames, ReadString(object, KeyMode), FeedbackMode::Message);
            feedback.Kind = KindOf(MessageKindNames, kindName, MessageKind::ControlChange);
            feedback.DeviceName = ReadString(object, KeyDevice);
            feedback.GroupIndex = ReadInt(object, KeyGroup, 0, AllGroups, MaximumGroupCount - 1);
            feedback.ChannelIndex = ReadInt(object, KeyChannel, 0, 0, 15);
            feedback.Number = static_cast<uint32_t>(ReadInt(object, KeyNumber, 0, 0, 0x7FFFFFFF));
            feedback.MatchesChannel = ReadBool(object, KeyMatchesChannel, false);
            feedback.TempoControlId = ReadString(object, KeyTempoControl);
            feedback.HoldMilliseconds = ReadInt(object, KeyHoldMilliseconds, 120, 0, 10000);

            feedback.Unknown = CaptureUnknown(object,
                { KeyEnabled, KeyMode, KeyKind, KeyDevice, KeyGroup, KeyChannel, KeyNumber,
                  KeyMatchesChannel, KeyTempoControl, KeyHoldMilliseconds });

            return feedback;
        }

        TickMarks ReadTicks(_In_ mjson::JsonObject const& object) noexcept
        {
            TickMarks ticks{};

            auto const nested = ReadObject(object, KeyTicks);

            if (nested == nullptr)
            {
                return ticks;
            }

            ticks.Show = ReadBool(nested, KeyShow, true);
            ticks.Count = ReadInt(nested, KeyCount, 5, MinimumTickCount, MaximumTickCount);

            ticks.Unknown = CaptureUnknown(nested, { KeyShow, KeyCount });

            return ticks;
        }

        Picture ReadPicture(_In_ mjson::JsonObject const& object) noexcept
        {
            Picture picture{};

            auto const nested = ReadObject(object, KeyPicture);

            if (nested == nullptr)
            {
                return picture;
            }

            // A bare file name or nothing. A name that is a path is how a layout from a
            // stranger would get this app to open a file somewhere else on the PC.
            picture.FileName = SanitizeFileName(ReadString(nested, KeyFile));
            picture.Fit = ValueOf(BackgroundFitNames, ReadString(nested, KeyFit), BackgroundFit::Uniform);
            picture.Opacity = std::clamp(ReadNumber(nested, KeyOpacity, 1.0), 0.0, 1.0);
            picture.Loops = ReadBool(nested, KeyLoops, true);
            picture.Zoom = std::clamp(
                ReadNumber(nested, KeyZoom, 1.0), MinimumPictureZoom, MaximumPictureZoom);
            picture.CenterX = std::clamp(ReadNumber(nested, KeyCenterX, 0.5), 0.0, 1.0);
            picture.CenterY = std::clamp(ReadNumber(nested, KeyCenterY, 0.5), 0.0, 1.0);
            picture.TintColor = ReadString(nested, KeyTint);
            picture.TintStrength = std::clamp(ReadNumber(nested, KeyTintStrength, 0.0), 0.0, 1.0);
            picture.VideoStartSeconds = std::clamp(
                ReadNumber(nested, KeyStartSeconds, 0.0), 0.0, MaximumVideoSeconds);
            picture.VideoEndSeconds = std::clamp(
                ReadNumber(nested, KeyEndSeconds, 0.0), 0.0, MaximumVideoSeconds);
            picture.AutoPlays = ReadBool(nested, KeyAutoPlays, true);
            picture.ClickToPlay = ReadBool(nested, KeyClickToPlay, false);
            picture.ShowsScrubber = ReadBool(nested, KeyShowsScrubber, false);

            picture.Unknown = CaptureUnknown(
                nested,
                { KeyFile, KeyFit, KeyOpacity, KeyLoops, KeyZoom, KeyCenterX, KeyCenterY,
                  KeyTint, KeyTintStrength, KeyStartSeconds, KeyEndSeconds, KeyAutoPlays,
                  KeyClickToPlay, KeyShowsScrubber });

            return picture;
        }

        KeyboardSpec ReadKeyboard(_In_ mjson::JsonObject const& object) noexcept
        {
            KeyboardSpec keyboard{};

            auto const nested = ReadObject(object, KeyKeyboard);

            if (nested == nullptr)
            {
                return keyboard;
            }

            keyboard.KeyCount = ReadInt(nested, KeyKeyCount, 25, MinimumKeyboardKeys, MaximumKeyboardKeys);
            keyboard.LowestNote = ReadInt(nested, KeyLowestNote, 48, 0, 127);
            keyboard.WhiteKeyColor = ReadString(nested, KeyWhiteKeyColor);
            keyboard.BlackKeyColor = ReadString(nested, KeyBlackKeyColor);
            keyboard.PressedKeyColor = ReadString(nested, KeyPressedKeyColor);
            keyboard.ShowNoteNames = ReadBool(nested, KeyShowNoteNames, keyboard.ShowNoteNames);
            keyboard.VelocityFromKeyPosition = ReadBool(nested, KeyVelocityFromKeyPosition, false);

            keyboard.Unknown = CaptureUnknown(nested,
                { KeyKeyCount, KeyLowestNote, KeyWhiteKeyColor, KeyBlackKeyColor,
                  KeyPressedKeyColor, KeyShowNoteNames, KeyVelocityFromKeyPosition });

            return keyboard;
        }

        ClockSpec ReadClock(_In_ mjson::JsonObject const& object) noexcept
        {
            ClockSpec clock{};

            auto const nested = ReadObject(object, KeyClock);

            if (nested == nullptr)
            {
                return clock;
            }

            clock.BeatsPerMinute = std::clamp(
                ReadNumber(nested, KeyBeatsPerMinute, 120.0), MinimumBeatsPerMinute, MaximumBeatsPerMinute);
            clock.TempoControlId = ReadString(nested, KeyTempoControl);
            clock.LowestBeatsPerMinute = std::clamp(
                ReadNumber(nested, KeyLowestBeatsPerMinute, 40.0), MinimumBeatsPerMinute, MaximumBeatsPerMinute);
            clock.HighestBeatsPerMinute = std::clamp(
                ReadNumber(nested, KeyHighestBeatsPerMinute, 240.0), MinimumBeatsPerMinute, MaximumBeatsPerMinute);
            clock.StartsRunning = ReadBool(nested, KeyStartsRunning, false);
            clock.SendsTransport = ReadBool(nested, KeySendsTransport, true);

            clock.Unknown = CaptureUnknown(nested,
                { KeyBeatsPerMinute, KeyTempoControl, KeyLowestBeatsPerMinute,
                  KeyHighestBeatsPerMinute, KeyStartsRunning, KeySendsTransport });

            return clock;
        }

        LfoSpec ReadLfo(_In_ mjson::JsonObject const& object) noexcept
        {
            LfoSpec lfo{};

            auto const nested = ReadObject(object, KeyLfo);

            if (nested == nullptr)
            {
                return lfo;
            }

            lfo.Wave = ValueOf(LfoWaveNames, ReadString(nested, KeyWave), LfoWave::Sine);
            lfo.BeatsPerCycle = std::clamp(
                ReadNumber(nested, KeyBeatsPerCycle, 4.0), MinimumBeatsPerCycle, MaximumBeatsPerCycle);
            lfo.Lowest = std::clamp(ReadNumber(nested, KeyLowest, 0.0), 0.0, 1.0);
            lfo.Highest = std::clamp(ReadNumber(nested, KeyHighest, 1.0), 0.0, 1.0);
            lfo.UpdateIntervalMilliseconds = ReadInt(
                nested, KeyUpdateMilliseconds, 25,
                MinimumLfoIntervalMilliseconds, MaximumLfoIntervalMilliseconds);
            lfo.Latching = ReadBool(nested, KeyLatching, true);
            lfo.StartsRunning = ReadBool(nested, KeyStartsRunning, false);
            lfo.ReturnsToRestWhenStopped = ReadBool(nested, KeyReturnsToRestWhenStopped, true);

            lfo.Unknown = CaptureUnknown(nested,
                { KeyWave, KeyBeatsPerCycle, KeyLowest, KeyHighest, KeyUpdateMilliseconds,
                  KeyLatching, KeyStartsRunning, KeyReturnsToRestWhenStopped });

            return lfo;
        }

        TurntableSpec ReadTurntable(_In_ mjson::JsonObject const& object) noexcept
        {
            TurntableSpec turntable{};

            auto const nested = ReadObject(object, KeyTurntable);

            if (nested == nullptr)
            {
                return turntable;
            }

            turntable.DegreesForFullRange = std::clamp(
                ReadNumber(nested, KeyDegreesForFullRange, 180.0),
                MinimumTurntableDegrees,
                MaximumTurntableDegrees);
            turntable.ShowsGrip = ReadBool(nested, KeyShowsGrip, true);

            turntable.Unknown = CaptureUnknown(nested, { KeyDegreesForFullRange, KeyShowsGrip });

            return turntable;
        }

        LineSpec ReadLine(_In_ mjson::JsonObject const& object) noexcept
        {
            LineSpec line{};

            auto const nested = ReadObject(object, KeyLine);

            if (nested == nullptr)
            {
                return line;
            }

            line.Thickness = std::clamp(
                ReadNumber(nested, KeyThickness, 1.0), MinimumLineThickness, MaximumLineThickness);
            line.Color = ReadString(nested, KeyColor);
            line.Ends = ValueOf(LineEndsNames, ReadString(nested, KeyEnds), LineEnds::UseTheme);

            line.Unknown = CaptureUnknown(nested, { KeyThickness, KeyColor, KeyEnds });

            return line;
        }

        SwitchSpec ReadSwitch(_In_ mjson::JsonObject const& object) noexcept
        {
            SwitchSpec spec{};

            auto const nested = ReadObject(object, KeySwitch);

            if (nested == nullptr)
            {
                return spec;
            }

            if (auto const positions = ReadArray(nested, KeyPositions))
            {
                for (uint32_t i = 0;
                    i < positions.Size() && spec.Positions.size() < static_cast<size_t>(MaximumSwitchPositions);
                    ++i)
                {
                    auto const value = positions.GetAt(i);

                    if (value != nullptr && value.ValueType() == mjson::JsonValueType::String)
                    {
                        spec.Positions.push_back(SanitizeStoredString(std::wstring{ value.GetString() }));
                    }
                }
            }

            spec.Picks = ValueOf(SwitchPicksNames, ReadString(nested, KeyPicks), SwitchPicks::Nothing);

            if (auto const scales = ReadArray(nested, KeyScales))
            {
                for (uint32_t i = 0;
                    i < scales.Size() && spec.Scales.size() < static_cast<size_t>(MaximumSwitchPositions);
                    ++i)
                {
                    auto const value = scales.GetAt(i);

                    if (value == nullptr || value.ValueType() != mjson::JsonValueType::String)
                    {
                        continue;
                    }

                    std::wstring const name{ value.GetString() };

                    // A scale this build has never heard of is left out, not read as major.
                    for (auto const& entry : ScaleNames)
                    {
                        if (entry.Name == name &&
                            std::find(spec.Scales.begin(), spec.Scales.end(), entry.Value) == spec.Scales.end())
                        {
                            spec.Scales.push_back(entry.Value);
                        }
                    }
                }
            }

            // A scale picker needs two scales to pick between.
            if (spec.Picks == SwitchPicks::Scale && spec.Scales.size() < static_cast<size_t>(MinimumSwitchPositions))
            {
                spec.Scales = DefaultPickerScales();
            }

            spec.Targets = ReadTargets(nested);

            spec.Unknown = CaptureUnknown(nested, { KeyPositions, KeyPicks, KeyScales, KeyTargets });

            return spec;
        }

        StepsSpec ReadSteps(_In_ mjson::JsonObject const& object) noexcept
        {
            StepsSpec spec{};

            auto const nested = ReadObject(object, KeySequencer);

            if (nested == nullptr)
            {
                return spec;
            }

            if (auto const pattern = ReadArray(nested, KeyPattern))
            {
                for (uint32_t i = 0;
                    i < pattern.Size() && spec.Pattern.size() < static_cast<size_t>(MaximumSequencerSteps);
                    ++i)
                {
                    auto const value = pattern.GetAt(i);

                    if (value == nullptr || value.ValueType() != mjson::JsonValueType::Object)
                    {
                        continue;
                    }

                    auto const entry = value.GetObject();

                    SequencerStep step{};

                    step.On = ReadBool(entry, KeyOn, true);
                    step.Note = ReadInt(entry, KeyNote, 60, 0, 127);
                    step.Velocity = std::clamp(ReadNumber(entry, KeyVelocity, 0.8), 0.0, 1.0);
                    step.Unknown = CaptureUnknown(entry, { KeyOn, KeyNote, KeyVelocity });

                    spec.Pattern.push_back(std::move(step));
                }
            }

            spec.StepsPerBeat = std::clamp(
                ReadNumber(nested, KeyStepsPerBeat, 4.0), MinimumStepsPerBeat, MaximumStepsPerBeat);
            spec.Gate = std::clamp(ReadNumber(nested, KeyGate, 0.5), MinimumStepGate, MaximumStepGate);
            spec.Swing = std::clamp(ReadNumber(nested, KeySwing, 0.5), MinimumStepSwing, MaximumStepSwing);
            spec.Direction = ValueOf(StepDirectionNames, ReadString(nested, KeyDirection), StepDirection::Forward);
            spec.Latching = ReadBool(nested, KeyLatching, true);
            spec.StartsRunning = ReadBool(nested, KeyStartsRunning, false);

            spec.Unknown = CaptureUnknown(nested,
                { KeyPattern, KeyStepsPerBeat, KeyGate, KeySwing, KeyDirection, KeyLatching, KeyStartsRunning });

            return spec;
        }

        PadGridSpec ReadPads(_In_ mjson::JsonObject const& object) noexcept
        {
            PadGridSpec pads{};

            auto const nested = ReadObject(object, KeyPads);

            if (nested == nullptr)
            {
                return pads;
            }

            pads.PadCount = ReadInt(nested, KeyPadCount, 24, MinimumPadCount, MaximumPadCount);
            pads.PadSize = std::clamp(ReadNumber(nested, KeyPadSize, 48.0), MinimumPadSize, MaximumPadSize);
            pads.StartNote = ReadInt(nested, KeyStartNote, 48, 0, 127);
            pads.RightInterval = ReadInt(nested, KeyRightInterval, 1, MinimumRightInterval, MaximumPadInterval);
            pads.RowInterval = ReadInt(nested, KeyRowInterval, 5, MinimumRowInterval, MaximumPadInterval);
            pads.KeyRoot = ValueOf(KeyRootNames, ReadString(nested, KeyMusicalKey), 0);
            pads.Scale = ValueOf(ScaleNames, ReadString(nested, KeyScale), MusicalScale::Major);
            pads.Notes = ValueOf(PadNotesNames, ReadString(nested, KeyPadNotes), PadNotes::Chromatic);
            pads.RightSteps = ReadInt(nested, KeyRightSteps, 1, MinimumRightInterval, MaximumPadInterval);
            pads.RowSteps = ReadInt(nested, KeyRowSteps, 3, MinimumRowInterval, MaximumPadInterval);
            pads.NoteNames = ValueOf(NoteNamesNames, ReadString(nested, KeyNoteNames), PadNoteNames::Center);
            pads.NoteNameSize = std::clamp(ReadNumber(nested, KeyNoteNameSize, 0.0), 0.0, MaximumPadNoteNameSize);
            pads.RootColor = ReadString(nested, KeyRootColor);
            pads.InKeyColor = ReadString(nested, KeyInKeyColor);
            pads.OutOfKeyColor = ReadString(nested, KeyOutOfKeyColor);
            pads.PressedColor = ReadString(nested, KeyPressedColor);
            pads.Glide = ValueOf(GlideNames, ReadString(nested, KeyGlide), PadGlide::Off);
            pads.BendRangeSemitones = ReadInt(
                nested, KeyBendRange, 48, MinimumBendRangeSemitones, MaximumBendRangeSemitones);
            pads.Arrangement = ValueOf(PadArrangementNames, ReadString(nested, KeyArrangement), PadArrangement::Flow);
            pads.Rows = ReadInt(nested, KeyRows, 8, MinimumGridRows, MaximumGridRows);
            pads.PadsPerRow = ReadInt(nested, KeyPadsPerRow, 8, MinimumPadsPerRow, MaximumPadsPerRow);

            // A grid from a stranger's file can't ask for more pads than any grid may have.
            pads.Rows = std::min(pads.Rows, std::max(MaximumGridPads / pads.PadsPerRow, MinimumGridRows));

            pads.HighlightHeld = ReadBool(nested, KeyHighlightHeld, false);

            pads.Unknown = CaptureUnknown(nested,
                { KeyPadCount, KeyPadSize, KeyStartNote, KeyRightInterval, KeyRowInterval,
                  KeyMusicalKey, KeyScale, KeyPadNotes, KeyRightSteps, KeyRowSteps, KeyNoteNames,
                  KeyNoteNameSize, KeyRootColor, KeyInKeyColor, KeyOutOfKeyColor, KeyPressedColor,
                  KeyGlide, KeyBendRange, KeyArrangement, KeyRows, KeyPadsPerRow, KeyHighlightHeld });

            return pads;
        }

        FretboardSpec ReadFretboard(_In_ mjson::JsonObject const& object)
        {
            FretboardSpec spec{};

            auto const nested = ReadObject(object, KeyFretboard);

            if (nested == nullptr)
            {
                return spec;
            }

            spec.Tuning = ValueOf(FretTuningNames, ReadString(nested, KeyTuning), FretTuning::Standard);
            spec.Frets = ReadInt(nested, KeyFrets, 22, MinimumFrets, MaximumFrets);

            if (auto const strings = ReadArray(nested, KeyStrings))
            {
                for (uint32_t i = 0;
                    i < strings.Size() && spec.Strings.size() < static_cast<size_t>(MaximumFretStrings);
                    ++i)
                {
                    auto const value = strings.GetAt(i);

                    if (value == nullptr || value.ValueType() != mjson::JsonValueType::Object)
                    {
                        continue;
                    }

                    auto const entry = value.GetObject();

                    FretString string{};

                    string.Note = ReadInt(entry, KeyNote, 40, 0, 127);
                    string.StartFret = ReadInt(entry, KeyStartFret, 0, 0, MaximumFrets);
                    string.Unknown = CaptureUnknown(entry, { KeyNote, KeyStartFret });

                    spec.Strings.push_back(std::move(string));
                }
            }

            spec.FirstFret = ReadInt(nested, KeyFirstFret, 0, 0, MaximumFrets);
            spec.LastFret = ReadInt(nested, KeyLastFret, 12, 0, MaximumFrets);
            spec.Capo = ReadInt(nested, KeyCapo, 0, 0, MaximumFrets);
            spec.Strum = ValueOf(StrumSideNames, ReadString(nested, KeyStrumSide), StrumSide::Right);
            spec.Play = ValueOf(FretPlayModeNames, ReadString(nested, KeyPlayMode), FretPlayMode::Tap);
            spec.Sustain = ValueOf(FretSustainNames, ReadString(nested, KeySustain), FretSustain::UntilReplayed);
            spec.KeyRoot = ValueOf(KeyRootNames, ReadString(nested, KeyMusicalKey), NoKey);
            spec.Scale = ValueOf(ScaleNames, ReadString(nested, KeyScale), MusicalScale::Major);
            spec.OutOfKey = ValueOf(OutOfKeyFretsNames, ReadString(nested, KeyOutOfKeyFrets), OutOfKeyFrets::Play);
            spec.BendRangeSemitones = ReadInt(nested, KeyBendRange, 2, MinimumFretBendSemitones, MaximumFretBendSemitones);
            spec.Slide = ValueOf(FretSlideNames, ReadString(nested, KeySlide), FretSlide::Stepped);
            spec.HammerOns = ReadBool(nested, KeyHammerOns, true);
            spec.Output = ValueOf(FretOutputNames, ReadString(nested, KeyOutput), FretOutput::ChannelPerString);

            spec.Unknown = CaptureUnknown(nested,
                { KeyTuning, KeyStrings, KeyFrets, KeyFirstFret, KeyLastFret, KeyCapo, KeyStrumSide,
                  KeyPlayMode, KeySustain, KeyMusicalKey, KeyScale, KeyOutOfKeyFrets, KeyBendRange,
                  KeySlide, KeyHammerOns, KeyOutput });

            // A file from a stranger can't ask for frets past the end of the neck, and a file
            // with no strings gets the strings its tuning names.
            return NormalizedFretboard(std::move(spec));
        }

        ReadoutSpec ReadReadout(_In_ mjson::JsonObject const& object) noexcept
        {
            ReadoutSpec readout{};

            auto const nested = ReadObject(object, KeyReadout);

            if (nested == nullptr)
            {
                return readout;
            }

            readout.Source = ValueOf(ReadoutSourceNames, ReadString(nested, KeySource), ReadoutSource::Value);
            readout.Targets = ReadTargets(nested);
            readout.Unknown = CaptureUnknown(nested, { KeySource, KeyTargets });

            return readout;
        }

        // Only what drawing it takes is read. It sends nothing, and its object is written back as is.
        Control ReadPlaceholder(_In_ mjson::JsonObject const& object) noexcept
        {
            Control control{};

            control.Kind = ControlKind::Placeholder;
            control.Id = ReadString(object, KeyId);
            control.Label = ReadString(object, KeyLabel);
            control.X = ReadNumber(object, KeyX, 0);
            control.Y = ReadNumber(object, KeyY, 0);
            control.Width = ReadNumber(object, KeyWidth, 56);
            control.Height = ReadNumber(object, KeyHeight, 56);
            control.KeyboardOrder = ReadInt(object, KeyKeyboardOrder, 0, 0, 0x7FFFFFFF);

            // Clicks on the page go through it, and nothing moves or resizes it.
            control.Locked = true;

            control.Original = object;

            return control;
        }

        Control ReadControl(_In_ mjson::JsonObject const& object) noexcept
        {
            auto const kindName = ReadString(object, KeyKind);

            if (!kindName.empty() && !HasName(ControlKindNames, kindName))
            {
                t_readUnknownKind = true;

                return ReadPlaceholder(object);
            }

            Control control{};

            control.Id = ReadString(object, KeyId);
            control.Kind = KindOf(ControlKindNames, kindName, ControlKind::Knob);
            control.Label = ReadString(object, KeyLabel);
            control.X = ReadNumber(object, KeyX, 0);
            control.Y = ReadNumber(object, KeyY, 0);
            control.Width = ReadNumber(object, KeyWidth, 56);
            control.Height = ReadNumber(object, KeyHeight, 56);
            control.HueSlot = ReadInt(object, KeyHueSlot, 0, LiteralHue, NeutralSlot);
            control.LiteralColor = ReadString(object, KeyLiteralColor);
            control.AspectLocked = ReadBool(object, KeyAspectLocked, false);
            control.Locked = ReadBool(object, KeyLocked, false);
            control.GroupId = ReadString(object, KeyControlGroup);
            control.Style = ValueOf(StyleNames, ReadString(object, KeyStyle), ControlStyleOverride::UseTheme);
            control.LabelPlaced = ValueOf(LabelPlacedNames, ReadString(object, KeyLabelPlaced), LabelPlacementOverride::UseTheme);

            if (auto const style = ReadObject(object, KeyLabelStyle))
            {
                // A family name, never a path or a link to a font file somewhere else.
                auto family = ReadString(style, KeyFontFamily);

                control.LabelLook.FontFamily = IsSafeFontFamilyName(family) ? std::move(family) : std::wstring{};
                control.LabelLook.FontSize = std::clamp(ReadNumber(style, KeyFontSize, 0.0), 0.0, 200.0);
                control.LabelLook.FontWeight = ReadInt(style, KeyFontWeight, 0, 0, 1000);
                control.LabelLook.Italic = ReadBool(style, KeyItalic, false);
                control.LabelLook.Underline = ReadBool(style, KeyUnderline, false);
                control.LabelLook.Color = ReadString(style, KeyColor);
                control.LabelLook.Wrap = ReadBool(style, KeyWrap, true);
                control.LabelLook.WidthPercent = std::clamp(ReadNumber(style, KeyWidthPercent, 100.0), 10.0, 400.0);

                // Bounded the way a control's bounds are. A box from a stranger's file must not
                // be able to ask for a text block the size of a wall.
                control.LabelLook.BoxX = std::clamp(ReadNumber(style, KeyBoxX, 0.0), -MaximumLabelBoxExtent, MaximumLabelBoxExtent);
                control.LabelLook.BoxY = std::clamp(ReadNumber(style, KeyBoxY, 0.0), -MaximumLabelBoxExtent, MaximumLabelBoxExtent);
                control.LabelLook.BoxWidth = std::clamp(ReadNumber(style, KeyBoxWidth, 0.0), 0.0, MaximumLabelBoxExtent);
                control.LabelLook.BoxHeight = std::clamp(ReadNumber(style, KeyBoxHeight, 0.0), 0.0, MaximumLabelBoxExtent);

                control.LabelLook.Unknown = CaptureUnknown(style,
                    { KeyFontFamily, KeyFontSize, KeyFontWeight, KeyItalic, KeyUnderline,
                      KeyColor, KeyWrap, KeyWidthPercent,
                      KeyBoxX, KeyBoxY, KeyBoxWidth, KeyBoxHeight });
            }

            // A custom placement with no box is a file that says one thing and carries another,
            // so it falls back to the theme rather than drawing nothing.
            if (control.LabelPlaced == LabelPlacementOverride::Custom && !control.LabelLook.HasBox())
            {
                control.LabelPlaced = LabelPlacementOverride::UseTheme;
            }
            control.ShowValue = ValueOf(ShowValueNames, ReadString(object, KeyShowValue), ShowValueOverride::UseTheme);
            control.KeyboardOrder = ReadInt(object, KeyKeyboardOrder, 0, 0, 0x7FFFFFFF);
            control.Pickup = ValueOf(PickupNames, ReadString(object, KeyPickup), PickupMode::Jump);
            control.Drag = ValueOf(DragNames, ReadString(object, KeyDrag), DragAxis::Vertical);
            control.VelocityFromTouch = ReadBool(object, KeyVelocityFromTouch, false);
            control.Ticks = ReadTicks(object);
            control.ShowDetentValues = ReadBool(object, KeyShowDetentValues, false);
            control.Image = ReadPicture(object);
            control.Keyboard = ReadKeyboard(object);
            control.Clock = ReadClock(object);
            control.Lfo = ReadLfo(object);
            control.Turntable = ReadTurntable(object);
            control.Line = ReadLine(object);
            control.Switch = ReadSwitch(object);
            control.Steps = ReadSteps(object);
            control.Pads = ReadPads(object);
            control.Fretboard = ReadFretboard(object);

            // A fretboard always has strings, even one a file wrote without any.
            if (control.Kind == ControlKind::Fretboard && control.Fretboard.Strings.empty())
            {
                control.Fretboard = NormalizedFretboard(std::move(control.Fretboard));
            }

            control.Readout = ReadReadout(object);
            control.DefaultValue = std::clamp(ReadNumber(object, KeyDefaultValue, 0.0), 0.0, 1.0);
            control.DefaultValueY = std::clamp(ReadNumber(object, KeyDefaultValueY, 0.0), 0.0, 1.0);
            control.ReturnsToDefault = ReadBool(object, KeyReturnsToDefault, false);
            control.LightsFromCenter = ReadBool(object, KeyLightsFromCenter, false);
            control.SendsValueOnStart = ReadBool(object, KeySendsValueOnStart, false);
            control.SendIntervalMilliseconds = ReadInt(object, KeySendInterval, 0, 0, 10000);
            control.StartsDisabled = ReadBool(object, KeyStartsDisabled, false);
            control.StartsHidden = ReadBool(object, KeyStartsHidden, false);

            if (auto const messages = ReadArray(object, KeyMessages))
            {
                for (uint32_t i = 0; i < messages.Size() && control.Messages.size() < MaximumMessagesPerControl; ++i)
                {
                    auto const value = messages.GetAt(i);

                    if (value != nullptr && value.ValueType() == mjson::JsonValueType::Object &&
                        ReadString(value.GetObject(), KeyKind) != RetiredHoldLayer)
                    {
                        control.Messages.push_back(ReadMessage(value.GetObject()));
                    }
                }
            }

            if (auto const feedback = ReadObject(object, KeyFeedback))
            {
                control.Feedback = ReadFeedback(feedback);
            }

            control.Unknown = CaptureUnknown(object,
                { KeyId, KeyKind, KeyLabel, KeyX, KeyY, KeyWidth, KeyHeight, KeyHueSlot,
                  KeyLiteralColor, KeyAspectLocked, KeyLocked, KeyControlGroup, KeyKeyboardOrder, KeyPickup, KeyDefaultValue,
                  KeyReturnsToDefault, KeyLightsFromCenter, KeyDrag, KeyTicks, KeyShowDetentValues, KeyPicture,
                  KeyKeyboard, KeyClock, KeyLfo, KeyTurntable, KeyLine, KeySwitch, KeySequencer, KeyPads, KeyFretboard, KeyReadout, KeyDefaultValueY, KeyVelocityFromTouch,
                  KeySendsValueOnStart, KeySendInterval, KeyStartsDisabled, KeyStartsHidden, KeyMessages, KeyFeedback,
                  KeyStyle, KeyLabelPlaced, KeyLabelStyle, KeyShowValue });

            return control;
        }

        Page ReadPage(_In_ mjson::JsonObject const& object) noexcept
        {
            Page page{};

            page.Id = ReadString(object, KeyId);
            page.Name = ReadString(object, KeyName);
            page.HueSlot = ReadInt(object, KeyHueSlot, 0, LiteralHue, HueSlotCount - 1);
            page.IsSharedBand = ReadBool(object, KeySharedBand, false);
            page.OpenSequenceName = ReadString(object, KeyOpenSequence);

            if (auto const controls = ReadArray(object, KeyControls))
            {
                for (uint32_t i = 0; i < controls.Size() && page.Controls.size() < MaximumControlsPerPage; ++i)
                {
                    auto const value = controls.GetAt(i);

                    if (value != nullptr && value.ValueType() == mjson::JsonValueType::Object)
                    {
                        page.Controls.push_back(ReadControl(value.GetObject()));
                    }
                }
            }

            // A page cannot hold more groups than controls, so that bounds how many entries are
            // looked at. One with no id, or a second one for the same group, is dropped rather
            // than guessed at.
            if (auto const groups = ReadArray(object, KeyControlGroups))
            {
                for (uint32_t i = 0; i < groups.Size() && i < MaximumControlsPerPage; ++i)
                {
                    auto const value = groups.GetAt(i);

                    if (value == nullptr || value.ValueType() != mjson::JsonValueType::Object)
                    {
                        continue;
                    }

                    auto const entry = value.GetObject();

                    ControlGroup group{};
                    group.Id = ReadString(entry, KeyId);
                    group.Name = ReadString(entry, KeyName);

                    if (group.Id.empty() || page.FindGroup(group.Id) != nullptr)
                    {
                        continue;
                    }

                    group.Unknown = CaptureUnknown(entry, { KeyId, KeyName });
                    page.Groups.push_back(std::move(group));
                }
            }

            page.Unknown = CaptureUnknown(object, { KeyId, KeyName, KeyHueSlot, KeySharedBand, KeyOpenSequence, KeyControls, KeyControlGroups });

            return page;
        }

        DeviceEntry ReadDevice(_In_ mjson::JsonObject const& object) noexcept
        {
            DeviceEntry device{};

            device.Name = ReadString(object, KeyName);

            if (auto const match = ReadObject(object, KeyMatch))
            {
                device.Match = midiapp::MatchFromJson(match);
            }

            device.MatchMode = ValueOf(MatchModeNames, ReadString(object, KeyMatchMode),
                midiapp::EndpointMatchMode::EndpointDeviceId);

            auto const protocolName = ReadString(object, KeyProtocol);

            device.Protocol = ValueOf(DeviceProtocolNames, protocolName, DeviceProtocol::Midi2);

            if (!protocolName.empty() && NameOf(DeviceProtocolNames, device.Protocol) != protocolName)
            {
                device.UnrecognizedProtocol = protocolName;
            }

            device.Unknown = CaptureUnknown(object, { KeyName, KeyMatch, KeyMatchMode, RetiredSendsBeatClock, KeyProtocol });

            return device;
        }

        bool IsRetiredStep(_In_ mjson::JsonObject const& object) noexcept
        {
            if (ReadString(object, KeyKind) == RetiredHoldLayer)
            {
                return true;
            }

            auto const message = ReadObject(object, KeyMessage);

            return message != nullptr && ReadString(message, KeyKind) == RetiredHoldLayer;
        }

        SequenceStep ReadStep(_In_ mjson::JsonObject const& object) noexcept
        {
            SequenceStep step{};

            auto const kindName = ReadString(object, KeyKind);

            step.Kind = ValueOf(StepKindNames, kindName, SequenceStepKind::SendMidiMessage);

            // A name this build does not know must not fall through to "send a message": the
            // default message is a control change, and sending one nobody asked for is worse
            // than doing nothing.
            auto recognized = false;

            for (auto const& entry : StepKindNames)
            {
                if (entry.Name == kindName)
                {
                    recognized = true;
                    break;
                }
            }

            if (!recognized && !kindName.empty())
            {
                step.UnrecognizedKind = kindName;
            }

            if (auto const message = ReadObject(object, KeyMessage))
            {
                step.Message = ReadMessage(message);
            }

            step.WaitMilliseconds = static_cast<uint32_t>(ReadInt(object, KeyWaitMilliseconds, 0, 0, 24 * 60 * 60 * 1000));
            step.DurationMilliseconds = static_cast<uint32_t>(ReadInt(object, KeyDurationMilliseconds, 200, 0, 60 * 1000));
            step.RepeatCount = static_cast<uint32_t>(ReadInt(object, KeyRepeatCount, 1, 1, 10000));
            step.TargetControlId = ReadString(object, KeyTargetControl);
            step.TargetValue = std::clamp(ReadNumber(object, KeyTargetValue, 0.0), 0.0, 1.0);

            step.Unknown = CaptureUnknown(object,
                { KeyKind, KeyMessage, KeyWaitMilliseconds, KeyDurationMilliseconds, KeyRepeatCount,
                  KeyTargetControl, KeyTargetValue });

            return step;
        }

        Sequence ReadSequence(_In_ mjson::JsonObject const& object) noexcept
        {
            Sequence sequence{};

            sequence.Name = ReadString(object, KeyName);
            sequence.Mode = ValueOf(RunModeNames, ReadString(object, KeyMode), SequenceRunMode::Once);

            if (auto const steps = ReadArray(object, KeySteps))
            {
                for (uint32_t i = 0; i < steps.Size() && sequence.Steps.size() < MaximumStepsPerSequence; ++i)
                {
                    auto const value = steps.GetAt(i);

                    if (value != nullptr && value.ValueType() == mjson::JsonValueType::Object &&
                        !IsRetiredStep(value.GetObject()))
                    {
                        sequence.Steps.push_back(ReadStep(value.GetObject()));
                    }
                }
            }

            sequence.Unknown = CaptureUnknown(object, { KeyName, KeyMode, KeySteps });

            return sequence;
        }

        // Windows opens these as devices whatever extension follows, so a picture called NUL.png
        // or COM1.png is not a file at all.
        bool IsReservedDeviceName(_In_ std::wstring_view name) noexcept
        {
            auto stem = name.substr(0, name.find(L'.'));

            while (!stem.empty() && stem.back() == L' ')
            {
                stem.remove_suffix(1);
            }

            // The reserved names are plain ASCII, so folding A to Z is all the comparison needs.
            auto const same = [](std::wstring_view left, std::wstring_view right) noexcept
                {
                    if (left.size() != right.size())
                    {
                        return false;
                    }

                    for (size_t index = 0; index < left.size(); ++index)
                    {
                        auto a = left[index];
                        auto b = right[index];

                        if (a >= L'a' && a <= L'z') { a = static_cast<wchar_t>(a - L'a' + L'A'); }
                        if (b >= L'a' && b <= L'z') { b = static_cast<wchar_t>(b - L'a' + L'A'); }

                        if (a != b)
                        {
                            return false;
                        }
                    }

                    return true;
                };

            for (auto const* const reserved : { L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$", L"CLOCK$" })
            {
                if (same(stem, reserved))
                {
                    return true;
                }
            }

            // COM and LPT with one digit, counting the superscript ones Windows also reserves.
            if (stem.size() == 4 && (same(stem.substr(0, 3), L"COM") || same(stem.substr(0, 3), L"LPT")))
            {
                auto const digit = stem[3];

                return (digit >= L'0' && digit <= L'9') ||
                    digit == L'\u00B9' || digit == L'\u00B2' || digit == L'\u00B3';
            }

            return false;
        }
    }

    _Use_decl_annotations_
    std::wstring SanitizeFileName(std::wstring name) noexcept
    {
        if (name.empty() || name.size() > 260)
        {
            return {};
        }

        // Refused whole rather than trimmed into something that looks safe.
        if (name.find_first_of(LR"(\/:*?"<>|)") != std::wstring::npos)
        {
            return {};
        }

        if (name == L"." || name == L".." || name.find(L"..") != std::wstring::npos)
        {
            return {};
        }

        // Windows drops a trailing dot or space when it opens a file, so the file found would
        // not be the one named.
        if (name.back() == L'.' || name.back() == L' ')
        {
            return {};
        }

        if (IsReservedDeviceName(name))
        {
            return {};
        }

        for (auto const character : name)
        {
            if (character < L' ')
            {
                return {};
            }
        }

        return name;
    }

    _Use_decl_annotations_
    ReadResult ReadLayoutFromJson(std::wstring_view json) noexcept
    {
        ReadResult result{};

        try
        {
            if (json.empty())
            {
                result.Detail = L"The file is empty.";
                return result;
            }

            if (json.size() * sizeof(wchar_t) > MaximumLayoutFileBytes)
            {
                result.Detail = L"The file is larger than a layout is allowed to be.";
                return result;
            }

            mjson::JsonObject root{ nullptr };

            if (!mjson::JsonObject::TryParse(winrt::hstring{ json }, root) || root == nullptr)
            {
                result.Detail = L"The file is not valid JSON.";
                return result;
            }

            t_readUnknownKind = false;

            auto& document = result.Document;

            document.FileVersion = static_cast<uint32_t>(
                ReadInt(root, KeyFileVersion, static_cast<int32_t>(LayoutFileVersion), 1, 0x7FFFFFFF));

            result.IsFromNewerVersion = document.FileVersion > LayoutFileVersion;

            document.Name = ReadString(root, KeyName);
            document.Description = ReadString(root, KeyDescription);
            document.Provenance = midiapp::ReadProvenance(root);
            document.CreatedTimestamp = static_cast<int64_t>(ReadNumber(root, KeyCreated, 0));
            document.ModifiedTimestamp = static_cast<int64_t>(ReadNumber(root, KeyModified, 0));

            document.PageWidth = ReadInt(root, KeyPageWidth, 1280, 1, 16384);
            document.PageHeight = ReadInt(root, KeyPageHeight, 800, 1, 16384);
            document.CanvasWidth = ReadInt(root, KeyCanvasWidth, document.PageWidth, 1, 32768);
            document.CanvasHeight = ReadInt(root, KeyCanvasHeight, document.PageHeight, 1, 32768);

            document.ThemeName = CurrentThemeName(ReadString(root, KeyTheme));

            // A theme travels inside the layout file where it has been edited, so a layout sent
            // to somebody looks the way it was built even though they have never seen it. A
            // layout that simply picked a shipped theme carries the name alone.
            if (auto const theme = ReadObject(root, KeyThemeColors))
            {
                document.OwnTheme = ReadThemeObject(theme);
                document.HasOwnTheme = true;

                if (document.OwnTheme.Name.empty())
                {
                    document.OwnTheme.Name = document.ThemeName;
                }
            }

            // A bare file name only. A path from a stranger's file is how a layout turns into a
            // way to read something off this PC, so anything with a separator in it is refused.
            document.BackgroundImage = SanitizeFileName(ReadString(root, KeyBackgroundImage));
            document.BackgroundFitMode = ValueOf(BackgroundFitNames, ReadString(root, KeyBackgroundFit), BackgroundFit::Uniform);
            document.BackgroundOpacity = std::clamp(ReadNumber(root, KeyBackgroundOpacity, 1.0), 0.0, 1.0);

            document.Scale = ValueOf(ScaleModeNames, ReadString(root, KeyScaleMode), ScaleMode::ActualSize);
            document.CustomScalePercent = std::clamp(ReadNumber(root, KeyCustomScalePercent, 100.0), 10.0, 400.0);
            document.FullScreenButtonCorner = ValueOf(CornerNames, ReadString(root, KeyCornerButton), ScreenCorner::TopRight);
            document.SuppressAllStartupValues = ReadBool(root, KeySuppressStartup, false);
            document.PublishesVirtualDevice = ReadBool(root, KeyVirtualDevice, false);
            document.ToolbarWindow = ReadBool(root, KeyToolbarWindow, false);
            document.AlwaysOnTop = ReadBool(root, KeyAlwaysOnTop, false);
            document.SeeThrough = ReadBool(root, KeySeeThrough, false);

            // Only for the library's one-time move into settings. Known, so it isn't written back.
            document.IsFavorite = ReadBool(root, KeyFavorite, false);

            if (auto const tempo = ReadObject(root, KeyTempo))
            {
                document.Tempo.Kind = ValueOf(TempoKindNames, ReadString(tempo, KeyKind), TempoSourceKind::Internal);
                document.Tempo.BeatsPerMinute = std::clamp(ReadNumber(tempo, KeyBeatsPerMinute, 120.0), 1.0, 999.0);
                document.Tempo.DeviceName = ReadString(tempo, KeyDevice);
                document.Tempo.Unknown = CaptureUnknown(tempo, { KeyKind, KeyBeatsPerMinute, KeyDevice });
            }

            if (auto const devices = ReadArray(root, KeyDevices))
            {
                for (uint32_t i = 0; i < devices.Size() && document.Devices.size() < MaximumDevicesPerLayout; ++i)
                {
                    auto const value = devices.GetAt(i);

                    if (value != nullptr && value.ValueType() == mjson::JsonValueType::Object)
                    {
                        document.Devices.push_back(ReadDevice(value.GetObject()));
                    }
                }
            }

            if (auto const pages = ReadArray(root, KeyPages))
            {
                for (uint32_t i = 0; i < pages.Size() && document.Pages.size() < MaximumPagesPerLayout; ++i)
                {
                    auto const value = pages.GetAt(i);

                    if (value != nullptr && value.ValueType() == mjson::JsonValueType::Object)
                    {
                        document.Pages.push_back(ReadPage(value.GetObject()));
                    }
                }
            }

            if (auto const sequences = ReadArray(root, KeySequences))
            {
                for (uint32_t i = 0; i < sequences.Size() && document.Sequences.size() < MaximumSequencesPerLayout; ++i)
                {
                    auto const value = sequences.GetAt(i);

                    if (value != nullptr && value.ValueType() == mjson::JsonValueType::Object)
                    {
                        document.Sequences.push_back(ReadSequence(value.GetObject()));
                    }
                }
            }

            if (auto const remote = ReadObject(root, KeyRemoteControl))
            {
                bool unknownAction{ false };

                ReadRemoteControl(remote, document.Remote, unknownAction);

                if (unknownAction)
                {
                    t_readUnknownKind = true;
                }
            }

            document.Unknown = CaptureUnknown(root,
                { KeyComment, KeyFileVersion, KeyName, KeyDescription, midiapp::ProvenanceKey, KeyCreated, KeyModified,
                  KeyPageWidth, KeyPageHeight, KeyCanvasWidth, KeyCanvasHeight, KeyTheme,
                  KeyThemeColors,
                  KeyBackgroundImage, KeyBackgroundFit, KeyBackgroundOpacity,
                  KeyScaleMode, KeyCustomScalePercent, KeyCornerButton, RetiredPreferredDisplay,
                  KeySuppressStartup, KeyVirtualDevice, KeyToolbarWindow, KeyAlwaysOnTop, KeySeeThrough,
                  KeyFavorite, KeyTempo, KeyRemoteControl, KeyDevices, KeyPages, KeySequences });

            // A kind this build doesn't know is read as the nearest one it does, so the layout
            // still opens. Written back, the original would be gone.
            result.IsFromNewerVersion = result.IsFromNewerVersion || t_readUnknownKind;
            document.IsFromNewerVersion = result.IsFromNewerVersion;
            t_readUnknownKind = false;

            result.Succeeded = true;
        }
        catch (...)
        {
            result.Succeeded = false;
            result.Detail = L"The file could not be read.";
        }

        return result;
    }

    // ================================ writing ================================

    namespace
    {
        // Every grid is the default and stays out of the file.
        void WriteTargets(_Inout_ JsonTextWriter& writer, _In_ PadGridTargets const& targets) noexcept
        {
            if (targets.AllGrids)
            {
                return;
            }

            writer.BeginArray(KeyTargets);

            for (auto const& id : targets.ControlIds)
            {
                writer.WriteArrayString(id);
            }

            writer.EndArray();
        }

        void WriteMessage(_Inout_ JsonTextWriter& writer, _In_ ControlMessage const& message) noexcept
        {
            if (message.Kind == MessageKind::Unrecognized)
            {
                WriteUnknown(writer, message.Original);
                return;
            }

            writer.Write(KeyTrigger, NameOf(TriggerNames, message.Trigger));
            writer.Write(KeyKind, NameOf(MessageKindNames, message.Kind));
            writer.Write(KeyDevice, message.DeviceName);
            writer.Write(KeyGroup, static_cast<int64_t>(message.GroupIndex));
            writer.Write(KeyChannel, static_cast<int64_t>(message.ChannelIndex));

            // A Mackie Control function is written by name. The number behind it is this build's
            // own business.
            if (message.Kind == MessageKind::MackieControl)
            {
                if (message.Number != MackieNoFunction)
                {
                    writer.Write(KeyFunction, MackieFunctionFileName(message.Number));
                }
            }
            else if (message.Kind == MessageKind::PadGrid)
            {
                writer.Write(KeyFunction, NameOf(PadGridFunctionNames, message.PadFunction));
                WriteTargets(writer, message.PadTargets);
            }
            else
            {
                writer.Write(KeyNumber, static_cast<int64_t>(message.Number));
            }

            // Only written when set, so a file with none of these reads exactly as it always did.
            if (message.Controller != 0)
            {
                writer.Write(KeyController, static_cast<int64_t>(message.Controller));
            }

            if (message.AttributeType != 0 || message.AttributeData != 0)
            {
                writer.Write(KeyAttributeType, static_cast<int64_t>(message.AttributeType));
                writer.Write(KeyAttributeData, static_cast<int64_t>(message.AttributeData));
            }

            WriteMessageValue(writer, KeyMinimum, message.Minimum);
            WriteMessageValue(writer, KeyMaximum, message.Maximum);
            WriteDetents(writer, message.Detents);
            writer.Write(KeyMidi1Protocol, message.UseMidi1Protocol);

            // Only a two axis control has a second one, and writing "x" on every message in
            // every layout is a dead key on thousands of lines.
            if (message.Axis != ValueAxis::X)
            {
                writer.Write(KeyAxis, NameOf(AxisNames, message.Axis));
            }

            if (!message.SystemExclusive.empty())
            {
                writer.Write(KeySystemExclusive, ToHex(message.SystemExclusive));
            }

            if (!message.RawWords.empty())
            {
                writer.BeginArray(KeyWords);

                for (auto const word : message.RawWords)
                {
                    writer.WriteArrayValue(static_cast<int64_t>(word));
                }

                writer.EndArray();
            }

            if (!message.SequenceName.empty())
            {
                writer.Write(KeySequence, message.SequenceName);
            }

            if (!message.TargetPageId.empty())
            {
                writer.Write(KeyTargetPage, message.TargetPageId);
            }

            if (message.Position >= 0)
            {
                writer.Write(KeyPosition, static_cast<int64_t>(message.Position));
            }

            WriteUnknown(writer, message.Unknown);
        }

        void WriteControl(_Inout_ JsonTextWriter& writer, _In_ Control const& control) noexcept
        {
            if (control.Kind == ControlKind::Placeholder)
            {
                if (control.Original != nullptr)
                {
                    auto const text = CanonicalJson(control.Original, writer.Depth());

                    // nested too deeply to walk, so it isn't written back
                    if (!text.empty())
                    {
                        writer.WriteArrayRaw(text);
                    }
                }

                return;
            }

            writer.BeginObject();

            writer.Write(KeyId, control.Id);
            writer.Write(KeyKind, NameOf(ControlKindNames, control.Kind));
            writer.Write(KeyLabel, control.Label);
            writer.Write(KeyX, control.X);
            writer.Write(KeyY, control.Y);
            writer.Write(KeyWidth, control.Width);
            writer.Write(KeyHeight, control.Height);
            writer.Write(KeyHueSlot, static_cast<int64_t>(control.HueSlot));

            if (!control.LiteralColor.empty())
            {
                writer.Write(KeyLiteralColor, control.LiteralColor);
            }

            writer.Write(KeyAspectLocked, control.AspectLocked);

            // Written only when set, so a layout nobody locked writes the same bytes as before.
            if (control.Locked)
            {
                writer.Write(KeyLocked, true);
            }

            if (!control.GroupId.empty())
            {
                writer.Write(KeyControlGroup, control.GroupId);
            }

            // Written only when the control actually disagrees with its theme.
            if (control.Style != ControlStyleOverride::UseTheme)
            {
                writer.Write(KeyStyle, NameOf(StyleNames, control.Style));
            }

            if (control.LabelPlaced != LabelPlacementOverride::UseTheme)
            {
                writer.Write(KeyLabelPlaced, NameOf(LabelPlacedNames, control.LabelPlaced));
            }

            // Written only when something differs from the plain default, so a layout nobody
            // has styled carries none of it and a theme change still reaches every control.
            auto const& look = control.LabelLook;

            if (!look.FontFamily.empty() || look.FontSize != 0.0 || look.FontWeight != 0 ||
                look.Italic || look.Underline || !look.Color.empty() || !look.Wrap ||
                look.WidthPercent != 100.0 || look.HasBox() || look.Unknown != nullptr)
            {
                writer.BeginObject(KeyLabelStyle);

                writer.Write(KeyFontFamily, look.FontFamily);
                writer.Write(KeyFontSize, look.FontSize);
                writer.Write(KeyFontWeight, static_cast<int64_t>(look.FontWeight));
                writer.Write(KeyItalic, look.Italic);
                writer.Write(KeyUnderline, look.Underline);
                writer.Write(KeyColor, look.Color);
                writer.Write(KeyWrap, look.Wrap);
                writer.Write(KeyWidthPercent, look.WidthPercent);

                if (look.HasBox())
                {
                    writer.Write(KeyBoxX, look.BoxX);
                    writer.Write(KeyBoxY, look.BoxY);
                    writer.Write(KeyBoxWidth, look.BoxWidth);
                    writer.Write(KeyBoxHeight, look.BoxHeight);
                }

                WriteUnknown(writer, look.Unknown);
                writer.EndObject();
            }

            if (control.ShowValue != ShowValueOverride::UseTheme)
            {
                writer.Write(KeyShowValue, NameOf(ShowValueNames, control.ShowValue));
            }

            writer.Write(KeyKeyboardOrder, static_cast<int64_t>(control.KeyboardOrder));
            writer.Write(KeyPickup, NameOf(PickupNames, control.Pickup));
            writer.Write(KeyDefaultValue, control.DefaultValue);
            writer.Write(KeyReturnsToDefault, control.ReturnsToDefault);
            writer.Write(KeySendsValueOnStart, control.SendsValueOnStart);
            writer.Write(KeySendInterval, static_cast<int64_t>(control.SendIntervalMilliseconds));

            if (control.StartsDisabled)
            {
                writer.Write(KeyStartsDisabled, true);
            }

            if (control.StartsHidden)
            {
                writer.Write(KeyStartsHidden, true);
            }

            if (control.Drag != DragAxis::Vertical)
            {
                writer.Write(KeyDrag, NameOf(DragNames, control.Drag));
            }

            if (control.VelocityFromTouch)
            {
                writer.Write(KeyVelocityFromTouch, control.VelocityFromTouch);
            }

            if (control.DefaultValueY != 0.0)
            {
                writer.Write(KeyDefaultValueY, control.DefaultValueY);
            }

            if (control.LightsFromCenter)
            {
                writer.Write(KeyLightsFromCenter, control.LightsFromCenter);
            }

            if (control.ShowDetentValues)
            {
                writer.Write(KeyShowDetentValues, control.ShowDetentValues);
            }

            if (!control.Ticks.Show || control.Ticks.Count != 5 || control.Ticks.Unknown != nullptr)
            {
                writer.BeginObject(KeyTicks);
                writer.Write(KeyShow, control.Ticks.Show);
                writer.Write(KeyCount, static_cast<int64_t>(control.Ticks.Count));
                WriteUnknown(writer, control.Ticks.Unknown);
                writer.EndObject();
            }

            if (!control.Image.IsEmpty() || control.Image.Unknown != nullptr)
            {
                writer.BeginObject(KeyPicture);
                writer.Write(KeyFile, control.Image.FileName);
                writer.Write(KeyFit, NameOf(BackgroundFitNames, control.Image.Fit));
                writer.Write(KeyOpacity, control.Image.Opacity);
                writer.Write(KeyLoops, control.Image.Loops);
                writer.Write(KeyZoom, control.Image.Zoom);
                writer.Write(KeyCenterX, control.Image.CenterX);
                writer.Write(KeyCenterY, control.Image.CenterY);
                writer.Write(KeyTint, control.Image.TintColor);
                writer.Write(KeyTintStrength, control.Image.TintStrength);

                // Only when changed, so a still picture's entry stays as short as it always was.
                if (control.Image.VideoStartSeconds > 0.0)
                {
                    writer.Write(KeyStartSeconds, control.Image.VideoStartSeconds);
                }

                if (control.Image.VideoEndSeconds > 0.0)
                {
                    writer.Write(KeyEndSeconds, control.Image.VideoEndSeconds);
                }

                if (!control.Image.AutoPlays)
                {
                    writer.Write(KeyAutoPlays, false);
                }

                if (control.Image.ClickToPlay)
                {
                    writer.Write(KeyClickToPlay, true);
                }

                if (control.Image.ShowsScrubber)
                {
                    writer.Write(KeyShowsScrubber, true);
                }

                WriteUnknown(writer, control.Image.Unknown);
                writer.EndObject();
            }

            if (control.Kind == ControlKind::PianoKeyboard || control.Keyboard.Unknown != nullptr)
            {
                writer.BeginObject(KeyKeyboard);
                writer.Write(KeyKeyCount, static_cast<int64_t>(control.Keyboard.KeyCount));
                writer.Write(KeyLowestNote, static_cast<int64_t>(control.Keyboard.LowestNote));
                writer.Write(KeyWhiteKeyColor, control.Keyboard.WhiteKeyColor);
                writer.Write(KeyBlackKeyColor, control.Keyboard.BlackKeyColor);
                writer.Write(KeyPressedKeyColor, control.Keyboard.PressedKeyColor);
                writer.Write(KeyShowNoteNames, control.Keyboard.ShowNoteNames);
                writer.Write(KeyVelocityFromKeyPosition, control.Keyboard.VelocityFromKeyPosition);
                WriteUnknown(writer, control.Keyboard.Unknown);
                writer.EndObject();
            }

            if (control.Kind == ControlKind::BeatClock || control.Clock.Unknown != nullptr)
            {
                writer.BeginObject(KeyClock);
                writer.Write(KeyBeatsPerMinute, control.Clock.BeatsPerMinute);
                writer.Write(KeyTempoControl, control.Clock.TempoControlId);
                writer.Write(KeyLowestBeatsPerMinute, control.Clock.LowestBeatsPerMinute);
                writer.Write(KeyHighestBeatsPerMinute, control.Clock.HighestBeatsPerMinute);
                writer.Write(KeyStartsRunning, control.Clock.StartsRunning);
                writer.Write(KeySendsTransport, control.Clock.SendsTransport);
                WriteUnknown(writer, control.Clock.Unknown);
                writer.EndObject();
            }

            if (control.Kind == ControlKind::Lfo || control.Lfo.Unknown != nullptr)
            {
                writer.BeginObject(KeyLfo);
                writer.Write(KeyWave, NameOf(LfoWaveNames, control.Lfo.Wave));
                writer.Write(KeyBeatsPerCycle, control.Lfo.BeatsPerCycle);
                writer.Write(KeyLowest, control.Lfo.Lowest);
                writer.Write(KeyHighest, control.Lfo.Highest);
                writer.Write(KeyUpdateMilliseconds, static_cast<int64_t>(control.Lfo.UpdateIntervalMilliseconds));
                writer.Write(KeyLatching, control.Lfo.Latching);
                writer.Write(KeyStartsRunning, control.Lfo.StartsRunning);
                writer.Write(KeyReturnsToRestWhenStopped, control.Lfo.ReturnsToRestWhenStopped);
                WriteUnknown(writer, control.Lfo.Unknown);
                writer.EndObject();
            }

            if (control.Kind == ControlKind::Turntable || control.Turntable.Unknown != nullptr)
            {
                writer.BeginObject(KeyTurntable);
                writer.Write(KeyDegreesForFullRange, control.Turntable.DegreesForFullRange);
                writer.Write(KeyShowsGrip, control.Turntable.ShowsGrip);
                WriteUnknown(writer, control.Turntable.Unknown);
                writer.EndObject();
            }

            if (control.Kind == ControlKind::Line || control.Line.Unknown != nullptr)
            {
                writer.BeginObject(KeyLine);
                writer.Write(KeyThickness, control.Line.Thickness);
                writer.Write(KeyColor, control.Line.Color);
                writer.Write(KeyEnds, NameOf(LineEndsNames, control.Line.Ends));
                WriteUnknown(writer, control.Line.Unknown);
                writer.EndObject();
            }

            if (control.Kind == ControlKind::Switch || !control.Switch.Positions.empty() || control.Switch.Unknown != nullptr)
            {
                writer.BeginObject(KeySwitch);
                writer.BeginArray(KeyPositions);

                for (auto const& position : control.Switch.Positions)
                {
                    writer.WriteArrayString(position);
                }

                writer.EndArray();

                if (control.Switch.Picks != SwitchPicks::Nothing)
                {
                    writer.Write(KeyPicks, NameOf(SwitchPicksNames, control.Switch.Picks));
                }

                // Kept while the switch picks something else, so picking scales again gets them back.
                if (control.Switch.Picks == SwitchPicks::Scale || !control.Switch.Scales.empty())
                {
                    writer.BeginArray(KeyScales);

                    for (auto const scale : control.Switch.Scales)
                    {
                        writer.WriteArrayString(NameOf(ScaleNames, scale));
                    }

                    writer.EndArray();
                }

                WriteTargets(writer, control.Switch.Targets);
                WriteUnknown(writer, control.Switch.Unknown);
                writer.EndObject();
            }

            if (control.Kind == ControlKind::Steps || !control.Steps.Pattern.empty() || control.Steps.Unknown != nullptr)
            {
                auto const& steps = control.Steps;

                writer.BeginObject(KeySequencer);
                writer.BeginArray(KeyPattern);

                for (auto const& step : steps.Pattern)
                {
                    writer.BeginObject();
                    writer.Write(KeyOn, step.On);
                    writer.Write(KeyNote, static_cast<int64_t>(step.Note));
                    writer.Write(KeyVelocity, step.Velocity);
                    WriteUnknown(writer, step.Unknown);
                    writer.EndObject();
                }

                writer.EndArray();
                writer.Write(KeyStepsPerBeat, steps.StepsPerBeat);
                writer.Write(KeyGate, steps.Gate);
                writer.Write(KeySwing, steps.Swing);
                writer.Write(KeyDirection, NameOf(StepDirectionNames, steps.Direction));
                writer.Write(KeyLatching, steps.Latching);
                writer.Write(KeyStartsRunning, steps.StartsRunning);
                WriteUnknown(writer, steps.Unknown);
                writer.EndObject();
            }

            if (control.Kind == ControlKind::NotePads ||
                control.Kind == ControlKind::HexPads ||
                control.Pads.Unknown != nullptr)
            {
                auto const& pads = control.Pads;

                writer.BeginObject(KeyPads);
                writer.Write(KeyPadCount, static_cast<int64_t>(pads.PadCount));
                writer.Write(KeyPadSize, pads.PadSize);
                writer.Write(KeyStartNote, static_cast<int64_t>(pads.StartNote));
                writer.Write(KeyRightInterval, static_cast<int64_t>(pads.RightInterval));
                writer.Write(KeyRowInterval, static_cast<int64_t>(pads.RowInterval));
                writer.Write(KeyMusicalKey, NameOf(KeyRootNames, pads.KeyRoot));
                writer.Write(KeyScale, NameOf(ScaleNames, pads.Scale));
                writer.Write(KeyPadNotes, NameOf(PadNotesNames, pads.Notes));
                writer.Write(KeyRightSteps, static_cast<int64_t>(pads.RightSteps));
                writer.Write(KeyRowSteps, static_cast<int64_t>(pads.RowSteps));
                writer.Write(KeyNoteNames, NameOf(NoteNamesNames, pads.NoteNames));
                writer.Write(KeyNoteNameSize, pads.NoteNameSize);
                writer.Write(KeyRootColor, pads.RootColor);
                writer.Write(KeyInKeyColor, pads.InKeyColor);
                writer.Write(KeyOutOfKeyColor, pads.OutOfKeyColor);
                writer.Write(KeyPressedColor, pads.PressedColor);
                writer.Write(KeyGlide, NameOf(GlideNames, pads.Glide));
                writer.Write(KeyBendRange, static_cast<int64_t>(pads.BendRangeSemitones));

                // Only written when they say something, so an older build reads a flowing grid
                // exactly as it always did.
                if (pads.Arrangement != PadArrangement::Flow)
                {
                    writer.Write(KeyArrangement, NameOf(PadArrangementNames, pads.Arrangement));
                    writer.Write(KeyRows, static_cast<int64_t>(pads.Rows));
                    writer.Write(KeyPadsPerRow, static_cast<int64_t>(pads.PadsPerRow));
                }

                if (pads.HighlightHeld)
                {
                    writer.Write(KeyHighlightHeld, true);
                }

                WriteUnknown(writer, pads.Unknown);
                writer.EndObject();
            }

            if (control.Kind == ControlKind::Fretboard || control.Fretboard.Unknown != nullptr)
            {
                auto const& fretboard = control.Fretboard;

                writer.BeginObject(KeyFretboard);
                writer.Write(KeyTuning, NameOf(FretTuningNames, fretboard.Tuning));
                writer.BeginArray(KeyStrings);

                for (auto const& string : fretboard.Strings)
                {
                    writer.BeginObject();
                    writer.Write(KeyNote, static_cast<int64_t>(string.Note));

                    if (string.StartFret != 0)
                    {
                        writer.Write(KeyStartFret, static_cast<int64_t>(string.StartFret));
                    }

                    WriteUnknown(writer, string.Unknown);
                    writer.EndObject();
                }

                writer.EndArray();
                writer.Write(KeyFrets, static_cast<int64_t>(fretboard.Frets));
                writer.Write(KeyFirstFret, static_cast<int64_t>(fretboard.FirstFret));
                writer.Write(KeyLastFret, static_cast<int64_t>(fretboard.LastFret));
                writer.Write(KeyCapo, static_cast<int64_t>(fretboard.Capo));
                writer.Write(KeyStrumSide, NameOf(StrumSideNames, fretboard.Strum));
                writer.Write(KeyPlayMode, NameOf(FretPlayModeNames, fretboard.Play));
                writer.Write(KeySustain, NameOf(FretSustainNames, fretboard.Sustain));
                writer.Write(KeyMusicalKey, NameOf(KeyRootNames, fretboard.KeyRoot));
                writer.Write(KeyScale, NameOf(ScaleNames, fretboard.Scale));
                writer.Write(KeyOutOfKeyFrets, NameOf(OutOfKeyFretsNames, fretboard.OutOfKey));
                writer.Write(KeyBendRange, static_cast<int64_t>(fretboard.BendRangeSemitones));
                writer.Write(KeySlide, NameOf(FretSlideNames, fretboard.Slide));
                writer.Write(KeyHammerOns, fretboard.HammerOns);
                writer.Write(KeyOutput, NameOf(FretOutputNames, fretboard.Output));
                WriteUnknown(writer, fretboard.Unknown);
                writer.EndObject();
            }

            if (control.Readout.Source != ReadoutSource::Value ||
                !control.Readout.Targets.AllGrids ||
                control.Readout.Unknown != nullptr)
            {
                writer.BeginObject(KeyReadout);
                writer.Write(KeySource, NameOf(ReadoutSourceNames, control.Readout.Source));
                WriteTargets(writer, control.Readout.Targets);
                WriteUnknown(writer, control.Readout.Unknown);
                writer.EndObject();
            }

            writer.BeginArray(KeyMessages);

            for (auto const& message : control.Messages)
            {
                writer.BeginObject();
                WriteMessage(writer, message);
                writer.EndObject();
            }

            writer.EndArray();

            if (control.Feedback.Kind == MessageKind::Unrecognized)
            {
                if (control.Feedback.Original != nullptr)
                {
                    writer.BeginObject(KeyFeedback);
                    WriteUnknown(writer, control.Feedback.Original);
                    writer.EndObject();
                }
            }
            else if (control.Feedback.Enabled || control.Feedback.Unknown != nullptr)
            {
                writer.BeginObject(KeyFeedback);
                writer.Write(KeyEnabled, control.Feedback.Enabled);
                writer.Write(KeyMode, NameOf(FeedbackModeNames, control.Feedback.Mode));
                writer.Write(KeyKind, NameOf(MessageKindNames, control.Feedback.Kind));
                writer.Write(KeyDevice, control.Feedback.DeviceName);
                writer.Write(KeyGroup, static_cast<int64_t>(control.Feedback.GroupIndex));
                writer.Write(KeyChannel, static_cast<int64_t>(control.Feedback.ChannelIndex));
                writer.Write(KeyNumber, static_cast<int64_t>(control.Feedback.Number));
                writer.Write(KeyMatchesChannel, control.Feedback.MatchesChannel);
                writer.Write(KeyTempoControl, control.Feedback.TempoControlId);
                writer.Write(KeyHoldMilliseconds, static_cast<int64_t>(control.Feedback.HoldMilliseconds));
                WriteUnknown(writer, control.Feedback.Unknown);
                writer.EndObject();
            }

            WriteUnknown(writer, control.Unknown);

            writer.EndObject();
        }
    }

    _Use_decl_annotations_
    std::wstring WriteLayoutToJson(LayoutDocument const& document) noexcept
    {
        try
        {
            JsonTextWriter writer{};

            writer.BeginObject();

            // Spelled out as a view: a bare array of wchar_t converts to bool before it converts
            // to a string view, and every layout file used to say "_comment": true.
            writer.Write(KeyComment, std::wstring_view{ CommentText });
            writer.Write(KeyFileVersion, static_cast<int64_t>(document.FileVersion));
            writer.Write(KeyName, document.Name);
            writer.Write(KeyDescription, document.Description);

            if (document.Provenance.has_value() && !document.Provenance->IsEmpty())
            {
                writer.WriteRaw(midiapp::ProvenanceKey, midiapp::ProvenanceToJsonText(*document.Provenance, writer.Depth()));
            }

            writer.Write(KeyCreated, document.CreatedTimestamp);
            writer.Write(KeyModified, document.ModifiedTimestamp);
            writer.Write(KeyPageWidth, static_cast<int64_t>(document.PageWidth));
            writer.Write(KeyPageHeight, static_cast<int64_t>(document.PageHeight));
            writer.Write(KeyCanvasWidth, static_cast<int64_t>(document.CanvasWidth));
            writer.Write(KeyCanvasHeight, static_cast<int64_t>(document.CanvasHeight));
            writer.Write(KeyTheme, document.ThemeName);

            if (document.HasOwnTheme)
            {
                writer.BeginObject(KeyThemeColors);
                WriteThemeBody(writer, document.OwnTheme);
                writer.EndObject();
            }

            if (!document.BackgroundImage.empty())
            {
                writer.Write(KeyBackgroundImage, document.BackgroundImage);
                writer.Write(KeyBackgroundFit, NameOf(BackgroundFitNames, document.BackgroundFitMode));
                writer.Write(KeyBackgroundOpacity, document.BackgroundOpacity);
            }
            writer.Write(KeyScaleMode, NameOf(ScaleModeNames, document.Scale));
            writer.Write(KeyCustomScalePercent, document.CustomScalePercent);
            writer.Write(KeyCornerButton, NameOf(CornerNames, document.FullScreenButtonCorner));
            writer.Write(KeySuppressStartup, document.SuppressAllStartupValues);
            writer.Write(KeyVirtualDevice, document.PublishesVirtualDevice);

            // Only when on, so a layout that never asked for them writes the file it always did.
            if (document.ToolbarWindow)
            {
                writer.Write(KeyToolbarWindow, document.ToolbarWindow);
            }

            if (document.AlwaysOnTop)
            {
                writer.Write(KeyAlwaysOnTop, document.AlwaysOnTop);
            }

            if (document.SeeThrough)
            {
                writer.Write(KeySeeThrough, document.SeeThrough);
            }

            writer.BeginObject(KeyTempo);
            writer.Write(KeyKind, NameOf(TempoKindNames, document.Tempo.Kind));
            writer.Write(KeyBeatsPerMinute, document.Tempo.BeatsPerMinute);
            writer.Write(KeyDevice, document.Tempo.DeviceName);
            WriteUnknown(writer, document.Tempo.Unknown);
            writer.EndObject();

            WriteRemoteControl(writer, KeyRemoteControl, document.Remote);

            writer.BeginArray(KeyDevices);

            for (auto const& device : document.Devices)
            {
                writer.BeginObject();
                writer.Write(KeyName, device.Name);
                writer.WriteRaw(KeyMatch, CanonicalJson(midiapp::MatchToJson(device.Match), writer.Depth()));
                writer.Write(KeyMatchMode, NameOf(MatchModeNames, device.MatchMode));

                if (!device.UnrecognizedProtocol.empty())
                {
                    writer.Write(KeyProtocol, device.UnrecognizedProtocol);
                }
                else if (device.Protocol != DeviceProtocol::Midi2)
                {
                    writer.Write(KeyProtocol, NameOf(DeviceProtocolNames, device.Protocol));
                }

                WriteUnknown(writer, device.Unknown);
                writer.EndObject();
            }

            writer.EndArray();

            writer.BeginArray(KeyPages);

            for (auto const& page : document.Pages)
            {
                writer.BeginObject();
                writer.Write(KeyId, page.Id);
                writer.Write(KeyName, page.Name);
                writer.Write(KeyHueSlot, static_cast<int64_t>(page.HueSlot));
                writer.Write(KeySharedBand, page.IsSharedBand);

                if (!page.OpenSequenceName.empty())
                {
                    writer.Write(KeyOpenSequence, page.OpenSequenceName);
                }

                writer.BeginArray(KeyControls);

                for (auto const& control : page.Controls)
                {
                    WriteControl(writer, control);
                }

                writer.EndArray();

                // Only groups that still have a control on the page and something to say. A
                // layout with no named groups writes no list, so older files come back unchanged.
                std::vector<ControlGroup const*> groups{};

                for (auto const& group : page.Groups)
                {
                    auto const inUse = std::any_of(page.Controls.begin(), page.Controls.end(),
                        [&group](Control const& control) { return control.GroupId == group.Id; });

                    if (inUse && !group.Id.empty() && (!group.Name.empty() || group.Unknown != nullptr))
                    {
                        groups.push_back(&group);
                    }
                }

                if (!groups.empty())
                {
                    writer.BeginArray(KeyControlGroups);

                    for (auto const* const group : groups)
                    {
                        writer.BeginObject();
                        writer.Write(KeyId, group->Id);
                        writer.Write(KeyName, group->Name);
                        WriteUnknown(writer, group->Unknown);
                        writer.EndObject();
                    }

                    writer.EndArray();
                }

                WriteUnknown(writer, page.Unknown);
                writer.EndObject();
            }

            writer.EndArray();

            writer.BeginArray(KeySequences);

            for (auto const& sequence : document.Sequences)
            {
                writer.BeginObject();
                writer.Write(KeyName, sequence.Name);
                writer.Write(KeyMode, NameOf(RunModeNames, sequence.Mode));

                writer.BeginArray(KeySteps);

                for (auto const& step : sequence.Steps)
                {
                    writer.BeginObject();
                    writer.Write(KeyKind, step.UnrecognizedKind.empty()
                        ? NameOf(StepKindNames, step.Kind)
                        : step.UnrecognizedKind);

                    if (step.Kind == SequenceStepKind::SendMidiMessage ||
                        step.Kind == SequenceStepKind::SendSystemExclusive ||
                        step.Kind == SequenceStepKind::GoToPage)
                    {
                        writer.BeginObject(KeyMessage);
                        WriteMessage(writer, step.Message);
                        writer.EndObject();
                    }

                    if (step.Kind == SequenceStepKind::Wait)
                    {
                        writer.Write(KeyWaitMilliseconds, static_cast<int64_t>(step.WaitMilliseconds));
                    }

                    if (step.Kind == SequenceStepKind::SendMidiMessage &&
                        step.Message.Kind == MessageKind::Note)
                    {
                        writer.Write(KeyDurationMilliseconds, static_cast<int64_t>(step.DurationMilliseconds));
                    }

                    if (step.Kind == SequenceStepKind::RepeatBlockStart)
                    {
                        writer.Write(KeyRepeatCount, static_cast<int64_t>(step.RepeatCount));
                    }

                    if (step.Kind == SequenceStepKind::SetControlValue)
                    {
                        writer.Write(KeyTargetControl, step.TargetControlId);
                        writer.Write(KeyTargetValue, step.TargetValue);
                    }

                    WriteUnknown(writer, step.Unknown);
                    writer.EndObject();
                }

                writer.EndArray();

                WriteUnknown(writer, sequence.Unknown);
                writer.EndObject();
            }

            writer.EndArray();

            WriteUnknown(writer, document.Unknown);

            writer.EndObject();

            return writer.Text() + L"\n";
        }
        catch (...)
        {
            return {};
        }
    }

    // ---- names shared with RemoteControlFile.cpp ----

    namespace
    {
        template <typename TEnum, size_t N>
        bool TryValueOf(
            _In_ EnumName<TEnum> const (&table)[N],
            _In_ std::wstring_view name,
            _Out_ TEnum& value) noexcept
        {
            for (auto const& entry : table)
            {
                if (entry.Name == name)
                {
                    value = entry.Value;
                    return true;
                }
            }

            value = table[0].Value;
            return false;
        }
    }

    _Use_decl_annotations_
    std::wstring_view MessageKindFileName(MessageKind kind) noexcept
    {
        return NameOf(MessageKindNames, kind);
    }

    _Use_decl_annotations_
    bool TryReadMessageKindName(std::wstring_view name, MessageKind& kind) noexcept
    {
        return TryValueOf(MessageKindNames, name, kind);
    }

    _Use_decl_annotations_
    std::wstring_view PadGridFunctionFileName(PadGridFunction function) noexcept
    {
        return NameOf(PadGridFunctionNames, function);
    }

    _Use_decl_annotations_
    bool TryReadPadGridFunctionName(std::wstring_view name, PadGridFunction& function) noexcept
    {
        return TryValueOf(PadGridFunctionNames, name, function);
    }

    _Use_decl_annotations_
    std::wstring_view ScaleFileName(MusicalScale scale) noexcept
    {
        return NameOf(ScaleNames, scale);
    }

    _Use_decl_annotations_
    bool TryReadScaleName(std::wstring_view name, MusicalScale& scale) noexcept
    {
        return TryValueOf(ScaleNames, name, scale);
    }

    _Use_decl_annotations_
    std::wstring_view KeyRootFileName(int32_t root) noexcept
    {
        return root >= 0 && root <= 11 ? NameOf(KeyRootNames, root) : std::wstring_view{ L"c" };
    }

    _Use_decl_annotations_
    bool TryReadKeyRootName(std::wstring_view name, int32_t& root) noexcept
    {
        return TryValueOf(KeyRootNames, name, root) && root >= 0 && root <= 11;
    }
}
