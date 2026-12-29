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

#pragma once

#include <JavaScriptCore/RegularExpression.h>
#include <WebCore/CharacterRange.h>
#include <WebCore/FloatRect.h>
#include <WebCore/FloatSize.h>
#include <WebCore/IntPoint.h>
#include <WebCore/IntSize.h>
#include <WebCore/NodeIdentifier.h>
#include <WebCore/WebKitJSHandle.h>
#include <wtf/Forward.h>
#include <wtf/Seconds.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/URL.h>
#include <wtf/UniqueRef.h>

#if ENABLE(DATA_DETECTION)
#include <WebCore/DataDetectorType.h>
#endif

namespace WebCore {

struct FrameIdentifierType;
using FrameIdentifier = ObjectIdentifier<FrameIdentifierType>;

namespace TextExtraction {

enum class Action : uint8_t {
    Click,
    SelectText,
    SelectMenuItem,
    TextInput,
    KeyPress,
    HighlightText,
    Scroll,
    Hover,
};

struct Interaction {
    Action action { Action::Click };
    String text;
    std::optional<FloatPoint> locationInRootView;
    std::optional<NodeIdentifier> nodeIdentifier;
    std::optional<JSHandleIdentifier> targetNodeHandleIdentifier;
    FloatSize scrollDelta;
    Seconds duration;
    bool replaceAll { false };
    bool scrollToVisible { false };
};

struct ExtractedText {
    String text;
    std::optional<NodeIdentifier> nodeIdentifier;
};

struct InteractionDescription {
    String description;
    Vector<String> stringsToValidate;
    bool didFindTargetNode { true };
    bool describesInteractionTarget { true };
};

enum class EventListenerCategory : uint8_t {
    Click       = 1 << 0,
    Hover       = 1 << 1,
    Touch       = 1 << 2,
    Wheel       = 1 << 3,
    Keyboard    = 1 << 4,
};

enum class NodeIdentifierInclusion : uint8_t {
    None,
    EditableOnly,
    Interactive,
    AllContainers,
};

enum class TextVisibility : bool {
    Evident,
    Uncertain,
};

struct UncertainVisibilityThresholds {
    double minimumLegibleFontSize { 4 };
    double minimumContrastRatio { 1.5 };
    double minimumUnclippedAreaRatio { 0.1 };
};

struct Request {
    HashMap<String, HashMap<JSHandleIdentifier, String>> clientNodeAttributes;
    std::optional<FloatRect> collectionRectInRootView;
    std::optional<JSHandleIdentifier> targetNodeHandleIdentifier;
    Vector<JSHandleIdentifier> handleIdentifiersOfNodesToSkip;
    std::optional<NodeIdentifier> contextMenuTargetNodeIdentifier;
    bool mergeParagraphs { false };
    bool skipNearlyTransparentContent { false };
    std::optional<UncertainVisibilityThresholds> uncertainVisibilityThresholds;
    NodeIdentifierInclusion nodeIdentifierInclusion { NodeIdentifierInclusion::None };
    OptionSet<EventListenerCategory> eventListenerCategories;
    bool includeAccessibilityAttributes { false };
    bool includeTextInAutoFilledControls { false };
    bool includeOffscreenPasswordFields { false };
    bool includeTagName { false };
    bool includeSameOriginSubframes { true };
    bool includeClippedContent { true };
#if ENABLE(DATA_DETECTION)
    OptionSet<DataDetectorType> dataDetectorTypes;
#endif
};

struct Editable {
    String label;
    String placeholder;
    bool isSecure { false };
    bool isFocused { false };
};

struct TextItemData {
    Vector<std::pair<URL, CharacterRange>> links;
    std::optional<CharacterRange> selectedRange;
    String content;
    std::optional<Editable> editable;
    TextVisibility visibility { TextVisibility::Evident };
};

struct ScrollableItemData {
    FloatSize contentSize;
    IntSize visibleSize;
    IntPoint scrollPosition;
    IntPoint scrollOffset;
    bool canScrollHorizontally { false };
    bool canScrollVertically { false };
    bool isRoot { false };
    bool hasOverflowItems { false };
};

struct ImageItemData {
    URL completedSource;
    String shortenedName;
    String altText;
};

struct LinkItemData {
    String target;
    URL completedURL;
    String shortenedURLString;
    bool linksToCurrentURL { false };
    String shortenedSelfLinkURLString;
};

struct IFrameData {
    String origin;
    String shortenedOrigin;
    bool isSameOriginAsParent { false };
    FrameIdentifier identifier;
};

enum class MediaType : bool { Video, Audio };

struct MediaItemData {
    MediaType type { MediaType::Video };
    bool hasControls { false };
};

struct ContentEditableData {
    bool isPlainTextOnly { false };
    bool isFocused { false };
};

struct FormData {
    String autocomplete;
    String name;
};

struct TextFormControlData {
    Editable editable;
    String controlType;
    String autocomplete;
    String pattern;
    String name;
    String value;
    std::optional<int> minLength;
    std::optional<int> maxLength;
    bool isRequired { false };
    bool isReadonly { false };
    bool isDisabled { false };
    bool isChecked { false };
    bool isIndeterminate { false };
    bool isSwitch { false };
    bool isAutofilled { false };
};

struct SelectOptionData {
    String value;
    String label;
    bool isSelected { false };
};

struct SelectData {
    Vector<SelectOptionData> options;
    bool isMultiple { false };
};

enum class ContainerType : uint8_t {
    ViewportConstrained,
    List,
    ListItem,
    BlockQuote,
    Article,
    Section,
    Nav,
    Button,
    Canvas,
    Subscript,
    Superscript,
    Strikethrough,
    Table,
    TableCaption,
    TableRow,
    Generic,
};

struct TableCellData {
    unsigned columnSpan { 1 };
    unsigned rowSpan { 1 };
    bool isHeader { false };
};

using ItemData = Variant<ContainerType, TextItemData, ScrollableItemData, ImageItemData, SelectData, ContentEditableData, TextFormControlData, FormData, LinkItemData, IFrameData, MediaItemData, TableCellData>;

struct Item {
    ItemData data;
    FloatRect rectInRootView;
    Vector<Item> children;
    String nodeName;
    std::optional<NodeIdentifier> nodeIdentifier;
    std::optional<FrameIdentifier> frameIdentifier;
    OptionSet<EventListenerCategory> eventListeners;
    HashMap<String, String> ariaAttributes;
    String accessibilityRole;
    String title;
    HashMap<String, String> clientAttributes;
    Vector<String> classNames;
    String idAttribute;
    unsigned enclosingBlockNumber { 0 };
    unsigned visualBlockContainerNumber { 0 };
    bool hasLineThrough { false };
    bool isVisuallyClickable { false };
    bool isDisabled { false };
    Vector<std::pair<String, String>> dataAttributeCandidates { };

    template<typename T> bool hasData() const
    {
        return std::holds_alternative<T>(data);
    }

    template<typename T> std::optional<T> dataAs() const
    {
        if (hasData<T>())
            return std::get<T>(data);
        return std::nullopt;
    }
};

struct Result {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED_EXPORT(Result, WEBCORE_EXPORT);

    Item rootItem;
    unsigned visibleTextLength { 0 };
};

struct PageResults {
    Result mainFrameResult;
    HashMap<FrameIdentifier, UniqueRef<Result>> subFrameResults;
};

WEBCORE_EXPORT Result collatePageResults(PageResults&&);

struct FilterRuleData {
    String name;
    String urlPatternString;
    String scriptSource;
};

enum class FilterRulePattern : uint8_t { Global };

struct FilterRule {
    String name;
    Variant<FilterRulePattern, JSC::Yarr::RegularExpression> urlPattern;
    String scriptSource;
};

} // namespace TextExtraction
} // namespace WebCore
