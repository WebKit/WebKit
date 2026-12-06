/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#if !__has_feature(objc_arc)
#error This file requires ARC. Add the "-fobjc-arc" compiler flag for this file.
#endif

#import "config.h"
#import "WebExtensionAPIWindows.h"
#import "WebExtensionAPIKeys.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#import "CocoaHelpers.h"
#import "Logging.h"
#import "MessageSenderInlines.h"
#import "WebExtensionAPINamespace.h"
#import "WebExtensionAPITabs.h"
#import "WebExtensionAPIWindowsEvent.h"
#import "WebExtensionContextMessages.h"
#import "WebExtensionContextProxy.h"
#import "WebExtensionUtilities.h"
#import "WebExtensionWindowIdentifier.h"
#import "WebProcess.h"
#import <wtf/Borrow.h>

namespace WebKit {

NODELETE static inline NSString *toWebAPI(WebExtensionWindow::State state)
{
    switch (state) {
    case WebExtensionWindow::State::Normal:
        return normalKey;

    case WebExtensionWindow::State::Minimized:
        return minimizedKey;

    case WebExtensionWindow::State::Maximized:
        return maximizedKey;

    case WebExtensionWindow::State::Fullscreen:
        return fullscreenKey;
    }
}

NODELETE static inline NSString *toWebAPI(WebExtensionWindow::Type type)
{
    switch (type) {
    case WebExtensionWindow::Type::Normal:
        return normalKey;

    case WebExtensionWindow::Type::Popup:
        return popupKey;
    }
}

static NSDictionary *toWebAPI(const WebExtensionWindowParameters& parameters)
{
    ASSERT(parameters.identifier);
    ASSERT(parameters.state);
    ASSERT(parameters.type);
    ASSERT(parameters.focused);
    ASSERT(parameters.privateBrowsing);

    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/Window

    NSMutableDictionary *result = [@{
        idKey: @(toWebAPI(parameters.identifier.value())),
        stateKey: toWebAPI(parameters.state.value()),
        typeKey: toWebAPI(parameters.type.value()),
        focusedKey: @(parameters.focused.value()),
        incognitoKey: @(parameters.privateBrowsing.value()),
        alwaysOnTopKey: @NO
    } mutableCopy];

    if (parameters.frame) {
        CGRect frame = parameters.frame.value().toCG();
        [result addEntriesFromDictionary:@{
            topKey: @(frame.origin.y),
            leftKey: @(frame.origin.x),
            widthKey: @(frame.size.width),
            heightKey: @(frame.size.height),
        }];
    }

    if (parameters.tabs) {
        NSMutableArray *tabs = [[NSMutableArray alloc] initWithCapacity:parameters.tabs.value().size()];

        for (auto& tab : borrow(parameters.tabs.value()))
            [tabs addObject:toWebAPI(tab)];

        result[tabsKey] = [tabs copy];
    }

    return [result copy];
}

static inline std::optional<WebExtensionWindow::Type> toTypeImpl(NSString *type)
{
    if (!type)
        return std::nullopt;

    if ([type isEqualToString:normalKey])
        return WebExtensionWindow::Type::Normal;

    if ([type isEqualToString:popupKey])
        return WebExtensionWindow::Type::Popup;

    RELEASE_LOG_ERROR(Extensions, "Unknown window type: %{private}@", type);
    return std::nullopt;
}

static inline std::optional<WebExtensionWindow::State> toStateImpl(NSString *state)
{
    if (!state)
        return std::nullopt;

    if ([state isEqualToString:normalKey])
        return WebExtensionWindow::State::Normal;

    if ([state isEqualToString:minimizedKey])
        return WebExtensionWindow::State::Minimized;

    if ([state isEqualToString:maximizedKey])
        return WebExtensionWindow::State::Maximized;

    if ([state isEqualToString:fullscreenKey])
        return WebExtensionWindow::State::Fullscreen;

    RELEASE_LOG_DEBUG(Extensions, "Unknown window state: %{private}@", state);
    return std::nullopt;
}

SUPPRESS_NODELETE NSDictionary *WebExtensionAPIWindows::createType()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/CreateType

    static NSDictionary *types = @{
        @"NORMAL": normalKey,
        @"POPUP": popupKey,
    };

    return types;
}

SUPPRESS_NODELETE NSDictionary *WebExtensionAPIWindows::windowState()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/WindowState

    static NSDictionary *states = @{
        @"NORMAL": normalKey,
        @"MINIMIZED": minimizedKey,
        @"MAXIMIZED": maximizedKey,
        @"FULLSCREEN": fullscreenKey,
    };

    return states;
}

SUPPRESS_NODELETE NSDictionary *WebExtensionAPIWindows::windowType()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/WindowType

    static NSDictionary *types = @{
        @"NORMAL": normalKey,
        @"POPUP": popupKey,
    };

    return types;
}

bool WebExtensionAPIWindows::parsePopulateTabs(NSDictionary *options, PopulateTabs& populate, NSString *sourceKey, NSString **outExceptionString)
{
    static NSDictionary<NSString *, id> *types = @{
        populateKey: @YES.class,
    };

    if (!validateDictionary(options, sourceKey, nil, types, outExceptionString))
        return false;

    populate = objectForKey<NSNumber>(options, populateKey).boolValue ? PopulateTabs::Yes : PopulateTabs::No;

    return true;
}

bool WebExtensionAPIWindows::parseWindowTypesFilter(NSDictionary *options, OptionSet<WindowTypeFilter>& windowTypeFilter, NSString *sourceKey, NSString **outExceptionString)
{
    // All windows match by default.
    windowTypeFilter = allWebExtensionWindowTypeFilters();

    static NSDictionary<NSString *, id> *types = @{
        windowTypesKey: @[ NSString.class ],
    };

    if (!validateDictionary(options, sourceKey, nil, types, outExceptionString))
        return false;

    NSArray<NSString *> *windowTypes = objectForKey<NSArray>(options, windowTypesKey, false, NSString.class);
    if (!windowTypes)
        return true;

    if (![windowTypes containsObject:normalKey])
        windowTypeFilter.remove(WindowTypeFilter::Normal);

    if (![windowTypes containsObject:popupKey])
        windowTypeFilter.remove(WindowTypeFilter::Popup);

    if (!windowTypeFilter) {
        *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(windowTypesKey).get(), StringImpl::create(@"it must specify either 'normal', 'popup', or both.").get())).autorelease();
        return false;
    }

    return true;
}

bool WebExtensionAPIWindows::parseWindowTypeFilter(NSString *windowType, OptionSet<WindowTypeFilter>& windowTypeFilter, NSString *sourceKey, NSString **outExceptionString)
{
    if ([windowType isEqualToString:normalKey])
        windowTypeFilter.add(WindowTypeFilter::Normal);
    else if ([windowType isEqualToString:popupKey])
        windowTypeFilter.add(WindowTypeFilter::Popup);

    if (!windowTypeFilter) {
        *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(sourceKey).get(), StringImpl::create(@"it must specify either 'normal' or 'popup'").get())).autorelease();
        return false;
    }

    return true;
}

bool WebExtensionAPIWindows::parseWindowGetOptions(NSDictionary *options, PopulateTabs& populate, OptionSet<WindowTypeFilter>& filter, NSString *sourceKey, NSString **outExceptionString)
{
    if (!parsePopulateTabs(options, populate, sourceKey, outExceptionString))
        return false;

    if (!parseWindowTypesFilter(options, filter, sourceKey, outExceptionString))
        return false;

    return true;
}

bool WebExtensionAPIWindows::parseWindowCreateOptions(NSDictionary *options, WebExtensionWindowParameters& parameters, NSString *sourceKey, NSString **outExceptionString)
{
    if (!parseWindowUpdateOptions(options, parameters, sourceKey, outExceptionString))
        return false;

    static NSDictionary<NSString *, id> *types = @{
        typeKey: NSString.class,
        incognitoKey: @YES.class,
        urlKey: [NSOrderedSet orderedSetWithObjects:NSString.class, @[ NSString.class ], nil],
        tabIdKey: NSNumber.class,
    };

    if (!validateDictionary(options, sourceKey, nil, types, outExceptionString))
        return false;

    if (NSString *type = objectForKey<NSString>(options, typeKey))
        parameters.type = toTypeImpl(type);

    if (NSNumber *incognito = objectForKey<NSNumber>(options, incognitoKey))
        parameters.privateBrowsing = incognito.boolValue;

    if (NSString *url = objectForKey<NSString>(options, urlKey, true)) {
        WebExtensionTabParameters tabParameters;
        tabParameters.url = URL { extensionContext().baseURL(), StringImpl::create(url).get() };

        if (!tabParameters.url.value().isValid()) {
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(urlKey).get(), makeString("'"_s, StringImpl::create(url), "' is not a valid URL"_s))).autorelease();
            return false;
        }

        parameters.tabs = { WTF::move(tabParameters) };
    } else if (NSArray *urls = objectForKey<NSArray>(options, urlKey, true)) {
        Vector<WebExtensionTabParameters> tabs(ReserveCapacityTag { }, urls.count);

        for (NSString *url in urls) {
            WebExtensionTabParameters tabParameters;
            tabParameters.url = URL { extensionContext().baseURL(), StringImpl::create(url).get() };

            if (!tabParameters.url.value().isValid()) {
                *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(urlKey).get(), makeString("'"_s, StringImpl::create(url), "' is not a valid URL"_s))).autorelease();
                return false;
            }

            tabs.append(WTF::move(tabParameters));
        }

        parameters.tabs = WTF::move(tabs);
    }

    if (auto tabIdentifier = toWebExtensionTabIdentifier(objectForKey<NSNumber>(options, tabIdKey).doubleValue); tabIdentifier && !isNone(tabIdentifier)) {
        if (!parameters.tabs)
            parameters.tabs = Vector<WebExtensionTabParameters> { };

        WebExtensionTabParameters tabParameters;
        tabParameters.identifier = tabIdentifier;
        parameters.tabs.value().append(WTF::move(tabParameters));
    }

    return true;
}

bool WebExtensionAPIWindows::parseWindowUpdateOptions(NSDictionary *options, WebExtensionWindowParameters& parameters, NSString *sourceKey, NSString **outExceptionString)
{
    static NSDictionary<NSString *, id> *types = @{
        stateKey: NSString.class,
        focusedKey: @YES.class,
        topKey: NSNumber.class,
        leftKey: NSNumber.class,
        widthKey: NSNumber.class,
        heightKey: NSNumber.class,
    };

    if (!validateDictionary(options, sourceKey, nil, types, outExceptionString))
        return false;

    if (NSString *state = objectForKey<NSString>(options, stateKey, true)) {
        parameters.state = toStateImpl(state);

        if (!parameters.state) {
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(stateKey).get(), StringImpl::create(@"it must specify 'normal', 'minimized', 'maximized', or 'fullscreen'").get())).autorelease();
            return false;
        }
    }

    if (NSNumber *focused = objectForKey<NSNumber>(options, focusedKey))
        parameters.focused = focused.boolValue;

    NSNumber *left = objectForKey<NSNumber>(options, leftKey);
    NSNumber *top = objectForKey<NSNumber>(options, topKey);
    NSNumber *width = objectForKey<NSNumber>(options, widthKey);
    NSNumber *height = objectForKey<NSNumber>(options, heightKey);

    if (left || top || width || height) {
        if (parameters.state && parameters.state.value() != WebExtensionWindow::State::Normal) {
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(sourceKey).get(), StringImpl::create(@"when 'top', 'left', 'width', or 'height' are specified, 'state' must specify 'normal'.").get())).autorelease();
            return false;
        }

        static constexpr CGFloat NaN = std::numeric_limits<CGFloat>::quiet_NaN();

        CGRect frame;
        frame.origin.x = left ? left.doubleValue : NaN;
        frame.origin.y = top ? top.doubleValue : NaN;
        frame.size.width = width ? width.doubleValue : NaN;
        frame.size.height = height ? height.doubleValue : NaN;
        parameters.frame = frame;
    }

    return true;
}

bool isValid(std::optional<WebExtensionWindowIdentifier> identifier, NSString **outExceptionString)
{
    if (!isValid(identifier)) [[unlikely]] {
        if (isNone(identifier))
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(@"windowId").get(), StringImpl::create(@"'windows.WINDOW_ID_NONE' is not allowed").get())).autorelease();
        else if (identifier)
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(@"windowId").get(), makeString("'"_s, identifier.value().toUInt64(), "' is not a window identifier"_s))).autorelease();
        else
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(@"windowId").get(), StringImpl::create(@"it is not a window identifier").get())).autorelease();
        return false;
    }

    return true;
}

bool WebExtensionAPIWindows::isPropertyAllowed(const ASCIILiteral& name, WebPage*)
{
    if (protect(extensionContext())->isUnsupportedAPI(propertyPath(), name)) [[unlikely]]
        return false;

#if PLATFORM(MAC)
    return true;
#else
    // Opening, closing, and updating a window in not supported on iOS, iPadOS, or visionOS.
    static NeverDestroyed<HashSet<RefPtr<AtomStringImpl>>> unsupported { HashSet { "create"_atom, "remove"_atom, "update"_atom } };
    return !unsupported.get().contains(AtomStringImpl::add(name).ptr());
#endif
}

void WebExtensionAPIWindows::createWindow(NSDictionary *data, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/create

    WebExtensionWindowParameters parameters;
    if (!parseWindowCreateOptions(data, parameters, @"info", outExceptionString))
        return;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::WindowsCreate(WTF::move(parameters)), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<std::optional<WebExtensionWindowParameters>, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        callback->call(toJSValueRef(callback->globalContext(), toWebAPI(result.value())));
    }, extensionContext().identifier());
}

void WebExtensionAPIWindows::get(WebPageProxyIdentifier webPageProxyIdentifier, double windowID, NSDictionary *info, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/get

    auto windowIdentifer = toWebExtensionWindowIdentifier(windowID);
    if (!isValid(windowIdentifer, outExceptionString))
        return;

    PopulateTabs populate;
    OptionSet<WindowTypeFilter> filter;
    if (!parseWindowGetOptions(info, populate, filter, @"info", outExceptionString))
        return;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::WindowsGet(webPageProxyIdentifier, windowIdentifer.value(), filter, populate), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<WebExtensionWindowParameters, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        callback->call(toJSValueRef(callback->globalContext(), toWebAPI(result.value())));
    }, extensionContext().identifier());
}

void WebExtensionAPIWindows::getCurrent(WebPageProxyIdentifier webPageProxyIdentifier, NSDictionary *info, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/getCurrent

    PopulateTabs populate;
    OptionSet<WindowTypeFilter> filter;
    if (!parseWindowGetOptions(info, populate, filter, @"info", outExceptionString))
        return;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::WindowsGet(webPageProxyIdentifier, WebExtensionWindowConstants::CurrentIdentifier, filter, populate), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<WebExtensionWindowParameters, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        callback->call(toJSValueRef(callback->globalContext(), toWebAPI(result.value())));
    }, extensionContext().identifier());
}

void WebExtensionAPIWindows::getLastFocused(NSDictionary *info, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/getLastFocused

    PopulateTabs populate;
    OptionSet<WindowTypeFilter> filter;
    if (!parseWindowGetOptions(info, populate, filter, @"info", outExceptionString))
        return;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::WindowsGetLastFocused(filter, populate), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<WebExtensionWindowParameters, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        callback->call(toJSValueRef(callback->globalContext(), toWebAPI(result.value())));
    }, extensionContext().identifier());
}

void WebExtensionAPIWindows::getAll(NSDictionary *info, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/getAll

    PopulateTabs populate;
    OptionSet<WindowTypeFilter> filter;
    if (!parseWindowGetOptions(info, populate, filter, @"info", outExceptionString))
        return;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::WindowsGetAll(filter, populate), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<Vector<WebExtensionWindowParameters>, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        callback->call(toJSValueRef(callback->globalContext(), toWebAPI(result.value())));
    }, extensionContext().identifier());
}

void WebExtensionAPIWindows::update(double windowID, NSDictionary *info, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/update

    auto windowIdentifer = toWebExtensionWindowIdentifier(windowID);
    if (!isValid(windowIdentifer, outExceptionString))
        return;

    WebExtensionWindowParameters parameters;
    if (!parseWindowUpdateOptions(info, parameters, @"properties", outExceptionString))
        return;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::WindowsUpdate(windowIdentifer.value(), WTF::move(parameters)), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<WebExtensionWindowParameters, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        callback->call(toJSValueRef(callback->globalContext(), toWebAPI(result.value())));
    }, extensionContext().identifier());
}

void WebExtensionAPIWindows::remove(double windowID, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/remove

    auto windowIdentifer = toWebExtensionWindowIdentifier(windowID);
    if (!isValid(windowIdentifer, outExceptionString))
        return;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::WindowsRemove(windowIdentifer.value()), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        callback->call();
    }, extensionContext().identifier());
}

WebExtensionAPIWindowsEvent& WebExtensionAPIWindows::onCreated() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/onCreated

    if (!m_onCreated)
        lazyInitialize(m_onCreated, WebExtensionAPIWindowsEvent::create(*this, WebExtensionEventListenerType::WindowsOnCreated));

    return *m_onCreated;
}

WebExtensionAPIWindowsEvent& WebExtensionAPIWindows::onRemoved() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/onRemoved

    if (!m_onRemoved)
        lazyInitialize(m_onRemoved, WebExtensionAPIWindowsEvent::create(*this, WebExtensionEventListenerType::WindowsOnRemoved));

    return *m_onRemoved;
}

WebExtensionAPIWindowsEvent& WebExtensionAPIWindows::onFocusChanged() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/onFocusChanged

    if (!m_onFocusChanged)
        lazyInitialize(m_onFocusChanged, WebExtensionAPIWindowsEvent::create(*this, WebExtensionEventListenerType::WindowsOnFocusChanged));

    return *m_onFocusChanged;
}

NODELETE inline OptionSet<WebExtensionWindowTypeFilter> toWindowTypeFilter(WebExtensionWindow::Type type)
{
    switch (type) {
    case WebExtensionWindow::Type::Normal:
        return WebExtensionWindowTypeFilter::Normal;

    case WebExtensionWindow::Type::Popup:
        return WebExtensionWindowTypeFilter::Popup;
    }
}

void WebExtensionContextProxy::dispatchWindowsEvent(WebExtensionEventListenerType type, const std::optional<WebExtensionWindowParameters>& windowParameters)
{
    auto filter = windowParameters ? toWindowTypeFilter(windowParameters.value().type.value()) : allWebExtensionWindowTypeFilters();

    enumerateNamespaceObjects([&](auto& namespaceObject) {
        Ref windowsObject = namespaceObject.windows();

        switch (type) {
        case WebExtensionEventListenerType::WindowsOnCreated:
            // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/onCreated
            ASSERT(windowParameters);
            protect(windowsObject->onCreated())->invokeListenersWithArgument(toWebAPI(windowParameters), filter);
            break;

        case WebExtensionEventListenerType::WindowsOnFocusChanged:
            // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/onFocusChanged
            ASSERT(!windowParameters || windowParameters.value().identifier);
            protect(windowsObject->onFocusChanged())->invokeListenersWithArgument(@(toWebAPI(windowParameters ? windowParameters.value().identifier.value() : WebExtensionWindowConstants::NoneIdentifier)), filter);
            break;

        case WebExtensionEventListenerType::WindowsOnRemoved:
            // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows/onRemoved
            ASSERT(windowParameters && windowParameters.value().identifier);
            protect(windowsObject->onRemoved())->invokeListenersWithArgument(@(toWebAPI(windowParameters.value().identifier.value())), filter);
            break;

        default:
            ASSERT_NOT_REACHED();
            break;
        }
    });
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
