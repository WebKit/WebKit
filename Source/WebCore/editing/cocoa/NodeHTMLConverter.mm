/*
 * Copyright (C) 2011-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
#import "NodeHTMLConverter.h"

#import "AccessibilityObject.h"
#import "ArchiveResource.h"
#import "BoundaryPointInlines.h"
#import "CSSColorValue.h"
#import "CSSComputedStyleDeclaration.h"
#import "CSSKeywordValueInlines.h"
#import "CSSPrimitiveValue.h"
#import "CSSSerializationContext.h"
#import "CachedImage.h"
#import "CharacterData.h"
#import "ColorCocoa.h"
#import "ColorMac.h"
#import "CommonAtomStrings.h"
#import "ComposedTreeIterator.h"
#import "ContainerNodeInlines.h"
#import "DocumentLoader.h"
#import "DocumentQuirks.h"
#import "Editing.h"
#import "ElementChildIteratorInlines.h"
#import "ElementInlines.h"
#import "ElementRareData.h"
#import "ElementTraversal.h"
#import "File.h"
#import "FontAttributes.h"
#import "FontCascadeInlines.h"
#import "FrameDestructionObserverInlines.h"
#import "FrameIdentifier.h"
#import "FrameLoader.h"
#import "HTMLAttachmentElement.h"
#import "HTMLConverter.h"
#import "HTMLElement.h"
#import "HTMLFrameElement.h"
#import "HTMLHeadingElement.h"
#import "HTMLIFrameElement.h"
#import "HTMLImageElement.h"
#import "HTMLInputElement.h"
#import "HTMLMetaElement.h"
#import "HTMLNames.h"
#import "HTMLOListElement.h"
#import "HTMLParserIdioms.h"
#import "HTMLTableCellElement.h"
#import "HTMLTextAreaElement.h"
#import "ImageAdapter.h"
#import "LoaderNSURLExtras.h"
#import "LocalFrame.h"
#import "LocalizedStrings.h"
#import "NodeName.h"
#import "RemoteFrame.h"
#import "RenderImage.h"
#import "RenderListItem.h"
#import "RenderTableCellInlines.h"
#import "RenderText.h"
#import "SpaceSplitString.h"
#import "StyleComputedStyle+GettersInlines.h"
#import "StyleExtractor.h"
#import "StylePrimitiveNumericTypes+DeprecatedCSSValueConversion.h"
#import "StyleProperties.h"
#import "StylePropertiesInlines.h"
#import "StyledElement.h"
#import "TextIterator.h"
#import "VisibleSelection.h"
#import "WebContentReader.h"
#import "WebCoreTextAttachment.h"
#import "markup.h"
#import <objc/runtime.h>
#import <pal/cocoa/SPIConstants.h>
#import <pal/spi/cocoa/NSAttributedStringSPI.h>
#import <pal/spi/cocoa/UIFoundationSPI.h>
#import <ranges>
#import <wtf/ASCIICType.h>
#import <wtf/Borrow.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/ParsingUtilities.h>
#import <wtf/text/StringBuilder.h>
#import <wtf/text/StringToIntegerConversion.h>
#import <wtf/unicode/CharacterNames.h>

#if ENABLE(DATA_DETECTION)
#import "DataDetection.h"
#endif

#if ENABLE(MULTI_REPRESENTATION_HEIC)
#import "PlatformNSAdaptiveImageGlyph.h"
#endif

#if PLATFORM(IOS_FAMILY)
#import "UIFoundationSoftLink.h"
#import "WAKAppKitStubs.h"
#import <pal/ios/UIKitSoftLink.h>
#import <pal/spi/ios/UIKitSPI.h>
#endif

using namespace WebCore;
using namespace HTMLNames;

#if PLATFORM(IOS_FAMILY)

enum {
    NSEnterCharacter                = 0x0003,
    NSBackspaceCharacter            = 0x0008,
    NSTabCharacter                  = 0x0009,
    NSNewlineCharacter              = 0x000a,
    NSFormFeedCharacter             = 0x000c,
    NSCarriageReturnCharacter       = 0x000d,
    NSBackTabCharacter              = 0x0019,
    NSDeleteCharacter               = 0x007f,
    NSLineSeparatorCharacter        = 0x2028,
    NSParagraphSeparatorCharacter   = 0x2029,
};

@interface NSTextBlock ()
- (void)setWidth:(CGFloat)val type:(NSTextBlockValueType)type forLayer:(NSTextBlockLayer)layer edge:(NSRectEdge)edge;
- (void)setBorderColor:(UIColor *)color forEdge:(NSRectEdge)edge;
@end

#endif

// Additional control Unicode characters
const unichar WebNextLineCharacter = 0x0085;
const unichar WebThematicBreakCharacter = 0x2E3B; // Horizontal Rule

static const CGFloat defaultFontSize = 12;
static const CGFloat minimumFontSize = 1;

using NodeSet = HashSet<Ref<Node>>;

class HTMLConverterCaches {
    WTF_MAKE_TZONE_ALLOCATED(HTMLConverterCaches);
public:
    String propertyValueForNode(Node&, CSSPropertyID );
    bool floatPropertyValueForNode(Node&, CSSPropertyID, float&);
    Color colorPropertyValueForNode(Node&, CSSPropertyID);

    bool isBlockElement(Element&);
    bool elementHasOwnBackgroundColor(Element&);

    RefPtr<CSSValue> computedStylePropertyForElement(Element&, CSSPropertyID);
    RefPtr<CSSValue> inlineStylePropertyForElement(Element&, CSSPropertyID);

    RefPtr<Node> cacheAncestorsOfStartToBeConverted(const Position&, const Position&);
    NODELETE bool isAncestorsOfStartToBeConverted(Node& node) const { return m_ancestorsUnderCommonAncestor.contains(&node); }

private:
    HashMap<Element*, std::unique_ptr<WebCore::Style::Extractor>> m_computedStyles;
    NodeSet m_ancestorsUnderCommonAncestor;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(HTMLConverterCaches);

@interface NSTextList (WebCoreNSTextListDetails)
+ (NSDictionary *)_standardMarkerAttributesForAttributes:(NSDictionary *)attrs;
@end

@interface NSObject(WebMessageDocumentSimulation)
+ (void)document:(NSObject **)outDocument attachment:(NSTextAttachment **)outAttachment forURL:(NSURL *)url;
@end

static std::optional<bool> presentationIntentHTMLInterchangeEnabledForTesting;

// In a web content process, which uses CFPREFS_DIRECT_MODE, this only sees the default in the global domain, not in the
// app's own domain, and sees changes to it only once the UI process forwards them, which it does while a WKPreferenceObserver is running.
bool WebCore::presentationIntentHTMLInterchangeEnabled()
{
    if (presentationIntentHTMLInterchangeEnabledForTesting)
        return *presentationIntentHTMLInterchangeEnabledForTesting;
    // On unless the default is explicitly set to NO.
    RetainPtr value = dynamic_objc_cast<NSNumber>([[NSUserDefaults standardUserDefaults] objectForKey:@"__NSPresentationIntentHTMLInterchange"]);
    return !value || [value boolValue];
}

class HTMLConverter {
public:
    explicit HTMLConverter(const SimpleRange&, IgnoreUserSelectNone, MarkRemoteFrameContentPositions);
    ~HTMLConverter();

    AttributedString convert();

private:
    Position m_start;
    Position m_end;
    SingleThreadWeakPtr<DocumentLoader> m_dataSource;
    const MarkRemoteFrameContentPositions m_markRemoteFrameContentPositions;

    HashMap<Ref<Element>, RetainPtr<NSDictionary>> m_attributesForElements;
    HashMap<RetainPtr<CFTypeRef>, Ref<Element>> m_textTableFooters;
    HashMap<Ref<Element>, RetainPtr<NSDictionary>> m_aggregatedAttributesForElements;
    HashMap<Ref<Element>, RetainPtr<NSPresentationIntent>> m_presentationIntentsForElements;
    HashMap<Ref<Element>, NSInlinePresentationIntent> m_inlinePresentationIntentsForElements;

    UserSelectNoneStateCache m_userSelectNoneStateCache;
    bool m_ignoreUserSelectNoneContent { false };
    const bool m_readsAllPresentationIntents;
    NSInteger m_lastPresentationIntentIdentity { 0 };

    RetainPtr<NSMutableAttributedString> _attrStr;
    RetainPtr<NSMutableDictionary> _documentAttrs;
    RetainPtr<NSPresentationIntent> _topPresentationIntent;
    NSInteger _topPresentationIntentIdentity;
    RetainPtr<NSMutableArray> _textLists;
    RetainPtr<NSMutableArray> _textBlocks;
    RetainPtr<NSMutableArray> _textTables;
    RetainPtr<NSMutableArray> _textTableSpacings;
    RetainPtr<NSMutableArray> _textTablePaddings;
    RetainPtr<NSMutableArray> _textTableRows;
    RetainPtr<NSMutableArray> _textTableRowArrays;
    RetainPtr<NSMutableArray> _textTableRowBackgroundColors;
    RetainPtr<NSMutableDictionary> _fontCache;
    RetainPtr<NSMutableArray> _writingDirectionArray;

    CGFloat _defaultTabInterval;
    NSUInteger _domRangeStartIndex;
    NSInteger _quoteLevel;

    std::unique_ptr<HTMLConverterCaches> _caches;

    struct {
        unsigned int isSoft:1;
        unsigned int reachedStart:1;
        unsigned int reachedEnd:1;
        unsigned int hasTrailingNewline:1;
        unsigned int pad:26;
    } _flags;

    RetainPtr<PlatformColor> _colorForElement(Element&, CSSPropertyID);

    void _traverseNode(Node&, unsigned depth, bool embedded);
    void _traverseFooterNode(Element&, unsigned depth);

    NSDictionary *computedAttributesForElement(Element&);
    NSDictionary *attributesForElement(Element&);
    RetainPtr<NSDictionary> aggregatedAttributesForAncestors(CharacterData&);
    RetainPtr<NSDictionary> aggregatedAttributesForElementAndItsAncestors(Element&);

    RefPtr<Element> _blockLevelElementForNode(Node*);

#if ENABLE(MULTI_REPRESENTATION_HEIC)
    BOOL _addMultiRepresentationHEICAttachmentForImageElement(HTMLImageElement&);
#endif

    void _newParagraphForElement(Element&, NSString *tag, BOOL flag, BOOL suppressTrailingSpace);
    void _newLineForElement(Element&);
    void _newTabForElement(Element&);
    BOOL _addAttachmentForElement(Element&, NSURL *url, BOOL needsParagraph, BOOL usePlaceholder);
    void _addRemoteFrameMarker(FrameIdentifier);
    void _addQuoteForElement(Element&, BOOL opening, NSInteger level);
    void _addValue(NSString *value, Element&);
    void _fillInBlock(NSTextBlock *block, Element&, PlatformColor *backgroundColor, CGFloat extraMargin, CGFloat extraPadding, BOOL isTable);
    void _enterBlockquote();
    void _exitBlockquote();
    RetainPtr<NSPresentationIntent> _createPresentationIntentForElement(Element&, NSPresentationIntent *parentIntent);
    RetainPtr<NSPresentationIntent> _presentationIntentForElement(Element&);
    NSInlinePresentationIntent _inlinePresentationIntentForElement(Element&);

    BOOL _enterElement(Element&, BOOL embedded);
    BOOL _processElement(Element&, NSInteger depth);
    void _exitElement(Element&, NSInteger depth, NSUInteger startIndex);

    void _processHeadElement(Element&);
    void _processMetaElementWithName(NSString *name, NSString *content);

    void _addLinkForElement(Element&, NSRange);
    void _addTableForElement(Element* tableElement);
    void _addTableCellForElement(Element* tableCellElement);
    void _addMarkersToList(NSTextList *, NSRange, NSPresentationIntent *listIntent);
    void _processText(Text&);
    void _adjustTrailingNewline();
};

HTMLConverter::HTMLConverter(const SimpleRange& range, IgnoreUserSelectNone treatment, MarkRemoteFrameContentPositions markRemoteFrameContentPositions)
    : m_start(makeContainerOffsetPosition(range.start))
    , m_end(makeContainerOffsetPosition(range.end))
    , m_markRemoteFrameContentPositions(markRemoteFrameContentPositions)
    , m_userSelectNoneStateCache(ComposedTree)
    , m_ignoreUserSelectNoneContent(treatment == IgnoreUserSelectNone::Yes && !protect(range.start.document())->quirks().needsToCopyUserSelectNoneQuirk())
    , m_readsAllPresentationIntents(presentationIntentHTMLInterchangeEnabled())
{
    _attrStr = adoptNS([[NSMutableAttributedString alloc] init]);
    _documentAttrs = adoptNS([[NSMutableDictionary alloc] init]);
    _topPresentationIntent = nil;
    _topPresentationIntentIdentity = 0;
    _textLists = adoptNS([[NSMutableArray alloc] init]);
    _textBlocks = adoptNS([[NSMutableArray alloc] init]);
    _textTables = adoptNS([[NSMutableArray alloc] init]);
    _textTableSpacings = adoptNS([[NSMutableArray alloc] init]);
    _textTablePaddings = adoptNS([[NSMutableArray alloc] init]);
    _textTableRows = adoptNS([[NSMutableArray alloc] init]);
    _textTableRowArrays = adoptNS([[NSMutableArray alloc] init]);
    _textTableRowBackgroundColors = adoptNS([[NSMutableArray alloc] init]);
    _fontCache = adoptNS([[NSMutableDictionary alloc] init]);
    _writingDirectionArray = adoptNS([[NSMutableArray alloc] init]);

    _defaultTabInterval = 36;
    _domRangeStartIndex = 0;
    _quoteLevel = 0;

    _flags.isSoft = false;
    _flags.reachedStart = false;
    _flags.reachedEnd = false;

    _caches = makeUnique<HTMLConverterCaches>();
}

HTMLConverter::~HTMLConverter() = default;

AttributedString HTMLConverter::convert()
{
    if (m_start > m_end)
        return { };

    RefPtr commonAncestorContainer = _caches->cacheAncestorsOfStartToBeConverted(m_start, m_end);
    ASSERT(commonAncestorContainer);

    m_dataSource = commonAncestorContainer->document().frame()->loader().documentLoader();

    RefPtr document = commonAncestorContainer->document();
    if (RefPtr body = document->bodyOrFrameset()) {
        if (auto backgroundColor = _colorForElement(*body, CSSPropertyID::BackgroundColor))
            [_documentAttrs setObject:backgroundColor.get() forKey:NSBackgroundColorDocumentAttribute];
    }

    _domRangeStartIndex = 0;
    _traverseNode(*commonAncestorContainer, 0, false /* embedded */);
    if (_domRangeStartIndex > 0 && _domRangeStartIndex <= [_attrStr length])
        [_attrStr deleteCharactersInRange:NSMakeRange(0, _domRangeStartIndex)];

    return AttributedString::fromNSAttributedStringAndDocumentAttributes(WTF::move(_attrStr), WTF::move(_documentAttrs));
}

#if !PLATFORM(IOS_FAMILY)
static RetainPtr<NSFileWrapper> fileWrapperForURL(DocumentLoader* dataSource, NSURL *URL)
{
    if ([URL isFileURL])
        return adoptNS([[NSFileWrapper alloc] initWithURL:[URL URLByResolvingSymlinksInPath] options:0 error:nullptr]);

    if (dataSource) {
        if (RefPtr<ArchiveResource> resource = dataSource->subresource(URL)) {
            RetainPtr wrapper = adoptNS([[NSFileWrapper alloc] initRegularFileWithContents:protect(resource->data())->makeContiguous()->createNSData().get()]);
            RetainPtr filename = resource->response().suggestedFilename().createNSString();
            if (!filename || ![filename length])
                filename = suggestedFilenameWithMIMEType(resource->url().createNSURL().get(), resource->mimeType());
            [wrapper setPreferredFilename:filename.get()];
            return wrapper;
        }
    }

    RetainPtr cachedResponse = [[NSURLCache sharedURLCache] cachedResponseForRequest:adoptNS([[NSMutableURLRequest alloc] initWithURL:URL]).get()];
    if (cachedResponse) {
        auto wrapper = adoptNS([[NSFileWrapper alloc] initRegularFileWithContents:[cachedResponse.get() data]]);
        [wrapper setPreferredFilename:[[cachedResponse.get() response] suggestedFilename]];
        return wrapper;
    }

    return nil;
}
#endif // !PLATFORM(IOS_FAMILY)

static PlatformFont *_fontForNameAndSize(NSString *fontName, CGFloat size, NSMutableDictionary *cache)
{
    RetainPtr font = [cache objectForKey:fontName];
#if PLATFORM(IOS_FAMILY)
    if (font)
        return [font.get() fontWithSize:size];

    font = [PlatformFontClass fontWithName:fontName size:size];
#else
    NSFontManager *fontManager = [NSFontManager sharedFontManager];
    if (font) {
        font = [fontManager convertFont:checked_objc_cast<NSFont>(font.get()) toSize:size];
        return font.autorelease();
    }
    font = [fontManager fontWithFamily:fontName traits:0 weight:0 size:size];
#endif
    if (!font) {
#if PLATFORM(IOS_FAMILY)
        NSArray *availableFamilyNames = [PlatformFontClass familyNames];
#else
        NSArray *availableFamilyNames = [fontManager availableFontFamilies];
#endif
        NSRange dividingRange;
        NSRange dividingSpaceRange = [fontName rangeOfString:@" " options:NSBackwardsSearch];
        NSRange dividingDashRange = [fontName rangeOfString:@"-" options:NSBackwardsSearch];
        dividingRange = (0 < dividingSpaceRange.length && 0 < dividingDashRange.length) ? (dividingSpaceRange.location > dividingDashRange.location ? dividingSpaceRange : dividingDashRange) : (0 < dividingSpaceRange.length ? dividingSpaceRange : dividingDashRange);

        while (dividingRange.length > 0) {
            NSString *familyName = [fontName substringToIndex:dividingRange.location];
            if ([availableFamilyNames containsObject:familyName]) {
#if PLATFORM(IOS_FAMILY)
                NSString *faceName = [fontName substringFromIndex:(dividingRange.location + dividingRange.length)];
                NSArray *familyMemberFaceNames = [PlatformFontClass fontNamesForFamilyName:familyName];
                // FIXME: Remove the suppression once https://github.com/llvm/llvm-project/pull/230818 is deployed (rdar://189710680).
                for (SUPPRESS_UNRETAINED_LOCAL NSString *familyMemberFaceName in familyMemberFaceNames) {
                    if ([familyMemberFaceName compare:faceName options:NSCaseInsensitiveSearch] == NSOrderedSame) {
                        font = [PlatformFontClass fontWithName:familyMemberFaceName size:size];
                        break;
                    }
                }
                if (!font && [familyMemberFaceNames count])
                    font = [PlatformFontClass fontWithName:familyName size:size];
#else
                RetainPtr<NSArray> familyMemberArray;
                NSString *faceName = [fontName substringFromIndex:(dividingRange.location + dividingRange.length)];
                NSArray *familyMemberArrays = [fontManager availableMembersOfFontFamily:familyName];
                NSEnumerator *familyMemberArraysEnum = [familyMemberArrays objectEnumerator];
                while ((familyMemberArray = checked_objc_cast<NSArray>([familyMemberArraysEnum nextObject]))) {
                    NSString *familyMemberFaceName = [familyMemberArray objectAtIndex:1];
                    if ([familyMemberFaceName compare:faceName options:NSCaseInsensitiveSearch] == NSOrderedSame) {
                        NSFontTraitMask traits = [[familyMemberArray objectAtIndex:3] integerValue];
                        NSInteger weight = [[familyMemberArray objectAtIndex:2] integerValue];
                        font = [fontManager fontWithFamily:familyName traits:traits weight:weight size:size];
                        break;
                    }
                }
                if (!font) {
                    if (0 < [familyMemberArrays count]) {
                        NSArray *familyMemberArray = [familyMemberArrays objectAtIndex:0];
                        NSFontTraitMask traits = [[familyMemberArray objectAtIndex:3] integerValue];
                        NSInteger weight = [[familyMemberArray objectAtIndex:2] integerValue];
                        font = [fontManager fontWithFamily:familyName traits:traits weight:weight size:size];
                    }
                }
#endif
                break;
            } else {
                dividingSpaceRange = [familyName rangeOfString:@" " options:NSBackwardsSearch];
                dividingDashRange = [familyName rangeOfString:@"-" options:NSBackwardsSearch];
                dividingRange = (0 < dividingSpaceRange.length && 0 < dividingDashRange.length) ? (dividingSpaceRange.location > dividingDashRange.location ? dividingSpaceRange : dividingDashRange) : (0 < dividingSpaceRange.length ? dividingSpaceRange : dividingDashRange);
            }
        }
    }
#if PLATFORM(IOS_FAMILY)
    if (!font)
        font = [PlatformFontClass systemFontOfSize:size];
#else
    if (!font)
        font = [NSFont fontWithName:@"Times" size:size];
    if (!font)
        font = [NSFont userFontOfSize:size];
    if (!font)
        font = [fontManager convertFont:protect(WebDefaultFont()) toSize:size];
    if (!font)
        font = WebDefaultFont();
#endif
    [cache setObject:font.get() forKey:fontName];

    return font.autorelease();
}

static NSParagraphStyle *defaultParagraphStyle()
{
    static NeverDestroyed style = [] {
        auto style = adoptNS([[PlatformNSParagraphStyle defaultParagraphStyle] mutableCopy]);
        [style setDefaultTabInterval:36];
        [style setTabStops:@[]];
        return style;
    }();
    return style.get().get();
}

RefPtr<CSSValue> HTMLConverterCaches::computedStylePropertyForElement(Element& element, CSSPropertyID propertyId)
{
    if (propertyId == CSSPropertyID::Invalid)
        return nullptr;

    auto result = m_computedStyles.add(&element, nullptr);
    if (result.isNewEntry)
        result.iterator->value = makeUnique<WebCore::Style::Extractor>(&element, true);
    auto& computedStyle = *result.iterator->value;
    return computedStyle.propertyValue(propertyId);
}

RefPtr<CSSValue> HTMLConverterCaches::inlineStylePropertyForElement(Element& element, CSSPropertyID propertyId)
{
    if (propertyId == CSSPropertyID::Invalid)
        return nullptr;

    RefPtr styledElement = dynamicDowncast<StyledElement>(element);
    if (!styledElement)
        return nullptr;

    RefPtr properties = styledElement->inlineStyle();
    if (!properties)
        return nullptr;
    return properties->getPropertyCSSValue(propertyId);
}

static std::optional<String> stringFromCSSValue(CSSValue& value)
{
    if (value.isValueList() || value.isAppleColorFilterValue() || value.isFilterValue() || value.isTextShadowPropertyValue() || value.isBoxShadowPropertyValue() || value.isURL() || value.isKeywordValue() || value.isStringValue())
        return value.cssText(CSS::defaultSerializationContext());

    return std::nullopt;
}

String HTMLConverterCaches::propertyValueForNode(Node& node, CSSPropertyID propertyId)
{
    using namespace ElementNames;

    RefPtr element = dynamicDowncast<Element>(node);
    if (!element) {
        if (RefPtr parent = node.parentInComposedTree())
            return propertyValueForNode(*parent, propertyId);
        return String();
    }

    bool inherit = false;
    if (RefPtr value = computedStylePropertyForElement(*element, propertyId)) {
        if (auto result = stringFromCSSValue(*value))
            return *result;
    }

    if (RefPtr value = inlineStylePropertyForElement(*element, propertyId)) {
        if (isValueID(*value, CSSValueID::Inherit))
            inherit = true;
        else if (auto result = stringFromCSSValue(*value))
            return *result;
    }

    switch (propertyId) {
    case CSSPropertyID::Display:
        switch (element->elementName()) {
        case HTML::head:
        case HTML::script:
        case HTML::applet:
        case HTML::noframes:
            return noneAtom();
        case HTML::address:
        case HTML::blockquote:
        case HTML::body:
        case HTML::center:
        case HTML::dd:
        case HTML::dir:
        case HTML::div:
        case HTML::dl:
        case HTML::dt:
        case HTML::fieldset:
        case HTML::form:
        case HTML::frame:
        case HTML::frameset:
        case HTML::hr:
        case HTML::html:
        case HTML::h1:
        case HTML::h2:
        case HTML::h3:
        case HTML::h4:
        case HTML::h5:
        case HTML::h6:
        case HTML::iframe:
        case HTML::menu:
        case HTML::noscript:
        case HTML::ol:
        case HTML::p:
        case HTML::pre:
        case HTML::ul:
            return "block"_s;
        case HTML::li:
            return "list-item"_s;
        case HTML::table:
            return "table"_s;
        case HTML::tr:
            return "table-row"_s;
        case HTML::th:
        case HTML::td:
            return "table-cell"_s;
        case HTML::thead:
            return "table-header-group"_s;
        case HTML::tbody:
            return "table-row-group"_s;
        case HTML::tfoot:
            return "table-footer-group"_s;
        case HTML::col:
            return "table-column"_s;
        case HTML::colgroup:
            return "table-column-group"_s;
        case HTML::caption:
            return "table-caption"_s;
        default:
            break;
        }
        break;
    case CSSPropertyID::WhiteSpace:
        if (element->hasTagName(preTag))
            return "pre"_s;
        inherit = true;
        break;
    case CSSPropertyID::FontStyle:
        if (element->hasTagName(iTag) || element->hasTagName(citeTag) || element->hasTagName(emTag) || element->hasTagName(varTag) || element->hasTagName(addressTag))
            return "italic"_s;
        inherit = true;
        break;
    case CSSPropertyID::FontWeight:
        if (element->hasTagName(bTag) || element->hasTagName(strongTag) || element->hasTagName(thTag))
            return "bolder"_s;
        inherit = true;
        break;
    case CSSPropertyID::TextDecorationLine:
        switch (element->elementName()) {
        case HTML::u:
        case HTML::ins:
            return "underline"_s;
        case HTML::s:
        case HTML::strike:
        case HTML::del:
            return "line-through"_s;
        default:
            break;
        }
        inherit = true; // FIXME: This is not strictly correct
        break;
    case CSSPropertyID::TextAlign:
        if (element->hasTagName(centerTag) || element->hasTagName(captionTag) || element->hasTagName(thTag))
            return "center"_s;
        inherit = true;
        break;
    case CSSPropertyID::VerticalAlign:
        switch (element->elementName()) {
        case HTML::sup:
            return "super"_s;
        case HTML::sub:
            return "sub"_s;
        case HTML::thead:
        case HTML::tbody:
        case HTML::tfoot:
            return "middle"_s;
        case HTML::tr:
        case HTML::th:
        case HTML::td:
            inherit = true;
            break;
        default:
            break;
        }
        break;
    // With 'vertical-align' as the CSS Inline 3 shorthand, sub and super are read from 'baseline-shift'.
    case CSSPropertyID::BaselineShift:
        switch (element->elementName()) {
        case HTML::sup:
            return "super"_s;
        case HTML::sub:
            return "sub"_s;
        default:
            break;
        }
        break;
    case CSSPropertyID::FontFamily:
    case CSSPropertyID::FontVariantCaps:
    case CSSPropertyID::TextTransform:
    case CSSPropertyID::TextShadow:
    case CSSPropertyID::Visibility:
    case CSSPropertyID::BorderCollapse:
    case CSSPropertyID::EmptyCells:
    case CSSPropertyID::WordSpacing:
    case CSSPropertyID::ListStyleType:
    case CSSPropertyID::Direction:
        inherit = true; // FIXME: Let classes in the css component figure this out.
        break;
    default:
        break;
    }

    if (inherit) {
        if (RefPtr parent = node.parentInComposedTree())
            return propertyValueForNode(*parent, propertyId);
    }

    return String();
}

static inline bool floatValueFromPrimitiveValue(CSSPrimitiveValue& primitiveValue, float& result)
{
    if (primitiveValue.isFontIndependentLength()) {
        result = WebCore::Style::deprecatedToStyleFromCSSValue<WebCore::Style::Length<CSS::All, float>>(primitiveValue)->resolveZoom(WebCore::Style::ZoomFactor::none());
        return true;
    }
    return false;
}

bool HTMLConverterCaches::floatPropertyValueForNode(Node& node, CSSPropertyID propertyId, float& result)
{
    RefPtr element = dynamicDowncast<Element>(node);
    if (!element) {
        if (RefPtr parent = node.parentInComposedTree())
            return floatPropertyValueForNode(*parent, propertyId, result);
        return false;
    }

    if (RefPtr value = computedStylePropertyForElement(*element, propertyId)) {
        if (RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(*value); primitiveValue && floatValueFromPrimitiveValue(*primitiveValue, result))
            return true;
    }

    bool inherit = false;
    if (RefPtr value = inlineStylePropertyForElement(*element, propertyId)) {
        if (RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(*value); primitiveValue && floatValueFromPrimitiveValue(*primitiveValue, result))
            return true;
        if (isValueID(*value, CSSValueID::Inherit))
            inherit = true;
    }

    switch (propertyId) {
    case CSSPropertyID::TextIndent:
    case CSSPropertyID::LetterSpacing:
    case CSSPropertyID::WordSpacing:
    case CSSPropertyID::LineHeight:
    case CSSPropertyID::Widows:
    case CSSPropertyID::Orphans:
        inherit = true;
        break;
    default:
        break;
    }

    if (inherit) {
        if (RefPtr parent = node.parentInComposedTree())
            return floatPropertyValueForNode(*parent, propertyId, result);
    }

    return false;
}

static inline NSShadow *_shadowForShadowStyle(NSString *shadowStyle)
{
    RetainPtr<NSShadow> shadow;
    NSUInteger shadowStyleLength = [shadowStyle length];
    NSRange openParenRange = [shadowStyle rangeOfString:@"("];
    NSRange closeParenRange = [shadowStyle rangeOfString:@")"];
    NSRange firstRange = NSMakeRange(NSNotFound, 0);
    NSRange secondRange = NSMakeRange(NSNotFound, 0);
    NSRange thirdRange = NSMakeRange(NSNotFound, 0);
    NSRange spaceRange;
    if (openParenRange.length > 0 && closeParenRange.length > 0 && NSMaxRange(openParenRange) < closeParenRange.location) {
        NSArray *components = [[shadowStyle substringWithRange:NSMakeRange(NSMaxRange(openParenRange), closeParenRange.location - NSMaxRange(openParenRange))] componentsSeparatedByString:@","];
        if ([components count] >= 3) {
            CGFloat red = [[components objectAtIndex:0] floatValue] / 255;
            CGFloat green = [[components objectAtIndex:1] floatValue] / 255;
            CGFloat blue = [[components objectAtIndex:2] floatValue] / 255;
            CGFloat alpha = ([components count] >= 4) ? [[components objectAtIndex:3] floatValue] / 255 : 1;
#if PLATFORM(MAC)
            RetainPtr<PlatformColor> shadowColor = [NSColor colorWithCalibratedRed:red green:green blue:blue alpha:alpha];
#else
            RetainPtr shadowColor = checked_objc_cast<PlatformColor>([PlatformColorClass colorWithRed:red green:green blue:blue alpha:alpha]);
#endif
            NSSize shadowOffset;
            CGFloat shadowBlurRadius;
            firstRange = [shadowStyle rangeOfString:@"px"];
            if (firstRange.length > 0 && NSMaxRange(firstRange) < shadowStyleLength)
                secondRange = [shadowStyle rangeOfString:@"px" options:0 range:NSMakeRange(NSMaxRange(firstRange), shadowStyleLength - NSMaxRange(firstRange))];
            if (secondRange.length > 0 && NSMaxRange(secondRange) < shadowStyleLength)
                thirdRange = [shadowStyle rangeOfString:@"px" options:0 range:NSMakeRange(NSMaxRange(secondRange), shadowStyleLength - NSMaxRange(secondRange))];
            if (firstRange.location > 0 && firstRange.length > 0 && secondRange.length > 0 && thirdRange.length > 0) {
                spaceRange = [shadowStyle rangeOfString:@" " options:NSBackwardsSearch range:NSMakeRange(0, firstRange.location)];
                if (spaceRange.length == 0)
                    spaceRange = NSMakeRange(0, 0);
                shadowOffset.width = [[shadowStyle substringWithRange:NSMakeRange(NSMaxRange(spaceRange), firstRange.location - NSMaxRange(spaceRange))] floatValue];
                spaceRange = [shadowStyle rangeOfString:@" " options:NSBackwardsSearch range:NSMakeRange(0, secondRange.location)];
                if (!spaceRange.length)
                    spaceRange = NSMakeRange(0, 0);
                CGFloat shadowHeight = [[shadowStyle substringWithRange:NSMakeRange(NSMaxRange(spaceRange), secondRange.location - NSMaxRange(spaceRange))] floatValue];
                // I don't know why we have this difference between the two platforms.
#if PLATFORM(IOS_FAMILY)
                shadowOffset.height = shadowHeight;
#else
                shadowOffset.height = -shadowHeight;
#endif
                spaceRange = [shadowStyle rangeOfString:@" " options:NSBackwardsSearch range:NSMakeRange(0, thirdRange.location)];
                if (!spaceRange.length)
                    spaceRange = NSMakeRange(0, 0);
                shadowBlurRadius = [[shadowStyle substringWithRange:NSMakeRange(NSMaxRange(spaceRange), thirdRange.location - NSMaxRange(spaceRange))] floatValue];
                shadow = adoptNS([(NSShadow *)[PlatformNSShadow alloc] init]);
                [shadow setShadowColor:shadowColor];
                [shadow setShadowOffset:shadowOffset];
                [shadow setShadowBlurRadius:shadowBlurRadius];
            }
        }
    }
    return shadow.autorelease();
}

bool HTMLConverterCaches::isBlockElement(Element& element)
{
    String displayValue = propertyValueForNode(element, CSSPropertyID::Display);
    if (displayValue == "block"_s || displayValue == "list-item"_s || displayValue.startsWith("table"_s))
        return true;
    String floatValue = propertyValueForNode(element, CSSPropertyID::Float);
    if (floatValue == "left"_s || floatValue == "right"_s)
        return true;
    return false;
}

bool HTMLConverterCaches::elementHasOwnBackgroundColor(Element& element)
{
    if (!isBlockElement(element))
        return false;
    // In the text system, text blocks (table elements) and documents (body elements)
    // have their own background colors, which should not be inherited.
    return element.hasTagName(htmlTag) || element.hasTagName(bodyTag) || propertyValueForNode(element, CSSPropertyID::Display).startsWith("table"_s);
}

RefPtr<Element> HTMLConverter::_blockLevelElementForNode(Node* node)
{
    RefPtr element = dynamicDowncast<Element>(node);
    if (!element)
        element = node->parentElement();
    if (element && !_caches->isBlockElement(*element))
        element = _blockLevelElementForNode(protect(element->parentInComposedTree()));
    return element;
}

static Color normalizedColor(Color color, bool ignoreDefaultColor, Element& element)
{
    if (!ignoreDefaultColor)
        return color;

    bool useDarkAppearance = protect(element.document())->useDarkAppearance(protect(element.existingComputedStyle()));
    if (useDarkAppearance && Color::isWhiteColor(color))
        return Color();

    if (!useDarkAppearance && Color::isBlackColor(color))
        return Color();

    return color;
}

Color HTMLConverterCaches::colorPropertyValueForNode(Node& node, CSSPropertyID propertyId)
{
    RefPtr element = dynamicDowncast<Element>(node);
    if (!element) {
        if (RefPtr parent = node.parentInComposedTree())
            return colorPropertyValueForNode(*parent, propertyId);
        return Color();
    }

    bool ignoreDefaultColor = propertyId == CSSPropertyID::Color;

    if (auto value = computedStylePropertyForElement(*element, propertyId); value && value->isColor())
        return normalizedColor(CSSColorValue::absoluteColor(*value), ignoreDefaultColor, *element);

    bool inherit = false;
    if (auto value = inlineStylePropertyForElement(*element, propertyId)) {
        if (value->isColor())
            return normalizedColor(CSSColorValue::absoluteColor(*value), ignoreDefaultColor, *element);
        if (isValueID(*value, CSSValueID::Inherit))
            inherit = true;
    }

    switch (propertyId) {
    case CSSPropertyID::Color:
        inherit = true;
        break;
    case CSSPropertyID::BackgroundColor:
        if (!elementHasOwnBackgroundColor(*element)) {
            if (RefPtr parentElement = node.parentElement()) {
                if (!elementHasOwnBackgroundColor(*parentElement))
                    inherit = true;
            }
        }
        break;
    default:
        break;
    }

    if (inherit) {
        if (RefPtr parent = node.parentInComposedTree())
            return colorPropertyValueForNode(*parent, propertyId);
    }

    return Color();
}

RetainPtr<PlatformColor> HTMLConverter::_colorForElement(Element& element, CSSPropertyID propertyId)
{
    Color result = _caches->colorPropertyValueForNode(element, propertyId);
    if (!result.isValid())
        return nil;
    auto platformResult = cocoaColor(result);
    if ([[PlatformColorClass clearColor] isEqual:platformResult.get()] || !result.isVisible())
        return nil;
    return platformResult;
}

static PlatformFont *_font(Element& element)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return nil;
    Ref primaryFont = renderer->style().fontCascade().primaryFont();
    if (primaryFont->attributes().origin == FontOrigin::Remote)
        return [PlatformFontClass systemFontOfSize:defaultFontSize];
    return (__bridge PlatformFont *)primaryFont->ctFont();
}

NSDictionary *HTMLConverter::computedAttributesForElement(Element& element)
{
    NSMutableDictionary *attrs = [NSMutableDictionary dictionary];
#if !PLATFORM(IOS_FAMILY)
    NSFontManager *fontManager = [NSFontManager sharedFontManager];
#endif

    RetainPtr<PlatformFont> font;
    RetainPtr actualFont = _font(element);
    auto foregroundColor = _colorForElement(element, CSSPropertyID::Color);
    auto backgroundColor = _colorForElement(element, CSSPropertyID::BackgroundColor);
    auto strokeColor = _colorForElement(element, CSSPropertyID::WebkitTextStrokeColor);

    float fontSize = 0;
    if (!_caches->floatPropertyValueForNode(element, CSSPropertyID::FontSize, fontSize) || fontSize <= 0.0)
        fontSize = defaultFontSize;
    if (fontSize < minimumFontSize)
        fontSize = minimumFontSize;
    if (std::abs(floor(2.0 * fontSize + 0.5) / 2.0 - fontSize) < 0.05)
        fontSize = floor(2.0 * fontSize + 0.5) / 2;
    else if (std::abs(floor(10.0 * fontSize + 0.5) / 10.0 - fontSize) < 0.005)
        fontSize = floor(10.0 * fontSize + 0.5) / 10;

    if (fontSize <= 0.0)
        fontSize = defaultFontSize;

#if PLATFORM(IOS_FAMILY)
    if (actualFont)
        font = [actualFont fontWithSize:fontSize];
#else
    if (actualFont)
        font = [fontManager convertFont:actualFont toSize:fontSize];
#endif
    if (!font) {
        String fontName = _caches->propertyValueForNode(element, CSSPropertyID::FontFamily);
        if (fontName.length())
            font = _fontForNameAndSize(fontName.convertToASCIILowercase().createNSString().get(), fontSize, _fontCache.get());
        if (!font)
            font = [PlatformFontClass fontWithName:@"Times" size:fontSize];

        String fontStyle = _caches->propertyValueForNode(element, CSSPropertyID::FontStyle);
        if (fontStyle == "italic"_s || fontStyle == "oblique"_s) {
            RetainPtr originalFont = font;
#if PLATFORM(IOS_FAMILY)
            font = [PlatformFontClass fontWithFamilyName:[font familyName] traits:UIFontTraitItalic size:[font pointSize]];
#else
            font = [fontManager convertFont:font toHaveTrait:NSItalicFontMask];
#endif
            if (!font)
                font = originalFont;
        }

        String fontWeight = _caches->propertyValueForNode(element, CSSPropertyID::FontWeight);
        if (fontWeight.startsWith("bold"_s) || parseIntegerAllowingTrailingJunk<int>(fontWeight).value_or(0) >= 700) {
            // ??? handle weight properly using NSFontManager
            RetainPtr originalFont = font;
#if PLATFORM(IOS_FAMILY)
            font = [PlatformFontClass fontWithFamilyName:[font familyName] traits:UIFontTraitBold size:[font pointSize]];
#else
            font = [fontManager convertFont:font toHaveTrait:NSBoldFontMask];
#endif
            if (!font)
                font = originalFont;
        }
#if !PLATFORM(IOS_FAMILY) // IJB: No small caps support on iOS
        if (_caches->propertyValueForNode(element, CSSPropertyID::FontVariantCaps) == "small-caps"_s) {
            // ??? synthesize small-caps if [font isEqual:originalFont]
            RetainPtr originalFont = font;
            font = [fontManager convertFont:font toHaveTrait:NSSmallCapsFontMask];
            if (!font)
                font = originalFont;
        }
#endif
    }
    if (font)
        [attrs setObject:font forKey:NSFontAttributeName];
    if (foregroundColor)
        [attrs setObject:foregroundColor.get() forKey:NSForegroundColorAttributeName];
    if (backgroundColor && !_caches->elementHasOwnBackgroundColor(element))
        [attrs setObject:backgroundColor.get() forKey:NSBackgroundColorAttributeName];

    float strokeWidth = 0.0;
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::WebkitTextStrokeWidth, strokeWidth)) {
        float textStrokeWidth = strokeWidth / ([font pointSize] * 0.01);
        [attrs setObject:@(textStrokeWidth) forKey:NSStrokeWidthAttributeName];
    }
    if (strokeColor)
        [attrs setObject:strokeColor.get() forKey:NSStrokeColorAttributeName];

    String fontKerning = _caches->propertyValueForNode(element, CSSPropertyID::FontKerning);
    String letterSpacing = _caches->propertyValueForNode(element, CSSPropertyID::LetterSpacing);
    if (fontKerning.length() || letterSpacing.length()) {
        if (fontKerning == noneAtom())
            [attrs setObject:@0.0 forKey:NSKernAttributeName];
        else {
            double kernVal = letterSpacing.length() ? letterSpacing.toDouble() : 0.0;
            if (std::abs(kernVal - 0) < FLT_EPSILON)
                [attrs setObject:@0.0 forKey:NSKernAttributeName]; // auto and normal, the other possible values, are both "kerning enabled"
            else
                [attrs setObject:@(kernVal) forKey:NSKernAttributeName];
        }
    }

    String fontLigatures = _caches->propertyValueForNode(element, CSSPropertyID::FontVariantLigatures);
    if (fontLigatures.length()) {
        if (fontLigatures.contains("normal"_s))
            ;   // default: whatever the system decides to do
        else if (fontLigatures.contains("common-ligatures"_s))
            [attrs setObject:@1 forKey:NSLigatureAttributeName];   // explicitly enabled
        else if (fontLigatures.contains("no-common-ligatures"_s))
            [attrs setObject:@0 forKey:NSLigatureAttributeName];  // explicitly disabled
    }

    String textDecoration = _caches->propertyValueForNode(element, CSSPropertyID::TextDecorationLine);
    if (textDecoration.length()) {
        if (textDecoration.contains("underline"_s))
            [attrs setObject:[NSNumber numberWithInteger:NSUnderlineStyleSingle] forKey:NSUnderlineStyleAttributeName];
        if (textDecoration.contains("line-through"_s))
            [attrs setObject:[NSNumber numberWithInteger:NSUnderlineStyleSingle] forKey:NSStrikethroughStyleAttributeName];
    }

    // With 'vertical-align' as the CSS Inline 3 shorthand, sub, super and the offset live in 'baseline-shift'.
    auto verticalAlignProperty = CSSPropertyID::VerticalAlign;
    if (protect(element.document())->settings().cssVerticalAlignShorthandEnabled()) [[unlikely]]
        verticalAlignProperty = CSSPropertyID::BaselineShift;

    String verticalAlign = _caches->propertyValueForNode(element, verticalAlignProperty);
    if (verticalAlign.length()) {
        if (verticalAlign == "super"_s)
            [attrs setObject:[NSNumber numberWithInteger:1] forKey:NSSuperscriptAttributeName];
        else if (verticalAlign == "sub"_s)
            [attrs setObject:[NSNumber numberWithInteger:-1] forKey:NSSuperscriptAttributeName];
    }

    // 'baseline-shift' computes to a length even for 'baseline', so skip its zero offset, which is the default.
    float baselineOffset = 0.0;
    if (_caches->floatPropertyValueForNode(element, verticalAlignProperty, baselineOffset) && (baselineOffset || verticalAlignProperty == CSSPropertyID::VerticalAlign))
        [attrs setObject:@(baselineOffset) forKey:NSBaselineOffsetAttributeName];

    String textShadow = _caches->propertyValueForNode(element, CSSPropertyID::TextShadow);
    if (textShadow.length() > 4) {
        RetainPtr shadow = _shadowForShadowStyle(textShadow.createNSString().get());
        if (shadow)
            [attrs setObject:shadow.get() forKey:NSShadowAttributeName];
    }

    RefPtr blockElement = _blockLevelElementForNode(&element);
    if (&element != blockElement && [_writingDirectionArray count] > 0)
        [attrs setObject:[NSArray arrayWithArray:_writingDirectionArray.get()] forKey:NSWritingDirectionAttributeName];

    if (m_readsAllPresentationIntents) {
        if (RetainPtr presentationIntent = _presentationIntentForElement(element))
            [attrs setObject:presentationIntent forKey:NSPresentationIntentAttributeName];
        if (auto inlinePresentationIntent = _inlinePresentationIntentForElement(element))
            [attrs setObject:@(inlinePresentationIntent) forKey:NSInlinePresentationIntentAttributeName];
    }

    if (blockElement) {
        Ref coreBlockElement = *blockElement;
        RetainPtr<NSMutableParagraphStyle> paragraphStyle = adoptNS([defaultParagraphStyle() mutableCopy]);
        unsigned heading = 0;
        if (RefPtr headingElement = dynamicDowncast<HTMLHeadingElement>(coreBlockElement))
            heading = headingElement->level();
        else if (!m_readsAllPresentationIntents && coreBlockElement->hasTagName(blockquoteTag) && _topPresentationIntent)
            [attrs setObject:_topPresentationIntent.get() forKey:NSPresentationIntentAttributeName];
        bool isParagraph = coreBlockElement->hasTagName(pTag) || coreBlockElement->hasTagName(liTag) || heading || coreBlockElement->hasTagName(blockquoteTag);

        String textAlign = _caches->propertyValueForNode(coreBlockElement, CSSPropertyID::TextAlign);
        if (textAlign.length()) {
            // WebKit can return -khtml-left, -khtml-right, -khtml-center
            if (textAlign.endsWith("left"_s))
                [paragraphStyle setAlignment:NSTextAlignmentLeft];
            else if (textAlign.endsWith("right"_s))
                [paragraphStyle setAlignment:NSTextAlignmentRight];
            else if (textAlign.endsWith("center"_s))
                [paragraphStyle setAlignment:NSTextAlignmentCenter];
            else if (textAlign.endsWith("justify"_s))
                [paragraphStyle setAlignment:NSTextAlignmentJustified];
        }

        String direction = _caches->propertyValueForNode(coreBlockElement, CSSPropertyID::Direction);
        if (direction.length()) {
            if (direction == "ltr"_s)
                [paragraphStyle setBaseWritingDirection:NSWritingDirectionLeftToRight];
            else if (direction == "rtl"_s)
                [paragraphStyle setBaseWritingDirection:NSWritingDirectionRightToLeft];
        }

        String hyphenation = _caches->propertyValueForNode(coreBlockElement, CSSPropertyID::Hyphens);
        if (hyphenation.length()) {
            if (hyphenation == autoAtom())
                [paragraphStyle setHyphenationFactor:1.0];
            else
                [paragraphStyle setHyphenationFactor:0.0];
        }
        if (heading)
            [paragraphStyle setHeaderLevel:heading];
        if (isParagraph) {
            // FIXME: Why are we ignoring margin-top?
            float marginLeft = 0.0;
            if (_caches->floatPropertyValueForNode(coreBlockElement, CSSPropertyID::MarginLeft, marginLeft) && marginLeft > 0.0)
                [paragraphStyle setHeadIndent:marginLeft];
            float textIndent = 0.0;
            if (_caches->floatPropertyValueForNode(coreBlockElement, CSSPropertyID::TextIndent, textIndent) && textIndent > 0.0)
                [paragraphStyle setFirstLineHeadIndent:[paragraphStyle headIndent] + textIndent];
            float marginRight = 0.0;
            if (_caches->floatPropertyValueForNode(coreBlockElement, CSSPropertyID::MarginRight, marginRight) && marginRight > 0.0)
                [paragraphStyle setTailIndent:-marginRight];
            float marginBottom = 0.0;
            if (_caches->floatPropertyValueForNode(coreBlockElement, CSSPropertyID::MarginBottom, marginBottom) && marginBottom > 0.0)
                [paragraphStyle setParagraphSpacing:marginBottom];
        }
        if ([_textLists count] > 0)
            [paragraphStyle setTextLists:_textLists.get()];
        if ([_textBlocks count] > 0)
            [paragraphStyle setTextBlocks:_textBlocks.get()];
        [attrs setObject:paragraphStyle.get() forKey:NSParagraphStyleAttributeName];
    }
    return attrs;
}


NSDictionary* HTMLConverter::attributesForElement(Element& element)
{
    auto& attributes = m_attributesForElements.add(element, nullptr).iterator->value;
    if (!attributes)
        attributes = computedAttributesForElement(element);
    return attributes.get();
}

RetainPtr<NSDictionary> HTMLConverter::aggregatedAttributesForAncestors(CharacterData& node)
{
    RefPtr ancestor = node.parentInComposedTree();
    while (ancestor && !is<Element>(*ancestor))
        ancestor = ancestor->parentInComposedTree();
    if (!ancestor)
        return nullptr;
    return aggregatedAttributesForElementAndItsAncestors(downcast<Element>(*ancestor));
}

RetainPtr<NSDictionary> HTMLConverter::aggregatedAttributesForElementAndItsAncestors(Element& element)
{
    auto& cachedAttributes = m_aggregatedAttributesForElements.add(element, nullptr).iterator->value;
    if (cachedAttributes)
        return cachedAttributes.get();

    RetainPtr<NSDictionary> attributesForCurrentElement = attributesForElement(element);
    ASSERT(attributesForCurrentElement);

    RefPtr ancestor = element.parentInComposedTree();
    while (ancestor && !is<Element>(*ancestor))
        ancestor = ancestor->parentInComposedTree();

    if (!ancestor) {
        cachedAttributes = attributesForCurrentElement;
        return attributesForCurrentElement;
    }

    RetainPtr<NSMutableDictionary> attributesForAncestors = adoptNS([aggregatedAttributesForElementAndItsAncestors(downcast<Element>(*ancestor)) mutableCopy]);
    [attributesForAncestors addEntriesFromDictionary:attributesForCurrentElement];
    m_aggregatedAttributesForElements.set(element, attributesForAncestors);

    return attributesForAncestors;
}

void HTMLConverter::_newParagraphForElement(Element& element, NSString *tag, BOOL flag, BOOL suppressTrailingSpace)
{
    NSUInteger textLength = [_attrStr length];
    unichar lastChar = (textLength > 0) ? [[_attrStr string] characterAtIndex:textLength - 1] : '\n';
    // When reading every presentation intent, a trailing line break, which preformatted text can end with, also gives way to the paragraph break.
    bool replacesTrailingCharacter = suppressTrailingSpace && ((_flags.isSoft && (lastChar == ' ' || lastChar == NSLineSeparatorCharacter)) || (m_readsAllPresentationIntents && lastChar == NSLineSeparatorCharacter));
    NSRange rangeToReplace = replacesTrailingCharacter ? NSMakeRange(textLength - 1, 1) : NSMakeRange(textLength, 0);
    BOOL needBreak = (flag || lastChar != '\n');
    if (needBreak) {
        NSString *string = (([@"BODY" isEqualToString:tag] || [@"HTML" isEqualToString:tag]) ? @"" : @"\n");
        [_writingDirectionArray removeAllObjects];
        [_attrStr replaceCharactersInRange:rangeToReplace withString:string];
        if (rangeToReplace.location < _domRangeStartIndex)
            _domRangeStartIndex += [string length] - rangeToReplace.length;
        rangeToReplace.length = [string length];
        RetainPtr<NSDictionary> attrs = attributesForElement(element);
        if (rangeToReplace.length > 0)
            [_attrStr setAttributes:attrs range:rangeToReplace];
        if (m_readsAllPresentationIntents && rangeToReplace.length > 0 && rangeToReplace.location > 0 && [[_attrStr string] characterAtIndex:rangeToReplace.location - 1] != '\n') {
            // A paragraph separator belongs to the paragraph it ends. A separator that follows another
            // one is an empty paragraph of its own, so it keeps the element's attributes.
            NSUInteger previousIndex = rangeToReplace.location - 1;
            auto copyAttributeFromPreviousCharacter = [&](NSAttributedStringKey key) {
                if (id value = [_attrStr attribute:key atIndex:previousIndex effectiveRange:nil])
                    [_attrStr addAttribute:key value:value range:rangeToReplace];
                else
                    [_attrStr removeAttribute:key range:rangeToReplace];
            };
            copyAttributeFromPreviousCharacter(NSPresentationIntentAttributeName);
            copyAttributeFromPreviousCharacter(NSInlinePresentationIntentAttributeName);
        }
        _flags.isSoft = YES;
    }
}

void HTMLConverter::_newLineForElement(Element& element)
{
    unichar c = NSLineSeparatorCharacter;
    RetainPtr<NSString> string = adoptNS([[NSString alloc] initWithCharacters:&c length:1]);
    NSUInteger textLength = [_attrStr length];
    NSRange rangeToReplace = NSMakeRange(textLength, 0);
    [_attrStr replaceCharactersInRange:rangeToReplace withString:string.get()];
    rangeToReplace.length = [string length];
    if (rangeToReplace.location < _domRangeStartIndex)
        _domRangeStartIndex += rangeToReplace.length;
    RetainPtr<NSDictionary> attrs = attributesForElement(element);
    if (rangeToReplace.length > 0)
        [_attrStr setAttributes:attrs range:rangeToReplace];
    _flags.isSoft = YES;
}

void HTMLConverter::_newTabForElement(Element& element)
{
    NSString *string = @"\t";
    NSUInteger textLength = [_attrStr length];
    unichar lastChar = (textLength > 0) ? [[_attrStr string] characterAtIndex:textLength - 1] : '\n';
    NSRange rangeToReplace = (_flags.isSoft && lastChar == ' ') ? NSMakeRange(textLength - 1, 1) : NSMakeRange(textLength, 0);
    [_attrStr replaceCharactersInRange:rangeToReplace withString:string];
    rangeToReplace.length = [string length];
    if (rangeToReplace.location < _domRangeStartIndex)
        _domRangeStartIndex += rangeToReplace.length;
    RetainPtr<NSDictionary> attrs = attributesForElement(element);
    if (rangeToReplace.length > 0)
        [_attrStr setAttributes:attrs range:rangeToReplace];
    _flags.isSoft = YES;
}

static Class _WebMessageDocumentClassSingleton()
{
    static NeverDestroyed<RetainPtr<Class>> _WebMessageDocumentClass;
    static BOOL lookedUpClass = NO;
    if (!lookedUpClass) {
        // If the class is not there, we don't want to try again
#if PLATFORM(MAC)
        _WebMessageDocumentClass.get() = objc_lookUpClass("EditableWebMessageDocument");
#endif
        if (!_WebMessageDocumentClass.get())
            _WebMessageDocumentClass.get() = objc_lookUpClass("WebMessageDocument");

        if (_WebMessageDocumentClass.get() && ![_WebMessageDocumentClass->get() respondsToSelector:@selector(document:attachment:forURL:)])
            _WebMessageDocumentClass.get() = Nil;
        lookedUpClass = YES;
    }
    return _WebMessageDocumentClass->get();
}

#if ENABLE(MULTI_REPRESENTATION_HEIC)
BOOL HTMLConverter::_addMultiRepresentationHEICAttachmentForImageElement(HTMLImageElement& element)
{
    RefPtr image = element.image();
    if (!image)
        return NO;

    NSAdaptiveImageGlyph *attachment = image->adapter().multiRepresentationHEIC();
    if (!attachment)
        return NO;

    NSUInteger textLength = [_attrStr length];

    RetainPtr string = adoptNS([[NSString alloc] initWithFormat:@"%C", static_cast<unichar>(NSAttachmentCharacter)]);
    NSRange rangeToReplace = NSMakeRange(textLength, 0);

    [_attrStr replaceCharactersInRange:rangeToReplace withString:string.get()];
    rangeToReplace.length = [string length];
    if (rangeToReplace.location < _domRangeStartIndex)
        _domRangeStartIndex += rangeToReplace.length;

    [_attrStr addAttribute:NSAdaptiveImageGlyphAttributeName value:attachment range:rangeToReplace];

    _flags.isSoft = NO;
    return YES;
}
#endif // ENABLE(MULTI_REPRESENTATION_HEIC)

void HTMLConverter::_addRemoteFrameMarker(FrameIdentifier frameIdentifier)
{
    RetainPtr string = adoptNS([[NSString alloc] initWithFormat:@"%C", static_cast<unichar>(objectReplacementCharacter)]);
    NSRange rangeToReplace = NSMakeRange([_attrStr length], 0);

    [_attrStr replaceCharactersInRange:rangeToReplace withString:string];
    rangeToReplace.length = [string length];
    if (rangeToReplace.location < _domRangeStartIndex)
        _domRangeStartIndex += rangeToReplace.length;

    [_attrStr addAttribute:protect(remoteFrameIdentifierAttributeName()) value:makeString(frameIdentifier.toUInt64()).createNSString() range:rangeToReplace];

    _flags.isSoft = NO;
}

BOOL HTMLConverter::_addAttachmentForElement(Element& element, NSURL *url, BOOL needsParagraph, BOOL usePlaceholder)
{
    BOOL retval = NO;
    BOOL notFound = NO;
    RetainPtr<NSFileWrapper> fileWrapper;
    RefPtr frame = element.document().frame();
    RefPtr dataSource = frame->loader().frameHasLoaded() ? frame->loader().documentLoader() : 0;
    BOOL ignoreOrientation = YES;

    if ([url isFileURL]) {
        NSString *path = [[url path] stringByStandardizingPath];
        if (path)
            fileWrapper = adoptNS([[NSFileWrapper alloc] initWithURL:url options:0 error:NULL]);
    }
    if (!fileWrapper && dataSource) {
        if (auto resource = dataSource->subresource(url)) {
            auto& mimeType = resource->mimeType();
            if (!usePlaceholder || mimeType != textHTMLContentTypeAtom()) {
                fileWrapper = adoptNS([[NSFileWrapper alloc] initRegularFileWithContents:protect(resource->data())->makeContiguous()->createNSData().get()]);
                [fileWrapper setPreferredFilename:protect(suggestedFilenameWithMIMEType(url, mimeType))];
            } else
                notFound = YES;
        }
    }
#if !PLATFORM(IOS_FAMILY)
    if (!fileWrapper && !notFound) {
        fileWrapper = fileWrapperForURL(dataSource, url);
        if (usePlaceholder && fileWrapper && [[[[fileWrapper preferredFilename] pathExtension] lowercaseString] hasPrefix:@"htm"])
            notFound = YES;
        if (notFound)
            fileWrapper = nil;
    }
    if (!fileWrapper && !notFound) {
        fileWrapper = fileWrapperForURL(protect(m_dataSource.get()), url);
        if (usePlaceholder && fileWrapper && [[[[fileWrapper preferredFilename] pathExtension] lowercaseString] hasPrefix:@"htm"])
            notFound = YES;
        if (notFound)
            fileWrapper = nil;
    }
#endif
    if (!fileWrapper && !notFound && url) {
        // Special handling for Mail attachments, until WebKit provides a standard way to get the data.
        Class WebMessageDocumentClass = _WebMessageDocumentClassSingleton();
        if (WebMessageDocumentClass) {
            NSTextAttachment *mimeTextAttachment = nil;
            [WebMessageDocumentClass document:NULL attachment:&mimeTextAttachment forURL:url];
            if (mimeTextAttachment && [mimeTextAttachment respondsToSelector:@selector(fileWrapper)]) {
                fileWrapper = [mimeTextAttachment fileWrapper];
                ignoreOrientation = NO;
            }
        }
    }
    if (fileWrapper || usePlaceholder) {
        RetainPtr<id> attachment;
        NSAttributedStringKey attributeName = NSAttachmentAttributeName;

        NSUInteger textLength = [_attrStr length];
        RetainPtr string = adoptNS([[NSString alloc] initWithFormat:(needsParagraph ? @"%C\n" : @"%C"), static_cast<unichar>(NSAttachmentCharacter)]);
        NSRange rangeToReplace = NSMakeRange(textLength, 0);
        RetainPtr<NSDictionary> attrs;

#if ENABLE(MULTI_REPRESENTATION_HEIC)
        if ([fileWrapper isRegularFile]) {
            if (RetainPtr data = [fileWrapper regularFileContents]) {
                RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element);
                if (imageElement && imageElement->isMultiRepresentationHEIC())
                    attachment = adoptNS([[PlatformNSAdaptiveImageGlyph alloc] initWithImageContent:data.get()]);
                if (attachment)
                    attributeName = NSAdaptiveImageGlyphAttributeName;
            }
        }
#endif

        if (!attachment) {
            RetainPtr textAttachment = adoptNS([[PlatformNSTextAttachment alloc] initWithFileWrapper:fileWrapper.get()]);

            if (auto& ariaLabel = element.getAttribute("aria-label"_s); !ariaLabel.isEmpty())
                [textAttachment setAccessibilityLabel:ariaLabel.createNSString().get()];
            if (auto& altText = element.getAttribute("alt"_s); !altText.isEmpty())
                [textAttachment setAccessibilityLabel:altText.createNSString().get()];

#if PLATFORM(IOS_FAMILY)
            // With 'vertical-align' as the CSS Inline 3 shorthand, the offset lives in 'baseline-shift'.
            auto verticalAlignProperty = CSSPropertyID::VerticalAlign;
            if (protect(element.document())->settings().cssVerticalAlignShorthandEnabled()) [[unlikely]]
                verticalAlignProperty = CSSPropertyID::BaselineShift;
            float verticalAlign = 0.0;
            _caches->floatPropertyValueForNode(element, verticalAlignProperty, verticalAlign);
            [textAttachment setBounds:CGRectMake(0, (verticalAlign / 100) * element.clientHeight(), element.clientWidth(), element.clientHeight())];
#endif
            if (fileWrapper) {
#if PLATFORM(IOS_FAMILY)
                UNUSED_VARIABLE(ignoreOrientation);
#else
                if (ignoreOrientation)
                    [textAttachment setIgnoresOrientation:YES];
#endif
            } else {
                textAttachment = adoptNS([[PlatformNSTextAttachment alloc] initWithData:nil ofType:nil]);
                [textAttachment setImage:protect(webCoreTextAttachmentMissingPlatformImage())];
            }

            attachment = textAttachment;
        }

        [_attrStr replaceCharactersInRange:rangeToReplace withString:string.get()];
        rangeToReplace.length = [string length];
        if (rangeToReplace.location < _domRangeStartIndex)
            _domRangeStartIndex += rangeToReplace.length;
        attrs = attributesForElement(element);
        if (rangeToReplace.length > 0) {
            [_attrStr setAttributes:attrs range:rangeToReplace];
            rangeToReplace.length = 1;
            [_attrStr addAttribute:attributeName value:attachment.get() range:rangeToReplace];
        }
        _flags.isSoft = NO;
        retval = YES;
    }
    return retval;
}

void HTMLConverter::_addQuoteForElement(Element& element, BOOL opening, NSInteger level)
{
    unichar c = ((level % 2) == 0) ? (opening ? 0x201c : 0x201d) : (opening ? 0x2018 : 0x2019);
    RetainPtr<NSString> string = adoptNS([[NSString alloc] initWithCharacters:&c length:1]);
    NSUInteger textLength = [_attrStr length];
    NSRange rangeToReplace = NSMakeRange(textLength, 0);
    [_attrStr replaceCharactersInRange:rangeToReplace withString:string.get()];
    rangeToReplace.length = [string length];
    if (rangeToReplace.location < _domRangeStartIndex)
        _domRangeStartIndex += rangeToReplace.length;
    RetainPtr<NSDictionary> attrs = attributesForElement(element);
    if (rangeToReplace.length > 0)
        [_attrStr setAttributes:attrs range:rangeToReplace];
    _flags.isSoft = NO;
}

void HTMLConverter::_addValue(NSString *value, Element& element)
{
    NSUInteger textLength = [_attrStr length];
    NSUInteger valueLength = [value length];
    NSRange rangeToReplace = NSMakeRange(textLength, 0);
    if (valueLength) {
        [_attrStr replaceCharactersInRange:rangeToReplace withString:value];
        rangeToReplace.length = valueLength;
        if (rangeToReplace.location < _domRangeStartIndex)
            _domRangeStartIndex += rangeToReplace.length;
        RetainPtr<NSDictionary> attrs = attributesForElement(element);
        if (rangeToReplace.length > 0)
            [_attrStr setAttributes:attrs range:rangeToReplace];
        _flags.isSoft = NO;
    }
}

static void setBlockWidthForRectEdge(NSTextBlock *block, CGFloat width, NSTextBlockLayer layer, CGRectEdge edge)
{
#if HAVE(NSTEXTBLOCK_RECT_EDGE_API)
    [block setWidth:width type:NSTextBlockValueTypeAbsolute forLayer:layer rectEdge:edge];
#else
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    [block setWidth:width type:NSTextBlockValueTypeAbsolute forLayer:layer edge:static_cast<NSRectEdge>(edge)];
ALLOW_DEPRECATED_DECLARATIONS_END
#endif
}

static void setBlockBorderColorForRectEdge(NSTextBlock *block, PlatformColor *color, CGRectEdge edge)
{
#if HAVE(NSTEXTBLOCK_RECT_EDGE_API)
    [block setBorderColor:color rectEdge:edge];
#else
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    [block setBorderColor:color forEdge:static_cast<NSRectEdge>(edge)];
ALLOW_DEPRECATED_DECLARATIONS_END
#endif
}

void HTMLConverter::_fillInBlock(NSTextBlock *block, Element& element, PlatformColor *backgroundColor, CGFloat extraMargin, CGFloat extraPadding, BOOL isTable)
{
    float result = 0;

    RetainPtr width = element.getAttribute(widthAttr).createNSString();
    if ((width && [width length]) || !isTable) {
        if (_caches->floatPropertyValueForNode(element, CSSPropertyID::Width, result))
            [block setValue:result type:NSTextBlockValueTypeAbsolute forDimension:NSTextBlockDimensionWidth];
    }

    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::MinWidth, result))
        [block setValue:result type:NSTextBlockValueTypeAbsolute forDimension:NSTextBlockDimensionMinimumWidth];
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::MaxWidth, result))
        [block setValue:result type:NSTextBlockValueTypeAbsolute forDimension:NSTextBlockDimensionMaximumWidth];
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::MinHeight, result))
        [block setValue:result type:NSTextBlockValueTypeAbsolute forDimension:NSTextBlockDimensionMinimumHeight];
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::MaxHeight, result))
        [block setValue:result type:NSTextBlockValueTypeAbsolute forDimension:NSTextBlockDimensionMaximumHeight];

    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::PaddingLeft, result))
        setBlockWidthForRectEdge(block, result + extraPadding, NSTextBlockLayerPadding, CGRectMinXEdge);
    else
        setBlockWidthForRectEdge(block, extraPadding, NSTextBlockLayerPadding, CGRectMinXEdge);

    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::PaddingTop, result))
        setBlockWidthForRectEdge(block, result + extraPadding, NSTextBlockLayerPadding, CGRectMinYEdge);
    else
        setBlockWidthForRectEdge(block, extraPadding, NSTextBlockLayerPadding, CGRectMinYEdge);

    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::PaddingRight, result))
        setBlockWidthForRectEdge(block, result + extraPadding, NSTextBlockLayerPadding, CGRectMaxXEdge);
    else
        setBlockWidthForRectEdge(block, extraPadding, NSTextBlockLayerPadding, CGRectMaxXEdge);

    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::PaddingBottom, result))
        setBlockWidthForRectEdge(block, result + extraPadding, NSTextBlockLayerPadding, CGRectMaxYEdge);
    else
        setBlockWidthForRectEdge(block, extraPadding, NSTextBlockLayerPadding, CGRectMaxYEdge);

    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::BorderLeftWidth, result))
        setBlockWidthForRectEdge(block, result, NSTextBlockLayerBorder, CGRectMinXEdge);
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::BorderTopWidth, result))
        setBlockWidthForRectEdge(block, result, NSTextBlockLayerBorder, CGRectMinYEdge);
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::BorderRightWidth, result))
        setBlockWidthForRectEdge(block, result, NSTextBlockLayerBorder, CGRectMaxXEdge);
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::BorderBottomWidth, result))
        setBlockWidthForRectEdge(block, result, NSTextBlockLayerBorder, CGRectMaxYEdge);

    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::MarginLeft, result))
        setBlockWidthForRectEdge(block, result + extraMargin, NSTextBlockLayerMargin, CGRectMinXEdge);
    else
        setBlockWidthForRectEdge(block, extraMargin, NSTextBlockLayerMargin, CGRectMinXEdge);
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::MarginTop, result))
        setBlockWidthForRectEdge(block, result + extraMargin, NSTextBlockLayerMargin, CGRectMinYEdge);
    else
        setBlockWidthForRectEdge(block, extraMargin, NSTextBlockLayerMargin, CGRectMinYEdge);
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::MarginRight, result))
        setBlockWidthForRectEdge(block, result + extraMargin, NSTextBlockLayerMargin, CGRectMaxXEdge);
    else
        setBlockWidthForRectEdge(block, extraMargin, NSTextBlockLayerMargin, CGRectMaxXEdge);
    if (_caches->floatPropertyValueForNode(element, CSSPropertyID::MarginBottom, result))
        setBlockWidthForRectEdge(block, result + extraMargin, NSTextBlockLayerMargin, CGRectMaxYEdge);
    else
        setBlockWidthForRectEdge(block, extraMargin, NSTextBlockLayerMargin, CGRectMaxYEdge);

    RetainPtr<PlatformColor> color;
    if ((color = _colorForElement(element, CSSPropertyID::BackgroundColor)))
        [block setBackgroundColor:color.get()];
    if (!color && backgroundColor)
        [block setBackgroundColor:backgroundColor];

    if ((color = _colorForElement(element, CSSPropertyID::BorderLeftColor)))
        setBlockBorderColorForRectEdge(block, color, CGRectMinXEdge);

    if ((color = _colorForElement(element, CSSPropertyID::BorderTopColor)))
        setBlockBorderColorForRectEdge(block, color, CGRectMinYEdge);
    if ((color = _colorForElement(element, CSSPropertyID::BorderRightColor)))
        setBlockBorderColorForRectEdge(block, color, CGRectMaxXEdge);
    if ((color = _colorForElement(element, CSSPropertyID::BorderBottomColor)))
        setBlockBorderColorForRectEdge(block, color, CGRectMaxYEdge);
}

static inline BOOL read2DigitNumber(std::span<const char>& p, int8_t& outval)
{
    BOOL result = NO;
    char c1 = consume(p);
    if (isASCIIDigit(c1)) {
        char c2 = consume(p);
        if (isASCIIDigit(c2)) {
            outval = 10 * (c1 - '0') + (c2 - '0');
            result = YES;
        }
    }
    return result;
}

static inline NSDate *_dateForString(NSString *string)
{
    auto p = unsafeSpanIncludingNullTerminator([string UTF8String]);
    RetainPtr<NSDateComponents> dateComponents = adoptNS([[NSDateComponents alloc] init]);

    // Set the time zone to GMT
    [dateComponents setTimeZone:[NSTimeZone timeZoneForSecondsFromGMT:0]];

    NSInteger year = 0;
    while (p.front() && isASCIIDigit(p.front()))
        year = 10 * year + consume(p) - '0';
    if (consume(p) != '-')
        return nil;
    [dateComponents setYear:year];

    int8_t component;
    if (!read2DigitNumber(p, component) || consume(p) != '-')
        return nil;
    [dateComponents setMonth:component];

    if (!read2DigitNumber(p, component) || consume(p) != 'T')
        return nil;
    [dateComponents setDay:component];

    if (!read2DigitNumber(p, component) || consume(p) != ':')
        return nil;
    [dateComponents setHour:component];

    if (!read2DigitNumber(p, component) || consume(p) != ':')
        return nil;
    [dateComponents setMinute:component];

    if (!read2DigitNumber(p, component) || consume(p) != 'Z')
        return nil;
    [dateComponents setSecond:component];

    auto calendar = adoptNS([[NSCalendar alloc] initWithCalendarIdentifier:NSCalendarIdentifierGregorian]);
    return [calendar dateFromComponents:dateComponents.get()];
}

static NSInteger _colCompare(id block1, id block2, void *)
{
    NSInteger col1 = [(NSTextTableBlock *)block1 startingColumn];
    NSInteger col2 = [(NSTextTableBlock *)block2 startingColumn];
    return ((col1 < col2) ? NSOrderedAscending : ((col1 == col2) ? NSOrderedSame : NSOrderedDescending));
}

void HTMLConverter::_processMetaElementWithName(NSString *name, NSString *content)
{
    NSString *key = nil;
    if (NSOrderedSame == [@"CocoaVersion" compare:name options:NSCaseInsensitiveSearch]) {
        CGFloat versionNumber = [content doubleValue];
        if (versionNumber > 0.0) {
            // ??? this should be keyed off of version number in future
            [_documentAttrs removeObjectForKey:PAL::NSConvertedDocumentAttribute];
            [_documentAttrs setObject:@(versionNumber) forKey:NSCocoaVersionDocumentAttribute];
        }
#if PLATFORM(IOS_FAMILY)
    } else if (NSOrderedSame == [@"Generator" compare:name options:NSCaseInsensitiveSearch]) {
        key = PAL::NSGeneratorDocumentAttribute;
#endif
    } else if (NSOrderedSame == [@"Keywords" compare:name options:NSCaseInsensitiveSearch]) {
        if (content && [content length] > 0) {
            RetainPtr<NSArray> array;
            // ??? need better handling here and throughout
            if ([content rangeOfString:@", "].length == 0 && [content rangeOfString:@","].length > 0)
                array = [content componentsSeparatedByString:@","];
            else if ([content rangeOfString:@", "].length == 0 && [content rangeOfString:@" "].length > 0)
                array = [content componentsSeparatedByString:@" "];
            else
                array = [content componentsSeparatedByString:@", "];
            [_documentAttrs setObject:array.get() forKey:PAL::NSKeywordsDocumentAttribute];
        }
    } else if (NSOrderedSame == [@"Author" compare:name options:NSCaseInsensitiveSearch])
        key = PAL::NSAuthorDocumentAttribute;
    else if (NSOrderedSame == [@"LastAuthor" compare:name options:NSCaseInsensitiveSearch])
        key = PAL::NSEditorDocumentAttribute;
    else if (NSOrderedSame == [@"Company" compare:name options:NSCaseInsensitiveSearch])
        key = PAL::NSCompanyDocumentAttribute;
    else if (NSOrderedSame == [@"Copyright" compare:name options:NSCaseInsensitiveSearch])
        key = PAL::NSCopyrightDocumentAttribute;
    else if (NSOrderedSame == [@"Subject" compare:name options:NSCaseInsensitiveSearch])
        key = PAL::NSSubjectDocumentAttribute;
    else if (NSOrderedSame == [@"Description" compare:name options:NSCaseInsensitiveSearch] || NSOrderedSame == [@"Comment" compare:name options:NSCaseInsensitiveSearch])
        key = PAL::NSCommentDocumentAttribute;
    else if (NSOrderedSame == [@"CreationTime" compare:name options:NSCaseInsensitiveSearch]) {
        if (content && [content length] > 0) {
            RetainPtr date = _dateForString(content);
            if (date)
                [_documentAttrs setObject:date forKey:PAL::NSCreationTimeDocumentAttribute];
        }
    } else if (NSOrderedSame == [@"ModificationTime" compare:name options:NSCaseInsensitiveSearch]) {
        if (content && [content length] > 0) {
            RetainPtr date = _dateForString(content);
            if (date)
                [_documentAttrs setObject:date forKey:PAL::NSModificationTimeDocumentAttribute];
        }
    }
#if PLATFORM(IOS_FAMILY)
    else if (NSOrderedSame == [@"DisplayName" compare:name options:NSCaseInsensitiveSearch] || NSOrderedSame == [@"IndexTitle" compare:name options:NSCaseInsensitiveSearch])
        key = PAL::NSDisplayNameDocumentAttribute;
    else if (NSOrderedSame == [@"robots" compare:name options:NSCaseInsensitiveSearch]) {
        if ([content rangeOfString:@"noindex" options:NSCaseInsensitiveSearch].length > 0)
            [_documentAttrs setObject:[NSNumber numberWithInteger:1] forKey:PAL::NSNoIndexDocumentAttribute];
    }
#endif
    if (key && content && [content length] > 0)
        [_documentAttrs setObject:content forKey:key];
}

void HTMLConverter::_processHeadElement(Element& element)
{
    // FIXME: Should gather data from other sources e.g. Word, but for that we would need to be able to get comments from DOM

    for (RefPtr child = Traversal<HTMLMetaElement>::firstChild(element); child; child = Traversal<HTMLMetaElement>::nextSibling(*child)) {
        RetainPtr name = child->name().createNSString();
        RetainPtr content = child->content().createNSString();
        if (name && content)
            _processMetaElementWithName(name.get(), content.get());
    }
}

void HTMLConverter::_enterBlockquote()
{
    _topPresentationIntent = [NSPresentationIntent blockQuoteIntentWithIdentity:++_topPresentationIntentIdentity nestedInsideIntent:_topPresentationIntent.get()];
}

void HTMLConverter::_exitBlockquote()
{
    if (_topPresentationIntent)
        _topPresentationIntent = [_topPresentationIntent parentIntent];
}

static std::optional<NSPresentationIntentKind> presentationIntentKindForElement(const Element& element)
{
    using namespace ElementNames;

    if (element.hasAttributeWithoutSynchronization(roleAttr)) {
        switch (AccessibilityObject::ariaRoleToWebCoreRole(element.attributeWithoutSynchronization(roleAttr))) {
        case AccessibilityRole::Unknown:
            break;
        case AccessibilityRole::Paragraph:
            return NSPresentationIntentKindParagraph;
        case AccessibilityRole::Heading:
            return NSPresentationIntentKindHeader;
        case AccessibilityRole::List:
            return element.hasTagName(olTag) ? NSPresentationIntentKindOrderedList : NSPresentationIntentKindUnorderedList;
        case AccessibilityRole::ListItem:
            return NSPresentationIntentKindListItem;
        case AccessibilityRole::Blockquote:
            return NSPresentationIntentKindBlockQuote;
        case AccessibilityRole::Splitter:
            return NSPresentationIntentKindThematicBreak;
        case AccessibilityRole::Code:
            // Other elements with role="code" are inline code.
            if (element.hasTagName(preTag))
                return NSPresentationIntentKindCodeBlock;
            return std::nullopt;
        default:
            // Any other role, including presentation and none, replaces the meaning of the tag.
            return std::nullopt;
        }
    }

    switch (element.elementName()) {
    case HTML::p:
        return NSPresentationIntentKindParagraph;
    case HTML::h1:
    case HTML::h2:
    case HTML::h3:
    case HTML::h4:
    case HTML::h5:
    case HTML::h6:
        return NSPresentationIntentKindHeader;
    case HTML::ol:
        return NSPresentationIntentKindOrderedList;
    case HTML::ul:
        return NSPresentationIntentKindUnorderedList;
    case HTML::li:
        return NSPresentationIntentKindListItem;
    case HTML::blockquote:
        return NSPresentationIntentKindBlockQuote;
    case HTML::pre:
        // Other preformatted text holds phrasing content like a paragraph does, but isn't necessarily code.
        if (codeElementOfCodeBlock(element))
            return NSPresentationIntentKindCodeBlock;
        return NSPresentationIntentKindParagraph;
    case HTML::hr:
        return NSPresentationIntentKindThematicBreak;
    default:
        return std::nullopt;
    }
}

static NSInteger headerLevelForElement(const Element& element)
{
    if (auto level = parseHTMLInteger(element.attributeWithoutSynchronization(aria_levelAttr)); level && *level > 0)
        return std::min(*level, 6);
    if (RefPtr headingElement = dynamicDowncast<HTMLHeadingElement>(element))
        return headingElement->level();
    // The default level for role="heading".
    return 2;
}

static bool isListItemElement(const Element& element)
{
    return presentationIntentKindForElement(element) == NSPresentationIntentKindListItem;
}

static std::optional<int> listItemValueForElement(const Element& element)
{
    if (!element.hasTagName(liTag))
        return std::nullopt;
    if (auto value = parseHTMLInteger(element.attributeWithoutSynchronization(valueAttr)))
        return *value;
    return std::nullopt;
}

static NSInteger listItemOrdinalForElement(const Element& element)
{
    if (CheckedPtr listItemRenderer = dynamicDowncast<RenderListItem>(element.renderer()))
        return listItemRenderer->value();

    // Without a list item renderer, number the item as RenderListItem does: from the closest
    // preceding item with a value, or else from the start of the enclosing list.
    if (auto value = listItemValueForElement(element))
        return *value;

    RefPtr orderedList = dynamicDowncast<HTMLOListElement>(element.parentElement());
    NSInteger increment = orderedList && orderedList->isReversed() ? -1 : 1;

    NSInteger itemsBefore = 0;
    for (RefPtr sibling = element.previousElementSibling(); sibling; sibling = sibling->previousElementSibling()) {
        if (!isListItemElement(*sibling))
            continue;
        ++itemsBefore;
        if (auto value = listItemValueForElement(*sibling))
            return *value + itemsBefore * increment;
    }

    NSInteger start = 1;
    if (orderedList && orderedList->hasExplicitStart())
        start = orderedList->start();
    else if (orderedList && orderedList->isReversed()) {
        // HTMLOListElement::start() counts list item renderers, which this item does not have.
        start = itemsBefore + 1;
        for (RefPtr sibling = element.nextElementSibling(); sibling; sibling = sibling->nextElementSibling()) {
            if (isListItemElement(*sibling))
                ++start;
        }
    }
    return start + itemsBefore * increment;
}

static constexpr auto languageClassPrefix = "language-"_s;

static String languageHintFromClassAttribute(const Element& element)
{
    // Element::classNames() folds case in quirks mode, so read the attribute to keep the hint as written.
    for (auto& classToken : SpaceSplitString { element.attributeWithoutSynchronization(classAttr), SpaceSplitString::ShouldFoldCase::No }) {
        StringView className = classToken;
        if (className.length() > languageClassPrefix.length() && className.startsWith(languageClassPrefix))
            return className.substring(languageClassPrefix.length()).toString();
    }
    return { };
}

static String languageHintForCodeBlockElement(const Element& element)
{
    if (auto languageHint = languageHintFromClassAttribute(element); !languageHint.isEmpty())
        return languageHint;

    // <pre><code class="language-x"> is the CommonMark form.
    if (RefPtr codeElement = codeElementOfCodeBlock(element))
        return languageHintFromClassAttribute(*codeElement);
    return { };
}

RetainPtr<NSPresentationIntent> HTMLConverter::_createPresentationIntentForElement(Element& element, NSPresentationIntent *parentIntent)
{
    auto kind = presentationIntentKindForElement(element);
    if (!kind)
        return nil;

    NSInteger identity = ++m_lastPresentationIntentIdentity;
    switch (*kind) {
    case NSPresentationIntentKindParagraph:
        return [NSPresentationIntent paragraphIntentWithIdentity:identity nestedInsideIntent:parentIntent];
    case NSPresentationIntentKindHeader:
        return [NSPresentationIntent headerIntentWithIdentity:identity level:headerLevelForElement(element) nestedInsideIntent:parentIntent];
    case NSPresentationIntentKindOrderedList:
        return [NSPresentationIntent orderedListIntentWithIdentity:identity nestedInsideIntent:parentIntent];
    case NSPresentationIntentKindUnorderedList:
        return [NSPresentationIntent unorderedListIntentWithIdentity:identity nestedInsideIntent:parentIntent];
    case NSPresentationIntentKindListItem:
        return [NSPresentationIntent listItemIntentWithIdentity:identity ordinal:listItemOrdinalForElement(element) nestedInsideIntent:parentIntent];
    case NSPresentationIntentKindCodeBlock:
        return [NSPresentationIntent codeBlockIntentWithIdentity:identity languageHint:nsStringNilIfEmpty(languageHintForCodeBlockElement(element)) nestedInsideIntent:parentIntent];
    case NSPresentationIntentKindBlockQuote:
        return [NSPresentationIntent blockQuoteIntentWithIdentity:identity nestedInsideIntent:parentIntent];
    case NSPresentationIntentKindThematicBreak:
        return [NSPresentationIntent thematicBreakIntentWithIdentity:identity nestedInsideIntent:parentIntent];
    case NSPresentationIntentKindTable:
    case NSPresentationIntentKindTableHeaderRow:
    case NSPresentationIntentKindTableRow:
    case NSPresentationIntentKindTableCell:
        // presentationIntentKindForElement() does not return table kinds.
        break;
    }

    ASSERT_NOT_REACHED();
    return nil;
}

static std::optional<BlockPresentationIntent> blockPresentationIntentForElement(const Element& element)
{
    using Kind = BlockPresentationIntent::Kind;

    auto kind = presentationIntentKindForElement(element);
    if (!kind)
        return std::nullopt;

    switch (*kind) {
    case NSPresentationIntentKindParagraph:
        return BlockPresentationIntent { Kind::Paragraph };
    case NSPresentationIntentKindHeader:
        return BlockPresentationIntent { Kind::Header, static_cast<uint8_t>(headerLevelForElement(element)) };
    case NSPresentationIntentKindOrderedList:
        return BlockPresentationIntent { Kind::OrderedList };
    case NSPresentationIntentKindUnorderedList:
        return BlockPresentationIntent { Kind::UnorderedList };
    case NSPresentationIntentKindListItem:
        return BlockPresentationIntent { Kind::ListItem, 0, static_cast<int>(listItemOrdinalForElement(element)) };
    case NSPresentationIntentKindCodeBlock:
        return BlockPresentationIntent { Kind::CodeBlock, 0, 0, languageHintForCodeBlockElement(element) };
    case NSPresentationIntentKindBlockQuote:
        return BlockPresentationIntent { Kind::BlockQuote };
    case NSPresentationIntentKindThematicBreak:
        return BlockPresentationIntent { Kind::ThematicBreak };
    case NSPresentationIntentKindTable:
    case NSPresentationIntentKindTableHeaderRow:
    case NSPresentationIntentKindTableRow:
    case NSPresentationIntentKindTableCell:
        // presentationIntentKindForElement() does not return table kinds.
        break;
    }

    ASSERT_NOT_REACHED();
    return std::nullopt;
}

// An element's intent is its own intent nested inside its parent's, or its parent's if the element has none.
RetainPtr<NSPresentationIntent> HTMLConverter::_presentationIntentForElement(Element& element)
{
    if (auto cachedIntent = m_presentationIntentsForElements.getOptional(element))
        return *cachedIntent;

    RetainPtr<NSPresentationIntent> parentIntent;
    if (RefPtr parent = element.parentElementInComposedTree())
        parentIntent = _presentationIntentForElement(*parent);

    RetainPtr intent = _createPresentationIntentForElement(element, parentIntent);
    if (!intent)
        intent = parentIntent;
    m_presentationIntentsForElements.add(element, intent);
    return intent;
}

static NSInlinePresentationIntent inlinePresentationIntentForElement(const Element& element)
{
    using namespace ElementNames;

    if (element.hasAttributeWithoutSynchronization(roleAttr)) {
        switch (AccessibilityObject::ariaRoleToWebCoreRole(element.attributeWithoutSynchronization(roleAttr))) {
        case AccessibilityRole::Unknown:
            break;
        case AccessibilityRole::Emphasis:
            return NSInlinePresentationIntentEmphasized;
        case AccessibilityRole::Strong:
            return NSInlinePresentationIntentStronglyEmphasized;
        case AccessibilityRole::Code:
            return NSInlinePresentationIntentCode;
        case AccessibilityRole::Deletion:
            return NSInlinePresentationIntentStrikethrough;
        default:
            return 0;
        }
    }

    switch (element.elementName()) {
    case HTML::em:
        return NSInlinePresentationIntentEmphasized;
    case HTML::strong:
        return NSInlinePresentationIntentStronglyEmphasized;
    case HTML::code:
        return NSInlinePresentationIntentCode;
    case HTML::del:
        return NSInlinePresentationIntentStrikethrough;
    default:
        return 0;
    }
}

// An element's inline intent combines its own inline intent with its ancestors'.
NSInlinePresentationIntent HTMLConverter::_inlinePresentationIntentForElement(Element& element)
{
    if (auto iterator = m_inlinePresentationIntentsForElements.find(element); iterator != m_inlinePresentationIntentsForElements.end())
        return iterator->value;

    NSInlinePresentationIntent intent = 0;
    if (RefPtr parent = element.parentElementInComposedTree())
        intent = _inlinePresentationIntentForElement(*parent);

    auto elementIntent = inlinePresentationIntentForElement(element);
    if (elementIntent & NSInlinePresentationIntentCode) {
        // The <code> in <pre><code> is part of the code block, not inline code.
        RetainPtr presentationIntent = _presentationIntentForElement(element);
        if (presentationIntent && [presentationIntent intentKind] == NSPresentationIntentKindCodeBlock)
            elementIntent &= ~NSInlinePresentationIntentCode;
    }
    intent |= elementIntent;
    m_inlinePresentationIntentsForElements.add(element, intent);
    return intent;
}

BOOL HTMLConverter::_enterElement(Element& element, BOOL embedded)
{
    String displayValue = _caches->propertyValueForNode(element, CSSPropertyID::Display);
    if (!m_readsAllPresentationIntents && element.hasTagName(blockquoteTag))
        _enterBlockquote();

    if (element.hasTagName(headTag) && !embedded)
        _processHeadElement(element);
    else if ((!m_ignoreUserSelectNoneContent || !m_userSelectNoneStateCache.nodeOnlyContainsUserSelectNone(element)) && (!displayValue.length() || !(displayValue == noneAtom() || displayValue == "table-column"_s || displayValue == "table-column-group"_s))) {
        if (_caches->isBlockElement(element) && !element.hasTagName(brTag) && !(displayValue == "table-cell"_s && ![_textTables count])
            && !(!m_readsAllPresentationIntents && [_textLists count] > 0 && displayValue == "block"_s && !element.hasTagName(liTag) && !element.hasTagName(ulTag) && !element.hasTagName(olTag)))
            _newParagraphForElement(element, element.tagName().createNSString().get(), NO, YES);
        return YES;
    }
    return NO;
}

void HTMLConverter::_addLinkForElement(Element& element, NSRange range)
{
#if ENABLE(DATA_DETECTION)
    if (DataDetection::isDataDetectorElement(element))
        return;
#endif

    RetainPtr urlString = element.getAttribute(hrefAttr).createNSString();
    RetainPtr strippedString = [urlString stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (urlString && [urlString length] > 0 && strippedString && [strippedString length] > 0 && ![strippedString hasPrefix:@"#"]) {
        RetainPtr url = protect(element.document())->encodingParseURL(urlString.get()).createNSURL();
        if (!url)
            url = protect(element.document())->encodingParseURL(strippedString.get()).createNSURL();
        if (!url)
            url = [NSURL _web_URLWithString:strippedString.get() relativeToURL:nil];
        [_attrStr addAttribute:NSLinkAttributeName value:url ? (id)url.get() : (id)urlString.get() range:range];
    }
}

void HTMLConverter::_addTableForElement(Element *tableElement)
{
    RetainPtr<NSTextTable> table = adoptNS([(NSTextTable *)[PlatformNSTextTable alloc] init]);
    CGFloat cellSpacingVal = 1;
    CGFloat cellPaddingVal = 1;
    [table setNumberOfColumns:1];
    [table setLayoutAlgorithm:NSTextTableLayoutAlgorithmAutomatic];
    [table setCollapsesBorders:NO];
    [table setHidesEmptyCells:NO];

    if (tableElement) {
        ASSERT(tableElement);
        Ref coreTableElement = *tableElement;

        RetainPtr cellSpacing = coreTableElement->getAttribute(cellspacingAttr).createNSString();
        if (cellSpacing && [cellSpacing length] > 0 && ![cellSpacing hasSuffix:@"%"])
            cellSpacingVal = [cellSpacing floatValue];
        RetainPtr cellPadding = coreTableElement->getAttribute(cellpaddingAttr).createNSString();
        if (cellPadding && [cellPadding length] > 0 && ![cellPadding hasSuffix:@"%"])
            cellPaddingVal = [cellPadding floatValue];

        _fillInBlock(table.get(), coreTableElement, nil, 0, 0, YES);

        if (_caches->propertyValueForNode(coreTableElement, CSSPropertyID::BorderCollapse) == "collapse"_s) {
            [table setCollapsesBorders:YES];
            cellSpacingVal = 0;
        }
        if (_caches->propertyValueForNode(coreTableElement, CSSPropertyID::EmptyCells) == "hide"_s)
            [table setHidesEmptyCells:YES];
        if (_caches->propertyValueForNode(coreTableElement, CSSPropertyID::TableLayout) == "fixed"_s)
            [table setLayoutAlgorithm:NSTextTableLayoutAlgorithmFixed];
    }

    [_textTables addObject:table.get()];
    [_textTableSpacings addObject:@(cellSpacingVal)];
    [_textTablePaddings addObject:@(cellPaddingVal)];
    [_textTableRows addObject:[NSNumber numberWithInteger:0]];
    [_textTableRowArrays addObject:[NSMutableArray array]];
}

void HTMLConverter::_addTableCellForElement(Element* element)
{
    NSTextTable *table = [_textTables lastObject];
    NSInteger rowNumber = [[_textTableRows lastObject] integerValue];
    NSInteger columnNumber = 0;
    NSInteger rowSpan = 1;
    NSInteger colSpan = 1;
    NSMutableArray *rowArray = [_textTableRowArrays lastObject];
    NSUInteger count = [rowArray count];
    PlatformColor *color = ([_textTableRowBackgroundColors count] > 0) ? [_textTableRowBackgroundColors lastObject] : nil;
    CGFloat cellSpacingVal = [[_textTableSpacings lastObject] floatValue];
    if ([color isEqual:[PlatformColorClass clearColor]]) color = nil;
    for (NSUInteger i = 0; i < count; i++) {
        RetainPtr previousBlock = checked_objc_cast<NSTextTableBlock>([rowArray objectAtIndex:i]);
        if (columnNumber >= [previousBlock startingColumn] && columnNumber < [previousBlock startingColumn] + [previousBlock columnSpan])
            columnNumber = [previousBlock startingColumn] + [previousBlock columnSpan];
    }

    RetainPtr<NSTextTableBlock> block;

    if (element) {
        if (RefPtr tableCellElement = dynamicDowncast<HTMLTableCellElement>(*element)) {
            rowSpan = tableCellElement->rowSpan();
            if (rowSpan < 1)
                rowSpan = 1;
            colSpan = tableCellElement->colSpan();
            if (colSpan < 1)
                colSpan = 1;
        }

        block = adoptNS([[PlatformNSTextTableBlock alloc] initWithTable:table startingRow:rowNumber rowSpan:rowSpan startingColumn:columnNumber columnSpan:colSpan]);

        String verticalAlign;
        if (protect(element->document())->settings().cssVerticalAlignShorthandEnabled()) [[unlikely]] {
            // With 'vertical-align' as the CSS Inline 3 shorthand, table cells follow the same mapping as
            // layout (see verticalAlignForTableCell()).
            if (CheckedPtr style = element->computedStyle()) {
                auto align = verticalAlignForTableCell(*style, element->document().settings().cssVerticalAlignShorthandEnabled());
                if (WTF::holdsAlternative<CSS::Keyword::Middle>(align))
                    verticalAlign = "middle"_s;
                else if (WTF::holdsAlternative<CSS::Keyword::Bottom>(align))
                    verticalAlign = "bottom"_s;
                else if (WTF::holdsAlternative<CSS::Keyword::Baseline>(align))
                    verticalAlign = "baseline"_s;
                else if (WTF::holdsAlternative<CSS::Keyword::Top>(align))
                    verticalAlign = "top"_s;
            }
        } else
            verticalAlign = _caches->propertyValueForNode(*element, CSSPropertyID::VerticalAlign);

        _fillInBlock(block.get(), *element, color, cellSpacingVal / 2, 0, NO);
        if (verticalAlign == "middle"_s)
            [block setVerticalAlignment:NSTextBlockVerticalAlignmentMiddle];
        else if (verticalAlign == "bottom"_s)
            [block setVerticalAlignment:NSTextBlockVerticalAlignmentBottom];
        else if (verticalAlign == "baseline"_s)
            [block setVerticalAlignment:NSTextBlockVerticalAlignmentBaseline];
        else if (verticalAlign == "top"_s)
            [block setVerticalAlignment:NSTextBlockVerticalAlignmentTop];
    } else {
        block = adoptNS([[PlatformNSTextTableBlock alloc] initWithTable:table startingRow:rowNumber rowSpan:rowSpan startingColumn:columnNumber columnSpan:colSpan]);
    }

    [_textBlocks addObject:block.get()];
    [rowArray addObject:block.get()];
    [rowArray sortUsingFunction:_colCompare context:NULL];
}

BOOL HTMLConverter::_processElement(Element& element, NSInteger depth)
{
    BOOL retval = YES;
    BOOL isBlockLevel = _caches->isBlockElement(element);
    String displayValue = _caches->propertyValueForNode(element, CSSPropertyID::Display);
    if (isBlockLevel)
        [_writingDirectionArray removeAllObjects];
    else {
        String bidi = _caches->propertyValueForNode(element, CSSPropertyID::UnicodeBidi);
        if (bidi == "embed"_s) {
            NSUInteger val = NSWritingDirectionEmbedding;
            if (_caches->propertyValueForNode(element, CSSPropertyID::Direction) == "rtl"_s)
                val |= NSWritingDirectionRightToLeft;
            [_writingDirectionArray addObject:[NSNumber numberWithUnsignedInteger:val]];
        } else if (bidi == "bidi-override"_s) {
            NSUInteger val = NSWritingDirectionOverride;
            if (_caches->propertyValueForNode(element, CSSPropertyID::Direction) == "rtl"_s)
                val |= NSWritingDirectionRightToLeft;
            [_writingDirectionArray addObject:[NSNumber numberWithUnsignedInteger:val]];
        }
    }
    if (displayValue == "table"_s || (![_textTables count] && displayValue == "table-row-group"_s)) {
        RefPtr tableElement = &element;
        if (displayValue == "table-row-group"_s) {
            // If we are starting in medias res, the first thing we see may be the tbody, so go up to the table
            tableElement = _blockLevelElementForNode(protect(element.parentInComposedTree()));
            if (!tableElement || _caches->propertyValueForNode(*tableElement, CSSPropertyID::Display) != "table"_s)
                tableElement = &element;
        }
        while ([_textTables count] > [_textBlocks count])
            _addTableCellForElement(nil);
        _addTableForElement(tableElement.get());
    } else if (displayValue == "table-footer-group"_s && [_textTables count] > 0) {
        m_textTableFooters.add((__bridge CFTypeRef)[_textTables lastObject], element);
        retval = NO;
    } else if (displayValue == "table-row"_s && [_textTables count] > 0) {
        auto color = _colorForElement(element, CSSPropertyID::BackgroundColor);
        if (!color)
            color = (PlatformColor *)[PlatformColorClass clearColor];
        [_textTableRowBackgroundColors addObject:color.get()];
    } else if (displayValue == "table-cell"_s) {
        while ([_textTables count] < [_textBlocks count] + 1)
            _addTableForElement(nil);
        _addTableCellForElement(&element);
#if ENABLE(ATTACHMENT_ELEMENT)
    } else if (RefPtr attachment = dynamicDowncast<HTMLAttachmentElement>(element)) {
        if (attachment->file()) {
            RetainPtr url = [NSURL fileURLWithPath:attachment->file()->path().createNSString().get()];
            if (url)
                _addAttachmentForElement(element, url.get(), isBlockLevel, NO);
        }
        retval = NO;
#endif
    } else if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element)) {
#if ENABLE(MULTI_REPRESENTATION_HEIC)
        if (imageElement->isMultiRepresentationHEIC())
            retval = !_addMultiRepresentationHEICAttachmentForImageElement(*imageElement);
#endif
        RetainPtr urlString = element.imageSourceURL().createNSString();
        if (retval && urlString && [urlString length] > 0) {
            RetainPtr url = protect(element.document())->encodingParseURL(urlString.get()).createNSURL();
            if (!url)
                url = [NSURL _web_URLWithString:[urlString stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]] relativeToURL:nil];
#if PLATFORM(IOS_FAMILY)
            BOOL usePlaceholderImage = NO;
#else
            BOOL usePlaceholderImage = YES;
#endif
            if (url)
                _addAttachmentForElement(element, url.get(), isBlockLevel, usePlaceholderImage);
        }
        retval = NO;
    } else if (element.hasTagName(objectTag)) {
        RetainPtr baseString = element.getAttribute(codebaseAttr).createNSString();
        RetainPtr urlString = element.getAttribute(dataAttr).createNSString();
        RetainPtr declareString = element.getAttribute(declareAttr).createNSString();
        if (urlString && [urlString length] > 0 && ![@"true" isEqualToString:declareString.get()]) {
            RetainPtr<NSURL> baseURL;
            RetainPtr<NSURL> url;
            if (baseString && [baseString length] > 0) {
                baseURL = protect(element.document())->encodingParseURL(baseString.get()).createNSURL();
                if (!baseURL)
                    baseURL = [NSURL _web_URLWithString:[baseString stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]] relativeToURL:nil];
            }
            if (baseURL)
                url = [NSURL _web_URLWithString:[urlString stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]] relativeToURL:baseURL.get()];
            if (!url)
                url = protect(element.document())->encodingParseURL(urlString.get()).createNSURL();
            if (!url)
                url = [NSURL _web_URLWithString:[urlString stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]] relativeToURL:nil];
            if (url)
                retval = !_addAttachmentForElement(element, url.get(), isBlockLevel, NO);
        }
    } else if (RefPtr frameElement = dynamicDowncast<HTMLFrameElementBase>(element)) {
        if (RefPtr contentDocument = frameElement->contentDocument()) {
            _traverseNode(*contentDocument, depth + 1, true /* embedded */);
            retval = NO;
        } else if (RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(frameElement->contentFrame())) {
            if (m_markRemoteFrameContentPositions == MarkRemoteFrameContentPositions::Yes)
                _addRemoteFrameMarker(remoteFrame->frameID());
            retval = NO;
        }
    } else if (element.hasTagName(brTag)) {
        RefPtr blockElement = _blockLevelElementForNode(protect(element.parentInComposedTree()));
        RetainPtr breakClass = element.getAttribute(classAttr).createNSString();
        RetainPtr blockTag = blockElement ? blockElement->tagName().createNSString() : nil;
        BOOL isExtraBreak = [AppleInterchangeNewline.createNSString() isEqualToString:breakClass.get()];
        BOOL blockElementIsParagraph = ([@"P" isEqualToString:blockTag.get()] || [@"LI" isEqualToString:blockTag.get()] || ([blockTag hasPrefix:@"H"] && 2 == [blockTag length]));
        if (isExtraBreak)
            _flags.hasTrailingNewline = YES;
        else {
            if (blockElement && blockElementIsParagraph)
                _newLineForElement(element);
            else
                _newParagraphForElement(element, element.tagName().createNSString().get(), YES, NO);
        }
    } else if (element.hasTagName(ulTag)) {
        TextList textList;
        textList.ordered = false;

        if (CheckedPtr renderer = element.renderer())
            textList.styleType = renderer->style().listStyleType();

        [_textLists addObject:textList.createTextList().get()];
    } else if (element.hasTagName(olTag)) {
        TextList textList;
        textList.ordered = true;

        if (CheckedPtr renderer = element.renderer())
            textList.styleType = renderer->style().listStyleType();

        if (RefPtr olElement = dynamicDowncast<HTMLOListElement>(element))
            textList.startingItemNumber = olElement->start();
        else
            textList.startingItemNumber = 1;

        [_textLists addObject:textList.createTextList().get()];
    } else if (element.hasTagName(qTag)) {
        _addQuoteForElement(element, YES, _quoteLevel++);
    } else if (element.hasTagName(inputTag)) {
        if (RefPtr inputElement = dynamicDowncast<HTMLInputElement>(element)) {
            if (inputElement->type() == textAtom()) {
                RetainPtr value = inputElement->value()->createNSString();
                if (value && [value length] > 0)
                    _addValue(value.get(), element);
            }
        }
    } else if (element.hasTagName(textareaTag)) {
        if (RefPtr textAreaElement = dynamicDowncast<HTMLTextAreaElement>(element)) {
            RetainPtr value = textAreaElement->value()->createNSString();
            if (value && [value length] > 0)
                _addValue(value.get(), element);
        }
        retval = NO;
    } else if (m_readsAllPresentationIntents && !element.hasChildNodes() && presentationIntentKindForElement(element) == NSPresentationIntentKindThematicBreak) {
        // Only a childless element like <hr> gets the break character, so it never lands among other content.
        _addValue(adoptNS([[NSString alloc] initWithCharacters:&WebThematicBreakCharacter length:1]), element);
    }
    return retval;
}

// The item of the given list that contains the intent, skipping items of lists nested inside it.
static RetainPtr<NSPresentationIntent> listItemIntentInList(NSPresentationIntent *intent, NSPresentationIntent *listIntent)
{
    if (!listIntent)
        return nil;
    for (; intent; intent = intent.parentIntent) {
        if (intent.intentKind == NSPresentationIntentKindListItem && intent.parentIntent && intent.parentIntent.identity == listIntent.identity)
            return intent;
    }
    return nil;
}

void HTMLConverter::_addMarkersToList(NSTextList *list, NSRange range, NSPresentationIntent *listIntent)
{
    NSInteger itemNum = [list startingItemNumber];
    NSString *string = [_attrStr string];
    RetainPtr<NSString> stringToInsert;
    NSDictionary *attrsToInsert = nil;
    RetainPtr<NSParagraphStyle> paragraphStyle;
    NSTextTab *tab = nil;
    RetainPtr<NSTextTab> tabToRemove;
    NSRange paragraphRange;
    NSRange styleRange;
    NSUInteger textLength = [_attrStr length];
    NSUInteger listIndex;
    NSUInteger insertLength;
    NSUInteger i;
    NSUInteger count;
    RetainPtr<NSArray> textLists;
    CGFloat markerLocation;
    CGFloat listLocation;
    RetainPtr<NSPresentationIntent> previousListItemIntent;

    if (range.length == 0 || range.location >= textLength)
        return;
    if (NSMaxRange(range) > textLength)
        range.length = textLength - range.location;
    paragraphStyle = dynamic_objc_cast<NSParagraphStyle>([_attrStr attribute:NSParagraphStyleAttributeName atIndex:range.location effectiveRange:NULL]);
    if (paragraphStyle) {
        textLists = [paragraphStyle textLists];
        listIndex = [textLists indexOfObject:list];
        if (textLists && listIndex != NSNotFound) {
            for (NSUInteger idx = range.location; idx < NSMaxRange(range);) {
                paragraphRange = [string paragraphRangeForRange:NSMakeRange(idx, 0)];
                paragraphStyle = dynamic_objc_cast<NSParagraphStyle>([_attrStr attribute:NSParagraphStyleAttributeName atIndex:idx effectiveRange:&styleRange]);
                if ([[paragraphStyle textLists] count] == listIndex + 1) {
                    if (m_readsAllPresentationIntents) {
                        // Each block in a list item is its own paragraph, but only the item's first paragraph gets a marker.
                        RetainPtr listItemIntent = listItemIntentInList(dynamic_objc_cast<NSPresentationIntent>([_attrStr attribute:NSPresentationIntentAttributeName atIndex:paragraphRange.location effectiveRange:NULL]), listIntent);
                        if (listItemIntent && previousListItemIntent && [listItemIntent identity] == [previousListItemIntent identity]) {
                            RetainPtr newStyle = adoptNS([paragraphStyle mutableCopy]);
                            listLocation = (listIndex + 1) * 36;
                            [newStyle setFirstLineHeadIndent:listLocation];
                            [newStyle setHeadIndent:listLocation];
                            [_attrStr addAttribute:NSParagraphStyleAttributeName value:newStyle range:paragraphRange];
                            idx = NSMaxRange(paragraphRange);
                            continue;
                        }
                        previousListItemIntent = WTF::move(listItemIntent);
                    }
                    stringToInsert = [NSString stringWithFormat:@"\t%@\t", [list markerForItemNumber:itemNum++]];
                    insertLength = [stringToInsert length];
                    attrsToInsert = [PlatformNSTextList _standardMarkerAttributesForAttributes:[_attrStr attributesAtIndex:paragraphRange.location effectiveRange:NULL]];
                    RetainPtr<NSPresentationIntent> paragraphIntent;
                    if (m_readsAllPresentationIntents)
                        paragraphIntent = dynamic_objc_cast<NSPresentationIntent>([_attrStr attribute:NSPresentationIntentAttributeName atIndex:paragraphRange.location effectiveRange:NULL]);

                    [_attrStr replaceCharactersInRange:NSMakeRange(paragraphRange.location, 0) withString:stringToInsert.get()];
                    [_attrStr setAttributes:attrsToInsert range:NSMakeRange(paragraphRange.location, insertLength)];
                    // _standardMarkerAttributesForAttributes: is not known to keep other attributes, so give the marker the intent of the paragraph it starts.
                    if (paragraphIntent)
                        [_attrStr addAttribute:NSPresentationIntentAttributeName value:paragraphIntent range:NSMakeRange(paragraphRange.location, insertLength)];
                    range.length += insertLength;
                    paragraphRange.length += insertLength;
                    if (paragraphRange.location < _domRangeStartIndex)
                        _domRangeStartIndex += insertLength;

                    auto newStyle = adoptNS([paragraphStyle mutableCopy]);
                    listLocation = (listIndex + 1) * 36;
                    markerLocation = listLocation - 25;
                    [newStyle setFirstLineHeadIndent:0];
                    [newStyle setHeadIndent:listLocation];
                    while ((count = [[newStyle tabStops] count]) > 0) {
                        for (i = 0, tabToRemove = nil; !tabToRemove && i < count; i++) {
                            tab = [[newStyle tabStops] objectAtIndex:i];
                            if ([tab location] <= listLocation)
                                tabToRemove = tab;
                        }
                        if (tabToRemove)
                            [newStyle removeTabStop:tab];
                        else
                            break;
                    }
                    [newStyle addTabStop:checked_objc_cast<NSTextTab>(adoptNS([[PlatformNSTextTab alloc] initWithTextAlignment:NSTextAlignmentLeft location:markerLocation options:@{ }]))];
                    [newStyle addTabStop:checked_objc_cast<NSTextTab>(adoptNS([[PlatformNSTextTab alloc] initWithTextAlignment:NSTextAlignmentNatural location:listLocation options:@{ }]))];
                    [_attrStr addAttribute:NSParagraphStyleAttributeName value:newStyle.get() range:paragraphRange];

                    idx = NSMaxRange(paragraphRange);
                } else {
                    // skip any deeper-nested lists
                    idx = NSMaxRange(styleRange);
                }
            }
        }
    }
}

void HTMLConverter::_exitElement(Element& element, NSInteger depth, NSUInteger startIndex)
{
    String displayValue = _caches->propertyValueForNode(element, CSSPropertyID::Display);
    NSRange range = NSMakeRange(startIndex, [_attrStr length] - startIndex);
    if (range.length > 0 && element.hasTagName(aTag))
        _addLinkForElement(element, range);
    if (!_flags.reachedEnd && _caches->isBlockElement(element)) {
        [_writingDirectionArray removeAllObjects];
        if (displayValue == "table-cell"_s && ![_textBlocks count]) {
            _newTabForElement(element);
        } else if (!m_readsAllPresentationIntents && [_textLists count] > 0 && displayValue == "block"_s && !element.hasTagName(liTag) && !element.hasTagName(ulTag) && !element.hasTagName(olTag)) {
            _newLineForElement(element);
        } else {
            _newParagraphForElement(element, element.tagName().createNSString().get(), !range.length, YES);
        }
    } else if ([_writingDirectionArray count] > 0) {
        String bidi = _caches->propertyValueForNode(element, CSSPropertyID::UnicodeBidi);
        if (bidi == "embed"_s || bidi == "bidi-override"_s)
            [_writingDirectionArray removeLastObject];
    }
    range = NSMakeRange(startIndex, [_attrStr length] - startIndex);
    if (displayValue == "table"_s && [_textTables count] > 0) {
        NSTextTable *key = [_textTables lastObject];
        RefPtr footer = m_textTableFooters.get((__bridge CFTypeRef)key);
        while ([_textTables count] < [_textBlocks count] + 1)
            [_textBlocks removeLastObject];
        if (footer) {
            _traverseFooterNode(*footer, depth + 1);
            m_textTableFooters.remove((__bridge CFTypeRef)key);
        }
        [_textTables removeLastObject];
        [_textTableSpacings removeLastObject];
        [_textTablePaddings removeLastObject];
        [_textTableRows removeLastObject];
        [_textTableRowArrays removeLastObject];
    } else if (displayValue == "table-row"_s && [_textTables count] > 0) {
        NSTextTable *table = [_textTables lastObject];
        RetainPtr<NSTextTableBlock> block;
        NSMutableArray *rowArray = [_textTableRowArrays lastObject];
        RetainPtr<NSMutableArray> previousRowArray;
        NSUInteger i, count;
        auto numberOfColumns = [table numberOfColumns];
        NSInteger openColumn;
        NSInteger rowNumber = [[_textTableRows lastObject] integerValue];
        do {
            rowNumber++;
            previousRowArray = rowArray;
            rowArray = [NSMutableArray array];
            count = [previousRowArray count];
            for (i = 0; i < count; i++) {
                block = checked_objc_cast<NSTextTableBlock>([previousRowArray objectAtIndex:i]);
                if ([block startingColumn] + [block columnSpan] > static_cast<NSInteger>(numberOfColumns))
                    numberOfColumns = [block startingColumn] + [block columnSpan];

                if ([block startingRow] + [block rowSpan] > rowNumber)
                    [rowArray addObject:block.get()];
            }
            count = [rowArray count];
            openColumn = 0;
            for (i = 0; i < count; i++) {
                block = checked_objc_cast<NSTextTableBlock>([rowArray objectAtIndex:i]);
                if (openColumn >= [block startingColumn] && openColumn < [block startingColumn] + [block columnSpan]) openColumn = [block startingColumn] + [block columnSpan];
            }
        } while (openColumn >= static_cast<NSInteger>(numberOfColumns));
        if (numberOfColumns > [table numberOfColumns])
            [table setNumberOfColumns:numberOfColumns];
        [_textTableRows removeLastObject];
        [_textTableRows addObject:[NSNumber numberWithInteger:rowNumber]];
        [_textTableRowArrays removeLastObject];
        [_textTableRowArrays addObject:rowArray];
        if ([_textTableRowBackgroundColors count] > 0)
            [_textTableRowBackgroundColors removeLastObject];
    } else if (displayValue == "table-cell"_s && [_textBlocks count] > 0) {
        while ([_textTables count] > [_textBlocks count]) {
            [_textTables removeLastObject];
            [_textTableSpacings removeLastObject];
            [_textTablePaddings removeLastObject];
            [_textTableRows removeLastObject];
            [_textTableRowArrays removeLastObject];
        }
        [_textBlocks removeLastObject];
    } else if ((element.hasTagName(ulTag) || element.hasTagName(olTag)) && [_textLists count] > 0) {
        NSTextList *list = [_textLists lastObject];
        RetainPtr<NSPresentationIntent> listIntent;
        if (m_readsAllPresentationIntents)
            listIntent = _presentationIntentForElement(element);
        _addMarkersToList(list, range, listIntent);
        [_textLists removeLastObject];
    } else if (element.hasTagName(qTag)) {
        _addQuoteForElement(element, NO, --_quoteLevel);
    } else if (element.hasTagName(spanTag)) {
        RetainPtr className = element.getAttribute(classAttr).createNSString();
        RetainPtr<NSMutableString> mutableString;
        NSUInteger i, count = 0;
        unichar c;
        if ([@"Apple-converted-space" isEqualToString:className.get()]) {
            mutableString = [_attrStr mutableString];
            for (i = range.location; i < NSMaxRange(range); i++) {
                c = [mutableString characterAtIndex:i];
                if (0xa0 == c)
                    [mutableString replaceCharactersInRange:NSMakeRange(i, 1) withString:@" "];
            }
        } else if ([@"Apple-converted-tab" isEqualToString:className.get()]) {
            mutableString = [_attrStr mutableString];
            for (i = range.location; i < NSMaxRange(range); i++) {
                NSRange rangeToReplace = NSMakeRange(NSNotFound, 0);
                c = [mutableString characterAtIndex:i];
                if (' ' == c || 0xa0 == c) {
                    count++;
                    if (count >= 4 || i + 1 >= NSMaxRange(range))
                        rangeToReplace = NSMakeRange(i + 1 - count, count);
                } else {
                    if (count > 0)
                        rangeToReplace = NSMakeRange(i - count, count);
                }
                if (rangeToReplace.length > 0) {
                    [mutableString replaceCharactersInRange:rangeToReplace withString:@"\t"];
                    range.length -= (rangeToReplace.length - 1);
                    i -= (rangeToReplace.length - 1);
                    if (NSMaxRange(rangeToReplace) <= _domRangeStartIndex) {
                        _domRangeStartIndex -= (rangeToReplace.length - 1);
                    } else if (rangeToReplace.location < _domRangeStartIndex) {
                        _domRangeStartIndex = rangeToReplace.location;
                    }
                    count = 0;
                }
            }
        }
    }

    if (!m_readsAllPresentationIntents && element.hasTagName(blockquoteTag))
        _exitBlockquote();
}

void HTMLConverter::_processText(Text& text)
{
    if (m_ignoreUserSelectNoneContent && m_userSelectNoneStateCache.nodeOnlyContainsUserSelectNone(text))
        return;
    NSUInteger textLength = [_attrStr length];
    unichar lastChar = (textLength > 0) ? [[_attrStr string] characterAtIndex:textLength - 1] : '\n';
    BOOL suppressLeadingSpace = ((_flags.isSoft && lastChar == ' ') || lastChar == '\n' || lastChar == '\r' || lastChar == '\t' || lastChar == NSParagraphSeparatorCharacter || lastChar == NSLineSeparatorCharacter || lastChar == NSFormFeedCharacter || lastChar == WebNextLineCharacter);
    NSRange rangeToReplace = NSMakeRange(textLength, 0);

    String originalString = text.data();
    unsigned startOffset = 0;
    unsigned endOffset = originalString.length();
    if (&text == m_start.containerNode()) {
        startOffset = m_start.offsetInContainerNode();
        _domRangeStartIndex = [_attrStr length];
        _flags.reachedStart = YES;
    }
    if (&text == m_end.containerNode()) {
        endOffset = m_end.offsetInContainerNode();
        _flags.reachedEnd = YES;
    }
    if ((startOffset > 0 || endOffset < originalString.length()) && endOffset >= startOffset)
        originalString = originalString.substring(startOffset, endOffset - startOffset);
    String outputString = originalString;

    // FIXME: Use RenderText's content instead.
    bool wasSpace = false;
    if (_caches->propertyValueForNode(text, CSSPropertyID::WhiteSpace).startsWith("pre"_s)) {
        if (textLength && originalString.length() && _flags.isSoft) {
            unichar c = originalString.codeUnitAt(0);
            if (c == '\n' || c == '\r' || c == NSParagraphSeparatorCharacter || c == NSLineSeparatorCharacter || c == NSFormFeedCharacter || c == WebNextLineCharacter)
                rangeToReplace = NSMakeRange(textLength - 1, 1);
        }
        if (m_readsAllPresentationIntents) {
            RetainPtr<NSPresentationIntent> intent;
            if (RefPtr parent = text.parentElementInComposedTree())
                intent = _presentationIntentForElement(*parent);
            if (intent && [intent intentKind] != NSPresentationIntentKindCodeBlock) {
                unsigned firstReplacedIndex = rangeToReplace.length ? 1 : 0;
                outputString = makeString(StringView { outputString }.left(firstReplacedIndex), makeStringByReplacingAll(outputString.substring(firstReplacedIndex), '\n', NSLineSeparatorCharacter));
            }
        }
    } else {
        unsigned count = originalString.length();
        bool wasLeading = true;
        StringBuilder builder;
        Latin1Character noBreakSpaceRepresentation = 0;
        for (unsigned i = 0; i < count; i++) {
            char16_t c = originalString.codeUnitAt(i);
            bool isWhitespace = c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == 0xc || c == 0x200b;
            if (isWhitespace)
                wasSpace = (!wasLeading || !suppressLeadingSpace);
            else {
                if (wasSpace)
                    builder.append(' ');
                if (c != noBreakSpace)
                    builder.append(c);
                else {
                    if (!noBreakSpaceRepresentation)
                        noBreakSpaceRepresentation = _caches->propertyValueForNode(text, CSSPropertyID::WebkitNbspMode) == "space"_s ? ' ' : noBreakSpace;
                    builder.append(noBreakSpaceRepresentation);
                }
                wasSpace = false;
                wasLeading = false;
            }
        }
        if (wasSpace)
            builder.append(' ');
        outputString = builder.toString();
    }

    if (outputString.length()) {
        String textTransform = _caches->propertyValueForNode(text, CSSPropertyID::TextTransform);
        if (textTransform == "capitalize"_s)
            outputString = capitalize(outputString, nullAtom()); // FIXME: Needs to take locale into account to work correctly.
        else if (textTransform == "uppercase"_s)
            outputString = outputString.convertToUppercaseWithoutLocale(); // FIXME: Needs locale to work correctly.
        else if (textTransform == "lowercase"_s)
            outputString = outputString.convertToLowercaseWithoutLocale(); // FIXME: Needs locale to work correctly.

        [_attrStr replaceCharactersInRange:rangeToReplace withString:outputString.createNSString().get()];
        rangeToReplace.length = outputString.length();
        if (rangeToReplace.length)
            [_attrStr setAttributes:aggregatedAttributesForAncestors(text).get() range:rangeToReplace];
        _flags.isSoft = wasSpace;
    }
}

void HTMLConverter::_traverseNode(Node& node, unsigned depth, bool embedded)
{
    if (_flags.reachedEnd)
        return;
    if (!_flags.reachedStart && !_caches->isAncestorsOfStartToBeConverted(node))
        return;

    unsigned startOffset = 0;
    unsigned endOffset = UINT_MAX;
    bool isStart = false;
    bool isEnd = false;
    if (&node == m_start.containerNode()) {
        startOffset = m_start.computeOffsetInContainerNode();
        isStart = true;
        _flags.reachedStart = YES;
    }
    if (&node == m_end.containerNode()) {
        endOffset = m_end.computeOffsetInContainerNode();
        isEnd = true;
    }

    if (node.isDocumentNode() || node.isDocumentFragment()) {
        RefPtr child = node.firstChild();
        ASSERT(child == firstChildInComposedTreeIgnoringUserAgentShadow(node));
        for (NSUInteger i = 0; child; i++) {
            if (isStart && i == startOffset)
                _domRangeStartIndex = [_attrStr length];
            if ((!isStart || startOffset <= i) && (!isEnd || endOffset > i))
                _traverseNode(*child, depth + 1, embedded);
            if (isEnd && i + 1 >= endOffset)
                _flags.reachedEnd = YES;
            if (_flags.reachedEnd)
                break;
            ASSERT(child->nextSibling() == nextSiblingInComposedTreeIgnoringUserAgentShadow(*child));
            child = child->nextSibling();
        }
    } else if (RefPtr element = dynamicDowncast<Element>(node)) {
        if (_enterElement(*element, embedded)) {
            NSUInteger startIndex = [_attrStr length];
            if (_processElement(*element, depth)) {
                if (RefPtr shadowRoot = shadowRootIgnoringUserAgentShadow(*element)) // Traverse through shadow root to detect start and end.
                    _traverseNode(*shadowRoot, depth + 1, embedded);
                else {
                    RefPtr child = firstChildInComposedTreeIgnoringUserAgentShadow(node);
                    for (NSUInteger i = 0; child; i++) {
                        if (isStart && i == startOffset)
                            _domRangeStartIndex = [_attrStr length];
                        if ((!isStart || startOffset <= i) && (!isEnd || endOffset > i))
                            _traverseNode(*child, depth + 1, embedded);
                        if (isEnd && i + 1 >= endOffset)
                            _flags.reachedEnd = YES;
                        if (_flags.reachedEnd)
                            break;
                        child = nextSiblingInComposedTreeIgnoringUserAgentShadow(*child);
                    }
                }
                _exitElement(*element, depth, std::min(startIndex, [_attrStr length]));
            }
        }
    } else if (RefPtr text = dynamicDowncast<Text>(node))
        _processText(*text);

    if (isEnd)
        _flags.reachedEnd = YES;
}

void HTMLConverter::_traverseFooterNode(Element& element, unsigned depth)
{
    if (_flags.reachedEnd)
        return;
    if (!_flags.reachedStart && !_caches->isAncestorsOfStartToBeConverted(element))
        return;

    unsigned startOffset = 0;
    unsigned endOffset = UINT_MAX;
    bool isStart = false;
    bool isEnd = false;
    if (&element == m_start.containerNode()) {
        startOffset = m_start.computeOffsetInContainerNode();
        isStart = true;
        _flags.reachedStart = YES;
    }
    if (&element == m_end.containerNode()) {
        endOffset = m_end.computeOffsetInContainerNode();
        isEnd = true;
    }

    if (_enterElement(element, YES)) {
        NSUInteger startIndex = [_attrStr length];
        if (_processElement(element, depth)) {
            RefPtr child = firstChildInComposedTreeIgnoringUserAgentShadow(element);
            for (NSUInteger i = 0; child; i++) {
                if (isStart && i == startOffset)
                    _domRangeStartIndex = [_attrStr length];
                if ((!isStart || startOffset <= i) && (!isEnd || endOffset > i))
                    _traverseNode(*child, depth + 1, true /* embedded */);
                if (isEnd && i + 1 >= endOffset)
                    _flags.reachedEnd = YES;
                if (_flags.reachedEnd)
                    break;
                child = nextSiblingInComposedTreeIgnoringUserAgentShadow(*child);
            }
            _exitElement(element, depth, startIndex);
        }
    }
    if (isEnd)
        _flags.reachedEnd = YES;
}

void HTMLConverter::_adjustTrailingNewline()
{
    NSUInteger textLength = [_attrStr length];
    unichar lastChar = (textLength > 0) ? [[_attrStr string] characterAtIndex:textLength - 1] : 0;
    BOOL alreadyHasTrailingNewline = (lastChar == '\n' || lastChar == '\r' || lastChar == NSParagraphSeparatorCharacter || lastChar == NSLineSeparatorCharacter || lastChar == WebNextLineCharacter);
    if (_flags.hasTrailingNewline && !alreadyHasTrailingNewline)
        [_attrStr replaceCharactersInRange:NSMakeRange(textLength, 0) withString:@"\n"];
}

RefPtr<Node> HTMLConverterCaches::cacheAncestorsOfStartToBeConverted(const Position& start, const Position& end)
{
    RefPtr commonAncestor = commonInclusiveAncestor(start, end);
    RefPtr ancestor = start.containerNode();

    while (ancestor) {
        m_ancestorsUnderCommonAncestor.add(*ancestor);
        if (ancestor == commonAncestor)
            break;
        ancestor = ancestor->parentInComposedTree();
    }

    return commonAncestor;
}

namespace WebCore {

// This function supports more HTML features than the editing variant below, such as tables.
NSString *remoteFrameIdentifierAttributeName()
{
    return @"WebKitRemoteFrameIdentifier";
}

RetainPtr<NSAttributedString> attributedStringByReplacingRemoteFrameMarkers(RetainPtr<NSAttributedString>&& string, const HashMap<FrameIdentifier, AttributedString>& remoteFrameContent)
{
    HashMap<String, AttributedString> contentByFrameIdentifier;
    for (auto& [frameIdentifier, content] : borrow(remoteFrameContent))
        contentByFrameIdentifier.set(makeString(frameIdentifier.toUInt64()), content);

    RetainPtr result = adoptNS([[NSMutableAttributedString alloc] initWithAttributedString:string]);
    HashSet<String> replacedFrameIdentifiers;
    while (true) {
        Vector<std::pair<NSRange, String>> markers;
        [result enumerateAttribute:protect(remoteFrameIdentifierAttributeName()) inRange:NSMakeRange(0, [result length]) options:0 usingBlock:[&](id value, NSRange range, BOOL *) {
            if (RetainPtr identifier = dynamic_objc_cast<NSString>(value))
                markers.append({ range, identifier.get() });
        }];

        if (markers.isEmpty())
            break;

        // Replace back to front so that each range stays valid as earlier ones are substituted.
        for (auto& [range, frameIdentifier] : borrow(markers).get() | std::views::reverse) {
            RetainPtr<NSAttributedString> content;
            if (replacedFrameIdentifiers.add(frameIdentifier).isNewEntry) {
                Borrow borrowedContentByFrameIdentifier { contentByFrameIdentifier };
                if (auto it = borrowedContentByFrameIdentifier->find(frameIdentifier); it != borrowedContentByFrameIdentifier->end())
                    content = it->value.nsAttributedString();
            }

            if (content)
                [result replaceCharactersInRange:range withAttributedString:content];
            else
                [result deleteCharactersInRange:range];
        }
    }
    return result;
}

#if ASSERT_ENABLED

bool containsRemoteFrameContentMarkers(NSAttributedString *string)
{
    __block bool foundMarker = false;
    [string enumerateAttribute:remoteFrameIdentifierAttributeName() inRange:NSMakeRange(0, string.length) options:0 usingBlock:^(id value, NSRange, BOOL *stop) {
        if (!value)
            return;

        foundMarker = true;
        *stop = YES;
    }];
    return foundMarker;
}

#endif // ASSERT_ENABLED

AttributedString attributedString(const SimpleRange& range, IgnoreUserSelectNone treatment, MarkRemoteFrameContentPositions markRemoteFrameContentPositions)
{
    return HTMLConverter { range, treatment, markRemoteFrameContentPositions }.convert();
}

void setPresentationIntentHTMLInterchangeEnabledForTesting(std::optional<bool> enabled)
{
    presentationIntentHTMLInterchangeEnabledForTesting = enabled;
}

Vector<BlockPresentationIntent> blockPresentationIntentsAtPosition(const Position& position)
{
    if (!presentationIntentHTMLInterchangeEnabled())
        return { };

    RefPtr container = position.containerNode();
    if (!container)
        return { };

    // The editable root and the blocks around it hold the content being edited rather than being part of it, and
    // applying a block intent cannot change them, so even <h1 contenteditable> reports no intent of its own.
    RefPtr editableRoot = highestEditableRoot(position);
    if (!editableRoot)
        return { };

    RefPtr element = dynamicDowncast<Element>(*container);
    if (!element)
        element = container->parentElement();

    Vector<BlockPresentationIntent> intents;
    for (; element && element != editableRoot; element = element->parentElement()) {
        if (auto intent = blockPresentationIntentForElement(*element))
            intents.append(WTF::move(*intent));
    }
    intents.reverse();
    return intents;
}

}
