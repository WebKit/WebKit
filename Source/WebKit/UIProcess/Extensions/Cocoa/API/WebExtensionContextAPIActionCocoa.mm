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
#import "WebExtensionContext.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#import "CocoaHelpers.h"
#import "WebExtensionAction.h"
#import "WebExtensionContextProxyMessages.h"
#import "WebExtensionUtilities.h"

#import <wtf/Borrow.h>

namespace WebKit {

static std::optional<String> invalidIconPathMessage(WebExtensionContext& context, const String& path)
{
    if (path.startsWith("data:"_s)) {
        if (protect(context.extension())->iconForPath(path))
            return std::nullopt;
        return "the data URL is not a valid image"_s;
    }

    if (path.startsWith("symbol:"_s)) {
        if (protect(context.extension())->iconForPath(path))
            return std::nullopt;
        return makeString("\""_s, path, "\" is not a known symbol"_s);
    }

    if (context.hasResource(path))
        return std::nullopt;

    return makeString("\""_s, path, "\" was not found in the extension"_s);
}

static void collectIconPaths(const JSON::Object& object, Vector<String>& paths)
{
    for (auto key : object.keys()) {
        String path = object.getString(key);
        if (!path.isEmpty())
            paths.append(path);
    }
}

static std::expected<Ref<WebExtensionAction>, WebExtensionError> getActionWithIdentifiers(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, WebExtensionContext& context, NSString *apiName)
{
    if (windowIdentifier) {
        RefPtr window = context.getWindow(windowIdentifier.value());
        if (!window)
            return toWebExtensionError(apiName, nullString(), @"window not found");

        return context.getAction(window.get());
    }

    if (tabIdentifier) {
        RefPtr tab = context.getTab(tabIdentifier.value());
        if (!tab)
            return toWebExtensionError(apiName, nullString(), @"tab not found");

        return context.getAction(tab.get());
    }

    return Ref { context.defaultAction() };
}

static std::expected<Ref<WebExtensionAction>, WebExtensionError> getOrCreateActionWithIdentifiers(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, WebExtensionContext& context, NSString *apiName)
{
    if (windowIdentifier) {
        RefPtr window = context.getWindow(windowIdentifier.value());
        if (!window)
            return toWebExtensionError(apiName, nullString(), @"window not found");

        return context.getOrCreateAction(window.get());
    }

    if (tabIdentifier) {
        RefPtr tab = context.getTab(tabIdentifier.value());
        if (!tab)
            return toWebExtensionError(apiName, nullString(), @"tab not found");

        return context.getOrCreateAction(tab.get());
    }

    return Ref { context.defaultAction() };
}

bool WebExtensionContext::isActionMessageAllowed(IPC::Decoder& message)
{
    Ref extension = *m_extension;
    return isLoadedAndPrivilegedMessage(message) && (extension->hasAction() || extension->hasBrowserAction() || extension->hasPageAction());
}

void WebExtensionContext::actionGetTitle(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, CompletionHandler<void(std::expected<String, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"action.getTitle()";

    auto action = getActionWithIdentifiers(windowIdentifier, tabIdentifier, *this, apiName);
    if (!action) {
        completionHandler(makeUnexpected(action.error()));
        return;
    }

    completionHandler(Ref { action.value() }->label(WebExtensionAction::FallbackWhenEmpty::No));
}

void WebExtensionContext::actionSetTitle(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, const String& title, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"action.setTitle()";

    auto action = getOrCreateActionWithIdentifiers(windowIdentifier, tabIdentifier, *this, apiName);
    if (!action) {
        completionHandler(makeUnexpected(action.error()));
        return;
    }

    Ref { action.value() }->setLabel(title);

    completionHandler({ });
}

void WebExtensionContext::actionSetIcon(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, const String& iconsJSON, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"action.setIcon()";

    auto action = getOrCreateActionWithIdentifiers(windowIdentifier, tabIdentifier, *this, apiName);
    if (!action) {
        completionHandler(makeUnexpected(action.error()));
        return;
    }

    RefPtr parsedIcons = JSON::Value::parseJSON(iconsJSON) ?: JSON::Value::null();

    Vector<String> iconPaths;
    if (RefPtr object = parsedIcons->asObject())
        collectIconPaths(*object, iconPaths);
    else if (RefPtr array = parsedIcons->asArray()) {
        for (Ref variant : *array) {
            if (RefPtr variantObject = variant->asObject())
                collectIconPaths(*variantObject, iconPaths);
        }
    }

    for (auto& iconPath : borrow(iconPaths)) {
        if (auto message = invalidIconPathMessage(*this, iconPath)) {
            completionHandler(toWebExtensionError(apiName, @"path", message.value()));
            return;
        }
    }

    Ref webExtensionAction = action.value();

    if (RefPtr object = parsedIcons->asObject())
        webExtensionAction->setIcons(object);
#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
    else if (RefPtr array = parsedIcons->asArray())
        webExtensionAction->setIconVariants(array);
#endif
    else {
        webExtensionAction->setIcons(nullptr);
#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
        webExtensionAction->setIconVariants(nullptr);
#endif
    }

    completionHandler({ });
}

void WebExtensionContext::actionGetPopup(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, CompletionHandler<void(std::expected<String, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"action.getPopup()";

    auto action = getActionWithIdentifiers(windowIdentifier, tabIdentifier, *this, apiName);
    if (!action) {
        completionHandler(makeUnexpected(action.error()));
        return;
    }

    auto popupPath = Ref { action.value() }->popupPath();
    if (popupPath.isEmpty()) {
        completionHandler(String { });
        return;
    }

    completionHandler(URL { baseURL(), popupPath.impl() }.string());
}

void WebExtensionContext::actionSetPopup(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, const String& popupPath, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"action.setPopup()";

    auto action = getOrCreateActionWithIdentifiers(windowIdentifier, tabIdentifier, *this, apiName);
    if (!action) {
        completionHandler(makeUnexpected(action.error()));
        return;
    }

    if (!popupPath.isEmpty() && !isURLForThisExtension(URL { baseURL(), popupPath.impl() })) {
        completionHandler(toWebExtensionError(apiName, @"popup", @"it must be a resource within the extension"));
        return;
    }

    if (!popupPath.isEmpty() && !hasResource(popupPath)) {
        completionHandler(toWebExtensionError(apiName, @"popup", makeString("\""_s, popupPath, "\" was not found in the extension"_s)));
        return;
    }

    Ref { action.value() }->setPopupPath(popupPath);

    completionHandler({ });
}

void WebExtensionContext::actionOpenPopup(WebPageProxyIdentifier identifier, std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"action.openPopup()";

    if (!protect(defaultAction())->canProgrammaticallyPresentPopup()) {
        completionHandler(toWebExtensionError(apiName, nullString(), @"it is not implemented"));
        return;
    }

    if (extensionController()->isShowingActionPopup()) {
        completionHandler(toWebExtensionError(apiName, nullString(), @"another popup is already open"));
        return;
    }

    RefPtr<WebExtensionWindow> window;
    RefPtr<WebExtensionTab> tab;

    if (windowIdentifier) {
        window = getWindow(windowIdentifier.value());
        if (!window) {
            completionHandler(toWebExtensionError(apiName, nullString(), @"window not found"));
            return;
        }

        tab = window->activeTab();
        if (!tab) {
            completionHandler(toWebExtensionError(apiName, nullString(), @"active tab not found in window"));
            return;
        }
    }

    if (tabIdentifier) {
        tab = getTab(tabIdentifier.value());
        if (!tab) {
            completionHandler(toWebExtensionError(apiName, nullString(), @"tab not found"));
            return;
        }
    }

    if (!tab) {
        window = frontmostWindow();
        if (!window) {
            completionHandler(toWebExtensionError(apiName, nullString(), @"no windows open"));
            return;
        }

        tab = window->activeTab();
        if (!tab) {
            completionHandler(toWebExtensionError(apiName, nullString(), @"active tab not found in window"));
            return;
        }
    }

    if (getOrCreateAction(tab.get())->presentsPopup())
        performAction(tab.get(), UserTriggered::No);

    completionHandler({ });
}

void WebExtensionContext::actionGetBadgeText(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, CompletionHandler<void(std::expected<String, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"action.getBadgeText()";

    auto action = getActionWithIdentifiers(windowIdentifier, tabIdentifier, *this, apiName);
    if (!action) {
        completionHandler(makeUnexpected(action.error()));
        return;
    }

    completionHandler(Ref { action.value() }->badgeText());
}

void WebExtensionContext::actionSetBadgeText(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, const String& text, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"action.setBadgeText()";

    auto action = getOrCreateActionWithIdentifiers(windowIdentifier, tabIdentifier, *this, apiName);
    if (!action) {
        completionHandler(makeUnexpected(action.error()));
        return;
    }

    Ref { action.value() }->setBadgeText(text);

    completionHandler({ });
}

void WebExtensionContext::actionGetEnabled(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, CompletionHandler<void(std::expected<bool, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"action.isEnabled()";

    auto action = getActionWithIdentifiers(windowIdentifier, tabIdentifier, *this, apiName);
    if (!action) {
        completionHandler(makeUnexpected(action.error()));
        return;
    }

    completionHandler(Ref { action.value() }->isEnabled());
}

void WebExtensionContext::actionSetEnabled(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier, bool enabled, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    auto action = getOrCreateActionWithIdentifiers(windowIdentifier, tabIdentifier, *this, enabled ? @"action.enable()" : @"action.disable()");
    if (!action) {
        completionHandler(makeUnexpected(action.error()));
        return;
    }

    Ref { action.value() }->setEnabled(enabled);

    completionHandler({ });
}

#if PLATFORM(MAC)
static std::optional<WebExtensionClickButton> clickButton(NSEvent *event)
{
    // NSEvent only reports buttonNumber for other mouse buttons.
    switch (event.type) {
    case NSEventTypeLeftMouseDown:
    case NSEventTypeLeftMouseUp:
        return WebExtensionClickButton::Primary;
    case NSEventTypeRightMouseDown:
    case NSEventTypeRightMouseUp:
        return WebExtensionClickButton::Secondary;
    case NSEventTypeOtherMouseDown:
    case NSEventTypeOtherMouseUp:
        return event.buttonNumber == 2 ? std::optional(WebExtensionClickButton::Middle) : std::nullopt;
    default:
        return std::nullopt;
    }
}
#endif

void WebExtensionContext::fireActionClickedEventIfNeeded(WebExtensionTab* tab)
{
    // Only a mouse click reports modifiers and a button. Other triggers, such as a command, report none.
    OptionSet<WebExtensionClickModifier> modifiers;
    auto button = WebExtensionClickButton::Primary;

#if PLATFORM(MAC)
    if (NSEvent *event = NSApp.currentEvent; event) {
        if (auto clickedButton = clickButton(event)) {
            button = *clickedButton;

            auto flags = OptionSet<WebExtension::ModifierFlags>::fromRaw(event.modifierFlags) & WebExtension::allModifierFlags();
            if (flags.contains(WebExtension::ModifierFlags::Shift))
                modifiers.add(WebExtensionClickModifier::Shift);
            if (flags.contains(WebExtension::ModifierFlags::Option))
                modifiers.add(WebExtensionClickModifier::Option);
            if (flags.contains(WebExtension::ModifierFlags::Command))
                modifiers.add(WebExtensionClickModifier::Command);
            if (flags.contains(WebExtension::ModifierFlags::Control))
                modifiers.add(WebExtensionClickModifier::Control);
        }
    }
#endif

    constexpr auto type = WebExtensionEventListenerType::ActionOnClicked;
    wakeUpBackgroundContentIfNecessaryToFireEvents({ type }, [=, this, protectedThis = Ref { *this }, tab = RefPtr { tab }] {
        sendToProcessesForEvent(type, Messages::WebExtensionContextProxy::DispatchActionClickedEvent(tab ? std::optional(tab->parameters()) : std::nullopt, modifiers, button));
    });
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
