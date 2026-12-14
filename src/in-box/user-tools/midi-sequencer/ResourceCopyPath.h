// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <cstddef>
#include <sal.h>

namespace midisequencer
{
    class ResourceCopyPath
    {
    public:
        enum class Status { Ready, Cycle, DepthLimit };
        static constexpr size_t MaximumDepth = 64;

        constexpr ResourceCopyPath(_In_ void const* identity, _In_opt_ ResourceCopyPath const* parent = nullptr) noexcept
            : m_identity(identity), m_parent(parent), m_depth(parent ? parent->m_depth + 1 : 1) {}

        constexpr Status Check() const noexcept
        {
            if (m_depth > MaximumDepth) { return Status::DepthLimit; }
            for (auto ancestor = m_parent; ancestor; ancestor = ancestor->m_parent)
            {
                if (ancestor->m_identity == m_identity) { return Status::Cycle; }
            }
            return Status::Ready;
        }

    private:
        // Stack-local immutable links need no visited-set cleanup when a copy throws.
        void const* const m_identity;
        ResourceCopyPath const* const m_parent;
        size_t const m_depth;
    };
}
