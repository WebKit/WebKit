/*
 * Copyright (C) 2011 Google, Inc. All rights reserved.
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY GOOGLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ContentSecurityPolicyDirectiveList.h"

#include "ContentSecurityPolicyDirectiveNames.h"
#include "DocumentSecurityOrigin.h"
#include "HTTPParsers.h"
#include "LocalFrameInlines.h"
#include "SecurityContext.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/ParsingUtilities.h>
#include <wtf/text/StringParsingBuffer.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ContentSecurityPolicyDirectiveList);

template<typename CharacterType> NODELETE static bool isDirectiveNameCharacter(CharacterType c)
{
    return isASCIIAlphanumeric(c) || c == '-';
}

template<typename CharacterType> NODELETE static bool isDirectiveValueCharacter(CharacterType c)
{
    return isASCIIWhitespace(c) || (c >= 0x21 && c <= 0x7e); // Whitespace + VCHAR
}

NODELETE static inline bool checkEval(ContentSecurityPolicySourceListDirective* directive)
{
    return !directive || directive->allowEval();
}

NODELETE static inline bool checkTrustedEval(ContentSecurityPolicySourceListDirective* directive)
{
    return !directive || directive->allowTrustedEval();
}

NODELETE static inline bool checkWasmEval(ContentSecurityPolicySourceListDirective* directive)
{
    return !directive || directive->allowWasmEval();
}

NODELETE static inline bool checkInline(ContentSecurityPolicySourceListDirective* directive)
{
    return !directive || directive->allowInline();
}

static inline bool checkUnsafeHashes(ContentSecurityPolicySourceListDirective* directive, const Vector<ContentSecurityPolicyHash>& hashes)
{
    return !directive || directive->allowUnsafeHashes(hashes);
}

NODELETE static inline bool checkNonParserInsertedScripts(ContentSecurityPolicySourceListDirective* directive, ParserInserted parserInserted)
{
    if (!directive)
        return true;

    return directive->allowNonParserInsertedScripts() && parserInserted == ParserInserted::No;
}

static inline bool checkSource(ContentSecurityPolicySourceListDirective* directive, const URL& url, bool didReceiveRedirectResponse = false)
{
    return !directive || directive->allows(url, didReceiveRedirectResponse);
}

static inline bool checkHashes(ContentSecurityPolicySourceListDirective* directive, const Vector<ContentSecurityPolicyHash>& hashes)
{
    return !directive || directive->allows(hashes);
}

static inline bool checkNonce(ContentSecurityPolicySourceListDirective* directive, StringImpl* nonce)
{
    return !directive || directive->allows(nonce);
}

// Used to compute the comparison URL when checking frame-ancestors. We do this weird conversion so that child
// frames of a page with an opaque origin (e.g. about:blank) are not blocked due to their frame-ancestors policy
// and do not need to add the parent's URL to their policy. The latter could allow the child page to be framed
// by anyone. See <https://github.com/w3c/webappsec/issues/311> for more details.
static inline URL urlFromOrigin(const SecurityOrigin& origin)
{
    return { URL { }, origin.toString() };
}

static inline bool checkFrameAncestors(ContentSecurityPolicySourceListDirective* directive, const LocalFrame& frame)
{
    if (!directive)
        return true;
    bool didReceiveRedirectResponse = false;
    for (Ref localFrame : ancestorFrames<LocalFrame>(frame)) {
        URL origin = urlFromOrigin(protect(protect(localFrame->document())->securityOrigin()));
        if (!origin.isValid() || !directive->allows(origin, didReceiveRedirectResponse))
            return false;
    }
    return true;
}

static inline bool checkFrameAncestors(ContentSecurityPolicySourceListDirective* directive, const Vector<Ref<SecurityOrigin>>& ancestorOrigins)
{
    if (!directive)
        return true;
    bool didReceiveRedirectResponse = false;
    for (auto& origin : borrow(ancestorOrigins)) {
        URL originURL = urlFromOrigin(origin);
        if (!originURL.isValid() || !directive->allows(originURL, didReceiveRedirectResponse))
            return false;
    }
    return true;
}

static inline bool checkMediaType(ContentSecurityPolicyMediaListDirective* directive, StringImpl* type, StringImpl* typeAttribute)
{
    if (!directive)
        return true;
    if (isEmpty(typeAttribute) || StringView(typeAttribute).trim(deprecatedIsSpaceOrNewline) != type)
        return false;
    return directive->allows(type);
}

ContentSecurityPolicyDirectiveList::ContentSecurityPolicyDirectiveList(ContentSecurityPolicy& policy, ContentSecurityPolicyHeaderType type)
    : m_policy(policy)
    , m_headerType(type)
    , m_reportOnly(type == ContentSecurityPolicyHeaderType::Report)
{
}

std::unique_ptr<ContentSecurityPolicyDirectiveList> ContentSecurityPolicyDirectiveList::create(ContentSecurityPolicy& policy, StringImpl* header, ContentSecurityPolicyHeaderType type, ContentSecurityPolicy::PolicyFrom from)
{
    auto directives = makeUnique<ContentSecurityPolicyDirectiveList>(policy, type);
    directives->parse(header, from);

    if (!checkEval(directives->operativeDirective(directives->m_scriptSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrc).ptr())))
        directives->setEvalDisabledErrorMessage(makeString("Refused to evaluate a string as JavaScript because 'unsafe-eval' or 'trusted-types-eval' is not an allowed source of script in the following Content Security Policy directive: \""_s, directives->operativeDirective(directives->m_scriptSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrc).ptr())->text(), "\".\n"_s));

    if (checkTrustedEval(directives->operativeDirective(directives->m_scriptSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrc).ptr())))
        directives->setTrustedEvalEnabled(true);

    if (!checkWasmEval(directives->operativeDirective(directives->m_scriptSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrc).ptr())))
        directives->setWebAssemblyDisabledErrorMessage(makeString("Refused to create a WebAssembly object because 'unsafe-eval' or 'wasm-unsafe-eval' is not an allowed source of script in the following Content Security Policy directive: \""_s, directives->operativeDirective(directives->m_scriptSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrc).ptr())->text(), "\".\n"_s));

    if (directives->isReportOnly() && (directives->reportToTokens().isEmpty() && directives->reportURIs().isEmpty()))
        policy.reportMissingReportToTokens(header);

    return directives;
}

ContentSecurityPolicySourceListDirective* ContentSecurityPolicyDirectiveList::operativeDirectiveForWorkerSrc(ContentSecurityPolicySourceListDirective* directive, StringImpl* nameForReporting) const
{
    // worker-src defers to child-src, then script-src, then default-src (https://www.w3.org/TR/CSP3/#changes-from-level-2).
    if (directive) {
        directive->setNameForReporting(nameForReporting);
        return directive;
    }

    if (m_childSrc.get()) {
        m_childSrc->setNameForReporting(nameForReporting);
        return m_childSrc.get();
    }

    return operativeDirective(m_scriptSrc.get(), nameForReporting);
}

ContentSecurityPolicySourceListDirective* ContentSecurityPolicyDirectiveList::operativeDirective(ContentSecurityPolicySourceListDirective* directive, StringImpl* nameForReporting) const
{
    if (directive) {
        directive->setNameForReporting(nameForReporting);
        return directive;
    }

    if (m_defaultSrc.get())
        m_defaultSrc->setNameForReporting(nameForReporting);

    return m_defaultSrc.get();
}

ContentSecurityPolicySourceListDirective* ContentSecurityPolicyDirectiveList::operativeDirectiveScript(ContentSecurityPolicySourceListDirective* directive, StringImpl* nameForReporting) const
{
    if (directive) {
        directive->setNameForReporting(nameForReporting);
        return directive;
    }
    return operativeDirective(m_scriptSrc.get(), nameForReporting);
}

ContentSecurityPolicySourceListDirective* ContentSecurityPolicyDirectiveList::operativeDirectiveStyle(ContentSecurityPolicySourceListDirective* directive, StringImpl* nameForReporting) const
{
    if (directive) {
        directive->setNameForReporting(nameForReporting);
        return directive;
    }
    return operativeDirective(m_styleSrc.get(), nameForReporting);
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForUnsafeEval() const
{
    auto* operativeDirective = this->operativeDirective(m_scriptSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrc).ptr());
    if (checkEval(operativeDirective))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForUnsafeInlineScriptElement(StringImpl* nonce, const Vector<ContentSecurityPolicyHash>& hashes) const
{
    auto* operativeDirective = this->operativeDirectiveScript(m_scriptSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrcElem).ptr());
    if (checkHashes(operativeDirective, hashes)
        || checkNonce(operativeDirective, nonce)
        || checkInline(operativeDirective))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForInlineJavascriptURL(const Vector<ContentSecurityPolicyHash>& hashes) const
{
    auto* operativeDirective = this->operativeDirectiveScript(m_scriptSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrcElem).ptr());
    if (checkUnsafeHashes(operativeDirective, hashes)
        || checkInline(operativeDirective))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForInlineEventHandlers(const Vector<ContentSecurityPolicyHash>& hashes) const
{
    auto* operativeDirective = this->operativeDirectiveScript(m_scriptSrcAttr.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrcAttr).ptr());
    if (checkUnsafeHashes(operativeDirective, hashes)
        || checkInline(operativeDirective))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForScriptUnderStrictDynamic(StringImpl* nonce, const Vector<ContentSecurityPolicyHash>& hashes, const Vector<ResourceCryptographicDigest>& subResourceIntegrityDigests, const URL& url, ParserInserted parserInserted) const
{
    auto* operativeDirective = this->operativeDirectiveScript(m_scriptSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrcElem).ptr());
    bool isInline = url.isEmpty();
    if ((isInline && checkHashes(operativeDirective, hashes))
        || checkNonParserInsertedScripts(operativeDirective, parserInserted)
        || checkNonce(operativeDirective, nonce)
        || operativeDirective->containsAllHashes(subResourceIntegrityDigests)
        || (checkSource(operativeDirective, url) && !strictDynamicIncluded())
        || (isInline && checkInline(operativeDirective)))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForUnsafeInlineStyleElement(StringImpl* nonce, const Vector<ContentSecurityPolicyHash>& hashes) const
{
    auto* operativeDirective = this->operativeDirectiveStyle(m_styleSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::styleSrcElem).ptr());
    if (checkHashes(operativeDirective, hashes)
        || checkNonce(operativeDirective, nonce)
        || checkInline(operativeDirective))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForUnsafeInlineStyleAttribute(StringImpl* nonce, const Vector<ContentSecurityPolicyHash>& hashes) const
{
    auto* operativeDirective = this->operativeDirectiveStyle(m_styleSrcAttr.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::styleSrcAttr).ptr());
    if (checkUnsafeHashes(operativeDirective, hashes)
        || checkNonce(operativeDirective, nonce)
        || checkInline(operativeDirective))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForScriptNonce(StringImpl* nonce) const
{
    auto* operativeDirective = this->operativeDirectiveScript(m_scriptSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrc).ptr());
    if (checkNonce(operativeDirective, nonce))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForStyleNonce(StringImpl* nonce) const
{
    auto* operativeDirective = this->operativeDirectiveStyle(m_styleSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::styleSrc).ptr());
    if (checkNonce(operativeDirective, nonce))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForBaseURI(const URL& url) const
{
    if (checkSource(m_baseURI.get(), url))
        return nullptr;
    return m_baseURI.get();
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForChildContext(const URL& url, bool didReceiveRedirectResponse) const
{
    auto* operativeDirective = this->operativeDirective(m_childSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::childSrc).ptr());
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForConnectSource(const URL& url, bool didReceiveRedirectResponse) const
{
    auto* operativeDirective = this->operativeDirective(m_connectSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::connectSrc).ptr());
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForFont(const URL& url, bool didReceiveRedirectResponse) const
{
    auto* operativeDirective = this->operativeDirective(m_fontSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::fontSrc).ptr());
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForFormAction(const URL& url, bool didReceiveRedirectResponse) const
{
    if (checkSource(m_formAction.get(), url, didReceiveRedirectResponse))
        return nullptr;
    return m_formAction.get();
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForFrame(const URL& url, bool didReceiveRedirectResponse) const
{
    if (url.protocolIsAbout())
        return nullptr;

    // We must enforce the frame-src directive (if specified) before enforcing the child-src directive for a nested browsing
    // context by <https://w3c.github.io/webappsec-csp/2/#directive-child-src-nested> (29 August 2015).
    auto* operativeDirective = this->operativeDirective(m_frameSrc ? m_frameSrc.get() : m_childSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::frameSrc).ptr());
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForFrameAncestor(const LocalFrame& frame) const
{
    if (checkFrameAncestors(m_frameAncestors.get(), frame))
        return nullptr;
    return m_frameAncestors.get();
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForFrameAncestorOrigins(const Vector<Ref<SecurityOrigin>>& ancestorOrigins) const
{
    if (checkFrameAncestors(m_frameAncestors.get(), ancestorOrigins))
        return nullptr;
    return m_frameAncestors.get();
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForImage(const URL& url, bool didReceiveRedirectResponse) const
{
    auto* operativeDirective = this->operativeDirective(m_imgSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::imgSrc).ptr());
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForPrefetch(const URL& url, bool didReceiveRedirectResponse) const
{
    auto* operativeDirective = this->operativeDirective(m_prefetchSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::prefetchSrc).ptr());
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}

#if ENABLE(APPLICATION_MANIFEST)
const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForManifest(const URL& url, bool didReceiveRedirectResponse) const
{
    auto* operativeDirective = this->operativeDirective(m_manifestSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::manifestSrc).ptr());
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}
#endif // ENABLE(APPLICATION_MANIFEST)

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForMedia(const URL& url, bool didReceiveRedirectResponse) const
{
    auto* operativeDirective = this->operativeDirective(m_mediaSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::mediaSrc).ptr());
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForObjectSource(const URL& url, bool didReceiveRedirectResponse) const
{
    if (url.protocolIsAbout())
        return nullptr;
    auto* operativeDirective = this->operativeDirective(m_objectSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::objectSrc).ptr());
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}

// FIXME: typeAttribute should be a StringView throughout
const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForPluginType(StringImpl* type, StringImpl* typeAttribute) const
{
    if (checkMediaType(m_pluginTypes.get(), type, typeAttribute))
        return nullptr;
    return m_pluginTypes.get();
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForWorker(const URL& url, bool didReceiveRedirectResponse)
{
    auto* operativeDirective = this->operativeDirectiveForWorkerSrc(m_workerSrc.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::workerSrc).ptr());
    // Per https://github.com/w3c/webappsec-csp/issues/200 we should allow workers when the directive contains 'strict-dynamic'
    if (checkSource(operativeDirective, url, didReceiveRedirectResponse)
        || checkNonParserInsertedScripts(operativeDirective, ParserInserted::No))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForScript(const URL& url, bool didReceiveRedirectResponse, const Vector<ResourceCryptographicDigest>& subResourceIntegrityDigests, StringImpl* nonce) const
{
    auto* operativeDirective = this->operativeDirectiveScript(m_scriptSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrcElem).ptr());

    if (!operativeDirective
        || operativeDirective->containsAllHashes(subResourceIntegrityDigests)
        || checkNonce(operativeDirective, nonce)
        || (checkSource(operativeDirective, url, didReceiveRedirectResponse) && !strictDynamicIncluded()))
        return nullptr;

    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForStyle(const URL& url, bool didReceiveRedirectResponse, StringImpl* nonce) const
{
    auto* operativeDirective = this->operativeDirectiveStyle(m_styleSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::styleSrcElem).ptr());
    if (checkNonce(operativeDirective, nonce)
        || checkSource(operativeDirective, url, didReceiveRedirectResponse))
        return nullptr;
    return operativeDirective;
}

const ContentSecurityPolicyDirective* ContentSecurityPolicyDirectiveList::violatedDirectiveForTrustedTypesPolicy(StringImpl* value, bool isDuplicate, AllowTrustedTypePolicy& details) const
{
    auto* directive = m_trustedTypes.get();
    if (!directive || directive->allows(value, isDuplicate, details))
        return nullptr;
    return directive;
}

// policy            = directive-list
// directive-list    = [ directive *( ";" [ directive ] ) ]
//
void ContentSecurityPolicyDirectiveList::parse(StringImpl* policy, ContentSecurityPolicy::PolicyFrom policyFrom)
{
    // A meta tag delievered CSP could contain invalid HTTP header values depending on how it was formatted in the document.
    // We want to store the CSP as a valid HTTP header for e.g. blob URL inheritance.
    if (policyFrom == ContentSecurityPolicy::PolicyFrom::HTTPEquivMeta) {
        m_header = removeCharacters(trim(policy, isASCIIWhitespaceWithoutFF<char16_t>), [](auto c) {
            return c == 0x00 || c == '\r' || c == '\n';
        });
    } else
        m_header = policy;

    if (isEmpty(policy))
        return;

    readCharactersForParsing(policy, [&](auto buffer) {
        while (buffer.hasCharactersRemaining()) {
            auto directiveBegin = buffer.position();
            skipUntil(buffer, ';');

            if (auto directive = parseDirective(std::span { directiveBegin, buffer.position() })) {
                ASSERT(!isEmpty(directive->name));
                if (policyFrom == ContentSecurityPolicy::PolicyFrom::Inherited) {
                    if (directive->name == ContentSecurityPolicyDirectiveNames::upgradeInsecureRequests
                        || directive->name == ContentSecurityPolicyDirectiveNames::sandbox)
                        continue;
                } else if (policyFrom == ContentSecurityPolicy::PolicyFrom::HTTPEquivMeta) {
                    if (directive->name == ContentSecurityPolicyDirectiveNames::sandbox
                        || directive->name == ContentSecurityPolicyDirectiveNames::reportURI
                        || directive->name == ContentSecurityPolicyDirectiveNames::frameAncestors) {
                        m_policy->reportInvalidDirectiveInHTTPEquivMeta(RefPtr<StringImpl> { directive->name });
                        continue;
                    }
                } else if (policyFrom == ContentSecurityPolicy::PolicyFrom::InheritedForPluginDocument) {
                    if (directive->name != ContentSecurityPolicyDirectiveNames::pluginTypes
                        && directive->name != ContentSecurityPolicyDirectiveNames::reportURI
                        && directive->name != ContentSecurityPolicyDirectiveNames::reportTo)
                        continue;
                }
                addDirective(WTF::move(*directive));
            }

            ASSERT(buffer.atEnd() || *buffer == ';');
            skipExactly(buffer, ';');
        }
    });
}

// directive         = *WSP [ directive-name [ WSP directive-value ] ]
// directive-name    = 1*( ALPHA / DIGIT / "-" )
// directive-value   = *( WSP / <VCHAR except ";"> )
//
template<typename CharacterType> auto ContentSecurityPolicyDirectiveList::parseDirective(std::span<const CharacterType> span) -> std::optional<ParsedDirective>
{
    StringParsingBuffer buffer { span };
    skipWhile<isASCIIWhitespace>(buffer);

    // Empty directive (e.g. ";;;"). Exit early.
    if (buffer.atEnd())
        return std::nullopt;

    auto nameBegin = buffer.span();
    skipWhile<isDirectiveNameCharacter>(buffer);

    // The directive-name must be non-empty.
    if (nameBegin.data() == buffer.position()) {
        skipWhile<isNotASCIIWhitespace>(buffer);
        Ref<StringImpl> directiveName = StringImpl::create(nameBegin.first(buffer.position() - nameBegin.data()));
        m_policy->reportUnsupportedDirective(directiveName.ptr());
        return std::nullopt;
    }

    // Lowercase the directive name eagerly so downstream code can use case-sensitive comparisons.
    RefPtr<StringImpl> name = StringView { nameBegin.first(buffer.position() - nameBegin.data()) }.convertToASCIILowercase();

    if (buffer.atEnd())
        return ParsedDirective { WTF::move(name), { } };

    if (!skipExactly<isASCIIWhitespace>(buffer)) {
        skipWhile<isNotASCIIWhitespace>(buffer);
        Ref<StringImpl> directiveName = StringImpl::create(nameBegin.first(buffer.position() - nameBegin.data()));
        m_policy->reportUnsupportedDirective(directiveName.ptr());
        return std::nullopt;
    }

    skipWhile<isASCIIWhitespace>(buffer);

    auto valueBegin = buffer.span();
    skipWhile<isDirectiveValueCharacter>(buffer);

    if (!buffer.atEnd()) {
        Ref<StringImpl> value = StringImpl::create(valueBegin);
        m_policy->reportInvalidDirectiveValueCharacter(name.get(), value.ptr());
        return std::nullopt;
    }

    // The directive-value may be empty.
    if (valueBegin.data() == buffer.position())
        return ParsedDirective { WTF::move(name), { } };

    RefPtr<StringImpl> value = StringImpl::create(valueBegin.first(buffer.position() - valueBegin.data()));
    return ParsedDirective { WTF::move(name), WTF::move(value) };
}

void ContentSecurityPolicyDirectiveList::parseReportURI(ParsedDirective&& directive)
{
    if (!m_reportURIs.isEmpty()) {
        m_policy->reportDuplicateDirective(directive.name);
        return;
    }

    readCharactersForParsing(directive.value, [&](auto buffer) {
        auto begin = buffer.position();
        while (buffer.hasCharactersRemaining()) {
            skipWhile<isASCIIWhitespace>(buffer);

            auto urlBegin = buffer.position();
            skipWhile<isNotASCIIWhitespace>(buffer);

            if (urlBegin < buffer.position())
                m_reportURIs.append(substring(directive.value, urlBegin - begin, buffer.position() - urlBegin));
        }
    });
}

void ContentSecurityPolicyDirectiveList::parseReportTo(ParsedDirective&& directive)
{
    if (!m_reportToTokens.isEmpty()) {
        m_policy->reportDuplicateDirective(directive.name);
        return;
    }

    readCharactersForParsing(directive.value, [&](auto buffer) {
        auto begin = buffer.position();
        while (buffer.hasCharactersRemaining()) {
            skipWhile<isASCIIWhitespace>(buffer);

            auto urlBegin = buffer.position();
            skipWhile<isNotASCIIWhitespace>(buffer);

            if (urlBegin < buffer.position())
                m_reportToTokens.append(substring(directive.value, urlBegin - begin, buffer.position() - urlBegin));
        }
    });
}

void ContentSecurityPolicyDirectiveList::parseRequireTrustedTypesFor(ParsedDirective&& directive)
{
    if (m_requireTrustedTypesForScript) {
        m_policy->reportDuplicateDirective(directive.name);
        return;
    }

    readCharactersForParsing(directive.value, [&](auto buffer) {
        while (buffer.hasCharactersRemaining()) {
            skipWhile<isASCIIWhitespace>(buffer);
            if (buffer.atEnd()) {
                m_policy->reportEmptyRequireTrustedTypesForDirective();
                continue;
            }

            auto begin = buffer.position();
            if (skipExactlyIgnoringASCIICase(buffer, "'script'"_s) && (buffer.atEnd() || isASCIIWhitespace(*buffer)))
                m_requireTrustedTypesForScript = true;
            else {
                skipWhile<isNotASCIIWhitespace>(buffer);
                Ref<StringImpl> sinkGroup = StringImpl::create(std::span { begin, buffer.position() });
                m_policy->reportInvalidTrustedTypesSinkGroup(sinkGroup.ptr());
                continue;
            }

            ASSERT(buffer.atEnd() || isASCIIWhitespace(*buffer));
        }
    });
}

template<class CSPDirectiveType>
void ContentSecurityPolicyDirectiveList::setCSPDirective(ParsedDirective&& directive, const std::unique_ptr<CSPDirectiveType>& existingDirective)
{
    if (existingDirective) {
        m_policy->reportDuplicateDirective(directive.name);
        return;
    }
    lazyInitialize(existingDirective, makeUnique<CSPDirectiveType>(*this, WTF::move(directive.name), WTF::move(directive.value)));
}

void ContentSecurityPolicyDirectiveList::applySandboxPolicy(ParsedDirective&& directive)
{
    if (m_reportOnly) {
        m_policy->reportInvalidDirectiveInReportOnlyMode(directive.name);
        return;
    }
    if (m_haveSandboxPolicy) {
        m_policy->reportDuplicateDirective(directive.name);
        return;
    }
    m_haveSandboxPolicy = true;
    RefPtr<StringImpl> invalidTokens;
    m_policy->enforceSandboxFlags(SecurityContext::parseSandboxPolicy(WTF::move(directive.value), invalidTokens));
    if (invalidTokens)
        m_policy->reportInvalidSandboxFlags(invalidTokens);
}

void ContentSecurityPolicyDirectiveList::setUpgradeInsecureRequests(ParsedDirective&& directive)
{
    if (m_reportOnly) {
        m_policy->reportInvalidDirectiveInReportOnlyMode(WTF::move(directive.name));
        return;
    }
    if (m_upgradeInsecureRequests) {
        m_policy->reportDuplicateDirective(WTF::move(directive.name));
        return;
    }
    m_upgradeInsecureRequests = true;
    m_policy->setUpgradeInsecureRequests(true);
}

void ContentSecurityPolicyDirectiveList::setBlockAllMixedContentEnabled(ParsedDirective&& directive)
{
    if (m_hasBlockAllMixedContentDirective) {
        m_policy->reportDuplicateDirective(WTF::move(directive.name));
        return;
    }
    m_hasBlockAllMixedContentDirective = true;
}

void ContentSecurityPolicyDirectiveList::addDirective(ParsedDirective&& directive)
{
    ASSERT(!isEmpty(directive.name));

    if (equal(directive.name, ContentSecurityPolicyDirectiveNames::defaultSrc)) {
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_defaultSrc);
        m_policy->addHashAlgorithmsForInlineScripts(m_defaultSrc->hashAlgorithmsUsed());
        m_policy->addHashAlgorithmsForInlineStylesheets(m_defaultSrc->hashAlgorithmsUsed());
    } else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::scriptSrc)) {
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_scriptSrc);
        m_policy->addHashAlgorithmsForInlineScripts(m_scriptSrc->hashAlgorithmsUsed());
    } else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::scriptSrcElem)) {
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_scriptSrcElem);
        m_policy->addHashAlgorithmsForInlineScripts(m_scriptSrcElem->hashAlgorithmsUsed());
    } else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::scriptSrcAttr)) {
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_scriptSrcAttr);
        m_policy->addHashAlgorithmsForInlineScripts(m_scriptSrcAttr->hashAlgorithmsUsed());
    } else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::styleSrc)) {
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_styleSrc);
        m_policy->addHashAlgorithmsForInlineStylesheets(m_styleSrc->hashAlgorithmsUsed());
    } else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::styleSrcElem)) {
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_styleSrcElem);
        m_policy->addHashAlgorithmsForInlineStylesheets(m_styleSrcElem->hashAlgorithmsUsed());
    } else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::styleSrcAttr)) {
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_styleSrcAttr);
        m_policy->addHashAlgorithmsForInlineStylesheets(m_styleSrcAttr->hashAlgorithmsUsed());
    } else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::objectSrc))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_objectSrc);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::workerSrc))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_workerSrc);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::frameSrc)) {
        // FIXME: Log to console "The frame-src directive is deprecated. Use the child-src directive instead."
        // See <https://bugs.webkit.org/show_bug.cgi?id=155773>.
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_frameSrc);
    } else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::imgSrc))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_imgSrc);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::fontSrc))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_fontSrc);
#if ENABLE(APPLICATION_MANIFEST)
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::manifestSrc))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_manifestSrc);
#endif
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::mediaSrc))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_mediaSrc);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::connectSrc))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_connectSrc);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::childSrc))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_childSrc);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::formAction))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_formAction);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::baseURI))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_baseURI);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::frameAncestors))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_frameAncestors);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::pluginTypes)) {
        auto name = directive.name;
        setCSPDirective<ContentSecurityPolicyMediaListDirective>(WTF::move(directive), m_pluginTypes);
        m_policy->reportDeprecatedDirectiveToConsole(name);
    } else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::prefetchSrc))
        setCSPDirective<ContentSecurityPolicySourceListDirective>(WTF::move(directive), m_prefetchSrc);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::sandbox))
        applySandboxPolicy(WTF::move(directive));
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::reportTo))
        parseReportTo(WTF::move(directive));
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::reportURI))
        parseReportURI(WTF::move(directive));
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::upgradeInsecureRequests))
        setUpgradeInsecureRequests(WTF::move(directive));
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::blockAllMixedContent))
        setBlockAllMixedContentEnabled(WTF::move(directive));
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::trustedTypes))
        setCSPDirective<ContentSecurityPolicyTrustedTypesDirective>(WTF::move(directive), m_trustedTypes);
    else if (equal(directive.name, ContentSecurityPolicyDirectiveNames::requireTrustedTypesFor))
        parseRequireTrustedTypesFor(WTF::move(directive));
    else
        m_policy->reportUnsupportedDirective(WTF::move(directive.name));
}

bool ContentSecurityPolicyDirectiveList::strictDynamicIncluded() const
{
    ContentSecurityPolicySourceListDirective* directive = this->operativeDirectiveScript(m_scriptSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrc).ptr());
    return directive && directive->allowNonParserInsertedScripts();
}

bool ContentSecurityPolicyDirectiveList::shouldReportSample(StringImpl* violatedDirective) const
{
    ContentSecurityPolicySourceListDirective* directive = nullptr;
    if (startsWith(violatedDirective, StringView { ContentSecurityPolicyDirectiveNames::styleSrc }))
        directive = m_styleSrc.get();
    else if (startsWith(violatedDirective, StringView { ContentSecurityPolicyDirectiveNames::scriptSrc }))
        directive = m_scriptSrc.get();
    else if (startsWith(violatedDirective, StringView { ContentSecurityPolicyDirectiveNames::trustedTypes }))
        return true;
    else if (startsWith(violatedDirective, StringView { ContentSecurityPolicyDirectiveNames::requireTrustedTypesFor }))
        return true;

    return directive && directive->shouldReportSample();
}

const ContentSecurityPolicySourceListDirective* ContentSecurityPolicyDirectiveList::hashReportDirectiveForScript() const
{
    auto* directive = this->operativeDirectiveScript(m_scriptSrcElem.get(), StringImpl::create(ContentSecurityPolicyDirectiveNames::scriptSrcElem).ptr());
    if (!directive || !directive->reportHash())
        return nullptr;
    return directive;
}

HashAlgorithmSet ContentSecurityPolicyDirectiveList::reportHash() const
{
    auto* directive = hashReportDirectiveForScript();
    return directive ? directive->reportHash() : 0;
}

} // namespace WebCore
