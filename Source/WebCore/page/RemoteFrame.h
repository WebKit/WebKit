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

#pragma once

#include <WebCore/AXObjectTypes.h>
#include <WebCore/ContentExtensionEnablement.h>
#include <WebCore/Frame.h>
#include <WebCore/LayerHostingContextIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <wtf/Markable.h>
#include <wtf/RefPtr.h>
#include <wtf/TypeCasts.h>
#include <wtf/UniqueRef.h>

namespace WebCore {

class IntPoint;
class RemoteDOMWindow;
class RemoteFrameClient;
class RemoteFrameView;
class WeakPtrImplWithEventTargetData;
class ResourceTiming;


enum class AdvancedPrivacyProtections : uint16_t;
enum class AutoplayPolicy : uint8_t;
enum class RenderAsTextFlag : uint16_t;

struct AccessibilityRemoteToken;

class RemoteFrame final : public Frame {
public:
    using ClientCreator = CompletionHandler<UniqueRef<RemoteFrameClient>(RemoteFrame&)>;
    WEBCORE_EXPORT static Ref<RemoteFrame> createMainFrame(Page&, ClientCreator&&, FrameIdentifier, Frame* opener, Ref<FrameTreeSyncData>&&);
    WEBCORE_EXPORT static Ref<RemoteFrame> createSubframe(Page&, ClientCreator&&, FrameIdentifier, Frame& parent, Frame* opener, std::optional<LayerHostingContextIdentifier>, Ref<FrameTreeSyncData>&&, AddToFrameTree);
    ~RemoteFrame();

    NODELETE RemoteDOMWindow& window() const LIFETIME_BOUND;

    const RemoteFrameClient& client() const LIFETIME_BOUND { return m_client.get(); }
    RemoteFrameClient& client() LIFETIME_BOUND { return m_client.get(); }

    RemoteFrameView* view() const LIFETIME_BOUND { return m_view.get(); }
    WEBCORE_EXPORT void setView(RefPtr<RemoteFrameView>&&);
    void updateViewScrollPositionFromFrameTreeSyncData();

    Markable<LayerHostingContextIdentifier> layerHostingContextIdentifier() const { return m_layerHostingContextIdentifier; }

    // The WebContent process whose LocalFrame actually hosts this frame's content.
    // A RemoteFrame is a stub in every other process, so the hosting process must be
    // recorded explicitly (it is plumbed in when the stub is created or when a local
    // frame transitions to remote on a process swap). When it has not been recorded,
    // this falls back to the process encoded in the FrameIdentifier's upper bits, which
    // matches the legacy IdentifierRegistry::protocolFrameId(FrameIdentifier) behavior.
    // See webkit.org/b/310164.
    NODELETE WEBCORE_EXPORT ProcessIdentifier hostingProcessIdentifier() const;
    void setHostingProcessIdentifier(ProcessIdentifier processID) { m_hostingProcessIdentifier = processID; }

    String renderTreeAsText(size_t baseIndent, OptionSet<RenderAsTextFlag>);
    void bindRemoteAccessibilityFrames(int processIdentifier, AccessibilityRemoteToken, CompletionHandler<void(AccessibilityRemoteToken, int)>&&);
    void updateRemoteFrameOffsetInMainFrame(IntPoint);
    void updateFrameRectAndZoom();
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    void updateRemoteFrameAccessibilityInheritedState(const InheritedFrameState&);
#endif
    void unbindRemoteAccessibilityFrames(int);

    void setCustomUserAgent(String&& customUserAgent) { m_customUserAgent = WTF::move(customUserAgent); }
    NODELETE String customUserAgent() const final;
    void setCustomUserAgentAsSiteSpecificQuirks(String&& customUserAgentAsSiteSpecificQuirks) { m_customUserAgentAsSiteSpecificQuirks = WTF::move(customUserAgentAsSiteSpecificQuirks); }
    NODELETE String customUserAgentAsSiteSpecificQuirks() const final;

    void setCustomNavigatorPlatform(String&& customNavigatorPlatform) { m_customNavigatorPlatform = WTF::move(customNavigatorPlatform); }
    NODELETE String customNavigatorPlatform() const final;

    void setAdvancedPrivacyProtections(OptionSet<AdvancedPrivacyProtections> advancedPrivacyProtections) { m_advancedPrivacyProtections = advancedPrivacyProtections; }
    NODELETE OptionSet<AdvancedPrivacyProtections> advancedPrivacyProtections() const final;

    void setAllowPrivacyProxy(bool allowPrivacyProxy) { m_allowPrivacyProxy = allowPrivacyProxy; }
    NODELETE bool allowPrivacyProxy() const final;

    void setAutoplayPolicy(AutoplayPolicy autoplayPolicy) { m_autoplayPolicy = autoplayPolicy; }
    NODELETE AutoplayPolicy autoplayPolicy() const final;

    void setColorSchemePreference(ColorSchemePreference colorSchemePreference) { m_colorSchemePreference = colorSchemePreference; }
    NODELETE ColorSchemePreference colorSchemePreference() const final;

    void setContentExtensionEnablement(ContentExtensionEnablement&& enablement) { m_contentExtensionEnablement = WTF::move(enablement); }
    const ContentExtensionEnablement& contentExtensionEnablement() const LIFETIME_BOUND { return m_contentExtensionEnablement; }

    bool hasFullscreenElement() const { return m_hasFullscreenElement; }
    void setHasFullscreenElement(bool hasFullscreenElement) { m_hasFullscreenElement = hasFullscreenElement; }

    void updateScrollingMode() final;
    void reportMixedContentViolation(bool blocked, const URL& target) const final;
    void addResourceTimingFromChild(FrameIdentifier childFrameID, ResourceTiming&&);

    String debugDescription() const final;

    WEBCORE_EXPORT const SecurityOrigin& frameDocumentSecurityOriginOrOpaque() const;
    NODELETE bool frameDocumentIsSandboxedOrigin() const;

    WEBCORE_EXPORT void detachLocalDescendants();

private:
    WEBCORE_EXPORT explicit RemoteFrame(Page&, ClientCreator&&, FrameIdentifier, HTMLFrameOwnerElement*, Frame* parent, Markable<LayerHostingContextIdentifier>, Frame* opener, Ref<FrameTreeSyncData>&&, AddToFrameTree = AddToFrameTree::Yes);

    void frameDetached() final;
    NODELETE bool preventsParentFromBeingComplete() const final;
    void changeLocation(FrameLoadRequest&&) final;
    void loadFrameRequest(FrameLoadRequest&&, Event*) final;
    void didFinishLoadInAnotherProcess() final;
    bool isRootFrame() const final { return false; }
    URL urlForConsoleLog() const final;
    NODELETE SecurityOrigin* frameDocumentSecurityOrigin() const final;
    NODELETE std::optional<DocumentSecurityPolicy> frameDocumentSecurityPolicy() const final;
    NODELETE std::optional<AgentClusterIdentifier> frameAgentClusterIdentifier() const final;
    NODELETE String frameURLProtocol() const final;
    float frameOwnerZoomFactorForChild(const Frame&) const final;

    NODELETE FrameView* virtualView() const LIFETIME_BOUND final;
    void disconnectView() final;
    NODELETE DOMWindow* virtualWindow() const final;
    NODELETE FrameLoaderClient& loaderClient() LIFETIME_BOUND final;
    void reinitializeDocumentSecurityContext() final { }

    const Ref<RemoteDOMWindow> m_window;
    RefPtr<RemoteFrameView> m_view;
    const UniqueRef<RemoteFrameClient> m_client;
    Markable<LayerHostingContextIdentifier> m_layerHostingContextIdentifier;
    Markable<ProcessIdentifier> m_hostingProcessIdentifier;
    String m_customUserAgent;
    String m_customUserAgentAsSiteSpecificQuirks;
    String m_customNavigatorPlatform;
    OptionSet<AdvancedPrivacyProtections> m_advancedPrivacyProtections;
    bool m_allowPrivacyProxy { true };
    AutoplayPolicy m_autoplayPolicy;
    ColorSchemePreference m_colorSchemePreference;
    ContentExtensionEnablement m_contentExtensionEnablement { ContentExtensionDefaultEnablement::Enabled, { } };
    bool m_preventsParentFromBeingComplete { true };
    bool m_hasStartedDetaching { false };
    bool m_hasFullscreenElement { false };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::RemoteFrame)
static bool isType(const WebCore::Frame& frame) { return frame.frameType() == WebCore::Frame::FrameType::Remote; }
SPECIALIZE_TYPE_TRAITS_END()
