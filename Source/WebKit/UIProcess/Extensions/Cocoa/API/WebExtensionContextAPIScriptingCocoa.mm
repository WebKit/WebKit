/*
 * Copyright (C) 2023-2024 Apple Inc. All rights reserved.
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

#if !__has_feature(objc_arc)
#error This file requires ARC. Add the "-fobjc-arc" compiler flag for this file.
#endif

#import "config.h"
#import "WebExtensionContext.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#import "APIError.h"
#import "CocoaHelpers.h"
#import "WKFrameInfoPrivate.h"
#import "WKNSError.h"
#import "WKWebViewInternal.h"
#import "WKWebViewPrivate.h"
#import "WebExtensionAPIScripting.h"
#import "WebExtensionContextProxy.h"
#import "WebExtensionContextProxyMessages.h"
#import "WebExtensionPermission.h"
#import "WebExtensionRegisteredScriptParameters.h"
#import "WebExtensionScriptInjectionParameters.h"
#import "WebExtensionTab.h"
#import "WebExtensionTabIdentifier.h"
#import "WebExtensionUtilities.h"
#import "_WKFrameHandle.h"
#import "_WKFrameTreeNode.h"
#import <WebCore/UserStyleSheet.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/cocoa/VectorCocoa.h>

namespace WebKit {

using namespace WebExtensionDynamicScripts;

static NSString * const idKey = @"id";
static NSString * const matchesKey = @"matches";
static NSString * const excludeMatchesKey = @"excludeMatches";
static NSString * const persistAcrossSessionsKey = @"persistAcrossSessions";
static NSString * const jsKey = @"js";
static NSString * const cssKey = @"css";
static NSString * const cssOriginKey = @"cssOrigin";
static NSString * const allFramesKey = @"allFrames";
static NSString * const runAtKey = @"runAt";
static NSString * const userValue = @"user";
static NSString * const authorValue = @"author";

static NSString * const worldKey = @"world";
static NSString * const mainWorld = @"main";
static NSString * const isolatedWorld = @"isolated";

static Ref<JSON::Array> toJSONSerialization(const Vector<RefPtr<StringImpl>>& items)
{
    Ref result = JSON::Array::create();

    for (const auto& item : borrow(items))
        result->pushString(item);

    return result;
}

static Vector<Ref<JSON::Object>> toJSONSerialization(const Vector<WebExtensionRegisteredScriptParameters>& scripts)
{
    Vector<Ref<JSON::Object>> result;

    for (const auto& parameters : borrow(scripts)) {
        Ref object = JSON::Object::create();

        ASSERT(parameters.matchPatterns);
        ASSERT(parameters.persistent);

        object->setString(StringImpl::create(idKey).get(), parameters.identifier);
        object->setArray(StringImpl::create(matchesKey).get(), toJSONSerialization(parameters.matchPatterns.value()));
        object->setBoolean(StringImpl::create(persistAcrossSessionsKey).get(), parameters.persistent.value());

        if (parameters.css)
            object->setArray(StringImpl::create(cssKey).get(), toJSONSerialization(parameters.css.value()));

        if (parameters.js)
            object->setArray(StringImpl::create(jsKey).get(), toJSONSerialization(parameters.js.value()));

        if (parameters.excludeMatchPatterns)
            object->setArray(StringImpl::create(excludeMatchesKey).get(), toJSONSerialization(parameters.excludeMatchPatterns.value()));

        if (parameters.allFrames)
            object->setBoolean(StringImpl::create(allFramesKey).get(), parameters.allFrames.value());

        if (parameters.injectionTime)
            object->setString(StringImpl::create(runAtKey).get(), toWebAPI(parameters.injectionTime.value()));

        if (parameters.styleLevel)
            object->setString(StringImpl::create(cssOriginKey).get(), StringImpl::create(parameters.styleLevel.value() == WebCore::UserStyleLevel::User ? userValue : authorValue).get());

        if (parameters.world)
            object->setString(StringImpl::create(worldKey).get(), StringImpl::create(parameters.world.value() == WebExtensionContentWorldType::Main ? mainWorld : isolatedWorld).get());

        result.append(object);
    }

    return result;
}

bool WebExtensionContext::isScriptingMessageAllowed(IPC::Decoder& message)
{
    return isLoadedAndPrivilegedMessage(message) && hasPermission(WebExtensionPermission::scripting());
}

void WebExtensionContext::scriptingExecuteScript(const WebExtensionScriptInjectionParameters& parameters, bool userGesture, CompletionHandler<void(std::expected<InjectionResults, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName= @"scripting.executeScript()";

    RefPtr tab = getTab(parameters.tabIdentifier.value());
    if (!tab) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"tab not found").get()));
        return;
    }

    requestPermissionToAccessURLs({ tab->url() }, tab, [this, protectedThis = Ref { *this }, tab, parameters, userGesture, completionHandler = WTF::move(completionHandler)](auto&& requestedURLs, auto&& allowedURLs, auto expirationDate) mutable {
        if (!tab->extensionHasPermission()) {
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"this extension does not have access to this tab").get()));
            return;
        }

        auto *webView = tab->webView();
        if (!webView) {
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"could not execute script on this tab").get()));
            return;
        }

        auto scriptPairs = getSourcePairsForParameters(parameters, *this);
        Ref executionWorld = toContentWorld(parameters.world);

        executeScript(scriptPairs, webView, executionWorld, *tab, parameters, *this, userGesture, [completionHandler = WTF::move(completionHandler)](InjectionResults&& injectionResults) mutable {
            completionHandler(WTF::move(injectionResults));
        });
    });
}

void WebExtensionContext::scriptingInsertCSS(const WebExtensionScriptInjectionParameters& parameters, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName= @"scripting.insertCSS()";

    RefPtr tab = getTab(parameters.tabIdentifier.value());
    if (!tab) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"tab not found").get()));
        return;
    }

    requestPermissionToAccessURLs({ tab->url() }, tab, [this, protectedThis = Ref { *this }, tab, parameters, completionHandler = WTF::move(completionHandler)](auto&& requestedURLs, auto&& allowedURLs, auto expirationDate) mutable {
        if (!tab->extensionHasPermission()) {
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"this extension does not have access to this tab").get()));
            return;
        }

        auto *webView = tab->webView();
        if (!webView) {
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"could not inject stylesheet on this tab").get()));
            return;
        }

        // FIXME: <https://webkit.org/b/262491> There is currently no way to inject CSS in specific frames based on ID's. If 'frameIds' is passed, default to the main frame.
        auto injectedFrames = parameters.frameIdentifiers ? WebCore::UserContentInjectedFrames::InjectInTopFrameOnly : WebCore::UserContentInjectedFrames::InjectInAllFrames;

        auto styleSheetPairs = getSourcePairsForParameters(parameters, *this);
        injectStyleSheets(styleSheetPairs, webView, Ref { *m_contentScriptWorld }, parameters.styleLevel, injectedFrames, *this);

        completionHandler({ });
    });
}

void WebExtensionContext::scriptingRemoveCSS(const WebExtensionScriptInjectionParameters& parameters, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    if (m_dynamicallyInjectedUserStyleSheets.isEmpty()) {
        completionHandler({ });
        return;
    }

    static NSString * const apiName= @"scripting.removeCSS()";

    RefPtr tab = getTab(parameters.tabIdentifier.value());
    if (!tab) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"tab not found").get()));
        return;
    }

    auto *webView = tab->webView();
    if (!webView) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"could not remove stylesheet from this tab").get()));
        return;
    }

    // Allow removing CSS without permission, since it is not sensitive and the extension might have had permission before
    // and permission has been revoked since it inserted CSS. This allows for the extension to clean up.

    // FIXME: <https://webkit.org/b/262491> There is currently no way to inject CSS in specific frames based on ID's. If 'frameIds' is passed, default to the main frame.
    auto injectedFrames = parameters.frameIdentifiers ? WebCore::UserContentInjectedFrames::InjectInTopFrameOnly : WebCore::UserContentInjectedFrames::InjectInAllFrames;

    auto styleSheetPairs = getSourcePairsForParameters(parameters, *this);
    removeStyleSheets(styleSheetPairs, webView, injectedFrames, *this);

    completionHandler({ });
}

void WebExtensionContext::scriptingRegisterContentScripts(const Vector<WebExtensionRegisteredScriptParameters>& scripts, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName= @"scripting.registerContentScripts()";

    DynamicInjectedContentsMap injectedContentsMap;
    NSString *errorMessage;
    if (!createInjectedContentForScripts(scripts, FirstTimeRegistration::Yes, injectedContentsMap, apiName, &errorMessage)) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(errorMessage).get()));
        return;
    }

    auto serializedScripts = toJSONSerialization(scripts);
    registeredContentScriptsStore()->addScripts(serializedScripts, [this, protectedThis = Ref { *this }, scripts, injectedContentsMap = WTF::move(injectedContentsMap), completionHandler = WTF::move(completionHandler)](StringImpl* errorMessage) mutable {
        if (!isEmpty(errorMessage)) {
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), errorMessage));
            return;
        }

        InjectedContentVector injectedContents;
        for (auto& parameters : borrow(scripts)) {
            auto injectedContent = injectedContentsMap.get(parameters.identifier);
            m_registeredScriptsMap.set(parameters.identifier, WebExtensionRegisteredScript::create(*this, parameters, injectedContent));
            injectedContents.append(WTF::move(injectedContent));
        }

        addInjectedContent(injectedContents);
        addTemporaryInjectedContent(injectedContents);

        completionHandler({ });
    });
}

void WebExtensionContext::scriptingUpdateRegisteredScripts(const Vector<WebExtensionRegisteredScriptParameters>& scripts, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName= @"scripting.updateContentScripts()";

    Vector<WebExtensionRegisteredScriptParameters> updatedParameters;

    for (auto parameters : borrow(scripts)) {
        auto scriptID = parameters.identifier;
        RefPtr registeredScript = m_registeredScriptsMap.get(scriptID);
        if (!registeredScript) {
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), makeString("no existing script with ID '"_s, scriptID, "'"_s)));
            return;
        }

        registeredScript->merge(parameters);
        updatedParameters.append(parameters);
    }

    NSString *errorMessage;
    DynamicInjectedContentsMap injectedContentsMap;
    if (!createInjectedContentForScripts(updatedParameters, FirstTimeRegistration::No, injectedContentsMap, apiName, &errorMessage)) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(errorMessage).get()));
        return;
    }

    auto updatedScripts = toJSONSerialization(updatedParameters);
    registeredContentScriptsStore()->updateScripts(updatedScripts, [this, protectedThis = Ref { *this }, scripts = WTF::move(updatedParameters), injectedContentsMap = WTF::move(injectedContentsMap), completionHandler = WTF::move(completionHandler)](StringImpl* errorMessage) mutable {
        if (!isEmpty(errorMessage)) {
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), errorMessage));
            return;
        }

        InjectedContentVector injectedContents;
        for (auto& parameters : borrow(scripts)) {
            auto scriptID = parameters.identifier;
            RefPtr registeredScript = m_registeredScriptsMap.get(scriptID);
            ASSERT(registeredScript);

            if (!registeredScript)
                continue;

            registeredScript->updateParameters(parameters);
            registeredScript->removeUserScriptsAndStyleSheets(scriptID);
            removeTemporaryInjectedContent(scriptID);

            auto injectedContent = injectedContentsMap.get(scriptID);
            registeredScript->updateInjectedContent(injectedContent);
            injectedContents.append(WTF::move(injectedContent));
        }

        addInjectedContent(injectedContents);
        addTemporaryInjectedContent(injectedContents);

        completionHandler({ });
    });
}

void WebExtensionContext::scriptingGetRegisteredScripts(const Vector<RefPtr<StringImpl>>& scriptIDs, CompletionHandler<void(std::expected<Vector<WebExtensionRegisteredScriptParameters>, WebExtensionError>&&)>&& completionHandler)
{
    Vector<WebExtensionRegisteredScriptParameters> scripts;

    if (scriptIDs.isEmpty()) {
        // Return all registered scripts if no filter is specififed.
        for (auto& entry : m_registeredScriptsMap)
            scripts.append(protect(entry.value.get())->parameters());
    } else {
        for (auto& scriptID : borrow(scriptIDs)) {
            RefPtr registeredScript = m_registeredScriptsMap.get(scriptID);
            if (!registeredScript)
                continue;

            scripts.append(registeredScript->parameters());
        }
    }

    completionHandler(WTF::move(scripts));
}

void WebExtensionContext::scriptingUnregisterContentScripts(const Vector<RefPtr<StringImpl>>& scriptIDs, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"scripting.unregisterContentScripts()";

    // Remove all registered scripts if no filter is specififed.
    auto ids = scriptIDs.isEmpty() ? copyToVector(m_registeredScriptsMap.keys()) : scriptIDs;

    for (auto& scriptID : borrow(ids)) {
        if (!m_registeredScriptsMap.contains(scriptID)) {
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), makeString("no script with ID '"_s, scriptID, "'"_s)));
            return;
        }
    }

    registeredContentScriptsStore()->deleteScriptsWithIDs(ids, [this, protectedThis = Ref { *this }, ids, completionHandler = WTF::move(completionHandler)](StringImpl* errorMessage) mutable {
        if (!isEmpty(errorMessage)) {
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), errorMessage));
            return;
        }

        for (auto& scriptID : borrow(ids)) {
            if (RefPtr registeredScript = m_registeredScriptsMap.take(scriptID))
                registeredScript->removeUserScriptsAndStyleSheets(scriptID);

            removeTemporaryInjectedContent(scriptID);
        }

        completionHandler({ });
    });
}

void WebExtensionContext::loadRegisteredContentScripts()
{
    if (!hasPermission(WebExtensionPermission::scripting()))
        return;

    registeredContentScriptsStore()->getScripts([this, protectedThis = Ref { *this }](Vector<Ref<JSON::Object>> scripts, StringImpl* errorMessage) mutable {
        if (!isEmpty(errorMessage)) {
            RELEASE_LOG_ERROR(Extensions, "Unable to get registered scripts for extension %{private}@. Error: %{public}@", createNSString(m_uniqueIdentifier).get(), createNSString(errorMessage).get());
            return;
        }

        Vector<WebExtensionRegisteredScriptParameters> parametersVector;
        NSString *exceptionString;
        if (!WebExtensionAPIScripting::parseRegisteredContentScripts(toWebAPI(scripts), FirstTimeRegistration::Yes, parametersVector, &exceptionString)) {
            RELEASE_LOG_ERROR(Extensions, "Failed to parse injected content data for extension %{private}@. Error: %{public}@", createNSString(m_uniqueIdentifier).get(), exceptionString);
            return;
        }

        DynamicInjectedContentsMap injectedContentsMap;
        createInjectedContentForScripts(parametersVector, FirstTimeRegistration::Yes, injectedContentsMap, nil, &exceptionString);
        if (exceptionString) {
            RELEASE_LOG_ERROR(Extensions, "Failed to create injected content data for extension %{private}@. Error: %{public}@", createNSString(m_uniqueIdentifier).get(), exceptionString);
            return;
        }

        InjectedContentVector injectedContents;
        for (auto& parameters : borrow(parametersVector)) {
            auto injectedContent = injectedContentsMap.get(parameters.identifier);
            m_registeredScriptsMap.set(parameters.identifier, WebExtensionRegisteredScript::create(*this, parameters, injectedContent));
            injectedContents.append(WTF::move(injectedContent));
        }

        addInjectedContent(injectedContents);
    });
}

void WebExtensionContext::clearRegisteredContentScripts()
{
    m_registeredScriptsMap.clear();

    registeredContentScriptsStore()->deleteDatabase([](StringImpl* errorMessage) {
        if (!isEmpty(errorMessage))
            RELEASE_LOG_ERROR(Extensions, "Failed to delete registered content scripts database. Error: %s", makeUTF8CString(errorMessage));
    });
}

bool WebExtensionContext::createInjectedContentForScripts(const Vector<WebExtensionRegisteredScriptParameters>& scripts, FirstTimeRegistration firstTimeRegistration, DynamicInjectedContentsMap& injectedContentsMap, NSString *callingAPIName, NSString **errorMessage)
{
    Vector<RefPtr<StringImpl>> idsToAdd;

    for (auto& parameters : borrow(scripts)) {
        auto scriptID = parameters.identifier;

        if (firstTimeRegistration == FirstTimeRegistration::Yes && (m_registeredScriptsMap.contains(scriptID) || idsToAdd.containsIf([&](auto& item) { return equal(item, scriptID); }))) {
            *errorMessage = createNSString(toErrorString(StringImpl::create(callingAPIName).get(), nullString(), makeString("duplicate ID '"_s, scriptID, "'"_s))).autorelease();
            return false;
        }

        idsToAdd.append(scriptID);

        HashSet<Ref<WebExtensionMatchPattern>> includeMatchPatterns;
        HashSet<Ref<WebExtensionMatchPattern>> excludeMatchPatterns;

        // Optional. The list of JavaScript files to be injected into matching pages. These are injected in the order they appear in this array.
        auto *scriptPaths = parameters.js ? createNSArray(parameters.js.value()).get() : @[ ];
        scriptPaths = filterObjects(scriptPaths, ^(id key, NSString *string) {
            return !!string.length;
        });

        RefPtr extension = m_extension;
        for (NSString *scriptPath in scriptPaths) {
            if (auto scriptValue = extension->resourceStringForPath(StringImpl::create(scriptPath).get()); !scriptValue) {
                recordErrorIfNeeded(scriptValue.error());
                *errorMessage = createNSString(toErrorString(StringImpl::create(callingAPIName).get(), nullString(), makeString("invalid resource '"_s, StringImpl::create(scriptPath), "'"_s))).autorelease();
                return false;
            }
        }

        // Optional. The list of CSS files to be injected into matching pages. These are injected in the order they appear in this array, before any DOM is constructed or displayed for the page.
        auto *styleSheetPaths = parameters.css ? createNSArray(parameters.css.value()).get() : @[ ];
        styleSheetPaths = filterObjects(styleSheetPaths, ^(id key, NSString *string) {
            return !!string.length;
        });

        for (NSString *styleSheetPath in styleSheetPaths) {
            if (auto styleSheetValue = extension->resourceStringForPath(StringImpl::create(styleSheetPath).get()); !styleSheetValue) {
                recordErrorIfNeeded(styleSheetValue.error());
                *errorMessage = createNSString(toErrorString(StringImpl::create(callingAPIName).get(), nullString(), makeString("invalid resource '"_s, StringImpl::create(styleSheetPath), "'"_s))).autorelease();
                return false;
            }
        }

        // Required for first time registration. Specifies which pages the specified scripts and stylesheets will be injected into.
        auto *matchesArray = parameters.matchPatterns ? createNSArray(parameters.matchPatterns.value()).get() : @[ ];
        for (NSString *matchPatternString in matchesArray) {
            if (!matchPatternString.length) {
                *errorMessage = createNSString(toErrorString(StringImpl::create(callingAPIName).get(), nullString(), makeString("script with ID '"_s, scriptID, "' contains an empty match pattern"_s))).autorelease();
                return false;
            }

            RefPtr matchPattern = WebExtensionMatchPattern::getOrCreate(StringImpl::create(matchPatternString).get());
            if (!matchPattern || !matchPattern->isSupported()) {
                *errorMessage = createNSString(toErrorString(StringImpl::create(callingAPIName).get(), nullString(), makeString("script with ID '"_s, scriptID, "' has an invalid match pattern '"_s, StringImpl::create(matchPatternString), "'"_s))).autorelease();
                return false;
            }

            includeMatchPatterns.add(matchPattern.releaseNonNull());
        }

        // Optional. Excludes pages that this content script would otherwise be injected into.
        auto *excludeMatchesArray = parameters.excludeMatchPatterns ? createNSArray(parameters.excludeMatchPatterns.value()).get() : @[ ];
        for (NSString *matchPatternString in excludeMatchesArray) {
            if (!matchPatternString.length) {
                *errorMessage = createNSString(toErrorString(StringImpl::create(callingAPIName).get(), nullString(), makeString("script with ID '"_s, scriptID, "' contains an empty exclude match pattern"_s))).autorelease();
                return false;
            }

            RefPtr matchPattern = WebExtensionMatchPattern::getOrCreate(StringImpl::create(matchPatternString).get());
            if (!matchPattern || !matchPattern->isSupported()) {
                *errorMessage = createNSString(toErrorString(StringImpl::create(callingAPIName).get(), nullString(), makeString("script with ID '"_s, scriptID, "' has an invalid exclude match pattern '"_s, StringImpl::create(matchPatternString), "'"_s))).autorelease();
                return false;
            }

            excludeMatchPatterns.add(matchPattern.releaseNonNull());
        }

        InjectedContentData injectedContentData;
        injectedContentData.identifier = parameters.identifier;
        injectedContentData.includeMatchPatterns = WTF::move(includeMatchPatterns);
        injectedContentData.excludeMatchPatterns = WTF::move(excludeMatchPatterns);
        injectedContentData.injectionTime = parameters.injectionTime.value_or(WebExtension::InjectionTime::DocumentIdle);
        injectedContentData.injectsIntoAllFrames = parameters.allFrames.value_or(false);
        injectedContentData.matchParentFrame = parameters.matchParentFrame.value_or(WebCore::UserContentMatchParentFrame::Never);
        injectedContentData.contentWorldType = parameters.world.value_or(WebExtensionContentWorldType::ContentScript);
        injectedContentData.styleLevel = parameters.styleLevel.value_or(WebCore::UserStyleLevel::Author);
        injectedContentData.scriptPaths = makeVector<RefPtr<StringImpl>>(scriptPaths);
        injectedContentData.styleSheetPaths = makeVector<RefPtr<StringImpl>>(styleSheetPaths);

        injectedContentsMap.add(scriptID, WTF::move(injectedContentData));
    }

    return true;
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)

