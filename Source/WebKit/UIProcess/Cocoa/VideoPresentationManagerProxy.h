/*
 * Copyright (C) 2014 Apple Inc. All rights reserved.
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

#if ENABLE(VIDEO_PRESENTATION_MODE)

#include "LayerHostingContext.h"
#include "MessageReceiver.h"
#include "PlaybackSessionContextIdentifier.h"
#include <WebCore/AudioSession.h>
#include <WebCore/CocoaView.h>
#include <WebCore/HostingContext.h>
#include <WebCore/ImmersiveVideoMetadata.h>
#include <WebCore/MediaPlayerIdentifier.h>
#include <WebCore/PlatformLayer.h>
#include <WebCore/PlatformLayerIdentifier.h>
#include <WebCore/PlatformVideoPresentationInterface.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/VideoPresentationModel.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/MachSendRightAnnotated.h>
#include <wtf/Observer.h>
#include <wtf/RefPtr.h>
#include <wtf/WeakHashSet.h>
#include <wtf/text/WTFString.h>

OBJC_CLASS NSDictionary;
OBJC_CLASS WKLayerHostView;
OBJC_CLASS WKProjectionCameraGestureController;
OBJC_CLASS WKSPlayableViewControllerHost;
OBJC_CLASS WKVideoView;
OBJC_CLASS WebAVPlayerLayer;
OBJC_CLASS WebAVPlayerLayerView;

namespace WebKit {

constexpr size_t DefaultMockPictureInPictureWindowWidth = 100;
constexpr size_t DefaultMockPictureInPictureWindowHeight = 100;

class WebPageProxy;
class PlaybackSessionManagerProxy;
class PlaybackSessionModelContext;
class VideoPresentationManagerProxy;
class RemoteLayerTreeHost;
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
class LayerHostingVisibilityPropagator;
#endif
struct SharedPreferencesForWebProcess;

class VideoPresentationModelContext final
    : public WebCore::VideoPresentationModel  {
public:
    static Ref<VideoPresentationModelContext> create(VideoPresentationManagerProxy& manager, PlaybackSessionModelContext& playbackSessionModel, PlaybackSessionContextIdentifier contextId)
    {
        return adoptRef(*new VideoPresentationModelContext(manager, playbackSessionModel, contextId));
    }
    virtual ~VideoPresentationModelContext();

    void requestCloseAllMediaPresentations(bool finishedWithMedia, CompletionHandler<void()>&&);

#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    LayerHostingVisibilityPropagator* layerHostingVisibilityPropagator() const LIFETIME_BOUND { return m_layerHostingVisibilityPropagator.get(); }
    void setLayerHostingVisibilityPropagator(RefPtr<LayerHostingVisibilityPropagator>&&);
#endif

private:
    friend class VideoPresentationManagerProxy;
    VideoPresentationModelContext(VideoPresentationManagerProxy&, PlaybackSessionModelContext&, PlaybackSessionContextIdentifier);

    void setVideoDimensions(const WebCore::FloatSize&);
    void audioSessionCategoryChanged(WebCore::AudioSessionCategory, WebCore::AudioSessionMode, WebCore::RouteSharingPolicy);
    void routingContextUIDChanged(const String&);
    void setHasObjectViewBox(bool);

    // VideoPresentationModel
    void addClient(WebCore::VideoPresentationModelClient&) override;
    void removeClient(WebCore::VideoPresentationModelClient&) override;
    void requestFullscreenMode(WebCore::HTMLMediaElementEnums::VideoFullscreenMode, bool finishedWithMedia = false) override;
    void setVideoLayerFrame(WebCore::FloatRect) override;
    void setVideoLayerGravity(WebCore::MediaPlayerEnums::VideoGravity) override;
    void setVideoFullscreenFrame(WebCore::FloatRect) override;
    void fullscreenModeChanged(WebCore::HTMLMediaElementEnums::VideoFullscreenMode, ShouldNotifyMediaElement) override;
    bool hasVideo() const override { return m_hasVideo; }
    bool isChildOfElementFullscreen() const final { return m_isChildOfElementFullscreen; }
    bool hasObjectViewBox() const final { return m_hasObjectViewBox; }

    WebCore::FloatSize videoDimensions() const override { return m_videoDimensions; }
#if PLATFORM(IOS_FAMILY)
    UIViewController *presentingViewController() final;
    RetainPtr<UIViewController> createVideoFullscreenViewController(AVPlayerViewController*) final;
#endif
    void willEnterPictureInPicture() final;
    void didEnterPictureInPicture() final;
    void failedToEnterPictureInPicture() final;
    void willExitPictureInPicture() final;
    void didExitPictureInPicture() final;
    void requestRouteSharingPolicyAndContextUID(CompletionHandler<void(WebCore::RouteSharingPolicy, String&&)>&&) final;

    void requestUpdateInlineRect() final;
    void requestVideoContentLayer() final;
    void returnVideoContentLayer() final;
    void returnVideoView() final;
    void didSetupFullscreen() final;
    void didCreateFullscreenPlayerLayer() final;
    void failedToEnterFullscreen() final;
    void didEnterFullscreen(const WebCore::FloatSize&) final;
    void willExitFullscreen() final;
    void didExitFullscreen() final;
    void didCleanupFullscreen() final;
    void fullscreenMayReturnToInline() final;
#if ENABLE(LINEAR_MEDIA_PLAYER)
    void didEnterExternalPlayback() final;
    void didExitExternalPlayback() final;
#endif
    void setRequiresTextTrackRepresentation(bool) final;
    void setTextTrackRepresentationBounds(const WebCore::IntRect&) final;

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
    void requestShowCaptionDisplaySettingsPreview(const String&) final;
    void requestHideCaptionDisplaySettingsPreview() final;
#endif

#if !RELEASE_LOG_DISABLED
    uint64_t logIdentifier() const final;
    uint64_t nextChildIdentifier() const final;
    const Logger* loggerPtr() const final;

    ASCIILiteral logClassName() const { return "VideoPresentationModelContext"_s; };
    NODELETE WTFLogChannel& logChannel() const;
#endif

    WeakPtr<VideoPresentationManagerProxy> m_manager;
    const Ref<PlaybackSessionModelContext> m_playbackSessionModel;
    PlaybackSessionContextIdentifier m_contextId;

    WeakHashSet<WebCore::VideoPresentationModelClient> m_clients;
    WebCore::FloatSize m_videoDimensions;
    bool m_hasVideo { false };
    bool m_isChildOfElementFullscreen { false };
    bool m_hasObjectViewBox { false };

#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    RefPtr<LayerHostingVisibilityPropagator> m_layerHostingVisibilityPropagator;
#endif

#if !RELEASE_LOG_DISABLED
    mutable uint64_t m_childIdentifierSeed { 0 };
#endif
};

class VideoPresentationManagerProxy
    : public RefCounted<VideoPresentationManagerProxy>
    , public CanMakeWeakPtr<VideoPresentationManagerProxy>
    , private IPC::MessageReceiver {
public:
    USING_CAN_MAKE_WEAKPTR(CanMakeWeakPtr<VideoPresentationManagerProxy>);

    static Ref<VideoPresentationManagerProxy> create(WebPageProxy&, PlaybackSessionManagerProxy&);
    virtual ~VideoPresentationManagerProxy();

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    void invalidate();

    void requestHideAndExitFullscreen();
    bool hasMode(WebCore::HTMLMediaElementEnums::VideoFullscreenMode) const;
    bool mayAutomaticallyShowVideoPictureInPicture() const;
    void applicationDidBecomeActive();
    bool isVisible() const;

    void setMockVideoPresentationModeEnabled(bool enabled) { m_mockVideoPresentationModeEnabled = enabled; }
    void setSupportsAutoDocking(bool);
    WebCore::FloatRect lastSetupFullscreenRectForTesting() const { return m_lastSetupFullscreenRectForTesting; }
    bool lastSetupFullscreenSupportsAutoDockingForTesting() const { return m_lastSetupFullscreenSupportsAutoDockingForTesting; }
    RetainPtr<NSDictionary> projectionStateForTesting() const;
    bool setSpatialCameraForTesting(double yaw, double pitch, double fieldOfView);

    struct SpatialCamera {
        double yaw { 0 };
        double pitch { 0 };
        double fieldOfView { 0 };

        friend bool operator==(const SpatialCamera&, const SpatialCamera&) = default;
    };
    std::optional<SpatialCamera> projectionCamera(PlaybackSessionContextIdentifier) const;
    bool setSpatialCamera(PlaybackSessionContextIdentifier, const SpatialCamera&);

    void requestRouteSharingPolicyAndContextUID(PlaybackSessionContextIdentifier, CompletionHandler<void(WebCore::RouteSharingPolicy, String&&)>&&);

    bool isPlayingVideoInPictureInPicture() const;

    RefPtr<WebCore::PlatformVideoPresentationInterface> controlsManagerInterface();
    NODELETE RefPtr<WebCore::PlatformVideoPresentationInterface> findInterface(PlaybackSessionContextIdentifier) const;
    using VideoInPictureInPictureDidChangeObserver = WTF::Observer<void(bool)>;
    void addVideoInPictureInPictureDidChangeObserver(const VideoInPictureInPictureDidChangeObserver&);

    void forEachSession(NOESCAPE const Function<void(VideoPresentationModelContext&, WebCore::PlatformVideoPresentationInterface&)>&);

    void syncProjectionContents(const RemoteLayerTreeHost&);

#if PLATFORM(IOS_FAMILY)
    RefPtr<WebCore::PlatformVideoPresentationInterface> returningToStandbyInterface() const;
    AVPlayerViewController *playerViewController(PlaybackSessionContextIdentifier) const;
    RetainPtr<WKVideoView> createViewWithID(PlaybackSessionContextIdentifier, const WebCore::HostingContext&, const WebCore::FloatSize& initialSize, const WebCore::FloatSize& nativeSize, float hostingScaleFactor);
#endif

#if ENABLE(LINEAR_MEDIA_PLAYER)
    WKSPlayableViewControllerHost *playableViewController(PlaybackSessionContextIdentifier) const;
#endif

    PlatformLayerContainer createLayerWithID(PlaybackSessionContextIdentifier, const WebCore::HostingContext&, const WebCore::FloatSize& initialSize, const WebCore::FloatSize& nativeSize, float hostingScaleFactor);

    void willRemoveLayerForID(PlaybackSessionContextIdentifier);
    std::optional<SharedPreferencesForWebProcess> sharedPreferencesForWebProcess(IPC::Connection&) const;

    void swapFullscreenModes(PlaybackSessionContextIdentifier, PlaybackSessionContextIdentifier);

    RefPtr<WebCore::PlatformVideoPresentationInterface> bestVideoForElementFullscreen();

private:
    friend class RemotePageVideoPresentationManagerProxy;
    friend class VideoPresentationModelContext;

    explicit VideoPresentationManagerProxy(WebPageProxy&, PlaybackSessionManagerProxy&);
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;

    template <typename Message> void sendToWebProcess(PlaybackSessionContextIdentifier, Message&&);

    typedef std::pair<Ref<VideoPresentationModelContext>, Ref<WebCore::PlatformVideoPresentationInterface>> ModelInterfacePair;

    struct ProjectionLayerTakeover {
        RetainPtr<WebAVPlayerLayer> playerLayer;
        RetainPtr<CALayer> originalVideoSublayer;
        RetainPtr<CALayer> originalSuperlayer;
        RetainPtr<NSString> originalVideoGravity;
        RetainPtr<NSString> originalViewControllerVideoGravity;
        WebCore::FloatSize lastSentViewportSize;
    };

    enum class ProjectionContextLifetime : bool { Remove, Keep };

    ModelInterfacePair createModelAndInterface(PlaybackSessionContextIdentifier);
    const ModelInterfacePair& ensureModelAndInterface(PlaybackSessionContextIdentifier) LIFETIME_BOUND;
    NODELETE const ModelInterfacePair* findModelAndInterface(PlaybackSessionContextIdentifier) const;
    Ref<VideoPresentationModelContext> ensureModel(PlaybackSessionContextIdentifier);
    Ref<WebCore::PlatformVideoPresentationInterface> ensureInterface(PlaybackSessionContextIdentifier);

    // Qualifies an identifier from IPC with the sending process rather than trusting the sender.
    PlaybackSessionContextIdentifier contextIdForConnection(IPC::Connection&, WebCore::HTMLMediaElementIdentifier) const;
    Ref<VideoPresentationModelContext> ensureModel(IPC::Connection&, WebCore::HTMLMediaElementIdentifier);
    Ref<WebCore::PlatformVideoPresentationInterface> ensureInterface(IPC::Connection&, WebCore::HTMLMediaElementIdentifier);
    void ensureClientForContext(PlaybackSessionContextIdentifier);
    void addClientForContext(PlaybackSessionContextIdentifier);
    void removeClientForContext(PlaybackSessionContextIdentifier);
    void invalidateInterface(WebCore::PlatformVideoPresentationInterface&);

    void hasVideoInPictureInPictureDidChange(bool);

    RetainPtr<WKLayerHostView> createLayerHostViewWithID(PlaybackSessionContextIdentifier, const WebCore::HostingContext&, const WebCore::FloatSize& initialSize, float hostingScaleFactor);

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    void setVisibilityPropagationViewForLayerHostView(UIView *, WKLayerHostView *);
#endif

    void attachProjectionLayer(PlaybackSessionContextIdentifier);
    void detachProjectionLayer(PlaybackSessionContextIdentifier, ProjectionContextLifetime = ProjectionContextLifetime::Remove);
    void clearProjectionStateForContext(PlaybackSessionContextIdentifier);
    void projectionWillEnterPictureInPicture(PlaybackSessionContextIdentifier);
    void restoreVideoSublayer(PlaybackSessionContextIdentifier, const ProjectionLayerTakeover&);
    void pushProjectionViewportSize(PlaybackSessionContextIdentifier);
    std::optional<PlaybackSessionContextIdentifier> projectionContextForTesting() const;
    void attachProjectionCameraGestures(PlaybackSessionContextIdentifier, WebCore::PlatformVideoPresentationInterface&);
    void reassertProjectionGravity(PlaybackSessionContextIdentifier);
    RetainPtr<CALayer> projectionLayerForContext(PlaybackSessionContextIdentifier);

    // Messages from VideoPresentationManager
    void setupFullscreenWithID(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, const WebCore::HostingContext&, const WebCore::FloatRect& screenRect, const WebCore::FloatSize& initialSize, const WebCore::FloatSize& videoDimensions, float hostingScaleFactor, WebCore::HTMLMediaElementEnums::VideoFullscreenMode, bool allowsPictureInPicture, bool standby, bool blocksReturnToFullscreenFromPictureInPicture, bool hasObjectViewBox, std::optional<WebCore::PlatformLayerIdentifier> projectionLayerID);
    void setProjectionLayerID(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, std::optional<WebCore::PlatformLayerIdentifier>, bool rendererStopped);
    void spatialCameraChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, double yaw, double pitch, double fieldOfView);
    void setInlineRect(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, const WebCore::FloatRect& inlineRect, bool visible);
    void setHasVideoContentLayer(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool value);
    void setHasVideo(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool);
    void setDocumentVisibility(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool);
    void setIsChildOfElementFullscreen(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool);
    void audioSessionCategoryChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, WebCore::AudioSessionCategory, WebCore::AudioSessionMode, WebCore::RouteSharingPolicy);
    void routingContextUIDChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, const String&);
    void hasBeenInteractedWith(IPC::Connection&, WebCore::HTMLMediaElementIdentifier);
    void setVideoDimensions(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, const WebCore::FloatSize&);
    void setHasObjectViewBox(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool);
#if !PLATFORM(IOS_FAMILY)
    void enterFullscreen(IPC::Connection&, WebCore::HTMLMediaElementIdentifier);
#endif
    void enterFullscreenForContext(PlaybackSessionContextIdentifier);
    void exitFullscreen(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, WebCore::FloatRect finalRect, CompletionHandler<void(bool)>&&);
    void cleanupFullscreen(IPC::Connection&, WebCore::HTMLMediaElementIdentifier);
    void preparedToReturnToInline(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool visible, WebCore::FloatRect inlineRect);
    void preparedToExitFullscreen(IPC::Connection&, WebCore::HTMLMediaElementIdentifier);
    void exitFullscreenWithoutAnimationToMode(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, WebCore::HTMLMediaElementEnums::VideoFullscreenMode);
    void setVideoFullscreenMode(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, WebCore::HTMLMediaElementEnums::VideoFullscreenMode);
    void clearVideoFullscreenMode(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, WebCore::HTMLMediaElementEnums::VideoFullscreenMode);
    void setPlayerIdentifier(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, std::optional<WebCore::MediaPlayerIdentifier>);
    void textTrackRepresentationUpdate(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, WebCore::ShareableBitmap::Handle&& textTrack);
    void textTrackRepresentationSetContentsScale(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, float scale);
    void textTrackRepresentationSetHidden(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool hidden);
    void setRequiresTextTrackRepresentation(PlaybackSessionContextIdentifier, bool);
    void setTextTrackRepresentationBounds(PlaybackSessionContextIdentifier, const WebCore::IntRect&);

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
    void requestShowCaptionDisplaySettingsPreview(PlaybackSessionContextIdentifier, const String&);
    void requestHideCaptionDisplaySettingsPreview(PlaybackSessionContextIdentifier);
#endif

    // Messages to VideoPresentationManager
    void requestFullscreenMode(PlaybackSessionContextIdentifier, WebCore::HTMLMediaElementEnums::VideoFullscreenMode, bool finishedWithMedia = false);
    void requestUpdateInlineRect(PlaybackSessionContextIdentifier);
    void requestVideoContentLayer(PlaybackSessionContextIdentifier);
    void returnVideoContentLayer(PlaybackSessionContextIdentifier);
    void returnVideoView(PlaybackSessionContextIdentifier);
    void didSetupFullscreen(PlaybackSessionContextIdentifier);
    void willExitFullscreen(PlaybackSessionContextIdentifier);
    void didExitFullscreen(PlaybackSessionContextIdentifier);
    void failedToEnterFullscreen(PlaybackSessionContextIdentifier);
    void didEnterFullscreen(PlaybackSessionContextIdentifier, const WebCore::FloatSize&);
    void didCleanupFullscreen(PlaybackSessionContextIdentifier);
    void setVideoLayerFrame(PlaybackSessionContextIdentifier, WebCore::FloatRect);
    void setVideoLayerGravity(PlaybackSessionContextIdentifier, WebCore::MediaPlayerEnums::VideoGravity);
    void setVideoFullscreenFrame(PlaybackSessionContextIdentifier, WebCore::FloatRect);
    void fullscreenModeChanged(PlaybackSessionContextIdentifier, WebCore::HTMLMediaElementEnums::VideoFullscreenMode);
    void fullscreenMayReturnToInline(PlaybackSessionContextIdentifier);
#if ENABLE(LINEAR_MEDIA_PLAYER)
    void didEnterExternalPlayback(PlaybackSessionContextIdentifier);
    void didExitExternalPlayback(PlaybackSessionContextIdentifier);
#endif

    void requestCloseAllMediaPresentations(PlaybackSessionContextIdentifier, bool finishedWithMedia, CompletionHandler<void()>&&);
    void callCloseCompletionHandlers();

    void videosInElementFullscreenChanged();

#if !RELEASE_LOG_DISABLED
    NODELETE const Logger& logger() const;
    NODELETE uint64_t logIdentifier() const;
    ASCIILiteral logClassName() const;
    NODELETE WTFLogChannel& logChannel() const;
#endif

    bool m_mockVideoPresentationModeEnabled { false };
    WebCore::FloatSize m_mockPictureInPictureWindowSize { DefaultMockPictureInPictureWindowWidth, DefaultMockPictureInPictureWindowHeight };
    WebCore::FloatRect m_lastSetupFullscreenRectForTesting;
    bool m_supportsAutoDocking { true };
    bool m_lastSetupFullscreenSupportsAutoDockingForTesting { true };
    HashMap<PlaybackSessionContextIdentifier, WebCore::PlatformLayerIdentifier> m_projectionLayerIDs;
    HashMap<PlaybackSessionContextIdentifier, WebCore::PlatformLayerIdentifier> m_projectionAdoptedLayerIDs;
    HashMap<PlaybackSessionContextIdentifier, ProjectionLayerTakeover> m_projectionLayerTakeovers;
    HashMap<PlaybackSessionContextIdentifier, RetainPtr<CALayer>> m_ownedProjectionLayers;
    HashSet<PlaybackSessionContextIdentifier> m_projectionActiveContexts;
    HashSet<PlaybackSessionContextIdentifier> m_projectionSettledContexts;
    HashSet<PlaybackSessionContextIdentifier> m_projectionAwaitingPictureInPictureExit;
    HashMap<PlaybackSessionContextIdentifier, SpatialCamera> m_projectionCameras;
    HashMap<PlaybackSessionContextIdentifier, RetainPtr<WKProjectionCameraGestureController>> m_projectionCameraGestures;

    WeakPtr<WebPageProxy> m_page;
    const Ref<PlaybackSessionManagerProxy> m_playbackSessionManagerProxy;
    HashMap<PlaybackSessionContextIdentifier, ModelInterfacePair> m_contextMap;
    HashMap<PlaybackSessionContextIdentifier, int> m_clientCounts;
    HashSet<PlaybackSessionContextIdentifier> m_contextsHoldingFullscreenClient;
    Vector<CompletionHandler<void()>> m_closeCompletionHandlers;
    WeakHashSet<VideoInPictureInPictureDidChangeObserver> m_pipChangeObservers;
    Markable<PlaybackSessionContextIdentifier> m_lastInteractedWithVideo;
};

} // namespace WebKit

#endif // ENABLE(VIDEO_PRESENTATION_MODE)
