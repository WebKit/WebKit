/*
 * Copyright (C) 2013-2025 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/CertificateInfo.h>
#include <WebCore/NavigationIdentifier.h>
#include <WebCore/SecurityOriginData.h>
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/URL.h>
#include <wtf/WeakHashSet.h>
#include <wtf/text/WTFString.h>

namespace WebCore {
enum class ResourceResponseSource : uint8_t;
}
namespace WebKit {

class WebPageProxy;
enum class ShouldClearProvisionalURL : bool;
enum class Source;

class PageLoadStateObserverBase : public AbstractRefCountedAndCanMakeWeakPtr<PageLoadStateObserverBase> {
public:
    virtual ~PageLoadStateObserverBase() = default;

    virtual void willChangeIsLoading() = 0;
    virtual void didChangeIsLoading() = 0;

    virtual void willChangeTitle() = 0;
    virtual void didChangeTitle() = 0;

    virtual void willChangeActiveURL() = 0;
    virtual void didChangeActiveURL() = 0;

    virtual void willChangeHasOnlySecureContent() = 0;
    virtual void didChangeHasOnlySecureContent() = 0;

    virtual void willChangeNegotiatedLegacyTLS() { }
    virtual void didChangeNegotiatedLegacyTLS() { }

    virtual void willChangeWasPrivateRelayed() { }
    virtual void didChangeWasPrivateRelayed() { }

    virtual void willChangeEstimatedProgress() = 0;
    virtual void didChangeEstimatedProgress() = 0;

    virtual void willChangeCanGoBack() = 0;
    virtual void didChangeCanGoBack() = 0;

    virtual void willChangeCanGoForward() = 0;
    virtual void didChangeCanGoForward() = 0;

    virtual void willChangeNetworkRequestsInProgress() = 0;
    virtual void didChangeNetworkRequestsInProgress() = 0;

    virtual void willChangeCertificateInfo() = 0;
    virtual void didChangeCertificateInfo() = 0;

    virtual void willChangeWebProcessIsResponsive() = 0;
    virtual void didChangeWebProcessIsResponsive() = 0;

    virtual void willChangeQualifiedServerTrust() { }
    virtual void didChangeQualifiedServerTrust() { }

    virtual void didSwapWebProcesses() = 0;
};

class PageLoadState {
public:
    explicit PageLoadState(WebPageProxy&);
    ~PageLoadState();

    enum class State : uint8_t { Provisional, Committed, Finished };

    using Observer = PageLoadStateObserverBase;

    class Transaction {
        WTF_MAKE_NONCOPYABLE(Transaction);
    public:
        Transaction(Transaction&&);
        ~Transaction();

    private:
        friend class PageLoadState;

        explicit Transaction(PageLoadState&);

        class Token {
        public:
            Token(Transaction& transaction)
#if ASSERT_ENABLED
                : m_pageLoadState(*transaction.m_pageLoadState)
#endif
            {
                transaction.m_pageLoadState->m_mayHaveUncommittedChanges = true;
            }

#if ASSERT_ENABLED
            PageLoadState& m_pageLoadState;
#endif
        };

        RefPtr<PageLoadState> m_pageLoadState;
    };

    struct PendingAPIRequest {
        Markable<WebCore::NavigationIdentifier> navigationID;
        URL url;
    };

    NODELETE void ref() const;
    void deref() const;

    void addObserver(Observer&);
    void removeObserver(Observer&);

    Transaction transaction() { return Transaction(*this); }
    void commitChanges();

    void reset(const Transaction::Token&);

    bool isLoading() const { return isLoading(m_committedState); }
    bool isProvisional() const { return m_committedState.state == State::Provisional; }
    bool isCommitted() const { return m_committedState.state == State::Committed; }
    bool isFinished() const { return m_committedState.state == State::Finished; }

    bool hasUncommittedLoad() const { return isLoading(m_uncommittedState); }
    bool hasUncommittedProvisionalLoad() const { return m_uncommittedState.state == State::Provisional; }
    const PendingAPIRequest& uncommittedPendingAPIRequest() const LIFETIME_BOUND { return m_uncommittedState.pendingAPIRequest; }

    const URL& provisionalURL() const LIFETIME_BOUND { return m_committedState.provisionalURL; }
    const URL& url() const LIFETIME_BOUND { return m_committedState.url; }
    const WebCore::SecurityOriginData& origin() const LIFETIME_BOUND { return m_committedState.origin; }
    const URL& unreachableURL() const LIFETIME_BOUND { return m_committedState.unreachableURL; }
    // unreachableURL() already belongs to a load once it's requested; this one is the committed document's.
    const URL& committedUnreachableURL() const LIFETIME_BOUND { return m_committedState.committedUnreachableURL; }
    const URL& baseURL() const LIFETIME_BOUND { return m_committedState.baseURL; }

    const URL& activeURL() const LIFETIME_BOUND { return activeURL(m_committedState); }

    bool hasOnlySecureContent() const;
    NODELETE bool hasNegotiatedLegacyTLS() const;
    NODELETE void negotiatedLegacyTLS(const Transaction::Token&);
    bool wasPrivateRelayed() const { return m_committedState.wasPrivateRelayed; }
    String proxyName() { return m_committedState.proxyName; }
    WebCore::ResourceResponseSource source() { return m_committedState.source; }

    NODELETE double estimatedProgress() const;
    bool networkRequestsInProgress() const { return m_committedState.networkRequestsInProgress; }

    const WebCore::CertificateInfo& certificateInfo() const LIFETIME_BOUND { return m_committedState.certificateInfo; }

    const WebCore::CertificateInfo& qualifiedServerTrust() const LIFETIME_BOUND { return m_committedState.qualifiedServerTrust; }

    const URL& resourceDirectoryURL() const LIFETIME_BOUND { return m_committedState.resourceDirectoryURL; }

    const URL& pendingAPIRequestURL() const LIFETIME_BOUND { return m_committedState.pendingAPIRequest.url; }
    const PendingAPIRequest& pendingAPIRequest() const LIFETIME_BOUND { return m_committedState.pendingAPIRequest; }
    void setPendingAPIRequest(const Transaction::Token&, PendingAPIRequest&& pendingAPIRequest, const URL& resourceDirectoryPath = { });
    void clearPendingAPIRequest(const Transaction::Token&);

    void didStartProvisionalLoad(const Transaction::Token&, const URL&, const URL& unreachableURL);
    void didExplicitOpen(const Transaction::Token&, const URL&, ShouldClearProvisionalURL);
    void didReceiveServerRedirectForProvisionalLoad(const Transaction::Token&, const URL&);
    void didFailProvisionalLoad(const Transaction::Token&);

    void didCommitLoad(const Transaction::Token&, const WebCore::CertificateInfo&, bool hasInsecureContent, bool usedLegacyTLS, bool privateRelayed, const String& proxyName, const WebCore::ResourceResponseSource, const WebCore::SecurityOriginData&);

    void receivedQualifiedServerTrust(const Transaction::Token&, WebCore::CertificateInfo&&, WebCore::CertificateInfo&&);

    NODELETE void didFinishLoad(const Transaction::Token&);
    NODELETE void didFailLoad(const Transaction::Token&);

    void didSameDocumentNavigation(const Transaction::Token&, const URL&);

    void setUnreachableURL(const Transaction::Token&, const URL&);
    void setBaseURL(const Transaction::Token&, const URL&);

    NODELETE const String& title() const LIFETIME_BOUND;
    void setTitle(const Transaction::Token&, String&&);
    void setTitleFromBrowsingWarning(const Transaction::Token&, const String&);

    NODELETE bool canGoBack() const;
    NODELETE void setCanGoBack(const Transaction::Token&, bool);

    NODELETE bool canGoForward() const;
    NODELETE void setCanGoForward(const Transaction::Token&, bool);

    NODELETE void didStartProgress(const Transaction::Token&);
    NODELETE void didChangeProgress(const Transaction::Token&, double);
    NODELETE void didFinishProgress(const Transaction::Token&);
    NODELETE void setNetworkRequestsInProgress(const Transaction::Token&, bool);
    NODELETE void setHTTPFallbackInProgress(const Transaction::Token&, bool);
    NODELETE bool httpFallbackInProgress();

    void didSwapWebProcesses();

    bool committedHasInsecureContent() const { return m_committedState.hasInsecureContent; }

    NODELETE void setHadSafeBrowsingWarning(const Transaction::Token&);
    bool committedHadSafeBrowsingWarning() const { return m_committedState.hadSafeBrowsingWarning; }

    // FIXME: We piggy-back off PageLoadState::Observer so that both WKWebView and WKObservablePageState
    // can listen for changes. Once we get rid of WKObservablePageState these could just be part of API::NavigationClient.
    void willChangeProcessIsResponsive();
    void didChangeProcessIsResponsive();

private:
    void beginTransaction() { ++m_outstandingTransactionCount; }
    void endTransaction();

    void callObserverCallback(void (Observer::*)());

    WeakHashSet<Observer> m_observers;

    struct Data {
        State state { State::Finished };
        bool hasInsecureContent { false };
        bool negotiatedLegacyTLS { false };
        bool wasPrivateRelayed { false };

        PendingAPIRequest pendingAPIRequest;

        URL provisionalURL;
        URL url;
        WebCore::SecurityOriginData origin;

        URL unreachableURL;
        URL committedUnreachableURL;
        URL baseURL;

        String title;
        String titleFromBrowsingWarning;

        URL resourceDirectoryURL;

        bool canGoBack { false };
        bool canGoForward { false };
        bool isHTTPFallbackInProgress { false };
        bool hadSafeBrowsingWarning { false };

        double estimatedProgress { 0 };
        bool networkRequestsInProgress { false };

        WebCore::CertificateInfo certificateInfo;
        String proxyName;
        WebCore::ResourceResponseSource source;

        WebCore::CertificateInfo qualifiedServerTrust;
    };

    NODELETE static bool isLoading(const Data&);
    NODELETE static const URL& activeURL(const Data&);
    static bool hasOnlySecureContent(const Data&);
    NODELETE static double estimatedProgress(const Data&);

    WebPageProxy& page() const { return m_webPageProxy.get(); }

    WeakRef<WebPageProxy> m_webPageProxy;

    Data m_committedState;
    Data m_uncommittedState;

    URL m_lastUnreachableURL;

    bool m_mayHaveUncommittedChanges;
    unsigned m_outstandingTransactionCount;
};

} // namespace WebKit
