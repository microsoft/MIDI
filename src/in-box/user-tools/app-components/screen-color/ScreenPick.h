// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <windows.h>
#include <windowsx.h>
#include <cstdint>
#include <optional>

#pragma comment(lib, "gdi32.lib")

namespace screencolor::detail
{
    inline std::optional<uint32_t> ReadPixel(_In_ HDC dc, _In_ DWORD messagePosition) noexcept
    {
        // GetMessagePos packs signed screen coordinates, not offsets from the primary display.
        auto pixel = GetPixel(dc, GET_X_LPARAM(messagePosition), GET_Y_LPARAM(messagePosition));
        if (pixel == CLR_INVALID) { return std::nullopt; }
        return 0xFF000000u | (uint32_t{ GetRValue(pixel) } << 16) | (uint32_t{ GetGValue(pixel) } << 8) | GetBValue(pixel);
    }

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
