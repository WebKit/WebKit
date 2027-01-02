/*
 * Copyright (C) 2025 Microsoft Corporation. All rights reserved.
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
#include "BidiBrowserAgent.h"

#if ENABLE(WEBDRIVER_BIDI)

#include "AutomationProtocolObjects.h"
#include "BidiUserContext.h"
#include "WebAutomationSession.h"
#include "WebAutomationSessionMacros.h"
#include "WebDriverBidiProtocolObjects.h"
#include "WebPageProxy.h"
#include "WebProcessPool.h"
#include "WebProcessProxy.h"
#include "WebsiteDataStore.h"
#include <pal/SessionID.h>
#include <wtf/Borrow.h>
#include <wtf/FastMalloc.h>
#include <wtf/FileSystem.h>
#include <wtf/HashSet.h>
#include <wtf/HexNumber.h>
#include <wtf/MathExtras.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Noncopyable.h>
#include <wtf/text/StringBuilder.h>

namespace WebKit {

using namespace Inspector;
using ClientWindowInfo = Inspector::Protocol::BidiBrowser::ClientWindowInfo;
using ClientWindowState = Inspector::Protocol::BidiBrowser::ClientWindowState;
using UserContextInfo = Inspector::Protocol::BidiBrowser::UserContextInfo;

namespace {

String toUserContextIDProtocolString(const PAL::SessionID& sessionID)
{
    StringBuilder builder;
    builder.append(hex(sessionID.toUInt64(), 16));
    return builder.toString();
}

const String& defaultUserContextID()
{
    static NeverDestroyed<const String> contextID(MAKE_STATIC_STRING_IMPL("default"));
    return contextID;
}

ClientWindowState toProtocol(WebAutomationSession::ClientWindowState state)
{
    switch (state) {
    case WebAutomationSession::ClientWindowState::Normal:
        return ClientWindowState::Normal;
    case WebAutomationSession::ClientWindowState::Minimized:
        return ClientWindowState::Minimized;
    case WebAutomationSession::ClientWindowState::Maximized:
        return ClientWindowState::Maximized;
    case WebAutomationSession::ClientWindowState::Fullscreen:
        return ClientWindowState::Fullscreen;
    }

    ASSERT_NOT_REACHED();
    return ClientWindowState::Normal;
}

// Gets the info of the client window of pages[index], then of the next page once the window frame has come back.
void appendClientWindowInfo(WebAutomationSession& session, Vector<Ref<WebPageProxy>>&& pages, size_t index, Ref<JSON::ArrayOf<ClientWindowInfo>>&& clientWindows, CommandCallback<Ref<JSON::ArrayOf<ClientWindowInfo>>>&& callback)
{
    if (index == pages.size()) {
        callback(WTF::move(clientWindows));
        return;
    }

    Ref page = pages[index];
    page->getWindowFrameWithCallback([session = Ref { session }, page = page.copyRef(), pages = WTF::move(pages), index, clientWindows = WTF::move(clientWindows), callback = WTF::move(callback)](WebCore::FloatRect windowFrame) mutable {
        // https://w3c.github.io/webdriver-bidi/#get-the-client-window-info
        auto info = ClientWindowInfo::create()
            .setActive(session->isClientWindowActiveForPage(page))
            .setClientWindow(session->clientWindowHandleForPage(page).releaseImpl())
            .setHeight(std::max(0, clampTo<int>(std::round(windowFrame.height()))))
            .setState(toProtocol(session->clientWindowStateForPage(page)))
            .setWidth(std::max(0, clampTo<int>(std::round(windowFrame.width()))))
            .setX(clampTo<int>(std::round(windowFrame.x())))
            .setY(clampTo<int>(std::round(windowFrame.y())))
            .release();
        clientWindows->addItem(WTF::move(info));

        appendClientWindowInfo(session, WTF::move(pages), index + 1, WTF::move(clientWindows), WTF::move(callback));
    });
}

} // namespace

struct BidiBrowserAgent::BidiUserContextDeletionRecord {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(BidiUserContextDeletionRecord);
    WTF_MAKE_NONCOPYABLE(BidiUserContextDeletionRecord);
public:
    BidiUserContextDeletionRecord(std::unique_ptr<BidiUserContext>&& userContext, size_t pageCount, CommandCallback<void>&& callback)
        : userContext(WTF::move(userContext))
        , pageCount(pageCount)
        , callback(WTF::move(callback)) { }

    std::unique_ptr<BidiUserContext> userContext;
    size_t pageCount;
    CommandCallback<void> callback;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiBrowserAgent);

BidiBrowserAgent::BidiBrowserAgent(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
    : m_session(session)
    , m_browserDomainDispatcher(BidiBrowserBackendDispatcher::create(backendDispatcher, this))
{
}

BidiBrowserAgent::~BidiBrowserAgent() = default;

void BidiBrowserAgent::didCreatePage(WebPageProxy& page)
{
    // Remember the default user context's data store, so that it can still be found after its last page closes.
    if (!m_defaultUserContextDataStore && page.isControlledByAutomation() && userContextForPage(page) == defaultUserContextID())
        m_defaultUserContextDataStore = &page.websiteDataStore();

    String userContextID = toUserContextIDProtocolString(page.sessionID());
    {
        Borrow userContextsPendingDeletion { m_userContextsPendingDeletion };
        auto it = userContextsPendingDeletion->find(userContextID.impl());
        if (it == userContextsPendingDeletion->end())
            return;

        ++it->value->pageCount;
    }
    page.askClientToClose();
}

void BidiBrowserAgent::willClosePage(const WebPageProxy& page)
{
    String userContextID = toUserContextIDProtocolString(page.sessionID());
    auto it = m_userContextsPendingDeletion.find(userContextID.impl());
    if (it == m_userContextsPendingDeletion.end())
        return;

    --it->value->pageCount;
    if (it->value->pageCount)
        return;

    it->value->callback({ });
    m_userContextsPendingDeletion.remove(it);
}

bool BidiBrowserAgent::isValidUserContext(StringImpl* userContextID) const
{
    if (isEmpty(userContextID))
        return false;

    if (equal(userContextID, defaultUserContextID().impl()))
        return true;

    return m_userContexts.contains(userContextID);
}

String BidiBrowserAgent::userContextForPage(const WebPageProxy& page) const
{
    String userContextID = toUserContextIDProtocolString(page.sessionID());
    // A user context that browser.removeUserContext is closing is still the page's user context, not the default one.
    if (m_userContexts.contains(userContextID.impl()) || m_userContextsPendingDeletion.contains(userContextID.impl()))
        return userContextID;
    return defaultUserContextID();
}

std::optional<BidiDownloadBehavior> BidiBrowserAgent::downloadBehaviorForPage(const WebPageProxy& page) const
{
    if (auto behavior = m_downloadBehaviorsForUserContexts.getOptional(userContextForPage(page).impl()))
        return behavior;
    return m_downloadBehavior;
}

RefPtr<WebsiteDataStore> BidiBrowserAgent::dataStoreForUserContext(const String& userContextID)
{
    if (userContextID != defaultUserContextID()) {
        Borrow userContexts { m_userContexts };
        auto it = userContexts->find(userContextID.impl());
        if (it == userContexts->end())
            return nullptr;
        return &it->value->dataStore();
    }

    if (m_defaultUserContextDataStore)
        return m_defaultUserContextDataStore;

    // The session's first pages can predate it, so look for an automation page in the default user context.
    // Pages that automation does not control can share the process pool and use the browser's own data
    // store (for example in Safari), so they are never used.
    RefPtr session = m_session;
    if (!session)
        return nullptr;

    RefPtr processPool = session->processPool();
    if (!processPool)
        return nullptr;

    for (Ref process : borrow(processPool->processes()).get()) {
        for (Ref page : process->mainPages()) {
            if (page->isControlledByAutomation() && userContextForPage(page) == defaultUserContextID()) {
                m_defaultUserContextDataStore = &page->websiteDataStore();
                return m_defaultUserContextDataStore;
            }
        }
    }
    return nullptr;
}

// MARK: Inspector::BidiBrowserDispatcherHandler methods.

CommandResult<void> BidiBrowserAgent::close()
{
    RefPtr session = m_session.get();
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    session->terminate();

    return { };
}

CommandResult<RefPtr<StringImpl>> BidiBrowserAgent::createUserContext()
{
    String error;
    auto userContext = platformCreateUserContext(error);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!userContext, InternalError, error);

    ASSERT(!userContext->dataStore().isPersistent());

    PAL::SessionID sessionID = userContext->dataStore().sessionID();
    RefPtr userContextID = toUserContextIDProtocolString(sessionID).releaseImpl();
    m_userContexts.set(userContextID, WTF::move(userContext));

    return userContextID;
}

void BidiBrowserAgent::getClientWindows(CommandCallback<Ref<JSON::ArrayOf<ClientWindowInfo>>>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-browser-getClientWindows
    RefPtr session = m_session;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    RefPtr processPool = session->processPool();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!processPool, InternalError);

    // Only windows hosting a top-level browsing context under automation are reported, never other windows
    // of the browser. Pages are found through their main frame's process; with site isolation, the other
    // processes hosting the page's frames only have a RemotePageProxy for it, so each page is seen once.
    HashSet<String> clientWindowIDs;
    Vector<Ref<WebPageProxy>> pages;
    for (Ref process : borrow(processPool->processes()).get()) {
        for (Ref page : process->mainPages()) {
            if (!page->isControlledByAutomation())
                continue;

            if (!clientWindowIDs.add(session->clientWindowHandleForPage(page)).isNewEntry)
                continue;

            pages.append(WTF::move(page));
        }
    }

    appendClientWindowInfo(*session, WTF::move(pages), 0, JSON::ArrayOf<ClientWindowInfo>::create(), WTF::move(callback));
}

CommandResult<Ref<JSON::ArrayOf<UserContextInfo>>> BidiBrowserAgent::getUserContexts()
{
    auto userContexts = JSON::ArrayOf<UserContextInfo>::create();
    userContexts->addItem(UserContextInfo::create()
        .setUserContext(defaultUserContextID().impl())
        .release());
    for (const auto& pair : borrow(m_userContexts)) {
        userContexts->addItem(UserContextInfo::create()
            .setUserContext(pair.key.get())
            .release());
    }
    return userContexts;
}

void BidiBrowserAgent::removeUserContext(StringImpl* userContextID, CommandCallback<void>&& callback)
{
    // https://www.w3.org/TR/webdriver-bidi/#command-browser-removeUserContext step 2.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(equal(userContextID, defaultUserContextID().impl()), InvalidParameter, "Cannot delete default user context."_s);

    auto userContext = m_userContexts.take(userContextID);
    // https://www.w3.org/TR/webdriver-bidi/#command-browser-removeUserContext step 4.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!userContext, InvalidParameter, "no such user context"_s);

    m_downloadBehaviorsForUserContexts.remove(userContextID);
    size_t pageCount = userContext->allPages().size();
    if (!pageCount) {
        callback({ });
        return;
    }

    m_userContextsPendingDeletion.set(userContextID, makeUnique<BidiUserContextDeletionRecord>(WTF::move(userContext), pageCount, WTF::move(callback)));
}

CommandResult<void> BidiBrowserAgent::setDownloadBehavior(Ref<JSON::Value>&& downloadBehaviorValue, RefPtr<JSON::Array>&& optionalUserContexts)
{
    std::optional<BidiDownloadBehavior> downloadBehavior;
    if (downloadBehaviorValue->type() != JSON::Value::Type::Null) {
        RefPtr object = downloadBehaviorValue->asObject();
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!object, InvalidParameter, "The parameter 'downloadBehavior' must be an object or null."_s);

        String type = object->getString("type"_s);
        if (type == "denied"_s)
            downloadBehavior = BidiDownloadBehavior { };
        else if (type == "allowed"_s) {
            String destinationFolder = object->getString("destinationFolder"_s);
            SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(destinationFolder.isNull(), InvalidParameter, "The parameter 'downloadBehavior.destinationFolder' must be a string."_s);
            SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!destinationFolder.startsWith('/'), InvalidParameter, "The parameter 'downloadBehavior.destinationFolder' must be an absolute path."_s);
            downloadBehavior = BidiDownloadBehavior { WTF::move(destinationFolder) };
        } else
            SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "The parameter 'downloadBehavior.type' must be \"allowed\" or \"denied\"."_s);
    }

    HashSet<String> userContexts;
    if (optionalUserContexts) {
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!optionalUserContexts->length(), InvalidParameter, "The parameter 'userContexts' cannot be empty."_s);
        for (const auto& userContextValue : *optionalUserContexts) {
            String userContext = userContextValue->asString();
            SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(userContext.isNull(), InvalidParameter, "The parameter 'userContexts' must contain strings."_s);
            userContexts.add(WTF::move(userContext));
        }
    }

    for (auto& userContext : userContexts)
        SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!isValidUserContext(userContext.impl()), NoSuchUserContext);

    if (downloadBehavior && downloadBehavior->isAllowed()) {
        FileSystem::makeAllDirectories(downloadBehavior->destinationFolder.impl());
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!WebAutomationSession::canSaveDownloadsInFolder(downloadBehavior->destinationFolder), NotImplemented, "The browser can't save downloads in 'downloadBehavior.destinationFolder'."_s);
    }

    if (!optionalUserContexts) {
        m_downloadBehavior = WTF::move(downloadBehavior);
        return { };
    }

    for (auto& userContext : userContexts) {
        if (downloadBehavior)
            m_downloadBehaviorsForUserContexts.set(userContext.impl(), *downloadBehavior);
        else
            m_downloadBehaviorsForUserContexts.remove(userContext.impl());
    }
    return { };
}

#if !USE(GLIB)
std::unique_ptr<BidiUserContext> BidiBrowserAgent::platformCreateUserContext(String& error)
{
    // A user context is an ephemeral data store, so that cookies and storage are not shared with other user contexts.
    // It uses the automation session's process pool, so that its pages are found with the session's other pages.
    RefPtr session = m_session;
    RefPtr processPool = session ? session->processPool() : nullptr;
    if (!processPool) {
        error = "The automation session has no process pool."_s;
        return nullptr;
    }

    Ref dataStore = WebsiteDataStore::createNonPersistent();
    return makeUnique<BidiUserContext>(dataStore.get(), *processPool);
}
#endif

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)

