/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
 * Portions Copyright (c) 2011 Motorola Mobility, Inc. All rights reserved.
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
#include "WebInspectorUIProxy.h"

#include "APIInspectorClient.h"
#include "APINavigation.h"
#include "APIPageConfiguration.h"
#include "APIProcessPoolConfiguration.h"
#include "APIUIClient.h"
#include "InspectorBrowserAgent.h"
#include "MessageSenderInlines.h"
#include "PageClient.h"
#include "WebAutomationSession.h"
#include "WebFrameProxy.h"
#include "WebInspectorBackendMessages.h"
#include "WebInspectorBackendProxyMessages.h"
#include "WebInspectorInterruptDispatcherMessages.h"
#include "WebInspectorUIExtensionControllerProxy.h"
#include "WebInspectorUIMessages.h"
#include "WebInspectorUIProxyMessages.h"
#include "WebPageGroup.h"
#include "WebPageInspectorController.h"
#include "WebPageProxy.h"
#include "WebPreferences.h"
#include "WebProcessPool.h"
#include "WebProcessProxy.h"
#include <WebCore/CertificateInfo.h>
#include <WebCore/MockRealtimeMediaSourceCenter.h>
#include <WebCore/NotImplemented.h>
#include <wtf/SetForScope.h>
#include <wtf/URLEscapeSequences.h>

#if ENABLE(INSPECTOR_EXTENSIONS)
#include "WebExtensionController.h"
#endif

#if PLATFORM(GTK)
#include "WebInspectorUIProxyClient.h"
#endif

namespace WebKit {
using namespace WebCore;

const unsigned WebInspectorUIProxy::minimumWindowWidth = 500;
const unsigned WebInspectorUIProxy::minimumWindowHeight = 400;

const unsigned WebInspectorUIProxy::initialWindowWidth = 1000;
const unsigned WebInspectorUIProxy::initialWindowHeight = 650;

WebInspectorUIProxy::WebInspectorUIProxy(WebPageProxy& inspectedPage)
    : m_backend(adoptRef(*new WebInspectorBackendProxy(*this)))
    , m_inspectedPage(inspectedPage)
    , m_inspectorClient(makeUnique<API::InspectorClient>())
    , m_inspectedPageIdentifier(inspectedPage.identifier())
#if PLATFORM(MAC)
    , m_closeFrontendAfterInactivityTimer(RunLoop::mainSingleton(), "WebInspectorUIProxy::CloseFrontendAfterInactivityTimer"_s, this, &WebInspectorUIProxy::closeFrontendAfterInactivityTimerFired)
#endif
{
    protect(inspectedPage.legacyMainFrameProcess())->addMessageReceiver(Messages::WebInspectorBackendProxy::messageReceiverName(), m_inspectedPage->webPageIDInMainFrameProcess(), m_backend.get());
}

WebInspectorUIProxy::~WebInspectorUIProxy() = default;

void WebInspectorUIProxy::setInspectorClient(std::unique_ptr<API::InspectorClient>&& inspectorClient)
{
    m_inspectorClient = WTF::move(inspectorClient);
    updateSiteIsolationDisablingAvailable();
}

unsigned WebInspectorUIProxy::inspectionLevel() const
{
    return inspectorLevelForPage(inspectedPage());
}

WebPreferences& WebInspectorUIProxy::inspectorPagePreferences() const
{
    ASSERT(m_inspectorPage);
    return inspectorPage()->pageGroup().preferences();
}

void WebInspectorUIProxy::invalidate()
{
    closeFrontendPageAndWindow();
    platformInvalidate();

    reset();
}

void WebInspectorUIProxy::sendMessageToFrontend(const String& message)
{
    RefPtr inspectorPage = m_inspectorPage.get();
    if (!inspectorPage)
        return;

    protect(inspectorPage->legacyMainFrameProcess())->send(Messages::WebInspectorUI::SendMessageToFrontend(message), m_inspectorPage->webPageIDInMainFrameProcess());
}

// Public APIs
bool WebInspectorUIProxy::isFront()
{
    if (!m_inspectedPage)
        return false;

    return platformIsFront();
}

void WebInspectorUIProxy::connect()
{
    RefPtr inspectedPage = m_inspectedPage.get();
    if (!inspectedPage)
        return;

    if (!protect(inspectedPage->preferences())->developerExtrasEnabled())
        return;

    if (m_showMessageSent)
        return;

    m_showMessageSent = true;
    m_ignoreFirstBringToFront = true;

    createFrontendPage();

    Ref legacyMainFrameProcess = inspectedPage->legacyMainFrameProcess();
    legacyMainFrameProcess->send(Messages::WebInspectorInterruptDispatcher::NotifyNeedDebuggerBreak(), 0);
    legacyMainFrameProcess->sendWithAsyncReply(
        Messages::WebInspectorBackend::Show(),
        [this, protectedThis = Ref { *this }] (bool success) {
            if (success)
                openLocalInspectorFrontend();
        },
        m_inspectedPage->webPageIDInMainFrameProcess());
}

void WebInspectorUIProxy::show()
{
    if (!m_inspectedPage)
        return;

    if (isConnected()) {
        bringToFront();
        return;
    }

    connect();

    // Don't ignore the first bringToFront so it opens the Inspector.
    m_ignoreFirstBringToFront = false;
}

void WebInspectorUIProxy::hide()
{
    if (!m_inspectedPage)
        return;

    m_isVisible = false;

    platformHide();
}

void WebInspectorUIProxy::close()
{
    RefPtr inspectedPage = m_inspectedPage.get();
    if (!inspectedPage)
        return;

    protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::Close(), m_inspectedPage->webPageIDInMainFrameProcess());

    closeFrontendPageAndWindow();
}

void WebInspectorUIProxy::closeForCrash()
{
    close();

    platformDidCloseForCrash();
}

void WebInspectorUIProxy::reopen()
{
    if (!m_inspectedPage)
        return;

    bool wasSelfTesting = m_selfTesting;
    close();
    m_selfTesting = wasSelfTesting;
    show();
}

void WebInspectorUIProxy::resetState()
{
    ASSERT(m_inspectedPage);
    ASSERT(m_inspectorPage);
    if (!m_inspectedPage || !m_inspectorPage)
        return;

    Ref preferences = inspectorPagePreferences();
    preferences->deleteInspectorAttachedHeight();
    preferences->deleteInspectorAttachedWidth();
    preferences->deleteInspectorAttachmentSide();
    preferences->deleteInspectorStartsAttached();
    preferences->deleteInspectorWindowFrame();

    platformResetState();
}

void WebInspectorUIProxy::reset()
{
    if (RefPtr inspectedPage = m_inspectedPage.get()) {
        protect(inspectedPage->legacyMainFrameProcess())->removeMessageReceiver(Messages::WebInspectorBackendProxy::messageReceiverName(), inspectedPage->webPageIDInMainFrameProcess());
        m_inspectedPage = nullptr;
    }
}

void WebInspectorUIProxy::updateForNewPageProcess(WebPageProxy& inspectedPage)
{
    ASSERT(!m_inspectedPage);

    m_inspectedPage = inspectedPage;
    m_inspectedPageIdentifier = inspectedPage.identifier();

    protect(inspectedPage.legacyMainFrameProcess())->addMessageReceiver(Messages::WebInspectorBackendProxy::messageReceiverName(), m_inspectedPage->webPageIDInMainFrameProcess(), m_backend.get());

    if (RefPtr inspectorPage = m_inspectorPage.get())
        protect(inspectorPage->legacyMainFrameProcess())->send(Messages::WebInspectorUI::UpdateConnection(), m_inspectorPage->webPageIDInMainFrameProcess());
}

void WebInspectorUIProxy::setFrontendConnection(IPC::Connection::Handle&& connectionIdentifier)
{
    RefPtr inspectedPage = m_inspectedPage.get();
    if (!m_inspectedPage)
        return;

    protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::SetFrontendConnection(WTF::move(connectionIdentifier)), inspectedPage->webPageIDInMainFrameProcess());
}

void WebInspectorUIProxy::showConsole()
{
    RefPtr inspectedPage = m_inspectedPage.get();
    if (!inspectedPage)
        return;

    show();

    protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::ShowConsole(), inspectedPage->webPageIDInMainFrameProcess());
}

void WebInspectorUIProxy::showResources()
{
    RefPtr inspectedPage = m_inspectedPage.get();
    if (!inspectedPage)
        return;

    show();

    protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::ShowResources(), inspectedPage->webPageIDInMainFrameProcess());
}

void WebInspectorUIProxy::showMainResourceForFrame(WebCore::FrameIdentifier frameID)
{
    RefPtr inspectedPage = m_inspectedPage.get();
    if (!inspectedPage)
        return;

    show();

    // FIXME: move ShowMainResourceForFrame from WebInspectorBackend message interface to WebInspectorUI message interface.
    // This currently round-trips to the inspected page in order to convert frameID to a string identifier for the frontend.
    inspectedPage->sendToProcessContainingFrame(frameID, Messages::WebInspectorBackend::ShowMainResourceForFrame(frameID));
}

void WebInspectorUIProxy::attachBottom()
{
    attach(AttachmentSide::Bottom);
}

void WebInspectorUIProxy::attachRight()
{
    attach(AttachmentSide::Right);
}

void WebInspectorUIProxy::attachLeft()
{
    attach(AttachmentSide::Left);
}

void WebInspectorUIProxy::attach(AttachmentSide side)
{
    ASSERT(m_inspectorPage);
    if (!m_inspectedPage || !m_inspectorPage || (!m_isAttached && !platformCanAttach(m_canAttach)))
        return;

    m_isAttached = true;
    m_attachmentSide = side;

    Ref preferences = inspectorPagePreferences();
    preferences->setInspectorAttachmentSide(static_cast<uint32_t>(side));

    if (m_isVisible)
        preferences->setInspectorStartsAttached(true);

    protect(protect(inspectedPage())->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::SetAttached(true), m_inspectedPage->webPageIDInMainFrameProcess());

    switch (m_attachmentSide) {
    case AttachmentSide::Bottom:
        protect(protect(inspectorPage())->legacyMainFrameProcess())->send(Messages::WebInspectorUI::AttachedBottom(), m_inspectorPage->webPageIDInMainFrameProcess());
        break;

    case AttachmentSide::Right:
        protect(protect(inspectorPage())->legacyMainFrameProcess())->send(Messages::WebInspectorUI::AttachedRight(), m_inspectorPage->webPageIDInMainFrameProcess());
        break;

    case AttachmentSide::Left:
        protect(protect(inspectorPage())->legacyMainFrameProcess())->send(Messages::WebInspectorUI::AttachedLeft(), m_inspectorPage->webPageIDInMainFrameProcess());
        break;
    }

    platformAttach();

    dispatchDidChangeLocalInspectorAttachment();
}

void WebInspectorUIProxy::detach()
{
    if (!m_inspectedPage || !m_inspectorPage || (!m_isAttached && m_isVisible))
        return;

    m_isAttached = false;

    if (m_isVisible)
        protect(inspectorPagePreferences())->setInspectorStartsAttached(false);

    protect(protect(inspectedPage())->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::SetAttached(false), m_inspectedPage->webPageIDInMainFrameProcess());
    protect(protect(inspectorPage())->legacyMainFrameProcess())->send(Messages::WebInspectorUI::Detached(), m_inspectorPage->webPageIDInMainFrameProcess());

    platformDetach();

    dispatchDidChangeLocalInspectorAttachment();
}

void WebInspectorUIProxy::setAttachedWindowHeight(unsigned height)
{
    ASSERT(m_inspectorPage);
    if (!m_inspectorPage)
        return;

    protect(inspectorPagePreferences())->setInspectorAttachedHeight(height);
    platformSetAttachedWindowHeight(height);
}

void WebInspectorUIProxy::setAttachedWindowWidth(unsigned width)
{
    ASSERT(m_inspectorPage);
    if (!m_inspectorPage)
        return;

    protect(inspectorPagePreferences())->setInspectorAttachedWidth(width);
    platformSetAttachedWindowWidth(width);
}

void WebInspectorUIProxy::setSheetRect(const FloatRect& rect)
{
    platformSetSheetRect(rect);
}

void WebInspectorUIProxy::startWindowDrag()
{
    platformStartWindowDrag();
}

void WebInspectorUIProxy::togglePageProfiling()
{
    if (!m_inspectedPage)
        return;

    show();

    RefPtr inspectedPage = m_inspectedPage.get();
    if (m_isProfilingPage)
        protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::StopPageProfiling(), inspectedPage->webPageIDInMainFrameProcess());
    else
        protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::StartPageProfiling(), inspectedPage->webPageIDInMainFrameProcess());
}

void WebInspectorUIProxy::toggleElementSelection()
{
    if (!m_inspectedPage)
        return;

    RefPtr inspectedPage = m_inspectedPage.get();
    if (m_elementSelectionActive) {
        m_ignoreElementSelectionChange = true;
        protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::StopElementSelection(), inspectedPage->webPageIDInMainFrameProcess());
    } else {
        connect();
        protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::StartElementSelection(), inspectedPage->webPageIDInMainFrameProcess());
    }
}

bool WebInspectorUIProxy::isMainOrTestInspectorPage(const URL& url)
{
    // Use URL so we can compare the paths and protocols.
    URL mainPageURL { WebInspectorUIProxy::inspectorPageURL().releaseImpl() };
    if (url.protocol() == mainPageURL.protocol() && equal(decodeURLEscapeSequences(url.path()), decodeURLEscapeSequences(mainPageURL.path())))
        return true;

    // We might not have a Test URL in Production builds.
    String testPageURLString = WebInspectorUIProxy::inspectorTestPageURL();
    if (testPageURLString.isNull())
        return false;

    URL testPageURL { testPageURLString.impl() };
    return url.protocol() == testPageURL.protocol() && equal(decodeURLEscapeSequences(url.path()), decodeURLEscapeSequences(testPageURL.path()));
}

void WebInspectorUIProxy::createFrontendPage()
{
    if (m_inspectorPage)
        return;

    RefPtr inspectorPage = platformCreateFrontendPage();
    m_inspectorPage = inspectorPage.get();
    ASSERT(inspectorPage);
    if (!inspectorPage)
        return;

    trackInspectorPage(*inspectorPage, protect(inspectedPage()).get());

    // Make sure the inspected page has a running WebProcess so we can inspect it.
    protect(inspectedPage())->launchInitialProcessIfNecessary();

    protect(inspectorPage->legacyMainFrameProcess())->addMessageReceiver(Messages::WebInspectorUIProxy::messageReceiverName(), m_inspectedPageIdentifier, *this);

#if ENABLE(INSPECTOR_EXTENSIONS)
    m_extensionController = WebInspectorUIExtensionControllerProxy::create(*inspectorPage);
#endif
}

void WebInspectorUIProxy::requestOpenLocalInspectorFrontend()
{
    // Prevent a compromised malicious web page from opening Web Inspector at will.
    if (!isMarkedUnderTest() && inspectionLevel() < 2)
        return;

    openLocalInspectorFrontend();
}

void WebInspectorUIProxy::openLocalInspectorFrontend()
{
    RefPtr inspectedPage = m_inspectedPage.get();
    if (!inspectedPage)
        return;

    if (!protect(inspectedPage->preferences())->developerExtrasEnabled())
        return;

    if (inspectedPage->inspectorController().hasLocalFrontend()) {
        show();
        return;
    }

    createFrontendPage();

    RefPtr inspectorPage = m_inspectorPage.get();
    ASSERT(inspectorPage);
    if (!inspectorPage)
        return;

    protect(inspectorPage->legacyMainFrameProcess())->send(Messages::WebInspectorUI::EstablishConnection(m_inspectedPageIdentifier, infoForLocalDebuggable(), isUnderTest(), inspectionLevel()), m_inspectorPage->webPageIDInMainFrameProcess());

    ASSERT(!m_isActiveFrontend);
    m_isActiveFrontend = true;
    inspectedPage->inspectorController().connectFrontend(*this);

    if (frontendMode() != InspectorFrontendMode::UnderTest) {
        // FIXME <https://webkit.org/b/283435>: Remove the webProcessCanAttach argument from platformCanAttach.
        // The value canAttach in the web process is no longer used or respected.
        const bool webProcessCanAttach = false;
        m_canAttach = platformCanAttach(webProcessCanAttach);
        m_isAttached = shouldOpenAttached();
        m_attachmentSide = static_cast<AttachmentSide>(protect(inspectorPagePreferences())->inspectorAttachmentSide());

        protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebInspectorBackend::SetAttached(m_isAttached), inspectedPage->webPageIDInMainFrameProcess());

        Ref inspectorPageProcess = inspectorPage->legacyMainFrameProcess();
        if (m_isAttached) {
            switch (m_attachmentSide) {
            case AttachmentSide::Bottom:
                inspectorPageProcess->send(Messages::WebInspectorUI::AttachedBottom(), inspectorPage->webPageIDInMainFrameProcess());
                break;

            case AttachmentSide::Right:
                inspectorPageProcess->send(Messages::WebInspectorUI::AttachedRight(), inspectorPage->webPageIDInMainFrameProcess());
                break;

            case AttachmentSide::Left:
                inspectorPageProcess->send(Messages::WebInspectorUI::AttachedLeft(), inspectorPage->webPageIDInMainFrameProcess());
                break;
            }
        } else
            inspectorPageProcess->send(Messages::WebInspectorUI::Detached(), inspectorPage->webPageIDInMainFrameProcess());

        inspectorPageProcess->send(Messages::WebInspectorUI::SetDockingUnavailable(!m_canAttach), inspectorPage->webPageIDInMainFrameProcess());

        dispatchDidChangeLocalInspectorAttachment();
    }

    // Notify clients when a local inspector attaches so that it may install delegates prior to the _WKInspector loading its frontend.

#if ENABLE(INSPECTOR_EXTENSIONS)
    if (RefPtr webExtensionController = inspectedPage->webExtensionController())
        webExtensionController->inspectorWillOpen(*this, *inspectedPage);
#endif

    inspectedPage->uiClient().didAttachLocalInspector(*inspectedPage, *this);

    // Bail out if the client closed the inspector from the delegate method.

    if (!inspectorPage)
        return;

    inspectorPage->loadRequest(URL { (frontendMode() == InspectorFrontendMode::UnderTest ? WebInspectorUIProxy::inspectorTestPageURL() : WebInspectorUIProxy::inspectorPageURL()).releaseImpl() });
}

void WebInspectorUIProxy::open()
{
    if (frontendMode() == InspectorFrontendMode::UnderTest)
        return;

    if (!m_inspectorPage)
        return;

    SetForScope isOpening(m_isOpening, true);

    m_isVisible = true;
    protect(protect(inspectorPage())->legacyMainFrameProcess())->send(Messages::WebInspectorUI::SetIsVisible(m_isVisible), m_inspectorPage->webPageIDInMainFrameProcess());

    if (m_isAttached && platformCanAttach(m_canAttach))
        platformAttach();
    else {
        m_isAttached = false;
        platformCreateFrontendWindow();
    }

    platformBringToFront();

    dispatchDidChangeLocalInspectorAttachment();
}

void WebInspectorUIProxy::didClose()
{
    // When close() is followed right away by show(), as in reopen(), the backend reports the earlier close
    // after the new frontend page was made but before it connects. That report is about the previous
    // frontend, so it must not close the new one.
    if (m_showMessageSent && !m_isActiveFrontend)
        return;

    closeFrontendPageAndWindow();
}

void WebInspectorUIProxy::closeFrontendPageAndWindow()
{
    if (!m_inspectorPage)
        return;

    // Guard against calls to close() made by the client while already closing.
    if (m_closing)
        return;
    
    SetForScope reentrancyProtector(m_closing, true);
    
    // Notify clients when a local inspector closes so it can clear _WKInspectorDelegate and perform other cleanup.
    if (RefPtr inspectedPage = m_inspectedPage.get()) {
#if ENABLE(INSPECTOR_EXTENSIONS)
        if (RefPtr webExtensionController = inspectedPage->webExtensionController())
            webExtensionController->inspectorWillClose(*this, *inspectedPage);
#endif

        inspectedPage->uiClient().willCloseLocalInspector(*inspectedPage, *this);

        // A request to inspect the page that waits for this frontend to load is answered now, since it never will.
        if (RefPtr automationSession = inspectedPage->configuration().processPool().automationSession())
            automationSession->inspectorFrontendClosed(*inspectedPage);
    }

    m_isVisible = false;
    m_isProfilingPage = false;
    m_showMessageSent = false;
    m_ignoreFirstBringToFront = false;
    m_selfTesting = false;
    m_isFrontendLoaded = false;

    RefPtr inspectorPage = m_inspectorPage.get();
    untrackInspectorPage(*inspectorPage);

    Ref inspectorPageProcess = inspectorPage->legacyMainFrameProcess();
    inspectorPageProcess->send(Messages::WebInspectorUI::SetIsVisible(m_isVisible), inspectorPage->webPageIDInMainFrameProcess());
    // The page is reused for the next session while this document is still alive, so disconnect it from the backend now.
    inspectorPageProcess->send(Messages::WebInspectorUI::DisconnectFrontend(), inspectorPage->webPageIDInMainFrameProcess());
    inspectorPageProcess->removeMessageReceiver(Messages::WebInspectorUIProxy::messageReceiverName(), m_inspectedPageIdentifier);

    if (RefPtr inspectedPage = m_inspectedPage.get(); inspectedPage && m_isActiveFrontend)
        inspectedPage->inspectorController().disconnectFrontend(*this);

    m_isActiveFrontend = false;

    if (m_isAttached)
        platformDetach();

#if ENABLE(INSPECTOR_EXTENSIONS)
    // This extension controller may be kept alive by the IPC dispatcher beyond the point
    // when m_inspectorPage is cleared below. Notify the controller so it can clean up before then.
    protect(extensionController())->inspectorFrontendWillClose();
    m_extensionController = nullptr;
#endif
    
    // Null out m_inspectorPage after platformDetach(), so the views can be cleaned up correctly.
    m_inspectorPage = nullptr;

    m_isAttached = false;
    m_canAttach = false;

    platformCloseFrontendPageAndWindow();

    dispatchDidChangeLocalInspectorAttachment();
}

void WebInspectorUIProxy::sendMessageToBackend(const String& message)
{
    RefPtr inspectedPage = m_inspectedPage.get();
    if (!inspectedPage)
        return;

    inspectedPage->inspectorController().dispatchMessageFromFrontend(message);
}

void WebInspectorUIProxy::frontendLoaded()
{
    m_isFrontendLoaded = true;

    RefPtr inspectedPage = m_inspectedPage.get();
    if (!inspectedPage)
        return;

    if (RefPtr automationSession = inspectedPage->configuration().processPool().automationSession())
        automationSession->inspectorFrontendLoaded(*inspectedPage);

#if ENABLE(INSPECTOR_EXTENSIONS)
    if (RefPtr extensionController = m_extensionController)
        extensionController->inspectorFrontendLoaded();
#endif

    if (m_inspectorClient)
        m_inspectorClient->frontendLoaded(*this);

    updateSiteIsolationDisablingAvailable();
}

void WebInspectorUIProxy::bringToFront()
{
    // WebCore::InspectorFrontendClientLocal tells us to do this on load. We want to
    // ignore it once if we only wanted to connect. This allows the Inspector to later
    // request to be brought to the front when a breakpoint is hit or some other action.
    if (m_ignoreFirstBringToFront) {
        m_ignoreFirstBringToFront = false;
        return;
    }

    if (m_isVisible)
        platformBringToFront();
    else
        open();
}

void WebInspectorUIProxy::attachAvailabilityChanged(bool available)
{
    bool previousCanAttach = m_canAttach;

    m_canAttach = m_isAttached || platformCanAttach(available);

    if (previousCanAttach == m_canAttach)
        return;

    if (RefPtr inspectorPage = m_inspectorPage; inspectorPage && frontendMode() != InspectorFrontendMode::UnderTest)
        protect(inspectorPage->legacyMainFrameProcess())->send(Messages::WebInspectorUI::SetDockingUnavailable(!m_canAttach), inspectorPage->webPageIDInMainFrameProcess());

    platformAttachAvailabilityChanged(m_canAttach);
}

void WebInspectorUIProxy::setForcedAppearance(InspectorFrontendClient::Appearance appearance)
{
    platformSetForcedAppearance(appearance);
}

void WebInspectorUIProxy::effectiveAppearanceDidChange(InspectorFrontendClient::Appearance appearance)
{
#if ENABLE(INSPECTOR_EXTENSIONS)
    if (!m_extensionController)
        return;

    ASSERT(appearance == WebCore::InspectorFrontendClient::Appearance::Dark || appearance == WebCore::InspectorFrontendClient::Appearance::Light);
    auto extensionAppearance = appearance == WebCore::InspectorFrontendClient::Appearance::Dark ? Inspector::ExtensionAppearance::Dark : Inspector::ExtensionAppearance::Light;

    protect(extensionController())->effectiveAppearanceDidChange(extensionAppearance);
#endif
}

void WebInspectorUIProxy::openURLExternally(const String& url)
{
    if (m_inspectorClient)
        m_inspectorClient->openURLExternally(*this, url);
}

void WebInspectorUIProxy::revealFileExternally(const String& path)
{
    platformRevealFileExternally(path);
}

void WebInspectorUIProxy::requestDisableSiteIsolation()
{
    // Ignore requests that the client didn't offer or that no longer apply, without treating them as invalid
    // messages: the frontend may have sent one before learning that the client or the preference changed.
    RefPtr inspectedPage = m_inspectedPage;
    if (!inspectedPage || !protect(inspectedPage->preferences())->siteIsolationEnabled())
        return;

    if (m_inspectorClient && m_inspectorClient->supportsDisablingSiteIsolation())
        m_inspectorClient->requestDisableSiteIsolation(*this);
}

void WebInspectorUIProxy::inspectedURLChanged(const String& urlString)
{
    platformInspectedURLChanged(urlString);
}

void WebInspectorUIProxy::showCertificate(const CertificateInfo& certificateInfo)
{
    platformShowCertificate(certificateInfo);
}

void WebInspectorUIProxy::setInspectorPageDeveloperExtrasEnabled(bool enabled)
{
    RefPtr inspectorPage = m_inspectorPage.get();
    if (!inspectorPage)
        return;

    protect(inspectorPage->preferences())->setDeveloperExtrasEnabled(enabled);
}

void WebInspectorUIProxy::setPageAndTextZoomFactors(double pageZoomFactor, double textZoomFactor)
{
    RefPtr inspectorPage = m_inspectorPage.get();
    if (!inspectorPage)
        return;

    inspectorPage->setPageAndTextZoomFactors(pageZoomFactor, textZoomFactor);
}

void WebInspectorUIProxy::elementSelectionChanged(bool active)
{
    m_elementSelectionActive = active;

    if (m_ignoreElementSelectionChange) {
        m_ignoreElementSelectionChange = false;
        if (!m_isVisible)
            close();
        return;
    }

    if (active)
        platformBringInspectedPageToFront();
    else if (isConnected())
        bringToFront();
}

void WebInspectorUIProxy::timelineRecordingChanged(bool active)
{
    m_isProfilingPage = active;

    if (RefPtr inspectedPage = m_inspectedPage)
        inspectedPage->inspectorController().timelineRecordingChanged(active);
}

void WebInspectorUIProxy::takeTimelineScreenshot(const WebCore::IntRect& rect, double timestamp, CompletionHandler<void()>&& completionHandler)
{
    RefPtr inspectedPage = m_inspectedPage;
    if (!inspectedPage) {
        completionHandler();
        return;
    }

    inspectedPage->inspectorController().takeTimelineScreenshot(rect, timestamp, WTF::move(completionHandler));
}

void WebInspectorUIProxy::showPaintRectsChanged(bool show)
{
    // The main-frame process already drew its own paint rects; hand the toggle to the inspector
    // controller so its ProxyingPageAgent fans it out to the cross-origin subframe processes.
    if (RefPtr inspectedPage = m_inspectedPage.get())
        inspectedPage->inspectorController().setShowPaintRects(show);
}

void WebInspectorUIProxy::pageTargetEmulatedMediaChanged(IPC::Connection& connection, const String& media)
{
    RefPtr inspectedPage = m_inspectedPage;
    if (!inspectedPage)
        return;

    // Only a connected frontend sets emulated media on the page target. A relay that arrives without one would be
    // stored and sent to every process, including cross-site ones, when the next frontend connects.
    if (!inspectedPage->inspectorController().hasFrontends())
        return;

    // The main-frame process sends this value, and it reaches other sites' processes, so a compromised renderer must
    // not choose it freely. Any media type other than the ones the Print Styles toggle and automation clients set is
    // relayed as a clear, so the other processes return to their real media; the main frame keeps the value it applied.
    // The frontend's own Page.setEmulatedMedia on the web-page target does not come from a renderer and is not filtered.
    auto relayedMedia = media.isEmpty() || media == "screen"_s || media == "print"_s ? media : emptyString();

    Ref relayingProcess = WebProcessProxy::fromConnection(connection);
    inspectedPage->inspectorController().pageTargetEmulatedMediaChanged(relayedMedia, relayingProcess->coreProcessIdentifier());
}

void WebInspectorUIProxy::setDeveloperPreferenceOverride(WebCore::InspectorBackendClient::DeveloperPreference developerPreference, std::optional<bool> overrideValue)
{
    switch (developerPreference) {
    case InspectorBackendClient::DeveloperPreference::PrivateClickMeasurementDebugModeEnabled:
        if (RefPtr inspectedPage = m_inspectedPage.get())
            protect(inspectedPage->websiteDataStore())->setPrivateClickMeasurementDebugMode(overrideValue && overrideValue.value());
        return;

    case InspectorBackendClient::DeveloperPreference::ITPDebugModeEnabled:
        if (RefPtr inspectedPage = m_inspectedPage.get())
            protect(inspectedPage->websiteDataStore())->setResourceLoadStatisticsDebugMode(overrideValue && overrideValue.value());
        return;

    case InspectorBackendClient::DeveloperPreference::MockCaptureDevicesEnabled:
#if ENABLE(MEDIA_STREAM)
        if (RefPtr inspectedPage = m_inspectedPage.get())
            inspectedPage->setMockCaptureDevicesEnabledOverride(overrideValue);
#endif // ENABLE(MEDIA_STREAM)
        return;

    case InspectorBackendClient::DeveloperPreference::NeedsSiteSpecificQuirks:
        if (RefPtr inspectedPage = m_inspectedPage.get())
            protect(inspectedPage->preferences())->setNeedsSiteSpecificQuirksInspectorOverride(overrideValue);
        return;
    }

    ASSERT_NOT_REACHED();
}

#if ENABLE(INSPECTOR_NETWORK_THROTTLING)

void WebInspectorUIProxy::setEmulatedConditions(std::optional<uint64_t> bandwidthBytesPerSecond, Seconds latency)
{
    if (RefPtr inspectedPage = m_inspectedPage.get())
        protect(inspectedPage->websiteDataStore())->setEmulatedConditions(bandwidthBytesPerSecond, latency);
}

#endif // ENABLE(INSPECTOR_NETWORK_THROTTLING)

void WebInspectorUIProxy::setDiagnosticLoggingAvailable(bool available)
{
#if ENABLE(INSPECTOR_TELEMETRY)
    protect(protect(inspectorPage())->legacyMainFrameProcess())->send(Messages::WebInspectorUI::SetDiagnosticLoggingAvailable(available), m_inspectorPage->webPageIDInMainFrameProcess());
#else
    UNUSED_PARAM(available);
#endif
}

void WebInspectorUIProxy::updateSiteIsolationDisablingAvailable()
{
    RefPtr inspectorPage = m_inspectorPage;
    if (!inspectorPage)
        return;

    bool available = m_inspectorClient && m_inspectorClient->supportsDisablingSiteIsolation();
    protect(inspectorPage->legacyMainFrameProcess())->send(Messages::WebInspectorUI::SetSiteIsolationDisablingAvailable(available), inspectorPage->webPageIDInMainFrameProcess());
}

void WebInspectorUIProxy::systemAppearanceDidChange()
{
    RefPtr inspectorPage = m_inspectorPage.get();
    if (!inspectorPage)
        return;

    protect(inspectorPage->legacyMainFrameProcess())->send(Messages::WebInspectorUI::SystemAppearanceDidChange(), inspectorPage->webPageIDInMainFrameProcess());
}

void WebInspectorUIProxy::save(InspectorFrontendClient::SaveMode mode, Vector<InspectorFrontendClient::SaveData>&& saveDatas, bool forceSaveAs)
{
    if (!protect(protect(inspectedPage())->preferences())->developerExtrasEnabled())
        return;

    ASSERT(!saveDatas.isEmpty());
    if (saveDatas.isEmpty())
        return;

    ASSERT(!saveDatas[0].url.isEmpty());
    if (saveDatas[0].url.isEmpty())
        return;

    platformSave(mode, WTF::move(saveDatas), forceSaveAs);
}

void WebInspectorUIProxy::load(const String& path, CompletionHandler<void(const String&)>&& completionHandler)
{
    if (!protect(protect(inspectedPage())->preferences())->developerExtrasEnabled())
        return;

    ASSERT(!path.isEmpty());
    if (path.isEmpty())
        return;

    platformLoad(path, WTF::move(completionHandler));
}

void WebInspectorUIProxy::pickColorFromScreen(CompletionHandler<void(const std::optional<WebCore::Color> &)>&& completionHandler)
{
    if (!protect(protect(inspectedPage())->preferences())->developerExtrasEnabled()) {
        completionHandler({ });
        return;
    }

    platformPickColorFromScreen(WTF::move(completionHandler));
}

bool WebInspectorUIProxy::shouldOpenAttached()
{
    return protect(inspectorPagePreferences())->inspectorStartsAttached() && canAttach();
}

void WebInspectorUIProxy::evaluateInFrontendForTesting(const String& expression)
{
    RefPtr inspectorPage = m_inspectorPage.get();
    if (!inspectorPage)
        return;

    protect(inspectorPage->legacyMainFrameProcess())->send(Messages::WebInspectorUI::EvaluateInFrontendForTesting(expression), inspectorPage->webPageIDInMainFrameProcess());
}

void WebInspectorUIProxy::dispatchDidChangeLocalInspectorAttachment()
{
    RefPtr inspectedPage = m_inspectedPage.get();
    if (!inspectedPage)
        return;

    RefPtr pageClient = inspectedPage->pageClient();
    if (!pageClient)
        return;

    pageClient->didChangeLocalInspectorAttachment();
}

// Unsupported configurations can use the stubs provided here.

#if !PLATFORM(MAC) && !PLATFORM(GTK) && !PLATFORM(WIN) && !ENABLE(WPE_PLATFORM)

RefPtr<WebPageProxy> WebInspectorUIProxy::platformCreateFrontendPage()
{
    notImplemented();
    return nullptr;
}

void WebInspectorUIProxy::platformCreateFrontendWindow()
{
    notImplemented();
}

void WebInspectorUIProxy::platformCloseFrontendPageAndWindow()
{
    notImplemented();
}

void WebInspectorUIProxy::platformDidCloseForCrash()
{
    notImplemented();
}

void WebInspectorUIProxy::platformInvalidate()
{
    notImplemented();
}

void WebInspectorUIProxy::platformResetState()
{
    notImplemented();
}

void WebInspectorUIProxy::platformBringToFront()
{
    notImplemented();
}

void WebInspectorUIProxy::platformBringInspectedPageToFront()
{
    notImplemented();
}

void WebInspectorUIProxy::platformHide()
{
    notImplemented();
}

bool WebInspectorUIProxy::platformIsFront()
{
    notImplemented();
    return false;
}

void WebInspectorUIProxy::platformSetForcedAppearance(InspectorFrontendClient::Appearance)
{
    notImplemented();
}

void WebInspectorUIProxy::platformRevealFileExternally(const String&)
{
    notImplemented();
}

void WebInspectorUIProxy::platformInspectedURLChanged(const String&)
{
    notImplemented();
}

void WebInspectorUIProxy::platformShowCertificate(const CertificateInfo&)
{
    notImplemented();
}

void WebInspectorUIProxy::platformSave(InspectorFrontendClient::SaveMode, Vector<WebCore::InspectorFrontendClient::SaveData>&&, bool /* forceSaveAs */)
{
    notImplemented();
}

void WebInspectorUIProxy::platformLoad(const String& path, CompletionHandler<void(const String&)>&& completionHandler)
{
    notImplemented();
    completionHandler(nullString());
}

void WebInspectorUIProxy::platformPickColorFromScreen(CompletionHandler<void(const std::optional<WebCore::Color>&)>&& completionHandler)
{
    notImplemented();
    completionHandler({ });
}

void WebInspectorUIProxy::platformAttach()
{
    notImplemented();
}

void WebInspectorUIProxy::platformDetach()
{
    notImplemented();
}

void WebInspectorUIProxy::platformSetAttachedWindowHeight(unsigned)
{
    notImplemented();
}

void WebInspectorUIProxy::platformSetSheetRect(const FloatRect&)
{
    notImplemented();
}

void WebInspectorUIProxy::platformStartWindowDrag()
{
    notImplemented();
}

String WebInspectorUIProxy::inspectorPageURL()
{
    notImplemented();
    return String();
}

String WebInspectorUIProxy::inspectorTestPageURL()
{
    notImplemented();
    return String();
}

DebuggableInfoData WebInspectorUIProxy::infoForLocalDebuggable()
{
    notImplemented();
    return DebuggableInfoData::empty();
}

void WebInspectorUIProxy::platformSetAttachedWindowWidth(unsigned)
{
    notImplemented();
}

void WebInspectorUIProxy::platformAttachAvailabilityChanged(bool)
{
    notImplemented();
}

#endif // !PLATFORM(MAC) && !PLATFORM(GTK) && !PLATFORM(WIN)

} // namespace WebKit
