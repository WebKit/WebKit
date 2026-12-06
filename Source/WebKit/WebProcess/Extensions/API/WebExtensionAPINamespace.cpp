/*
 * Copyright (C) 2022-2026 Apple Inc. All rights reserved.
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
#include "WebExtensionAPINamespace.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#include "WebExtensionControllerProxy.h"
#include "WebExtensionPermission.h"

#if ENABLE(INSPECTOR_EXTENSIONS) || ENABLE(WK_WEB_EXTENSIONS_SIDEBAR) ||  ENABLE(WK_WEB_EXTENSIONS_BOOKMARKS) || ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
#include "WebPage.h"
#include <WebCore/Page.h>
#include <WebCore/Settings.h>
#endif

namespace WebKit {

static bool doesDictionaryExist(RefPtr<JSON::Object> value, StringImpl* name, bool returningFalseIfEmpty = false)
{
    RefPtr object = value ? value->getObject(name) : nullptr;
    if (!object)
        return false;
    return !returningFalseIfEmpty || object->size();
}

#if ENABLE(INSPECTOR_EXTENSIONS)
static bool doesKeyExist(RefPtr<JSON::Object> value, StringImpl* key)
{
    return value && !isEmpty(value->getString(key));
}
#endif

bool WebExtensionAPINamespace::isPropertyAllowed(const ASCIILiteral& name, WebPage* page)
{
    Ref extensionContext = this->extensionContext();
    if (extensionContext->isUnsupportedAPI(propertyPath(), name)) [[unlikely]]
        return false;

    if (name == "test"_s)
        return extensionContext->inTestingMode();

#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    // The offscreen document is not a full extension environment; only runtime and test are reachable from it.
    if (page && extensionContext->isOffscreenPage(*page))
        return name == "runtime"_s;

    if (name == "offscreen"_s)
        return page && page->corePage() && page->corePage()->settings().webExtensionOffscreenEnabled() && extensionContext->hasPermission("offscreen"_si);
#endif

    if (name == "action"_s)
        return extensionContext->supportsManifestVersion(3) && doesDictionaryExist(extensionContext->manifest(), "action"_si);

#if ENABLE(WK_WEB_EXTENSIONS_BOOKMARKS)
    if (name == "bookmarks"_s)
        return page->corePage()->settings().webExtensionBookmarksEnabled() && extensionContext->hasPermission("bookmarks"_si);
#endif

    if (name == "commands"_s)
        return doesDictionaryExist(extensionContext->manifest(), "commands"_si);

    if (name == "declarativeNetRequest"_s)
        return extensionContext->hasPermission(StringImpl::create(name).ptr()) || extensionContext->hasPermission("declarativeNetRequestWithHostAccess"_si);

    if (name == "browserAction"_s)
        return !extensionContext->supportsManifestVersion(3) && doesDictionaryExist(extensionContext->manifest(), "browser_action"_si);

#if ENABLE(INSPECTOR_EXTENSIONS)
    if (name == "devtools"_s)
        return doesKeyExist(extensionContext->manifest(), "devtools_page"_si) && page && (page->isInspectorPage() || extensionContext->isInspectorBackgroundPage(*page));
#else
    if (name == "devtools"_s)
        return false;
#endif

#if ENABLE(WK_WEB_EXTENSIONS_NOTIFICATIONS)
    if (name == "notifications"_s)
        return (extensionContext->inTestingMode() || (page && page->corePage() && page->corePage()->settings().webExtensionNotificationsEnabled())) && extensionContext->hasPermission("notifications"_si);
#endif

    if (name == "pageAction"_s)
        return !extensionContext->supportsManifestVersion(3) && doesDictionaryExist(extensionContext->manifest(), "page_action"_si);

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    // If the extension requests both sidePanel and sidebarAction, we will give them sidebarAction --
    // we check in sidePanel that there is no sidebar_action key, but we do not check in sidebarAction
    // that there is no sidePanel permission
    if (name == "sidePanel"_s)
        return page && page->corePage() && page->corePage()->settings().webExtensionSidebarEnabled() && extensionContext->hasPermission("sidePanel"_si) && !doesDictionaryExist(extensionContext->manifest(), "sidebar_action"_si, true);
    if (name == "sidebarAction"_s)
        return page && page->corePage() && page->corePage()->settings().webExtensionSidebarEnabled() && doesDictionaryExist(extensionContext->manifest(), "sidebar_action"_si, true);
#endif // ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)

    if (name == "storage"_s)
        return extensionContext->hasPermission(StringImpl::create(name).ptr()) || extensionContext->hasPermission("unlimitedStorage"_si);

    if (name == "dom"_s || name == "extension"_s || name == "extensionTypes"_s || name == "i18n"_s || name == "permissions"_s || name == "runtime"_s || name == "tabs"_s || name == "windows"_s)
        return true;

    // The rest of the property names marked dynamic in WebExtensionAPINamespace.idl match permission names.
    // Check for the permission to determine if the property is allowed to be accessed.
    return extensionContext->hasPermission(StringImpl::create(name).ptr());
}

#if PLATFORM(COCOA)
WebExtensionAPIAction& WebExtensionAPINamespace::action() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action

    if (!m_action)
        lazyInitialize(m_action, WebExtensionAPIAction::create(*this));

    return *m_action;
}
#endif

WebExtensionAPIAlarms& WebExtensionAPINamespace::alarms() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/alarms

    if (!m_alarms)
        lazyInitialize(m_alarms, WebExtensionAPIAlarms::create(*this));

    return *m_alarms;
}

WebExtensionAPIExtensionTypes& WebExtensionAPINamespace::extensionTypes() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/extensionTypes

    if (!m_extensionTypes)
        lazyInitialize(m_extensionTypes, WebExtensionAPIExtensionTypes::create(*this));

    return *m_extensionTypes;
}

#if PLATFORM(COCOA)
WebExtensionAPICommands& WebExtensionAPINamespace::commands() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/commands

    if (!m_commands)
        lazyInitialize(m_commands, WebExtensionAPICommands::create(*this));

    return *m_commands;
}

WebExtensionAPICookies& WebExtensionAPINamespace::cookies() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/cookies

    if (!m_cookies)
        lazyInitialize(m_cookies, WebExtensionAPICookies::create(*this));

    return *m_cookies;
}

WebExtensionAPIDeclarativeNetRequest& WebExtensionAPINamespace::declarativeNetRequest() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/declarativeNetRequest

    if (!m_declarativeNetRequest)
        lazyInitialize(m_declarativeNetRequest, WebExtensionAPIDeclarativeNetRequest::create(*this));

    return *m_declarativeNetRequest;
}

#if ENABLE(INSPECTOR_EXTENSIONS)
WebExtensionAPIDevTools& WebExtensionAPINamespace::devtools() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/devtools

    if (!m_devtools)
        lazyInitialize(m_devtools, WebExtensionAPIDevTools::create(*this));

    return *m_devtools;
}
#endif // ENABLE(INSPECTOR_EXTENSIONS)

WebExtensionAPIDOM& WebExtensionAPINamespace::dom() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/dom

    if (!m_dom)
        lazyInitialize(m_dom, WebExtensionAPIDOM::create(*this));

    return *m_dom;
}

WebExtensionAPIExtension& WebExtensionAPINamespace::extension() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/extension

    if (!m_extension)
        lazyInitialize(m_extension, WebExtensionAPIExtension::create(*this));

    return *m_extension;
}

WebExtensionAPILocalization& WebExtensionAPINamespace::i18n()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/i18n

    if (!m_i18n)
        lazyInitialize(m_i18n, WebExtensionAPILocalization::create(*this));

    return *m_i18n;
}

WebExtensionAPIMenus& WebExtensionAPINamespace::menus() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/menus

    if (!m_menus)
        lazyInitialize(m_menus, WebExtensionAPIMenus::create(*this));

    return *m_menus;
}

#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
WebExtensionAPIOffscreen& WebExtensionAPINamespace::offscreen() LIFETIME_BOUND
{
    // Documentation: https://developer.chrome.com/docs/extensions/reference/api/offscreen

    if (!m_offscreen)
        lazyInitialize(m_offscreen, WebExtensionAPIOffscreen::create(*this));

    return *m_offscreen;
}
#endif

WebExtensionAPINotifications& WebExtensionAPINamespace::notifications() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/notifications

    if (!m_notifications)
        lazyInitialize(m_notifications, WebExtensionAPINotifications::create(*this));

    return *m_notifications;
}

WebExtensionAPIPermissions& WebExtensionAPINamespace::permissions() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/permissions

    if (!m_permissions)
        lazyInitialize(m_permissions, WebExtensionAPIPermissions::create(*this));

    return *m_permissions;
}

#endif // PLATFORM(COCOA)

WebExtensionAPIRuntime& WebExtensionAPINamespace::runtime()
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/runtime

    if (!m_runtime) {
        m_runtime = WebExtensionAPIRuntime::create(contentWorldType(), protect(extensionContext()));
        m_runtime->setPropertyPath("runtime"_si, this);
    }

    return *m_runtime;
}

#if PLATFORM(COCOA)
WebExtensionAPIScripting& WebExtensionAPINamespace::scripting() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/scripting

    if (!m_scripting)
        lazyInitialize(m_scripting, WebExtensionAPIScripting::create(*this));

    return *m_scripting;
}

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
WebExtensionAPISidePanel& WebExtensionAPINamespace::sidePanel() LIFETIME_BOUND
{
    // Documentation: https://developer.chrome.com/docs/extensions/reference/api/sidePanel

    if (!m_sidePanel)
        lazyInitialize(m_sidePanel, WebExtensionAPISidePanel::create(*this));

    return *m_sidePanel;
}

WebExtensionAPISidebarAction& WebExtensionAPINamespace::sidebarAction() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/sidebarAction

    if (!m_sidebarAction)
        lazyInitialize(m_sidebarAction, WebExtensionAPISidebarAction::create(*this));

    return *m_sidebarAction;
}
#endif

#if ENABLE(WK_WEB_EXTENSIONS_BOOKMARKS)
WebExtensionAPIBookmarks& WebExtensionAPINamespace::bookmarks() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/bookmarks

    if (!m_bookmarks)
        lazyInitialize(m_bookmarks, WebExtensionAPIBookmarks::create(*this));

    return *m_bookmarks;
}
#endif

#endif // PLATFORM(COCOA)

WebExtensionAPIStorage& WebExtensionAPINamespace::storage() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/storage

    if (!m_storage)
        lazyInitialize(m_storage, WebExtensionAPIStorage::create(*this));

    return *m_storage;
}

#if PLATFORM(COCOA)
WebExtensionAPITabs& WebExtensionAPINamespace::tabs() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/tabs

    if (!m_tabs)
        lazyInitialize(m_tabs, WebExtensionAPITabs::create(*this));

    return *m_tabs;
}
#endif

WebExtensionAPITest& WebExtensionAPINamespace::test() LIFETIME_BOUND
{
    // Documentation: None (Testing Only)

    if (!m_test)
        lazyInitialize(m_test, WebExtensionAPITest::create(*this));

    return *m_test;
}

#if PLATFORM(COCOA)
WebExtensionAPIWindows& WebExtensionAPINamespace::windows() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/windows

    if (!m_windows)
        lazyInitialize(m_windows, WebExtensionAPIWindows::create(*this));

    return *m_windows;
}

WebExtensionAPIWebNavigation& WebExtensionAPINamespace::webNavigation() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/webNavigation

    if (!m_webNavigation)
        lazyInitialize(m_webNavigation, WebExtensionAPIWebNavigation::create(*this));

    return *m_webNavigation;
}

WebExtensionAPIWebRequest& WebExtensionAPINamespace::webRequest() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/webRequest

    if (!m_webRequest)
        lazyInitialize(m_webRequest, WebExtensionAPIWebRequest::create(*this));

    return *m_webRequest;
}
#endif // PLATFORM(COCOA)

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
