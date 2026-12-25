/*
 * Copyright (C) 2020-2025 Apple Inc. All rights reserved.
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
#import "AXGeometryManager.h"
#import "AXIsolatedObject.h"

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE) && PLATFORM(MAC)

#import "WebAccessibilityObjectWrapperMac.h"
#import <pal/spi/cocoa/AccessibilitySupportSPI.h>
#import <pal/spi/cocoa/AccessibilitySupportSoftLink.h>

namespace WebCore {

void appendBasePlatformProperties(AXPropertyVector& properties, OptionSet<AXPropertyFlag>& propertyFlags, const Ref<AccessibilityObject>& object)
{
    auto setProperty = [&] (AXProperty property, AXPropertyValueVariant&& value) {
        setPropertyIn(property, WTF::move(value), properties, propertyFlags);
    };

    // These attributes are used to serve APIs on static text, but, we cache them on the highest-level ancestor
    // to avoid caching the same value multiple times.
    auto* parent = object->parentObject();
    auto style = object->stylesForAttributedString();
    std::optional<RetainPtr<CTFontRef>> parentFont = parent ? std::optional(parent->font()) : std::nullopt;
    if (!parentFont || parentFont != style.font)
        setProperty(AXProperty::Font, style.font);
    std::optional<Color> parentTextColor = parent ? std::optional(parent->textColor()) : std::nullopt;
    if (!parentTextColor || *parentTextColor != style.textColor)
        setProperty(AXProperty::TextColor, WTF::move(style.textColor));
}

void appendPlatformProperties(AXPropertyVector& properties, OptionSet<AXPropertyFlag>& propertyFlags, const Ref<AccessibilityObject>& object)
{
    auto setProperty = [&] (AXProperty property, AXPropertyValueVariant&& value) {
        setPropertyIn(property, WTF::move(value), properties, propertyFlags);
    };

    setProperty(AXProperty::HasApplePDFAnnotationAttribute, object->hasApplePDFAnnotationAttribute());
    setProperty(AXProperty::SpeakAs, object->speakAs());
    setProperty(AXProperty::SelectedOptionCheckmark, object->selectedOptionCheckmark());
    if (object->isStaticText()) {
        auto style = object->stylesForAttributedString();
        // Font and TextColor are handled in initializeBasePlatformProperties, since ignored objects could be "containers" where those styles are set.
        setProperty(AXProperty::BackgroundColor, WTF::move(style.backgroundColor));
        setProperty(AXProperty::HasLinethrough, style.hasLinethrough());
        setProperty(AXProperty::HasTextShadow, style.hasTextShadow);
        setProperty(AXProperty::IsSubscript, style.isSubscript);
        setProperty(AXProperty::IsSuperscript, style.isSuperscript);
        setProperty(AXProperty::LinethroughColor, style.linethroughColor());
        if (style.hasUnderline())
            setProperty(AXProperty::UnderlineColor, style.underlineColor());
        setProperty(AXProperty::FontOrientation, object->fontOrientation());
    }

    if (object->shouldCacheStringValue())
        setProperty(AXProperty::StringValue, object->stringValue());

    setProperty(AXProperty::RemoteFramePlatformElement, object->remoteFramePlatformElement());
    setProperty(AXProperty::RemoteFrameProcessIdentifier, object->remoteFramePID());
    if (std::optional frameID = object->remoteFrameID())
        setProperty(AXProperty::RemoteFrameID, *frameID);

    if (object->isWebArea()) {
        setProperty(AXProperty::PreventKeyboardDOMEventDispatch, object->preventKeyboardDOMEventDispatch());
        setProperty(AXProperty::CaretBrowsingEnabled, object->caretBrowsingEnabled());
    }

    if (object->isScrollArea()) {
        setProperty(AXProperty::PlatformWidget, RetainPtr(object->platformWidget()));
        setProperty(AXProperty::RemoteParent, object->remoteParent());
    }
}

AttributedStringStyle AXIsolatedObject::stylesForAttributedString() const
{
    auto underlineColor = colorAttributeValue(AXProperty::UnderlineColor);
    bool hasUnderlineColor = underlineColor != Accessibility::defaultColor();

    return {
        font(),
        textColor(),
        colorAttributeValue(AXProperty::BackgroundColor),
        boolAttributeValue(AXProperty::IsSubscript),
        boolAttributeValue(AXProperty::IsSuperscript),
        boolAttributeValue(AXProperty::HasTextShadow),
        LineDecorationStyle(
            hasUnderlineColor,
            WTF::move(underlineColor),
            boolAttributeValue(AXProperty::HasLinethrough),
            colorAttributeValue(AXProperty::LinethroughColor)
        )
    };
}

RetainPtr<RemoteAXObjectRef> AXIsolatedObject::remoteParent() const
{
    RefPtr scrollView = Accessibility::findAncestor<AXCoreObject>(*this, true, [] (const AXCoreObject& object) {
        return object.isScrollArea();
    });
    RefPtr isolatedObject = dynamicDowncast<AXIsolatedObject>(scrollView);
    return isolatedObject ? isolatedObject->propertyValue<RetainPtr<id>>(AXProperty::RemoteParent) : nil;
}

FloatRect AXIsolatedObject::primaryScreenRect() const
{
    RefPtr geometryManager = tree().geometryManager();
    return geometryManager ? geometryManager->primaryScreenRect() : FloatRect();
}

FloatRect AXIsolatedObject::convertRectToPlatformSpace(const FloatRect& rect, AccessibilityConversionSpace space) const
{
    if (space == AccessibilityConversionSpace::Screen)
        return convertFrameToSpace(rect, space);

    return Accessibility::retrieveValueFromMainThreadWithTimeoutAndDefault([&rect, &space, context = mainThreadContext()] () -> FloatRect {
        if (RefPtr axObject = context.axObjectOnMainThread())
            return axObject->convertRectToPlatformSpace(rect, space);
        return { };
    }, Accessibility::BoundingBoxTimeout, rect);
}

bool AXIsolatedObject::isDetached() const
{
    RetainPtr retainedWrapper = wrapper();
    return !retainedWrapper || [retainedWrapper axBackingObject] != this;
}

void AXIsolatedObject::attachPlatformWrapper(AccessibilityObjectWrapper* wrapper)
{
#if ENABLE_ACCESSIBILITY_LOCAL_FRAME
    if (role() == AccessibilityRole::LocalFrame) {
        if (RefPtr child = crossFrameChildObject()) {
            [wrapper attachIsolatedObject:*child];
            child->setWrapper(wrapper);
            return;
        }
    }
#endif // ENABLE_ACCESSIBILITY_LOCAL_FRAME
    [wrapper attachIsolatedObject:*this];
    setWrapper(wrapper);
}

void AXIsolatedObject::detachPlatformWrapper(AccessibilityDetachmentType detachmentType)
{
    RetainPtr retainedWrapper = wrapper();
    [retainedWrapper detachIsolatedObject:detachmentType];
}

AXCoreObject::AccessibilityChildrenVector AXIsolatedObject::allSortedLiveRegions() const
{
    RefPtr tree = this->tree();
    if (!tree)
        return { };
    return tree->sortedLiveRegions();
}

AXCoreObject::AccessibilityChildrenVector AXIsolatedObject::allSortedNonRootWebAreas() const
{
    RefPtr tree = this->tree();
    if (!tree)
        return { };
    return tree->sortedNonRootWebAreas();
}

std::optional<NSRange> AXIsolatedObject::visibleCharacterRange() const
{
    AX_ASSERT(!isMainThread());

    RefPtr tree = this->tree();
    if (!tree)
        return { };

    RefPtr root = tree->rootNode();
    if (!root || root->relativeFrame().isEmpty()) {
        // The viewport is an empty rect, so nothing is visible.
        return { };
    }

    const auto& mostRecentlyPaintedText = tree->mostRecentlyPaintedText();
    if (isTextSegment()) {
        // A segment's text is a range of its text object's runs, so intersect it with the text object's painted lines.
        RefPtr textObject = parentObject();
        const auto* runs = textObject ? textObject->textRuns() : nullptr;
        std::optional renderedRange = textSegmentRenderedRange();
        if (!runs || !renderedRange)
            return { };
        if (mostRecentlyPaintedText.isEmpty())
            return NSMakeRange(0, renderedRange->length);

        auto paintedRange = mostRecentlyPaintedText.getOptional(textObject->objectID());
        if (!paintedRange)
            return NSMakeRange(0, 0);
        uint64_t paintedStart = paintedRange->startLineIndex ? runs->runLengthSumTo(paintedRange->startLineIndex - 1) : 0;
        uint64_t paintedEnd = runs->runLengthSumTo(paintedRange->endLineIndex);
        uint64_t start = std::max(paintedStart, renderedRange->location);
        uint64_t end = std::min(paintedEnd, renderedRange->location + renderedRange->length);
        if (end <= start)
            return NSMakeRange(0, 0);
        return NSMakeRange(start - renderedRange->location, end - start);
    }

    if (mostRecentlyPaintedText.isEmpty()) {
        // If nothing has been painted, but the viewport is not empty (evidenced by us not early-returning above),
        // assume a paint just hasn't happened yet and consider everything to be visible.
        auto markerRange = textMarkerRange();
        if (!markerRange)
            return { };
        return NSMakeRange(0, markerRange.length());
    }

    RefPtr current = const_cast<AXIsolatedObject*>(this);
    const auto* currentRuns = textRuns();
    std::optional stopAtID = idOfNextSiblingIncludingIgnoredOrParent();
    auto advanceCurrent = [&] () {
        current = Accessibility::findObjectWithRuns(*current, AXDirection::Next, stopAtID);
        currentRuns = current ? current->textRuns() : nullptr;
    };

    if (!currentRuns)
        advanceCurrent();

    // The high-level algorithm here is:
    //   1. Find first self-or-descendant with text that is visible, and specifically the offset where it is
    //      visible based on the cached LineRange data we have from |mostRecentlyPaintedText|.
    //   2. Turn that into a text marker, then the |location| of the range is the length of the string between
    //      the first marker of |this| to the first visible descendant (|markerPriorToPaintedText|).
    //   3. Continue iterating descendants until we find the last visible one, and specifically the offset where
    //      it is last visible.
    //   4. The |length| of the range is then the string length between the first visible descendant and offset
    //      (from step 2) and the last visible descendant and offset (|lastVisibleMarker|).
    std::optional<AXTextMarker> markerPriorToPaintedText;
    std::optional<AXTextMarker> lastVisibleMarker;

    AXTextMarker thisFirstMarker = { *this, 0 };
    NSRange finalRange = NSMakeRange(0, 0);

    while (currentRuns) {
        if (auto paintedRange = mostRecentlyPaintedText.getOptional(current->objectID())) {
            const LineRange& range = *paintedRange;

            if (!markerPriorToPaintedText) {
                // This specifically only counts rendered characters (and collapsed whitespace), excluding "emitted"
                // characters like those from TextEmissionBehavior. The visible character range API (at least based on
                // the main-thread implementation) expects these emitted characters to be counted too, so we can lean
                // on AXTextMarkerRange::toString(), which already knows how and when to emit un-rendered characters.
                unsigned renderedCharactersPriorToStartLine = range.startLineIndex ? currentRuns->runLengthSumTo(range.startLineIndex - 1) : 0;

                // Points to the last text position of the text belonging to this object that *was not* painted.
                markerPriorToPaintedText = AXTextMarker { *current, renderedCharactersPriorToStartLine };
                finalRange.location = AXTextMarkerRange { WTF::move(thisFirstMarker), *markerPriorToPaintedText }.length();
            }
            unsigned visibleCharactersUpToEndLine = currentRuns->runLengthSumTo(range.endLineIndex);
            lastVisibleMarker = AXTextMarker { *current, visibleCharactersUpToEndLine };
        }

        advanceCurrent();
    }

    if (!markerPriorToPaintedText || !lastVisibleMarker) {
        // We weren't able to form a range of text, so return an empty visible range.
        return NSMakeRange(0, 0);
    }

    AXTextMarkerRange visibleTextRange = AXTextMarkerRange { WTF::move(*markerPriorToPaintedText), WTF::move(*lastVisibleMarker) };
    finalRange.length = visibleTextRange.length();
    return finalRange;
}

std::optional<String> AXIsolatedObject::textContent() const
{
    AX_ASSERT(!isMainThread());
    return textMarkerRange().toString();
}

AXTextMarkerRange AXIsolatedObject::textMarkerRange() const
{
    AX_ASSERT(!isMainThread());

    if (isSecureField()) {
        // FIXME: return a null range to match non ITM behavior, but this should be revisited since we should return ranges for secure fields.
        return { };
    }

    if (isTextSegment()) {
        // A segment's text is a range of its text object's runs, and the text object anchors its markers.
        RefPtr textObject = parentObject();
        std::optional renderedRange = textSegmentRenderedRange();
        if (!textObject || !renderedRange)
            return { };
        return { AXTextMarker { *textObject, static_cast<unsigned>(renderedRange->location) }, AXTextMarker { *textObject, static_cast<unsigned>(renderedRange->location + renderedRange->length) } };
    }

    if (std::optional stitchGroup = stitchGroupIfRepresentative()) {
        // A stitch representative's text is the concatenation of its members, so its
        // range must span the first through last member with text runs, like the
        // main-thread AccessibilityObject::simpleRange().
        RefPtr<AXIsolatedObject> firstMember;
        RefPtr<AXIsolatedObject> lastMember;
        unsigned lastMemberLength = 0;
        for (AXID memberID : stitchGroup->members()) {
            RefPtr member = tree().objectForID(memberID);
            if (!member || member->isAXHidden())
                continue;
            const auto* runs = member->textRuns();
            if (!runs)
                continue;
            unsigned length = runs->totalLength();
            if (!length)
                continue;
            if (!firstMember)
                firstMember = member;
            lastMember = member;
            lastMemberLength = length;
        }
        if (firstMember && lastMember)
            return { AXTextMarker { *firstMember, 0 }, AXTextMarker { *lastMember, lastMemberLength } };
    }

    // This object doesn't have text content of its own. Create a range pointing to the first and last
    // text positions of our descendants. We can do this by stopping text marker traversal when we try
    // to move to our sibling. For example, getting textMarkerRange() for {ID 1, Role Group}:
    //
    // {ID 1, Role Group}
    //   {ID 2, Role StaticText, "foo"}
    //   {ID 3, Role Group}
    //     {ID 4, Role StaticText, "bar"}
    // {ID 5, Role Group}
    //
    // We would expect the returned range to be: {ID 2, offset 0} to {ID 4, offset 3}
    Ref stopAfterObject = *this;
    std::optional<AXID> stopAtID = stopAfterObject->idOfNextSiblingIncludingIgnoredOrParent();

    auto thisMarker = AXTextMarker { *this, 0 };
    AXTextMarkerRange range { thisMarker, thisMarker };
    auto startMarker = thisMarker.toTextRunMarker(stopAtID);
    auto endMarker = startMarker.findLastBefore(stopAtID);
    // A native text control renders one more trailing newline than its value contains, so end before
    // it to keep this range's text and length equal to the value.
    if (RefPtr endObject = endMarker.isolatedObject()) {
        auto collapsedOffset = Accessibility::offsetOfCollapsedTrailingNewline(*endObject, endObject->textRuns());
        if (collapsedOffset && endMarker.offset() > *collapsedOffset)
            endMarker = AXTextMarker { *endObject, *collapsedOffset };
    }
    if (endMarker.isValid() && endMarker.isInTextRun()) {
        // One or more of our descendants have text, so let's form a range from the first and last text positions.
        range = { WTF::move(startMarker), WTF::move(endMarker) };
    }

    return range;
}

AXTextMarkerRange AXIsolatedObject::textMarkerRangeForNSRange(const NSRange& range) const
{
    AX_ASSERT(!isMainThread());

    if (range.location == NSNotFound)
        return { };

    // This fast path treats `range` as offsets into textContent(), so it includes the newlines
    // emitted at block boundaries. A marker's offset indexes its object's text runs instead,
    // which don't. Thus only take the fast path when the object actually holds all of the text,
    // leaving anything spanning a block boundary to the walk below.
    const auto* runs = textRuns();
    if (auto text = runs ? textContent() : std::nullopt; text && runs->totalLength() == text->length()) {
        unsigned start = range.location;
        unsigned end = range.location + range.length;
        if (start < text->length() && end <= text->length())
            return { tree().treeID(), objectID(), start, end };
    }

    if (std::optional markerRange = Accessibility::markerRangeFrom(range, *this))
        return WTF::move(*markerRange);
    return { };
}

std::optional<String> AXIsolatedObject::platformStringValue() const
{
    AX_ASSERT(!isMainThread());
    return textMarkerRange().toString();
}

unsigned AXIsolatedObject::textLength() const
{
    AX_ASSERT(isTextControl());
    AX_ASSERT(!isMainThread());

    // The marker range spans the control's rendered inner text, one character longer than the value
    // when the value ends in a line break, so leave that newline out to match the main thread's count.
    auto range = textMarkerRange();
    unsigned length = range.length();
    auto lastMarker = range.end().toTextRunMarker();
    if (RefPtr lastObject = lastMarker.isolatedObject()) {
        auto collapsedOffset = Accessibility::offsetOfCollapsedTrailingNewline(*lastObject, lastObject->textRuns());
        if (collapsedOffset && lastMarker.offset() > *collapsedOffset) {
            AX_ASSERT(length);
            return length ? length - 1 : 0;
        }
    }
    return length;
}

RetainPtr<id> AXIsolatedObject::remoteFramePlatformElement() const
{
    return propertyValue<RetainPtr<id>>(AXProperty::RemoteFramePlatformElement);
}

RetainPtr<NSAttributedString> AXIsolatedObject::attributedStringForTextMarkerRange(AXTextMarkerRange&& markerRange, SpellCheck spellCheck) const
{
    AX_ASSERT(!isMainThread());
    return markerRange.toAttributedString(spellCheck).autorelease();
}

void AXIsolatedObject::setPreventKeyboardDOMEventDispatch(bool value)
{
    AX_ASSERT(!isMainThread());
    AX_ASSERT(isWebArea());

    setProperty(AXProperty::PreventKeyboardDOMEventDispatch, value);
    performFunctionOnMainThread([value] (auto* object) {
        object->setPreventKeyboardDOMEventDispatch(value);
    });
}

void AXIsolatedObject::setCaretBrowsingEnabled(bool value)
{
    AX_ASSERT(!isMainThread());
    AX_ASSERT(isWebArea());

    setProperty(AXProperty::CaretBrowsingEnabled, value);
    performFunctionOnMainThread([value] (auto* object) {
        object->setCaretBrowsingEnabled(value);
    });
}

// The methods in this comment block are intentionally retrieved from the main-thread
// and not cached because we don't expect AX clients to ever request them.
IntPoint AXIsolatedObject::clickPoint()
{
    AX_ASSERT(_AXGetClientForCurrentRequestUntrusted() != kAXClientTypeVoiceOver);

    return Accessibility::retrieveValueFromMainThreadWithTimeoutAndDefault([context = mainThreadContext()] () -> IntPoint {
        if (RefPtr object = context.axObjectOnMainThread())
            return object->clickPoint();
        return { };
    }, Accessibility::BoundingBoxTimeout, relativeFrame().location());
}

bool AXIsolatedObject::pressedIsPresent() const
{
    AX_ASSERT(_AXGetClientForCurrentRequestUntrusted() != kAXClientTypeVoiceOver);

    return Accessibility::retrieveValueFromMainThreadWithTimeoutAndDefault([context = mainThreadContext()] () -> bool {
        if (RefPtr object = context.axObjectOnMainThread())
            return object->pressedIsPresent();
        return false;
    }, Accessibility::GeneralPropertyTimeout, false);
}

Vector<String> AXIsolatedObject::determineDropEffects() const
{
    AX_ASSERT(_AXGetClientForCurrentRequestUntrusted() != kAXClientTypeVoiceOver);

    return Accessibility::retrieveValueFromMainThreadWithTimeoutAndDefault([context = mainThreadContext()] () -> Vector<String> {
        if (RefPtr object = context.axObjectOnMainThread())
            return object->determineDropEffects();
        return { };
    }, Accessibility::GeneralPropertyTimeout, Vector<String> { });
}

int AXIsolatedObject::layoutCount() const
{
    AX_ASSERT(_AXGetClientForCurrentRequestUntrusted() != kAXClientTypeVoiceOver);

    return Accessibility::retrieveValueFromMainThreadWithTimeoutAndDefault([context = mainThreadContext()] () -> int {
        if (RefPtr object = context.axObjectOnMainThread())
            return object->layoutCount();
        return { };
    }, Accessibility::GeneralPropertyTimeout, 0);
}

Vector<String> AXIsolatedObject::classList() const
{
    AX_ASSERT(_AXGetClientForCurrentRequestUntrusted() != kAXClientTypeVoiceOver);

    return Accessibility::retrieveValueFromMainThreadWithTimeoutAndDefault([context = mainThreadContext()] () -> Vector<String> {
        if (RefPtr object = context.axObjectOnMainThread())
            return object->classList();
        return { };
    }, Accessibility::GeneralPropertyTimeout, Vector<String> { });
}

String AXIsolatedObject::computedRoleString() const
{
    AX_ASSERT(_AXGetClientForCurrentRequestUntrusted() != kAXClientTypeVoiceOver);

    return Accessibility::retrieveValueFromMainThreadWithTimeoutAndDefault([context = mainThreadContext()] -> String {
        if (RefPtr object = context.axObjectOnMainThread())
            return object->computedRoleString();
        return { };
    }, Accessibility::GeneralPropertyTimeout, const_cast<AXIsolatedObject*>(this)->rolePlatformString());
}
// End purposely un-cached properties block.

} // namespace WebCore

#endif // ENABLE(ACCESSIBILITY_ISOLATED_TREE) && PLATFORM(MAC)
