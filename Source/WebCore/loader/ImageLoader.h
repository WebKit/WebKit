/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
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

#include <WebCore/CachedImage.h>
#include <WebCore/CachedImageClient.h>
#include <WebCore/CachedResourceHandle.h>
#include <WebCore/Element.h>
#include <WebCore/GCOwnedRef.h>
#include <WebCore/GCPersistent.h>
#include <WebCore/LoaderMalloc.h>
#include <WebCore/NodeDocument.h>
#include <WebCore/Timer.h>
#include <wtf/Vector.h>
#include <wtf/text/AtomString.h>

namespace WebCore {

class DeferredPromise;
class Document;
class ImageLoader;
class Page;
struct ImageCandidate;

namespace Style {
class Image;
}

enum class ImageRequestState : uint8_t;

template<typename T, typename Counter> class EventSender;
using ImageEventSender = EventSender<ImageLoader, SingleThreadWeakPtrImpl>;

enum class RelevantMutation : bool { No, Yes };
enum class LazyImageLoadState : uint8_t { None, Deferred, LoadImmediately, FullImage };

class ImageLoader : public CachedImageClient {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(ImageLoader, Loader);
public:
    virtual ~ImageLoader();

    // CachedResourceClient.
    NODELETE void ref() const final;
    void deref() const final;

    // This function should be called when the element is attached to a document; starts
    // loading if a load hasn't already been started.
    void updateFromElement(RelevantMutation = RelevantMutation::No);

    // This function should be called whenever the 'src' attribute is set.
    // Starts new load unconditionally (matches Firefox and Opera behavior).
    void updateFromElementIgnoringPreviousError(RelevantMutation = RelevantMutation::No);

    void updateFromElementIgnoringPreviousErrorToSameValue();

    void elementDidMoveToNewDocument(Document&);

    void gcClearWeakPointersBecauseElementDied() const { gcClearWeakPtrFactories<CachedResourceClient>(*this); }

    Element& element() { return m_element; }
    const Element& element() const { return m_element; }

    bool shouldIgnoreCandidateWhenLoadingFromArchive(const ImageCandidate&) const;

    bool imageComplete() const { return m_imageComplete; }

    // https://html.spec.whatwg.org/multipage/images.html#img-req-state
    ImageRequestState currentRequestState() const;

    CachedImage* image() const LIFETIME_BOUND { return m_image.get(); }
    RefPtr<Style::Image> styleImage();

    void clearImage(); // Cancels pending load events, and doesn't dispatch new ones.

    size_t pendingDecodePromisesCountForTesting() const { return m_decodingPromises.size(); }
    void decode(Ref<DeferredPromise>&&);

    void setLoadManually(bool loadManually) { m_loadManually = loadManually; }
    void setElementIsUserAgentShadowRootResource(bool value) { m_elementIsUserAgentShadowRootResource = value; }

    // FIXME: Delete this code. beforeload event no longer exists.
    bool hasPendingBeforeLoadEvent() const { return m_hasPendingBeforeLoadEvent; }
    bool hasPendingActivity() const;

    void dispatchPendingEvent(ImageEventSender*, const AtomString& eventType);

    static void dispatchPendingLoadEvents(Page*);

    void loadDeferredImage();

    // True while a lazy image has not yet been asked to load; it must not expose data from a shared resource loaded on behalf of another element.
    bool isAwaitingLazyLoad() const { return m_lazyImageLoadState == LazyImageLoadState::Deferred; }
    bool isDeferred() const { return m_lazyImageLoadState == LazyImageLoadState::Deferred || m_lazyImageLoadState == LazyImageLoadState::LoadImmediately; }

    Document& document() { return m_element->document(); }

protected:
    explicit ImageLoader(Element&);
    void notifyFinished(CachedResource&, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess = LoadWillContinueInAnotherProcess::No) override;

private:
    void resetLazyImageLoading(Document&);

    virtual void dispatchLoadEvent() = 0;

    void updatedHasPendingEvent();
    void didUpdateCachedImage(RelevantMutation, RefPtr<CachedImage>&&);

    void dispatchPendingBeforeLoadEvent();
    void dispatchPendingLoadEvent();
    void dispatchPendingErrorEvent();

    template<typename Function> void withImageRenderer(NOESCAPE Function&&);
    void updateRenderer();

    void clearImageWithoutConsideringPendingLoadEvent();
    void clearFailedLoadURL();

    bool hasPendingDecodePromises() const { return !m_decodingPromises.isEmpty(); }
    void resolveDecodePromises();
    void rejectDecodePromises(ASCIILiteral message);
    void decode();
    
    void timerFired();

    void setImageCompleteAndMaybeUpdateRenderer();

    VisibleInViewportState imageVisibleInViewport(const Document&) const override;
    void scheduleRenderingUpdateForImage(CachedImage&) final;

    SUPPRESS_UNTRACED_GC_MEMBER GCOwnedRef<Element> m_element;
    CachedResourceHandle<CachedImage> m_image;
    RefPtr<Style::Image> m_styleImage;
    Timer m_derefElementTimer;
    GCPersistent<Element> m_protectedElement;
    String m_failedLoadURL;
    String m_pendingURL;
    Vector<Ref<DeferredPromise>> m_decodingPromises;
    bool m_hasPendingBeforeLoadEvent : 1;
    bool m_hasPendingLoadEvent : 1;
    bool m_hasPendingErrorEvent : 1;
    bool m_imageComplete : 1;
    bool m_loadManually : 1;
    bool m_elementIsProtected : 1;
    bool m_elementIsUserAgentShadowRootResource : 1 { false };
    LazyImageLoadState m_lazyImageLoadState { LazyImageLoadState::None };
};

}
