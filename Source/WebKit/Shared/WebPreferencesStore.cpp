/*
 * Copyright (C) 2010, 2011 Apple Inc. All rights reserved.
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
#include "WebPreferencesStore.h"

#include "Logging.h"
#include "WebPreferencesKeys.h"
#include <wtf/Borrow.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/text/StringBuilder.h>

namespace WebKit {

typedef HashMap<String, bool> BoolOverridesMap;

NODELETE static BoolOverridesMap& boolTestRunnerOverridesMap()
{
    static NeverDestroyed<BoolOverridesMap> map;
    return map;
}

void WebPreferencesStore::overrideBoolValueForKey(const String& key, bool value)
{
    boolTestRunnerOverridesMap().set(key, value);
}

void WebPreferencesStore::removeTestRunnerOverrides()
{
    boolTestRunnerOverridesMap().clear();
}

template<typename MappedType>
NODELETE SUPPRESS_NODELETE static MappedType valueForKey(const WebPreferencesStore::ValueMap& values, const WebPreferencesStore::ValueMap& overriddenDefaults, const String& key)
{
    auto valuesIt = values.find(key);
    if (valuesIt != values.end() && std::holds_alternative<MappedType>(valuesIt->value))
        return std::get<MappedType>(valuesIt->value);

    auto overriddenDefaultsIt = overriddenDefaults.find(key);
    if (overriddenDefaultsIt != overriddenDefaults.end() && std::holds_alternative<MappedType>(overriddenDefaultsIt->value))
        return std::get<MappedType>(overriddenDefaultsIt->value);

    auto& defaultsMap = WebPreferencesStore::defaults();
    auto defaultsIt = defaultsMap.find(key);
    if (defaultsIt != defaultsMap.end() && std::holds_alternative<MappedType>(defaultsIt->value))
        return std::get<MappedType>(defaultsIt->value);

    return MappedType();
}

template<typename MappedType>
SUPPRESS_NODELETE static MappedType LEGACY_NODELETE resolvedValueForKey(const WebPreferencesStore::ValueMap& values, const WebPreferencesStore::ValueMap& overriddenDefaults, const WebPreferencesStore::ValueMap& overriddenValues, const String& key)
{
    auto overriddenIt = overriddenValues.find(key);
    if (overriddenIt != overriddenValues.end()) {
        if (std::holds_alternative<MappedType>(overriddenIt->value))
            return std::get<MappedType>(overriddenIt->value);

        // Overrides are parsed against the preference's type, so this means a writer stored the wrong type.
        RELEASE_LOG_ERROR(Loading, "WebPreferencesStore: ignoring the override of %" PUBLIC_LOG_STRING " because it is not of the preference's type", makeUTF8CString(key));
        ASSERT_NOT_REACHED();
        return valueForKey<MappedType>(values, overriddenDefaults, key);
    }

    return valueForKey<MappedType>(values, overriddenDefaults, key);
}

template<typename MappedType>
static bool setValueForKey(WebPreferencesStore::ValueMap& map, const WebPreferencesStore::ValueMap& overriddenDefaults, const String& key, const MappedType& value)
{
    MappedType existingValue = valueForKey<MappedType>(map, overriddenDefaults, key);
    if (existingValue == value)
        return false;

    map.set(key, WebPreferencesStore::Value(value));
    return true;
}

bool WebPreferencesStore::setStringValueForKey(const String& key, const String& value)
{
    reportSetIfMasked(key);
    return setValueForKey<String>(m_values, m_overriddenDefaults, key, value);
}

String WebPreferencesStore::getStringValueForKey(const String& key) const
{
    return resolvedValueForKey<String>(m_values, m_overriddenDefaults, m_overriddenValues, key);
}

bool WebPreferencesStore::setBoolValueForKey(const String& key, bool value)
{
    reportSetIfMasked(key);
    return setValueForKey<bool>(m_values, m_overriddenDefaults, key, value);
}

SUPPRESS_NODELETE bool WebPreferencesStore::getBoolValueForKey(const String& key) const
{
    // FIXME: Extend overriding to other key types used from TestRunner.
    auto it = boolTestRunnerOverridesMap().find(key);
    if (it != boolTestRunnerOverridesMap().end())
        return it->value;

    return resolvedValueForKey<bool>(m_values, m_overriddenDefaults, m_overriddenValues, key);
}

bool WebPreferencesStore::setUInt32ValueForKey(const String& key, uint32_t value) 
{
    reportSetIfMasked(key);
    return setValueForKey<uint32_t>(m_values, m_overriddenDefaults, key, value);
}

uint32_t WebPreferencesStore::getUInt32ValueForKey(const String& key) const
{
    return resolvedValueForKey<uint32_t>(m_values, m_overriddenDefaults, m_overriddenValues, key);
}

bool WebPreferencesStore::setDoubleValueForKey(const String& key, double value) 
{
    reportSetIfMasked(key);
    return setValueForKey<double>(m_values, m_overriddenDefaults, key, value);
}

double WebPreferencesStore::getDoubleValueForKey(const String& key) const
{
    return resolvedValueForKey<double>(m_values, m_overriddenDefaults, m_overriddenValues, key);
}

// Overridden Defaults

void WebPreferencesStore::setOverrideDefaultsStringValueForKey(const String& key, String&& value)
{
    m_overriddenDefaults.set(key, Value(WTF::move(value)));
}

void WebPreferencesStore::setOverrideDefaultsBoolValueForKey(const String& key, bool value)
{
    m_overriddenDefaults.set(key, Value(value));
}

void WebPreferencesStore::setOverrideDefaultsUInt32ValueForKey(const String& key, uint32_t value)
{
    m_overriddenDefaults.set(key, Value(value));
}

void WebPreferencesStore::setOverrideDefaultsDoubleValueForKey(const String& key, double value)
{
    m_overriddenDefaults.set(key, Value(value));
}

void WebPreferencesStore::setOverriddenValues(ValueMap&& overrides)
{
    m_overriddenValues = WTF::move(overrides);
    m_reportedMaskedKeys.clear();
}

void WebPreferencesStore::reportSetIfMasked(const String& key)
{
    if (!m_overriddenValues.contains(key))
        return;

    if (!m_reportedMaskedKeys.add(key).isNewEntry)
        return;

    RELEASE_LOG(Loading, "WebPreferencesStore: %" PUBLIC_LOG_STRING " was set while it is overridden; the overridden value applies until the override is withdrawn", makeUTF8CString(key));
}

void WebPreferencesStore::deleteKey(const String& key)
{
    m_values.remove(key);
    m_overriddenDefaults.remove(key);
}

#if !RELEASE_LOG_DISABLED
static void appendValueToStringBuilder(StringBuilder& builder, const WebPreferencesStore::Value& value)
{
    WTF::switchOn(value,
        [&](bool b) { builder.append(b ? "true"_s : "false"_s); },
        [&](uint32_t u) { builder.append(u); },
        [&](double d) { builder.append(d); },
        [&](const String& s) { builder.append('"', s, '"'); }
    );
}
#endif

void WebPreferencesStore::logNonDefaultValues() const
{
#if !RELEASE_LOG_DISABLED
    if (m_values.isEmpty() && m_overriddenDefaults.isEmpty() && m_overriddenValues.isEmpty())
        return;

    Borrow defaultsMap { defaults() };

    StringBuilder nonDefaultPrefs;

    auto checkEntry = [&](const String& key, const Value& value) {
        auto it = defaultsMap->find(key);
        if (it != defaultsMap->end() && it->value == value)
            return;
        if (!nonDefaultPrefs.isEmpty())
            nonDefaultPrefs.append(", "_s);
        nonDefaultPrefs.append(key, '=');
        appendValueToStringBuilder(nonDefaultPrefs, value);
    };

    for (auto& [key, value] : borrow(m_overriddenDefaults)) {
        if (!m_values.contains(key))
            checkEntry(key, value);
    }

    for (auto& [key, value] : borrow(m_values))
        checkEntry(key, value);

    if (!nonDefaultPrefs.isEmpty())
        RELEASE_LOG(Loading, "WebPreferencesStore: non-default preferences: %" PUBLIC_LOG_STRING, makeUTF8CString(nonDefaultPrefs.toString()));

    StringBuilder overrides;
    for (auto& [key, value] : borrow(m_overriddenValues)) {
        if (!overrides.isEmpty())
            overrides.append(", "_s);
        overrides.append(key, '=');
        appendValueToStringBuilder(overrides, value);
    }
    if (!overrides.isEmpty())
        RELEASE_LOG(Loading, "WebPreferencesStore: overridden preferences (these take precedence over the above): %" PUBLIC_LOG_STRING, makeUTF8CString(overrides.toString()));
#endif
}

bool WebPreferencesStore::defaultBoolValueForKey(const String& key, bool fallback)
{
    auto value = defaults().get(key);
    auto* boolValue = std::get_if<bool>(&value);
    return boolValue ? *boolValue : fallback;
}

} // namespace WebKit
