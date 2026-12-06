/*
 * Copyright (C) 2007-2018 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/AgentClusterIdentifier.h>
#include <WebCore/SecurityOriginData.h>
#include <wtf/Ref.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class OriginAccessPatterns;

class SecurityOrigin : public ThreadSafeRefCounted<SecurityOrigin> {
public:
    enum class Policy : uint8_t {
        AlwaysDeny = 0,
        AlwaysAllow,
        Ask
    };

    // https://url.spec.whatwg.org/#concept-url-origin
    WEBCORE_EXPORT static Ref<SecurityOrigin> create(const URL&);
    WEBCORE_EXPORT static Ref<SecurityOrigin> createForBlobURL(const URL&);
    WEBCORE_EXPORT static Ref<SecurityOrigin> createOpaque();
    WEBCORE_EXPORT static SecurityOrigin& opaqueOrigin();

    WEBCORE_EXPORT static Ref<SecurityOrigin> createFromString(StringImpl* WTF_NULLABLE);
    WEBCORE_EXPORT static Ref<SecurityOrigin> create(StringImpl* WTF_NULLABLE protocol, StringImpl* WTF_NULLABLE host, std::optional<uint16_t> port);
    WEBCORE_EXPORT static Ref<SecurityOrigin> create(SecurityOriginData&&);
    WEBCORE_EXPORT static Ref<SecurityOrigin> create(WebCore::SecurityOriginData&&, RefPtr<StringImpl>&& domain, RefPtr<StringImpl>&& filePath, bool universalAccess, bool domainWasSetInDOM, bool canLoadLocalResources, bool enforcesFilePathSeparation, bool needsStorageAccessFromFileURLsQuirk, std::optional<bool> isPotentiallyTrustworthy, bool isLocal);

    // QuickLook documents are in non-local origins even when loaded from file: URLs. They need to
    // be allowed to display their own file: URLs in order to perform reloads and same-document
    // navigations. This lets those documents specify the file path that should be allowed to be
    // displayed from their non-local origin.
    static Ref<SecurityOrigin> createNonLocalWithAllowedFilePath(const URL&, StringImpl* WTF_NULLABLE filePath);

    // Create a deep copy of this SecurityOrigin. This method is useful
    // when marshalling a SecurityOrigin to another thread.
    WEBCORE_EXPORT Ref<SecurityOrigin> isolatedCopy() const;

    // Set the domain property of this security origin to newDomain. This
    // function does not check whether newDomain is a suffix of the current
    // domain. The caller is responsible for validating newDomain.
    void setDomainFromDOM(StringImpl* WTF_NULLABLE newDomain);
    bool domainWasSetInDOM() const { return m_domainWasSetInDOM; }

    const RefPtr<StringImpl>& protocol() const LIFETIME_BOUND { return m_data.protocol(); }
    const RefPtr<StringImpl>& host() const LIFETIME_BOUND { return m_data.host(); }
    const RefPtr<StringImpl>& domain() const LIFETIME_BOUND { return m_domain; }
    std::optional<uint16_t> port() const { return m_data.port(); }

    static bool shouldIgnoreHost(const URL&);

    // Returns true if a given URL is secure, based either directly on its
    // own protocol, or, for blob:, on the protocol of its "inner URL"
    WEBCORE_EXPORT static bool isSecure(const URL&);

    // This method implements the "same origin-domain" algorithm from the HTML Standard:
    // https://html.spec.whatwg.org/#same-origin-domain
    // Returns true if this SecurityOrigin can script objects in the given
    // SecurityOrigin. For example, call this function before allowing
    // script from one security origin to read or write objects from
    // another SecurityOrigin.
    WEBCORE_EXPORT bool isSameOriginDomain(const SecurityOrigin&) const;

    // Returns true if this SecurityOrigin can read content retrieved from
    // the given URL. For example, call this function before issuing
    // XMLHttpRequests.
    WEBCORE_EXPORT bool canRequest(const URL&, const OriginAccessPatterns&) const;

    // Returns true if this SecurityOrigin can receive drag content from the
    // initiator. For example, call this function before allowing content to be
    // dropped onto a target.
    bool canReceiveDragData(const SecurityOrigin& dragInitiator) const;

    // Returns true if |document| can display content from the given URL (e.g.,
    // in an iframe or as an image). For example, web sites generally cannot
    // display content from the user's files system.
    WEBCORE_EXPORT bool canDisplay(const URL&, const OriginAccessPatterns&) const;

    // Returns true if this SecurityOrigin can load local resources, such
    // as images, iframes, and style sheets, and can link to local URLs.
    // For example, call this function before creating an iframe to a
    // file:// URL.
    //
    // Note: A SecurityOrigin might be allowed to load local resources
    //       without being able to issue an XMLHttpRequest for a local URL.
    //       To determine whether the SecurityOrigin can issue an
    //       XMLHttpRequest for a URL, call canRequest(url).
    bool canLoadLocalResources() const { return m_canLoadLocalResources; }

    // Explicitly grant the ability to load local resources to this
    // SecurityOrigin.
    //
    // Note: This method exists only to support backwards compatibility
    //       with older versions of WebKit.
    NODELETE void grantLoadLocalResources();

    // Explicitly grant the ability to access very other SecurityOrigin.
    //
    // WARNING: This is an extremely powerful ability. Use with caution!
    NODELETE WEBCORE_EXPORT void grantUniversalAccess();
    bool hasUniversalAccess() const { return m_universalAccess; }

    NODELETE void grantStorageAccessFromFileURLsQuirk();
    bool needsStorageAccessFromFileURLsQuirk() const { return m_needsStorageAccessFromFileURLsQuirk; }

    WEBCORE_EXPORT RefPtr<StringImpl> domainForCachePartition() const;
    NODELETE Policy canShowNotifications() const;

    // The local SecurityOrigin is the most privileged SecurityOrigin.
    // The local SecurityOrigin can script any document, navigate to local
    // resources, and can set arbitrary headers on XMLHttpRequests.
    bool isLocal() const { return m_isLocal; }

    // The origin is a globally unique identifier assigned when the Document is
    // created. http://www.whatwg.org/specs/web-apps/current-work/#sandboxOrigin
    //
    // There's a subtle difference between an opaque origin and an origin that
    // has the SandboxFlag::Origin flag set. The latter implies the former, and, in
    // addition, the SandboxFlag::Origin flag is inherited by iframes.
    bool isOpaque() const { return m_data.isOpaque(); }

    // Marks a file:// origin as being in a domain defined by its path.
    // FIXME 81578: The naming of this is confusing. Files with restricted access to other local files
    // still can have other privileges that can be remembered, thereby not making them unique.
    NODELETE void setEnforcesFilePathSeparation();
    bool enforcesFilePathSeparation() const { return m_enforcesFilePathSeparation; }

    // Convert this SecurityOrigin into a string. The string
    // representation of a SecurityOrigin is similar to a URL, except it
    // lacks a path component. The string representation does not encode
    // the value of the SecurityOrigin's domain property.
    //
    // When using the string value, it's important to remember that it might be
    // "null". This happens when this SecurityOrigin is opaque. For example,
    // this SecurityOrigin might have come from a sandboxed iframe, the
    // SecurityOrigin might be empty, or we might have explicitly decided that
    // we shouldTreatURLSchemeAsNoAccess.
    WEBCORE_EXPORT RefPtr<StringImpl> toString() const;

    // Similar to toString(), but does not take into account any factors that
    // could make the string return "null".
    WEBCORE_EXPORT RefPtr<StringImpl> toRawString() const;

    WEBCORE_EXPORT URL toURL() const;

    // This method checks for equality between SecurityOrigins, not whether
    // one origin can access another. It is used for hash table keys.
    // For access checks, use isSameOriginDomain().
    // FIXME: If this method is really only useful for hash table keys, it
    // should be refactored into SecurityOriginHash.
    WEBCORE_EXPORT bool equal(const SecurityOrigin&) const;

    // This method checks for equality, ignoring the value of document.domain
    // (and whether it was set) but considering the host. It is used for postMessage.
    WEBCORE_EXPORT bool isSameSchemeHostPort(const SecurityOrigin&) const;

    // This method implements the "same origin" algorithm from the HTML Standard:
    // https://html.spec.whatwg.org/multipage/browsers.html#same-origin
    WEBCORE_EXPORT bool isSameOriginAs(const SecurityOrigin&) const;

    // This method implements "same site" algorithm from the HTML Standard:
    // https://html.spec.whatwg.org/multipage/origin.html#same-site
    WEBCORE_EXPORT bool isSameSiteAs(const SecurityOrigin&) const;

    // This method implements the "is a registrable domain suffix of or is equal to" algorithm from the HTML Standard:
    // https://html.spec.whatwg.org/multipage/origin.html#is-a-registrable-domain-suffix-of-or-is-equal-to
    WEBCORE_EXPORT bool isMatchingRegistrableDomainSuffix(StringImpl* WTF_NULLABLE, bool treatIPAddressAsDomain = false) const;

    WEBCORE_EXPORT bool isPotentiallyTrustworthy() const;

    WEBCORE_EXPORT static bool isLocalHostOrLoopbackIPAddress(StringView);
    WEBCORE_EXPORT static bool isLocalhostAddress(StringView);

    const SecurityOriginData& data() const LIFETIME_BOUND { return m_data; }

    // This method checks that the scheme for this origin is an HTTP-family
    // scheme, e.g. HTTP and HTTPS.
    bool isHTTPFamily() const { return WTF::equal(m_data.protocol(), "http"_s) || WTF::equal(m_data.protocol(), "https"_s); }

private:
    friend struct IPC::ArgumentCoder<SecurityOrigin>;
    WEBCORE_EXPORT SecurityOrigin();
    explicit SecurityOrigin(const URL&);
    explicit SecurityOrigin(const SecurityOrigin* WTF_NONNULL other);
    explicit SecurityOrigin(SecurityOriginData&&);
    void initializeShared(const URL&);

    NODELETE bool hasLocalUnseparatedPath(const SecurityOrigin&) const;

    enum class ShouldAllowFromThirdParty : uint8_t { AlwaysAllowFromThirdParty, MaybeAllowFromThirdParty };
    WEBCORE_EXPORT bool canAccessStorage(const SecurityOrigin* WTF_NULLABLE, ShouldAllowFromThirdParty = ShouldAllowFromThirdParty::MaybeAllowFromThirdParty) const;

    SecurityOriginData m_data;
    RefPtr<StringImpl> m_domain;
    RefPtr<StringImpl> m_filePath;
    bool m_universalAccess { false };
    bool m_domainWasSetInDOM { false };
    bool m_canLoadLocalResources { false };
    bool m_enforcesFilePathSeparation { false };
    bool m_needsStorageAccessFromFileURLsQuirk { false };
    mutable std::optional<bool> m_isPotentiallyTrustworthy;
    bool m_isLocal { false };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refSecurityOrigin, derefSecurityOrigin);

WEBCORE_EXPORT bool shouldTreatAsPotentiallyTrustworthy(const URL&);
WEBCORE_EXPORT bool isURLPotentiallyTrustworthy(const URL&);

// Returns true if the Origin header values serialized from these two origins would be the same.
bool serializedOriginsMatch(const SecurityOrigin&, const SecurityOrigin&);
bool serializedOriginsMatch(const SecurityOrigin* WTF_NULLABLE origin1, const SecurityOrigin* WTF_NULLABLE origin2);

inline bool canAccessAgentCluster(const SecurityOrigin& origin, std::optional<AgentClusterIdentifier> agentClusterIdentifier, std::optional<AgentClusterIdentifier> targetAgentClusterIdentifier)
{
    return origin.hasUniversalAccess() || mayBeInSameAgentCluster(agentClusterIdentifier, targetAgentClusterIdentifier);
}

// https://html.spec.whatwg.org/multipage/browsers.html#isplatformobjectsameorigin-(-o-)
// For checks that let one document reach another's objects or run script in it. Unlike HTML, this also
// requires the same agent cluster: https://github.com/WICG/document-isolation-policy/issues/11
inline bool isPlatformObjectSameOrigin(const SecurityOrigin& origin, std::optional<AgentClusterIdentifier> agentClusterIdentifier, const SecurityOrigin& targetOrigin, std::optional<AgentClusterIdentifier> targetAgentClusterIdentifier)
{
    return origin.isSameOriginDomain(targetOrigin) && canAccessAgentCluster(origin, agentClusterIdentifier, targetAgentClusterIdentifier);
}

inline void add(Hasher& hasher, const SecurityOrigin& origin)
{
    add(hasher, origin.data());
}

} // namespace WebCore

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refSecurityOrigin(WebCore::SecurityOrigin* WTF_NONNULL obj)
{
    obj->ref();
}

inline void derefSecurityOrigin(WebCore::SecurityOrigin* WTF_NONNULL obj)
{
    obj->deref();
}
#endif

namespace WTF {

// The content-based DefaultHash specialization for Ref<SecurityOrigin> is
// declared here but intentionally defined only in SecurityOriginHash.h. Using
// Ref<SecurityOrigin> as a hash-table key without including SecurityOriginHash.h
// is therefore a hard compile error (instantiating an incomplete DefaultHash)
// rather than a silent fall back to pointer hashing.
template<typename> struct DefaultHash;
template<> struct DefaultHash<Ref<WebCore::SecurityOrigin>>; // Defined in SecurityOriginHash.h

} // namespace WTF
