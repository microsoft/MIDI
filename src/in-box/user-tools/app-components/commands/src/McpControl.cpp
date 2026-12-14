// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "McpControl.h"
#include <stdexcept>

namespace commandkit::mcp
{
    _Use_decl_annotations_
    bool ControlOwner::Start(std::function<std::shared_ptr<ControlLease>()> acquire, std::function<void()> reload)
    {
        if (m_started || m_closed || !acquire || !reload) { throw std::logic_error("Invalid MCP control acquisition."); }
        m_started = true;
        auto lease = acquire();
        if (m_closed) { return false; }
        m_lease = std::move(lease);
        if (!m_lease) { return false; }
        Run(std::move(reload));
        return Owns();
    }

    bool ControlOwner::Owns() const noexcept { return !m_closed && static_cast<bool>(m_lease); }

    _Use_decl_annotations_
    void ControlOwner::Run(std::function<void()> action) const
    {
        auto const lease = m_lease;
        if (m_closed || !lease || !action) { throw std::logic_error("This instance does not own MCP controls."); }
        // A reentrant close must not admit another writer until this action returns.
        action();
    }

    void ControlOwner::Close() noexcept
    {
        m_closed = true;
        m_lease.reset();
    }
}
