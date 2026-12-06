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

#include "config.h"
#include "CrossOriginEmbedderPolicy.h"

#include "COEPInheritenceViolationReportBody.h"
#include "CORPViolationReportBody.h"
#include "FrameLoader.h"
#include "HTTPHeaderNames.h"
#include "JSFetchRequestDestination.h"
#include "LocalFrame.h"
#include "PingLoader.h"
#include "RFC8941.h"
#include "Report.h"
#include "ReportingClient.h"
#include "ResourceResponse.h"
#include "ScriptExecutionContext.h"
#include "Settings.h"
#include "ViolationReportType.h"
#include <wtf/persistence/PersistentCoders.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

static constexpr auto coepUnsafeNoneToken { "unsafe-none"_s };
static constexpr auto coepRequireCORPToken { "require-corp"_s };
static constexpr auto coepCredentiallessToken { "credentialless"_s };

CredentiallessSupport credentiallessSupport(bool crossOriginEmbedderPolicyCredentiallessEnabled)
{
    // FIXME: Omitting credentials doesn't protect resources that rely on their network position, so this has to
    // require Local Network Access or Opaque Response Blocking before CrossOriginEmbedderPolicyCredentiallessEnabled can become stable.
    return crossOriginEmbedderPolicyCredentiallessEnabled ? CredentiallessSupport::Yes : CredentiallessSupport::No;
}

CredentiallessSupport credentiallessSupport(const SettingsValues& settings)
{
    return credentiallessSupport(settings.crossOriginEmbedderPolicyCredentiallessEnabled);
}

bool isRecognizedCrossOriginEmbedderPolicyToken(StringView token, CredentiallessSupport credentiallessSupport)
{
    return token == coepRequireCORPToken || token == coepUnsafeNoneToken || (token == coepCredentiallessToken && credentiallessSupport == CredentiallessSupport::Yes);
}

bool isUnsupportedCrossOriginEmbedderPolicyToken(StringView token, CredentiallessSupport credentiallessSupport)
{
    return token == coepCredentiallessToken && credentiallessSupport == CredentiallessSupport::No;
}

bool CrossOriginEmbedderPolicy::ignoreUnsupportedValues(CredentiallessSupport credentiallessSupport)
{
    if (credentiallessSupport == CredentiallessSupport::Yes)
        return false;

    bool didIgnoreValue = false;
    if (value == CrossOriginEmbedderPolicyValue::Credentialless) {
        value = CrossOriginEmbedderPolicyValue::UnsafeNone;
        reportingEndpoint = nullptr;
        didIgnoreValue = true;
    }
    if (reportOnlyValue == CrossOriginEmbedderPolicyValue::Credentialless) {
        reportOnlyValue = CrossOriginEmbedderPolicyValue::UnsafeNone;
        reportOnlyReportingEndpoint = nullptr;
        didIgnoreValue = true;
    }
    return didIgnoreValue;
}

// https://html.spec.whatwg.org/multipage/origin.html#obtain-an-embedder-policy
CrossOriginEmbedderPolicy obtainCrossOriginEmbedderPolicy(const ResourceResponse& response, IsSecureContext isSecureContext, CredentiallessSupport credentiallessSupport, const ScriptExecutionContext* context)
{
    auto parseCOEPHeader = [&response, credentiallessSupport](HTTPHeaderName headerName, auto& value, auto& reportingEndpoint) {
        auto coepParsingResult = RFC8941::parseItemStructuredFieldValue(response.httpHeaderField(headerName));
        if (!coepParsingResult)
            return;
        auto* policyString = std::get_if<RFC8941::Token>(&coepParsingResult->first);
        if (!policyString)
            return;

        if (equal(policyString->string(), coepRequireCORPToken))
            value = CrossOriginEmbedderPolicyValue::RequireCORP;
        else if (equal(policyString->string(), coepCredentiallessToken) && credentiallessSupport == CredentiallessSupport::Yes)
            value = CrossOriginEmbedderPolicyValue::Credentialless;
        else
            return;
        if (auto* reportToString = coepParsingResult->second.getIf<RefPtr<StringImpl>>("report-to"_s))
            reportingEndpoint = *reportToString;
    };

    CrossOriginEmbedderPolicy policy;
    if (context && !context->settingsValues().crossOriginEmbedderPolicyEnabled)
        return policy;
    if (isSecureContext == IsSecureContext::No)
        return policy;

    parseCOEPHeader(HTTPHeaderName::CrossOriginEmbedderPolicy, policy.value, policy.reportingEndpoint);
    parseCOEPHeader(HTTPHeaderName::CrossOriginEmbedderPolicyReportOnly, policy.reportOnlyValue, policy.reportOnlyReportingEndpoint);
    return policy;
}

CrossOriginEmbedderPolicy CrossOriginEmbedderPolicy::isolatedCopy() const &
{
    return {
        value,
        reportOnlyValue,
        WTF::isolatedCopy(reportingEndpoint),
        WTF::isolatedCopy(reportOnlyReportingEndpoint)
    };
}

CrossOriginEmbedderPolicy CrossOriginEmbedderPolicy::isolatedCopy() &&
{
    return {
        value,
        reportOnlyValue,
        WTF::isolatedCopy(WTF::move(reportingEndpoint)),
        WTF::isolatedCopy(WTF::move(reportOnlyReportingEndpoint))
    };
}

void CrossOriginEmbedderPolicy::addPolicyHeadersTo(ResourceResponse& response) const
{
    auto token = [](CrossOriginEmbedderPolicyValue value) {
        return value == CrossOriginEmbedderPolicyValue::Credentialless ? coepCredentiallessToken : coepRequireCORPToken;
    };
    if (value != CrossOriginEmbedderPolicyValue::UnsafeNone) {
        if (isEmpty(reportingEndpoint))
            response.setHTTPHeaderField(HTTPHeaderName::CrossOriginEmbedderPolicy, StringImpl::create(token(value)).ptr());
        else
            response.setHTTPHeaderField(HTTPHeaderName::CrossOriginEmbedderPolicy, makeString(token(value), "; report-to=\""_s, reportingEndpoint, '\"'));
    }
    if (reportOnlyValue != CrossOriginEmbedderPolicyValue::UnsafeNone) {
        if (isEmpty(reportOnlyReportingEndpoint))
            response.setHTTPHeaderField(HTTPHeaderName::CrossOriginEmbedderPolicyReportOnly, StringImpl::create(token(reportOnlyValue)).ptr());
        else
            response.setHTTPHeaderField(HTTPHeaderName::CrossOriginEmbedderPolicyReportOnly, makeString(token(reportOnlyValue), "; report-to=\""_s, reportOnlyReportingEndpoint, '\"'));
    }
}

// https://html.spec.whatwg.org/multipage/origin.html#queue-a-cross-origin-embedder-policy-inheritance-violation
void sendCOEPInheritenceViolation(ReportingClient& reportingClient, const URL& embedderURL, StringImpl* endpoint, COEPDisposition disposition, StringImpl* type, const URL& blockedURL)
{
    Ref reportBody = COEPInheritenceViolationReportBody::create(disposition, blockedURL, AtomStringImpl::add(type));
    Ref report = Report::create("coep"_si, embedderURL.string(), WTF::move(reportBody));
    reportingClient.notifyReportObservers(WTF::move(report));

    if (isEmpty(endpoint))
        return;

    Ref reportFormData = Report::createReportFormDataForViolation("coep"_si, embedderURL, reportingClient.httpUserAgent(), endpoint, [&](auto& body) {
        body.setString("disposition"_si, disposition == COEPDisposition::Reporting ? "reporting"_si : "enforce"_si);
        body.setString("type"_si, type);
        body.setString("blockedURL"_si, PingLoader::sanitizeURLForReport(blockedURL));
    });
    RefPtr<StringImpl> endpointToken { endpoint };
    reportingClient.sendReportToEndpoints(embedderURL, { }, singleElementSpan(endpointToken), WTF::move(reportFormData), ViolationReportType::COEPInheritenceViolation);
}

// https://fetch.spec.whatwg.org/#queue-a-cross-origin-embedder-policy-corp-violation-report
void sendCOEPCORPViolation(ReportingClient& reportingClient, const URL& embedderURL, StringImpl* endpoint, COEPDisposition disposition, FetchOptions::Destination destination, const URL& blockedURL)
{
    // https://fetch.spec.whatwg.org/#serialize-a-response-url-for-reporting
    URL serializedBlockedURL = blockedURL;
    serializedBlockedURL.removeCredentials();
    serializedBlockedURL.removeFragmentIdentifier();

    Ref reportBody = CORPViolationReportBody::create(disposition, serializedBlockedURL, destination);
    Ref report = Report::create("coep"_si, embedderURL.string(), WTF::move(reportBody));
    reportingClient.notifyReportObservers(WTF::move(report));

    if (isEmpty(endpoint))
        return;

    Ref reportFormData = Report::createReportFormDataForViolation("coep"_si, embedderURL, reportingClient.httpUserAgent(), endpoint, [&](auto& body) {
        body.setString("disposition"_si, disposition == COEPDisposition::Reporting ? "reporting"_si : "enforce"_si);
        body.setString("type"_si, "corp"_si);
        body.setString("blockedURL"_si, serializedBlockedURL.string());
        body.setString("destination"_si, convertEnumerationToString(destination));
    });
    RefPtr<StringImpl> endpointToken { endpoint };
    reportingClient.sendReportToEndpoints(embedderURL, { }, singleElementSpan(endpointToken), WTF::move(reportFormData), ViolationReportType::CORPViolation);
}

void CrossOriginEmbedderPolicy::encode(WTF::Persistence::Encoder& encoder) const
{
    encoder << value << reportingEndpoint << reportOnlyValue << reportOnlyReportingEndpoint;
}

std::optional<CrossOriginEmbedderPolicy> CrossOriginEmbedderPolicy::decode(WTF::Persistence::Decoder& decoder)
{
    std::optional<CrossOriginEmbedderPolicyValue> value;
    decoder >> value;
    if (!value)
        return std::nullopt;

    std::optional<RefPtr<StringImpl>> reportingEndpoint;
    decoder >> reportingEndpoint;
    if (!reportingEndpoint)
        return std::nullopt;

    std::optional<CrossOriginEmbedderPolicyValue> reportOnlyValue;
    decoder >> reportOnlyValue;
    if (!reportOnlyValue)
        return std::nullopt;

    std::optional<RefPtr<StringImpl>> reportOnlyReportingEndpoint;
    decoder >> reportOnlyReportingEndpoint;
    if (!reportOnlyReportingEndpoint)
        return std::nullopt;

    return { {
        *value,
        *reportOnlyValue,
        WTF::move(*reportingEndpoint),
        WTF::move(*reportOnlyReportingEndpoint)
    } };
}

} // namespace WebCore
