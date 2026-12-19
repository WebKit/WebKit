/*
 * Copyright (C) 2008-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "WebAccessibilityObjectWrapperMac.h"

#import "AXIsolatedTree.h"
#import "AXObjectCacheInlines.h"

#if PLATFORM(MAC)

#import "AXCrossProcessSearch.h"
#import "AXIsolatedObject.h"
#import "AXLogger.h"
#import "AXRemoteFrame.h"
#import "AXSearchManager.h"
#import "AXTextMarker.h"
#import "AXTreeStore.h"
#import "AXTreeStoreInlines.h"
#import "AXUtilities.h"
#import "AccessibilityObjectInlines.h"
#import "AccessibilityProgressIndicator.h"
#import "AccessibilityRenderObject.h"
#import "AccessibilityScrollView.h"
#import "AccessibilitySpinButton.h"
#import "AccessibilityTableColumn.h"
#import "BoundaryPointInlines.h"
#import "CGUtilities.h"
#import "Chrome.h"
#import "ChromeClient.h"
#import "ContextMenuController.h"
#import "DateComponents.h"
#import "DocumentView.h"
#import "ElementInlines.h"
#import "Font.h"
#import "FontCascade.h"
#import "FrameSelection.h"
#import "HTMLAnchorElement.h"
#import "HTMLAreaElement.h"
#import "HTMLFrameOwnerElement.h"
#import "HTMLImageElement.h"
#import "HTMLInputElement.h"
#import "HTMLNames.h"
#import "IntRect.h"
#import "LocalFrame.h"
#import "LocalFrameLoaderClient.h"
#import "LocalizedStrings.h"
#import "Page.h"
#import "PluginDocument.h"
#import "PluginViewBase.h"
#import "Range.h"
#import "RenderObjectInlines.h"
#import "RenderTextControl.h"
#import "RenderView.h"
#import "RenderWidget.h"
#import "ScrollView.h"
#import "Settings.h"
#import "TextIterator.h"
#import "VisibleUnits.h"
#import "WebCoreFrameView.h"
#import <AppKit/NSAccessibilityConstants.h>
#import <pal/spi/cocoa/NSAccessibilitySPI.h>
#import <wtf/Borrow.h>
#import <wtf/HexNumber.h>
#import <wtf/ObjCRuntimeExtras.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/WTFString.h>
#import <wtf/unicode/CharacterNames.h>

#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
#import "ModelPlayerAccessibilityChildren.h"
#endif

using namespace WebCore;

static id attributeValueForTesting(const RefPtr<AXCoreObject>&, NSString *);

// Static C helper functions.

// The CFAttributedStringType representation of the text associated with this accessibility
// object that is specified by the given range.
static NSAttributedString *attributedStringForNSRange(const AXCoreObject& backingObject, NSRange range)
{
    if (!range.length)
        return nil;

    auto markerRange = backingObject.textMarkerRangeForNSRange(range);
    if (!markerRange)
        return nil;

    auto attributedString = backingObject.attributedStringForTextMarkerRange(WTF::move(markerRange), AXCoreObject::SpellCheck::Yes);
    return [attributedString length] ? attributedString.autorelease() : nil;
}

// The RTF representation of the text associated with this accessibility object that is
// specified by the given range.
static NSData *rtfForNSRange(const AXCoreObject& backingObject, NSRange range)
{
    RetainPtr<NSAttributedString> attributedString = attributedStringForNSRange(backingObject, range);
    return [attributedString RTFFromRange:NSMakeRange(0, [attributedString length]) documentAttributes:@{ }];
}

// Date time helpers.

// VO requests a bit-wise combination of these constants via the API
// AXDateTimeComponents to determine which fields of a datetime value are presented to the user.
typedef NS_OPTIONS(NSUInteger, AXFDateTimeComponent) {
    AXFDateTimeComponentSeconds = 0x0002,
    AXFDateTimeComponentMinutes = 0x0004,
    AXFDateTimeComponentHours = 0x0008,
    AXFDateTimeComponentDays = 0x0020,
    AXFDateTimeComponentMonths = 0x0040,
    AXFDateTimeComponentYears = 0x0080,
    AXFDateTimeComponentEras = 0x0100
};

static inline unsigned convertToAXFDateTimeComponents(DateComponentsType type)
{
    switch (type) {
    case DateComponentsType::Invalid:
        return 0;
    case DateComponentsType::Date:
        return AXFDateTimeComponentDays | AXFDateTimeComponentMonths | AXFDateTimeComponentYears;
    case DateComponentsType::DateTimeLocal:
        return AXFDateTimeComponentSeconds | AXFDateTimeComponentMinutes | AXFDateTimeComponentHours
            | AXFDateTimeComponentDays | AXFDateTimeComponentMonths | AXFDateTimeComponentYears;
    case DateComponentsType::Month:
        return AXFDateTimeComponentMonths | AXFDateTimeComponentYears;
    case DateComponentsType::Time:
        return AXFDateTimeComponentSeconds | AXFDateTimeComponentMinutes | AXFDateTimeComponentHours;
    case DateComponentsType::Week:
        return 0;
    };
}

// VoiceOver expects the datetime value in the local time zone. Since we store it in GMT, we need to convert it to local before returning it to VoiceOver.
// This helper funtion computes the offset to go from local to GMT and returns its opposite.
static inline NSInteger gmtToLocalTimeOffset(DateComponentsType type)
{
    NSTimeZone *timeZone = [NSTimeZone localTimeZone];
    NSDate *now = [NSDate date];
    NSInteger offset = -1 * [timeZone secondsFromGMTForDate:now];
    if (type != DateComponentsType::DateTimeLocal && [timeZone isDaylightSavingTimeForDate:now])
        return offset + 3600; // + number of seconds in an hour.
    return offset;
}

@implementation WebAccessibilityObjectWrapper

- (void)dealloc
{
    AX_ASSERT(!self.axBackingObject);
    [super dealloc];
}

- (void)detach
{
    AX_ASSERT(isMainThread());

    // If the IsolatedObject is initialized, do not UnregisterUniqueIdForUIElement here because the wrapper may be in the middle of serving a request on the AX thread.
    // The IsolatedObject is capable to tend to some requests after the live object is gone.
    // In regular mode, UnregisterUniqueIdForUIElement immediately.
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    if (!m_isolatedObjectInitialized)
#endif
        NSAccessibilityUnregisterUniqueIdForUIElement(self);

    [super detach];
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
- (void)detachIsolatedObject:(AccessibilityDetachmentType)detachmentType
{
    // Only unregister this wrapper if the underlying object or cache is being destroyed. Unregistering it in other cases (like `ElementChanged`)
    // would cause AX clients to get a notification that this wrapper was destroyed, which wouldn't be true.
    if (detachmentType == AccessibilityDetachmentType::ElementDestroyed || detachmentType == AccessibilityDetachmentType::CacheDestroyed)
        NSAccessibilityUnregisterUniqueIdForUIElement(self);
    [super detachIsolatedObject:detachmentType];
}
#endif

- (id)attachmentView
{
    auto result = Accessibility::retrieveValueFromMainThreadWithTimeout([protectedSelf = retainPtr(self)] () -> RetainPtr<id> {
        RefPtr<AXCoreObject> backingObject = protectedSelf.get().axBackingObject;
        if (!backingObject)
            return nil;

        RefPtr widget = backingObject->widgetForAttachmentView();
        return widget ? NSAccessibilityUnignoredDescendant(protect(widget->platformWidget())) : nil;
    }, Accessibility::PluginTimeout);

    return result.value ? (*result.value).autorelease() : nil;
}

#pragma mark SystemInterface wrappers

static inline BOOL AXObjectIsTextMarker(id object)
{
    return object && CFGetTypeID((__bridge CFTypeRef)object) == AXTextMarkerGetTypeID();
}

static inline BOOL AXObjectIsTextMarkerRange(id object)
{
    return object && CFGetTypeID((__bridge CFTypeRef)object) == AXTextMarkerRangeGetTypeID();
}

#pragma mark Other helpers

static IntRect screenToContents(AXCoreObject& axObject, IntRect&& rect)
{
    AX_ASSERT(isMainThread());

    RefPtr document = axObject.document();
    RefPtr frameView = document ? document->view() : nullptr;
    if (!frameView)
        return { };

    return AXObjectCache::mapScreenRectToContentsRect(*frameView, rect);
}

#pragma mark Select text helpers

// To be deprecated.
static std::pair<AccessibilitySearchTextCriteria, AccessibilityTextOperation> accessibilityTextCriteriaForParameterizedAttribute(const NSDictionary *parameterizedAttribute)
{
    AccessibilitySearchTextCriteria criteria;
    AccessibilityTextOperation operation;

    RetainPtr activityParameter = dynamic_objc_cast<NSString>([parameterizedAttribute objectForKey:NSAccessibilitySelectTextActivity]);
    RetainPtr ambiguityResolutionParameter = dynamic_objc_cast<NSString>([parameterizedAttribute objectForKey:NSAccessibilitySelectTextAmbiguityResolution]);
    RetainPtr replacementStringParameter = dynamic_objc_cast<NSString>([parameterizedAttribute objectForKey:NSAccessibilitySelectTextReplacementString]);
    RetainPtr searchStringsParameter = dynamic_objc_cast<NSArray>([parameterizedAttribute objectForKey:NSAccessibilitySelectTextSearchStrings]);

    if (activityParameter) {
        if ([activityParameter isEqualToString:NSAccessibilitySelectTextActivityFindAndReplace])
            operation.type = AccessibilityTextOperationType::Replace;
        else if ([activityParameter isEqualToString:NSAccessibilitySelectTextActivityFindAndCapitalize])
            operation.type = AccessibilityTextOperationType::Capitalize;
        else if ([activityParameter isEqualToString:NSAccessibilitySelectTextActivityFindAndLowercase])
            operation.type = AccessibilityTextOperationType::Lowercase;
        else if ([activityParameter isEqualToString:NSAccessibilitySelectTextActivityFindAndUppercase])
            operation.type = AccessibilityTextOperationType::Uppercase;
    }

    criteria.direction = AccessibilitySearchTextDirection::Closest;
    if (ambiguityResolutionParameter) {
        if ([ambiguityResolutionParameter isEqualToString:NSAccessibilitySelectTextAmbiguityResolutionClosestAfterSelection])
            criteria.direction = AccessibilitySearchTextDirection::Forward;
        else if ([ambiguityResolutionParameter isEqualToString:NSAccessibilitySelectTextAmbiguityResolutionClosestBeforeSelection])
            criteria.direction = AccessibilitySearchTextDirection::Backward;
    }

    if (replacementStringParameter)
        operation.replacementStrings = { String(replacementStringParameter.get()) };

    if (searchStringsParameter)
        criteria.searchStrings = makeVector<String>(searchStringsParameter.get());

    return std::make_pair(criteria, operation);
}

static AccessibilitySearchTextCriteria accessibilitySearchTextCriteriaForParameterizedAttribute(const NSDictionary *params)
{
    AccessibilitySearchTextCriteria criteria;

    RetainPtr searchStrings = dynamic_objc_cast<NSArray>([params objectForKey:NSAccessibilitySearchTextSearchStrings]);
    RetainPtr start = dynamic_objc_cast<NSString>([params objectForKey:NSAccessibilitySearchTextStartFrom]);
    RetainPtr direction = dynamic_objc_cast<NSString>([params objectForKey:NSAccessibilitySearchTextDirection]);

    if (searchStrings)
        criteria.searchStrings = makeVector<String>(searchStrings.get());

    if (start) {
        if ([start isEqualToString:NSAccessibilitySearchTextStartFromBegin])
            criteria.start = AccessibilitySearchTextStartFrom::Begin;
        else if ([start isEqualToString:NSAccessibilitySearchTextStartFromEnd])
            criteria.start = AccessibilitySearchTextStartFrom::End;
    }

    if (direction) {
        if ([direction isEqualToString:NSAccessibilitySearchTextDirectionBackward])
            criteria.direction = AccessibilitySearchTextDirection::Backward;
        else if ([direction isEqualToString:NSAccessibilitySearchTextDirectionClosest])
            criteria.direction = AccessibilitySearchTextDirection::Closest;
        else if ([direction isEqualToString:NSAccessibilitySearchTextDirectionAll])
            criteria.direction = AccessibilitySearchTextDirection::All;
    }

    return criteria;
}

static AccessibilityTextOperation accessibilityTextOperationForParameterizedAttribute(AXObjectCache* axObjectCache, const NSDictionary *parameterizedAttribute)
{
    AccessibilityTextOperation operation;

    RetainPtr markerRanges = dynamic_objc_cast<NSArray>([parameterizedAttribute objectForKey:NSAccessibilityTextOperationMarkerRanges]);
    RetainPtr operationType = dynamic_objc_cast<NSString>([parameterizedAttribute objectForKey:NSAccessibilityTextOperationType]);
    RetainPtr individualReplacementStrings = dynamic_objc_cast<NSArray>([parameterizedAttribute objectForKey:NSAccessibilityTextOperationIndividualReplacementStrings]);
    RetainPtr replacementString = dynamic_objc_cast<NSString>([parameterizedAttribute objectForKey:NSAccessibilityTextOperationReplacementString]);
    RetainPtr smartReplace = dynamic_objc_cast<NSNumber>([parameterizedAttribute objectForKey:NSAccessibilityTextOperationSmartReplace]);

    if (markerRanges) {
        operation.textRanges = makeVector(markerRanges.get(), [&axObjectCache] (id markerRange) {
            AX_ASSERT(AXObjectIsTextMarkerRange(markerRange));
            return rangeForTextMarkerRange(axObjectCache, (AXTextMarkerRangeRef)markerRange);
        });
    }

    if (operationType) {
        if ([operationType isEqualToString:NSAccessibilityTextOperationReplace])
            operation.type = AccessibilityTextOperationType::Replace;
        else if ([operationType isEqualToString:NSAccessibilityTextOperationReplacePreserveCase])
            operation.type = AccessibilityTextOperationType::ReplacePreserveCase;
        else if ([operationType isEqualToString:NSAccessibilityTextOperationCapitalize])
            operation.type = AccessibilityTextOperationType::Capitalize;
        else if ([operationType isEqualToString:NSAccessibilityTextOperationLowercase])
            operation.type = AccessibilityTextOperationType::Lowercase;
        else if ([operationType isEqualToString:NSAccessibilityTextOperationUppercase])
            operation.type = AccessibilityTextOperationType::Uppercase;
    }

    if (individualReplacementStrings) {
        operation.replacementStrings = makeVector<String>(individualReplacementStrings.get());
    } else if (replacementString)
        operation.replacementStrings = { String(replacementString.get()) };

    if (smartReplace)
        operation.smartReplace = [smartReplace boolValue] ? AccessibilityTextOperationSmartReplace::Yes : AccessibilityTextOperationSmartReplace::No;

    return operation;
}

static std::pair<AXTextMarkerRange, AccessibilitySearchDirection> misspellingSearchCriteriaForParameterizedAttribute(const NSDictionary *params)
{
    RetainPtr<id> markerRangeRef = [params objectForKey:NSAccessibilityStartTextMarkerRangeParam];
    if (!AXObjectIsTextMarkerRange(markerRangeRef.get()))
        return { };

    std::pair<AXTextMarkerRange, AccessibilitySearchDirection> criteria;
    criteria.first = AXTextMarkerRange { (AXTextMarkerRangeRef)markerRangeRef.get() };

    RetainPtr forward = dynamic_objc_cast<NSNumber>([params objectForKey:NSAccessibilitySearchTextDirection]);
    if (forward)
        criteria.second = [forward boolValue] ? AccessibilitySearchDirection::Next : AccessibilitySearchDirection::Previous;
    else
        criteria.second = AccessibilitySearchDirection::Next;

    return criteria;
}

#pragma mark Cross-process search helpers

// Creates an NSAccessibilityRemoteUIElement from an AccessibilityRemoteToken.
// Returns nil if the token is empty or element creation fails.
static RetainPtr<id> remoteElementFromToken(const AccessibilityRemoteToken& token)
{
    if (token.bytes.isEmpty())
        return nil;
    RetainPtr<NSData> tokenData = adoptNS([[NSData alloc] initWithBytes:borrow(token.bytes)->span().data() length:token.bytes.size()]);
    return adoptNS([[NSAccessibilityRemoteUIElement alloc] initWithRemoteToken:tokenData.get()]);
}

// Converts AccessibilitySearchResults to NSArray, creating platform elements for both
// local objects and remote tokens.
static RetainPtr<NSArray> searchResultsToNSArray(const AccessibilitySearchResults& searchResults, unsigned limit)
{
    RetainPtr<NSMutableArray> result = adoptNS([[NSMutableArray alloc] init]);
    for (const auto& searchResult : borrow(searchResults)) {
        if ([result count] >= limit)
            break;

        if (RefPtr object = searchResult.objectIfLocalResult()) {
            if (RetainPtr wrapper = object->wrapper())
                [result addObject:wrapper.get()];
        } else if (searchResult.isRemote()) {
            if (RetainPtr remoteElement = remoteElementFromToken(*searchResult.remoteToken()))
                [result addObject:remoteElement.get()];
        }
    }
    return result;
}

// Performs a search that may span multiple web content processes.
// For remote frames encountered during the search, sends IPC to query them and merges results.
// If we're in a child frame, eagerly dispatches parent search in parallel with local search.
static RetainPtr<NSArray> performSearchWithRemoteFrames(AXCoreObject& backingObject, AccessibilitySearchCriteria&& criteria)
{
    unsigned originalLimit = criteria.resultsLimit;
    auto searchResults = performSearchWithParentCoordination(backingObject, WTF::move(criteria));
    return searchResultsToNSArray(searchResults, originalLimit);
}

#pragma mark Text Marker helpers

static RetainPtr<AXTextMarkerRef> nextTextMarker(AXObjectCache* cache, const AXTextMarker& marker)
{
    if (!cache)
        return nil;

    auto nextMarker = cache->nextTextMarker(marker);
    return nextMarker ? nextMarker.platformData() : nil;
}

static RetainPtr<AXTextMarkerRef> previousTextMarker(AXObjectCache* cache, const AXTextMarker& marker)
{
    if (!cache)
        return nil;

    auto previousMarker = cache->previousTextMarker(marker);
    return previousMarker ? previousMarker.platformData() : nil;
}

static NSAttributedString *attributedStringForTextMarkerRange(const AXCoreObject& object, AXTextMarkerRangeRef textMarkerRangeRef, AXCoreObject::SpellCheck spellCheck)
{
    if (!textMarkerRangeRef)
        return nil;

    return object.attributedStringForTextMarkerRange({ textMarkerRangeRef }, spellCheck).autorelease();
}

#if ENABLE(WRITING_TOOLS)
static bool isTextAreaOrEditableWebArea(AXCoreObject& backingObject)
{
    return backingObject.role() == AccessibilityRole::TextArea || backingObject.isEditableWebArea();
}
#endif // ENABLE(WRITING_TOOLS)

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (NSArray*)accessibilityActionNames
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return nil;

    // All elements should get ShowMenu and ScrollToVisible.
    // But certain earlier VoiceOver versions do not support scroll to visible, and it confuses them to see it in the list.
    static NeverDestroyed<RetainPtr<NSArray>> defaultElementActions = @[NSAccessibilityShowMenuAction, NSAccessibilityScrollToVisibleAction];

    // Action elements allow Press.
    // The order is important to VoiceOver, which expects the 'default' action to be the first action. In this case the default action should be press.
    static NeverDestroyed<RetainPtr<NSArray>> actionElementActions = @[NSAccessibilityPressAction, NSAccessibilityShowMenuAction, NSAccessibilityScrollToVisibleAction];

    // Menu elements allow Press and Cancel.
    static NeverDestroyed<RetainPtr<NSArray>> menuElementActions = [actionElementActions.get() arrayByAddingObject:NSAccessibilityCancelAction];

    static NeverDestroyed<RetainPtr<NSArray>> incrementorActions = [defaultElementActions.get() arrayByAddingObjectsFromArray:@[NSAccessibilityIncrementAction, NSAccessibilityDecrementAction]];

#if ENABLE(WRITING_TOOLS)
    static NeverDestroyed<RetainPtr<NSArray>> actionElementActionsWithShowWritingTools = [actionElementActions.get() arrayByAddingObject:NSAccessibilityShowWritingToolsAction];
    static NeverDestroyed<RetainPtr<NSArray>> defaultElementActionsWithShowWritingTools = [defaultElementActions.get() arrayByAddingObject:NSAccessibilityShowWritingToolsAction];
#endif // ENABLE(WRITING_TOOLS)

    if (backingObject->isSlider() || (backingObject->isSpinButton() && backingObject->spinButtonType() == SpinButtonType::Standalone)) {
        // Non-standalone spinbuttons should not advertise the increment and decrement actions because they have separate increment and decrement controls.
        return incrementorActions.get().get();
    }

    if (backingObject->isMenuRelated())
        return menuElementActions.get().get();
    if (backingObject->isAttachment())
        return [[self attachmentView] accessibilityActionNames];

#if ENABLE(WRITING_TOOLS)
    auto shouldExposeShowWritingTools = [&] {
        return backingObject->writingToolsAvailable() && isTextAreaOrEditableWebArea(*backingObject);
    };
#endif // ENABLE(WRITING_TOOLS)

    if (backingObject->supportsPressAction()) {
#if ENABLE(WRITING_TOOLS)
        if (shouldExposeShowWritingTools())
            return actionElementActionsWithShowWritingTools.get().get();
#endif // ENABLE(WRITING_TOOLS)
        return actionElementActions.get().get();
    }

#if ENABLE(WRITING_TOOLS)
    if (shouldExposeShowWritingTools())
        return defaultElementActionsWithShowWritingTools.get().get();
#endif // ENABLE(WRITING_TOOLS)

    return defaultElementActions.get().get();
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

- (NSArray *)_additionalAccessibilityAttributeNames:(const RefPtr<AXCoreObject>&)backingObject
{
    NSMutableArray *additional = [NSMutableArray array];
    if (backingObject->supportsActiveDescendant())
        [additional addObject:NSAccessibilityActiveElementAttribute];

    if (backingObject->supportsARIAOwns())
        [additional addObject:NSAccessibilityOwnsAttribute];

    if (backingObject->supportsExpanded() || backingObject->isSummary())
        [additional addObject:NSAccessibilityExpandedAttribute];

    if (backingObject->isScrollbar()
        || backingObject->isRadioGroup()
        || backingObject->isSplitter()
        || backingObject->isToolbar()
        || backingObject->role() == AccessibilityRole::HorizontalRule)
        [additional addObject:NSAccessibilityOrientationAttribute];

    if (backingObject->supportsDragging())
        [additional addObject:NSAccessibilityGrabbedAttribute];

    if (backingObject->supportsDropping())
        [additional addObject:NSAccessibilityDropEffectsAttribute];

    if (backingObject->isExposableTable() && backingObject->supportsSelectedRows())
        [additional addObject:NSAccessibilitySelectedRowsAttribute];

    if (backingObject->isTreeGrid() && backingObject->isExposableTable())
        [additional addObject:NSAccessibilityOrientationAttribute];

    if (backingObject->supportsSetSize())
        [additional addObject:NSAccessibilityARIASetSizeAttribute];

    if (backingObject->supportsPosInSet())
        [additional addObject:NSAccessibilityARIAPosInSetAttribute];

    if (backingObject->supportsKeyShortcuts())
        [additional addObject:NSAccessibilityKeyShortcutsAttribute];

    if (backingObject->supportsLiveRegion()) {
        [additional addObject:NSAccessibilityARIALiveAttribute];
        [additional addObject:NSAccessibilityARIARelevantAttribute];
    }

    bool addedHasPopup = false;
    if (backingObject->hasPopup()) {
        addedHasPopup = true;
        [additional addObject:NSAccessibilityHasPopupAttribute];
    }
    bool addedAriaAtomic = false;
    bool addedSortDirection = false;
    for (RefPtr ancestor = backingObject; ancestor; ancestor = ancestor->parentObject()) {
        if (!addedHasPopup && ancestor->isLink() && ancestor->hasPopup()) {
            // Require ancestor to be a link, matching AXCoreObject::selfOrAncestorLinkHasPopup.
            addedHasPopup = true;
            [additional addObject:NSAccessibilityHasPopupAttribute];
        }

        if (!addedAriaAtomic && ancestor->supportsLiveRegion()) {
            addedAriaAtomic = true;
            [additional addObject:NSAccessibilityARIAAtomicAttribute];
        }

        if (!addedSortDirection) {
            auto sortDirection = ancestor->sortDirection();
            if (sortDirection != AccessibilitySortDirection::None && sortDirection != AccessibilitySortDirection::Invalid) {
                addedSortDirection = true;
                [additional addObject:NSAccessibilitySortDirectionAttribute];
            }
        }
    }

    if (backingObject->supportsDatetimeAttribute())
        [additional addObject:NSAccessibilityDatetimeValueAttribute];

    if (backingObject->supportsRequiredAttribute())
        [additional addObject:NSAccessibilityRequiredAttribute];

    if (backingObject->isMathRoot()) {
        // The index of a square root is always known, so there's no object associated with it.
        if (!backingObject->isMathSquareRoot())
            [additional addObject:NSAccessibilityMathRootIndexAttribute];
        [additional addObject:NSAccessibilityMathRootRadicandAttribute];
    } else if (backingObject->isMathFraction()) {
        [additional addObject:NSAccessibilityMathFractionNumeratorAttribute];
        [additional addObject:NSAccessibilityMathFractionDenominatorAttribute];
        [additional addObject:NSAccessibilityMathLineThicknessAttribute];
    } else if (backingObject->isMathSubscriptSuperscript()) {
        [additional addObject:NSAccessibilityMathBaseAttribute];
        [additional addObject:NSAccessibilityMathSubscriptAttribute];
        [additional addObject:NSAccessibilityMathSuperscriptAttribute];
    } else if (backingObject->isMathUnderOver()) {
        [additional addObject:NSAccessibilityMathBaseAttribute];
        [additional addObject:NSAccessibilityMathUnderAttribute];
        [additional addObject:NSAccessibilityMathOverAttribute];
    } else if (backingObject->isMathFenced()) {
        [additional addObject:NSAccessibilityMathFencedOpenAttribute];
        [additional addObject:NSAccessibilityMathFencedCloseAttribute];
    } else if (backingObject->isMathMultiscript()) {
        [additional addObject:NSAccessibilityMathBaseAttribute];
        [additional addObject:NSAccessibilityMathPrescriptsAttribute];
        [additional addObject:NSAccessibilityMathPostscriptsAttribute];
    } else if (!backingObject->mathEncloseNotation().isEmpty())
        [additional addObject:NSAccessibilityMathEncloseNotationAttribute];

    // isStaticText() objects already include AXPath in their base attribute set above.
    if (!backingObject->isStaticText() && backingObject->supportsPath())
        [additional addObject:NSAccessibilityPathAttribute];

    if (backingObject->supportsExpandedTextValue())
        [additional addObject:NSAccessibilityExpandedTextValueAttribute];

    if (!backingObject->brailleLabel().isEmpty())
        [additional addObject:NSAccessibilityBrailleLabelAttribute];

    if (!backingObject->brailleRoleDescription().isEmpty())
        [additional addObject:NSAccessibilityBrailleRoleDescriptionAttribute];

    if (backingObject->detailedByObjects().size())
        [additional addObject:NSAccessibilityDetailsElementsAttribute];

    if (backingObject->errorMessageObjects().size())
        [additional addObject:NSAccessibilityErrorMessageElementsAttribute];

    if (backingObject->labelForObjects().size())
        [additional addObject:NSAccessibilityServesAsTitleForUIElementsAttribute];

    if (!backingObject->keyShortcuts().isEmpty())
        [additional addObject:NSAccessibilityKeyShortcutsAttribute];

    if (backingObject->titleUIElement())
        [additional addObject:NSAccessibilityTitleUIElementAttribute];

    if (backingObject->isColumnHeader() || backingObject->isRowHeader())
        [additional addObject:NSAccessibilitySortDirectionAttribute];

    // Only expose AXARIACurrent attribute when the element is set to be current item.
    if (backingObject->currentState() != AccessibilityCurrentState::False)
        [additional addObject:NSAccessibilityARIACurrentAttribute];

    if (backingObject->isTreeItem() && backingObject->supportsCheckedState()) {
        // Tree items normally do not support value, but should if they are checkable.
        [additional addObject:NSAccessibilityValueAttribute];
    }

    // Menu items that are controls get controlAttrs instead of menuItemAttrs, so add the menu item mark they would otherwise lose.
    if (backingObject->isMenuItem() && backingObject->isControl())
        [additional addObject:(NSString *)kAXMenuItemMarkCharAttribute];

    return additional;
}

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (NSArray *)accessibilityAttributeNames
{
    AXTRACE("WebAccessibilityObjectWrapper accessibilityAttributeNames"_s);

    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return nil;

    // TODO: we definitely don't want to return accessibilityAttributeNames for AccessibilityScrollViews,
    // only for external attachments like PDFs. Figure out some more specific logic to do this only when needed.
#if !ENABLE_ACCESSIBILITY_LOCAL_FRAME
    if (backingObject->isAttachment())
        return [[self attachmentView] accessibilityAttributeNames];
#endif // !ENABLE_ACCESSIBILITY_LOCAL_FRAME

    static NeverDestroyed<RetainPtr<NSArray>> attributes = @[
        NSAccessibilityRoleAttribute,
        NSAccessibilitySubroleAttribute,
        NSAccessibilityRoleDescriptionAttribute,
        NSAccessibilityChildrenAttribute,
        NSAccessibilityChildrenInNavigationOrderAttribute,
        NSAccessibilityHelpAttribute,
        NSAccessibilityParentAttribute,
        NSAccessibilityPositionAttribute,
        NSAccessibilitySizeAttribute,
        NSAccessibilityTitleAttribute,
        NSAccessibilityDescriptionAttribute,
        NSAccessibilityValueAttribute,
        NSAccessibilityFocusedAttribute,
        NSAccessibilityEnabledAttribute,
        NSAccessibilityWindowAttribute,
        NSAccessibilitySelectedTextMarkerRangeAttribute,
        NSAccessibilityStartTextMarkerAttribute,
        NSAccessibilityEndTextMarkerAttribute,
        NSAccessibilityVisitedAttribute,
        NSAccessibilityLinkedUIElementsAttribute,
        NSAccessibilitySelectedAttribute,
        NSAccessibilityBlockQuoteLevelAttribute,
        NSAccessibilityTopLevelUIElementAttribute,
        NSAccessibilityLanguageAttribute,
        NSAccessibilityDOMIdentifierAttribute,
        NSAccessibilityDOMClassListAttribute,
        NSAccessibilityFocusableAncestorAttribute,
        NSAccessibilityEditableAncestorAttribute,
        NSAccessibilityHighestEditableAncestorAttribute,
        NSAccessibilityTextInputMarkedRangeAttribute,
        NSAccessibilityTextInputMarkedTextMarkerRangeAttribute,
        NSAccessibilityVisibleCharacterRangeAttribute,
#if !ENABLE(ACCESSIBILITY_LOCAL_FRAME)
        // With local frames enabled, all positions are returned in screen-space so
        // that VoiceOver doesn't have to convert from relative -> screen space.
        NSAccessibilityRelativeFrameAttribute,
#endif
        // AppKit needs to know the screen height in order to do the coordinate conversion.
        NSAccessibilityPrimaryScreenHeightAttribute,
        // All objects should expose the ARIA busy attribute (ARIA 1.1 with ISSUE-538).
        NSAccessibilityElementBusyAttribute,
        // This exists to tell assistive technologies that WebKit stitches adjacent text
        // elements together in the accessibility tree — thus, assistive technologies know
        // they don't need to.
        @"AXPerformsOwnTextStitching",
        // This indicates to assistive technologies whether WebKit will handle posting
        // announcements for live region updates, or whether the AT is responsible.
        @"AXPostsOwnLiveRegionAnnouncements"
    ];
    static NeverDestroyed spinButtonCommonAttributes = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityValueDescriptionAttribute];
        [tempArray addObject:NSAccessibilityMinValueAttribute];
        [tempArray addObject:NSAccessibilityMaxValueAttribute];
        return tempArray;
    }();
    static NeverDestroyed compositeSpinButtonAttributes = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:spinButtonCommonAttributes.get().get()]);
        [tempArray addObject:NSAccessibilityIncrementButtonAttribute];
        [tempArray addObject:NSAccessibilityDecrementButtonAttribute];
        return tempArray;
    }();
    static NeverDestroyed anchorAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityURLAttribute];
        [tempArray addObject:NSAccessibilityAccessKeyAttribute];
        [tempArray addObject:NSAccessibilityLinkRelationshipTypeAttribute];
        return tempArray;
    }();
    static NeverDestroyed webAreaAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        // WebAreas should not expose AXSubrole.
        [tempArray removeObject:NSAccessibilitySubroleAttribute];
        // WebAreas should not expose ancestor attributes
        [tempArray removeObject:NSAccessibilityFocusableAncestorAttribute];
        [tempArray removeObject:NSAccessibilityEditableAncestorAttribute];
        [tempArray removeObject:NSAccessibilityHighestEditableAncestorAttribute];
        [tempArray addObject:NSAccessibilityLinkUIElementsAttribute];
        [tempArray addObject:NSAccessibilityLoadedAttribute];
        [tempArray addObject:NSAccessibilityLayoutCountAttribute];
        [tempArray addObject:NSAccessibilityLoadingProgressAttribute];
        [tempArray addObject:NSAccessibilityURLAttribute];
        [tempArray addObject:NSAccessibilityCaretBrowsingEnabledAttribute];
        [tempArray addObject:NSAccessibilityPreventKeyboardDOMEventDispatchAttribute];
        return tempArray;
    }();
    static NeverDestroyed textAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityNumberOfCharactersAttribute];
        [tempArray addObject:NSAccessibilitySelectedTextAttribute];
        [tempArray addObject:NSAccessibilitySelectedTextRangeAttribute];
        [tempArray addObject:NSAccessibilityInsertionPointLineNumberAttribute];
        [tempArray addObject:NSAccessibilityAccessKeyAttribute];
        [tempArray addObject:NSAccessibilityRequiredAttribute];
        [tempArray addObject:NSAccessibilityInvalidAttribute];
        [tempArray addObject:NSAccessibilityPlaceholderValueAttribute];
        [tempArray addObject:NSAccessibilityValueAutofillAvailableAttribute];
        [tempArray addObject:NSAccessibilityIntersectionWithSelectionRangeAttribute];
        return tempArray;
    }();
    static NeverDestroyed listAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityActiveElementAttribute];
        [tempArray addObject:NSAccessibilitySelectedChildrenAttribute];
        [tempArray addObject:NSAccessibilityVisibleChildrenAttribute];
        [tempArray addObject:NSAccessibilityOrientationAttribute];
        return tempArray;
    }();
    static NeverDestroyed listBoxAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:listAttrs.get().get()]);
        [tempArray addObject:NSAccessibilityAccessKeyAttribute];
        [tempArray addObject:NSAccessibilityRequiredAttribute];
        [tempArray addObject:NSAccessibilityInvalidAttribute];
        [tempArray addObject:NSAccessibilityOrientationAttribute];
        return tempArray;
    }();
    static NeverDestroyed rangeAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityMinValueAttribute];
        [tempArray addObject:NSAccessibilityMaxValueAttribute];
        [tempArray addObject:NSAccessibilityOrientationAttribute];
        [tempArray addObject:NSAccessibilityValueDescriptionAttribute];
        return tempArray;
    }();
    static NeverDestroyed menuBarAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilitySelectedChildrenAttribute];
        [tempArray addObject:NSAccessibilityOrientationAttribute];
        return tempArray;
    }();
    static NeverDestroyed menuAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilitySelectedChildrenAttribute];
        [tempArray addObject:NSAccessibilityOrientationAttribute];
        return tempArray;
    }();
    static NeverDestroyed menuItemAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityTitleAttribute];
        [tempArray addObject:NSAccessibilityDescriptionAttribute];
        [tempArray addObject:NSAccessibilityHelpAttribute];
        [tempArray addObject:NSAccessibilitySelectedAttribute];
        [tempArray addObject:(NSString*)kAXMenuItemCmdCharAttribute];
        [tempArray addObject:(NSString*)kAXMenuItemCmdVirtualKeyAttribute];
        [tempArray addObject:(NSString*)kAXMenuItemCmdGlyphAttribute];
        [tempArray addObject:(NSString*)kAXMenuItemCmdModifiersAttribute];
        [tempArray addObject:(NSString*)kAXMenuItemMarkCharAttribute];
        [tempArray addObject:(NSString*)kAXMenuItemPrimaryUIElementAttribute];
        [tempArray addObject:NSAccessibilityServesAsTitleForUIElementsAttribute];
        [tempArray addObject:NSAccessibilityFocusedAttribute];
        return tempArray;
    }();
    static NeverDestroyed<RetainPtr<NSArray>> sharedControlAttrs = @[
        NSAccessibilityAccessKeyAttribute,
        NSAccessibilityRequiredAttribute,
        NSAccessibilityInvalidAttribute,
    ];
    static NeverDestroyed<RetainPtr<NSArray>> sharedComboBoxAttrs = @[
        NSAccessibilitySelectedChildrenAttribute,
        NSAccessibilityExpandedAttribute,
        NSAccessibilityOrientationAttribute,
    ];
    static NeverDestroyed controlAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObjectsFromArray:sharedControlAttrs.get().get()];
        return tempArray;
    }();
    static NeverDestroyed buttonAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        // Buttons should not expose AXValue.
        [tempArray removeObject:NSAccessibilityValueAttribute];
        [tempArray addObject:NSAccessibilityAccessKeyAttribute];
        [tempArray addObject:NSAccessibilityInvalidAttribute];
        return tempArray;
    }();
    static NeverDestroyed popupOrToggleButtonAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:buttonAttrs.get().get()]);
        // Popup and toggle buttons do expose AXValue.
        [tempArray addObject:NSAccessibilityValueAttribute];
        return tempArray;
    }();
    static NeverDestroyed comboBoxAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:controlAttrs.get().get()]);
        [tempArray addObjectsFromArray:sharedComboBoxAttrs.get().get()];
        return tempArray;
    }();
    static NeverDestroyed textComboBoxAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:textAttrs.get().get()]);
        [tempArray addObjectsFromArray:sharedControlAttrs.get().get()];
        [tempArray addObjectsFromArray:sharedComboBoxAttrs.get().get()];
        return tempArray;
    }();
    static NeverDestroyed tableAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityRowsAttribute];
        [tempArray addObject:NSAccessibilityVisibleRowsAttribute];
        [tempArray addObject:NSAccessibilityColumnsAttribute];
        [tempArray addObject:NSAccessibilityVisibleColumnsAttribute];
        [tempArray addObject:NSAccessibilityVisibleCellsAttribute];
        [tempArray addObject:NSAccessibilityColumnHeaderUIElementsAttribute];
        [tempArray addObject:NSAccessibilityRowHeaderUIElementsAttribute];
        [tempArray addObject:NSAccessibilityHeaderAttribute];
        [tempArray addObject:NSAccessibilityColumnCountAttribute];
        [tempArray addObject:NSAccessibilityRowCountAttribute];
        [tempArray addObject:NSAccessibilityARIAColumnCountAttribute];
        [tempArray addObject:NSAccessibilityARIARowCountAttribute];
        [tempArray addObject:NSAccessibilitySelectedCellsAttribute];
        [tempArray addObject:NSAccessibilitySelectedChildrenAttribute];
        [tempArray addObject:NSAccessibilityTableLevelAttribute];
        return tempArray;
    }();
    static NeverDestroyed tableRowAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityIndexAttribute];
        // FIXME: Consider exposing NSAccessibilityARIARowIndexAttribute and NSAccessibilityRowIndexDescriptionAttribute,
        // i.e. aria-rowindex and aria-rowindextext, just like already done for cells
        // https://bugs.webkit.org/show_bug.cgi?id=296857
        return tempArray;
    }();
    static NeverDestroyed tableColAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityIndexAttribute];
        [tempArray addObject:NSAccessibilityHeaderAttribute];
        [tempArray addObject:NSAccessibilityRowsAttribute];
        [tempArray addObject:NSAccessibilityVisibleRowsAttribute];
        return tempArray;
    }();
    static NeverDestroyed tableCellAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityRowIndexRangeAttribute];
        [tempArray addObject:NSAccessibilityColumnIndexRangeAttribute];
        [tempArray addObject:NSAccessibilityColumnHeaderUIElementsAttribute];
        [tempArray addObject:NSAccessibilityRowHeaderUIElementsAttribute];
        [tempArray addObject:NSAccessibilityARIAColumnIndexAttribute];
        [tempArray addObject:NSAccessibilityARIARowIndexAttribute];
        [tempArray addObject:NSAccessibilityColumnIndexDescriptionAttribute];
        [tempArray addObject:NSAccessibilityRowIndexDescriptionAttribute];
        return tempArray;
    }();
    static NeverDestroyed groupAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityInlineTextAttribute];
        return tempArray;
    }();
    static NeverDestroyed inputImageAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:buttonAttrs.get().get()]);
        [tempArray addObject:NSAccessibilityURLAttribute];
        return tempArray;
    }();
    static NeverDestroyed secureFieldAttributes = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityRequiredAttribute];
        [tempArray addObject:NSAccessibilityInvalidAttribute];
        [tempArray addObject:NSAccessibilityPlaceholderValueAttribute];
        [tempArray addObject:NSAccessibilitySelectedTextRangeAttribute];
        return tempArray;
    }();
    static NeverDestroyed tabListAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityTabsAttribute];
        [tempArray addObject:NSAccessibilityContentsAttribute];
        [tempArray addObject:NSAccessibilityOrientationAttribute];
        [tempArray addObject:NSAccessibilitySelectedChildrenAttribute];
        return tempArray;
    }();
    static NeverDestroyed outlineAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityRequiredAttribute];
        [tempArray addObject:NSAccessibilitySelectedRowsAttribute];
        [tempArray addObject:NSAccessibilityRowsAttribute];
        [tempArray addObject:NSAccessibilityColumnsAttribute];
        [tempArray addObject:NSAccessibilityOrientationAttribute];
        [tempArray addObject:NSAccessibilitySelectedChildrenAttribute];
        return tempArray;
    }();
    static NeverDestroyed outlineRowAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:tableRowAttrs.get().get()]);
        [tempArray addObject:NSAccessibilityDisclosingAttribute];
        [tempArray addObject:NSAccessibilityDisclosedByRowAttribute];
        [tempArray addObject:NSAccessibilityDisclosureLevelAttribute];
        [tempArray addObject:NSAccessibilityDisclosedRowsAttribute];
        [tempArray removeObject:NSAccessibilityValueAttribute];
        return tempArray;
    }();
    static NeverDestroyed scrollViewAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityContentsAttribute];
        [tempArray addObject:NSAccessibilityHorizontalScrollBarAttribute];
        [tempArray addObject:NSAccessibilityVerticalScrollBarAttribute];
        return tempArray;
    }();
    static NeverDestroyed imageAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityImageOverlayElementsAttribute];
        [tempArray addObject:NSAccessibilityEmbeddedImageDescriptionAttribute];
        [tempArray addObject:NSAccessibilityImageDataSizeAttribute];
        [tempArray addObject:NSAccessibilityURLAttribute];
        return tempArray;
    }();
    static NeverDestroyed videoAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        // This should represent the URL of the video content, not the poster.
        [tempArray addObject:NSAccessibilityURLAttribute];
        return tempArray;
    }();
    static NeverDestroyed staticTextAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:attributes.get().get()]);
        [tempArray addObject:NSAccessibilityIntersectionWithSelectionRangeAttribute];
        [tempArray addObject:NSAccessibilityPathAttribute];
        return tempArray;
    }();

    RetainPtr<NSArray> objectAttributes = nil;
    if (backingObject->isSecureField())
        objectAttributes = secureFieldAttributes.get().get();
    else if (backingObject->isWebArea())
        objectAttributes = webAreaAttrs.get().get();
    else if (backingObject->isStaticText())
        objectAttributes = staticTextAttrs.get().get();
    else if (backingObject->isComboBox() && backingObject->isTextControl())
        objectAttributes = textComboBoxAttrs.get().get();
    else if (backingObject->isComboBox())
        objectAttributes = comboBoxAttrs.get().get();
    else if (backingObject->isTextControl())
        objectAttributes = textAttrs.get().get();
    else if (backingObject->isLink())
        objectAttributes = anchorAttrs.get().get();
    else if (backingObject->isImage())
        objectAttributes = imageAttrs.get().get();
    else if (backingObject->isTree())
        objectAttributes = outlineAttrs.get().get();
    else if (backingObject->isExposableTable())
        objectAttributes = tableAttrs.get().get();
    else if (backingObject->isTableColumn())
        objectAttributes = tableColAttrs.get().get();
    else if (backingObject->isExposedTableCell())
        objectAttributes = tableCellAttrs.get().get();
    else if (backingObject->isExposedTableRow()) {
        // An ARIA table row can be collapsed and expanded, so it needs the extra attributes.
        if (backingObject->isARIATreeGridRow())
            objectAttributes = outlineRowAttrs.get().get();
        else
            objectAttributes = tableRowAttrs.get().get();
    } else if (backingObject->isTreeItem())
        objectAttributes = outlineRowAttrs.get().get();
    else if (backingObject->isListBox())
        objectAttributes = listBoxAttrs.get().get();
    else if (backingObject->isList())
        objectAttributes = listAttrs.get().get();
    else if (backingObject->isProgressIndicator() || backingObject->isSlider() || backingObject->isSplitter())
        objectAttributes = rangeAttrs.get().get();
    // These are processed in order because an input image is a button, and a button is a control.
    else if (backingObject->isInputImage())
        objectAttributes = inputImageAttrs.get().get();
    else if (backingObject->isPopUpButton() || backingObject->isToggleButton())
        objectAttributes = popupOrToggleButtonAttrs.get().get();
    else if (backingObject->isButton())
        objectAttributes = buttonAttrs.get().get();
    // Spinbuttons have their own attributes, so check before the generic isControl().
    else if (backingObject->isSpinButton()) {
        if (backingObject->spinButtonType() == SpinButtonType::Composite)
            objectAttributes = compositeSpinButtonAttributes.get().get();
        else
            objectAttributes = spinButtonCommonAttributes.get().get();
    } else if (backingObject->isControl())
        objectAttributes = controlAttrs.get().get();

    else if (backingObject->isGroup() || backingObject->isListItem() || backingObject->role() == AccessibilityRole::Figure)
        objectAttributes = groupAttrs.get().get();
    else if (backingObject->isTabList())
        objectAttributes = tabListAttrs.get().get();
    else if (backingObject->isScrollArea())
        objectAttributes = scrollViewAttrs.get().get();
    else if (backingObject->isMenu())
        objectAttributes = menuAttrs.get().get();
    else if (backingObject->isMenuBar())
        objectAttributes = menuBarAttrs.get().get();
    else if (backingObject->isMenuItem())
        objectAttributes = menuItemAttrs.get().get();
    else if (backingObject->isVideo())
        objectAttributes = videoAttrs.get().get();

    if (!objectAttributes)
        objectAttributes = attributes.get().get();

    // Adding these additional attributes is separated so that we only call arrayByAddingObjectsFromArray
    // (which does a copy) if we have any uncommon attributes to add.
    RetainPtr<NSArray> additionalAttributes = [self _additionalAccessibilityAttributeNames:backingObject];
    if ([additionalAttributes count])
        objectAttributes = [objectAttributes arrayByAddingObjectsFromArray:additionalAttributes.get()];

    return objectAttributes.autorelease();
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

- (id)remoteAccessibilityParentObject
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    return backingObject ? backingObject->remoteParent().autorelease() : nil;
}

static void convertToVector(NSArray* array, AccessibilityObject::AccessibilityChildrenVector& vector)
{
    unsigned length = [array count];
    vector.reserveInitialCapacity(length);
    for (unsigned i = 0; i < length; ++i) {
        if (RefPtr object = [[array objectAtIndex:i] axBackingObject])
            vector.append(object.releaseNonNull());
    }
}

- (AXTextMarkerRangeRef)selectedTextMarkerRange
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return nil;

    auto range = backingObject->selectedTextMarkerRange();
    if (!range.start().isValid() || !range.end().isValid())
        return nil;

    return range;
}

- (id)_associatedPluginParent
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    return [self _associatedPluginParentWith:self.axBackingObject];
}

- (id)_associatedPluginParentWith:(const RefPtr<AXCoreObject>&)backingObject
{
    if (!backingObject || !backingObject->hasApplePDFAnnotationAttribute())
        return nil;

    auto result = Accessibility::retrieveValueFromMainThreadWithTimeout([protectedSelf = retainPtr(self)] () -> RetainPtr<id> {
        RefPtr<AXCoreObject> backingObject = protectedSelf.get().axBackingObject;
        if (!backingObject || !backingObject->hasApplePDFAnnotationAttribute())
            return nil;
        RefPtr document = dynamicDowncast<PluginDocument>(backingObject->document());
        if (!document)
            return nil;
        RefPtr widget = document->pluginWidget();
        if (!widget)
            return nil;
        RefPtr element = backingObject->element();
        return widget->accessibilityAssociatedPluginParentForElement(element.get());
    }, Accessibility::PluginTimeout);

    return result.value ? (*result.value).autorelease() : nil;
}

static void WebTransformCGPathToNSBezierPath(void* info, const CGPathElement *element)
{
    auto points = pointsSpan(element);
    NSBezierPath *bezierPath = (__bridge NSBezierPath *)info;
    switch (element->type) {
    case kCGPathElementMoveToPoint:
        [bezierPath moveToPoint:NSPointFromCGPoint(points[0])];
        break;
    case kCGPathElementAddLineToPoint:
        [bezierPath lineToPoint:NSPointFromCGPoint(points[0])];
        break;
    case kCGPathElementAddQuadCurveToPoint: {
        // Promote quad curve to cubic. points[0] = control point, points[1] = endpoint.
        // NSBezierPath has no quad curve method, so convert to cubic:
        //   cp1 = currentPoint + 2/3 * (quadCP - currentPoint)
        //   cp2 = endpoint + 2/3 * (quadCP - endpoint)
        NSPoint currentPoint = [bezierPath currentPoint];
        CGPoint qp = points[0];
        CGPoint ep = points[1];
        NSPoint cp1 = NSMakePoint(currentPoint.x + (2.0 / 3.0) * (qp.x - currentPoint.x), currentPoint.y + (2.0 / 3.0) * (qp.y - currentPoint.y));
        NSPoint cp2 = NSMakePoint(ep.x + (2.0 / 3.0) * (qp.x - ep.x), ep.y + (2.0 / 3.0) * (qp.y - ep.y));
        [bezierPath curveToPoint:NSPointFromCGPoint(ep) controlPoint1:cp1 controlPoint2:cp2];
        break;
    }
    case kCGPathElementAddCurveToPoint: {
        // points[0] = cp1, points[1] = cp2, points[2] = endpoint.
        // curveToPoint: takes the endpoint first, then control points.
        [bezierPath curveToPoint:NSPointFromCGPoint(points[2]) controlPoint1:NSPointFromCGPoint(points[0]) controlPoint2:NSPointFromCGPoint(points[1])];
        break;
    }
    case kCGPathElementCloseSubpath:
        [bezierPath closePath];
        break;
    }
}

- (NSBezierPath *)bezierPathFromPath:(CGPathRef)path
{
    NSBezierPath *bezierPath = [NSBezierPath bezierPath];
    CGPathApply(path, (__bridge void*)bezierPath, WebTransformCGPathToNSBezierPath);
    return bezierPath;
}

- (NSBezierPath *)path
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return NULL;

    Path path = backingObject->elementPath();
    if (path.isEmpty())
        return NULL;

    RetainPtr<CGPathRef> transformedPath = [self convertPathToScreenSpace:path];
    return [self bezierPathFromPath:transformedPath.get()];
}

// `unignoredChildren` must be the children of `backingObject`.
static NSArray *transformSpecialChildrenCases(AXCoreObject& backingObject, const Vector<Ref<AXCoreObject>>& unignoredChildren)
{
#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
    if (backingObject.isModel()) {
        auto modelChildren = backingObject.modelElementChildren();
        if (modelChildren.children.size()) {
            return createNSArray(WTF::move(modelChildren.children), [](auto&& child) -> id {
                return child.get();
            }).autorelease();
        }
    }
#endif

    if (!unignoredChildren.size()) {
        if (RetainPtr widgetChildren = renderWidgetChildren(backingObject))
            return widgetChildren.autorelease();
    }
    return nil;
}

static NSArray *children(AXCoreObject& backingObject)
{
    if (backingObject.isStaticText()) {
        if (RetainPtr paragraphElements = [protect(backingObject.wrapper()) preformattedParagraphElements])
            return paragraphElements.autorelease();
    }

    const auto& unignoredChildren = backingObject.crossFrameUnignoredChildren();
    RetainPtr<NSArray> specialChildren = transformSpecialChildrenCases(backingObject, unignoredChildren);
    if ([specialChildren count])
        return specialChildren.autorelease();

    // The tree's (AXOutline) children are supposed to be its rows and columns.
    // The ARIA spec doesn't have columns, so we just need rows.
    if (backingObject.isTree())
        return makeNSArray(backingObject.ariaTreeRows());

    // A tree item should only expose its content as its children (not its rows)
    if (backingObject.isTreeItem())
        return makeNSArray(backingObject.ariaTreeItemContent());

    return makeNSArray(unignoredChildren);
}

static RetainPtr<NSString> roleString(AXCoreObject& backingObject)
{
    String roleString = backingObject.rolePlatformString();
    if (!roleString.isEmpty())
        return roleString.createNSString();
    return NSAccessibilityUnknownRole;
}

static RetainPtr<NSString> subroleString(AXCoreObject& backingObject)
{
    if (backingObject.isEmptyGroup())
        return NSAccessibilityEmptyGroupSubrole;

    String subrole = backingObject.subrolePlatformString();
    if (!subrole.isEmpty())
        return subrole.createNSString();
    return nil;
}

static RetainPtr<NSString> roleDescription(AXCoreObject& backingObject)
{
    String roleDescription = backingObject.roleDescription();
    if (!roleDescription.isEmpty())
        return roleDescription.createNSString();

    RetainPtr axRole = roleString(backingObject);
    RetainPtr subrole = subroleString(backingObject);
    // Fallback to the system role description.
    // If we get the same string back, then as a last resort, return unknown.
    RetainPtr<NSString> systemRoleDescription = NSAccessibilityRoleDescription(axRole.get(), subrole.get());
    if (![systemRoleDescription isEqualToString:axRole.get()])
        return systemRoleDescription;
    return NSAccessibilityRoleDescription(NSAccessibilityUnknownRole, nil);
}

static id scrollViewParent(AXCoreObject& axObject)
{
    if (!axObject.isScrollArea())
        return nil;

#if ENABLE_ACCESSIBILITY_LOCAL_FRAME
    if (RefPtr crossFrameParent = axObject.crossFrameParentObject())
        return protect(crossFrameParent->wrapper()).autorelease();
#endif

    // If this scroll view provides it's parent object (because it's a sub-frame), then
    // we should not find the remoteAccessibilityParent.
    if (axObject.parentObject())
        return nil;

    if (RetainPtr platformWidget = axObject.platformWidget())
        return NSAccessibilityUnignoredAncestor(platformWidget.get());

    return axObject.remoteParent().autorelease();
}

- (id)windowElement:(NSString *)attributeName
{
    if (RetainPtr<id> remoteParent = self.remoteAccessibilityParentObject) {
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        return [remoteParent accessibilityAttributeValue:attributeName];
        ALLOW_DEPRECATED_DECLARATIONS_END
    }

    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    RefPtr axScrollView = backingObject ? backingObject->axScrollView() : nullptr;
    return axScrollView ? [protect(axScrollView->platformWidget()) window] : nil;
}

// Precondition types for conditional handlers. Each represents a single type check.
// Multiple preconditions can be combined with OR semantics using std::span.
enum class AttributePrecondition : uint8_t {
    IsWebArea,
    IsTextControl,
    IsExposableTable,
    IsTableColumn,
    IsExposedTableCell,
    IsTree,
    IsMathElement,
#if !HAVE(AX_TEXT_MARKER_RANGE_FOR_INTERSECTION_WITH_SELECTION_RANGE)
    IsStaticText,
#endif
    IsTreeItem,
    IsARIATreeGridRow,
    IsTableRow,
};

using AttributeHandler = id (*)(WebAccessibilityObjectWrapper*, AXCoreObject&);

struct AttributeHandlerEntry {
    AttributeHandler handler;
    // The handler will run if any preconditions matches. There
    // is no way to specify any "all must match" precondition
    // checks (but one could be added if we ever have a need for it).
    std::span<const AttributePrecondition> matchingPreconditions;
};

#pragma mark Handler functions for accessibilityAttributeValue:

static id handleWindowAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&)
{
    return [wrapper windowElement:NSAccessibilityWindowAttribute];
}

static id handleTopLevelUIElementAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&)
{
    return [wrapper windowElement:NSAccessibilityTopLevelUIElementAttribute];
}

static id handleRoleAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return roleString(backingObject).autorelease();
}

static id handleParentAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (RetainPtr scrollView = scrollViewParent(backingObject))
        return scrollView.autorelease();

    if (backingObject.isTreeItem()) {
        RefPtr ancestor = backingObject.parentObjectUnignored();
        while (ancestor) {
            if (ancestor->isTree())
                return protect(ancestor->wrapper()).autorelease();
            ancestor = ancestor->parentObjectUnignored();
        }
    }

    RefPtr parent = backingObject.crossFrameParentObjectUnignored();
    if (!parent)
        return nil;

#if !ENABLE_ACCESSIBILITY_LOCAL_FRAME
    if (backingObject.isWebArea() && parent->isAttachment())
        return [protect(parent->wrapper()) attachmentView];
#endif

    return protect(parent->wrapper()).autorelease();
}

static id handleSubroleAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return subroleString(backingObject).autorelease();
}

static id handlePrimaryScreenHeightAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.primaryScreenRect().height());
}

static id handleRelativeFrameAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto frame = backingObject.relativeFrame();
    if (backingObject.isControl())
        Accessibility::adjustControlSize(frame);
    return [NSValue valueWithRect:(NSRect)frame];
}

static id handleTitleAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject)
{
    if (backingObject.isAttachment()) {
        RetainPtr<id> attachmentView = [wrapper attachmentView];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        if ([[attachmentView accessibilityAttributeNames] containsObject:NSAccessibilityTitleAttribute])
            return [attachmentView accessibilityAttributeValue:NSAccessibilityTitleAttribute];
        ALLOW_DEPRECATED_DECLARATIONS_END
    }
    return backingObject.title().createNSString().autorelease();
}

static id handleDescriptionAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject)
{
    if (backingObject.isAttachment()) {
        id attachmentView = [wrapper attachmentView];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        if ([[attachmentView accessibilityAttributeNames] containsObject:NSAccessibilityDescriptionAttribute])
            return [attachmentView accessibilityAttributeValue:NSAccessibilityDescriptionAttribute];
        ALLOW_DEPRECATED_DECLARATIONS_END
    }
    return backingObject.descriptionAttributeValue().createNSString().autorelease();
}

static id handleInlineTextAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.isInlineText());
}

static id handleValueAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject)
{
    if (backingObject.isAttachment()) {
        id attachmentView = [wrapper attachmentView];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        if ([[attachmentView accessibilityAttributeNames] containsObject:NSAccessibilityValueAttribute])
            return [attachmentView accessibilityAttributeValue:NSAccessibilityValueAttribute];
        ALLOW_DEPRECATED_DECLARATIONS_END
    }

    auto value = backingObject.value();
    return WTF::switchOn(value,
        [] (bool& typedValue) -> id { return @(typedValue); },
        [] (unsigned& typedValue) -> id { return @(typedValue); },
        [] (float& typedValue) -> id { return @(typedValue); },
        [] (String& typedValue) -> id { return typedValue.createNSString().autorelease(); },
        [&backingObject] (WallTime& typedValue) -> id {
            NSInteger offset = gmtToLocalTimeOffset(backingObject.dateTimeComponentsType());
            auto time = typedValue.secondsSinceEpoch().value();
            NSDate *gmtDate = [NSDate dateWithTimeIntervalSince1970:time];
            return [NSDate dateWithTimeInterval:offset sinceDate:gmtDate];
        },
        [] (AccessibilityButtonState& typedValue) -> id { return @((unsigned)typedValue); },
        [] (AXCoreObject*& typedValue) { return typedValue ? (id)typedValue->wrapper() : nil; },
        [] (auto&) { return nil; }
    );
}

static id handleChildrenAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return children(backingObject);
}

static id handleDatetimeValueAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.datetimeAttributeValue().createNSString().autorelease();
}

static id handleARIACurrentAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.currentValue().createNSString().autorelease();
}

static id handleEnabledAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isEnabled()];
}

static id handleTitleUIElementAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr object = backingObject.titleUIElement();
    return object ? protect(object->wrapper()).autorelease() : nil;
}

static id handleValueDescriptionAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.valueDescription().createNSString().autorelease();
}

static id handleFocusedAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.isFocused());
}

static id handleRoleDescriptionAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return roleDescription(backingObject).autorelease();
}

static id handleLanguageAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.languageIncludingAncestors().createNSString().autorelease();
}

static id handleURLAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    URL url = backingObject.url();
    if (url.isNull())
        return nil;
    return url.createNSURL().autorelease();
}

static id handleSelectedTextMarkerRangeAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&)
{
    return (id)[wrapper selectedTextMarkerRange];
}

static id handleDisclosureLevelAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    int level = backingObject.hierarchicalLevel();
    if (level > 0)
        level -= 1;
    return @(level);
}

static id handlePlaceholderValueAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.placeholderValue().createNSString().autorelease();
}

static id handleRequiredAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isRequired()];
}

static id handlePopupValueAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.popupValueString().createNSString().autorelease();
}

static id handleInvalidAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.invalidStatusIncludingInferred().createNSString().autorelease();
}

static id handleHasPopupAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.selfOrAncestorLinkHasPopup()];
}

static id handleLinkedUIElementsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.linkedObjects());
}

static id handleElementBusyAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isBusy()];
}

static id handleIntersectionWithSelectionRangeAttribute(WebAccessibilityObjectWrapper *, AXCoreObject& backingObject)
{
    auto objectRange = backingObject.textMarkerRange();
    auto selectionRange = backingObject.selectedTextMarkerRange();
    auto intersection = selectionRange.intersectionWith(objectRange);
    if (!intersection.has_value())
        return nil;

#if HAVE(AX_TEXT_MARKER_RANGE_FOR_INTERSECTION_WITH_SELECTION_RANGE)
    return intersection->platformData().bridgingAutorelease();
#else
    auto intersectionCharacterRange = intersection->characterRange();
    if (intersectionCharacterRange.has_value())
        return [NSValue valueWithRange:intersectionCharacterRange.value()];
    return nil;
#endif
}

static id handleDRTSpeechAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&)
{
    return [wrapper baseAccessibilitySpeechHint];
}

static id handleExpandedAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isExpanded()];
}

static id handleSelectedChildrenAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto selectedChildren = backingObject.selectedChildren();
    return selectedChildren.size() ? makeNSArray(WTF::move(selectedChildren)) : nil;
}

static id handleSelectedAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isSelected()];
}

static id handleSizeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto size = backingObject.size();
    if (backingObject.isControl())
        Accessibility::adjustControlSize(size);
    return [NSValue valueWithSize:(CGSize)size];
}

static id handleOrientationAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    AccessibilityOrientation elementOrientation = backingObject.orientation();
    if (elementOrientation == AccessibilityOrientation::Vertical)
        return NSAccessibilityVerticalOrientationValue;
    if (elementOrientation == AccessibilityOrientation::Horizontal)
        return NSAccessibilityHorizontalOrientationValue;
    if (elementOrientation == AccessibilityOrientation::Undefined)
        return NSAccessibilityUnknownOrientationValue;
    return nil;
}

static id handleVisitedAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isVisitedLink()];
}

static id handleBlockQuoteLevelAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.blockquoteLevel());
}

static id handleEmbeddedImageDescriptionAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.embeddedImageDescription().createNSString().autorelease();
}

static id handleImageDataSizeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto size = backingObject.imageDataSize();
    return [NSValue valueWithSize:NSMakeSize(size.width(), size.height())];
}

static id handleContentsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.contents());
}

static id handleHelpAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&)
{
    return [wrapper baseAccessibilityHelpText];
}

static id handleDisclosingAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isExpanded()];
}

static id handleActiveElementAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr activeDescendant = backingObject.activeDescendant();
    return activeDescendant ? protect(activeDescendant->wrapper()).autorelease() : nil;
}

static id handleVisibleChildrenAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (backingObject.isListBox())
        return makeNSArray(backingObject.visibleChildren());
    if (backingObject.isList())
        return children(backingObject);
    return nil;
}

// WebArea-specific handlers
static id handleLinkUIElementsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.documentLinks());
}

static id handleLoadedAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isLoaded()];
}

static id handleLayoutCountAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.layoutCount());
}

static id handleLoadingProgressAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.loadingProgress());
}

static id handlePreventKeyboardDOMEventDispatchAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.preventKeyboardDOMEventDispatch()];
}

static id handleCaretBrowsingEnabledAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.caretBrowsingEnabled()];
}

#pragma mark -

#pragma mark TextControl-specific handlers

static id handleNumberOfCharactersAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.textLength());
}

static id handleSelectedTextAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    String selectedText = backingObject.selectedText();
    if (selectedText.isNull())
        return nil;
    return selectedText.createNSString().autorelease();
}

static id handleSelectedTextRangeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSValue valueWithRange:backingObject.selectedTextRange()];
}

static id handleInsertionPointLineNumberAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    int lineNumber = backingObject.insertionPointLineNumber();
    return lineNumber >= 0 ? @(lineNumber) : nil;
}

static id handleVisibleCharacterRangeAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject)
{
    if (backingObject.isSecureField())
        return nil;
    if (backingObject.isTextControl())
        return [NSValue valueWithRange:NSMakeRange(0, backingObject.textLength())];
    return [NSValue valueWithRange:[wrapper accessibilityVisibleCharacterRange]];
}

static id handleIncrementButtonAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr incrementButton = backingObject.incrementButton();
    return incrementButton ? protect(incrementButton->wrapper()).autorelease() : nil;
}

static id handleDecrementButtonAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr decrementButton = backingObject.decrementButton();
    return decrementButton ? protect(decrementButton->wrapper()).autorelease() : nil;
}

static id handleDateTimeComponentsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(convertToAXFDateTimeComponents(backingObject.dateTimeComponentsType()));
}

static id handleMenuItemMarkCharAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (backingObject.isChecked())
        return String(span(checkMarkCharacter)).createNSString().autorelease();

    // AppKit marks the selected item of a pop-up button's menu with a checkmark. Do the same for the selected
    // option of a base-appearance select (exposed as a menu item), but only with the checkmark the page shows.
    String checkmark = backingObject.selectedOptionCheckmark();
    return checkmark.isEmpty() ? nil : checkmark.createNSString().autorelease();
}

static id handleMinValueAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (backingObject.isIndeterminate())
        return @0;
    return [NSNumber numberWithFloat:backingObject.minValueForRange()];
}

static id handleMaxValueAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (backingObject.isIndeterminate())
        return @0;
    return [NSNumber numberWithFloat:backingObject.maxValueForRange()];
}

static id handlePositionAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSValue valueWithPoint:(CGPoint)backingObject.screenRelativePosition()];
}

static id handlePathAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&)
{
    return [wrapper path];
}

static id handleLineRectsAndTextAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&)
{
    auto result = Accessibility::retrieveValueFromMainThreadWithTimeout([protectedSelf = retainPtr(wrapper)] () -> RetainPtr<NSArray> {
        return protectedSelf.get().lineRectsAndText;
    }, Accessibility::LineRectsAndTextTimeout);

    return result.value ? (*result.value).autorelease() : nil;
}

static id handleImageOverlayElementsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto imageOverlayElements = backingObject.imageOverlayElements();
    return imageOverlayElements ? makeNSArray(*imageOverlayElements) : nil;
}

static id handleAccessKeyAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto accessKey = backingObject.accessKey();
    if (accessKey.isNull())
        return nil;
    return accessKey.createNSString().autorelease();
}

static id handleLinkRelationshipTypeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.linkRelValue().createNSString().autorelease();
}

static id handleTabsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (backingObject.isTabList())
        return makeNSArray(backingObject.tabChildren());
    return nil;
}

#pragma mark -

#pragma mark Table and tree specific handlers

static id handleRowsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    // Tree has its own row implementation.
    if (backingObject.isTree())
        return makeNSArray(backingObject.ariaTreeRows());
    // TableColumn returns its children as rows.
    if (backingObject.isTableColumn())
        return makeNSArray(backingObject.unignoredChildren());
    return makeNSArray(backingObject.rows());
}

static id handleVisibleRowsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    // TableColumn returns its children as visible rows.
    if (backingObject.isTableColumn())
        return makeNSArray(backingObject.unignoredChildren());
    return makeNSArray(backingObject.visibleRows());
}

static id handleColumnsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    // Trees return empty array for columns.
    if (backingObject.isTree())
        return @[];
    return makeNSArray(backingObject.columns());
}

static id handleTableSelectedRowsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto selectedChildren = backingObject.selectedChildren();
    return selectedChildren.size() ? makeNSArray(WTF::move(selectedChildren)) : nil;
}

NODELETE static id handleSelectedColumnsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject&)
{
    return nil;
}

static id handleSelectedCellsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.selectedCells());
}

static id handleColumnHeaderUIElementsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.columnHeaders());
}

// Header attribute has different implementations for Table vs TableColumn.
static id handleHeaderAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (backingObject.isTableColumn()) {
        RefPtr header = backingObject.columnHeader();
        return header ? protect(header->wrapper()).autorelease() : nil;
    }
    // Table case
    RefPtr headerContainer = backingObject.tableHeaderContainer();
    return headerContainer ? protect(headerContainer->wrapper()).autorelease() : nil;
}

static id handleRowHeaderUIElementsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.rowHeaders());
}

static id handleVisibleCellsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.cells());
}

static id handleColumnCountAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.columnCount());
}

static id handleRowCountAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.rowCount());
}

static id handleARIAColumnCountAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.axColumnCount());
}

static id handleARIARowCountAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.axRowCount());
}

#pragma mark -

#pragma mark TableCell-specific handlers

static id handleRowIndexRangeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto rowRange = backingObject.rowIndexRange();
    return [NSValue valueWithRange:NSMakeRange(rowRange.first, rowRange.second)];
}

static id handleColumnIndexRangeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto columnRange = backingObject.columnIndexRange();
    return [NSValue valueWithRange:NSMakeRange(columnRange.first, columnRange.second)];
}

static id handleARIAColumnIndexAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (std::optional columnIndex = backingObject.axColumnIndex())
        return @(*columnIndex);
    return @(-1);
}

static id handleARIARowIndexAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (std::optional rowIndex = backingObject.axRowIndex())
        return @(*rowIndex);
    return @(-1);
}

static id handleColumnIndexDescriptionAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    String columnIndexText = backingObject.axColumnIndexText();
    return !columnIndexText.isNull() ? columnIndexText.createNSString().autorelease() : nil;
}

static id handleRowIndexDescriptionAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    String rowIndexText = backingObject.axRowIndexText();
    return !rowIndexText.isNull() ? rowIndexText.createNSString().autorelease() : nil;
}

#pragma mark -

// Index attribute has different implementations for TableColumn, TreeItem, and TableRow.
static id handleIndexAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject)
{
    if (backingObject.isTableColumn())
        return @(backingObject.columnIndex());

    if (backingObject.isTreeItem()) {
        RefPtr ancestor = backingObject.parentObject();
        for (; ancestor && !ancestor->isTree(); ancestor = ancestor->parentObject())
        { }

        if (!ancestor)
            return nil;

        auto rowsCopy = ancestor->ariaTreeRows();
        size_t count = rowsCopy.size();
        for (size_t k = 0; k < count; ++k) {
            if (rowsCopy[k]->wrapper() == wrapper)
                return @(k);
        }
        return nil;
    }

    // TableRow case
    if (backingObject.isExposedTableRow())
        return @(backingObject.rowIndex());
    return nil;
}

static id handleDisclosedRowsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.disclosedRows());
}

// DisclosedByRow attribute has different implementations for TreeItem vs ARIATreeGridRow.
static id handleDisclosedByRowAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (backingObject.isTreeItem()) {
        RefPtr<AXCoreObject> ancestor = backingObject.parentObject();
        while (ancestor) {
            if (ancestor->isTreeItem())
                return protect(ancestor->wrapper()).autorelease();
            if (ancestor->isTree())
                return nil;
            ancestor = ancestor->parentObject();
        }
        return nil;
    }

    // ARIATreeGridRow case
    RefPtr row = backingObject.disclosedByRow();
    return row ? protect(row->wrapper()).autorelease() : nil;
}

static id handleStartTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject)
{
    if (AXObjectCache::useAXThreadTextApis()) {
        if (RefPtr tree = std::get<RefPtr<AXIsolatedTree>>(axTreeForID(backingObject.treeID()))) {
            AXTextMarker startMarker = tree->firstMarker();
            AXTextMarker textRunStartMarker = startMarker.toTextRunMarker();
            return (textRunStartMarker.isValid() ? textRunStartMarker : startMarker).platformData().bridgingAutorelease();
        }
    }
    return Accessibility::retrieveAutoreleasedValueFromMainThread<id>([protectedSelf = retainPtr(wrapper)] () -> RetainPtr<id> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        if (!backingObject)
            return nil;

        CheckedPtr cache = backingObject->axObjectCache();
        RefPtr document = backingObject->document();
        return (id)textMarkerForVisiblePosition(cache.get(), startOfDocument(document.get()));
    });
}

static id handleEndTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject)
{
    if (AXObjectCache::useAXThreadTextApis()) {
        if (RefPtr tree = std::get<RefPtr<AXIsolatedTree>>(axTreeForID(backingObject.treeID())))
            return tree->lastMarker().platformData().bridgingAutorelease();
    }
    return Accessibility::retrieveAutoreleasedValueFromMainThread<id>([protectedSelf = retainPtr(wrapper)] () -> RetainPtr<id> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        if (!backingObject)
            return nil;

        CheckedPtr cache = backingObject->axObjectCache();
        RefPtr document = backingObject->document();
        return (id)textMarkerForVisiblePosition(cache.get(), endOfDocument(document.get()));
    });
}

static id handleTableLevelAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.tableLevel());
}

static id handleHorizontalScrollBarAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr scrollBar = backingObject.scrollBar(AccessibilityOrientation::Horizontal);
    return scrollBar ? protect(scrollBar->wrapper()).autorelease() : nil;
}

static id handleVerticalScrollBarAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr scrollBar = backingObject.scrollBar(AccessibilityOrientation::Vertical);
    return scrollBar ? protect(scrollBar->wrapper()).autorelease() : nil;
}

static id handleSortDirectionAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    switch (backingObject.sortDirectionIncludingAncestors()) {
    case AccessibilitySortDirection::Ascending:
        return NSAccessibilityAscendingSortDirectionValue;
    case AccessibilitySortDirection::Descending:
        return NSAccessibilityDescendingSortDirectionValue;
    default:
        return NSAccessibilityUnknownSortDirectionValue;
    }
}

static id handleOwnsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.ownedObjects());
}

static id handleARIAPosInSetAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.posInSet());
}

static id handleARIASetSizeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.setSize());
}

static id handleGrabbedAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isGrabbed()];
}

static id handleDropEffectsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return createNSArray(backingObject.determineDropEffects()).autorelease();
}

static id handleValueAutofillAvailableAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.isValueAutofillAvailable());
}

static id handleValueAutofillTypeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    switch (backingObject.valueAutofillButtonType()) {
    case AutoFillButtonType::None:
        return @"none";
    case AutoFillButtonType::Credentials:
        return @"credentials";
    case AutoFillButtonType::Contacts:
        return @"contacts";
    case AutoFillButtonType::StrongPassword:
        return @"strong password";
    case AutoFillButtonType::CreditCard:
        return @"credit card";
    case AutoFillButtonType::Loading:
        return @"loading";
    }
    AX_ASSERT_NOT_REACHED();
    return nil;
}

static id handleARIALiveAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.liveRegionStatus().createNSString().autorelease();
}

static id handleARIARelevantAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.liveRegionRelevant().createNSString().autorelease();
}

static id handleARIAAtomicAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.liveRegionAtomic()];
}

#pragma mark Math handlers

static id handleMathRootIndexAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr rootIndex = backingObject.mathRootIndexObject();
    return rootIndex ? protect(rootIndex->wrapper()).autorelease() : nil;
}

static id handleMathRootRadicandAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto radicand = backingObject.mathRadicand();
    return radicand ? makeNSArray(*radicand) : nil;
}

static id handleMathFractionNumeratorAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr numerator = backingObject.mathNumeratorObject();
    return numerator ? protect(numerator->wrapper()).autorelease() : nil;
}

static id handleMathFractionDenominatorAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr denominator = backingObject.mathDenominatorObject();
    return denominator ? protect(denominator->wrapper()).autorelease() : nil;
}

static id handleMathBaseAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr base = backingObject.mathBaseObject();
    return base ? protect(base->wrapper()).autorelease() : nil;
}

static id handleMathSubscriptAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr subscript = backingObject.mathSubscriptObject();
    return subscript ? protect(subscript->wrapper()).autorelease() : nil;
}

static id handleMathSuperscriptAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr superscript = backingObject.mathSuperscriptObject();
    return superscript ? protect(superscript->wrapper()).autorelease() : nil;
}

static id handleMathUnderAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr under = backingObject.mathUnderObject();
    return under ? protect(under->wrapper()).autorelease() : nil;
}

static id handleMathOverAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr over = backingObject.mathOverObject();
    return over ? protect(over->wrapper()).autorelease() : nil;
}

static id handleMathFencedOpenAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.mathFencedOpenString().createNSString().autorelease();
}

static id handleMathFencedCloseAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.mathFencedCloseString().createNSString().autorelease();
}

static id handleMathEncloseNotationAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.mathEncloseNotation().createNSString().autorelease();
}

static id handleMathLineThicknessAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithInteger:backingObject.mathLineThickness()];
}

static id handleMathPostscriptsAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&)
{
    return [wrapper accessibilityMathPostscriptPairs];
}

static id handleMathPrescriptsAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&)
{
    return [wrapper accessibilityMathPrescriptPairs];
}

#pragma mark -

static id handleExpandedTextValueAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.expandedTextValue().createNSString().autorelease();
}

static id handleDOMIdentifierAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.identifierAttribute().createNSString().autorelease();
}

static id handleDOMClassListAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return createNSArray(backingObject.classList()).autorelease();
}

static id handleAssociatedPluginParentAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject)
{
    return [wrapper _associatedPluginParentWith:&backingObject];
}

static id handleKeyShortcutsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.keyShortcutsPlatformString().createNSString().autorelease();
}

static id handleIsInDescriptionListTermAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return [NSNumber numberWithBool:backingObject.isInDescriptionListTerm()];
}

static id handleDetailsElementsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.detailedByObjects());
}

static id handleBrailleLabelAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.brailleLabel().createNSString().autorelease();
}

static id handleBrailleRoleDescriptionAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return backingObject.brailleRoleDescription().createNSString().autorelease();
}

static id handleErrorMessageElementsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    if (backingObject.invalidStatusIncludingInferred() == "false"_s)
        return nil;
    return makeNSArray(backingObject.errorMessageObjects());
}

static id handleServesAsTitleForUIElementsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return makeNSArray(backingObject.labelForObjects());
}

static id handleFocusableAncestorAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr object = backingObject.focusableAncestor();
    return object ? protect(object->wrapper()).autorelease() : nil;
}

static id handleEditableAncestorAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr object = backingObject.editableAncestor();
    return object ? protect(object->wrapper()).autorelease() : nil;
}

static id handleHighestEditableAncestorAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    RefPtr object = backingObject.highestEditableAncestor();
    return object ? protect(object->wrapper()).autorelease() : nil;
}

static id handleTextInputMarkedRangeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto range = backingObject.textInputMarkedTextMarkerRange();
    auto nsRange = range.nsRange();
    return range && nsRange ? [NSValue valueWithRange:*nsRange] : nil;
}

static id handleTextInputMarkedTextMarkerRangeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    auto range = backingObject.textInputMarkedTextMarkerRange();
    return range ? range.platformData().bridgingAutorelease() : nil;
}

static id handleAutoInteractableAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject)
{
    return @(backingObject.isRemoteFrame());
}

static MemoryCompactLookupOnlyRobinHoodHashMap<String, AttributeHandlerEntry> createAttributeHandlerMap()
{
    // Precondition arrays for handlers that need multiple type checks (OR semantics).
    static constexpr AttributePrecondition webAreaPreconditions[] = { AttributePrecondition::IsWebArea };
    static constexpr AttributePrecondition textControlPreconditions[] = { AttributePrecondition::IsTextControl };
    static constexpr AttributePrecondition exposableTablePreconditions[] = { AttributePrecondition::IsExposableTable };
    static constexpr AttributePrecondition exposableTableOrTreePreconditions[] = { AttributePrecondition::IsExposableTable, AttributePrecondition::IsTree };
    static constexpr AttributePrecondition exposableTableOrTreeOrTableColumnPreconditions[] = { AttributePrecondition::IsExposableTable, AttributePrecondition::IsTree, AttributePrecondition::IsTableColumn };
    static constexpr AttributePrecondition exposableTableOrExposedTableCellPreconditions[] = { AttributePrecondition::IsExposableTable, AttributePrecondition::IsExposedTableCell };
    static constexpr AttributePrecondition exposedTableCellPreconditions[] = { AttributePrecondition::IsExposedTableCell };
    static constexpr AttributePrecondition treeItemOrARIATreeGridRowPreconditions[] = { AttributePrecondition::IsTreeItem, AttributePrecondition::IsARIATreeGridRow };
    static constexpr AttributePrecondition mathElementPreconditions[] = { AttributePrecondition::IsMathElement };
#if !HAVE(AX_TEXT_MARKER_RANGE_FOR_INTERSECTION_WITH_SELECTION_RANGE)
    static constexpr AttributePrecondition staticTextPreconditions[] = { AttributePrecondition::IsStaticText };
#endif

    struct AttributeMapping {
        RetainPtr<NSString> name;
        AttributeHandlerEntry entry;
    };

    static NeverDestroyed mappings = WTF::toArray<AttributeMapping>({
        // Simple handlers (no precondition)
        { NSAccessibilityRoleAttribute, { handleRoleAttribute, { } } },
        { NSAccessibilityParentAttribute, { handleParentAttribute, { } } },
        { NSAccessibilitySubroleAttribute, { handleSubroleAttribute, { } } },
        { NSAccessibilityWindowAttribute, { handleWindowAttribute, { } } },
        { NSAccessibilityTopLevelUIElementAttribute, { handleTopLevelUIElementAttribute, { } } },
        { NSAccessibilityPrimaryScreenHeightAttribute, { handlePrimaryScreenHeightAttribute, { } } },
        { NSAccessibilityRelativeFrameAttribute, { handleRelativeFrameAttribute, { } } },
        { NSAccessibilityTitleAttribute, { handleTitleAttribute, { } } },
        { NSAccessibilityDescriptionAttribute, { handleDescriptionAttribute, { } } },
        { NSAccessibilityInlineTextAttribute, { handleInlineTextAttribute, { } } },
        { NSAccessibilityValueAttribute, { handleValueAttribute, { } } },
        { NSAccessibilityChildrenAttribute, { handleChildrenAttribute, { } } },
        { NSAccessibilityChildrenInNavigationOrderAttribute, { handleChildrenAttribute, { } } },
        { NSAccessibilityDatetimeValueAttribute, { handleDatetimeValueAttribute, { } } },
        { NSAccessibilityARIACurrentAttribute, { handleARIACurrentAttribute, { } } },
        { NSAccessibilityEnabledAttribute, { handleEnabledAttribute, { } } },
        { NSAccessibilityTitleUIElementAttribute, { handleTitleUIElementAttribute, { } } },
        { NSAccessibilityValueDescriptionAttribute, { handleValueDescriptionAttribute, { } } },
        { NSAccessibilityFocusedAttribute, { handleFocusedAttribute, { } } },
        { NSAccessibilityRoleDescriptionAttribute, { handleRoleDescriptionAttribute, { } } },
        { NSAccessibilityLanguageAttribute, { handleLanguageAttribute, { } } },
        { NSAccessibilityURLAttribute, { handleURLAttribute, { } } },
        { NSAccessibilitySelectedTextMarkerRangeAttribute, { handleSelectedTextMarkerRangeAttribute, { } } },
        { NSAccessibilityDisclosureLevelAttribute, { handleDisclosureLevelAttribute, { } } },
        { NSAccessibilityPlaceholderValueAttribute, { handlePlaceholderValueAttribute, { } } },
        { NSAccessibilityRequiredAttribute, { handleRequiredAttribute, { } } },
        { NSAccessibilityPopupValueAttribute, { handlePopupValueAttribute, { } } },
        { NSAccessibilityInvalidAttribute, { handleInvalidAttribute, { } } },
        { NSAccessibilityHasPopupAttribute, { handleHasPopupAttribute, { } } },
        { NSAccessibilityLinkedUIElementsAttribute, { handleLinkedUIElementsAttribute, { } } },
        { NSAccessibilityElementBusyAttribute, { handleElementBusyAttribute, { } } },
#if HAVE(AX_TEXT_MARKER_RANGE_FOR_INTERSECTION_WITH_SELECTION_RANGE)
        { NSAccessibilityIntersectionWithSelectionRangeAttribute, { handleIntersectionWithSelectionRangeAttribute, { } } },
#else
        { NSAccessibilityIntersectionWithSelectionRangeAttribute, { handleIntersectionWithSelectionRangeAttribute, staticTextPreconditions } },
#endif
        { NSAccessibilityDRTSpeechAttributeAttribute, { handleDRTSpeechAttribute, { } } },
        { NSAccessibilityExpandedAttribute, { handleExpandedAttribute, { } } },
        { NSAccessibilitySelectedChildrenAttribute, { handleSelectedChildrenAttribute, { } } },
        { NSAccessibilitySelectedAttribute, { handleSelectedAttribute, { } } },
        { NSAccessibilitySizeAttribute, { handleSizeAttribute, { } } },
        { NSAccessibilityOrientationAttribute, { handleOrientationAttribute, { } } },
        { NSAccessibilityVisitedAttribute, { handleVisitedAttribute, { } } },
        { NSAccessibilityBlockQuoteLevelAttribute, { handleBlockQuoteLevelAttribute, { } } },
        { NSAccessibilityEmbeddedImageDescriptionAttribute, { handleEmbeddedImageDescriptionAttribute, { } } },
        { NSAccessibilityImageDataSizeAttribute, { handleImageDataSizeAttribute, { } } },
        { NSAccessibilityContentsAttribute, { handleContentsAttribute, { } } },
        { NSAccessibilityHelpAttribute, { handleHelpAttribute, { } } },
        { NSAccessibilityDisclosingAttribute, { handleDisclosingAttribute, { } } },
        { NSAccessibilityActiveElementAttribute, { handleActiveElementAttribute, { } } },
        { NSAccessibilityVisibleChildrenAttribute, { handleVisibleChildrenAttribute, { } } },
        // WebArea-specific handlers
        { NSAccessibilityLinkUIElementsAttribute, { handleLinkUIElementsAttribute, webAreaPreconditions } },
        { NSAccessibilityLoadedAttribute, { handleLoadedAttribute, webAreaPreconditions } },
        { NSAccessibilityLayoutCountAttribute, { handleLayoutCountAttribute, webAreaPreconditions } },
        { NSAccessibilityLoadingProgressAttribute, { handleLoadingProgressAttribute, webAreaPreconditions } },
        { NSAccessibilityPreventKeyboardDOMEventDispatchAttribute, { handlePreventKeyboardDOMEventDispatchAttribute, webAreaPreconditions } },
        { NSAccessibilityCaretBrowsingEnabledAttribute, { handleCaretBrowsingEnabledAttribute, webAreaPreconditions } },
        // TextControl-specific handlers
        { NSAccessibilityNumberOfCharactersAttribute, { handleNumberOfCharactersAttribute, textControlPreconditions } },
        { NSAccessibilitySelectedTextAttribute, { handleSelectedTextAttribute, textControlPreconditions } },
        { NSAccessibilitySelectedTextRangeAttribute, { handleSelectedTextRangeAttribute, textControlPreconditions } },
        { NSAccessibilityInsertionPointLineNumberAttribute, { handleInsertionPointLineNumberAttribute, textControlPreconditions } },
        { NSAccessibilityVisibleCharacterRangeAttribute, { handleVisibleCharacterRangeAttribute, { } } },
        { NSAccessibilityIncrementButtonAttribute, { handleIncrementButtonAttribute, { } } },
        { NSAccessibilityDecrementButtonAttribute, { handleDecrementButtonAttribute, { } } },
        { NSAccessibilityDateTimeComponentsAttribute, { handleDateTimeComponentsAttribute, { } } },
        { bridge_cast(kAXMenuItemMarkCharAttribute), { handleMenuItemMarkCharAttribute, { } } },
        { NSAccessibilityMinValueAttribute, { handleMinValueAttribute, { } } },
        { NSAccessibilityMaxValueAttribute, { handleMaxValueAttribute, { } } },
        { NSAccessibilityPositionAttribute, { handlePositionAttribute, { } } },
        { NSAccessibilityPathAttribute, { handlePathAttribute, { } } },
        { NSAccessibilityLineRectsAndTextAttribute, { handleLineRectsAndTextAttribute, { } } },
        { NSAccessibilityImageOverlayElementsAttribute, { handleImageOverlayElementsAttribute, { } } },
        { NSAccessibilityAccessKeyAttribute, { handleAccessKeyAttribute, { } } },
        { NSAccessibilityLinkRelationshipTypeAttribute, { handleLinkRelationshipTypeAttribute, { } } },
        { NSAccessibilityTabsAttribute, { handleTabsAttribute, { } } },
        // Table-specific handlers (some also handle Tree and/or TableColumn)
        { NSAccessibilityRowsAttribute, { handleRowsAttribute, exposableTableOrTreeOrTableColumnPreconditions } },
        { NSAccessibilityVisibleRowsAttribute, { handleVisibleRowsAttribute, exposableTableOrTreeOrTableColumnPreconditions } },
        { NSAccessibilityColumnsAttribute, { handleColumnsAttribute, exposableTableOrTreePreconditions } },
        { NSAccessibilityVisibleColumnsAttribute, { handleColumnsAttribute, exposableTablePreconditions } },
        { NSAccessibilitySelectedRowsAttribute, { handleTableSelectedRowsAttribute, exposableTableOrTreePreconditions } },
        { NSAccessibilitySelectedColumnsAttribute, { handleSelectedColumnsAttribute, exposableTablePreconditions } },
        { NSAccessibilitySelectedCellsAttribute, { handleSelectedCellsAttribute, exposableTablePreconditions } },
        { NSAccessibilityColumnHeaderUIElementsAttribute, { handleColumnHeaderUIElementsAttribute, exposableTableOrExposedTableCellPreconditions } },
        { NSAccessibilityRowHeaderUIElementsAttribute, { handleRowHeaderUIElementsAttribute, exposableTableOrExposedTableCellPreconditions } },
        { NSAccessibilityVisibleCellsAttribute, { handleVisibleCellsAttribute, exposableTablePreconditions } },
        { NSAccessibilityColumnCountAttribute, { handleColumnCountAttribute, exposableTablePreconditions } },
        { NSAccessibilityRowCountAttribute, { handleRowCountAttribute, exposableTablePreconditions } },
        { NSAccessibilityARIAColumnCountAttribute, { handleARIAColumnCountAttribute, exposableTablePreconditions } },
        { NSAccessibilityARIARowCountAttribute, { handleARIARowCountAttribute, exposableTablePreconditions } },
        { NSAccessibilityHeaderAttribute, { handleHeaderAttribute, { } } },
        { NSAccessibilityIndexAttribute, { handleIndexAttribute, { } } },
        // TableCell-specific handlers
        { NSAccessibilityRowIndexRangeAttribute, { handleRowIndexRangeAttribute, exposedTableCellPreconditions } },
        { NSAccessibilityColumnIndexRangeAttribute, { handleColumnIndexRangeAttribute, exposedTableCellPreconditions } },
        { NSAccessibilityARIAColumnIndexAttribute, { handleARIAColumnIndexAttribute, exposedTableCellPreconditions } },
        { NSAccessibilityARIARowIndexAttribute, { handleARIARowIndexAttribute, exposedTableCellPreconditions } },
        { NSAccessibilityColumnIndexDescriptionAttribute, { handleColumnIndexDescriptionAttribute, exposedTableCellPreconditions } },
        { NSAccessibilityRowIndexDescriptionAttribute, { handleRowIndexDescriptionAttribute, exposedTableCellPreconditions } },
        { NSAccessibilityDisclosedRowsAttribute, { handleDisclosedRowsAttribute, treeItemOrARIATreeGridRowPreconditions } },
        { NSAccessibilityDisclosedByRowAttribute, { handleDisclosedByRowAttribute, treeItemOrARIATreeGridRowPreconditions } },
        { NSAccessibilityStartTextMarkerAttribute, { handleStartTextMarkerAttribute, { } } },
        { NSAccessibilityEndTextMarkerAttribute, { handleEndTextMarkerAttribute, { } } },
        { NSAccessibilityTableLevelAttribute, { handleTableLevelAttribute, { } } },
        { NSAccessibilityHorizontalScrollBarAttribute, { handleHorizontalScrollBarAttribute, { } } },
        { NSAccessibilityVerticalScrollBarAttribute, { handleVerticalScrollBarAttribute, { } } },
        { NSAccessibilitySortDirectionAttribute, { handleSortDirectionAttribute, { } } },
        { NSAccessibilityOwnsAttribute, { handleOwnsAttribute, { } } },
        { NSAccessibilityARIAPosInSetAttribute, { handleARIAPosInSetAttribute, { } } },
        { NSAccessibilityARIASetSizeAttribute, { handleARIASetSizeAttribute, { } } },
        { NSAccessibilityGrabbedAttribute, { handleGrabbedAttribute, { } } },
        { NSAccessibilityDropEffectsAttribute, { handleDropEffectsAttribute, { } } },
        { NSAccessibilityValueAutofillAvailableAttribute, { handleValueAutofillAvailableAttribute, { } } },
        { NSAccessibilityValueAutofillTypeAttribute, { handleValueAutofillTypeAttribute, { } } },
        { NSAccessibilityARIALiveAttribute, { handleARIALiveAttribute, { } } },
        { NSAccessibilityARIARelevantAttribute, { handleARIARelevantAttribute, { } } },
        { NSAccessibilityARIAAtomicAttribute, { handleARIAAtomicAttribute, { } } },
        // Math handlers
        { NSAccessibilityMathRootIndexAttribute, { handleMathRootIndexAttribute, mathElementPreconditions } },
        { NSAccessibilityMathRootRadicandAttribute, { handleMathRootRadicandAttribute, mathElementPreconditions } },
        { NSAccessibilityMathFractionNumeratorAttribute, { handleMathFractionNumeratorAttribute, mathElementPreconditions } },
        { NSAccessibilityMathFractionDenominatorAttribute, { handleMathFractionDenominatorAttribute, mathElementPreconditions } },
        { NSAccessibilityMathBaseAttribute, { handleMathBaseAttribute, mathElementPreconditions } },
        { NSAccessibilityMathSubscriptAttribute, { handleMathSubscriptAttribute, mathElementPreconditions } },
        { NSAccessibilityMathSuperscriptAttribute, { handleMathSuperscriptAttribute, mathElementPreconditions } },
        { NSAccessibilityMathUnderAttribute, { handleMathUnderAttribute, mathElementPreconditions } },
        { NSAccessibilityMathOverAttribute, { handleMathOverAttribute, mathElementPreconditions } },
        { NSAccessibilityMathFencedOpenAttribute, { handleMathFencedOpenAttribute, mathElementPreconditions } },
        { NSAccessibilityMathFencedCloseAttribute, { handleMathFencedCloseAttribute, mathElementPreconditions } },
        { NSAccessibilityMathEncloseNotationAttribute, { handleMathEncloseNotationAttribute, mathElementPreconditions } },
        { NSAccessibilityMathLineThicknessAttribute, { handleMathLineThicknessAttribute, mathElementPreconditions } },
        { NSAccessibilityMathPostscriptsAttribute, { handleMathPostscriptsAttribute, mathElementPreconditions } },
        { NSAccessibilityMathPrescriptsAttribute, { handleMathPrescriptsAttribute, mathElementPreconditions } },
        { NSAccessibilityExpandedTextValueAttribute, { handleExpandedTextValueAttribute, { } } },
        { NSAccessibilityDOMIdentifierAttribute, { handleDOMIdentifierAttribute, { } } },
        { NSAccessibilityDOMClassListAttribute, { handleDOMClassListAttribute, { } } },
        { NSAccessibilityAssociatedPluginParentAttribute, { handleAssociatedPluginParentAttribute, { } } },
        { NSAccessibilityKeyShortcutsAttribute, { handleKeyShortcutsAttribute, { } } },
        { NSAccessibilityIsInDescriptionListTermAttribute, { handleIsInDescriptionListTermAttribute, { } } },
        { NSAccessibilityDetailsElementsAttribute, { handleDetailsElementsAttribute, { } } },
        { NSAccessibilityErrorMessageElementsAttribute, { handleErrorMessageElementsAttribute, { } } },
        { NSAccessibilityServesAsTitleForUIElementsAttribute, { handleServesAsTitleForUIElementsAttribute, { } } },
        { NSAccessibilityFocusableAncestorAttribute, { handleFocusableAncestorAttribute, { } } },
        { NSAccessibilityEditableAncestorAttribute, { handleEditableAncestorAttribute, { } } },
        { NSAccessibilityHighestEditableAncestorAttribute, { handleHighestEditableAncestorAttribute, { } } },
        { NSAccessibilityTextInputMarkedRangeAttribute, { handleTextInputMarkedRangeAttribute, { } } },
        { NSAccessibilityTextInputMarkedTextMarkerRangeAttribute, { handleTextInputMarkedTextMarkerRangeAttribute, { } } },
        { NSAccessibilityBrailleLabelAttribute, { handleBrailleLabelAttribute, { } } },
        { NSAccessibilityBrailleRoleDescriptionAttribute, { handleBrailleRoleDescriptionAttribute, { } } },
        { NSAccessibilityAutoInteractableAttribute, { handleAutoInteractableAttribute, { } } },
    });

    MemoryCompactLookupOnlyRobinHoodHashMap<String, AttributeHandlerEntry> map;
    for (auto& mapping : mappings.get())
        map.add(String(mapping.name), mapping.entry);
    return map;
}

static bool matchesPrecondition(AXCoreObject& backingObject, AttributePrecondition precondition)
{
    switch (precondition) {
    case AttributePrecondition::IsWebArea:
        return backingObject.isWebArea();
    case AttributePrecondition::IsTextControl:
        return backingObject.isTextControl();
    case AttributePrecondition::IsExposableTable:
        return backingObject.isExposableTable();
    case AttributePrecondition::IsTableColumn:
        return backingObject.isTableColumn();
    case AttributePrecondition::IsExposedTableCell:
        return backingObject.isExposedTableCell();
    case AttributePrecondition::IsTree:
        return backingObject.isTree();
    case AttributePrecondition::IsMathElement:
        return backingObject.isMathElement();
#if !HAVE(AX_TEXT_MARKER_RANGE_FOR_INTERSECTION_WITH_SELECTION_RANGE)
    case AttributePrecondition::IsStaticText:
        return backingObject.isStaticText();
#endif
    case AttributePrecondition::IsTreeItem:
        return backingObject.isTreeItem();
    case AttributePrecondition::IsARIATreeGridRow:
        return backingObject.isARIATreeGridRow();
    case AttributePrecondition::IsTableRow:
        return backingObject.isTableRow();
    }
    AX_ASSERT_NOT_REACHED();
    return true;
}

// Returns true if preconditions is empty (no precondition = always match),
// or if any precondition in the span matches.
static bool matchesAnyPrecondition(AXCoreObject& backingObject, std::span<const AttributePrecondition> preconditions)
{
    if (preconditions.empty())
        return true;
    for (auto precondition : preconditions) {
        if (matchesPrecondition(backingObject, precondition))
            return true;
    }
    return false;
}

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (id)accessibilityAttributeValue:(NSString *)attributeName
{
    AXTRACE(makeString("WebAccessibilityObjectWrapper accessibilityAttributeValue:"_s, String(attributeName)));

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    if (AXObjectCache::accessibilityMode() != AccessibilityMode::AXThread) {
        // A non-ITM client may have enabled accessibility, but a subsequent request
        // could come from an ITM-capable client (e.g., VoiceOver). Check and transition.
        ensureOnMainThread([] {
            std::ignore = AXObjectCache::transitionToAXThreadModeIfNeeded();
        });
    }
#endif

    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject) {
        AXLOG(makeString("No backingObject for wrapper "_s, hex(reinterpret_cast<uintptr_t>(self))));
        return nil;
    }

    static NeverDestroyed handlerMap = createAttributeHandlerMap();

    auto iterator = handlerMap.get().find(String(attributeName));
    if (iterator != handlerMap.get().end()) {
        const auto& entry = iterator->value;
        if (matchesAnyPrecondition(*backingObject, entry.matchingPreconditions))
            return entry.handler(self, *backingObject);
    }

    if (AXObjectCache::clientIsInTestMode())
        return attributeValueForTesting(backingObject, attributeName);

    return nil;
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

static String debugDescriptionFrom(AXCoreObject* object)
{
    String objectDescription = "null backingObject"_s;
    if (object)
        objectDescription = object->debugDescription();
    return makeString("PID: "_s, getpid(), ", "_s, objectDescription).createNSString().autorelease();
}

id attributeValueForTesting(const RefPtr<AXCoreObject>& backingObject, NSString *attributeName)
{
    ASSERT_WITH_MESSAGE(AXObjectCache::clientIsInTestMode(), "Should be used for testing only, not for AT clients.");

    if ([attributeName isEqualToString:NSAccessibilityARIARoleAttribute])
        return backingObject->computedRoleString().createNSString().autorelease();

    if ([attributeName isEqualToString:NSAccessibilityStringValueAttribute])
        return backingObject->stringValue().createNSString().autorelease();

    if ([attributeName isEqualToString:NSAccessibilityDateTimeComponentsTypeAttribute])
        return [NSNumber numberWithUnsignedShort:(uint8_t)backingObject->dateTimeComponentsType()];

    if ([attributeName isEqualToString:NSAccessibilityControllersAttribute])
        return makeNSArray(backingObject->controllers());

    if ([attributeName isEqualToString:NSAccessibilityActionTargetsAttribute])
        return makeNSArray(backingObject->associatedActionElements());

    if ([attributeName isEqualToString:NSAccessibilityControllerForAttribute])
        return makeNSArray(backingObject->controlledObjects());

    if ([attributeName isEqualToString:NSAccessibilityDescribedByAttribute])
        return makeNSArray(backingObject->describedByObjects());

    if ([attributeName isEqualToString:NSAccessibilityDescriptionForAttribute])
        return makeNSArray(backingObject->descriptionForObjects());

    if ([attributeName isEqualToString:NSAccessibilityDetailsForAttribute])
        return makeNSArray(backingObject->detailsForObjects());

    if ([attributeName isEqualToString:NSAccessibilityErrorMessageForAttribute])
        return makeNSArray(backingObject->errorMessageForObjects());

    if ([attributeName isEqualToString:NSAccessibilityFlowFromAttribute])
        return makeNSArray(backingObject->flowFromObjects());

    if ([attributeName isEqualToString:NSAccessibilityFlowToAttribute])
        return makeNSArray(backingObject->flowToObjects());

    if ([attributeName isEqualToString:NSAccessibilityLabelledByAttribute])
        return makeNSArray(backingObject->labeledByObjects());

    if ([attributeName isEqualToString:NSAccessibilityOwnersAttribute])
        return makeNSArray(backingObject->owners());

    if ([attributeName isEqualToString:NSAccessibilityARIAPressedIsPresentAttribute])
        return [NSNumber numberWithBool:backingObject->pressedIsPresent()];

    if ([attributeName isEqualToString:NSAccessibilityAutocompleteValueAttribute])
        return backingObject->autoCompleteValue().createNSString().autorelease();

    if ([attributeName isEqualToString:NSAccessibilityClickPointAttribute])
        return [NSValue valueWithPoint:backingObject->clickPoint()];

    if ([attributeName isEqualToString:NSAccessibilityIsIndeterminateAttribute])
        return [NSNumber numberWithBool:backingObject->isIndeterminate()];

    if ([attributeName isEqualToString:NSAccessibilityIsMultiSelectableAttribute])
        return [NSNumber numberWithBool:backingObject->isMultiSelectable()];

    if ([attributeName isEqualToString:NSAccessibilityIsOnScreenAttribute])
        return [NSNumber numberWithBool:backingObject->isOnScreen()];

    if ([attributeName isEqualToString:NSAccessibilityIsInTableAttribute]) {
        RefPtr table = Accessibility::findAncestor(*backingObject, false, [&] (const auto& ancestor) {
            return ancestor.isTable();
        });
        return [NSNumber numberWithBool:!!table.get()];
    }

    if ([attributeName isEqualToString:NSAccessibilityIsRemoteFrameAttribute])
        return [NSNumber numberWithBool:backingObject->isRemoteFrame()];

    if ([attributeName isEqualToString:NSAccessibilityInfoStringForTestingAttribute])
        return backingObject->infoStringForTesting().createNSString().autorelease();

    if ([attributeName isEqualToString:NSAccessibilityPageRelativePositionAttribute])
        return [NSValue valueWithPoint:(CGPoint)backingObject->relativeFrame().location()];

    if ([attributeName isEqualToString:@"_AXDebugDescription"])
        return debugDescriptionFrom(backingObject.get()).createNSString().autorelease();

    if ([attributeName isEqualToString:@"_AXFrameGeometryInitialized"]) {
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
        return [NSNumber numberWithBool:backingObject->isFrameGeometryInitialized()];
#else
        return @YES;
#endif
    }

    if ([attributeName isEqualToString:@"_AXRawRoleForTesting"])
        return roleToString(backingObject->role()).createNSString().autorelease();

    if ([attributeName isEqualToString:@"_AXIsIgnoredForTesting"])
        return @(backingObject->isIgnored());

    return nil;
}

- (id)parameterizedAttributeValueForTesting:(NSString *)attribute parameter:(id)parameter backingObject:(const RefPtr<AXCoreObject>&)backingObject
{
    // This should've been null-checked already.
    RELEASE_ASSERT(parameter);

    AXTextMarkerRef markerRef = nil;
    AXTextMarkerRangeRef markerRangeRef = nil;
    NSRange nsRange = { 0, 0 };

    if (AXObjectIsTextMarker(parameter))
        markerRef = (AXTextMarkerRef)parameter;
    else if (AXObjectIsTextMarkerRange(parameter))
        markerRangeRef = (AXTextMarkerRangeRef)parameter;
    else if ([parameter isKindOfClass:[NSValue class]] && nsValueHasObjCType<NSRange>((NSValue *)parameter))
        nsRange = [(NSValue*)parameter rangeValue];
    else
        return nil;

    if ([attribute isEqualToString:NSAccessibilityTextMarkerIsNullParameterizedAttribute])
        return [NSNumber numberWithBool:AXTextMarker(markerRef).isNull()];

    if ([attribute isEqualToString:NSAccessibilityTextMarkerRangeIsValidParameterizedAttribute]) {
        AXTextMarkerRange markerRange { markerRangeRef };
        return [NSNumber numberWithBool:markerRange.start().isValid() && markerRange.end().isValid()];
    }

    if ([attribute isEqualToString:_AXStartTextMarkerForTextMarkerRangeAttribute]) {
        AXTextMarkerRange markerRange { markerRangeRef };
        return markerRange.start().platformData().bridgingAutorelease();
    }

    if ([attribute isEqualToString:_AXEndTextMarkerForTextMarkerRangeAttribute]) {
        AXTextMarkerRange markerRange { markerRangeRef };
        return markerRange.end().platformData().bridgingAutorelease();
    }

    if ([attribute isEqualToString:_AXTextMarkerRangeForNSRangeAttribute])
        return backingObject->textMarkerRangeForNSRange(nsRange).platformData().bridgingAutorelease();

    if ([attribute isEqualToString:_AXPageBoundsForTextMarkerRangeAttribute]) {
        NSRect rect = CGRectZero;
        if (backingObject)
            rect = [self computeTextBoundsForRange:nsRange backingObject:*backingObject];

        return [NSValue valueWithRect:rect];
    }

    if ([attribute isEqualToString:NSAccessibilityTextMarkerDescriptionAttribute])
        return AXTextMarker { markerRef }.description().createNSString().autorelease();

    if ([attribute isEqualToString:NSAccessibilityTextMarkerDebugDescriptionAttribute])
        return AXTextMarker { markerRef }.debugDescription().createNSString().autorelease();

    if ([attribute isEqualToString:NSAccessibilityTextMarkerRangeDescriptionAttribute])
        return AXTextMarkerRange { markerRangeRef }.description().createNSString().autorelease();

    if ([attribute isEqualToString:NSAccessibilityTextMarkerRangeDebugDescriptionAttribute])
        return AXTextMarkerRange { markerRangeRef }.debugDescription().createNSString().autorelease();

#if ENABLE(TREE_DEBUGGING)
    if ([attribute isEqualToString:AXTextMarkerNodeDebugDescriptionAttribute]) {
        [self showNodeForTextMarker:markerRef];
        return nil;
    }

    if ([attribute isEqualToString:AXTextMarkerNodeTreeDebugDescriptionAttribute]) {
        [self showNodeTreeForTextMarker:markerRef];
        return nil;
    }
#endif // ENABLE(TREE_DEBUGGING)

    return nil;
}

- (NSString *)accessibilityPlatformMathSubscriptKey
{
    return NSAccessibilityMathSubscriptAttribute;
}

- (NSString *)accessibilityPlatformMathSuperscriptKey
{
    return NSAccessibilityMathSuperscriptAttribute;
}

- (id)accessibilityFocusedUIElement
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return nil;

    RefPtr focusedObject = backingObject->focusedUIElementInAnyLocalFrame();
    return focusedObject ? focusedObject->platformElement().autorelease() : nil;
}

- (id)accessibilityHitTest:(NSPoint)point
{
    return [self _accessibilityHitTest:point returnPlatformElements:YES];
}

- (id)_accessibilityHitTestForScreenPoint:(NSPoint)point
{
    return [self _accessibilityHitTest:point returnPlatformElements:YES pointIsInScreenSpace:YES];
}

- (id)_accessibilityHitTest:(NSPoint)point returnPlatformElements:(BOOL)returnPlatformElements
{
    return [self _accessibilityHitTest:point returnPlatformElements:returnPlatformElements pointIsInScreenSpace:NO];
}

- (id)_accessibilityHitTest:(NSPoint)point returnPlatformElements:(BOOL)returnPlatformElements pointIsInScreenSpace:(BOOL)pointIsInScreenSpace
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return nil;

    if (RefPtr axObject = dynamicDowncast<AccessibilityObject>(backingObject))
        axObject->updateChildrenIfNecessary();

    RefPtr<AXCoreObject> axObject;
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    if (RefPtr isolatedObject = pointIsInScreenSpace ? dynamicDowncast<AXIsolatedObject>(backingObject) : nullptr)
        axObject = isolatedObject->accessibilityHitTestForScreenPoint(IntPoint(point));
    else
#endif
        axObject = backingObject->accessibilityHitTest(IntPoint(point));

    RetainPtr<id> hit = nil;
    if (axObject) {
        if (axObject->isAttachment()) {
            RetainPtr wrapper = axObject->wrapper();
            if (RetainPtr<id> attachmentView = [wrapper.get() attachmentView])
                return attachmentView.autorelease();
        } else if (axObject->isRemoteFrame()) {
            if (returnPlatformElements)
                return axObject->remoteFramePlatformElement().autorelease();
        } else if (axObject->isWidget()) {
            // Only call out to the main-thread if this object has a backing widget to query.
            auto widgetHitResult = Accessibility::retrieveValueFromMainThreadWithTimeout([axObject, point] () -> RetainPtr<id> {
                RefPtr widget = axObject->widget();
                if (is<PluginViewBase>(widget))
                    return widget->accessibilityHitTest(IntPoint(point));
                return nil;
            }, Accessibility::HitTestTimeout);

            if (widgetHitResult.value)
                hit = *widgetHitResult.value;
        }

        if (!hit && axObject->isStaticText()) {
            if (id paragraphElement = [protect(axObject->wrapper()) preformattedParagraphElementAtPoint:point pointIsInScreenSpace:pointIsInScreenSpace])
                return paragraphElement;
        }

        if (!hit)
            hit = axObject->wrapper();
    } else
        hit = self;

    return NSAccessibilityUnignoredAncestor(hit.get());
}

- (void)_accessibilityHitTestResolvingRemoteFrame:(NSPoint)point callback:(void(^)(NSString *))callback
{
    if (!AXObjectCache::clientIsInTestMode()) {
        callback(@"");
        return;
    }

    RetainPtr<id> hitTestResult = [self accessibilityHitTest:point];
    if (!hitTestResult) {
        callback(@"");
        return;
    }

    if ([hitTestResult isKindOfClass:[NSAccessibilityRemoteUIElement class]]) {
        RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
        if (!backingObject)
            return callback(@"no backing object");

        RefPtr axObject = backingObject->accessibilityHitTest(IntPoint(point));
        if (axObject && axObject->isRemoteFrame()) {
            RefPtr page = backingObject ? backingObject->page() : nullptr;
            RefPtr axRemoteFrame = dynamicDowncast<AXRemoteFrame>(axObject);
            if (page && axRemoteFrame) {
                auto clientCallback = [callback = makeBlockPtr(callback)](String&& result) {
                    callback(nsStringNilIfEmpty(result).get());
                };

                page->chrome().client().resolveAccessibilityHitTestForTesting(*axRemoteFrame->remoteFrameID(), IntPoint(point), WTF::move(clientCallback));
            }
        }
    } else {
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        callback(dynamic_objc_cast<NSString>([hitTestResult accessibilityAttributeValue:NSAccessibilityInfoStringForTestingAttribute]));
        ALLOW_DEPRECATED_DECLARATIONS_END
    }
}

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (BOOL)accessibilityIsAttributeSettable:(NSString*)attributeName
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return NO;

    if ([attributeName isEqualToString:NSAccessibilitySelectedTextMarkerRangeAttribute])
        return YES;

    if ([attributeName isEqualToString: NSAccessibilityFocusedAttribute])
        return backingObject->canSetFocusAttribute();

    if ([attributeName isEqualToString: NSAccessibilityValueAttribute])
        return backingObject->canSetValueAttribute();

    if ([attributeName isEqualToString: NSAccessibilitySelectedAttribute])
        return backingObject->canSetSelectedAttribute();

    if ([attributeName isEqualToString: NSAccessibilitySelectedChildrenAttribute])
        return backingObject->canSetSelectedChildren();

    if ([attributeName isEqualToString:NSAccessibilityDisclosingAttribute]
        || [attributeName isEqualToString:NSAccessibilityExpandedAttribute])
        return backingObject->canSetExpandedAttribute();

    if ([attributeName isEqualToString:NSAccessibilitySelectedRowsAttribute])
        return YES;

    if ([attributeName isEqualToString:NSAccessibilitySelectedTextAttribute]
        || [attributeName isEqualToString:NSAccessibilitySelectedTextRangeAttribute])
        return backingObject->canSetTextRangeAttributes();

    if ([attributeName isEqualToString:NSAccessibilityGrabbedAttribute])
        return YES;

    if (backingObject->isWebArea()
        && ([attributeName isEqualToString:NSAccessibilityPreventKeyboardDOMEventDispatchAttribute]
            || [attributeName isEqualToString:NSAccessibilityCaretBrowsingEnabledAttribute]))
        return YES;

    return NO;
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (BOOL)accessibilityIsIgnored
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return YES;

    if (backingObject->isAttachment())
        return [[self attachmentView] accessibilityIsIgnored];
    return backingObject->isIgnored();
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (NSArray *)accessibilityParameterizedAttributeNames
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return nil;

#if !ENABLE_ACCESSIBILITY_LOCAL_FRAME
    if (backingObject->isAttachment())
        return nil;
#endif // !ENABLE_ACCESSIBILITY_LOCAL_FRAME

    static NeverDestroyed<RetainPtr<NSArray>> paramAttrs = @[
        NSAccessibilityUIElementForTextMarkerAttribute,
        NSAccessibilityTextMarkerRangeForUIElementAttribute,
        NSAccessibilityLineForTextMarkerAttribute,
        NSAccessibilityTextMarkerRangeForLineAttribute,
        NSAccessibilityStringForTextMarkerRangeAttribute,
        NSAccessibilityTextMarkerForPositionAttribute,
        NSAccessibilityBoundsForTextMarkerRangeAttribute,
        NSAccessibilityAttributedStringForTextMarkerRangeAttribute,
        NSAccessibilityAttributedStringForTextMarkerRangeWithOptionsAttribute,
        NSAccessibilityTextMarkerRangeForTextMarkersAttribute,
        NSAccessibilityTextMarkerRangeForUnorderedTextMarkersAttribute,
        NSAccessibilityNextTextMarkerForTextMarkerAttribute,
        NSAccessibilityPreviousTextMarkerForTextMarkerAttribute,
        NSAccessibilityLeftWordTextMarkerRangeForTextMarkerAttribute,
        NSAccessibilityRightWordTextMarkerRangeForTextMarkerAttribute,
        NSAccessibilityLeftLineTextMarkerRangeForTextMarkerAttribute,
        NSAccessibilityRightLineTextMarkerRangeForTextMarkerAttribute,
        NSAccessibilitySentenceTextMarkerRangeForTextMarkerAttribute,
        NSAccessibilityParagraphTextMarkerRangeForTextMarkerAttribute,
        NSAccessibilityNextWordEndTextMarkerForTextMarkerAttribute,
        NSAccessibilityPreviousWordStartTextMarkerForTextMarkerAttribute,
        NSAccessibilityNextLineEndTextMarkerForTextMarkerAttribute,
        NSAccessibilityPreviousLineStartTextMarkerForTextMarkerAttribute,
        NSAccessibilityNextSentenceEndTextMarkerForTextMarkerAttribute,
        NSAccessibilityPreviousSentenceStartTextMarkerForTextMarkerAttribute,
        NSAccessibilityNextParagraphEndTextMarkerForTextMarkerAttribute,
        NSAccessibilityPreviousParagraphStartTextMarkerForTextMarkerAttribute,
        NSAccessibilityStyleTextMarkerRangeForTextMarkerAttribute,
        NSAccessibilityLengthForTextMarkerRangeAttribute,
        NSAccessibilityBoundsForRangeParameterizedAttribute,
        NSAccessibilityStringForRangeParameterizedAttribute,
        NSAccessibilityUIElementsForSearchPredicateParameterizedAttribute,
        NSAccessibilityEndTextMarkerForBoundsAttribute,
        NSAccessibilityStartTextMarkerForBoundsAttribute,
        NSAccessibilityLineTextMarkerRangeForTextMarkerAttribute,
        NSAccessibilitySelectTextWithCriteriaParameterizedAttribute,
        NSAccessibilitySearchTextWithCriteriaParameterizedAttribute,
        NSAccessibilityTextOperationParameterizedAttribute,
        NSAccessibilityTextMarkerForIndexAttribute,
        NSAccessibilityTextMarkerIsValidAttribute,
        NSAccessibilityIndexForTextMarkerAttribute,
        NSAccessibilityRelativeIndexForTextMarkerAttribute,
        NSAccessibilityTextMarkerForRelativeIndexAttribute
    ];

    static NeverDestroyed textParamAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:paramAttrs.get().get()]);
        [tempArray addObject:(NSString*)kAXLineForIndexParameterizedAttribute];
        [tempArray addObject:(NSString*)kAXRangeForLineParameterizedAttribute];
        [tempArray addObject:(NSString*)kAXStringForRangeParameterizedAttribute];
        [tempArray addObject:(NSString*)kAXRangeForPositionParameterizedAttribute];
        [tempArray addObject:(NSString*)kAXRangeForIndexParameterizedAttribute];
        [tempArray addObject:(NSString*)kAXBoundsForRangeParameterizedAttribute];
        [tempArray addObject:(NSString*)kAXRTFForRangeParameterizedAttribute];
        [tempArray addObject:(NSString*)kAXAttributedStringForRangeParameterizedAttribute];
        [tempArray addObject:(NSString*)kAXStyleRangeForIndexParameterizedAttribute];
        [tempArray addObject:NSAccessibilityIntersectTextMarkerRangesAttribute];
        return tempArray;
    }();
    static NeverDestroyed staticTextParamAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:paramAttrs.get().get()]);
        [tempArray addObject:NSAccessibilityIntersectTextMarkerRangesAttribute];
        return tempArray;
    }();
    static NeverDestroyed tableParamAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] initWithArray:paramAttrs.get().get()]);
        [tempArray addObject:NSAccessibilityCellForColumnAndRowParameterizedAttribute];
        return tempArray;
    }();
    static NeverDestroyed secureFieldParamAttrs = [] {
        auto tempArray = adoptNS([[NSMutableArray alloc] init]);
        [tempArray addObject:NSAccessibilityUIElementsForSearchPredicateParameterizedAttribute];
        return tempArray;
    }();
    static NeverDestroyed imageParamAttrs = [] {
        RetainPtr tempArray = adoptNS([[NSMutableArray alloc] initWithArray:paramAttrs.get().get()]);
        [tempArray addObject:NSAccessibilityImageDataParameterizedAttribute];
        return tempArray;
    }();

    if (backingObject->isSecureField())
        return secureFieldParamAttrs.get().get();

    if (backingObject->isTextControl())
        return textParamAttrs.get().get();

    if (backingObject->isExposableTable())
        return tableParamAttrs.get().get();

    if (backingObject->isStaticText())
        return staticTextParamAttrs.get().get();

    if (backingObject->isImage())
        return imageParamAttrs.get().get();

#if !ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    // The object that serves up the remote frame also is the one that does the frame conversion.
    if (backingObject->hasRemoteFrameChild())
        return [paramAttrs.get().get() arrayByAddingObject:NSAccessibilityConvertRelativeFrameParameterizedAttribute];
#endif

    return paramAttrs.get().get();
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

ALLOW_DEPRECATED_DECLARATIONS_BEGIN

- (NSString *)accessibilityIdentifier
{
    if (AXObjectCache::accessibilityDOMIdentifiersEnabled()) {
        if (RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore)
            return backingObject->identifierAttribute().createNSString().autorelease();
    }

    return nil;
}

- (void)accessibilityPerformPressAction
{
    // In case anything we do by performing the press action causes an alert or other modal
    // behaviors, we need to return now, so that VoiceOver doesn't hang indefinitely.
    RunLoop::mainSingleton().dispatch([protectedSelf = retainPtr(self)] {
        [protectedSelf _accessibilityPerformPressAction];
    });
}

- (void)_accessibilityPerformPressAction
{
    AX_ASSERT(isMainThread());
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return;

    if (backingObject->isAttachment())
        [[self attachmentView] accessibilityPerformAction:NSAccessibilityPressAction];
    else
        backingObject->press();
}

- (void)accessibilityPerformIncrementAction
{
    RunLoop::mainSingleton().dispatch([protectedSelf = retainPtr(self)] {
        [protectedSelf _accessibilityPerformIncrementAction];
    });
}

- (void)_accessibilityPerformIncrementAction
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return;

    if (backingObject->isAttachment())
        [[self attachmentView] accessibilityPerformAction:NSAccessibilityIncrementAction];
    else
        backingObject->increment();
}

- (void)accessibilityPerformDecrementAction
{
    RunLoop::mainSingleton().dispatch([protectedSelf = retainPtr(self)] {
        [protectedSelf _accessibilityPerformDecrementAction];
    });
}

- (void)_accessibilityPerformDecrementAction
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return;

    if (backingObject->isAttachment())
        [[self attachmentView] accessibilityPerformAction:NSAccessibilityDecrementAction];
    else
        backingObject->decrement();
}

ALLOW_DEPRECATED_DECLARATIONS_END

- (void)accessibilityPerformShowMenuAction
{
    AXTRACE("WebAccessibilityObjectWrapper accessibilityPerformShowMenuAction"_s);

    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject) {
        AXLOG(makeString("No backingObject for wrapper "_s, hex(reinterpret_cast<uintptr_t>(self))));
        return;
    }

    if (backingObject->role() == AccessibilityRole::ComboBox) {
        backingObject->setIsExpanded(true);
        return;
    }

    Accessibility::performFunctionOnMainThread([protectedSelf = retainPtr(self)] {
        // This needs to be performed in an iteration of the run loop that did not start from an AX call.
        // If it's the same run loop iteration, the menu open notification won't be sent.
        [protectedSelf performSelector:@selector(_accessibilityPerformShowMenuAction) withObject:nil afterDelay:0.0];
    });
}

- (void)_accessibilityPerformShowMenuAction
{
    AX_ASSERT(isMainThread());

    if (RefPtr backingObject = dynamicDowncast<AccessibilityObject>(self.updateObjectBackingStore))
        backingObject->performShowMenuAction();
}

- (void)accessibilityScrollToVisible
{
    if (RefPtr<AXCoreObject> backingObject = self.axBackingObject)
        backingObject->scrollToMakeVisible();
}

- (void)_accessibilityScrollToMakeVisibleWithSubFocus:(NSRect)rect
{
    if (RefPtr<AXCoreObject> backingObject = self.axBackingObject)
        backingObject->scrollToMakeVisibleWithSubFocus(IntRect(rect));
}

- (void)_accessibilityScrollToGlobalPoint:(NSPoint)point
{
    if (RefPtr<AXCoreObject> backingObject = self.axBackingObject)
        backingObject->scrollToGlobalPoint(IntPoint(point));
}

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (void)accessibilityPerformAction:(NSString*)action
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return;

    if ([action isEqualToString:NSAccessibilityPressAction])
        [self accessibilityPerformPressAction];
    else if ([action isEqualToString:NSAccessibilitySyncPressAction])
        backingObject->syncPress();
    else if ([action isEqualToString:NSAccessibilitySyncIncrementAction])
        backingObject->syncIncrement();
    else if ([action isEqualToString:NSAccessibilitySyncDecrementAction])
        backingObject->syncDecrement();
    else if ([action isEqualToString:NSAccessibilityShowMenuAction])
        [self accessibilityPerformShowMenuAction];
    else if ([action isEqualToString:NSAccessibilityIncrementAction])
        [self accessibilityPerformIncrementAction];
    else if ([action isEqualToString:NSAccessibilityDecrementAction])
        [self accessibilityPerformDecrementAction];
    else if ([action isEqualToString:NSAccessibilityScrollToVisibleAction])
        [self accessibilityScrollToVisible];
    else if ([action isEqualToString:NSAccessibilityDismissAction])
        backingObject->performDismissActionIgnoringResult();
    else if (AXObjectCache::clientIsInTestMode() && [action isEqualToString:@"AXLogTrees"])
        [self _accessibilityPrintTrees];
    else if ([action isEqualToString:NSAccessibilityShowWritingToolsAction]) {
        Accessibility::performFunctionOnMainThread([protectedSelf = retainPtr(self)] {
            RefPtr<AXCoreObject> backingObject = protectedSelf.get().updateObjectBackingStore;
            if (RefPtr page = backingObject ? backingObject->page() : nullptr)
                page->chrome().client().showWritingToolsAffordance();
        });
    }
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

// Internal method to print the accessibility trees to standard error.
- (void)_accessibilityPrintTrees
{
    Accessibility::performFunctionOnMainThread([protectedSelf = retainPtr(self)] {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        if (!backingObject)
            return;

        CheckedPtr cache = backingObject->axObjectCache();
        if (!cache)
            return;

        AXTreeData data = cache->treeData({ { AXStreamOptions::IdentifierAttribute, AXStreamOptions::OuterHTML, AXStreamOptions::RendererOrNode } }); // Can specify AXStreamOptions here if needed (e.g., TextRuns)

        data.dumpToStderr();
    });
}

- (BOOL)accessibilityReplaceRange:(NSRange)range withText:(NSString *)string
{
    // AppKit passes {NSNotFound, 0} for an AXReplacementRange it can't read as a range.
    if (range.location >= static_cast<NSUInteger>(NSNotFound))
        return NO;

    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    return backingObject ? backingObject->replaceTextInRange(String(string), range) : NO;
}

- (BOOL)accessibilityInsertText:(NSString *)text
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    return backingObject ? backingObject->insertText(String(text)) : NO;
}

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (void)accessibilitySetValue:(id)value forAttribute:(NSString*)attributeName
{
#if PLATFORM(MAC)

    RetainPtr retainedValue = value;
    if (AXObjectCache::useAXThreadTextApis()) {
        if (AXObjectIsTextMarkerRange(value))
            retainedValue = AXTextMarkerRange { (AXTextMarkerRangeRef)value }.convertToDomOffsetRange().platformData().bridgingAutorelease();
    }

    // In case anything we do by changing values causes an alert or other modal
    // behaviors, we need to return now, so that VoiceOver doesn't hang indefinitely.
    callOnMainThread([retainedValue = WTF::move(retainedValue), attributeName = retainPtr(attributeName), protectedSelf = retainPtr(self)] {
        [protectedSelf _accessibilitySetValue:retainedValue.get() forAttribute:attributeName.get()];
    });
#else
    // dispatch_async on earlier versions can cause focus not to track.
    [self _accessibilitySetValue:value forAttribute:attributeName];
#endif // PLATFORM(MAC)
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

- (void)_accessibilitySetValue:(id)value forAttribute:(NSString *)attributeName
{
    AXTRACE(makeString("WebAccessibilityObjectWrapper _accessibilitySetValue: forAttribute:"_s, String(attributeName)));

    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject) {
        AXLOG(makeString("No backingObject for wrapper "_s, hex(reinterpret_cast<uintptr_t>(self))));
        return;
    }

    AXTextMarkerRangeRef textMarkerRange = nil;
    NSNumber* number = nil;
    NSString* string = nil;
    NSRange range = { 0, 0 };
    NSArray* array = nil;

    // decode the parameter
    if (AXObjectIsTextMarkerRange(value))
        textMarkerRange = (AXTextMarkerRangeRef)value;
    else if ([value isKindOfClass:[NSNumber class]])
        number = value;
    else if ([value isKindOfClass:[NSString class]])
        string = value;
    else if ([value isKindOfClass:[NSValue class]])
        range = [value rangeValue];
    else if ([value isKindOfClass:[NSArray class]])
        array = value;

    // handle the command
    if ([attributeName isEqualToString:NSAccessibilitySelectedTextMarkerRangeAttribute]) {
        AX_ASSERT(textMarkerRange);
        Accessibility::performFunctionOnMainThread([textMarkerRange = retainPtr(textMarkerRange), protectedSelf = retainPtr(self)] {
            if (RefPtr<AXCoreObject> backingObject = protectedSelf.get().axBackingObject)
                backingObject->setSelectedVisiblePositionRange(AXTextMarkerRange { textMarkerRange.get() });
        });
    } else if ([attributeName isEqualToString: NSAccessibilityFocusedAttribute]) {
        backingObject->setFocused([number boolValue]);
    } else if ([attributeName isEqualToString: NSAccessibilityValueAttribute]) {
        if (number && backingObject->canSetNumericValue())
            backingObject->setValueIgnoringResult([number floatValue]);
        else if (string)
            backingObject->setValueIgnoringResult(string);
    } else if ([attributeName isEqualToString: NSAccessibilitySelectedAttribute]) {
        if (!number)
            return;
        backingObject->setSelected([number boolValue]);
    } else if ([attributeName isEqualToString:NSAccessibilitySelectedChildrenAttribute]) {
        if (!array || !backingObject->canSetSelectedChildren())
            return;

        AXCoreObject::AccessibilityChildrenVector selectedChildren;
        convertToVector(array, selectedChildren);
        backingObject->setSelectedChildren(selectedChildren);
    } else if (backingObject->isTextControl()) {
        if ([attributeName isEqualToString:NSAccessibilitySelectedTextAttribute])
            backingObject->setSelectedText(string);
        else if ([attributeName isEqualToString:NSAccessibilitySelectedTextRangeAttribute])
            backingObject->setSelectedTextRange(range);
    } else if ([attributeName isEqualToString:NSAccessibilityDisclosingAttribute] || [attributeName isEqualToString:NSAccessibilityExpandedAttribute])
        backingObject->setIsExpanded([number boolValue]);
    else if ([attributeName isEqualToString:NSAccessibilitySelectedRowsAttribute]) {
        AccessibilityObject::AccessibilityChildrenVector selectedRows;
        convertToVector(array, selectedRows);
        if (backingObject->isTree() || backingObject->isExposableTable())
            backingObject->setSelectedRows(WTF::move(selectedRows));
    } else if ([attributeName isEqualToString:NSAccessibilityGrabbedAttribute])
        backingObject->setARIAGrabbed([number boolValue]);
    else if (backingObject->isWebArea() && [attributeName isEqualToString:NSAccessibilityPreventKeyboardDOMEventDispatchAttribute])
        backingObject->setPreventKeyboardDOMEventDispatch([number boolValue]);
    else if (backingObject->isWebArea() && [attributeName isEqualToString:NSAccessibilityCaretBrowsingEnabledAttribute])
        backingObject->setCaretBrowsingEnabled([number boolValue]);
}

static RenderObject* rendererForView(NSView* view)
{
    if (![view conformsToProtocol:@protocol(WebCoreFrameView)])
        return nullptr;

    NSView<WebCoreFrameView>* frameView = (NSView<WebCoreFrameView>*)view;
    RefPtr frame = [frameView _web_frame];
    if (!frame)
        return nullptr;

    RefPtr<Node> node = frame->document()->ownerElement();
    if (!node)
        return nullptr;

    return node->renderer();
}

- (id)_accessibilityParentForSubview:(NSView*)subview
{
    CheckedPtr renderer = rendererForView(subview);
    if (!renderer)
        return nil;

    CheckedPtr cache = protect(renderer->document())->axObjectCache();
    RefPtr object = cache ? cache->getOrCreate(*renderer) : nil;
    RefPtr parent = object ? object->parentObjectUnignored() : nil;
    return parent ? protect(parent->wrapper()).autorelease() : nil;
}

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (NSString*)accessibilityActionDescription:(NSString*)action
{
#if ENABLE(WRITING_TOOLS)
    if ([action isEqualToString:NSAccessibilityShowWritingToolsAction])
        return AXShowWritingToolsLabel().createNSString().autorelease();
#endif // ENABLE(WRITING_TOOLS)
    return NSAccessibilityActionDescription(action);
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

- (AXTextMarkerRef)_textMarkerForOffset:(NSInteger)offset fromBoundaryPoint:(const BoundaryPoint&)start
{
    AX_ASSERT(isMainThread());

    RefPtr backingObject = downcast<AccessibilityObject>(self.axBackingObject);
    if (!backingObject)
        return nil;

    CheckedPtr cache = backingObject->axObjectCache();
    if (!cache)
        return nil;

    RefPtr document = backingObject->document();
    if (!document)
        return nil;

    RefPtr documentElement = document->documentElement();
    if (!documentElement)
        return nil;

    SimpleRange scope = makeSimpleRange(start, makeBoundaryPointAfterNodeContents(*documentElement));
    auto boundary = resolveCharacterLocation(scope, offset);

    // FIXME: Remove this branch once we consider snapping to grapheme cluster boundaries.
    // Currently several tests rely on returning a marker at each UTF16 code point inside Text nodes.
    if (is<Text>(boundary.container)) {
        auto characterOffset = cache->startOrEndCharacterOffsetForRange(makeSimpleRange(boundary), true);
        return textMarkerForCharacterOffset(cache.get(), characterOffset);
    }

    // Converting to a VisiblePosition to handle offsets that fall inside emitted (virtual) characters,
    // mirroring the implementation of AXTextMarker::nextMarkerFromOffset. As stated there:
    // Positions that fall inside an emitted (virtual) character, e.g. a newline at a block boundary,
    // have no marker of their own, so they snap back to the end of the preceding run; this is a
    // bounded, non-accumulating snap (acceptable per VoiceOver's needs).
    return textMarkerForVisiblePosition(cache.get(), VisiblePosition { makeDeprecatedLegacyPosition(boundary) });
}

#if ENABLE(TREE_DEBUGGING)
- (void)showNodeForTextMarker:(AXTextMarkerRef)textMarker
{
    CheckedPtr cache = downcast<AccessibilityObject>(self.axBackingObject)->axObjectCache();
    auto visiblePosition = visiblePositionForTextMarker(cache.get(), textMarker);
    RefPtr node = visiblePosition.deepEquivalent().deprecatedNode();
    if (!node)
        return;
    node->showNode();
    node->showNodePathForThis();
}

- (void)showNodeTreeForTextMarker:(AXTextMarkerRef)textMarker
{
    CheckedPtr cache = downcast<AccessibilityObject>(self.axBackingObject)->axObjectCache();
    auto visiblePosition = visiblePositionForTextMarker(cache.get(), textMarker);
    RefPtr node = visiblePosition.deepEquivalent().deprecatedNode();
    if (!node)
        return;
    node->showTreeForThis();
}
#endif

enum class TextUnit {
    LeftWord = 1,
    RightWord,
    NextWordEnd,
    PreviousWordStart,
    Sentence,
    NextSentenceEnd,
    PreviousSentenceStart,
    Paragraph,
    NextParagraphEnd,
    PreviousParagraphStart,
    Line,
    LeftLine,
    RightLine,
    NextLineEnd,
    PreviousLineStart,
};

- (AXTextMarkerRangeRef)textMarkerRangeAtTextMarker:(AXTextMarkerRef)textMarker forUnit:(TextUnit)textUnit
{
    if (AXObjectCache::useAXThreadTextApis()) {
        AXTextMarker inputMarker { textMarker };
        switch (textUnit) {
        case TextUnit::LeftWord:
            return inputMarker.wordRange(WordRangeType::Left).platformData().autorelease();
        case TextUnit::RightWord:
            return inputMarker.wordRange(WordRangeType::Right).platformData().autorelease();
        case TextUnit::Sentence:
            return inputMarker.sentenceRange(SentenceRangeType::Current).platformData().autorelease();
        case TextUnit::Paragraph:
            return inputMarker.paragraphRange().platformData().autorelease();
        default:
            AX_ASSERT_NOT_REACHED();
            return nil;
        }
    }
    return Accessibility::retrieveAutoreleasedValueFromMainThread<AXTextMarkerRangeRef>([textMarker = retainPtr(textMarker), &textUnit, protectedSelf = retainPtr(self)] () -> RetainPtr<AXTextMarkerRangeRef> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        if (!backingObject)
            return nil;

        CheckedPtr cache = backingObject->axObjectCache();
        if (!cache)
            return nil;

        AXTextMarker marker { textMarker.get() };
        std::optional<SimpleRange> range;
        switch (textUnit) {
        case TextUnit::LeftWord:
            range = cache->leftWordRange(marker);
            break;
        case TextUnit::RightWord:
            range = cache->rightWordRange(marker);
            break;
        case TextUnit::Sentence:
            range = cache->sentenceForCharacterOffset(marker);
            break;
        case TextUnit::Paragraph:
            range = cache->paragraphForCharacterOffset(marker);
            break;
        default:
            AX_ASSERT_NOT_REACHED();
            break;
        }

        return textMarkerRangeFromRange(cache.get(), range);
    });
}

- (id)lineTextMarkerRangeForTextMarker:(AXTextMarkerRef)textMarker forUnit:(TextUnit)textUnit
{
    if (AXObjectCache::useAXThreadTextApis()) {
        auto rangeType = LineRangeType::Current;
        auto includeTrailingLineBreak = IncludeTrailingLineBreak::No;
        switch (textUnit) {
        case TextUnit::Line:
            // Match the live-tree path below (lineRangeForPosition), which returns the current line's
            // range including its trailing line break. The left/right-line variants intentionally keep
            // IncludeTrailingLineBreak::No to match leftLineVisiblePositionRange /
            // rightLineVisiblePositionRange, which end at endOfLine (before the break).
            includeTrailingLineBreak = IncludeTrailingLineBreak::Yes;
            break;
        case TextUnit::LeftLine:
            rangeType = LineRangeType::Left;
            break;
        case TextUnit::RightLine:
            rangeType = LineRangeType::Right;
            break;
        default:
            AX_ASSERT_NOT_REACHED();
            break;
        }

        auto lineRange = AXTextMarker { textMarker }.lineRange(rangeType, includeTrailingLineBreak);
        if (textUnit == TextUnit::Line) {
            // The range ends at the downstream start of the next line, rather than the upstream start of this
            // one. This enables AT line-by-line navigation and matches the live tree.
            auto endMarker = lineRange.end();
            endMarker.setAffinity(Affinity::Downstream);
            lineRange = { lineRange.start(), WTF::move(endMarker) };
        }
        return lineRange.platformData().bridgingAutorelease();
    }

    return (id)Accessibility::retrieveAutoreleasedValueFromMainThread<AXTextMarkerRangeRef>([textMarker = retainPtr(textMarker), &textUnit, protectedSelf = retainPtr(self)] () ->  RetainPtr<AXTextMarkerRangeRef> {
        RefPtr<AXCoreObject> backingObject = protectedSelf.get().axBackingObject;
        if (!backingObject)
            return nil;

        AXTextMarker marker { textMarker.get() };
        VisiblePositionRange visiblePositionRange;
        switch (textUnit) {
        case TextUnit::Line:
            visiblePositionRange = backingObject->lineRangeForPosition(marker);
            break;
        case TextUnit::LeftLine:
            visiblePositionRange = backingObject->leftLineVisiblePositionRange(marker);
            break;
        case TextUnit::RightLine:
            visiblePositionRange = backingObject->rightLineVisiblePositionRange(marker);
            break;
        default:
            AX_ASSERT_NOT_REACHED();
            break;
        }

        return AXTextMarkerRange(visiblePositionRange).platformData();
    });
}

- (AXTextMarkerRef)textMarkerForTextMarker:(AXTextMarkerRef)textMarkerRef atUnit:(TextUnit)textUnit
{
    if (AXObjectCache::useAXThreadTextApis()) {
        AXTextMarker inputMarker { textMarkerRef };
        switch (textUnit) {
        case TextUnit::NextSentenceEnd:
            return inputMarker.nextSentenceEnd().platformData().autorelease();
        case TextUnit::PreviousSentenceStart:
            return inputMarker.previousSentenceStart().platformData().autorelease();
        case TextUnit::NextParagraphEnd:
            return inputMarker.nextParagraphEnd().platformData().autorelease();
        case TextUnit::PreviousParagraphStart:
            return inputMarker.previousParagraphStart().platformData().autorelease();
        case TextUnit::NextWordEnd:
            return inputMarker.nextWordEnd().platformData().autorelease();
        case TextUnit::PreviousWordStart:
            return inputMarker.previousWordStart().platformData().autorelease();
        default:
            // TODO: Not implemented!
            break;
        }
    }
    return Accessibility::retrieveAutoreleasedValueFromMainThread<AXTextMarkerRef>([textMarkerRef = retainPtr(textMarkerRef), &textUnit, protectedSelf = retainPtr(self)] () -> RetainPtr<AXTextMarkerRef> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        if (!backingObject)
            return nil;

        CheckedPtr cache = backingObject->axObjectCache();
        if (!cache)
            return nil;

        AXTextMarker oldMarker { textMarkerRef.get() };
        AXTextMarker newMarker;
        switch (textUnit) {
        case TextUnit::NextWordEnd:
            newMarker = cache->nextWordEndCharacterOffset(oldMarker);
            break;
        case TextUnit::PreviousWordStart:
            newMarker = cache->previousWordStartCharacterOffset(oldMarker);
            break;
        case TextUnit::NextSentenceEnd:
            newMarker = cache->nextSentenceEndCharacterOffset(oldMarker);
            break;
        case TextUnit::PreviousSentenceStart:
            newMarker = cache->previousSentenceStartCharacterOffset(oldMarker);
            break;
        case TextUnit::NextParagraphEnd:
            newMarker = cache->nextParagraphEndCharacterOffset(oldMarker);
            break;
        case TextUnit::PreviousParagraphStart:
            newMarker = cache->previousParagraphStartCharacterOffset(oldMarker);
            break;
        case TextUnit::NextLineEnd:
            return textMarkerForVisiblePosition(cache.get(), backingObject->nextLineEndPosition(oldMarker));
        case TextUnit::PreviousLineStart:
            return textMarkerForVisiblePosition(cache.get(), backingObject->previousLineStartPosition(oldMarker));
        default:
            AX_ASSERT_NOT_REACHED();
            break;
        }

        return newMarker.platformData();
    });
}

static bool isMatchingPlugin(AXCoreObject& axObject, const AccessibilitySearchCriteria& criteria)
{
    if (!axObject.isPlugin())
        return false;

    return criteria.searchKeys.contains(AccessibilitySearchKey::AnyType)
        && (!criteria.visibleOnly || axObject.isVisible());
}

- (NSRect)computeTextBoundsForRange:(NSRange)range backingObject:(const AXCoreObject&)backingObject
{
    if (!isMainThread()) {
        std::optional markerRange = Accessibility::markerRangeFrom(range, backingObject);
        return markerRange ? static_cast<CGRect>(markerRange->viewportRelativeFrame()) : CGRectZero;
    }

    // For a representative, offsets can address text past its own node, so resolve them against
    // simpleRange() (the whole stitched text). visiblePositionForIndex would clamp to its first run.
    if (backingObject.stitchGroupIfRepresentative()) {
        if (std::optional stitchScope = backingObject.simpleRange())
            return FloatRect(backingObject.boundsForRange(resolveCharacterRange(*stitchScope, CharacterRange(range.location, range.length))));
    }

    auto start = backingObject.visiblePositionForIndex(range.location);
    auto end = backingObject.visiblePositionForIndex(range.location + range.length);
    auto webRange = makeSimpleRange({ start, end });
    if (!webRange)
        return CGRectZero;

    return FloatRect(backingObject.boundsForRange(*webRange));
}

// Parameter context for parameterized attribute handlers.
struct ParameterizedAttributeContext {
    RetainPtr<AXTextMarkerRef> textMarker;
    RetainPtr<AXTextMarkerRangeRef> textMarkerRange;
    RetainPtr<NSDictionary> dictionary;
    RetainPtr<NSArray> array;
    RefPtr<AXCoreObject> uiElement;
    RetainPtr<NSNumber> number;
    NSRange range { 0, 0 };
    bool rangeSet { false };
    bool pointSet { false };
    NSRect rect { NSZeroRect };
    NSPoint point { NSZeroPoint };
};

using ParameterizedAttributeHandler = id (*)(WebAccessibilityObjectWrapper*, AXCoreObject&, const ParameterizedAttributeContext&);

enum class ParameterizedAttributePrecondition : uint8_t {
    None,
    IsTextControl,
    IsExposableTable,
};

struct ParameterizedAttributeHandlerEntry {
    ParameterizedAttributeHandler handler;
    ParameterizedAttributePrecondition precondition { ParameterizedAttributePrecondition::None };
};

// Handler functions for parameterized attributes.

static id searchForUIElements(AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    auto criteria = accessibilitySearchCriteriaForSearchPredicate(backingObject, context.dictionary);

    // * Important site-isolation workaround for older OS versions *
    //
    // Due to a bug in AppKit in older OS versions, a client can't pass an element in another process
    // as the start element, so VoiceOver passes its nearest ancestor in this process instead. For an element
    // inside an out-of-process frame, that's the frame's host. If the host is also the element being
    // searched, the frame is its only content, and returning it would return the element the client
    // started from, leaving it stuck there. Return nothing so the client moves on to the host's container.
    if (criteria.startObject == &backingObject && backingObject.hasRemoteFrameChild())
        return @[];

    RetainPtr<NSArray> widgetChildren;
    if (isMatchingPlugin(backingObject, criteria)) {
        if (RetainPtr renderChildren = renderWidgetChildren(backingObject)) {
            NSUInteger includedChildrenCount = std::min([renderChildren count], NSUInteger(criteria.resultsLimit));
            widgetChildren = [renderChildren subarrayWithRange:NSMakeRange(0, includedChildrenCount)];
            if ([widgetChildren count] >= criteria.resultsLimit)
                return widgetChildren.autorelease();
            criteria.resultsLimit -= [widgetChildren count];
        }
    } else if (backingObject.isRemoteFrame()
        && criteria.searchKeys.contains(AccessibilitySearchKey::AnyType)
        && (!criteria.visibleOnly || backingObject.isVisible())) {
        RetainPtr remoteFrameChildren = children(backingObject);
        AX_ASSERT([remoteFrameChildren count] == 1);
        if ([remoteFrameChildren count] == 1) {
            NSUInteger includedChildrenCount = std::min([remoteFrameChildren count], NSUInteger(criteria.resultsLimit));
            widgetChildren = [remoteFrameChildren subarrayWithRange:NSMakeRange(0, includedChildrenCount)];
            if ([widgetChildren count] >= criteria.resultsLimit)
                return remoteFrameChildren.autorelease();
            criteria.resultsLimit -= [widgetChildren count];
        }
    }

    RetainPtr<NSArray> results = performSearchWithRemoteFrames(backingObject, WTF::move(criteria));
    if (widgetChildren)
        return [widgetChildren arrayByAddingObjectsFromArray:results.get()];
    return results.autorelease();
}

// Preformatted text with several paragraphs is navigated one paragraph at a time.
static NSArray *expandingPreformattedParagraphs(NSArray *results, bool searchesForward, NSUInteger resultsLimit)
{
    RetainPtr expanded = adoptNS([[NSMutableArray alloc] initWithCapacity:[results count]]);
    for (id result in results) {
        RetainPtr wrapper = dynamic_objc_cast<WebAccessibilityObjectWrapper>(result);
        RefPtr object = wrapper ? wrapper.get().axBackingObject : nullptr;
        RetainPtr paragraphElements = object && object->isStaticText() ? [wrapper preformattedParagraphElements] : nil;
        if (!paragraphElements) {
            [expanded addObject:result];
            continue;
        }
        for (id paragraphElement in searchesForward ? [paragraphElements objectEnumerator] : [paragraphElements reverseObjectEnumerator])
            [expanded addObject:paragraphElement];
    }
    if ([expanded count] > resultsLimit)
        return [expanded subarrayWithRange:NSMakeRange(0, resultsLimit)];
    return expanded.autorelease();
}

static id handleUIElementsForSearchPredicateAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    RetainPtr<NSDictionary> dictionary = context.dictionary;
    if ([[dictionary objectForKey:NSAccessibilitySearchTextKey] length])
        return searchForUIElements(backingObject, context);

    bool searchesForward = ![[dictionary objectForKey:NSAccessibilitySearchDirectionKey] isEqual:NSAccessibilitySearchDirectionPrevious];
    RetainPtr<NSNumber> limit = dynamic_objc_cast<NSNumber>([dictionary objectForKey:NSAccessibilitySearchResultsLimitKey]);
    NSUInteger resultsLimit = limit ? [limit unsignedIntegerValue] : NSUIntegerMax;

    RetainPtr startParagraph = dynamic_objc_cast<WebAccessibilityPreformattedParagraph>([dictionary objectForKey:NSAccessibilitySearchCurrentElementKey]);
    if (!startParagraph)
        return expandingPreformattedParagraphs(searchForUIElements(backingObject, context), searchesForward, resultsLimit);

    // Continue with the other paragraphs of the same text, then search on from that text.
    RetainPtr container = [startParagraph paragraphContainer];
    RetainPtr<NSArray> siblings = [container preformattedParagraphElements];
    NSUInteger index = [siblings indexOfObject:startParagraph.get()];
    RetainPtr results = adoptNS([[NSMutableArray alloc] init]);
    if (index != NSNotFound) {
        if (searchesForward) {
            for (NSUInteger i = index + 1; i < [siblings count] && [results count] < resultsLimit; ++i)
                [results addObject:[siblings objectAtIndex:i]];
        } else {
            for (NSUInteger i = index; i > 0 && [results count] < resultsLimit; --i)
                [results addObject:[siblings objectAtIndex:i - 1]];
        }
    }
    if ([results count] >= resultsLimit || !container)
        return results.autorelease();

    RetainPtr updatedDictionary = adoptNS([dictionary mutableCopy]);
    [updatedDictionary setObject:container.get() forKey:NSAccessibilitySearchCurrentElementKey];
    if (limit)
        [updatedDictionary setObject:@(resultsLimit - [results count]) forKey:NSAccessibilitySearchResultsLimitKey];
    ParameterizedAttributeContext updatedContext = context;
    updatedContext.dictionary = WTF::move(updatedDictionary);
    [results addObjectsFromArray:expandingPreformattedParagraphs(searchForUIElements(backingObject, updatedContext), searchesForward, resultsLimit - [results count])];
    return results.autorelease();
}

static id handleUIElementForTextMarkerAttribute(WebAccessibilityObjectWrapper*, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    AXTextMarker marker { context.textMarker };
    RefPtr object = marker.object();
    if (!object)
        return nil;

    object = object->stitchRepresentativeOrSelf();

    RetainPtr wrapper = object->wrapper();
    if (!wrapper)
        return nil;

    if (object->isStaticText()) {
        if (id paragraphElement = [wrapper preformattedParagraphElementForTextMarker:marker])
            return paragraphElement;
    }

    if (object->isAttachment()) {
        if (RetainPtr<id> attachmentView = [wrapper attachmentView])
            return attachmentView.autorelease();
    }
    return wrapper.autorelease();
}

static id handleTextMarkerRangeForUIElementAttribute(WebAccessibilityObjectWrapper*, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if (context.uiElement) {
        if (auto markerRange = protect(context.uiElement)->textMarkerRange())
            return markerRange.platformData().bridgingAutorelease();
    }
    return nil;
}

static id handleTextMarkerRangeForTextMarkersAttribute(WebAccessibilityObjectWrapper*, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if ([context.array count] < 2
        || !AXObjectIsTextMarker([context.array objectAtIndex:0])
        || !AXObjectIsTextMarker([context.array objectAtIndex:1]))
        return nil;

    return AXTextMarkerRange { { (AXTextMarkerRef)[context.array objectAtIndex:0] }, { (AXTextMarkerRef)[context.array objectAtIndex:1] } }.platformData().bridgingAutorelease();
}

// TextControl-specific handlers
static id handleParamAttributedStringForRangeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    return context.rangeSet ? attributedStringForNSRange(backingObject, context.range) : nil;
}

static id handleParamLineForIndexAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    int lineNumber = backingObject.doAXLineForIndex([context.number intValue]);
    if (lineNumber < 0)
        return nil;
    return @(lineNumber);
}

static id handleParamRangeForLineAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    auto textRange = backingObject.doAXRangeForLine([context.number intValue]);
    return [NSValue valueWithRange:textRange];
}

static id handleParamRangeForPositionAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    if (!context.pointSet)
        return nil;

    auto webCorePoint = IntPoint(context.point);
    auto textRange = backingObject.characterRangeForPoint(webCorePoint);
    return [NSValue valueWithRange:textRange];
}

static id handleParamRangeForIndexAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    auto textRange = backingObject.doAXRangeForIndex([context.number intValue]);
    return [NSValue valueWithRange:textRange];
}

static id handleParamRTFForRangeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    return context.rangeSet ? rtfForNSRange(backingObject, context.range) : nil;
}

static id handleParamStyleRangeForIndexAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    auto textRange = backingObject.doAXStyleRangeForIndex([context.number intValue]);
    return [NSValue valueWithRange:textRange];
}

static id handleAttributedStringForTextMarkerRangeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    return attributedStringForTextMarkerRange(backingObject, context.textMarkerRange, AXCoreObject::SpellCheck::Yes);
}

static id handleSelectTextWithCriteriaAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    auto result = Accessibility::retrieveValueFromMainThreadWithTimeoutAndDefault([protectedDictionary = context.dictionary, protectedSelf = retainPtr(wrapper)] () -> Vector<String> {
        RefPtr<AXCoreObject> backingObject = protectedSelf.get().axBackingObject;
        if (!backingObject)
            return Vector<String>();

        auto criteria = accessibilityTextCriteriaForParameterizedAttribute(protectedDictionary.get());
        criteria.second.textRanges = backingObject->findTextRanges(criteria.first);
        AX_ASSERT(criteria.second.textRanges.size() <= 1);
        return backingObject->performTextOperation(criteria.second);
    }, Accessibility::InteractiveTimeout, Vector<String>());
    AX_ASSERT(result.size() <= 1);
    if (result.size() > 0)
        return borrow(result)[0].createNSString().autorelease();
    return @"";
}

static id handleSearchTextWithCriteriaAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    auto criteria = accessibilitySearchTextCriteriaForParameterizedAttribute(context.dictionary);
    auto result = Accessibility::retrieveValueFromMainThreadWithTimeout([criteria = WTF::move(criteria), protectedSelf = retainPtr(wrapper)] () -> RetainPtr<NSArray> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        if (!backingObject)
            return nil;
        auto ranges = backingObject->findTextRanges(criteria);
        if (ranges.isEmpty())
            return nil;
        CheckedPtr cache = backingObject->axObjectCache();
        return createNSArray(WTF::move(ranges), [&] (SimpleRange&& range) {
            return (id)textMarkerRangeFromRange(cache.get(), WTF::move(range));
        }).autorelease();
    }, Accessibility::InteractiveTimeout);

    return result.value ? (*result.value).autorelease() : nil;
}

static id handleTextOperationAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    auto operationResult = Accessibility::retrieveValueFromMainThreadWithTimeoutAndDefault([protectedDictionary = context.dictionary, protectedSelf = retainPtr(wrapper)] () -> Vector<String> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        if (!backingObject)
            return Vector<String>();

        CheckedPtr cache = backingObject->axObjectCache();
        auto textOperation = accessibilityTextOperationForParameterizedAttribute(cache.get(), protectedDictionary.get());
        return backingObject->performTextOperation(textOperation);
    }, Accessibility::InteractiveTimeout, Vector<String>());
    if (operationResult.isEmpty())
        return nil;
    return createNSArray(operationResult).autorelease();
}

static id handleRangesForSearchPredicateAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    auto criteria = accessibilitySearchCriteriaForSearchPredicate(backingObject, context.dictionary);
    if (criteria.searchKeys.size() == 1 && criteria.searchKeys[0] == AccessibilitySearchKey::MisspelledWord) {
        auto textMarkerRange = AXSearchManager().findMatchingRange(WTF::move(criteria));
        if (!textMarkerRange)
            return nil;

        RefPtr object = textMarkerRange->start().object();
        if (!object)
            return nil;

        RetainPtr result = adoptNS([[NSMutableDictionary alloc] initWithObjectsAndKeys:
            protect(object->wrapper()).get(), NSAccessibilitySearchResultElementKey,
            (__bridge id)textMarkerRange->platformData().get(), NSAccessibilitySearchResultRangeKey,
            nil]);
        return [[[NSArray alloc] initWithObjects:result.get(), nil] autorelease];
    }
    return nil;
}

static id handleEndTextMarkerForBoundsAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    auto mainThreadResult = Accessibility::retrieveValueFromMainThreadWithTimeout([rect = context.rect, protectedSelf = retainPtr(wrapper)] () -> RetainPtr<id> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        CheckedPtr cache = backingObject ? backingObject->axObjectCache() : nullptr;
        if (!cache)
            return nil;

        IntRect webCoreRect = screenToContents(*backingObject, enclosingIntRect(rect));
        CharacterOffset characterOffset = cache->characterOffsetForBounds(webCoreRect, false);

        return (id)textMarkerForCharacterOffset(cache.get(), characterOffset, TextMarkerOrigin::EndTextMarkerForBounds);
    }, Accessibility::TextMarkerForBoundsTimeout);

    if (mainThreadResult.value)
        return (*mainThreadResult.value).autorelease();

    // If the main-thread is busy, approximate by hit-testing the trailing edge of the rect
    // and returning the end of the hit object's text range.
    if (RefPtr isolatedObject = dynamicDowncast<AXIsolatedObject>(backingObject)) {
        IntPoint trailingEdge = IntPoint(CGRectGetMaxX(context.rect), CGRectGetMaxY(context.rect));
        if (RefPtr hitObject = isolatedObject->approximateHitTest(trailingEdge))
            return hitObject->textMarkerRange().end().platformData().bridgingAutorelease();
    }
    return nil;
}

static id handleStartTextMarkerForBoundsAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    auto mainThreadResult = Accessibility::retrieveValueFromMainThreadWithTimeout([rect = context.rect, protectedSelf = retainPtr(wrapper)] () -> RetainPtr<id> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        CheckedPtr cache = backingObject ? backingObject->axObjectCache() : nullptr;
        if (!cache)
            return nil;

        IntRect webCoreRect = screenToContents(*backingObject, enclosingIntRect(rect));
        CharacterOffset characterOffset = cache->characterOffsetForBounds(webCoreRect, true);

        return (id)textMarkerForCharacterOffset(cache.get(), characterOffset, TextMarkerOrigin::StartTextMarkerForBounds);
    }, Accessibility::TextMarkerForBoundsTimeout);

    if (mainThreadResult.value)
        return (*mainThreadResult.value).autorelease();

    // If the main-thread is busy, approximate by hit-testing the leading edge of the rect
    // and returning the start of the hit object's text range.
    if (RefPtr isolatedObject = dynamicDowncast<AXIsolatedObject>(backingObject)) {
        IntPoint leadingEdge = IntPoint(CGRectGetMinX(context.rect), CGRectGetMinY(context.rect));
        if (RefPtr hitObject = isolatedObject->approximateHitTest(leadingEdge))
            return hitObject->textMarkerRange().start().platformData().bridgingAutorelease();
    }
    return nil;
}

static id handleLineTextMarkerRangeForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return [wrapper lineTextMarkerRangeForTextMarker:context.textMarker forUnit:TextUnit::Line];
}

static id handleMisspellingTextMarkerRangeAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    auto result = Accessibility::retrieveValueFromMainThreadWithTimeout([protectedDictionary = context.dictionary, protectedSelf = retainPtr(wrapper)] () -> RetainPtr<AXTextMarkerRangeRef> {
        RefPtr<AXCoreObject> backingObject = protectedSelf.get().axBackingObject;
        if (!backingObject)
            return nil;

        auto criteria = misspellingSearchCriteriaForParameterizedAttribute(protectedDictionary.get());
        if (!criteria.first)
            return nil;

        auto characterRange = criteria.first.characterRange();
        if (!characterRange)
            return nil;

        RefPtr startObject = criteria.second == AccessibilitySearchDirection::Next ? criteria.first.end().object() : criteria.first.start().object();
        auto misspellingRange = AXSearchManager().findMatchingRange(AccessibilitySearchCriteria {
            backingObject.get(), startObject.get(), *characterRange,
            criteria.second,
            { AccessibilitySearchKey::MisspelledWord }, { }, 1
        });
        if (!misspellingRange)
            return nil;
        return misspellingRange->platformData();
    }, Accessibility::SpellCheckTimeout);

    return result.value ? (id)(*result.value).autorelease() : nil;
}

static id handleTextMarkerIsValidAttribute(WebAccessibilityObjectWrapper*, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return [NSNumber numberWithBool:AXTextMarker(context.textMarker).isValid()];
}

static id handleReplaceRangeWithTextAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    RetainPtr parameters = context.dictionary;
    RetainPtr text = dynamic_objc_cast<NSString>([parameters.get() objectForKey:NSAccessibilityReplacementTextKey]);
    if (!text)
        text = dynamic_objc_cast<NSString>([parameters.get() objectForKey:NSAccessibilityReplacementStringKey]);
    id range = [parameters.get() objectForKey:NSAccessibilityReplacementRangeKey];
    if (!text || !range)
        return nil;

    if (AXObjectIsTextMarkerRange(range)) {
        AXTextMarkerRange markerRange { (AXTextMarkerRangeRef)range };
        bool replaced = Accessibility::retrieveValueFromMainThread<bool>([protectedSelf = retainPtr(wrapper), markerRange = WTF::move(markerRange), text = String(text.get()).isolatedCopy()] {
            RefPtr object = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
            std::optional simpleRange = markerRange.simpleRange();
            return object && simpleRange && object->replaceTextInRange(text, *simpleRange);
        });
        return @(replaced);
    }

    RetainPtr rangeValue = dynamic_objc_cast<NSValue>(range);
    if (!rangeValue || !nsValueHasObjCType<NSRange>(rangeValue.get()))
        return @NO;
    return @([wrapper accessibilityReplaceRange:[rangeValue rangeValue] withText:text.get()]);
}

static id handleIndexForTextMarkerAttribute(WebAccessibilityObjectWrapper*, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    auto marker = AXTextMarker { context.textMarker };
    if (!isMainThread())
        return [NSNumber numberWithUnsignedInt:marker.offsetFromRoot()];
    if (!marker.isValid())
        return @(NSNotFound);
    long markerLocation = makeNSRange(AXTextMarkerRange { marker, marker }.simpleRange()).location;
    return [NSNumber numberWithInteger:markerLocation];
}

static id handleRelativeIndexForTextMarkerAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    auto marker = AXTextMarker { context.textMarker };
    auto offset = backingObject.relativeIndexForTextMarker(marker);
    return offset.has_value() ? [NSNumber numberWithUnsignedInt:*offset] : @(NSNotFound);
}

static id handleTextMarkerForRelativeIndexAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    if (!context.number)
        return nil;

    NSInteger offset = [context.number integerValue];
    if (offset < 0)
        return nil;

    AXTextMarker start = backingObject.textMarkerRange().start();
    if (!start.isValid())
        return nil;

    if (AXObjectCache::useAXThreadTextApis())
        return start.nextMarkerFromOffset(offset).platformData().bridgingAutorelease();

    auto startPoint = start.boundaryPoint();
    if (!startPoint)
        return nil;

    return (id)[wrapper _textMarkerForOffset:offset fromBoundaryPoint:*startPoint];
}

static id handleTextMarkerForIndexAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    if (AXObjectCache::useAXThreadTextApis()) {
        long index = [context.number longValue];
        if (index < 0)
            return nil;

        RefPtr tree = std::get<RefPtr<AXIsolatedTree>>(axTreeForID(backingObject.treeID()));
        if (RefPtr root = tree ? tree->rootNode() : nullptr) {
            AXTextMarker rootMarker { root->treeID(), root->objectID(), 0 };
            return rootMarker.nextMarkerFromOffset(static_cast<unsigned>(index)).platformData().bridgingAutorelease();
        }
        return nil;
    }
    RefPtr document = backingObject.document();
    if (!document)
        return nil;

    RefPtr documentElement = document->documentElement();
    if (!documentElement)
        return nil;

    return (id)[wrapper _textMarkerForOffset:[context.number integerValue] fromBoundaryPoint:makeBoundaryPointBeforeNodeContents(*documentElement)];
}

static id handleLineForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if (!isMainThread())
        return @(AXTextMarker { context.textMarker }.lineIndex());

    RefPtr<AXCoreObject> backingObject = wrapper.axBackingObject;
    if (!backingObject)
        return @(-1);
    return @(backingObject->lineForPosition(AXTextMarker { context.textMarker }));
}

static id handleTextMarkerRangeForLineAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    if (AXObjectCache::useAXThreadTextApis()) {
        unsigned lineIndex = [context.number unsignedIntValue];
        if (!lineIndex)
            return nil;
        if (RefPtr tree = std::get<RefPtr<AXIsolatedTree>>(axTreeForID(backingObject.treeID())))
            return tree->firstMarker().markerRangeForLineIndex(lineIndex - 1).platformData().bridgingAutorelease();
        return nil;
    }

    return Accessibility::retrieveAutoreleasedValueFromMainThread<id>([protectedNumber = context.number, protectedSelf = retainPtr(wrapper)] () -> RetainPtr<id> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        if (!backingObject)
            return nil;

        VisiblePositionRange vpRange;
        if ([protectedNumber.get() unsignedIntegerValue] != NSNotFound)
            vpRange = backingObject->visiblePositionRangeForLine([protectedNumber.get() unsignedIntValue]);

        CheckedPtr cache = backingObject->axObjectCache();
        return (id)textMarkerRangeFromVisiblePositions(cache.get(), vpRange.start, vpRange.end);
    });
}

static id handleStringForTextMarkerRangeAttribute(WebAccessibilityObjectWrapper*, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return AXTextMarkerRange { context.textMarkerRange }.toString().createNSString().autorelease();
}

static id handleTextMarkerForPositionAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    if (!context.pointSet)
        return nil;
    IntPoint webCorePoint = IntPoint(context.point);

    auto mainThreadResult = Accessibility::retrieveValueFromMainThreadWithTimeout([webCorePoint, protectedSelf = retainPtr(wrapper)] () -> RetainPtr<id> {
        RefPtr<AXCoreObject> backingObject = protectedSelf.get().axBackingObject;
        if (!backingObject)
            return nil;

        return AXTextMarker(backingObject->visiblePositionForPoint(webCorePoint), TextMarkerOrigin::Position).platformData().bridgingAutorelease();
    }, Accessibility::HitTestTimeout);

    if (mainThreadResult.value)
        return (*mainThreadResult.value).autorelease();

    // If the main-thread is busy, approximate by hit-testing the point and returning
    // the start of the hit object's text range.
    if (RefPtr isolatedObject = dynamicDowncast<AXIsolatedObject>(backingObject)) {
        if (RefPtr hitObject = isolatedObject->approximateHitTest(webCorePoint))
            return hitObject->textMarkerRange().start().platformData().bridgingAutorelease();
    }
    return nil;
}

static id handleBoundsForTextMarkerRangeAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if (!isMainThread()) {
        AXTextMarkerRange markerRange { context.textMarkerRange };
        if (!markerRange)
            return [NSValue valueWithRect:CGRectZero];

        return [NSValue valueWithRect:[wrapper convertRectToSpace:markerRange.viewportRelativeFrame() space:AccessibilityConversionSpace::Screen]];
    }

    RefPtr<AXCoreObject> backingObject = wrapper.axBackingObject;
    if (!backingObject)
        return [NSValue valueWithRect:CGRectZero];

    AXTextMarkerRange markerRange { context.textMarkerRange };
    std::optional range = markerRange.simpleRange();
    if (!range)
        return [NSValue valueWithRect:CGRectZero];

    auto bounds = FloatRect(backingObject->boundsForRange(*range));
    auto convertedRect = [wrapper convertRectToSpace:bounds space:AccessibilityConversionSpace::Screen];
    return [NSValue valueWithRect:convertedRect];
}

static id handleBoundsForRangeParameterizedAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    // Text controls use character offset-based bounds calculation.
    if (backingObject.isTextControl()) {
        if (!context.rangeSet)
            return nil;
        auto bounds = FloatRect(backingObject.doAXBoundsForRangeUsingCharacterOffset(context.range));
        return [NSValue valueWithRect:[wrapper convertRectToSpace:bounds space:AccessibilityConversionSpace::Screen]];
    }

    // Static text and other elements use computeTextBoundsForRange.
    NSRect rect = [wrapper computeTextBoundsForRange:context.range backingObject:backingObject];
    return [NSValue valueWithRect:[wrapper convertRectToSpace:rect space:AccessibilityConversionSpace::Screen]];
}

static id handleStringForRangeParameterizedAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    if (backingObject.isTextControl())
        return backingObject.doAXStringForRange(context.range).createNSString().autorelease();

    if (!isMainThread()) {
        std::optional markerRange = Accessibility::markerRangeFrom(context.range, backingObject);
        return markerRange ? markerRange->toString().createNSString().autorelease() : @"";
    }

    RefPtr mainThreadBackingObject = downcast<AccessibilityObject>(wrapper.axBackingObject);
    if (!mainThreadBackingObject)
        return @"";
    CheckedPtr cache = mainThreadBackingObject->axObjectCache();
    if (!cache)
        return @"";

    auto start = cache->characterOffsetForIndex(context.range.location, mainThreadBackingObject.get());
    auto end = cache->characterOffsetForIndex(context.range.location + context.range.length, mainThreadBackingObject.get());
    auto characterRange = cache->rangeForUnorderedCharacterOffsets(start, end);
    return AXTextMarkerRange { characterRange }.toString().createNSString().autorelease();
}

static id handleAttributedStringForTextMarkerRangeWithOptionsAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    if (context.textMarkerRange)
        return attributedStringForTextMarkerRange(backingObject, context.textMarkerRange, AXCoreObject::SpellCheck::No);

    if (context.dictionary) {
        RetainPtr<AXTextMarkerRangeRef> textMarkerRange = nil;
        RetainPtr<id> parameter = [context.dictionary objectForKey:NSAccessibilityTextMarkerRangeParam];
        if (AXObjectIsTextMarkerRange(parameter.get()))
            textMarkerRange = (AXTextMarkerRangeRef)parameter.get();

        auto spellCheck = AXCoreObject::SpellCheck::No;
        parameter = [context.dictionary objectForKey:NSAccessibilitySpellCheckParam];
        if ([parameter isKindOfClass:[NSNumber class]] && [parameter boolValue])
            spellCheck = AXCoreObject::SpellCheck::Yes;
        return attributedStringForTextMarkerRange(backingObject, textMarkerRange.get(), spellCheck);
    }

    return nil;
}

static id handleNextTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if (AXObjectCache::useAXThreadTextApis()) {
        AXTextMarker inputMarker { context.textMarker };
        return inputMarker.findMarker(AXDirection::Next).platformData().bridgingAutorelease();
    }
    return Accessibility::retrieveAutoreleasedValueFromMainThread<id>([textMarker = context.textMarker, protectedSelf = retainPtr(wrapper)] () -> RetainPtr<id> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        CheckedPtr cache = backingObject ? backingObject->axObjectCache() : nullptr;

        return nextTextMarker(cache.get(), AXTextMarker { textMarker.get() }).bridgingAutorelease();
    });
}

static id handlePreviousTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if (AXObjectCache::useAXThreadTextApis()) {
        AXTextMarker inputMarker { context.textMarker };
        return inputMarker.findMarker(AXDirection::Previous).platformData().bridgingAutorelease();
    }
    return Accessibility::retrieveAutoreleasedValueFromMainThread<id>([textMarker = context.textMarker, protectedSelf = retainPtr(wrapper)] () -> RetainPtr<id> {
        RefPtr backingObject = downcast<AccessibilityObject>(protectedSelf.get().axBackingObject);
        CheckedPtr cache = backingObject ? backingObject->axObjectCache() : nullptr;

        return previousTextMarker(cache.get(), AXTextMarker { textMarker.get() }).bridgingAutorelease();
    });
}

static id handleLeftWordTextMarkerRangeForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerRangeAtTextMarker:context.textMarker forUnit:TextUnit::LeftWord];
}

static id handleRightWordTextMarkerRangeForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerRangeAtTextMarker:context.textMarker forUnit:TextUnit::RightWord];
}

static id handleLeftLineTextMarkerRangeForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return [wrapper lineTextMarkerRangeForTextMarker:context.textMarker forUnit:TextUnit::LeftLine];
}

static id handleRightLineTextMarkerRangeForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return [wrapper lineTextMarkerRangeForTextMarker:context.textMarker forUnit:TextUnit::RightLine];
}

static id handleSentenceTextMarkerRangeForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerRangeAtTextMarker:context.textMarker forUnit:TextUnit::Sentence];
}

static id handleParagraphTextMarkerRangeForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerRangeAtTextMarker:context.textMarker forUnit:TextUnit::Paragraph];
}

static id handleNextWordEndTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerForTextMarker:context.textMarker atUnit:TextUnit::NextWordEnd];
}

static id handlePreviousWordStartTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerForTextMarker:context.textMarker atUnit:TextUnit::PreviousWordStart];
}

static id handleNextLineEndTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if (AXObjectCache::useAXThreadTextApis()) {
        AXTextMarker inputMarker { context.textMarker };
        return inputMarker.nextLineEnd().platformData().bridgingAutorelease();
    }
    return (id)[wrapper textMarkerForTextMarker:context.textMarker atUnit:TextUnit::NextLineEnd];
}

static id handlePreviousLineStartTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if (AXObjectCache::useAXThreadTextApis()) {
        AXTextMarker inputMarker { context.textMarker };
        return inputMarker.previousLineStart().platformData().bridgingAutorelease();
    }
    return (id)[wrapper textMarkerForTextMarker:context.textMarker atUnit:TextUnit::PreviousLineStart];
}

static id handleNextSentenceEndTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerForTextMarker:context.textMarker atUnit:TextUnit::NextSentenceEnd];
}

static id handlePreviousSentenceStartTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerForTextMarker:context.textMarker atUnit:TextUnit::PreviousSentenceStart];
}

static id handleNextParagraphEndTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerForTextMarker:context.textMarker atUnit:TextUnit::NextParagraphEnd];
}

static id handlePreviousParagraphStartTextMarkerForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    return (id)[wrapper textMarkerForTextMarker:context.textMarker atUnit:TextUnit::PreviousParagraphStart];
}

static id handleStyleTextMarkerRangeForTextMarkerAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if (AXObjectCache::useAXThreadTextApis())
        return AXTextMarker { context.textMarker }.rangeWithSameStyle().platformData().bridgingAutorelease();

    return Accessibility::retrieveAutoreleasedValueFromMainThread<id>([textMarker = context.textMarker, protectedSelf = retainPtr(wrapper)] () -> RetainPtr<id> {
        RefPtr<AXCoreObject> backingObject = protectedSelf.get().axBackingObject;
        if (!backingObject)
            return nil;
        return AXTextMarkerRange { backingObject->styleRangeForPosition(AXTextMarker { textMarker.get() }) }.platformData().bridgingAutorelease();
    });
}

static id handleLengthForTextMarkerRangeAttribute(WebAccessibilityObjectWrapper* wrapper, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if (!isMainThread()) {
        AXTextMarkerRange range = { context.textMarkerRange };
        return @(range.length());
    }

    RefPtr<AXCoreObject> backingObject = wrapper.axBackingObject;
    if (!backingObject)
        return @(0);

    AXTextMarkerRange markerRange { context.textMarkerRange };
    auto range = markerRange.simpleRange();
    return @(range ? AXObjectCache::lengthForRange(*range) : 0);
}

static id handleIntersectTextMarkerRangesAttribute(WebAccessibilityObjectWrapper*, AXCoreObject&, const ParameterizedAttributeContext& context)
{
    if ([context.array count] < 2
        || !AXObjectIsTextMarkerRange([context.array objectAtIndex:0])
        || !AXObjectIsTextMarkerRange([context.array objectAtIndex:1]))
        return nil;

    auto range1 = AXTextMarkerRange { (AXTextMarkerRangeRef)[context.array objectAtIndex:0] };
    auto range2 = AXTextMarkerRange { (AXTextMarkerRangeRef)[context.array objectAtIndex:1] };
    auto intersection = range1.intersectionWith(range2);
    return intersection ? (*intersection).platformData().bridgingAutorelease() : nil;
}

static id handleCellForColumnAndRowParameterizedAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    if (!context.array || [context.array count] != 2)
        return nil;
    RefPtr cell = backingObject.cellForColumnAndRow([[context.array objectAtIndex:0] unsignedIntValue], [[context.array objectAtIndex:1] unsignedIntValue]);
    return cell ? protect(cell->wrapper()).autorelease() : nil;
}

#if !ENABLE(ACCESSIBILITY_LOCAL_FRAME)
static id handleConvertRelativeFrameParameterizedAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    RefPtr parent = backingObject.parentObject();
    return parent ? [NSValue valueWithRect:parent->convertFrameToSpace(FloatRect(context.rect), AccessibilityConversionSpace::Page)] : nil;
}
#endif

static id handleImageDataParameterizedAttribute(WebAccessibilityObjectWrapper*, AXCoreObject& backingObject, const ParameterizedAttributeContext& context)
{
    if (!backingObject.isImage())
        return nil;

    auto parameters = imageDataParametersFromDictionary(context.dictionary.get());
    auto buffer = parameters ? backingObject.imageData(*parameters) : nullptr;
    if (!buffer)
        return nil;

    auto span = buffer->span();
    return [NSData dataWithBytes:span.data() length:span.size()];
}

static MemoryCompactLookupOnlyRobinHoodHashMap<String, ParameterizedAttributeHandlerEntry> createParameterizedAttributeHandlerMap()
{
    struct ParameterizedAttributeMapping {
        RetainPtr<NSString> name;
        ParameterizedAttributeHandlerEntry entry;
    };

    static NeverDestroyed mappings = WTF::toArray<ParameterizedAttributeMapping>({
        { NSAccessibilityUIElementsForSearchPredicateParameterizedAttribute, { handleUIElementsForSearchPredicateAttribute } },
        { NSAccessibilityUIElementForTextMarkerAttribute, { handleUIElementForTextMarkerAttribute } },
        { NSAccessibilityTextMarkerRangeForUIElementAttribute, { handleTextMarkerRangeForUIElementAttribute } },
        { NSAccessibilityTextMarkerRangeForTextMarkersAttribute, { handleTextMarkerRangeForTextMarkersAttribute } },
        { NSAccessibilityTextMarkerRangeForUnorderedTextMarkersAttribute, { handleTextMarkerRangeForTextMarkersAttribute } },
        { bridge_cast(kAXAttributedStringForRangeParameterizedAttribute), { handleParamAttributedStringForRangeAttribute, ParameterizedAttributePrecondition::IsTextControl } },
        { bridge_cast(kAXLineForIndexParameterizedAttribute), { handleParamLineForIndexAttribute, ParameterizedAttributePrecondition::IsTextControl } },
        { bridge_cast(kAXRangeForLineParameterizedAttribute), { handleParamRangeForLineAttribute, ParameterizedAttributePrecondition::IsTextControl } },
        { bridge_cast(kAXRangeForPositionParameterizedAttribute), { handleParamRangeForPositionAttribute, ParameterizedAttributePrecondition::IsTextControl } },
        { bridge_cast(kAXRangeForIndexParameterizedAttribute), { handleParamRangeForIndexAttribute, ParameterizedAttributePrecondition::IsTextControl } },
        { bridge_cast(kAXRTFForRangeParameterizedAttribute), { handleParamRTFForRangeAttribute, ParameterizedAttributePrecondition::IsTextControl } },
        { bridge_cast(kAXStyleRangeForIndexParameterizedAttribute), { handleParamStyleRangeForIndexAttribute, ParameterizedAttributePrecondition::IsTextControl } },
        { NSAccessibilityAttributedStringForTextMarkerRangeAttribute, { handleAttributedStringForTextMarkerRangeAttribute } },
        { NSAccessibilitySelectTextWithCriteriaParameterizedAttribute, { handleSelectTextWithCriteriaAttribute } },
        { NSAccessibilitySearchTextWithCriteriaParameterizedAttribute, { handleSearchTextWithCriteriaAttribute } },
        { NSAccessibilityTextOperationParameterizedAttribute, { handleTextOperationAttribute } },
        { NSAccessibilityRangesForSearchPredicateParameterizedAttribute, { handleRangesForSearchPredicateAttribute } },
        { NSAccessibilityEndTextMarkerForBoundsAttribute, { handleEndTextMarkerForBoundsAttribute } },
        { NSAccessibilityStartTextMarkerForBoundsAttribute, { handleStartTextMarkerForBoundsAttribute } },
        { NSAccessibilityLineTextMarkerRangeForTextMarkerAttribute, { handleLineTextMarkerRangeForTextMarkerAttribute } },
        { NSAccessibilityMisspellingTextMarkerRangeAttribute, { handleMisspellingTextMarkerRangeAttribute } },
        { NSAccessibilityTextMarkerIsValidAttribute, { handleTextMarkerIsValidAttribute } },
        { NSAccessibilityIndexForTextMarkerAttribute, { handleIndexForTextMarkerAttribute } },
        { NSAccessibilityReplaceRangeWithTextParameterizedAttribute, { handleReplaceRangeWithTextAttribute } },
        { NSAccessibilityRelativeIndexForTextMarkerAttribute, { handleRelativeIndexForTextMarkerAttribute } },
        { NSAccessibilityTextMarkerForRelativeIndexAttribute, { handleTextMarkerForRelativeIndexAttribute } },
        { NSAccessibilityTextMarkerForIndexAttribute, { handleTextMarkerForIndexAttribute } },
        { NSAccessibilityLineForTextMarkerAttribute, { handleLineForTextMarkerAttribute } },
        { NSAccessibilityTextMarkerRangeForLineAttribute, { handleTextMarkerRangeForLineAttribute } },
        { NSAccessibilityStringForTextMarkerRangeAttribute, { handleStringForTextMarkerRangeAttribute } },
        { NSAccessibilityTextMarkerForPositionAttribute, { handleTextMarkerForPositionAttribute } },
        { NSAccessibilityBoundsForTextMarkerRangeAttribute, { handleBoundsForTextMarkerRangeAttribute } },
        { NSAccessibilityBoundsForRangeParameterizedAttribute, { handleBoundsForRangeParameterizedAttribute } },
        { NSAccessibilityStringForRangeParameterizedAttribute, { handleStringForRangeParameterizedAttribute } },
        { NSAccessibilityAttributedStringForTextMarkerRangeWithOptionsAttribute, { handleAttributedStringForTextMarkerRangeWithOptionsAttribute } },
        { NSAccessibilityNextTextMarkerForTextMarkerAttribute, { handleNextTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityPreviousTextMarkerForTextMarkerAttribute, { handlePreviousTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityLeftWordTextMarkerRangeForTextMarkerAttribute, { handleLeftWordTextMarkerRangeForTextMarkerAttribute } },
        { NSAccessibilityRightWordTextMarkerRangeForTextMarkerAttribute, { handleRightWordTextMarkerRangeForTextMarkerAttribute } },
        { NSAccessibilityLeftLineTextMarkerRangeForTextMarkerAttribute, { handleLeftLineTextMarkerRangeForTextMarkerAttribute } },
        { NSAccessibilityRightLineTextMarkerRangeForTextMarkerAttribute, { handleRightLineTextMarkerRangeForTextMarkerAttribute } },
        { NSAccessibilitySentenceTextMarkerRangeForTextMarkerAttribute, { handleSentenceTextMarkerRangeForTextMarkerAttribute } },
        { NSAccessibilityParagraphTextMarkerRangeForTextMarkerAttribute, { handleParagraphTextMarkerRangeForTextMarkerAttribute } },
        { NSAccessibilityNextWordEndTextMarkerForTextMarkerAttribute, { handleNextWordEndTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityPreviousWordStartTextMarkerForTextMarkerAttribute, { handlePreviousWordStartTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityNextLineEndTextMarkerForTextMarkerAttribute, { handleNextLineEndTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityPreviousLineStartTextMarkerForTextMarkerAttribute, { handlePreviousLineStartTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityNextSentenceEndTextMarkerForTextMarkerAttribute, { handleNextSentenceEndTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityPreviousSentenceStartTextMarkerForTextMarkerAttribute, { handlePreviousSentenceStartTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityNextParagraphEndTextMarkerForTextMarkerAttribute, { handleNextParagraphEndTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityPreviousParagraphStartTextMarkerForTextMarkerAttribute, { handlePreviousParagraphStartTextMarkerForTextMarkerAttribute } },
        { NSAccessibilityStyleTextMarkerRangeForTextMarkerAttribute, { handleStyleTextMarkerRangeForTextMarkerAttribute } },
        { NSAccessibilityLengthForTextMarkerRangeAttribute, { handleLengthForTextMarkerRangeAttribute } },
        { NSAccessibilityIntersectTextMarkerRangesAttribute, { handleIntersectTextMarkerRangesAttribute } },
        { NSAccessibilityCellForColumnAndRowParameterizedAttribute, { handleCellForColumnAndRowParameterizedAttribute, ParameterizedAttributePrecondition::IsExposableTable } },
#if !ENABLE(ACCESSIBILITY_LOCAL_FRAME)
        { NSAccessibilityConvertRelativeFrameParameterizedAttribute, { handleConvertRelativeFrameParameterizedAttribute } },
#endif
        { NSAccessibilityImageDataParameterizedAttribute, { handleImageDataParameterizedAttribute } },
    });

    MemoryCompactLookupOnlyRobinHoodHashMap<String, ParameterizedAttributeHandlerEntry> map;
    for (auto& mapping : mappings.get())
        map.add(String(mapping.name), mapping.entry);
    return map;
}

static bool checkParameterizedAttributePrecondition(AXCoreObject& backingObject, ParameterizedAttributePrecondition precondition)
{
    switch (precondition) {
    case ParameterizedAttributePrecondition::None:
        return true;
    case ParameterizedAttributePrecondition::IsTextControl:
        return backingObject.isTextControl();
    case ParameterizedAttributePrecondition::IsExposableTable:
        return backingObject.isExposableTable();
    }
    AX_ASSERT_NOT_REACHED();
    return true;
}

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (id)accessibilityAttributeValue:(NSString*)attribute forParameter:(id)parameter
{
    AXTRACE(makeString("WebAccessibilityObjectWrapper accessibilityAttributeValue:"_s, String(attribute)));
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return nil;

    // Basic parameter validation.
    if (!attribute || !parameter)
        return nil;

    if (RetainPtr paragraphElement = dynamic_objc_cast<WebAccessibilityPreformattedParagraph>(parameter)) {
        if ([attribute isEqualToString:NSAccessibilityTextMarkerRangeForUIElementAttribute])
            return [paragraphElement textMarkerRange].platformData().bridgingAutorelease();
        parameter = [paragraphElement paragraphContainer];
        if (!parameter)
            return nil;
    }

    ParameterizedAttributeContext context;

    // common parameter type check/casting. Nil checks in handlers catch wrong type case.
    // NOTE: This assumes nil is not a valid parameter, because it is indistinguishable from
    // a parameter of the wrong type.
    if (AXObjectIsTextMarker(parameter))
        context.textMarker = (AXTextMarkerRef)parameter;
    else if (AXObjectIsTextMarkerRange(parameter))
        context.textMarkerRange = (AXTextMarkerRangeRef)parameter;
    else if ([parameter isKindOfClass:[WebAccessibilityObjectWrapper class]]) {
        context.uiElement = [(WebAccessibilityObjectWrapper*)parameter axBackingObject];
        // The parameter wrapper object has lost its AX object since being given to the client, so bail early.
        if (!context.uiElement)
            return nil;
    } else if ([parameter isKindOfClass:[NSNumber class]])
        context.number = parameter;
    else if ([parameter isKindOfClass:[NSArray class]])
        context.array = parameter;
    else if ([parameter isKindOfClass:[NSDictionary class]])
        context.dictionary = parameter;
    else if ([parameter isKindOfClass:[NSValue class]] && nsValueHasObjCType<NSPoint>((NSValue*)parameter)) {
        context.pointSet = true;
        context.point = [(NSValue*)parameter pointValue];
    } else if ([parameter isKindOfClass:[NSValue class]] && nsValueHasObjCType<NSRange>((NSValue*)parameter)) {
        context.rangeSet = true;
        context.range = [(NSValue*)parameter rangeValue];
    } else if ([parameter isKindOfClass:[NSValue class]] && nsValueHasObjCType<NSRect>((NSValue*)parameter))
        context.rect = [(NSValue*)parameter rectValue];
    else {
        // Attribute type is not supported. Allow super to handle.
        return [super accessibilityAttributeValue:attribute forParameter:parameter];
    }

    static NeverDestroyed handlerMap = createParameterizedAttributeHandlerMap();

    auto iterator = handlerMap.get().find(String(attribute));
    if (iterator != handlerMap.get().end()) {
        const auto& entry = iterator->value;
        if (checkParameterizedAttributePrecondition(*backingObject, entry.precondition))
            return entry.handler(self, *backingObject, context);
    }

    if (AXObjectCache::clientIsInTestMode()) {
        if (RetainPtr<id> value = [self parameterizedAttributeValueForTesting:attribute parameter:parameter backingObject:backingObject])
            return value.autorelease();
    }

    // There are some parameters that super handles that are not explicitly returned by the list of the element's attributes.
    // In that case it must be passed to super.
    return [super accessibilityAttributeValue:attribute forParameter:parameter];
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

- (BOOL)accessibilitySupportsOverriddenAttributes
{
    return YES;
}

// accessibilityShouldUseUniqueId is an AppKit method we override so that
// objects will be given a unique ID, and therefore allow AppKit to know when they
// become obsolete (e.g. when the user navigates to a new web page, making this one
// unrendered but not deallocated because it is in the back/forward cache).
// It is important to call NSAccessibilityUnregisterUniqueIdForUIElement in the
// appropriate place (e.g. dealloc) to remove these non-retained references from
// AppKit's id mapping tables. We do this in detach by calling unregisterUniqueIdForUIElement.
//
// Registering an object is also required for observing notifications. Only registered objects can be observed.
- (BOOL)accessibilityShouldUseUniqueId
{
    // All AX object wrappers should use unique ID's because it's faster within AppKit to look them up.
    return YES;
}

// API that AppKit uses for faster access
- (NSUInteger)accessibilityIndexOfChild:(id)targetChild
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return NSNotFound;

    // Tree objects return their rows as their children. We can use the original method
    // here, because we won't gain any speed up.
    if (backingObject->isTree())
        return [super accessibilityIndexOfChild:targetChild];

    if ([targetChild isKindOfClass:[WebAccessibilityPreformattedParagraph class]])
        return [[self preformattedParagraphElements] indexOfObject:targetChild];

    AXCoreObject::AccessibilityChildrenVector computedChildren;
    const AXCoreObject::AccessibilityChildrenVector* childrenPointer = nullptr;
    std::optional hasCrossFrameChild = backingObject->cachedHasCrossFrameChild();
    if (hasCrossFrameChild && !*hasCrossFrameChild) {
        // Cheaply known to have no cross-frame child, so we can directly use
        // the cached children.
        childrenPointer = backingObject->cachedStitchedUnignoredChildren();
        if (!childrenPointer) {
            computedChildren = backingObject->stitchedUnignoredChildren();
            childrenPointer = &computedChildren;
        }
    } else {
        // There is a cross-frame child (or we can't tell cheaply), so take the slow path.
        computedChildren = backingObject->crossFrameUnignoredChildren();
        childrenPointer = &computedChildren;
    }
    const auto& children = *childrenPointer;

    if (!children.size()) {
        if (RetainPtr widgetChildren = renderWidgetChildren(*backingObject))
            return [widgetChildren.get() indexOfObject:targetChild];
#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
        if (backingObject->isModel())
            return backingObject->modelElementChildren().children.find(targetChild);
#endif
    }

    size_t childCount = children.size();
    for (size_t i = 0; i < childCount; i++) {
        Ref child = children[i];
        RetainPtr childWrapper = child->wrapper();
        if (childWrapper == targetChild || (child->isAttachment() && [childWrapper attachmentView] == targetChild)
            || (child->isRemoteFrame() && child->remoteFramePlatformElement() == targetChild)) {
            return i;
        }
    }
    return NSNotFound;
}

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
- (NSUInteger)accessibilityArrayAttributeCount:(NSString *)attribute
{
    AXTRACE(makeString("WebAccessibilityObjectWrapper accessibilityArrayAttributeCount:"_s, String(attribute)));

    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return 0;

    if ([attribute isEqualToString:NSAccessibilityChildrenAttribute] || [attribute isEqualToString:NSAccessibilityChildrenInNavigationOrderAttribute]) {
        // Tree items object returns a different set of children than those that are in children()
        // because an AXOutline (the mac role is becomes) has some odd stipulations.
        if (backingObject->isTree() || backingObject->isTreeItem() || backingObject->isRemoteFrame())
            return [protect(children(*backingObject)) count];

        if (backingObject->isStaticText()) {
            if (NSUInteger paragraphCount = [[self preformattedParagraphElements] count])
                return paragraphCount;
        }

        // FIXME: this is duplicating the logic in children(AXCoreObject&) so it should be reworked.
        size_t childrenSize = backingObject->crossFrameUnignoredChildrenCount();
        if (!childrenSize) {
#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
            if (backingObject->isModel())
                return backingObject->modelElementChildren().children.size();
#endif
            if (RetainPtr widgetChildren = renderWidgetChildren(*backingObject))
                return [widgetChildren.get() count];
        }
        return childrenSize;
    }

    return [super accessibilityArrayAttributeCount:attribute];
}
ALLOW_DEPRECATED_DECLARATIONS_END

// Implement this for performance reasons, as the default AppKit implementation will iterate upwards
// until it finds something that responds to this method.
- (pid_t)accessibilityPresenterProcessIdentifier
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    return backingObject ? backingObject->processID() : 0;
}

- (NSArray *)accessibilityArrayAttributeValues:(NSString *)attribute index:(NSUInteger)index maxCount:(NSUInteger)maxCount
{
    AXTRACE(makeString("WebAccessibilityObjectWrapper accessibilityArrayAttributeValue:"_s, String(attribute)));

    if ([attribute isEqualToString:NSAccessibilityChildrenAttribute])
        return [self _accessibilityChildrenFromIndex:index maxCount:maxCount returnPlatformElements:YES];

    return [super accessibilityArrayAttributeValues:attribute index:index maxCount:maxCount];
}

- (NSArray *)_accessibilityChildrenFromIndex:(NSUInteger)index maxCount:(NSUInteger)maxCount returnPlatformElements:(BOOL)returnPlatformElements
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return nil;

    if (backingObject->isTree() || backingObject->isTreeItem()) {
        // Tree objects return their rows as their children & tree items return their contents sans rows.
        // We can use the original method in this case.
        return [super accessibilityArrayAttributeValues:NSAccessibilityChildrenAttribute index:index maxCount:maxCount];
    }

    if (backingObject->isStaticText()) {
        if (RetainPtr paragraphElements = [self preformattedParagraphElements]) {
            if (index >= [paragraphElements count])
                return nil;
            return [paragraphElements subarrayWithRange:NSMakeRange(index, std::min<NSUInteger>(maxCount, [paragraphElements count] - index))];
        }
    }

    auto childrenInRange = backingObject->crossFrameUnignoredChildrenInRange(index, maxCount);
    if (childrenInRange.isEmpty()) {
        if (index > 0)
            return nil;
        // No regular or cross-frame children. Fall back to special cases (model element, render widget).
        AXCoreObject::AccessibilityChildrenVector emptyChildren;
        RetainPtr<NSArray> children = transformSpecialChildrenCases(*backingObject, emptyChildren);
        if (!children)
            return nil;
        NSUInteger specialCount = [children count];
        NSUInteger arrayLength = std::min(specialCount, maxCount);
        return [children subarrayWithRange:NSMakeRange(0, arrayLength)];
    }

    NSMutableArray *subarray = [NSMutableArray arrayWithCapacity:childrenInRange.size()];
    for (auto& child : borrow(childrenInRange)) {
        RetainPtr<WebAccessibilityObjectWrapper> wrapper = child->wrapper();
        if (!wrapper)
            continue;

        // The attachment view should be returned, otherwise AX palindrome errors occur.
        RetainPtr<id> attachmentView;
        if (child->isAttachment())
            attachmentView = [wrapper attachmentView];
        else if (child->isRemoteFrame() && returnPlatformElements)
            attachmentView = child->remoteFramePlatformElement();

        [subarray addObject:attachmentView ? attachmentView.get() : (id)wrapper.get()];
    }

    return subarray;
}

- (NSArray<NSAccessibilityCustomAction *> *)accessibilityCustomActions
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    if (!backingObject)
        return nil;

    auto actionsData = [self baseAccessibilityCustomActionsData];
    if (actionsData.isEmpty())
        return nil;

    RetainPtr<NSMutableArray<NSAccessibilityCustomAction *>> actions = adoptNS([[NSMutableArray alloc] init]);
    for (auto& actionData : borrow(actionsData)) {
        auto treeID = actionData.treeID;
        auto targetID = actionData.targetID;
        RetainPtr action = adoptNS([[NSAccessibilityCustomAction alloc] initWithName:actionData.name.createNSString() handler:^BOOL {
            return Accessibility::performCustomActionPress(treeID, targetID);
        }]);
        [actions addObject:action.get()];
    }

    return actions.autorelease();
}

- (NSString *)debugDescription
{
    RefPtr<AXCoreObject> backingObject = self.updateObjectBackingStore;
    return debugDescriptionFrom(backingObject.get()).createNSString().autorelease();
}
@end

#endif // PLATFORM(MAC)
