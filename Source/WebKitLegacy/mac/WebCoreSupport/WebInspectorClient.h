/*
 * Copyright (C) 2006, 2007, 2015 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "LegacyWebPageInspectorController.h"
#import <JavaScriptCore/InspectorFrontendChannel.h>
#import <WebCore/FloatRect.h>
#import <WebCore/InspectorBackendClient.h>
#import <WebCore/InspectorDebuggableType.h>
#import <WebCore/InspectorFrontendClientLocal.h>
#import <wtf/Forward.h>
#import <wtf/HashMap.h>
#import <wtf/RefCounted.h>
#import <wtf/RetainPtr.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/WeakPtr.h>
#import <wtf/text/StringHash.h>
#import <wtf/text/WTFString.h>

OBJC_CLASS NSURL;
OBJC_CLASS WebInspectorRemoteChannel;
OBJC_CLASS WebInspectorWindowController;
OBJC_CLASS WebNodeHighlighter;
OBJC_CLASS WebView;

namespace WebCore {
class CertificateInfo;
class LocalFrame;
class Page;
class PageInspectorController;
struct DiagnosticLoggingDictionary;
}

class WebInspectorFrontendClient;

class WebInspectorClient final : public WebCore::InspectorBackendClient, public Inspector::FrontendChannel {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(WebInspectorClient);
public:
    explicit WebInspectorClient(WebView *inspectedWebView);
    virtual ~WebInspectorClient();

    void inspectedPageDestroyed() override;

    Inspector::FrontendChannel* openLocalFrontend(WebCore::PageInspectorController*) override;
    void bringFrontendToFront() override;
    void didResizeMainFrame(WebCore::LocalFrame*) override;

    void highlight() override;
    void hideHighlight() override;

#if PLATFORM(IOS_FAMILY)
    void showInspectorIndication() override;
    void hideInspectorIndication() override;

    bool overridesShowPaintRects() const override { return true; }
    void setShowPaintRects(bool) override;
    void showPaintRect(const WebCore::FloatRect&) override;
#endif

    void didSetSearchingForNode(bool) override;

    void sendMessageToFrontend(StringImpl*) override;
    ConnectionType connectionType() const override { return ConnectionType::Local; }

    bool inspectorStartsAttached();
    void setInspectorStartsAttached(bool);
    void deleteInspectorStartsAttached();

    bool inspectorAttachDisabled();
    void setInspectorAttachDisabled(bool);
    void deleteInspectorAttachDisabled();

    void windowFullScreenDidChange();

    bool canAttach();

    void releaseFrontend();

private:
    std::unique_ptr<WebCore::InspectorFrontendClientLocal::Settings> createFrontendSettings();

    WeakObjCPtr<WebView> m_inspectedWebView;
    const RetainPtr<WebNodeHighlighter> m_highlighter;
    WeakPtr<WebCore::Page> m_frontendPage;
    RefPtr<WebInspectorFrontendClient> m_frontendClient;
};


class WebInspectorFrontendClient final : public WebCore::InspectorFrontendClientLocal, public RefCounted<WebInspectorFrontendClient> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(WebInspectorFrontendClient);
public:
    static Ref<WebInspectorFrontendClient> create(WebView* inspectedWebView, LegacyWebPageInspectorController& webPageInspectorController, WebInspectorWindowController* frontendWindowController, WebCore::PageInspectorController* inspectedPageController, WebCore::Page* frontendPage, std::unique_ptr<Settings> settings)
    {
        return adoptRef(*new WebInspectorFrontendClient(inspectedWebView, webPageInspectorController, frontendWindowController, inspectedPageController, frontendPage, WTF::move(settings)));
    }

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    void attachAvailabilityChanged(bool);
    bool canAttach();

    void frontendLoaded() override;

    void startWindowDrag() override;

    RefPtr<StringImpl> localizedStringsURL() const override;
    Inspector::DebuggableType debuggableType() const final { return Inspector::DebuggableType::WebPage; };
    RefPtr<StringImpl> targetPlatformName() const final { return "macOS"_si; };
    RefPtr<StringImpl> targetBuildVersion() const final { return "Unknown"_si; };
    RefPtr<StringImpl> targetProductVersion() const final { return "Unknown"_si; };
    bool targetIsSimulator() const final { return false; }

    void bringToFront() override;
    void closeWindow() override;
    void reopen() override;
    void resetState() override;

    void setForcedAppearance(InspectorFrontendClient::Appearance) override;

    bool supportsDockSide(DockSide) override;
    void attachWindow(DockSide) override;
    void detachWindow() override;

    void setAttachedWindowHeight(unsigned height) override;
    void setAttachedWindowWidth(unsigned height) override;

#if !PLATFORM(IOS_FAMILY)
    const WebCore::FloatRect& sheetRect() const LIFETIME_BOUND { return m_sheetRect; }
#endif
    void setSheetRect(const WebCore::FloatRect&) override;

    void inspectedURLChanged(StringImpl* newURL) override;
    void showCertificate(const WebCore::CertificateInfo&) override;

#if ENABLE(INSPECTOR_TELEMETRY)
    bool supportsDiagnosticLogging() override;
    void logDiagnosticEvent(StringImpl* eventName, const WebCore::DiagnosticLoggingDictionary&) override;
#endif

    void sendMessageToBackend(StringImpl* message) final;

private:
    WebInspectorFrontendClient(WebView*, LegacyWebPageInspectorController&, WebInspectorWindowController*, WebCore::PageInspectorController*, WebCore::Page*, std::unique_ptr<Settings>);

    void updateWindowTitle() const;

    bool canSave(WebCore::InspectorFrontendClient::SaveMode) override;
    void save(SaveMode, Vector<WebCore::InspectorFrontendClient::SaveData>&&, bool forceSaveAs) override;

#if !PLATFORM(IOS_FAMILY)
    WeakObjCPtr<WebView> m_inspectedWebView;
    WeakPtr<LegacyWebPageInspectorController> m_webPageInspectorController;
    const RetainPtr<WebInspectorWindowController> m_frontendWindowController;
    RefPtr<StringImpl> m_inspectedURL;
    HashMap<RefPtr<StringImpl>, RetainPtr<NSURL>> m_suggestedToActualURLMap;
    WebCore::FloatRect m_sheetRect;
#endif
};
