/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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
#include "FindStringCallbackAggregator.h"

#include "APIFindClient.h"
#include "WebFindOptions.h"
#include "WebFrameProxy.h"
#include "WebPageMessages.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"

#include <wtf/Borrow.h>
#include <wtf/CheckedArithmetic.h>

namespace WebKit {

using namespace WebCore;

Ref<FindStringCallbackAggregator> FindStringCallbackAggregator::create(WebPageProxy& page, FindRequestIdentifier findRequestID, const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, CompletionHandler<void(bool)>&& completionHandler)
{
    return adoptRef(*new FindStringCallbackAggregator(page, findRequestID, string, options, maxMatchCount, WTF::move(completionHandler)));
}

void FindStringCallbackAggregator::foundString(std::optional<FrameIdentifier> frameID, uint32_t matchCount, int32_t matchIndex, bool didWrap)
{
    if (!frameID)
        return;

    m_matches.set(*frameID, FrameMatchResult { matchCount, matchIndex, didWrap });

    // Shadows kWKMoreThanMaximumMatchCount.
    static constexpr uint32_t moreThanMaximumMatchCount = -1;
    if (m_matchCount == moreThanMaximumMatchCount)
        return;

    auto total = CheckedUint32(m_matchCount) + matchCount;
    m_matchCount = matchCount == moreThanMaximumMatchCount || total.hasOverflowed() || total.value() > m_maxMatchCount ? moreThanMaximumMatchCount : total.value();
}

void FindStringCallbackAggregator::foundMatchCountsByFrame(Vector<std::pair<FrameIdentifier, uint32_t>>&& countsMoveIn)
{
    const auto counts = WTF::move(countsMoveIn);
    for (auto& [frameID, count] : counts)
        m_matchCountsByFrame.set(frameID, count);
}

RefPtr<WebFrameProxy> FindStringCallbackAggregator::incrementFrame(WebFrameProxy& frame)
{
    auto canWrap = m_options.contains(FindOptions::WrapAround) ? CanWrap::Yes : CanWrap::No;
    return m_options.contains(FindOptions::Backwards)
        ? frame.traversePrevious(canWrap).frame
        : frame.traverseNext(canWrap).frame;
}

bool FindStringCallbackAggregator::shouldTargetFrame(WebFrameProxy& frame, WebFrameProxy& focusedFrame, bool didWrap)
{
    if (!didWrap)
        return true;

    if (frame.process() != focusedFrame.process())
        return true;

    RefPtr nextFrameInProcess = incrementFrame(focusedFrame);
    while (nextFrameInProcess && nextFrameInProcess != &focusedFrame && nextFrameInProcess->process() == focusedFrame.process()) {
        if (nextFrameInProcess == &frame)
            return true;
        nextFrameInProcess = incrementFrame(*nextFrameInProcess);
    }
    return false;
}

uint32_t FindStringCallbackAggregator::globalIndexOffsetForFrame(const WebFrameProxy& targetFrame)
{
    uint32_t offset = 0;
    RefPtr mainFrame = m_page->mainFrame();
    for (RefPtr frame = mainFrame; frame && frame != &targetFrame; frame = frame->traverseNext(mainFrame)) {
        offset += m_matchCountsByFrame.get(frame->frameID());
    }
    return offset;
}

void FindStringCallbackAggregator::notifyFindClient(WebPageProxy& page, const String& string, uint32_t matchCount, uint32_t indexOffset, const std::optional<FrameMatchResult>& targetFrameResult)
{
    if (!targetFrameResult) {
        page.findClient().didFailToFindString(&page, string);
        return;
    }

    page.findClient().didFindString(&page, string, { }, matchCount, indexOffset + targetFrameResult->matchIndex, targetFrameResult->didWrap);
}

FindStringCallbackAggregator::~FindStringCallbackAggregator()
{
    RefPtr protectedPage = m_page.get();
    if (!protectedPage) {
        m_completionHandler(false);
        return;
    }

    RefPtr focusedFrame = protectedPage->focusedOrMainFrame();
    if (!focusedFrame) {
        m_completionHandler(false);
        return;
    }

    RefPtr frameContainingMatch = focusedFrame.get();
    do {
        if (auto match = m_matches.getOptional(frameContainingMatch->frameID())) {
            if (shouldTargetFrame(*frameContainingMatch, *focusedFrame, match->didWrap))
                break;
        }
        frameContainingMatch = incrementFrame(*frameContainingMatch);
    } while (frameContainingMatch && frameContainingMatch != focusedFrame);

    bool shouldReportMatchesCount = willFindAllMatches(m_options);
    auto matchCount = shouldReportMatchesCount ? m_matchCount : 1;
    Ref targetFrame = frameContainingMatch ? *frameContainingMatch : *focusedFrame;
    uint32_t indexOffset = globalIndexOffsetForFrame(targetFrame);
    std::optional targetFrameResult { m_matches.getOptional(targetFrame->frameID()) };

    if (!protectedPage->isCurrentFindRequest(m_findRequestID)) {
        notifyFindClient(*protectedPage, m_string, matchCount, indexOffset, targetFrameResult);
        m_completionHandler(targetFrameResult.has_value());
        return;
    }

    auto message = Messages::WebPage::SelectLastFoundRange(m_string, m_options, m_maxMatchCount);
    auto completionHandler = [protectedPage = Ref { *protectedPage }, findRequestID = m_findRequestID, string = m_string, matchCount, indexOffset, targetFrameResult, completionHandler = WTF::move(m_completionHandler)](std::optional<FrameIdentifier> frameID, Vector<IntRect>&& matchRects, int32_t matchIndex, bool didWrap) mutable {
        if (!frameID && !protectedPage->isCurrentFindRequest(findRequestID)) {
            notifyFindClient(protectedPage, string, matchCount, indexOffset, targetFrameResult);
            completionHandler(targetFrameResult.has_value());
            return;
        }

        if (!frameID)
            protectedPage->findClient().didFailToFindString(protectedPage.ptr(), string);
        else
            protectedPage->findClient().didFindString(protectedPage.ptr(), string, matchRects, matchCount, indexOffset + matchIndex, didWrap);
        completionHandler(frameID.has_value());
    };

    protect(targetFrame->process())->sendWithAsyncReply(WTF::move(message), WTF::move(completionHandler), protectedPage->webPageIDInProcess(protect(targetFrame->process())));
    if (frameContainingMatch && focusedFrame && focusedFrame->process() != frameContainingMatch->process())
        protectedPage->clearSelection(focusedFrame->frameID());
#if PLATFORM(IOS_FAMILY)
    protectedPage->forEachWebContentProcess([&](auto& process, auto pageID) {
        if (process != targetFrame->process())
            process.send(Messages::WebPage::HideFindIndicator(), pageID);
    });
#endif
    protectedPage->didSendFindSelection(m_findRequestID);
}

FindStringCallbackAggregator::FindStringCallbackAggregator(WebPageProxy& page, FindRequestIdentifier findRequestID, const String& string, OptionSet<FindOptions> options, unsigned maxMatchCount, CompletionHandler<void(bool)>&& completionHandler)
    : m_page(page)
    , m_findRequestID(findRequestID)
    , m_string(string)
    , m_options(options)
    , m_maxMatchCount(maxMatchCount)
    , m_completionHandler(WTF::move(completionHandler))
{
}

} // namespace WebKit
