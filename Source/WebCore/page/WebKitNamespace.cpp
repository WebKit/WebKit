/*
 * Copyright (C) 2014 Apple Inc. All rights reserved.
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
#include "WebKitNamespace.h"

#include "DOMWrapperWorld.h"
#include "Document.h"
#include "DocumentView.h"
#include "Element.h"
#include "ExceptionOr.h"
#include "Font.h"
#include "FontCascade.h"
#include "FontCascadeInlines.h"
#include "FontCustomPlatformData.h"
#include "FontPlatformData.h"
#include "FrameLoader.h"
#include "JSDOMGlobalObject.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "LocalFrameViewLayoutContext.h"
#include "Logging.h"
#include "NodeInlines.h"
#include "ScriptController.h"
#include "ScriptSourceCode.h"
#include "StyleComputedStyleBase+GettersInlines.h"
#include "WebKitBuffer.h"
#include "WebKitBufferNamespace.h"
#include "WebKitJSHandle.h"
#include "WebKitNodeSnapshot.h"
#include <JavaScriptCore/JSCellInlines.h>
#include <JavaScriptCore/JSGlobalObjectInlines.h>
#include <algorithm>
#include <unicode/uchar.h>
#include <wtf/HashMap.h>
#include <wtf/SystemTracing.h>

#define WEBKIT_NAMESPACE_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - WebKitNamespace::" fmt, this, ##__VA_ARGS__)

#if ENABLE(USER_MESSAGE_HANDLERS)

#include "LocalDOMWindow.h"
#include "UserMessageHandlersNamespace.h"

namespace WebCore {

WebKitNamespace::WebKitNamespace(LocalDOMWindow& window, UserContentProvider& userContentProvider)
    : LocalDOMWindowProperty(&window)
    , m_messageHandlerNamespace(UserMessageHandlersNamespace::create(*protect(window.frame()), userContentProvider))
    , m_buffers(WebKitBufferNamespace::create(*protect(window.frame()), userContentProvider))
{
    ASSERT(window.frame());
}

WebKitNamespace::~WebKitNamespace() = default;

UserMessageHandlersNamespace* WebKitNamespace::messageHandlers()
{
#if ENABLE(APP_BOUND_DOMAINS)
    if (frame()) {
        Ref client = frame()->loader().client();
        if (client->shouldEnableInAppBrowserPrivacyProtections()) {
            WEBKIT_NAMESPACE_RELEASE_LOG_ERROR(Loading, "Ignoring messageHandlers() request for non app-bound domain");
            return nullptr;
        }
        client->notifyPageOfAppBoundBehavior();
    }
#endif

    return m_messageHandlerNamespace.ptr();
}

WebKitBufferNamespace& WebKitNamespace::buffers()
{
    return m_buffers;
}

JSC::JSValue WebKitNamespace::evaluateScript(JSC::JSGlobalObject& globalObject, const String& source, const String& url)
{
    if (!globalObject.inherits<JSDOMGlobalObject>())
        return JSC::jsNull();
    Ref world = downcast<JSDOMGlobalObject>(&globalObject)->world();
    RefPtr frame = this->frame();
    if (!frame)
        return JSC::jsNull();
    WTFBeginSignpost(this, EvaluateJavaScriptFromBuffer, "evaluateScript(url: %" PRIVATE_LOG_STRING ")", makeUTF8CString(url));
    auto result = protect(frame->script())->evaluateInWorldIgnoringException(ScriptSourceCode { source, JSC::SourceTaintedOrigin::Untainted, URL { url.impl() } }, world);
    WTFEndSignpost(this, EvaluateJavaScriptFromBuffer);
    return result;
}

Ref<WebKitJSHandle> WebKitNamespace::createJSHandle(JSC::Strong<JSC::JSObject> object)
{
    return WebKitJSHandle::create(object.get());
}

ExceptionOr<Ref<WebKitNodeSnapshot>> WebKitNamespace::createNodeSnapshot(Node& node, NodeSnapshotInit&& init)
{
    if (node.isShadowRoot()) [[unlikely]]
        return Exception { ExceptionCode::NotSupportedError };
    return WebKitNodeSnapshot::create(node, init.deep);
}

static WebKitNamespace::ResolvedFont resolvedFontForFont(const Font& font)
{
    const auto& platformData = font.platformData();
    String postScriptName;
#if USE(CORE_TEXT)
    if (RetainPtr ctFont = platformData.ctFont())
        postScriptName = adoptCF(CTFontCopyPostScriptName(ctFont.get())).get();
#endif
    bool isSystemFont = false;
#if PLATFORM(COCOA)
    isSystemFont = platformData.isSystemFont();
#endif
    bool isWebFont = false;
    RefPtr<JSC::ArrayBuffer> data;
    String sourceURL;
    if (RefPtr customPlatformData = platformData.customPlatformData()) {
        isWebFont = true;
        if (!customPlatformData->sourceURL().isEmpty())
            sourceURL = customPlatformData->sourceURL();
        Ref fontFaceData = customPlatformData->creationData.fontFaceData;
        auto span = fontFaceData->span();
        if (!span.empty())
            data = JSC::ArrayBuffer::tryCreate(span);
    }
    return WebKitNamespace::ResolvedFont {
        platformData.familyName(),
        WTF::move(postScriptName),
        isWebFont,
        isSystemFont,
        WTF::move(data),
        WTF::move(sourceURL),
    };
}

Vector<WebKitNamespace::ResolvedFont> WebKitNamespace::resolvedFontsForNode(Node& node)
{
    Ref document = node.document();
    RefPtr view = document->view();
    if (!view || !view->renderView() || view->isPainting() || view->layoutContext().isInLayout() || document->inStyleRecalc() || document->isResolvingTreeStyle())
        return { };

    view->updateLayoutAndStyleIfNeededRecursive({ LayoutOptions::IgnorePendingStylesheets });
    if (document->view() != view.get() || !view->renderView() || view->isPainting() || view->layoutContext().isInLayout() || document->inStyleRecalc() || document->isResolvingTreeStyle())
        return { };

    CheckedPtr computedStyle = node.computedStyle();
    if (!computedStyle)
        return { };

    const auto& fontCascade = computedStyle->fontCascade();

    struct FontUsage {
        Ref<const Font> font;
        unsigned count { 0 };
        unsigned firstSeenIndex { 0 };
    };
    HashMap<Ref<const Font>, size_t> fontIndices;
    Vector<FontUsage> usages;

    String text = node.textContent();
    for (auto codePoint : StringView(text).codePoints()) {
        if (u_isUWhiteSpace(codePoint))
            continue;
        auto glyphData = fontCascade.glyphDataForCharacter(codePoint, false);
        if (RefPtr font = glyphData.font; glyphData.isValid() && font && !font->isInterstitial()) {
            size_t index = fontIndices.add(*font, usages.size()).iterator->value;
            if (index == usages.size())
                usages.append({ font.releaseNonNull(), 1, static_cast<unsigned>(usages.size()) });
            else
                ++usages[index].count;
        }
    }

    if (usages.isEmpty()) {
        Ref primaryFont = fontCascade.primaryFont();
        if (!primaryFont->isInterstitial())
            usages.append({ WTF::move(primaryFont), 1, 0 });
    }

    std::ranges::sort(usages, [](const auto& a, const auto& b) {
        if (a.count != b.count)
            return a.count > b.count;
        return a.firstSeenIndex < b.firstSeenIndex;
    });

    return usages.map([](const FontUsage& usage) {
        return resolvedFontForFont(protect(usage.font));
    });
}

} // namespace WebCore

#endif // ENABLE(USER_MESSAGE_HANDLERS)

#undef WEBKIT_NAMESPACE_RELEASE_LOG_ERROR
