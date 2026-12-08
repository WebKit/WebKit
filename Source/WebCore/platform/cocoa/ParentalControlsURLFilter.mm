/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "ParentalControlsURLFilter.h"

#if HAVE(WEBCONTENTRESTRICTIONS)

#if HAVE(WEBCONTENTRESTRICTIONS_TRANSITIVE_TRUST)
#import "DeprecatedGlobalSettings.h"
#endif

#import "Logging.h"
#import "ParentalControlsURLFilterParameters.h"
#import <wtf/BlockPtr.h>
#import <wtf/CompletionHandler.h>
#import <wtf/MainThread.h>
#import <wtf/Scope.h>
#import <wtf/URL.h>
#import <wtf/WorkQueue.h>
#import <wtf/cf/NotificationCenterCF.h>
#import <wtf/cocoa/VectorCocoa.h>

#if HAVE(BROWSERENGINEKIT_WEBCONTENTFILTER) && !HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
#import <BrowserEngineKit/BrowserEngineKit.h>
#import <wtf/CrossThreadCopier.h>
#import <wtf/SoftLinking.h>

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/BEKAdditions.h>)
#import <WebKitAdditions/BEKAdditions.h>
#endif

SOFT_LINK_FRAMEWORK(BrowserEngineKit)
SOFT_LINK_CLASS(BrowserEngineKit, BEWebContentFilter)
#else
#import <pal/cocoa/WebContentRestrictionsSoftLink.h>
#endif

namespace WebCore {

#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)

static bool wcrBrowserEngineClientEnabled(const String& path)
{
    if (!path.isEmpty())
        return [PAL::getWCRBrowserEngineClientClassSingleton() shouldEvaluateURLsForConfigurationAtPath:path.createNSString().get()];

    return [PAL::getWCRBrowserEngineClientClassSingleton() shouldEvaluateURLs];
}

static HashMap<String, Ref<ParentalControlsURLFilter>>& allFiltersWithConfigurationPath()
{
    static MainThreadNeverDestroyed<HashMap<String, Ref<ParentalControlsURLFilter>>> map;
    return map;
}

ParentalControlsURLFilter& ParentalControlsURLFilter::filterWithConfigurationPath(const String& path)
{
    // Coalesce null string into the empty string.
    String key = path.isEmpty() ? emptyString() : path;

    auto& map = allFiltersWithConfigurationPath();
    auto iterator = map.find(key);
    if (iterator != map.end())
        return iterator->value;

    return map.set(WTF::move(key), adoptRef(*new ParentalControlsURLFilter(path))).iterator->value.get();
}

ParentalControlsURLFilter::ParentalControlsURLFilter(const String& configurationPath)
    : m_configurationPath(configurationPath)
{
}

#else

#if !HAVE(BROWSERENGINEKIT_WEBCONTENTFILTER)
static bool wcrBrowserEngineClientEnabled()
{
    return [PAL::getWCRBrowserEngineClientClassSingleton() shouldEvaluateURLs];
}
#endif

NODELETE static RefPtr<ParentalControlsURLFilter>& globalFilter()
{
    static MainThreadNeverDestroyed<RefPtr<ParentalControlsURLFilter>> filter;
    return filter.get();
}

ParentalControlsURLFilter& ParentalControlsURLFilter::singleton()
{
    if (!globalFilter())
        setGlobalFilter(adoptRef(*new ParentalControlsURLFilter));

    return *globalFilter();
}

void ParentalControlsURLFilter::setGlobalFilter(Ref<ParentalControlsURLFilter>&& filter)
{
    RELEASE_ASSERT(!globalFilter());
    globalFilter() = WTF::move(filter);
}

bool ParentalControlsURLFilter::hasGlobalFilter()
{
    return !!globalFilter();
}

#endif

void ParentalControlsURLFilter::setFilterForTesting(Ref<ParentalControlsURLFilter>&& filter)
{
#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    allFiltersWithConfigurationPath().set(emptyString(), WTF::move(filter));
#else
    setGlobalFilter(WTF::move(filter));
#endif
}

ParentalControlsURLFilter::ParentalControlsURLFilter() = default;

WorkQueue& ParentalControlsURLFilter::workQueueSingleton()
{
    static NeverDestroyed<Ref<WorkQueue>> queue(WorkQueue::create("ParentalControlsContentFilter queue"_s));
    return queue.get();
}

static void webContentFilterTypeDidChange(CFNotificationCenterRef, void*, CFStringRef, const void*, CFDictionaryRef)
{
#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    for (auto& filter : allFiltersWithConfigurationPath().values())
        filter->resetIsEnabled();
#else
    ParentalControlsURLFilter::singleton().resetIsEnabled();
#endif
}

UNUSED_FUNCTION static void registerNotificationForWebContentFilterTypeChange()
{
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        CFNotificationCenterAddObserver(CFNotificationCenterGetDarwinNotifyCenterSingleton(), nullptr, &webContentFilterTypeDidChange, CFSTR("com.apple.ManagedConfiguration.webContentFilterTypeChanged"), nullptr, CFNotificationSuspensionBehaviorCoalesce);
        CFNotificationCenterAddObserver(CFNotificationCenterGetDarwinNotifyCenterSingleton(), nullptr, &webContentFilterTypeDidChange, CFSTR("com.apple.WebKit.WebContentRestrictionsChanged"), nullptr, CFNotificationSuspensionBehaviorCoalesce);
    });
}

void ParentalControlsURLFilter::resetIsEnabled()
{
    m_isEnabled = std::nullopt;
}

ParentalControlsURLFilter::~ParentalControlsURLFilter() = default;

bool ParentalControlsURLFilter::isEnabledImpl() const
{
#if HAVE(BROWSERENGINEKIT_WEBCONTENTFILTER) && !HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    return [getBEWebContentFilterClassSingleton() shouldEvaluateURLs];
#elif HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    return wcrBrowserEngineClientEnabled(m_configurationPath);
#else
    return wcrBrowserEngineClientEnabled();
#endif
}

bool ParentalControlsURLFilter::isEnabled() const
{
#if PLATFORM(MAC)
    // FIXME: This can be removed after rdar://159207397 is fixed.
    static std::optional<bool> cachedWcrFilterEnabled;
    bool wcrFilterEnabled = isEnabledImpl();

    if (cachedWcrFilterEnabled != wcrFilterEnabled) {
        RELEASE_LOG(ContentFiltering, "%p - ParentalControlsURLFilter::isEnabled %d", this, wcrFilterEnabled);
        cachedWcrFilterEnabled = wcrFilterEnabled;
    }

    return wcrFilterEnabled;
#else
    if (!m_isEnabled) {
        m_isEnabled = isEnabledImpl();
        RELEASE_LOG(ContentFiltering, "%p - ParentalControlsURLFilter::isEnabled %d", this, *m_isEnabled);
    }

    registerNotificationForWebContentFilterTypeChange();

    return *m_isEnabled;
#endif
}

void ParentalControlsURLFilter::isURLAllowed(IsMainFrameLoad isMainFrame, const URL& mainDocumentURL, const URL& url, ParentalControlsContentFilter& filter)
{
    isURLAllowedImpl(isMainFrame, mainDocumentURL, url, { [protectedThis = Ref { *this }, weakFilter = ThreadSafeWeakPtr { filter }] (bool allowed, NSData *replacementData) mutable {
        assertIsCurrent(workQueueSingleton());
        if (RefPtr filter = weakFilter.get())
            filter->didReceiveAllowDecisionOnQueue(allowed, replacementData);
    }, CompletionHandlerCallThread::AnyThread });
}

void ParentalControlsURLFilter::isURLAllowed(IsMainFrameLoad isMainFrame, const URL& mainDocumentURL, const URL& url, CompletionHandler<void(bool, NSData *)>&& completionHandler)
{
    isURLAllowedImpl(isMainFrame, mainDocumentURL, url, { [protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] (bool allowed, NSData *replacementData) mutable {
        assertIsCurrent(workQueueSingleton());
        callOnMainRunLoop([completionHandler = WTF::move(completionHandler), allowed, replacementData = RetainPtr { replacementData }]() mutable {
            completionHandler(allowed, replacementData.get());
        });
    }, CompletionHandlerCallThread::AnyThread });
}

#if HAVE(BROWSERENGINEKIT_WEBCONTENTFILTER) && !HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)

BEWebContentFilter* ParentalControlsURLFilter::ensureWebContentFilter()
{
    assertIsCurrent(workQueueSingleton());
    if (!m_webContentFilter)
        lazyInitialize(m_webContentFilter, adoptNS([allocBEWebContentFilterInstance() init]));

    return m_webContentFilter;
}

void ParentalControlsURLFilter::isURLAllowedImpl(IsMainFrameLoad isMainFrame, const URL& mainDocumentURL, const URL& url, CompletionHandler<void(bool, NSData *)>&& completionHandler)
{
    // mainDocumentURL acts as a root for Parental Controls policies. Accordingly, mainDocumentURL and url are required to match on mainframe navigations.
    auto& effectiveMainDocumentURL = (isMainFrame == IsMainFrameLoad::Yes) ? url : mainDocumentURL;

    workQueueSingleton().dispatch([this,
        protectedThis = Ref { *this },
        currentIsEnabled = isEnabled(),
        mainDocumentURL = crossThreadCopy(effectiveMainDocumentURL),
        url = crossThreadCopy(url),
        isMainFrame,
        completionHandler = WTF::move(completionHandler)]() mutable {

        // TODO: Remove once rdar://175796135 is merged.
        UNUSED_PARAM(isMainFrame);

        if (!currentIsEnabled) {
            completionHandler(true, nullptr);
            return;
        }

        RetainPtr filter = ensureWebContentFilter();

        auto evaluationCompletionBlock = makeBlockPtr([completionHandler = WTF::move(completionHandler)](BOOL shouldBlock, NSData *replacementData) mutable {
            // Make sure we don't crash even if [BEWebContentFilter evaluateURL:completionHandler:] calls its
            // completion handler more than once (which seems to happen in practice).
            if (!completionHandler)
                return;

            // BEWebContentFilter calls its completion handler on an intermediary queue, but callers of
            // isURLAllowedImpl() expect the result on workQueueSingleton().
            workQueueSingleton().dispatch([completionHandler = WTF::move(completionHandler), isAllowed = !shouldBlock, replacementData = RetainPtr { replacementData }] mutable {
                completionHandler(isAllowed, replacementData.get());
            });
        });

#if HAVE(WEBCONTENTRESTRICTIONS_TRANSITIVE_TRUST)
#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/BEKAdditions.h>)
        if (DeprecatedGlobalSettings::webContentRestrictionsTransitiveTrustEnabled()) {
            BOOL isMainFrameForEvaluation = (isMainFrame == IsMainFrameLoad::Yes);
            if ([filter respondsToSelector:@selector(evaluateURL:mainFrameURL:isMainFrame:completionHandler:)]) {
                [filter evaluateURL:url.createNSURL() mainFrameURL:mainDocumentURL.createNSURL() isMainFrame:isMainFrameForEvaluation completionHandler:evaluationCompletionBlock.get()];
                return;
            }
        }
#endif
#endif
        [filter evaluateURL:url.createNSURL() completionHandler:evaluationCompletionBlock.get()];
    });
}

void ParentalControlsURLFilter::allowURL(const URL& url, CompletionHandler<void(bool)>&& completionHandler)
{
    workQueueSingleton().dispatch([this, protectedThis = Ref { *this }, currentIsEnabled = isEnabled(), url = crossThreadCopy(url), completionHandler = WTF::move(completionHandler)] mutable {
        if (!currentIsEnabled) {
            callOnMainRunLoop([completionHandler = WTF::move(completionHandler)] mutable {
                completionHandler(true);
            });
            return;
        }

        [protect(ensureWebContentFilter()) allowURL:url.createNSURL() completionHandler:makeBlockPtr([completionHandler = WTF::move(completionHandler)](BOOL didAllow, NSError *) mutable {
            RELEASE_LOG(ContentFiltering, "ParentalControlsURLFilter::allowURL result %d.\n", didAllow);
            callOnMainRunLoop([didAllow, completionHandler = WTF::move(completionHandler)] mutable {
                if (completionHandler)
                    completionHandler(didAllow);
            });
        }).get()];
    });
}

#if HAVE(WEBCONTENTRESTRICTIONS_ASK_TO)
void ParentalControlsURLFilter::requestPermissionForURL(const URL& url, const URL& referrerURL, CompletionHandler<void(bool)>&& completionHandler
#if HAVE(UI_VIEW)
    , CocoaView* presentingView
#endif
)
{
    workQueueSingleton().dispatch([this, protectedThis = Ref { *this },
        currentIsEnabled = isEnabled(),
        url = crossThreadCopy(url),
        referrerURL = crossThreadCopy(referrerURL),
#if HAVE(UI_VIEW)
        presentingView = RetainPtr { presentingView },
#endif
        completionHandler = WTF::move(completionHandler)]() mutable {
#if HAVE(UI_VIEW)
        auto releasePresentingViewOnMainRunLoop = makeScopeExit([&presentingView] {
            callOnMainRunLoop([presentingView = WTF::move(presentingView)] { });
        });
#endif
        if (!currentIsEnabled) {
            callOnMainRunLoop([completionHandler = WTF::move(completionHandler)] mutable {
                completionHandler(true);
            });
            return;
        }
        RetainPtr filter = ensureWebContentFilter();
#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/BEKAdditions.h>)
        if ([filter respondsToSelector:@selector(requestPermissionForURL:referrerURL:presentingView:completionHandler:)]) {
            auto permissionDecisionCompletionHandler = makeBlockPtr([completionHandler = WTF::move(completionHandler)](BEWebContentFilterPermissionDecision result, NSError *) mutable {
                switch (result) {
                case BEWebContentFilterPermissionDecisionError:
                    RELEASE_LOG(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is error");
                    break;
                case BEWebContentFilterPermissionDecisionAllowed:
                    RELEASE_LOG(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is allowed");
                    break;
                case BEWebContentFilterPermissionDecisionDenied:
                    RELEASE_LOG(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is denied");
                    break;
                case BEWebContentFilterPermissionDecisionPending:
                    RELEASE_LOG(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is pending");
                    break;
                default:
                    RELEASE_LOG_ERROR(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is invalid, result:%ld", (long)result);
                    break;
                }

                bool didAllow = (result == BEWebContentFilterPermissionDecisionAllowed);
                callOnMainRunLoop([didAllow, completionHandler = WTF::move(completionHandler)] mutable {
                    if (completionHandler)
                        completionHandler(didAllow);
                });
            });
            [filter requestPermissionForURL:url.createNSURL() referrerURL:referrerURL.createNSURL() presentingView:
#if HAVE(UI_VIEW)
                presentingView.get()
#else
                nil
#endif
                completionHandler:permissionDecisionCompletionHandler.get()];
            return;
        }
#endif
        RELEASE_LOG_ERROR(Loading, "ParentalControlsURLFilter::requestPermissionForURL is running an unsupported configuration - default to denying permission");
        callOnMainRunLoop([completionHandler = WTF::move(completionHandler)] mutable {
            if (completionHandler)
                completionHandler(false);
        });
    });
}
#endif

#else

void ParentalControlsURLFilter::isURLAllowedImpl(IsMainFrameLoad isMainFrame, const URL& mainDocumentURL, const URL& url, CompletionHandler<void(bool, NSData *)>&& completionHandler)
{
    UNUSED_PARAM(isMainFrame);
    ASSERT(isMainThread());

    RetainPtr wcrBrowserEngineClient = effectiveWCRBrowserEngineClient();
    if (!wcrBrowserEngineClient) {
        workQueueSingleton().dispatch([completionHandler = WTF::move(completionHandler)]() mutable {
            completionHandler(true, nullptr);
        });
        return;
    }

#if HAVE(WEBCONTENTRESTRICTIONS_TRANSITIVE_TRUST)
    if (DeprecatedGlobalSettings::webContentRestrictionsTransitiveTrustEnabled()
        && [wcrBrowserEngineClient respondsToSelector:@selector(evaluateURL:mainDocumentURL:withCompletion:onCompletionQueue:)]) {
        [wcrBrowserEngineClient evaluateURL:url.createNSURL().get() mainDocumentURL:mainDocumentURL.createNSURL().get() withCompletion:makeBlockPtr([completionHandler = WTF::move(completionHandler)](BOOL shouldBlock, NSData *replacementData) mutable {
        completionHandler(!shouldBlock, replacementData);
        }).get() onCompletionQueue:protect(workQueueSingleton().dispatchQueue())];
        return;
    }
#endif
    UNUSED_PARAM(mainDocumentURL);
    [wcrBrowserEngineClient evaluateURL:url.createNSURL().get() withCompletion:makeBlockPtr([completionHandler = WTF::move(completionHandler)](BOOL shouldBlock, NSData *replacementData) mutable {
        completionHandler(!shouldBlock, replacementData);
        }).get() onCompletionQueue:protect(workQueueSingleton().dispatchQueue())];
}

void ParentalControlsURLFilter::allowURL(const URL& url, CompletionHandler<void(bool)>&& completionHandler)
{
    ASSERT(isMainThread());

    RetainPtr wcrBrowserEngineClient = effectiveWCRBrowserEngineClient();
    if (!wcrBrowserEngineClient)
        return completionHandler(true);

    [wcrBrowserEngineClient allowURL:url.createNSURL().get() withCompletion:makeBlockPtr([completionHandler = WTF::move(completionHandler)](BOOL didAllow, NSError *) mutable {
        ASSERT(isMainThread());
        RELEASE_LOG(ContentFiltering, "ParentalControlsURLFilter::allowURL result %d.\n", didAllow);
        completionHandler(didAllow);
    }).get()];
}

#if HAVE(WEBCONTENTRESTRICTIONS_ASK_TO)
void ParentalControlsURLFilter::requestPermissionForURL(const URL& url, const URL& referrerURL, CompletionHandler<void(bool)>&& completionHandler
#if HAVE(BROWSERENGINEKIT_WEBCONTENTFILTER) && HAVE(UI_VIEW)
    , CocoaView*
#endif
)
{
    ASSERT(isMainThread());

    RetainPtr wcrBrowserEngineClient = effectiveWCRBrowserEngineClient();
    if (!wcrBrowserEngineClient)
        return completionHandler(true);

#if PLATFORM(MAC)
    if ([wcrBrowserEngineClient respondsToSelector:@selector(askToBrowseURL:referrerURL:withCompletion:)]) {
        [wcrBrowserEngineClient askToBrowseURL:url.createNSURL().get() referrerURL:referrerURL.createNSURL().get() withCompletion:makeBlockPtr([completionHandler = WTF::move(completionHandler)](WCRAskToBrowseResponse result, NSError *) mutable {
            switch (result) {
            case WCRAskToBrowseResponseNone:
                RELEASE_LOG(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is none");
                break;
            case WCRAskToBrowseResponseApproved:
                RELEASE_LOG(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is approved");
                break;
            case WCRAskToBrowseResponseDenied:
                RELEASE_LOG(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is denied");
                break;
            case WCRAskToBrowseResponsePending:
                RELEASE_LOG(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is pending");
                break;
            default:
                RELEASE_LOG(Loading, "ParentalControlsURLFilter::requestPermissionForURL result is invalid, result:%ld", (long)result);
                break;
            }
            bool didAllow = (result == WCRAskToBrowseResponseApproved);
            ASSERT(isMainThread());
            completionHandler(didAllow);
        }).get()];
        return;
    }
#else
    UNUSED_PARAM(url);
    UNUSED_PARAM(referrerURL);
#endif

    RELEASE_LOG(ContentFiltering, "ParentalControlsURLFilter::requestPermissionForURL falls back to allow.");
    return completionHandler(true);
}
#endif

WCRBrowserEngineClient* ParentalControlsURLFilter::effectiveWCRBrowserEngineClient()
{
    if (!isEnabled())
        return nullptr;

#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    if (!m_wcrBrowserEngineClient && !m_configurationPath.isEmpty())
        lazyInitialize(m_wcrBrowserEngineClient, adoptNS([PAL::allocWCRBrowserEngineClientInstance() initWithConfigurationAtPath:m_configurationPath.createNSString().get()]));
#endif

    if (!m_wcrBrowserEngineClient)
        lazyInitialize(m_wcrBrowserEngineClient, adoptNS([PAL::allocWCRBrowserEngineClientInstance() init]));

    return m_wcrBrowserEngineClient.get();
}

#endif // HAVE(BROWSERENGINEKIT_WEBCONTENTFILTER) && !HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)

void ParentalControlsURLFilter::allowURL(const ParentalControlsURLFilterParameters& parameters, CompletionHandler<void(bool)>&& completionHandler)
{
#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    Ref filter = WebCore::ParentalControlsURLFilter::filterWithConfigurationPath(parameters.configurationPath);
#else
    Ref filter = WebCore::ParentalControlsURLFilter::singleton();
#endif
    filter->allowURL(parameters.urlToAllow, WTF::move(completionHandler));
}

} // namespace WebCore

#endif // HAVE(WEBCONTENTRESTRICTIONS)
