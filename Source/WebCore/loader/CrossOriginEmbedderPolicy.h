/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#include <wtf/text/StringView.h>
#include <wtf/text/WTFString.h>

namespace WTF {

class URL;

} // namespace WTF

using WTF::URL;

namespace WTF::Persistence {

class Decoder;
class Encoder;

} // namespace WTF::Persistence

namespace WebCore {

class LocalFrame;
class ResourceResponse;
class ScriptExecutionContext;

struct ReportingClient;
class SecurityOriginData;
struct SettingsValues;

enum class CredentiallessSupport : bool;
enum class FetchOptionsDestination : uint8_t;

// https://html.spec.whatwg.org/multipage/origin.html#embedder-policy
struct CrossOriginEmbedderPolicy {
    CrossOriginEmbedderPolicyValue value { CrossOriginEmbedderPolicyValue::UnsafeNone };
    CrossOriginEmbedderPolicyValue reportOnlyValue { CrossOriginEmbedderPolicyValue::UnsafeNone };
    RefPtr<StringImpl> reportingEndpoint;
    RefPtr<StringImpl> reportOnlyReportingEndpoint;

    CrossOriginEmbedderPolicy isolatedCopy() const &;
    WEBCORE_EXPORT CrossOriginEmbedderPolicy isolatedCopy() &&;
    void encode(WTF::Persistence::Encoder&) const;
    static std::optional<CrossOriginEmbedderPolicy> decode(WTF::Persistence::Decoder &);

    friend bool operator==(const CrossOriginEmbedderPolicy& a, const CrossOriginEmbedderPolicy& b)
    {
        return a.value == b.value
            && a.reportOnlyValue == b.reportOnlyValue
            && contentEquals(a.reportingEndpoint, b.reportingEndpoint)
            && contentEquals(a.reportOnlyReportingEndpoint, b.reportOnlyReportingEndpoint);
    }

    void addPolicyHeadersTo(ResourceResponse&) const;
    bool ignoreUnsupportedValues(CredentiallessSupport);
};

enum class COEPDisposition : bool { Reporting , Enforce };

enum class CredentiallessSupport : bool { No, Yes };
NODELETE WEBCORE_EXPORT CredentiallessSupport credentiallessSupport(bool crossOriginEmbedderPolicyCredentiallessEnabled);
NODELETE CredentiallessSupport credentiallessSupport(const SettingsValues&);

bool isRecognizedCrossOriginEmbedderPolicyToken(StringView, CredentiallessSupport);
bool isUnsupportedCrossOriginEmbedderPolicyToken(StringView, CredentiallessSupport);

WEBCORE_EXPORT CrossOriginEmbedderPolicy obtainCrossOriginEmbedderPolicy(const ResourceResponse&, IsSecureContext, CredentiallessSupport, const ScriptExecutionContext*);
WEBCORE_EXPORT void sendCOEPInheritenceViolation(ReportingClient&, const URL& embedderURL, StringImpl* endpoint, COEPDisposition, StringImpl* type, const URL& blockedURL);
void sendCOEPCORPViolation(ReportingClient&, const URL& embedderURL, StringImpl* endpoint, COEPDisposition, FetchOptionsDestination, const URL& blockedURL);

} // namespace WebCore
