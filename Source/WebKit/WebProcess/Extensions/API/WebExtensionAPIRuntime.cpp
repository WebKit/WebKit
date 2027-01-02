/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Igalia S.L. All rights reserved.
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
#include "WebExtensionAPIRuntime.h"


#if ENABLE(WK_WEB_EXTENSIONS)

#include "Logging.h"
#include "MessageSenderInlines.h"
#include "WebExtensionAPIKeys.h"
#include "WebExtensionAPINamespace.h"
#include "WebExtensionAPIPort.h"
#include "WebExtensionConstants.h"
#include "WebExtensionContextMessages.h"
#include "WebExtensionControllerProxy.h"
#include "WebExtensionFrameIdentifierWebProcess.h"
#include "WebExtensionMessage.h"
#include "WebExtensionMessageSenderParameters.h"
#include "WebExtensionMessageTargetParameters.h"
#include "WebExtensionUtilities.h"
#include "WebExtensionUtilitiesWebProcess.h"
#include "WebFrame.h"
#include "WebPage.h"
#include "WebProcess.h"
#include <WebCore/LocalDOMWindow.h>
#include <WebCore/LocalFrameInlines.h>

namespace WebKit {

// Event listeners keep their callback and JS global object alive, and the global object owns the event objects.
// Clearing them when the window goes away breaks that cycle, so a navigated-away page's content script world can be collected.
class WebExtensionGlobalObjectObserver final : public RefCounted<WebExtensionGlobalObjectObserver>, public WebCore::LocalDOMWindowObserver {
public:
    static Ref<WebExtensionGlobalObjectObserver> create(WebCore::LocalDOMWindow& window, WebExtensionAPIRuntimeBase& runtime)
    {
        return adoptRef(*new WebExtensionGlobalObjectObserver(window, runtime));
    }

    ~WebExtensionGlobalObjectObserver()
    {
        if (RefPtr window = m_window)
            window->unregisterObserver(*this);
    }

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    WebExtensionGlobalObjectObserver(WebCore::LocalDOMWindow& window, WebExtensionAPIRuntimeBase& runtime)
        : m_window(window)
        , m_runtime(runtime)
    {
        window.registerObserver(*this);
    }

    void willDestroyGlobalObjectInCachedFrame() final { removeAllEventListeners(); }
    void willDestroyGlobalObjectInFrame() final { removeAllEventListeners(); }
    void willDetachGlobalObjectFromFrame() final { removeAllEventListeners(); }

    void removeAllEventListeners()
    {
        Ref protectedThis { *this };

        if (RefPtr runtime = m_runtime)
            runtime->removeAllEventListeners();
    }

    WeakPtr<WebCore::LocalDOMWindow, WebCore::WeakPtrImplWithEventTargetData> m_window;
    WeakPtr<WebExtensionAPIRuntimeBase> m_runtime;
};

WebExtensionAPIRuntimeBase::WebExtensionAPIRuntimeBase() = default;

WebExtensionAPIRuntimeBase::~WebExtensionAPIRuntimeBase() = default;

void WebExtensionAPIRuntimeBase::addEventWithListeners(WebExtensionAPIEvent& event)
{
    m_eventsWithListeners.add(event);
}

void WebExtensionAPIRuntimeBase::removeAllEventListeners()
{
    auto events = copyToVectorOf<Ref<WebExtensionAPIEvent>>(m_eventsWithListeners);
    m_eventsWithListeners.clear();

    for (Ref event : events)
        event->removeAllListeners();
}

void WebExtensionAPIRuntimeBase::removeAllEventListenersWhenDestroyed(WebCore::LocalDOMWindow& window)
{
    if (m_globalObjectObserver)
        return;

    m_globalObjectObserver = WebExtensionGlobalObjectObserver::create(window, *this);
}

static inline JSValueRef makeErrorValue(JSGlobalContextRef contextRef, const String& errorMessage)
{
    auto argument = JSValueMakeString(contextRef, toJSString(errorMessage).get());
    return JSObjectMakeError(contextRef, 1, &argument, 0);
}

bool shouldSkipFrameForRuntimeEvent(const WebExtensionMessageSenderParameters& senderParameters, const WebFrame& frame)
{
    RefPtr page = frame.page();
    if (!page || senderParameters.pageProxyIdentifier != page->webPageProxyIdentifier())
        return false;

    // Extension senders never send to listeners in their own page.
    // A web page sender can share its page with extension frames (e.g. an iframe in an offscreen document),
    // so only skip the sender's own frame.
    if (senderParameters.contentWorldType != WebExtensionContentWorldType::WebPage || !senderParameters.frameIdentifier)
        return true;

    return matchesFrame(*senderParameters.frameIdentifier, frame);
}

JSValueRef WebExtensionAPIRuntimeBase::reportError(const String& errorMessage, JSGlobalContextRef contextRef, NOESCAPE const Function<void()>& handler)
{
    ASSERT(!errorMessage.isEmpty());
    ASSERT(contextRef);

    RELEASE_LOG_ERROR(Extensions, "Runtime error reported: %" PUBLIC_LOG_STRING, errorMessage);

    auto result = Protected(contextRef, makeErrorValue(contextRef, errorMessage));

    m_lastErrorAccessed = false;
    m_lastError = result;

    String consoleErrorMessage = errorMessage;
    if (handler) {
        consoleErrorMessage = makeString("Unchecked runtime.lastError: "_s, errorMessage);
        handler();
    }

    if (!m_lastErrorAccessed) {
        // Log the error to the console if it wasn't checked in the callback.
        RefPtr consoleString = toJSString("console"_s);
        RefPtr errorString = toJSString("error"_s);
        JSObjectRef globalObject = JSContextGetGlobalObject(contextRef);
        JSObjectRef consoleObject = JSValueToObject(contextRef, JSObjectGetProperty(contextRef, globalObject, consoleString.get(), nullptr), nullptr);
        if (consoleObject) {
            JSValueRef consoleErrorFunction = JSObjectGetProperty(contextRef, consoleObject, errorString.get(), nullptr);

            callObjectWithArguments<1>(consoleErrorFunction, contextRef, { makeErrorValue(contextRef, consoleErrorMessage) });

            if (handler)
                RELEASE_LOG_DEBUG(Extensions, "Unchecked runtime.lastError");
        }
    }

    m_lastErrorAccessed = false;
    m_lastError = Protected<JSValueRef>();

    return result.get();
}

JSValueRef WebExtensionAPIRuntimeBase::reportError(const String& errorMessage, WebExtensionCallbackHandler& callback)
{
    return reportError(errorMessage, callback.globalContext(), [&]() {
        callback.call();
    });
}

bool WebExtensionAPIRuntime::parseConnectOptions(RefPtr<JSON::Value> options, std::optional<String>& name, bool& usesStructuredClone, const String& sourceKey, String& outExceptionString)
{
    if (!options)
        return true;

    if (!validateDictionary(options, sourceKey, { }, {
        { nameKey, JSON::Value::Type::String },
        { serializationKey, JSON::Value::Type::String }
    }, outExceptionString))
        return false;

    auto runtimeObject = options->asObject();
    if (!runtimeObject)
        return false;

    String nameString = runtimeObject->getString(nameKey);
    if (!nameString.isEmpty())
        name = nameString;

    return parseMessageSerializationOption(runtimeObject->getString(serializationKey), makeString(sourceKey, ".serialization"_s), usesStructuredClone, outExceptionString);
}

bool WebExtensionAPIRuntime::parseMessageSerialization(RefPtr<JSON::Value> options, bool& usesStructuredClone, const String& sourceKey, String& outExceptionString)
{
    if (!options)
        return true;

    if (!validateDictionary(options, sourceKey, { }, {
        { serializationKey, JSON::Value::Type::String }
    }, outExceptionString))
        return false;

    auto runtimeObject = options->asObject();
    if (!runtimeObject)
        return true;

    return parseMessageSerializationOption(runtimeObject->getString(serializationKey), makeString(sourceKey, ".serialization"_s), usesStructuredClone, outExceptionString);
}

bool WebExtensionAPIRuntime::isPropertyAllowed(const ASCIILiteral& name, WebPage* page)
{
    Ref extensionContext = this->extensionContext();
    if (extensionContext->isUnsupportedAPI(propertyPath(), name)) [[unlikely]]
        return false;

    if (name == "connectNative"_s || name == "sendNativeMessage"_s)
        return extensionContext->hasPermission("nativeMessaging"_s);

    // A service worker has no window or frame element to pass as the target.
    if (name == "getFrameId"_s || name == "getDocumentId"_s) {
        RefPtr corePage = page ? page->corePage() : nullptr;
        return !corePage || !corePage->isServiceWorkerPage();
    }

    ASSERT_NOT_REACHED();
    return false;
}

RefPtr<JSON::Object> WebExtensionAPIRuntime::getManifest()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/getManifest

    return protect(extensionContext())->manifest();
}

URL WebExtensionAPIRuntime::getURL(const String& resourcePath, String& outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/getURL

    return URL { extensionContext().baseURL(), resourcePath.impl() };
}

String WebExtensionAPIRuntime::getVersion()
{
    RefPtr manifest = protect(extensionContext())->manifest();
    return manifest ? manifest->getString(versionKey) : nullString();
}

String WebExtensionAPIRuntime::runtimeIdentifier()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/id

    return extensionContext().uniqueIdentifier();
}

void WebExtensionAPIRuntime::getPlatformInfo(Ref<WebExtensionCallbackHandler>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/getPlatformInfo

#if PLATFORM(MAC)
    static constexpr auto osValue = macKey;
#elif PLATFORM(IOS_FAMILY)
    static constexpr auto osValue = iosKey;
#else
    static constexpr auto osValue = "unknown"_s;
#endif

#if CPU(X86_64)
    static constexpr auto archValue = x86_64Key;
#elif CPU(ARM64)
    static constexpr auto archValue = arm64Key;
#else
    static constexpr auto archValue = "unknown"_s;
#endif

    auto globalContext = callback->globalContext();
    callback->call(fromObject(callback->globalContext(), {
        { "os"_s, Protected(globalContext, JSValueMakeString(globalContext, toJSString(osValue).get())) },
        { "arch"_s, Protected(globalContext, JSValueMakeString(globalContext, toJSString(archValue).get())) }
    }));
}

void WebExtensionAPIRuntime::getBackgroundPage(Ref<WebExtensionCallbackHandler>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/getBackgroundPage

    if (auto backgroundPage = extensionContext().backgroundPage()) {
        callback->call(toWindowObject(callback->globalContext(), *backgroundPage));
        return;
    }

#if PLATFORM(COCOA)
    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::RuntimeGetBackgroundPage(), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<std::optional<WebCore::PageIdentifier>, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error());
            return;
        }

        if (!result.value()) {
            callback->call(JSValueMakeNull(callback->globalContext()));
            return;
        }

        RefPtr page = WebProcess::singleton().webPage(result.value().value());
        if (!page) {
            callback->call(JSValueMakeNull(callback->globalContext()));
            return;
        }

        callback->call(toWindowObject(callback->globalContext(), *page));
    }, extensionContext().identifier());
#endif
}

double WebExtensionAPIRuntime::getFrameId(JSContextRef context, JSValueRef target, String& outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/getFrameId

    if (!target || !WebFrame::isWindowOrFrameElement(context, target)) {
        outExceptionString = toErrorString(nullString(), "target"_s, "is not a valid window or frame element"_s);
        return WebExtensionFrameConstants::None;
    }

    RefPtr frame = WebFrame::contentFrameForWindowOrFrameElement(context, target);
    if (!frame)
        return WebExtensionFrameConstants::None;

    return toWebAPI(toWebExtensionFrameIdentifier(*frame));
}

String WebExtensionAPIRuntime::getDocumentId(JSContextRef context, JSValueRef target, String& outExceptionString)
{
    // Documentation: https://github.com/w3c/webextensions/blob/main/proposals/runtime_get_document_id.md

    RefPtr frame = target ? WebFrame::contentFrameForWindowOrFrameElement(context, target) : nullptr;
    if (!frame) {
        outExceptionString = toErrorString(nullString(), "target"_s, "is not a valid window or frame element"_s);
        return String();
    }

    auto documentIdentifier = toDocumentIdentifier(*frame);
    if (!documentIdentifier) {
        outExceptionString = toErrorString(nullString(), nullString(), "an unexpected error occurred"_s);
        return String();
    }

    return documentIdentifier.value().toString();
}

void WebExtensionAPIRuntime::setUninstallURL(const URL&, Ref<WebExtensionCallbackHandler>&& callback)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/setUninstallURL

    // FIXME: rdar://58000001 Consider implementing runtime.setUninstallURL(), matching the behavior of other browsers.

    Ref { WTF::move(callback) }->call();
}

void WebExtensionAPIRuntime::openOptionsPage(Ref<WebExtensionCallbackHandler>&& callback)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/openOptionsPage

#if PLATFORM(COCOA)
    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::RuntimeOpenOptionsPage(), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error());
            return;
        }

        callback->call();
    }, extensionContext().identifier());
#endif
}

void WebExtensionAPIRuntime::reload()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/reload

#if PLATFORM(COCOA)
    WebProcess::singleton().send(Messages::WebExtensionContext::RuntimeReload(), extensionContext().identifier());
#endif
}

JSValueRef WebExtensionAPIRuntime::lastError()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/lastError

    m_lastErrorAccessed = true;

    return m_lastError.get();
}

JSValueRef WebExtensionAPIRuntime::onInstalledReason(JSContextRef context)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/OnInstalledReason

    return makeEnumObject(context, {
        { "INSTALL"_s, installKey },
        { "UPDATE"_s, updateKey },
        { "BROWSER_UPDATE"_s, browserUpdateKey },
    });
}

JSValueRef WebExtensionAPIRuntime::platformArch(JSContextRef context)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/PlatformArch

    return makeEnumObject(context, {
        { "ARM64"_s, arm64Key },
        { "X86_64"_s, x86_64Key },
    });
}

JSValueRef WebExtensionAPIRuntime::platformOS(JSContextRef context)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/PlatformOs

    return makeEnumObject(context, {
        { "MAC"_s, macKey },
        { "IOS"_s, iosKey },
    });
}

JSValueRef WebExtensionAPIRuntimeBase::messageSerialization(JSContextRef context)
{
    // Documentation: https://github.com/w3c/webextensions/issues/931

    return makeEnumObject(context, {
        { "JSON"_s, messageSerializationJSON },
        { "STRUCTURED_CLONE"_s, apiMessageSerializationStructuredClone },
    });
}

void WebExtensionAPIRuntime::sendMessage(WebPageProxyIdentifier webPageProxyIdentifier, WebFrame& frame, JSContextRef context, const String& extensionID, JSValueRef serializableMessage, RefPtr<JSON::Value> options, Ref<WebExtensionCallbackHandler>&& callback, String& outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/sendMessage

    bool usesStructuredClone = usesStructuredCloneMessageSerialization();
    if (!parseMessageSerialization(options, usesStructuredClone, "options"_s, outExceptionString))
        return;

    auto message = serializeMessage(context, serializableMessage, usesStructuredClone, outExceptionString);
    if (!message)
        return;

    if (message->length() > webExtensionMaxMessageLength) {
        outExceptionString = toErrorString(nullString(), "message"_s, "it exceeded the maximum allowed length"_s);
        return;
    }

    auto documentIdentifier = toDocumentIdentifier(frame);
    if (!documentIdentifier) {
        outExceptionString = toErrorString(nullString(), nullString(), "an unexpected error occured"_s);
        return;
    }

    WebExtensionMessageSenderParameters senderParameters {
        extensionContext().uniqueIdentifier(),
        std::nullopt, // tabParameters
        toWebExtensionFrameIdentifier(frame),
        webPageProxyIdentifier,
        contentWorldType(),
        frame.url(),
        documentIdentifier.value(),
        std::nullopt, // windowIdentifier
        usesStructuredClone,
    };

#if PLATFORM(COCOA)
    bool userGesture = WebCore::UserGestureIndicator::processingUserGesture();
    // The message keeps any Blob it references alive, so hold it until the receiver replies.
    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::RuntimeSendMessage(extensionID, *message, senderParameters, userGesture), [protectedThis = Ref { *this }, callback = WTF::move(callback), message = *message](std::expected<WebExtensionMessage, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error());
            return;
        }

        callback->call(result->toJSValue(callback->globalContext()));
    }, extensionContext().identifier());
#endif
}

RefPtr<WebExtensionAPIPort> WebExtensionAPIRuntime::connect(WebPageProxyIdentifier webPageProxyIdentifier, WebFrame& frame, JSContextRef context, const String& extensionID, RefPtr<JSON::Value> options, String& outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/connect

    auto documentIdentifier = toDocumentIdentifier(frame);
    if (!documentIdentifier) {
        outExceptionString = toErrorString(nullString(), nullString(), "an unexpected error occured"_s);
        return nullptr;
    }

    std::optional<String> name;
    bool usesStructuredClone = usesStructuredCloneMessageSerialization();
    if (!parseConnectOptions(options, name, usesStructuredClone, "options"_s, outExceptionString))
        return nullptr;

    String resolvedName = name.value_or(nullString());

    WebExtensionMessageSenderParameters senderParameters {
        extensionContext().uniqueIdentifier(),
        std::nullopt, // tabParameters
        toWebExtensionFrameIdentifier(frame),
        webPageProxyIdentifier,
        contentWorldType(),
        frame.url(),
        documentIdentifier.value(),
        std::nullopt, // windowIdentifier
        usesStructuredClone,
    };

    Ref port = WebExtensionAPIPort::create(*this, webPageProxyIdentifier, WebExtensionContentWorldType::Main, resolvedName);
    port->setUsesStructuredCloneMessageSerialization(usesStructuredClone);

#if PLATFORM(COCOA)
    bool userGesture = WebCore::UserGestureIndicator::processingUserGesture();
    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::RuntimeConnect(extensionID, port->channelIdentifier(), resolvedName, senderParameters, userGesture), [=, this, protectedThis = Ref { *this }, globalContext = JSRetainPtr { JSContextGetGlobalContext(context) }](std::expected<void, WebExtensionError>&& result) {
        if (result)
            return;

        port->setError(globalContext.get(), protect(runtime())->reportError(result.error(), globalContext.get()));
        port->fireDisconnectEventIfNeeded();
    }, extensionContext().identifier());
#endif

    return port;
}

void WebExtensionAPIRuntime::sendNativeMessage(WebFrame& frame, const String& applicationID, const String& messageJSON, Ref<WebExtensionCallbackHandler>&& callback)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/sendNativeMessage

#if PLATFORM(COCOA)
    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::RuntimeSendNativeMessage(applicationID, messageJSON), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<String, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error());
            return;
        }

        callback->call(fromJSON(callback->globalContext(), JSON::Value::parseJSON(result.value())));
    }, extensionContext().identifier());
#endif
}

RefPtr<WebExtensionAPIPort> WebExtensionAPIRuntime::connectNative(WebPageProxyIdentifier webPageProxyIdentifier, JSContextRef context, const String& applicationID)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/connectNative

    Ref port = WebExtensionAPIPort::create(*this, webPageProxyIdentifier, WebExtensionContentWorldType::Native, applicationID);

#if PLATFORM(COCOA)
    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::RuntimeConnectNative(applicationID, port->channelIdentifier(), webPageProxyIdentifier), [=, this, protectedThis = Ref { *this }, globalContext = JSRetainPtr { JSContextGetGlobalContext(context) }](std::expected<void, WebExtensionError>&& result) {
        if (result)
            return;

        port->setError(globalContext.get(), protect(runtime())->reportError(result.error(), globalContext.get()));
        port->fireDisconnectEventIfNeeded();
    }, extensionContext().identifier());
#endif

    return port;
}

void WebExtensionAPIWebPageRuntime::sendMessage(WebPage& page, WebFrame& frame, JSContextRef context, const String& extensionID, JSValueRef serializableMessage, RefPtr<JSON::Value> options, Ref<WebExtensionCallbackHandler>&& callback, String& outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/sendMessage

    // A web page has no manifest, so it sends JSON unless it asks for structured clone.
    bool usesStructuredClone = false;
    if (!WebExtensionAPIRuntime::parseMessageSerialization(options, usesStructuredClone, "options"_s, outExceptionString))
        return;

    auto message = serializeMessage(context, serializableMessage, usesStructuredClone, outExceptionString);
    if (!message)
        return;

    if (message->length() > webExtensionMaxMessageLength) {
        outExceptionString = toErrorString(nullString(), "message"_s, "it exceeded the maximum allowed length"_s);
        return;
    }

    auto documentIdentifier = toDocumentIdentifier(frame);
    if (!documentIdentifier) {
        outExceptionString = toErrorString(nullString(), nullString(), "an unexpected error occured"_s);
        return;
    }

    WebExtensionMessageSenderParameters senderParameters {
        std::nullopt, // unique identifer
        std::nullopt, // tabParameters
        toWebExtensionFrameIdentifier(frame),
        page.webPageProxyIdentifier(),
        WebExtensionContentWorldType::WebPage,
        frame.url(),
        documentIdentifier.value(),
        std::nullopt, // windowIdentifier
        usesStructuredClone,
    };

    RefPtr destinationExtensionContext = page.webExtensionControllerProxy()->extensionContext(extensionID);
    if (!destinationExtensionContext) {
        // Respond after a random delay to prevent the page from easily detecting if extensions are not installed.
        callAfterRandomDelay([callback = WTF::move(callback)]() {
            callback->call();
        });

        return;
    }

#if PLATFORM(COCOA)
    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::RuntimeWebPageSendMessage(extensionID, *message, senderParameters), [protectedThis = Ref { *this }, callback = WTF::move(callback), message = *message](std::expected<WebExtensionMessage, WebExtensionError>&& result) {
        if (!result) {
            callback->call();
            return;
        }

        callback->call(result->toJSValue(callback->globalContext()));
    }, destinationExtensionContext->identifier());
#endif
}

RefPtr<WebExtensionAPIPort> WebExtensionAPIWebPageRuntime::connect(WebPage& page, WebFrame& frame, JSContextRef context, const String& extensionID, RefPtr<JSON::Value> options, String& outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/connect

    std::optional<String> name;
    bool usesStructuredClone = false;
    if (!WebExtensionAPIRuntime::parseConnectOptions(options, name, usesStructuredClone, "options"_s, outExceptionString))
        return nullptr;

    auto documentIdentifier = toDocumentIdentifier(frame);
    if (!documentIdentifier) {
        outExceptionString = toErrorString(nullString(), nullString(), "an unexpected error occured"_s);
        return nullptr;
    }

    String resolvedName = name.value_or(nullString());

    WebExtensionMessageSenderParameters senderParameters {
        std::nullopt, // unique identifier
        std::nullopt, // tabParameters
        toWebExtensionFrameIdentifier(frame),
        page.webPageProxyIdentifier(),
        WebExtensionContentWorldType::WebPage,
        frame.url(),
        documentIdentifier.value(),
        std::nullopt, // windowIdentifier
        usesStructuredClone,
    };

    RefPtr destinationExtensionContext = page.webExtensionControllerProxy()->extensionContext(extensionID);
    if (!destinationExtensionContext) {
        // Return a port that cant send messages, and disconnect after a random delay to prevent the page from easily detecting if extensions are not installed.
        Ref port = WebExtensionAPIPort::create(*this, resolvedName);

        callAfterRandomDelay([=]() {
#if PLATFORM(COCOA)
            port->fireDisconnectEventIfNeeded();
#endif
        });

        return port;
    }

    Ref port = WebExtensionAPIPort::create(contentWorldType(), protect(runtime()), *destinationExtensionContext, page.webPageProxyIdentifier(), WebExtensionContentWorldType::Main, resolvedName);
    port->setUsesStructuredCloneMessageSerialization(usesStructuredClone);

#if PLATFORM(COCOA)
    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::RuntimeWebPageConnect(extensionID, port->channelIdentifier(), resolvedName, senderParameters), [=, this, protectedThis = Ref { *this }, globalContext = JSRetainPtr { JSContextGetGlobalContext(context) }](std::expected<void, WebExtensionError>&& result) {
        if (result)
            return;

        port->setError(globalContext.get(), protect(runtime())->reportError(result.error(), globalContext.get()));
        port->fireDisconnectEventIfNeeded();
    }, destinationExtensionContext->identifier());
#endif

    return port;
}

WebExtensionAPIEvent& WebExtensionAPIRuntime::onMessage() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/onMessage

    if (!m_onMessage)
        lazyInitialize(m_onMessage, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::RuntimeOnMessage));

    return *m_onMessage;
}

WebExtensionAPIEvent& WebExtensionAPIRuntime::onConnect() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/onConnect

    if (!m_onConnect)
        lazyInitialize(m_onConnect, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::RuntimeOnConnect));

    return *m_onConnect;
}

WebExtensionAPIEvent& WebExtensionAPIRuntime::onInstalled() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/onInstalled

    if (!m_onInstalled)
        lazyInitialize(m_onInstalled, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::RuntimeOnInstalled));

    return *m_onInstalled;
}

WebExtensionAPIEvent& WebExtensionAPIRuntime::onStartup() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/onStartup

    if (!m_onStartup)
        lazyInitialize(m_onStartup, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::RuntimeOnStartup));

    return *m_onStartup;
}

WebExtensionAPIEvent& WebExtensionAPIRuntime::onConnectExternal() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/onConnectExternal

    if (!m_onConnectExternal)
        lazyInitialize(m_onConnectExternal, WebExtensionAPIEvent::create(*this,  WebExtensionEventListenerType::RuntimeOnConnectExternal));

    return *m_onConnectExternal;
}

WebExtensionAPIEvent& WebExtensionAPIRuntime::onMessageExternal() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime/onMessageExternal

    if (!m_onMessageExternal)
        lazyInitialize(m_onMessageExternal, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::RuntimeOnMessageExternal));

    return *m_onMessageExternal;
}

bool WebExtensionContextProxy::matchesTarget(WebFrame& frame, const std::optional<WebExtensionMessageTargetParameters>& targetParameters)
{
    if (!targetParameters)
        return true;

    // Skip all pages / frames / documents that don't match the target parameters.
    auto& pageProxyIdentifier = targetParameters.value().pageProxyIdentifier;
    if (pageProxyIdentifier && pageProxyIdentifier != frame.page()->webPageProxyIdentifier())
        return false;

    auto& frameIdentifier = targetParameters.value().frameIdentifier;
    if (frameIdentifier && !matchesFrame(frameIdentifier.value(), frame))
        return false;

    if (auto& documentIdentifier = targetParameters.value().documentIdentifier) {
        auto frameDocumentIdentifier = toDocumentIdentifier(frame);
        if (!frameDocumentIdentifier)
            return false;

        if (documentIdentifier != frameDocumentIdentifier)
            return false;
    }

    return true;
}

void WebExtensionContextProxy::dispatchRuntimeMessageEvent(WebExtensionContentWorldType contentWorldType, const WebExtensionMessage& message, const std::optional<WebExtensionMessageTargetParameters>& targetParameters, const WebExtensionMessageSenderParameters& senderParameters, bool userGesture, CompletionHandler<void(std::optional<WebExtensionMessage>&& reply)>&& completionHandler)
{
    switch (contentWorldType) {
    case WebExtensionContentWorldType::Main:
#if ENABLE(INSPECTOR_EXTENSIONS)
    case WebExtensionContentWorldType::Inspector:
#endif
        internalDispatchRuntimeMessageEvent(contentWorldType, message, targetParameters, senderParameters, userGesture, WTF::move(completionHandler));
        return;

    case WebExtensionContentWorldType::ContentScript:
        internalDispatchRuntimeMessageEvent(contentWorldType, message, targetParameters, senderParameters, userGesture, WTF::move(completionHandler));
        return;

    case WebExtensionContentWorldType::Native:
    case WebExtensionContentWorldType::WebPage:
        ASSERT_NOT_REACHED();
        return;
    }
}

void WebExtensionContextProxy::internalDispatchRuntimeConnectEvent(WebExtensionContentWorldType contentWorldType, WebExtensionPortChannelIdentifier channelIdentifier, const String& name, const std::optional<WebExtensionMessageTargetParameters>& targetParameters, const WebExtensionMessageSenderParameters& senderParameters, bool userGesture, CompletionHandler<void(HashCountedSet<WebPageProxyIdentifier>&&)>&& completionHandler)
{
    if (!hasDOMWrapperWorld(contentWorldType)) {
        completionHandler({ });
        return;
    }

    HashCountedSet<WebPageProxyIdentifier> firedEventCounts;
    auto sourceContentWorldType = senderParameters.contentWorldType;

    enumerateFramesAndNamespaceObjects([&](auto& frame, auto& namespaceObject) {
        // Don't send the event to any listeners in the sender's page. A web page sender can share its page with
        // extension frames (e.g. an iframe in an offscreen document), so only skip the sender's own frame for those.
        if (shouldSkipFrameForRuntimeEvent(senderParameters, frame))
            return;

        // Skip all frames that don't match the target parameters.
        if (!matchesTarget(frame, targetParameters))
            return;

        const WebExtensionAPIEvent::ListenerVector listeners = [&] {
            if (sourceContentWorldType == WebExtensionContentWorldType::WebPage)
                return protect(namespaceObject.runtime())->onConnectExternal().listeners();
            return protect(namespaceObject.runtime())->onConnect().listeners();
        }();

        if (listeners.isEmpty())
            return;

        auto globalContext = frame.jsContextForWorld(toDOMWrapperWorld(contentWorldType));
        if (!globalContext)
            return;

        firedEventCounts.add(frame.page()->webPageProxyIdentifier(), listeners.size());

        std::optional<WebCore::UserGestureIndicator> gestureIndicator;
        if (userGesture) {
            RefPtr coreFrame = frame.coreLocalFrame();
            gestureIndicator.emplace(WebCore::IsProcessingUserGesture::Yes, protect(coreFrame ? coreFrame->document() : nullptr));
        }

        for (auto& listener : listeners) {
            Ref port = WebExtensionAPIPort::create(namespaceObject, frame.page()->webPageProxyIdentifier(), sourceContentWorldType, channelIdentifier, name, senderParameters);
            listener->call(toJS(globalContext, port.ptr()));
        }
    }, toDOMWrapperWorld(contentWorldType));

    completionHandler(WTF::move(firedEventCounts));
}

void WebExtensionContextProxy::dispatchRuntimeConnectEvent(WebExtensionContentWorldType contentWorldType, WebExtensionPortChannelIdentifier channelIdentifier, const String& name, const std::optional<WebExtensionMessageTargetParameters>& targetParameters, const WebExtensionMessageSenderParameters& senderParameters, bool userGesture, CompletionHandler<void(HashCountedSet<WebPageProxyIdentifier>&&)>&& completionHandler)
{
    switch (contentWorldType) {
    case WebExtensionContentWorldType::Main:
#if ENABLE(INSPECTOR_EXTENSIONS)
    case WebExtensionContentWorldType::Inspector:
#endif
        internalDispatchRuntimeConnectEvent(contentWorldType, channelIdentifier, name, targetParameters, senderParameters, userGesture, WTF::move(completionHandler));
        return;

    case WebExtensionContentWorldType::ContentScript:
        internalDispatchRuntimeConnectEvent(contentWorldType, channelIdentifier, name, targetParameters, senderParameters, userGesture, WTF::move(completionHandler));
        return;

    case WebExtensionContentWorldType::Native:
    case WebExtensionContentWorldType::WebPage:
        ASSERT_NOT_REACHED();
        return;
    }
}

inline String toWebAPI(WebExtensionContextInstallReason installReason)
{
    switch (installReason) {
    case WebExtensionContextInstallReason::None:
        ASSERT_NOT_REACHED();
        return nullString();

    case WebExtensionContextInstallReason::ExtensionInstall:
        return installKey;

    case WebExtensionContextInstallReason::ExtensionUpdate:
        return updateKey;

    case WebExtensionContextInstallReason::BrowserUpdate:
        return browserUpdateKey;
    }

    ASSERT_NOT_REACHED();
    return nullString();
}

void WebExtensionContextProxy::dispatchRuntimeInstalledEvent(WebExtensionContextInstallReason installReason, const String& previousVersion)
{
    Ref<JSON::Object> details = JSON::Object::create();

    details->setString(reasonKey, toWebAPI(installReason).impl());

    if (installReason == WebExtensionContextInstallReason::ExtensionUpdate)
        details->setString(previousVersionKey, previousVersion.impl());

    enumerateNamespaceObjects([&](auto& namespaceObject) {
        protect(protect(namespaceObject.runtime())->onInstalled())->invokeListenersWithJSONArgument(details->toJSONString());
    });
}

void WebExtensionContextProxy::dispatchRuntimeStartupEvent()
{
    enumerateNamespaceObjects([&](auto& namespaceObject) {
        protect(protect(namespaceObject.runtime())->onStartup())->invokeListeners();
    });
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
