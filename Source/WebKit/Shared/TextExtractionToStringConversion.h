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

#pragma once

#include "ExtractedNodeInfo.h"
#include "TextExtractionURLCache.h"
#include "WebKitSharedExportMacros.h"
#include <wtf/CompletionHandler.h>
#include <wtf/NativePromise.h>
#include <wtf/OptionSet.h>
#include <wtf/RefCounted.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

namespace TextExtraction {

struct Item;
enum class TextVisibility : bool;

} // namespace TextExtraction

struct NodeIdentifierType;
using NodeIdentifier = ObjectIdentifier<NodeIdentifierType>;

} // namespace WebCore

namespace WebKit {

using TextExtractionVersion = unsigned;

enum class TextExtractionOptionFlag : uint8_t {
    IncludeURLs                  = 1 << 0,
    IncludeRects                 = 1 << 1,
    ShortenURLs                  = 1 << 2,
    IncludeSelectOptions         = 1 << 3,
    IncludeTagName               = 1 << 4,
    PreserveContainerIdentifiers = 1 << 5,
};

enum class TextExtractionOutputFormat : uint8_t {
    TextTree,
    HTMLMarkup,
    Markdown,
    MinifiedJSON,
    PlainText,
};

using TextExtractionOptionFlags = OptionSet<TextExtractionOptionFlag>;
using TextExtractionFilterPromise = NativePromise<String, void>;
using TextExtractionFilterCallback = Function<Ref<TextExtractionFilterPromise>(const String&, std::optional<WebCore::FrameIdentifier>&&, std::optional<WebCore::NodeIdentifier>&&, WebCore::TextExtraction::TextVisibility)>;
using TextExtractionNodeIdentifierFormatter = Function<String(const String&)>;

struct TextExtractionOptions {
    TextExtractionOptions(TextExtractionOptions&& other)
        : mainFrameIdentifier(WTF::move(other.mainFrameIdentifier))
        , filterCallbacks(WTF::move(other.filterCallbacks))
        , nativeMenuItems(WTF::move(other.nativeMenuItems))
        , replacementStrings(WTF::move(other.replacementStrings))
        , version(other.version)
        , maxWordsPerParagraph(other.maxWordsPerParagraph)
        , flags(other.flags)
        , outputFormat(other.outputFormat)
        , urlCache(WTF::move(other.urlCache))
        , topHostName(WTF::move(other.topHostName))
        , nodeIdentifierFormatter(WTF::move(other.nodeIdentifierFormatter))
    {
    }

    TextExtractionOptions(WebCore::FrameIdentifier&& mainFrameIdentifier, Vector<TextExtractionFilterCallback>&& filters, Vector<String>&& items, Vector<std::pair<String, String>>&& replacementStrings, std::optional<TextExtractionVersion> version, TextExtractionOptionFlags flags, TextExtractionOutputFormat outputFormat, TextExtractionURLCache* urlCache = nullptr, std::optional<uint64_t> maxWordsPerParagraph = std::nullopt, String&& topHostName = { })
        : mainFrameIdentifier(WTF::move(mainFrameIdentifier))
        , filterCallbacks(WTF::move(filters))
        , nativeMenuItems(WTF::move(items))
        , replacementStrings(WTF::move(replacementStrings))
        , version(version)
        , maxWordsPerParagraph(maxWordsPerParagraph)
        , flags(flags)
        , outputFormat(outputFormat)
        , urlCache(urlCache)
        , topHostName(WTF::move(topHostName))
    {
    }

    WebCore::FrameIdentifier mainFrameIdentifier;
    Vector<TextExtractionFilterCallback> filterCallbacks;
    Vector<String> nativeMenuItems;
    Vector<std::pair<String, String>> replacementStrings;
    std::optional<TextExtractionVersion> version;
    std::optional<uint64_t> maxWordsPerParagraph;
    TextExtractionOptionFlags flags;
    TextExtractionOutputFormat outputFormat { TextExtractionOutputFormat::TextTree };
    RefPtr<TextExtractionURLCache> urlCache;
    String topHostName;
    TextExtractionNodeIdentifierFormatter nodeIdentifierFormatter;
};

struct TextExtractionLineContent {
    String contentWithoutIdentifier;
    String cachedRepresentation;
    std::optional<String> nodeIdentifier;
};

struct TextExtractionResult {
    String textContent;
    bool filteredOutAnyText { false };
    Vector<String> shortenedURLStrings;
    HashMap<String, Vector<ExtractedNodeInfo>> textToContainerMap;
    Vector<TextExtractionLineContent> lineContents;
};

WEBKIT_SHARED_EXPORT void convertToText(WebCore::TextExtraction::Item&&, TextExtractionOptions&&, CompletionHandler<void(TextExtractionResult&&)>&&);

WEBKIT_SHARED_EXPORT std::optional<ExtractedNodeInfo> parseExtractedNodeInfo(StringView);

WEBKIT_SHARED_EXPORT String foldTextForReplacement(const String& source);

WEBKIT_SHARED_EXPORT String applyReplacements(const String& text, const Vector<std::pair<String, String>>& replacementStrings);

} // namespace WebKit
