/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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
#include "UserContentProvider.h"

#include "Chrome.h"
#include "ChromeClient.h"
#include "Document.h"
#include "DocumentLoader.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "LocalFrame.h"
#include "Page.h"
#include "UserScript.h"

#if ENABLE(CONTENT_EXTENSIONS)
#include "ContentExtensionCompiler.h"
#include "ContentExtensionsBackend.h"
#include "ContentRuleListResults.h"
#include "RemoteFrame.h"
#endif

namespace WebCore {

UserContentProvider::UserContentProvider() = default;

UserContentProvider::~UserContentProvider()
{
    ASSERT(m_pages.computeIsEmpty());
}

void UserContentProvider::addPage(Page& page)
{
    ASSERT(!m_pages.contains(page));

    m_pages.add(page);
}

void UserContentProvider::removePage(Page& page)
{
    ASSERT(m_pages.contains(page));

    m_pages.remove(page);
}

bool UserContentProvider::hasUserScripts(UserScriptInjectionTime injectionTime) const
{
    bool found = false;
    forEachUserScript([&](DOMWrapperWorld&, const UserScript& script) {
        if (script.injectionTime() == injectionTime)
            found = true;
    });
    return found;
}

void UserContentProvider::forEachUserScriptForDocument(const Document&, UserScriptInjectionTime injectionTime, NOESCAPE const Function<void(DOMWrapperWorld&, const UserScript&)>& functor) const
{
    forEachUserScript([&](DOMWrapperWorld& world, const UserScript& script) {
        if (script.injectionTime() == injectionTime)
            functor(world, script);
    });
}

void UserContentProvider::forEachUserStyleSheetForDocument(const Document&, NOESCAPE const Function<void(const UserStyleSheet&)>& functor) const
{
    forEachUserStyleSheet(functor);
}

void UserContentProvider::registerForUserMessageHandlerInvalidation(UserContentProviderInvalidationClient& invalidationClient)
{
    ASSERT(!m_userMessageHandlerInvalidationClients.contains(invalidationClient));

    m_userMessageHandlerInvalidationClients.add(invalidationClient);
}

void UserContentProvider::unregisterForUserMessageHandlerInvalidation(UserContentProviderInvalidationClient& invalidationClient)
{
    ASSERT(m_userMessageHandlerInvalidationClients.contains(invalidationClient));

    m_userMessageHandlerInvalidationClients.remove(invalidationClient);
}

void UserContentProvider::invalidateAllRegisteredUserMessageHandlerInvalidationClients()
{
    m_userMessageHandlerInvalidationClients.forEach([&](auto& client) {
        client.didInvalidate(*this);
    });
}

void UserContentProvider::invalidateInjectedStyleSheetCacheInAllFramesInAllPages()
{
    for (Ref page : m_pages)
        page->invalidateInjectedStyleSheetCacheInAllFrames();
}

#if ENABLE(CONTENT_EXTENSIONS)
static ContentExtensions::ContentExtensionsBackend::RuleListFilter ruleListFilter(const ContentExtensionEnablement* enablement)
{
    if (!enablement) {
        return [](const String&) {
            return ContentExtensions::ContentExtensionsBackend::ShouldSkipRuleList::No;
        };
    }

    const auto& exceptions = enablement->second;
    switch (enablement->first) {
    case ContentExtensionDefaultEnablement::Disabled:
        return [&exceptions](const String& identifier) {
            return exceptions.contains(identifier)
                ? ContentExtensions::ContentExtensionsBackend::ShouldSkipRuleList::No
                : ContentExtensions::ContentExtensionsBackend::ShouldSkipRuleList::Yes;
        };
    case ContentExtensionDefaultEnablement::Enabled:
        return [&exceptions](const String& identifier) {
            return exceptions.contains(identifier)
                ? ContentExtensions::ContentExtensionsBackend::ShouldSkipRuleList::Yes
                : ContentExtensions::ContentExtensionsBackend::ShouldSkipRuleList::No;
        };
    }
    ASSERT_NOT_REACHED();
    return { };
}

static void applyLinkDecorationFilteringIfNeeded(ContentRuleListResults& results, Page& page, const URL& url, const DocumentLoader& initiatingDocumentLoader)
{
    if (auto* frame = initiatingDocumentLoader.frame(); !frame || !frame->isMainFrame())
        return;

    if (auto adjustedURL = page.chrome().client().applyLinkDecorationFiltering(url, LinkDecorationFilteringTrigger::Navigation); adjustedURL != url)
        results.summary.redirectActions.append({ { ContentExtensions::RedirectAction::URLAction { adjustedURL.string() } }, adjustedURL });
}

static bool shouldUseInitiatingDocumentPolicy(const URL& mainFrameURL, const URL& initiatingURL)
{
    return !mainFrameURL.hasSpecialScheme() && initiatingURL.protocolIsInHTTPFamily();
}

ContentRuleListResults UserContentProvider::processContentRuleListsForLoad(Page& page, const URL& url, OptionSet<ContentExtensions::ResourceType> resourceType, DocumentLoader& initiatingDocumentLoader, const URL& redirectFrom) const
{
    RefPtr<DocumentLoader> policyDocumentLoader;
    RefPtr<RemoteFrame> policyRemoteFrame;

    if (RefPtr frame = initiatingDocumentLoader.frame()) {
        if (frame->isMainFrame())
            policyDocumentLoader = &initiatingDocumentLoader;
        else {
            Ref mainFrame = frame->mainFrame();
            if (RefPtr localMainFrame = dynamicDowncast<LocalFrame>(mainFrame)) {
                if (RefPtr mainDocumentLoader = localMainFrame->loader().documentLoader()) {
                    if (shouldUseInitiatingDocumentPolicy(mainDocumentLoader->request().url(), initiatingDocumentLoader.request().url()))
                        policyDocumentLoader = &initiatingDocumentLoader;
                    else
                        policyDocumentLoader = WTF::move(mainDocumentLoader);
                }
            } else if (page.mainFrameURL().isValid() && shouldUseInitiatingDocumentPolicy(page.mainFrameURL(), initiatingDocumentLoader.request().url()))
                policyDocumentLoader = &initiatingDocumentLoader;
            else
                policyRemoteFrame = downcast<RemoteFrame>(WTF::move(mainFrame));
        }
    }

    const ContentExtensionEnablement* enablement = nullptr;
    if (policyDocumentLoader)
        enablement = &policyDocumentLoader->contentExtensionEnablement();
    else if (policyRemoteFrame)
        enablement = &policyRemoteFrame->contentExtensionEnablement();

    auto results = userContentExtensionBackend().processContentRuleListsForLoad(page, url, resourceType, initiatingDocumentLoader, redirectFrom, ruleListFilter(enablement));

    if (resourceType.containsAny({ ContentExtensions::ResourceType::TopDocument, ContentExtensions::ResourceType::ChildDocument }))
        applyLinkDecorationFilteringIfNeeded(results, page, url, initiatingDocumentLoader);

    return results;
}
#endif // ENABLE(CONTENT_EXTENSIONS)

} // namespace WebCore
