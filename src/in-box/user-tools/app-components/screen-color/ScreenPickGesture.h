// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

namespace screencolor::detail
{
    // The click that opens the eyedropper is not a selection. Require a fresh press and
    // release, and disarm before sampling or calling out to a setting that can rebuild its UI.
    class ScreenPickGesture
    {
    public:
        void Start() noexcept { m_state = State::Ready; }
        void Cancel() noexcept { m_state = State::Idle; }
        void Press() noexcept { if (m_state == State::Ready) { m_state = State::Pressed; } }
        bool Release() noexcept
        {
            if (m_state != State::Pressed) { return false; }
            m_state = State::Idle;
            return true;
        }

    private:
        enum class State { Idle, Ready, Pressed };
        State m_state{ State::Idle };
    };
}
