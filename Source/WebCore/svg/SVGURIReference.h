/*
 * Copyright (C) 2004, 2005, 2008, 2009 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005 Rob Buis <buis@kde.org>
 * Copyright (C) 2018-2024 Apple Inc. All rights reserved.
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
 */

#pragma once

#include "Document.h"
#include "QualifiedName.h"
#include "SVGPropertyOwnerRegistry.h"
#include <WebCore/GCPersistent.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore {

namespace Style {
struct SVGMarkerResource;
struct URL;
}

class SVGElement;

class SVGURIReference {
    WTF_MAKE_TZONE_ALLOCATED(SVGURIReference);
    WTF_MAKE_NONCOPYABLE(SVGURIReference);
public:
    virtual ~SVGURIReference() = default;

    void parseAttribute(const QualifiedName&, const AtomString&);

    static AtomString fragmentIdentifierFromIRIString(const String&, const Document&);
    static AtomString fragmentIdentifierFromIRIString(const Style::URL&, const Document&);
    static AtomString fragmentIdentifierFromIRIString(const Style::SVGMarkerResource&, const Document&);

    struct TargetElementResult {
        GCPersistent<Element> element;
        AtomString identifier;
    };
    static TargetElementResult targetElementFromIRIString(const String&, const TreeScope&, Document* externalDocument = nullptr);
    static TargetElementResult targetElementFromIRIString(const Style::URL&, const TreeScope&, Document* externalDocument = nullptr);

    static bool isExternalURIReference(const String& uri, const Document& document)
    {
        // Fragment-only URIs are always internal
        if (uri.startsWith('#'))
            return false;

        // If the URI matches our documents URL, we're dealing with a local reference.
        URL url = document.encodingParseURL(uri);
        ASSERT(!url.protocolIsData());
        return !equalIgnoringFragmentIdentifier(url, document.url());
    }

    using PropertyRegistry = SVGPropertyOwnerRegistryBase<SVGURIReference>;

    String href() const { return m_href->currentValue(); }
    SVGAnimatedString& hrefAnimated() LIFETIME_BOUND { return m_href; }
    const SVGAnimatedString& hrefAnimated() const LIFETIME_BOUND { return m_href; }

protected:
    SVGURIReference(SVGElement* contextElement);

    NODELETE static bool isKnownAttribute(const QualifiedName& attributeName);

    virtual bool haveFiredLoadEvent() const { return false; }
    virtual void setHaveFiredLoadEvent(bool) { }
    virtual bool errorOccurred() const { return false; }
    virtual void setErrorOccurred(bool) { }

    bool haveLoadedRequiredResources() const;
    void dispatchLoadEvent();

private:
    NODELETE SVGElement& contextElement() const;

    const Ref<SVGAnimatedString> m_href;
};

} // namespace WebCore
