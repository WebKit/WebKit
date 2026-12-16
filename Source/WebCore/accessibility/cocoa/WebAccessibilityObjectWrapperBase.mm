/*
 * Copyright (C) 2008, 2009, 2010, 2011 Apple Inc. All rights reserved.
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
#import "WebAccessibilityObjectWrapperBase.h"

#import "AXCoreObject.h"
#import "AXIsolatedObject.h"
#import "AXLoggerBase.h"
#import "AXObjectCache.h"
#import "AXRemoteFrame.h"
#import "AXSearchManager.h"
#import "AXTextMarker.h"
#import "AXUtilities.h"
#import "AccessibilityRenderObject.h"
#import "AccessibilityScrollView.h"
#import "AccessibilitySpinButton.h"
#import "AccessibilityTableColumn.h"
#import "BoundaryPointInlines.h"
#import "CocoaAccessibilityConstants.h"
#import "ColorMac.h"
#import "ContextMenuController.h"
#import "Editing.h"
#import "FrameDestructionObserverInlines.h"
#import "FrameSelection.h"
#import "LayoutRect.h"
#import "LocalFrameInlines.h"
#import "LocalizedStrings.h"
#import "Logging.h"
#import "Page.h"
#import "RenderText.h"
#import "RenderTextControl.h"
#import "RenderView.h"
#import "RenderWidget.h"
#import "ScrollView.h"
#import "TextCheckerClient.h"
#import "TextIterator.h"
#import "VisibleUnits.h"
#import <Accessibility/Accessibility.h>
#import <wtf/Borrow.h>
#import <wtf/ObjCRuntimeExtras.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/cocoa/VectorCocoa.h>

#if PLATFORM(MAC)
#import <AppKit/NSAccessibilityConstants.h>
#import "WebAccessibilityObjectWrapperMac.h"
#else
#import "WebAccessibilityObjectWrapperIOS.h"
#endif

#import <pal/cocoa/AccessibilitySoftLink.h>

#if HAVE(ACCESSIBILITY_FRAMEWORK)
SPECIALIZE_OBJC_TYPE_TRAITS(AXCustomContent, PAL::getAXCustomContentClassSingleton())
#endif

using namespace WebCore;

// Search Keys
#ifndef NSAccessibilityAnyTypeSearchKey
#define NSAccessibilityAnyTypeSearchKey @"AXAnyTypeSearchKey"
#endif

#ifndef NSAccessibilityArticleSearchKey
#define NSAccessibilityArticleSearchKey @"AXArticleSearchKey"
#endif

#ifndef NSAccessibilityBlockquoteSameLevelSearchKey
#define NSAccessibilityBlockquoteSameLevelSearchKey @"AXBlockquoteSameLevelSearchKey"
#endif

#ifndef NSAccessibilityBlockquoteSearchKey
#define NSAccessibilityBlockquoteSearchKey @"AXBlockquoteSearchKey"
#endif

#ifndef NSAccessibilityBoldFontSearchKey
#define NSAccessibilityBoldFontSearchKey @"AXBoldFontSearchKey"
#endif

#ifndef NSAccessibilityButtonSearchKey
#define NSAccessibilityButtonSearchKey @"AXButtonSearchKey"
#endif

#ifndef NSAccessibilityCheckBoxSearchKey
#define NSAccessibilityCheckBoxSearchKey @"AXCheckBoxSearchKey"
#endif

#ifndef NSAccessibilityControlSearchKey
#define NSAccessibilityControlSearchKey @"AXControlSearchKey"
#endif

#ifndef NSAccessibilityDifferentTypeSearchKey
#define NSAccessibilityDifferentTypeSearchKey @"AXDifferentTypeSearchKey"
#endif

#ifndef NSAccessibilityFontChangeSearchKey
#define NSAccessibilityFontChangeSearchKey @"AXFontChangeSearchKey"
#endif

#ifndef NSAccessibilityFontColorChangeSearchKey
#define NSAccessibilityFontColorChangeSearchKey @"AXFontColorChangeSearchKey"
#endif

#ifndef NSAccessibilityFrameSearchKey
#define NSAccessibilityFrameSearchKey @"AXFrameSearchKey"
#endif

#ifndef NSAccessibilityGraphicSearchKey
#define NSAccessibilityGraphicSearchKey @"AXGraphicSearchKey"
#endif

#ifndef NSAccessibilityHeadingLevel1SearchKey
#define NSAccessibilityHeadingLevel1SearchKey @"AXHeadingLevel1SearchKey"
#endif

#ifndef NSAccessibilityHeadingLevel2SearchKey
#define NSAccessibilityHeadingLevel2SearchKey @"AXHeadingLevel2SearchKey"
#endif

#ifndef NSAccessibilityHeadingLevel3SearchKey
#define NSAccessibilityHeadingLevel3SearchKey @"AXHeadingLevel3SearchKey"
#endif

#ifndef NSAccessibilityHeadingLevel4SearchKey
#define NSAccessibilityHeadingLevel4SearchKey @"AXHeadingLevel4SearchKey"
#endif

#ifndef NSAccessibilityHeadingLevel5SearchKey
#define NSAccessibilityHeadingLevel5SearchKey @"AXHeadingLevel5SearchKey"
#endif

#ifndef NSAccessibilityHeadingLevel6SearchKey
#define NSAccessibilityHeadingLevel6SearchKey @"AXHeadingLevel6SearchKey"
#endif

#ifndef NSAccessibilityHeadingSameLevelSearchKey
#define NSAccessibilityHeadingSameLevelSearchKey @"AXHeadingSameLevelSearchKey"
#endif

#ifndef NSAccessibilityHeadingSearchKey
#define NSAccessibilityHeadingSearchKey @"AXHeadingSearchKey"
#endif

#ifndef NSAccessibilityHighlightedSearchKey
#define NSAccessibilityHighlightedSearchKey @"AXHighlightedSearchKey"
#endif

#ifndef NSAccessibilityFormFieldWithErrorSearchKey
#define NSAccessibilityFormFieldWithErrorSearchKey @"AXFormFieldWithErrorSearchKey"
#endif

#ifndef NSAccessibilityKeyboardFocusableSearchKey
#define NSAccessibilityKeyboardFocusableSearchKey @"AXKeyboardFocusableSearchKey"
#endif

#ifndef NSAccessibilityItalicFontSearchKey
#define NSAccessibilityItalicFontSearchKey @"AXItalicFontSearchKey"
#endif

#ifndef NSAccessibilityLandmarkSearchKey
#define NSAccessibilityLandmarkSearchKey @"AXLandmarkSearchKey"
#endif

#ifndef NSAccessibilityLinkSearchKey
#define NSAccessibilityLinkSearchKey @"AXLinkSearchKey"
#endif

#ifndef NSAccessibilityListSearchKey
#define NSAccessibilityListSearchKey @"AXListSearchKey"
#endif

#ifndef NSAccessibilityLiveRegionSearchKey
#define NSAccessibilityLiveRegionSearchKey @"AXLiveRegionSearchKey"
#endif

#ifndef NSAccessibilityMisspelledWordSearchKey
#define NSAccessibilityMisspelledWordSearchKey @"AXMisspelledWordSearchKey"
#endif

#ifndef NSAccessibilityOutlineSearchKey
#define NSAccessibilityOutlineSearchKey @"AXOutlineSearchKey"
#endif

#ifndef NSAccessibilityPlainTextSearchKey
#define NSAccessibilityPlainTextSearchKey @"AXPlainTextSearchKey"
#endif

#ifndef NSAccessibilityRadioGroupSearchKey
#define NSAccessibilityRadioGroupSearchKey @"AXRadioGroupSearchKey"
#endif

#ifndef NSAccessibilitySameTypeSearchKey
#define NSAccessibilitySameTypeSearchKey @"AXSameTypeSearchKey"
#endif

#ifndef NSAccessibilityStaticTextSearchKey
#define NSAccessibilityStaticTextSearchKey @"AXStaticTextSearchKey"
#endif

#ifndef NSAccessibilityStyleChangeSearchKey
#define NSAccessibilityStyleChangeSearchKey @"AXStyleChangeSearchKey"
#endif

#ifndef NSAccessibilityTableSameLevelSearchKey
#define NSAccessibilityTableSameLevelSearchKey @"AXTableSameLevelSearchKey"
#endif

#ifndef NSAccessibilityTableSearchKey
#define NSAccessibilityTableSearchKey @"AXTableSearchKey"
#endif

#ifndef NSAccessibilityTextFieldSearchKey
#define NSAccessibilityTextFieldSearchKey @"AXTextFieldSearchKey"
#endif

#ifndef NSAccessibilityUnderlineSearchKey
#define NSAccessibilityUnderlineSearchKey @"AXUnderlineSearchKey"
#endif

#ifndef NSAccessibilityUnvisitedLinkSearchKey
#define NSAccessibilityUnvisitedLinkSearchKey @"AXUnvisitedLinkSearchKey"
#endif

#ifndef NSAccessibilityVisitedLinkSearchKey
#define NSAccessibilityVisitedLinkSearchKey @"AXVisitedLinkSearchKey"
#endif

static NSArray *convertMathPairsToNSArray(const AccessibilityObject::AccessibilityMathMultiscriptPairs& pairs, NSString *subscriptKey, NSString *superscriptKey)
{
    return createNSArray(pairs, [&] (auto& pair) {
        std::array<WebAccessibilityObjectWrapper *, 2> wrappers;
        std::array<NSString *, 2> keys;
        NSUInteger count = 0;
        RefPtr first = pair.first;
        if (first && first->wrapper() && !first->isIgnored()) {
            wrappers[0] = first->wrapper();
            keys[0] = subscriptKey;
            count = 1;
        }
        RefPtr second = pair.second;
        if (second && second->wrapper() && !second->isIgnored()) {
            wrappers[count] = second->wrapper();
            keys[count] = superscriptKey;
            count += 1;
        }
        return adoptNS([[NSDictionary alloc] initWithObjects:wrappers.data() forKeys:keys.data() count:count]);
    }).autorelease();
}

NSArray *makeNSArray(const WebCore::AXCoreObject::AccessibilityChildrenVector& children, BOOL returnPlatformElements)
{
    return createNSArray(children, [returnPlatformElements] (const auto& child) -> RetainPtr<id> {
        RetainPtr wrapper = child->wrapper();
        // We want to return the attachment view instead of the object representing the attachment,
        // otherwise, we get palindrome errors in the AX hierarchy.
        if (child->isAttachment()) {
            if (RetainPtr<id> attachmentView = wrapper.get().attachmentView)
                return attachmentView;
        } else if (child->isRemoteFrame() && returnPlatformElements)
            return child->remoteFramePlatformElement();

        return wrapper;
    }).autorelease();
}

namespace WebCore {

struct PreformattedParagraph {
    AXTextMarkerRange range;
    String text;
};

static Vector<PreformattedParagraph> preformattedParagraphs(AXCoreObject& object)
{
    if (!object.isStaticText())
        return { };

    Vector<PreformattedParagraph> paragraphs;
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    if (RefPtr isolatedObject = dynamicDowncast<AXIsolatedObject>(object)) {
        // Text runs keep the newlines of text whose style preserves them, and text markers of an isolated object are offsets into its runs.
        const auto* runs = isolatedObject->textRuns();
        if (!runs || runs->text.find('\n') == notFound)
            return { };
        for (auto [start, end] : preformattedParagraphOffsets(StringView { runs->text }))
            paragraphs.append({ AXTextMarkerRange { isolatedObject->treeID(), isolatedObject->objectID(), start, end }, runs->text.substring(start, end - start) });
        return paragraphs;
    }
#endif

    RefPtr liveObject = dynamicDowncast<AccessibilityObject>(object);
    CheckedPtr renderText = liveObject ? dynamicDowncast<RenderText>(liveObject->renderer()) : nullptr;
    auto offsets = renderText ? preformattedParagraphOffsets(*renderText) : Vector<std::pair<unsigned, unsigned>> { };
    RefPtr textNode = offsets.isEmpty() ? nullptr : renderText->textNode();
    if (!textNode)
        return { };

    String text = renderText->text();
    for (auto [start, end] : offsets)
        paragraphs.append({ AXTextMarkerRange { std::optional<SimpleRange> { SimpleRange { { *textNode, start }, { *textNode, end } } } }, text.substring(start, end - start) });
    return paragraphs;
}

} // namespace WebCore

#if PLATFORM(IOS_FAMILY)
@interface NSObject (WebAccessibilityPreformattedParagraph)
- (uint64_t)accessibilityTraits;
@end
#endif

@interface WebAccessibilityPreformattedParagraph ()
- (instancetype)initWithContainer:(WebAccessibilityObjectWrapperBase *)container index:(NSUInteger)index text:(NSString *)text;
@end

@interface WebAccessibilityObjectWrapperBase ()
- (Vector<WebCore::PreformattedParagraph>)_preformattedParagraphs;
- (CGRect)_screenFrameForTextMarkerRange:(const WebCore::AXTextMarkerRange&)range;
@end

@implementation WebAccessibilityObjectWrapperBase

- (id)initWithAccessibilityObject:(AccessibilityObject&)axObject
{
    AX_ASSERT(isMainThread());

    if (!(self = [super init]))
        return nil;
    [self attachAXObject:axObject];
    return self;
}

- (void)attachAXObject:(AccessibilityObject&)axObject
{
    // Once a wrapper becomes associated with an object, it shouldn't ever be associated with any other one.
    // The only acceptable scenario is when a new instance of the "same" object (as determined by the objectID)
    // is created and attached to this wrapper, replacing it.
    AX_ASSERT(!m_axObject || m_axObject->objectID() == axObject.objectID());
    m_axObject = axObject;
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
- (void)attachIsolatedObject:(AXIsolatedObject&)newObject
{
    AX_ASSERT(!isMainThread());
    // FIXME: Can hit this almost 100% of the time on google.com with ENABLE(ACCESSIBILITY_LOCAL_FRAME).
    AX_ASSERT(!m_isolatedObject || m_isolatedObject->objectID() == newObject.objectID());

    m_isolatedObject = newObject;
    m_isolatedObjectInitialized = true;
}

- (BOOL)hasIsolatedObject
{
    return m_isolatedObjectInitialized.load();
}
#endif

- (void)detach
{
    AX_ASSERT(isMainThread());
    m_axObject = nullptr;

    Locker locker { m_preformattedParagraphsLock };
    m_preformattedParagraphElements = nil;
    m_preformattedParagraphTexts.clear();
    m_hasPreformattedParagraphElements = false;
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
- (void)detachIsolatedObject:(AccessibilityDetachmentType)detachmentType
{
    m_isolatedObject = nullptr;
    m_isolatedObjectInitialized = false;
}
#endif

#if PLATFORM(MAC)
- (WebCore::AXCoreObject*)updateObjectBackingStore
{
    // Calling updateBackingStore() can invalidate this element so self must be retained.
    // If it does become invalidated, self.axBackingObject will be nil.
    retainPtr(self).autorelease();

    {
        // Explicitly scope this RefPtr. Otherwise, if we get to the end of this method,
        // and this RefPtr was the last strong-ref, self.axBackingObject would return a
        // pointer to an object destroyed when this RefPtr is destroyed.
        RefPtr<AXCoreObject> backingObject = self.axBackingObject;
        if (!backingObject) {
            if (!isMainThread()) {
                // It's possible our backing object just hasn't been attached yet.
                // Try again after making sure all isolated trees are up-to-date, which could
                // attach an object to this wrapper.
                AXTreeStore<AXIsolatedTree>::applyPendingChangesForAllIsolatedTrees();
                return m_isolatedObject.get();
            }
            return nil;
        }
        backingObject->updateBackingStore();
    }
    return self.axBackingObject;
}
#else
- (BOOL)_prepareAccessibilityCall
{
    // rdar://7980318 if we start a call, then block in WebThreadLock(), then we're dealloced on another, thread, we could
    // crash, so we should retain ourself for the duration of usage here.
    retainPtr(self).autorelease();

    WebThreadLock();

    // If we came back from our thread lock and we were detached, we will no longer have an self.axBackingObject.
    if (!self.axBackingObject)
        return NO;

    protect(self.axBackingObject)->updateBackingStore();
    if (!self.axBackingObject)
        return NO;

    return YES;
}
#endif

- (NSString *)description
{
    if (RefPtr<AXCoreObject> backingObject = self.axBackingObject) {
        RetainPtr<NSString> backingDescription = backingObject->debugDescription().createNSString().autorelease();
        return [NSString stringWithFormat:@"wrapper %p { object %@ }", self, backingDescription.get()];
    }
    return [NSString stringWithFormat:@"%@ (null backing object)", [super description]];
}

- (NSString *)debugDescription
{
    return [self description];
}

- (id)attachmentView
{
    return nil;
}

- (WebCore::AXCoreObject*)axBackingObject
{
    if (isMainThread())
        return m_axObject.get();

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    // FIXME: We sometimes hit this assert in tests, so add an exception
    // that we should eventually try to remove. It seems like the test runner's AX
    // thread can have in-flight functions that execute after accessibility
    // is disabled between tests, reaching here with isolated tree mode off.
    //
    // Based on logging, it appears a function queued from one test can end up
    // running in another. But I tried draining the AXThread's m_functions between
    // tests in resetToConsistentState() and that didn't fix it, so there may be
    // something else going on.
    AX_ASSERT(AXObjectCache::isIsolatedTreeEnabled() || AXObjectCache::clientIsInTestMode());
    return m_isolatedObject.get();
#else
    AX_ASSERT_NOT_REACHED();
    return nullptr;
#endif
}

- (BOOL)isIsolatedObject
{
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    RefPtr backingObject = dynamicDowncast<AccessibilityObject>(self.baseUpdateBackingStore);
    return backingObject && backingObject->isAXIsolatedObjectInstance();
#else
    return NO;
#endif
}

- (NSArray<NSString *> *)baseAccessibilitySpeechHint
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return nil;
    return [backingObject->speechHint().createNSString() componentsSeparatedByString:@" "];
}

#if HAVE(ACCESSIBILITY_FRAMEWORK)
#if PLATFORM(MAC)
static NSString * const extendedDescriptionLanguageAttributeKey = @"AXLanguage";
#else
static NSString * const extendedDescriptionLanguageAttributeKey = @"UIAccessibilitySpeechAttributeLanguage";
#endif

static String extendedDescriptionLanguage(AXCoreObject& object)
{
    for (const auto& describedBy : object.describedByObjects()) {
        auto language = describedBy->languageIncludingAncestors();
        if (!language.isEmpty())
            return language;
    }
    return object.languageIncludingAncestors();
}

- (NSArray<AXCustomContent *> *)accessibilityCustomContent
{
    RefPtr<AXCoreObject> backingObject = [self baseUpdateBackingStore];
    if (!backingObject)
        return nil;

    RetainPtr<NSMutableArray<AXCustomContent *>> accessibilityCustomContent = nil;
    auto extendedDescription = backingObject->extendedDescription();
    if (extendedDescription.length()) {
        accessibilityCustomContent = adoptNS([[NSMutableArray alloc] init]);
        Class customContentClass = PAL::getAXCustomContentClassSingleton();
        RetainPtr label = WEB_UI_STRING("description", "description detail").createNSString();
        RetainPtr value = extendedDescription.createNSString();
        RetainPtr<AXCustomContent> contentItem;
        if (auto language = extendedDescriptionLanguage(*backingObject); !language.isEmpty()) {
            RetainPtr attributedLabel = adoptNS([[NSAttributedString alloc] initWithString:label.get()]);
            RetainPtr attributedValue = adoptNS([[NSAttributedString alloc] initWithString:value.get() attributes:@{ extendedDescriptionLanguageAttributeKey: language.createNSString().get() }]);
            contentItem = checked_objc_cast<AXCustomContent>([customContentClass customContentWithAttributedLabel:attributedLabel.get() attributedValue:attributedValue.get()]);
        } else
            contentItem = checked_objc_cast<AXCustomContent>([customContentClass customContentWithLabel:label.get() value:value.get()]);
        // Set this to high, so that it's always spoken.
        [contentItem setImportance:AXCustomContentImportanceHigh];
        [accessibilityCustomContent addObject:contentItem];
    }

    return accessibilityCustomContent.autorelease();
}
#endif

- (NSString *)baseAccessibilityHelpText
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    return backingObject ? backingObject->helpTextAttributeValue().createNSString().autorelease() : nil;
}

struct PathConversionInfo {
    RetainPtr<WebAccessibilityObjectWrapperBase> wrapper;
    RetainPtr<CGMutablePathRef> path;
};

static void convertPathToScreenSpaceFunction(PathConversionInfo& conversion, const PathElement& element)
{
    RetainPtr<WebAccessibilityObjectWrapperBase> wrapper = conversion.wrapper;
    RetainPtr newPath = conversion.path;
    FloatRect rect;
    switch (element.type) {
    case PathElement::Type::MoveToPoint: {
        rect = FloatRect(element.points[0], FloatSize());
        CGPoint newPoint = [wrapper.get() convertRectToSpace:rect space:AccessibilityConversionSpace::Screen].origin;
        CGPathMoveToPoint(newPath.get(), nil, newPoint.x, newPoint.y);
        break;
    }
    case PathElement::Type::AddLineToPoint: {
        rect = FloatRect(element.points[0], FloatSize());
        CGPoint newPoint = [wrapper.get() convertRectToSpace:rect space:AccessibilityConversionSpace::Screen].origin;
        CGPathAddLineToPoint(newPath.get(), nil, newPoint.x, newPoint.y);
        break;
    }
    case PathElement::Type::AddQuadCurveToPoint: {
        rect = FloatRect(element.points[0], FloatSize());
        CGPoint newPoint1 = [wrapper.get() convertRectToSpace:rect space:AccessibilityConversionSpace::Screen].origin;

        rect = FloatRect(element.points[1], FloatSize());
        CGPoint newPoint2 = [wrapper.get() convertRectToSpace:rect space:AccessibilityConversionSpace::Screen].origin;
        CGPathAddQuadCurveToPoint(newPath.get(), nil, newPoint1.x, newPoint1.y, newPoint2.x, newPoint2.y);
        break;
    }
    case PathElement::Type::AddCurveToPoint: {
        rect = FloatRect(element.points[0], FloatSize());
        CGPoint newPoint1 = [wrapper.get() convertRectToSpace:rect space:AccessibilityConversionSpace::Screen].origin;

        rect = FloatRect(element.points[1], FloatSize());
        CGPoint newPoint2 = [wrapper.get() convertRectToSpace:rect space:AccessibilityConversionSpace::Screen].origin;

        rect = FloatRect(element.points[2], FloatSize());
        CGPoint newPoint3 = [wrapper.get() convertRectToSpace:rect space:AccessibilityConversionSpace::Screen].origin;
        CGPathAddCurveToPoint(newPath.get(), nil, newPoint1.x, newPoint1.y, newPoint2.x, newPoint2.y, newPoint3.x, newPoint3.y);
        break;
    }
    case PathElement::Type::CloseSubpath: {
        CGPathCloseSubpath(newPath.get());
        break;
    }
    }
}

- (CGPathRef)convertPathToScreenSpace:(const Path&)path
{
    auto convertedPath = adoptCF(CGPathCreateMutable());
    PathConversionInfo conversion = { retainPtr(self), convertedPath };
    path.applyElements([&conversion](const PathElement& pathElement) {
        convertPathToScreenSpaceFunction(conversion, pathElement);
    });
    return convertedPath.autorelease();
}

// Determine the visible range by checking intersection of unobscuredContentRect and a range of text by
// advancing forward by line from top and backwards by line from the bottom, until we have a visible range.
- (NSRange)accessibilityVisibleCharacterRange
{
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    if (!isMainThread()) {
        RefPtr<AXCoreObject> backingObject = self.baseUpdateBackingStore;
        if (!backingObject)
            return NSMakeRange(NSNotFound, 0);
        std::optional range = backingObject->visibleCharacterRange();
        return range ? *range : NSMakeRange(NSNotFound, 0);
    }
#endif

    RefPtr<AXCoreObject> backingObject = self.baseUpdateBackingStore;
    if (!backingObject)
        return NSMakeRange(NSNotFound, 0);

    auto elementRange = makeNSRange(backingObject->simpleRange());
    if (elementRange.location == NSNotFound)
        return elementRange;

    std::optional visibleRange = backingObject->visibleCharacterRange();
    if (!visibleRange || visibleRange->location == NSNotFound)
        return NSMakeRange(NSNotFound, 0);

    return NSMakeRange(visibleRange->location - elementRange.location, visibleRange->length);
}

- (id)_accessibilityWebDocumentView
{
    AX_ASSERT_NOT_REACHED();
    // Overridden by sub-classes
    return nil;
}

- (CGRect)convertRectToSpace:(const WebCore::FloatRect&)rect space:(AccessibilityConversionSpace)space
{
    RefPtr<AXCoreObject> backingObject = self.baseUpdateBackingStore;
    if (!backingObject)
        return CGRectZero;

    return backingObject->convertRectToPlatformSpace(rect, space);
}

NSRange makeNSRange(std::optional<SimpleRange> range)
{
    if (!range)
        return NSMakeRange(NSNotFound, 0);

    Ref document = range->start.document();
    RefPtr frame = document->frame();
    if (!frame)
        return NSMakeRange(NSNotFound, 0);

    RefPtr rootEditableElement = frame->selection().selection().rootEditableElement();
    RefPtr scope = rootEditableElement ? rootEditableElement : RefPtr { document->documentElement() };
    if (!scope)
        return NSMakeRange(NSNotFound, 0);

    // Mouse events may cause TSM to attempt to create an NSRange for a portion of the view
    // that is not inside the current editable region. These checks ensure we don't produce
    // potentially invalid data when responding to such requests.
    if (!scope->contains(range->start.container.ptr()) || !scope->contains(range->end.container.ptr()))
        return NSMakeRange(NSNotFound, 0);

    return NSMakeRange(characterCount({ { *scope, 0 }, range->start }), characterCount(*range));
}

std::optional<SimpleRange> makeDOMRange(Document* document, NSRange range)
{
    if (range.location == NSNotFound)
        return std::nullopt;

    // our critical assumption is that we are only called by input methods that
    // concentrate on a given area containing the selection
    // We have to do this because of text fields and textareas. The DOM for those is not
    // directly in the document DOM, so serialization is problematic. Our solution is
    // to use the root editable element of the selection start as the positional base.
    // That fits with AppKit's idea of an input context.
    RefPtr selectionRoot = document->frame()->selection().selection().rootEditableElement();
    RefPtr scope = selectionRoot ? selectionRoot : RefPtr { document->documentElement() };
    if (!scope)
        return std::nullopt;

    return resolveCharacterRange(makeRangeSelectingNodeContents(*scope), range);
}

- (WebCore::AXCoreObject*)baseUpdateBackingStore
{
#if PLATFORM(MAC)
    return self.updateObjectBackingStore;
#else
    if (![self _prepareAccessibilityCall])
        return nullptr;
    return self.axBackingObject;
#endif
}

- (NSArray<NSDictionary *> *)lineRectsAndText
{
    AX_ASSERT(isMainThread());

    RefPtr backingObject = dynamicDowncast<AccessibilityObject>(self.baseUpdateBackingStore);
    if (!backingObject)
        return nil;

    auto range = backingObject->simpleRange();
    if (!range)
        return nil;

    Vector<std::pair<IntRect, RetainPtr<NSAttributedString>>> lines;
    auto start = VisiblePosition { makeContainerOffsetPosition(range->start) };
    auto rangeEnd = VisiblePosition { makeContainerOffsetPosition(range->end) };
    while (!start.isNull() && start <= rangeEnd) {
        auto end = backingObject->nextLineEndPosition(start);
        if (end <= start)
            break;

        auto rect = backingObject->boundsForVisiblePositionRange({ start, end });

        auto lineRange = makeSimpleRange(start, end);
        if (!lineRange)
            break;

        auto content = backingObject->contentForRange(*lineRange, AXCoreObject::SpellCheck::Yes);
        auto text = adoptNS([[NSMutableAttributedString alloc] init]);
        for (id item in content.get()) {
            if (RetainPtr attributedString = dynamic_objc_cast<NSAttributedString>(item))
                [text appendAttributedString:attributedString];
            else if ([item isKindOfClass:WebAccessibilityObjectWrapper.class]) {
                RetainPtr wrapper = static_cast<WebAccessibilityObjectWrapper *>(item);
#if PLATFORM(MAC)
                RefPtr<AXCoreObject> object = [wrapper axBackingObject];
                if (!object)
                    continue;

                RetainPtr<NSString> label;
                switch (object->role()) {
                case AccessibilityRole::StaticText:
                    label = object->stringValue().createNSString();
                    break;
                case AccessibilityRole::Image: {
                    String name = object->title();
                    if (name.isEmpty())
                        name = object->descriptionAttributeValue();
                    label = name.createNSString();
                    break;
                }
                default:
                    break;
                }
#else
                RetainPtr<NSString> label = [wrapper accessibilityLabel];
#endif // PLATFORM(MAC)
                if (!label)
                    continue;

                auto attributedLabel = adoptNS([[NSAttributedString alloc] initWithString:label.get()]);
                [text appendAttributedString:attributedLabel.get()];
            }
        }
        lines.append({ rect, text });

        start = end;
        // If start is at a hard breakline "\n", move to the beginning of the next line.
        while (isEndOfLine(start)) {
            end = start.next();
            auto endOfLineRange = makeSimpleRange(start, end);
            if (!endOfLineRange)
                break;

            TextIterator it(*endOfLineRange);
            if (it.atEnd() || it.text().length() != 1 || it.text()[0] != '\n')
                break;

            start = end;
        }
    }

    if (lines.isEmpty())
        return nil;
    return createNSArray(lines, [self] (const auto& line) {
        return @{
            @"rect": makeNSValue<CGRect>([self convertRectToSpace:FloatRect(line.first) space:AccessibilityConversionSpace::Screen]),
            @"text": line.second.get()
        };
    }).autorelease();
}

- (NSString *)ariaLandmarkRoleDescription
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    return backingObject ? backingObject->ariaLandmarkRoleDescription().createNSString().autorelease() : nil;
}

- (NSString *)accessibilityPlatformMathSubscriptKey
{
    AX_ASSERT_NOT_REACHED();
    return nil;
}

- (NSString *)accessibilityPlatformMathSuperscriptKey
{
    AX_ASSERT_NOT_REACHED();
    return nil;
}

- (NSArray *)accessibilityMathPostscriptPairs
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return nil;

    AccessibilityObject::AccessibilityMathMultiscriptPairs pairs;
    backingObject->mathPostscripts(pairs);
    return convertMathPairsToNSArray(pairs, [self accessibilityPlatformMathSubscriptKey], [self accessibilityPlatformMathSuperscriptKey]);
}

- (NSArray *)accessibilityMathPrescriptPairs
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return nil;

    AccessibilityObject::AccessibilityMathMultiscriptPairs pairs;
    backingObject->mathPrescripts(pairs);
    return convertMathPairsToNSArray(pairs, [self accessibilityPlatformMathSubscriptKey], [self accessibilityPlatformMathSuperscriptKey]);
}

- (NSDictionary<NSString *, id> *)baseAccessibilityResolvedEditingStyles
{
    // We're only going to behave properly in this method if we're on the main-thread, since
    // that's the only time casting to AccessibilityObject is going to be successful.
    AX_ASSERT(isMainThread());

    RefPtr axObject = dynamicDowncast<AccessibilityObject>(self.axBackingObject);
    if (!axObject)
        return nil;

    NSMutableDictionary<NSString *, id> *results = [NSMutableDictionary dictionary];
    auto editingStyles = axObject->resolvedEditingStyles();
    for (String& key : borrow(editingStyles).keys()) {
        auto value = editingStyles.get(key);
        RetainPtr result = WTF::switchOn(value,
            [] (String& typedValue) -> RetainPtr<id> { return typedValue.createNSString(); },
            [] (bool& typedValue) -> RetainPtr<id> { return @(typedValue); },
            [] (int& typedValue) -> RetainPtr<id> { return @(typedValue); },
            [] (auto&) { return nil; }
        );
        results[key.createNSString().get()] = result.get();
    }
    return results;
}

- (Vector<CustomActionData>)baseAccessibilityCustomActionsData
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return { };

    auto actionElements = backingObject->associatedActionElements();
    if (actionElements.isEmpty())
        return { };

    Vector<CustomActionData> result(ReserveCapacityTag { }, actionElements.size());

    for (Ref actionElement : actionElements) {
        // Per the spec, action targets must have an accessible name.
        String actionName = actionElement->title();
        if (actionName.isEmpty())
            actionName = actionElement->description();
        if (actionName.isEmpty())
            continue;

        if (std::optional treeID = backingObject->treeID())
            result.append({ WTF::move(actionName), actionElement->objectID(), *treeID });
    }

    return result;
}

// This is set by DRT when it wants to listen for notifications.
static BOOL accessibilityShouldRepostNotifications;
+ (void)accessibilitySetShouldRepostNotifications:(BOOL)repost
{
    accessibilityShouldRepostNotifications = repost;
#if PLATFORM(COCOA)
    AXObjectCache::setShouldRepostNotificationsForTests(repost);
#endif
}

- (void)accessibilityPostedNotification:(NSString *)notificationName
{
    if (accessibilityShouldRepostNotifications)
        [self accessibilityPostedNotification:notificationName userInfo:nil];
}

static bool isValueTypeSupported(id value)
{
#if PLATFORM(MAC)
    if (value && CFGetTypeID((__bridge CFTypeRef)value) == AXTextMarkerGetTypeID())
        return true;
#endif // PLATFORM(MAC)

    return [value isKindOfClass:[NSString class]] || [value isKindOfClass:[NSAttributedString class]] || [value isKindOfClass:[NSNumber class]] || [value isKindOfClass:[WebAccessibilityObjectWrapperBase class]];
}

static NSArray *arrayRemovingNonSupportedTypes(NSArray *array)
{
    AX_ASSERT([array isKindOfClass:[NSArray class]]);
    auto mutableArray = adoptNS([array mutableCopy]);
    for (NSUInteger i = 0; i < [mutableArray count];) {
        id value = [mutableArray objectAtIndex:i];
        if (RetainPtr dictionaryValue = dynamic_objc_cast<NSDictionary>(value))
            [mutableArray replaceObjectAtIndex:i withObject:protect(dictionaryRemovingNonSupportedTypes(dictionaryValue))];
        else if (RetainPtr arrayValue = dynamic_objc_cast<NSArray>(value))
            [mutableArray replaceObjectAtIndex:i withObject:protect(arrayRemovingNonSupportedTypes(arrayValue))];
        else if (!isValueTypeSupported(value)) {
            [mutableArray removeObjectAtIndex:i];
            continue;
        }
        i++;
    }
    return mutableArray.autorelease();
}

static NSDictionary *dictionaryRemovingNonSupportedTypes(NSDictionary *dictionary)
{
    if (!dictionary)
        return nil;
    AX_ASSERT([dictionary isKindOfClass:[NSDictionary class]]);
    auto mutableDictionary = adoptNS([dictionary mutableCopy]);
    for (NSString *key in dictionary) {
        id value = [dictionary objectForKey:key];
        if (RetainPtr dictionaryValue = dynamic_objc_cast<NSDictionary>(value))
            [mutableDictionary setObject:protect(dictionaryRemovingNonSupportedTypes(dictionaryValue)) forKey:key];
        else if (RetainPtr arrayValue = dynamic_objc_cast<NSArray>(value))
            [mutableDictionary setObject:protect(arrayRemovingNonSupportedTypes(arrayValue)) forKey:key];
        else if (!isValueTypeSupported(value))
            [mutableDictionary removeObjectForKey:key];
    }
    return mutableDictionary.autorelease();
}

- (void)accessibilityPostedNotification:(NSString *)notificationName userInfo:(NSDictionary *)userInfo
{
    if (accessibilityShouldRepostNotifications) {
        AX_ASSERT(notificationName);
        RetainPtr supportedUserInfo = dictionaryRemovingNonSupportedTypes(userInfo);
        NSDictionary *info = [NSDictionary dictionaryWithObjectsAndKeys:notificationName, @"notificationName", supportedUserInfo.get(), @"userInfo", nil];
        [[NSNotificationCenter defaultCenter] postNotificationName:NSAccessibilityDRTNotificationNotification object:self userInfo:info];
    }
}

- (NSString *)innerHTML
{
    if (RefPtr<AXCoreObject> backingObject = self.axBackingObject)
        return backingObject->innerHTML().createNSString().autorelease();
    return nil;
}

- (NSString *)outerHTML
{
    if (RefPtr<AXCoreObject> backingObject = self.axBackingObject)
        return backingObject->outerHTML().createNSString().autorelease();
    return nil;
}

#pragma mark Search helpers

using AccessibilitySearchKeyMap = HashMap<String, AccessibilitySearchKey>;

struct SearchKeyEntry {
    String key;
    AccessibilitySearchKey value;
};

static AccessibilitySearchKeyMap* createAccessibilitySearchKeyMap()
{
    const std::array searchKeys {
        SearchKeyEntry { NSAccessibilityAnyTypeSearchKey, AccessibilitySearchKey::AnyType },
        SearchKeyEntry { NSAccessibilityArticleSearchKey, AccessibilitySearchKey::Article },
        SearchKeyEntry { NSAccessibilityBlockquoteSameLevelSearchKey, AccessibilitySearchKey::BlockquoteSameLevel },
        SearchKeyEntry { NSAccessibilityBlockquoteSearchKey, AccessibilitySearchKey::Blockquote },
        SearchKeyEntry { NSAccessibilityBoldFontSearchKey, AccessibilitySearchKey::BoldFont },
        SearchKeyEntry { NSAccessibilityButtonSearchKey, AccessibilitySearchKey::Button },
        SearchKeyEntry { NSAccessibilityCheckBoxSearchKey, AccessibilitySearchKey::Checkbox },
        SearchKeyEntry { NSAccessibilityControlSearchKey, AccessibilitySearchKey::Control },
        SearchKeyEntry { NSAccessibilityDifferentTypeSearchKey, AccessibilitySearchKey::DifferentType },
        SearchKeyEntry { NSAccessibilityFontChangeSearchKey, AccessibilitySearchKey::FontChange },
        SearchKeyEntry { NSAccessibilityFontColorChangeSearchKey, AccessibilitySearchKey::FontColorChange },
        SearchKeyEntry { NSAccessibilityFrameSearchKey, AccessibilitySearchKey::Frame },
        SearchKeyEntry { NSAccessibilityGraphicSearchKey, AccessibilitySearchKey::Graphic },
        SearchKeyEntry { NSAccessibilityHeadingLevel1SearchKey, AccessibilitySearchKey::HeadingLevel1 },
        SearchKeyEntry { NSAccessibilityHeadingLevel2SearchKey, AccessibilitySearchKey::HeadingLevel2 },
        SearchKeyEntry { NSAccessibilityHeadingLevel3SearchKey, AccessibilitySearchKey::HeadingLevel3 },
        SearchKeyEntry { NSAccessibilityHeadingLevel4SearchKey, AccessibilitySearchKey::HeadingLevel4 },
        SearchKeyEntry { NSAccessibilityHeadingLevel5SearchKey, AccessibilitySearchKey::HeadingLevel5 },
        SearchKeyEntry { NSAccessibilityHeadingLevel6SearchKey, AccessibilitySearchKey::HeadingLevel6 },
        SearchKeyEntry { NSAccessibilityHeadingSameLevelSearchKey, AccessibilitySearchKey::HeadingSameLevel },
        SearchKeyEntry { NSAccessibilityHeadingSearchKey, AccessibilitySearchKey::Heading },
        SearchKeyEntry { NSAccessibilityHighlightedSearchKey, AccessibilitySearchKey::Highlighted },
        SearchKeyEntry { NSAccessibilityFormFieldWithErrorSearchKey, AccessibilitySearchKey::FormFieldWithError },
        SearchKeyEntry { NSAccessibilityKeyboardFocusableSearchKey, AccessibilitySearchKey::KeyboardFocusable },
        SearchKeyEntry { NSAccessibilityItalicFontSearchKey, AccessibilitySearchKey::ItalicFont },
        SearchKeyEntry { NSAccessibilityLandmarkSearchKey, AccessibilitySearchKey::Landmark },
        SearchKeyEntry { NSAccessibilityLinkSearchKey, AccessibilitySearchKey::Link },
        SearchKeyEntry { NSAccessibilityListSearchKey, AccessibilitySearchKey::List },
        SearchKeyEntry { NSAccessibilityLiveRegionSearchKey, AccessibilitySearchKey::LiveRegion },
        SearchKeyEntry { NSAccessibilityMisspelledWordSearchKey, AccessibilitySearchKey::MisspelledWord },
        SearchKeyEntry { NSAccessibilityOutlineSearchKey, AccessibilitySearchKey::Outline },
        SearchKeyEntry { NSAccessibilityPlainTextSearchKey, AccessibilitySearchKey::PlainText },
        SearchKeyEntry { NSAccessibilityRadioGroupSearchKey, AccessibilitySearchKey::RadioGroup },
        SearchKeyEntry { NSAccessibilitySameTypeSearchKey, AccessibilitySearchKey::SameType },
        SearchKeyEntry { NSAccessibilityStaticTextSearchKey, AccessibilitySearchKey::StaticText },
        SearchKeyEntry { NSAccessibilityStyleChangeSearchKey, AccessibilitySearchKey::StyleChange },
        SearchKeyEntry { NSAccessibilityTableSameLevelSearchKey, AccessibilitySearchKey::TableSameLevel },
        SearchKeyEntry { NSAccessibilityTableSearchKey, AccessibilitySearchKey::Table },
        SearchKeyEntry { NSAccessibilityTextFieldSearchKey, AccessibilitySearchKey::TextField },
        SearchKeyEntry { NSAccessibilityUnderlineSearchKey, AccessibilitySearchKey::Underline },
        SearchKeyEntry { NSAccessibilityUnvisitedLinkSearchKey, AccessibilitySearchKey::UnvisitedLink },
        SearchKeyEntry { NSAccessibilityVisitedLinkSearchKey, AccessibilitySearchKey::VisitedLink }
    };

    AccessibilitySearchKeyMap* searchKeyMap = new AccessibilitySearchKeyMap;
    for (auto& searchKey : searchKeys)
        searchKeyMap->set(searchKey.key, searchKey.value);

    return searchKeyMap;
}

static AccessibilitySearchKey accessibilitySearchKeyForString(const String& value)
{
    if (value.isEmpty())
        return AccessibilitySearchKey::AnyType;

    static const AccessibilitySearchKeyMap* searchKeyMap = createAccessibilitySearchKeyMap();
    AccessibilitySearchKey searchKey = searchKeyMap->get(value);
    return static_cast<int>(searchKey) ? searchKey : AccessibilitySearchKey::AnyType;
}

static std::optional<AccessibilitySearchKey> makeVectorElement(const AccessibilitySearchKey*, id arrayElement)
{
    if (RetainPtr string = dynamic_objc_cast<NSString>(arrayElement))
        return { { accessibilitySearchKeyForString(string.get()) } };
    return std::nullopt;
}

AccessibilitySearchCriteria accessibilitySearchCriteriaForSearchPredicate(AXCoreObject& object, const NSDictionary *parameter)
{
    AccessibilitySearchCriteria criteria;
    criteria.anchorObject = &object;

    WebAccessibilityObjectWrapperBase *startElement = [parameter objectForKey:NSAccessibilitySearchCurrentElementKey];
    id startRange = [parameter objectForKey:NSAccessibilitySearchCurrentRangeKey];
    NSString *direction = [parameter objectForKey:NSAccessibilitySearchDirectionKey];
    NSNumber *immediateDescendantsOnly = [parameter objectForKey:NSAccessibilityImmediateDescendantsOnlyKey];
    NSNumber *resultsLimit = [parameter objectForKey:NSAccessibilitySearchResultsLimitKey];
    NSString *searchText = [parameter objectForKey:NSAccessibilitySearchTextKey];
    NSNumber *visibleOnly = [parameter objectForKey:NSAccessibilityVisibleOnlyKey];
    id searchKey = [parameter objectForKey:NSAccessibilitySearchIdentifiersKey];

    if ([startElement isKindOfClass:[WebAccessibilityObjectWrapperBase class]])
        criteria.startObject = startElement.axBackingObject;

    if ([startRange isKindOfClass:[NSValue class]] && nsValueHasObjCType<NSRange>((NSValue *)startRange))
        criteria.startRange = [(NSValue *)startRange rangeValue];

#if PLATFORM(MAC)
    else if (startRange && CFGetTypeID((__bridge CFTypeRef)startRange) == AXTextMarkerRangeGetTypeID()) {
        AXTextMarkerRange markerRange { (AXTextMarkerRangeRef)startRange };
        if (auto nsRange = markerRange.nsRange())
            criteria.startRange = *nsRange;

        if (!criteria.startObject)
            criteria.startObject = markerRange.start().object();
    }
#endif

    if ([direction isKindOfClass:[NSString class]])
        criteria.searchDirection = [direction isEqualToString:NSAccessibilitySearchDirectionNext] ? AccessibilitySearchDirection::Next : AccessibilitySearchDirection::Previous;

    if ([immediateDescendantsOnly isKindOfClass:[NSNumber class]])
        criteria.immediateDescendantsOnly = [immediateDescendantsOnly boolValue];

    if ([resultsLimit isKindOfClass:[NSNumber class]])
        criteria.resultsLimit = [resultsLimit unsignedIntValue];

    if ([searchText isKindOfClass:[NSString class]])
        criteria.searchText = searchText;

    if ([visibleOnly isKindOfClass:[NSNumber class]])
        criteria.visibleOnly = [visibleOnly boolValue];

    if (RetainPtr searchKeyString = dynamic_objc_cast<NSString>(searchKey))
        criteria.searchKeys.append(accessibilitySearchKeyForString(searchKeyString.get()));
    else if (RetainPtr searchKeyArray = dynamic_objc_cast<NSArray>(searchKey))
        criteria.searchKeys = makeVector<AccessibilitySearchKey>(searchKeyArray);

    return criteria;
}


- (Vector<PreformattedParagraph>)_preformattedParagraphs
{
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    if (!backingObject)
        return { };
    return preformattedParagraphs(*backingObject);
}

- (NSArray *)preformattedParagraphElements
{
    auto paragraphs = [self _preformattedParagraphs];
    auto texts = paragraphs.map([](const auto& paragraph) {
        return paragraph.text;
    });

    if (texts.isEmpty() && !m_hasPreformattedParagraphElements)
        return nil;

    Locker locker { m_preformattedParagraphsLock };
    if (texts.isEmpty()) {
        m_preformattedParagraphElements = nil;
        m_preformattedParagraphTexts.clear();
        m_hasPreformattedParagraphElements = false;
        return nil;
    }

    if (!m_preformattedParagraphElements || texts != m_preformattedParagraphTexts) {
        RetainPtr elements = adoptNS([[NSMutableArray alloc] initWithCapacity:texts.size()]);
        for (size_t index = 0; index < texts.size(); ++index)
            [elements addObject:adoptNS([[WebAccessibilityPreformattedParagraph alloc] initWithContainer:self index:index text:texts[index].createNSString().get()]).get()];
        m_preformattedParagraphElements = WTF::move(elements);
        m_preformattedParagraphTexts = WTF::move(texts);
        m_hasPreformattedParagraphElements = true;
    }
    return retainPtr(m_preformattedParagraphElements.get()).autorelease();
}

- (id)preformattedParagraphElementForTextMarker:(const AXTextMarker&)marker
{
    auto paragraphs = [self _preformattedParagraphs];
    RetainPtr elements = [self preformattedParagraphElements];
    if (paragraphs.isEmpty() || [elements count] != paragraphs.size())
        return nil;

    for (size_t index = 0; index < paragraphs.size(); ++index) {
        // A marker in the blank lines before a paragraph belongs to that paragraph.
        if (is_lteq(marker <=> paragraphs[index].range.end()))
            return [elements objectAtIndex:index];
    }
    return [elements lastObject];
}

- (id)preformattedParagraphElementAtPoint:(CGPoint)point pointIsInScreenSpace:(BOOL)pointIsInScreenSpace
{
    RetainPtr elements = [self preformattedParagraphElements];
    if (![elements count])
        return nil;

    CGPoint screenPoint = pointIsInScreenSpace ? point : [self convertRectToSpace:FloatRect(FloatPoint(point), FloatSize()) space:AccessibilityConversionSpace::Screen].origin;
    // A point between paragraphs, for example on a blank line, picks the vertically closest one.
    RetainPtr<WebAccessibilityPreformattedParagraph> closest;
    CGFloat closestDistance = CGFLOAT_MAX;
    for (WebAccessibilityPreformattedParagraph *element in elements.get()) {
        CGRect frame = [element screenFrame];
        if (CGRectContainsPoint(frame, screenPoint))
            return element;
        CGFloat distance = screenPoint.y < CGRectGetMinY(frame) ? CGRectGetMinY(frame) - screenPoint.y : screenPoint.y - CGRectGetMaxY(frame);
        if (distance < closestDistance) {
            closestDistance = distance;
            closest = element;
        }
    }
    return closest.autorelease();
}

- (CGRect)_screenFrameForTextMarkerRange:(const AXTextMarkerRange&)range
{
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    if (!isMainThread())
        return [self convertRectToSpace:range.viewportRelativeFrame() space:AccessibilityConversionSpace::Screen];
#endif
    RefPtr<AXCoreObject> backingObject = self.axBackingObject;
    std::optional simpleRange = range.simpleRange();
    if (!backingObject || !simpleRange)
        return CGRectZero;
    return [self convertRectToSpace:FloatRect(backingObject->boundsForRange(*simpleRange)) space:AccessibilityConversionSpace::Screen];
}
@end

@implementation WebAccessibilityPreformattedParagraph {
    WeakObjCPtr<WebAccessibilityObjectWrapperBase> _container;
    NSUInteger _index;
    RetainPtr<NSString> _text;
}

- (instancetype)initWithContainer:(WebAccessibilityObjectWrapperBase *)container index:(NSUInteger)index text:(NSString *)text
{
    if (!(self = [super init]))
        return nil;
    _container = container;
    _index = index;
    _text = text;
    return self;
}

- (WebAccessibilityObjectWrapperBase *)paragraphContainer
{
    return _container.getAutoreleased();
}

- (AXTextMarkerRange)textMarkerRange
{
    RetainPtr container = _container.get();
    auto paragraphs = [container _preformattedParagraphs];
    if (_index >= paragraphs.size())
        return { };
    return paragraphs[_index].range;
}

- (NSString *)text
{
    return _text.get();
}

- (CGRect)screenFrame
{
    return [_container.get().get() _screenFrameForTextMarkerRange:[self textMarkerRange]];
}

#if PLATFORM(IOS_FAMILY)
- (BOOL)isAccessibilityElement
{
    return YES;
}

- (NSString *)accessibilityLabel
{
    return _text.get();
}

- (CGRect)accessibilityFrame
{
    return [self screenFrame];
}

- (uint64_t)accessibilityTraits
{
    return [(NSObject *)_container.get().get() accessibilityTraits];
}

- (id)accessibilityContainer
{
    return _container.getAutoreleased();
}
#endif // PLATFORM(IOS_FAMILY)

#if PLATFORM(MAC)
ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (NSArray *)accessibilityAttributeNames
{
    return @[ NSAccessibilityRoleAttribute, NSAccessibilityRoleDescriptionAttribute, NSAccessibilityValueAttribute, NSAccessibilityParentAttribute,
        NSAccessibilityChildrenAttribute, NSAccessibilityPositionAttribute, NSAccessibilitySizeAttribute, NSAccessibilityWindowAttribute,
        NSAccessibilityTopLevelUIElementAttribute, NSAccessibilityEnabledAttribute, NSAccessibilityFocusedAttribute ];
}

- (id)accessibilityAttributeValue:(NSString *)attribute
{
    RetainPtr container = _container.get();
    if (!container)
        return nil;

    if ([attribute isEqualToString:NSAccessibilityRoleAttribute])
        return NSAccessibilityStaticTextRole;
    if ([attribute isEqualToString:NSAccessibilityRoleDescriptionAttribute])
        return [container accessibilityAttributeValue:NSAccessibilityRoleDescriptionAttribute];
    if ([attribute isEqualToString:NSAccessibilityValueAttribute])
        return _text.get();
    if ([attribute isEqualToString:NSAccessibilityParentAttribute])
        return container.autorelease();
    if ([attribute isEqualToString:NSAccessibilityChildrenAttribute])
        return @[];
    if ([attribute isEqualToString:NSAccessibilityPositionAttribute])
        return [NSValue valueWithPoint:[self screenFrame].origin];
    if ([attribute isEqualToString:NSAccessibilitySizeAttribute])
        return [NSValue valueWithSize:[self screenFrame].size];
    if ([attribute isEqualToString:NSAccessibilityWindowAttribute] || [attribute isEqualToString:NSAccessibilityTopLevelUIElementAttribute])
        return [container accessibilityAttributeValue:attribute];
    if ([attribute isEqualToString:NSAccessibilityEnabledAttribute])
        return @YES;
    if ([attribute isEqualToString:NSAccessibilityFocusedAttribute])
        return @NO;
    return nil;
}

- (BOOL)accessibilityIsAttributeSettable:(NSString *)attribute
{
    return NO;
}

- (NSArray *)accessibilityParameterizedAttributeNames
{
    return [_container.get().get() accessibilityParameterizedAttributeNames];
}

- (id)accessibilityAttributeValue:(NSString *)attribute forParameter:(id)parameter
{
    if ([attribute isEqualToString:NSAccessibilityTextMarkerRangeForUIElementAttribute] && parameter == self)
        return [self textMarkerRange].platformData().bridgingAutorelease();
    return [_container.get().get() accessibilityAttributeValue:attribute forParameter:parameter];
}

- (NSArray *)accessibilityActionNames
{
    return @[];
}

- (BOOL)accessibilityIsIgnored
{
    return NO;
}

- (id)accessibilityHitTest:(NSPoint)point
{
    return self;
}

- (id)accessibilityFocusedUIElement
{
    return nil;
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END
#endif // PLATFORM(MAC)

@end

namespace WebCore {

std::optional<AXImageDataParameters> imageDataParametersFromDictionary(NSDictionary *dictionary)
{
    if (!dictionary)
        return std::nullopt;

    RetainPtr format = dynamic_objc_cast<NSString>([dictionary objectForKey:NSAccessibilityImageDataFormatKey]);
    if (!format || ![format isEqualToString:@"RGBA"])
        return std::nullopt;

    auto validatedValue = [](NSString *key, NSDictionary *dict) -> std::optional<unsigned> {
        id rawValue = [dict objectForKey:key];
        if (!rawValue)
            return 0u;
        RetainPtr number = dynamic_objc_cast<NSNumber>(rawValue);
        if (!number)
            return std::nullopt;
        int value = [number intValue];
        if (value < 0 || static_cast<unsigned>(value) > AXImageDataParameters::maxDimension)
            return std::nullopt;
        return static_cast<unsigned>(value);
    };

    auto resizeWidth = validatedValue(NSAccessibilityImageDataResizeWidthKey, dictionary);
    auto resizeHeight = validatedValue(NSAccessibilityImageDataResizeHeightKey, dictionary);
    auto left = validatedValue(NSAccessibilityImageDataLeftKey, dictionary);
    auto top = validatedValue(NSAccessibilityImageDataTopKey, dictionary);
    auto width = validatedValue(NSAccessibilityImageDataWidthKey, dictionary);
    auto height = validatedValue(NSAccessibilityImageDataHeightKey, dictionary);

    if (!resizeWidth || !resizeHeight || !left || !top || !width || !height)
        return std::nullopt;

    return AXImageDataParameters { *resizeWidth, *resizeHeight, *left, *top, *width, *height };
}

} // namespace WebCore
