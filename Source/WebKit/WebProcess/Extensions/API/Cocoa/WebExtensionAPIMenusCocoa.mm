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
#import "WebExtensionAPIMenus.h"
#import "WebExtensionAPIKeys.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#import "CocoaHelpers.h"
#import "Logging.h"
#import "MessageSenderInlines.h"
#import "WebExtensionAPIAction.h"
#import "WebExtensionAPINamespace.h"
#import "WebExtensionAPITabs.h"
#import "WebExtensionContextMessages.h"
#import "WebExtensionContextProxy.h"
#import "WebExtensionMenuItemContextParameters.h"
#import "WebExtensionMenuItemParameters.h"
#import "WebExtensionTabParameters.h"
#import "WebExtensionUtilities.h"
#import "WebFrame.h"
#import "WebProcess.h"
#import <WebCore/LocalFrameInlines.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>

#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
// FIXME: <https://webkit.org/b/300927> Deprecate `icon_variants` key.
#endif

namespace WebKit {

static id toMenuIdentifierWebAPI(StringImpl* identifier)
{
    bool validNumber;
    double number = toDouble(identifier, &validNumber);
    if (validNumber)
        return @(number);
    return createNSString(identifier).autorelease();
}

SUPPRESS_NODELETE NSDictionary *WebExtensionAPIMenus::contextType()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/menus/ContextType

    static NSDictionary *types = @{
        @"ALL": allKey,
        @"PAGE": pageKey,
        @"FRAME": frameKey,
        @"SELECTION": selectionKey,
        @"LINK": linkKey,
        @"EDITABLE": editableKey,
        @"IMAGE": imageKey,
        @"VIDEO": videoKey,
        @"AUDIO": audioKey,
        @"ACTION": actionKey,
        @"BROWSER_ACTION": browserActionKey,
        @"PAGE_ACTION": pageActionKey,
        @"TAB": tabKey,
    };

    return types;
}

SUPPRESS_NODELETE NSDictionary *WebExtensionAPIMenus::itemType()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/menus/ItemType

    static NSDictionary *types = @{
        @"NORMAL": normalKey,
        @"CHECKBOX": checkboxKey,
        @"RADIO": radioKey,
        @"SEPARATOR": separatorKey,
    };

    return types;
}

bool WebExtensionAPIMenus::parseCreateAndUpdateProperties(ForUpdate forUpdate, NSDictionary *properties, const URL& baseURL, std::optional<WebExtensionMenuItemParameters>& outParameters, RefPtr<WebExtensionCallbackHandler>& outClickCallback, NSString **outExceptionString)
{
    static NSArray<NSString *> *requiredKeys = @[
        titleKey,
    ];

    static NSDictionary<NSString *, id> *types = @{
        checkedKey: @YES.class,
        commandKey: NSString.class,
        contextsKey: @[ NSString.class ],
        documentURLPatternsKey: @[ NSString.class ],
        enabledKey: @YES.class,
        iconsKey: [NSOrderedSet orderedSetWithObjects:NSString.class, NSDictionary.class, NSNull.class, nil],
#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
        iconVariantsKey: [NSOrderedSet orderedSetWithObjects:@[ NSDictionary.class ], NSNull.class, nil],
        deprecatedIconVariantsKey: [NSOrderedSet orderedSetWithObjects:@[ NSDictionary.class ], NSNull.class, nil],
#endif
        idKey: [NSOrderedSet orderedSetWithObjects:NSString.class, NSNumber.class, nil],
        onclickKey: JSValue.class,
        parentIdKey: [NSOrderedSet orderedSetWithObjects:NSString.class, NSNumber.class, nil],
        targetURLPatternsKey: @[ NSString.class ],
        titleKey: NSString.class,
        @"type": NSString.class,
        visibleKey: @YES.class,
    };

    bool isSeparator = [objectForKey<NSString>(properties, @"type") isEqualToString:separatorKey];
    if (!validateDictionary(properties, @"properties", isSeparator || forUpdate == ForUpdate::Yes ? nil : requiredKeys, types, outExceptionString))
        return false;

    WebExtensionMenuItemParameters parameters;

    if (NSString *type = properties[@"type"]) {
        if ([type isEqualToString:normalKey])
            parameters.type = WebExtensionMenuItemType::Normal;
        else if ([type isEqualToString:checkboxKey])
            parameters.type = WebExtensionMenuItemType::Checkbox;
        else if ([type isEqualToString:radioKey])
            parameters.type = WebExtensionMenuItemType::Radio;
        else if ([type isEqualToString:separatorKey])
            parameters.type = WebExtensionMenuItemType::Separator;
        else {
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(@"type").get(), StringImpl::create(@"it must specify either 'normal', 'checkbox', 'radio', or 'separator'").get())).autorelease();
            return false;
        }
    }

    if (NSArray *contexts = properties[contextsKey]) {
        static NeverDestroyed<HashMap<RefPtr<StringImpl>, WebExtensionMenuItemContextType>> typeMap = HashMap<RefPtr<StringImpl>, WebExtensionMenuItemContextType> {
            { "action"_s, WebExtensionMenuItemContextType::Action },
            { "audio"_s, WebExtensionMenuItemContextType::Audio },
            { "browser_action"_s, WebExtensionMenuItemContextType::Action },
            { "editable"_s, WebExtensionMenuItemContextType::Editable },
            { "frame"_s, WebExtensionMenuItemContextType::Frame },
            { "image"_s, WebExtensionMenuItemContextType::Image },
            { "link"_s, WebExtensionMenuItemContextType::Link },
            { "page"_s, WebExtensionMenuItemContextType::Page },
            { "page_action"_s, WebExtensionMenuItemContextType::Action },
            { "selection"_s, WebExtensionMenuItemContextType::Selection },
            { "tab"_s, WebExtensionMenuItemContextType::Tab },
            { "video"_s, WebExtensionMenuItemContextType::Video },
        };

        parameters.contexts = OptionSet<WebExtensionMenuItemContextType> { };

        for (NSString *context in contexts) {
            if ([context isEqualToString:allKey]) {
                parameters.contexts = allWebExtensionMenuItemContextTypes();
                break;
            }

            if (!typeMap.get().contains(StringImpl::create(context).get())) {
                // Don't error on unknown contexts, to allow different values that we don't support from other browsers.
                continue;
            }

            RefPtr extensionContext = this->extensionContext();
            if ([context isEqualToString:@"action"] && !extensionContext->supportsManifestVersion(3)) {
                *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(contextsKey).get(), makeString("'"_s, StringImpl::create(context), "' is not a valid context"_s))).autorelease();
                return false;
            }

            if (([context isEqualToString:@"browser_action"] || [context isEqualToString:@"page_action"]) && extensionContext->supportsManifestVersion(3)) {
                *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(contextsKey).get(), makeString("'"_s, StringImpl::create(context), "' is not a valid context"_s))).autorelease();
                return false;
            }

            parameters.contexts.value().add(typeMap.get().get(StringImpl::create(context).get()));
        }
    }

    if (NSArray *documentPatterns = properties[documentURLPatternsKey]) {
        for (NSString *patternString in documentPatterns) {
            auto pattern = WebExtensionMatchPattern::getOrCreate(StringImpl::create(patternString).get());
            if (!pattern || !pattern->isSupported()) {
                *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(documentURLPatternsKey).get(), makeString("'"_s, StringImpl::create(patternString), "' is not a valid pattern"_s))).autorelease();
                return false;
            }
        }

        parameters.documentURLPatterns = makeVector<RefPtr<StringImpl>>(documentPatterns);
    }

    if (NSArray *targetPatterns = properties[targetURLPatternsKey]) {
        for (NSString *patternString in targetPatterns) {
            auto pattern = WebExtensionMatchPattern::getOrCreate(StringImpl::create(patternString).get());

            // Any valid pattern is allowed, not just supported schemes.
            if (!pattern || !pattern->isValid()) {
                *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(targetURLPatternsKey).get(), makeString("'"_s, StringImpl::create(patternString), "' is not a valid pattern"_s))).autorelease();
                return false;
            }
        }

        parameters.targetURLPatterns = makeVector<RefPtr<StringImpl>>(targetPatterns);
    }

    if (NSString *identifier = objectForKey<NSString>(properties, idKey, false)) {
        if (!identifier.length) {
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(idKey).get(), StringImpl::create(@"it must not be empty").get())).autorelease();
            return false;
        }

        parameters.identifier = StringImpl::create(identifier);
    } else if (NSNumber *identifier = objectForKey<NSNumber>(properties, idKey))
        parameters.identifier = StringImpl::create(identifier.stringValue);

    if (NSString *parentIdentifier = objectForKey<NSString>(properties, parentIdKey, false)) {
        if (!parentIdentifier.length) {
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(parentIdKey).get(), StringImpl::create(@"it must not be empty").get())).autorelease();
            return false;
        }

        parameters.parentIdentifier = StringImpl::create(parentIdentifier);
    } else if (NSNumber *parentIdentifier = objectForKey<NSNumber>(properties, parentIdKey))
        parameters.parentIdentifier = StringImpl::create(parentIdentifier.stringValue);

    if (NSString *title = properties[titleKey]) {
        if (!title.length && parameters.type != WebExtensionMenuItemType::Separator) {
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(titleKey).get(), StringImpl::create(@"it must not be empty").get())).autorelease();
            return false;
        }

        parameters.title = StringImpl::create(title);
    }

    if (JSValue *clickCallback = properties[onclickKey]) {
        if (!isFunction(clickCallback.context.JSGlobalContextRef, clickCallback.JSValueRef)) {
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(onclickKey).get(), StringImpl::create(@"it must be a function").get())).autorelease();
            return false;
        }

        outClickCallback = WebExtensionCallbackHandler::create(clickCallback.context.JSGlobalContextRef, JSValueToObject(clickCallback.context.JSGlobalContextRef, clickCallback.JSValueRef, nullptr), protect(runtime()));
    }

    NSDictionary *iconDictionary;

    if (auto *iconPath = objectForKey<NSString>(properties, iconsKey))
        iconDictionary = @{ @"16": WebExtensionAPIAction::parseIconPath(iconPath, baseURL) };

    if (auto *iconPaths = objectForKey<NSDictionary>(properties, iconsKey)) {
        iconDictionary = WebExtensionAPIAction::parseIconPathsDictionary(iconPaths, baseURL, false, iconsKey, outExceptionString);
        if (!iconDictionary)
            return false;
    }

#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
    auto *usedIconVariantsKey = properties[iconVariantsKey] ? iconVariantsKey : deprecatedIconVariantsKey;
    NSArray *iconVariants;
    if (auto *variants = objectForKey<NSArray>(properties, usedIconVariantsKey, false)) {
        iconVariants = WebExtensionAPIAction::parseIconVariants(variants, baseURL, usedIconVariantsKey, outExceptionString);
        if (!iconVariants)
            return false;
    }

    // Icon variants takes precedence over the old icons key, even if empty.
    if (iconVariants || iconDictionary.count)
        parameters.iconsJSON = StringImpl::create(encodeJSONString(iconVariants ?: iconDictionary, JSONOptions::FragmentsAllowed));
#else
    if (iconDictionary.count)
        parameters.iconsJSON = encodeJSONString(iconDictionary);
#endif

    // An explicit null icon variants or icons will clear the current icon.
#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
    if (properties[usedIconVariantsKey] && objectForKey<NSNull>(properties, usedIconVariantsKey))
        parameters.iconsJSON = emptyString();
    else
#endif
    if (properties[iconsKey] && objectForKey<NSNull>(properties, iconsKey))
        parameters.iconsJSON = emptyString();

    if (NSString *command = properties[commandKey]) {
        if (!command.length) {
            *outExceptionString = createNSString(toErrorString(nullString(), StringImpl::create(commandKey).get(), StringImpl::create(@"it must not be empty").get())).autorelease();
            return false;
        }

        parameters.command = StringImpl::create(command);
    }

    if (NSNumber *checked = properties[checkedKey])
        parameters.checked = checked.boolValue;

    if (NSNumber *enabled = properties[enabledKey])
        parameters.enabled = enabled.boolValue;

    if (NSNumber *visible = properties[visibleKey])
        parameters.visible = visible.boolValue;

    outParameters = parameters;

    return true;
}

id WebExtensionAPIMenus::createMenu(WebPage& page, WebFrame& frame, NSDictionary *properties, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/menus/create

    m_frameIdentifier = frame.frameID();

    std::optional<WebExtensionMenuItemParameters> parameters;
    RefPtr<WebExtensionCallbackHandler> clickCallback;
    if (!parseCreateAndUpdateProperties(ForUpdate::No, properties, frame.url(), parameters, clickCallback, outExceptionString))
        return nil;

    if (isEmpty(parameters.value().identifier))
        parameters.value().identifier = createVersion4UUIDString();

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::MenusCreate(parameters.value()), [this, protectedThis = Ref { *this }, callback = WTF::move(callback), clickCallback = WTF::move(clickCallback), identifier = parameters.value().identifier](std::expected<void, WebExtensionError>&& result) mutable {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        if (clickCallback) {
            if (m_clickHandlerMap.isEmpty())
                WebProcess::singleton().send(Messages::WebExtensionContext::AddListener(*m_frameIdentifier, WebExtensionEventListenerType::MenusOnClicked, contentWorldType()), extensionContext().identifier());

            m_clickHandlerMap.set(identifier, clickCallback.releaseNonNull());
        }

        callback->call();
    }, extensionContext().identifier());

    return toMenuIdentifierWebAPI(parameters.value().identifier);
}

void WebExtensionAPIMenus::update(WebPage& page, WebFrame& frame, id identifier, NSDictionary *properties, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/menus/update

    m_frameIdentifier = frame.frameID();

    if (!validateObject(dynamic_objc_cast<NSObject>(identifier), @"identifier", [NSOrderedSet orderedSetWithObjects:NSString.class, NSNumber.class, nil], outExceptionString))
        return;

    std::optional<WebExtensionMenuItemParameters> parameters;
    RefPtr<WebExtensionCallbackHandler> clickCallback;
    if (!parseCreateAndUpdateProperties(ForUpdate::Yes, properties, frame.url(), parameters, clickCallback, outExceptionString))
        return;

    NSString *identifierString;
    if (NSNumber *identifierNumber = dynamic_objc_cast<NSNumber>(identifier))
        identifierString = identifierNumber.stringValue;
    else
        identifierString = dynamic_objc_cast<NSString>(identifier);

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::MenusUpdate(StringImpl::create(identifierString).get(), parameters.value()), [this, protectedThis = Ref { *this }, callback = WTF::move(callback), clickCallback = WTF::move(clickCallback), newIdentifier = parameters.value().identifier, oldIdentifier = RefPtr<StringImpl>(StringImpl::create(identifierString))](std::expected<void, WebExtensionError>&& result) mutable {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        if (isEmpty(newIdentifier))
            newIdentifier = oldIdentifier;

        if (!equal(oldIdentifier, newIdentifier) || clickCallback) {
            if (clickCallback)
                m_clickHandlerMap.remove(oldIdentifier);
            else
                clickCallback = m_clickHandlerMap.take(oldIdentifier);

            if (clickCallback) {
                if (m_clickHandlerMap.isEmpty())
                    WebProcess::singleton().send(Messages::WebExtensionContext::AddListener(*m_frameIdentifier, WebExtensionEventListenerType::MenusOnClicked, contentWorldType()), extensionContext().identifier());

                m_clickHandlerMap.set(newIdentifier, clickCallback.releaseNonNull());
            }
        }

        callback->call();
    }, extensionContext().identifier());
}

void WebExtensionAPIMenus::remove(id identifier, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/menus/remove

    if (!validateObject(dynamic_objc_cast<NSObject>(identifier), @"identifier", [NSOrderedSet orderedSetWithObjects:NSString.class, NSNumber.class, nil], outExceptionString))
        return;

    NSString *identifierString;
    if (NSNumber *identifierNumber = dynamic_objc_cast<NSNumber>(identifier))
        identifierString = identifierNumber.stringValue;
    else
        identifierString = dynamic_objc_cast<NSString>(identifier);

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::MenusRemove(StringImpl::create(identifierString).get()), [this, protectedThis = Ref { *this }, callback = WTF::move(callback), identifier = RefPtr<StringImpl>(StringImpl::create(identifierString))](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        if (m_clickHandlerMap.remove(identifier) && m_clickHandlerMap.isEmpty())
            WebProcess::singleton().send(Messages::WebExtensionContext::RemoveListener(*m_frameIdentifier, WebExtensionEventListenerType::MenusOnClicked, contentWorldType(), 1), extensionContext().identifier());

        callback->call();
    }, extensionContext().identifier());
}

void WebExtensionAPIMenus::removeAll(Ref<WebExtensionCallbackHandler>&& callback)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/menus/removeAll

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::MenusRemoveAll(), [this, protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().get());
            return;
        }

        if (!m_clickHandlerMap.isEmpty()) {
            m_clickHandlerMap.clear();

            WebProcess::singleton().send(Messages::WebExtensionContext::RemoveListener(*m_frameIdentifier, WebExtensionEventListenerType::MenusOnClicked, contentWorldType(), 1), extensionContext().identifier());
        }

        callback->call();
    }, extensionContext().identifier());
}

WebExtensionAPIEvent& WebExtensionAPIMenus::onClicked() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/menus/onClicked

    if (!m_onClicked)
        lazyInitialize(m_onClicked, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::MenusOnClicked));

    return *m_onClicked;
}

void WebExtensionContextProxy::dispatchMenusClickedEvent(const WebExtensionMenuItemParameters& menuItemParameters, bool wasChecked, const WebExtensionMenuItemContextParameters& contextParameters, const std::optional<WebExtensionTabParameters>& tabParameters)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/menus/onClicked

    ASSERT(menuItemParameters.type);

    auto *info = [NSMutableDictionary dictionary];

    info[menuItemIDKey] = toMenuIdentifierWebAPI(menuItemParameters.identifier);

    if (menuItemParameters.parentIdentifier)
        info[parentMenuItemIDKey] = toMenuIdentifierWebAPI(menuItemParameters.parentIdentifier.value());

    if (isCheckedType(menuItemParameters.type.value())) {
        info[checkedKey] = @(menuItemParameters.checked.value_or(false));
        info[wasCheckedKey] = @(wasChecked);
    }

    if (contextParameters.selectionString)
        info[selectionTextKey] = createNSString(contextParameters.selectionString).get();

    if (!contextParameters.sourceURL.isNull()) {
        info[srcURLKey] = createNSString(contextParameters.sourceURL.string()).get();

        if (contextParameters.types.contains(WebExtensionMenuItemContextType::Audio))
            info[mediaTypeKey] = audioKey;
        else if (contextParameters.types.contains(WebExtensionMenuItemContextType::Image))
            info[mediaTypeKey] = imageKey;
        else if (contextParameters.types.contains(WebExtensionMenuItemContextType::Video))
            info[mediaTypeKey] = videoKey;
    }

    if (!contextParameters.linkURL.isNull())
        info[linkURLKey] = createNSString(contextParameters.linkURL.string()).get();

    if (contextParameters.linkText)
        info[linkTextKey] = createNSString(contextParameters.linkText).get();

    if (contextParameters.frameIdentifier && !contextParameters.frameURL.isNull()) {
        info[editableKey] = @(contextParameters.editable);
        info[frameIDKey] = @(toWebAPI(contextParameters.frameIdentifier.value()));

        if (isMainFrame(contextParameters.frameIdentifier))
            info[pageURLKey] = createNSString(contextParameters.frameURL.string()).get();
        else
            info[@"frameUrl"] = createNSString(contextParameters.frameURL.string()).get();
    }

    auto *tab = tabParameters ? toWebAPI(tabParameters.value()) : nil;

    enumerateFramesAndNamespaceObjects([&](auto& frame, auto& namespaceObject) {
        RefPtr coreFrame = frame.coreLocalFrame();
        WebCore::UserGestureIndicator gestureIndicator(WebCore::IsProcessingUserGesture::Yes, protect(coreFrame ? coreFrame->document() : nullptr));

        if (RefPtr clickHandler = namespaceObject.menus().clickHandlers().get(menuItemParameters.identifier))
            clickHandler->call(toJSValueRef(clickHandler->globalContext(), info), toJSValueRef(clickHandler->globalContext(), tab));

        protect(protect(namespaceObject.menus())->onClicked())->invokeListenersWithArgument(info, tab);
    });
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
