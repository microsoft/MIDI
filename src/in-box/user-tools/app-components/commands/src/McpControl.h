// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <sal.h>
#include <functional>
#include <memory>

namespace commandkit::mcp
{
    class ControlLease
    {
    public:
        virtual ~ControlLease() = default;
    protected:
        ControlLease() = default;
    };

    // One acquisition attempt per app instance. Keep the lease even while access is off.
    class ControlOwner
    {
    public:
        ControlOwner() = default;
        ControlOwner(_In_ ControlOwner const&) = delete;
        ControlOwner& operator=(_In_ ControlOwner const&) = delete;
        bool Start(_In_ std::function<std::shared_ptr<ControlLease>()> acquire,
            _In_ std::function<void()> reload);
        bool Owns() const noexcept;
        void Run(_In_ std::function<void()> action) const;
        void Close() noexcept;
    private:
        bool m_started{}, m_closed{};
        std::shared_ptr<ControlLease> m_lease;
    };
}
