/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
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

#if ENABLE(WK_WEB_EXTENSIONS)

#include "APIData.h"
#include "APIObject.h"
#include "WebExtensionContentWorldType.h"
#include "WebExtensionLocalization.h"
#include "WebExtensionMatchPattern.h"
#include <WebCore/FloatSize.h>
#include <WebCore/Icon.h>
#include <WebCore/UserContentTypes.h>
#include <WebCore/UserStyleSheetTypes.h>
#include <wtf/Forward.h>
#include <wtf/HashSet.h>
#include <wtf/JSONValues.h>
#include <wtf/RetainPtr.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

#if PLATFORM(COCOA)
#include <wtf/spi/cocoa/SecuritySPI.h>

OBJC_CLASS NSBundle;
OBJC_CLASS NSData;
OBJC_CLASS NSDictionary;
OBJC_CLASS NSError;
OBJC_CLASS NSURL;
OBJC_CLASS WKWebExtension;
#endif // PLATFORM(COCOA)

namespace WebKit {

class WebExtension : public API::ObjectImpl<API::Object::Type::WebExtension>, public CanMakeWeakPtr<WebExtension> {
    WTF_MAKE_NONCOPYABLE(WebExtension);

public:
    using IconCacheEntry = Variant<RefPtr<WebCore::Icon>, Vector<double>>;
    using IconsCache = HashMap<RefPtr<StringImpl>, IconCacheEntry>;
    using Resources = HashMap<RefPtr<StringImpl>, Variant<RefPtr<StringImpl>, Ref<API::Data>>>;
    using DataResources = HashMap<RefPtr<StringImpl>, Ref<API::Data>>;
    using StringResources = HashMap<RefPtr<StringImpl>, RefPtr<StringImpl>>;

    template<typename... Args>
    static Ref<WebExtension> create(Args&&... args)
    {
        return adoptRef(*new WebExtension(std::forward<Args>(args)...));
    }

#if PLATFORM(COCOA)
    explicit WebExtension(NSBundle *appExtensionBundle, NSURL *resourceURL, RefPtr<API::Error>&);
    explicit WebExtension(NSDictionary *manifest, Resources&& = { });
#else
    explicit WebExtension(GFile *resourcesFile, RefPtr<API::Error>&);
#endif
    explicit WebExtension(const JSON::Value& manifest, Resources&& = { });

    explicit WebExtension(Resources&& = { });

    ~WebExtension();

    enum class CacheResult : bool { No, Yes };
    enum class SuppressNotFoundErrors : bool { No, Yes };
    enum class AllowInlineResourceURLs : bool { No, Yes };

    enum class Error : uint8_t {
        Unknown = 1,
        ResourceNotFound,
        InvalidArchive,
        InvalidResourceCodeSignature,
        InvalidManifest,
        UnsupportedManifestVersion,
        InvalidAction,
        InvalidActionIcon,
        InvalidBackgroundContent,
        InvalidBackgroundPersistence,
        InvalidCommands,
        InvalidContentScripts,
        InvalidContentSecurityPolicy,
        InvalidDeclarativeNetRequest,
        InvalidDefaultLocale,
        InvalidDescription,
        InvalidExternallyConnectable,
        InvalidIcon,
        InvalidMessageSerialization,
        InvalidName,
        InvalidOptionsPage,
        InvalidURLOverrides,
        InvalidVersion,
        InvalidWebAccessibleResources,
    };

    // Keep in sync with WKWebExtensionError values.
    enum class APIError : uint8_t {
        Unknown = 1,
        ResourceNotFound,
        InvalidResourceCodeSignature,
        InvalidManifest,
        UnsupportedManifestVersion,
        InvalidManifestEntry,
        InvalidDeclarativeNetRequestEntry,
        InvalidBackgroundPersistence,
        InvalidArchive,
    };

    enum class InjectionTime : uint8_t {
        DocumentIdle,
        DocumentStart,
        DocumentEnd,
    };

    enum class Environment : bool {
        Document,
        ServiceWorker,
    };

    enum class ColorScheme : uint8_t {
        Light = 1 << 0,
        Dark  = 1 << 1
    };

    using PermissionsSet = HashSet<RefPtr<StringImpl>>;
    using MatchPatternSet = HashSet<Ref<WebExtensionMatchPattern>>;

    // Needs to match UIKeyModifierFlags and NSEventModifierFlags.
    enum class ModifierFlags : uint32_t {
        Shift   = 1 << 17,
        Control = 1 << 18,
        Option  = 1 << 19,
        Command = 1 << 20
    };

    static constexpr OptionSet<ModifierFlags> allModifierFlags()
    {
        return {
            ModifierFlags::Shift,
            ModifierFlags::Control,
            ModifierFlags::Option,
            ModifierFlags::Command
        };
    }

    struct CommandData {
        RefPtr<StringImpl> identifier;
        RefPtr<StringImpl> description;
        RefPtr<StringImpl> activationKey;
        OptionSet<ModifierFlags> modifierFlags;
    };

    struct InjectedContentData {
        MatchPatternSet includeMatchPatterns;
        MatchPatternSet excludeMatchPatterns;

        InjectionTime injectionTime { InjectionTime::DocumentIdle };
        WebCore::UserContentMatchParentFrame matchParentFrame { WebCore::UserContentMatchParentFrame::Never };

        RefPtr<StringImpl> identifier { ""_si };

        bool injectsIntoAllFrames { false };
        WebExtensionContentWorldType contentWorldType { WebExtensionContentWorldType::ContentScript };
        WebCore::UserStyleLevel styleLevel { WebCore::UserStyleLevel::Author };

        Vector<RefPtr<StringImpl>> scriptPaths;
        Vector<RefPtr<StringImpl>> styleSheetPaths;

        Vector<RefPtr<StringImpl>> includeGlobPatternStrings;
        Vector<RefPtr<StringImpl>> excludeGlobPatternStrings;

        bool matchesURL(const URL&) const;

        Vector<RefPtr<StringImpl>> expandedIncludeMatchPatternStrings() const;
        Vector<RefPtr<StringImpl>> expandedExcludeMatchPatternStrings() const;
    };

    struct WebAccessibleResourceData {
        MatchPatternSet matchPatterns;
        Vector<RefPtr<StringImpl>> resourcePathPatterns;
    };

    struct DeclarativeNetRequestRulesetData {
        RefPtr<StringImpl> rulesetID;
        bool enabled { false };
        RefPtr<StringImpl> jsonPath;
    };

    struct LocaleComponents {
        RefPtr<StringImpl> languageCode;
        RefPtr<StringImpl> scriptCode;
        RefPtr<StringImpl> countryCode;
    };

    using CommandsVector = Vector<CommandData>;
    using InjectedContentVector = Vector<InjectedContentData>;
    using WebAccessibleResourcesVector = Vector<WebAccessibleResourceData>;
    using DeclarativeNetRequestRulesetVector = Vector<DeclarativeNetRequestRulesetData>;

    static const PermissionsSet& supportedPermissions();

    bool operator==(const WebExtension& other) const { return (this == &other); }

    bool manifestParsedSuccessfully();
    RefPtr<const JSON::Object> manifestObject();
    RefPtr<API::Data> serializeManifest();

#if PLATFORM(COCOA)
    NSDictionary *manifestDictionary();
#endif

    double manifestVersion();
    bool supportsManifestVersion(double version) { ASSERT(version > 2); return manifestVersion() >= version; }

    RefPtr<API::Data> serializeLocalization();

#if PLATFORM(COCOA)
    NSBundle *bundle() const LIFETIME_BOUND { return m_bundle.get(); }
    SecStaticCodeRef bundleStaticCode() const;
    NSData *bundleHash() const;
#endif

#if PLATFORM(MAC)
    bool validateResourceData(NSURL *, NSData *, NSError **);
#endif

    bool isWebAccessibleResource(const URL& resourceURL, const URL& pageURL);

    bool hasResourceForPath(StringImpl*);
    RefPtr<StringImpl> resourceMIMETypeForPath(StringImpl*);

    std::expected<RefPtr<StringImpl>, RefPtr<API::Error>> resourceStringForPath(StringImpl*, CacheResult = CacheResult::No, SuppressNotFoundErrors = SuppressNotFoundErrors::No);
    std::expected<Ref<API::Data>, RefPtr<API::Error>> resourceDataForPath(StringImpl*, CacheResult = CacheResult::No, SuppressNotFoundErrors = SuppressNotFoundErrors::No, AllowInlineResourceURLs = AllowInlineResourceURLs::No);

    RefPtr<WebExtensionLocalization> localization();

    const Vector<RefPtr<StringImpl>>& supportedLocales() LIFETIME_BOUND;
    const RefPtr<StringImpl>& defaultLocale() LIFETIME_BOUND;
    RefPtr<StringImpl> bestMatchLocale();

    const RefPtr<StringImpl>& displayName() LIFETIME_BOUND;
    const RefPtr<StringImpl>& displayShortName() LIFETIME_BOUND;
    const RefPtr<StringImpl>& displayVersion() LIFETIME_BOUND;
    const RefPtr<StringImpl>& displayDescription() LIFETIME_BOUND;
    const RefPtr<StringImpl>& version() LIFETIME_BOUND;

    const RefPtr<StringImpl>& contentSecurityPolicy() LIFETIME_BOUND;
    bool usesStructuredCloneMessageSerialization();

    RefPtr<WebCore::Icon> icon(WebCore::FloatSize idealSize);

    RefPtr<WebCore::Icon> actionIcon(WebCore::FloatSize idealSize);
    const RefPtr<StringImpl>& displayActionLabel() LIFETIME_BOUND;
    const RefPtr<StringImpl>& actionPopupPath() LIFETIME_BOUND;

    bool hasAction();
    bool hasBrowserAction();
    bool hasPageAction();

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    bool hasSidebarAction();
    bool hasSidePanel();
    bool hasAnySidebar();
    RefPtr<WebCore::Icon> sidebarIcon(WebCore::FloatSize idealSize);
    const std::optional<RefPtr<StringImpl>>& sidebarDocumentPath() LIFETIME_BOUND;
    const std::optional<RefPtr<StringImpl>>& sidebarTitle() LIFETIME_BOUND;
#endif

    std::expected<Ref<WebCore::Icon>, RefPtr<API::Error>> iconForPath(StringImpl*, WebCore::FloatSize sizeForResizing = { }, std::optional<double> displayScale = std::nullopt);

    size_t bestIconSize(const JSON::Object&, size_t idealPixelSize);
    RefPtr<StringImpl> pathForBestImage(const JSON::Object&, size_t idealPixelSize);

    RefPtr<WebCore::Icon> bestIcon(RefPtr<JSON::Object>, WebCore::FloatSize idealSize, NOESCAPE const Function<void(Ref<API::Error>)>&);
    RefPtr<WebCore::Icon> bestIconForManifestKey(const JSON::Object&, StringImpl* manifestKey, WebCore::FloatSize idealSize, IconsCache& cacheLocation, Error, StringImpl* customLocalizedDescription);

#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
    RefPtr<JSON::Object> bestIconVariantJSONObject(RefPtr<JSON::Array>, size_t idealPixelSize, ColorScheme);
    RefPtr<WebCore::Icon> bestIconVariant(RefPtr<JSON::Array>, WebCore::FloatSize idealSize, NOESCAPE const Function<void(Ref<API::Error>)>&);
    RefPtr<WebCore::Icon> bestIconVariantForManifestKey(const JSON::Object&, StringImpl* manifestKey, WebCore::FloatSize idealSize, IconsCache& cacheLocation, Error, StringImpl* customLocalizedDescription);
#endif

    bool hasBackgroundContent();
    bool backgroundContentIsPersistent();
    bool backgroundContentUsesModules();
    bool backgroundContentIsServiceWorker();

    const RefPtr<StringImpl>& backgroundContentPath() LIFETIME_BOUND;
    const RefPtr<StringImpl>& generatedBackgroundContent() LIFETIME_BOUND;

    bool hasInspectorBackgroundPage();
    const RefPtr<StringImpl>& inspectorBackgroundPagePath() LIFETIME_BOUND;

    bool hasOptionsPage();
    bool hasOverrideNewTabPage();

    const RefPtr<StringImpl>& optionsPagePath() LIFETIME_BOUND;
    const RefPtr<StringImpl>& overrideNewTabPagePath() LIFETIME_BOUND;

    const CommandsVector& commands() LIFETIME_BOUND;
    bool hasCommands();

    const DeclarativeNetRequestRulesetVector& declarativeNetRequestRulesets() LIFETIME_BOUND;
    std::optional<DeclarativeNetRequestRulesetData> declarativeNetRequestRuleset(StringImpl*);
    bool hasContentModificationRules() { return !declarativeNetRequestRulesets().isEmpty(); }

    const InjectedContentVector& staticInjectedContents() LIFETIME_BOUND;
    bool hasStaticInjectedContentForURL(const URL&);
    bool hasStaticInjectedContent();

    // Permissions requested by the extension in their manifest.
    // These are not the currently allowed permissions.
    const PermissionsSet& requestedPermissions() LIFETIME_BOUND;
    const PermissionsSet& optionalPermissions() LIFETIME_BOUND;

    bool hasRequestedPermission(StringImpl*);

    // Match patterns requested by the extension in their manifest.
    // These are not the currently allowed permission patterns.
    const MatchPatternSet& requestedPermissionMatchPatterns() LIFETIME_BOUND;
    const MatchPatternSet& optionalPermissionMatchPatterns() LIFETIME_BOUND;
    const MatchPatternSet combinedPermissionMatchPatterns() { return requestedPermissionMatchPatterns().unionWith(optionalPermissionMatchPatterns()); }

    // Permission patterns requested by the extension in their manifest.
    // These determine which websites the extension can communicate with.
    const MatchPatternSet& externallyConnectableMatchPatterns() LIFETIME_BOUND;

    // Combined pattern set that includes permission patterns and injected content patterns from the manifest.
    MatchPatternSet allRequestedMatchPatterns();

    Ref<API::Error> createError(Error, StringImpl* customLocalizedDescription = nullptr, RefPtr<API::Error> underlyingError = nullptr);
    void recordError(Ref<API::Error>);
    void recordErrorIfNeeded(RefPtr<API::Error> error)
    {
        if (error)
            recordError(*error);
    }

    Vector<Ref<API::Error>> errors();

#if PLATFORM(COCOA) && defined(__OBJC__)
    WKWebExtension *wrapper() const { return (WKWebExtension *)API::ObjectImpl<API::Object::Type::WebExtension>::wrapper(); }
#endif

private:
    static DataResources toDataResources(const Resources&);
    static StringResources toStringResources(const Resources&);
    static RefPtr<StringImpl> resourceKeyForPath(StringImpl*);

    static RefPtr<StringImpl> processFileAndExtractZipArchive(StringImpl*);

    bool parseManifest(StringView);

    void parseWebAccessibleResourcesVersion3();
    void parseWebAccessibleResourcesVersion2();

    void populateDisplayStringsIfNeeded();
    void populateActionPropertiesIfNeeded();
    void populateBackgroundPropertiesIfNeeded();
    void populateInspectorPropertiesIfNeeded();
    void populateContentScriptPropertiesIfNeeded();
    void populatePermissionsPropertiesIfNeeded();
    void populatePagePropertiesIfNeeded();
    void populateContentSecurityPolicyStringsIfNeeded();
    void populateMessageSerializationIfNeeded();
    void populateWebAccessibleResourcesIfNeeded();
    void populateCommandsIfNeeded();
    void populateDeclarativeNetRequestPropertiesIfNeeded();
    void populateExternallyConnectableIfNeeded();
#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    void populateSidebarPropertiesIfNeeded();
    void populateSidebarActionProperties(const JSON::Object&);
    void populateSidePanelProperties(const JSON::Object&);
#endif

    URL resourceFileURLForPath(StringImpl*);

    std::expected<WebExtension::DeclarativeNetRequestRulesetData, Ref<API::Error>> parseDeclarativeNetRequestRulesetObject(const JSON::Object&);

    InjectedContentVector m_staticInjectedContents;
    WebAccessibleResourcesVector m_webAccessibleResources;
    CommandsVector m_commands;
    DeclarativeNetRequestRulesetVector m_declarativeNetRequestRulesets;

    MatchPatternSet m_permissionMatchPatterns;
    MatchPatternSet m_optionalPermissionMatchPatterns;

    PermissionsSet m_permissions;
    PermissionsSet m_optionalPermissions;

    MatchPatternSet m_externallyConnectableMatchPatterns;

#if PLATFORM(COCOA)
    const RetainPtr<NSBundle> m_bundle;
    mutable RetainPtr<SecStaticCodeRef> m_bundleStaticCode;
#endif

    URL m_resourceBaseURL;
    bool m_resourcesAreTemporary { false };
    Ref<const JSON::Value> m_manifestJSON;
    DataResources m_dataResources;
    StringResources m_stringResources;

    RefPtr<StringImpl> m_defaultLocale;
    Vector<RefPtr<StringImpl>> m_supportedLocales;
    RefPtr<WebExtensionLocalization> m_localization;

    Vector<Ref<API::Error>> m_errors;

    RefPtr<StringImpl> m_displayName;
    RefPtr<StringImpl> m_displayShortName;
    RefPtr<StringImpl> m_displayVersion;
    RefPtr<StringImpl> m_displayDescription;
    RefPtr<StringImpl> m_version;

    IconsCache m_iconsCache;

    RefPtr<JSON::Object> m_actionObject;
    IconsCache m_actionIconsCache;
    RefPtr<WebCore::Icon> m_defaultActionIcon;
    RefPtr<StringImpl> m_displayActionLabel;
    RefPtr<StringImpl> m_actionPopupPath;

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    std::optional<IconsCache> m_sidebarIconsCache;
    std::optional<RefPtr<StringImpl>> m_sidebarDocumentPath;
    std::optional<RefPtr<StringImpl>> m_sidebarTitle;
#endif

    RefPtr<StringImpl> m_contentSecurityPolicy;

    Vector<RefPtr<StringImpl>> m_backgroundScriptPaths;
    RefPtr<StringImpl> m_backgroundPagePath;
    RefPtr<StringImpl> m_backgroundServiceWorkerPath;
    RefPtr<StringImpl> m_generatedBackgroundContent;
    Environment m_backgroundContentEnvironment { Environment::Document };

    RefPtr<StringImpl> m_inspectorBackgroundPagePath;

    RefPtr<StringImpl> m_optionsPagePath;
    RefPtr<StringImpl> m_overrideNewTabPagePath;

#if PLATFORM(MAC)
    bool m_shouldValidateResourceData : 1 { true };
#endif
    bool m_backgroundContentIsPersistent : 1 { false };
    bool m_backgroundContentUsesModules : 1 { false };
    bool m_parsedManifest : 1 { false };
    bool m_parsedManifestDisplayStrings : 1 { false };
    bool m_parsedManifestContentSecurityPolicyStrings : 1 { false };
    bool m_parsedManifestMessageSerialization : 1 { false };
    bool m_usesStructuredCloneMessageSerialization : 1 { false };
    bool m_parsedManifestActionProperties : 1 { false };
    bool m_parsedManifestBackgroundProperties : 1 { false };
    bool m_parsedManifestInspectorProperties : 1 { false };
    bool m_parsedManifestContentScriptProperties : 1 { false };
    bool m_parsedManifestPermissionProperties : 1 { false };
    bool m_parsedManifestPageProperties : 1 { false };
    bool m_parsedManifestWebAccessibleResources : 1 { false };
    bool m_parsedManifestCommands : 1 { false };
    bool m_parsedManifestDeclarativeNetRequestRulesets : 1 { false };
    bool m_parsedExternallyConnectable : 1 { false };
#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    bool m_parsedManifestSidebarProperties : 1 { false };
#endif
};

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
