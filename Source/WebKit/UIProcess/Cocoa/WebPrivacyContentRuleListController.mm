/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#import "WebPrivacyContentRuleListController.h"

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

#import "Logging.h"
#import "WKContentRuleListStoreInternal.h"
#import <pal/spi/cocoa/WebPrivacySPI.h>
#import <wtf/BlockPtr.h>
#import <pal/cocoa/WebPrivacySoftLink.h>

namespace WebKit {

ResourceMonitorURLsController& ResourceMonitorURLsController::singleton()
{
    static MainRunLoopNeverDestroyed<ResourceMonitorURLsController> sharedInstance;
    return sharedInstance.get();
}

void ResourceMonitorURLsController::setContentRuleListStore(API::ContentRuleListStore& store)
{
    m_contentRuleListStore = &store;
}

bool ResourceMonitorURLsController::canRequestContentRuleList() const
{
    return PAL::isWebPrivacyFrameworkAvailable() && [PAL::getWPResourcesClassSingleton() instancesRespondToSelector:@selector(prepareResourceMonitorRulesForStore:completionHandler:)];
}

void ResourceMonitorURLsController::requestContentRuleList(PrepareCompletionHandler&& completionHandler)
{
    Ref<API::ContentRuleListStore> store = m_contentRuleListStore ? *m_contentRuleListStore : API::ContentRuleListStore::defaultStoreSingleton();

    [[PAL::getWPResourcesClassSingleton() sharedInstance] prepareResourceMonitorRulesForStore:protect(wrapper(store.get())).get() completionHandler:makeBlockPtr([completionHandler = WTF::move(completionHandler)](WKContentRuleList *list, bool updated, NSError *error) mutable {
        if (error)
            RELEASE_LOG_ERROR(ResourceMonitoring, "Failed to request resource monitor urls from WebPrivacy: %@", error);

        completionHandler(list, updated);
    }).get()];
}

void ResourceMonitorURLsController::getSource(CompletionHandler<void(String&&)>&& completionHandler)
{
    RELEASE_ASSERT(RunLoop::isMain());
    if (!PAL::isWebPrivacyFrameworkAvailable() || ![PAL::getWPResourcesClassSingleton() instancesRespondToSelector:@selector(requestResourceMonitorRulesSource:completionHandler:)]) {
        completionHandler({ });
        return;
    }

    static MainRunLoopNeverDestroyed<Vector<CompletionHandler<void(NSString *)>, 1>> lookupCompletionHandlers;
    lookupCompletionHandlers->append(WTF::move(completionHandler));
    if (lookupCompletionHandlers->size() > 1)
        return;

    [[PAL::getWPResourcesClassSingleton() sharedInstance] requestResourceMonitorRulesSource:nil completionHandler:^(NSString *source, NSError *error) {
        if (error)
            RELEASE_LOG_ERROR(ResourceMonitoring, "Failed to request resource monitor urls source from WebPrivacy");

        for (auto& completionHandler : std::exchange(lookupCompletionHandlers.get(), { }))
            completionHandler(source);
    }];
}

TrackingPreventionContentRuleListController& TrackingPreventionContentRuleListController::singleton()
{
    static MainRunLoopNeverDestroyed<TrackingPreventionContentRuleListController> sharedInstance;
    return sharedInstance.get();
}

unsigned TrackingPreventionContentRuleListController::resourceTypeValue() const
{
    return WPResourceTypeDefaultTrackerBlockRules;
}

bool TrackingPreventionContentRuleListController::canRequestContentRuleList() const
{
    return PAL::isWebPrivacyFrameworkAvailable() && [PAL::getWPResourcesClassSingleton() instancesRespondToSelector:@selector(loadDefaultContentRuleListForStore:completionHandler:)];
}

void TrackingPreventionContentRuleListController::requestContentRuleList(PrepareCompletionHandler&& completionHandler)
{
    Ref<API::ContentRuleListStore> store = API::ContentRuleListStore::defaultStoreSingleton();

    [[PAL::getWPResourcesClassSingleton() sharedInstance] loadDefaultContentRuleListForStore:protect(wrapper(store.get())).get() completionHandler:makeBlockPtr([completionHandler = WTF::move(completionHandler)](WKContentRuleList *list, NSError *error) mutable {
        if (error)
            RELEASE_LOG_ERROR(ResourceLoadStatistics, "Failed to load the tracking prevention content rule list from WebPrivacy: %@", error);

        completionHandler(list);
    }).get()];
}

} // namespace WebKit

#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
