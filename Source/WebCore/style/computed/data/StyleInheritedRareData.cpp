/*
 * Copyright (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2004-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2025-2026 Samuel Weinig <sam@webkit.org>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#include "config.h"
#include "StyleInheritedRareData.h"

#include "StyleComputedStyle+DifferenceLogging.h"
#include "StyleComputedStyle+InitialInlines.h"
#include "StyleKeyword+Logging.h"
#include "StylePrimitiveNumericTypes+Logging.h"

namespace WebCore::Style {

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(InheritedRareData);

InheritedRareData::InheritedRareData()
    : usedZoom(1.0f)
    , textStrokeWidth(ComputedStyle::initialTextStrokeWidth())
    , textStrokeColor(ComputedStyle::initialTextStrokeColor())
    , textFillColor(ComputedStyle::initialTextFillColor())
    , textEmphasisColor(ComputedStyle::initialTextEmphasisColor())
    , colorForHighlight(Color::currentColor())
    , visitedLinkTextStrokeColor(ComputedStyle::initialTextStrokeColor())
    , visitedLinkTextFillColor(ComputedStyle::initialTextFillColor())
    , visitedLinkTextEmphasisColor(ComputedStyle::initialTextEmphasisColor())
    , caretColor(ComputedStyle::initialCaretColor())
    , visitedLinkCaretColor(ComputedStyle::initialCaretColor())
    , overrideColor()
    , overrideVisitedLinkColor()
    , accentColor(ComputedStyle::initialAccentColor())
    , scrollbarColor(ComputedStyle::initialScrollbarColor())
    , textEmphasisStyle(ComputedStyle::initialTextEmphasisStyle())
    , quotes(ComputedStyle::initialQuotes())
    , strokeColor(ComputedStyle::initialStrokeColor())
    , visitedLinkStrokeColor(Color::currentColor())
#if ENABLE(DARK_MODE_CSS)
    , colorScheme(ComputedStyle::initialColorScheme())
#endif
    , cursorImages(ComputedStyle::initialCursor().images)
#if ENABLE(CSS_TAP_HIGHLIGHT_COLOR)
    , tapHighlightColor(ComputedStyle::initialTapHighlightColor())
#endif
    , listStyleType(ComputedStyle::initialListStyleType())
    , blockEllipsis(ComputedStyle::initialBlockEllipsis())
    , textIndent(ComputedStyle::initialTextIndent())
    , listStyleImage(ComputedStyle::initialListStyleImage())
    , dynamicRangeLimit(ComputedStyle::initialDynamicRangeLimit())
    , textShadow(ComputedStyle::initialTextShadow())
    , hyphenateCharacter(ComputedStyle::initialHyphenateCharacter())
    , customProperties(CustomPropertyData::create())
    , eventListenerRegionTypes { }
    , strokeWidth(ComputedStyle::initialStrokeWidth())
    , textUnderlineOffset(ComputedStyle::initialTextUnderlineOffset())
    , appleColorFilter(AppleColorFilterData::create())
    , lineGrid(ComputedStyle::initialLineGrid())
    , tabSize(ComputedStyle::initialTabSize())
    , strokeMiterLimit(ComputedStyle::initialStrokeMiterLimit())
    , textSizeAdjust(ComputedStyle::initialTextSizeAdjust())
    , mathDepth(ComputedStyle::initialMathDepth())
    , textBoxEdge(ComputedStyle::initialTextBoxEdge())
    , lineFitEdge(ComputedStyle::initialLineFitEdge())
    , widows(ComputedStyle::initialWidows())
    , orphans(ComputedStyle::initialOrphans())
    , internalHyphenateLimitCharsWord(ComputedStyle::initialInternalHyphenateLimitCharsWord())
    , hyphenateLimitBefore(ComputedStyle::initialHyphenateLimitBefore())
    , hyphenateLimitAfter(ComputedStyle::initialHyphenateLimitAfter())
    , hyphenateLimitLines(ComputedStyle::initialHyphenateLimitLines())
    , usedTouchAction(ComputedStyle::initialTouchAction())
    , textSecurity(static_cast<unsigned>(ComputedStyle::initialTextSecurity()))
    , userModify(static_cast<unsigned>(UserModify::ReadOnly))
    , wordBreak(static_cast<unsigned>(ComputedStyle::initialWordBreak()))
    , overflowWrap(static_cast<unsigned>(ComputedStyle::initialOverflowWrap()))
    , nbspMode(static_cast<unsigned>(NBSPMode::Normal))
    , lineBreak(static_cast<unsigned>(LineBreak::Auto))
    , webkitUserSelect(static_cast<unsigned>(ComputedStyle::initialWebkitUserSelect()))
    , usedUserSelect(static_cast<unsigned>(UserSelect::Text))
    , speakAs(ComputedStyle::initialSpeakAs().toRaw())
    , hyphens(static_cast<unsigned>(Hyphens::Manual))
    , textCombine(static_cast<unsigned>(ComputedStyle::initialTextCombine()))
    , textEmphasisPosition(static_cast<unsigned>(ComputedStyle::initialTextEmphasisPosition().toRaw()))
    , textUnderlinePosition(static_cast<unsigned>(ComputedStyle::initialTextUnderlinePosition().toRaw()))
    , lineBoxContain(static_cast<unsigned>(ComputedStyle::initialLineBoxContain().toRaw()))
    , imageOrientation(static_cast<unsigned>(ComputedStyle::initialImageOrientation()))
    , imageRendering(static_cast<unsigned>(ComputedStyle::initialImageRendering()))
    , lineSnap(static_cast<unsigned>(ComputedStyle::initialLineSnap()))
    , lineAlign(static_cast<unsigned>(ComputedStyle::initialLineAlign()))
#if ENABLE(WEBKIT_OVERFLOW_SCROLLING_CSS_PROPERTY)
    , overflowScrolling(static_cast<unsigned>(ComputedStyle::initialOverflowScrolling()))
#endif
    , textAlignLast(static_cast<unsigned>(ComputedStyle::initialTextAlignLast()))
    , textJustify(static_cast<unsigned>(ComputedStyle::initialTextJustify()))
    , textDecorationSkipInk(static_cast<unsigned>(ComputedStyle::initialTextDecorationSkipInk()))
    , mathShift(static_cast<unsigned>(ComputedStyle::initialMathShift()))
    , mathStyle(static_cast<unsigned>(ComputedStyle::initialMathStyle()))
    , rubyPosition(static_cast<unsigned>(ComputedStyle::initialRubyPosition()))
    , rubyAlign(static_cast<unsigned>(ComputedStyle::initialRubyAlign()))
    , rubyOverhang(static_cast<unsigned>(ComputedStyle::initialRubyOverhang()))
    , textZoom(static_cast<unsigned>(ComputedStyle::initialTextZoom()))
    , interpolateSize(static_cast<unsigned>(ComputedStyle::initialInterpolateSize()))
#if ENABLE(WEBKIT_TOUCH_CALLOUT_CSS_PROPERTY)
    , touchCallout(static_cast<unsigned>(ComputedStyle::initialTouchCallout()))
#endif
    , hangingPunctuation(ComputedStyle::initialHangingPunctuation().toRaw())
    , paintOrder(static_cast<unsigned>(ComputedStyle::initialPaintOrder().type()))
    , capStyle(static_cast<unsigned>(ComputedStyle::initialCapStyle()))
    , joinStyle(static_cast<unsigned>(ComputedStyle::initialJoinStyle()))
    , hasExplicitlySetStrokeWidth(false)
    , hasExplicitlySetStrokeColor(false)
    , effectiveInert(false)
    , effectivelyTransparent(false)
    , effectiveWrapInsideAvoid(false)
#if ENABLE(SPATIAL_PORTAL)
    , isInSpatialPortalScope(false)
    , hasSpatialPortalAncestor(false)
#endif
    , isInSubtreeWithBlendMode(false)
    , isForceHiddenByPositionVisibility(false)
    , isHiddenByVisibilityAdjustment(false)
    , usedContentVisibility(static_cast<unsigned>(ContentVisibility::Visible))
    , autoRevealsWhenFound(false)
    , insideDefaultButton(false)
    , insideSubmitButton(false)
    , inBaseAppearanceSubtree(false)
#if ENABLE(SMART_IMAGE_RESIZER)
    , isAffectedBySmartImageResizer(false)
#endif
#if ENABLE(ADAPTIVE_DARK_MODE)
    , appleColorFilterOverride(static_cast<unsigned>(AppleColorFilterOverride::None))
#endif
#if HAVE(CORE_MATERIAL)
    , usedAppleVisualEffectForSubtree(static_cast<unsigned>(AppleVisualEffect::None))
#endif
{
}

inline InheritedRareData::InheritedRareData(const InheritedRareData& o)
    : RefCounted<InheritedRareData>()
    , usedZoom(o.usedZoom)
    , textStrokeWidth(o.textStrokeWidth)
    , textStrokeColor(o.textStrokeColor)
    , textFillColor(o.textFillColor)
    , textEmphasisColor(o.textEmphasisColor)
    , colorForHighlight(o.colorForHighlight)
    , visitedLinkTextStrokeColor(o.visitedLinkTextStrokeColor)
    , visitedLinkTextFillColor(o.visitedLinkTextFillColor)
    , visitedLinkTextEmphasisColor(o.visitedLinkTextEmphasisColor)
    , caretColor(o.caretColor)
    , visitedLinkCaretColor(o.visitedLinkCaretColor)
    , overrideColor(o.overrideColor)
    , overrideVisitedLinkColor(o.overrideVisitedLinkColor)
    , accentColor(o.accentColor)
    , scrollbarColor(o.scrollbarColor)
    , textEmphasisStyle(o.textEmphasisStyle)
    , quotes(o.quotes)
    , strokeColor(o.strokeColor)
    , visitedLinkStrokeColor(o.visitedLinkStrokeColor)
#if ENABLE(DARK_MODE_CSS)
    , colorScheme(o.colorScheme)
#endif
    , cursorImages(o.cursorImages)
#if ENABLE(CSS_TAP_HIGHLIGHT_COLOR)
    , tapHighlightColor(o.tapHighlightColor)
#endif
    , listStyleType(o.listStyleType)
    , blockEllipsis(o.blockEllipsis)
    , textIndent(o.textIndent)
    , listStyleImage(o.listStyleImage)
    , dynamicRangeLimit(o.dynamicRangeLimit)
    , textShadow(o.textShadow)
    , hyphenateCharacter(o.hyphenateCharacter)
    , customProperties(o.customProperties)
    , eventListenerRegionTypes(o.eventListenerRegionTypes)
    , strokeWidth(o.strokeWidth)
    , textUnderlineOffset(o.textUnderlineOffset)
    , appleColorFilter(o.appleColorFilter)
    , lineGrid(o.lineGrid)
    , tabSize(o.tabSize)
    , strokeMiterLimit(o.strokeMiterLimit)
    , textSizeAdjust(o.textSizeAdjust)
    , mathDepth(o.mathDepth)
    , textBoxEdge(o.textBoxEdge)
    , lineFitEdge(o.lineFitEdge)
    , widows(o.widows)
    , orphans(o.orphans)
    , internalHyphenateLimitCharsWord(o.internalHyphenateLimitCharsWord)
    , hyphenateLimitBefore(o.hyphenateLimitBefore)
    , hyphenateLimitAfter(o.hyphenateLimitAfter)
    , hyphenateLimitLines(o.hyphenateLimitLines)
    , usedTouchAction(o.usedTouchAction)
    , textSecurity(o.textSecurity)
    , userModify(o.userModify)
    , wordBreak(o.wordBreak)
    , overflowWrap(o.overflowWrap)
    , nbspMode(o.nbspMode)
    , lineBreak(o.lineBreak)
    , webkitUserSelect(o.webkitUserSelect)
    , usedUserSelect(o.usedUserSelect)
    , speakAs(o.speakAs)
    , hyphens(o.hyphens)
    , textCombine(o.textCombine)
    , textEmphasisPosition(o.textEmphasisPosition)
    , textUnderlinePosition(o.textUnderlinePosition)
    , lineBoxContain(o.lineBoxContain)
    , imageOrientation(o.imageOrientation)
    , imageRendering(o.imageRendering)
    , lineSnap(o.lineSnap)
    , lineAlign(o.lineAlign)
#if ENABLE(WEBKIT_OVERFLOW_SCROLLING_CSS_PROPERTY)
    , overflowScrolling(o.overflowScrolling)
#endif
    , textAlignLast(o.textAlignLast)
    , textJustify(o.textJustify)
    , textDecorationSkipInk(o.textDecorationSkipInk)
    , mathShift(o.mathShift)
    , mathStyle(o.mathStyle)
    , rubyPosition(o.rubyPosition)
    , rubyAlign(o.rubyAlign)
    , rubyOverhang(o.rubyOverhang)
    , textZoom(o.textZoom)
    , interpolateSize(o.interpolateSize)
#if ENABLE(WEBKIT_TOUCH_CALLOUT_CSS_PROPERTY)
    , touchCallout(o.touchCallout)
#endif
    , hangingPunctuation(o.hangingPunctuation)
    , paintOrder(o.paintOrder)
    , capStyle(o.capStyle)
    , joinStyle(o.joinStyle)
    , hasExplicitlySetStrokeWidth(o.hasExplicitlySetStrokeWidth)
    , hasExplicitlySetStrokeColor(o.hasExplicitlySetStrokeColor)
    , effectiveInert(o.effectiveInert)
    , effectivelyTransparent(o.effectivelyTransparent)
    , effectiveWrapInsideAvoid(o.effectiveWrapInsideAvoid)
#if ENABLE(SPATIAL_PORTAL)
    , isInSpatialPortalScope(o.isInSpatialPortalScope)
    , hasSpatialPortalAncestor(o.hasSpatialPortalAncestor)
#endif
    , isInSubtreeWithBlendMode(o.isInSubtreeWithBlendMode)
    , isForceHiddenByPositionVisibility(o.isForceHiddenByPositionVisibility)
    , isHiddenByVisibilityAdjustment(o.isHiddenByVisibilityAdjustment)
    , usedContentVisibility(o.usedContentVisibility)
    , autoRevealsWhenFound(o.autoRevealsWhenFound)
    , insideDefaultButton(o.insideDefaultButton)
    , insideSubmitButton(o.insideSubmitButton)
    , inBaseAppearanceSubtree(o.inBaseAppearanceSubtree)
#if ENABLE(SMART_IMAGE_RESIZER)
    , isAffectedBySmartImageResizer(o.isAffectedBySmartImageResizer)
#endif
#if ENABLE(ADAPTIVE_DARK_MODE)
    , appleColorFilterOverride(o.appleColorFilterOverride)
#endif
#if HAVE(CORE_MATERIAL)
    , usedAppleVisualEffectForSubtree(o.usedAppleVisualEffectForSubtree)
#endif
{
    ASSERT(o == *this, "InheritedRareData should be properly copied.");
}

Ref<InheritedRareData> InheritedRareData::copy() const
{
    return adoptRef(*new InheritedRareData(*this));
}

InheritedRareData::~InheritedRareData() = default;

bool InheritedRareData::operator==(const InheritedRareData& o) const
{
    return usedZoom == o.usedZoom
        && textStrokeWidth == o.textStrokeWidth
        && textStrokeColor == o.textStrokeColor
        && textFillColor == o.textFillColor
        && textEmphasisColor == o.textEmphasisColor
        && colorForHighlight == o.colorForHighlight
        && visitedLinkTextStrokeColor == o.visitedLinkTextStrokeColor
        && visitedLinkTextFillColor == o.visitedLinkTextFillColor
        && visitedLinkTextEmphasisColor == o.visitedLinkTextEmphasisColor
        && caretColor == o.caretColor
        && visitedLinkCaretColor == o.visitedLinkCaretColor
        && overrideColor == o.overrideColor
        && overrideVisitedLinkColor == o.overrideVisitedLinkColor
        && accentColor == o.accentColor
        && scrollbarColor == o.scrollbarColor
        && dynamicRangeLimit == o.dynamicRangeLimit
#if ENABLE(CSS_TAP_HIGHLIGHT_COLOR)
        && tapHighlightColor == o.tapHighlightColor
#endif
        && textShadow == o.textShadow
        && cursorImages == o.cursorImages
        && textEmphasisStyle == o.textEmphasisStyle
        && textIndent == o.textIndent
        && textUnderlineOffset == o.textUnderlineOffset
        && textBoxEdge == o.textBoxEdge
        && lineFitEdge == o.lineFitEdge
        && strokeMiterLimit == o.strokeMiterLimit
        && widows == o.widows
        && orphans == o.orphans
        && textSecurity == o.textSecurity
        && userModify == o.userModify
        && wordBreak == o.wordBreak
        && overflowWrap == o.overflowWrap
        && nbspMode == o.nbspMode
        && lineBreak == o.lineBreak
#if ENABLE(WEBKIT_OVERFLOW_SCROLLING_CSS_PROPERTY)
        && overflowScrolling == o.overflowScrolling
#endif
        && textSizeAdjust == o.textSizeAdjust
        && webkitUserSelect == o.webkitUserSelect
        && usedUserSelect == o.usedUserSelect
        && speakAs == o.speakAs
        && hyphens == o.hyphens
        && hyphenateLimitBefore == o.hyphenateLimitBefore
        && hyphenateLimitAfter == o.hyphenateLimitAfter
        && hyphenateLimitLines == o.hyphenateLimitLines
        && internalHyphenateLimitCharsWord == o.internalHyphenateLimitCharsWord
#if ENABLE(DARK_MODE_CSS)
        && colorScheme == o.colorScheme
#endif
        && textCombine == o.textCombine
        && textEmphasisPosition == o.textEmphasisPosition
        && lineBoxContain == o.lineBoxContain
#if ENABLE(WEBKIT_TOUCH_CALLOUT_CSS_PROPERTY)
        && touchCallout == o.touchCallout
#endif
        && hyphenateCharacter == o.hyphenateCharacter
        && quotes == o.quotes
        && appleColorFilter == o.appleColorFilter
        && tabSize == o.tabSize
        && lineGrid == o.lineGrid
        && imageOrientation == o.imageOrientation
        && imageRendering == o.imageRendering
        && textAlignLast == o.textAlignLast
        && textJustify == o.textJustify
        && textDecorationSkipInk == o.textDecorationSkipInk
        && textUnderlinePosition == o.textUnderlinePosition
        && rubyPosition == o.rubyPosition
        && rubyAlign == o.rubyAlign
        && rubyOverhang == o.rubyOverhang
        && textZoom == o.textZoom
        && interpolateSize == o.interpolateSize
        && lineSnap == o.lineSnap
        && lineAlign == o.lineAlign
        && hangingPunctuation == o.hangingPunctuation
        && paintOrder == o.paintOrder
        && capStyle == o.capStyle
        && joinStyle == o.joinStyle
        && hasExplicitlySetStrokeWidth == o.hasExplicitlySetStrokeWidth
        && hasExplicitlySetStrokeColor == o.hasExplicitlySetStrokeColor
        && mathShift == o.mathShift
        && mathStyle == o.mathStyle
        && isInSubtreeWithBlendMode == o.isInSubtreeWithBlendMode
        && isForceHiddenByPositionVisibility == o.isForceHiddenByPositionVisibility
        && isHiddenByVisibilityAdjustment == o.isHiddenByVisibilityAdjustment
        && autoRevealsWhenFound == o.autoRevealsWhenFound
        && usedTouchAction == o.usedTouchAction
        && eventListenerRegionTypes == o.eventListenerRegionTypes
        && effectiveInert == o.effectiveInert
        && effectivelyTransparent == o.effectivelyTransparent
        && effectiveWrapInsideAvoid == o.effectiveWrapInsideAvoid
#if ENABLE(SPATIAL_PORTAL)
        && isInSpatialPortalScope == o.isInSpatialPortalScope
        && hasSpatialPortalAncestor == o.hasSpatialPortalAncestor
#endif
        && usedContentVisibility == o.usedContentVisibility
        && insideDefaultButton == o.insideDefaultButton
        && insideSubmitButton == o.insideSubmitButton
        && inBaseAppearanceSubtree == o.inBaseAppearanceSubtree
#if ENABLE(SMART_IMAGE_RESIZER)
        && isAffectedBySmartImageResizer == o.isAffectedBySmartImageResizer
#endif
#if ENABLE(ADAPTIVE_DARK_MODE)
        && appleColorFilterOverride == o.appleColorFilterOverride
#endif
#if HAVE(CORE_MATERIAL)
        && usedAppleVisualEffectForSubtree == o.usedAppleVisualEffectForSubtree
#endif
        && strokeWidth == o.strokeWidth
        && strokeColor == o.strokeColor
        && visitedLinkStrokeColor == o.visitedLinkStrokeColor
        && customProperties == o.customProperties
        && listStyleImage == o.listStyleImage
        && listStyleType == o.listStyleType
        && blockEllipsis == o.blockEllipsis
        && mathDepth == o.mathDepth;
}

#if !LOG_DISABLED
void InheritedRareData::dumpDifferences(TextStream& ts, const InheritedRareData& other) const
{
    customProperties->dumpDifferences(ts, other.customProperties);

    LOG_IF_DIFFERENT(usedZoom);

    LOG_IF_DIFFERENT(listStyleImage);

    LOG_IF_DIFFERENT(textStrokeWidth);

    LOG_IF_DIFFERENT(textStrokeColor);
    LOG_IF_DIFFERENT(textFillColor);
    LOG_IF_DIFFERENT(textEmphasisColor);
    LOG_IF_DIFFERENT(colorForHighlight);

    LOG_IF_DIFFERENT(visitedLinkTextStrokeColor);
    LOG_IF_DIFFERENT(visitedLinkTextFillColor);
    LOG_IF_DIFFERENT(visitedLinkTextEmphasisColor);

    LOG_IF_DIFFERENT(caretColor);
    LOG_IF_DIFFERENT(visitedLinkCaretColor);

    LOG_IF_DIFFERENT(overrideColor);
    LOG_IF_DIFFERENT(overrideVisitedLinkColor);

    LOG_IF_DIFFERENT(accentColor);

    LOG_IF_DIFFERENT(scrollbarColor);

    LOG_IF_DIFFERENT(dynamicRangeLimit);

    LOG_IF_DIFFERENT(textShadow);

    LOG_IF_DIFFERENT(cursorImages);

    LOG_IF_DIFFERENT(textEmphasisStyle);
    LOG_IF_DIFFERENT(textIndent);
    LOG_IF_DIFFERENT(textUnderlineOffset);

    LOG_IF_DIFFERENT(textBoxEdge);
    LOG_IF_DIFFERENT(lineFitEdge);

    LOG_IF_DIFFERENT(strokeMiterLimit);

    LOG_IF_DIFFERENT(widows);
    LOG_IF_DIFFERENT(orphans);

    LOG_IF_DIFFERENT_WITH_CAST(TextSecurity, textSecurity);
    LOG_IF_DIFFERENT_WITH_CAST(UserModify, userModify);

    LOG_IF_DIFFERENT_WITH_CAST(WordBreak, wordBreak);
    LOG_IF_DIFFERENT_WITH_CAST(OverflowWrap, overflowWrap);
    LOG_IF_DIFFERENT_WITH_CAST(NBSPMode, nbspMode);
    LOG_IF_DIFFERENT_WITH_CAST(LineBreak, lineBreak);
    LOG_IF_DIFFERENT_WITH_CAST(UserSelect, webkitUserSelect);
    LOG_IF_DIFFERENT_WITH_CAST(UserSelect, usedUserSelect);

    LOG_IF_DIFFERENT_WITH_FROM_RAW(SpeakAs, speakAs);

    LOG_IF_DIFFERENT_WITH_CAST(Hyphens, hyphens);
    LOG_IF_DIFFERENT_WITH_CAST(TextCombine, textCombine);
    LOG_IF_DIFFERENT_WITH_FROM_RAW(TextEmphasisPosition, textEmphasisPosition);
    LOG_IF_DIFFERENT_WITH_FROM_RAW(TextUnderlinePosition, textUnderlinePosition);

    LOG_IF_DIFFERENT_WITH_FROM_RAW(WebkitLineBoxContain, lineBoxContain);

    LOG_IF_DIFFERENT_WITH_CAST(ImageOrientation, imageOrientation);
    LOG_IF_DIFFERENT_WITH_CAST(ImageRendering, imageRendering);
    LOG_IF_DIFFERENT_WITH_CAST(LineSnap, lineSnap);
    LOG_IF_DIFFERENT_WITH_CAST(LineAlign, lineAlign);

#if ENABLE(WEBKIT_OVERFLOW_SCROLLING_CSS_PROPERTY)
    LOG_IF_DIFFERENT_WITH_CAST(WebkitOverflowScrolling, overflowScrolling);
#endif

    LOG_IF_DIFFERENT_WITH_CAST(TextAlignLast, textAlignLast);
    LOG_IF_DIFFERENT_WITH_CAST(TextJustify, textJustify);
    LOG_IF_DIFFERENT_WITH_CAST(TextDecorationSkipInk, textDecorationSkipInk);

    LOG_IF_DIFFERENT_WITH_CAST(RubyPosition, rubyPosition);
    LOG_IF_DIFFERENT_WITH_CAST(RubyAlign, rubyAlign);
    LOG_IF_DIFFERENT_WITH_CAST(RubyOverhang, rubyOverhang);

    LOG_IF_DIFFERENT_WITH_CAST(TextZoom, textZoom);
    LOG_IF_DIFFERENT_WITH_CAST(InterpolateSize, interpolateSize);

#if ENABLE(WEBKIT_TOUCH_CALLOUT_CSS_PROPERTY)
    LOG_IF_DIFFERENT_WITH_CAST(WebkitTouchCallout, touchCallout);
#endif

    LOG_IF_DIFFERENT_WITH_FROM_RAW(HangingPunctuation, hangingPunctuation);

    LOG_IF_DIFFERENT_WITH_FROM_RAW(SVGPaintOrder, paintOrder);
    LOG_IF_DIFFERENT_WITH_CAST(LineCap, capStyle);
    LOG_IF_DIFFERENT_WITH_CAST(LineJoin, joinStyle);

    LOG_IF_DIFFERENT_WITH_CAST(bool, hasExplicitlySetStrokeWidth);
    LOG_IF_DIFFERENT_WITH_CAST(bool, hasExplicitlySetStrokeColor);

    LOG_IF_DIFFERENT_WITH_CAST(MathShift, mathShift);
    LOG_IF_DIFFERENT_WITH_CAST(MathStyle, mathStyle);

    LOG_IF_DIFFERENT_WITH_CAST(bool, effectiveInert);
    LOG_IF_DIFFERENT_WITH_CAST(bool, effectivelyTransparent);
    LOG_IF_DIFFERENT_WITH_CAST(bool, effectiveWrapInsideAvoid);
#if ENABLE(SPATIAL_PORTAL)
    LOG_IF_DIFFERENT_WITH_CAST(bool, isInSpatialPortalScope);
    LOG_IF_DIFFERENT_WITH_CAST(bool, hasSpatialPortalAncestor);
#endif

    LOG_IF_DIFFERENT_WITH_CAST(bool, isInSubtreeWithBlendMode);
    LOG_IF_DIFFERENT_WITH_CAST(bool, isForceHiddenByPositionVisibility);
    LOG_IF_DIFFERENT_WITH_CAST(bool, isHiddenByVisibilityAdjustment);
    LOG_IF_DIFFERENT_WITH_CAST(bool, autoRevealsWhenFound);

    LOG_IF_DIFFERENT_WITH_CAST(ContentVisibility, usedContentVisibility);

    LOG_IF_DIFFERENT_WITH_CAST(bool, insideDefaultButton);
    LOG_IF_DIFFERENT_WITH_CAST(bool, insideSubmitButton);
    LOG_IF_DIFFERENT_WITH_CAST(bool, inBaseAppearanceSubtree);
#if ENABLE(SMART_IMAGE_RESIZER)
    LOG_IF_DIFFERENT_WITH_CAST(bool, isAffectedBySmartImageResizer);
#endif
#if ENABLE(ADAPTIVE_DARK_MODE)
    LOG_IF_DIFFERENT_WITH_CAST(AppleColorFilterOverride, appleColorFilterOverride);
#endif

#if HAVE(CORE_MATERIAL)
    LOG_IF_DIFFERENT_WITH_CAST(AppleVisualEffect, usedAppleVisualEffectForSubtree);
#endif

    LOG_IF_DIFFERENT(usedTouchAction);
    LOG_IF_DIFFERENT(eventListenerRegionTypes);

    LOG_IF_DIFFERENT(strokeWidth);
    LOG_IF_DIFFERENT(strokeColor);
    LOG_IF_DIFFERENT(visitedLinkStrokeColor);

    LOG_IF_DIFFERENT(hyphenateCharacter);
    LOG_IF_DIFFERENT(internalHyphenateLimitCharsWord);
    LOG_IF_DIFFERENT(hyphenateLimitBefore);
    LOG_IF_DIFFERENT(hyphenateLimitAfter);
    LOG_IF_DIFFERENT(hyphenateLimitLines);

#if ENABLE(DARK_MODE_CSS)
    LOG_IF_DIFFERENT(colorScheme);
#endif

    LOG_IF_DIFFERENT(quotes);

    appleColorFilter->dumpDifferences(ts, other.appleColorFilter);

    LOG_IF_DIFFERENT(lineGrid);
    LOG_IF_DIFFERENT(tabSize);

    LOG_IF_DIFFERENT(textSizeAdjust);

#if ENABLE(CSS_TAP_HIGHLIGHT_COLOR)
    LOG_IF_DIFFERENT(tapHighlightColor);
#endif

    LOG_IF_DIFFERENT(listStyleType);
    LOG_IF_DIFFERENT(blockEllipsis);

    LOG_IF_DIFFERENT(mathDepth);
}
#endif

} // namespace WebCore::Style
