/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
 * Copyright (C) 2025 Microsoft Corporation. All rights reserved.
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
#include "BidiBrowsingContextAgent.h"

#if ENABLE(WEBDRIVER_BIDI)

#include "AutomationProtocolObjects.h"
#include "FrameTreeNodeData.h"
#include "Logging.h"
#include "PageLoadState.h"
#include "WebAutomationSession.h"
#include "WebAutomationSessionMacros.h"
#include "WebDriverBidiProcessor.h"
#include "WebDriverBidiProtocolObjects.h"
#include "WebFrameProxy.h"
#include "WebPageProxy.h"
#include <JavaScriptCore/MathCommon.h>
#include <WebCore/MIMETypeRegistry.h>
#include <algorithm>
#include <limits>
#include <wtf/Borrow.h>
#include <wtf/JSONValues.h>
#include <wtf/Ref.h>
#include <wtf/URL.h>
#include <wtf/Vector.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/text/WTFString.h>

namespace WebKit {

using namespace Inspector;
using BrowsingContext = Inspector::Protocol::BidiBrowsingContext::BrowsingContext;
using ReadinessState = Inspector::Protocol::BidiBrowsingContext::ReadinessState;
using PageLoadStrategy = Inspector::Protocol::Automation::PageLoadStrategy;
using UserPromptType = Inspector::Protocol::BidiBrowsingContext::UserPromptType;
using UserPromptHandlerType = Inspector::Protocol::BidiSession::UserPromptHandlerType;

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiBrowsingContextAgent);

// Reads a serializationOptions depth, which is a js-uint or null. Validation happens in WebDriverBidiProcessor::validateSerializationOptions().
static CommandResult<void> readSerializationDepth(const JSON::Object& serializationOptions, ASCIILiteral key, std::optional<double>& depth)
{
    auto value = serializationOptions.getValue(key);
    if (!value)
        return { };
    if (value->isNull()) {
        depth = std::nullopt;
        return { };
    }

    auto number = value->asDouble();
    if (!number || !std::isfinite(*number))
        return makeUnexpected(makeString("serializationOptions."_s, key, " must be a non-negative integer or null"_s));
    depth = *number;
    return { };
}

static CommandResult<Ref<JSON::ArrayOf<Inspector::Protocol::BidiScript::RemoteValue>>> parseLocateNodesResult(const String& resultString)
{
    using RemoteValue = Inspector::Protocol::BidiScript::RemoteValue;
    using RemoteValueType = Inspector::Protocol::BidiScript::RemoteValueType;

    auto parsedValue = JSON::Value::parseJSON(resultString);
    auto resultObject = parsedValue ? parsedValue->asObject() : nullptr;
    if (!resultObject)
        return makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME_AND_DETAILS(InternalError, "Malformed browsingContext.locateNodes result"_s));

    if (auto errorName = resultObject->getString("error"_s); !errorName.isNull()) {
        // The web process names these errors after ErrorMessage values. Page script can interfere with the injected
        // script, so only the errors locateNodes can report are passed on, and anything else is an unknown error.
        using ErrorMessage = Inspector::Protocol::Automation::ErrorMessage;
        auto errorMessage = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<ErrorMessage>(errorName);
        bool isLocateNodesError = errorMessage && (*errorMessage == ErrorMessage::InvalidParameter || *errorMessage == ErrorMessage::InvalidSelector || *errorMessage == ErrorMessage::NodeNotFound);
        auto details = resultObject->getString("message"_s);
        if (!isLocateNodesError)
            return makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME_AND_DETAILS(InternalError, details));
        return makeUnexpected(makeString(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(*errorMessage), errorNameAndDetailsSeparator, details));
    }

    auto serializedNodes = resultObject->getArray("nodes"_s);
    if (!serializedNodes)
        return makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME_AND_DETAILS(InternalError, "Malformed browsingContext.locateNodes result"_s));

    auto nodes = JSON::ArrayOf<RemoteValue>::create();
    for (unsigned i = 0; i < serializedNodes->length(); ++i) {
        RefPtr serializedNodeValue = serializedNodes->get(i);
        auto serializedNode = serializedNodeValue ? serializedNodeValue->asObject() : nullptr;
        if (!serializedNode || serializedNode->getString("type"_s) != "node"_s)
            return makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME_AND_DETAILS(InternalError, "Malformed browsingContext.locateNodes result"_s));

        auto node = RemoteValue::create()
            .setType(RemoteValueType::Node)
            .release();
        if (auto sharedId = serializedNode->getString("sharedId"_s); !sharedId.isNull())
            node->setSharedId(sharedId);
        if (auto value = serializedNode->getValue("value"_s))
            node->setValue(value.releaseNonNull());
        nodes->addItem(WTF::move(node));
    }

    return nodes;
}

Ref<BidiBrowsingContextAgent> BidiBrowsingContextAgent::create(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
{
    return adoptRef(*new BidiBrowsingContextAgent(session, backendDispatcher));
}

BidiBrowsingContextAgent::BidiBrowsingContextAgent(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
    : m_session(session)
    , m_browsingContextDomainDispatcher(BidiBrowsingContextBackendDispatcher::create(backendDispatcher, this))
{
}

BidiBrowsingContextAgent::~BidiBrowsingContextAgent() = default;

void BidiBrowsingContextAgent::activate(const BrowsingContext& browsingContext, CommandCallback<void>&& callback)
{
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    RefPtr webPageProxy = session->webPageProxyForHandle(browsingContext);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!webPageProxy, WindowNotFound);

    // FIXME: detect non-top level browsing contexts, returning `invalid argument`.
    session->switchToBrowsingContext(browsingContext, emptyString(), [callback = WTF::move(callback)](CommandResult<void>&& result) {
        if (!result) {
            callback(makeUnexpected(result.error()));
            return;
        }

        callback({ });
    });
}

void BidiBrowsingContextAgent::captureScreenshot(const BrowsingContext& browsingContext, const String& optionalOrigin, RefPtr<JSON::Object>&& optionalFormatMoveIn, RefPtr<JSON::Object>&& optionalClipMoveIn, RefPtr<JSON::Object>&& optionalImageSizeMoveIn, CommandCallback<String>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-captureScreenshot
    const RefPtr optionalFormat = WTF::move(optionalFormatMoveIn);
    const RefPtr optionalClip = WTF::move(optionalClipMoveIn);
    const RefPtr optionalImageSize = WTF::move(optionalImageSizeMoveIn);
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // The "get a navigable" algorithm uses `no such frame` for both top-level and child contexts.
    // https://w3c.github.io/webdriver-bidi/#get-a-navigable
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(browsingContext.isEmpty(), FrameNotFound);

    auto handles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto [pageHandle, frameHandle] = handles.value();

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!optionalOrigin.isNull() && optionalOrigin != "viewport"_s && optionalOrigin != "document"_s, InvalidParameter);
    bool documentOrigin = optionalOrigin == "document"_s;

    // https://w3c.github.io/webdriver-bidi/#encode-a-canvas-as-base64
    String formatType = "image/png"_s;
    std::optional<double> formatQuality;
    if (optionalFormat) {
        // https://w3c.github.io/webdriver-bidi/#cddl-type-browsingcontextimageformat
        RefPtr formatTypeValue = optionalFormat->getValue("type"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!formatTypeValue, MissingParameter);
        formatType = formatTypeValue->asString();
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(formatType.isNull(), InvalidParameter);

        if (RefPtr quality = optionalFormat->getValue("quality"_s)) {
            formatQuality = quality->asDouble();
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!formatQuality, InvalidParameter);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(*formatQuality < 0 || *formatQuality > 1, InvalidParameter);
        }
    }

    // Like a canvas, a type that cannot be encoded falls back to image/png, and only lossy types read the quality.
    auto mimeType = WebCore::MIMETypeRegistry::imageMIMETypeForEncoding(formatType);

    std::optional<double> maxWidth;
    std::optional<double> maxHeight;
    if (optionalImageSize) {
        // https://w3c.github.io/webdriver-bidi/#cddl-type-browsingcontextimagesize
        for (auto [key, maxDimension] : { std::pair { "maxWidth"_s, &maxWidth }, std::pair { "maxHeight"_s, &maxHeight } }) {
            if (RefPtr value = optionalImageSize->getValue(key)) {
                // maxWidth and maxHeight are js-uint (0..2^53-1) constrained to be at least 1.
                // asInteger() truncates a JSON double, so validate integrality and both bounds
                // against the raw double, matching the js-uint handling in getTree above.
                auto doubleValue = value->asDouble();
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!doubleValue, InvalidParameter);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(std::floor(*doubleValue) != *doubleValue, InvalidParameter);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(*doubleValue < 1 || *doubleValue > JSC::maxSafeInteger(), InvalidParameter);
                *maxDimension = *doubleValue;
            }
        }
    }

    std::optional<WebCore::FloatRect> clip;
    if (optionalClip) {
        // https://w3c.github.io/webdriver-bidi/#cddl-type-browsingcontextcliprectangle
        RefPtr clipTypeValue = optionalClip->getValue("type"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!clipTypeValue, MissingParameter);

        auto clipType = clipTypeValue->asString();
        if (clipType == "element"_s) {
            RefPtr elementValue = optionalClip->getValue("element"_s);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!elementValue, MissingParameter);

            RefPtr element = elementValue->asObject();
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!element, InvalidParameter);

            RefPtr sharedIdValue = element->getValue("sharedId"_s);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!sharedIdValue, MissingParameter);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(sharedIdValue->asString().isNull(), InvalidParameter);

            // `handle` is an optional script.Handle (a string) on a script.SharedReference; reject
            // a malformed one as `invalid argument` before the deferred node-resolution result.
            // https://w3c.github.io/webdriver-bidi/#cddl-type-scriptsharedreference
            if (RefPtr handleValue = element->getValue("handle"_s))
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(handleValue->asString().isNull(), InvalidParameter);

            // FIXME: resolve shared references once the BiDi script module supports node serialization.
            // Until then, no shared reference can name a known node. <https://webkit.org/b/323423>
            ASYNC_FAIL_WITH_PREDEFINED_ERROR(NodeNotFound);
        } else if (clipType == "box"_s) {
            for (auto key : { "x"_s, "y"_s, "width"_s, "height"_s }) {
                RefPtr value = optionalClip->getValue(key);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!value, MissingParameter);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!value->asDouble(), InvalidParameter);
            }

            // A zero-area clip rectangle cannot intersect the origin rectangle. Negative
            // width or height is valid input: the spec's "normalize rect" step flips it to a
            // positive extent, so only an exactly-zero dimension is rejected here.
            // https://w3c.github.io/webdriver-bidi/#normalize-rect
            auto width = *optionalClip->getDouble("width"_s);
            auto height = *optionalClip->getDouble("height"_s);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!width || !height, ScreenshotError);

            // Normalize here, in double, and clamp the edges rather than the sizes. A huge clip then still covers what
            // it should, and the WebContent process gets finite values that stay finite when it applies the zoom.
            // LayoutUnit limits documents and viewports to about 3.3e7 pixels, so the clamp never cuts into them.
            auto clampedEdge = [](double edge) {
                constexpr float maxEdge = 1e9;
                return clampTo<float>(edge, -maxEdge, maxEdge);
            };
            auto x = *optionalClip->getDouble("x"_s);
            auto y = *optionalClip->getDouble("y"_s);
            auto left = clampedEdge(std::min(x, x + width));
            auto right = clampedEdge(std::max(x, x + width));
            auto top = clampedEdge(std::min(y, y + height));
            auto bottom = clampedEdge(std::max(y, y + height));
            clip = WebCore::FloatRect(left, top, right - left, bottom - top);
        } else
            ASYNC_FAIL_WITH_PREDEFINED_ERROR(InvalidParameter);
    }

    session->captureBidiScreenshot(pageHandle, frameHandle, documentOrigin, WTF::move(clip), WTF::move(maxWidth), WTF::move(maxHeight), mimeType, WTF::move(formatQuality), WTF::move(callback));
}

void BidiBrowsingContextAgent::close(const BrowsingContext& browsingContext, std::optional<bool>&& optionalPromptUnload, CommandCallback<void>&& callback)
{
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // FIXME: implement `promptUnload` option.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(browsingContext.isEmpty(), FrameNotFound);

    auto handles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto [pageHandle, frameHandle] = handles.value();

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!frameHandle.isEmpty(), InvalidParameter);

    RefPtr webPageProxy = session->webPageProxyForHandle(pageHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!webPageProxy, FrameNotFound);

    session->closeBrowsingContext(pageHandle, WTF::move(callback));
}

static constexpr Inspector::Protocol::Automation::BrowsingContextPresentation defaultBrowsingContextPresentation = Inspector::Protocol::Automation::BrowsingContextPresentation::Tab;

NODELETE static Inspector::Protocol::Automation::BrowsingContextPresentation browsingContextPresentationFromCreateType(Inspector::Protocol::BidiBrowsingContext::CreateType createType)
{
    switch (createType) {
    case Inspector::Protocol::BidiBrowsingContext::CreateType::Tab:
        return Inspector::Protocol::Automation::BrowsingContextPresentation::Tab;
    case Inspector::Protocol::BidiBrowsingContext::CreateType::Window:
        return Inspector::Protocol::Automation::BrowsingContextPresentation::Window;
    }

    ASSERT_NOT_REACHED();
    return defaultBrowsingContextPresentation;
}

void BidiBrowsingContextAgent::create(Inspector::Protocol::BidiBrowsingContext::CreateType createType, const BrowsingContext& optionalReferenceContext, std::optional<bool>&& optionalBackground, const String& optionalUserContext, CommandCallbackOf<BrowsingContext, String>&& callback)
{
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    if (!optionalUserContext.isNull()) {
        bool isValid = session->isValidUserContext(optionalUserContext);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!isValid, NoSuchUserContext);
    }

    // FIXME: implement `referenceContext` option.
    // FIXME: implement `userContext` option (use validated context to create in specific user context). <https://webkit.org/b/327241>
    // FIXME: implement `background` for windows, which embedders always bring to the front <https://webkit.org/b/328000>.

    bool background = optionalBackground.value_or(false);
    session->createBrowsingContext(browsingContextPresentationFromCreateType(createType), [weakThis = WeakPtr { *this }, background, callback = WTF::move(callback)](CommandResultOf<BrowsingContext, Inspector::Protocol::Automation::BrowsingContextPresentation>&& result) mutable {
        if (!result) {
            callback(makeUnexpected(result.error()));
            return;
        }

        auto [resultContext, resultPresentation] = WTF::move(result.value());
        RefPtr protectedThis = weakThis;

        String userContext = "default"_s;
        if (RefPtr session = protectedThis ? protectedThis->m_session.get() : nullptr) {
            if (RefPtr page = session->webPageProxyForHandle(resultContext))
                userContext = session->bidiUserContextForPage(*page);
        }

        if (background || !protectedThis) {
            callback({ { WTF::move(resultContext), WTF::move(userContext) } });
            return;
        }

        // Embedders open new tabs unselected, as WebDriver classic's New Window expects. The context exists even if
        // activating it fails, so return it either way.
        protectedThis->activate(resultContext, [context = resultContext, userContext = WTF::move(userContext), callback = WTF::move(callback)](CommandResult<void>&&) mutable {
            callback({ { WTF::move(context), WTF::move(userContext) } });
        });
    });
}

Inspector::Protocol::BidiBrowsingContext::BrowsingContext BidiBrowsingContextAgent::getBrowsingContextID(const WebCore::FrameIdentifier& frameID) const
{
    RefPtr session = m_session.get();
    if (!session)
        return { };

    if (RefPtr frame = WebFrameProxy::webFrame(frameID); frame && frame->isMainFrame()) {
        if (RefPtr page = frame->page())
            return session->handleForWebPageProxy(*page);
        return WTF::emptyString();
    }
    return session->handleForWebFrameID(frameID);
}

Ref<Inspector::Protocol::BidiBrowsingContext::Info> BidiBrowsingContextAgent::getNavigableInfo(const WebKit::FrameTreeNodeData& tree, const String& clientWindow, const String& userContext, std::optional<uint64_t> maxDepth, IncludeParentID includeParentID)
{
    // https://w3c.github.io/webdriver-bidi/#get-the-navigable-info

    RefPtr frame = WebFrameProxy::webFrame(tree.info.frameID);
    auto info = Inspector::Protocol::BidiBrowsingContext::Info::create()
        .setContext(getBrowsingContextID(tree.info.frameID))
        .setUrl(frame ? frame->url().string() : aboutBlankURL().string())
        .setClientWindow(clientWindow)
        .setUserContext(userContext)
        .setChildrenIsNull()
        .setOriginalOpenerIsNull()
        .release();

    // FIXME: Support originalOpener attribute.
    // https://w3c.github.io/webdriver-bidi/#original-opener

    if (includeParentID == IncludeParentID::Yes) {
        if (RefPtr parent = frame ? frame->parentFrame() : nullptr)
            info->setParent(getBrowsingContextID(parent->frameID()));
        else
            info->setParentIsNull();
    }

    if (maxDepth && !*maxDepth) {
        info->setChildrenIsNull();
        return info;
    }

    auto childrenInfo = JSON::ArrayOf<Inspector::Protocol::BidiBrowsingContext::Info>::create();
    auto newDepth = maxDepth ? std::optional<uint64_t>(*maxDepth - 1) : std::nullopt;
    for (auto& child : borrow(tree.children))
        childrenInfo->addItem(getNavigableInfo(child, clientWindow, userContext, newDepth, IncludeParentID::No));

    info->setChildren(WTF::move(childrenInfo));
    return info;
}

static const FrameTreeNodeData* findFrameTreeNode(const FrameTreeNodeData& tree, WebCore::FrameIdentifier frameID)
{
    if (tree.info.frameID == frameID)
        return &tree;
    for (const auto& child : tree.children) {
        if (const auto* node = findFrameTreeNode(child, frameID))
            return node;
    }
    return nullptr;
}

// Recursively traverses the frame tree of the given pages, one page at a time.
// We need such recursion because we need to wait for the frame tree of the current page to be fully processed before moving on to the next page.
void BidiBrowsingContextAgent::getNextTree(Vector<Ref<WebPageProxy>>&& pagesToProcess, Ref<JSON::ArrayOf<Inspector::Protocol::BidiBrowsingContext::Info>> resultsObject, std::optional<uint64_t> maxDepth, CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::BidiBrowsingContext::Info>>>&& callback)
{
    if (pagesToProcess.isEmpty()) {
        callback(WTF::move(resultsObject));
        return;
    }

    Ref webPageProxy = pagesToProcess.takeLast();
    // Every navigable of a page is in the client window of the page's top-level browsing context, whichever
    // process hosts it.
    RefPtr session = m_session;
    String clientWindow = session ? session->clientWindowHandleForPage(webPageProxy) : String();
    String userContext = session ? session->bidiUserContextForPage(webPageProxy) : "default"_s;
    webPageProxy->getAllFrames([weakThis = WeakPtr { *this }, pagesToProcess = WTF::move(pagesToProcess), resultsObject = WTF::move(resultsObject), callback = WTF::move(callback), maxDepth, protectedPage = Ref { webPageProxy }, clientWindow = WTF::move(clientWindow), userContext = WTF::move(userContext)](std::optional<WebKit::FrameTreeNodeData>&& tree) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        if (tree)
            resultsObject->addItem(protectedThis->getNavigableInfo(*tree, clientWindow, userContext, maxDepth, IncludeParentID::Yes));
        protectedThis->getNextTree(WTF::move(pagesToProcess), WTF::move(resultsObject), maxDepth, WTF::move(callback));
    });
}

void BidiBrowsingContextAgent::getTree(const BrowsingContext& optionalRoot, std::optional<double>&& optionalMaxDepth, CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::BidiBrowsingContext::Info>>>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-getTree
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    std::optional<uint64_t> maxDepth;
    if (optionalMaxDepth) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(*optionalMaxDepth < 0, InvalidParameter);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(std::floor(*optionalMaxDepth) != *optionalMaxDepth, InvalidParameter);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(*optionalMaxDepth > JSC::maxSafeInteger(), InvalidParameter);
        maxDepth = std::optional<uint64_t>(static_cast<uint64_t>(*optionalMaxDepth));
    }

    // A child frame as the root: the tree is that frame's subtree within its page.
    if (!optionalRoot.isEmpty() && !session->webPageProxyForHandle(optionalRoot)) {
        auto handles = session->extractBrowsingContextHandles(optionalRoot);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!handles, FrameNotFound);
        auto [pageHandle, frameHandle] = handles.value();

        RefPtr page = session->webPageProxyForHandle(pageHandle);
        bool frameNotFound = false;
        auto frameID = session->webFrameIDForHandle(frameHandle, frameNotFound);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page || frameNotFound || !frameID, FrameNotFound);

        // Every navigable of a page is in the client window of the page's top-level browsing context, whichever
        // process hosts it.
        page->getAllFrames([weakThis = WeakPtr { *this }, frameID = *frameID, clientWindow = session->clientWindowHandleForPage(*page), userContext = session->bidiUserContextForPage(*page), maxDepth, callback = WTF::move(callback)](std::optional<FrameTreeNodeData>&& tree) mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return;
            const auto* node = tree ? findFrameTreeNode(*tree, frameID) : nullptr;
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!node, FrameNotFound);

            auto resultsObject = JSON::ArrayOf<Inspector::Protocol::BidiBrowsingContext::Info>::create();
            resultsObject->addItem(protectedThis->getNavigableInfo(*node, clientWindow, userContext, maxDepth, IncludeParentID::Yes));
            callback(WTF::move(resultsObject));
        });
        return;
    }

    auto pagesToProcess = session->pagesControlledByAutomation();
    if (optionalRoot.isEmpty()) {
        // List them in the order of HTML's top-level traversable set, which is creation order. The process walk
        // isn't: a page moves to a newer process when it navigates cross-site, and a process lists its pages in
        // hash order. Page identifiers are generated in creation order and stay with the page.
        std::ranges::sort(pagesToProcess, { }, [](auto& page) {
            return page->identifier();
        });
    } else {
        pagesToProcess.removeAllMatching([&](auto& page) {
            return session->handleForWebPageProxy(page) != optionalRoot;
        });
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(pagesToProcess.isEmpty(), FrameNotFound);
    }

    if (pagesToProcess.isEmpty()) {
        callback({ { JSON::ArrayOf<Inspector::Protocol::BidiBrowsingContext::Info>::create() } });
        return;
    }

    pagesToProcess.reverse();

    auto resultsObject = JSON::ArrayOf<Inspector::Protocol::BidiBrowsingContext::Info>::create();
    getNextTree(WTF::move(pagesToProcess), WTF::move(resultsObject), WTF::move(maxDepth), [callback = WTF::move(callback)](auto&& result) {
        callback(WTF::move(result));
    });
}

void BidiBrowsingContextAgent::handleUserPrompt(const BrowsingContext& browsingContext, std::optional<bool>&& optionalShouldAccept, const String& optionalUserText, CommandCallback<void>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-handleUserPrompt
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(browsingContext.isEmpty(), FrameNotFound);

    // User prompts belong to the top-level traversable, so a child context handles its page's prompt.
    auto handles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto& pageHandle = handles.value().first;

    if (!optionalShouldAccept.value_or(true)) {
        callback(session->dismissCurrentJavaScriptDialog(pageHandle));
        return;
    }

    // A prompt is answered with userText, or the empty string when it is omitted, not with the dialog's default
    // text. userText only applies to prompt dialogs, so ignore the error that other dialog types report.
    // Accepting still fails with no such alert when no dialog is showing.
    std::ignore = session->setUserInputForCurrentJavaScriptPrompt(pageHandle, optionalUserText.isNull() ? emptyString() : optionalUserText);

    callback(session->acceptCurrentJavaScriptDialog(pageHandle));
}

void BidiBrowsingContextAgent::locateNodes(const BrowsingContext& browsingContext, Ref<JSON::Object>&& locatorMoveIn, std::optional<double>&& optionalMaxNodeCount, RefPtr<JSON::Object>&& optionalSerializationOptionsMoveIn, RefPtr<JSON::Array>&& optionalStartNodes, CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::BidiScript::RemoteValue>>>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-locateNodes
    const Ref locator = WTF::move(locatorMoveIn);
    const RefPtr optionalSerializationOptions = WTF::move(optionalSerializationOptionsMoveIn);
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    String locatorType;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!locator->getString("type"_s, locatorType), InvalidParameter);

    RefPtr<JSON::Value> locatorValue;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!locator->getValue("value"_s, locatorValue), InvalidParameter);

    std::optional<uint64_t> maxNodeCount;
    if (optionalMaxNodeCount) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(*optionalMaxNodeCount <= 0, InvalidParameter);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(std::floor(*optionalMaxNodeCount) != *optionalMaxNodeCount, InvalidParameter);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(*optionalMaxNodeCount > JSC::maxSafeInteger(), InvalidParameter);
        maxNodeCount = static_cast<uint64_t>(*optionalMaxNodeCount);
    }

    // SerializationOptions defaults: DOM depth 0, object depth unlimited, and no shadow tree children.
    std::optional<double> maxObjectDepth;
    std::optional<double> maxDomDepth { 0 };
    String includeShadowTree = "none"_s;
    if (optionalSerializationOptions) {
        auto& serializationOptions = *optionalSerializationOptions;
        auto result = WebDriverBidiProcessor::validateSerializationOptions(serializationOptions);
        if (!result)
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, result.error());

        if (auto depthResult = readSerializationDepth(serializationOptions, "maxDomDepth"_s, maxDomDepth); !depthResult)
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, depthResult.error());
        if (auto depthResult = readSerializationDepth(serializationOptions, "maxObjectDepth"_s, maxObjectDepth); !depthResult)
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, depthResult.error());

        if (auto includeShadowTreeValue = serializationOptions.getValue("includeShadowTree"_s)) {
            String includeShadowTreeString;
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!includeShadowTreeValue->asString(includeShadowTreeString), InvalidParameter);
            auto parsedIncludeShadowTree = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<Inspector::Protocol::BidiScript::SerializationOptions::IncludeShadowTree>(includeShadowTreeString);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!parsedIncludeShadowTree, InvalidParameter);
            includeShadowTree = includeShadowTreeString;
        }
    }

    // https://w3c.github.io/webdriver-bidi/#type-script-SharedReference
    std::optional<Vector<String>> startNodeIdentifiers;
    if (optionalStartNodes) {
        if (!optionalStartNodes->length())
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "startNodes must not be empty"_s);

        Vector<String> identifiers;
        for (unsigned i = 0; i < optionalStartNodes->length(); ++i) {
            RefPtr startNodeValue = optionalStartNodes->get(i);
            auto startNode = startNodeValue ? startNodeValue->asObject() : nullptr;
            String sharedId = startNode ? startNode->getString("sharedId"_s) : String();
            if (sharedId.isNull())
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "Each item of startNodes must be a shared reference to a node"_s);
            identifiers.append(WTF::move(sharedId));
        }
        startNodeIdentifiers = WTF::move(identifiers);
    }

    if (locatorType.isEmpty())
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "Locator type cannot be empty"_s);

    String childContextForContextLocator;

    if (locatorType == "css"_s || locatorType == "xpath"_s || locatorType == "innerText"_s) {
        String selector;
        if (!locatorValue->asString(selector))
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, makeString(locatorType, " locator value must be a string"_s));
        if (selector.isEmpty())
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidSelector, makeString(locatorType, " locator value must not be empty"_s));
    } else if (locatorType == "accessibility"_s) {
        // https://w3c.github.io/webdriver-bidi/#type-browsingContext-Locator
        auto selector = locatorValue->asObject();
        if (!selector)
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "accessibility locator value must be an object"_s);

        bool hasAccessibilityAttribute = false;
        for (auto key : { "role"_s, "name"_s }) {
            auto attributeValue = selector->getValue(key);
            if (!attributeValue)
                continue;
            if (attributeValue->type() != JSON::Value::Type::String)
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, makeString("accessibility locator "_s, key, " must be a string"_s));
            hasAccessibilityAttribute = true;
        }
        if (!hasAccessibilityAttribute)
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidSelector, "accessibility locator must have a role or a name"_s);
    } else if (locatorType == "context"_s) {
        auto selector = locatorValue->asObject();
        if (!selector)
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "context locator value must be an object"_s);

        auto childContextValue = selector->getValue("context"_s);
        if (!childContextValue || !childContextValue->asString(childContextForContextLocator))
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "context locator context must be a string"_s);
    } else {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, makeString("Invalid locator type: '"_s, locatorType, "'"_s));
    }

    if (locatorType == "innerText"_s) {
        if (auto ignoreCase = locator->getValue("ignoreCase"_s); ignoreCase && ignoreCase->type() != JSON::Value::Type::Boolean)
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "innerText locator ignoreCase must be a boolean"_s);

        if (auto matchType = locator->getValue("matchType"_s)) {
            String matchTypeString;
            if (!matchType->asString(matchTypeString) || (matchTypeString != "full"_s && matchTypeString != "partial"_s))
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "innerText locator matchType must be \"full\" or \"partial\""_s);
        }

        if (auto maxDepth = locator->getValue("maxDepth"_s)) {
            auto maxDepthNumber = maxDepth->asDouble();
            if (!maxDepthNumber || *maxDepthNumber < 0 || std::floor(*maxDepthNumber) != *maxDepthNumber || *maxDepthNumber > JSC::maxSafeInteger())
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "innerText locator maxDepth must be a non-negative integer"_s);
        }
    }

    auto pageAndFrameHandles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(pageAndFrameHandles);
    auto& [topLevelContextHandle, frameHandle] = pageAndFrameHandles.value();

    // The context locator finds the container element of a child navigable. The web process that has the
    // browsing context's document also has the element, so resolve the child to its frame here. With
    // startNodes the command fails once the web process has checked them, so the child isn't looked at.
    std::optional<WebCore::FrameIdentifier> containerFrameID;
    if (locatorType == "context"_s && !startNodeIdentifiers) {
        // https://w3c.github.io/webdriver-bidi/#get-a-navigable: no navigable has an empty id, so it is "no such frame".
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(childContextForContextLocator.isEmpty(), FrameNotFound);

        auto childHandles = session->extractBrowsingContextHandles(childContextForContextLocator);
        ASYNC_FAIL_IF_UNEXPECTED_RESULT(childHandles);

        // A top-level context has no frame handle and no parent.
        bool childFrameNotFound = false;
        auto childFrameID = session->webFrameIDForHandle(childHandles.value().second, childFrameNotFound);
        ASSERT(!childFrameNotFound);
        RefPtr childFrame = childFrameID ? WebFrameProxy::webFrame(*childFrameID) : nullptr;
        RefPtr parentFrame = childFrame ? childFrame->parentFrame() : nullptr;

        // Compare frames rather than handles, since asking for a frame's handle creates one.
        bool isChildOfBrowsingContext = false;
        if (parentFrame && frameHandle.isEmpty()) {
            RefPtr page = session->webPageProxyForHandle(topLevelContextHandle);
            isChildOfBrowsingContext = page && parentFrame->isMainFrame() && parentFrame->page() == page.get();
        } else if (parentFrame) {
            bool frameNotFound = false;
            auto frameID = session->webFrameIDForHandle(frameHandle, frameNotFound);
            isChildOfBrowsingContext = frameID && parentFrame->frameID() == *frameID;
        }
        if (!isChildOfBrowsingContext)
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "context locator context must be a child of the browsing context"_s);

        containerFrameID = childFrameID;
    }

    session->locateNodesForBidi(topLevelContextHandle, frameHandle, locator->toJSONString(), WTF::move(startNodeIdentifiers), maxNodeCount, maxObjectDepth, maxDomDepth, includeShadowTree, containerFrameID, [callback = WTF::move(callback)](Inspector::CommandResult<String>&& result) mutable {
        if (!result) {
            callback(makeUnexpected(result.error()));
            return;
        }

        callback(parseLocateNodesResult(result.value()));
    });
}


// https://www.w3.org/TR/webdriver/#dfn-session-page-load-timeout
static constexpr Seconds defaultPageLoadTimeout = 300_s;
// https://w3c.github.io/webdriver-bidi/#command-browsingContext-navigate: `wait` defaults to "none".
static constexpr ReadinessState defaultReadinessState = ReadinessState::None;

NODELETE static PageLoadStrategy pageLoadStrategyFromReadinessState(ReadinessState state)
{
    switch (state) {
    case ReadinessState::None:
        return PageLoadStrategy::None;
    case ReadinessState::Interactive:
        return PageLoadStrategy::Eager;
    case ReadinessState::Complete:
        return PageLoadStrategy::Normal;
    }

    ASSERT_NOT_REACHED();
    return PageLoadStrategy::Normal;
}

void BidiBrowsingContextAgent::navigate(const BrowsingContext& browsingContext, const String& url, const String& optionalWait, CommandCallbackOf<String, Inspector::Protocol::BidiBrowsingContext::NavigationID>&& callback)
{
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // https://w3c.github.io/webdriver-bidi/#get-a-navigable: no navigable has an empty id, so it is "no such frame".
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(browsingContext.isEmpty(), FrameNotFound);

    auto handles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto [pageHandle, frameHandle] = handles.value();

    RefPtr webPageProxy = session->webPageProxyForHandle(pageHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!webPageProxy, FrameNotFound);

    // The URL is parsed against the navigable's active document.
    URL baseURL { webPageProxy->currentURL().impl() };
    if (!frameHandle.isEmpty()) {
        bool frameNotFound = false;
        auto frameID = session->webFrameIDForHandle(frameHandle, frameNotFound);
        RefPtr frame = frameID && !frameNotFound ? WebFrameProxy::webFrame(*frameID) : nullptr;
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!frame, FrameNotFound);
        baseURL = frame->url();
    }
    URL urlRecord { baseURL, url.impl() };
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!urlRecord.isValid(), InvalidParameter);

    // `wait` is modeled as an optional string so we can reject invalid provided values (e.g. "" per WPT).
    std::optional<ReadinessState> waitCondition;
    if (!optionalWait.isNull()) {
        waitCondition = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<ReadinessState>(optionalWait);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!waitCondition, InvalidParameter);
    }

    auto readinessState = waitCondition.value_or(defaultReadinessState);
    auto pageLoadStrategy = pageLoadStrategyFromReadinessState(readinessState);
    session->navigateBrowsingContextForBidi(pageHandle, frameHandle, urlRecord.string(), pageLoadStrategy, defaultPageLoadTimeout, WTF::move(callback));
}

// https://w3c.github.io/webdriver/#dfn-parse-a-page-range
// Ranges are returned as inclusive [lower, upper] pairs, with an upper bound of the maximum value
// standing for the last page; that bound is only known once the document has been paginated.
static std::optional<Vector<std::pair<uint64_t, uint64_t>>> parsePrintPageRanges(const JSON::Array& pageRanges)
{
    auto parseDecimalInteger = [](StringView string) -> std::optional<uint64_t> {
        if (string.isEmpty() || string.length() > 16)
            return std::nullopt;
        for (auto character : string.codeUnits()) {
            if (!isASCIIDigit(character))
                return std::nullopt;
        }
        return parseInteger<uint64_t>(string);
    };

    Vector<std::pair<uint64_t, uint64_t>> ranges;
    for (const auto& range : pageRanges) {
        if (auto number = range->asDouble()) {
            if (!JSC::isInteger(*number) || *number < 0 || *number > JSC::maxSafeInteger())
                return std::nullopt;
            auto page = static_cast<uint64_t>(*number);
            ranges.append({ page, page });
            continue;
        }

        auto string = range->asString();
        if (string.isNull())
            return std::nullopt;

        const auto rangeParts = string.splitAllowingEmptyEntries('-');
        if (rangeParts.size() < 1 || rangeParts.size() > 2)
            return std::nullopt;

        if (rangeParts.size() == 1) {
            auto page = parseDecimalInteger(rangeParts[0]);
            if (!page)
                return std::nullopt;
            ranges.append({ *page, *page });
            continue;
        }

        auto lowerBound = rangeParts[0].isEmpty() ? std::optional<uint64_t> { 1 } : parseDecimalInteger(rangeParts[0]);
        auto upperBound = rangeParts[1].isEmpty() ? std::optional<uint64_t> { std::numeric_limits<uint64_t>::max() } : parseDecimalInteger(rangeParts[1]);
        if (!lowerBound || !upperBound || *lowerBound > *upperBound)
            return std::nullopt;
        ranges.append({ *lowerBound, *upperBound });
    }
    return ranges;
}

void BidiBrowsingContextAgent::print(const BrowsingContext& browsingContext, std::optional<bool>&& optionalBackground, RefPtr<JSON::Object>&& optionalMargin, const String& optionalOrientation, RefPtr<JSON::Object>&& optionalPage, RefPtr<JSON::Array>&& optionalPageRanges, std::optional<double>&& optionalScale, std::optional<bool>&& optionalShrinkToFit, CommandCallback<String>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-print
    RefPtr session = m_session;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // The "get a navigable" algorithm uses `no such frame` for both top-level and child contexts.
    // https://w3c.github.io/webdriver-bidi/#get-a-navigable
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(browsingContext.isEmpty(), FrameNotFound);

    // https://w3c.github.io/webdriver-bidi/#cddl-type-browsingcontextprintmarginparameters
    WebCore::FloatBoxExtent marginInCentimeters { 1.f, 1.f, 1.f, 1.f };
    if (optionalMargin) {
        for (auto [key, side] : { std::pair { "top"_s, WebCore::BoxSide::Top }, std::pair { "right"_s, WebCore::BoxSide::Right }, std::pair { "bottom"_s, WebCore::BoxSide::Bottom }, std::pair { "left"_s, WebCore::BoxSide::Left } }) {
            if (RefPtr value = optionalMargin->getValue(key)) {
                auto margin = value->asDouble();
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!margin, InvalidParameter);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(*margin < 0, InvalidParameter);
                marginInCentimeters.at(side) = clampTo<float>(*margin);
            }
        }
    }

    // https://w3c.github.io/webdriver-bidi/#cddl-type-browsingcontextprintpageparameters
    // The minimum page size is 1pt, (2.54 / 72) cm.
    static constexpr double minimumPageSideInCentimeters = 0.0352;
    double pageWidthInCentimeters = 21.59;
    double pageHeightInCentimeters = 27.94;
    if (optionalPage) {
        for (auto [key, side] : { std::pair { "width"_s, &pageWidthInCentimeters }, std::pair { "height"_s, &pageHeightInCentimeters } }) {
            if (RefPtr value = optionalPage->getValue(key)) {
                auto length = value->asDouble();
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!length, InvalidParameter);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(*length < minimumPageSideInCentimeters, InvalidParameter);
                *side = *length;
            }
        }
    }

    // `orientation` is modeled as an optional string so we can reject invalid provided values.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!optionalOrientation.isNull() && optionalOrientation != "portrait"_s && optionalOrientation != "landscape"_s, InvalidParameter);
    if (optionalOrientation == "landscape"_s)
        std::swap(pageWidthInCentimeters, pageHeightInCentimeters);

    auto scale = optionalScale.value_or(1);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(scale < 0.1 || scale > 2, InvalidParameter);

    Vector<std::pair<uint64_t, uint64_t>> pageRanges;
    if (optionalPageRanges) {
        auto parsedPageRanges = parsePrintPageRanges(*optionalPageRanges);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!parsedPageRanges, InvalidParameter);
        pageRanges = WTF::move(*parsedPageRanges);
    }

    auto handles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto [pageHandle, frameHandle] = handles.value();

    WebCore::FloatSize pageSizeInCentimeters { clampTo<float>(pageWidthInCentimeters), clampTo<float>(pageHeightInCentimeters) };
    session->printBidiPage(pageHandle, frameHandle, optionalBackground.value_or(false), pageSizeInCentimeters, marginInCentimeters, scale, optionalShrinkToFit.value_or(true), WTF::move(pageRanges), WTF::move(callback));
}

void BidiBrowsingContextAgent::reload(const BrowsingContext& browsingContext, std::optional<bool>&& optionalIgnoreCache, const String& optionalWait, CommandCallbackOf<String, Inspector::Protocol::BidiBrowsingContext::NavigationID>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-reload
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // https://w3c.github.io/webdriver-bidi/#get-a-navigable: no navigable has an empty id, so it is "no such frame".
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(browsingContext.isEmpty(), FrameNotFound);

    auto handles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto [pageHandle, frameHandle] = handles.value();

    // `wait` is modeled as an optional string so we can reject invalid provided values (e.g. "" per WPT).
    std::optional<ReadinessState> waitCondition;
    if (!optionalWait.isNull()) {
        waitCondition = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<ReadinessState>(optionalWait);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!waitCondition, InvalidParameter);
    }

    auto pageLoadStrategy = pageLoadStrategyFromReadinessState(waitCondition.value_or(defaultReadinessState));
    auto ignoreCache = optionalIgnoreCache.value_or(false) ? WebAutomationSession::IgnoreCache::Yes : WebAutomationSession::IgnoreCache::No;
    session->reloadBrowsingContextForBidi(pageHandle, frameHandle, ignoreCache, pageLoadStrategy, defaultPageLoadTimeout, WTF::move(callback));
}

void BidiBrowsingContextAgent::traverseHistory(const BrowsingContext& browsingContext, double delta, CommandCallback<void>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-traverseHistory
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // The delta is a js-int: an integer within the safe integer range. The protocol declares it as a
    // number rather than an integer because an integer parameter is read with JSON::Value::asInteger(),
    // which truncates, so 1.5 would arrive as 1 and out-of-range values would wrap before they could be
    // rejected. It is narrowed to int only once it has been validated.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!JSC::isSafeInteger(delta), InvalidParameter, "delta must be an integer"_s);

    // The "get a navigable" algorithm uses `no such frame` for both top-level and child contexts.
    // https://w3c.github.io/webdriver-bidi/#get-a-navigable
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(browsingContext.isEmpty(), FrameNotFound);

    auto handles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto [pageHandle, frameHandle] = handles.value();

    // Only a top-level traversable has a session history to traverse.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!frameHandle.isEmpty(), InvalidParameter, "The browsing context is not a top-level browsing context"_s);

    // A safe integer can be as large as 2^53 - 1, beyond the range of int, so this guards the cast below.
    // No session history is anywhere near that long, so such a delta cannot name an entry.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(std::abs(delta) > std::numeric_limits<int>::max(), NoSuchHistoryEntry);

    session->traverseHistoryInBrowsingContext(pageHandle, static_cast<int>(delta), WTF::move(callback));
}

static std::optional<int> parseNonNegativeInteger(const JSON::Object& object, const String& key)
{
    auto value = object.getDouble(key);
    if (!value || !JSC::isInteger(*value))
        return std::nullopt;

    if (*value < 0 || *value > std::numeric_limits<int>::max())
        return std::nullopt;

    return static_cast<int>(*value);
}

void BidiBrowsingContextAgent::setViewport(const BrowsingContext& optionalContext, RefPtr<JSON::Object>&& optionalViewportMoveIn, std::optional<double>&& optionalDevicePixelRatio, RefPtr<JSON::Array>&& optionalUserContextsMoveIn, CommandCallback<void>&& callback)
{
    const RefPtr optionalViewport = WTF::move(optionalViewportMoveIn);
    const RefPtr optionalUserContexts = WTF::move(optionalUserContextsMoveIn);
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    bool hasContext = !optionalContext.isEmpty();
    bool hasUserContexts = optionalUserContexts && optionalUserContexts->length() > 0;

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(hasContext && hasUserContexts, InvalidParameter);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!hasContext && !hasUserContexts, InvalidParameter);

    std::optional<int> viewportWidth;
    std::optional<int> viewportHeight;
    if (optionalViewport) {
        viewportWidth = parseNonNegativeInteger(*optionalViewport, "width"_s);
        viewportHeight = parseNonNegativeInteger(*optionalViewport, "height"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!viewportWidth || !viewportHeight, InvalidParameter);
    }

    if (optionalDevicePixelRatio)
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(*optionalDevicePixelRatio <= 0, InvalidParameter);

    if (hasContext) {
        RefPtr page = session->webPageProxyForHandle(optionalContext);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, FrameNotFound);

        RefPtr mainFrame = page->mainFrame();
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!mainFrame, InvalidParameter);
        auto mainFrameID = getBrowsingContextID(mainFrame->frameID());
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(mainFrameID != optionalContext, InvalidParameter);

        session->setViewportForPage(*page, viewportWidth, viewportHeight, optionalDevicePixelRatio, WTF::move(callback));
    } else {
        for (const auto& userContextValue : *optionalUserContexts) {
            auto userContext = userContextValue->asString();
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(userContext.isEmpty(), InvalidParameter);
        }
        // FIXME: Support applying the viewport to user contexts.
        // https://bugs.webkit.org/show_bug.cgi?id=288104
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(true, NotImplemented);
    }
}

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
