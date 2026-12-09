/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2006 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2007 Rob Buis <buis@kde.org>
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

#include "config.h"
#include "SVGDocumentExtensions.h"

#include "CSSValue.h"
#include "CachedImage.h"
#include "Document.h"
#include "DocumentPage.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "IsolatedSVGDocumentContext.h"
#include "LocalFrame.h"
#include "SMILTimeContainer.h"
#include "SVGDocument.h"
#include "SVGElement.h"
#include "SVGFontFaceElement.h"
#include "SVGResourcesCache.h"
#include "SVGSMILElement.h"
#include "SVGSVGElement.h"
#include "SVGURIReference.h"
#include "SVGUseElement.h"
#include "Settings.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringHash.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SVGDocumentExtensions);

NODELETE static bool animationsPausedForDocument(Document& document)
{
    return !document.page() || !document.page()->isVisible() || !document.page()->imageAnimationEnabled();
}

SVGDocumentExtensions::SVGDocumentExtensions(Document& document)
    : m_document(document)
    , m_resourcesCache(makeUniqueRef<SVGResourcesCache>())
    , m_areAnimationsPaused(animationsPausedForDocument(document))
{
}

SVGDocumentExtensions::~SVGDocumentExtensions() = default;

void SVGDocumentExtensions::addTimeContainer(SVGSVGElement& element)
{
    m_timeContainers.add(element);
    if (m_areAnimationsPaused)
        element.pauseAnimations();
}

void SVGDocumentExtensions::removeTimeContainer(SVGSVGElement& element)
{
    m_timeContainers.remove(element);
}

Vector<GCPersistent<SVGSVGElement>> SVGDocumentExtensions::allSVGSVGElements() const
{
    Vector<GCPersistent<SVGSVGElement>> elements;
    for (auto& weakElement : m_timeContainers) {
        if (auto* element = weakElement.get())
            elements.append(*element);
    }
    return elements;
}

void SVGDocumentExtensions::startAnimations()
{
    // FIXME: Eventually every "Time Container" will need a way to latch on to some global timer
    // starting animations for a document will do this "latching"
    // FIXME: We hold a ref pointers to prevent a shadow tree from getting removed out from underneath us.
    // In the future we should refactor the use-element to avoid this. See https://webkit.org/b/53704
    GCRootedVector<SVGSVGElement*> elements;
    for (auto& weakElement : m_timeContainers) {
        if (auto* element = weakElement.get())
            elements.append(element);
    }
    for (auto* element : elements)
        protect(element->timeContainer())->begin();
}

void SVGDocumentExtensions::pauseAnimations()
{
    for (auto& weakContainer : m_timeContainers) {
        if (auto* container = weakContainer.get())
            container->pauseAnimations();
    }
    m_areAnimationsPaused = true;
}

void SVGDocumentExtensions::unpauseAnimations()
{
    // If animations are paused at the document level, don't allow `this` to be unpaused.
    if (animationsPausedForDocument(m_document))
        return;

    for (auto& weakContainer : m_timeContainers) {
        if (auto* container = weakContainer.get())
            container->unpauseAnimations();
    }
    m_areAnimationsPaused = false;
}

bool SVGDocumentExtensions::hasActiveSMILAnimations() const
{
    for (auto& weakContainer : m_timeContainers) {
        auto* container = weakContainer.get();
        if (!container)
            continue;
        Ref timeContainer = container->timeContainer();
        if (timeContainer->isActive() && timeContainer->hasAnimations())
            return true;
    }
    return false;
}

void SVGDocumentExtensions::dispatchLoadEventToOutermostSVGElements()
{
    GCRootedVector<SVGSVGElement*> containers;
    for (auto& weakElement : m_timeContainers) {
        if (auto* element = weakElement.get())
            containers.append(element);
    }
    for (auto* container : containers) {
        if (!container->isOutermostSVGSVGElement())
            continue;
        container->sendLoadEventIfPossible();
    }
}

static void reportMessage(Document& document, MessageLevel level, const String& message)
{
    if (document.frame())
        document.addConsoleMessage(MessageSource::Rendering, level, message);
}

void SVGDocumentExtensions::reportWarning(const String& message)
{
    reportMessage(m_document.get(), MessageLevel::Warning, makeString("Warning: "_s, message));
}

void SVGDocumentExtensions::reportError(const String& message)
{
    reportMessage(m_document.get(), MessageLevel::Error, makeString("Error: "_s, message));
}

void SVGDocumentExtensions::addElementToRebuild(SVGElement& element)
{
    m_rebuildElements.add(element);
}

void SVGDocumentExtensions::removeElementToRebuild(SVGElement& element)
{
    m_rebuildElements.remove(element);
}

void SVGDocumentExtensions::rebuildElements()
{
    GCRootedVector<SVGElement*> shadowRebuildElements;
    for (auto& weakElement : m_rebuildElements) {
        if (auto* element = weakElement.get())
            shadowRebuildElements.append(element);
    }
    m_rebuildElements.clear();
    for (auto* element : shadowRebuildElements)
        element->svgAttributeChanged(SVGNames::hrefAttr);
}

void SVGDocumentExtensions::rebuildAllElementReferencesForTarget(SVGElement& referencedElement)
{
    for (auto& element : referencedElement.referencingElements())
        element->svgAttributeChanged(SVGNames::hrefAttr);
}

void SVGDocumentExtensions::registerSVGFontFaceElement(SVGFontFaceElement& element)
{
    m_svgFontFaceElements.add(element);
}

void SVGDocumentExtensions::unregisterSVGFontFaceElement(SVGFontFaceElement& element)
{
    ASSERT(m_svgFontFaceElements.contains(element));
    m_svgFontFaceElements.remove(element);
}

static SVGExternalResourceKey externalResourceKey(const Style::URL& location)
{
    auto url = location.resolved;
    url.removeFragmentIdentifier();
    return { .url = WTF::move(url), .modifiers = location.modifiers, .provenance = location.provenance };
}

bool SVGDocumentExtensions::hasExternalSVGResource(const Style::URL& location) const
{
    return m_externalSVGDocuments.contains(externalResourceKey(location));
}

void SVGDocumentExtensions::addExternalSVGResource(const Style::URL& location, CachedImage& cachedImage, Document& document)
{
    m_externalSVGDocuments.set(externalResourceKey(location), IsolatedSVGDocumentContext::create(cachedImage, document));
}

IsolatedSVGDocumentContext* SVGDocumentExtensions::isolatedSVGDocumentContext(const Style::URL& location) const
{
    auto it = m_externalSVGDocuments.find(externalResourceKey(location));
    return it != m_externalSVGDocuments.end() ? it->value.ptr() : nullptr;
}

std::optional<SVGDocument*> SVGDocumentExtensions::externalResourceDocument(const Style::URL& location) const
{
    auto& document = m_document.get();
    if (!document.settings().svgExternalResourcesEnabled())
        return std::nullopt;

    auto& url = location.resolved;
    if (!url.protocolIsData() && !SVGURIReference::isExternalURIReference(url.string(), document))
        return std::nullopt;

    RefPtr isolatedContext = isolatedSVGDocumentContext(location);
    return isolatedContext ? isolatedContext->document() : nullptr;
}

unsigned SVGDocumentExtensions::presentationalHintValueCacheIndex(CSSPropertyID propertyID, const AtomString& value)
{
    return pairIntHash(value.existingHash(), std::to_underlying(propertyID)) & (presentationalHintValueCacheSize - 1);
}

std::optional<RefPtr<CSSValue>> SVGDocumentExtensions::cachedPresentationalHintValue(CSSPropertyID propertyID, const AtomString& value) const
{
    if (m_presentationalHintValueCache.isEmpty())
        return std::nullopt;
    auto& entry = m_presentationalHintValueCache[presentationalHintValueCacheIndex(propertyID, value)];
    if (entry.propertyID != propertyID || entry.value != value)
        return std::nullopt;
    return entry.parsedValue;
}

void SVGDocumentExtensions::cachePresentationalHintValue(CSSPropertyID propertyID, const AtomString& value, RefPtr<CSSValue>&& parsedValue)
{
    if (m_presentationalHintValueCache.isEmpty())
        m_presentationalHintValueCache = PresentationalHintValueCache(presentationalHintValueCacheSize);
    m_presentationalHintValueCache[presentationalHintValueCacheIndex(propertyID, value)] = { propertyID, value, WTF::move(parsedValue) };
}

void SVGDocumentExtensions::clearPresentationalHintValueCache()
{
    m_presentationalHintValueCache = { };
}

}
