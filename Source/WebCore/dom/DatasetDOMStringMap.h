/*
 * Copyright (C) 2010, 2014 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "Element.h"
#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>

namespace WebCore {

template<typename> class ExceptionOr;

// element.dataset (the IDL interface DOMStringMap). A GC object (like DOMTokenList, INTERFACE-CHANGES P4-H67 H6):
// its main-world JS wrapper is its cell. The element traces it (ElementRareData::m_dataset) and it traces the
// element, so the map keeps its identity and expandos while the element lives, the element lives while script
// holds the map, and el.x = el.dataset is collectible. Ref<DatasetDOMStringMap> is a pin of the map.
class DatasetDOMStringMap final : public GCObject {
    WEBCORE_MAKE_GC_ALLOCATED(DatasetDOMStringMap);
public:
    using GCRootType = DatasetDOMStringMap;
    static Ref<DatasetDOMStringMap> create(Element&);

    bool isSupportedPropertyName(const String& name) const;
    Vector<String> supportedPropertyNames() const;

    String namedItem(const AtomString& name) const;
    ExceptionOr<void> setNamedItem(const String& name, const AtomString& value);
    bool deleteNamedProperty(const String& name);

    Element& element() const { return *m_element; }

    // GC thread, possibly on a zeroed body.
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const { m_element.visit(visitor, *this); }

private:
    explicit DatasetDOMStringMap(Element&);

    const AtomString* item(const String& name) const;

    GCMember<Element> m_element; // Set once, by the constructor. Never null.
};

} // namespace WebCore
