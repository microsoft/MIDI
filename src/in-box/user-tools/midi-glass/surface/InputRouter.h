// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "SurfaceRenderer.h"
#include "InputRules.h"
#include "StringVoices.h"

namespace glass
{
    // What a finger on a pad grid did.
    enum class PadTouchPhase
    {
        Down = 0,
        Move = 1,
        Up = 2,
    };

    // One finger on a pad grid. Touch is the pointer, so two fingers are two notes. Note is the
    // pad under it, and pitch is the pitch under it in semitones, which only a note that bends to
    // follow the finger listens to.
    struct PadTouch
    {
        PadTouchPhase Phase{ PadTouchPhase::Down };
        uint32_t Touch{ 0 };
        int32_t Note{ -1 };
        double Velocity{ 1.0 };
        double Pitch{ 0.0 };
    };

    // Pointer, pen and touch to a control to a value.
    //
    // Handlers are attached to each control element rather than to the page, so XAML routes the
    // press and per-pointer capture keeps each finger on the control it landed on. That is what
    // gives multi-touch - two fingers on two faders, which is the entire point of the product -
    // without the surface ever having to treat two pointers as a gesture.
    //
    // Everything here runs on the UI thread and calls straight back out, because the message is
    // built and sent in the pointer handler. Queuing it to a render tick would turn a quarter of
    // a millisecond into as much as seventeen, measured, for nothing.
    class InputRouter
    {
    public:
        // A continuous control moved. Final is set on the last event of a gesture, which is what
        // lets a throttled control finish on the value the finger left it at.
        std::function<void(size_t itemIndex, double value, bool isFinal)> ValueChanged{};

        // A button or a pad went down or came up, and a toggle changed state. Velocity is how
        // hard it was hit, which is 1.0 for everything that does not measure it.
        std::function<void(size_t itemIndex, bool isOn, double velocity)> Switched{};

        // A switch landed on a different position. Raised just before ValueChanged reports the
        // new value, and never for a finger that moves without leaving its position.
        std::function<void(size_t itemIndex, double fromValue, double toValue)> SwitchMoved{};

        // The other axis of a two axis control. Separate from ValueChanged so every control
        // that only has one value pays nothing for the ones that have two.
        std::function<void(size_t itemIndex, double value, bool isFinal)> ValueYChanged{};

        // A key on a piano keyboard went down or came up, with how hard it was hit. Key is
        // counted from the leftmost drawn, not from note zero.
        std::function<void(size_t itemIndex, int32_t key, double velocity, bool isDown)> KeyChanged{};

        // A finger landed on a pad grid, moved on it, or came off it. Unlike every other control,
        // a pad grid takes a finger per pad, because a chord is several fingers on one control.
        std::function<void(size_t itemIndex, PadTouch const& touch)> PadTouched{};

        // A finger on a fretboard's strings or a strum across them (InputRouterStrings.cpp).
        std::function<void(size_t itemIndex, FretTouch const& touch)> FretTouched{};

        // A finger dragged a fretboard's neck strip, so the frets showing start at this fret.
        std::function<void(size_t itemIndex, int32_t firstFret)> NeckMoved{};

        // Where the nearest stop is, or the position unchanged. The engine owns the stops; the
        // surface only has to put the finger on one.
        std::function<double(size_t itemIndex, double position)> Snap{};

        // Touched and released, for the bloom.
        std::function<void(size_t itemIndex, bool isTouched)> TouchChanged{};

        void Attach(_In_ SurfaceRenderer& renderer);
        void Detach();

        // Nothing is left held when a window closes or a page changes.
        void ReleaseAll();

        // The pads under every grid again, after a picked key changed what they play. A finger
        // already down keeps its pad, and the note it is holding until it lifts.
        void RefreshPadGrids() noexcept;

        bool IsAnythingHeld() const noexcept { return m_heldCount > 0; }

        // Every finger on one control lets go, the way it would if it lifted, so whatever the
        // control was holding ends. For a control a rule just turned off or hid
        // (SurfaceRemoteState.cpp).
        void ReleaseItem(_In_ size_t itemIndex);

    private:
        // Ten fingers on one grid. A pen or a mouse is one more pointer, and a hand has five.
        static constexpr size_t MaximumPadFingers = 10;

        struct Binding
        {
            GlassControlElement Element{ nullptr };
            size_t ItemIndex{ 0 };
            ControlKind Kind{ ControlKind::Knob };

            xaml::Input::PointerEventHandler PressedHandler{ nullptr };
            xaml::Input::PointerEventHandler MovedHandler{ nullptr };
            xaml::Input::PointerEventHandler ReleasedHandler{ nullptr };
            xaml::Input::PointerEventHandler CaptureLostHandler{ nullptr };

            winrt::event_token PressedToken{};
            winrt::event_token MovedToken{};
            winrt::event_token ReleasedToken{};
            winrt::event_token CaptureLostToken{};

            // 0 means nothing is holding this control. A second finger on a control somebody is
            // already using is ignored rather than fought over.
            uint32_t PointerId{ 0 };

            // Where it goes when the finger comes off, and whether it goes there at all.
            bool ReturnsToRest{ false };
            double RestValue{ 0.0 };
            double RestValueY{ 0.0 };

            double StartValue{ 0.0 };
            double StartValueY{ 0.0 };
            double StartY{ 0.0 };
            double StartX{ 0.0 };
            double Value{ 0.0 };
            double ValueY{ 0.0 };

            // What a touch away from the value does on a fader, a ribbon or a pad. In catch, how
            // far from the value the finger landed, and whether it has reached the value since.
            PickupMode Pickup{ PickupMode::Jump };
            double CatchOffset{ 0.0 };
            double CatchOffsetY{ 0.0 };
            bool Caught{ true };
            bool CaughtY{ true };

            // A platter, or a knob turned round and round: where the finger is on its face, and
            // how far it has pushed it round since it landed.
            double StartAngle{ 0.0 };
            double TurnedDegrees{ 0.0 };
            double TurnDegreesForFullRange{ 180.0 };

            // False while the finger is too near a knob's middle for its angle to mean anything.
            bool TurnAnchored{ false };

            // A switch: how many slices its face is cut into.
            int32_t SwitchPositions{ 0 };

            // Which way a finger drags this control up. Knobs only.
            DragAxis Drag{ DragAxis::Vertical };

            // A pad that takes its velocity from how hard it was hit.
            bool VelocityFromTouch{ false };

            // A finger dragging a video's bar, rather than doing anything a control does.
            bool Scrubbing{ false };

            // Whether a press has to be held or latches. Per control rather than per kind,
            // because an LFO is one or the other depending on what the customer asked for.
            bool Momentary{ false };
            bool Toggling{ false };

            // A copy rather than a pointer into the document, because the document can be
            // edited underneath a gesture and a keyboard has to keep playing the key it started.
            KeyboardSpec Keyboard{};

            int32_t PressedKey{ -1 };

            // A pad grid: what it plays, where its pads were drawn, and which pad each finger
            // on it is holding. Copies for the same reason as the keyboard.
            bool PlaysPads{ false };
            PadGridSpec PadGrid{};
            PadGridLayout PadLayout{};

            struct PadFinger
            {
                uint32_t PointerId{ 0 };
                int32_t Cell{ -1 };
            };

            std::array<PadFinger, MaximumPadFingers> PadFingers{};
            size_t PadFingerCount{ 0 };

            // A fretboard: what it plays, where it was drawn, and what each finger on it is
            // doing. Copies for the same reason as the pad grid's.
            bool PlaysStrings{ false };
            FretboardSpec FretSpec{};
            FretboardLayout FretLayout{};

            struct FretFinger
            {
                uint32_t PointerId{ 0 };
                FretRegion Region{ FretRegion::None };

                // A finger fretting: its string and fret, and where it landed across the string.
                int32_t String{ -1 };
                int32_t Fret{ 0 };
                double StartY{ 0.0 };
                double Across{ 0.0 };

                // A finger strumming: where it was last, and when, in microseconds.
                double LastY{ 0.0 };
                uint64_t LastTime{ 0 };

                // A finger on the neck strip: the first fret it last asked for.
                int32_t NeckFirst{ -1 };
            };

            std::array<FretFinger, MaximumPadFingers> FretFingers{};
        };

        void OnPressed(_In_ size_t index, _In_ xaml::Input::PointerRoutedEventArgs const& args);
        void OnMoved(_In_ size_t index, _In_ xaml::Input::PointerRoutedEventArgs const& args);
        void OnReleased(_In_ size_t index, _In_ xaml::Input::PointerRoutedEventArgs const& args);
        void OnCaptureLost(_In_ size_t index);

        void Publish(_In_ Binding& binding, _In_ double value, _In_ bool isFinal);
        void PublishY(_In_ Binding& binding, _In_ double value, _In_ bool isFinal);

        // A fader, a ribbon or a pad touched and dragged, as its pickup mode says: jump to the
        // finger, wait until the finger reaches the value, or move by as far as the finger does.
        void PressAbsolute(_In_ Binding& binding, _In_ double x, _In_ double y);
        void MoveAbsolute(_In_ Binding& binding, _In_ double x, _In_ double y);

        // A touch anywhere on a keyboard, and the same when it moves: sliding off one key and
        // onto the next releases the first and plays the second, the way a finger dragged along
        // a real keyboard does.
        void TouchKeyboard(
            _In_ Binding& binding,
            _In_ double x,
            _In_ double y,
            _In_ bool down);

        // One finger on a pad grid, landing, moving and lifting. Every finger is tracked on its
        // own, so a finger lifting ends its own note and nobody else's.
        void PressPad(_In_ Binding& binding, _In_ xaml::Input::PointerRoutedEventArgs const& args);
        void MovePad(_In_ Binding& binding, _In_ xaml::Input::PointerRoutedEventArgs const& args);
        void ReleasePad(_In_ Binding& binding, _In_ uint32_t pointerId);

        // The same for a fretboard: a finger fretting a string, sweeping the strum area, or
        // dragging the neck strip.
        void PressFret(_In_ Binding& binding, _In_ xaml::Input::PointerRoutedEventArgs const& args);
        void MoveFret(_In_ Binding& binding, _In_ xaml::Input::PointerRoutedEventArgs const& args);
        void ReleaseFret(_In_ Binding& binding, _In_ uint32_t pointerId);

        // Where the fingers fretting a fretboard are drawn.
        void ShowFretFingers(_In_ Binding const& binding) noexcept;

        // An image control sends nothing. A press on its video's bar scrubs, and a press
        // anywhere else stops or starts the video, if the layout asked for either.
        void PressPicture(_In_ Binding& binding, _In_ xaml::Input::PointerRoutedEventArgs const& args);

        std::vector<Binding> m_bindings{};
        SurfaceRenderer* m_renderer{ nullptr };
        int32_t m_heldCount{ 0 };
    };
}
