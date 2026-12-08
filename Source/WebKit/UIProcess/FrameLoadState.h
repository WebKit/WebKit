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

#include <WebCore/ProcessIdentifier.h>
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/URL.h>
#include <wtf/WeakHashSet.h>

namespace WebKit {

enum class IsMainFrame : bool;
enum class ProvisionalURLIsRejected : bool { No, Yes };
enum class ShouldClearProvisionalURL : bool { No, Yes };

class FrameLoadStateObserver : public AbstractRefCountedAndCanMakeWeakPtr<FrameLoadStateObserver> {
public:
    virtual ~FrameLoadStateObserver() = default;

    virtual void didReceiveProvisionalURL(const URL&) { }
    virtual void didStartProvisionalLoad(const URL&) { }
    virtual void didFailProvisionalLoad(const URL&) { }
    virtual void didFailLoad(const URL&) { }
    virtual void didCancelProvisionalLoad() { }
    virtual void didCommitProvisionalLoad() { }
    virtual void didCommitProvisionalLoad(IsMainFrame) { }
    virtual void didFinishLoad(IsMainFrame, const URL&) { }
};

class FrameLoadState {
public:
    FrameLoadState(IsMainFrame isMainFrame)
        : m_isMainFrame(isMainFrame) { }

    ~FrameLoadState();

    enum class State {
        Provisional,
        Committed,
        Finished
    };

    void addObserver(FrameLoadStateObserver&);
    void removeObserver(FrameLoadStateObserver&);

    void didStartProvisionalLoad(URL&&, ProvisionalURLIsRejected = ProvisionalURLIsRejected::No);
    void didExplicitOpen(URL&&, ShouldClearProvisionalURL);
    void didReceiveServerRedirectForProvisionalLoad(URL&&);
    void didFailProvisionalLoad();
    void didSuspend();

    void didCommitLoad();
    void didFinishLoad();
    void didFailLoad();

    void didSameDocumentNotification(URL&&);

    State state() const { return m_state; }
    const URL& url() const LIFETIME_BOUND { return m_url; }
    void setURL(URL&&);
    const URL& provisionalURL() const LIFETIME_BOUND { return m_provisionalURL; }
    ProvisionalURLIsRejected provisionalURLIsRejected() const { return m_provisionalURLIsRejected; }
    void setProvisionalURLIsRejected() { m_provisionalURLIsRejected = ProvisionalURLIsRejected::Yes; }

    // FIXME: A temporary exemption for loads the UI process sends to the frame's current process without placing
    // them in a process for their URL's site: WebPageProxy::loadAlternateHTML and WebFrameProxy::loadData. Until they
    // are placed by site, that process may adopt exactly this URL, even on a site it does not host.
    void setTemporarilyExemptURL(const URL& url, WebCore::ProcessIdentifier process) { m_temporaryExemption = TemporaryExemption { url, process }; }
    bool isTemporarilyExemptURL(const URL& url, WebCore::ProcessIdentifier process) const { return m_temporaryExemption && m_temporaryExemption->url == url && m_temporaryExemption->process == process; }

    void setUnreachableURL(const URL&);
    const URL& unreachableURL() const LIFETIME_BOUND { return m_unreachableURL; }

    IsMainFrame isMainFrame() const { return m_isMainFrame; }

private:
    void forEachObserver(NOESCAPE const Function<void(FrameLoadStateObserver&)>&);

    const IsMainFrame m_isMainFrame;
    State m_state { State::Finished };
    URL m_url;
    URL m_provisionalURL;
    URL m_unreachableURL;
    URL m_lastUnreachableURL;
    ProvisionalURLIsRejected m_provisionalURLIsRejected { ProvisionalURLIsRejected::No };
    struct TemporaryExemption {
        URL url;
        WebCore::ProcessIdentifier process;
    };
    std::optional<TemporaryExemption> m_temporaryExemption;
    WeakHashSet<FrameLoadStateObserver> m_observers;
};

} // namespace WebKit
