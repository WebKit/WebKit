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

#import "config.h"
#import "AccessibilityUIElementIOS.h"

#import "AccessibilityCommonCocoa.h"
#import "AccessibilityNotificationHandler.h"
#import "InjectedBundle.h"
#import "InjectedBundlePage.h"
#import <Foundation/Foundation.h>
#import <JavaScriptCore/JSStringRefCF.h>
#import <UIKit/UIKit.h>
#import <WebCore/TextGranularity.h>
#import <WebKit/WKBundleFrame.h>
#import <pal/spi/ios/AXRuntimeSPI.h>
#import <wtf/RetainPtr.h>
#import <wtf/SoftLinking.h>
#import <wtf/Vector.h>
#import <wtf/cocoa/VectorCocoa.h>

#if HAVE(ACCESSIBILITY_FRAMEWORK)
#import <Accessibility/Accessibility.h>
#endif

typedef void (*AXPostedNotificationCallback)(id element, NSString* notification, void* context);

@interface NSObject (UIAccessibilityHidden)
- (NSString *)accessibilityBrailleLabel;
- (NSString *)accessibilityBrailleRoleDescription;
- (id)accessibilityFocusedUIElement;
- (id)accessibilityHitTest:(CGPoint)point;
- (NSString *)accessibilityLanguage;
- (id)accessibilityLinkedElement;
- (id)accessibilityTitleElement;
- (NSRange)accessibilityColumnRange;
- (NSRange)accessibilityRowRange;
- (id)accessibilityElementForRow:(NSInteger)row andColumn:(NSInteger)column;
- (NSURL *)accessibilityURL;
- (NSArray *)accessibilityHeaderElements;
- (NSString *)accessibilityDatetimeValue;
- (NSArray *)accessibilityDetailsElements;
- (NSArray *)accessibilityErrorMessageElements;
- (id)accessibilityFormOwnerElement;
- (NSArray *)accessibilityMathPostscripts;
- (NSArray *)accessibilityMathPrescripts;
- (NSString *)accessibilityPlaceholderValue;
- (NSString *)stringForRange:(NSRange)range;
- (NSAttributedString *)attributedStringForRange:(NSRange)range;
- (NSAttributedString *)attributedStringForElement;
- (NSString *)selectionRangeString;
- (NSArray *)lineRectsAndText;
- (CGPoint)accessibilityClickPoint;
- (void)accessibilityModifySelection:(WebCore::TextGranularity)granularity increase:(BOOL)increase;
- (NSDictionary<NSString *, id> *)_accessibilityResolvedEditingStyles;
- (NSRange)_accessibilitySelectedTextRange;
- (void)_accessibilitySetSelectedTextRange:(NSRange)range;
- (BOOL)accessibilityReplaceRange:(NSRange)range withText:(NSString *)string;
- (BOOL)accessibilityInsertText:(NSString *)text;
- (void)accessibilitySetPostedNotificationCallback:(AXPostedNotificationCallback)function withContext:(void*)context;
- (CGFloat)_accessibilityMinValue;
- (CGFloat)_accessibilityMaxValue;
- (void)_accessibilitySetValue:(NSString *)value;
- (void)_accessibilitySetFocus:(BOOL)focus;
- (BOOL)_accessibilityIsFocusedForTesting;
- (BOOL)_accessibilityIsSwitch;
- (void)_accessibilityActivate;
- (UIAccessibilityTraits)_axSelectedTrait;
- (UIAccessibilityTraits)_axTextAreaTrait;
- (UIAccessibilityTraits)_axSearchFieldTrait;
- (UIAccessibilityTraits)_axVisitedTrait;
- (NSString *)accessibilityCurrentState;
- (NSUInteger)accessibilityRowCount;
- (NSUInteger)accessibilityColumnCount;
- (NSUInteger)accessibilityARIARowCount;
- (NSUInteger)accessibilityARIAColumnCount;
- (NSUInteger)accessibilityARIARowIndex;
- (NSUInteger)accessibilityARIAColumnIndex;
- (NSString *)accessibilityRowIndexDescription;
- (NSString *)accessibilityColumnIndexDescription;
- (BOOL)accessibilityARIAIsBusy;
- (BOOL)accessibilityARIALiveRegionIsAtomic;
- (NSString *)accessibilityARIALiveRegionStatus;
- (NSString *)accessibilityARIARelevantStatus;
- (NSString *)accessibilityInvalidStatus;
- (UIAccessibilityTraits)_axTextEntryTrait;
- (UIAccessibilityTraits)_axTabBarTrait;
- (UIAccessibilityTraits)_axMenuItemTrait;
- (UIAccessibilityTraits)_axPopupButtonTrait;
- (UIAccessibilityTraits)_axButtonTrait;
- (UIAccessibilityTraits)_axReadOnlyTrait;
- (id)_accessibilityFieldsetAncestor;
- (BOOL)_accessibilityHasTouchEventListener;
- (NSString *)accessibilityExpandedTextValue;
- (NSString *)accessibilitySortDirection;
- (BOOL)accessibilityIsExpanded;
- (BOOL)accessibilitySupportsARIAExpanded;
- (BOOL)accessibilityIsIndeterminate;
- (NSUInteger)accessibilityBlockquoteLevel;
- (NSArray *)accessibilityFindMatchingObjects:(NSDictionary *)parameters;
- (NSArray<NSString *> *)accessibilitySpeechHint;
- (BOOL)_accessibilityIsStrongPasswordField;
- (CGRect)accessibilityVisibleContentRect;
- (BOOL)_accessibilityScrollToVisible;
- (NSString *)accessibilityTextualContext;
- (NSString *)accessibilityMathEncloseNotation;
- (NSString *)accessibilityRoleDescription;
- (BOOL)accessibilityHasPopup;
- (NSString *)accessibilityPopupValue;
- (NSString *)accessibilityColorStringValue;
- (BOOL)accessibilityIsInDescriptionListDefinition;
- (BOOL)accessibilityIsInDescriptionListTerm;
- (BOOL)_accessibilityIsInTableCell;
- (BOOL)accessibilityIsAttributeSettable:(NSString *)attributeName;
- (BOOL)accessibilityIsRequired;
- (id)_accessibilityTableAncestor;
- (id)_accessibilityLandmarkAncestor;
- (id)_accessibilityListAncestor;
- (id)_accessibilityPhotoDescription;
- (NSValue *)accessibilityImageDataSize;
- (NSData *)accessibilityImageDataWithParameters:(NSDictionary *)parameters;
- (NSArray *)accessibilityImageOverlayElements;
- (NSRange)accessibilityVisibleCharacterRange;
- (NSString *)_accessibilityWebRoleAsString;
- (BOOL)accessibilityIsDeletion;
- (BOOL)accessibilityIsInsertion;
- (BOOL)accessibilityIsFirstItemInSuggestion;
- (BOOL)accessibilityIsLastItemInSuggestion;
- (BOOL)accessibilityIsMarkAnnotation;
- (BOOL)_accessibilityIsFrameGeometryInitialized;

// TextMarker related
- (NSArray *)textMarkerRange;
- (NSInteger)lengthForTextMarkers:(NSArray *)textMarkers;
- (NSString *)stringForTextMarkers:(NSArray *)markers;
- (NSArray *)textRectsFromMarkers:(NSArray *)markers withText:(NSString *)text;
- (id)startOrEndTextMarkerForTextMarkers:(NSArray*)textMarkers isStart:(BOOL)isStart;
- (NSArray *)textMarkerRangeForMarkers:(NSArray *)textMarkers;
- (NSInteger)positionForTextMarker:(id)marker;
- (id)nextMarkerForMarker:(id)marker;
- (id)previousMarkerForMarker:(id)marker;
- (id)accessibilityObjectForTextMarker:(id)marker;
- (id)lineStartMarkerForMarker:(id)marker;
- (id)lineEndMarkerForMarker:(id)marker;
- (id)paragraphStartMarkerForMarker:(id)marker;
- (id)paragraphEndMarkerForMarker:(id)marker;
- (id)sentenceStartMarkerForMarker:(id)marker;
- (id)sentenceEndMarkerForMarker:(id)marker;
- (NSArray *)misspellingTextMarkerRange:(NSArray *)startTextMarkerRange forward:(BOOL)forward;
- (NSArray *)textMarkerRangeFromMarkers:(NSArray *)markers withText:(NSString *)text;
- (NSAttributedString *)_attributedStringForTextMarkerRangeForTesting:(NSArray *)markers;
- (NSArray *)_associatedActionElements;
- (NSNumber *)lineNumberForIndex:(NSUInteger)index;
@end

@interface NSObject (WebAccessibilityObjectWrapperPrivate)
- (NSString *)accessibilityDOMIdentifier;
- (CGPathRef)_accessibilityPath;
- (CGPoint)_accessibilityPageRelativeLocation;
- (CGRect)accessibilityElementRect;
@end

#if !PLATFORM(MACCATALYST)
SOFT_LINK_PRIVATE_FRAMEWORK_OPTIONAL(AXRuntime)
SOFT_LINK_CLASS_OPTIONAL(AXRuntime, AXRemoteElement)
#endif

namespace WTR {

static RefPtr<OpaqueJSString> concatenateAttributeAndValue(NSString *attribute, NSString *value)
{
    Vector<UniChar> buffer([attribute length]);
    [attribute getCharacters:buffer.mutableSpan().data()];
    buffer.append(':');
    buffer.append(' ');

    Vector<UniChar> valueBuffer([value length]);
    [value getCharacters:valueBuffer.mutableSpan().data()];
    buffer.appendVector(valueBuffer);

    return adoptRef(JSStringCreateWithCharacters(buffer.span().data(), buffer.size()));
}

// Factory method
Ref<AccessibilityUIElementIOS> AccessibilityUIElementIOS::create(PlatformUIElement element)
{
    return adoptRef(*new AccessibilityUIElementIOS(element));
}

Ref<AccessibilityUIElementIOS> AccessibilityUIElementIOS::create(const AccessibilityUIElementIOS& other)
{
    return adoptRef(*new AccessibilityUIElementIOS(other));
}

AccessibilityUIElementIOS::AccessibilityUIElementIOS(PlatformUIElement element)
    : AccessibilityUIElement(element)
    , m_element(element)
{
}

AccessibilityUIElementIOS::AccessibilityUIElementIOS(const AccessibilityUIElementIOS& other)
    : AccessibilityUIElement(other)
    , m_element(other.m_element)
{
}

AccessibilityUIElementIOS::~AccessibilityUIElementIOS() = default;

bool AccessibilityUIElementIOS::isValid() const
{
    return m_element.getAutoreleased();
}

bool AccessibilityUIElementIOS::isEqual(AccessibilityUIElement* otherElement)
{
    if (!otherElement)
        return false;
    return platformUIElement() == otherElement->platformUIElement();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::domIdentifier() const
{
    id value = [m_element accessibilityDOMIdentifier];
    if ([value isKindOfClass:[NSString class]])
        return [value createJSStringRef];
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::headerElementAtIndex(unsigned index)
{
    NSArray *headers = [m_element accessibilityHeaderElements];
    if (index < [headers count])
        return AccessibilityUIElement::create([headers objectAtIndex:index]);

    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::linkedElement()
{
    id linkedElement = [m_element accessibilityLinkedElement];
    if (linkedElement)
        return AccessibilityUIElement::create(linkedElement);

    return nullptr;
}

void AccessibilityUIElementIOS::getLinkedUIElements(Vector<RefPtr<AccessibilityUIElement> >& elementVector)
{
}

void AccessibilityUIElementIOS::getDocumentLinks(Vector<RefPtr<AccessibilityUIElement> >& elementVector)
{
}

JSValueRef AccessibilityUIElementIOS::children(JSContextRef context)
{
    return makeJSArray(context, makeVector<RefPtr<AccessibilityUIElement>>([m_element accessibilityElements]));
}

Vector<RefPtr<AccessibilityUIElement>> AccessibilityUIElementIOS::getChildren() const
{
    return getChildrenInRange(0, [m_element accessibilityElementCount]);
}

Vector<RefPtr<AccessibilityUIElement>> AccessibilityUIElementIOS::getChildrenInRange(unsigned location, unsigned length) const
{
    Vector<RefPtr<AccessibilityUIElement>> children;
    NSUInteger childCount = [m_element accessibilityElementCount];
    for (NSUInteger k = location; k < childCount && k < (location + length); ++k) {
        if (id child = [m_element accessibilityElementAtIndex:k])
            children.append(AccessibilityUIElement::create(child));
    }
    return children;
}

unsigned AccessibilityUIElementIOS::childrenCount()
{
    return getChildren().size();
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::childAtIndex(unsigned index)
{
    auto children = getChildrenInRange(index, 1);
    return children.size() == 1 ? children[0] : nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::elementAtPoint(int x, int y)
{
    id element = [m_element accessibilityHitTest:CGPointMake(x, y)];
    if (!element)
        return nil;

    return AccessibilityUIElement::create(element);
}

unsigned AccessibilityUIElementIOS::indexOfChild(AccessibilityUIElement* element)
{
    NSInteger index = element ? [m_element indexOfAccessibilityElement:element->platformUIElement()] : NSNotFound;
    return index == NSNotFound ? std::numeric_limits<unsigned>::max() : static_cast<unsigned>(index);
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::linkedUIElementAtIndex(unsigned index)
{
    return nullptr;
}

JSValueRef AccessibilityUIElementIOS::detailsElements(JSContextRef context)
{
    NSArray *elements = [m_element accessibilityDetailsElements];
    if ([elements isKindOfClass:NSArray.class])
        return makeJSArray(context, makeVector<RefPtr<AccessibilityUIElement>>(elements));
    return { };
}

JSValueRef AccessibilityUIElementIOS::errorMessageElements(JSContextRef context)
{
    NSArray *elements = [m_element accessibilityErrorMessageElements];
    if ([elements isKindOfClass:NSArray.class])
        return makeJSArray(context, makeVector<RefPtr<AccessibilityUIElement>>(elements));
    return { };
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::formOwnerElement()
{
    if (id formOwner = [m_element accessibilityFormOwnerElement])
        return AccessibilityUIElement::create(formOwner);
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::ariaOwnsElementAtIndex(unsigned index)
{
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::ariaFlowToElementAtIndex(unsigned index)
{
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::ariaActionsElementAtIndex(unsigned index)
{
    NSArray *elements = [m_element _associatedActionElements];
    if (index >= elements.count)
        return nullptr;
    return AccessibilityUIElement::create(elements[index]);
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::ariaControlsElementAtIndex(unsigned index)
{
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::ariaDetailsElementAtIndex(unsigned index)
{
    return nil;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::ariaErrorMessageElementAtIndex(unsigned index)
{
    NSArray *elements = [m_element accessibilityErrorMessageElements];
    if (![elements isKindOfClass:NSArray.class])
        return nullptr;

    if (index < elements.count)
        return create([elements objectAtIndex:index]);
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::disclosedRowAtIndex(unsigned index)
{
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::rowAtIndex(unsigned index)
{
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::selectedChildAtIndex(unsigned index) const
{
    return nullptr;
}

unsigned AccessibilityUIElementIOS::selectedChildrenCount() const
{
    return 0;
}

JSValueRef AccessibilityUIElementIOS::selectedChildren(JSContextRef context)
{
    return makeJSArray(context, { });
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::selectedRowAtIndex(unsigned index)
{
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::titleUIElement()
{
    id titleElement = [m_element accessibilityTitleElement];
    if (titleElement)
        return AccessibilityUIElement::create(titleElement);
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::parentElement()
{
    if (id container = [m_element accessibilityContainer])
        return AccessibilityUIElement::create(container);
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::disclosedByRow()
{
    return nullptr;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributesOfLinkedUIElements()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributesOfDocumentLinks()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributesOfChildren()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::allAttributes()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::stringDescriptionOfAttributeValue(JSStringRef attribute)
{
    if (JSStringIsEqualToUTF8CString(attribute, "AXVisibleCharacterRange"))
        return [NSStringFromRange([m_element accessibilityVisibleCharacterRange]) createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXResolvedEditingStyles"))
        return [[[m_element _accessibilityResolvedEditingStyles] description] createJSStringRef];

    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::stringAttributeValue(JSStringRef attribute)
{
    if (JSStringIsEqualToUTF8CString(attribute, "AXPlaceholderValue"))
        return [[m_element accessibilityPlaceholderValue] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXRoleDescription"))
        return [[m_element accessibilityRoleDescription] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXColorStringDescription"))
        return [[m_element accessibilityColorStringValue] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXARIACurrent"))
        return [[m_element accessibilityCurrentState] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXExpandedTextValue"))
        return [[m_element accessibilityExpandedTextValue] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXInvalid"))
        return [[m_element accessibilityInvalidStatus] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXSortDirection"))
        return [[m_element accessibilitySortDirection] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXVisibleContentRect")) {
        CGRect screenRect = [m_element accessibilityVisibleContentRect];
        NSString *rectStr = [NSString stringWithFormat:@"{%.2f, %.2f, %.2f, %.2f}", screenRect.origin.x, screenRect.origin.y, screenRect.size.width, screenRect.size.height];
        return [rectStr createJSStringRef];
    }

    if (JSStringIsEqualToUTF8CString(attribute, "AXTextualContext"))
        return [[m_element accessibilityTextualContext] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXMathEncloseNotation"))
        return [[m_element accessibilityMathEncloseNotation] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXRowIndexDescription"))
        return [[m_element accessibilityRowIndexDescription] createJSStringRef];

    if (JSStringIsEqualToUTF8CString(attribute, "AXColumnIndexDescription"))
        return [[m_element accessibilityColumnIndexDescription] createJSStringRef];

    return createJSString();
}

double AccessibilityUIElementIOS::numberAttributeValue(JSStringRef attribute)
{
    // Support test for table related attributes.
    if (JSStringIsEqualToUTF8CString(attribute, "AXARIAColumnCount"))
        return [m_element accessibilityARIAColumnCount];
    if (JSStringIsEqualToUTF8CString(attribute, "AXARIARowCount"))
        return [m_element accessibilityARIARowCount];
    if (JSStringIsEqualToUTF8CString(attribute, "AXARIAColumnIndex"))
        return [m_element accessibilityARIAColumnIndex];
    if (JSStringIsEqualToUTF8CString(attribute, "AXARIARowIndex"))
        return [m_element accessibilityARIARowIndex];
    if (JSStringIsEqualToUTF8CString(attribute, "AXBlockquoteLevel"))
        return [m_element accessibilityBlockquoteLevel];
    if (JSStringIsEqualToUTF8CString(attribute, "AXElementCount"))
        return [m_element accessibilityElementCount];

    return 0;
}

JSValueRef AccessibilityUIElementIOS::uiElementArrayAttributeValue(JSContextRef, JSStringRef attribute)
{
    return nullptr;
}

JSValueRef AccessibilityUIElementIOS::rowHeaders(JSContextRef)
{
    return nullptr;
}

JSValueRef AccessibilityUIElementIOS::selectedCells(JSContextRef)
{
    return nullptr;
}

JSValueRef AccessibilityUIElementIOS::columnHeaders(JSContextRef)
{
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::uiElementAttributeValue(JSStringRef attribute) const
{
    return nullptr;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::customContent() const
{
#if HAVE(ACCESSIBILITY_FRAMEWORK)
    auto customContent = adoptNS([[NSMutableArray alloc] init]);
    for (AXCustomContent *content in [m_element accessibilityCustomContent])
        [customContent addObject:[NSString stringWithFormat:@"%@: %@", content.label, content.value]];
    return [[customContent.get() componentsJoinedByString:@"\n"] createJSStringRef];
#else
    return nullptr;
#endif
}

bool AccessibilityUIElementIOS::boolAttributeValue(JSStringRef attribute)
{
    if (JSStringIsEqualToUTF8CString(attribute, "AXHasTouchEventListener"))
        return [m_element _accessibilityHasTouchEventListener];
    if (JSStringIsEqualToUTF8CString(attribute, "AXIsStrongPasswordField"))
        return [m_element _accessibilityIsStrongPasswordField];
    if (JSStringIsEqualToUTF8CString(attribute, "AXVisited")) {
        UIAccessibilityTraits traits = [m_element accessibilityTraits];
        return (traits & [m_element _axVisitedTrait]) == [m_element _axVisitedTrait];
    }
    return false;
}

bool AccessibilityUIElementIOS::isAttributeSettable(JSStringRef attribute)
{
    return [m_element accessibilityIsAttributeSettable:[NSString stringWithJSStringRef:attribute]];
}

bool AccessibilityUIElementIOS::isAttributeSupported(JSStringRef attribute)
{
    return false;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::parameterizedAttributeNames()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::role()
{
    return [[m_element _accessibilityWebRoleAsString] createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::subrole()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::roleDescription()
{
    return concatenateAttributeAndValue(@"AXRoleDescription", [m_element accessibilityRoleDescription]);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::computedRoleString()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::title()
{
    return concatenateAttributeAndValue(@"AXTitle", [m_element accessibilityLabel]);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::description()
{
    return concatenateAttributeAndValue(@"AXLabel", [m_element accessibilityLabel]);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::brailleLabel() const
{
    return concatenateAttributeAndValue(@"AXBrailleLabel", [m_element accessibilityBrailleLabel]);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::brailleRoleDescription() const
{
    return concatenateAttributeAndValue(@"AXBrailleRoleDescription", [m_element accessibilityBrailleRoleDescription]);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::liveRegionRelevant() const
{
    return [[m_element accessibilityARIARelevantStatus] createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::liveRegionStatus() const
{
    return [[m_element accessibilityARIALiveRegionStatus] createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::orientation() const
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::stringValue()
{
    return concatenateAttributeAndValue(@"AXValue", [m_element accessibilityValue]);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::language()
{
    return concatenateAttributeAndValue(@"AXLanguage", [m_element accessibilityLanguage]);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::helpText() const
{
    return concatenateAttributeAndValue(@"AXHint", [m_element accessibilityHint]);
}

double AccessibilityUIElementIOS::pageX()
{
    CGPoint point = [m_element _accessibilityPageRelativeLocation];
    return point.x;
}

double AccessibilityUIElementIOS::pageY()
{
    CGPoint point = [m_element _accessibilityPageRelativeLocation];
    return point.y;
}

double AccessibilityUIElementIOS::x()
{
    CGRect frame = [m_element accessibilityFrame];
    return frame.origin.x;
}

double AccessibilityUIElementIOS::y()
{
    CGRect frame = [m_element accessibilityFrame];
    return frame.origin.y;
}

double AccessibilityUIElementIOS::width()
{
    CGRect frame = [m_element accessibilityFrame];
    return frame.size.width;
}

double AccessibilityUIElementIOS::height()
{
    CGRect frame = [m_element accessibilityFrame];
    return frame.size.height;
}

double AccessibilityUIElementIOS::clickPointX()
{
    return [m_element accessibilityClickPoint].x;
}

double AccessibilityUIElementIOS::clickPointY()
{
    return [m_element accessibilityClickPoint].y;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::lineRectsAndText() const
{
    return [[[m_element lineRectsAndText] componentsJoinedByString:@"|"] createJSStringRef];
}

double AccessibilityUIElementIOS::intValue() const
{
    return [[m_element accessibilityValue] integerValue];
}

double AccessibilityUIElementIOS::minValue()
{
    return [m_element _accessibilityMinValue];
}

double AccessibilityUIElementIOS::maxValue()
{
    return [m_element _accessibilityMaxValue];
}


RefPtr<OpaqueJSString> AccessibilityUIElementIOS::valueDescription()
{
    return createJSString();
}

int AccessibilityUIElementIOS::insertionPointLineNumber()
{
    return -1;
}

bool AccessibilityUIElementIOS::isPressActionSupported()
{
    return false;
}

bool AccessibilityUIElementIOS::isIncrementActionSupported()
{
    return false;
}

bool AccessibilityUIElementIOS::isDecrementActionSupported()
{
    return false;
}

bool AccessibilityUIElementIOS::isAtomicLiveRegion() const
{
    return [m_element accessibilityARIALiveRegionIsAtomic];
}

bool AccessibilityUIElementIOS::isBusy() const
{
    return [m_element accessibilityARIAIsBusy];
}

bool AccessibilityUIElementIOS::isEnabled()
{
    return false;
}

bool AccessibilityUIElementIOS::isRequired() const
{
    return [m_element accessibilityIsRequired];
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::focusedElement() const
{
    if (id focusedUIElement = [m_element accessibilityFocusedUIElement])
        return AccessibilityUIElement::create(focusedUIElement);
    return nullptr;
}

bool AccessibilityUIElementIOS::isFocused() const
{
    return [m_element _accessibilityIsFocusedForTesting];
}

bool AccessibilityUIElementIOS::isSelected() const
{
    UIAccessibilityTraits traits = [m_element accessibilityTraits];
    return (traits & [m_element _axSelectedTrait]) == [m_element _axSelectedTrait];
}

bool AccessibilityUIElementIOS::isSelectedOptionActive() const
{
    return false;
}

bool AccessibilityUIElementIOS::isIndeterminate() const
{
    return [m_element accessibilityIsIndeterminate];
}

bool AccessibilityUIElementIOS::isExpanded() const
{
    return [m_element accessibilityIsExpanded];
}

bool AccessibilityUIElementIOS::supportsExpanded() const
{
    return [m_element accessibilitySupportsARIAExpanded];
}

bool AccessibilityUIElementIOS::isChecked() const
{
    return false;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::currentStateValue() const
{
    id value = [m_element accessibilityCurrentState];
    if ([value isKindOfClass:[NSString class]])
        return [value createJSStringRef];
    return nullptr;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::sortDirection() const
{
    id value = [m_element accessibilitySortDirection];
    if ([value isKindOfClass:[NSString class]])
        return [value createJSStringRef];
    return nullptr;
}

int AccessibilityUIElementIOS::hierarchicalLevel() const
{
    return 0;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::classList() const
{
    return nullptr;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::speakAs()
{
    return [[[m_element accessibilitySpeechHint] componentsJoinedByString:@", "] createJSStringRef];
}

bool AccessibilityUIElementIOS::isGrabbed() const
{
    return false;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::ariaDropEffects() const
{
    return createJSString();
}

// parameterized attributes
int AccessibilityUIElementIOS::lineForIndex(int index)
{
    NSNumber *lineNumber = [m_element lineNumberForIndex:index];
    if (![lineNumber isKindOfClass:[NSNumber class]])
        return -1;
    return [lineNumber intValue];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::rangeForLine(int line)
{
    return nullptr;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::rangeForPosition(int x, int y)
{
    return nullptr;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::boundsForRange(unsigned location, unsigned length)
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::stringForRange(unsigned location, unsigned length)
{
    NSString *stringForRange = [m_element stringForRange:NSMakeRange(location, length)];
    return [stringForRange createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributedStringForRange(unsigned location, unsigned length)
{
    NSAttributedString *stringForRange = [m_element attributedStringForRange:NSMakeRange(location, length)];
    return [[stringForRange description] createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributedLabel()
{
    NSAttributedString *string = [m_element accessibilityAttributedLabel];
    if (![string isKindOfClass:[NSAttributedString class]])
        return nullptr;

    return [[string description] createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributedStringForElement()
{
    NSAttributedString *string = [m_element attributedStringForElement];
    if (![string isKindOfClass:[NSAttributedString class]])
        return nullptr;

    return [[string description] createJSStringRef];
}

bool AccessibilityUIElementIOS::attributedStringRangeIsMisspelled(unsigned location, unsigned length)
{
    return false;
}

bool AccessibilityUIElementIOS::isRemotePlatformElement() const
{
    // A search that crosses into an out-of-process iframe surfaces that frame as an AXRemoteElement
    // placeholder (the iOS analog of NSAccessibilityRemoteUIElement on macOS). The class is soft-linked
    // by WebCore, so it is only present in the process once such a placeholder has been created.
    return [m_element isKindOfClass:NSClassFromString(@"AXRemoteElement")];
}

void AccessibilityUIElementIOS::readFrameDuringRemoteElementLookup()
{
#if !PLATFORM(MACCATALYST)
    // This mirrors the application element callback that WebProcess.axbundle installs in AXRuntime, which
    // runs every time AXRuntime vends an element (e.g. for each element of an XCTest snapshot) and reads the
    // root's frame for each registered remote element. In a real web process the registry always contains the
    // element that connects the page to the UI process, so register a stand-in for it.
    RetainPtr pageRemoteElement = adoptNS([allocAXRemoteElementInstance() initWithUUID:[NSUUID UUID].UUIDString andRemotePid:getpid() andContextId:0]);

    __block bool didReadFrame = false;
    RetainPtr<id> element = m_element.get();
    [getAXRemoteElementClassSingleton() remoteElementsForBlock:^BOOL(AXRemoteElement *) {
        if (!didReadFrame) {
            [element accessibilityElementRect];
            didReadFrame = true;
        }
        return NO;
    }];

    [pageRemoteElement unregister];
#endif
}

unsigned AccessibilityUIElementIOS::uiElementCountForSearchPredicate(JSContextRef context, AccessibilityUIElement *startElement, bool isDirectionNext, JSValueRef searchKey, JSStringRef searchText, bool visibleOnly, bool immediateDescendantsOnly)
{
    return 0;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::uiElementForSearchPredicate(JSContextRef context, AccessibilityUIElement *startElement, bool isDirectionNext, JSValueRef searchKey, JSStringRef searchText, bool visibleOnly, bool immediateDescendantsOnly)
{
    NSDictionary *parameter = searchPredicateForSearchCriteria(context, startElement, nullptr, isDirectionNext, 5, searchKey, searchText, visibleOnly, immediateDescendantsOnly);
    id results = [m_element accessibilityFindMatchingObjects:parameter];
    if (![results isKindOfClass:[NSArray class]])
        return nullptr;

    for (id element in results) {
        if ([element isAccessibilityElement])
            return AccessibilityUIElement::create(element);
    }

    if (id firstResult = [results firstObject])
        return AccessibilityUIElement::create(firstResult);
    return nullptr;
}

JSValueRef AccessibilityUIElementIOS::uiElementsForSearchPredicate(JSContextRef context, AccessibilityUIElement* startElement, bool isDirectionNext, JSValueRef searchKey, JSStringRef searchText, bool visibleOnly, bool immediateDescendantsOnly, unsigned resultsLimit)
{
    NSDictionary *parameter = searchPredicateForSearchCriteria(context, startElement, nullptr, isDirectionNext, resultsLimit, searchKey, searchText, visibleOnly, immediateDescendantsOnly);
    id searchResults = [m_element accessibilityFindMatchingObjects:parameter];
    if (![searchResults isKindOfClass:[NSArray class]])
        return nullptr;

    Vector<RefPtr<AccessibilityUIElement>> elements;
    Class remoteElementClass = NSClassFromString(@"AXRemoteElement");
    for (id result in searchResults) {
        // Include the remote-frame placeholder (an AXRemoteElement, which is not itself an accessibility
        // element) so tests can observe that a search crossing an out-of-process iframe returns it.
        if ([result isAccessibilityElement] || [result isKindOfClass:remoteElementClass])
            elements.append(AccessibilityUIElement::create(result));
    }
    return makeJSArray(context, elements);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::selectTextWithCriteria(JSContextRef, JSStringRef ambiguityResolution, JSValueRef searchStrings, JSStringRef replacementString, JSStringRef activity)
{
    return nullptr;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributesOfColumnHeaders()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributesOfRowHeaders()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributesOfColumns()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributesOfRows()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributesOfVisibleCells()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributesOfHeader()
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::traits()
{
    return concatenateAttributeAndValue(@"AXTraits", [NSString stringWithFormat:@"%qu", [m_element accessibilityTraits]]);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::identifier()
{
    return concatenateAttributeAndValue(@"AXIdentifier", [m_element accessibilityIdentifier]);
}

bool AccessibilityUIElementIOS::hasTextEntryTrait()
{
    UIAccessibilityTraits traits = [m_element accessibilityTraits];
    return (traits & [m_element _axTextEntryTrait]) == [m_element _axTextEntryTrait];
}

bool AccessibilityUIElementIOS::hasTabBarTrait()
{
    UIAccessibilityTraits traits = [m_element accessibilityTraits];
    return (traits & [m_element _axTabBarTrait]) == [m_element _axTabBarTrait];
}

bool AccessibilityUIElementIOS::hasMenuItemTrait()
{
    UIAccessibilityTraits traits = [m_element accessibilityTraits];
    return (traits & [m_element _axMenuItemTrait]) == [m_element _axMenuItemTrait];
}

bool AccessibilityUIElementIOS::hasPopupButtonTrait()
{
    auto traits = [m_element accessibilityTraits];
    return (traits & [m_element _axPopupButtonTrait]) == [m_element _axPopupButtonTrait];
}

bool AccessibilityUIElementIOS::hasButtonTrait()
{
    auto traits = [m_element accessibilityTraits];
    return (traits & [m_element _axButtonTrait]) == [m_element _axButtonTrait];
}

bool AccessibilityUIElementIOS::hasReadOnlyTrait()
{
    auto traits = [m_element accessibilityTraits];
    return (traits & [m_element _axReadOnlyTrait]) == [m_element _axReadOnlyTrait];
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::fieldsetAncestorElement()
{
    id ancestorElement = [m_element _accessibilityFieldsetAncestor];
    if (ancestorElement)
        return AccessibilityUIElement::create(ancestorElement);

    return nullptr;
}

bool AccessibilityUIElementIOS::isTextArea() const
{
    return ([m_element accessibilityTraits] & [m_element _axTextAreaTrait]) == [m_element _axTextAreaTrait];
}

bool AccessibilityUIElementIOS::isSearchField() const
{
    return ([m_element accessibilityTraits] & [m_element _axSearchFieldTrait]) == [m_element _axSearchFieldTrait];
}

bool AccessibilityUIElementIOS::isSwitch() const
{
    return [m_element _accessibilityIsSwitch];
}

int AccessibilityUIElementIOS::rowCount()
{
    return [m_element accessibilityRowCount];
}

int AccessibilityUIElementIOS::columnCount()
{
    return [m_element accessibilityColumnCount];
}

bool AccessibilityUIElementIOS::isInCell() const
{
    return [m_element _accessibilityIsInTableCell];
}

bool AccessibilityUIElementIOS::isInTable() const
{
    return [m_element _accessibilityTableAncestor] != nullptr;
}

bool AccessibilityUIElementIOS::isInLandmark() const
{
    return [m_element _accessibilityLandmarkAncestor] != nullptr;
}

bool AccessibilityUIElementIOS::isInList() const
{
    return [m_element _accessibilityListAncestor] != nullptr;
}

int AccessibilityUIElementIOS::indexInTable()
{
    return -1;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::rowIndexRange()
{
    NSRange range = [m_element accessibilityRowRange];
    NSMutableString* rangeDescription = [NSMutableString stringWithFormat:@"{%lu, %lu}", (unsigned long)range.location, (unsigned long)range.length];
    return [rangeDescription createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::columnIndexRange()
{
    NSRange range = [m_element accessibilityColumnRange];
    NSMutableString* rangeDescription = [NSMutableString stringWithFormat:@"{%lu, %lu}", (unsigned long)range.location, (unsigned long)range.length];
    return [rangeDescription createJSStringRef];
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::cellForColumnAndRow(unsigned col, unsigned row)
{
    return AccessibilityUIElement::create([m_element accessibilityElementForRow:row andColumn:col]);
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::horizontalScrollbar() const
{
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::verticalScrollbar() const
{
    return nullptr;
}

void AccessibilityUIElementIOS::scrollToMakeVisible()
{
    [m_element _accessibilityScrollToVisible];
}

void AccessibilityUIElementIOS::scrollToGlobalPoint(int x, int y)
{
}

void AccessibilityUIElementIOS::scrollToMakeVisibleWithSubFocus(int x, int y, int width, int height)
{
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::selectedTextRange()
{
    NSRange range = [m_element _accessibilitySelectedTextRange];
    NSMutableString *rangeDescription = [NSMutableString stringWithFormat:@"{%lu, %lu}", static_cast<unsigned long>(range.location), static_cast<unsigned long>(range.length)];
    return [rangeDescription createJSStringRef];
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::intersectionWithSelectionRange()
{
    return nullptr;
}

bool AccessibilityUIElementIOS::setSelectedTextMarkerRange(AccessibilityTextMarkerRange*)
{
    return false;
}

bool AccessibilityUIElementIOS::setSelectedTextRange(unsigned location, unsigned length)
{
    [m_element _accessibilitySetSelectedTextRange:NSMakeRange(location, length)];
    return true;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::textInputMarkedRange() const
{
    return WTR::createJSString();
}

void AccessibilityUIElementIOS::increment()
{
    [m_element accessibilityIncrement];
}

void AccessibilityUIElementIOS::decrement()
{
    [m_element accessibilityDecrement];
}

void AccessibilityUIElementIOS::showMenu()
{
}

void AccessibilityUIElementIOS::press()
{
    [m_element _accessibilityActivate];
}

bool AccessibilityUIElementIOS::dismiss()
{
    return [m_element accessibilityPerformEscape];
}

bool AccessibilityUIElementIOS::invokeCustomActionAtIndex(unsigned index)
{
    NSArray *customActions = [m_element accessibilityCustomActions];
    if (index >= customActions.count)
        return false;

    UIAccessibilityCustomAction *action = customActions[index];
    return action.actionHandler(action);
}

void AccessibilityUIElementIOS::setSelectedChild(AccessibilityUIElement* element) const
{
}

void AccessibilityUIElementIOS::setSelectedChildAtIndex(unsigned index) const
{
}

void AccessibilityUIElementIOS::removeSelectionAtIndex(unsigned index) const
{
}

void AccessibilityUIElementIOS::clearSelectedChildren() const
{
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::accessibilityValue() const
{
    return createJSString();
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::dateTimeValue() const
{
    return [[m_element accessibilityDatetimeValue] createJSStringRef];
}

void AccessibilityUIElementIOS::assistiveTechnologySimulatedFocus()
{
    [m_element accessibilityElementDidBecomeFocused];
}

bool AccessibilityUIElementIOS::scrollPageUp()
{
    return [m_element accessibilityScroll:UIAccessibilityScrollDirectionUp];
}

bool AccessibilityUIElementIOS::scrollPageDown()
{
    return [m_element accessibilityScroll:UIAccessibilityScrollDirectionDown];
}
bool AccessibilityUIElementIOS::scrollPageLeft()
{
    return [m_element accessibilityScroll:UIAccessibilityScrollDirectionLeft];
}

bool AccessibilityUIElementIOS::scrollPageRight()
{
    return [m_element accessibilityScroll:UIAccessibilityScrollDirectionRight];
}

void AccessibilityUIElementIOS::increaseTextSelection()
{
    [m_element accessibilityModifySelection:WebCore::TextGranularity::CharacterGranularity increase:YES];
}

void AccessibilityUIElementIOS::decreaseTextSelection()
{
    [m_element accessibilityModifySelection:WebCore::TextGranularity::CharacterGranularity increase:NO];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::stringForSelection()
{
    NSString *stringForRange = [m_element selectionRangeString];
    return [stringForRange createJSStringRef];
}

int AccessibilityUIElementIOS::elementTextPosition()
{
    NSRange range = [[m_element valueForKey:@"elementTextRange"] rangeValue];
    return range.location;
}

int AccessibilityUIElementIOS::elementTextLength()
{
    NSRange range = [[m_element valueForKey:@"elementTextRange"] rangeValue];
    return range.length;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::url()
{
    NSURL *url = [m_element accessibilityURL];
    return [[url absoluteString] createJSStringRef];
}

bool AccessibilityUIElementIOS::addNotificationListener(JSContextRef context, JSValueRef functionCallback)
{
    if (!functionCallback)
        return false;

    // iOS programmers should not be adding more than one notification listener per element.
    // Other platforms may be different.
    if (m_notificationHandler)
        return false;

    m_notificationHandler = adoptNS([[AccessibilityNotificationHandler alloc] initWithContext:context]);
    [m_notificationHandler setPlatformElement:platformUIElement()];
    [m_notificationHandler setCallback:functionCallback];
    [m_notificationHandler startObserving];

    return true;
}

bool AccessibilityUIElementIOS::removeNotificationListener()
{
    // iOS programmers should not be trying to remove a listener that's already removed.
    ASSERT(m_notificationHandler);

    [m_notificationHandler stopObserving];
    m_notificationHandler = nil;

    return true;
}

bool AccessibilityUIElementIOS::isFocusable() const
{
    return false;
}

bool AccessibilityUIElementIOS::isSelectable() const
{
    return false;
}

bool AccessibilityUIElementIOS::isMultiSelectable() const
{
    return false;
}

bool AccessibilityUIElementIOS::isVisible() const
{
    return false;
}

bool AccessibilityUIElementIOS::isOffScreen() const
{
    return false;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::embeddedImageDescription() const
{
    return concatenateAttributeAndValue(@"AXEmbeddedImageDescription", [m_element _accessibilityPhotoDescription]);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::imageDataSize() const
{
    NSValue *sizeValue = [m_element accessibilityImageDataSize];
    if (!sizeValue)
        return adoptRef(JSStringCreateWithUTF8CString("AXImageDataSize: (null)"));
    CGSize size = [sizeValue CGSizeValue];
    RetainPtr description = adoptNS([[NSString alloc] initWithFormat:@"NSSize: {%g, %g}", size.width, size.height]);
    return concatenateAttributeAndValue(@"AXImageDataSize", description.get());
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::imageDataForParameters(int resizeWidth, int resizeHeight) const
{
    return imageDataForParametersWithFormat(resizeWidth, resizeHeight, nullptr);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::imageDataForParametersWithFormat(int resizeWidth, int resizeHeight, JSStringRef format) const
{
    NSString *formatString = format ? [NSString stringWithJSStringRef:format] : @"RGBA";
    NSDictionary *dictionary = @{
        @"AXImageDataResizeWidth" : @(resizeWidth),
        @"AXImageDataResizeHeight" : @(resizeHeight),
        @"AXImageDataFormat" : formatString
    };
    NSData *data = [m_element accessibilityImageDataWithParameters:dictionary];
    if (!data)
        return adoptRef(JSStringCreateWithUTF8CString("(null)"));
    RetainPtr description = adoptNS([[NSString alloc] initWithFormat:@"AXImageData: %lu bytes", (unsigned long)[data length]]);
    return adoptRef(JSStringCreateWithCFString((__bridge CFStringRef)description.get()));
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::imageDataForSubrect(int resizeWidth, int resizeHeight, int left, int top, int width, int height) const
{
    NSDictionary *dictionary = @{
        @"AXImageDataResizeWidth" : @(resizeWidth),
        @"AXImageDataResizeHeight" : @(resizeHeight),
        @"AXImageDataFormat" : @"RGBA",
        @"AXImageDataLeft" : @(left),
        @"AXImageDataTop" : @(top),
        @"AXImageDataWidth" : @(width),
        @"AXImageDataHeight" : @(height)
    };
    NSData *data = [m_element accessibilityImageDataWithParameters:dictionary];
    if (!data)
        return adoptRef(JSStringCreateWithUTF8CString("(null)"));
    RetainPtr description = adoptNS([[NSString alloc] initWithFormat:@"AXImageData: %lu bytes", (unsigned long)[data length]]);
    return adoptRef(JSStringCreateWithCFString((__bridge CFStringRef)description.get()));
}

JSValueRef AccessibilityUIElementIOS::imageOverlayElements(JSContextRef context)
{
    return makeJSArray(context, makeVector<RefPtr<AccessibilityUIElement>>([m_element accessibilityImageOverlayElements]));
}

bool AccessibilityUIElementIOS::isCollapsed() const
{
    return false;
}

bool AccessibilityUIElementIOS::isIgnored() const
{
    bool isAccessibilityElement = [m_element isAccessibilityElement];
    return !isAccessibilityElement;
}

bool AccessibilityUIElementIOS::isSingleLine() const
{
    return false;
}

bool AccessibilityUIElementIOS::isMultiLine() const
{
    return false;
}

bool AccessibilityUIElementIOS::hasPopup() const
{
    return [m_element accessibilityHasPopup];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::popupValue() const
{
    return [[m_element accessibilityPopupValue] createJSStringRef];
}

bool AccessibilityUIElementIOS::isInDescriptionListDetail() const
{
    // The names are inconsistent here (isInDescriptionListDetail vs. isInDescriptionListDefinition)
    // because the iOS interface requires the latter form.
    return [m_element accessibilityIsInDescriptionListDefinition];
}

bool AccessibilityUIElementIOS::isInDescriptionListTerm() const
{
    return [m_element accessibilityIsInDescriptionListTerm];
}

void AccessibilityUIElementIOS::takeFocus()
{
    [m_element _accessibilitySetFocus:YES];
}

void AccessibilityUIElementIOS::takeSelection()
{
}

void AccessibilityUIElementIOS::addSelection()
{
}

void AccessibilityUIElementIOS::removeSelection()
{
}

// Text markers
RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::lineTextMarkerRangeForTextMarker(AccessibilityTextMarker* textMarker)
{
    if (!textMarker)
        return nullptr;

    id startTextMarker = [m_element lineStartMarkerForMarker:textMarker->platformTextMarker()];
    id endTextMarker = [m_element lineEndMarkerForMarker:textMarker->platformTextMarker()];
    if (!startTextMarker || !endTextMarker)
        return nullptr;
    NSArray *textMarkers = @[startTextMarker, endTextMarker];

    id textMarkerRange = [m_element textMarkerRangeForMarkers:textMarkers];
    return AccessibilityTextMarkerRange::create(textMarkerRange);
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::textMarkerRangeForSearchPredicate(JSContextRef context, AccessibilityTextMarkerRange *startRange, bool forward, JSValueRef searchKey, JSStringRef searchText, bool visibleOnly, bool immediateDescendantsOnly)
{
    // FIXME: add implementation for iOS.
    return nullptr;
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::misspellingTextMarkerRange(AccessibilityTextMarkerRange* start, bool forward)
{
    if (!start)
        return nullptr;

    id misspellingRange = [m_element misspellingTextMarkerRange:start->platformTextMarkerRange() forward:forward];
    return AccessibilityTextMarkerRange::create(misspellingRange);
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::textMarkerRangeForElement(AccessibilityUIElement* element)
{
    if (!element)
        return nullptr;

    id textMarkerRange = [element->platformUIElement() textMarkerRange];
    return AccessibilityTextMarkerRange::create(textMarkerRange);
}

int AccessibilityUIElementIOS::textMarkerRangeLength(AccessibilityTextMarkerRange* range)
{
    if (!range)
        return -1;

    return [m_element lengthForTextMarkers:range->platformTextMarkerRange()];
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::previousTextMarker(AccessibilityTextMarker* textMarker)
{
    if (!textMarker)
        return nullptr;

    id previousMarker = [m_element previousMarkerForMarker:textMarker->platformTextMarker()];
    return AccessibilityTextMarker::create(previousMarker);
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::nextTextMarker(AccessibilityTextMarker* textMarker)
{
    if (!textMarker)
        return nullptr;

    id nextMarker = [m_element nextMarkerForMarker:textMarker->platformTextMarker()];
    return AccessibilityTextMarker::create(nextMarker);
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::stringForTextMarkerRange(AccessibilityTextMarkerRange* markerRange)
{
    if (!markerRange)
        return nullptr;

    id textMarkers = markerRange->platformTextMarkerRange();
    if (![textMarkers isKindOfClass:[NSArray class]])
        return createJSString();
    return [[m_element stringForTextMarkers:textMarkers] createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::rectsForTextMarkerRange(AccessibilityTextMarkerRange* markerRange, JSStringRef text)
{
    if (!markerRange)
        return nullptr;

    id textMarkers = markerRange->platformTextMarkerRange();
    if (![textMarkers isKindOfClass:[NSArray class]])
        return createJSString();
    return [[[m_element textRectsFromMarkers:textMarkers withText:[NSString stringWithJSStringRef:text]] componentsJoinedByString:@","] createJSStringRef];
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::textMarkerRangeForMarkers(AccessibilityTextMarker* startMarker, AccessibilityTextMarker* endMarker)
{
    if (!startMarker || !endMarker)
        return nullptr;

    NSArray *textMarkers = @[startMarker->platformTextMarker(), endMarker->platformTextMarker()];
    id textMarkerRange = [m_element textMarkerRangeForMarkers:textMarkers];
    return AccessibilityTextMarkerRange::create(textMarkerRange);
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::intersectTextMarkerRanges(AccessibilityTextMarkerRange*, AccessibilityTextMarkerRange*)
{
    return nullptr;
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::startTextMarkerForTextMarkerRange(AccessibilityTextMarkerRange* range)
{
    if (!range)
        return nullptr;

    id textMarkers = range->platformTextMarkerRange();
    id textMarker = [m_element startOrEndTextMarkerForTextMarkers:textMarkers isStart:YES];
    return AccessibilityTextMarker::create(textMarker);
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::endTextMarkerForTextMarkerRange(AccessibilityTextMarkerRange* range)
{
    if (!range)
        return nullptr;

    id textMarkers = range->platformTextMarkerRange();
    id textMarker = [m_element startOrEndTextMarkerForTextMarkers:textMarkers isStart:NO];
    return AccessibilityTextMarker::create(textMarker);
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::endTextMarkerForBounds(int x, int y, int width, int height)
{
    return nullptr;
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::startTextMarkerForBounds(int x, int y, int width, int height)
{
    return nullptr;
}

bool AccessibilityUIElementIOS::replaceTextInRange(JSStringRef string, int location, int length)
{
    return [m_element accessibilityReplaceRange:NSMakeRange(location, length) withText:[NSString stringWithJSStringRef:string]];
}

bool AccessibilityUIElementIOS::insertText(JSStringRef text)
{
    return [m_element accessibilityInsertText:[NSString stringWithJSStringRef:text]];
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::textMarkerForPoint(int x, int y)
{
    return nullptr;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementIOS::accessibilityElementForTextMarker(AccessibilityTextMarker* marker)
{
    if (!marker)
        return nullptr;

    id obj = [m_element accessibilityObjectForTextMarker:marker->platformTextMarker()];
    if (obj)
        return AccessibilityUIElement::create(obj);
    return nullptr;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributedStringForTextMarkerRange(AccessibilityTextMarkerRange* markerRange)
{
    if (!markerRange)
        return nullptr;

    NSAttributedString *stringForRange = [m_element _attributedStringForTextMarkerRangeForTesting:markerRange->platformTextMarkerRange()];
    return [[stringForRange description] createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributedStringForTextMarkerRangeWithDidSpellCheck(AccessibilityTextMarkerRange* markerRange)
{
    return nullptr;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::attributedStringForTextMarkerRangeWithOptions(AccessibilityTextMarkerRange* markerRange, bool)
{
    return nullptr;
}

bool AccessibilityUIElementIOS::attributedStringForTextMarkerRangeContainsAttribute(JSStringRef attribute, AccessibilityTextMarkerRange* range)
{
    return false;
}

int AccessibilityUIElementIOS::indexForTextMarker(AccessibilityTextMarker* marker)
{
    if (!marker)
        return -1;

    return [m_element positionForTextMarker:(__bridge id)marker->platformTextMarker()];
}

bool AccessibilityUIElementIOS::isTextMarkerValid(AccessibilityTextMarker* textMarker)
{
    return false;
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::textMarkerForIndex(int textIndex)
{
    return nullptr;
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::startTextMarker()
{
    return nullptr;
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::endTextMarker()
{
    return nullptr;
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::leftWordTextMarkerRangeForTextMarker(AccessibilityTextMarker* textMarker)
{
    return nullptr;
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::rightWordTextMarkerRangeForTextMarker(AccessibilityTextMarker* textMarker)
{
    return nullptr;
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::previousWordStartTextMarkerForTextMarker(AccessibilityTextMarker* textMarker)
{
    return nullptr;
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::nextWordEndTextMarkerForTextMarker(AccessibilityTextMarker* textMarker)
{
    return nullptr;
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::paragraphTextMarkerRangeForTextMarker(AccessibilityTextMarker* textMarker)
{
    if (!textMarker)
        return nullptr;

    // The start method moves off a paragraph start, so step in first to keep a marker at the start of a paragraph in that paragraph.
    id marker = textMarker->platformTextMarker();
    id startTextMarker = [m_element paragraphStartMarkerForMarker:[m_element nextMarkerForMarker:marker] ?: marker];
    if (!startTextMarker)
        return nullptr;
    id endTextMarker = [m_element paragraphEndMarkerForMarker:startTextMarker];
    if (!endTextMarker)
        return nullptr;

    id textMarkerRange = [m_element textMarkerRangeForMarkers:@[startTextMarker, endTextMarker]];
    return AccessibilityTextMarkerRange::create(textMarkerRange);
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::nextParagraphEndTextMarkerForTextMarker(AccessibilityTextMarker* textMarker)
{
    if (!textMarker)
        return nullptr;

    id endTextMarker = [m_element paragraphEndMarkerForMarker:textMarker->platformTextMarker()];
    if (!endTextMarker)
        return nullptr;
    return AccessibilityTextMarker::create(endTextMarker);
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::previousParagraphStartTextMarkerForTextMarker(AccessibilityTextMarker* textMarker)
{
    if (!textMarker)
        return nullptr;

    id startTextMarker = [m_element paragraphStartMarkerForMarker:textMarker->platformTextMarker()];
    if (!startTextMarker)
        return nullptr;
    return AccessibilityTextMarker::create(startTextMarker);
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::sentenceTextMarkerRangeForTextMarker(AccessibilityTextMarker* textMarker)
{
    if (!textMarker)
        return nullptr;

    // The start method moves off a sentence start, so step in first to keep a marker at the start of a sentence in that sentence.
    id marker = textMarker->platformTextMarker();
    id startTextMarker = [m_element sentenceStartMarkerForMarker:[m_element nextMarkerForMarker:marker] ?: marker];
    if (!startTextMarker)
        return nullptr;
    id endTextMarker = [m_element sentenceEndMarkerForMarker:startTextMarker];
    if (!endTextMarker)
        return nullptr;

    id textMarkerRange = [m_element textMarkerRangeForMarkers:@[startTextMarker, endTextMarker]];
    return AccessibilityTextMarkerRange::create(textMarkerRange);
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::nextSentenceEndTextMarkerForTextMarker(AccessibilityTextMarker* textMarker)
{
    if (!textMarker)
        return nullptr;

    id endTextMarker = [m_element sentenceEndMarkerForMarker:textMarker->platformTextMarker()];
    if (!endTextMarker)
        return nullptr;
    return AccessibilityTextMarker::create(endTextMarker);
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementIOS::previousSentenceStartTextMarkerForTextMarker(AccessibilityTextMarker* textMarker)
{
    if (!textMarker)
        return nullptr;

    id startTextMarker = [m_element sentenceStartMarkerForMarker:textMarker->platformTextMarker()];
    if (!startTextMarker)
        return nullptr;
    return AccessibilityTextMarker::create(startTextMarker);
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementIOS::textMarkerRangeMatchesTextNearMarkers(JSStringRef text, AccessibilityTextMarker* startMarker, AccessibilityTextMarker* endMarker)
{
    if (!startMarker || !endMarker)
        return nullptr;

    NSArray *textMarkers = nil;
    if (startMarker->platformTextMarker() && endMarker->platformTextMarker())
        textMarkers = @[startMarker->platformTextMarker(), endMarker->platformTextMarker()];
    id textMarkerRange = [m_element textMarkerRangeFromMarkers:textMarkers withText:[NSString stringWithJSStringRef:text]];
    return AccessibilityTextMarkerRange::create(textMarkerRange);
}

static NSString *convertMathMultiscriptPairsToString(NSArray *pairs)
{
    NSMutableString *result = [NSMutableString string];
    for (NSUInteger index = 0; index < pairs.count; ++index) {
        NSDictionary *pair = pairs[index];
        for (NSString *key in pair)
            [result appendFormat:@"\t%lu. %@ = %@\n", (unsigned long)index, key, [pair[key] accessibilityLabel]];
    }

    return result;
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::mathPostscriptsDescription() const
{
    return [convertMathMultiscriptPairsToString([m_element accessibilityMathPostscripts]) createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::mathPrescriptsDescription() const
{
    return [convertMathMultiscriptPairsToString([m_element accessibilityMathPrescripts]) createJSStringRef];
}

static void _CGPathEnumerationIteration(void *info, const CGPathElement *element)
{
    NSMutableString *result = (NSMutableString *)info;
    switch (element->type) {
    case kCGPathElementMoveToPoint:
        [result appendString:@"\tMove to point\n"];
        break;
    case kCGPathElementAddLineToPoint:
        [result appendString:@"\tLine to\n"];
        break;
    case kCGPathElementAddQuadCurveToPoint:
        [result appendString:@"\tQuad curve to\n"];
        break;
    case kCGPathElementAddCurveToPoint:
        [result appendString:@"\tCurve to\n"];
        break;
    case kCGPathElementCloseSubpath:
        [result appendString:@"\tClose\n"];
        break;
    }
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::pathDescription() const
{
    NSMutableString *result = [NSMutableString stringWithString:@"\nStart Path\n"];
    CGPathRef pathRef = [m_element _accessibilityPath];

    CGPathApply(pathRef, result, _CGPathEnumerationIteration);

    return [result createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::pathAsBounds() const
{
    CGPathRef pathRef = [m_element _accessibilityPath];
    if (!pathRef)
        return nullptr;

    CGRect bounds = CGPathGetBoundingBox(pathRef);
    return [[NSString stringWithFormat:@"{{%f, %f}, {%f, %f}}", bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height] createJSStringRef];
}

RefPtr<OpaqueJSString> AccessibilityUIElementIOS::supportedActions() const
{
    return nullptr;
}

bool AccessibilityUIElementIOS::isInsertion() const
{
    return [m_element accessibilityIsInsertion];
}

bool AccessibilityUIElementIOS::isDeletion() const
{
    return [m_element accessibilityIsDeletion];
}

bool AccessibilityUIElementIOS::isFirstItemInSuggestion() const
{
    return [m_element accessibilityIsFirstItemInSuggestion];
}

bool AccessibilityUIElementIOS::isLastItemInSuggestion() const
{
    return [m_element accessibilityIsLastItemInSuggestion];
}

bool AccessibilityUIElementIOS::isMarkAnnotation() const
{
    return [m_element accessibilityIsMarkAnnotation];
}

bool AccessibilityUIElementIOS::isFrameGeometryInitialized() const
{
    return [m_element _accessibilityIsFrameGeometryInitialized];
}

} // namespace WTR
