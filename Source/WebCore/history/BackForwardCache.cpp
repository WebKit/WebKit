/*
 * Copyright (C) 2007-2025 Apple Inc. All rights reserved.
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
#include "BackForwardCache.h"

#include "BackForwardController.h"
#include "CachedPage.h"
#include "DeviceMotionController.h"
#include "DeviceOrientationController.h"
#include "DiagnosticLoggingClient.h"
#include "DiagnosticLoggingKeys.h"
#include "DiagnosticLoggingResultType.h"
#include "Document.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentView.h"
#include "FocusController.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "FrameTree.h"
#include "HTMLMediaElement.h"
#include "HTTPParsers.h"
#include "HistoryController.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "Page.h"
#include "ScriptDisallowedScope.h"
#include "SecurityOriginHash.h"
#include "Settings.h"
#include "SubframeLoader.h"
#include "UnloadCountIncrementer.h"
#include <pal/Logging.h>
#include <wtf/Borrow.h>
#include <wtf/MemoryPressureHandler.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Scope.h>
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BackForwardCache);

#define PCLOG(...) LOG(BackForwardCache, "%*s%s", indentLevel*4, "", makeString(__VA_ARGS__))

static inline void logBackForwardCacheFailureDiagnosticMessage(DiagnosticLoggingClient& client, const String& reason)
{
    client.logDiagnosticMessage(DiagnosticLoggingKeys::backForwardCacheFailureKey(), reason, ShouldSample::No);
}

static inline void logBackForwardCacheFailureDiagnosticMessage(Page* page, const String& reason)
{
    if (!page)
        return;

    logBackForwardCacheFailureDiagnosticMessage(protect(page->diagnosticLoggingClient()), reason);
}

static bool canCacheFrame(Frame&, DiagnosticLoggingClient&, unsigned indentLevel);
static bool canCacheChildFrames(Frame&, DiagnosticLoggingClient&, unsigned indentLevel);

static bool canCacheLocalFrame(LocalFrame& frame, DiagnosticLoggingClient& diagnosticLoggingClient, unsigned indentLevel)
{
    UNUSED_PARAM(indentLevel); // Used in PGLOG.

    PCLOG("+---"_s);
    Ref frameLoader = frame.loader();

    // Prevent page caching if a subframe is still in provisional load stage.
    // We only do this check for subframes because the main frame is reused when navigating to a new page.
    if (!frame.isMainFrame() && frameLoader->state() == FrameState::Provisional) {
        PCLOG("   -Frame is in provisional load stage"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::provisionalLoadKey());
        return false;
    }

    if (frame.isMainFrame() && frameLoader->stateMachine().isDisplayingInitialEmptyDocument()) {
        PCLOG("   -MainFrame is displaying initial empty document"_s);
        return false;
    }

    RefPtr document = frame.document();
    if (!document) {
        PCLOG("   -Frame has no document"_s);
        return false;
    }

    if (document->shouldPreventEnteringBackForwardCacheForTesting()) {
        PCLOG("   -Back/Forward caching is disabled for testing"_s);
        return false;
    }

    if (!document->frame()) {
        PCLOG("   -Document is detached from frame"_s);
        return false;
    }

    RefPtr documentLoader = frameLoader->documentLoader();
    if (!documentLoader) {
        PCLOG("   -There is no DocumentLoader object"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::noDocumentLoaderKey());
        return false;
    }

    URL currentURL = documentLoader->url();
    RefPtr provisionalDocumentLoader = frameLoader->provisionalDocumentLoader();
    URL newURL = provisionalDocumentLoader ? provisionalDocumentLoader->url() : URL();
    if (!newURL.isEmpty())
        PCLOG(" Determining if frame can be cached navigating from ("_s, currentURL.string(), ") to ("_s, newURL.string(), "):"_s);
    else
        PCLOG(" Determining if subframe with URL ("_s, currentURL.string(), ") can be cached:"_s);

    bool isCacheable = true;

    if (frame.isMainFrame() && document->quirks().shouldBypassBackForwardCache()) {
        PCLOG("   -Disabled by site-specific quirk"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::siteSpecificQuirkKey());
        isCacheable = false;
    }

    // Do not cache error pages (these can be recognized as pages with substitute data or unreachable URLs).
    if (documentLoader->substituteData().isValid() && !documentLoader->substituteData().failingURL().isEmpty()) {
        PCLOG("   -Frame is an error page"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::isErrorPageKey());
        isCacheable = false;
    }
    if (frame.isMainFrame() && document && document->url().protocolIs("https"_s) && documentLoader->response().cacheControlContainsNoStore()) {
        PCLOG("   -Frame is HTTPS, and cache control prohibits storing"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::httpsNoStoreKey());
        isCacheable = false;
    }
    if (frame.isMainFrame() && !frame.loader().history().currentItem()) {
        PCLOG("   -Main frame has no current history item"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::noCurrentHistoryItemKey());
        isCacheable = false;
    }
    if (frame.isMainFrame() && frame.view() && !frame.view()->isVisuallyNonEmpty()) {
        PCLOG("   -Main frame is visually empty"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::visuallyEmptyKey());
        isCacheable = false;
    }
    if (frameLoader->quickRedirectComing()) {
        PCLOG("   -Quick redirect is coming"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::quirkRedirectComingKey());
        isCacheable = false;
    }
    if (documentLoader->isLoading()) {
        PCLOG("   -DocumentLoader is still loading"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::isLoadingKey());
        isCacheable = false;
    }
    if (documentLoader->isStopping()) {
        PCLOG("   -DocumentLoader is in the middle of stopping"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::documentLoaderStoppingKey());
        isCacheable = false;
    }

    if (!frameLoader->client().canCachePage()) {
        PCLOG("   -The client says this frame cannot be cached"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::deniedByClientKey());
        isCacheable = false;
    }

    return isCacheable;
}

static bool canCacheChildFrames(Frame& frame, DiagnosticLoggingClient& diagnosticLoggingClient, unsigned indentLevel)
{
    bool isCacheable = true;
    indentLevel++;
    for (RefPtr child = frame.tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (!canCacheFrame(*child, diagnosticLoggingClient, indentLevel))
            isCacheable = false;
    }
    return isCacheable;
}

static bool canCacheFrame(Frame& frame, DiagnosticLoggingClient& diagnosticLoggingClient, unsigned indentLevel)
{
    PCLOG("+---"_s);
    bool isCacheable = true;

    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(&frame)) {
        if (!canCacheLocalFrame(*localFrame, diagnosticLoggingClient, indentLevel))
            isCacheable = false;
    }

    if (!canCacheChildFrames(frame, diagnosticLoggingClient, indentLevel))
        isCacheable = false;

    PCLOG(isCacheable ? " Frame CAN be cached"_s : " Frame CANNOT be cached"_s);
    PCLOG("+---"_s);
    
    return isCacheable;
}

static bool canCachePage(Page& page, LoadWillContinueInAnotherProcess loadWillContinueInAnotherProcess)
{
    RELEASE_ASSERT(!page.isRestoringCachedPage());

    unsigned indentLevel = 0;
    PCLOG("--------\n Determining if page can be cached:"_s);

    CheckedRef diagnosticLoggingClient = page.diagnosticLoggingClient();

    RefPtr mainFrame = page.mainFrame();
    if (!mainFrame)
        return false;

    bool isCacheable = true;

    auto logResult = makeScopeExit([&] {
        PCLOG(isCacheable ? " Page CAN be cached\n--------"_s : " Page CANNOT be cached\n--------"_s);
        diagnosticLoggingClient->logDiagnosticMessageWithResult(DiagnosticLoggingKeys::backForwardCacheKey(), DiagnosticLoggingKeys::canCacheKey(), isCacheable ? DiagnosticLoggingResultPass : DiagnosticLoggingResultFail, ShouldSample::No);
    });

    if (!canCacheFrame(*mainFrame, diagnosticLoggingClient, indentLevel))
        isCacheable = false;

    if (!page.settings().usesBackForwardCache() || page.isResourceCachingDisabledByDeveloperTools()) {
        PCLOG("   -Page settings says b/f cache disabled"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::isDisabledKey());
        isCacheable = false;
    }
#if PLATFORM(WPE)
    if (!page.settings().backForwardCacheWithMediaEnabled()) {
        bool hasMedia = false;
        page.forEachMediaElement([&](HTMLMediaElement&) { hasMedia = true; });
        if (hasMedia) {
            PCLOG("   -Page contains media elements and back/forward cache with media is disabled"_s);
            logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::pageContainsMediaEngineKey());
            isCacheable = false;
        }
    }
#endif
#if ENABLE(DEVICE_ORIENTATION) && !PLATFORM(IOS_FAMILY)
    if (DeviceMotionController::isActiveAt(&page)) {
        PCLOG("   -Page is using DeviceMotion"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::deviceMotionKey());
        isCacheable = false;
    }
    if (DeviceOrientationController::isActiveAt(&page)) {
        PCLOG("   -Page is using DeviceOrientation"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::deviceOrientationKey());
        isCacheable = false;
    }
#endif
#if ENABLE(WEBXR)
    if (page.hasActiveImmersiveSession()) {
        PCLOG("   -Page has an active immersive WebXR session"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::webXRKey());
        isCacheable = false;
    }
#endif

    // In iframe processes with Site Isolation, the main frame is a RemoteFrame.
    // The checks below (loadType, Clear-Site-Data) are only meaningful for main
    // frame navigations, not for iframe suspension driven by UIProcess IPC.
    RefPtr localMainFrame = page.localMainFrame();
    if (!localMainFrame)
        return isCacheable;

    FrameLoadType loadType = loadWillContinueInAnotherProcess == LoadWillContinueInAnotherProcess::Yes ? FrameLoadType::Standard : localMainFrame->loader().loadType();
    switch (loadType) {
    case FrameLoadType::Reload:
        // No point writing to the cache on a reload, since we will just write over it again when we leave that page.
        PCLOG("   -Load type is: Reload"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::reloadKey());
        isCacheable = false;
        break;
    case FrameLoadType::Same: // user loads same URL again (but not reload button)
        // No point writing to the cache on a same load, since we will just write over it again when we leave that page.
        PCLOG("   -Load type is: Same"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::sameLoadKey());
        isCacheable = false;
        break;
    case FrameLoadType::RedirectWithLockedBackForwardList:
        // Don't write to the cache if in the middle of a redirect, since we will want to store the final page we end up on.
        PCLOG("   -Load type is: RedirectWithLockedBackForwardList"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::redirectKey());
        isCacheable = false;
        break;
    case FrameLoadType::MultipartReplace:
        // No point writing to the cache on a replace, since we will just write over it again when we leave that page.
        PCLOG("   -Load type is: MultipartReplace"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::replaceKey());
        isCacheable = false;
        break;
    case FrameLoadType::NavigationAPIReplace:
        // No point writing to the cache on a replace, since we will just write over it again when we leave that page.
        PCLOG("   -Load type is: NavigationAPIReplace"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::replaceKey());
        isCacheable = false;
        break;
    case FrameLoadType::ReloadFromOrigin: {
        // No point writing to the cache on a reload, since we will just write over it again when we leave that page.
        PCLOG("   -Load type is: ReloadFromOrigin"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::reloadFromOriginKey());
        isCacheable = false;
        break;
    }
    case FrameLoadType::ReloadExpiredOnly: {
        // No point writing to the cache on a reload, since we will just write over it again when we leave that page.
        PCLOG("   -Load type is: ReloadRevalidatingExpired"_s);
        logBackForwardCacheFailureDiagnosticMessage(diagnosticLoggingClient, DiagnosticLoggingKeys::reloadRevalidatingExpiredKey());
        isCacheable = false;
        break;
    }
    case FrameLoadType::Standard:
    case FrameLoadType::Back:
    case FrameLoadType::Forward:
    case FrameLoadType::IndexedBackForward: // a multi-item hop in the backforward list
        // Cacheable.
        break;
    }

    // If this is a same-origin navigation and the navigated-to main resource serves the
    // `Clear-Site-Data: "cache"` HTTP header, then we shouldn't cache the current page.
    if (RefPtr provisionalDocumentLoader = localMainFrame->loader().provisionalDocumentLoader()) {
        if (provisionalDocumentLoader->responseClearSiteDataValues().contains(ClearSiteDataValue::Cache)) {
            if (RefPtr topDocument = localMainFrame->document()) {
                if (protect(topDocument->securityOrigin())->isSameOriginAs(SecurityOrigin::create(provisionalDocumentLoader->response().url()))) {
                    PCLOG("   -`Clear-Site-Data: cache` HTTP header is present"_s);
                    isCacheable = false;
                }
            }
        }
    }

    return isCacheable;
}

BackForwardCache& BackForwardCache::singleton()
{
    static NeverDestroyed<BackForwardCache> globalBackForwardCache;
    return globalBackForwardCache;
}

BackForwardCache::BackForwardCache()
{
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        PAL::registerNotifyCallback("com.apple.WebKit.showBackForwardCache"_s, [] {
            BackForwardCache::singleton().dump();
        });
    });
}

void BackForwardCache::dump() const
{
    WTFLogAlways("Back/Forward Cache:");
    for (auto& item : borrow(m_cachedPageMap)) {
        if (auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&item.value)) {
            RefPtr document = (*cachedPage)->document();
            SAFE_WTFLOGALWAYS("  Page %p, document %p %s", protect((*cachedPage)->page()).ptr(), document.get(), document ? protect(document->url().string()) : ""_si);
        }
    }
}

bool BackForwardCache::canCache(Page& page, LoadWillContinueInAnotherProcess loadWillContinueInAnotherProcess) const
{
    if (!m_maxSize) {
        logBackForwardCacheFailureDiagnosticMessage(&page, DiagnosticLoggingKeys::isDisabledKey());
        return false;
    }

    if (MemoryPressureHandler::singleton().isUnderMemoryPressure()) {
        logBackForwardCacheFailureDiagnosticMessage(&page, DiagnosticLoggingKeys::underMemoryPressureKey());
        return false;
    }
    
    return canCachePage(page, loadWillContinueInAnotherProcess);
}

void BackForwardCache::pruneToSizeNow(unsigned size, PruningReason pruningReason)
{
    SetForScope change(m_maxSize, size);
    prune(pruningReason);
}

void BackForwardCache::setMaxSize(unsigned maxSize)
{
    m_maxSize = maxSize;
    prune(PruningReason::None);
}

unsigned BackForwardCache::frameCount() const
{
    unsigned frameCount = m_items.size();
    for (auto& item : m_cachedPageMap) {
        if (auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&item.value))
            frameCount += (*cachedPage)->cachedMainFrame()->descendantFrameCount();
        else
            ASSERT(!m_items.contains(item.key));
    }
    
    return frameCount;
}

void BackForwardCache::markPagesForDeviceOrPageScaleChanged(Page& page)
{
    for (auto& item : borrow(m_cachedPageMap)) {
        auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&item.value);
        if (!cachedPage) {
            ASSERT(!m_items.contains(item.key));
            continue;
        }
        if (&page.mainFrame() == &protect((*cachedPage)->cachedMainFrame()->view())->frame())
            (*cachedPage)->markForDeviceOrPageScaleChanged();
    }
}

void BackForwardCache::markPagesForContentsSizeChanged(Page& page)
{
    for (auto& item : borrow(m_cachedPageMap)) {
        auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&item.value);
        if (!cachedPage) {
            ASSERT(!m_items.contains(item.key));
            continue;
        }
        if (&page.mainFrame() == &protect((*cachedPage)->cachedMainFrame()->view())->frame())
            (*cachedPage)->markForContentsSizeChanged();
    }
}

#if ENABLE(VIDEO)
void BackForwardCache::markPagesForCaptionPreferencesChanged()
{
    for (auto& item : m_cachedPageMap) {
        auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&item.value);
        if (!cachedPage)  {
            ASSERT(!m_items.contains(item.key));
            continue;
        }
        (*cachedPage).get().markForCaptionPreferencesChanged();
    }
}
#endif

static String pruningReasonToDiagnosticLoggingKey(PruningReason pruningReason)
{
    switch (pruningReason) {
    case PruningReason::MemoryPressure:
        return DiagnosticLoggingKeys::prunedDueToMemoryPressureKey();
    case PruningReason::ProcessSuspended:
        return DiagnosticLoggingKeys::prunedDueToProcessSuspended();
    case PruningReason::ReachedMaxSize:
        return DiagnosticLoggingKeys::prunedDueToMaxSizeReached();
    case PruningReason::None:
        break;
    }
    ASSERT_NOT_REACHED();
    return emptyString();
}

static void setBackForwardCacheState(Page& page, Document::BackForwardCacheState BackForwardCacheState)
{
    page.forEachDocument([&] (Document& document) {
        document.setBackForwardCacheState(BackForwardCacheState);
    });
}

static void firePageHideEventRecursively(Frame& frame)
{
    std::optional<UnloadCountIncrementer> unloadCountIncrementer;
    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(frame)) {
        RefPtr document = localFrame->document();
        if (!document)
            return;

        // stopLoading() will fire the pagehide event in each subframe and the HTML specification states
        // that the parent document's ignore-opens-during-unload counter should be incremented while the
        // pagehide event is being fired in its subframes:
        // https://html.spec.whatwg.org/multipage/browsers.html#unload-a-document
        unloadCountIncrementer.emplace(document.get());

        localFrame->loader().stopLoading(UnloadEventPolicy::UnloadAndPageHide);
    }
    for (RefPtr child = frame.tree().firstChild(); child; child = child->tree().nextSibling())
        firePageHideEventRecursively(*child);
}

std::unique_ptr<CachedPage> BackForwardCache::trySuspendPage(Page& page, ForceSuspension forceSuspension, LoadWillContinueInAnotherProcess loadWillContinueInAnotherProcess)
{
    Ref mainFrame = page.mainFrame();
    mainFrame->stopForBackForwardCache();

    if (forceSuspension == ForceSuspension::No && !canCache(page, loadWillContinueInAnotherProcess))
        return nullptr;

    ASSERT_WITH_MESSAGE(!page.isUtilityPage(), "Utility pages such as SVGImage pages should never go into BackForwardCache");

    setBackForwardCacheState(page, Document::AboutToEnterBackForwardCache);

    // Focus the main frame, defocusing a focused subframe (if we have one). We do this here,
    // before the page enters the back/forward cache, while we still can dispatch DOM blur/focus events.
    if (CheckedRef focusController = page.focusController(); focusController->localFocusedFrame())
        focusController->setFocusedFrame(mainFrame.ptr());

    // Fire the pagehide event in all frames.
    firePageHideEventRecursively(mainFrame);

    page.willEnterBackForwardCache();

    // Stop all loads again before checking if we can still cache the page after firing the pagehide
    // event, since the page may have started ping loads in its pagehide event handler.
    mainFrame->stopForBackForwardCache();

    // Check that the page is still page-cacheable after firing the pagehide event. The JS event handlers
    // could have altered the page in a way that could prevent caching.
    if (forceSuspension == ForceSuspension::No && !canCache(page, loadWillContinueInAnotherProcess)) {
        setBackForwardCacheState(page, Document::NotInBackForwardCache);
        return nullptr;
    }

    setBackForwardCacheState(page, Document::InBackForwardCache);

    // Make sure we don't fire any JS events in this scope.
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;
    return makeUnique<CachedPage>(page);
}

bool BackForwardCache::addIfCacheable(BackForwardFrameItemIdentifier identifier, Page& page, LoadWillContinueInAnotherProcess loadWillContinueInAnotherProcess, std::optional<BackForwardItemIdentifier> itemID)
{
    if (isInBackForwardCache(identifier))
        return false;

    // Bug 316458: no-LocalFrame pages null-deref on restore via
    // loadDifferentDocumentItem. FrameLoader::commitProvisionalLoad gates this out, but callers
    // that suspend a page for a process swap (e.g. WebPage::suspendWithFrameItem) do not.
    if (!page.hasAnyLocalFrame())
        return false;

    auto cachedPage = trySuspendPage(page, ForceSuspension::No, loadWillContinueInAnotherProcess);
    if (!cachedPage)
        return false;

    if (itemID)
        cachedPage->setItemID(*itemID);

    {
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        m_cachedPageMap.set(identifier, makeUniqueRefFromNonNullUniquePtr(WTF::move(cachedPage)));
        m_items.add(identifier);
    }
    prune(PruningReason::ReachedMaxSize);
    RELEASE_LOG(BackForwardCache, "BackForwardCache::addIfCacheable frameItemID: %s, size: %u / %u", identifier.toString(), pageCount(), maxSize());
    // prune() can evict the entry we just inserted (e.g. if maxSize() == 0 or
    // the new entry is the oldest under the configured policy), so reflect the
    // actual post-prune state.
    return isInBackForwardCache(identifier);
}

bool BackForwardCache::addIfCacheable(HistoryItem& item, Page* page)
{
    if (!page)
        return false;

    // Under Site Isolation, BFCache requires MultiProcessBackForwardCacheEnabled
    // to keep iframe state consistent with the cached main frame.
    if (page->settings().siteIsolationEnabled() && !page->settings().multiProcessBackForwardCacheEnabled())
        return false;

    if (!addIfCacheable(item.frameItemID(), *page, LoadWillContinueInAnotherProcess::No, item.itemID()))
        return false;
    item.notifyChanged();
    return true;
}

std::unique_ptr<CachedPage> BackForwardCache::suspendPage(Page& page)
{
    RELEASE_LOG(BackForwardCache, "BackForwardCache::suspendPage()");

    return trySuspendPage(page, ForceSuspension::Yes, LoadWillContinueInAnotherProcess::No);
}

std::unique_ptr<CachedPage> BackForwardCache::take(HistoryItem& item, Page* page)
{
    auto cachedPage = take(item.frameItemID(), page);
    if (cachedPage)
        item.notifyChanged();
    return cachedPage;
}

std::unique_ptr<CachedPage> BackForwardCache::take(BackForwardFrameItemIdentifier identifier, Page* page)
{
    auto it = m_cachedPageMap.find(identifier);
    if (it == m_cachedPageMap.end())
        return nullptr;
    if (auto* pruningReason = std::get_if<PruningReason>(&it->value)) {
        ASSERT(!m_items.contains(it->key));
        if (*pruningReason != PruningReason::None)
            logBackForwardCacheFailureDiagnosticMessage(page, pruningReasonToDiagnosticLoggingKey(*pruningReason));
        return nullptr;
    }

    if (page && &std::get<UniqueRef<CachedPage>>(it->value)->page() != page)
        return nullptr;

    m_items.remove(identifier);
    auto cachedPage = std::get<UniqueRef<CachedPage>>(m_cachedPageMap.take(it));

    RELEASE_LOG(BackForwardCache, "BackForwardCache::take frameItemID: %s, size: %u / %u", identifier.toString(), pageCount(), maxSize());

    if (cachedPage->hasExpired() || (page && page->isResourceCachingDisabledByDeveloperTools())) {
        LOG(BackForwardCache, "Not restoring page from back/forward cache because cache entry has expired");
        logBackForwardCacheFailureDiagnosticMessage(page, DiagnosticLoggingKeys::expiredKey());
        return nullptr;
    }

    return cachedPage.moveToUniquePtr();
}

static RefPtr<LocalFrame> cachedLocalMainFrame(const CachedPage& cachedPage)
{
    RefPtr view = cachedPage.cachedMainFrame() ? cachedPage.cachedMainFrame()->view() : nullptr;
    return view ? dynamicDowncast<LocalFrame>(view->frame()) : nullptr;
}

void BackForwardCache::removeAllItemsForPage(Page& page)
{
#if ASSERT_ENABLED
    ASSERT_WITH_MESSAGE(!m_isInRemoveAllItemsForPage, "We should not reenter this method");
    SetForScope inRemoveAllItemsForPageScope { m_isInRemoveAllItemsForPage, true };
#endif

    m_cachedPageMap.removeIf([&](auto& pair) -> bool {
        if (auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&pair.value)) {
            if (&(*cachedPage)->page() == &page) {
                RELEASE_LOG(BackForwardCache,  "BackForwardCache::removeAllItemsForPage removing item: %s, size: %u / %u", pair.key.toString(), pageCount() - 1, maxSize());
                m_items.remove(pair.key);
                return true;
            }
        }
        return false;
    });
}

void BackForwardCache::removeAllItemsForMainFrame(LocalFrame& frame)
{
    if (!frame.cachedPageCount())
        return;

    m_cachedPageMap.removeIf([&](auto& pair) -> bool {
        auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&pair.value);
        if (!cachedPage || cachedLocalMainFrame(cachedPage->get()) != &frame)
            return false;
        RELEASE_LOG(BackForwardCache, "BackForwardCache::removeAllItemsForMainFrame removing item: %s, size: %u / %u", pair.key.toString(), pageCount() - 1, maxSize());
        notifyClientOfEviction(protect(cachedPage->get()));
        m_items.remove(pair.key);
        return true;
    });
}

Vector<BackForwardFrameItemIdentifier> BackForwardCache::removeItemsContainingFrame(const Frame& frame)
{
    Vector<BackForwardFrameItemIdentifier> removedItems;
    m_cachedPageMap.removeIf([&](auto& pair) -> bool {
        auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&pair.value);
        if (!cachedPage)
            return false;
        if (CheckedRef page = cachedPage->get(); !page->cachedMainFrame() || !page->cachedMainFrame()->containsFrame(frame))
            return false;
        RELEASE_LOG(BackForwardCache, "BackForwardCache::removeItemsContainingFrame removing item: %s, size: %u / %u", pair.key.toString(), pageCount() - 1, maxSize());
        m_items.remove(pair.key);
        removedItems.append(pair.key);
        return true;
    });
    return removedItems;
}

CachedPage* BackForwardCache::get(HistoryItem& item, LocalFrame& loadingFrame)
{
    RefPtr page = loadingFrame.page();
    bool shouldRemove = false;
    auto removeIfNeeded = makeScopeExit([&] {
        if (shouldRemove)
            remove(item);
    });
    Borrow cachedPageMap { m_cachedPageMap };
    auto it = cachedPageMap->find(item.frameItemID());
    if (it == cachedPageMap->end())
        return nullptr;

    return switchOn(it->value, [&](const PruningReason& pruningReason) -> CachedPage* {
        ASSERT(!m_items.contains(it->key));
        if (pruningReason != PruningReason::None)
            logBackForwardCacheFailureDiagnosticMessage(page.get(), pruningReasonToDiagnosticLoggingKey(pruningReason));
        return nullptr;
    }, [&](UniqueRef<CachedPage>& cachedPage) -> CachedPage* {
        if (page && &cachedPage->page() != page)
            return nullptr;
        if (cachedPage->hasExpired() || (page && page->isResourceCachingDisabledByDeveloperTools())) {
            LOG(BackForwardCache, "Not restoring page for %s from back/forward cache because cache entry has expired", item.url());
            logBackForwardCacheFailureDiagnosticMessage(page.get(), DiagnosticLoggingKeys::expiredKey());
            shouldRemove = true;
            return nullptr;
        }
        if (RefPtr localMainFrame = cachedLocalMainFrame(cachedPage.get()); localMainFrame && localMainFrame->existsOnlyForCachedPages() && localMainFrame != &loadingFrame) {
            RELEASE_LOG(BackForwardCache, "BackForwardCache::get evicting item %s whose main frame is not the frame loading it", item.frameItemID().toString());
            shouldRemove = true;
            return nullptr;
        }
        return cachedPage.ptr();
    });
}

CachedPage* BackForwardCache::get(BackForwardFrameItemIdentifier identifier)
{
    Borrow cachedPageMap { m_cachedPageMap };
    auto it = cachedPageMap->find(identifier);
    if (it == cachedPageMap->end())
        return nullptr;
    auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&it->value);
    if (!cachedPage || (*cachedPage)->hasExpired())
        return nullptr;
    return cachedPage->ptr();
}

RefPtr<LocalFrame> BackForwardCache::replacedMainFrame(BackForwardFrameItemIdentifier identifier, Page& page)
{
    if (page.isResourceCachingDisabledByDeveloperTools())
        return nullptr;
    CheckedPtr cachedPage = get(identifier);
    if (!cachedPage || &cachedPage->page() != &page)
        return nullptr;
    RefPtr localMainFrame = cachedLocalMainFrame(*cachedPage);
    if (!localMainFrame || !localMainFrame->existsOnlyForCachedPages())
        return nullptr;
    return localMainFrame;
}

// Notify the LocalFrameLoaderClient before tearing down so the WebKit layer
// can mirror the eviction to UIProcess (DidEvictBackForwardItem). Only fires
// for entries that have a bound itemID (set via the addIfCacheable itemID
// parameter) — the same-site BFCache path. Cross-site / iframe insertions
// don't carry an item identifier and so are not signaled.
static void notifyClientOfEviction(CachedPage& cachedPage)
{
    auto itemID = cachedPage.itemID();
    if (!itemID)
        return;
    RefPtr localMainFrame = cachedLocalMainFrame(cachedPage);
    if (!localMainFrame)
        return;
    localMainFrame->loader().client().didEvictBackForwardItem(*itemID);
}

void BackForwardCache::remove(BackForwardFrameItemIdentifier frameItemID, ShouldNotifyClient shouldNotifyClient)
{
    // Safely ignore attempts to remove items not in the cache.
    auto it = m_cachedPageMap.find(frameItemID);
    if (it == m_cachedPageMap.end() || std::holds_alternative<PruningReason>(it->value))
        return;

    if (shouldNotifyClient == ShouldNotifyClient::Yes)
        notifyClientOfEviction(protect(std::get<UniqueRef<CachedPage>>(it->value).get()));

    m_items.remove(frameItemID);
    m_cachedPageMap.remove(it);

    RELEASE_LOG(BackForwardCache, "BackForwardCache::remove item: %s, size: %u / %u", frameItemID.toString(), pageCount(), maxSize());
}

void BackForwardCache::remove(HistoryItem& item)
{
    remove(item.frameItemID());
    item.notifyChanged();
}

void BackForwardCache::prune(PruningReason pruningReason)
{
    while (pageCount() > maxSize()) {
        auto oldestItem = m_items.takeFirst();

        // Take the CachedPage before calling set() so ~CachedPage doesn’t find itself in m_cachedPageMap.
        auto cachedPage = m_cachedPageMap.take(oldestItem);
        if (auto* uniqueRef = std::get_if<UniqueRef<CachedPage>>(&cachedPage))
            notifyClientOfEviction(protect(uniqueRef->get()));
        m_cachedPageMap.set(oldestItem, pruningReason);
        RELEASE_LOG(BackForwardCache, "BackForwardCache::prune removing item: %s, size: %u / %u", oldestItem.toString(), pageCount(), maxSize());
    }
}

void BackForwardCache::clearEntriesForOrigins(const HashSet<Ref<SecurityOrigin>>& origins)
{
    m_cachedPageMap.removeIf([&](auto& pair) -> bool {
        if (auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&pair.value)) {
            if (origins.contains(SecurityOrigin::create((*cachedPage)->page().mainFrameURL()))) {
                RELEASE_LOG(BackForwardCache, "BackForwardCache::clearEntriesForOrigins removing item: %s, size: %u / %u", pair.key.toString(), pageCount() - 1, maxSize());
                notifyClientOfEviction(protect(cachedPage->get()));
                m_items.remove(pair.key);
                return true;
            }
        }
        return false;
    });
}

bool BackForwardCache::isInBackForwardCache(BackForwardFrameItemIdentifier identifier) const
{
    auto it = m_cachedPageMap.find(identifier);
    return it != m_cachedPageMap.end() && std::holds_alternative<UniqueRef<CachedPage>>(it->value);
}

bool BackForwardCache::hasCachedPageExpired(BackForwardFrameItemIdentifier identifier) const
{
    Borrow cachedPageMap { m_cachedPageMap };
    auto it = cachedPageMap->find(identifier);
    if (it == cachedPageMap->end())
        return false;
    auto* cachedPage = std::get_if<UniqueRef<CachedPage>>(&it->value);
    if (!cachedPage)
        return false;
    return (*cachedPage)->hasExpired();
}

} // namespace WebCore
