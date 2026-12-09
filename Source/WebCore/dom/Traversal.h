/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2000 Frederik Holljen (frederik.holljen@hig.no)
 * Copyright (C) 2001 Peter Kelly (pmk@post.com)
 * Copyright (C) 2006 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include <WebCore/ExceptionOr.h>
#include <WebCore/GCMember.h>
#include <WebCore/Node.h>
#include <WebCore/NodeFilter.h>
#include <wtf/RefPtr.h>

namespace WebCore {

// Base of TreeWalker and NodeIterator, which are GC allocated (GC DOM Phase 2). The owner is
// the GC object this base is part of; it traces the root through visitGCMembers().
class NodeIteratorBase {
public:
    Node& root() LIFETIME_BOUND { return *m_root; }
    const Node& root() const LIFETIME_BOUND { return *m_root; }

    unsigned whatToShow() const { return m_whatToShow; }
    NodeFilter* filter() const LIFETIME_BOUND { return m_filter.get(); }

protected:
    NodeIteratorBase(GCOwner, Node&, unsigned whatToShow, RefPtr<NodeFilter>&&);

    // GC thread. The filter is a JS callback; its opaque root is added by the wrapper's custom
    // mark function, as before.
    template<typename Visitor> void visitGCMembers(Visitor& visitor, GCOwner owner) const { m_root.visit(visitor, owner); }
    ExceptionOr<unsigned short> acceptNode(Node& node)
    {
        // https://dom.spec.whatwg.org/#concept-node-filter
        if (!m_filter)
            return matchesWhatToShow(node) ? NodeFilter::FILTER_ACCEPT : NodeFilter::FILTER_SKIP;
        return acceptNodeSlowCase(node);
    }

    bool matchesWhatToShow(const Node& node) const
    {
        unsigned nodeMask = 1 << (std::to_underlying(node.nodeType()) - 1);
        return nodeMask & m_whatToShow;
    }

private:
    ExceptionOr<unsigned short> acceptNodeSlowCase(Node&);

    GCMember<Node> m_root; // Set once, in the constructor.
    const RefPtr<NodeFilter> m_filter;
    unsigned m_whatToShow;
    bool m_isActive { false };
};

} // namespace WebCore
