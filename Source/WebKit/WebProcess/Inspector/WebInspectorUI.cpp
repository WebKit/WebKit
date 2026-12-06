/*
 * Copyright (C) 2014-2023 Apple Inc. All rights reserved.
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
#include "WebInspectorUI.h"

#include "WebInspectorBackendMessages.h"
#include "WebInspectorUIProxyMessages.h"
#include "WebPage.h"
#include "WebProcess.h"
#include <WebCore/CertificateInfo.h>
#include <WebCore/Chrome.h>
#include <WebCore/DOMWrapperWorld.h>
#include <WebCore/DiagnosticLoggingClient.h>
#include <WebCore/ExceptionDetails.h>
#include <WebCore/FloatRect.h>
#include <WebCore/InspectorFrontendHost.h>
#include <WebCore/NotImplemented.h>
#include <WebCore/Page.h>
#include <WebCore/PageInspectorController.h>
#include <WebCore/Settings.h>

#if ENABLE(INSPECTOR_EXTENSIONS)
#include "WebInspectorUIExtensionController.h"
#endif

namespace WebKit {
using namespace WebCore;

Ref<WebInspectorUI> WebInspectorUI::create(WebPage& page)
{
    return adoptRef(*new WebInspectorUI(page));
}

WebInspectorUI::WebInspectorUI(WebPage& page)
    : m_page(page)
    , m_frontendAPIDispatcher(InspectorFrontendAPIDispatcher::create(*protect(page.corePage())))
    , m_debuggableInfo(DebuggableInfoData::empty())
{
}

WebInspectorUI::~WebInspectorUI() = default;

void WebInspectorUI::establishConnection(WebPageProxyIdentifier inspectedPageIdentifier, const DebuggableInfoData& debuggableInfo, bool underTest, unsigned inspectionLevel)
{
    m_inspectedPageIdentifier = inspectedPageIdentifier;
    m_debuggableInfo = debuggableInfo;
    m_underTest = underTest;
    m_inspectionLevel = inspectionLevel;

#if ENABLE(INSPECTOR_EXTENSIONS)
    if (!m_extensionController)
        m_extensionController = WebInspectorUIExtensionController::create(*this, m_page->identifier());
#endif

    m_frontendAPIDispatcher->reset();
    m_frontendController = m_page->corePage()->inspectorController();
    m_frontendController->setInspectorFrontendClient(this);

    updateConnection();

    didEstablishConnection();
}

void WebInspectorUI::disconnectFrontend()
{
    if (RefPtr frontendHost = m_frontendHost)
        frontendHost->disconnectClient();
}

void WebInspectorUI::updateConnection()
{
    RefPtr backendConnection = m_backendConnection;
    if (backendConnection) {
        backendConnection->invalidate();
        m_backendConnection = nullptr;
    }
    auto connectionIdentifiers = IPC::Connection::createConnectionIdentifierPair();
    if (!connectionIdentifiers)
        return;

    backendConnection = IPC::Connection::createServerConnection(WTF::move(connectionIdentifiers->server));
    m_backendConnection = backendConnection.copyRef();
    backendConnection->open(*this);

    sendToParentProcess(Messages::WebInspectorUIProxy::SetFrontendConnection(WTF::move(connectionIdentifiers->client)));
}

void WebInspectorUI::windowObjectCleared()
{
    RefPtr frontendHost = m_frontendHost;
    if (frontendHost)
        frontendHost->disconnectClient();

    frontendHost = InspectorFrontendHost::create(this, protect(protect(m_page)->corePage()).get());
    m_frontendHost = frontendHost.copyRef();
    frontendHost->addSelfToGlobalObjectInWorld(mainThreadNormalWorldSingleton());
}

void WebInspectorUI::frontendLoaded()
{
    m_frontendAPIDispatcher->frontendLoaded();

    // Tell the new frontend about the current dock state. If the window object
    // cleared due to a reload, the dock state won't be resent from UIProcess.
    setDockingUnavailable(m_dockingUnavailable);
    setDockSide(m_dockSide);
    setIsVisible(m_isVisible);

    sendToParentProcess(Messages::WebInspectorUIProxy::FrontendLoaded());

    bringToFront();
}

void WebInspectorUI::startWindowDrag()
{
    sendToParentProcess(Messages::WebInspectorUIProxy::StartWindowDrag());
}

void WebInspectorUI::moveWindowBy(float x, float y)
{
    FloatRect frameRect = m_page->corePage()->chrome().windowRect();
    frameRect.move(x, y);
    m_page->corePage()->chrome().setWindowRect(frameRect);
}

void WebInspectorUI::bringToFront()
{
    sendToParentProcess(Messages::WebInspectorUIProxy::BringToFront());
}

void WebInspectorUI::closeWindow()
{
    sendToParentProcess(Messages::WebInspectorUIProxy::DidClose());

    if (RefPtr backendConnection = std::exchange(m_backendConnection, nullptr))
        backendConnection->invalidate();

    if (auto* frontendController = std::exchange(m_frontendController, nullptr).get())
        frontendController->setInspectorFrontendClient(nullptr);

    if (RefPtr frontendHost = m_frontendHost)
        frontendHost->disconnectClient();

    m_inspectedPageIdentifier = std::nullopt;
    m_underTest = false;

#if ENABLE(INSPECTOR_EXTENSIONS)
    m_extensionController = nullptr;
#endif
}

void WebInspectorUI::reopen()
{
    sendToParentProcess(Messages::WebInspectorUIProxy::Reopen());
}

void WebInspectorUI::resetState()
{
    sendToParentProcess(Messages::WebInspectorUIProxy::ResetState());
}

void WebInspectorUI::setForcedAppearance(WebCore::InspectorFrontendClient::Appearance appearance)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::SetForcedAppearance(appearance));
}

void WebInspectorUI::effectiveAppearanceDidChange(WebCore::InspectorFrontendClient::Appearance appearance)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::EffectiveAppearanceDidChange(appearance));
}

WebCore::UserInterfaceLayoutDirection WebInspectorUI::userInterfaceLayoutDirection() const
{
    return m_page->corePage()->userInterfaceLayoutDirection();
}

bool WebInspectorUI::supportsDockSide(DockSide dockSide)
{
    switch (dockSide) {
    case DockSide::Undocked:
    case DockSide::Right:
    case DockSide::Left:
    case DockSide::Bottom:
        return true;
    }

    ASSERT_NOT_REACHED();
    return false;
}

void WebInspectorUI::requestSetDockSide(DockSide dockSide)
{
    switch (dockSide) {
    case DockSide::Undocked:
        sendToParentProcess(Messages::WebInspectorUIProxy::Detach());
        break;
    case DockSide::Right:
        sendToParentProcess(Messages::WebInspectorUIProxy::AttachRight());
        break;
    case DockSide::Left:
        sendToParentProcess(Messages::WebInspectorUIProxy::AttachLeft());
        break;
    case DockSide::Bottom:
        sendToParentProcess(Messages::WebInspectorUIProxy::AttachBottom());
        break;
    }
}

void WebInspectorUI::setDockSide(DockSide dockSide)
{
    ASCIILiteral dockSideString;

    switch (dockSide) {
    case DockSide::Undocked:
        dockSideString = "undocked"_s;
        break;

    case DockSide::Right:
        dockSideString = "right"_s;
        break;

    case DockSide::Left:
        dockSideString = "left"_s;
        break;

    case DockSide::Bottom:
        dockSideString = "bottom"_s;
        break;
    }

    m_dockSide = dockSide;

    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("setDockSide"_si, { JSON::Value::create(StringImpl::create(dockSideString).ptr()) });
}

void WebInspectorUI::setDockingUnavailable(bool unavailable)
{
    m_dockingUnavailable = unavailable;

    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("setDockingUnavailable"_si, { JSON::Value::create(unavailable) });
}

void WebInspectorUI::setIsVisible(bool visible)
{
    m_isVisible = visible;

    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("setIsVisible"_si, { JSON::Value::create(visible) });
}

void WebInspectorUI::updateFindString(StringImpl* findString)
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("updateFindString"_si, { JSON::Value::create(findString) });
}

void WebInspectorUI::changeAttachedWindowHeight(unsigned height)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::SetAttachedWindowHeight(height));
}

void WebInspectorUI::changeAttachedWindowWidth(unsigned width)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::SetAttachedWindowWidth(width));
}

void WebInspectorUI::changeSheetRect(const FloatRect& rect)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::SetSheetRect(rect));
}

void WebInspectorUI::openURLExternally(StringImpl* url)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::OpenURLExternally(url));
}

void WebInspectorUI::revealFileExternally(StringImpl* path)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::RevealFileExternally(path));
}

void WebInspectorUI::requestDisableSiteIsolation()
{
    sendToParentProcess(Messages::WebInspectorUIProxy::RequestDisableSiteIsolation());
}

void WebInspectorUI::setSiteIsolationDisablingAvailable(bool available)
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("setSiteIsolationDisablingAvailable"_si, { JSON::Value::create(available) });
}

void WebInspectorUI::save(SaveMode mode, Vector<InspectorFrontendClient::SaveData>&& saveDatas, bool forceSaveAs)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::Save(mode, WTF::move(saveDatas), forceSaveAs));
}

void WebInspectorUI::load(StringImpl* path, CompletionHandler<void(StringImpl*)>&& completionHandler)
{
    sendToParentProcessWithAsyncReply(Messages::WebInspectorUIProxy::Load(path), WTF::move(completionHandler));
}

void WebInspectorUI::pickColorFromScreen(CompletionHandler<void(const std::optional<WebCore::Color>&)>&& completionHandler)
{
    sendToParentProcessWithAsyncReply(Messages::WebInspectorUIProxy::PickColorFromScreen(), WTF::move(completionHandler));
}

void WebInspectorUI::inspectedURLChanged(StringImpl* urlString)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::InspectedURLChanged(urlString));
}

void WebInspectorUI::showCertificate(const CertificateInfo& certificateInfo)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::ShowCertificate(certificateInfo));
}

void WebInspectorUI::setInspectorPageDeveloperExtrasEnabled(bool enabled)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::SetInspectorPageDeveloperExtrasEnabled(enabled));
}

void WebInspectorUI::setPageAndTextZoomFactors(double pageZoomFactor, double textZoomFactor)
{
    m_pageZoomFactor = pageZoomFactor;
    sendToParentProcess(Messages::WebInspectorUIProxy::SetPageAndTextZoomFactors(pageZoomFactor, textZoomFactor));
}

double WebInspectorUI::pageZoomFactor() const
{
    return m_pageZoomFactor;
}

#if ENABLE(INSPECTOR_TELEMETRY)
bool WebInspectorUI::supportsDiagnosticLogging()
{
    auto* page = &m_page.get();
    return page && page->corePage()->settings().diagnosticLoggingEnabled();
}

void WebInspectorUI::logDiagnosticEvent(StringImpl* eventName, const DiagnosticLoggingClient::ValueDictionary& dictionary)
{
    protect(protect(protect(m_page)->corePage())->diagnosticLoggingClient())->logDiagnosticMessageWithValueDictionary(eventName, "Web Inspector Frontend Diagnostics"_si, dictionary, ShouldSample::No);
}

void WebInspectorUI::setDiagnosticLoggingAvailable(bool available)
{
    // Inspector's diagnostic logging client should never be used unless the page setting is also enabled.
    ASSERT(!available || supportsDiagnosticLogging());
    m_diagnosticLoggingAvailable = available;

    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("setDiagnosticLoggingAvailable"_si, { JSON::Value::create(m_diagnosticLoggingAvailable) });
}
#endif // ENABLE(INSPECTOR_TELEMETRY)

void WebInspectorUI::systemAppearanceDidChange()
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("systemAppearanceDidChange"_si);
}

#if ENABLE(INSPECTOR_EXTENSIONS)
bool WebInspectorUI::supportsWebExtensions()
{
    return true;
}

void WebInspectorUI::didShowExtensionTab(const Inspector::ExtensionID& extensionID, const Inspector::ExtensionTabID& extensionTabID, const WebCore::FrameIdentifier& frameID)
{
    if (RefPtr extensionController = m_extensionController)
        extensionController->didShowExtensionTab(extensionID, extensionTabID, frameID);
}

void WebInspectorUI::didHideExtensionTab(const Inspector::ExtensionID& extensionID, const Inspector::ExtensionTabID& extensionTabID)
{
    if (RefPtr extensionController = m_extensionController)
        extensionController->didHideExtensionTab(extensionID, extensionTabID);
}

void WebInspectorUI::didNavigateExtensionTab(const Inspector::ExtensionID& extensionID, const Inspector::ExtensionTabID& extensionTabID, const URL& newURL)
{
    if (RefPtr extensionController = m_extensionController)
        extensionController->didNavigateExtensionTab(extensionID, extensionTabID, newURL);
}

void WebInspectorUI::inspectedPageDidNavigate(const URL& newURL)
{
    if (RefPtr extensionController = m_extensionController)
        extensionController->inspectedPageDidNavigate(newURL);
}
#endif // ENABLE(INSPECTOR_EXTENSIONS)

void WebInspectorUI::showConsole()
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("showConsole"_si);
}

void WebInspectorUI::showResources()
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("showResources"_si);
}

void WebInspectorUI::showMainResourceForFrame(StringImpl* frameIdentifier)
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("showMainResourceForFrame"_si, { JSON::Value::create(frameIdentifier) });
}

void WebInspectorUI::startPageProfiling()
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("setTimelineProfilingEnabled"_si, { JSON::Value::create(true) });
}

void WebInspectorUI::stopPageProfiling()
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("setTimelineProfilingEnabled"_si, { JSON::Value::create(false) });
}

void WebInspectorUI::startElementSelection()
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("setElementSelectionEnabled"_si, { JSON::Value::create(true) });
}

void WebInspectorUI::stopElementSelection()
{
    m_frontendAPIDispatcher->dispatchCommandWithResultAsync("setElementSelectionEnabled"_si, { JSON::Value::create(false) });
}

void WebInspectorUI::sendMessageToFrontend(StringImpl* message)
{
    m_frontendAPIDispatcher->dispatchMessageAsync(message);
}

void WebInspectorUI::evaluateInFrontendForTesting(StringImpl* expression)
{
    m_frontendAPIDispatcher->evaluateExpressionForTesting(expression);
}

void WebInspectorUI::pagePaused()
{
    m_frontendAPIDispatcher->suspend();
}

void WebInspectorUI::pageUnpaused()
{
    m_frontendAPIDispatcher->unsuspend();
}

void WebInspectorUI::sendMessageToBackend(StringImpl* message)
{
    sendToParentProcess(Messages::WebInspectorUIProxy::SendMessageToBackend(message));
}

RefPtr<StringImpl> WebInspectorUI::targetPlatformName() const
{
    return m_debuggableInfo.targetPlatformName;
}

RefPtr<StringImpl> WebInspectorUI::targetBuildVersion() const
{
    return m_debuggableInfo.targetBuildVersion;
}

RefPtr<StringImpl> WebInspectorUI::targetProductVersion() const
{
    return m_debuggableInfo.targetProductVersion;
}

WebCore::Page* WebInspectorUI::frontendPage()
{
    return m_page->corePage();
}

#if !PLATFORM(MAC) && !PLATFORM(GTK) && !PLATFORM(WIN) && !ENABLE(WPE_PLATFORM)
bool WebInspectorUI::canSave(InspectorFrontendClient::SaveMode)
{
    notImplemented();
    return false;
}

bool WebInspectorUI::canLoad()
{
    notImplemented();
    return false;
}

bool WebInspectorUI::canPickColorFromScreen()
{
    notImplemented();
    return false;
}

RefPtr<StringImpl> WebInspectorUI::localizedStringsURL() const
{
    notImplemented();
    return emptyString();
}

void WebInspectorUI::didEstablishConnection()
{
    notImplemented();
}
#endif // !PLATFORM(MAC) && !PLATFORM(GTK) && !PLATFORM(WIN)

} // namespace WebKit
