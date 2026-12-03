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

#include "config.h"
#include "InspectorBackendSyncState.h"

#include "WebInspectorBackendMessages.h"
#include "WebProcessProxy.h"

namespace Inspector {

bool InspectorBackendSyncState::setUserAgent(const String& userAgent)
{
    std::optional<String> newValue;
    if (!userAgent.isEmpty())
        newValue = userAgent;
    if (m_overrides.userAgent == newValue)
        return false;

    m_overrides.userAgent = WTF::move(newValue);
    return true;
}

bool InspectorBackendSyncState::setUserPreference(Protocol::Page::UserPreferenceName preference, std::optional<Protocol::Page::UserPreferenceValue> value)
{
    auto valueFor = [&](Protocol::Page::UserPreferenceValue on, Protocol::Page::UserPreferenceValue off) -> std::optional<bool> {
        if (value == on)
            return true;
        if (value == off)
            return false;
        return std::nullopt;
    };

    std::optional<bool>* field = nullptr;
    std::optional<bool> newValue;
    switch (preference) {
    case Protocol::Page::UserPreferenceName::PrefersReducedMotion:
        field = &m_overrides.prefersReducedMotion;
        newValue = valueFor(Protocol::Page::UserPreferenceValue::Reduce, Protocol::Page::UserPreferenceValue::NoPreference);
        break;
    case Protocol::Page::UserPreferenceName::PrefersContrast:
        field = &m_overrides.prefersContrast;
        newValue = valueFor(Protocol::Page::UserPreferenceValue::More, Protocol::Page::UserPreferenceValue::NoPreference);
        break;
    case Protocol::Page::UserPreferenceName::PrefersColorScheme:
        field = &m_overrides.prefersDarkColorScheme;
        newValue = valueFor(Protocol::Page::UserPreferenceValue::Dark, Protocol::Page::UserPreferenceValue::Light);
        break;
    }

    if (!field || *field == newValue)
        return false;

    *field = newValue;
    return true;
}

void InspectorBackendSyncState::sendTo(WebKit::WebProcessProxy& process, WebCore::PageIdentifier pageID, CompletionHandler<void()>&& completionHandler) const
{
    process.sendWithAsyncReply(Messages::WebInspectorBackend::SetEmulationOverrides(m_overrides), WTF::move(completionHandler), pageID);
}

} // namespace Inspector
