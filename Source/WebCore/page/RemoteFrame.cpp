/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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
#include "RemoteFrame.h"

#include "AXObjectCache.h"
#include "AutoplayPolicy.h"
#include "Document.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInlines.h"
#include "FrameLoader.h"
#include "HTMLFrameOwnerElement.h"
#include "NodeDocument.h"
#include "Page.h"
#include "PrivateClickMeasurement.h"
#include "RemoteDOMWindow.h"
#include "RemoteFrameClient.h"
#include "RemoteFrameView.h"
#include "ResourceTiming.h"
#include "SecurityOrigin.h"
#include "WebsitePolicies.h"
#include <wtf/Borrow.h>
#include <wtf/CompletionHandler.h>
#include <wtf/HexNumber.h>
#include <wtf/text/StringBuilder.h>

namespace WebCore {

Ref<RemoteFrame> RemoteFrame::createMainFrame(Page& page, ClientCreator&& clientCreator, FrameIdentifier identifier, Frame* opener, Ref<FrameTreeSyncData>&& frameTreeSyncData)
{
    return adoptRef(*new RemoteFrame(page, WTF::move(clientCreator), identifier, nullptr, nullptr, std::nullopt, opener, WTF::move(frameTreeSyncData)));
}

Ref<RemoteFrame> RemoteFrame::createSubframe(Page& page, ClientCreator&& clientCreator, FrameIdentifier identifier, Frame& parent, Frame* opener, std::optional<LayerHostingContextIdentifier> layerHostingContextIdentifier, Ref<FrameTreeSyncData>&& frameTreeSyncData, AddToFrameTree addToFrameTree)
{
    return adoptRef(*new RemoteFrame(page, WTF::move(clientCreator), identifier, nullptr, &parent, layerHostingContextIdentifier, opener, WTF::move(frameTreeSyncData), addToFrameTree));
}

RemoteFrame::RemoteFrame(Page& page, ClientCreator&& clientCreator, FrameIdentifier frameID, HTMLFrameOwnerElement* ownerElement, Frame* parent, Markable<LayerHostingContextIdentifier> layerHostingContextIdentifier, Frame* opener, Ref<FrameTreeSyncData>&& frameTreeSyncData, AddToFrameTree addToFrameTree)
    : Frame(page, frameID, FrameType::Remote, ownerElement, parent, opener, WTF::move(frameTreeSyncData), addToFrameTree)
    , m_window(RemoteDOMWindow::create(*this, GlobalWindowIdentifier { Process::identifier(), WindowIdentifier::generate() }))
    , m_client(clientCreator(*this))
    , m_layerHostingContextIdentifier(layerHostingContextIdentifier)
    , m_autoplayPolicy(AutoplayPolicy::Default)
    , m_colorSchemePreference(ColorSchemePreference::NoPreference)
{
    setView(RemoteFrameView::create(*this));
    updateViewScrollPositionFromFrameTreeSyncData();
}

RemoteFrame::~RemoteFrame()
{
    detachFromPage();
}

ProcessIdentifier RemoteFrame::hostingProcessIdentifier() const
{
    if (m_hostingProcessIdentifier)
        return *m_hostingProcessIdentifier;
    // Fallback to the process encoded in the FrameIdentifier's upper bits when the
    // hosting process has not been recorded. This reproduces the legacy
    // IdentifierRegistry::protocolFrameId(FrameIdentifier) value. See webkit.org/b/310164.
    return ObjectIdentifier<ProcessIdentifierType>(frameID().toUInt64() >> 32);
}

DOMWindow* RemoteFrame::virtualWindow() const
{
    return &window();
}

RemoteDOMWindow& RemoteFrame::window() const
{
    return m_window.get();
}

void RemoteFrame::disconnectView()
{
    m_view = nullptr;
}

void RemoteFrame::didFinishLoadInAnotherProcess()
{
    m_preventsParentFromBeingComplete = false;

    if (RefPtr ownerElement = this->ownerElement()) {
        Ref document = ownerElement->document();
        document->checkCompleted();
        document->checkLoadComplete();
    }
}

bool RemoteFrame::preventsParentFromBeingComplete() const
{
    return m_preventsParentFromBeingComplete;
}

void RemoteFrame::changeLocation(FrameLoadRequest&& request)
{
    m_client->changeLocation(WTF::move(request), std::nullopt);
}

void RemoteFrame::loadFrameRequest(FrameLoadRequest&& request, Event*)
{
    m_client->changeLocation(WTF::move(request), std::nullopt);
}

void RemoteFrame::updateRemoteFrameOffsetInMainFrame(IntPoint offset)
{
    m_client->updateRemoteFrameOffsetInMainFrame(frameID(), offset);
}

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
void RemoteFrame::updateRemoteFrameAccessibilityInheritedState(const InheritedFrameState& state)
{
    m_client->updateRemoteFrameAccessibilityInheritedState(frameID(), state);
}
#endif

void RemoteFrame::unbindRemoteAccessibilityFrames(int processIdentifier)
{
    m_client->unbindRemoteAccessibilityFrames(processIdentifier);
}

void RemoteFrame::bindRemoteAccessibilityFrames(int processIdentifier, AccessibilityRemoteToken dataToken, CompletionHandler<void(AccessibilityRemoteToken, int)>&& completionHandler)
{
    return m_client->bindRemoteAccessibilityFrames(processIdentifier, frameID(), dataToken, WTF::move(completionHandler));
}

FrameView* RemoteFrame::virtualView() const
{
    return m_view.get();
}

FrameLoaderClient& RemoteFrame::loaderClient()
{
    return m_client.get();
}

void RemoteFrame::setView(RefPtr<RemoteFrameView>&& view)
{
    m_view = WTF::move(view);
}

void RemoteFrame::updateViewScrollPositionFromFrameTreeSyncData()
{
    if (RefPtr view = m_view)
        view->scrollTo(frameTreeSyncData().frameViewportInfo.scrollPosition);
}

void RemoteFrame::frameDetached()
{
    // Unload handlers can re-enter.
    if (std::exchange(m_hasStartedDetaching, true))
        return;

    detachLocalDescendants();
    m_client->frameDetached();
    m_window->frameDetached();
    detachFromPage();
}

void RemoteFrame::detachLocalDescendants()
{
    Vector<Ref<Frame>> children(ReserveCapacityTag { }, tree().childCount());
    for (RefPtr child = tree().lastChild(); child; child = child->tree().previousSibling())
        children.append(*child);
    for (auto& child : borrow(children)) {
        if (RefPtr localChild = dynamicDowncast<LocalFrame>(child.get()))
            localChild->loader().detachFromParent();
        else {
            // Detaching it would unload a same-site grandchild before its parent.
            Ref remoteChild = downcast<RemoteFrame>(child.get());
            remoteChild->client().destroyProvisionalFrame();
            remoteChild->detachLocalDescendants();
        }
    }
}

String RemoteFrame::renderTreeAsText(size_t baseIndent, OptionSet<RenderAsTextFlag> behavior)
{
    return m_client->renderTreeAsText(baseIndent, behavior);
}

String RemoteFrame::customUserAgent() const
{
    return m_customUserAgent;
}

String RemoteFrame::customUserAgentAsSiteSpecificQuirks() const
{
    return m_customUserAgentAsSiteSpecificQuirks;
}

String RemoteFrame::customNavigatorPlatform() const
{
    return m_customNavigatorPlatform;
}

URL RemoteFrame::urlForConsoleLog() const
{
    return protect(frameDocumentSecurityOrigin())->toURL();
}

OptionSet<AdvancedPrivacyProtections> RemoteFrame::advancedPrivacyProtections() const
{
    return m_advancedPrivacyProtections;
}

bool RemoteFrame::allowPrivacyProxy() const
{
    return m_allowPrivacyProxy;
}

void RemoteFrame::updateScrollingMode()
{
    if (RefPtr ownerElement = this->ownerElement())
        m_client->updateScrollingMode(ownerElement->scrollingMode());
}

void RemoteFrame::reportMixedContentViolation(bool blocked, const URL& target) const
{
    m_client->reportMixedContentViolation(blocked, target);
}

void RemoteFrame::addResourceTimingFromChild(FrameIdentifier childFrameID, ResourceTiming&& resourceTiming)
{
    m_client->addResourceTimingFromChild(childFrameID, WTF::move(resourceTiming));
}

SecurityOrigin* RemoteFrame::frameDocumentSecurityOrigin() const
{
    return frameTreeSyncData().frameDocumentSecurityOrigin.get();
}

std::optional<DocumentSecurityPolicy> RemoteFrame::frameDocumentSecurityPolicy() const
{
    return frameTreeSyncData().frameDocumentSecurityPolicy;
}

std::optional<AgentClusterIdentifier> RemoteFrame::frameAgentClusterIdentifier() const
{
    auto& securityPolicy = frameTreeSyncData().frameDocumentSecurityPolicy;
    return securityPolicy ? securityPolicy->agentClusterIdentifier : std::nullopt;
}

bool RemoteFrame::frameDocumentIsSandboxedOrigin() const
{
    auto& securityPolicy = frameTreeSyncData().frameDocumentSecurityPolicy;
    return securityPolicy && securityPolicy->isSandboxedOrigin;
}

String RemoteFrame::frameURLProtocol() const
{
    return frameTreeSyncData().frameURLProtocol;
}

const SecurityOrigin& RemoteFrame::frameDocumentSecurityOriginOrOpaque() const
{
    if (auto* securityOrigin = frameDocumentSecurityOrigin())
        return *securityOrigin;
    return SecurityOrigin::opaqueOrigin();
}

AutoplayPolicy RemoteFrame::autoplayPolicy() const
{
    return m_autoplayPolicy;
}

ColorSchemePreference RemoteFrame::colorSchemePreference() const
{
    return m_colorSchemePreference;
}

float RemoteFrame::frameOwnerZoomFactorForChild(const Frame& child) const
{
    return child.frameTreeSyncData().frameRectAndZoom.ownerZoom;
}

void RemoteFrame::updateFrameRectAndZoom()
{
    RefPtr view = m_view;
    if (!view)
        return;
    RefPtr parentFrame = tree().parent();
    FrameRectAndZoom frameRectAndZoom { view->frameRect(), parentFrame ? parentFrame->frameOwnerZoomFactorForChild(*this) : 1.0f };
    if (frameRectAndZoom == frameTreeSyncData().frameRectAndZoom)
        return;
    frameTreeSyncData().frameRectAndZoom = frameRectAndZoom;
    m_client->frameRectAndZoomDidChange(frameRectAndZoom);
}

String RemoteFrame::debugDescription() const
{
    StringBuilder builder;

    builder.append("RemoteFrame 0x"_s, hex(reinterpret_cast<uintptr_t>(this), Lowercase));
    if (isMainFrame())
        builder.append(" (main frame)"_s);

    return builder.toString();
}

} // namespace WebCore
