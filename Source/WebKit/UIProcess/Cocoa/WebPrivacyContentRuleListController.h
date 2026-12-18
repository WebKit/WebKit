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

#pragma once

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

#import "APIContentRuleListStore.h"
#import "WebPrivacyHelpers.h"
#import <wtf/CompletionHandler.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RunLoop.h>
#import <wtf/Vector.h>
#import <wtf/text/WTFString.h>

OBJC_CLASS WKContentRuleList;

namespace WebKit {

template<typename... Arguments>
class WebPrivacyContentRuleListController {
public:
    using PrepareCompletionHandler = CompletionHandler<void(WKContentRuleList *, Arguments...)>;

    virtual ~WebPrivacyContentRuleListController() = default;

    void prepare(PrepareCompletionHandler&& completionHandler)
    {
        RELEASE_ASSERT(RunLoop::isMain());
        if (!canRequestContentRuleList()) {
            completionHandler(nullptr, Arguments { }...);
            return;
        }

        m_pendingCompletionHandlers.append(WTF::move(completionHandler));
        if (m_pendingCompletionHandlers.size() > 1)
            return;

        requestContentRuleList([this](WKContentRuleList *list, Arguments... arguments) {
            for (auto& completionHandler : std::exchange(m_pendingCompletionHandlers, { }))
                completionHandler(list, arguments...);
        });
    }

private:
    virtual bool canRequestContentRuleList() const = 0;
    virtual void requestContentRuleList(PrepareCompletionHandler&&) = 0;

    Vector<PrepareCompletionHandler, 1> m_pendingCompletionHandlers;
};

class ResourceMonitorURLsController : public WebPrivacyContentRuleListController<bool> {
public:
    NODELETE static ResourceMonitorURLsController& singleton();

    void getSource(CompletionHandler<void(String&&)>&&);

    void setContentRuleListStore(API::ContentRuleListStore&);
    API::ContentRuleListStore* contentRuleListStore() const LIFETIME_BOUND { return m_contentRuleListStore; }

private:
    friend class NeverDestroyed<ResourceMonitorURLsController, MainRunLoopAccessTraits>;
    ResourceMonitorURLsController() = default;

    bool canRequestContentRuleList() const final;
    void requestContentRuleList(PrepareCompletionHandler&&) final;

    RefPtr<API::ContentRuleListStore> m_contentRuleListStore;
};

#define HAVE_RESOURCE_MONITOR_URLS_GET_SOURCE 1

class TrackingPreventionContentRuleListController : public ListDataControllerBase, public WebPrivacyContentRuleListController<> {
public:
    NODELETE static TrackingPreventionContentRuleListController& singleton();

private:
    friend class NeverDestroyed<TrackingPreventionContentRuleListController, MainRunLoopAccessTraits>;
    TrackingPreventionContentRuleListController() = default;

    bool hasCachedListData() const final { return false; }
    void updateList(CompletionHandler<void()>&& completionHandler) final { completionHandler(); }
    unsigned resourceTypeValue() const final;

    bool canRequestContentRuleList() const final;
    void requestContentRuleList(PrepareCompletionHandler&&) final;
};

} // namespace WebKit

#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
