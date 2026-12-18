/*
 * Copyright (C) 2022-2026 Apple Inc. All rights reserved.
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
#include "CSPViolationReportBody.h"

#include "ContentSecurityPolicyClient.h"
#include "FormData.h"
#include "SecurityPolicyViolationEvent.h"
#include <wtf/JSONValues.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

using Init = SecurityPolicyViolationEventInit;

WTF_MAKE_TZONE_ALLOCATED_IMPL(CSPViolationReportBody);

CSPViolationReportBody::CSPViolationReportBody(Init&& init)
    : m_documentURL(WTF::move(init.documentURI))
    , m_referrer(init.referrer.isNull() ? emptyString() : WTF::move(init.referrer))
    , m_blockedURL(WTF::move(init.blockedURI))
    , m_effectiveDirective(WTF::move(init.effectiveDirective))
    , m_originalPolicy(WTF::move(init.originalPolicy))
    , m_sourceFile(WTF::move(init.sourceFile))
    , m_sample(WTF::move(init.sample))
    , m_disposition(init.disposition)
    , m_statusCode(init.statusCode)
    , m_lineNumber(m_sourceFile.isNull() ? std::nullopt : std::optional<uint64_t>(init.lineNumber))
    , m_columnNumber(m_sourceFile.isNull() ? std::nullopt : std::optional<uint64_t>(init.columnNumber))
{
}

CSPViolationReportBody::CSPViolationReportBody(String&& documentURL, String&& referrer, String&& blockedURL, String&& effectiveDirective, String&& originalPolicy, String&& sourceFile, String&& sample, SecurityPolicyViolationEventDisposition disposition, unsigned short statusCode, std::optional<uint64_t> lineNumber, std::optional<uint64_t> columnNumber)
    : m_documentURL(WTF::move(documentURL))
    , m_referrer(WTF::move(referrer))
    , m_blockedURL(WTF::move(blockedURL))
    , m_effectiveDirective(WTF::move(effectiveDirective))
    , m_originalPolicy(WTF::move(originalPolicy))
    , m_sourceFile(WTF::move(sourceFile))
    , m_sample(WTF::move(sample))
    , m_disposition(disposition)
    , m_statusCode(statusCode)
    , m_lineNumber(m_sourceFile.isNull() ? std::nullopt : std::optional<uint64_t>(lineNumber))
    , m_columnNumber(m_sourceFile.isNull() ? std::nullopt : std::optional<uint64_t>(columnNumber))
{
}

Ref<CSPViolationReportBody> CSPViolationReportBody::create(Init&& init)
{
    return adoptRef(*new CSPViolationReportBody(WTF::move(init)));
}

Ref<CSPViolationReportBody> CSPViolationReportBody::create(String&& documentURL, String&& referrer, String&& blockedURL, String&& effectiveDirective, String&& originalPolicy, String&& sourceFile, String&& sample, SecurityPolicyViolationEventDisposition disposition, unsigned short statusCode, std::optional<uint64_t> lineNumber, std::optional<uint64_t> columnNumber)
{
    return adoptRef(*new CSPViolationReportBody(WTF::move(documentURL), WTF::move(referrer), WTF::move(blockedURL), WTF::move(effectiveDirective), WTF::move(originalPolicy), WTF::move(sourceFile), WTF::move(sample), disposition, statusCode, lineNumber, columnNumber));
}

const String& CSPViolationReportBody::type() const
{
    static NeverDestroyed<const String> cspReportType(MAKE_STATIC_STRING_IMPL("csp-violation"));
    return cspReportType;
}

Ref<FormData> CSPViolationReportBody::createReportFormDataForViolation(bool usesReportTo, bool isReportOnly) const
{
    // We need to be careful here when deciding what information to send to the
    // report-uri. Currently, we send only the current document's URL and the
    // directive that was violated. The document's URL is safe to send because
    // it's the document itself that's requesting that it be sent. You could
    // make an argument that we shouldn't send HTTPS document URLs to HTTP
    // report-uris (for the same reasons that we suppress the Referer in that
    // case), but the Referrer is sent implicitly whereas this request is only
    // sent explicitly. As for which directive was violated, that's pretty
    // harmless information.

    auto cspReport = JSON::Object::create();

    if (usesReportTo) {
        // It looks like WPT expect the body for modern reports to use the same
        // syntax as the JSON object (not the hyphenated versions in the original
        // CSP spec.
        cspReport->setString("documentURL"_s, documentURL().impl());
        cspReport->setString("disposition"_s, isReportOnly ? "report"_s : "enforce"_s);
        cspReport->setString("referrer"_s, referrer().impl());
        cspReport->setString("effectiveDirective"_s, effectiveDirective().impl());
        cspReport->setString("blockedURL"_s, blockedURL().impl());
        cspReport->setString("originalPolicy"_s, originalPolicy().impl());
        cspReport->setInteger("statusCode"_s, statusCode());
        cspReport->setString("sample"_s, sample().impl());
        if (!sourceFile().isNull()) {
            cspReport->setString("sourceFile"_s, sourceFile().impl());
            cspReport->setInteger("lineNumber"_s, lineNumber().value_or(0));
            cspReport->setInteger("columnNumber"_s, columnNumber().value_or(0));
        }
    } else {
        cspReport->setString("document-uri"_s, documentURL().impl());
        cspReport->setString("referrer"_s, referrer().impl());
        cspReport->setString("violated-directive"_s, effectiveDirective().impl());
        cspReport->setString("effective-directive"_s, effectiveDirective().impl());
        cspReport->setString("original-policy"_s, originalPolicy().impl());
        cspReport->setString("blocked-uri"_s, blockedURL().impl());
        cspReport->setInteger("status-code"_s, statusCode());
        if (!sourceFile().isNull()) {
            cspReport->setString("source-file"_s, sourceFile().impl());
            cspReport->setInteger("line-number"_s, lineNumber().value_or(0));
            cspReport->setInteger("column-number"_s, columnNumber().value_or(0));
        }
    }

    // https://www.w3.org/TR/reporting-1/#queue-report, step 2.3.1.
    auto reportObject = JSON::Object::create();
    reportObject->setString("type"_s, type().impl());
    reportObject->setString("url"_s, documentURL().impl());
    reportObject->setObject(usesReportTo ? "body"_s : "csp-report"_s, WTF::move(cspReport));

    return FormData::create(utf8Bytes(reportObject->toJSONString()));
}

} // namespace WebCore
