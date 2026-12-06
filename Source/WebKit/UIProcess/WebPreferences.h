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

#pragma once

#include "APIFeature.h"
#include "APIObject.h"
#include "WebPreferencesDefinitions.h"
#include "WebPreferencesStore.h"
#include <wtf/RefPtr.h>
#include <wtf/SwiftBridging.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakPtr.h>

// String getters return a RefPtr<StringImpl> from WebPreferencesStore::getStringValueForKey(), which can destroy objects.
#define PREFERENCE_GETTER_NODELETE_Bool NODELETE
#define PREFERENCE_GETTER_NODELETE_Double NODELETE
#define PREFERENCE_GETTER_NODELETE_UInt32 NODELETE
#define PREFERENCE_GETTER_NODELETE_String

#define DECLARE_PREFERENCE_GETTER_AND_SETTERS(KeyUpper, KeyLower, TypeName, Type, DefaultValue, HumanReadableName, HumanReadableDescription) \
    void set##KeyUpper(const Type& value); \
    void delete##KeyUpper(); \
    PREFERENCE_GETTER_NODELETE_##TypeName Type KeyLower() const;

#define DECLARE_INSPECTOR_OVERRIDE_SETTERS(KeyUpper, KeyLower, Type) \
    void set##KeyUpper##InspectorOverride(std::optional<Type> inspectorOverride);

#define DECLARE_INSPECTOR_OVERRIDE_STORE(KeyUpper, KeyLower, Type) \
    std::optional<Type> m_##KeyLower##InspectorOverride;

namespace WebCore {
enum class CredentiallessSupport : bool;
}

namespace WebKit {

class WebPageProxy;

class WebPreferences : public API::ObjectImpl<API::Object::Type::Preferences> {
public:
    static Ref<WebPreferences> create(StringImpl* identifier, StringImpl* keyPrefix, StringImpl* globalDebugKeyPrefix);
    static Ref<WebPreferences> createWithLegacyDefaults(StringImpl* identifier, StringImpl* keyPrefix, StringImpl* globalDebugKeyPrefix);

    explicit WebPreferences(StringImpl* identifier, StringImpl* keyPrefix, StringImpl* globalDebugKeyPrefix);
    WebPreferences(const WebPreferences&);

    virtual ~WebPreferences();

    Ref<WebPreferences> copy() const;

    void addPage(WebPageProxy&);
    void removePage(WebPageProxy&);

    const WebPreferencesStore& store() const LIFETIME_BOUND { return m_store; }

    // Implemented in generated file WebPreferencesGetterSetters.cpp.
    FOR_EACH_WEBKIT_PREFERENCE(DECLARE_PREFERENCE_GETTER_AND_SETTERS)
    FOR_EACH_WEBKIT_PREFERENCE_WITH_INSPECTOR_OVERRIDE(DECLARE_INSPECTOR_OVERRIDE_SETTERS)

    bool shouldUseUIProcessForBackForwardItemLoading() const;
    WebCore::CredentiallessSupport credentiallessSupport() const;

    static const Vector<RefPtr<API::Object>>& features();
    static const Vector<RefPtr<API::Object>>& experimentalFeatures();
    static const Vector<RefPtr<API::Object>>& internalDebugFeatures();
    
    bool isFeatureEnabled(const API::Feature&) const;
    void setFeatureEnabled(const API::Feature&, bool);
    void setFeatureEnabledForKey(StringImpl*, bool);

    // FIXME: Update for unified feature semantics
    // enableAllExperimentalFeatures() should enable settings for testing based on status, or be replaced with an API that WebKitTestRunner can use to enable arbitrary settings.
    void enableAllExperimentalFeatures();
    void resetAllInternalDebugFeatures();
    void disableRichJavaScriptFeatures();
    void disableMediaPlaybackRelatedFeatures();

    // Exposed for WebKitTestRunner use only.
    void setBoolValueForKey(StringImpl*, bool value, bool ephemeral);
    void setDoubleValueForKey(StringImpl*, double value, bool ephemeral);
    void setUInt32ValueForKey(StringImpl*, uint32_t value, bool ephemeral);
    void setStringValueForKey(StringImpl*, StringImpl* value, bool ephemeral);
    void forceUpdate() { update(); }

    NODELETE void startBatchingUpdates();
    void endBatchingUpdates();

    NODELETE static void setDefaultSiteIsolationEnabledOverrideForTesting(bool);
    NODELETE static std::optional<bool> defaultSiteIsolationEnabledOverrideForTesting();

private:
    void platformInitializeStore();

    void update();

    class UpdateBatch {
    public:
        explicit UpdateBatch(WebPreferences& preferences)
            : m_preferences(preferences)
        {
            m_preferences->startBatchingUpdates();
        }
        
        ~UpdateBatch()
        {
            m_preferences->endBatchingUpdates();
        }
        
    private:
        const Ref<WebPreferences> m_preferences;
    };

    void updateStringValueForKey(StringImpl* key, StringImpl* value, bool ephemeral);
    void updateBoolValueForKey(StringImpl* key, bool value, bool ephemeral);
    void updateUInt32ValueForKey(StringImpl* key, uint32_t value, bool ephemeral);
    void updateDoubleValueForKey(StringImpl* key, double value, bool ephemeral);
    void updateFloatValueForKey(StringImpl* key, float value, bool ephemeral);
    void platformUpdateStringValueForKey(StringImpl* key, StringImpl* value);
    void platformUpdateBoolValueForKey(StringImpl* key, bool value);
    void platformUpdateUInt32ValueForKey(StringImpl* key, uint32_t value);
    void platformUpdateDoubleValueForKey(StringImpl* key, double value);
    void platformUpdateFloatValueForKey(StringImpl* key, float value);

    void deleteKey(StringImpl* key);
    void platformDeleteKey(StringImpl* key);

    void registerDefaultBoolValueForKey(StringImpl*, bool);
    void registerDefaultUInt32ValueForKey(StringImpl*, uint32_t);

    bool platformGetStringUserValueForKey(StringImpl* key, RefPtr<StringImpl>& userValue);
    bool platformGetBoolUserValueForKey(StringImpl*, bool&);
    bool platformGetUInt32UserValueForKey(StringImpl*, uint32_t&);
    bool platformGetDoubleUserValueForKey(StringImpl*, double&);

    const RefPtr<StringImpl> m_identifier;
    const RefPtr<StringImpl> m_keyPrefix;
    const RefPtr<StringImpl> m_globalDebugKeyPrefix;
    WebPreferencesStore m_store;

    WeakHashSet<WebPageProxy> m_pages;
    unsigned m_updateBatchCount { 0 };
    bool m_needUpdateAfterBatch { false };

    FOR_EACH_WEBKIT_PREFERENCE_WITH_INSPECTOR_OVERRIDE(DECLARE_INSPECTOR_OVERRIDE_STORE)
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refPrefs, derefPrefs);

} // namespace WebKit

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refPrefs(WebKit::WebPreferences* WTF_NONNULL obj)
{
    obj->ref();
}

inline void derefPrefs(WebKit::WebPreferences* WTF_NONNULL obj)
{
    obj->deref();
}
#endif

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::WebPreferences)
static bool isType(const API::Object& object) { return object.type() == API::Object::Type::Preferences; }
SPECIALIZE_TYPE_TRAITS_END()
