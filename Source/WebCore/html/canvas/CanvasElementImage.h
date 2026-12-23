/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/DisplayList.h>
#include <WebCore/Element.h>
#include <WebCore/FloatSize.h>
#include <WebCore/GCWeak.h>
#include <WebCore/ScriptWrappable.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class Element;

struct CanvasElementSnapshot {
    Ref<const DisplayList::DisplayList> displayList;
    FloatSize size;
};

class CanvasElementImage final : public ScriptWrappable, public RefCounted<CanvasElementImage> {
    WTF_MAKE_TZONE_ALLOCATED(CanvasElementImage);
public:
    NODELETE static Ref<CanvasElementImage> create(CanvasElementSnapshot&&, Element&);

    const std::optional<CanvasElementSnapshot>& snapshot() const LIFETIME_BOUND { return m_snapshot; }
    FloatSize size() const { return m_snapshot ? m_snapshot->size : FloatSize(); }
    Element* element() const;

    void close();

private:
    CanvasElementImage(CanvasElementSnapshot&&, Element&);

    std::optional<CanvasElementSnapshot> m_snapshot;
    GCWeak<Element, WeakPtrImplWithEventTargetData> m_element;
};

using CanvasElementImageSource = Variant<GCPersistent<Element>, Ref<CanvasElementImage>>;

} // namespace WebCore
