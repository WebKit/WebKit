/*
 * Copyright (C) 2004, 2005 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2015 Apple Inc. All rights reserved.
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

#include <WebCore/XMLDocument.h>

namespace WebCore {

class SVGSVGElement;

class SVGDocument final : public XMLDocument {
    WEBCORE_MAKE_NODE_ALLOCATED(SVGDocument);
public:
    static SVGDocument& create(LocalFrame*, const Settings&, const URL&);
    static SVGDocument& create(Document& contextDocument, const URL&, RefPtr<SecurityOriginPolicy>&&);

    ~SVGDocument();

    bool zoomAndPanEnabled() const;
    void startPan(const FloatPoint& start);
    void updatePan(const FloatPoint& position) const;

private:
    SVGDocument(LocalFrame*, const Settings&, const URL&);
    SVGDocument(Document& contextDocument, const URL&, RefPtr<SecurityOriginPolicy>&&);

    FloatSize m_panningOffset;
};

inline SVGDocument& SVGDocument::create(LocalFrame* frame, const Settings& settings, const URL& url)
{
    GCKeepAliveRef document = *new SVGDocument(frame, settings, url);
    document->addToContextsMap();
    return document;
}

inline SVGDocument& SVGDocument::create(Document& contextDocument, const URL& url, RefPtr<SecurityOriginPolicy>&& securityOriginPolicy)
{
    GCKeepAliveRef document = *new SVGDocument(contextDocument, url, WTF::move(securityOriginPolicy));
    document->addToContextsMap();
    return document;
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::SVGDocument)
    static bool isType(const WebCore::Document& document) { return document.isSVGDocument(); }
    static bool isType(const WebCore::Node& node)
    {
        auto* document = dynamicDowncast<WebCore::Document>(node);
        return document && isType(*document);
    }
SPECIALIZE_TYPE_TRAITS_END()
