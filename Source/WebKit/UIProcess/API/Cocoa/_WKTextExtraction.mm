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

#import "config.h"
#import "_WKTextExtractionInternal.h"

#import "WKJSHandleInternal.h"
#import "WKSecurityOriginInternal.h"
#import "WKWebViewInternal.h"
#import <WebCore/TextExtractionTypes.h>
#import <WebKit/WKError.h>
#import <wtf/Borrow.h>
#import <wtf/HashSet.h>
#import <wtf/RetainPtr.h>

static constexpr NSUInteger defaultMaximumTextItemsToRecognizeIndividually = 10;
static constexpr CGFloat defaultMinimumCanvasAndImageCoverage = 0.25;
// FIXME: This similarity threshold seems low, but in practice, dense but visible text sometimes
// gets partially ignored in text recognition results. In the future, we could consider raising
// this threshold if we get a more reliable way to recognize dense text.
static constexpr CGFloat defaultMinimumSimilarityToRecognizedText = 0.5;
static constexpr CGFloat defaultMinimumRecognizedWordRatio = 0.9;

static CGFloat clampThreshold(CGFloat value, CGFloat minimum, CGFloat maximum, CGFloat defaultValue)
{
    if (std::isnan(value))
        return defaultValue;
    return std::clamp(value, minimum, maximum);
}

@implementation _WKTextExtractionUncertainVisibilityThresholds

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;

    WebCore::TextExtraction::UncertainVisibilityThresholds defaults;
    _minimumLegibleFontSize = defaults.minimumLegibleFontSize;
    _minimumContrastRatio = defaults.minimumContrastRatio;
    _minimumUnclippedAreaRatio = defaults.minimumUnclippedAreaRatio;
    _maximumTextItemsToRecognizeIndividually = defaultMaximumTextItemsToRecognizeIndividually;
    _minimumCanvasAndImageCoverage = defaultMinimumCanvasAndImageCoverage;
    return self;
}

- (id)copyWithZone:(NSZone *)zone
{
    RetainPtr thresholds = adoptNS([(_WKTextExtractionUncertainVisibilityThresholds *)[[self class] allocWithZone:zone] init]);
    thresholds->_minimumLegibleFontSize = _minimumLegibleFontSize;
    thresholds->_minimumContrastRatio = _minimumContrastRatio;
    thresholds->_minimumUnclippedAreaRatio = _minimumUnclippedAreaRatio;
    thresholds->_maximumTextItemsToRecognizeIndividually = _maximumTextItemsToRecognizeIndividually;
    thresholds->_minimumCanvasAndImageCoverage = _minimumCanvasAndImageCoverage;
    return thresholds.leakRef();
}

- (void)setMinimumLegibleFontSize:(CGFloat)fontSize
{
    _minimumLegibleFontSize = clampThreshold(fontSize, 0, CGFLOAT_MAX, WebCore::TextExtraction::UncertainVisibilityThresholds { }.minimumLegibleFontSize);
}

- (void)setMinimumContrastRatio:(CGFloat)ratio
{
    _minimumContrastRatio = clampThreshold(ratio, 1, 21, WebCore::TextExtraction::UncertainVisibilityThresholds { }.minimumContrastRatio);
}

- (void)setMinimumUnclippedAreaRatio:(CGFloat)ratio
{
    _minimumUnclippedAreaRatio = clampThreshold(ratio, 0, 1, WebCore::TextExtraction::UncertainVisibilityThresholds { }.minimumUnclippedAreaRatio);
}

- (void)setMinimumCanvasAndImageCoverage:(CGFloat)coverage
{
    _minimumCanvasAndImageCoverage = clampThreshold(coverage, 0, 1, defaultMinimumCanvasAndImageCoverage);
}

@end

@implementation _WKTextExtractionConfiguration {
    RetainPtr<_WKJSHandle> _targetNode;
    HashMap<RetainPtr<NSString>, HashMap<RetainPtr<_WKJSHandle>, RetainPtr<NSString>>> _clientNodeAttributes;
    RetainPtr<NSDictionary<NSString *, NSString *>> _replacementStrings;
    RetainPtr<NSArray<_WKJSHandle *>> _nodesToSkip;
    RetainPtr<NSArray<WKFrameInfo *>> _additionalFrames;
    RetainPtr<_WKTextExtractionUncertainVisibilityThresholds> _uncertainVisibilityThresholds;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;

    _dataDetectorTypes = _WKTextExtractionDataDetectorNone;
    _filterOptions = _WKTextExtractionFilterAll;
    _textRecognitionPolicy = _WKTextExtractionTextRecognitionPolicyAllText;
    _includeURLs = YES;
    _includeRects = YES;
    _includeTagName = NO;
    _includeSelectOptions = YES;
    _nodeIdentifierInclusion = _WKTextExtractionNodeIdentifierInclusionInteractive;
    _eventListenerCategories = _WKTextExtractionEventListenerCategoryAll;
    _includeAccessibilityAttributes = YES;
    _includeTextInAutoFilledControls = NO;
    _includeSameOriginSubframes = YES;
    _includeClippedContent = YES;
    _skipNearlyTransparentContent = YES;
    _targetRect = CGRectNull;
    _maxWordsPerParagraph = NSUIntegerMax;
    _maxWordsPerParagraphPolicy = _WKTextExtractionWordLimitPolicyAlways;
    _minimumSimilarityToRecognizedText = defaultMinimumSimilarityToRecognizedText;
    _minimumRecognizedWordRatio = defaultMinimumRecognizedWordRatio;
    return self;
}

+ (instancetype)configurationForVisibleTextOnly
{
    RetainPtr configuration = adoptNS([[self alloc] init]);
    [configuration configureForMinimalOutput];
    [configuration setOutputFormat:_WKTextExtractionOutputFormatPlainText];
    return configuration.autorelease();
}

- (void)configureForMinimalOutput
{
    _outputFormat = _WKTextExtractionOutputFormatPlainText;
    _includeURLs = NO;
    _includeRects = NO;
    _includeTagName = NO;
    _includeSelectOptions = NO;
    _nodeIdentifierInclusion = _WKTextExtractionNodeIdentifierInclusionNone;
    _eventListenerCategories = _WKTextExtractionEventListenerCategoryNone;
    _includeAccessibilityAttributes = NO;
    _includeTextInAutoFilledControls = NO;
    _includeOffscreenPasswordFields = NO;
    _includeSelectOptions = NO;
}

- (_WKTextExtractionUncertainVisibilityThresholds *)uncertainVisibilityThresholds
{
    if (!_uncertainVisibilityThresholds)
        _uncertainVisibilityThresholds = adoptNS([[_WKTextExtractionUncertainVisibilityThresholds alloc] init]);
    return _uncertainVisibilityThresholds.get();
}

- (void)setUncertainVisibilityThresholds:(_WKTextExtractionUncertainVisibilityThresholds *)thresholds
{
    _uncertainVisibilityThresholds = adoptNS([thresholds copy]);
}

- (void)setMinimumSimilarityToRecognizedText:(CGFloat)similarity
{
    _minimumSimilarityToRecognizedText = clampThreshold(similarity, 0, 1, defaultMinimumSimilarityToRecognizedText);
}

- (void)setMinimumRecognizedWordRatio:(CGFloat)ratio
{
    _minimumRecognizedWordRatio = clampThreshold(ratio, 0, CGFLOAT_MAX, defaultMinimumRecognizedWordRatio);
}

- (_WKJSHandle *)targetNode
{
    return _targetNode.get();
}

- (void)setTargetNode:(_WKJSHandle *)targetNode
{
    _targetNode = adoptNS([targetNode copy]);
}

- (WKJSHandle *)targetNodeHandle
{
    return _targetNode.get();
}

- (void)setTargetNodeHandle:(WKJSHandle *)targetNode
{
    _targetNode = adoptNS([targetNode copy]);
}

- (NSArray<_WKJSHandle *> *)nodesToSkip
{
    return _nodesToSkip.get();
}

- (void)setNodesToSkip:(NSArray<_WKJSHandle *> *)nodesToSkip
{
    _nodesToSkip = adoptNS([nodesToSkip copy]);
}

- (NSArray<WKFrameInfo *> *)additionalFrames
{
    return _additionalFrames.get() ?: @[ ];
}

- (void)setAdditionalFrames:(NSArray<WKFrameInfo *> *)frames
{
    _additionalFrames = adoptNS([frames copy]);
}

- (void)addClientAttribute:(NSString *)attributeName value:(NSString *)attributeValue forNode:(_WKJSHandle *)node
{
    _clientNodeAttributes.ensure(RetainPtr { attributeName }, [] {
        return HashMap<RetainPtr<_WKJSHandle>, RetainPtr<NSString>> { };
    }).iterator->value.set(RetainPtr { node }, RetainPtr { attributeValue });
}

- (void)forEachClientNodeAttribute:(void(^)(NSString *attribute, NSString *value, _WKJSHandle *))block
{
    for (auto [attribute, values] : _clientNodeAttributes) {
        for (auto [handle, value] : values)
            block(attribute.get(), value.get(), handle.get());
    }
}

- (NSDictionary<NSString *, NSString *> *)replacementStrings
{
    return _replacementStrings.get();
}

- (void)setReplacementStrings:(NSDictionary<NSString *, NSString *> *)replacementStrings
{
    _replacementStrings = adoptNS([replacementStrings copy]);
}

- (BOOL)includeEventListeners
{
    return _eventListenerCategories != _WKTextExtractionEventListenerCategoryNone;
}

- (void)setIncludeEventListeners:(BOOL)value
{
    _eventListenerCategories = value ? _WKTextExtractionEventListenerCategoryAll : _WKTextExtractionEventListenerCategoryNone;
}

@end

@implementation _WKTextExtractionResult {
    RetainPtr<WKSecurityOrigin> _origin;
    RetainPtr<NSString> _textContent;
    RetainPtr<NSDictionary<NSString *, NSURL *>> _shortenedURLs;
    HashMap<String, Vector<WebKit::ExtractedNodeInfo>> _textToContainerMap;
    __weak WKWebView *_webView;
}

- (instancetype)initWithWebView:(WKWebView *)webView origin:(WKSecurityOrigin *)origin textContent:(NSString *)textContent filteredOutAnyText:(BOOL)filteredOutAnyText shortenedURLs:(NSDictionary<NSString *, NSURL *> *)shortenedURLs textToContainerMap:(HashMap<String, Vector<WebKit::ExtractedNodeInfo>>&&)textToContainerMap
{
    if (self = [super init]) {
        _origin = origin;
        _textContent = textContent;
        _filteredOutAnyText = filteredOutAnyText;
        _shortenedURLs = shortenedURLs;
        _textToContainerMap = WTF::move(textToContainerMap);
        _webView = webView;
    }
    return self;
}

- (std::expected<std::optional<WebKit::ExtractedNodeInfo>, String>)resolveContainerForSearchText:(NSString *)searchText
{
    if (!searchText.length)
        return { std::nullopt };

    Borrow textToContainerMap { _textToContainerMap };
    auto iterator = textToContainerMap->find(searchText);
    if (iterator == textToContainerMap->end())
        return { std::nullopt };

    auto& containers = iterator->value;
    if (containers.isEmpty())
        return { std::nullopt };

    if (containers.size() == 1)
        return { containers.first() };

    std::optional<WebKit::ExtractedNodeInfo> interactiveContainer;
    for (auto& container : borrow(containers)) {
        if (container.interactivity != WebKit::ExtractedNodeInfo::IsInteractive::Yes)
            continue;

        if (interactiveContainer)
            return makeUnexpected(makeString("Multiple interactive matches for '"_s, String { searchText }, "'; use a uid to disambiguate"_s));

        interactiveContainer = container;
    }

    if (interactiveContainer)
        return { *interactiveContainer };

    return makeUnexpected(makeString("Multiple matches for '"_s, String { searchText }, "'; use a uid to disambiguate"_s));
}

- (WKSecurityOrigin *)origin
{
    return _origin.get();
}

- (NSString *)textContent
{
    return _textContent.get();
}

- (NSDictionary<NSString *, NSURL *> *)shortenedURLs
{
    return _shortenedURLs.get();
}

- (void)requestJSHandleForNodeIdentifier:(NSString *)nodeIdentifier searchText:(NSString *)searchText completionHandler:(void (^)(_WKJSHandle *))completionHandler
{
    RetainPtr webView = _webView;
    if (!webView)
        return completionHandler(nil);

    [webView _requestJSHandleForNodeIdentifier:nodeIdentifier searchText:searchText completionHandler:completionHandler];
}

- (void)requestHandleForNodeIdentifier:(nullable NSString *)nodeIdentifier searchText:(nullable NSString *)searchText completionHandler:(void (^)(WKJSHandle * _Nullable))completionHandler
{
    [self requestJSHandleForNodeIdentifier:nodeIdentifier searchText:searchText completionHandler:[completionHandler = makeBlockPtr(completionHandler)] (_WKJSHandle *handle) {
        completionHandler(handle);
    }];
}

- (void)requestContainerJSHandleForNodeIdentifier:(NSString *)nodeIdentifier searchText:(NSString *)searchText completionHandler:(void (^)(_WKJSHandle *))completionHandler
{
    RetainPtr webView = _webView;
    if (!webView)
        return completionHandler(nil);

    [webView _requestContainerJSHandleForNodeIdentifier:nodeIdentifier searchText:searchText completionHandler:completionHandler];
}

- (void)requestContainerHandleForNodeIdentifier:(NSString *)nodeIdentifier searchText:(NSString *)searchText completionHandler:(void (^)(WKJSHandle *))completionHandler
{
    [self requestContainerJSHandleForNodeIdentifier:nodeIdentifier searchText:searchText completionHandler:[completionHandler = makeBlockPtr(completionHandler)] (_WKJSHandle *handle) {
        completionHandler(handle);
    }];
}

- (void)requestContainerJSHandleForSearchTexts:(NSArray<NSString *> *)searchTexts nodeIdentifier:(NSString *)nodeIdentifier completionHandler:(void (^)(_WKJSHandle *))completionHandler
{
    RetainPtr webView = _webView;
    if (!webView)
        return completionHandler(nil);

    [webView _requestContainerJSHandleForSearchTexts:searchTexts nodeIdentifier:nodeIdentifier completionHandler:completionHandler];
}

- (void)requestContainerHandleForSearchTexts:(NSArray<NSString *> *)searchTexts nodeIdentifier:(nullable NSString *)nodeIdentifier completionHandler:(void (^)(WKJSHandle * _Nullable))completionHandler
{
    [self requestContainerJSHandleForSearchTexts:searchTexts nodeIdentifier:nodeIdentifier completionHandler:[completionHandler = makeBlockPtr(completionHandler)] (_WKJSHandle *handle) {
        completionHandler(handle);
    }];
}

- (void)requestFrameInfoForNodeIdentifier:(NSString *)nodeIdentifier completionHandler:(void (^)(WKFrameInfo *))completionHandler
{
    RetainPtr webView = _webView;
    if (!webView)
        return completionHandler(nil);

    [webView _requestFrameInfoForNodeIdentifier:nodeIdentifier completionHandler:completionHandler];
}

@end

@implementation _WKTextExtractionInteraction {
    RetainPtr<NSString> _nodeIdentifier;
    RetainPtr<_WKJSHandle> _elementHandle;
    RetainPtr<NSString> _text;
    RetainPtr<_WKTextExtractionResult> _extractionContext;
}

@synthesize action = _action;
@synthesize replaceAll = _replaceAll;
@synthesize location = _location;
@synthesize hasSetLocation = _hasSetLocation;
@synthesize scrollToVisible = _scrollToVisible;
@synthesize scrollDelta = _scrollDelta;
@synthesize duration = _duration;

- (instancetype)initWithAction:(_WKTextExtractionAction)action
{
    return [self initWithAction:action extractionContext:nil];
}

- (instancetype)initWithAction:(_WKTextExtractionAction)action extractionContext:(_WKTextExtractionResult *)extractionContext
{
    if (!(self = [super init]))
        return nil;

    _location = CGPointZero;
    _action = action;
    _extractionContext = extractionContext;
    return self;
}

- (NSString *)nodeIdentifier
{
    return _nodeIdentifier.get();
}

- (void)setNodeIdentifier:(NSString *)nodeIdentifier
{
    _nodeIdentifier = adoptNS(nodeIdentifier.copy);
}

- (_WKJSHandle *)elementHandle
{
    return _elementHandle.get();
}

- (void)setElementHandle:(_WKJSHandle *)elementHandle
{
    _elementHandle = adoptNS([elementHandle copy]);
}

- (NSString *)text
{
    return _text.get();
}

- (void)setText:(NSString *)text
{
    _text = adoptNS(text.copy);
}

- (void)setLocation:(CGPoint)location
{
    _hasSetLocation = YES;
    _location = location;
}

- (void)debugDescriptionInWebView:(WKWebView *)webView completionHandler:(void (^)(NSString *, NSError *))completionHandler
{
    [webView _describeInteraction:self completionHandler:completionHandler];
}

- (_WKTextExtractionResult *)extractionContext
{
    return _extractionContext.get();
}

@end

@implementation _WKTextExtractionInteractionResult {
    RetainPtr<NSError> _error;
    RetainPtr<NSString> _summary;
    CGRect _interactedElementBounds;
}

- (instancetype)initWithErrorDescription:(NSString *)errorDescription summary:(NSString *)summary interactedElementBounds:(CGRect)interactedElementBounds
{
    if (!(self = [super init]))
        return nil;

    if (errorDescription)
        _error = [NSError errorWithDomain:WKErrorDomain code:WKErrorUnknown userInfo:@{ NSDebugDescriptionErrorKey: errorDescription }];

    _summary = adoptNS([summary copy]);
    _interactedElementBounds = interactedElementBounds;

    return self;
}

- (NSError *)error
{
    return _error.get();
}

- (NSString *)summary
{
    return _summary.get();
}

- (CGRect)interactedElementBounds
{
    return _interactedElementBounds;
}

@end

namespace WebKit {

NSString *nameForTextExtractionAction(_WKTextExtractionAction action)
{
    switch (action) {
    case _WKTextExtractionActionClick:
        return @"Click";
    case _WKTextExtractionActionSelectText:
        return @"SelectText";
    case _WKTextExtractionActionSelectMenuItem:
        return @"SelectMenuItem";
    case _WKTextExtractionActionTextInput:
        return @"TextInput";
    case _WKTextExtractionActionKeyPress:
        return @"KeyPress";
    case _WKTextExtractionActionHighlightText:
        return @"HighlightText";
    case _WKTextExtractionActionScrollBy:
        return @"ScrollBy";
    case _WKTextExtractionActionHover:
        return @"Hover";
    }
    return @"?";
}

RetainPtr<_WKTextExtractionResult> createEmptyTextExtractionResult()
{
    return adoptNS([[_WKTextExtractionResult alloc] initWithWebView:nil origin:nil textContent:@"" filteredOutAnyText:NO shortenedURLs:@{ } textToContainerMap:{ }]);
}

} // namespace WebKit
