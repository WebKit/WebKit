/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2006, 2008 Nikolas Zimmermann <zimmermann@kde.org>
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

#include "StyleURL.h"
#include <WebCore/GCOwnedRef.h>
#include <WebCore/GCPersistent.h>
#include <WebCore/GCWeak.h>
#include <wtf/CheckedPtr.h>
#include <wtf/FixedVector.h>
#include <wtf/Forward.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/ListHashSet.h>
#include <wtf/MathExtras.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/URLHash.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakListHashSet.h>
#include <wtf/text/AtomString.h>

namespace WebCore {

class CSSValue;
class CachedImage;
class Document;
class IsolatedSVGDocumentContext;
class Element;
class SVGDocument;
class SVGElement;
class SVGFontFaceElement;
class SVGResourcesCache;
class SVGSMILElement;
class SVGSVGElement;
class SVGUseElement;
class WeakPtrImplWithEventTargetData;

enum class CSSPropertyID : uint16_t;

struct SVGExternalResourceKey {
    URL url;
    CSS::URLModifiers modifiers;
    CSS::URLProvenance provenance;

    friend bool operator==(const SVGExternalResourceKey&, const SVGExternalResourceKey&) = default;
};

inline void add(Hasher& hasher, const SVGExternalResourceKey& key)
{
    add(hasher, key.url, key.modifiers, key.provenance);
}

} // namespace WebCore

namespace WTF {

template<> struct HashTraits<WebCore::SVGExternalResourceKey> : GenericHashTraits<WebCore::SVGExternalResourceKey> {
    static constexpr bool emptyValueIsZero = false;
    static void constructDeletedValue(WebCore::SVGExternalResourceKey& slot) { new (NotNull, &slot.url) URL(WTF::HashTableDeletedValue); }
    static bool isDeletedValue(const WebCore::SVGExternalResourceKey& slot) { return slot.url.isHashTableDeletedValue(); }
};

} // namespace WTF

namespace WebCore {

class SVGDocumentExtensions final : public CanMakeCheckedPtr<SVGDocumentExtensions> {
    WTF_MAKE_TZONE_ALLOCATED(SVGDocumentExtensions);
    WTF_MAKE_NONCOPYABLE(SVGDocumentExtensions);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SVGDocumentExtensions);
public:
    explicit SVGDocumentExtensions(Document&);
    ~SVGDocumentExtensions();

    void addTimeContainer(SVGSVGElement&);
    void removeTimeContainer(SVGSVGElement&);
    WEBCORE_EXPORT Vector<GCPersistent<SVGSVGElement>> allSVGSVGElements() const;

    void startAnimations();
    void pauseAnimations();
    void unpauseAnimations();
    void dispatchLoadEventToOutermostSVGElements();
    bool areAnimationsPaused() const { return m_areAnimationsPaused; }
    bool hasActiveSMILAnimations() const;

    void reportWarning(const String&);
    void reportError(const String&);

    SVGResourcesCache& resourcesCache() LIFETIME_BOUND { return m_resourcesCache; }

    void addElementToRebuild(SVGElement&);
    void removeElementToRebuild(SVGElement&);
    void rebuildElements();
    void rebuildAllElementReferencesForTarget(SVGElement&);

    const GCWeakListHashSet<SVGFontFaceElement, WeakPtrImplWithEventTargetData>& svgFontFaceElements() const LIFETIME_BOUND { return m_svgFontFaceElements; }
    void registerSVGFontFaceElement(SVGFontFaceElement&);
    void unregisterSVGFontFaceElement(SVGFontFaceElement&);

    bool hasExternalSVGResource(const Style::URL&) const;
    void addExternalSVGResource(const Style::URL&, CachedImage&, Document&);
    IsolatedSVGDocumentContext* isolatedSVGDocumentContext(const Style::URL&) const;

    // The return value is tri-state because callers need to distinguish whether the reference is external
    // at all, and if so whether it's loaded yet: nullopt = not an external/data reference (resolve
    // locally); null RefPtr = external but not loaded yet (resolve to nothing); non-null = the isolated
    // document to resolve in. Requires the SVGExternalResourcesEnabled setting.
    std::optional<SVGDocument*> externalResourceDocument(const Style::URL&) const;

    std::optional<RefPtr<CSSValue>> cachedPresentationalHintValue(CSSPropertyID, const AtomString&) const;
    void cachePresentationalHintValue(CSSPropertyID, const AtomString&, RefPtr<CSSValue>&&);
    void clearPresentationalHintValueCache();

private:
    struct PresentationalHintValueCacheEntry {
        CSSPropertyID propertyID { };
        AtomString value;
        RefPtr<CSSValue> parsedValue;
    };
    using PresentationalHintValueCache = FixedVector<PresentationalHintValueCacheEntry>;
    static unsigned presentationalHintValueCacheIndex(CSSPropertyID, const AtomString&);

    SUPPRESS_UNTRACED_GC_MEMBER GCOwnedRef<Document> m_document;
    GCWeakHashSet<SVGSVGElement, WeakPtrImplWithEventTargetData> m_timeContainers; // For SVG 1.2 support this will need to be made more general.
    GCWeakListHashSet<SVGFontFaceElement, WeakPtrImplWithEventTargetData> m_svgFontFaceElements;
    const UniqueRef<SVGResourcesCache> m_resourcesCache;

    GCWeakListHashSet<SVGElement, WeakPtrImplWithEventTargetData> m_rebuildElements;
    bool m_areAnimationsPaused { false };

    HashMap<SVGExternalResourceKey, Ref<IsolatedSVGDocumentContext>> m_externalSVGDocuments;

    static constexpr unsigned presentationalHintValueCacheSize = 256;
    static_assert(isPowerOfTwo(presentationalHintValueCacheSize));
    PresentationalHintValueCache m_presentationalHintValueCache;
};

} // namespace WebCore
