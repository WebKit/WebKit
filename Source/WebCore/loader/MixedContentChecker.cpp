/*
 * Copyright (C) 2012 Google Inc. All rights reserved.
 * Copyright (C) 2013-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "MixedContentChecker.h"

#include "BlobURL.h"
#include "BlobURLOriginCache.h"
#include "ContentFilter.h"
#include "Document.h"
#include "DocumentQuirks.h"
#include "FrameLoader.h"
#include "IPAddressSpace.h"
#include "LegacySchemeRegistry.h"
#include "LocalFrameInlines.h"
#include "LocalFrameLoaderClient.h"
#include "SecurityOrigin.h"
#include "Settings.h"
#include <wtf/MainThread.h>
#include <wtf/URL.h>

namespace WebCore {

static bool isDocumentSecure(const Frame& frame)
{
    // FIXME: Use document.isDocumentSecure(), instead of comparing against "https" scheme, when all ports stop using loopback in LayoutTests
    // sandboxed iframes have an opaque origin so we should perform the mixed content check considering the origin
    // the iframe would have had if it were not sandboxed.
    if (RefPtr origin = frame.frameDocumentSecurityOrigin())
        return origin->protocol() == "https"_s || (origin->isOpaque() && frame.frameURLProtocol() == "https"_s);

    return false;
}

static bool isDataContextSecure(const Frame& frame)
{
    RefPtr currentFrame = frame;

    while (currentFrame) {
        RefPtr localFrame = dynamicDowncast<const LocalFrame>(currentFrame);
        RefPtr<Document> document;
        if (localFrame)
            document = localFrame->document();

        if (isDocumentSecure(*currentFrame))
            return true;

        RefPtr parentFrame = currentFrame->tree().parent();
        if (!parentFrame && localFrame)
            parentFrame = localFrame->loader().client().provisionalParentFrame();
        currentFrame = parentFrame;
    }

    return false;
}

static const Document* blobOwner(const SecurityOrigin& blobOrigin)
{
    if (!isMainThread())
        return nullptr;

    for (auto& document : Document::allDocuments()) {
        if (protect(document->securityOrigin())->isSameOriginAs(blobOrigin))
            return document.ptr();
    }
    return nullptr;
}

bool MixedContentChecker::isSecure(const URL& url)
{
    // Invalid URLs are secure, as are URLs which have a secure protocol.
    if (!url.isValid() || LegacySchemeRegistry::shouldTreatURLSchemeAsSecure(url.protocol()))
        return true;

    if (!url.protocolIsBlob())
        return false;

    // As per https://github.com/w3c/webappsec-mixed-content/issues/41, Blob URL is secure if the document that created it is secure.
    if (auto origin = BlobURLOriginCache::get(url)) {
        if (RefPtr document = blobOwner(*origin))
            return document->isSecureContext();
    }
    return isSecure(BlobURL::getOriginURL(url));
}

static bool isMixedContent(const Frame& frame, const URL& url)
{
    // Schemes handled by a scheme handler are authenticated by the embedder, so they are potentially
    // trustworthy URLs and never mixed content.
    // https://w3c.github.io/webappsec-secure-contexts/#is-origin-trustworthy
    if (LegacySchemeRegistry::schemeIsHandledBySchemeHandler(url.protocol()))
        return false;

    if (isDocumentSecure(frame) || (frame.frameURLProtocol() == "data"_s && isDataContextSecure(frame)))
        return !MixedContentChecker::isSecure(url);

    return false;
}

NODELETE static bool destinationIsImageAudioOrVideo(FetchOptions::Destination destination)
{
    return destination == FetchOptions::Destination::Audio || destination == FetchOptions::Destination::Image || destination == FetchOptions::Destination::Video;
}

NODELETE static bool destinationIsImageAndInitiatorIsImageset(FetchOptions::Destination destination, Initiator initiator)
{
    return destination == FetchOptions::Destination::Image && initiator == Initiator::Imageset;
}

// Only fetch() stamps a declared target address space onto its request, so every other load type needs
// one derived here.
static IPAddressSpace effectiveTargetAddressSpace(const Frame& frame, const URL& url, IPAddressSpace declaredTargetAddressSpace)
{
    if (declaredTargetAddressSpace != IPAddressSpace::Public)
        return declaredTargetAddressSpace;

    if (!frame.settings().localNetworkAccessEnabled())
        return declaredTargetAddressSpace;

    return determineIPAddressSpace(url);
}

bool MixedContentChecker::shouldUpgradeInsecureContent(LocalFrame& frame, IsUpgradable isUpgradable, const URL& url, FetchOptions::Destination destination, Initiator initiator, IPAddressSpace targetAddressSpace)
{
    RefPtr document = frame.document();
    if (!document || isUpgradable != IsUpgradable::Yes)
        return false;

    // https://www.w3.org/TR/mixed-content/#upgrade-algorithm
    // Editor’s Draft, 23 February 2023
    // 4.1. Upgrade a mixed content request to a potentially trustworthy URL, if appropriate
    if (!isMixedContent(frame, url))
        return false;

    // 4.1 The request's URL is not upgraded in the following cases.
    if (!canModifyRequest(url, destination, initiator, effectiveTargetAddressSpace(frame, url, targetAddressSpace)))
        return false;

    frame.reportMixedContentViolation(false, url);
    return true;
}

bool MixedContentChecker::canModifyRequest(const URL& url, FetchOptions::Destination destination, Initiator initiator, IPAddressSpace targetAddressSpace)
{
    // Deliberately `!= Public` rather than `== Local`, since Loopback is strictly more private than Local.
    if (targetAddressSpace != IPAddressSpace::Public)
        return false;
    // 4.1.1 request’s URL is a potentially trustworthy URL.
    if (url.protocolIs("https"_s) || LegacySchemeRegistry::schemeIsHandledBySchemeHandler(url.protocol()))
        return false;
    // 4.1.2 request’s URL’s host is an IP address.
    if (URL::hostIsIPAddress(url.host()) && !shouldTreatAsPotentiallyTrustworthy(url))
        return false;
    // 4.1.4 request’s destination is not "image", "audio", or "video".
    if (!destinationIsImageAudioOrVideo(destination))
        return false;
    // 4.1.5 request’s destination is "image" and request’s initiator is "imageset".
    if (destinationIsImageAndInitiatorIsImageset(destination, initiator))
        return false;
    return true;
}

static bool shouldAllowConnectionWithPotentiallyInsecureProtocol(Frame& frame, const URL& url, MixedContentChecker::IsUpgradable isUpgradable)
{
    if (RefPtr localFrame = dynamicDowncast<const LocalFrame>(frame); localFrame && protect(localFrame->document())->quirks().shouldAllowMixedContentConnectionToLoopback(url))
        return true;
    return shouldTreatAsPotentiallyTrustworthy(url) && isUpgradable == MixedContentChecker::IsUpgradable::Yes;
}

bool MixedContentChecker::shouldBlockRequest(Frame& frame, const URL& url, IsUpgradable isUpgradable, IPAddressSpace targetAddressSpace)
{
#if ENABLE(CONTENT_FILTERING) && HAVE(WEBCONTENTRESTRICTIONS)
    if (url == ContentFilter::blockedPageURL())
        return false;
#endif

    if (!isMixedContent(frame, url))
        return false;
    if (shouldAllowConnectionWithPotentiallyInsecureProtocol(frame, url, isUpgradable))
        return false;
    if (effectiveTargetAddressSpace(frame, url, targetAddressSpace) != IPAddressSpace::Public)
        return false;
    frame.reportMixedContentViolation(true, url);
    return true;
}

String MixedContentChecker::mixedContentViolationMessage(bool shouldUpgradeLocalhostAndIPAddressInMixedContent, bool blocked, const URL& current, const URL& target)
{
    auto isUpgradingLocalhostDisabled = !shouldUpgradeLocalhostAndIPAddressInMixedContent && shouldTreatAsPotentiallyTrustworthy(target);

    ASCIILiteral errorString = [&] {
        if (blocked)
            return "blocked and must"_s;
        if (isUpgradingLocalhostDisabled)
            return "not upgraded to HTTPS and must be served from the local host."_s;
        return "automatically upgraded and should"_s;
    }();

    return makeString((!blocked ? ""_s : "[blocked] "_s), "The page at "_s, current.stringCenterEllipsizedToLength(), " requested insecure content from "_s, target.stringCenterEllipsizedToLength(), ". This content was "_s, errorString, !isUpgradingLocalhostDisabled ? " be served over HTTPS.\n"_s : "\n"_s);
}

} // namespace WebCore
