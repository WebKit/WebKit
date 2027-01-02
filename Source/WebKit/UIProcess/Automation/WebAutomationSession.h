/*
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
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

#include "APIObject.h"
#include "AutomationBackendDispatchers.h"
#include "AutomationFrontendDispatchers.h"
#include "Connection.h"
#include "DownloadID.h"
#include "FrameTreeNodeData.h"
#include "MessageReceiver.h"
#include "MessageSender.h"
#include "SimulatedInputDispatcher.h"
#include "Untrusted.h"
#include "WebEvent.h"
#include "WebPageProxyIdentifier.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <JavaScriptCore/InspectorFrontendChannel.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/NavigationIdentifier.h>
#include <WebCore/ResourceLoaderIdentifier.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/ShareableBitmap.h>
#include <wtf/CheckedPtr.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Forward.h>
#include <wtf/HashSet.h>
#include <wtf/ListHashSet.h>
#include <wtf/Markable.h>
#include <wtf/RefCounted.h>
#include <wtf/RunLoop.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/WallTime.h>
#include <wtf/WeakPtr.h>

#if ENABLE(REMOTE_INSPECTOR)
#include <JavaScriptCore/RemoteAutomationTarget.h>
#endif

#if ENABLE(WEBDRIVER_BIDI)
#include "BidiScriptResultOwnership.h"
#include "IdentifierTypes.h"
#endif

namespace API {
class AutomationSessionClient;
class Navigation;
#if ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
enum AutomationSessionWebExtensionResourceOptions : uint16_t;
#endif
}

namespace Inspector {
class BackendDispatcher;
class FrontendRouter;
struct InitiatorCallFrame;
}

namespace WebCore {
class IntPoint;
class IntRect;
class NetworkLoadMetrics;
class ResourceError;
class ResourceRequest;
class ResourceResponse;
enum class FetchOptionsDestination : uint8_t;

enum class IsNavigationToCurrentFragment : bool;

struct Cookie;
}

#if PLATFORM(COCOA)
OBJC_CLASS NSArray;
typedef struct CGImage* CGImageRef;
typedef unsigned short unichar;
#endif

#if USE(APPKIT)
OBJC_CLASS NSEvent;
#endif

namespace API {
class OpenPanelParameters;
}

namespace WebKit {

class DownloadProxy;
enum class WebAutomationSessionDownloadEndStatus : bool { Canceled, Complete };

class SandboxExtension;
class ViewSnapshot;
class WebFrameProxy;
class WebOpenPanelResultListenerProxy;
class WebPageProxy;
class WebPageInspectorController;
class WebProcessPool;
class WebProcessProxy;
struct BidiPreloadScripts;

#if ENABLE(REMOTE_INSPECTOR)
class InspectorPassthroughChannel;
#endif

#if ENABLE(WEBDRIVER_BIDI)
class WebDriverBidiProcessor;
#endif

enum class ForceSoftwareCapturingViewportSnapshot : bool;
enum class SameDocumentNavigationType : uint8_t;

enum class NodeHandleKind : bool { WebElementReference, SharedReference };

class AutomationCommandError {
public:
    Inspector::Protocol::Automation::ErrorMessage type;
    std::optional<String> message { std::nullopt };
    
    AutomationCommandError(Inspector::Protocol::Automation::ErrorMessage type)
        : type(type) { }

    AutomationCommandError(Inspector::Protocol::Automation::ErrorMessage type, const String& message)
        : type(type)
        , message(message) { }
    
    String toProtocolString();
};

using AutomationCompletionHandler = WTF::CompletionHandler<void(std::optional<AutomationCommandError>)>;

using PageAndFrameHandle = std::pair<String, String>;

class WebAutomationSession final : public API::ObjectImpl<API::Object::Type::AutomationSession>
    , public IPC::MessageReceiver
    , public Inspector::AutomationBackendDispatcherHandler
#if ENABLE(WEBDRIVER_ACTIONS_API)
    , public SimulatedInputDispatcher::Client
#endif
{

#if ENABLE(WEBDRIVER_BIDI)
friend class WebDriverBidiProcessor;
#endif

#if ENABLE(REMOTE_INSPECTOR)
friend class InspectorPassthroughChannel;
#endif

public:
    WebAutomationSession(bool siteIsolationEnabled = false);
    ~WebAutomationSession() override;

    void ref() const final { API::Object::ref(); }
    void deref() const final { API::Object::deref(); }


#if ENABLE(REMOTE_INSPECTOR)
    class Debuggable : public Inspector::RemoteAutomationTarget {
    public:
        static Ref<Debuggable> create(WebAutomationSession&);

        NODELETE void sessionDestroyed();

    // Inspector::RemoteAutomationTarget API
    RefPtr<StringImpl> name() const;
    void dispatchMessageFromRemote(RefPtr<StringImpl>&& message);
    void connect(Inspector::FrontendChannel&, bool isAutomaticConnection = false, bool immediatelyPause = false);
    void disconnect(Inspector::FrontendChannel&);

    private:
        explicit Debuggable(WebAutomationSession&);

        WeakPtr<WebAutomationSession> m_session;
    };
#endif // ENABLE(REMOTE_INSPECTOR)

    void setClient(std::unique_ptr<API::AutomationSessionClient>&&);

    void setSessionIdentifier(const String& sessionIdentifier) { m_sessionIdentifier = sessionIdentifier; }
    String sessionIdentifier() const { return m_sessionIdentifier; }

    bool siteIsolationEnabled() const { return m_siteIsolationEnabled; }

    NODELETE WebProcessPool* processPool() const;
    void setProcessPool(WebProcessPool*);

    // A same-document navigation is reported as such: it does not end a wait whose navigation was destroyed.
    enum class NavigationNotification : bool { LoadEnded, SameDocumentNavigation };
    void navigationOccurredForFrame(const WebFrameProxy&, API::Navigation* = nullptr, NavigationNotification = NavigationNotification::LoadEnded);
    void navigationDestroyed(const WebPageProxy&, const API::Navigation&);
    void documentLoadedForFrame(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>, WallTime timestamp);
    void loadCompletedForFrame(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>, WallTime timestamp);
    void inspectorFrontendLoaded(const WebPageProxy&);
    void keyboardEventsFlushedForPage(const WebPageProxy&);
    void mouseEventsFlushedForPage(const WebPageProxy&);
    void wheelEventsFlushedForPage(const WebPageProxy&);
    // The WebProcess has just been told to create its WebAutomationSessionProxy.
    void didEnsureAutomationSessionProxy(WebProcessProxy&);
#if ENABLE(WEBDRIVER_BIDI)
    BidiPreloadScripts preloadScriptsForPage(const WebPageProxy&) const;
    void didCreatePage(WebPageProxy&);
    void bidiSubscriptionsDidChange();
    // browsingContext.navigate: loads `url` in the page, or in `frameHandle`'s frame when it is not empty, and resolves with the
    // requested URL and the navigation id. Unlike the classic command, a navigation that fails or whose context closes is an error.
    void navigateBrowsingContextForBidi(const String&, const String&, const String& url, Inspector::Protocol::Automation::PageLoadStrategy, Seconds pageLoadTimeout, Inspector::CommandCallbackOf<RefPtr<StringImpl>, RefPtr<StringImpl>>&&);
    // browsingContext.reload: reloads the page, or `frameHandle`'s frame when it is not empty, with the same completion as navigate.
    enum class IgnoreCache : bool { No, Yes };
    void reloadBrowsingContextForBidi(const String&, const String&, IgnoreCache, Inspector::Protocol::Automation::PageLoadStrategy, Seconds pageLoadTimeout, Inspector::CommandCallbackOf<RefPtr<StringImpl>, RefPtr<StringImpl>>&&);
    void navigationStartedForFrame(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>);
    void navigationCommittedForFrame(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>);
    // The load event of a document that script reopened with document.open(), after its frame's load had ended.
    void loadEventDispatchedAfterDocumentOpenForFrame(const WebFrameProxy&);
    void navigationFailedForFrame(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>);
    void navigationAbortedForFrame(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>);
    void fragmentNavigatedForFrame(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>);
    void historyUpdatedForFrame(const WebFrameProxy&);
    // browsingContext.downloadWillBegin and downloadEnd. A navigation that became a download is reported in the frame that was
    // navigating, as navigationStarted was. Any other download, e.g. for a link with a download attribute, is reported in the
    // frame that started it. Either falls back to the main frame of the download's page when its frame is gone.
    // downloadWillBegin is called once the download has a response. A download that ends without one, e.g. on a network
    // error, was never reported, and downloadDidEnd then reports its end with a new download id.
    void downloadWillBegin(DownloadProxy&, const URL& responseURL, const String& suggestedFilename);
    void downloadDidEnd(DownloadProxy&, WebAutomationSessionDownloadEndStatus);
    // Called for each download that starts from one of the session's pages. Returns true if the session saves or
    // denies the download itself, because browser.setDownloadBehavior or the driver's default download folder
    // applies. The browser's own download handling is then never told about the download.
    bool handleNewDownload(WebPageProxy&, DownloadProxy&);
    // The UI process issues the network process a sandbox extension for each download's destination, which it can
    // only do in folders that it can write to itself.
    static bool canSaveDownloadsInFolder(const String&);
    // Returns false for a same-document navigation that is not reported because another report follows it, which
    // should then be the one to complete pending navigation commands.
    bool sameDocumentNavigationOccurredForFrame(const WebFrameProxy&, SameDocumentNavigationType, std::optional<WebCore::NavigationIdentifier>, const URL& previousURL, WebCore::IsNavigationToCurrentFragment);
    void contextCreatedForPage(WebPageProxy&);
    void didCreateFrame(const WebFrameProxy&);
    void willDestroyFrame(const WebFrameProxy&);
    void webProcessDidTerminate(WebCore::ProcessIdentifier);
    void contextCreatedForFrame(const WebFrameProxy&);
    void contextDestroyedForPage(const WebPageProxy&);
    void contextDestroyedForFrame(const WebFrameProxy&);
    void setViewportForPage(WebPageProxy&, std::optional<int> width, std::optional<int> height, std::optional<double> devicePixelRatio, Inspector::CommandCallback<void>&&);
#endif
    void willClosePage(const WebPageProxy&);
    NODELETE bool isTrackingWebExtensionPage(const WebPageProxy&) const;
    void handleRunOpenPanel(const WebPageProxy&, const WebFrameProxy&, const API::OpenPanelParameters&, WebOpenPanelResultListenerProxy&);
    void willShowJavaScriptDialog(WebPageProxy&, const String& message, std::optional<String>&& defaultValue);
    void didEnterFullScreenForPage(const WebPageProxy&);
    void didExitFullScreenForPage(const WebPageProxy&);

    NODELETE bool shouldAllowGetUserMediaForPage(const WebPageProxy&) const;

#if ENABLE(REMOTE_INSPECTOR)
    String name() const { return m_sessionIdentifier; }
    void dispatchMessageFromRemote(String&& message);
    void connect(Inspector::FrontendChannel&, bool isAutomaticConnection = false, bool immediatelyPause = false);
    void disconnect(Inspector::FrontendChannel&);

    void init();
    NODELETE bool isPaired() const;
    NODELETE bool isPendingTermination() const;
#endif

    void terminate();

#if ENABLE(WEBDRIVER_ACTIONS_API)

    // SimulatedInputDispatcher::Client API
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    void simulateMouseInteraction(WebPageProxy&, MouseInteraction, MouseButton, const WebCore::IntPoint& locationInView, const String& pointerType, AutomationCompletionHandler&&) override;
    void clearDoubleClicks() override;
#endif
#if ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
    void simulateTouchInteraction(WebPageProxy&, TouchInteraction, const WebCore::IntPoint& locationInView, std::optional<Seconds> duration, AutomationCompletionHandler&&) override;
#endif
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    void simulateKeyboardInteraction(WebPageProxy&, KeyboardInteraction, Variant<VirtualKey, CharKey>&&, AutomationCompletionHandler&&) override;
#endif
#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    void simulateWheelInteraction(WebPageProxy&, const WebCore::IntPoint& locationInView, const WebCore::IntSize& delta, AutomationCompletionHandler&&) override;
#endif
    void viewportInViewCenterPointOfElement(WebPageProxy&, std::optional<WebCore::FrameIdentifier>, const String&, NodeHandleKind, Function<void(std::optional<WebCore::IntPoint>, std::optional<AutomationCommandError>)>&&) override;

#endif // ENABLE(WEBDRIVER_ACTIONS_API)

    // Inspector::AutomationBackendDispatcherHandler API
    // NOTE: the set of declarations included in this interface depend on the "platform" property in Automation.json
    // and the --platform argument passed to the protocol bindings generator.

    // Platform: Generic
    void getBrowsingContexts(Inspector::CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::BrowsingContext>>>&&) override;
    void getBrowsingContext(StringImpl*, Inspector::CommandCallback<Ref<Inspector::Protocol::Automation::BrowsingContext>>&&) override;
    void createBrowsingContext(std::optional<Inspector::Protocol::Automation::BrowsingContextPresentation>&&, Inspector::CommandCallbackOf<RefPtr<StringImpl>, Inspector::Protocol::Automation::BrowsingContextPresentation>&&) override;
    void closeBrowsingContext(StringImpl*, Inspector::CommandCallback<void>&&) override;
    Inspector::CommandResult<void> deleteSession() override;
    void resolveBrowsingContext(StringImpl*, StringImpl*, Inspector::CommandCallback<void>&&) override;
    void switchToBrowsingContext(StringImpl*, StringImpl*, Inspector::CommandCallback<void>&&) override;
    void setWindowFrameOfBrowsingContext(StringImpl*, RefPtr<JSON::Object>&& origin, RefPtr<JSON::Object>&& size, Inspector::CommandCallback<void>&&) override;
    void setPageZoomFactorOfBrowsingContext(StringImpl*, double zoomFactor, Inspector::CommandCallback<void>&&) override;
    void maximizeWindowOfBrowsingContext(StringImpl*, Inspector::CommandCallback<void>&&) override;
    void hideWindowOfBrowsingContext(StringImpl*, Inspector::CommandCallback<void>&&) override;
    void navigateBrowsingContext(StringImpl*, StringImpl* url, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&&, std::optional<double>&& pageLoadTimeout, Inspector::CommandCallback<void>&&) override;
    void goBackInBrowsingContext(StringImpl*, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&&, std::optional<double>&& pageLoadTimeout, Inspector::CommandCallback<void>&&) override;
    void goForwardInBrowsingContext(StringImpl*, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&&, std::optional<double>&& pageLoadTimeout, Inspector::CommandCallback<void>&&) override;
    void traverseHistoryInBrowsingContext(const String&, int delta, Inspector::CommandCallback<void>&&);
    void reloadBrowsingContext(StringImpl*, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&&, std::optional<double>&& pageLoadTimeout, Inspector::CommandCallback<void>&&) override;
    void waitForNavigationToComplete(StringImpl*, StringImpl*, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&&, std::optional<double>&& pageLoadTimeout, Inspector::CommandCallback<void>&&) override;
    void evaluateJavaScriptFunction(StringImpl*, StringImpl*, StringImpl* function, Ref<JSON::Array>&& arguments, std::optional<bool>&& expectsImplicitCallbackArgument, std::optional<bool>&& forceUserGesture, std::optional<double>&& callbackTimeout, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;
    void locateNodesForBidi(const String&, const String&, const String& locator, std::optional<Vector<String>>&& startNodeIdentifiers, std::optional<uint64_t> maxNodeCount, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, std::optional<WebCore::FrameIdentifier> containerFrameID, Inspector::CommandCallback<String>&&);
#if ENABLE(WEBDRIVER_BIDI)
    void evaluateBidiScript(const String&, const String&, StringImpl* expression, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, BidiScriptResultOwnership, bool userActivation, std::optional<double>&& callbackTimeout, Inspector::CommandCallbackOf<String, RealmIdentifier>&&);
    void releaseBidiHandles(const String&, const String&, std::optional<RealmIdentifier> expectedRealmIdentifier, Vector<String>&&, Inspector::CommandCallback<void>&&);
    void getBidiRealmInfo(const String&, const String&, CompletionHandler<void(std::optional<RealmIdentifier>&&)>&&);
    void evaluateBidiCallFunction(const String&, const String&, std::optional<RealmIdentifier>, StringImpl* functionDeclaration, Ref<JSON::Array>&& arguments, RefPtr<JSON::Object>&& thisValue, HashSet<String>&& channelNames, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, bool userActivation, std::optional<double>&& callbackTimeout, Inspector::CommandCallbackOf<String, RealmIdentifier>&&);
#endif
    void performMouseInteraction(StringImpl*, Ref<JSON::Object>&& requestedPosition, Inspector::Protocol::Automation::MouseButton, Inspector::Protocol::Automation::MouseInteraction, Ref<JSON::Array>&& keyModifiers, Inspector::CommandCallback<Ref<Inspector::Protocol::Automation::Point>>&&) override;
    void performKeyboardInteractions(StringImpl*, Ref<JSON::Array>&& interactions, Inspector::CommandCallback<void>&&) override;
    void performInteractionSequence(StringImpl*, StringImpl*, Ref<JSON::Array>&& sources, Ref<JSON::Array>&& steps, Inspector::CommandCallback<void>&&) override;
    void cancelInteractionSequence(StringImpl*, StringImpl*, Inspector::CommandCallback<void>&&) override;
    void takeScreenshot(StringImpl*, StringImpl*, StringImpl*, std::optional<bool>&& scrollIntoViewIfNeeded, std::optional<bool>&& clipToViewport, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;
#if ENABLE(WEBDRIVER_BIDI)
    void captureBidiScreenshot(const String&, const String&, bool documentOrigin, std::optional<WebCore::FloatRect>&& clip, const String& clipElementSharedId, std::optional<double>&& maxWidth, std::optional<double>&& maxHeight, const String& mimeType, std::optional<double>&& quality, Inspector::CommandCallback<RefPtr<StringImpl>>&&);
#endif
    void resolveChildFrameHandle(StringImpl*, StringImpl*, std::optional<int>&& ordinal, StringImpl* name, StringImpl*, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;
    void resolveParentFrameHandle(StringImpl*, StringImpl*, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;
    void computeElementLayout(StringImpl*, StringImpl*, StringImpl*, std::optional<bool>&& scrollIntoViewIfNeeded, Inspector::Protocol::Automation::CoordinateSystem, Inspector::CommandCallbackOf<Ref<Inspector::Protocol::Automation::Rect>, RefPtr<Inspector::Protocol::Automation::Point>, bool>&&) override;
    void getComputedRole(StringImpl*, StringImpl*, StringImpl*, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;
    void getComputedLabel(StringImpl*, StringImpl*, StringImpl*, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;
    void getAccessibilityPropertiesForElement(StringImpl*, StringImpl*, StringImpl*, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;
    void getAccessibilityPropertiesForAccessibilityNode(StringImpl*, StringImpl*, StringImpl* accessibilityNodeID, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;
    void consumeUserActivation(StringImpl*, StringImpl*, Inspector::CommandCallback<bool>&&) override;
    void selectOptionElement(StringImpl*, StringImpl*, StringImpl*, Inspector::CommandCallback<void>&&) override;
    Inspector::CommandResult<bool> isShowingJavaScriptDialog(StringImpl*) override;
    Inspector::CommandResult<Inspector::Protocol::Automation::JavaScriptDialogType> typeOfCurrentJavaScriptDialog(StringImpl*) override;
    Inspector::CommandResult<void> dismissCurrentJavaScriptDialog(StringImpl*) override;
    Inspector::CommandResult<void> acceptCurrentJavaScriptDialog(StringImpl*) override;
    Inspector::CommandResult<RefPtr<StringImpl>> messageOfCurrentJavaScriptDialog(StringImpl*) override;
    Inspector::CommandResult<void> setUserInputForCurrentJavaScriptPrompt(StringImpl*, StringImpl* text) override;
    Inspector::CommandResult<void> setFilesToSelectForFileUpload(StringImpl*, Ref<JSON::Array>&& filenames, RefPtr<JSON::Array>&& fileContents) override;
    void setFilesForInputFileUpload(StringImpl*, StringImpl*, StringImpl*, Ref<JSON::Array>&& filenames, Inspector::CommandCallback<void>&&) override;
    void getAllCookies(StringImpl*, Inspector::CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::Cookie>>>&&) override;
    void deleteSingleCookie(StringImpl*, StringImpl* cookieName, Inspector::CommandCallback<void>&&) override;
    void addSingleCookie(StringImpl*, Ref<JSON::Object>&& cookie, Inspector::CommandCallback<void>&&) override;
    void deleteAllCookies(StringImpl*, Inspector::CommandCallback<void>&&) override;
    Inspector::CommandResult<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::SessionPermissionData>>> getSessionPermissions() override;
    Inspector::CommandResult<void> setSessionPermissions(Ref<JSON::Array>&&) override;

    Inspector::CommandResult<RefPtr<StringImpl> /* authenticatorId */> addVirtualAuthenticator(StringImpl* browsingContextHandle, Ref<JSON::Object>&& authenticator) override;
    Inspector::CommandResult<void> removeVirtualAuthenticator(StringImpl* browsingContextHandle, StringImpl* authenticatorId) override;
    Inspector::CommandResult<void> addVirtualAuthenticatorCredential(StringImpl* browsingContextHandle, StringImpl* authenticatorId, Ref<JSON::Object>&& credential) override;
    Inspector::CommandResult<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::VirtualAuthenticatorCredential>> /* credentials */> getVirtualAuthenticatorCredentials(StringImpl* browsingContextHandle, StringImpl* authenticatorId) override;
    Inspector::CommandResult<void> removeVirtualAuthenticatorCredential(StringImpl* browsingContextHandle, StringImpl* authenticatorId, StringImpl* credentialId) override;
    Inspector::CommandResult<void> removeAllVirtualAuthenticatorCredentials(StringImpl* browsingContextHandle, StringImpl* authenticatorId) override;
    Inspector::CommandResult<void> setVirtualAuthenticatorUserVerified(StringImpl* browsingContextHandle, StringImpl* authenticatorId, bool isUserVerified) override;
    Inspector::CommandResult<void> generateTestReport(StringImpl* browsingContextHandle, StringImpl* message, StringImpl* group) override;

#if ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
    void loadWebExtension(const Inspector::Protocol::Automation::WebExtensionResourceOptions, StringImpl* resource, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;
    void unloadWebExtension(StringImpl* identifier, Inspector::CommandCallback<void>&&) override;
    void getWebExtensionPages(StringImpl* identifier, Inspector::CommandCallbackOf<RefPtr<StringImpl>, Ref<JSON::ArrayOf<Inspector::Protocol::Automation::WebExtensionPage>>>&&) override;

    bool canLoadWebExtension() const;
    bool canUnloadWebExtension() const;
    void loadWebExtensionWithOptions(API::AutomationSessionWebExtensionResourceOptions, StringImpl* resource, CompletionHandler<void(const String&)>&&);
    void unloadWebExtensionWithIdentifier(StringImpl* identifier, CompletionHandler<void(bool)>&&);
#endif
    void setStorageAccessPermissionState(StringImpl*, StringImpl*, Inspector::Protocol::Automation::PermissionState, Inspector::CommandCallback<void>&&) override;
    void setStorageAccessPolicy(StringImpl*, bool blocked, Inspector::CommandCallback<void>&&) override;

#if ENABLE(WEBDRIVER_BIDI)
    Inspector::CommandResult<void> setDefaultDownloadFolder(StringImpl* path) override;
#endif
#if ENABLE(SANDBOX_EXTENSIONS)
    Inspector::CommandResult<void> consumeSandboxExtension(StringImpl* path, StringImpl* sandboxExtension) override;
#endif

#if ENABLE(WEBDRIVER_BIDI)
    Inspector::CommandResult<void> processBidiMessage(StringImpl*) override;
    Inspector::CommandResult<void> emitActiveBidiScriptRealmCreatedEvents() override;
    void sendBidiMessage(const String&);
    WebDriverBidiProcessor& bidiProcessor() const LIFETIME_BOUND { return m_bidiProcessor; }
#endif

#if ENABLE(REMOTE_INSPECTOR)
    Inspector::CommandResult<void> sendInspectorMessage(StringImpl*, StringImpl* message) override;
#endif

    void performApplicationCommand(StringImpl*, StringImpl* commandName, StringImpl* arguments, Inspector::CommandCallback<RefPtr<StringImpl>>&&) override;

#if PLATFORM(MAC)
    void inspectBrowsingContext(StringImpl*, std::optional<bool>&& enableAutoCapturing, Inspector::CommandCallback<void>&&) override;
#endif

    // Event Simulation Support.
    NODELETE bool isSimulatingUserInteraction() const;
#if ENABLE(WEBDRIVER_ACTIONS_API)
    SimulatedInputDispatcher& inputDispatcherForPage(WebPageProxy&) LIFETIME_BOUND;
    void runInteractionSequence(WebPageProxy&, std::optional<WebCore::FrameIdentifier>, Vector<SimulatedInputKeyFrame>&&, const HashMap<String, Ref<SimulatedInputSource>>& inputSources, SimulatedInputRunOptions, AutomationCompletionHandler&&);
#if ENABLE(WEBDRIVER_BIDI)
    void runBidiInteractionSequence(WebPageProxy&, std::optional<WebCore::FrameIdentifier>, Vector<SimulatedInputKeyFrame>&&, const HashMap<String, Ref<SimulatedInputSource>>& inputSources, AutomationCompletionHandler&&);
#endif
#endif
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    void forgetPressedMouseButton(MouseButton);
#endif

#if PLATFORM(MAC)
    bool wasEventSynthesizedForAutomation(NSEvent *);
    void markEventAsSynthesizedForAutomation(NSEvent *);
#endif

    void didDestroyFrame(WebCore::FrameIdentifier);

    // A process swap replaces the main frame's proxy, and the replacement is given a
    // freshly generated identifier, so references issued under the old one have to be
    // re-keyed or they read as never having existed.
    void transferKnownNodeReferences(WebCore::FrameIdentifier oldFrameID, WebCore::FrameIdentifier newFrameID);

    Vector<Ref<WebPageProxy>> pagesControlledByAutomation() const;
    RefPtr<WebPageProxy> webPageProxyForHandle(StringImpl*);
    std::optional<WebCore::FrameIdentifier> webFrameIDForHandle(StringImpl*, bool& frameNotFound);
    static bool isInFrameTreeOfItsPage(const WebFrameProxy&);
    String effectiveHandleForWebFrameProxy(const WebFrameProxy&);
#if ENABLE(WEBDRIVER_BIDI)
    HashSet<String> bidiSubscriptionScopeForFrame(const WebFrameProxy&) const;
    bool isInitialAboutBlankNavigation(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>) const;
    bool takeInitialAboutBlankNavigation(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>);
    String bidiUserContextForPage(const WebPageProxy&);
    String bidiUserContextForFrame(const WebFrameProxy&);
    bool isInitialDocumentOfOpenedPage(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>) const;
    bool isLoadingInitialDocumentOfOpenedPage(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>) const;
#endif
    String handleForWebFrameID(std::optional<WebCore::FrameIdentifier>);
    String handleForWebPageProxy(const WebPageProxy&);

    std::expected<PageAndFrameHandle, AutomationCommandError> extractBrowsingContextHandles(StringImpl*);

    // https://w3c.github.io/webdriver-bidi/#client-window
    // Each top-level browsing context is reported as its own client window, with an opaque handle minted per page,
    // like browsing context handles. Everything about the window lives in the UI process, so neither the handle nor
    // the window changes when the page's main frame moves to another web process or when frames are hosted by other
    // processes.
    // FIXME: A client window is the operating system window, which can hold several tabs. Tabs in one window
    // should share one handle; settle this before browser.setClientWindowState (webkit.org/b/288109).
    enum class ClientWindowState : uint8_t { Normal, Minimized, Maximized, Fullscreen };
    String clientWindowHandleForPage(const WebPageProxy&);
    RefPtr<WebPageProxy> webPageProxyForClientWindowHandle(const String&);
    ClientWindowState clientWindowStateForPage(WebPageProxy&);
    // Whether the operating system window hosting the page can receive keyboard input.
    bool isClientWindowActiveForPage(WebPageProxy&);

#if ENABLE(WEBDRIVER_BIDI)
    // For the 'contexts' parameter of BiDi commands, which only take top-level browsing contexts.
    std::expected<Vector<Ref<WebPageProxy>>, AutomationCommandError> pagesForTopLevelBrowsingContexts(const JSON::Array& contexts);
    bool isValidUserContext(StringImpl* userContextID) const;
    std::expected<String, AutomationCommandError> nodeHandleForSharedReference(const JSON::Object& sharedReference) const;
    void setFilesForBidi(const String& pageHandle, const String& frameHandle, const String& nodeHandle, Vector<String>&& paths, AutomationCompletionHandler&&);
#endif

private:
    void clearNetworkInterceptionForAllPages();

    Ref<Inspector::Protocol::Automation::BrowsingContext> buildBrowsingContextForPage(WebPageProxy&, WebCore::FloatRect windowFrame);
    void getNextContext(Vector<Ref<WebPageProxy>>&&, Ref<JSON::ArrayOf<Inspector::Protocol::Automation::BrowsingContext>>, Inspector::CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::BrowsingContext>>>&&);

    // A wait registered by a command that started a navigation completes for that navigation, or for one the
    // UI process learned of later, which replaced it; a load that was already in flight (e.g. the initial
    // about:blank of a new tab) cannot end it early. Once that navigation is destroyed without having reported
    // its end, any load that is not an earlier one completes the wait. A wait without a navigation completes
    // with the first navigation notification when it is for a same-document target, and otherwise with the
    // notification its load strategy specifies.
    struct PendingPageNavigationCallback {
        RefPtr<API::Navigation> navigation;
        bool isForSameDocumentNavigation { false };
        bool navigationWasDestroyed { false };
        Inspector::CommandCallback<void> callback;
    };
    enum class UnboundWaits : bool { Keep, Complete };
    void forgetFrameHandles(NOESCAPE const Function<bool(const WebFrameProxy*)>&);
    void forgetDestroyedFrames();
    Vector<Inspector::CommandCallback<void>> takePendingPageNavigationCallbacks(HashMap<WebPageProxyIdentifier, Vector<PendingPageNavigationCallback>>&, const WebPageProxy&, API::Navigation* finishedNavigation, UnboundWaits, NavigationNotification = NavigationNotification::LoadEnded);
    enum class SameDocumentNavigation : bool { No, Yes };
    void waitForNavigationToCompleteOnPage(WebPageProxy&, Inspector::Protocol::Automation::PageLoadStrategy, Seconds, Inspector::CommandCallback<void>&&, RefPtr<API::Navigation>&& = nullptr, SameDocumentNavigation = SameDocumentNavigation::No);
    void waitForHistoryTraversalToComplete(WebPageProxy&, Inspector::Protocol::Automation::PageLoadStrategy, Seconds, Inspector::CommandCallback<void>&&, RefPtr<API::Navigation>&&);
    // Traverses the session history by a delta, as history.go() does: unlike the Back and Forward buttons, it doesn't
    // skip the entries that script added without user interaction.
    void traverseHistoryByDelta(WebPageProxy&, int delta, Inspector::Protocol::Automation::PageLoadStrategy, Seconds, Inspector::CommandCallback<void>&&);
    // A traversal that keeps the main frame's entry loads documents in subframes only, which the page's navigation and
    // load state don't cover, so it waits until the page and each of its frames have finished loading.
    void waitForPageAndFramesToFinishLoading(WebPageProxy&, Inspector::Protocol::Automation::PageLoadStrategy, Seconds, Inspector::CommandCallback<void>&&);
    void schedulePageAndFramesLoadCheck();
    void respondToPendingPageAndFramesLoadCallbacksWithSuccess(WebPageProxyIdentifier);
    bool hasPendingNavigationCallbacks() const;
    // A caller that has just started a load in the frame passes LoadStarted::Yes: the frame's load state does not
    // change until the web process reports the load, so without it the wait would complete at once.
    enum class LoadStarted : bool { No, Yes };
    void waitForNavigationToCompleteOnFrame(WebFrameProxy&, Inspector::Protocol::Automation::PageLoadStrategy, Seconds, Inspector::CommandCallback<void>&&, LoadStarted = LoadStarted::No);
    void respondToPendingPageNavigationCallbacksWithTimeout(HashMap<WebPageProxyIdentifier, Vector<PendingPageNavigationCallback>>&);
    void respondToPendingFrameNavigationCallbacksWithTimeout(HashMap<WebCore::FrameIdentifier, Vector<Inspector::CommandCallback<void>>>&);
    void respondToPendingNavigationCallbacksWithSuccess(Vector<Inspector::CommandCallback<void>>&&);
    void startLoadTimer(Seconds);
    void loadTimerFired();

    void completeSwitchToPage(WebPageProxy&, Inspector::CommandCallback<void>&&);
    void exitFullscreenWindowForPage(WebPageProxy&, WTF::CompletionHandler<void()>&&);
    void restoreWindowForPage(WebPageProxy&, WTF::CompletionHandler<void()>&&);
    void maximizeWindowForPage(WebPageProxy&, WTF::CompletionHandler<void()>&&);
    void hideWindowForPage(WebPageProxy&, WTF::CompletionHandler<void()>&&);

#if ENABLE(WEBDRIVER_BIDI)
    WebPageProxy* getOpenerPage(const WebPageProxy&);
    std::pair<String, String> getClientWindowAndUserContext(const WebPageProxy&);
#endif

    // IPC::MessageReceiver (Implemented by generated code in WebAutomationSessionMessageReceiver.cpp).
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;
    void didReceiveSyncMessage(IPC::Connection&, IPC::Decoder&, UniqueRef<IPC::Encoder>&) override;

    // Called by WebAutomationSession messages.
    void addKnownNodeReference(WebCore::FrameIdentifier, const String& nodeHandle);
    void isKnownNodeReference(WebCore::FrameIdentifier, const String& nodeHandle, CompletionHandler<void(bool)>&&);
#if ENABLE(WEBDRIVER_BIDI)
    void canSendBidiScriptMessage(IPC::Connection&, const String& sessionIdentifier, WebCore::FrameIdentifier, RealmIdentifier, CompletionHandler<void(bool)>&&);
    void bidiScriptMessageSent(IPC::Connection&, const String& sessionIdentifier, WebCore::FrameIdentifier, RealmIdentifier, const String& channel, const String& serializedMessage, const String& handle, CompletionHandler<void(bool)>&&);
    void logEntryAdded(IPC::Connection&, WebCore::FrameIdentifier, RealmIdentifier, JSC::MessageSource, JSC::MessageLevel, JSC::MessageType, const String& messageText, WallTime, std::optional<String>&& serializedConsoleArguments, Vector<Inspector::InitiatorCallFrame>&& stackFrames);
    void scriptRealmCreated(IPC::Connection&, WebCore::FrameIdentifier, RealmIdentifier, IPC::Untrusted<WebCore::SecurityOriginData>&&);
    void networkRequestWillBeSent(IPC::Connection&, WebCore::FrameIdentifier, WebCore::ResourceLoaderIdentifier, WebCore::ResourceRequest&&, WebCore::ResourceResponse&& redirectResponse, std::optional<uint64_t> bodySize, WebCore::FetchOptionsDestination, String&& initiatorType, WallTime);
    void networkResponseReceived(IPC::Connection&, WebCore::ResourceLoaderIdentifier, WebCore::ResourceResponse&&, WallTime);
    void networkLoadFinished(IPC::Connection&, WebCore::ResourceLoaderIdentifier, WebCore::NetworkLoadMetrics&&, WallTime);
    void networkLoadFailed(IPC::Connection&, WebCore::ResourceLoaderIdentifier, WebCore::ResourceError&&, WallTime);
    void scriptRealmDestroyed(IPC::Connection&, WebCore::FrameIdentifier, RealmIdentifier);
    void scriptDedicatedWorkerRealmCreated(IPC::Connection&, const String& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, RealmIdentifier, RealmIdentifier ownerRealmIdentifier, IPC::Untrusted<WebCore::SecurityOriginData>&&);
    void scriptDedicatedWorkerRealmDestroyed(IPC::Connection&, const String& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, RealmIdentifier, RealmIdentifier ownerRealmIdentifier);
#endif

    // Platform-dependent implementations.
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    NODELETE void resetMouseState();
    void updateClickCount(MouseButton, const WebCore::IntPoint&, Seconds maxTime = 0.5_s, int maxDistance = 0);
    NODELETE void updateLastPosition(const WebCore::IntPoint&, int maxDistance = 0);
    void finishMouseInteractionAfterDragUpdates(WebPageProxy&);
    void platformSimulateMouseInteraction(WebPageProxy&, MouseInteraction, MouseButton, const WebCore::IntPoint& locationInViewport, OptionSet<WebEventModifier>, const String& pointerType);
    NODELETE static OptionSet<WebEventModifier> platformWebModifiersFromRaw(WebPageProxy&, unsigned modifiers);
#endif
#if ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
    // Simulates a single touch point being pressed, moved, and released.
    void platformSimulateTouchInteraction(WebPageProxy&, TouchInteraction, const WebCore::IntPoint& locationInViewport, std::optional<Seconds> duration, AutomationCompletionHandler&&);
#endif
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    // Simulates a single virtual or char key being pressed/released, such as 'a', Control, F-keys, Numpad keys, etc. as allowed by the protocol.
    void platformSimulateKeyboardInteraction(WebPageProxy&, KeyboardInteraction, Variant<VirtualKey, CharKey>&&);
    // Simulates key presses to produce the codepoints in a string. One or more code points are delivered atomically at grapheme cluster boundaries.
    void platformSimulateKeySequence(WebPageProxy&, const String&);
#endif // ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    void dispatchWheelInteraction(WebPageProxy&, const WebCore::IntPoint& locationInViewport, const WebCore::IntSize& delta, AutomationCompletionHandler&&);
    void platformSimulateWheelInteraction(WebPageProxy&, const WebCore::IntPoint& locationInViewport, const WebCore::IntSize& delta);
#endif // ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)

    // Get base64-encoded PNG data from a bitmap.
    static std::optional<String> platformGetBase64EncodedPNGData(WebCore::ShareableBitmap::Handle&&);
    static std::optional<String> platformGetBase64EncodedPNGData(const ViewSnapshot&);
#if PLATFORM(COCOA)
    static std::optional<String> platformGetBase64EncodedPNGData(CGImageRef);
#endif
#if PLATFORM(MAC)
    // Calls the completion handler once the window server has drawn the view's latest layer changes.
    static void platformCallAfterWindowServerDrawsView(WebPageProxy&, Function<void()>&&);
#endif

    // Read from the operating system window hosting the page. Returns std::nullopt when the platform cannot
    // find that window.
    struct PlatformClientWindowState {
        ClientWindowState state;
        bool isActive;
    };
    std::optional<PlatformClientWindowState> platformClientWindowStateForPage(WebPageProxy&);

    // Save base64-encoded file contents to a local file path and return the path.
    // This reuses the basename of the remote file path so that the filename exposed to DOM API remains the same.
    std::optional<String> platformGenerateLocalFilePathForRemoteFile(const String& remoteFilePath, const String& base64EncodedFileContents);

#if PLATFORM(COCOA)
    // The type parameter of the NSArray argument is platform-dependent.
    void sendSynthesizedEventsToPage(WebPageProxy&, NSArray *eventsToSend);

    NODELETE std::optional<unichar> charCodeForVirtualKey(Inspector::Protocol::Automation::VirtualKey) const;
    NODELETE std::optional<unichar> charCodeIgnoringModifiersForVirtualKey(Inspector::Protocol::Automation::VirtualKey) const;

#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    // Where the WebDriver key table states a DOM identity for the key, attaches it to each of the
    // synthesized events (see AutomationKeyIdentity.h). The type parameter of the NSArray argument
    // is platform-dependent.
    static void setKeyIdentityForVirtualKeyIfNeeded(NSArray *events, const Variant<VirtualKey, CharKey>&);
#endif // ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
#endif

    WeakPtr<WebProcessPool> m_processPool;

    std::unique_ptr<API::AutomationSessionClient> m_client;
    String m_sessionIdentifier { "Untitled Session"_s };
    const bool m_siteIsolationEnabled;
    const Ref<Inspector::FrontendRouter> m_frontendRouter;
    const Ref<Inspector::BackendDispatcher> m_backendDispatcher;
    const Ref<Inspector::AutomationBackendDispatcher> m_domainDispatcher;
    const UniqueRef<Inspector::AutomationFrontendDispatcher> m_domainNotifier;

#if ENABLE(WEBDRIVER_BIDI)
    const UniqueRef<WebDriverBidiProcessor> m_bidiProcessor;

    // Whether WebProcesses report console messages, which they do while a subscription includes log.entryAdded.
    // FIXME: <https://webkit.org/b/282980> The spec buffers log entries until a session subscribes, so that needs them
    // reported while any BiDi session is active.
    bool m_logEntriesEnabled { false };
    // Whether WebProcesses report the loads of pages controlled by automation, which they do while a subscription
    // includes a network event.
    bool m_networkEventsEnabled { false };

    // A browsingContext.navigate or reload in flight: the id to report, filled in from the API::Navigation for a main frame or
    // from WebCore's first navigationStarted/fragmentNavigated report for a child frame, and whether WebCore reported
    // the navigation failed before the classic wait completed it. A main frame's command is matched by page, since a
    // cross-site navigation can replace the main frame with one that has another identifier.
    struct BidiPendingNavigation : public RefCounted<BidiPendingNavigation> {
    public:
        static Ref<BidiPendingNavigation> create(std::optional<WebPageProxyIdentifier> pageID, WebCore::FrameIdentifier frameID)
        {
            return adoptRef(*new BidiPendingNavigation(pageID, frameID));
        }

        bool matches(const WebFrameProxy&) const;

        std::optional<WebPageProxyIdentifier> pageID;
        WebCore::FrameIdentifier frameID;
        std::optional<WebCore::NavigationIdentifier> navigationID;
        bool failed { false };
        // A main frame command whose URL differs from the current one only by its fragment, which WebCore reports
        // with the current document's navigation id rather than this command's.
        bool isFragmentNavigation { false };
        // Set while the command waits for its navigation to commit, which is what wait "none" means.
        Inspector::CommandCallback<void> commitCallback;

    private:
        BidiPendingNavigation(std::optional<WebPageProxyIdentifier> pageID, WebCore::FrameIdentifier frameID)
            : pageID(pageID)
            , frameID(frameID)
        { }
    };
    // What downloadWillBegin reported for a download that has not ended yet, so that downloadEnd can repeat it after the
    // download's page or navigation is gone.
    struct BidiDownload {
        String download;
        String context;
        HashSet<String> subscriptionScope;
        String navigation;
        String url;
        String userContext;
    };
    HashMap<DownloadID, BidiDownload> m_bidiDownloads;
    std::optional<BidiDownload> bidiDownloadForProxy(DownloadProxy&, const URL&);

    Vector<Ref<BidiPendingNavigation>> m_bidiPendingNavigations;
    HashMap<WebPageProxyIdentifier, WebCore::NavigationIdentifier> m_initialAboutBlankNavigationPerPage;
    HashSet<WebPageProxyIdentifier> m_pagesLoadingInitialDocument;
    // Loads that a command of this session started, from the call that starts each one until its navigation starts
    // or is destroyed. A navigation to a fragment does neither, so its id stays here for as long as the session does.
    HashSet<WebCore::NavigationIdentifier> m_navigationsStartedBySession;
    void recordNavigationIDForPendingBidiNavigation(const WebFrameProxy&, std::optional<WebCore::NavigationIdentifier>);

    // The id of the navigation that created each frame's document, which is empty when the commit did not have one.
    // A frame without an entry has its initial empty document, which no navigation created. It is given an id
    // the first time one of its events needs one, so that domContentLoaded and load report the same id.
    HashMap<WebCore::FrameIdentifier, Markable<WebCore::NavigationIdentifier>> m_documentNavigationPerFrame;
    std::optional<WebCore::NavigationIdentifier> navigationIDForDocumentInFrame(const WebFrameProxy&);

    // https://w3c.github.io/webdriver-bidi/#await-a-navigation with wait condition "committed": the command completes
    // when its navigation commits, navigates to a fragment, fails, or is aborted, or when the page load timeout fires.
    void waitForBidiNavigationToCommit(BidiPendingNavigation&, Seconds timeout, Inspector::CommandCallback<void>&&);
    void completeBidiCommitWaits(NOESCAPE const Function<bool(const BidiPendingNavigation&)>&, const Inspector::CommandResult<void>&);
    bool reportSameDocumentNavigationForFrame(const WebFrameProxy&, SameDocumentNavigationType, std::optional<WebCore::NavigationIdentifier>, const URL& previousURL, WebCore::IsNavigationToCurrentFragment);
    bool hasBidiCommitWaits() const;

    // Shared by navigate and reload once the load has been started: records the command's pending navigation and
    // completes `callback` with `requestedURL` and the navigation id when the classic wait for the frame finishes.
    void awaitNavigationForBidi(WebPageProxy&, WebFrameProxy&, Ref<BidiPendingNavigation>&&, RefPtr<API::Navigation>&& awaitedNavigation, SameDocumentNavigation, const String& requestedURL, Inspector::Protocol::Automation::PageLoadStrategy, Seconds pageLoadTimeout, Inspector::CommandCallbackOf<RefPtr<StringImpl>, RefPtr<StringImpl>>&&);
    RefPtr<WebFrameProxy> frameForBidiHandles(const String&, const String&);

    String m_defaultDownloadFolder;
#endif
#if ENABLE(SANDBOX_EXTENSIONS)
    // Consumed for the rest of the session, by folder.
    HashMap<String, Ref<SandboxExtension>> m_sandboxExtensions;
#endif

    HashMap<WebPageProxyIdentifier, String> m_webPageHandleMap;
    HashMap<RefPtr<StringImpl>, WebPageProxyIdentifier> m_handleWebPageMap;
#if ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
    HashSet<WebPageProxyIdentifier> m_webExtensionPageIdentifiers;
#endif
    HashMap<WebPageProxyIdentifier, String> m_webPageClientWindowHandleMap;
    // The pages reported in browsingContext.contextCreated, with the context of each one's original opener, or a null String.
    HashMap<WebPageProxyIdentifier, String> m_originalOpenerHandlesOfReportedPages;
    HashMap<String, WebPageProxyIdentifier> m_clientWindowHandleWebPageMap;

    HashMap<WebCore::FrameIdentifier, String> m_webFrameHandleMap;
    HashMap<RefPtr<StringImpl>, WebCore::FrameIdentifier> m_handleWebFrameMap;

    // The authoritative record of every node reference this session has issued, per
    // navigable. It lives here rather than in the web process because a
    // browsing-context-group swap replaces the web process, and a reference minted
    // before the swap must still be reported stale after it.
    //
    // Insertion-ordered so the oldest entries can be dropped once a frame passes
    // maxKnownNodeReferencesPerFrame. Evicting one costs accuracy, not safety: that
    // reference reports "no such element" again instead of "stale element reference".
    HashMap<WebCore::FrameIdentifier, ListHashSet<String>> m_knownNodeReferences;

    HashMap<WebPageProxyIdentifier, Vector<Inspector::CommandCallback<void>>> m_pendingCloseBrowsingContextCallbacksPerPage;
    HashMap<WebPageProxyIdentifier, Vector<PendingPageNavigationCallback>> m_pendingNormalNavigationInBrowsingContextCallbacksPerPage;
    HashMap<WebPageProxyIdentifier, Vector<PendingPageNavigationCallback>> m_pendingEagerNavigationInBrowsingContextCallbacksPerPage;
    HashMap<WebCore::FrameIdentifier, Vector<Inspector::CommandCallback<void>>> m_pendingNormalNavigationInBrowsingContextCallbacksPerFrame;
    HashMap<WebCore::FrameIdentifier, Vector<Inspector::CommandCallback<void>>> m_pendingEagerNavigationInBrowsingContextCallbacksPerFrame;
    HashMap<WebPageProxyIdentifier, Vector<PendingPageNavigationCallback>> m_pendingPageAndFramesLoadCallbacksPerPage;
    bool m_pageAndFramesLoadCheckIsScheduled { false };
    HashMap<WebPageProxyIdentifier, Inspector::CommandCallback<void>> m_pendingInspectorCallbacksPerPage;
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    HashMap<WebPageProxyIdentifier, Inspector::CommandCallback<void>> m_pendingKeyboardEventsFlushedCallbacksPerPage;
#endif
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    HashMap<WebPageProxyIdentifier, Inspector::CommandCallback<void>> m_pendingMouseEventsFlushedCallbacksPerPage;
#endif
#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    HashMap<WebPageProxyIdentifier, Inspector::CommandCallback<void>> m_pendingWheelEventsFlushedCallbacksPerPage;
#endif

    uint64_t m_nextEvaluateJavaScriptCallbackID { 1 };
    HashMap<uint64_t, Inspector::CommandCallback<RefPtr<StringImpl>>> m_evaluateJavaScriptFunctionCallbacks;
#if ENABLE(WEBDRIVER_BIDI)
    HashMap<uint64_t, Inspector::CommandCallbackOf<String, RealmIdentifier>> m_bidiScriptResultCallbacks;
    HashMap<String, HashSet<String>> m_bidiChannelNamesByContext;
#endif

    enum class WindowTransitionedToState {
        Fullscreen,
        Unfullscreen,
    };
    Function<void(WindowTransitionedToState)> m_windowStateTransitionCallback { };
    bool m_keyWindowStayedOccluded { false };

    RunLoop::Timer m_loadTimer;
    Vector<String> m_filesToSelectForFileUpload;

    bool m_permissionForGetUserMedia { true };

#if ENABLE(WEBDRIVER_ACTIONS_API)
    // SimulatedInputDispatcher APIs take a set of input sources. We also intern these
    // so that previous input source state is used as initial state for later commands.
    HashMap<String, Ref<SimulatedInputSource>> m_inputSources;
    HashMap<WebPageProxyIdentifier, Ref<SimulatedInputDispatcher>> m_inputDispatchersByPage;
#endif
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS) || ENABLE(WEBDRIVER_MOUSE_INTERACTIONS) || ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    // Keep track of currently active modifiers across multiple keystrokes.
    // Most platforms do not track current modifiers from synthesized events.
    unsigned m_currentModifiers { 0 };
#endif
#if ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
    bool m_simulatingTouchInteraction { false };
#endif
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    MonotonicTime m_lastClickTime;
    HashMap<MouseButton, bool, WTF::IntHash<MouseButton>> m_mouseButtonsCurrentlyDown;
    std::optional<WebCore::IntPoint> m_lastPosition;
    std::optional<WebCore::IntPoint> m_lastClickPosition;
    unsigned m_clickCount { 1 };
#endif

#if ENABLE(REMOTE_INSPECTOR)
    Inspector::FrontendChannel* m_remoteChannel { nullptr };
    const Ref<Debuggable> m_debuggable;
#endif

    // Web Inspector backend passthrough: clients with the
    // shouldEnableInspectorTesting capability can issue
    // Automation.sendInspectorMessage to forward an Inspector backend
    // command into a page's WebPageInspectorController; the controller's
    // responses and events come back as Automation.receiveInspectorMessage.
    // Each connected page owns its own InspectorPassthroughChannel so the
    // outgoing event can name its source browsing context.
#if ENABLE(REMOTE_INSPECTOR)
    void sendInspectorMessageToClient(StringImpl* browsingContextHandle, StringImpl* message);
    void disconnectInspectorPassthroughChannel(WebPageProxyIdentifier);
    void disconnectAllInspectorPassthroughChannels();

    HashMap<WebPageProxyIdentifier, std::unique_ptr<InspectorPassthroughChannel>> m_inspectorPassthroughChannels;
#endif

};

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::WebAutomationSession)
static bool isType(const API::Object& object) { return object.type() == API::Object::Type::AutomationSession; }
SPECIALIZE_TYPE_TRAITS_END()
