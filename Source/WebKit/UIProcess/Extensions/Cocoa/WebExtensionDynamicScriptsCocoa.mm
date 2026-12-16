/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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
#import "WebExtensionDynamicScripts.h"

#if ENABLE(WK_WEB_EXTENSIONS)
#import "APIData.h"
#import "APIError.h"
#import "CocoaHelpers.h"
#import "WKContentWorld.h"
#import "WKFrameInfoPrivate.h"
#import "WKNSData.h"
#import "WKNSError.h"
#import "WKWebViewInternal.h"
#import "WKWebViewPrivate.h"
#import "WebExtension.h"
#import "WebExtensionContext.h"
#import "WebExtensionFrameIdentifier.h"
#import "WebExtensionScriptInjectionParameters.h"
#import "WebExtensionUtilities.h"
#import "WebPageProxy.h"
#import "WebUserContentControllerProxy.h"
#import "_WKFrameHandle.h"
#import "_WKFrameTreeNode.h"
#import <wtf/Borrow.h>
#import <wtf/CallbackAggregator.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/URL.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>

namespace WebKit {

namespace WebExtensionDynamicScripts {

static bool userStyleSheetMatchesContent(Ref<API::UserStyleSheet> userStyleSheet, SourcePair styleSheetContent, WebCore::UserContentInjectedFrames injectedFrames)
{
    return userStyleSheet->userStyleSheet().source() == styleSheetContent.first && userStyleSheet->userStyleSheet().injectedFrames() == injectedFrames;
}

static NSArray *getFrames(_WKFrameTreeNode *currentNode, const WebExtensionScriptInjectionParameters& parameters)
{
    NSMutableArray *matchingFrames = [[NSMutableArray alloc] init];
    Deque<RetainPtr<_WKFrameTreeNode>> framesToCheck { currentNode };

    auto& frameIDs = parameters.frameIdentifiers;
    auto& documentIDs = parameters.documentIdentifiers;

    while (!framesToCheck.isEmpty()) {
        auto *frame = framesToCheck.takeFirst().get();

        auto currentFrameID = toWebExtensionFrameIdentifier(frame.info);
        auto currentDocumentID = WTF::UUID::fromNSUUID(frame.info._documentIdentifier);

        if ((!frameIDs && !documentIDs) || (frameIDs && frameIDs->contains(currentFrameID)) || (documentIDs && documentIDs->contains(currentDocumentID)))
            [matchingFrames addObject:frame];

        for (_WKFrameTreeNode *child in frame.childFrames)
            framesToCheck.append(child);
    }

    return [matchingFrames copy];
}

class InjectionResultHolder : public RefCounted<InjectionResultHolder> {
    WTF_MAKE_NONCOPYABLE(InjectionResultHolder);
    WTF_MAKE_TZONE_ALLOCATED_INLINE(InjectionResultHolder);

public:
    template<typename... Args>
    NODELETE static Ref<InjectionResultHolder> create(Args&&... args)
    {
        return adoptRef(*new InjectionResultHolder(std::forward<Args>(args)...));
    }

    InjectionResultHolder() = default;

    InjectionResults results;
};

void executeScript(const SourcePairs& scriptPairs, WKWebView *webView, API::ContentWorld& executionWorld, WebExtensionTab& tab, const WebExtensionScriptInjectionParameters& parameters, WebExtensionContext& context, bool userGesture, CompletionHandler<void(InjectionResults&&)>&& completionHandler)
{
    auto injectionResults = InjectionResultHolder::create();
    auto aggregator = MainRunLoopCallbackAggregator::create([injectionResults, completionHandler = WTF::move(completionHandler)]() mutable {
        completionHandler(WTF::move(injectionResults->results));
    });

    [webView _frames:makeBlockPtr([webView = RetainPtr { webView }, tab = Ref { tab }, context = Ref { context }, scriptPairs, executionWorld = Ref { executionWorld }, injectionResults, aggregator, parameters, userGesture](_WKFrameTreeNode *mainFrame) mutable {
        if (!mainFrame.info.isMainFrame) {
            RELEASE_LOG_INFO(Extensions, "Not executing script because the mainFrame is nil");
            injectionResults->results.append(toInjectionResultParameters(nil, nil, @"Failed to execute script."));
            return;
        }

        auto *frames = getFrames(mainFrame, parameters);

        for (_WKFrameTreeNode *frame in frames) {
            auto *frameInfo = frame.info;
            auto *frameURL = frameInfo.request.URL;

            if (!context->hasPermission(frameURL, tab.ptr())) {
                injectionResults->results.append(toInjectionResultParameters(nil, frameInfo, @"Failed to execute script. Extension does not have access to this frame."));
                continue;
            }

            if (parameters.function) {
                RetainPtr javaScript = adoptNS([[NSString alloc] initWithFormat:@"return (%@)(...arguments)", parameters.function.value().createNSString().get()]);
                NSArray *arguments = parameters.arguments ? parseJSON(protect(parameters.arguments.value()), JSONOptions::FragmentsAllowed) : @[ ];

                [webView _callAsyncJavaScript:javaScript.get() arguments:@{ @"arguments": arguments } inFrame:frameInfo inContentWorld:checked_objc_cast<WKContentWorld>(executionWorld->wrapper()) withUserGesture:userGesture completionHandler:makeBlockPtr([injectionResults, aggregator, frameInfo](id resultOfExecution, NSError *error) mutable {
                    injectionResults->results.append(toInjectionResultParameters(resultOfExecution, frameInfo, error.localizedDescription));
                }).get()];

                continue;
            }

            for (auto& script : borrow(scriptPairs)) {
                [webView _evaluateJavaScript:script.first.createNSString().get() withSourceURL:script.second.createNSURL().get() inFrame:frameInfo inContentWorld:checked_objc_cast<WKContentWorld>(executionWorld->wrapper()) withUserGesture:userGesture completionHandler:makeBlockPtr([injectionResults, aggregator, frameInfo](id resultOfExecution, NSError *error) mutable {
                    injectionResults->results.append(toInjectionResultParameters(resultOfExecution, frameInfo, error.localizedDescription));
                }).get()];
            }
        }
    }).get()];
}

void injectStyleSheets(const SourcePairs& styleSheetPairs, WKWebView *webView, API::ContentWorld& executionWorld, WebCore::UserStyleLevel styleLevel, WebCore::UserContentInjectedFrames injectedFrames, WebExtensionTab& tab, WebExtensionContext& context)
{
    Ref page = *webView._page;

    // Scope the style sheet to the frames the extension has host access to, mirroring the per-frame
    // hasPermission(frameURL, tab) check on the executeScript() path.
    auto allowList = copyToVector(context.grantedHostMatchPatternStrings(&tab));
    auto blockList = copyToVector(context.deniedHostMatchPatternStrings());

    for (auto& styleSheet : borrow(styleSheetPairs)) {
        auto userStyleSheet = API::UserStyleSheet::create(WebCore::UserStyleSheet { styleSheet.first, styleSheet.second, Vector { allowList }, Vector { blockList }, injectedFrames, WebCore::UserContentMatchParentFrame::Never, styleLevel, std::nullopt }, executionWorld, page.ptr());

        Ref controller = page->userContentController();
        controller->addUserStyleSheet(userStyleSheet);

        context.dynamicallyInjectedUserStyleSheets().append(userStyleSheet);
    }
}

void removeStyleSheets(const SourcePairs& styleSheetPairs, WKWebView *webView,  WebCore::UserContentInjectedFrames injectedFrames, WebExtensionContext& context)
{
    UserStyleSheetVector styleSheetsToRemove;
    auto& dynamicallyInjectedUserStyleSheets = context.dynamicallyInjectedUserStyleSheets();

    for (auto& styleSheetContent : borrow(styleSheetPairs)) {
        for (Ref userStyleSheet : borrow(dynamicallyInjectedUserStyleSheets)) {
            if (userStyleSheetMatchesContent(userStyleSheet, styleSheetContent, injectedFrames)) {
                styleSheetsToRemove.append(userStyleSheet);
                Ref controller = webView._page.get()->userContentController();
                controller->removeUserStyleSheet(userStyleSheet);
            }
        }

        for (auto& stylesheet : borrow(styleSheetsToRemove))
            dynamicallyInjectedUserStyleSheets.removeFirst(stylesheet);

        styleSheetsToRemove.clear();
    }
}

WebExtensionScriptInjectionResultParameters toInjectionResultParameters(id resultOfExecution, WKFrameInfo *info, NSString *errorMessage)
{
    WebExtensionScriptInjectionResultParameters parameters;

    if (resultOfExecution)
        parameters.resultJSON = encodeJSONString(resultOfExecution, JSONOptions::FragmentsAllowed);

    if (info) {
        parameters.frameIdentifier = toWebExtensionFrameIdentifier(info);
        parameters.documentIdentifier = WTF::UUID::fromNSUUID(info._documentIdentifier);
    }

    if (errorMessage)
        parameters.error = errorMessage;

    return parameters;
}

} // namespace WebExtensionDynamicScripts

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
