/*
 * Copyright (C) 2024-2025 Apple Inc. All rights reserved.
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

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <WebKit/WKFoundation.h>

NS_HEADER_AUDIT_BEGIN(nullability, sendability)

@class WKFrameInfo;
@class WKJSHandle;
@class WKSecurityOrigin;
@class WKWebView;
@class _WKJSHandle;

typedef NS_OPTIONS(NSUInteger, _WKTextExtractionFilterOptions) {
    _WKTextExtractionFilterNone = 0,
    _WKTextExtractionFilterTextRecognition = 1 << 0,
    _WKTextExtractionFilterClassifier = 1 << 1,
    _WKTextExtractionFilterRules = 1 << 2,
    _WKTextExtractionFilterAll = NSUIntegerMax,
} WK_API_AVAILABLE(macos(26.4), ios(26.4), visionos(26.4));

typedef NS_ENUM(NSInteger, _WKTextExtractionNodeIdentifierInclusion) {
    _WKTextExtractionNodeIdentifierInclusionNone = 0,
    _WKTextExtractionNodeIdentifierInclusionEditableOnly,
    _WKTextExtractionNodeIdentifierInclusionInteractive,
    _WKTextExtractionNodeIdentifierInclusionAllContainers,
} WK_API_AVAILABLE(macos(26.4), ios(26.4), visionos(26.4));

typedef NS_ENUM(NSInteger, _WKTextExtractionOutputFormat) {
    _WKTextExtractionOutputFormatTextTree = 0,
    _WKTextExtractionOutputFormatHTML,
    _WKTextExtractionOutputFormatMarkdown,
    _WKTextExtractionOutputFormatJSON,
    _WKTextExtractionOutputFormatPlainText WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0)),
} WK_API_AVAILABLE(macos(26.4), ios(26.4), visionos(26.4));

#define WK_TEXT_EXTRACTION_HAS_EVENT_LISTENER_CATEGORIES 1

typedef NS_OPTIONS(NSUInteger, _WKTextExtractionEventListenerCategory) {
    _WKTextExtractionEventListenerCategoryNone          = 0,
    _WKTextExtractionEventListenerCategoryClick         = 1 << 0,
    _WKTextExtractionEventListenerCategoryHover         = 1 << 1,
    _WKTextExtractionEventListenerCategoryTouch         = 1 << 2,
    _WKTextExtractionEventListenerCategoryWheel         = 1 << 3,
    _WKTextExtractionEventListenerCategoryKeyboard      = 1 << 4,
    _WKTextExtractionEventListenerCategoryAll           = NSUIntegerMax
} WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0));

#define WK_TEXT_EXTRACTION_HAS_DATA_DETECTOR_TYPES 1

typedef NS_OPTIONS(NSUInteger, _WKTextExtractionDataDetectorTypes) {
    _WKTextExtractionDataDetectorNone               = 0,
    _WKTextExtractionDataDetectorMoney              = 1 << 0,
    _WKTextExtractionDataDetectorAddress            = 1 << 1,
    _WKTextExtractionDataDetectorCalendarEvent      = 1 << 2,
    _WKTextExtractionDataDetectorTrackingNumber     = 1 << 3,
    _WKTextExtractionDataDetectorAll                = NSUIntegerMax,
} WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0));

typedef NS_ENUM(NSInteger, _WKTextExtractionWordLimitPolicy) {
    _WKTextExtractionWordLimitPolicyAlways,
    _WKTextExtractionWordLimitPolicyDiscretionary,
} WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0));

#define WK_TEXT_EXTRACTION_HAS_TEXT_RECOGNITION_POLICY 1

typedef NS_ENUM(NSInteger, _WKTextExtractionTextRecognitionPolicy) {
    _WKTextExtractionTextRecognitionPolicyAllText,
    _WKTextExtractionTextRecognitionPolicyTextWithUncertainVisibility,
} WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

#define WK_TEXT_EXTRACTION_HAS_UNCERTAIN_VISIBILITY_THRESHOLDS 1

/*!
 Thresholds used by `_WKTextExtractionTextRecognitionPolicyTextWithUncertainVisibility` to decide which text has
 uncertain visibility, and how text with uncertain visibility is validated with text recognition. Values outside of
 each documented range are clamped.
 */
WK_CLASS_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA))
@interface _WKTextExtractionUncertainVisibilityThresholds : NSObject <NSCopying>

/*!
 Text whose on-screen font size, in CSS pixels, is smaller than this has uncertain visibility.
 Must be at least 0. The default value is 4.
 */
@property (nonatomic) CGFloat minimumLegibleFontSize;

/*!
 Text whose contrast ratio against its background is lower than this has uncertain visibility.
 Ranges from 1 (no contrast) to 21. The default value is 1.5.
 */
@property (nonatomic) CGFloat minimumContrastRatio;

/*!
 Text whose unclipped area is a smaller fraction of its bounding box than this has uncertain visibility.
 Ranges from 0 to 1. The default value is 0.1.
 */
@property (nonatomic) CGFloat minimumUnclippedAreaRatio;

/*!
 When more than this many text items have uncertain visibility, text is recognized in a single snapshot of the page,
 instead of in a snapshot of each text item. The default value is 10.
 */
@property (nonatomic) NSUInteger maximumTextItemsToRecognizeIndividually;

/*!
 Text in canvases and images is recognized when they cover at least this fraction of the view.
 Ranges from 0 to 1. The default value is 0.25.
 */
@property (nonatomic) CGFloat minimumCanvasAndImageCoverage;

@end

WK_CLASS_AVAILABLE(macos(26.4), ios(26.4), visionos(26.4))
@interface _WKTextExtractionConfiguration : NSObject

@property (nonatomic, class, copy, readonly) _WKTextExtractionConfiguration *configurationForVisibleTextOnly WK_API_DEPRECATED_WITH_REPLACEMENT("_WKTextExtractionOutputFormatPlainText", macos(27.0, 27.0), ios(27.0, 27.0), visionos(27.0, 27.0)) NS_SWIFT_NAME(visibleTextOnly);

/*!
 Disables all optional metadata in the extraction output: URLs, bounding rects,
 node identifiers, event listeners, and accessibility attributes.
 The output format and other structural configuration (e.g. `targetRect`, `targetNodeHandle`)
 are left unchanged. Individual flags can still be re-enabled after calling this method.
 */
- (void)configureForMinimalOutput;

/*!
 Output format to use when collating extracted elements into the final text output.
 The default value is `.textTree`, which produces at most 1 element and text node per line,
 and uses indentation to represent DOM hierarchy.
 */
@property (nonatomic) _WKTextExtractionOutputFormat outputFormat;

/*!
 Element extraction is constrained to this rect (in the web view's coordinate space).
 Extracted elements must intersect with this rect, to be included.
 The default value is `.null`, which includes all elements.
 */
@property (nonatomic) CGRect targetRect;

/*!
 Include URL attribute values, such as `href` or `src` on links or images.
 The default value is `YES`.
 */
@property (nonatomic) BOOL includeURLs;

/*!
 Automatically include bounding rects for all text nodes.
 The default value is `YES`.
 */
@property (nonatomic) BOOL includeRects;

/*!
 Prefix each element line in `.textTree` output with its lowercased tag name (e.g. `h1 'Title'`), including
 for elements that would otherwise render as bare text such as headings and paragraphs. Only affects the
 `.textTree` output format. The default value is `NO`.
 */
@property (nonatomic) BOOL includeTagName;

/*!
 Include options for `select` elements in text extraction output.
 The default value is `YES`.
 */
@property (nonatomic) BOOL includeSelectOptions;

/*!
 Policy determining which nodes should be uniquely identified in the output.
 `.none`          	Prevents collection of any identifiers.
 `.editableOnly`    Limits collection of identifiers to editable elements and form controls.
 `.interactive`     Collects identifiers for all buttons, links, and other interactive elements.
 `.allContainers`   All containers (excludes text items).
 The default value is `.interactive`.
 */
@property (nonatomic) _WKTextExtractionNodeIdentifierInclusion nodeIdentifierInclusion;

/*!
 Include information about event listeners.
 The default value is `YES`.
 */
@property (nonatomic) BOOL includeEventListeners;

/*!
 Specifies categories of event listeners to include in text extraction output.
 Setting this to `.none` excludes all event listener data, while `.all` includes all categories.
 The default value is `.all`.
 */
@property (nonatomic) _WKTextExtractionEventListenerCategory eventListenerCategories;

/*!
 Include accessibility attributes (e.g. `role`, `aria-label`).
 The default value is `YES`.
 */
@property (nonatomic) BOOL includeAccessibilityAttributes;

/*!
 Include text content underneath form controls that have been modified via AutoFill.
 The default value is `NO`.
 */
@property (nonatomic) BOOL includeTextInAutoFilledControls;

/*!
 Include context around password fields, including those outside of `targetRect`.
 The default value is `NO`.
 */
@property (nonatomic) BOOL includeOffscreenPasswordFields;

/*!
 Include content from same-origin subframes in the extraction of their parent frame.
 When `NO`, the content of each subframe is left out unless that frame is listed in `additionalFrames`.
 The default value is `YES`.
 */
@property (nonatomic) BOOL includeSameOriginSubframes;

/*!
 Include content that is entirely clipped out by an ancestor, such as overflowing content inside an `overflow: hidden` container.
 The default value is `YES`.
 */
@property (nonatomic) BOOL includeClippedContent;

/*!
 Max number of words to include per paragraph; remaining text is truncated with an ellipsis (…).
 The default value is `NSUIntegerMax`.
 */
@property (nonatomic) NSUInteger maxWordsPerParagraph;

/*!
 Policy around when to enforce the max number of words to include per paragraph.
 `.always`          Always enforce word limits per paragraph.
 `.discretionary`   Limits may be ignored in cases where the total length of output text size is small.
 The default value is `.always`.
 */
@property (nonatomic) _WKTextExtractionWordLimitPolicy maxWordsPerParagraphPolicy;

/*!
 If specified, text extraction is limited to the subtree of this node.
 The default value is `nil`.
 */
@property (nonatomic, copy, nullable) _WKJSHandle *targetNode;
@property (nonatomic, copy, nullable) WKJSHandle *targetNodeHandle WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0));

/*!
 If specified, these DOM nodes and their subtrees will be skipped during extraction.
 The default value is an empty array.
 */
@property (nonatomic, copy) NSArray<_WKJSHandle *> *nodesToSkip;

/*!
 If specified, text extraction includes content from these frames in addition to
 content in the main frame and same-origin subframes (which are included by default).
 The default value is an empty array.
 */
@property (nonatomic, copy, null_resettable) NSArray<WKFrameInfo *> *additionalFrames;

/*!
 Client-specified attributes and values to add when extracting DOM nodes.
 Will appear as "attribute=value" in text extraction output.
 */
- (void)addClientAttribute:(NSString *)attributeName value:(NSString *)attributeValue forNode:(_WKJSHandle *)node;

/*!
 A mapping of strings to replace in text extraction output.
 Each key represents a string that should be replaced, and the corresponding
 value represents the string to replace it with. Replacements are applied with
 case- and diacritic-insensitivity, and with quote marks folded.
 The default value is `nil`.
 */
@property (nonatomic, copy, nullable) NSDictionary<NSString *, NSString *> *replacementStrings;

/*!
 Filters to apply when extracting text.
 Defaults to `_WKTextExtractionFilterAll`.
 */
@property (nonatomic) _WKTextExtractionFilterOptions filterOptions;

/*!
 Which text `_WKTextExtractionFilterTextRecognition` validates with text recognition. Has no effect unless
 `filterOptions` includes `_WKTextExtractionFilterTextRecognition`.
 Defaults to `_WKTextExtractionTextRecognitionPolicyAllText`.
 */
@property (nonatomic) _WKTextExtractionTextRecognitionPolicy textRecognitionPolicy WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

/*!
 Thresholds used when `textRecognitionPolicy` is `_WKTextExtractionTextRecognitionPolicyTextWithUncertainVisibility`,
 and ignored otherwise. Set this to `nil` to restore the default thresholds.
 */
@property (nonatomic, copy, null_resettable) _WKTextExtractionUncertainVisibilityThresholds *uncertainVisibilityThresholds WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

/*!
 Text validated by `_WKTextExtractionFilterTextRecognition` is replaced with the recognized text when the two are less
 similar than this. Ranges from 0 (never replaced) to 1 (replaced unless identical). The default value is 0.5.
 */
@property (nonatomic) CGFloat minimumSimilarityToRecognizedText WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

/*!
 Text validated by `_WKTextExtractionFilterTextRecognition` is not recognized on its own when at least this fraction of
 its words were already recognized in a snapshot of the page. Must be at least 0; values greater than 1 always
 recognize text on its own. The default value is 0.9.
 */
@property (nonatomic) CGFloat minimumRecognizedWordRatio WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

/*!
 Automatically shorten extracted URLs by removing or replacing parts of each URL.
 The default value is `NO`.
 */
@property (nonatomic) BOOL shortenURLs;

/*!
 Automatically run data detectors for the given types, and limit extraction output
 to text around the most prominent matches.
 The default value is `.none`.
 */
@property (nonatomic) _WKTextExtractionDataDetectorTypes dataDetectorTypes;

@end

WK_CLASS_AVAILABLE(macos(26.4), ios(26.4), visionos(26.4))
@interface _WKTextExtractionResult : NSObject

@property (nonatomic, readonly) NSString *textContent;

/*!
 The origin of the committed page at the time text extraction completed.
 */
@property (nonatomic, readonly, nullable) WKSecurityOrigin *origin;

/*!
 Set to `YES` if and only if any output text was filtered out as a result
 of `_WKTextExtractionFilterOptions` or the maximum paragraph word limit.
 */
@property (nonatomic, readonly) BOOL filteredOutAnyText;

/*!
 A map of shortened URL strings to their original URLs; only populated when
 `shortenURLs` is set when performing text extraction.
 */
@property (nonatomic, readonly) NSDictionary<NSString *, NSURL *> *shortenedURLs;

/*!
 Asynchronously map a node identifier string (corresponding to a `uid` in
 text extraction output) to a corresponding JS handle to the node.
 @param nodeIdentifier  The ID of the node to extract, or the ID of the node to search if `searchText` is additionally specified.
 @param searchText      Rendered text to search inside the document or node corresponding to `nodeIdentifier`. The resulting element will fully contain this text.
 At least one of `nodeIdentifier` or `searchText` must be specified.
 */
- (void)requestJSHandleForNodeIdentifier:(nullable NSString *)nodeIdentifier searchText:(nullable NSString *)searchText completionHandler:(void (^)(_WKJSHandle * _Nullable))completionHandler;
- (void)requestHandleForNodeIdentifier:(nullable NSString *)nodeIdentifier searchText:(nullable NSString *)searchText completionHandler:(void (^)(WKJSHandle * _Nullable))completionHandler WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0));

/*!
 Asynchronously map a node identifier string (corresponding to a `uid` in
 text extraction output) to a corresponding JS handle to an appropriately-sized
 container element. If the element matching the node identifier and/or search
 text is too small, traverses ancestors until it finds a container that meets a
 minimum size threshold.
 @param nodeIdentifier  The ID of the node to extract, or the ID of the node to search if `searchText` is additionally specified.
 @param searchText      Rendered text to search inside the document or node corresponding to `nodeIdentifier`. The resulting element will fully contain this text.
 At least one of `nodeIdentifier` or `searchText` must be specified.
 */
- (void)requestContainerJSHandleForNodeIdentifier:(nullable NSString *)nodeIdentifier searchText:(nullable NSString *)searchText completionHandler:(void (^)(_WKJSHandle * _Nullable))completionHandler;
- (void)requestContainerHandleForNodeIdentifier:(nullable NSString *)nodeIdentifier searchText:(nullable NSString *)searchText completionHandler:(void (^)(WKJSHandle * _Nullable))completionHandler WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0));

/*!
 Asynchronously find the smallest appropriately-sized container element that
 contains all of the given search texts. Each search text is independently
 located in the document; their common ancestor is then expanded upward until
 a container meeting a minimum size threshold is found.
 @param searchTexts         An array of one or more rendered text strings to search for in the document.
 @param nodeIdentifier      Optional fallback node identifier; text searches will be performed in a range
                            after the start of this node. If no matches are found, this node will be returned.
 At least one search text or a non-null node identifier must be specified.
 */
- (void)requestContainerJSHandleForSearchTexts:(NSArray<NSString *> *)searchTexts nodeIdentifier:(nullable NSString *)nodeIdentifier completionHandler:(void (^)(_WKJSHandle * _Nullable))completionHandler;
- (void)requestContainerHandleForSearchTexts:(NSArray<NSString *> *)searchTexts nodeIdentifier:(nullable NSString *)nodeIdentifier completionHandler:(void (^)(WKJSHandle * _Nullable))completionHandler WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0));

/*!
 Asynchronously map a node identifier string to the frame whose content the node belongs to.
 @param nodeIdentifier  The unique ID of an `iframe` (or other frame owner element), in which case
                        the frame hosted by that element is returned; otherwise, the frame
                        containing the node corresponding to this ID is returned.
 */
- (void)requestFrameInfoForNodeIdentifier:(NSString *)nodeIdentifier completionHandler:(void (^)(WKFrameInfo * _Nullable))completionHandler WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

@end

typedef NS_ENUM(NSInteger, _WKTextExtractionAction) {
    _WKTextExtractionActionClick,
    _WKTextExtractionActionSelectText,
    _WKTextExtractionActionSelectMenuItem,
    _WKTextExtractionActionTextInput,
    _WKTextExtractionActionKeyPress,
    _WKTextExtractionActionHighlightText,
    _WKTextExtractionActionScroll WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0)),
    _WKTextExtractionActionScrollBy = _WKTextExtractionActionScroll,
    _WKTextExtractionActionHover WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0)),
} WK_API_AVAILABLE(macos(26.4), ios(26.4), visionos(26.4));

WK_CLASS_AVAILABLE(macos(26.4), ios(26.4), visionos(26.4))
WK_SWIFT_UI_ACTOR
NS_REQUIRES_PROPERTY_DEFINITIONS
@interface _WKTextExtractionInteraction : NSObject

- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithAction:(_WKTextExtractionAction)action;
- (instancetype)initWithAction:(_WKTextExtractionAction)action extractionContext:(nullable _WKTextExtractionResult *)extractionContext NS_DESIGNATED_INITIALIZER;

- (void)debugDescriptionInWebView:(WKWebView *)webView completionHandler:(void (^)(NSString * _Nullable, NSError * _Nullable))completionHandler;

@property (nonatomic, readonly) _WKTextExtractionAction action;

/*!
 A direct handle to the target element.
 When set, this takes precedence over `nodeIdentifier`.
 */
@property (nonatomic, copy, nullable) WKJSHandle *elementHandle WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

@property (nonatomic, copy, nullable) NSString *nodeIdentifier;
@property (nonatomic, copy, nullable) NSString *text;
@property (nonatomic) BOOL replaceAll;
@property (nonatomic) BOOL scrollToVisible;
@property (nonatomic) CGSize scrollDelta;

/*!
 How long to keep the mouse button down before releasing it, for `_WKTextExtractionActionClick`.
 Zero, the default, is an ordinary click. Anything greater presses and holds, and must not exceed 60 seconds.
 Ignored by every other action.
 */
@property (nonatomic) NSTimeInterval duration WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

@property (nonatomic, readonly, strong, nullable) _WKTextExtractionResult *extractionContext;

// Must be within the visible bounds of the web view.
@property (nonatomic) CGPoint location;

@end

WK_CLASS_AVAILABLE(macos(26.4), ios(26.4), visionos(26.4))
WK_SWIFT_UI_ACTOR
NS_REQUIRES_PROPERTY_DEFINITIONS
@interface _WKTextExtractionInteractionResult : NSObject

@property (nonatomic, readonly, nullable) NSError *error;
@property (nonatomic, readonly, nullable) NSString *summary WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0));
@property (nonatomic, readonly) CGRect interactedElementBounds WK_API_AVAILABLE(macos(27.0), ios(27.0), visionos(27.0));

@end

NS_HEADER_AUDIT_END(nullability, sendability)
