// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The test DLL's own operator new and delete. They do what the C runtime's do, with malloc and
// free, and count each new on a thread that's counting. Only the plain forms are replaced: the
// nothrow forms call these, and the aligned forms keep the runtime's own pair.

#include "CountedAllocations.h"

#include <cstdlib>
#include <new>

namespace
{
    thread_local bool t_counting{ false };
    thread_local size_t t_allocations{ 0 };

    void* Allocate(_In_ std::size_t size)
    {
        if (t_counting)
        {
            ++t_allocations;
        }

        for (;;)
        {
            if (auto* const block = std::malloc(size == 0 ? 1 : size))
            {
                return block;
            }

            auto const handler = std::get_new_handler();

            if (handler == nullptr)
            {
                throw std::bad_alloc{};
            }

            handler();
        }
    }
}

void* operator new(_In_ std::size_t size)
{
    return Allocate(size);
}

void* operator new[](_In_ std::size_t size)
{
    return Allocate(size);
}

void operator delete(_In_opt_ void* block) noexcept
{
    std::free(block);
}

void operator delete[](_In_opt_ void* block) noexcept
{
    std::free(block);
}

void operator delete(_In_opt_ void* block, std::size_t) noexcept
{
    std::free(block);
}

void operator delete[](_In_opt_ void* block, std::size_t) noexcept
{
    std::free(block);
}

namespace testalloc
{
    CountedAllocations::CountedAllocations() noexcept :
        m_before{ t_allocations }
    {
        t_counting = true;
    }

    CountedAllocations::~CountedAllocations() noexcept
    {
        t_counting = false;
    }

    size_t CountedAllocations::Count() const noexcept
    {
        return t_allocations - m_before;
    }
}
