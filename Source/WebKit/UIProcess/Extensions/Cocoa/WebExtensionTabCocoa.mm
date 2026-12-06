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
#import "WebExtensionTab.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#import "CocoaHelpers.h"
#import "Logging.h"
#import "WKSnapshotConfiguration.h"
#import "WKWebExtensionTab.h"
#import "WKWebExtensionTabConfigurationInternal.h"
#import "WKWebView.h"
#import "WKWebViewConfigurationPrivate.h"
#import "WKWebViewInternal.h"
#import "WKWebViewPrivate.h"
#import "WebExtensionContext.h"
#import "WebExtensionTabParameters.h"
#import "WebExtensionTabQueryParameters.h"
#import "WebExtensionUtilities.h"
#import "WebExtensionWindowIdentifier.h"
#import "WebPageProxy.h"
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebExtensionTab);

WebExtensionTab::WebExtensionTab(const WebExtensionContext& context, WKWebExtensionTab *delegate)
    : m_extensionContext(context)
    , m_delegate(delegate)
    , m_respondsToWindow([delegate respondsToSelector:@selector(windowForWebExtensionContext:)])
    , m_respondsToIndex([delegate respondsToSelector:@selector(indexInWindowForWebExtensionContext:)])
    , m_respondsToParentTab([delegate respondsToSelector:@selector(parentTabForWebExtensionContext:)])
    , m_respondsToSetParentTab([delegate respondsToSelector:@selector(setParentTab:forWebExtensionContext:completionHandler:)])
    , m_respondsToWebView([delegate respondsToSelector:@selector(webViewForWebExtensionContext:)])
    , m_respondsToTitle([delegate respondsToSelector:@selector(titleForWebExtensionContext:)])
    , m_respondsToIsPinned([delegate respondsToSelector:@selector(isPinnedForWebExtensionContext:)])
    , m_respondsToSetPinned([delegate respondsToSelector:@selector(setPinned:forWebExtensionContext:completionHandler:)])
    , m_respondsToIsReaderModeAvailable([delegate respondsToSelector:@selector(isReaderModeAvailableForWebExtensionContext:)])
    , m_respondsToIsReaderModeActive([delegate respondsToSelector:@selector(isReaderModeActiveForWebExtensionContext:)])
    , m_respondsToSetReaderModeActive([delegate respondsToSelector:@selector(setReaderModeActive:forWebExtensionContext:completionHandler:)])
    , m_respondsToIsPlayingAudio([delegate respondsToSelector:@selector(isPlayingAudioForWebExtensionContext:)])
    , m_respondsToIsMuted([delegate respondsToSelector:@selector(isMutedForWebExtensionContext:)])
    , m_respondsToSetMuted([delegate respondsToSelector:@selector(setMuted:forWebExtensionContext:completionHandler:)])
    , m_respondsToSize([delegate respondsToSelector:@selector(sizeForWebExtensionContext:)])
    , m_respondsToZoomFactor([delegate respondsToSelector:@selector(zoomFactorForWebExtensionContext:)])
    , m_respondsToSetZoomFactor([delegate respondsToSelector:@selector(setZoomFactor:forWebExtensionContext:completionHandler:)])
    , m_respondsToURL([delegate respondsToSelector:@selector(urlForWebExtensionContext:)])
    , m_respondsToPendingURL([delegate respondsToSelector:@selector(pendingURLForWebExtensionContext:)])
    , m_respondsToIsLoadingComplete([delegate respondsToSelector:@selector(isLoadingCompleteForWebExtensionContext:)])
    , m_respondsToDetectWebpageLocale([delegate respondsToSelector:@selector(detectWebpageLocaleForWebExtensionContext:completionHandler:)])
    , m_respondsToTakeSnapshot([delegate respondsToSelector:@selector(takeSnapshotUsingConfiguration:forWebExtensionContext:completionHandler:)])
    , m_respondsToLoadURL([delegate respondsToSelector:@selector(loadURL:forWebExtensionContext:completionHandler:)])
    , m_respondsToReload([delegate respondsToSelector:@selector(reloadFromOrigin:forWebExtensionContext:completionHandler:)])
    , m_respondsToGoBack([delegate respondsToSelector:@selector(goBackForWebExtensionContext:completionHandler:)])
    , m_respondsToGoForward([delegate respondsToSelector:@selector(goForwardForWebExtensionContext:completionHandler:)])
    , m_respondsToActivate([delegate respondsToSelector:@selector(activateForWebExtensionContext:completionHandler:)])
    , m_respondsToIsSelected([delegate respondsToSelector:@selector(isSelectedForWebExtensionContext:)])
    , m_respondsToSetSelected([delegate respondsToSelector:@selector(setSelected:forWebExtensionContext:completionHandler:)])
    , m_respondsToDuplicate([delegate respondsToSelector:@selector(duplicateUsingConfiguration:forWebExtensionContext:completionHandler:)])
    , m_respondsToClose([delegate respondsToSelector:@selector(closeForWebExtensionContext:completionHandler:)])
    , m_respondsToShouldGrantTabPermissionsOnUserGesture([delegate respondsToSelector:@selector(shouldGrantPermissionsOnUserGestureForWebExtensionContext:)])
    , m_respondsToShouldBypassPermissions([delegate respondsToSelector:@selector(shouldBypassPermissionsForWebExtensionContext:)])
{
    // Access to cache the result early, when the window is associated.
    isPrivate();
}

WebExtensionContext* WebExtensionTab::extensionContext() const
{
    return m_extensionContext.get();
}

bool WebExtensionTab::operator==(const WebExtensionTab& other) const
{
    return this == &other || (identifier() == other.identifier() && m_extensionContext == other.m_extensionContext && m_delegate.get() == other.m_delegate.get());
}

WebExtensionTabParameters WebExtensionTab::parameters() const
{
    RefPtr window = this->window();
    auto index = this->index();
    RefPtr parentTab = this->parentTab();

    WebExtensionTabParameters result {
        identifier(),

        url(),
        title(),

        window ? window->identifier() : WebExtensionWindowConstants::NoneIdentifier,
        index,

        size(),

        parentTab ? std::optional(parentTab->identifier()) : std::nullopt,

        isActive(),

        m_respondsToIsSelected ? std::optional(isSelected()) : std::nullopt,
        m_respondsToIsPinned ? std::optional(isPinned()) : std::nullopt,
        m_respondsToIsPlayingAudio ? std::optional(isPlayingAudio()) : std::nullopt,
        m_respondsToIsMuted ? std::optional(isMuted()) : std::nullopt,

        !isLoadingComplete(),
        isPrivate(),

        m_respondsToIsReaderModeAvailable ? std::optional(isReaderModeAvailable()) : std::nullopt,
        m_respondsToIsReaderModeActive ? std::optional(isReaderModeActive()) : std::nullopt
    };

    redactIfNeeded(result);

    return result;
}

void WebExtensionTab::redactIfNeeded(WebExtensionTabParameters& parameters) const
{
    if (extensionHasPermission())
        return;

    if (parameters.url)
        parameters.url = URL { };

    if (parameters.title)
        parameters.title = nullString();
}

WebExtensionTabParameters WebExtensionTab::unredactedChangedParameters(OptionSet<ChangedProperties> changedProperties) const
{
    return {
        std::nullopt, // identifier

        changedProperties.contains(ChangedProperties::URL) ? std::optional(url()) : std::nullopt,
        changedProperties.contains(ChangedProperties::Title) ? std::optional(title()) : std::nullopt,

        std::nullopt, // windowIdentifier
        std::nullopt, // index

        changedProperties.contains(ChangedProperties::Size) ? std::optional(size()) : std::nullopt,

        std::nullopt, // parentTabIdentifier
        std::nullopt, // active
        std::nullopt, // selected

        m_respondsToIsPinned && changedProperties.contains(ChangedProperties::Pinned) ? std::optional(isPinned()) : std::nullopt,
        m_respondsToIsPlayingAudio && changedProperties.contains(ChangedProperties::PlayingAudio) ? std::optional(isPlayingAudio()) : std::nullopt,
        m_respondsToIsMuted && changedProperties.contains(ChangedProperties::Muted) ? std::optional(isMuted()) : std::nullopt,

        changedProperties.contains(ChangedProperties::Loading) ? std::optional(!isLoadingComplete()) : std::nullopt,

        std::nullopt, // private

        m_respondsToIsReaderModeAvailable && changedProperties.contains(ChangedProperties::ReaderMode) ? std::optional(isReaderModeAvailable()) : std::nullopt,
        m_respondsToIsReaderModeActive && changedProperties.contains(ChangedProperties::ReaderMode) ? std::optional(isReaderModeActive()) : std::nullopt
    };
}

template<typename Fields>
static void overwriteSetFields(Fields& destination, const Fields& source)
{
    auto overwrite = [](auto& destinationField, const auto& sourceField) {
        if (sourceField)
            destinationField = sourceField;
    };

    overwrite(destination.url, source.url);
    overwrite(destination.title, source.title);
    overwrite(destination.size, source.size);
    overwrite(destination.pinned, source.pinned);
    overwrite(destination.audible, source.audible);
    overwrite(destination.muted, source.muted);
    overwrite(destination.loading, source.loading);
    overwrite(destination.readerModeAvailable, source.readerModeAvailable);
    overwrite(destination.showingReaderMode, source.showingReaderMode);
}

void WebExtensionTab::addChangedProperties(OptionSet<ChangedProperties> properties)
{
    // Capture the values now, since they can change again before the event fires.
    overwriteSetFields(m_pendingChangedParameters, unredactedChangedParameters(properties));
    m_changedProperties.add(properties);
}

void WebExtensionTab::clearChangedProperties()
{
    m_changedProperties = { };
    m_pendingChangedParameters = { };
    ++m_changedPropertiesBatch;
}

WebExtensionTabParameters WebExtensionTab::changedParameters(ValueSource valueSource) const
{
    // A property that changed again has lost its earlier value, so only a snapshot can report it.
    auto result = valueSource == ValueSource::Live ? unredactedChangedParameters(m_changedProperties) : m_pendingChangedParameters;

    // Redact when read, since permission can change after the change is reported.
    redactIfNeeded(result);

    return result;
}

WebExtensionTabParameters WebExtensionTab::parametersApplying(const WebExtensionTabParameters& changedParameters) const
{
    auto result = parameters();
    overwriteSetFields(result, changedParameters);

    return result;
}

void WebExtensionTab::didOpen()
{
    ASSERT(!m_isOpen);
    m_isOpen = true;

    // Seed with the state extensions first see, so the first update only reports what differs.
    if (extensionHasAccess())
        m_reportedParameters = parameters();
}

WebExtensionTab::HasChanges WebExtensionTab::removeUnchangedParameters(WebExtensionTabParameters& changedParameters)
{
    bool hasChanges = false;
    bool removedUnchanged = false;

    auto update = [&](auto& changed, auto& reported, bool canCompare = true) {
        if (!changed)
            return;

        if (canCompare && contentEquals(changed, reported)) {
            changed = std::nullopt;
            removedUnchanged = true;
            return;
        }

        reported = changed;
        hasChanges = true;
    };

    // Without permission, the URL and title are always empty, so comparing them would hide navigations.
    // Always report them so extensions still learn about every navigation.
    bool hasPermission = extensionHasPermission();
    update(changedParameters.url, m_reportedParameters.url, hasPermission);
    update(changedParameters.title, m_reportedParameters.title, hasPermission);
    update(changedParameters.size, m_reportedParameters.size);
    update(changedParameters.pinned, m_reportedParameters.pinned);
    update(changedParameters.audible, m_reportedParameters.audible);
    update(changedParameters.muted, m_reportedParameters.muted);
    update(changedParameters.loading, m_reportedParameters.loading);
    update(changedParameters.readerModeAvailable, m_reportedParameters.readerModeAvailable);
    update(changedParameters.showingReaderMode, m_reportedParameters.showingReaderMode);

    // Only report nothing when every changed value turned out to match what was last reported.
    return removedUnchanged && !hasChanges ? HasChanges::No : HasChanges::Yes;
}

bool WebExtensionTab::matches(const WebExtensionTabQueryParameters& parameters, AssumeWindowMatches assumeWindowMatches, std::optional<WebPageProxyIdentifier> webPageProxyIdentifier) const
{
    if (!extensionHasAccess())
        return false;

    if (assumeWindowMatches == AssumeWindowMatches::No && (parameters.windowIdentifier || parameters.windowType || parameters.frontmostWindow || parameters.currentWindow)) {
        auto window = this->window();
        if (!window)
            return false;

        if (!window->matches(parameters, webPageProxyIdentifier))
            return false;
    }

    if (auto index = this->index(); parameters.index && (index == notFound || index != parameters.index.value()))
        return false;

    bool isActive = this->isActive();
    if (parameters.active && isActive != parameters.active.value())
        return false;

    if (parameters.audible && isPlayingAudio() != parameters.audible.value())
        return false;

    if (parameters.hidden && isActive != !parameters.hidden.value())
        return false;

    if (parameters.loading && isLoadingComplete() != !parameters.loading.value())
        return false;

    if (parameters.muted && isMuted() != parameters.muted.value())
        return false;

    if (parameters.pinned && isPinned() != parameters.pinned.value())
        return false;

    if (parameters.selected && isSelected() != parameters.selected.value())
        return false;

    auto url = this->url();
    if ((parameters.urlPatterns || parameters.titlePattern) && !extensionHasPermission())
        return false;

    if (parameters.urlPatterns) {
        bool matchesAnyPattern = false;
        for (auto& patternString : borrow(parameters.urlPatterns.value())) {
            RefPtr matchPattern = WebExtensionMatchPattern::getOrCreate(patternString);
            if (!matchPattern)
                continue;

            if (matchPattern->matchesURL(url)) {
                matchesAnyPattern = true;
                break;
            }
        }

        if (!matchesAnyPattern)
            return false;
    }

    if (parameters.titlePattern) {
        if (!WebCore::matchesWildcardPattern(parameters.titlePattern.value(), title()))
            return false;
    }

    return true;
}

bool WebExtensionTab::extensionHasAccess() const
{
    bool isPrivate = this->isPrivate();
    return !isPrivate || (isPrivate && extensionContext()->hasAccessToPrivateData());
}

bool WebExtensionTab::extensionHasPermission() const
{
    ASSERT(extensionHasAccess());

    RefPtr extensionContext = m_extensionContext.get();
    if (!extensionContext)
        return false;

    if (m_respondsToShouldBypassPermissions && [m_delegate shouldBypassPermissionsForWebExtensionContext:extensionContext->wrapper()])
        return true;

    return extensionContext->hasPermission(url(), const_cast<WebExtensionTab*>(this));
}

bool WebExtensionTab::extensionHasTemporaryPermission() const
{
    ASSERT(extensionHasAccess());
    RefPtr temporaryPattern = temporaryPermissionMatchPattern();
    return temporaryPattern && temporaryPattern->matchesURL(url());
}

RefPtr<WebExtensionWindow> WebExtensionTab::window() const
{
    if (!isValid() || !m_respondsToWindow)
        return nullptr;

    RefPtr extensionContext = m_extensionContext.get();
    if (!extensionContext)
        return nullptr;

    auto window = [m_delegate windowForWebExtensionContext:extensionContext->wrapper()];
    if (!window)
        return nullptr;

    return extensionContext->getOrCreateWindow(window);
}

size_t WebExtensionTab::index() const
{
    if (!isValid())
        return notFound;

    if (m_respondsToIndex) {
        auto index = [m_delegate indexInWindowForWebExtensionContext:m_extensionContext->wrapper()];
        return index != NSNotFound ? index : notFound;
    }

    RefPtr window = this->window();
    return window ? window->tabs().find(*this) : notFound;
}

RefPtr<WebExtensionTab> WebExtensionTab::parentTab() const
{
    if (!isValid() || !m_respondsToParentTab)
        return nullptr;

    RefPtr extensionContext = m_extensionContext.get();
    if (!extensionContext)
        return nullptr;

    auto parentTab = [m_delegate parentTabForWebExtensionContext:extensionContext->wrapper()];
    if (!parentTab)
        return nullptr;

    return extensionContext->getOrCreateTab(parentTab);
}

void WebExtensionTab::setParentTab(RefPtr<WebExtensionTab> parentTab, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.update()";

    if (!isValid() || !m_respondsToSetParentTab) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"it is not implemented for 'openerTabId'").get()));
        return;
    }

    [m_delegate setParentTab:(parentTab ? parentTab->delegate() : nil) forWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for setParentTab: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

WKWebView *WebExtensionTab::webView() const
{
    if (!isValid() || !m_respondsToWebView)
        return nil;

    auto *webView = [m_delegate webViewForWebExtensionContext:m_extensionContext->wrapper()];
    if (!webView)
        return nil;

    THROW_UNLESS([webView isKindOfClass:WKWebView.class], @"Object returned by webViewForWebExtensionContext: is not a WKWebView");

    auto *configuredExtensionController = webView.configuration.webExtensionController;
    auto *expectedExtensionController = extensionContext()->extensionController()->wrapper();
    if (!configuredExtensionController || configuredExtensionController != expectedExtensionController) {
        RELEASE_LOG_ERROR_IF(!configuredExtensionController, Extensions, "web view %p returned by webViewForWebExtensionContext: is not configured with a WKWebExtensionController", webView);
        RELEASE_LOG_ERROR_IF(configuredExtensionController && configuredExtensionController != expectedExtensionController, Extensions, "web view %p returned by webViewForWebExtensionContext: is not configured with the same WKWebExtensionController as extension context; %{public}@ != %{public}@", webView, configuredExtensionController, expectedExtensionController);
        ASSERT_NOT_REACHED();
        return nil;
    }

    return webView;
}

RefPtr<StringImpl> WebExtensionTab::title() const
{
    if (!isValid() || !m_respondsToTitle)
        return StringImpl::create(webView().title);

    auto *tabTitle = [m_delegate titleForWebExtensionContext:m_extensionContext->wrapper()];
    THROW_UNLESS(!tabTitle || [tabTitle isKindOfClass:NSString.class], @"Object returned by tabTitleForWebExtensionContext: is not a string");

    return StringImpl::create(tabTitle);
}

bool WebExtensionTab::isOpen() const
{
    return m_isOpen && isValid();
}

bool WebExtensionTab::isActive() const
{
    if (!isValid())
        return false;

    RefPtr window = this->window();
    return window && window->activeTab() == this;
}

bool WebExtensionTab::isSelected() const
{
    if (!isValid() || !m_respondsToIsSelected)
        return isActive();

    return [m_delegate isSelectedForWebExtensionContext:m_extensionContext->wrapper()];
}

void WebExtensionTab::setPinned(bool pinned, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.update()";

    if (!isValid() || !m_respondsToSetPinned) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"it is not implemented for 'pinned' set to `true`").get()));
        return;
    }

    [m_delegate setPinned:pinned forWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for pin: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

bool WebExtensionTab::isPinned() const
{
    if (!isValid() || !m_respondsToIsPinned)
        return false;

    return [m_delegate isPinnedForWebExtensionContext:m_extensionContext->wrapper()];
}

bool WebExtensionTab::isPrivate() const
{
    if (m_cachedPrivate)
        return m_private;

    if (!isValid())
        return false;

    RefPtr window = this->window();
    if (!window)
        return false;

    // Private can't change after the fact, so cache it for quick access and to ensure it does not change.
    m_private = window->isPrivate();
    m_cachedPrivate = true;

    return m_private;
}

void WebExtensionTab::setReaderModeActive(bool showReaderMode, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.toggleReaderMode()";

    if (!isValid() || !m_respondsToSetReaderModeActive) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"it is not implemented").get()));
        return;
    }

    if (showReaderMode && !isReaderModeActive() && !isReaderModeAvailable()) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"the specified tab cannot be placed into reader mode").get()));
        return;
    }

    [m_delegate setReaderModeActive:showReaderMode forWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for toggleReaderMode: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

bool WebExtensionTab::isReaderModeAvailable() const
{
    if (!isValid() || !m_respondsToIsReaderModeAvailable)
        return false;

    return [m_delegate isReaderModeAvailableForWebExtensionContext:m_extensionContext->wrapper()];
}

bool WebExtensionTab::isReaderModeActive() const
{
    if (!isValid() || !m_respondsToIsReaderModeActive)
        return false;

    return [m_delegate isReaderModeActiveForWebExtensionContext:m_extensionContext->wrapper()];
}

void WebExtensionTab::setMuted(bool muted, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.update()";

    if (!isValid() || !m_respondsToSetMuted) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"it is not implemented for 'muted' set to `true`").get()));
        return;
    }

    [m_delegate setMuted:muted forWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for mute: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

bool WebExtensionTab::isPlayingAudio() const
{
    if (!isValid() || !m_respondsToIsPlayingAudio)
        return false;

    return [m_delegate isPlayingAudioForWebExtensionContext:m_extensionContext->wrapper()];
}

bool WebExtensionTab::isMuted() const
{
    if (!isValid() || !m_respondsToIsMuted)
        return false;

    return [m_delegate isMutedForWebExtensionContext:m_extensionContext->wrapper()];
}

CGSize WebExtensionTab::size() const
{
    if (!isValid() || !m_respondsToSize)
        return webView().frame.size;

    return [m_delegate sizeForWebExtensionContext:m_extensionContext->wrapper()];
}

double WebExtensionTab::zoomFactor() const
{
    if (!isValid() || !m_respondsToZoomFactor)
        return webView().pageZoom;

    return [m_delegate zoomFactorForWebExtensionContext:m_extensionContext->wrapper()];
}

void WebExtensionTab::setZoomFactor(double zoomFactor, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.setZoom()";

    if (!isValid() || !m_respondsToSetZoomFactor) {
        webView().pageZoom = zoomFactor;
        completionHandler({ });
        return;
    }

    [m_delegate setZoomFactor:zoomFactor forWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for setZoomFactor: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

URL WebExtensionTab::url() const
{
    if (!isValid() || !m_respondsToURL)
        return webView().URL;

    auto *url = [m_delegate urlForWebExtensionContext:m_extensionContext->wrapper()];
    THROW_UNLESS(!url || [url isKindOfClass:NSURL.class], @"Object returned by urlForWebExtensionContext: is not a URL");

    return url;
}

URL WebExtensionTab::pendingURL() const
{
    if (!isValid() || !m_respondsToPendingURL)
        return { };

    auto *pendingURL = [m_delegate pendingURLForWebExtensionContext:m_extensionContext->wrapper()];
    THROW_UNLESS(!pendingURL || [pendingURL isKindOfClass:NSURL.class], @"Object returned by pendingURLForWebExtensionContext: is not a URL");

    return pendingURL;
}

bool WebExtensionTab::isLoadingComplete() const
{
    if (!isValid() || !m_respondsToIsLoadingComplete)
        return !webView().isLoading;

    return [m_delegate isLoadingCompleteForWebExtensionContext:m_extensionContext->wrapper()];
}

void WebExtensionTab::detectWebpageLocale(CompletionHandler<void(std::expected<NSLocale *, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.detectLanguage()";

    if (!isValid() || !m_respondsToDetectWebpageLocale) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"it is not implemented").get()));
        return;
    }

    [m_delegate detectWebpageLocaleForWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSLocale *locale, NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for detectWebpageLocale: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        THROW_UNLESS(!locale || [locale isKindOfClass:NSLocale.class], @"Object passed to completionHandler of detectWebpageLocaleForWebExtensionContext:completionHandler: is not an NSLocale");
        completionHandler(locale);
    }).get()];
}

void WebExtensionTab::captureVisibleWebpage(CompletionHandler<void(std::expected<CocoaImage *, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.captureVisibleTab()";

    bool delegateIsUnavailable = !isValid() || !m_respondsToTakeSnapshot;
    WKWebView *webView = delegateIsUnavailable ? this->webView() : nil;

    if (delegateIsUnavailable && !webView) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"capture is unavailable for this tab").get()));
        return;
    }

    auto internalCompletionHandler = makeBlockPtr([completionHandler = WTF::move(completionHandler)](CocoaImage *image, NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for captureVisibleWebpage: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        THROW_UNLESS(!image || [image isKindOfClass:[CocoaImage class]], @"Object passed to completionHandler of captureVisibleWebpageForWebExtensionContext:completionHandler: is not an image");
        completionHandler(image);
    });

    NSRect snapshotRect = webView.bounds;
#if PLATFORM(MAC)
    snapshotRect.size.height -= webView._topContentInset;
#endif

    WKSnapshotConfiguration *snapshotConfiguration = [[WKSnapshotConfiguration alloc] init];
    snapshotConfiguration.rect = snapshotRect;

    if (delegateIsUnavailable) {
        [webView takeSnapshotWithConfiguration:snapshotConfiguration completionHandler:internalCompletionHandler.get()];
        return;
    }

    [m_delegate takeSnapshotUsingConfiguration:snapshotConfiguration forWebExtensionContext:m_extensionContext->wrapper() completionHandler:internalCompletionHandler.get()];
}

void WebExtensionTab::loadURL(const URL& url, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.update()";

    if (!isValid() || !m_respondsToLoadURL) {
        [webView() loadRequest:[NSURLRequest requestWithURL:url.createNSURL().get()]];
        completionHandler({ });
        return;
    }

    [m_delegate loadURL:url.createNSURL().get() forWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for loadURL: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

void WebExtensionTab::reload(ReloadFromOrigin fromOrigin, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.reload()";

    if (!isValid() || !m_respondsToReload) {
        [webView() reload];
        completionHandler({ });
        return;
    }

    [m_delegate reloadFromOrigin:(fromOrigin == ReloadFromOrigin::Yes) forWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for reload: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

void WebExtensionTab::goBack(CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.goBack()";

    if (!isValid() || !m_respondsToGoBack) {
        [webView() goBack];
        completionHandler({ });
        return;
    }

    [m_delegate goBackForWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for goBack: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

void WebExtensionTab::goForward(CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.goForward()";

    if (!isValid() || !m_respondsToGoForward) {
        [webView() goForward];
        completionHandler({ });
        return;
    }

    [m_delegate goForwardForWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for goForward: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

void WebExtensionTab::activate(CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.update()";

    if (!isValid() || !m_respondsToActivate) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"it is not implemented for 'active' set to `true`").get()));
        return;
    }

    [m_delegate activateForWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for activate: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

void WebExtensionTab::setSelected(bool selected, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.update()";

    if (!isValid() || !m_respondsToSetSelected) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"it is not implemented for 'highlighted' or 'selected' set to `true`").get()));
        return;
    }

    [m_delegate setSelected:selected forWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for select: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

void WebExtensionTab::duplicate(const WebExtensionTabParameters& parameters, CompletionHandler<void(std::expected<RefPtr<WebExtensionTab>, WebExtensionError>&&)>&& completionHandler)
{
    ASSERT(!parameters.audible);
    ASSERT(!parameters.loading);
    ASSERT(!parameters.muted);
    ASSERT(!parameters.parentTabIdentifier);
    ASSERT(!parameters.pinned);
    ASSERT(!parameters.privateBrowsing);
    ASSERT(!parameters.readerModeAvailable);
    ASSERT(!parameters.showingReaderMode);
    ASSERT(!parameters.size);
    ASSERT(!parameters.title);
    ASSERT(!parameters.url);

    static NSString * const apiName = @"tabs.duplicate()";

    if (!isValid() || !m_respondsToDuplicate) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"it is not implemented").get()));
        return;
    }

    RefPtr extensionContext = m_extensionContext.get();
    if (!extensionContext) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"the extension is not loaded").get()));
        return;
    }

    auto window = parameters.windowIdentifier ? extensionContext->getWindow(parameters.windowIdentifier.value()) : this->window();

    size_t index = 0;
    if (parameters.index)
        index = parameters.index.value();
    else if (auto currentIndex = this->index(); currentIndex != notFound)
        index = currentIndex + 1;

    WKWebExtensionTabConfiguration *configuration = [[WKWebExtensionTabConfiguration alloc] _init];
    configuration.shouldBeActive = parameters.active.value_or(true);
    configuration.shouldAddToSelection = configuration.shouldBeActive ?: parameters.selected.value_or(false);
    configuration.window = window ? window->delegate() : nil;
    configuration.index = index;

    [m_delegate duplicateUsingConfiguration:configuration forWebExtensionContext:extensionContext->wrapper() completionHandler:makeBlockPtr([extensionContext, completionHandler = WTF::move(completionHandler)](id<WKWebExtensionTab> duplicatedTab, NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for duplicate: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        if (!duplicatedTab) {
            completionHandler({ });
            return;
        }

        completionHandler(RefPtr { extensionContext->getOrCreateTab(duplicatedTab).ptr() });
    }).get()];
}

void WebExtensionTab::close(CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    static NSString * const apiName = @"tabs.remove()";

    if (!isValid() || !m_respondsToClose) {
        completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(@"it is not implemented").get()));
        return;
    }

    [m_delegate closeForWebExtensionContext:m_extensionContext->wrapper() completionHandler:makeBlockPtr([protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        if (error) {
            RELEASE_LOG_ERROR(Extensions, "Error for tab close: %{public}@", privacyPreservingDescription(error));
            completionHandler(toWebExtensionError(StringImpl::create(apiName).get(), nullString(), StringImpl::create(error.localizedDescription).get()));
            return;
        }

        completionHandler({ });
    }).get()];
}

bool WebExtensionTab::shouldGrantPermissionsOnUserGesture() const
{
    if (!isValid() || !m_respondsToShouldGrantTabPermissionsOnUserGesture)
        return true;

    return [m_delegate shouldGrantPermissionsOnUserGestureForWebExtensionContext:m_extensionContext->wrapper()];
}

WebExtensionTab::WebProcessProxySet WebExtensionTab::processes(WebExtensionEventListenerType listenerType, WebExtensionContentWorldType contentWorldType) const
{
    if (!isValid())
        return { };

    auto *webView = this->webView();
    if (!webView)
        return { };

    RefPtr extensionContext = m_extensionContext.get();
    if (!extensionContext)
        return { };

    RefPtr page = webView->_page.get();
    if (!page)
        return { };

    WebProcessProxySet pageProcesses;
    page->forEachWebContentProcess([&](auto& webProcess, auto pageIdentifier) {
        pageProcesses.add(webProcess);
    });

    // Return the intersection of processes in the page that listen to the event.
    return extensionContext->processes({ listenerType }, { contentWorldType }, [&](auto& process, auto& page, auto& frame) {
        return pageProcesses.contains(process);
    });
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
