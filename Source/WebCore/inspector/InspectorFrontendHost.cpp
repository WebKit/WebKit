/*
 * Copyright (C) 2007-2022 Apple Inc. All rights reserved.
 * Copyright (C) 2008 Matt Lilek <webkit@mattlilek.com>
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

#include "config.h"
#include "InspectorFrontendHost.h"

#include "CanvasRenderingContext2D.h"
#include "CertificateInfo.h"
#include "ColorConversion.h"
#include "ColorSerialization.h"
#include "ColorSpaceName.h"
#include "ContextDestructionObserverInlines.h"
#include "ContextMenu.h"
#include "ContextMenuController.h"
#include "ContextMenuItem.h"
#include "ContextMenuProvider.h"
#include "DOMWrapperWorld.h"
#include "DiagnosticLoggingClient.h"
#include "DocumentPage.h"
#include "DocumentView.h"
#include "Editor.h"
#include "Event.h"
#include "File.h"
#include "FloatRect.h"
#include "FocusController.h"
#include "FrameDestructionObserverInlines.h"
#include "HTMLIFrameElement.h"
#include "HitTestResult.h"
#include "InspectorDebuggableType.h"
#include "JSDOMConvertInterface.h"
#include "JSDOMConvertStrings.h"
#include "JSDOMExceptionHandling.h"
#include "JSDOMPromiseDeferred.h"
#include "JSExecState.h"
#include "JSInspectorFrontendHost.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "MouseEvent.h"
#include "NodeDocument.h"
#include "OffscreenCanvasRenderingContext2D.h"
#include "Page.h"
#include "PageInspectorController.h"
#include "PagePasteboardContext.h"
#include "Pasteboard.h"
#include "Path2D.h"
#include "ScriptController.h"
#include "Settings.h"
#include "SystemSoundManager.h"
#include "UserGestureIndicator.h"
#include "WebCorePersistentCoders.h"
#include <JavaScriptCore/FrameTracers.h>
#include <JavaScriptCore/JSObjectInlines.h>
#include <JavaScriptCore/ScriptFunctionCall.h>
#include <JavaScriptCore/Strong.h>
#include <JavaScriptCore/StrongInlines.h>
#include <pal/system/Sound.h>
#include <wtf/Borrow.h>
#include <wtf/CompletionHandler.h>
#include <wtf/JSONValues.h>
#include <wtf/StdLibExtras.h>
#include <wtf/persistence/PersistentDecoder.h>
#include <wtf/text/Base64.h>
#include <wtf/text/MakeString.h>

#if PLATFORM(COCOA)
#include "ScriptSourceCode.h"
#include <JavaScriptCore/TopExceptionScope.h>
#include <wtf/spi/darwin/OSVariantSPI.h>
#endif

namespace WebCore {

using namespace Inspector;
using ValueOrException = std::expected<JSC::JSValue, ExceptionDetails>;

#if ENABLE(CONTEXT_MENUS)
class FrontendMenuProvider : public ContextMenuProvider {
public:
    static Ref<FrontendMenuProvider> create(InspectorFrontendHost* frontendHost, JSC::JSGlobalObject* globalObject, JSC::JSObject* frontendApiObject, const Vector<ContextMenuItem>& items)
    {
        return adoptRef(*new FrontendMenuProvider(frontendHost, globalObject, frontendApiObject, items));
    }
    
    void disconnect()
    {
        m_frontendApiObject = { };
        m_globalObject = nullptr;
        m_frontendHost = nullptr;
    }
    
private:
    FrontendMenuProvider(InspectorFrontendHost* frontendHost, JSC::JSGlobalObject* globalObject, JSC::JSObject* frontendApiObject, const Vector<ContextMenuItem>& items)
        : m_frontendHost(frontendHost)
        , m_globalObject(globalObject)
        , m_frontendApiObject(globalObject->vm(), frontendApiObject)
        , m_items(items)
    {
    }

    ~FrontendMenuProvider() override
    {
        contextMenuCleared();
    }
    
    void populateContextMenu(ContextMenu* menu) override
    {
        for (auto& item : borrow(m_items))
            menu->appendItem(item);
    }
    
    void contextMenuItemSelected(ContextMenuAction action, const String&) override
    {
        if (m_frontendHost) {
            UserGestureIndicator gestureIndicator(IsProcessingUserGesture::Yes, protect(dynamicDowncast<Document>(executionContext(m_globalObject))));
            int itemNumber = action - ContextMenuItemBaseCustomTag;

            ScriptFunctionCall function(m_globalObject, m_frontendApiObject.get(), "contextMenuItemSelected"_s, WebCore::functionCallHandlerFromAnyThread);
            function.appendArgument(itemNumber);
            std::ignore = function.call();
        }
    }
    
    void contextMenuCleared() override
    {
        if (m_frontendHost) {
            ScriptFunctionCall function(m_globalObject, m_frontendApiObject.get(), "contextMenuCleared"_s, WebCore::functionCallHandlerFromAnyThread);
            std::ignore = function.call();

            m_frontendHost->m_menuProvider = nullptr;
        }
        m_items.clear();
    }

    WeakPtr<InspectorFrontendHost> m_frontendHost;
    JSC::JSGlobalObject* m_globalObject;
    JSC::Strong<JSC::JSObject> m_frontendApiObject;
    Vector<ContextMenuItem> m_items;
};
#endif

InspectorFrontendHost::InspectorFrontendHost(InspectorFrontendClient* client, Page* frontendPage)
    : m_client(client)
    , m_frontendPage(frontendPage)
#if ENABLE(CONTEXT_MENUS)
    , m_menuProvider(nullptr)
#endif
{
}

InspectorFrontendHost::~InspectorFrontendHost()
{
    ASSERT(!m_client);
}

void InspectorFrontendHost::disconnectClient()
{
    m_client = nullptr;
#if ENABLE(CONTEXT_MENUS)
    if (RefPtr menuProvider = m_menuProvider.get())
        menuProvider->disconnect();
#endif
    m_frontendPage = nullptr;
}

void InspectorFrontendHost::addSelfToGlobalObjectInWorld(DOMWrapperWorld& world)
{
    // FIXME: What guarantees m_frontendPage is non-null?
    // FIXME: What guarantees globalObject's return value is non-null?
    RefPtr localMainFrame = m_frontendPage->localMainFrame();
    if (!localMainFrame)
        return;
    auto& globalObject = *protect(localMainFrame->script())->globalObject(world);
    auto& vm = globalObject.vm();
    JSC::JSLockHolder lock(vm);
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    globalObject.putDirect(vm, JSC::Identifiers::InspectorFrontendHostAtom(), toJS<IDLInterface<InspectorFrontendHost>>(globalObject, globalObject, *this));
    if (scope.exception()) [[unlikely]]
        reportException(&globalObject, scope.exception());
}

void InspectorFrontendHost::loaded()
{
    if (RefPtr client = m_client)
        client->frontendLoaded();
}

static std::optional<InspectorFrontendClient::DockSide> dockSideFromString(const String& dockSideString)
{
    if (dockSideString == "undocked"_s)
        return InspectorFrontendClient::DockSide::Undocked;
    if (dockSideString == "right"_s)
        return InspectorFrontendClient::DockSide::Right;
    if (dockSideString == "left"_s)
        return InspectorFrontendClient::DockSide::Left;
    if (dockSideString == "bottom"_s)
        return InspectorFrontendClient::DockSide::Bottom;
    return std::nullopt;
}

bool InspectorFrontendHost::supportsDockSide(const String& dockSideString)
{
    RefPtr client = m_client;
    if (!client)
        return false;

    auto dockSide = dockSideFromString(dockSideString);
    if (!dockSide)
        return false;

    return client->supportsDockSide(dockSide.value());
}

void InspectorFrontendHost::requestSetDockSide(const String& dockSideString)
{
    RefPtr client = m_client;
    if (!client)
        return;

    auto dockSide = dockSideFromString(dockSideString);
    if (!dockSide)
        return;

    client->requestSetDockSide(dockSide.value());
}

void InspectorFrontendHost::closeWindow()
{
    if (RefPtr client = m_client) {
        client->closeWindow();
        disconnectClient(); // Disconnect from client.
    }
}

void InspectorFrontendHost::reopen()
{
    if (RefPtr client = m_client)
        client->reopen();
}

void InspectorFrontendHost::reset()
{
    if (RefPtr client = m_client)
        client->resetState();
    reopen();
}

void InspectorFrontendHost::bringToFront()
{
    if (RefPtr client = m_client)
        client->bringToFront();
}

void InspectorFrontendHost::inspectedURLChanged(const String& newURL)
{
    if (RefPtr client = m_client)
        client->inspectedURLChanged(newURL);
}

void InspectorFrontendHost::setZoomFactor(float zoom)
{
    if (RefPtr client = m_client)
        client->setPageAndTextZoomFactors(zoom, 1);
}

float InspectorFrontendHost::zoomFactor()
{
    RefPtr client = m_client;
    return client ? client->pageZoomFactor() : 1.0;
}

void InspectorFrontendHost::setForcedAppearance(const String& appearance)
{
    if (appearance == "light"_s) {
        if (m_frontendPage)
            protect(m_frontendPage)->setUseDarkAppearanceOverride(false);
        if (RefPtr client = m_client)
            client->setForcedAppearance(InspectorFrontendClient::Appearance::Light);
        return;
    }

    if (appearance == "dark"_s) {
        if (m_frontendPage)
            protect(m_frontendPage)->setUseDarkAppearanceOverride(true);
        if (RefPtr client = m_client)
            client->setForcedAppearance(InspectorFrontendClient::Appearance::Dark);
        return;
    }

    if (m_frontendPage)
        protect(m_frontendPage)->setUseDarkAppearanceOverride(std::nullopt);
    if (RefPtr client = m_client)
        client->setForcedAppearance(InspectorFrontendClient::Appearance::System);
}

String InspectorFrontendHost::userInterfaceLayoutDirection()
{
    RefPtr client = m_client;
    if (client && client->userInterfaceLayoutDirection() == UserInterfaceLayoutDirection::RTL)
        return "rtl"_s;

    return "ltr"_s;
}

void InspectorFrontendHost::setAttachedWindowHeight(unsigned height)
{
    if (RefPtr client = m_client)
        client->changeAttachedWindowHeight(height);
}

void InspectorFrontendHost::setAttachedWindowWidth(unsigned width)
{
    if (RefPtr client = m_client)
        client->changeAttachedWindowWidth(width);
}

void InspectorFrontendHost::setSheetRect(float x, float y, unsigned width, unsigned height)
{
    if (RefPtr client = m_client)
        client->changeSheetRect(FloatRect(x, y, width, height));
}

void InspectorFrontendHost::startWindowDrag()
{
    if (RefPtr client = m_client)
        client->startWindowDrag();
}

void InspectorFrontendHost::moveWindowBy(float x, float y) const
{
    if (RefPtr client = m_client)
        client->moveWindowBy(x, y);
}

bool InspectorFrontendHost::isRemote() const
{
    RefPtr client = m_client;
    return client && client->isRemote();
}

String InspectorFrontendHost::localizedStringsURL() const
{
    RefPtr client = m_client;
    return client ? client->localizedStringsURL() : String();
}

String InspectorFrontendHost::backendCommandsURL() const
{
    RefPtr client = m_client;
    return client ? client->backendCommandsURL() : String();
}

static String debuggableTypeToString(DebuggableType debuggableType)
{
    switch (debuggableType) {
    case DebuggableType::ITML:
        return "itml"_s;
    case DebuggableType::JavaScript:
        return "javascript"_s;
    case DebuggableType::Page:
        return "page"_s;
    case DebuggableType::ServiceWorker:
        return "service-worker"_s;
    case DebuggableType::WebPage:
        return "web-page"_s;
    case DebuggableType::WasmDebugger:
        return "wasm-debugger"_s;
    }

    ASSERT_NOT_REACHED();
    return String();
}

InspectorFrontendHost::DebuggableInfo InspectorFrontendHost::debuggableInfo() const
{
    RefPtr client = m_client;
    if (!client)
        return {debuggableTypeToString(DebuggableType::JavaScript), "Unknown"_s, "Unknown"_s, "Unknown"_s, false};

    return {
        debuggableTypeToString(client->debuggableType()),
        client->targetPlatformName(),
        client->targetBuildVersion(),
        client->targetProductVersion(),
        client->targetIsSimulator(),
    };
}

unsigned InspectorFrontendHost::inspectionLevel() const
{
    RefPtr client = m_client;
    return client ? client->inspectionLevel() : 1;
}

String InspectorFrontendHost::platform() const
{
#if PLATFORM(COCOA)
    return "mac"_s;
#elif OS(WINDOWS)
    return "windows"_s;
#elif OS(LINUX)
    return "linux"_s;
#elif OS(FREEBSD)
    return "freebsd"_s;
#elif OS(OPENBSD)
    return "openbsd"_s;
#else
    return "unknown"_s;
#endif
}

String InspectorFrontendHost::platformVersionName() const
{
#if PLATFORM(MAC) && __MAC_OS_X_VERSION_MIN_REQUIRED >= 260000
    return "tahoe"_s;
#else
    return emptyString();
#endif
}

void InspectorFrontendHost::copyText(const String& text)
{
    auto pageID = m_frontendPage ? m_frontendPage->mainFrame().pageID() : std::nullopt;
    Pasteboard::createForCopyAndPaste(PagePasteboardContext::create(WTF::move(pageID)))->writePlainText(text, Pasteboard::CannotSmartReplace);
}

void InspectorFrontendHost::killText(const String& text, bool shouldPrependToKillRing, bool shouldStartNewSequence)
{
    if (!m_frontendPage)
        return;

    RefPtr focusedOrMainFrame = m_frontendPage->focusController().focusedOrMainFrame();
    if (!focusedOrMainFrame)
        return;

    Ref editor = focusedOrMainFrame->editor();
    editor->setStartNewKillRingSequence(shouldStartNewSequence);
    Editor::KillRingInsertionMode insertionMode = shouldPrependToKillRing ? Editor::KillRingInsertionMode::PrependText : Editor::KillRingInsertionMode::AppendText;
    editor->addTextToKillRing(text, insertionMode);
}

void InspectorFrontendHost::openURLExternally(const String& url)
{
    if (WTF::isValidJavaScriptURL(url))
        return;

    if (RefPtr client = m_client)
        client->openURLExternally(url);
}

void InspectorFrontendHost::revealFileExternally(const String& path)
{
    if (!WTF::protocolIs(path, "file"_s))
        return;

    if (RefPtr client = m_client)
        client->revealFileExternally(path);
}

void InspectorFrontendHost::requestDisableSiteIsolation()
{
    if (RefPtr client = m_client)
        client->requestDisableSiteIsolation();
}

bool InspectorFrontendHost::canSave(SaveMode saveMode)
{
    if (RefPtr client = m_client)
        return client->canSave(saveMode);
    return false;
}

void InspectorFrontendHost::save(SaveMode mode, Vector<SaveData>&& saveDatas, bool forceSaveAs)
{
    if (RefPtr client = m_client)
        client->save(mode, WTF::move(saveDatas), forceSaveAs);
}

bool InspectorFrontendHost::canLoad()
{
    if (RefPtr client = m_client)
        return client->canLoad();
    return false;
}

void InspectorFrontendHost::load(const String& path, Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    RefPtr client = m_client;
    if (!client) {
        promise->reject(ExceptionCode::InvalidStateError);
        return;
    }

    client->load(path, [promise = WTF::move(promise)](const String& content) {
        if (!content)
            promise->reject(ExceptionCode::NotFoundError);
        else
            promise->resolve<IDLDOMString>(content);
    });
}

bool InspectorFrontendHost::canPickColorFromScreen()
{
    if (RefPtr client = m_client)
        return client->canPickColorFromScreen();
    return false;
}

void InspectorFrontendHost::pickColorFromScreen(Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    RefPtr client = m_client;
    if (!client) {
        promise->reject(ExceptionCode::InvalidStateError);
        return;
    }

    client->pickColorFromScreen([promise = WTF::move(promise)](const std::optional<WebCore::Color>& color) {
        if (!color) {
            promise->resolve();
            return;
        }

        String serializedColor;
        // FIXME: <webkit.org/b/241198> Inspector frontend should support all color function gamuts.
        if (color->colorSpace() != ColorSpaceName::SRGB && color->colorSpace() != ColorSpaceName::DisplayP3) {
            // DisplayP3 is the least-lossy format the frontend currently supports. This conversion will only be lossy
            // if the color space the system is providing colors in were to support a wider gamut than DisplayP3.
            auto colorForFrontend = color->toColorTypeLossy<DisplayP3<float>>();
            serializedColor = serializationForCSS(colorForFrontend);
        } else
            serializedColor = serializationForCSS(*color);

        promise->resolve<IDLDOMString>(serializedColor);
    });
}

void InspectorFrontendHost::sendMessageToBackend(const String& message)
{
    if (RefPtr client = m_client)
        client->sendMessageToBackend(message);
}

#if ENABLE(CONTEXT_MENUS)

static void populateContextMenu(Vector<InspectorFrontendHost::ContextMenuItem>&& items, ContextMenu& menu)
{
    for (auto& item : borrow(items)) {
        if (item.type == "separator"_s) {
            menu.appendItem({ ContextMenuItemType::Separator, ContextMenuItemTagNoAction, { } });
            continue;
        }

        if (item.type == "subMenu"_s && item.subItems) {
            ContextMenu subMenu;
            populateContextMenu(WTF::move(*item.subItems), subMenu);

            menu.appendItem({ ContextMenuItemType::Submenu, ContextMenuItemTagNoAction, item.label, &subMenu });
            continue;
        }

        auto type = item.type == "checkbox"_s ? ContextMenuItemType::CheckableAction : ContextMenuItemType::Action;
        auto action = static_cast<ContextMenuAction>(ContextMenuItemBaseCustomTag + item.id.value_or(0));
        ContextMenuItem menuItem = { type, action, item.label };
        if (item.enabled)
            menuItem.setEnabled(*item.enabled);
        if (item.checked)
            menuItem.setChecked(*item.checked);
        menu.appendItem(menuItem);
    }
}
#endif

void InspectorFrontendHost::showContextMenu(Event& event, Vector<ContextMenuItem>&& items)
{
#if ENABLE(CONTEXT_MENUS)
    // FIXME: What guarantees m_frontendPage is non-null?
    // FIXME: What guarantees globalObject's return value is non-null?
    ASSERT(m_frontendPage);
    RefPtr localMainFrame = m_frontendPage->localMainFrame();
    if (!localMainFrame)
        return;
    auto& globalObject = *protect(localMainFrame->script())->globalObject(debuggerWorldSingleton());
    auto value = globalObject.get(&globalObject, JSC::Identifiers::InspectorFrontendAPIAtom());
    ASSERT(value);
    ASSERT(value.isObject());
    auto* frontendAPIObject = asObject(value);

    ContextMenu menu;
    populateContextMenu(WTF::move(items), menu);

    Ref menuProvider = FrontendMenuProvider::create(this, &globalObject, frontendAPIObject, menu.items());
    m_menuProvider = menuProvider;
    protect(m_frontendPage->contextMenuController())->showContextMenu(event, menuProvider);
#else
    UNUSED_PARAM(event);
    UNUSED_PARAM(items);
#endif
}

void InspectorFrontendHost::dispatchEventAsContextMenuEvent(Event& event)
{
#if ENABLE(CONTEXT_MENUS) && USE(ACCESSIBILITY_CONTEXT_MENUS)
    if (!is<MouseEvent>(event))
        return;

    auto& mouseEvent = downcast<MouseEvent>(event);
    Ref frame = *downcast<Node>(mouseEvent.target())->document().frame();
    auto location = LayoutPoint(mouseEvent.absoluteLocation());
    if (RefPtr<LocalFrameView> view = frame->view()) {
        FloatBoxExtent insets = view->obscuredContentInsets();
        location.move(insets.left(), insets.top());
    }

    protect(m_frontendPage->contextMenuController())->showContextMenuAt(frame, roundedIntPoint(location));
#else
    UNUSED_PARAM(event);
#endif
}

bool InspectorFrontendHost::isUnderTest()
{
    RefPtr client = m_client;
    return client && client->isUnderTest();
}

void InspectorFrontendHost::unbufferedLog(const String& message)
{
    // This is used only for debugging inspector tests.
    SAFE_WTFLOGALWAYS("%s", message);
}

void InspectorFrontendHost::beep()
{
    SystemSoundManager::singleton().systemBeep();
}

void InspectorFrontendHost::inspectInspector()
{
    setAllowsInspectingInspector(true);

    if (m_frontendPage)
        protect(m_frontendPage->inspectorController())->show();
}

bool InspectorFrontendHost::isBeingInspected()
{
    if (!m_frontendPage)
        return false;

    PageInspectorController& inspectorController = m_frontendPage->inspectorController();
    return inspectorController.hasLocalFrontend() || inspectorController.hasRemoteFrontend();
}

void InspectorFrontendHost::setAllowsInspectingInspector(bool allow)
{
    if (!m_frontendPage)
        return;

    m_frontendPage->settings().setDeveloperExtrasEnabled(allow);
    if (RefPtr client = m_client)
        client->setInspectorPageDeveloperExtrasEnabled(m_frontendPage->settings().developerExtrasEnabled());
}

bool InspectorFrontendHost::engineeringSettingsAllowed()
{
    if (!m_frontendPage)
        return false;

    if (!m_frontendPage->settings().webInspectorEngineeringSettingsAllowed())
        return false;
#if PLATFORM(COCOA)
    static bool allowsInternalSecurityPolicies = os_variant_allows_internal_security_policies("com.apple.WebKit");
    if (!allowsInternalSecurityPolicies)
        return false;
#endif
    return true;
}

bool InspectorFrontendHost::supportsShowCertificate() const
{
    return m_frontendPage->settings().inspectorSupportsShowingCertificate();
}

bool InspectorFrontendHost::showCertificate(const String& serializedCertificate)
{
    RefPtr client = m_client;
    if (!client)
        return false;

    auto data = base64Decode(serializedCertificate);
    if (!data)
        return false;

    Borrow borrowedData { *data };
    WTF::Persistence::Decoder decoder(borrowedData->span());
    std::optional<CertificateInfo> certificateInfo;
    decoder >> certificateInfo;
    if (!certificateInfo)
        return false;

    if (certificateInfo->isEmpty())
        return false;

    client->showCertificate(*certificateInfo);
    return true;
}

bool InspectorFrontendHost::supportsDiagnosticLogging()
{
#if ENABLE(INSPECTOR_TELEMETRY)
    RefPtr client = m_client;
    return client && client->supportsDiagnosticLogging();
#else
    return false;
#endif
}

#if ENABLE(INSPECTOR_TELEMETRY)
bool InspectorFrontendHost::diagnosticLoggingAvailable()
{
    RefPtr client = m_client;
    return client && client->diagnosticLoggingAvailable();
}

static std::optional<DiagnosticLoggingClient::ValuePayload> valuePayloadFromJSONValue(Ref<JSON::Value>&& value)
{
    switch (value->type()) {
    case JSON::Value::Type::Array:
    case JSON::Value::Type::Null:
    case JSON::Value::Type::Object:
        ASSERT_NOT_REACHED();
        return std::nullopt;

    case JSON::Value::Type::Boolean:
        return DiagnosticLoggingClient::ValuePayload(value->asBoolean().value_or(false));

    case JSON::Value::Type::Double:
        return DiagnosticLoggingClient::ValuePayload(value->asDouble().value_or(0));

    case JSON::Value::Type::Integer:
        return DiagnosticLoggingClient::ValuePayload(static_cast<long long>(value->asInteger().value_or(0)));

    case JSON::Value::Type::String:
        return DiagnosticLoggingClient::ValuePayload(value->asString());
    }

    ASSERT_NOT_REACHED();
    return std::nullopt;
}

void InspectorFrontendHost::logDiagnosticEvent(const String& eventName, const String& payloadString)
{
    if (!supportsDiagnosticLogging())
        return;

    auto payloadValue = JSON::Value::parseJSON(payloadString);
    if (!payloadValue)
        return;

    auto payloadObject = payloadValue->asObject();
    if (!payloadObject)
        return;

    DiagnosticLoggingClient::ValueDictionary dictionary;
    for (auto& [key, value] : *payloadObject) {
        if (auto valuePayload = valuePayloadFromJSONValue(WTF::move(value)))
            dictionary.set(String { key.get() }, WTF::move(valuePayload.value()));
    }

    if (RefPtr client = m_client)
        client->logDiagnosticEvent(makeString("WebInspector."_s, eventName), dictionary);
}
#endif // ENABLE(INSPECTOR_TELEMETRY)

bool InspectorFrontendHost::supportsWebExtensions()
{
#if ENABLE(INSPECTOR_EXTENSIONS)
    RefPtr client = m_client;
    return client && client->supportsWebExtensions();
#else
    return false;
#endif
}

#if ENABLE(INSPECTOR_EXTENSIONS)
void InspectorFrontendHost::didShowExtensionTab(const String& extensionID, const String& extensionTabID, HTMLIFrameElement& extensionFrameElement)
{
    RefPtr client = m_client;
    if (!client)
        return;

    RefPtr frame = extensionFrameElement.contentFrame();
    if (!frame)
        return;

    client->didShowExtensionTab(extensionID, extensionTabID, frame->frameID());
}

void InspectorFrontendHost::didHideExtensionTab(const String& extensionID, const String& extensionTabID)
{
    RefPtr client = m_client;
    if (!client)
        return;
    
    client->didHideExtensionTab(extensionID, extensionTabID);
}

void InspectorFrontendHost::didNavigateExtensionTab(const String& extensionID, const String& extensionTabID, const String& newURLString)
{
    RefPtr client = m_client;
    if (!client)
        return;
    
    client->didNavigateExtensionTab(extensionID, extensionTabID, URL { newURLString.impl() });
}

void InspectorFrontendHost::inspectedPageDidNavigate(const String& newURLString)
{
    RefPtr client = m_client;
    if (!client)
        return;
    
    client->inspectedPageDidNavigate(URL { newURLString.impl() });
}

ExceptionOr<JSC::JSValue> InspectorFrontendHost::evaluateScriptInExtensionTab(HTMLIFrameElement& extensionFrameElement, const String& scriptSource)
{
    RefPtr frame = dynamicDowncast<LocalFrame>(extensionFrameElement.contentFrame());
    if (!frame)
        return Exception { ExceptionCode::InvalidStateError, "Unable to find global object for <iframe>"_s };

    CheckedRef script = frame->script();
    JSDOMGlobalObject* frameGlobalObject = script->globalObject(mainThreadNormalWorldSingleton());
    if (!frameGlobalObject)
        return Exception { ExceptionCode::InvalidStateError, "Unable to find global object for <iframe>"_s };

    JSC::SuspendExceptionScope scope(frameGlobalObject->vm());
    ValueOrException result = script->evaluateInWorld(ScriptSourceCode(scriptSource, JSC::SourceTaintedOrigin::Untainted), mainThreadNormalWorldSingleton());
    
    if (!result)
        return Exception { ExceptionCode::InvalidStateError, WTF::move(result.error().message) };

    return WTF::move(result.value());
}

#endif // ENABLE(INSPECTOR_EXTENSIONS)

String InspectorFrontendHost::getPath(const File& file) const
{
    return file.path();
}

float InspectorFrontendHost::getCurrentX(const CanvasRenderingContext2D& context) const
{
    return context.currentX();
}

float InspectorFrontendHost::getCurrentY(const CanvasRenderingContext2D& context) const
{
    return context.currentY();
}

Ref<Path2D> InspectorFrontendHost::getPath(const CanvasRenderingContext2D& context) const
{
    return context.getPath();
}

void InspectorFrontendHost::setPath(CanvasRenderingContext2D& context, Path2D& path) const
{
    context.setPath(path);
}

#if ENABLE(OFFSCREEN_CANVAS)

float InspectorFrontendHost::getCurrentX(const OffscreenCanvasRenderingContext2D& context) const
{
    return context.currentX();
}

float InspectorFrontendHost::getCurrentY(const OffscreenCanvasRenderingContext2D& context) const
{
    return context.currentY();
}

Ref<Path2D> InspectorFrontendHost::getPath(const OffscreenCanvasRenderingContext2D& context) const
{
    return context.getPath();
}

void InspectorFrontendHost::setPath(OffscreenCanvasRenderingContext2D& context, Path2D& path) const
{
    context.setPath(path);
}

#endif // ENABLE(OFFSCREEN_CANVAS)

} // namespace WebCore
