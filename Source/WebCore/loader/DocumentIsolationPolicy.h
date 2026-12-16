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

#include <WebCore/CrossOriginEmbedderPolicyValue.h>
#include <WebCore/IsSecureContext.h>
#include <WebCore/PlatformExportMacros.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class ResourceResponse;

struct ReportingClient;

enum class COEPDisposition : bool;
enum class CredentiallessSupport : bool;
enum class FetchOptionsDestination : uint8_t;

// https://wicg.github.io/document-isolation-policy/#dip-value
enum class DocumentIsolationPolicyValue : uint8_t {
    None,
    IsolateAndRequireCORP,
    IsolateAndCredentialless
};

// Document-Isolation-Policy values require the same of no-cors requests as the corresponding Cross-Origin-Embedder-Policy values.
constexpr bool isRequireCORP(CrossOriginEmbedderPolicyValue embedderPolicy, DocumentIsolationPolicyValue documentIsolationPolicy)
{
    return embedderPolicy == CrossOriginEmbedderPolicyValue::RequireCORP || documentIsolationPolicy == DocumentIsolationPolicyValue::IsolateAndRequireCORP;
}

constexpr bool isCredentialless(CrossOriginEmbedderPolicyValue embedderPolicy, DocumentIsolationPolicyValue documentIsolationPolicy)
{
    return embedderPolicy == CrossOriginEmbedderPolicyValue::Credentialless || documentIsolationPolicy == DocumentIsolationPolicyValue::IsolateAndCredentialless;
}

constexpr bool isCompatibleWithCrossOriginIsolation(CrossOriginEmbedderPolicyValue embedderPolicy, DocumentIsolationPolicyValue documentIsolationPolicy)
{
    return isRequireCORP(embedderPolicy, documentIsolationPolicy) || isCredentialless(embedderPolicy, documentIsolationPolicy);
}

// https://wicg.github.io/document-isolation-policy/#dip-struct
struct DocumentIsolationPolicy {
    DocumentIsolationPolicyValue value { DocumentIsolationPolicyValue::None };
    DocumentIsolationPolicyValue reportOnlyValue { DocumentIsolationPolicyValue::None };
    String reportingEndpoint;
    String reportOnlyReportingEndpoint;

    DocumentIsolationPolicy isolatedCopy() const & { return { value, reportOnlyValue, reportingEndpoint.isolatedCopy(), reportOnlyReportingEndpoint.isolatedCopy() }; }
    DocumentIsolationPolicy isolatedCopy() && { return { value, reportOnlyValue, WTF::move(reportingEndpoint).isolatedCopy(), WTF::move(reportOnlyReportingEndpoint).isolatedCopy() }; }

    friend bool operator==(const DocumentIsolationPolicy&, const DocumentIsolationPolicy&) = default;

    void addPolicyHeadersTo(ResourceResponse&) const;
};

// https://wicg.github.io/document-isolation-policy/#obtain-dip
WEBCORE_EXPORT DocumentIsolationPolicy obtainDocumentIsolationPolicy(const ResourceResponse&, IsSecureContext, CredentiallessSupport);
WEBCORE_EXPORT DocumentIsolationPolicy obtainDocumentIsolationPolicy(const URL&, DocumentIsolationPolicy headerPolicy, IsSecureContext, CredentiallessSupport);

WEBCORE_EXPORT DocumentIsolationPolicy parseDocumentIsolationPolicy(const ResourceResponse&);

// https://wicg.github.io/document-isolation-policy/#queue-a-document-isolation-policy-corp-violation-report
void sendDocumentIsolationPolicyCORPViolation(ReportingClient&, const URL& contextURL, const String& endpoint, COEPDisposition, FetchOptionsDestination, const URL& blockedURL);

} // namespace WebCore
