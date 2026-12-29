/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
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

#include "BrowsingContextGroup.h"
#include "EditorState.h"
#include "MessageReceiver.h"
#include "NavigationActionData.h"
#include "WebPageProxyMessageReceiverRegistration.h"
#include "WebProcessProxy.h"
#include <WebCore/FrameGeometrySyncData.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/NavigationIdentifier.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/Site.h>
#include <wtf/TZoneMalloc.h>

namespace IPC {
class Connection;
class Decoder;
class Encoder;
template<typename> class ConnectionSendSyncResult;
}

namespace WebCore {
enum class CrossOriginOpenerPolicyValue : uint8_t;
enum class FrameLoadType : uint8_t;
enum class HasInsecureContent : bool;
enum class MediaProducerMediaState : uint32_t;
enum class MouseEventPolicy : uint8_t;
enum class ScreenOrientationType : uint8_t;

class CertificateInfo;
class ResourceError;
class ResourceResponse;
class ResourceRequest;

using MediaProducerMediaStateFlags = OptionSet<MediaProducerMediaState>;
}

namespace WebKit {

class DrawingAreaProxy;
class NativeWebMouseEvent;
class RemotePageDrawingAreaProxy;
class RemotePageFullscreenManagerProxy;
class RemotePagePlaybackSessionManagerProxy;
class RemotePageScreenOrientationManagerProxy;
class RemotePageVideoPresentationManagerProxy;
class RemotePageVisitedLinkStoreRegistration;
class RemotePageWebAuthenticatorCoordinatorProxy;
class UserData;
class WebFrameProxy;
class WebPageProxy;
class WebProcessProxy;
class WebScreenOrientationManagerProxy;

#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
class RemotePageWebDeviceOrientationUpdateProviderProxy;
#endif

struct FrameInfoData;
struct FrameTreeCreationParameters;
struct NavigationActionData;
struct URLSchemeTaskParameters;

using LayerHostingContextID = uint32_t;

enum class ProcessTerminationReason : uint8_t;

class RemotePageProxy : public IPC::MessageReceiver, public RefCounted<RemotePageProxy> {
    WTF_MAKE_TZONE_ALLOCATED(RemotePageProxy);
public:
    static Ref<RemotePageProxy> create(WebPageProxy&, WebProcessProxy&, const WebCore::Site&, WebPageProxyMessageReceiverRegistration* = nullptr, std::optional<WebCore::PageIdentifier> = std::nullopt);
    ~RemotePageProxy();

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    NODELETE WebPageProxy* page() const;

    void injectPageIntoNewProcess();

    WebPageProxyMessageReceiverRegistration& messageReceiverRegistration() LIFETIME_BOUND { return m_messageReceiverRegistration; }

    WebProcessProxy& process() LIFETIME_BOUND { return m_process.get(); }
    WebProcessProxy& siteIsolatedProcess() const LIFETIME_BOUND { return m_process.get(); }
    WebCore::PageIdentifier pageID() const { return m_webPageID; } // FIXME: Remove this in favor of identifierInSiteIsolatedProcess.
    WebCore::PageIdentifier identifierInSiteIsolatedProcess() const { return m_webPageID; }
    const WebCore::Site& site() const LIFETIME_BOUND { return m_site; }

    WebCore::MediaProducerMediaStateFlags mediaState() const { return m_mediaState; }
    void setDrawingArea(DrawingAreaProxy*);

    const std::optional<WebCore::FrameViewportInfo>& lastSentMainFrameViewportInfo() const LIFETIME_BOUND { return m_lastSentMainFrameViewportInfo; }
    void setLastSentMainFrameViewportInfo(const WebCore::FrameViewportInfo& viewportInfo) { m_lastSentMainFrameViewportInfo = viewportInfo; }

    void setCurrentOrientation(WebCore::ScreenOrientationType);

    bool hasNetworkRequestsInProgress() const { return m_hasNetworkRequestsInProgress; }
    bool canShortCircuitHorizontalWheelEvents() const { return m_canShortCircuitHorizontalWheelEvents; }
#if ENABLE(MODEL_PROCESS)
    bool hasModelElement() const { return m_hasModelElement; }
#endif
#if ENABLE(MEDIA_STREAM)
    bool shouldListenToVoiceActivity() const { return m_shouldListenToVoiceActivity; }
#endif

    void disconnect(ShouldSendCloseMessage = ShouldSendCloseMessage::Yes);
    bool isDisconnected() const { return m_disconnected; }

#if ENABLE(DEVICE_ORIENTATION)
    void clearDeviceOrientationAndMotionPermissions();
#endif

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    void didCreateContextInWebProcessForVisibilityPropagation(LayerHostingContextID);
    LayerHostingContextID contextIDForVisibilityPropagationInWebProcess() const { return m_contextIDForVisibilityPropagationInWebProcess; }
#endif

    EditorState& editorState() { return m_editorState; }

#if PLATFORM(GTK) || PLATFORM(WPE)
    const String& accessibilityPlugID() const LIFETIME_BOUND { return m_accessibilityPlugID; }
#endif

private:
    RemotePageProxy(WebPageProxy&, WebProcessProxy&, const WebCore::Site&, WebPageProxyMessageReceiverRegistration*, std::optional<WebCore::PageIdentifier>);

    void initializeAfterAdoption();

    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) final;
    void didReceiveSyncMessage(IPC::Connection&, IPC::Decoder&, UniqueRef<IPC::Encoder>&) final;
    void isPlayingMediaDidChange(WebCore::MediaProducerMediaStateFlags);
    void startURLSchemeTask(IPC::Connection&, URLSchemeTaskParameters&&);
    void loadSynchronousURLSchemeTask(IPC::Connection&, URLSchemeTaskParameters&&, CompletionHandler<void(const WebCore::ResourceResponse&, const WebCore::ResourceError&, Vector<uint8_t>&&)>&&);

    void setNetworkRequestsInProgress(bool);
    void setCanShortCircuitHorizontalWheelEvents(bool);
#if ENABLE(MODEL_PROCESS)
    void setHasModelElement(bool hasModelElement) { m_hasModelElement = hasModelElement; }
#endif
#if ENABLE(MEDIA_STREAM)
    void setShouldListenToVoiceActivity(bool);
#endif
#if PLATFORM(GTK) || PLATFORM(WPE)
    void bindAccessibilityTree(const String& plugID) { m_accessibilityPlugID = plugID; }
#endif

    const WebCore::PageIdentifier m_webPageID;
    const Ref<WebProcessProxy> m_process;
    const WeakPtr<WebPageProxy> m_page;
    const WebCore::Site m_site;
    RefPtr<RemotePageDrawingAreaProxy> m_drawingArea;
    std::optional<WebCore::FrameViewportInfo> m_lastSentMainFrameViewportInfo;
#if ENABLE(FULLSCREEN_API)
    RefPtr<RemotePageFullscreenManagerProxy> m_fullscreenManager;
#endif
#if ENABLE(VIDEO_PRESENTATION_MODE)
    RefPtr<RemotePageVideoPresentationManagerProxy> m_videoPresentationManager;
#endif
#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
    RefPtr<RemotePageWebDeviceOrientationUpdateProviderProxy> m_webDeviceOrientationUpdateProvider;
#endif
#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
    RefPtr<RemotePagePlaybackSessionManagerProxy> m_playbackSessionManager;
#endif
    std::unique_ptr<RemotePageVisitedLinkStoreRegistration> m_visitedLinkStoreRegistration;
    WebPageProxyMessageReceiverRegistration m_messageReceiverRegistration;
    WebCore::MediaProducerMediaStateFlags m_mediaState;
    RefPtr<RemotePageScreenOrientationManagerProxy> m_screenOrientationManager;
#if ENABLE(WEB_AUTHN)
    RefPtr<RemotePageWebAuthenticatorCoordinatorProxy> m_webAuthenticatorCoordinator;
#endif
#if ENABLE(WEBXR)
    bool m_isReceivingXRMessages { false };
#endif
    bool m_hasNetworkRequestsInProgress { false };
    bool m_canShortCircuitHorizontalWheelEvents { true };
#if ENABLE(MODEL_PROCESS)
    bool m_hasModelElement { false };
#endif
#if ENABLE(MEDIA_STREAM)
    bool m_shouldListenToVoiceActivity { false };
#endif
    bool m_disconnected { false };
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    LayerHostingContextID m_contextIDForVisibilityPropagationInWebProcess { 0 };
#endif

    EditorState m_editorState;
#if PLATFORM(GTK) || PLATFORM(WPE)
    String m_accessibilityPlugID;
#endif
};

}
