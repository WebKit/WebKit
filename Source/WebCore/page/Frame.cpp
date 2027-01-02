/*
 * Copyright (C) 2018-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "Frame.h"

#include "ContainerNodeInlines.h"
#include "DocumentPage.h"
#include "DocumentView.h"
#include "FrameInlines.h"
#include "FrameLoader.h"
#include "FrameLoaderClient.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLIFrameElement.h"
#include "InspectorInstrumentation.h"
#include "LocalDOMWindow.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "NavigationScheduler.h"
#include "NodeDocument.h"
#include "OwnerPermissionsPolicyData.h"
#include "Page.h"
#include "RemoteFrame.h"
#include "RemoteFrameLayoutInfo.h"
#include "RenderElement.h"
#include "RenderWidget.h"
#include "ScrollingCoordinator.h"
#include "Settings.h"
#include "WindowProxy.h"
#include <ranges>
#include <wtf/Assertions.h>
#include <wtf/Borrow.h>
#include <wtf/NeverDestroyed.h>

namespace WebCore {

static_assert(std::ranges::viewable_range<FrameAncestorRange<Frame>>);
static_assert(std::ranges::viewable_range<FrameAncestorRange<LocalFrame>>);
static_assert(std::ranges::viewable_range<FrameAncestorRange<RemoteFrame>>);

#if ASSERT_ENABLED
class FrameLifetimeVerifier {
public:
    static FrameLifetimeVerifier& singleton()
    {
        static NeverDestroyed<FrameLifetimeVerifier> instance;
        return instance.get();
    }

    void frameCreated(Frame& frame)
    {
        auto& pair = m_map.ensure(frame.frameID(), [] {
            return std::pair<WeakPtr<LocalFrame>, WeakPtr<RemoteFrame>> { };
        }).iterator->value;

        switch (frame.frameType()) {
        case Frame::FrameType::Local:
            ASSERT_WITH_MESSAGE(!pair.first, "There should never be two LocalFrames with the same ID in the same process");
            pair.first = downcast<LocalFrame>(frame);
            break;
        case Frame::FrameType::Remote:
            ASSERT_WITH_MESSAGE(!pair.second, "There should never be two RemoteFrames with the same ID in the same process");
            pair.second = downcast<RemoteFrame>(frame);
            break;
        }
    }

    void setFrameExistsOnlyForCachedPages(LocalFrame& frame, bool existsOnlyForCachedPages)
    {
        if (existsOnlyForCachedPages) {
            auto it = m_map.find(frame.frameID());
            ASSERT(it != m_map.end());
            ASSERT(it->value.first == &frame);
            if (it->value.second)
                it->value.first = nullptr;
            else
                m_map.remove(it);

            m_framesExistingOnlyForCachedPages.add(frame);
            return;
        }

        bool wasExistingOnlyForCachedPages = m_framesExistingOnlyForCachedPages.remove(frame);
        ASSERT_UNUSED(wasExistingOnlyForCachedPages, wasExistingOnlyForCachedPages);

        auto& pair = m_map.ensure(frame.frameID(), [] {
            return std::pair<WeakPtr<LocalFrame>, WeakPtr<RemoteFrame>> { };
        }).iterator->value;
        ASSERT_WITH_MESSAGE(!pair.first, "There should never be two LocalFrames with the same ID in the same process");
        pair.first = frame;
    }

    void frameDestroyed(Frame& frame)
    {
        if (m_framesExistingOnlyForCachedPages.remove(frame))
            return;

        auto it = m_map.find(frame.frameID());
        ASSERT(it != m_map.end());
        auto& pair = it->value;
        switch (frame.frameType()) {
        case Frame::FrameType::Local:
            ASSERT(pair.first == &frame);
            if (pair.second)
                pair.first = nullptr;
            else
                m_map.remove(it);
            break;
        case Frame::FrameType::Remote:
            ASSERT(pair.second == &frame);
            if (pair.first)
                pair.second = nullptr;
            else
                m_map.remove(it);
        }
    }

    bool isRootFrameIdentifier(FrameIdentifier identifier)
    {
        auto it = m_map.find(identifier);
        if (it == m_map.end())
            return false;
        return it->value.first && it->value.first->isRootFrame();
    }
private:
    HashMap<FrameIdentifier, std::pair<WeakPtr<LocalFrame>, WeakPtr<RemoteFrame>>> m_map;
    WeakHashSet<Frame> m_framesExistingOnlyForCachedPages;
};
#endif

Frame::Frame(Page& page, FrameIdentifier frameID, FrameType frameType, HTMLFrameOwnerElement* ownerElement, Frame* parent, Frame* opener, Ref<FrameTreeSyncData>&& frameTreeSyncData, AddToFrameTree addToFrameTree)
    : m_page(page)
    , m_frameID(frameID)
    , m_treeNode(*this, addToFrameTree == AddToFrameTree::Yes ? parent : nullptr)
    , m_windowProxy(WindowProxy::create(*this))
    , m_ownerElement(ownerElement)
    , m_mainFrame(parent ? page.mainFrame() : *this)
    , m_settings(page.settings())
    , m_frameType(frameType)
    , m_navigationScheduler(makeUniqueRefWithoutRefCountedCheck<NavigationScheduler>(*this))
    , m_opener(opener)
    , m_frameTreeSyncData(WTF::move(frameTreeSyncData))
{
    if (parent && addToFrameTree == AddToFrameTree::Yes)
        parent->tree().appendChild(*this);

    if (ownerElement)
        ownerElement->setContentFrame(*this);

    if (opener)
        opener->m_openedFrames.add(*this);

#if ASSERT_ENABLED
    FrameLifetimeVerifier::singleton().frameCreated(*this);
#endif
}

Frame::~Frame()
{
    protect(windowProxy())->detachFromFrame();
    protect(navigationScheduler())->cancel();

#if ASSERT_ENABLED
    FrameLifetimeVerifier::singleton().frameDestroyed(*this);
#endif
}

void Frame::resetWindowProxy()
{
    m_windowProxy = WindowProxy::create(*this);
}

void Frame::detachFromPage()
{
    if (isRootFrame()) {
        if (RefPtr page = m_page.get()) {
            // CachedFrame construtor may have already removed this frame from
            // Page::rootFrames(), so there is no need to remove it again.
            if (page->rootFrames().contains(downcast<LocalFrame>(*this)))
                page->removeRootFrame(downcast<LocalFrame>(*this));
            // Its FrameIdentifier belongs to the frame that replaced it.
            if (RefPtr scrollingCoordinator = page->scrollingCoordinator(); scrollingCoordinator && !downcast<LocalFrame>(*this).existsOnlyForCachedPages())
                scrollingCoordinator->rootFrameWasRemoved(frameID());
        }
    }

    m_page = nullptr;
}

void Frame::disconnectOwnerElement()
{
    if (RefPtr ownerElement = m_ownerElement.get()) {
        ownerElement->clearContentFrame();
        m_ownerElement = nullptr;
    }

    frameWasDisconnectedFromOwner();
}

void Frame::takeWindowProxyAndOpenerFrom(Frame& frame)
{
    ASSERT(is<LocalDOMWindow>(window()) != is<LocalDOMWindow>(frame.window()) || page() != frame.page());
    ASSERT(m_windowProxy->frame() == this);
    protect(windowProxy())->detachFromFrame();
    m_windowProxy = frame.windowProxy();
    frame.resetWindowProxy();
    protect(windowProxy())->replaceFrame(*this);

    ASSERT(!m_opener);
    m_opener = frame.m_opener;
    if (m_opener)
        m_opener->m_openedFrames.add(*this);

    for (Ref opened : frame.m_openedFrames) {
        ASSERT(opened->m_opener.get() == &frame);
        opened->m_opener = *this;
        m_openedFrames.add(opened);
    }
    frame.m_openedFrames.clear();
}

std::optional<uint64_t> Frame::indexInFrameTreeSiblings() const
{
    if (!tree().parent())
        return std::nullopt;

    for (uint64_t i = 0; i < tree().parent()->tree().childCount(); i++) {
        if (auto* child = tree().parent()->tree().child(i); child->frameID() == this->frameID())
            return i;
    }

    ASSERT_NOT_REACHED("This frame should be in its own tree");
    return std::nullopt;
}

Vector<uint64_t> Frame::pathToFrame() const
{
    Vector<uint64_t> path;
    RefPtr current = this;

    while (current) {
        if (auto index = current->indexInFrameTreeSiblings())
            path.append(*index);
        current = current->tree().parent();
    }

    path.reverse();
    return path;
}

RenderWidget* Frame::ownerRenderer() const
{
    auto* ownerElement = this->ownerElement();
    if (!ownerElement)
        return nullptr;
    // FIXME: If <object> is ever fixed to disassociate itself from frames
    // that it has started but canceled, then this can turn into an ASSERT
    // since ownerElement would be nullptr when the load is canceled.
    // https://bugs.webkit.org/show_bug.cgi?id=18585
    return dynamicDowncast<RenderWidget>(ownerElement->renderer());
}

#if ASSERT_ENABLED
bool Frame::isRootFrameIdentifier(FrameIdentifier identifier)
{
    return FrameLifetimeVerifier::singleton().isRootFrameIdentifier(identifier);
}

void Frame::setFrameExistsOnlyForCachedPages(LocalFrame& frame, bool existsOnlyForCachedPages)
{
    FrameLifetimeVerifier::singleton().setFrameExistsOnlyForCachedPages(frame, existsOnlyForCachedPages);
}
#endif

void Frame::updateOpener(Frame& newOpener, NotifyUIProcess notifyUIProcess)
{
    if (notifyUIProcess == NotifyUIProcess::Yes)
        loaderClient().updateOpener(newOpener.frameID());
    if (m_opener)
        m_opener->m_openedFrames.remove(*this);
    newOpener.m_openedFrames.add(*this);
    if (auto* page = this->page())
        page->setOpenedByDOMWithOpener(true);
    m_opener = newOpener;

    reinitializeDocumentSecurityContext();
}

void Frame::disownOpener(NotifyUIProcess notifyUIProcess)
{
    if (m_opener) {
        if (notifyUIProcess == NotifyUIProcess::Yes)
            loaderClient().updateOpener(std::nullopt);
        m_opener->m_openedFrames.remove(*this);
    }

    m_opener = nullptr;
}

void Frame::setOpenerForWebKitLegacy(Frame* frame)
{
    ASSERT(!m_opener);
    ASSERT(frame);
    m_opener = frame;
    m_page->setOpenedByDOMWithOpener(true);
    reinitializeDocumentSecurityContext();
}

void Frame::detachFromAllOpenedFrames()
{
    for (Ref frame : std::exchange(m_openedFrames, { }))
        frame->m_opener = nullptr;
}

bool Frame::hasOpenedFrames() const
{
    return !m_openedFrames.computeIsEmpty();
}

void Frame::setOwnerElement(HTMLFrameOwnerElement* element)
{
    m_ownerElement = element;
    if (element) {
        element->clearContentFrame();
        element->setContentFrame(*this);
        InspectorInstrumentation::frameOwnerContentFrameChanged(protect(element->document()), *element);
    }
    updateScrollingMode();
}

void Frame::setOwnerPermissionsPolicy(OwnerPermissionsPolicyData&& ownerPermissionsPolicy)
{
    m_ownerPermissionsPolicyOverride = makeUnique<OwnerPermissionsPolicyData>(WTF::move(ownerPermissionsPolicy));
}

std::optional<OwnerPermissionsPolicyData> Frame::ownerPermissionsPolicy() const
{
    if (m_ownerPermissionsPolicyOverride)
        return *m_ownerPermissionsPolicyOverride;

    RefPtr owner = ownerElement();
    if (!owner)
        return std::nullopt;

    auto documentOrigin = protect(owner->document())->securityOrigin().data();
    auto documentPolicy = protect(owner->document())->permissionsPolicy();

    RefPtr iframe = dynamicDowncast<HTMLIFrameElement>(owner);
    auto containerPolicy = iframe ? PermissionsPolicy::processPermissionsPolicyAttribute(*iframe) : PermissionsPolicy::PolicyDirective { };
    return OwnerPermissionsPolicyData { WTF::move(documentOrigin), WTF::move(documentPolicy), WTF::move(containerPolicy) };
}

void Frame::updateSandboxFlags(SandboxFlags flags, NotifyUIProcess notifyUIProcess)
{
    if (notifyUIProcess == NotifyUIProcess::Yes)
        loaderClient().updateSandboxFlags(flags);
}

void Frame::stopForBackForwardCache()
{
    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(*this))
        localFrame->loader().stopForBackForwardCache();
    else {
        for (RefPtr child = tree().firstChild(); child; child = child->tree().nextSibling())
            child->stopForBackForwardCache();
    }
}

void Frame::updateFrameTreeSyncData(Ref<FrameTreeSyncData>&& data)
{
    m_frameTreeSyncData = WTF::move(data);
    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(*this))
        localFrame->frameOwnerZoomDidChange();
    if (RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(*this))
        remoteFrame->updateViewScrollPositionFromFrameTreeSyncData();
}

void Frame::updateFrameTreeSyncData(const FrameTreeSyncSerializationData& data)
{
    auto dataType = static_cast<FrameTreeSyncDataType>(data.value.index());
    if (dataType != FrameTreeSyncDataType::FrameGeometry) {
        protect(frameTreeSyncData())->update(data);
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(*this); localFrame && dataType == FrameTreeSyncDataType::FrameRectAndZoom)
            localFrame->frameOwnerZoomDidChange();
        if (RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(*this); remoteFrame && dataType == FrameTreeSyncDataType::FrameViewportInfo)
            remoteFrame->updateViewScrollPositionFromFrameTreeSyncData();
        return;
    }

    auto invalidateChildFrameForDarkAppearanceChange = [&](const auto& oldMap, const auto& newMap) {
        for (RefPtr child = tree().firstChild(); child; child = child->tree().nextSibling()) {
            RefPtr localChild = dynamicDowncast<LocalFrame>(child);
            if (!localChild)
                continue;

            RefPtr oldFrameInfo = oldMap.get(child->frameID());
            RefPtr newFrameInfo = newMap.get(child->frameID());

            if (!oldFrameInfo || !newFrameInfo || oldFrameInfo->ownerElementAppearance().contains(FrameOwnerElementAppearance::IsDark) != newFrameInfo->ownerElementAppearance().contains(FrameOwnerElementAppearance::IsDark)) {
                RefPtr localChildView = localChild->view();
                if (!localChildView)
                    continue;

                localChildView->invalidateForFrameOwnerColorSchemeChange();
                protect(localChildView->layoutContext())->scheduleLayout();
            }
        }
    };

    auto oldChildrenFrameLayoutMap = m_frameTreeSyncData->frameGeometry.childrenFrameLayoutInfo;

    protect(frameTreeSyncData())->update(data);

    invalidateChildFrameForDarkAppearanceChange(oldChildrenFrameLayoutMap, m_frameTreeSyncData->frameGeometry.childrenFrameLayoutInfo);
}

bool Frame::frameCanCreatePaymentSession() const
{
    // Prefer the LocalFrame code path when site isolation is disabled.
    ASSERT(m_settings->siteIsolationEnabled());
    return m_frameTreeSyncData->frameCanCreatePaymentSession;
}

RefPtr<Frame> Frame::parent() const
{
    return tree().parent();
}

void Frame::setPrinting(bool printing, FloatSize pageSize, FloatSize originalPageSize, float maximumShrinkRatio, AdjustViewSize shouldAdjustViewSize, NotifyUIProcess notifyUIProcess)
{
    m_isPrinting = printing;
    if (notifyUIProcess == NotifyUIProcess::Yes && m_settings->siteIsolationEnabled())
        loaderClient().setPrinting(printing, pageSize, originalPageSize, maximumShrinkRatio, shouldAdjustViewSize);
}

void Frame::forEachDocument(NOESCAPE const Function<void(Document&)>& functor) const
{
    RefPtr stayWithin = tree().parent() ? this : nullptr;

    Vector<Ref<Document>, 8> documents;
    for (RefPtr frame = this; frame; frame = frame->tree().traverseNext(stayWithin.get())) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame)
            continue;
        if (RefPtr document = localFrame->document())
            documents.append(document.releaseNonNull());
    }

    for (auto& document : borrow(documents))
        functor(document);
}

void Frame::dispatchBeforePrintEvent()
{
    Vector<Ref<Document>> documents;
    forEachDocument([&](Document& document) {
        document.setIsDispatchingBeforePrintEvent(true);
        documents.append(document);
    });

    for (auto& document : borrow(documents))
        document->dispatchBeforePrintEvent();
    for (auto& document : borrow(documents))
        document->setIsDispatchingBeforePrintEvent(false);
}

void Frame::dispatchAfterPrintEvent()
{
    forEachDocument([](Document& document) {
        document.dispatchAfterPrintEvent();
    });
}

SecurityOrigin& Frame::topOrigin() const
{
    if (RefPtr page = this->page())
        return page->mainFrameOrigin();

    return SecurityOrigin::opaqueOrigin();
}

float Frame::frameScaleFactor() const
{
    RefPtr page = this->page();

    if (!page || !isMainFrame())
        return 1.0;

    if (page->delegatesScaling())
        return 1;

    return page->pageScaleFactor();
}

TextStream& operator<<(TextStream& ts, const Frame& frame)
{
    ts << frame.debugDescription();
    return ts;
}


} // namespace WebCore
