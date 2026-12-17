// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <cstddef>

namespace testalloc
{
    // Counts the times operator new is called on this thread while it's alive, for tests of code
    // that must never allocate. Every other allocation in the test DLL goes through as usual.
    class CountedAllocations
    {
    public:
        CountedAllocations() noexcept;
        ~CountedAllocations() noexcept;

        CountedAllocations(CountedAllocations const&) = delete;
        CountedAllocations& operator=(CountedAllocations const&) = delete;

        size_t Count() const noexcept;

    private:
        size_t m_before{ 0 };
    };
}
