/*
 * Copyright (C) 2008, 2015 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "WebAccessibilityObjectWrapperIOS.h"

#if PLATFORM(IOS_FAMILY)

#import "AXAttributeCacheScope.h"
#import "AXLogger.h"
#import "AXLoggerBase.h"
#import "AXNotifications.h"
#import "AXObjectCacheInlines.h"
#import "AXSearchManager.h"
#import "AXUtilities.h"
#import "AccessibilityObjectInlines.h"
#import "AccessibilityRenderObject.h"
#import "AccessibilityScrollView.h"
#import "Chrome.h"
#import "ChromeClient.h"
#import "CocoaAccessibilityConstants.h"
#import "ContainerNodeInlines.h"
#import "FontCascade.h"
#import "FrameDestructionObserverInlines.h"
#import "FrameSelection.h"
#import "HTMLFrameOwnerElement.h"
#import "HTMLInputElement.h"
#import "HTMLNames.h"
#import "HTMLSelectElement.h"
#import "HTMLTextAreaElement.h"
#import "HitTestResult.h"
#import "IntRect.h"
#import "LocalFrame.h"
#import "LocalFrameInlines.h"
#import "LocalFrameView.h"
#import "LocalizedStrings.h"
#import "Page.h"
#import "Range.h"
#import "RenderObjectDocument.h"
#import "RenderView.h"
#import "SVGElementInlines.h"
#import "SVGNames.h"
#import "SelectPopoverElement.h"
#import "SelectionGeometry.h"
#import "Settings.h"
#import "SimpleRange.h"
#import "TextIterator.h"
#import "TextNodeTraversal.h"
#import "VisiblePosition.h"
#import "VisibleUnits.h"
#import "WAKScrollView.h"
#import "WAKWindow.h"
#import "WebCoreThread.h"
#import <CoreText/CoreText.h>
#import <pal/cocoa/SPIConstants.h>
#import <wtf/Borrow.h>
#import <wtf/HashFunctions.h>
#import <wtf/IterationStatus.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/SoftLinking.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>

#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
#import "ModelPlayerAccessibilityChildren.h"
#endif

#if ENABLE(SPATIAL_IMAGE_CONTROLS)
#import "HTMLImageElement.h"
#import "SpatialImageControls.h"
#endif

#import <pal/ios/UIKitSoftLink.h>

@interface NSObject (AccessibilityPrivate)
- (void)_accessibilityUnregister;
- (NSString *)accessibilityLabel;
- (NSString *)accessibilityValue;
- (BOOL)isAccessibilityElement;
- (NSInteger)accessibilityElementCount;
- (id)accessibilityElementAtIndex:(NSInteger)index;
- (NSInteger)indexOfAccessibilityElement:(id)element;
- (NSArray *)accessibilityElements;
@end

@interface WebAccessibilityObjectWrapper (AccessibilityPrivate)
- (id)accessibilityContainer;
- (void)setAccessibilityLabel:(NSString *)label;
- (void)setAccessibilityValue:(NSString *)value;
- (BOOL)containsUnnaturallySegmentedChildren;
- (RefPtr<WebCore::AXCoreObject>)_headingInSegmentedLink;
- (NSInteger)positionForTextMarker:(id)marker;
@end

using namespace WebCore;
using namespace HTMLNames;

// True if |object| has a descendant other than the containers of a frame (such as an <object> showing an SVG).
static bool hasNonFrameContent(AXCoreObject& object)
{
    return Accessibility::findUnignoredDescendant(object, /* includeSelf */ false, [](auto& descendant) {
        switch (descendant.role()) {
        case AccessibilityRole::Generic:
        case AccessibilityRole::Group:
            return !descendant.descriptionAttributeValue().isEmpty();
        case AccessibilityRole::FrameHost:
        case AccessibilityRole::LocalFrame:
        case AccessibilityRole::ScrollArea:
        case AccessibilityRole::WebArea:
            return false;
        default:
            return true;
        }
    });
}

static AccessibilityObjectWrapper* AccessibilityUnignoredAncestor(AccessibilityObjectWrapper *wrapper)
{
    RetainPtr currentWrapper = wrapper;
    while (currentWrapper && ![currentWrapper isAccessibilityElement]) {
        RefPtr<AXCoreObject> object = [currentWrapper axBackingObject];
        if (!object)
            break;

        if ([currentWrapper isAttachment] && ![[currentWrapper attachmentView] accessibilityIsIgnored])
            break;

        RefPtr<AXCoreObject> parentObject = object->parentObjectUnignored();
        if (!parentObject)
            break;

        currentWrapper = parentObject->wrapper();
    }
    return currentWrapper.autorelease();
}

#pragma mark Accessibility Text Marker

@implementation WebAccessibilityTextMarker

- (id)initWithTextMarker:(const TextMarkerData *)data cache:(AXObjectCache*)cache
{
    if (!(self = [super init]))
        return nil;

    _cache = cache;
    _textMarkerData = *data;
    return self;
}

- (id)initWithData:(NSData *)data cache:(AXObjectCache*)cache
{
    if (!(self = [super init]))
        return nil;

    _cache = cache;
    [data getBytes:&_textMarkerData length:sizeof(_textMarkerData)];

    return self;
}

// This is needed for external clients to be able to create a text marker without having a pointer to the cache.
- (id)initWithData:(NSData *)data accessibilityObject:(AccessibilityObjectWrapper *)wrapper
{
    RefPtr<AccessibilityObject> axObject = wrapper.axBackingObject;
    if (!axObject)
        return nil;

    return [self initWithData:data cache:protect(axObject->axObjectCache())];
}

+ (WebAccessibilityTextMarker *)textMarkerWithVisiblePosition:(VisiblePosition&)visiblePos cache:(AXObjectCache*)cache
{
    auto textMarkerData = cache->textMarkerDataForVisiblePosition(visiblePos);
    if (!textMarkerData)
        return nil;
    return adoptNS([[WebAccessibilityTextMarker alloc] initWithTextMarker:&textMarkerData.value() cache:cache]).autorelease();
}

+ (WebAccessibilityTextMarker *)textMarkerWithCharacterOffset:(CharacterOffset&)characterOffset cache:(AXObjectCache*)cache
{
    if (!cache || characterOffset.isNull())
        return nil;

    auto textMarkerData = cache->textMarkerDataForCharacterOffset(characterOffset);
    if (!textMarkerData.objectID && !textMarkerData.isRedacted)
        return nil;
    return adoptNS([[WebAccessibilityTextMarker alloc] initWithTextMarker:&textMarkerData cache:cache]).autorelease();
}

+ (WebAccessibilityTextMarker *)startOrEndTextMarkerForRange:(const std::optional<SimpleRange>&)range isStart:(BOOL)isStart cache:(AXObjectCache*)cache
{
    if (!cache || !range)
        return nil;

    auto textMarkerData = cache->startOrEndTextMarkerDataForRange(*range, isStart);
    if (!textMarkerData.objectID)
        return nil;
    return adoptNS([[WebAccessibilityTextMarker alloc] initWithTextMarker:&textMarkerData cache:cache]).autorelease();
}

- (NSData *)dataRepresentation
{
    return [NSData dataWithBytes:&_textMarkerData length:sizeof(_textMarkerData)];
}

- (VisiblePosition)visiblePosition
{
    return protect(_cache)->visiblePositionForTextMarkerData(_textMarkerData);
}

- (CharacterOffset)characterOffset
{
    return protect(_cache)->characterOffsetForTextMarkerData(_textMarkerData);
}

- (BOOL)isIgnored
{
    return _textMarkerData.isRedacted;
}

- (RefPtr<AccessibilityObject>)accessibilityObject
{
    return protect(_cache)->objectForTextMarkerData(_textMarkerData);
}

- (NSString *)description
{
    return [NSString stringWithFormat:@"[AXTextMarker %p] = objectID: %d offset: %d", self, _textMarkerData.objectID, _textMarkerData.offset];
}

- (TextMarkerData)textMarkerData
{
    return _textMarkerData;
}

@end

@implementation WebAccessibilityObjectWrapper

- (id)initWithAccessibilityObject:(AccessibilityObject&)axObject
{
    self = [super initWithAccessibilityObject:axObject];
    if (!self)
        return nil;

    // Initialize to a sentinel value.
    m_accessibilityTraitsFromAncestor = ULLONG_MAX;
    m_isAccessibilityElement = IsAccessibilityElement::Unknown;

    return self;
}

- (WebCore::AccessibilityObject *)axBackingObject
{
    return m_axObject.get();
}

- (NSArray *)accessibilityFormValidationFields
{
    return m_formValidationFields.get();
}

- (void)_setAccessibilityFormValidationFields:(NSArray *)fields
{
    m_formValidationFields = fields;
}

- (void)detach
{
    // rdar://8798960 Make sure the object is gone early, so that anything _accessibilityUnregister
    // does can't call back into the render tree.
    [super detach];
    m_formValidationFields = nil;

    if ([self respondsToSelector:@selector(_accessibilityUnregister)])
        [self _accessibilityUnregister];

#if ENABLE(SPATIAL_IMAGE_CONTROLS)
    m_cachedMockImageElement = nil;
#endif
}

#if ENABLE(SPATIAL_IMAGE_CONTROLS)
- (id)mockImageElement
{
    if (m_cachedMockImageElement)
        return m_cachedMockImageElement.get();

    auto mockElement = adoptNS([PAL::allocUIAccessibilityElementInstance() initWithAccessibilityContainer:self]);
    [mockElement setAccessibilityLabel:[self accessibilityLabel]];
    [mockElement setAccessibilityFrame:[self accessibilityFrame]];
    [mockElement setAccessibilityTraits:[self accessibilityTraits]];
    [mockElement setAccessibilityHint:[self accessibilityHint]];

    m_cachedMockImageElement = mockElement;
    return m_cachedMockImageElement.get();
}

- (BOOL)hasImageControls
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject || !backingObject->isImage())
        return NO;

    RefPtr imageElement = dynamicDowncast<HTMLImageElement>(backingObject->node());
    return imageElement && SpatialImageControls::hasSpatialImageControls(*imageElement);
}
#endif

- (void)dealloc
{
    // We should have been detached before deallocated.
    AX_ASSERT(!self.axBackingObject);
    [super dealloc];
}

// These are here so that we don't have to import AXRuntime.
// The methods will be swizzled when the accessibility bundle is loaded.

- (uint64_t)_axLinkTrait { return (1 << 0); }
- (uint64_t)_axVisitedTrait { return (1 << 1); }
- (uint64_t)_axHeaderTrait { return (1 << 2); }
- (uint64_t)_axWebContentTrait { return (1 << 3); }
- (uint64_t)_axSecureTextFieldTrait { return (1 << 4); }
- (uint64_t)_axTextEntryTrait { return (1 << 5); }
- (uint64_t)_axHasTextCursorTrait { return (1 << 6); }
- (uint64_t)_axTextOperationsAvailableTrait { return (1 << 7); }
- (uint64_t)_axImageTrait { return (1 << 8); }
- (uint64_t)_axTabBarTrait { return (1 << 9); }
- (uint64_t)_axButtonTrait { return (1 << 10); }
- (uint64_t)_axToggleTrait { return (1 << 11); }
- (uint64_t)_axPopupButtonTrait { return (1 << 12); }
- (uint64_t)_axStaticTextTrait { return (1 << 13); }
- (uint64_t)_axAdjustableTrait { return (1 << 14); }
- (uint64_t)_axMenuItemTrait { return (1 << 15); }
- (uint64_t)_axSelectedTrait { return (1 << 16); }
- (uint64_t)_axNotEnabledTrait { return (1 << 17); }
- (uint64_t)_axRadioButtonTrait { return (1 << 18); }
- (uint64_t)_axSearchFieldTrait { return (1 << 19); }
- (uint64_t)_axTextAreaTrait { return (1 << 20); }
- (uint64_t)_axUpdatesFrequentlyTrait { return (1 << 21); }
- (uint64_t)_axReadOnlyTrait { return (1ULL << 51); }

- (NSString *)accessibilityDOMIdentifier
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->identifierAttribute().createNSString().autorelease();
}

- (BOOL)accessibilityCanFuzzyHitTest
{
    if (![self _prepareAccessibilityCall])
        return false;

    AccessibilityRole role = self.axBackingObject->role();
    // Elements that can be returned when performing fuzzy hit testing.
    switch (role) {
    case AccessibilityRole::Button:
    case AccessibilityRole::Checkbox:
    case AccessibilityRole::ColorWell:
    case AccessibilityRole::ComboBox:
    case AccessibilityRole::Heading:
    case AccessibilityRole::Image:
    case AccessibilityRole::Link:
    case AccessibilityRole::ListBox:
    case AccessibilityRole::ListBoxOption:
    case AccessibilityRole::MenuItem:
    case AccessibilityRole::MenuItemCheckbox:
    case AccessibilityRole::MenuItemRadio:
    case AccessibilityRole::PopUpButton:
    case AccessibilityRole::RadioButton:
    case AccessibilityRole::ScrollBar:
    case AccessibilityRole::SearchField:
    case AccessibilityRole::Slider:
    case AccessibilityRole::StaticText:
    case AccessibilityRole::Switch:
    case AccessibilityRole::Tab:
    case AccessibilityRole::TextField:
    case AccessibilityRole::ToggleButton:
        return !protect(self.axBackingObject)->isIgnored();
    default:
        return false;
    }
}

- (AccessibilityObjectWrapper *)accessibilityPostProcessHitTest:(CGPoint)point
{
    UNUSED_PARAM(point);
    // The UIKit accessibility wrapper will override this and perform the post process hit test.
    return nil;
}

- (id)accessibilityHitTest:(CGPoint)point
{
    if (![self _prepareAccessibilityCall])
        return nil;

    // Try a fuzzy hit test first to find an accessible element.
    RefPtr<AXCoreObject> axObject = nullptr;
    {
        AXAttributeCacheScope enableCache(protect(self.axBackingObject->axObjectCache()));
        axObject = protect(self.axBackingObject)->accessibilityHitTest(IntPoint(point));
    }

    if (!axObject)
        return nil;

    if (RetainPtr remoteElement = axObject->remoteFramePlatformElement())
        return remoteElement.autorelease();

    // If this is a good accessible object to return, no extra work is required.
    RetainPtr axObjectWrapper = axObject->wrapper();
    if ([axObjectWrapper accessibilityCanFuzzyHitTest])
        return AccessibilityUnignoredAncestor(axObjectWrapper);

    // Check to see if we can post-process this hit test to find a better candidate.
    AccessibilityObjectWrapper* wrapper = [axObjectWrapper accessibilityPostProcessHitTest:point];
    if (wrapper)
        return AccessibilityUnignoredAncestor(wrapper);

    // Fall back to default behavior.
    return AccessibilityUnignoredAncestor(axObjectWrapper);
}

- (void)enableAttributeCaching
{
    if (CheckedPtr cache = self.axBackingObject->axObjectCache())
        cache->startCachingComputedObjectAttributesUntilTreeMutates();
}

- (void)disableAttributeCaching
{
    if (CheckedPtr cache = self.axBackingObject->axObjectCache())
        cache->stopCachingComputedObjectAttributes();
}

// Visits this object's platform accessibility elements in order, stopping early if the visitor returns IterationStatus::Done.
// accessibilityElementAtIndex: and indexOfAccessibilityElement: are called once per child when an assistive technology walks
// a container by index, so they must not materialize the full element array on every call; doing so makes walking a container
// with thousands of children (e.g. a long list of links) quadratic in allocations and wrapper lookups, hanging the web process.
- (void)_forEachAccessibilityElement:(const Function<IterationStatus(id)>&)visitor
{
    RefPtr backingObject = [self axBackingObject];

#if ENABLE(SPATIAL_IMAGE_CONTROLS)
    if ([self hasImageControls]) {
        if (visitor([self mockImageElement]) == IterationStatus::Done)
            return;
    }
#endif

    for (const auto& child : backingObject->stitchedUnignoredChildren()) {
        // Base-select popovers are reparented from children of the select to siblings
        // of the select in the iOS accessibility tree. On iOS, isAccessibilityElement=YES
        // elements are treated as leaves — assistive technologies won't recurse into
        // their children. The select is an accessibility element, so without reparenting
        // the popover to be a sibling, its menu items are unreachable.
        if (is<SelectPopoverElement>(child->node()))
            continue;

        RetainPtr<id> element = child->wrapper();
        if (child->isRemoteFrame()) {
            if (RetainPtr platformRemoteFrame = child->remoteFramePlatformElement())
                element = platformRemoteFrame.get();
        } else if (child->isAttachment()) {
            if (id attachmentView = [element attachmentView])
                element = attachmentView;
        }

        if (!element)
            continue;

        if (visitor(element.get()) == IterationStatus::Done)
            return;

        // After adding a base-select to its parent's children, inject the popover as
        // a sibling based on the reasoning above.
        if (RefPtr select = dynamicDowncast<HTMLSelectElement>(child->node()); select && select->usesBaseAppearancePicker()) {
            if (RefPtr popover = select->pickerPopoverElement()) {
                CheckedPtr cache = downcast<AccessibilityObject>(child).axObjectCache();
                if (RefPtr axPopover = cache ? cache->getOrCreate(*popover) : nullptr) {
                    if (RetainPtr popoverWrapper = axPopover->wrapper()) {
                        if (visitor(popoverWrapper.get()) == IterationStatus::Done)
                            return;
                    }
                }
            }
        }
    }

#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
    if (self.axBackingObject->isModel()) {
        for (auto child : backingObject->modelElementChildren().children) {
            if (visitor(child.get()) == IterationStatus::Done)
                return;
        }
    }
#endif
}

- (NSArray *)accessibilityElements
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if ([self isAttachment]) {
        if (id attachmentView = [self attachmentView])
            return [attachmentView accessibilityElements];
    }

    RetainPtr elements = adoptNS([[NSMutableArray alloc] init]);
    [self _forEachAccessibilityElement:[&](id element) {
        [elements addObject:element];
        return IterationStatus::Continue;
    }];
    return elements.autorelease();
}

- (NSInteger)accessibilityElementCount
{
    if (![self _prepareAccessibilityCall])
        return 0;

    if ([self isAttachment]) {
        if (id attachmentView = [self attachmentView])
            return [attachmentView accessibilityElementCount];
    }

    NSInteger count = 0;
    [self _forEachAccessibilityElement:[&](id) {
        ++count;
        return IterationStatus::Continue;
    }];
    return count;
}

- (id)accessibilityElementAtIndex:(NSInteger)index
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if ([self isAttachment]) {
        if (id attachmentView = [self attachmentView])
            return [attachmentView accessibilityElementAtIndex:index];
    }

    if (index < 0)
        return nil;

    NSInteger currentIndex = 0;
    RetainPtr<id> result;
    [self _forEachAccessibilityElement:[&](id element) {
        if (currentIndex++ != index)
            return IterationStatus::Continue;
        result = element;
        return IterationStatus::Done;
    }];
    return result.autorelease();
}

- (NSInteger)indexOfAccessibilityElement:(id)element
{
    if (![self _prepareAccessibilityCall])
        return NSNotFound;

    if ([self isAttachment]) {
        if (id attachmentView = [self attachmentView])
            return [attachmentView indexOfAccessibilityElement:element];
    }

    NSInteger currentIndex = 0;
    NSInteger foundIndex = NSNotFound;
    [self _forEachAccessibilityElement:[&, element = RetainPtr<id> { element }](id candidate) {
        if ([candidate isEqual:element.get()]) {
            foundIndex = currentIndex;
            return IterationStatus::Done;
        }
        ++currentIndex;
        return IterationStatus::Continue;
    }];
    return foundIndex;
}

- (CGPathRef)_accessibilityPath
{
    if (![self _prepareAccessibilityCall])
        return NULL;

    RefPtr backingObject = [self axBackingObject];
    if (!backingObject->supportsPath())
        return NULL;

    Path path = backingObject->elementPath();
    if (path.isEmpty())
        return NULL;

    return [self convertPathToScreenSpace:path];
}

- (NSString *)_accessibilityWebRoleAsString
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return roleToString(self.axBackingObject->role()).createNSString().autorelease();
}

- (BOOL)accessibilityHasPopup
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->selfOrAncestorLinkHasPopup();
}

- (NSString *)accessibilityPopupValue
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->popupValueString().createNSString().autorelease();
}

- (BOOL)accessibilityIsInDescriptionListDefinition
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->isInDescriptionListDetail();
}

- (BOOL)accessibilityIsInDescriptionListTerm
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->isInDescriptionListTerm();
}

- (BOOL)_accessibilityIsInTableCell
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->isInCell();
}

- (BOOL)accessibilityIsAttributeSettable:(NSString *)attributeName
{
    if (![self _prepareAccessibilityCall])
        return NO;

    if ([attributeName isEqualToString:@"AXValue"])
        return protect(self.axBackingObject)->canSetValueAttribute();

    return NO;
}

- (BOOL)accessibilityIsRequired
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->isRequired();
}

- (NSString *)accessibilityLanguage
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->languageIncludingAncestors().createNSString().autorelease();
}

- (BOOL)accessibilityIsDialog
{
    if (![self _prepareAccessibilityCall])
        return NO;

    AccessibilityRole roleValue = self.axBackingObject->role();
    return roleValue == AccessibilityRole::ApplicationDialog || roleValue == AccessibilityRole::ApplicationAlertDialog;
}

using AccessibilityRoleSet = HashSet<AccessibilityRole, IntHash<AccessibilityRole>>;
static AccessibilityObjectWrapper *ancestorWithRole(const AXCoreObject& descendant, const AccessibilityRoleSet& roles)
{
    RefPtr ancestor = Accessibility::findAncestor(descendant, false, [&roles] (const auto& object) {
        return roles.contains(object.role());
    });
    return ancestor ? protect(ancestor->wrapper()).autorelease() : nil;
}

- (AccessibilityObjectWrapper *)_accessibilityTreeAncestor
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return ancestorWithRole(protect(*self.axBackingObject), { AccessibilityRole::Tree });
}

- (AccessibilityObjectWrapper *)_accessibilityDescriptionListAncestor
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return ancestorWithRole(protect(*self.axBackingObject), { AccessibilityRole::DescriptionList });
}

- (AccessibilityObjectWrapper *)_accessibilityListAncestor
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return ancestorWithRole(protect(*self.axBackingObject), { AccessibilityRole::List, AccessibilityRole::ListBox });
}

- (AccessibilityObjectWrapper *)_accessibilityArticleAncestor
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return ancestorWithRole(protect(*self.axBackingObject), { AccessibilityRole::DocumentArticle });
}

- (AccessibilityObjectWrapper *)_accessibilityLandmarkAncestor
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return ancestorWithRole(protect(*self.axBackingObject), {
        AccessibilityRole::LandmarkBanner,
        AccessibilityRole::LandmarkComplementary,
        AccessibilityRole::LandmarkContentInfo,
        AccessibilityRole::LandmarkDocRegion, // Maps to "region"
        AccessibilityRole::LandmarkMain,
        AccessibilityRole::LandmarkNavigation,
        AccessibilityRole::LandmarkRegion,
        AccessibilityRole::LandmarkSearch });
}

- (AccessibilityObjectWrapper *)_accessibilityTableAncestor
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return ancestorWithRole(protect(*self.axBackingObject), { AccessibilityRole::Table,
        AccessibilityRole::TreeGrid,
        AccessibilityRole::Grid });
}

- (AccessibilityObjectWrapper *)_accessibilityFieldsetAncestor
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr ancestor = Accessibility::findAncestor(protect(*self.axBackingObject).get(), false, [] (const auto& object) {
        return object.isFieldset();
    });
    return ancestor ? protect(ancestor->wrapper()).autorelease() : nil;
}

// FIXME: Switch to exposing BEAccessibilityContainerTypeFieldset directly in the wrapper via browserAccessibilityContainerType.
- (BOOL)accessibilityIsFieldset
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->isFieldset();
}

- (AccessibilityObjectWrapper *)_accessibilityFrameAncestor
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return ancestorWithRole(protect(*self.axBackingObject), { AccessibilityRole::WebArea });
}

// FIXME: This traversal should be entirely replaced by AXAncestorFlags.
- (uint64_t)_accessibilityTraitsFromAncestors
{
    uint64_t traits = 0;
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    bool hasLinkAncestor = false;

    // Trait information also needs to be gathered from the parents above the object.
    // The parentObject is needed instead of the unignoredParentObject, because a table might be ignored, but information still needs to be gathered from it.
    for (RefPtr parent = backingObject->parentObject(); parent; parent = parent->parentObject()) {
        auto parentRole = parent->role();
        if (parentRole == AccessibilityRole::WebArea)
            break;

        switch (parentRole) {
        case AccessibilityRole::Link:
            hasLinkAncestor = true;
            traits |= [self _axLinkTrait];
            if (parent->isVisitedLink())
                traits |= [self _axVisitedTrait];
            break;
        case AccessibilityRole::Heading:
            traits |= [self _axHeaderTrait];
            break;
        case AccessibilityRole::Cell:
        case AccessibilityRole::GridCell:
            if (parent->isSelected())
                traits |= [self _axSelectedTrait];
            break;
        case AccessibilityRole::Summary:
            traits |= [self _axButtonTrait];
            break;
        case AccessibilityRole::Button:
        case AccessibilityRole::ToggleButton:
            if (!hasLinkAncestor && (backingObject->isStaticText() || backingObject->isImage()))
                traits |= [self _axButtonTrait];
            break;
        default:
            break;
        }
    }

    return traits;
}

- (BOOL)accessibilityIsWebInteractiveVideo
{
    if (![self _prepareAccessibilityCall])
        return NO;

    if (self.axBackingObject->role() != AccessibilityRole::Video)
        return NO;

    // Convey the video object as interactive if auto-play is not enabled.
    RefPtr object = dynamicDowncast<AccessibilityRenderObject>(self.axBackingObject);
    return object && !object->isAutoplayEnabled();
}

- (NSString *)interactiveVideoDescription
{
    RefPtr object = dynamicDowncast<AccessibilityRenderObject>(self.axBackingObject);
    return object ? object->interactiveVideoDuration().createNSString().autorelease() : @"";
}

- (BOOL)accessibilityIsMediaPlaying
{
    if (![self _prepareAccessibilityCall])
        return NO;

    RefPtr object = dynamicDowncast<AccessibilityRenderObject>(self.axBackingObject);
    return object && object->isPlaying();
}

- (BOOL)accessibilityIsMediaMuted
{
    if (![self _prepareAccessibilityCall])
        return NO;

    RefPtr object = dynamicDowncast<AccessibilityRenderObject>(self.axBackingObject);
    return object && object->isMuted();
}

- (void)accessibilityToggleMuteForMedia
{
    if (![self _prepareAccessibilityCall])
        return;

    if (RefPtr object = dynamicDowncast<AccessibilityRenderObject>(self.axBackingObject))
        object->toggleMute();
}

- (void)accessibilityVideoEnterFullscreen
{
    if (![self _prepareAccessibilityCall])
        return;

    if (RefPtr object = dynamicDowncast<AccessibilityRenderObject>(self.axBackingObject))
        object->enterFullscreen();
}

- (uint64_t)_accessibilityTextEntryTraits
{
    uint64_t traits = [self _axTextEntryTrait];

    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (backingObject->isFocused())
        traits |= ([self _axHasTextCursorTrait] | [self _axTextOperationsAvailableTrait]);
    if (backingObject->isSecureField())
        traits |= [self _axSecureTextFieldTrait];

    switch (backingObject->role()) {
    case AccessibilityRole::SearchField:
        traits |= [self _axSearchFieldTrait];
        break;
    case AccessibilityRole::TextArea:
        traits |= [self _axTextAreaTrait];
        break;
    default:
        break;
    }

    return traits;
}

- (uint64_t)accessibilityTraits
{
    if (![self _prepareAccessibilityCall])
        return 0;

    RefPtr backingObject = [self axBackingObject];
    AccessibilityRole role = backingObject->role();
    uint64_t traits = [self _axWebContentTrait];
    switch (role) {
    case AccessibilityRole::Link:
        traits |= [self _axLinkTrait];
        if (backingObject->isVisitedLink())
            traits |= [self _axVisitedTrait];
        if ([self _headingInSegmentedLink])
            traits |= [self _axHeaderTrait];
        break;
    case AccessibilityRole::ComboBox: {
        auto* node = backingObject->node();
        RefPtr inputElement = dynamicDowncast<HTMLInputElement>(node);
        if ((inputElement && inputElement->isTextField()) || is<HTMLTextAreaElement>(node))
            traits |= [self _accessibilityTextEntryTraits];
        break;
    }
    case AccessibilityRole::TextField:
    case AccessibilityRole::SearchField:
    case AccessibilityRole::TextArea:
        traits |= [self _accessibilityTextEntryTraits];
        break;
    case AccessibilityRole::Image:
        traits |= [self _axImageTrait];
        break;
    case AccessibilityRole::TabList:
        traits |= [self _axTabBarTrait];
        break;
    case AccessibilityRole::Button:
        traits |= [self _axButtonTrait];
        if (backingObject->isPressed())
            traits |= [self _axToggleTrait];
        break;
    case AccessibilityRole::ColorWell:
    case AccessibilityRole::DateTime:
        // Color, date and time inputs are rendered as buttons that present a picker on iOS, so
        // they are pop-up buttons.
        traits |= [self _axPopupButtonTrait];
        break;
    case AccessibilityRole::PopUpButton:
        // A select presents a picker owned by the platform, so it is a pop-up button. Other pop-up
        // buttons that report an expanded state (popover and command invokers) are disclosure controls
        // rather than pickers, so expose those as plain buttons.
        if (!backingObject->isSelectElement() && backingObject->supportsExpanded())
            traits |= [self _axButtonTrait];
        else
            traits |= [self _axPopupButtonTrait];
        break;
    case AccessibilityRole::RadioButton:
        traits |= [self _axRadioButtonTrait] | [self _axToggleTrait];
        break;
    case AccessibilityRole::ToggleButton:
    case AccessibilityRole::Checkbox:
    case AccessibilityRole::Switch:
        traits |= ([self _axButtonTrait] | [self _axToggleTrait]);
        if (backingObject->supportsReadOnly() && backingObject->readOnlyValue() == "true"_s)
            traits |= [self _axReadOnlyTrait];
        break;
    case AccessibilityRole::Heading:
        traits |= [self _axHeaderTrait];
        break;
    case AccessibilityRole::StaticText:
        traits |= [self _axStaticTextTrait];
        break;
    case AccessibilityRole::Summary:
        traits |= [self _axButtonTrait];
        break;
    case AccessibilityRole::Slider:
    case AccessibilityRole::SpinButton:
        traits |= [self _axAdjustableTrait];
        break;
    case AccessibilityRole::MenuItem:
        // Menu items need _axButtonTrait so iOS Voice Control recognizes them
        // as actionable elements and generates numbered overlays for them.
        traits |= [self _axMenuItemTrait] | [self _axButtonTrait];
        break;
    case AccessibilityRole::MenuItemCheckbox:
    case AccessibilityRole::MenuItemRadio:
        traits |= ([self _axMenuItemTrait] | [self _axToggleTrait]);
        break;
    default:
        break;
    }

    if (backingObject->hasAttachmentTag())
        traits |= [self _axUpdatesFrequentlyTrait];

    if (backingObject->isSelected())
        traits |= [self _axSelectedTrait];
    else if (RefPtr treeItem = [self treeItemParentForObject:backingObject.get()]; treeItem && !backingObject->isControl() && treeItem->isSelected())
        traits |= [self _axSelectedTrait];

    if (!backingObject->isEnabled())
        traits |= [self _axNotEnabledTrait];

    // If the treeitem supports the checked state, then it should also be marked with toggle status.
    if ([self checkedStateObject])
        traits |= [self _axToggleTrait];

    if (m_accessibilityTraitsFromAncestor == ULLONG_MAX)
        m_accessibilityTraitsFromAncestor = [self _accessibilityTraitsFromAncestors];

    traits |= m_accessibilityTraitsFromAncestor;

    return traits;
}

- (BOOL)isSVGGroupElement
{
    // If an SVG group element has a title, it should be an accessible element on iOS.
    Node* node = self.axBackingObject->node();
    if (WebCore::elementName(node) == ElementName::SVG_g && [[self accessibilityLabel] length] > 0)
        return YES;

    return NO;
}

- (BOOL)isUnnamedShapeInSVGGroupElement
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!is<SVGElement>(backingObject->node()) || [[self accessibilityLabel] length])
        return NO;

    return !!Accessibility::findAncestor(*backingObject, false, [](const auto& ancestor) -> bool {
        if (ancestor.role() != AccessibilityRole::Group && ancestor.role() != AccessibilityRole::TreeItem)
            return false;
        return [protect(ancestor.wrapper()) isSVGGroupElement];
    });
}

- (BOOL)_isLabeledTextOnlyListItem
{
    RefPtr<AccessibilityObject> backingObject = self.axBackingObject;
    if (!backingObject || backingObject->role() != AccessibilityRole::ListItem)
        return NO;
    if (backingObject->getAttribute(aria_labelAttr).isEmpty() && backingObject->labeledByObjects().isEmpty())
        return NO;

    bool hasText = false;
    for (const auto& child : backingObject->unignoredChildren()) {
        if (child->role() == AccessibilityRole::ListMarker)
            continue;
        if (!child->isStaticText() && !(child->isGroup() && child->containsOnlyStaticText()))
            return NO;
        hasText = true;
    }
    return hasText;
}

- (BOOL)_isInLabeledTextOnlyListItem
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return NO;
    RefPtr listItem = Accessibility::findAncestor(*backingObject, false, [](const auto& ancestor) {
        return ancestor.role() == AccessibilityRole::ListItem;
    });
    return listItem && [protect(listItem->wrapper()) _isLabeledTextOnlyListItem];
}

- (BOOL)determineIsAccessibilityElement
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return false;

    // Honor when something explicitly makes this an element (super will contain that logic)
    if ([super isAccessibilityElement])
        return YES;

    backingObject->updateBackingStore();

    if (backingObject->isIgnored())
        return NO;

#if ENABLE(SPATIAL_IMAGE_CONTROLS)
    // Images with image controls should not be accessibility elements themselves
    // Instead, their accessibilityElements will contain a mock element plus the controls
    if ([self hasImageControls])
        return false;
#endif

    // Empty cells of a data table are still cells a user should be able to navigate to.
    if (backingObject->isExposedTableCell() && ![self accessibilityElementCount])
        return true;

    if ([self _isLabeledTextOnlyListItem])
        return true;

    if (backingObject->role() == AccessibilityRole::ListMarker && [self _isInLabeledTextOnlyListItem])
        return false;

    switch (backingObject->role()) {
    case AccessibilityRole::TextField:
    case AccessibilityRole::TextArea:
    case AccessibilityRole::PopUpButton:
    case AccessibilityRole::Checkbox:
    case AccessibilityRole::ColorWell:
    case AccessibilityRole::RadioButton:
    case AccessibilityRole::Slider:
    case AccessibilityRole::ProgressIndicator:
    case AccessibilityRole::Meter:
    case AccessibilityRole::MenuItem:
    case AccessibilityRole::MenuItemCheckbox:
    case AccessibilityRole::MenuItemRadio:
    case AccessibilityRole::DateTime:
    case AccessibilityRole::ImageMap:
    case AccessibilityRole::ListMarker:
    case AccessibilityRole::ListBoxOption:
    case AccessibilityRole::Tab:
    case AccessibilityRole::DocumentMath:
    case AccessibilityRole::HorizontalRule:
    case AccessibilityRole::SliderThumb:
    case AccessibilityRole::Switch:
    case AccessibilityRole::SearchField:
    case AccessibilityRole::SpinButton:
        return true;
    case AccessibilityRole::Image:
        return ![self isUnnamedShapeInSVGGroupElement];
    case AccessibilityRole::ComboBox:
        // A combobox that wraps its own text field or button (the ARIA 1.0 and 1.1 patterns) is a container, so those are reachable.
        return !Accessibility::findUnignoredDescendant(*backingObject, false, [](const auto& descendant) {
            return descendant.isTextControl() || descendant.isButton();
        });
    case AccessibilityRole::Button:
    case AccessibilityRole::ToggleButton:
        // A button with interactive descendants is a container, so that those descendants are reachable.
        return !protect(self.axBackingObject)->exposesInteractiveDescendants() || ![self accessibilityElementCount];
    case AccessibilityRole::StaticText: {
        // Many text elements only contain a space.
        if (![[[self accessibilityLabel] stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]] length])
            return false;

        // Text elements that are just pieces of links or headers should not be exposed.
        if (RefPtr link = Accessibility::findAncestor(*backingObject, false, [](const auto& ancestor) { return ancestor.isLink() || ancestor.role() == AccessibilityRole::Summary; })) {
            if ([protect(link->wrapper()) containsUnnaturallySegmentedChildren])
                return false;
        }

        // The text of a list item named by its author is replaced by that name.
        if ([self _isInLabeledTextOnlyListItem])
            return false;

        // The text of a label for a checkbox or radio button is already spoken as that control's name.
        if (RefPtr control = downcast<AccessibilityObject>(*backingObject).controlForLabelElement(); control && control->isCheckboxOrRadio() && !control->isIgnored())
            return false;
        return true;
    }

    // Don't expose headers as elements; instead expose their children as elements, with the header trait (unless they have no children).
    // Only expose a heading with no children if it has an accessibility label, indicating that it is using aria-label or aria-labelledby.
    case AccessibilityRole::Heading:
        return ![self accessibilityElementCount] && [self accessibilityLabel] != nil;
    case AccessibilityRole::Video:
        return [self accessibilityIsWebInteractiveVideo];

    // Links can sometimes be elements (when they only contain static text or don't contain anything).
    // They should not be elements when containing text and other types.
    case AccessibilityRole::Link:
        // Links can sometimes be elements (when they only contain static text or don't contain anything).
        // They should not be elements when containing text and other types.
        return [self containsUnnaturallySegmentedChildren] || ![self accessibilityElementCount] || !hasNonFrameContent(*backingObject);
    case AccessibilityRole::Summary:
        if ([self containsUnnaturallySegmentedChildren])
            return true;
        [[fallthrough]];
    case AccessibilityRole::Group:
    case AccessibilityRole::TreeItem:
        if ([self isSVGGroupElement])
            return true;
        [[fallthrough]];
    case AccessibilityRole::Application:
    case AccessibilityRole::ApplicationAlert:
    case AccessibilityRole::ApplicationAlertDialog:
    case AccessibilityRole::ApplicationDialog:
    case AccessibilityRole::ApplicationLog:
    case AccessibilityRole::ApplicationMarquee:
    case AccessibilityRole::ApplicationStatus:
    case AccessibilityRole::ApplicationTimer:
    case AccessibilityRole::Audio:
    case AccessibilityRole::Blockquote:
    case AccessibilityRole::Canvas:
    case AccessibilityRole::Caption:
    case AccessibilityRole::Cell:
    case AccessibilityRole::Code:
    case AccessibilityRole::Column:
    case AccessibilityRole::ColumnHeader:
    case AccessibilityRole::Definition:
    case AccessibilityRole::Deletion:
    case AccessibilityRole::DescriptionList:
    case AccessibilityRole::DescriptionListTerm:
    case AccessibilityRole::DescriptionListDetail:
    case AccessibilityRole::Details:
    case AccessibilityRole::Directory:
    case AccessibilityRole::Document:
    case AccessibilityRole::DocumentArticle:
    case AccessibilityRole::DocumentNote:
    case AccessibilityRole::Emphasis:
    case AccessibilityRole::Feed:
    case AccessibilityRole::Figure:
    case AccessibilityRole::Footnote:
    case AccessibilityRole::Form:
    case AccessibilityRole::Generic:
    case AccessibilityRole::GraphicsDocument:
    case AccessibilityRole::GraphicsObject:
    case AccessibilityRole::GraphicsSymbol:
    case AccessibilityRole::Grid:
    case AccessibilityRole::GridCell:
    case AccessibilityRole::Inline:
    case AccessibilityRole::Insertion:
    case AccessibilityRole::Label:
    case AccessibilityRole::LandmarkBanner:
    case AccessibilityRole::LandmarkComplementary:
    case AccessibilityRole::LandmarkContentInfo:
    case AccessibilityRole::LandmarkDocRegion:
    case AccessibilityRole::LandmarkMain:
    case AccessibilityRole::LandmarkNavigation:
    case AccessibilityRole::LandmarkRegion:
    case AccessibilityRole::LandmarkSearch:
    case AccessibilityRole::Legend:
    case AccessibilityRole::List:
    case AccessibilityRole::ListBox:
    case AccessibilityRole::ListItem:
    case AccessibilityRole::Mark:
    case AccessibilityRole::MathElement:
    case AccessibilityRole::Menu:
    case AccessibilityRole::MenuBar:
    case AccessibilityRole::MenuListPopup:
    case AccessibilityRole::MenuListOption:
    case AccessibilityRole::Model:
    case AccessibilityRole::Paragraph:
    case AccessibilityRole::Pre:
    case AccessibilityRole::RadioGroup:
    case AccessibilityRole::RowGroup:
    case AccessibilityRole::RowHeader:
    case AccessibilityRole::Row:
    case AccessibilityRole::RubyInline:
    case AccessibilityRole::RubyText:
    case AccessibilityRole::ScrollArea:
    case AccessibilityRole::ScrollBar:
    case AccessibilityRole::SectionFooter:
    case AccessibilityRole::SectionHeader:
    case AccessibilityRole::SpinButtonPart:
    case AccessibilityRole::Splitter:
    case AccessibilityRole::Strong:
    case AccessibilityRole::Subscript:
    case AccessibilityRole::Suggestion:
    case AccessibilityRole::Superscript:
    case AccessibilityRole::SVGRoot:
    case AccessibilityRole::SVGTextPath:
    case AccessibilityRole::SVGText:
    case AccessibilityRole::SVGTSpan:
    case AccessibilityRole::TabGroup:
    case AccessibilityRole::TabList:
    case AccessibilityRole::TabPanel:
    case AccessibilityRole::Table:
    case AccessibilityRole::TableHeaderContainer:
    case AccessibilityRole::Term:
    case AccessibilityRole::TextGroup:
    case AccessibilityRole::Time:
    case AccessibilityRole::Tree:
    case AccessibilityRole::TreeGrid:
    case AccessibilityRole::Toolbar:
    case AccessibilityRole::UserInterfaceTooltip:
    case AccessibilityRole::WebApplication:
    case AccessibilityRole::WebArea:
        // Consider focusable leaf-nodes with a label to be accessible elements.
        // https://bugs.webkit.org/show_bug.cgi?id=223492
        return backingObject->isKeyboardFocusable()
            && [self accessibilityElementCount] == 0
            && backingObject->descriptionAttributeValue().find(deprecatedIsNotSpaceOrNewline) != notFound;
    case AccessibilityRole::Ignored:
    case AccessibilityRole::LineBreak:
    case AccessibilityRole::Presentational:
    case AccessibilityRole::RemoteFrame:
    case AccessibilityRole::LocalFrame:
    case AccessibilityRole::FrameHost:
    case AccessibilityRole::Unknown:
        return false;
    }

    AX_ASSERT_NOT_REACHED();
    return false;
}

- (BOOL)isAccessibilityElement
{
    if (![self _prepareAccessibilityCall])
        return NO;

    if (m_isAccessibilityElement == IsAccessibilityElement::Unknown)
        m_isAccessibilityElement = [self determineIsAccessibilityElement] ? IsAccessibilityElement::Yes : IsAccessibilityElement::No;

    AX_ASSERT(m_isAccessibilityElement != IsAccessibilityElement::Unknown);
    switch (m_isAccessibilityElement) {
    case IsAccessibilityElement::Yes:
        return YES;
    case IsAccessibilityElement::No:
    case IsAccessibilityElement::Unknown:
        return NO;
    }
}

- (void)_clearCachedIsAccessibilityElementState
{
    m_isAccessibilityElement = IsAccessibilityElement::Unknown;
#if ENABLE(SPATIAL_IMAGE_CONTROLS)
    m_cachedMockImageElement = nil;
#endif
}

- (BOOL)stringValueShouldBeUsedInLabel
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    return backingObject && !(backingObject->isTextControl()
        || backingObject->isPopUpButton()
        || backingObject->isDateTime()
        || backingObject->isFileUploadButton()
        || [self accessibilityIsWebInteractiveVideo]);
}

static void appendStringToResult(NSMutableString *result, NSString *string)
{
    AX_ASSERT(result);
    if (![string length])
        return;
    if ([result length])
        [result appendString:@", "];
    [result appendString:string];
}

- (BOOL)_accessibilityHasTouchEventListener
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->hasTouchEventListener();
}

- (BOOL)_accessibilityIsStrongPasswordField
{
    if (![self _prepareAccessibilityCall])
        return NO;

    RefPtr<AccessibilityObject> object = self.axBackingObject;
    if (!object->isSecureField())
        return NO;

    return object->valueAutofillButtonType() == AutoFillButtonType::StrongPassword;
}

- (CGFloat)_accessibilityMinValue
{
    if (![self _prepareAccessibilityCall])
        return 0;

    return protect(self.axBackingObject)->minValueForRange();
}

- (CGFloat)_accessibilityMaxValue
{
    if (![self _prepareAccessibilityCall])
        return 0;

    return protect(self.axBackingObject)->maxValueForRange();
}

- (NSString *)accessibilityRoleDescription
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (self.axBackingObject->isColorWell())
        return AXColorWellText().createNSString().autorelease();

    return protect(self.axBackingObject)->roleDescription().createNSString().autorelease();
}

- (NSString *)accessibilityBrailleLabel
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return protect(self.axBackingObject)->brailleLabel().createNSString().autorelease();
}

- (NSString *)accessibilityBrailleRoleDescription
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return protect(self.axBackingObject)->brailleRoleDescription().createNSString().autorelease();
}

- (NSString *)accessibilityLabel
{
    if (![self _prepareAccessibilityCall])
        return nil;

    // check if the label was overridden
    NSString *label = [super accessibilityLabel];
    if (label)
        return label;

    RefPtr<AccessibilityObject> backingObject = self.axBackingObject;

    if ([self _isLabeledTextOnlyListItem]) {
        if (!backingObject->descriptionAttributeValue().isEmpty())
            return backingObject->descriptionAttributeValue().createNSString().autorelease();
        return backingObject->title().createNSString().autorelease();
    }

    // If self is static text inside a heading, the label should be the string
    // value of the static text object, except when the heading has alternative
    // text, in which case, that alternative text is returned here.
    // The reason is that the string value for static text inside a heading is
    // used to convey the heading level instead.
    if (backingObject->role() == AccessibilityRole::StaticText
        && self.accessibilityTraits & self._axHeaderTrait) {
        RefPtr heading = Accessibility::findAncestor(*backingObject, false, [] (const auto& ancestor) {
            return ancestor.role() == AccessibilityRole::Heading;
        });

        if (heading) {
            auto headingLabel = heading->descriptionAttributeValue();
            if (!headingLabel.isEmpty())
                return headingLabel.createNSString().autorelease();
            return backingObject->stringValue().createNSString().autorelease();
        }
    }

    // iOS doesn't distinguish between the title and description properties,
    // so concatenate them when different.
    String title = backingObject->title();
    String description = backingObject->descriptionAttributeValue();
    RetainPtr landmarkDescription = [self ariaLandmarkRoleDescription];
    RetainPtr interactiveVideoDescription = [self interactiveVideoDescription];

    // We should expose the value of the input type date or time through AXValue instead of AXTitle.
    if (backingObject->isDateTime() && title == String([self accessibilityValue]))
        title = ""_s;

    // Footer is not considered a landmark, but we want the role description.
    if (backingObject->role() == AccessibilityRole::SectionFooter)
        landmarkDescription = AXFooterRoleDescriptionText().createNSString();

    // Header is not considered a landmark, but we want the role description.
    if (backingObject->role() == AccessibilityRole::SectionHeader)
        landmarkDescription = AXHeaderRoleDescriptionText().createNSString();

    NSMutableString *result = [NSMutableString string];
    if (backingObject->role() == AccessibilityRole::HorizontalRule)
        appendStringToResult(result, AXHorizontalRuleDescriptionText().createNSString().get());

    appendStringToResult(result, title.createNSString().get());
    if (description != title)
        appendStringToResult(result, description.createNSString().get());
    if ([self stringValueShouldBeUsedInLabel]) {
        RetainPtr valueLabel = backingObject->stringValue().createNSString();
        valueLabel = [valueLabel stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
        if (![valueLabel isEqualToString:title.createNSString().get()])
            appendStringToResult(result, valueLabel.get());
    }
    appendStringToResult(result, landmarkDescription.get());
    appendStringToResult(result, interactiveVideoDescription.get());

    return [result length] ? result : nil;
}

static RefPtr<Element> insertionOrDeletionAncestor(const Text& text, const Element& stayWithin)
{
    for (RefPtr ancestor = text.parentElement(); ancestor && ancestor != &stayWithin; ancestor = ancestor->parentElement()) {
        if (ancestor->hasTagName(HTMLNames::insTag) || ancestor->hasTagName(HTMLNames::delTag))
            return ancestor;
    }
    return nullptr;
}

- (NSAttributedString *)accessibilityAttributedLabel
{
    if (![self _prepareAccessibilityCall])
        return nil;

    NSString *label = [self accessibilityLabel];
    if (!label)
        return nil;

    RetainPtr attributedLabel = adoptNS([[NSMutableAttributedString alloc] initWithString:label]);
    RefPtr<AccessibilityObject> backingObject = self.axBackingObject;
    RefPtr element = backingObject->element();
    if (!element || (!backingObject->isButton() && !backingObject->isLink()) || !backingObject->accessibleNameDerivesFromContent())
        return attributedLabel.autorelease();

    NSUInteger searchStart = 0;
    for (RefPtr text = TextNodeTraversal::firstWithin(*element); text; text = TextNodeTraversal::next(*text, element.get())) {
        RetainPtr run = text->data().trim(isASCIIWhitespace).simplifyWhiteSpace(isASCIIWhitespace).createNSString();
        if (![run length])
            continue;

        NSRange range = [label rangeOfString:run.get() options:0 range:NSMakeRange(searchStart, label.length - searchStart)];
        if (range.location == NSNotFound)
            continue;
        searchStart = NSMaxRange(range);

        if (RefPtr ancestor = insertionOrDeletionAncestor(*text, *element))
            [attributedLabel addAttribute:ancestor->hasTagName(HTMLNames::insTag) ? PAL::UIAccessibilityTokenTextInsertion : PAL::UIAccessibilityTokenTextDeletion value:@YES range:range];
    }

    return attributedLabel.autorelease();
}

- (AccessibilityObject*)tableCellParent
{
    // Find if this element is in a table cell.
    if (AXCoreObject* parent = Accessibility::findAncestor<AXCoreObject>(*protect(self.axBackingObject), true, [] (const AXCoreObject& object) {
        return object.isExposedTableCell();
    }))
        return &downcast<AccessibilityObject>(*parent);
    return nil;
}

- (id)accessibilityTitleElement
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr titleElement = protect(self.axBackingObject)->titleUIElement();
    if (titleElement)
        return protect(titleElement->wrapper()).autorelease();

    return nil;
}

// Meant to return row or column headers (or other things as the future permits).
- (NSArray *)accessibilityHeaderElements
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr tableCell = [self tableCellParent];
    if (!tableCell)
        return nil;

    RefPtr table = protect(self.axBackingObject)->exposedTableAncestor(true);
    if (!table)
        return nil;

    // Get the row and column range, so we can use them to find the headers.
    auto rowRange = tableCell->rowIndexRange();
    auto columnRange = tableCell->columnIndexRange();

    auto rowHeaders = table->rowHeaders();
    auto columnHeaders = table->columnHeaders();

    NSMutableArray *headers = [NSMutableArray array];

    unsigned columnRangeIndex = static_cast<unsigned>(columnRange.first);
    if (columnRangeIndex < columnHeaders.size()) {
        Ref columnHeader = columnHeaders[columnRange.first];
        if (RetainPtr wrapper = columnHeader->wrapper())
            [headers addObject:wrapper];
    }

    unsigned rowRangeIndex = static_cast<unsigned>(rowRange.first);
    // We should consider the cases where the row number does NOT match the index in
    // rowHeaders, the most common case is when row0/col0 does not have a header.
    for (const auto& rowHeader : borrow(rowHeaders)) {
        if (!rowHeader->isExposedTableCell())
            break;
        auto rowHeaderRange = rowHeader->rowIndexRange();
        if (rowRangeIndex >= rowHeaderRange.first && rowRangeIndex < rowHeaderRange.first + rowHeaderRange.second) {
            if (RetainPtr wrapper = rowHeader->wrapper())
                [headers addObject:wrapper];
            break;
        }
    }

    return headers;
}

- (id)accessibilityElementForRow:(NSInteger)row andColumn:(NSInteger)column
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr table = protect(self.axBackingObject)->exposedTableAncestor(true);
    if (!table)
        return nil;

    RefPtr cell = table->cellForColumnAndRow(column, row);
    return cell ? protect(cell->wrapper()).autorelease() : nil;
}

- (NSUInteger)accessibilityRowCount
{
    if (![self _prepareAccessibilityCall])
        return 0;

    RefPtr table = protect(self.axBackingObject)->exposedTableAncestor(true);
    return table ? table->rowCount() : 0;
}

- (NSUInteger)accessibilityColumnCount
{
    if (![self _prepareAccessibilityCall])
        return 0;

    RefPtr table = protect(self.axBackingObject)->exposedTableAncestor(true);
    return table ? table->columnCount() : 0;
}

- (NSUInteger)accessibilityARIARowCount
{
    if (![self _prepareAccessibilityCall])
        return 0;

    RefPtr table = protect(self.axBackingObject)->exposedTableAncestor(true);
    return table ? std::max(table->axRowCount(), 0) : 0;
}

- (NSUInteger)accessibilityARIAColumnCount
{
    if (![self _prepareAccessibilityCall])
        return 0;

    RefPtr table = protect(self.axBackingObject)->exposedTableAncestor(true);
    return table ? std::max(table->axColumnCount(), 0) : 0;
}

- (NSUInteger)accessibilityARIARowIndex
{
    if (![self _prepareAccessibilityCall])
        return NSNotFound;
    RefPtr tableCell = [self tableCellParent];
    if (!tableCell)
        return NSNotFound;

    std::optional rowIndex = tableCell->axRowIndex();
    return rowIndex ? *rowIndex : NSNotFound;
}

- (NSUInteger)accessibilityARIAColumnIndex
{
    if (![self _prepareAccessibilityCall])
        return NSNotFound;
    RefPtr tableCell = [self tableCellParent];
    if (!tableCell)
        return NSNotFound;

    std::optional columnIndex = tableCell->axColumnIndex();
    return columnIndex ? *columnIndex : NSNotFound;
}

- (NSString *)accessibilityRowIndexDescription
{
    if (![self _prepareAccessibilityCall])
        return nil;
    RefPtr<AccessibilityObject> tableCell = [self tableCellParent];
    if (!tableCell)
        return nil;

    String rowIndexText = tableCell->axRowIndexText();
    return !rowIndexText.isNull() ? rowIndexText.createNSString().autorelease() : nil;
}

- (NSString *)accessibilityColumnIndexDescription
{
    if (![self _prepareAccessibilityCall])
        return nil;
    RefPtr<AccessibilityObject> tableCell = [self tableCellParent];
    if (!tableCell)
        return nil;

    String columnIndexText = tableCell->axColumnIndexText();
    return !columnIndexText.isNull() ? columnIndexText.createNSString().autorelease() : nil;
}

- (NSRange)accessibilityRowRange
{
    if (![self _prepareAccessibilityCall])
        return NSMakeRange(NSNotFound, 0);

    if (self.axBackingObject->isRadioButton()) {
        auto radioButtonSiblings = protect(self.axBackingObject)->linkedObjects();
        if (radioButtonSiblings.size() <= 1)
            return NSMakeRange(NSNotFound, 0);

        return NSMakeRange(radioButtonSiblings.find(Ref { *self.axBackingObject }), radioButtonSiblings.size());
    }

    RefPtr<AXCoreObject> tableCellAncestor;
    RefPtr<AXCoreObject> listItemAncestor;
    Accessibility::findAncestor<AXCoreObject>(*protect(self.axBackingObject), true, [&] (auto& object) {
        if (object.isExposedTableCell()) {
            tableCellAncestor = object;
            return true;
        }

        if (object.isListItem()) {
            listItemAncestor = object;
            return true;
        }
        return false;
    });

    if (tableCellAncestor) {
        auto rowRange = tableCellAncestor->rowIndexRange();
        return NSMakeRange(rowRange.first, rowRange.second);
    }

    bool isListItemElement = listItemAncestor.get() == self.axBackingObject && [self isAccessibilityElement];
    if (listItemAncestor && (listItemAncestor.get() != self.axBackingObject || isListItemElement)) {
        const auto& listItemChildren = listItemAncestor->stitchedUnignoredChildren();
        if (listItemChildren.isEmpty())
            return NSMakeRange(NSNotFound, 0);

        // Only expose positional information for the first element of the first non-list-marker child in a list item.
        RefPtr<AXCoreObject> firstContent;
        for (const auto& child : borrow(listItemChildren)) {
            if (isListItemElement)
                break;
            if (child->role() != AccessibilityRole::ListMarker) {
                firstContent = child.ptr();
                break;
            }
        }
        if (firstContent) {
            while (firstContent && firstContent.get() != self.axBackingObject) {
                auto children = firstContent->stitchedUnignoredChildren();
                firstContent = children.isEmpty() ? nullptr : children[0].ptr();
            }
            if (!firstContent)
                return NSMakeRange(NSNotFound, 0);
        }

        if (RefPtr listAncestor = Accessibility::findAncestor(*protect(self.axBackingObject), false, [] (const auto& object) {
            return object.isList();
        })) {
            size_t listItemCount = 0;
            size_t indexOfListItem = notFound;
            for (Ref child : listAncestor->stitchedUnignoredChildren()) {
                if (child.ptr() == listItemAncestor.get())
                    indexOfListItem = listItemCount;

                if (child->isListItem())
                    ++listItemCount;
            }

            if (indexOfListItem != notFound)
                return NSMakeRange(indexOfListItem, listItemCount);
        }
    }
    return NSMakeRange(NSNotFound, 0);
}

- (NSRange)accessibilityColumnRange
{
    if (![self _prepareAccessibilityCall])
        return NSMakeRange(NSNotFound, 0);

    RefPtr tableCell = [self tableCellParent];
    if (!tableCell)
        return NSMakeRange(NSNotFound, 0);

    auto columnRange = tableCell->columnIndexRange();
    return NSMakeRange(columnRange.first, columnRange.second);
}

- (NSUInteger)accessibilityBlockquoteLevel
{
    if (![self _prepareAccessibilityCall])
        return 0;
    return protect(self.axBackingObject)->blockquoteLevel();
}

- (NSString *)accessibilityDatetimeValue
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (RefPtr parent = Accessibility::findAncestor<AXCoreObject>(*protect(self.axBackingObject), true, [] (const AXCoreObject& object) {
        return object.supportsDatetimeAttribute();
    }))
        return parent->datetimeAttributeValue().createNSString().autorelease();

    return nil;
}

- (NSString *)accessibilityPlaceholderValue
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->placeholderValue().createNSString().autorelease();
}

- (NSString *)accessibilityColorStringValue
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (self.axBackingObject->isColorWell()) {
        auto color = convertColor<SRGBA<float>>(protect(self.axBackingObject)->colorValue()).resolved();
        return [NSString stringWithFormat:@"rgb %7.5f %7.5f %7.5f 1", color.red, color.green, color.blue];
    }

    return nil;
}

- (NSString *)accessibilityValue
{
    if (![self _prepareAccessibilityCall])
        return nil;

    // check if the value was overridden
    NSString *value = [super accessibilityValue];
    if (value)
        return value;

    Ref<AccessibilityObject> backingObject = *self.axBackingObject;
    if (RefPtr checkedStateObject = [self checkedStateObject]) {
        switch (checkedStateObject->checkboxOrRadioValue()) {
        case AccessibilityButtonState::Off:
            return @"0";
        case AccessibilityButtonState::On:
            return @"1";
        case AccessibilityButtonState::Mixed:
            return @"2";
        }
        AX_ASSERT_NOT_REACHED();
        return @"0";
    }

    if (backingObject->isButton() && backingObject->isPressed())
        return @"1";

    // If self has the header trait, value should be the heading level.
    if (self.accessibilityTraits & self._axHeaderTrait) {
        RefPtr heading = Accessibility::findAncestor(backingObject.get(), true, [] (const auto& ancestor) {
            return ancestor.role() == AccessibilityRole::Heading;
        });
        if (!heading)
            heading = dynamicDowncast<AccessibilityObject>([self _headingInSegmentedLink].get());
        // If we have the header trait, we should either be a heading, or have a heading ancestor.
        // Not finding one means our traits our stale.
        AX_ASSERT(heading);

        if (heading)
            return [NSString stringWithFormat:@"%d", heading->headingLevel()];
    }

    // rdar://8131388 WebKit should expose the same info as UIKit for its password fields.
    if (backingObject->isSecureField() && ![self _accessibilityIsStrongPasswordField]) {
        unsigned secureTextLength = backingObject->accessibilitySecureFieldLength();
        NSMutableString* string = [NSMutableString string];
        for (unsigned k = 0; k < secureTextLength; ++k)
            [string appendString:@"•"];
        return string;
    }

    // A text control should return its text data as the axValue (per iPhone AX API).
    if (![self stringValueShouldBeUsedInLabel])
        return backingObject->stringValue().createNSString().autorelease();

    if (backingObject->isRangeControl()) {
        // Prefer a valueDescription if provided by the author (through aria-valuetext).
        String valueDescription = backingObject->valueDescription();
        if (!valueDescription.isEmpty())
            return valueDescription.createNSString().autorelease();

        return [NSString stringWithFormat:@"%.2f", backingObject->valueForRange()];
    }

#if ENABLE(ATTACHMENT_ELEMENT)
    if (backingObject->isAttachmentElement() && backingObject->hasProgress())
        return [NSString stringWithFormat:@"%.2f", backingObject->valueForRange()];
#endif

    return nil;
}

- (NSString *)browserAccessibilityValueInRange:(NSRange)range
{
    if (![self _prepareAccessibilityCall])
        return nil;

    NSString *value = [self accessibilityValue];
    if (value == nil)
        return nil;

    NSRange intersection = NSIntersectionRange(range, NSMakeRange(0, [value length]));
    if (!intersection.length)
        return nil;
    return [value substringWithRange:intersection];
}

- (NSAttributedString *)browserAccessibilityAttributedValueInRange:(NSRange)range
{
    if (![self _prepareAccessibilityCall])
        return nil;

    NSRange elementRange = [self elementTextRange];
    if (elementRange.location != NSNotFound)
        range.location += elementRange.location;

    NSAttributedString *attributedString = [self attributedStringForRange:range];
    if (![attributedString length])
        return adoptNS([[NSAttributedString alloc] initWithString:[self browserAccessibilityValueInRange:range]]).autorelease();

    return attributedString;
}

- (BOOL)accessibilityIsIndeterminate
{
    if (![self _prepareAccessibilityCall])
        return NO;
    return protect(self.axBackingObject)->isIndeterminate();
}

- (BOOL)accessibilityIsAttachmentElement
{
    if (![self _prepareAccessibilityCall])
        return NO;

#if ENABLE(ATTACHMENT_ELEMENT)
    return protect(self.axBackingObject)->isAttachmentElement();
#else
    return NO;
#endif
}

- (BOOL)accessibilityIsComboBox
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return self.axBackingObject->role() == AccessibilityRole::ComboBox;
}

- (NSString *)accessibilityHint
{
    if (![self _prepareAccessibilityCall])
        return nil;

    NSMutableString *result = [NSMutableString string];
    appendStringToResult(result, [self baseAccessibilityHelpText]);

    if ([self accessibilityIsShowingValidationMessage])
        appendStringToResult(result, protect(self.axBackingObject)->validationMessage().createNSString().get());

    return result;
}

- (NSURL *)accessibilityURL
{
    if (![self _prepareAccessibilityCall])
        return nil;

    URL url = protect(self.axBackingObject)->url();
    if (url.isNull())
        return nil;
    return url.createNSURL().autorelease();
}

- (CGPoint)_accessibilityConvertPointToViewSpace:(CGPoint)point
{
    if (![self _prepareAccessibilityCall])
        return point;

    auto floatPoint = FloatPoint(point);
    auto floatRect = FloatRect(floatPoint, FloatSize());
    return [self convertRectToSpace:floatRect space:AccessibilityConversionSpace::Screen].origin;
}

- (BOOL)_accessibilityScrollToVisible
{
    if (![self _prepareAccessibilityCall])
        return NO;

    protect(self.axBackingObject)->scrollToMakeVisible();
    return YES;
}

- (BOOL)accessibilityScroll:(UIAccessibilityScrollDirection)direction
{
    if (![self _prepareAccessibilityCall])
        return NO;

    AccessibilityObject::ScrollByPageDirection scrollDirection;
    switch (direction) {
    case UIAccessibilityScrollDirectionRight:
        scrollDirection = AccessibilityObject::ScrollByPageDirection::Right;
        break;
    case UIAccessibilityScrollDirectionLeft:
        scrollDirection = AccessibilityObject::ScrollByPageDirection::Left;
        break;
    case UIAccessibilityScrollDirectionUp:
        scrollDirection = AccessibilityObject::ScrollByPageDirection::Up;
        break;
    case UIAccessibilityScrollDirectionDown:
        scrollDirection = AccessibilityObject::ScrollByPageDirection::Down;
        break;
    default:
        return NO;
    }

    BOOL result = protect(self.axBackingObject)->scrollByPage(scrollDirection);

    if (result) {
        auto notificationName = AXObjectCache::notificationPlatformName(AXNotification::PageScrolled).createNSString();
        [self accessibilityOverrideProcessNotification:notificationName.get() notificationData:nil];

        CGPoint scrollPos = [self _accessibilityScrollPosition];
        NSString *testString = [NSString stringWithFormat:@"AXScroll [position: %.2f %.2f]", scrollPos.x, scrollPos.y];
        [self accessibilityPostedNotification:notificationName.get() userInfo:@{ @"status" : testString }];
    }

    // This means that this object handled the scroll and no other ancestor should attempt scrolling.
    return result;
}

- (void)accessibilityOverrideProcessNotification:(NSString *)notificationName notificationData:(NSData *)notificationData
{
    // This is overridden by the Accessibility system to post-process notifications.
    // When it is done, it will call back into handleNotificationRelayToChrome.
}

- (void)handleNotificationRelayToChrome:(NSString *)notificationName notificationData:(NSData *)notificationData
{
    if (![self _prepareAccessibilityCall])
        return;

    if (CheckedPtr cache = self.axBackingObject->axObjectCache())
        cache->relayNotification({ notificationName }, notificationData);
}

// When a link is not an accessibility element and its only element is self, self stands in for the link, so it takes the
// link's frame, which can be larger (e.g. a padded inline-block link).
- (RefPtr<AccessibilityObject>)_accessibilityObjectForFrame
{
    RefPtr<AccessibilityObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return nullptr;

    RefPtr link = Accessibility::findAncestor(*backingObject, false, [](const auto& ancestor) {
        return ancestor.isLink();
    });
    if (!link)
        return backingObject;

    RetainPtr linkWrapper = link->wrapper();
    if (!linkWrapper || [linkWrapper isAccessibilityElement] || [linkWrapper accessibilityElementCount] != 1 || [linkWrapper accessibilityElementAtIndex:0] != self)
        return backingObject;
    return link;
}

- (CGRect)_accessibilityRelativeFrame
{
    RefPtr object = [self _accessibilityObjectForFrame];
    if (!object)
        return CGRectZero;
    auto rect = FloatRect(snappedIntRect(object->elementRect()));
#if !ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    rect.moveBy({ object->remoteFrameOffset() });
#endif
    return [self convertRectToSpace:rect space:AccessibilityConversionSpace::Page];
}

// Used by UIKit accessibility bundle to help determine distance during a hit-test.
- (CGRect)accessibilityElementRect
{
    if (![self _prepareAccessibilityCall])
        return CGRectZero;

    LayoutRect rect = protect(self.axBackingObject)->elementRect();
    return CGRectMake(rect.x(), rect.y(), rect.width(), rect.height());
}

- (CGRect)accessibilityVisibleContentRect
{
    if (![self _prepareAccessibilityCall])
        return CGRectZero;
    return [self convertRectToSpace:protect(self.axBackingObject)->unobscuredContentRect() space:AccessibilityConversionSpace::Screen];
}

// The "center point" is where VoiceOver will "press" an object. This may not be the actual
// center of the accessibilityFrame
- (CGPoint)accessibilityActivationPoint
{
    if (![self _prepareAccessibilityCall])
        return CGPointZero;

    IntPoint point = protect(self.axBackingObject)->clickPoint();
    return [self _accessibilityConvertPointToViewSpace:point];
}

- (CGPoint)_accessibilityPageRelativeLocation
{
    if (![self _prepareAccessibilityCall])
        return CGPointZero;
    return protect(self.axBackingObject)->relativeFrame().location();
}

- (CGRect)accessibilityFrame
{
    if (![self _prepareAccessibilityCall])
        return CGRectZero;

    RefPtr object = [self _accessibilityObjectForFrame];
    auto rect = FloatRect(snappedIntRect(object->elementRect()));
#if !ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    rect.moveBy({ object->remoteFrameOffset() });
#endif
    // With ACCESSIBILITY_LOCAL_FRAME, the screen conversion uses this frame's own screen position,
    // which already includes the frame's offset within the main frame.
    return [self convertRectToSpace:rect space:AccessibilityConversionSpace::Screen];
}

// Checks whether a link or summary contains only static text and images (and has been divided unnaturally by <spans> and other nefarious mechanisms).
static bool isNonInteractiveLinkContent(AXCoreObject& object)
{
    switch (object.role()) {
    case AccessibilityRole::StaticText:
    case AccessibilityRole::Image:
    case AccessibilityRole::LineBreak:
        return true;
    // It's okay to "stitch" insertion and deletion containers into their containing link
    // because we expect ATs to read text within these containers in a different pitch
    // indicating their presence.
    case AccessibilityRole::Insertion:
    case AccessibilityRole::Deletion:
    case AccessibilityRole::Generic:
    case AccessibilityRole::Group:
    case AccessibilityRole::TextGroup:
    case AccessibilityRole::Heading:
    case AccessibilityRole::Paragraph:
    case AccessibilityRole::Code:
    case AccessibilityRole::Emphasis:
    case AccessibilityRole::Inline:
    case AccessibilityRole::Mark:
    case AccessibilityRole::Strong:
    case AccessibilityRole::Subscript:
    case AccessibilityRole::Superscript:
    case AccessibilityRole::Time:
        if (object.isKeyboardFocusable())
            return false;
        for (const auto& child : object.stitchedUnignoredChildren()) {
            if (!isNonInteractiveLinkContent(child.get()))
                return false;
        }
        return true;
    default:
        return false;
    }
}

- (BOOL)containsUnnaturallySegmentedChildren
{
    if (!self.axBackingObject)
        return NO;

    AccessibilityRole role = self.axBackingObject->role();
    if (role != AccessibilityRole::Link && role != AccessibilityRole::Summary)
        return NO;

    const auto& children = protect(self.axBackingObject)->stitchedUnignoredChildren();

    // If there's only one child, then it doesn't have segmented children.
    if (children.size() == 1 && !children[0]->isHeading())
        return NO;

    for (const auto& child : borrow(children)) {
        if (!isNonInteractiveLinkContent(child.get()))
            return NO;
    }
    return YES;
}

- (RefPtr<AXCoreObject>)_headingInSegmentedLink
{
    if (![self containsUnnaturallySegmentedChildren])
        return nullptr;

    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    return Accessibility::findUnignoredDescendant(*backingObject, false, [](const auto& descendant) {
        return descendant.isHeading();
    });
}

- (id)accessibilityContainer
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr<AccessibilityObject> object = self.axBackingObject;
    AXAttributeCacheScope enableCache(protect(object->axObjectCache()));

    // As long as there's a parent wrapper, that's the correct chain to climb. Use the cross-frame variant
    // so that ascending out of a local iframe reaches the hosting frame in the parent document. Without this,
    // parentObjectUnignored() returns null at the iframe's root scroll view, the container chain dead-ends, and
    // VoiceOver can neither advance past the last iframe element nor resolve the view/window needed to draw its cursor.
    // This mirrors the macOS wrapper (handleParentAttribute / scrollViewParent).
    RefPtr parent = object->crossFrameParentObjectUnignored();
    // A base appearance picker is listed as a sibling of its select, see _forEachAccessibilityElement:.
    if (parent && is<SelectPopoverElement>(object->node()))
        parent = parent->crossFrameParentObjectUnignored();
    if (parent)
        return protect(parent->wrapper()).autorelease();

    // Mock objects can have their parents detached but still exist in the cache.
    if (object->isDetachedFromParent())
        return nil;

    // The only object without a parent wrapper at this point should be a scroll view.
    AX_ASSERT(object->isScrollArea());

    // Verify this is the top document. If not, we might need to go through the platform widget.
    RefPtr frameView = object->documentFrameView();
    RefPtr document = object->document();
    if (document && frameView && !document->isTopDocument())
        return frameView->platformWidget();

    // The top scroll view's parent is the web document view.
    return [self _accessibilityWebDocumentView];
}

- (id)accessibilityFocusedUIElement
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr focus = protect(self.axBackingObject)->focusedUIElementInAnyLocalFrame();
    return focus ? focus->platformElement().autorelease() : nil;
}

- (id)_accessibilityWebDocumentView
{
    if (![self _prepareAccessibilityCall])
        return nil;

    // This method performs the crucial task of connecting to the UIWebDocumentView.
    // This is needed to correctly calculate the screen position of the AX object.
    static Class webViewClass = nil;
    if (!webViewClass)
        webViewClass = NSClassFromString(@"WebView");
    if (!webViewClass)
        return nil;

    RefPtr frameView = protect(self.axBackingObject)->documentFrameView();
    if (!frameView)
        return nil;

    // If this is the top level frame, the UIWebDocumentView should be returned.
    RetainPtr<id> parentView = frameView->documentView();
    while (parentView && ![parentView isKindOfClass:webViewClass])
        parentView = [parentView superview];

    // The parentView should have an accessibilityContainer, if the UIKit accessibility bundle was loaded.
    // The exception is DRT, which tests accessibility without the entire system turning accessibility on. Hence,
    // this check should be valid for everything except DRT.
    AX_ASSERT([parentView accessibilityContainer] || WTF::CocoaApplication::isDumpRenderTree());

    return [parentView accessibilityContainer];
}

- (NSArray *)_accessibilityNextElementsWithCount:(UInt32)count
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return [[self _accessibilityWebDocumentView] _accessibilityNextElementsWithCount:count];
}

- (NSArray *)_accessibilityPreviousElementsWithCount:(UInt32)count
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return [[self _accessibilityWebDocumentView] _accessibilityPreviousElementsWithCount:count];
}

- (NSDictionary<NSString *, id> *)_accessibilityResolvedEditingStyles
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return [self baseAccessibilityResolvedEditingStyles];
}

- (BOOL)accessibilityCanSetValue
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->canSetValueAttribute();
}

- (NSString *)_accessibilityPhotoDescription
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->embeddedImageDescription().createNSString().autorelease();
}

- (NSValue *)accessibilityImageDataSize
{
    if (![self _prepareAccessibilityCall])
        return nil;

    auto size = protect(self.axBackingObject)->imageDataSize();
    return [NSValue valueWithCGSize:CGSizeMake(size.width(), size.height())];
}

- (NSData *)accessibilityImageDataWithParameters:(NSDictionary *)dictionary
{
    if (![self _prepareAccessibilityCall] || !self.axBackingObject->isImage())
        return nil;

    auto parameters = imageDataParametersFromDictionary(dictionary);
    RefPtr buffer = parameters ? protect(self.axBackingObject)->imageData(*parameters) : nullptr;
    if (!buffer)
        return nil;

    auto span = buffer->span();
    return [NSData dataWithBytes:span.data() length:span.size()];
}

- (NSArray *)accessibilityImageOverlayElements
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    std::optional imageOverlayElements = backingObject ? backingObject->imageOverlayElements() : std::nullopt;
    return imageOverlayElements ? accessibleElementsForObjects(*imageOverlayElements) : nil;
}

- (NSString *)accessibilityLinkRelationshipType
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->linkRelValue().createNSString().autorelease();
}

- (BOOL)accessibilityRequired
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->isRequired();
}

- (NSArray *)accessibilityFlowToElements
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return createNSArray(protect(self.axBackingObject)->flowToObjects(), [] (auto&& child) -> RetainPtr<id> {
        RetainPtr wrapper = child->wrapper();
        AX_ASSERT(wrapper);

        if (child->isAttachment()) {
            if (auto attachmentView = [wrapper attachmentView])
                return attachmentView;
        }

        return wrapper;
    }).autorelease();
}

static NSArray *accessibleElementsForObjects(const AXCoreObject::AccessibilityChildrenVector& objects)
{
    AXCoreObject::AccessibilityChildrenVector accessibleElements;
    for (const auto& object : borrow(objects)) {
        Accessibility::enumerateUnignoredDescendants<AXCoreObject>(object.get(), true, [&accessibleElements] (AXCoreObject& descendant) {
            if (std::optional representativeID = descendant.stitchedIntoID(); representativeID && *representativeID != descendant.objectID()) {
                // Stitched into a neighbor, so already read as part of that neighbor's label.
                return;
            }

            RetainPtr wrapper = descendant.wrapper();
            if (wrapper && [wrapper.get() isAccessibilityElement])
                accessibleElements.append(descendant);
        });
    }

    return makeNSArray(accessibleElements);
}

- (NSArray *)accessibilityDetailsElements
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return createNSArray(protect(self.axBackingObject)->detailedByObjects(), [] (auto&& detailedByObject) -> id {
        auto wrapper = detailedByObject->wrapper();
        AX_ASSERT(wrapper);
        return wrapper;
    }).autorelease();
}

- (NSArray *)accessibilityErrorMessageElements
{
    RefPtr<AccessibilityObject> object = self.axBackingObject;
    if (![self _prepareAccessibilityCall] || object->invalidStatusIncludingInferred() == "false"_s)
        return nil;
    return accessibleElementsForObjects(object->errorMessageObjects());
}

- (id)accessibilityFormOwnerElement
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr owner = protect(self.axBackingObject)->formOwnerObject();
    return owner ? protect(owner->wrapper()).autorelease() : nil;
}

- (id)accessibilityLinkedElement
{
    if (![self _prepareAccessibilityCall])
        return nil;

    // If this static text inside of a link, it should use its parent's linked element.
    RefPtr<AccessibilityObject> backingObject = self.axBackingObject;
    if (backingObject->role() == AccessibilityRole::StaticText && backingObject->parentObjectUnignored()->isLink())
        backingObject = backingObject->parentObjectUnignored();

    auto linkedObjects = backingObject->linkedObjects();
    if (linkedObjects.isEmpty())
        return nil;

    // AXCoreObject::linkedObject may return an object that is exposed in other platforms but not on iOS, i.e., grouping or structure elements like <div> or <p>.
    // Thus find the next accessible object that is exposed on iOS.
    RefPtr linkedObject = firstAccessibleObjectFromNode(protect(linkedObjects[0]->node()), [] (const auto& accessible) {
        return [protect(accessible.wrapper()) isAccessibilityElement];
    });
    return linkedObject ? protect(linkedObject->wrapper()).autorelease() : nil;
}

- (BOOL)isAttachment
{
    if (!self.axBackingObject)
        return NO;

    return protect(self.axBackingObject)->isAttachment();
}

- (NSString *)accessibilityTextualContext
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (self.axBackingObject->isCode())
        return PAL::get_UIKit_UIAccessibilityTextualContextSourceCodeSingleton();

    return nil;
}

- (BOOL)accessibilityPerformEscape
{
    if (![self _prepareAccessibilityCall])
        return NO;
    return protect(self.axBackingObject)->performDismissAction();
}

- (BOOL)_accessibilityActivate
{
    if (![self _prepareAccessibilityCall])
        return NO;
    RefPtr<AccessibilityObject> backingObject = self.axBackingObject;

    if (backingObject->press())
        return true;

    // On iOS, only the static text within a <summary> is exposed, not the <summary> itself.
    // So if this activation was for <summary> text, we should toggle the expanded state of the containing <details>.
    if (backingObject->isStaticText())
        return backingObject->toggleDetailsAncestor();

    return false;
}

- (id)attachmentView
{
    if (![self _prepareAccessibilityCall])
        return nil;

    AX_ASSERT([self isAttachment]);
    RefPtr widget = protect(self.axBackingObject)->widgetForAttachmentView();
    if (!widget)
        return nil;
    return widget->platformWidget();
}

static RenderObject* rendererForView(WAKView* view)
{
    if (![view conformsToProtocol:@protocol(WebCoreFrameView)])
        return nil;

    WAKView<WebCoreFrameView>* frameView = (WAKView<WebCoreFrameView>*)view;
    RefPtr frame = [frameView _web_frame];
    if (!frame)
        return nil;

    RefPtr node = frame->document()->ownerElement();
    if (!node)
        return nil;

    return node->renderer();
}

- (id)_accessibilityParentForSubview:(id)subview
{
    CheckedPtr renderer = rendererForView(dynamic_objc_cast<WAKView>(subview));
    if (!renderer)
        return nil;

    CheckedPtr cache = protect(renderer->document())->axObjectCache();
    if (!cache)
        return nil;

    RefPtr object = cache->getOrCreate(*renderer);
    RefPtr parent = object ? object->parentObjectUnignored() : nullptr;
    return parent ? protect(parent->wrapper()).autorelease() : nil;
}

// These will be used by the UIKit wrapper to calculate an appropriate description of scroll status.
- (CGPoint)_accessibilityScrollPosition
{
    if (![self _prepareAccessibilityCall])
        return CGPointZero;

    return protect(self.axBackingObject)->scrollPosition();
}

- (CGSize)_accessibilityScrollSize
{
    if (![self _prepareAccessibilityCall])
        return CGSizeZero;

    return protect(self.axBackingObject)->scrollContentsSize();
}

- (CGRect)_accessibilityScrollVisibleRect
{
    if (![self _prepareAccessibilityCall])
        return CGRectZero;

    return protect(self.axBackingObject)->scrollVisibleContentRect();
}

- (AXCoreObject*)detailParentForSummaryObject:(AccessibilityObject&)object
{
    bool foundSummary = false;
    // Use this to check if an object is the child of a summary object.
    // And return the summary's parent, which is the expandable details object.
    return Accessibility::findAncestor<AccessibilityObject>(object, true, [&] (const AccessibilityObject& object) {
        auto elementName = object.elementName();
        if (elementName == ElementName::HTML_summary)
            foundSummary = true;

        return elementName == ElementName::HTML_details && foundSummary;
    });
}

- (AXCoreObject*)detailParentForObject:(AccessibilityObject*)object
{
    // Use this to check if an object is inside a details object.
    if (AccessibilityObject* details = Accessibility::findAncestor<AccessibilityObject>(*object, true, [] (const AccessibilityObject& object) {
        return object.hasElementName(ElementName::HTML_details);
    }))
        return details;
    return nil;
}

- (AXCoreObject*)treeItemParentForObject:(AXCoreObject*)object
{
    // Use this to check if an object is inside a treeitem object.
    if (AXCoreObject* parent = Accessibility::findAncestor<AXCoreObject>(*object, true, [] (const AXCoreObject& object) {
        return object.role() == AccessibilityRole::TreeItem;
    }))
        return parent;
    return nil;
}

// Since treeitems containing text are not accessibility elements on iOS, expose their checked state on their non-control children.
- (RefPtr<AXCoreObject>)checkedStateObject
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return nullptr;

    if (backingObject->supportsCheckedState())
        return backingObject;

    if (backingObject->isControl() || backingObject->isLink())
        return nullptr;

    RefPtr treeItemParent = [self treeItemParentForObject:backingObject.get()];
    if (treeItemParent && treeItemParent->supportsCheckedState())
        return treeItemParent;
    return nullptr;
}

- (AXCoreObject*)expandableRowAncestorForObject:(AXCoreObject*)object
{
    return Accessibility::findAncestor<AXCoreObject>(*object, true, [](const AXCoreObject& ancestor) {
        return ancestor.role() == AccessibilityRole::Row && ancestor.supportsExpanded();
    });
}

- (NSArray<WebAccessibilityObjectWrapper *> *)accessibilityFindMatchingObjects:(NSDictionary *)parameters
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return nil;

    auto criteria = accessibilitySearchCriteriaForSearchPredicate(*backingObject, parameters);
    return makeNSArray(backingObject->findMatchingObjectsWithin(WTF::move(criteria)));
}

- (void)accessibilityModifySelection:(TextGranularity)granularity increase:(BOOL)increase
{
    if (![self _prepareAccessibilityCall])
        return;

    RefPtr<AccessibilityObject> object = self.axBackingObject;
    CheckedRef frameSelection = object->document()->frame()->selection();
    VisibleSelection selection = object->selection();
    VisiblePositionRange range = object->visiblePositionRange();

    // Before a selection with length exists, the cursor position needs to move to the right starting place.
    // That should be the beginning of this element (range.start). However, if the cursor is already within the
    // range of this element (the cursor is represented by selection), then the cursor does not need to move.
    if (frameSelection->isNone() && (selection.visibleStart() < range.start || selection.visibleEnd() > range.end))
        frameSelection->moveTo(range.start, UserTriggered::Yes);

    frameSelection->modify(FrameSelection::Alteration::Extend, (increase) ? SelectionDirection::Right : SelectionDirection::Left, granularity, UserTriggered::Yes);
}

- (void)accessibilityIncreaseSelection:(TextGranularity)granularity
{
    [self accessibilityModifySelection:granularity increase:YES];
}

- (void)_accessibilitySetFocus:(BOOL)focus
{
    if (![self _prepareAccessibilityCall])
        return;

    if (RefPtr<AccessibilityObject> backingObject = self.axBackingObject)
        backingObject->setFocused(focus);
}

- (BOOL)_accessibilityIsFocusedForTesting
{
    if (RefPtr<AccessibilityObject> backingObject = self.axBackingObject)
        return backingObject->isFocused();
    return false;
}

- (void)accessibilityDecreaseSelection:(TextGranularity)granularity
{
    [self accessibilityModifySelection:granularity increase:NO];
}

- (void)accessibilityMoveSelectionToMarker:(WebAccessibilityTextMarker *)marker
{
    if (![self _prepareAccessibilityCall])
        return;

    VisiblePosition visiblePosition = [marker visiblePosition];
    if (visiblePosition.isNull())
        return;

    CheckedRef frameSelection = protect(self.axBackingObject)->document()->frame()->selection();
    frameSelection->moveTo(visiblePosition, UserTriggered::Yes);
}

- (void)accessibilityIncrement
{
    if (![self _prepareAccessibilityCall])
        return;

    protect(self.axBackingObject)->increment();
}

- (void)accessibilityDecrement
{
    if (![self _prepareAccessibilityCall])
        return;

    protect(self.axBackingObject)->decrement();
}

#pragma mark Accessibility Text Marker Handlers

- (void)_accessibilitySetValue:(NSString *)string
{
    if (![self _prepareAccessibilityCall])
        return;
    protect(self.axBackingObject)->setValue(string);
}

- (NSString *)stringForTextMarkers:(NSArray *)markers
{
    if (![self _prepareAccessibilityCall])
        return nil;

    AXTextMarkerRange axRange { markers };
    if (!axRange)
        return nil;
    return axRange.toString().createNSString().autorelease();
}

// This method is intended to return an array of strings and accessibility elements that
// represent the objects on one line of rendered web content. The array of markers sent
// in should be ordered and contain only a start and end marker.
- (NSArray *)arrayOfTextForTextMarkers:(NSArray *)markers attributed:(BOOL)attributed
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if ([markers count] != 2)
        return nil;

    WebAccessibilityTextMarker *startMarker = [markers objectAtIndex:0];
    WebAccessibilityTextMarker *endMarker = [markers objectAtIndex:1];
    if (![startMarker isKindOfClass:[WebAccessibilityTextMarker class]] || ![endMarker isKindOfClass:[WebAccessibilityTextMarker class]])
        return nil;

    auto range = makeSimpleRange([startMarker visiblePosition], [endMarker visiblePosition]);
    return range ? protect(self.axBackingObject)->contentForRange(*range).autorelease() : nil;
}

// This method is intended to take a text marker representing a VisiblePosition and convert it
// into a normalized location within the document.
- (NSInteger)positionForTextMarker:(WebAccessibilityTextMarker *)marker
{
    if (![self _prepareAccessibilityCall])
        return NSNotFound;

    if (!marker)
        return NSNotFound;

    if (CheckedPtr cache = self.axBackingObject->axObjectCache()) {
        CharacterOffset characterOffset = [marker characterOffset];
        // Create a collapsed range from the CharacterOffset object.
        auto range = cache->rangeForUnorderedCharacterOffsets(characterOffset, characterOffset);
        if (!range)
            return NSNotFound;
        return makeNSRange(range).location;
    }
    return NSNotFound;
}

- (NSArray *)textMarkerRange
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return [self textMarkersForRange:protect(self.axBackingObject)->simpleRange()];
}

// A method to get the normalized text cursor range of an element. Used in DumpRenderTree.
- (NSRange)elementTextRange
{
    if (![self _prepareAccessibilityCall])
        return NSMakeRange(NSNotFound, 0);

    NSArray *markers = [self textMarkerRange];
    if ([markers count] != 2)
        return NSMakeRange(NSNotFound, 0);

    WebAccessibilityTextMarker *startMarker = [markers objectAtIndex:0];
    WebAccessibilityTextMarker *endMarker = [markers objectAtIndex:1];

    NSInteger startPosition = [self positionForTextMarker:startMarker];
    NSInteger endPosition = [self positionForTextMarker:endMarker];

    return NSMakeRange(startPosition, endPosition - startPosition);
}

- (AccessibilityObjectWrapper *)accessibilityObjectForTextMarker:(WebAccessibilityTextMarker *)marker
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (!marker)
        return nil;

    RefPtr object = [marker accessibilityObject];
    if (!object)
        return nil;

    return AccessibilityUnignoredAncestor(protect(object->wrapper()));
}

- (NSArray *)textMarkerRangeForSelection
{
    if (![self _prepareAccessibilityCall])
        return nil;

    VisibleSelection selection = protect(self.axBackingObject)->selection();
    if (selection.isNone())
        return nil;

    CheckedPtr cache = self.axBackingObject->axObjectCache();
    if (!cache)
        return nil;

    auto range = selection.toNormalizedRange();
    if (!range)
        return nil;

    CharacterOffset start = cache->startOrEndCharacterOffsetForRange(*range, true);
    CharacterOffset end = cache->startOrEndCharacterOffsetForRange(*range, false);

    WebAccessibilityTextMarker* startMarker = [WebAccessibilityTextMarker textMarkerWithCharacterOffset:start cache:cache];
    WebAccessibilityTextMarker* endMarker = [WebAccessibilityTextMarker textMarkerWithCharacterOffset:end cache:cache];
    if (!startMarker || !endMarker)
        return nil;

    return @[startMarker, endMarker];
}

- (WebAccessibilityTextMarker *)textMarkerForPosition:(NSInteger)position
{
    if (![self _prepareAccessibilityCall])
        return nil;

    auto range = makeDOMRange(protect(protect(self.axBackingObject)->document()), NSMakeRange(position, 0));
    if (!range)
        return nil;

    CheckedPtr cache = self.axBackingObject->axObjectCache();
    if (!cache)
        return nil;

    CharacterOffset characterOffset = cache->startOrEndCharacterOffsetForRange(*range, true);
    return [WebAccessibilityTextMarker textMarkerWithCharacterOffset:characterOffset cache:cache];
}

// A convenience method for getting the text of a NSRange.
- (NSString *)stringForRange:(NSRange)range
{
    if (![self _prepareAccessibilityCall])
        return nil;
    auto webRange = makeDOMRange(protect(protect(self.axBackingObject)->document()), range);
    if (!webRange)
        return nil;
    return AXTextMarkerRange { webRange }.toString().createNSString().autorelease();
}

- (NSAttributedString *)_attributedStringForTextMarkerRangeForTesting:(NSArray *)inputMarkerRange
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr<AccessibilityObject> object = self.axBackingObject;
    if (!object)
        return nil;

    return object->attributedStringForTextMarkerRange(AXTextMarkerRange { inputMarkerRange }).autorelease();
}

- (NSAttributedString *)attributedStringForRange:(NSRange)range
{
    if (![self _prepareAccessibilityCall])
        return nil;
    RefPtr<AccessibilityObject> object = self.axBackingObject;
    if (!object)
        return nil;

    WebAccessibilityTextMarker* startMarker = [self textMarkerForPosition:range.location];
    WebAccessibilityTextMarker* endMarker = [self textMarkerForPosition:NSMaxRange(range)];

    // Clients don't always know the exact range, rather than force them to compute it,
    // allow clients to overshoot and use the max text marker range.
    if (!startMarker || !endMarker) {
        NSArray *markers = [self textMarkerRange];
        if ([markers count] != 2)
            return nil;
        if (!startMarker)
            startMarker = [markers objectAtIndex:0];
        if (!endMarker)
            endMarker = [markers objectAtIndex:1];
    }

    return object->attributedStringForTextMarkerRange({ startMarker.textMarkerData, endMarker.textMarkerData }).autorelease();
}

- (NSAttributedString *)attributedStringForElement
{
    if (![self _prepareAccessibilityCall])
        return nil;

    NSArray *markers = [self textMarkerRange];
    if ([markers count] != 2)
        return nil;

    return protect(self.axBackingObject)->attributedStringForTextMarkerRange({ [markers.firstObject textMarkerData], [markers.lastObject textMarkerData] }).autorelease();
}

- (NSRange)browserAccessibilitySelectedTextRange
{
    if (![self _prepareAccessibilityCall] || !self.axBackingObject->isTextControl())
        return NSMakeRange(NSNotFound, 0);

    auto textRange = protect(self.axBackingObject)->selectedTextRange();
    if (!textRange.location && !textRange.length)
        return NSMakeRange(NSNotFound, 0);
    return textRange;
}

- (NSRange)_accessibilitySelectedTextRange
{
    return [self browserAccessibilitySelectedTextRange];
}

- (void)browserAccessibilitySetSelectedTextRange:(NSRange)range
{
    if (![self _prepareAccessibilityCall])
        return;

    protect(self.axBackingObject)->setSelectedTextRange(range);
}

- (void)_accessibilitySetSelectedTextRange:(NSRange)range
{
    [self browserAccessibilitySetSelectedTextRange:range];
}

- (BOOL)accessibilityReplaceRange:(NSRange)range withText:(NSString *)string
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->replaceTextInRange(string, range);
}

- (BOOL)accessibilityInsertText:(NSString *)text
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->insertText(text);
}

- (void)browserAccessibilityInsertTextAtCursor:(NSString *)text
{
    if (![self _prepareAccessibilityCall])
        return;

    protect(self.axBackingObject)->insertText(text);
}

- (void)browserAccessibilityDeleteTextAtCursor:(NSInteger)numberOfCharacters
{
    if (![self _prepareAccessibilityCall] || numberOfCharacters <= 0)
        return;

    // Start the deletion range from the current selection.
    NSRange rangeToDelete = [self browserAccessibilitySelectedTextRange];

    // If this is a secure field, we're operating under the assumption that we always want to
    // delete all the characters, so the next lines assume we are at the end and deleting everything.
    BOOL isSecureField = [self accessibilityTraits] & self._axSecureTextFieldTrait;
    if (isSecureField)
        rangeToDelete = NSMakeRange([self accessibilityValue].length, 0);

    if (!rangeToDelete.length) {
        NSUInteger charactersToDelete = std::min(rangeToDelete.location, (NSUInteger)numberOfCharacters);
        rangeToDelete.length = charactersToDelete;
        rangeToDelete.location -= charactersToDelete;
    }
    [self accessibilityReplaceRange:rangeToDelete withText:@""];

    if (isSecureField) {
        // Replacing the entire range (like we do unconditionally for secure fields) can result
        // in the selected text range being set, which we don't want. Undo that here.
        [self browserAccessibilitySetSelectedTextRange:NSMakeRange([self accessibilityValue].length, 0)];
    }
}

- (NSString *)selectionRangeString
{
    NSArray *markers = [self textMarkerRangeForSelection];
    return [self stringForTextMarkers:markers];
}

- (WebAccessibilityTextMarker *)selectedTextMarker
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr<AccessibilityObject> object = self.axBackingObject;
    VisibleSelection selection = object->selection();
    VisiblePosition position = selection.visibleStart();

    // if there's no selection, start at the top of the document
    if (position.isNull())
        position = startOfDocument(protect(object->document()));

    return [WebAccessibilityTextMarker textMarkerWithVisiblePosition:position cache:protect(object->axObjectCache())];
}

// This method is intended to return the marker at the end of the line starting at
// the marker that is passed into the method.
- (WebAccessibilityTextMarker *)lineEndMarkerForMarker:(WebAccessibilityTextMarker *)marker
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (!marker)
        return nil;

    VisiblePosition start = [marker visiblePosition];
    VisiblePosition lineEnd = protect(self.axBackingObject)->nextLineEndPosition(start);

    return [WebAccessibilityTextMarker textMarkerWithVisiblePosition:lineEnd cache:protect(self.axBackingObject->axObjectCache())];
}

// Returns start/end markers for the line based on position
- (NSArray<WebAccessibilityTextMarker *> *)lineMarkersForMarker:(WebAccessibilityTextMarker *)marker
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (!marker)
        return nil;

    RefPtr backingObject = [self axBackingObject];
    auto range = backingObject->lineRangeForPosition([marker visiblePosition]);
    CheckedPtr cache = backingObject->axObjectCache();
    auto* startMarker = [WebAccessibilityTextMarker textMarkerWithVisiblePosition:range.start cache:cache];
    auto* endMarker = [WebAccessibilityTextMarker textMarkerWithVisiblePosition:range.end cache:cache];
    if (!startMarker || !endMarker)
        return nil;

    return @[ startMarker, endMarker ];
}

// Returns the zero-based line number containing the given character index, or nil when the element
// exposes no line geometry. Computed in the web process from the render tree (doAXLineForIndex), so
// a client can obtain the line number in a single query instead of walking line ranges.
- (NSNumber *)lineNumberForIndex:(NSUInteger)index
{
    if (![self _prepareAccessibilityCall])
        return nil;

    int lineNumber = protect(self.axBackingObject)->doAXLineForIndex(index);
    return lineNumber < 0 ? nil : @(lineNumber);
}

// This method is intended to return the marker at the start of the line starting at
// the marker that is passed into the method.
- (WebAccessibilityTextMarker *)lineStartMarkerForMarker:(WebAccessibilityTextMarker *)marker
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (!marker)
        return nil;

    VisiblePosition start = [marker visiblePosition];
    VisiblePosition lineStart = protect(self.axBackingObject)->previousLineStartPosition(start);

    return [WebAccessibilityTextMarker textMarkerWithVisiblePosition:lineStart cache:protect(self.axBackingObject->axObjectCache())];
}

- (WebAccessibilityTextMarker *)textMarkerForMarker:(WebAccessibilityTextMarker *)marker usingCacheFunction:(CharacterOffset (AXObjectCache::*)(const CharacterOffset&))cacheFunction
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (!marker)
        return nil;

    CheckedPtr cache = self.axBackingObject->axObjectCache();
    if (!cache)
        return nil;

    CharacterOffset characterOffset = ((*cache).*cacheFunction)([marker characterOffset]);
    return [WebAccessibilityTextMarker textMarkerWithCharacterOffset:characterOffset cache:cache.get()];
}

- (WebAccessibilityTextMarker *)paragraphEndMarkerForMarker:(WebAccessibilityTextMarker *)marker
{
    return [self textMarkerForMarker:marker usingCacheFunction:&AXObjectCache::nextParagraphEndCharacterOffset];
}

- (WebAccessibilityTextMarker *)paragraphStartMarkerForMarker:(WebAccessibilityTextMarker *)marker
{
    return [self textMarkerForMarker:marker usingCacheFunction:&AXObjectCache::previousParagraphStartCharacterOffset];
}

- (WebAccessibilityTextMarker *)sentenceEndMarkerForMarker:(WebAccessibilityTextMarker *)marker
{
    return [self textMarkerForMarker:marker usingCacheFunction:&AXObjectCache::nextSentenceEndCharacterOffset];
}

- (WebAccessibilityTextMarker *)sentenceStartMarkerForMarker:(WebAccessibilityTextMarker *)marker
{
    return [self textMarkerForMarker:marker usingCacheFunction:&AXObjectCache::previousSentenceStartCharacterOffset];
}

- (NSArray *)misspellingTextMarkerRange:(NSArray *)startMarkers forward:(BOOL)forward
{
    AXTRACE("misspellingTextMarkerRange:forward:"_s);

    if (![self _prepareAccessibilityCall])
        return nil;

    AXTextMarkerRange startRange { startMarkers };
    if (!startRange)
        return nil;
    AXLOG(makeString("start range: "_s, startRange.debugDescription()));

    auto characterRange = startRange.characterRange();
    if (!characterRange)
        return nil;

    RefPtr startObject = forward ? startRange.end().object() : startRange.start().object();
    auto misspellingRange = AXSearchManager().findMatchingRange(AccessibilitySearchCriteria {
        self.axBackingObject, startObject.get(), *characterRange,
        forward ? AccessibilitySearchDirection::Next : AccessibilitySearchDirection::Previous,
        { AccessibilitySearchKey::MisspelledWord }, { }, 1
    });
    AXLOG(makeString("misspellingRange: "_s, misspellingRange ? misspellingRange->debugDescription() : "null"_s));
    if (misspellingRange)
        return misspellingRange->platformData().autorelease();
    return nil;
}

- (WebAccessibilityTextMarker *)nextMarkerForMarker:(WebAccessibilityTextMarker *)marker
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (!marker)
        return nil;

    CharacterOffset start = [marker characterOffset];
    return [self nextMarkerForCharacterOffset:start];
}

- (WebAccessibilityTextMarker *)previousMarkerForMarker:(WebAccessibilityTextMarker *)marker
{
    if (![self _prepareAccessibilityCall])
        return nil;

    if (!marker)
        return nil;

    CharacterOffset start = [marker characterOffset];
    return [self previousMarkerForCharacterOffset:start];
}

- (CGRect)frameForRange:(NSRange)range
{
    if (![self _prepareAccessibilityCall])
        return CGRectZero;
    RefPtr<AccessibilityObject> object = self.axBackingObject;
    auto webRange = makeDOMRange(protect(object->document()), range);
    if (!webRange)
        return CGRectZero;
    auto rect = object->boundsForRange(*webRange);
    return [self convertRectToSpace:rect space:AccessibilityConversionSpace::Screen];
}

// This method is intended to return the bounds of a text marker range in screen coordinates.
- (CGRect)frameForTextMarkers:(NSArray *)array
{
    if (![self _prepareAccessibilityCall])
        return CGRectZero;
    CheckedPtr cache = self.axBackingObject->axObjectCache();
    if (!cache)
        return CGRectZero;
    auto range = [self rangeForTextMarkers:array];
    if (!range)
        return CGRectZero;
    auto rect = protect(self.axBackingObject)->boundsForRange(*range);
    return [self convertRectToSpace:rect space:AccessibilityConversionSpace::Screen];
}

- (std::optional<SimpleRange>)rangeFromMarkers:(NSArray *)markers withText:(NSString *)text
{
    auto originalRange = [self rangeForTextMarkers:markers];
    if (!originalRange)
        return std::nullopt;

    CheckedPtr cache = self.axBackingObject->axObjectCache();
    if (!cache)
        return std::nullopt;

    return cache->rangeMatchesTextNearRange(*originalRange, text);
}

// This is only used in the layout test.
- (NSArray *)textMarkerRangeFromMarkers:(NSArray *)markers withText:(NSString *)text
{
    return [self textMarkersForRange:[self rangeFromMarkers:markers withText:text]];
}

- (NSArray *)lineRectsForTextMarkerRange:(NSArray *)markers
{
    if (![self _prepareAccessibilityCall])
        return nil;

    auto range = [self rangeForTextMarkers:markers];
    if (!range || range->collapsed())
        return nil;

    auto rects = RenderObject::absoluteTextRects(*range);
    if (rects.isEmpty())
        return nil;

    rects.removeAllMatching([] (const auto& rect) -> bool {
        return rect.width() <= 1 || rect.height() <= 1;
    });

    return createNSArray(rects, [self] (const auto& rect) {
        return [NSValue valueWithCGRect:[self convertRectToSpace:FloatRect(rect) space:AccessibilityConversionSpace::Screen]];
    }).autorelease();
}

- (NSArray *)textRectsFromMarkers:(NSArray *)markers withText:(NSString *)text
{
    if (![self _prepareAccessibilityCall])
        return nil;

    auto range = [self rangeFromMarkers:markers withText:text];
    if (!range || range->collapsed())
        return nil;

    auto geometries = RenderObject::collectSelectionGeometriesWithoutUnionInteriorLines(*range);
    if (geometries.isEmpty())
        return nil;
    return createNSArray(geometries, [&] (auto& geometry) {
        return [NSValue valueWithCGRect:[self convertRectToSpace:FloatRect(geometry.rect()) space:AccessibilityConversionSpace::Screen]];
    }).autorelease();
}

- (WebAccessibilityTextMarker *)textMarkerForPoint:(CGPoint)point
{
    if (![self _prepareAccessibilityCall])
        return nil;

    CheckedPtr cache = self.axBackingObject->axObjectCache();
    if (!cache)
        return nil;
    CharacterOffset characterOffset = cache->characterOffsetForPoint(IntPoint(point), protect(self.axBackingObject).get());
    return [WebAccessibilityTextMarker textMarkerWithCharacterOffset:characterOffset cache:cache];
}

- (WebAccessibilityTextMarker *)nextMarkerForCharacterOffset:(CharacterOffset&)characterOffset
{
    CheckedPtr cache = self.axBackingObject->axObjectCache();
    if (!cache)
        return nil;

    auto textMarkerData = cache->textMarkerDataForNextCharacterOffset(characterOffset);
    if (!textMarkerData.objectID)
        return nil;
    return adoptNS([[WebAccessibilityTextMarker alloc] initWithTextMarker:&textMarkerData cache:cache]).autorelease();
}

- (WebAccessibilityTextMarker *)previousMarkerForCharacterOffset:(CharacterOffset&)characterOffset
{
    CheckedPtr cache = self.axBackingObject->axObjectCache();
    if (!cache)
        return nil;

    auto textMarkerData = cache->textMarkerDataForPreviousCharacterOffset(characterOffset);
    if (!textMarkerData.objectID)
        return nil;
    return adoptNS([[WebAccessibilityTextMarker alloc] initWithTextMarker:&textMarkerData cache:cache]).autorelease();
}

- (std::optional<SimpleRange>)rangeForTextMarkers:(NSArray *)textMarkers
{
    if ([textMarkers count] != 2)
        return std::nullopt;

    WebAccessibilityTextMarker *startMarker = [textMarkers objectAtIndex:0];
    WebAccessibilityTextMarker *endMarker = [textMarkers objectAtIndex:1];

    if (![startMarker isKindOfClass:[WebAccessibilityTextMarker class]] || ![endMarker isKindOfClass:[WebAccessibilityTextMarker class]])
        return std::nullopt;

    CheckedPtr cache = self.axBackingObject->axObjectCache();
    if (!cache)
        return std::nullopt;

    CharacterOffset startCharacterOffset = [startMarker characterOffset];
    CharacterOffset endCharacterOffset = [endMarker characterOffset];
    return cache->rangeForUnorderedCharacterOffsets(startCharacterOffset, endCharacterOffset);
}

- (NSInteger)lengthForTextMarkers:(NSArray *)textMarkers
{
    if (![self _prepareAccessibilityCall])
        return 0;

    auto range = [self rangeForTextMarkers:textMarkers];
    return range ? AXObjectCache::lengthForRange(*range) : 0;
}

- (WebAccessibilityTextMarker *)startOrEndTextMarkerForTextMarkers:(NSArray *)textMarkers isStart:(BOOL)isStart
{
    if (![self _prepareAccessibilityCall])
        return nil;

    auto range = [self rangeForTextMarkers:textMarkers];
    if (!range)
        return nil;

    return [WebAccessibilityTextMarker startOrEndTextMarkerForRange:range isStart:isStart cache:protect(self.axBackingObject->axObjectCache())];
}

- (NSArray *)textMarkerRangeForMarkers:(NSArray *)textMarkers
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return [self textMarkersForRange:[self rangeForTextMarkers:textMarkers]];
}

- (NSArray *)textMarkersForRange:(const std::optional<SimpleRange>&)range
{
    if (!range)
        return nil;

    CheckedPtr cache = self.axBackingObject->axObjectCache();
    WebAccessibilityTextMarker* start = [WebAccessibilityTextMarker startOrEndTextMarkerForRange:range isStart:YES cache:cache];
    WebAccessibilityTextMarker* end = [WebAccessibilityTextMarker startOrEndTextMarkerForRange:range isStart:NO cache:cache];
    if (!start || !end)
        return nil;
    return @[start, end];
}

- (NSString *)accessibilityExpandedTextValue
{
    if (![self _prepareAccessibilityCall])
        return nil;

    String expandedText = protect(self.axBackingObject)->expandedTextValue();
    if (expandedText.isEmpty()) {
        // Table cells aren't accessibility elements on iOS, so expose a header cell's abbr on the text inside it.
        if (RefPtr tableCell = [self tableCellParent])
            expandedText = tableCell->expandedTextValue();
    }
    return expandedText.createNSString().autorelease();
}

- (NSString *)accessibilityIdentifier
{
    if (![self _prepareAccessibilityCall])
        return nil;
    return protect(self.axBackingObject)->identifierAttribute().createNSString().autorelease();
}

- (BOOL)accessibilityIsInsertion
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return Accessibility::findAncestor(*protect(self.axBackingObject), false, [] (const auto& object) {
        return object.role() == AccessibilityRole::Insertion;
    }) != nullptr;
}

- (BOOL)accessibilityIsDeletion
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return Accessibility::findAncestor(*protect(self.axBackingObject), false, [] (const auto& object) {
        return object.role() == AccessibilityRole::Deletion;
    }) != nullptr;
}

- (BOOL)accessibilityIsFirstItemInSuggestion
{
    if (![self _prepareAccessibilityCall])
        return NO;

    RefPtr<AccessibilityObject> object = self.axBackingObject;
    RefPtr parent = object->parentObjectUnignored();

    while (parent) {
        const auto& children = parent->unignoredChildren();
        if (children.isEmpty() || children[0].ptr() != object.get())
            return NO;
        if (parent->role() == AccessibilityRole::Suggestion)
            return YES;
        object = parent;
        parent = object->parentObjectUnignored();
    }
    return NO;
}

- (BOOL)accessibilityIsLastItemInSuggestion
{
    if (![self _prepareAccessibilityCall])
        return NO;

    RefPtr<AccessibilityObject> object = self.axBackingObject;
    RefPtr parent = object->parentObjectUnignored();

    while (parent) {
        const auto& children = parent->unignoredChildren();
        if (children.isEmpty() || children.last().ptr() != object.get())
            return NO;
        if (parent->role() == AccessibilityRole::Suggestion)
            return YES;
        object = parent;
        parent = object->parentObjectUnignored();
    }
    return NO;
}

- (BOOL)accessibilityIsMarkAnnotation
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return ancestorWithRole(*protect(self.axBackingObject), { AccessibilityRole::Mark }) != nullptr;
}

- (BOOL)_accessibilityIsFrameGeometryInitialized
{
    if (![self _prepareAccessibilityCall])
        return NO;

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    return protect(self.axBackingObject)->isFrameGeometryInitialized();
#else
    return YES;
#endif
}

- (BOOL)_accessibilityIsSwitch
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return self.axBackingObject->isSwitch();
}

- (NSArray<NSString *> *)accessibilitySpeechHint
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return [self baseAccessibilitySpeechHint];
}

- (BOOL)accessibilityARIAIsBusy
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->isBusy();
}

- (NSString *)accessibilityARIALiveRegionStatus
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->liveRegionStatus().createNSString().autorelease();
}

- (NSString *)accessibilityARIARelevantStatus
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->liveRegionRelevant().createNSString().autorelease();
}

- (BOOL)accessibilityARIALiveRegionIsAtomic
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->liveRegionAtomic();
}

- (BOOL)accessibilitySupportsARIAPressed
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->supportsPressed();
}

- (BOOL)accessibilityIsPressed
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->isPressed();
}

- (BOOL)accessibilitySupportsARIAExpanded
{
    if (![self _prepareAccessibilityCall])
        return NO;

    // Since details element is ignored on iOS, we should expose the expanded status on its
    // summary's accessible children.
    if (RefPtr detailParent = [self detailParentForSummaryObject:*self.axBackingObject])
        return detailParent->supportsExpanded();

    if (RefPtr treeItemParent = [self treeItemParentForObject:protect(self.axBackingObject).get()])
        return treeItemParent->supportsExpanded();

    RefPtr<AccessibilityObject> backingObject = self.axBackingObject;
    if (!backingObject->supportsExpanded()) {
        if (RefPtr row = [self expandableRowAncestorForObject:backingObject.get()])
            return row->supportsExpanded();
    }
    return backingObject->supportsExpanded();
}

- (BOOL)accessibilityIsExpanded
{
    if (![self _prepareAccessibilityCall])
        return NO;

    // Since details element is ignored on iOS, we should expose the expanded status on its
    // summary's accessible children.
    if (RefPtr detailParent = [self detailParentForSummaryObject:*self.axBackingObject])
        return detailParent->isExpanded();

    if (RefPtr treeItemParent = [self treeItemParentForObject:protect(self.axBackingObject).get()])
        return treeItemParent->isExpanded();

    RefPtr<AccessibilityObject> backingObject = self.axBackingObject;
    if (!backingObject->supportsExpanded()) {
        if (RefPtr row = [self expandableRowAncestorForObject:backingObject.get()])
            return row->isExpanded();
    }
    return backingObject->isExpanded();
}

- (BOOL)accessibilityIsShowingValidationMessage
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->isShowingValidationMessage();
}

- (NSString *)accessibilityInvalidStatus
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->invalidStatusIncludingInferred().createNSString().autorelease();
}

- (NSString *)accessibilityCurrentState
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (backingObject->supportsCurrent() || backingObject->isControl() || backingObject->isLink())
        return backingObject->currentValue().createNSString().autorelease();

    // Containers like list items are not accessibility elements on iOS when they contain text, so expose their current state on their accessible children.
    for (RefPtr ancestor = backingObject->parentObjectUnignored(); ancestor && !ancestor->isWebArea() && !ancestor->isList(); ancestor = ancestor->parentObjectUnignored()) {
        if (ancestor->supportsCurrent())
            return ancestor->currentValue().createNSString().autorelease();
        if ([protect(ancestor->wrapper()) isAccessibilityElement])
            break;
    }
    return backingObject->currentValue().createNSString().autorelease();
}

- (NSString *)accessibilitySortDirection
{
    if (![self _prepareAccessibilityCall])
        return nil;

    switch (protect(self.axBackingObject)->sortDirectionIncludingAncestors()) {
    case AccessibilitySortDirection::Ascending:
        return @"AXAscendingSortDirection";
    case AccessibilitySortDirection::Descending:
        return @"AXDescendingSortDirection";
    default:
        return @"AXUnknownSortDirection";
    }
}

- (WebAccessibilityObjectWrapper *)accessibilityMathRootIndexObject
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr rootIndex = protect(self.axBackingObject)->mathRootIndexObject();
    return rootIndex ? protect(rootIndex->wrapper()).autorelease() : nil;
}

- (NSArray *)accessibilityMathRadicand
{
    if (![self _prepareAccessibilityCall])
        return nil;

    auto radicand = protect(self.axBackingObject)->mathRadicand();
    return radicand ? makeNSArray(*radicand) : nil;
}

- (WebAccessibilityObjectWrapper *)accessibilityMathNumeratorObject
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr numerator = protect(self.axBackingObject)->mathNumeratorObject();
    return numerator ? protect(numerator->wrapper()).autorelease() : nil;
}

- (WebAccessibilityObjectWrapper *)accessibilityMathDenominatorObject
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr denominator = protect(self.axBackingObject)->mathDenominatorObject();
    return denominator ? protect(denominator->wrapper()).autorelease() : nil;
}

- (WebAccessibilityObjectWrapper *)accessibilityMathBaseObject
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr base = protect(self.axBackingObject)->mathBaseObject();
    return base ? protect(base->wrapper()).autorelease() : nil;
}

- (WebAccessibilityObjectWrapper *)accessibilityMathSubscriptObject
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr subscript = protect(self.axBackingObject)->mathSubscriptObject();
    return subscript ? protect(subscript->wrapper()).autorelease() : nil;
}

- (WebAccessibilityObjectWrapper *)accessibilityMathSuperscriptObject
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr superscript = protect(self.axBackingObject)->mathSuperscriptObject();
    return superscript ? protect(superscript->wrapper()).autorelease() : nil;
}

- (WebAccessibilityObjectWrapper *)accessibilityMathUnderObject
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr under = protect(self.axBackingObject)->mathUnderObject();
    return under ? protect(under->wrapper()).autorelease() : nil;
}

- (WebAccessibilityObjectWrapper *)accessibilityMathOverObject
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr over = protect(self.axBackingObject)->mathOverObject();
    return over ? protect(over->wrapper()).autorelease() : nil;
}

- (NSString *)accessibilityPlatformMathSubscriptKey
{
    return @"AXMSubscriptObject";
}

- (NSString *)accessibilityPlatformMathSuperscriptKey
{
    return @"AXMSuperscriptObject";
}

- (NSArray *)accessibilityMathPostscripts
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return [self accessibilityMathPostscriptPairs];
}

- (NSArray *)accessibilityMathPrescripts
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return [self accessibilityMathPrescriptPairs];
}

- (NSString *)accessibilityMathFencedOpenString
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->mathFencedOpenString().createNSString().autorelease();
}

- (NSString *)accessibilityMathFencedCloseString
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->mathFencedCloseString().createNSString().autorelease();
}

- (NSString *)accessibilityMathEncloseNotation
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->mathEncloseNotation().createNSString().autorelease();
}

- (BOOL)accessibilityIsMathTopObject
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return self.axBackingObject->role() == AccessibilityRole::DocumentMath;
}

- (NSInteger)accessibilityMathLineThickness
{
    if (![self _prepareAccessibilityCall])
        return 0;

    return protect(self.axBackingObject)->mathLineThickness();
}

- (NSString *)accessibilityMathType
{
    if (![self _prepareAccessibilityCall])
        return nil;

    RefPtr<AccessibilityObject> object = self.axBackingObject;
    if (object->role() == AccessibilityRole::MathElement) {
        if (object->isMathFraction())
            return @"AXMathFraction";
        if (object->isMathFenced())
            return @"AXMathFenced";
        if (object->isMathSubscriptSuperscript())
            return @"AXMathSubscriptSuperscript";
        if (object->isMathRow())
            return @"AXMathRow";
        if (object->isMathUnderOver())
            return @"AXMathUnderOver";
        if (object->isMathSquareRoot())
            return @"AXMathSquareRoot";
        if (object->isMathRoot())
            return @"AXMathRoot";
        if (object->isMathText())
            return @"AXMathText";
        if (object->isMathNumber())
            return @"AXMathNumber";
        if (object->isMathIdentifier())
            return @"AXMathIdentifier";
        if (object->isMathTable())
            return @"AXMathTable";
        if (object->isMathTableRow())
            return @"AXMathTableRow";
        if (object->isMathTableCell())
            return @"AXMathTableCell";
        if (object->isMathFenceOperator())
            return @"AXMathFenceOperator";
        if (object->isMathSeparatorOperator())
            return @"AXMathSeparatorOperator";
        if (object->isMathOperator())
            return @"AXMathOperator";
        if (object->isMathMultiscript())
            return @"AXMathMultiscript";
    }

    return nil;
}

- (CGPoint)accessibilityClickPoint
{
    return protect(self.axBackingObject)->clickPoint();
}

- (NSString *)description
{
    return [NSString stringWithFormat:@"%@: %@", [self class], [self accessibilityLabel]];
}

- (AccessibilityOrientation)accessibilityOrientation
{
    if (![self _prepareAccessibilityCall])
        return AccessibilityOrientation::Undefined;

    std::optional defaultOrientation = self.axBackingObject->defaultOrientation();
    // If we don't have a default orientation (unknown or otherwise), don't expose anything.
    if (!defaultOrientation)
        return AccessibilityOrientation::Undefined;

    // If the orientation is the default, we don't need to share that with ATs.
    std::optional orientation = protect(self.axBackingObject)->orientation();
    return orientation && *orientation == *defaultOrientation ? AccessibilityOrientation::Undefined : *orientation;
}

- (BOOL)accessibilitySupportsKeyboardShortcuts
{
    if (![self _prepareAccessibilityCall])
        return NO;

    return protect(self.axBackingObject)->supportsKeyShortcuts();
}

- (NSString *)accessibilityKeyboardShortcuts
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return protect(self.axBackingObject)->keyShortcutsPlatformString().createNSString().autorelease();
}

- (NSArray *)_associatedActionElements
{
    if (![self _prepareAccessibilityCall])
        return nil;

    return makeNSArray(protect(self.axBackingObject)->associatedActionElements());
}

- (NSArray<UIAccessibilityCustomAction *> *)accessibilityCustomActions
{
    if (![self _prepareAccessibilityCall])
        return nil;

    auto actionsData = [self baseAccessibilityCustomActionsData];
    if (actionsData.isEmpty())
        return nil;

    RetainPtr<NSMutableArray<UIAccessibilityCustomAction *>> actions = adoptNS([[NSMutableArray alloc] init]);
    for (auto& actionData : borrow(actionsData)) {
        auto treeID = actionData.treeID;
        auto targetID = actionData.targetID;
        RetainPtr action = adoptNS([PAL::allocUIAccessibilityCustomActionInstance() initWithName:actionData.name.createNSString().get() actionHandler:^BOOL(UIAccessibilityCustomAction *) {
            return Accessibility::performCustomActionPress(treeID, targetID);
        }]);
        [actions addObject:action.get()];
    }

    return actions.autorelease();
}

@end

#endif // PLATFORM(IOS_FAMILY)
