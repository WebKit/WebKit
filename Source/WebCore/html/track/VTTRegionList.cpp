/*
 * Copyright (C) 2013 Google Inc. All rights reserved.
 * Copyright (C) 2014-2017 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "VTTRegionList.h"

#if ENABLE(VIDEO)

#include "JSVTTRegionList.h"

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(VTTRegionList);

static_assert(GCMemberTraits<VTTRegion>::kind == GCMemberKind::GC, "VTTRegionList::visitGCMembers() must trace its regions");

VTTRegionList::VTTRegionList()
{
    didConstructGCRoot(this);
}

VTTRegionList::~VTTRegionList() = default;

Ref<VTTRegionList> VTTRegionList::create()
{
    return adoptRef(*new VTTRegionList);
}

VTTRegion* VTTRegionList::item(unsigned index) const
{
    if (index >= m_vector.size())
        return nullptr;
    return m_vector.at(index);
}

VTTRegion* VTTRegionList::getRegionById(const String& id) const
{
    // FIXME: Why is this special case needed?
    if (id.isEmpty())
        return nullptr;

    for (auto& region : m_vector) {
        if (region.id() == id)
            return &region;
    }
    return nullptr;
}

void VTTRegionList::add(Ref<VTTRegion>&& region)
{
    m_vector.append(*this, region);
}

void VTTRegionList::remove(VTTRegion& region)
{
    bool removed = m_vector.removeFirst(*this, region);
    ASSERT_UNUSED(removed, removed);
}

void VTTRegionList::clear()
{
    m_vector.clear(*this);
}

} // namespace WebCore

#endif
