/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "Untrusted.h"
#include "WebFrameProxy.h"
#include "WebGeolocationManagerProxy.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include <WebCore/ClientOrigin.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/Site.h>
#include <wtf/URL.h>
#include <wtf/WeakPtr.h>

#if USE(QUICK_LOOK)
#include <WebCore/QuickLook.h>
#endif

namespace WebKit {

// Without site isolation, WebProcessProxy records only the main frame's site while the process hosts
// every site the page pulls in, so no first-party question has a useful answer. That is also true of a
// process whose shared preferences have site isolation on but that has hosted a page that has it off.
inline bool firstPartyAccessIsAnswerable(const WebProcessProxy& process)
{
    auto& preferences = process.sharedPreferencesForWebProcessValue();
    return preferences.siteIsolationEnabled && !preferences.usesSingleWebProcess && !process.hasHostedPageWithoutSiteIsolation();
}

// Maps WebProcessProxy's three-way answer onto a validation outcome: no failure for Pass, and a
// drop rather than a termination for SilentFailure, which happens legitimately as a new load starts.
inline std::optional<IPC::ValidationFailure> checkFirstPartyAccessResult(WebProcessProxy::FirstPartyAccessResult result)
{
    switch (result) {
    case WebProcessProxy::FirstPartyAccessResult::Pass:
        return std::nullopt;
    case WebProcessProxy::FirstPartyAccessResult::SilentFailure:
        return IPC::ValidationFailure::Ignore;
    case WebProcessProxy::FirstPartyAccessResult::HardFailure:
        return IPC::ValidationFailure::Terminate;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

inline std::optional<IPC::ValidationFailure> checkFirstPartyAccess(const WebProcessProxy& process, const WebCore::RegistrableDomain& domain)
{
    return checkFirstPartyAccessResult(process.allowsFirstPartyAccess(domain));
}

// Use for a value whose registrable domain the sending process is claiming as its own. Note the
// granularity: a process serving a.example.com speaks for b.example.com too.
class ProcessSpeaksForDomain : public IPC::CanValidateUntrusted<ProcessSpeaksForDomain> {
public:
    // Callers that answered the question before this validation existed, and so must keep answering
    // it everywhere, pass ShouldCheckWithoutSiteIsolation::Yes.
    explicit ProcessSpeaksForDomain(const WebProcessProxy& process, ShouldCheckWithoutSiteIsolation shouldCheckWithoutSiteIsolation = ShouldCheckWithoutSiteIsolation::No)
        : m_process(process)
        , m_shouldCheckWithoutSiteIsolation(shouldCheckWithoutSiteIsolation)
    {
    }

    // For the common case where the process being asked is the one that sent the message.
    explicit ProcessSpeaksForDomain(const IPC::Connection& connection, ShouldCheckWithoutSiteIsolation shouldCheckWithoutSiteIsolation = ShouldCheckWithoutSiteIsolation::No)
        : ProcessSpeaksForDomain(WebProcessProxy::fromConnection(connection), shouldCheckWithoutSiteIsolation)
    {
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const WebCore::SecurityOriginData& origin) const
    {
        return checkUntrustedDomain([&] {
            return WebCore::RegistrableDomain { origin };
        });
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const WebCore::RegistrableDomain& domain) const
    {
        return checkUntrustedDomain([&]() -> const WebCore::RegistrableDomain& {
            return domain;
        });
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const WebCore::Site& site) const
    {
        return checkUntrustedDomain([&]() -> const WebCore::RegistrableDomain& {
            return site.domain();
        });
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const URL& url) const
    {
        return checkUntrustedDomain([&] {
            return WebCore::RegistrableDomain { url };
        });
    }

private:
    // Takes the domain as a function rather than a value because deriving one from an origin
    // consults the public suffix list under a global lock, and the guard below usually discards it.
    template<typename DomainFunction>
    std::optional<IPC::ValidationFailure> checkUntrustedDomain(NOESCAPE const DomainFunction& domain) const
    {
        RefPtr process = m_process.get();
        if (!process)
            return IPC::ValidationFailure::Ignore;

        if (m_shouldCheckWithoutSiteIsolation == ShouldCheckWithoutSiteIsolation::No && !firstPartyAccessIsAnswerable(*process))
            return std::nullopt;

        // An opaque origin has no host and so no registrable domain to compare
        auto&& derivedDomain = domain();
        if (derivedDomain.isEmpty())
            return std::nullopt;

        return checkFirstPartyAccess(*process, derivedDomain);
    }

    // Weak, so that constructing a validator cannot extend a process's life, and a validator that
    // outlives its process drops the message rather than crashing.
    WeakPtr<const WebProcessProxy> m_process;
    ShouldCheckWithoutSiteIsolation m_shouldCheckWithoutSiteIsolation;
};

// Use for a value naming the top-level site of a page rather than something the sending process
// speaks for itself: a cross-origin subframe's process legitimately observes and relays facts about
// the page it is part of, so the sender is not the judge. Whichever process hosts each participating
// page's main frame is asked instead.
class ProcessParticipatesInPageWithSite : public IPC::CanValidateUntrusted<ProcessParticipatesInPageWithSite> {
public:
    explicit ProcessParticipatesInPageWithSite(const WebProcessProxy& process)
        : m_process(process)
    {
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const WebCore::Site& site) const
    {
        RefPtr process = m_process.get();
        if (!process)
            return IPC::ValidationFailure::Ignore;

        if (!firstPartyAccessIsAnswerable(*process))
            return std::nullopt;

        return checkFirstPartyAccessResult(process->participatesInPageWithFirstPartySite(site));
    }

private:
    WeakPtr<const WebProcessProxy> m_process;
};

// Use to check if this process has committed a load for this exact (top origin, client origin) pair.
class ProcessCommittedClientOrigin : public IPC::CanValidateUntrusted<ProcessCommittedClientOrigin> {
public:
    explicit ProcessCommittedClientOrigin(const WebProcessProxy& process)
        : m_process(process)
    {
    }

    explicit ProcessCommittedClientOrigin(const IPC::Connection& connection)
        : ProcessCommittedClientOrigin(WebProcessProxy::fromConnection(connection))
    {
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const WebCore::ClientOrigin& origin) const
    {
        RefPtr process = m_process.get();
        if (!process)
            return IPC::ValidationFailure::Ignore;

        if (!process->hasCommittedClientOrigin(origin))
            return IPC::ValidationFailure::Terminate;
        return std::nullopt;
    }

private:
    WeakPtr<const WebProcessProxy> m_process;
};

class ProcessCommittedStorageClientOrigin : public IPC::CanValidateUntrusted<ProcessCommittedStorageClientOrigin> {
public:
    explicit ProcessCommittedStorageClientOrigin(const WebProcessProxy& process)
        : m_process(process)
    {
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const WebCore::ClientOrigin& origin) const
    {
        RefPtr process = m_process.get();
        if (!process)
            return IPC::ValidationFailure::Ignore;

        if (!process->hasCommittedStorageClientOrigin(origin))
            return IPC::ValidationFailure::Terminate;
        return std::nullopt;
    }

private:
    WeakPtr<const WebProcessProxy> m_process;
};

// Use for a URL a process reports as the start of one of its frames' loads, or that is about to become the frame's URL
// at commit. The process must host the URL's registrable domain, except for loads that are not placed in a process by
// site: WebFrameProxy::loadData (see FrameLoadState::isLoadDataURLExemptUntilCommit()), the PDF.js viewer and QuickLook
// previews.
class ProcessMayAdoptFrameURL : public IPC::CanValidateUntrusted<ProcessMayAdoptFrameURL> {
public:
    ProcessMayAdoptFrameURL(const WebProcessProxy& process, WebCore::FrameIdentifier frameID)
        : m_process(process)
        , m_frameID(frameID)
    {
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const URL& url) const
    {
        RefPtr process = m_process;
        if (!process)
            return IPC::ValidationFailure::Ignore;
        auto failure = ProcessSpeaksForDomain { *process }.checkUntrusted(url);
        if (!failure)
            return std::nullopt;
        RefPtr frame = WebFrameProxy::webFrame(m_frameID);
        if (!frame)
            return failure;
        if (frame->frameLoadState().isLoadDataURLExemptUntilCommit(url, process->coreProcessIdentifier()))
            return std::nullopt;
#if ENABLE(PDFJS)
        // PolicyChecker lets a PDF document's viewer iframe load webkit-pdfjs-viewer URLs without placing it by site.
        if (url.protocolIs("webkit-pdfjs-viewer"_s)) {
            if (RefPtr parent = frame->parentFrame(); parent && &parent->process() == process.get() && WebCore::MIMETypeRegistry::isPDFMIMEType(parent->mimeType()))
                return std::nullopt;
        }
#endif
#if USE(QUICK_LOOK)
        // PolicyChecker lets QuickLook preview URLs load without placing them by site.
        if (WebCore::isQuickLookPreviewURL(url))
            return std::nullopt;
#endif
        return failure;
    }

private:
    WeakPtr<const WebProcessProxy> m_process;
    WebCore::FrameIdentifier m_frameID;
};

// Use for a URL that becomes a frame's URL without a commit: a same-document navigation or document.open(). The frame's
// origin was settled at its last commit, so the URL may keep the frame's protocol, host and port. Otherwise, the process
// must host the URL's registrable domain. A blob: URL has no host or port of its own, so it is always checked that way.
class ProcessMayChangeFrameURLWithoutCommit : public IPC::CanValidateUntrusted<ProcessMayChangeFrameURLWithoutCommit> {
public:
    ProcessMayChangeFrameURLWithoutCommit(const WebProcessProxy& process, WebCore::FrameIdentifier frameID)
        : m_process(process)
        , m_frameID(frameID)
    {
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const URL& url) const
    {
        RefPtr process = m_process;
        if (!process)
            return IPC::ValidationFailure::Ignore;
        if (RefPtr frame = WebFrameProxy::webFrame(m_frameID); frame && !frame->url().isEmpty() && !url.protocolIsBlob() && protocolHostAndPortAreEqual(url, frame->url()))
            return std::nullopt;
        return ProcessSpeaksForDomain { *process }.checkUntrusted(url);
    }

private:
    WeakPtr<const WebProcessProxy> m_process;
    WebCore::FrameIdentifier m_frameID;
};

class ProcessHostsFrameInPage : public IPC::CanValidateUntrusted<ProcessHostsFrameInPage> {
public:
    explicit ProcessHostsFrameInPage(const WebProcessProxy& sender, const WebPageProxy& page)
        : m_sender(sender)
        , m_page(page)
    {
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const WebCore::FrameIdentifier& frameID) const
    {
        if (!m_sender || !m_page)
            return IPC::ValidationFailure::Ignore;

        RefPtr frame { WebFrameProxy::webFrame(frameID) };
        if (!frame || !frame->page())
            return IPC::ValidationFailure::Ignore;

        if (frame->page() != m_page.get())
            return IPC::ValidationFailure::Terminate;

        // The frame's previous process can still send messages for it until it receives LoadDidCommitInAnotherProcess.
        if (&frame->process() != m_sender.get())
            return IPC::ValidationFailure::Ignore;

        return std::nullopt;
    }

private:
    WeakPtr<const WebProcessProxy> m_sender;
    WeakPtr<const WebPageProxy> m_page;
};

class ProcessIsGeolocationWatcher : public IPC::CanValidateUntrusted<ProcessIsGeolocationWatcher> {
public:
    explicit ProcessIsGeolocationWatcher(const WebGeolocationManagerProxy& proxy, const WebProcessProxy& process)
        : m_proxy(proxy)
        , m_process(process)
    {
    }

    std::optional<IPC::ValidationFailure> checkUntrusted(const WebCore::RegistrableDomain& registrableDomain) const
    {
        RefPtr process = m_process;
        if (!process)
            return IPC::ValidationFailure::Ignore;
        if (!m_proxy->webProcessHasStartedUpdatingLocation(registrableDomain, *process))
            return IPC::ValidationFailure::Ignore;
        return std::nullopt;
    }

private:
    const Ref<const WebGeolocationManagerProxy> m_proxy;
    WeakPtr<const WebProcessProxy> m_process;
};

} // namespace WebKit

namespace IPC {

template<> struct IsValidationProcedureFor<WebKit::ProcessSpeaksForDomain, WebCore::SecurityOriginData> : std::true_type { };
template<> struct IsValidationProcedureFor<WebKit::ProcessSpeaksForDomain, WebCore::RegistrableDomain> : std::true_type { };
template<> struct IsValidationProcedureFor<WebKit::ProcessSpeaksForDomain, WebCore::Site> : std::true_type { };
template<> struct IsValidationProcedureFor<WebKit::ProcessSpeaksForDomain, URL> : std::true_type { };

template<> struct IsValidationProcedureFor<WebKit::ProcessParticipatesInPageWithSite, WebCore::Site> : std::true_type { };

template<> struct IsValidationProcedureFor<WebKit::ProcessCommittedClientOrigin, WebCore::ClientOrigin> : std::true_type { };
template<> struct IsValidationProcedureFor<WebKit::ProcessCommittedStorageClientOrigin, WebCore::ClientOrigin> : std::true_type { };

template<> struct IsValidationProcedureFor<WebKit::ProcessHostsFrameInPage, WebCore::FrameIdentifier> : std::true_type { };
template<> struct IsValidationProcedureFor<WebKit::ProcessIsGeolocationWatcher, WebCore::RegistrableDomain> : std::true_type { };
template<> struct IsValidationProcedureFor<WebKit::ProcessMayAdoptFrameURL, URL> : std::true_type { };
template<> struct IsValidationProcedureFor<WebKit::ProcessMayChangeFrameURLWithoutCommit, URL> : std::true_type { };

} // namespace IPC
