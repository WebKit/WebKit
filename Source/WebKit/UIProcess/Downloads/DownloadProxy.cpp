/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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
#include "DownloadProxy.h"

#include "APIData.h"
#include "APIDownloadClient.h"
#include "APIFrameInfo.h"
#include "AuthenticationChallengeProxy.h"
#include "DownloadProxyMap.h"
#include "FrameInfoData.h"
#include "NetworkProcessMessages.h"
#include "NetworkProcessProxy.h"
#include "ProcessAssertion.h"
#include "WebAutomationSession.h"
#include "WebPageProxy.h"
#include "WebProcessMessages.h"
#include "WebProtectionSpace.h"
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/ResourceResponseBase.h>
#include <wtf/Borrow.h>
#include <wtf/FileSystem.h>
#include <wtf/URLEscapeSequences.h>
#include <wtf/text/CString.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(MAC)
#include <pal/spi/mac/QuarantineSPI.h>
#endif

#if HAVE(SEC_KEY_PROXY)
#include "SecKeyProxyStore.h"
#endif

namespace WebKit {
using namespace WebCore;

DownloadProxy::DownloadProxy(DownloadProxyMap& downloadProxyMap, WebsiteDataStore& dataStore, API::DownloadClient& client, const ResourceRequest& resourceRequest, RefPtr<API::FrameInfo>&& frameInfo, WebPageProxy* originatingPage)
    : m_downloadProxyMap(downloadProxyMap)
    , m_dataStore(&dataStore)
    , m_client(client)
    , m_downloadID(DownloadID::generate())
    , m_request(resourceRequest)
    , m_originatingPage(originatingPage)
    , m_frameInfo(frameInfo ? frameInfo.releaseNonNull() : API::FrameInfo::create(legacyEmptyFrameInfo()))
#if HAVE(MODERN_DOWNLOADPROGRESS)
    , m_assertion(ProcessAssertion::create(getCurrentProcessID(), "WebKit DownloadProxy DecideDestination"_s, ProcessAssertionType::FinishTaskInterruptable))
#endif
{
}

DownloadProxy::~DownloadProxy()
{
    if (m_didStartCallback)
        m_didStartCallback(nullptr);
}

static RefPtr<API::Data> createData(std::span<const uint8_t> data)
{
    if (data.empty())
        return nullptr;
    return API::Data::create(data);
}

void DownloadProxy::cancel(CompletionHandler<void(API::Data*)>&& completionHandler)
{
    m_downloadIsCancelled = true;
#if ENABLE(WEBDRIVER_BIDI)
    notifyAutomationSessionOfDownloadEnd(WebAutomationSessionDownloadEndStatus::Canceled);
#endif
    if (m_dataStore) {
        protect(protect(m_dataStore)->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::CancelDownload(m_downloadID), [weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler)] (std::span<const uint8_t> resumeData) mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return completionHandler(nullptr);
            RefPtr legacyResumeData = createData(resumeData);
            protectedThis->m_legacyResumeData = legacyResumeData;
            completionHandler(legacyResumeData);
            if (RefPtr downloadProxyMap = protectedThis->m_downloadProxyMap)
                downloadProxyMap->downloadFinished(*protectedThis);
        });
    } else
        completionHandler(nullptr);
}

void DownloadProxy::invalidate()
{
    ASSERT(m_dataStore);
    m_dataStore = nullptr;
}

void DownloadProxy::processDidClose()
{
#if ENABLE(WEBDRIVER_BIDI)
    notifyAutomationSessionOfDownloadEnd(WebAutomationSessionDownloadEndStatus::Canceled);
#endif
    protect(client())->processDidCrash(*this);
}

WebPageProxy* DownloadProxy::originatingPage() const
{
    return m_originatingPage.get();
}

void DownloadProxy::didStart(const ResourceRequest& request, const String& suggestedFilename)
{
    m_request = request;
    m_suggestedFilename = suggestedFilename;

    if (m_redirectChain.isEmpty() || m_redirectChain.last() != request.url())
        m_redirectChain.append(request.url());

#if ENABLE(WEBDRIVER_BIDI)
    attachAutomationSession();
#endif

    if (m_didStartCallback)
        m_didStartCallback(this);
    protect(client())->legacyDidStart(*this);
}

void DownloadProxy::didReceiveAuthenticationChallenge(AuthenticationChallenge&& authenticationChallenge, AuthenticationChallengeIdentifier challengeID)
{
    RefPtr dataStore = m_dataStore;
    if (!dataStore)
        return;

    auto authenticationChallengeProxy = AuthenticationChallengeProxy::create(WTF::move(authenticationChallenge), challengeID, dataStore->networkProcess().connection(), nullptr);
    protect(client())->didReceiveAuthenticationChallenge(*this, authenticationChallengeProxy.get());
}

void DownloadProxy::willSendRequest(ResourceRequest&& proposedRequest, const ResourceResponse& redirectResponse, CompletionHandler<void(ResourceRequest&&)>&& completionHandler)
{
    protect(client())->willSendRequest(*this, WTF::move(proposedRequest), redirectResponse, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] (ResourceRequest&& newRequest) mutable {
        m_redirectChain.append(newRequest.url());
        completionHandler(WTF::move(newRequest));
    });
}

void DownloadProxy::didReceiveData(uint64_t bytesWritten, uint64_t totalBytesWritten, uint64_t totalBytesExpectedToWrite)
{
    protect(client())->didReceiveData(*this, bytesWritten, totalBytesWritten, totalBytesExpectedToWrite);
}

// https://html.spec.whatwg.org/#getting-the-suggested-filename
enum class FilenameSource : uint8_t {
    ContentDisposition, // Content-Disposition header with filename
    DownloadAttribute, // <a download="name.ext">
    URLDerived, // Derived from the response URL
    UserAgent, // UA fallback
};

static constexpr auto fallbackFilename = "Unknown"_s;

static String suggestedFilenameFromURL(const URL& url)
{
    if (url.hasOpaquePath())
        return { };
    return ResourceResponseBase::sanitizeSuggestedFilename(decodeURLEscapeSequences(url.lastPathComponent()));
}

void DownloadProxy::decideDestinationWithSuggestedFilename(const WebCore::ResourceResponse& response, String&& suggestedFilename, DecideDestinationCallback&& completionHandler)
{
    RELEASE_LOG_INFO_IF(!response.expectedContentLength(), Network, "DownloadProxy::decideDestinationWithSuggestedFilename expectedContentLength is null");

    // As per https://html.spec.whatwg.org/#getting-the-suggested-filename, the filename from the
    // Content-Disposition header should override the suggested filename from the download attribute.
    auto filenameSource = FilenameSource::URLDerived;
    if (response.isAttachmentWithFilename()) {
        suggestedFilename = response.suggestedFilename();
        filenameSource = FilenameSource::ContentDisposition;
    } else if (!m_suggestedFilename.isEmpty()) {
        suggestedFilename = m_suggestedFilename;
        filenameSource = FilenameSource::DownloadAttribute;
    } else if (suggestedFilename.isEmpty())
        suggestedFilename = response.suggestedFilename();

    if (suggestedFilename.isEmpty()) {
        suggestedFilename = suggestedFilenameFromURL(response.url());
        filenameSource = FilenameSource::URLDerived;
    }

    if (suggestedFilename.isEmpty()) {
        suggestedFilename = fallbackFilename;
        filenameSource = FilenameSource::UserAgent;
    }

    // Correct the file extension to match the Content-Type for URL-derived filenames (rdar://147183354),
    // or append an extension if the filename doesn't have one.
    if (filenameSource == FilenameSource::URLDerived)
        suggestedFilename = MIMETypeRegistry::correctExtensionForMIMEType(suggestedFilename, response.mimeType());
    else
        suggestedFilename = MIMETypeRegistry::appendFileExtensionIfNecessary(suggestedFilename, response.mimeType());

    suggestedFilename = ResourceResponseBase::sanitizeSuggestedFilename(suggestedFilename);

#if ENABLE(WEBDRIVER_BIDI)
    if (RefPtr automationSession = m_automationSession)
        automationSession->downloadWillBegin(*this, response.url(), suggestedFilename);
#endif

    protect(client())->decideDestinationWithSuggestedFilename(*this, response, suggestedFilename, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](AllowOverwrite allowOverwrite, String&& destination) mutable {
#if ENABLE(WEBDRIVER_BIDI)
        // The network process drops a download that is given no destination, without reporting anything more about it.
        if (destination.isEmpty())
            notifyAutomationSessionOfDownloadEnd(WebAutomationSessionDownloadEndStatus::Canceled);
#endif

        SandboxExtension::Handle sandboxExtensionHandle;
        if (!destination.isNull()) {
            if (auto handle = SandboxExtension::createHandle(destination, SandboxExtension::Type::ReadWrite))
                sandboxExtensionHandle = WTF::move(*handle);
        }

        setDestinationFilename(destination);

        protect(client())->decidePlaceholderPolicy(*this, [completionHandler = WTF::move(completionHandler), destination = WTF::move(destination), sandboxExtensionHandle = WTF::move(sandboxExtensionHandle), allowOverwrite] (WebKit::UseDownloadPlaceholder usePlaceholder, const URL& url) mutable {

            SandboxExtension::Handle placeHolderSandboxExtensionHandle;
            Vector<uint8_t> bookmarkData;
            Vector<uint8_t> activityTokenData;
#if HAVE(MODERN_DOWNLOADPROGRESS)
            bookmarkData = bookmarkDataForURL(url);
            activityTokenData = activityAccessToken();
#else
            if (auto handle = SandboxExtension::createHandle(url.fileSystemPath(), SandboxExtension::Type::ReadWrite))
                placeHolderSandboxExtensionHandle = WTF::move(*handle);
#endif
            completionHandler(WTF::move(destination), WTF::move(sandboxExtensionHandle), allowOverwrite, usePlaceholder, url, WTF::move(placeHolderSandboxExtensionHandle), borrow(bookmarkData)->span(), borrow(activityTokenData)->span());
        });
    });
}

void DownloadProxy::didCreateDestination(const String& path)
{
    protect(client())->didCreateDestination(*this, path);
}

#if PLATFORM(MAC)
void DownloadProxy::updateQuarantinePropertiesIfPossible()
{
    auto fileURL = URL::fileURLWithFileSystemPath(m_destinationFilename);
    auto path = makeUTF8CString(fileURL.fileSystemPath());

    auto file = std::unique_ptr<_qtn_file, QuarantineFileDeleter>(qtn_file_alloc());
    if (!file)
        return;

    auto error = qtn_file_init_with_path(file.get(), path.legacyCStringPointer());
    if (error)
        return;

    uint32_t flags = qtn_file_get_flags(file.get());
    ASSERT_WITH_MESSAGE(flags & QTN_FLAG_HARD, "Downloaded files written by the sandboxed network process should have QTN_FLAG_HARD");
    flags &= ~QTN_FLAG_HARD;
    error = qtn_file_set_flags(file.get(), flags);
    if (error)
        return;

    qtn_file_apply_to_path(file.get(), path.legacyCStringPointer());
}
#endif

void DownloadProxy::didFinish()
{
#if PLATFORM(MAC)
    updateQuarantinePropertiesIfPossible();
#endif
#if ENABLE(WEBDRIVER_BIDI)
    notifyAutomationSessionOfDownloadEnd(WebAutomationSessionDownloadEndStatus::Complete);
#endif
    protect(client())->didFinish(*this);
    if (m_downloadIsCancelled)
        return;

    // This can cause the DownloadProxy object to be deleted.
    if (RefPtr downloadProxyMap = m_downloadProxyMap)
        downloadProxyMap->downloadFinished(*this);
}

void DownloadProxy::didFail(const ResourceError& error, std::span<const uint8_t> resumeData)
{
    if (m_downloadIsCancelled)
        return;

    RefPtr legacyResumeData = createData(resumeData);
    m_legacyResumeData = legacyResumeData;

#if ENABLE(WEBDRIVER_BIDI)
    notifyAutomationSessionOfDownloadEnd(WebAutomationSessionDownloadEndStatus::Canceled);
#endif
    protect(client())->didFail(*this, error, legacyResumeData);

    // This can cause the DownloadProxy object to be deleted.
    if (RefPtr downloadProxyMap = m_downloadProxyMap)
        downloadProxyMap->downloadFinished(*this);
}

#if ENABLE(WEBDRIVER_BIDI)
void DownloadProxy::attachAutomationSession()
{
    // The network process sends DidStart before the load starts, so a download that fails before it has a response, or
    // that is canceled before its destination is decided, still has its end reported. A download that was canceled
    // before it started is never reported.
    if (m_downloadIsCancelled)
        return;
    RefPtr page = m_originatingPage;
    if (!page)
        return;
    if (RefPtr automationSession = page->activeAutomationSession())
        m_automationSession = *automationSession;
}

void DownloadProxy::notifyAutomationSessionOfDownloadEnd(WebAutomationSessionDownloadEndStatus status)
{
    // Detaching the session means that the end is reported once, and that nothing is reported after it.
    RefPtr automationSession = m_automationSession;
    m_automationSession = nullptr;
    if (automationSession)
        automationSession->downloadDidEnd(*this, status);
}
#endif

void DownloadProxy::setClient(Ref<API::DownloadClient>&& client)
{
    m_client = WTF::move(client);
}

} // namespace WebKit

