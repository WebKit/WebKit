/*
 * Copyright (C) 2004 Zack Rusin <zack@kde.org>
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Alexey Proskuryakov <ap@webkit.org>
 * Copyright (C) 2007 Nicholas Shanks <webkit@nickshanks.com>
 * Copyright (C) 2011 Sencha, Inc. All rights reserved.
 * Copyright (C) 2013 Adobe Systems Incorporated. All rights reserved.
 * Copyright (C) 2025-2026 Samuel Weinig <sam@webkit.org>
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

#include "BoxSides.h"
#include "ColorSerialization.h"
#include "ContainerNodeInlines.h"
#include "CSSFontValue.h"
#include "CSSFunctionValue.h"
#include "CSSGridTemplateList.h"
#include "CSSKeywordValueInlines.h"
#include "CSSMarkup.h"
#include "CSSPrimitiveNumericTypes+Serialization.h"
#include "CSSPrimitiveValue.h"
#include "CSSProperty.h"
#include "CSSPropertyNames.h"
#include "CSSPropertyParserConsumer+Anchor.h"
#include "CSSRegisteredCustomProperty.h"
#include "CSSSerializationContext.h"
#include "CSSTransformListValue.h"
#include "CSSValueList.h"
#include "CSSValuePair.h"
#include "CSSValuePool.h"
#include "FontSelectionValueInlines.h"
#include "HTMLFrameOwnerElement.h"
#include "RenderBlock.h"
#include "RenderBoxInlines.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderGrid.h"
#include "RenderSVGModelObject.h"
#include "SVGElement.h"
#include "SVGLengthContext.h"
#include "Settings.h"
#include "StyleCalcSizeValue+Serialization.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+InitialInlines.h"
#include "StyleFontPaletteInlines.h"
#include "StyleExtractorState.h"
#include "StyleFontSizeFunctions.h"
#include "StyleInterpolation.h"
#include "StyleKeyword+CSSValueConversion.h"
#include "StyleKeyword+CSSValueCreation.h"
#include "StyleKeyword+Serialization.h"
#include "StyleOrderedNamedLinesCollector.h"
#include "StylePrimitiveNumericTypes+CSSValueCreation.h"
#include "StylePrimitiveNumericTypes+Conversions.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StylePrimitiveNumericTypes+EvaluationMinimum.h"
#include "StylePrimitiveNumericTypes+Serialization.h"
#include "StylePropertyShorthand.h"
#include "StylePropertyShorthandFunctions.h"
#include "StyleTransformFunction.h"
#include "StyleTransformResolver.h"
#include "WebAnimationUtilities.h"
#include "WritingMode.h"

namespace WebCore {
namespace Style {

// Custom handling of computed value extraction.
class ExtractorCustom {
public:
    static Ref<CSSValue> extractDirection(ExtractorState&);
    static Ref<CSSValue> extractWritingMode(ExtractorState&);
    static Ref<CSSValue> extractFloat(ExtractorState&);
    static Ref<CSSValue> extractContent(ExtractorState&);
    static Ref<CSSValue> extractLetterSpacing(ExtractorState&);
    static Ref<CSSValue> extractWordSpacing(ExtractorState&);
    static Ref<CSSValue> extractBaselineShift(ExtractorState&);
    static Ref<CSSValue> extractLineHeight(ExtractorState&);
    static Ref<CSSValue> extractFontFamily(ExtractorState&);
    static Ref<CSSValue> extractFontSize(ExtractorState&);
    static Ref<CSSValue> extractTop(ExtractorState&);
    static Ref<CSSValue> extractRight(ExtractorState&);
    static Ref<CSSValue> extractBottom(ExtractorState&);
    static Ref<CSSValue> extractLeft(ExtractorState&);
    static Ref<CSSValue> extractMarginTop(ExtractorState&);
    static Ref<CSSValue> extractMarginRight(ExtractorState&);
    static Ref<CSSValue> extractMarginBottom(ExtractorState&);
    static Ref<CSSValue> extractMarginLeft(ExtractorState&);
    static Ref<CSSValue> extractPaddingTop(ExtractorState&);
    static Ref<CSSValue> extractPaddingRight(ExtractorState&);
    static Ref<CSSValue> extractPaddingBottom(ExtractorState&);
    static Ref<CSSValue> extractPaddingLeft(ExtractorState&);
    static Ref<CSSValue> extractBorderTopWidth(ExtractorState&);
    static Ref<CSSValue> extractBorderRightWidth(ExtractorState&);
    static Ref<CSSValue> extractBorderBottomWidth(ExtractorState&);
    static Ref<CSSValue> extractBorderLeftWidth(ExtractorState&);
    static Ref<CSSValue> extractHeight(ExtractorState&);
    static Ref<CSSValue> extractWidth(ExtractorState&);
    static Ref<CSSValue> extractMaxHeight(ExtractorState&);
    static Ref<CSSValue> extractMaxWidth(ExtractorState&);
    static Ref<CSSValue> extractMinHeight(ExtractorState&);
    static Ref<CSSValue> extractMinWidth(ExtractorState&);
    static Ref<CSSValue> extractTransform(ExtractorState&);
    static RefPtr<CSSValue> extractBorderImageWidth(ExtractorState&);
    static Ref<CSSValue> extractTranslate(ExtractorState&);
    static Ref<CSSValue> extractScale(ExtractorState&);
    static Ref<CSSValue> extractRotate(ExtractorState&);
    static Ref<CSSValue> extractGridAutoFlow(ExtractorState&);
    static Ref<CSSValue> extractGridTemplateColumns(ExtractorState&);
    static Ref<CSSValue> extractGridTemplateRows(ExtractorState&);
    static Ref<CSSValue> extractAnimationDuration(ExtractorState&);
    static Ref<CSSValue> extractWidows(ExtractorState&);
    static Ref<CSSValue> extractOrphans(ExtractorState&);
    static Ref<CSSValue> extractWebkitTextCombine(ExtractorState&);
    static Ref<CSSValue> extractWebkitRubyPosition(ExtractorState&);
    static Ref<CSSValue> extractWebkitMaskComposite(ExtractorState&);
    static Ref<CSSValue> extractWebkitMaskSourceType(ExtractorState&);
    static Ref<CSSValue> extractColor(ExtractorState&);
    static Ref<CSSValue> extractCaretColor(ExtractorState&);
    static RefPtr<CSSValue> extractOutlineOffset(ExtractorState&);

    // MARK: Shorthands

    static RefPtr<CSSValue> extractAnimationShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractAnimationRangeShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBackgroundShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBackgroundPositionShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBlockStepShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderBlockShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderImageShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderInlineShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderBlockEndRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderBlockStartRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderBottomRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderInlineEndRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderInlineStartRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderLeftRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderRightRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractBorderTopRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractColumnsShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractContainerShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractFlexFlowShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractFontShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractFontSynthesisShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractFontVariantShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractHyphenateLimitCharsShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractInsetShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractLineClampShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractMaskShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractMaskBorderShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractMaskPositionShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractOffsetShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractOverscrollBehaviorShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractPageBreakAfterShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractPageBreakBeforeShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractPageBreakInsideShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractPerspectiveOriginShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractPositionTryShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractScrollTimelineShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractTextBoxShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractTextDecorationSkipShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractTextDecorationShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractTextWrapShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractTimelineTriggerActivationRangeShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractTimelineTriggerActiveRangeShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractTimelineTriggerShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractTransformOriginShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractTransitionShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractViewTimelineShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractWhiteSpaceShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractInternalVerticalAlignShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractWebkitBorderImageShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractWebkitBorderRadiusShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractWebkitColumnBreakAfterShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractWebkitColumnBreakBeforeShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractWebkitColumnBreakInsideShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractWebkitLineClampShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractWebkitMaskBoxImageShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractWebkitMaskPositionShorthand(ExtractorState&);
    static RefPtr<CSSValue> extractMarkerShorthand(ExtractorState&);

    // MARK: Custom Serialization

    static void extractDirectionSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWritingModeSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractFloatSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractContentSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractLetterSpacingSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWordSpacingSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBaselineShiftSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractLineHeightSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractFontFamilySerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractFontSizeSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTopSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractRightSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBottomSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractLeftSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMarginTopSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMarginRightSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMarginBottomSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMarginLeftSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractPaddingTopSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractPaddingRightSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractPaddingBottomSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractPaddingLeftSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderTopWidthSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderRightWidthSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderBottomWidthSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderLeftWidthSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractHeightSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWidthSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMaxHeightSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMaxWidthSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMinHeightSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMinWidthSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderImageWidthSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTransformSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTranslateSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractScaleSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractRotateSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractGridAutoFlowSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractGridTemplateColumnsSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractGridTemplateRowsSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractAnimationDurationSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWidowsSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractOrphansSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitTextCombineSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitRubyPositionSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitMaskCompositeSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitMaskSourceTypeSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractColorSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractCaretColorSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractOutlineOffsetSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);

    static void extractAnimationShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractAnimationRangeShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBackgroundShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBackgroundPositionShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBlockStepShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderBlockShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderImageShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderInlineShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderBlockEndRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderBlockStartRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderBottomRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderInlineEndRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderInlineStartRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderLeftRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderRightRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractBorderTopRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractColumnsShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractContainerShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractFlexFlowShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractFontShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractFontSynthesisShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractFontVariantShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractHyphenateLimitCharsShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractInsetShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractLineClampShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMaskShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMaskBorderShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMaskPositionShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractOffsetShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractOverscrollBehaviorShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractPageBreakAfterShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractPageBreakBeforeShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractPageBreakInsideShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractPerspectiveOriginShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractPositionTryShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractScrollTimelineShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTextBoxShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTextDecorationSkipShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTextDecorationShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTextWrapShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTimelineTriggerActivationRangeShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTimelineTriggerActiveRangeShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTimelineTriggerShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTransformOriginShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractTransitionShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractViewTimelineShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWhiteSpaceShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractInternalVerticalAlignShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitBorderImageShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitBorderRadiusShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitColumnBreakAfterShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitColumnBreakBeforeShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitColumnBreakInsideShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitLineClampShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitMaskBoxImageShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractWebkitMaskPositionShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);
    static void extractMarkerShorthandSerialization(ExtractorState&, StringBuilder&, const CSS::SerializationContext&);

    // MARK: Custom Initial Value Conditions

    static bool hidesThemeBorderRadius(ExtractorState&);
};

template<typename T, typename U> auto unzoomed(ExtractorState& state, U value) -> T
{
    return T { value / state.style->usedZoomForLength().value };
}

// MARK: - Shared Adaptor

// Shared adaptors are used by adaptors to further adapt a value that has been partially extracted from a ComputedStyle. Like adaptors, they use a provided functor to allow them to be used for both CSSValue creation and serialization.

template<CSSPropertyID propertyID> struct InsetEdgeSharedAdaptor {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, const InsetEdge& value, NOESCAPE const F& functor) const
    {
        // If the element is not displayed; return the "computed value".
        CheckedPtr box = dynamicDowncast<RenderBox>(state.renderer);
        if (!box)
            return functor(value);

        CheckedPtr containingBlock = dynamicDowncast<RenderBoxModelObject>(box->container());

        // Resolve a "computed value" percentage if the element is positioned.
        if (containingBlock && value.isPercentOrCalculated() && box->isPositioned()) {
            constexpr bool isVerticalProperty = (propertyID == CSSPropertyID::Top || propertyID == CSSPropertyID::Bottom);

            LayoutUnit containingBlockSize;
            if (box->isStickilyPositioned()) {
                CheckedRef enclosingClippingBox = box->enclosingClippingBoxForStickyPosition().first;
                if (isVerticalProperty == enclosingClippingBox->isHorizontalWritingMode())
                    containingBlockSize = enclosingClippingBox->contentBoxLogicalHeight();
                else
                    containingBlockSize = enclosingClippingBox->contentBoxLogicalWidth();
            } else {
                if (box->isOutOfFlowPositioned()) {
                    if (isVerticalProperty)
                        containingBlockSize = box->containingBlockRangeForPositioned(*containingBlock, BoxAxis::Vertical).size();
                    else
                        containingBlockSize = box->containingBlockRangeForPositioned(*containingBlock, BoxAxis::Horizontal).size();
                } else {
                    if (isVerticalProperty == containingBlock->isHorizontalWritingMode())
                        containingBlockSize = box->containingBlockLogicalHeightForContent(AvailableLogicalHeightType::ExcludeMarginBorderPadding);
                    else
                        containingBlockSize = box->containingBlockLogicalWidthForContent();
                }
            }
            return functor(unzoomed<Length<>>(state, evaluate<LayoutUnit>(value, containingBlockSize, state.style->usedZoomForLength())));
        }

        // Return a "computed value" length.
        if (!value.isAuto())
            return functor(value);

        auto insetUsedStyleRelative = [&](const RenderBox& box) -> LayoutUnit {
            // For relatively positioned boxes, the inset is with respect to the top edges
            // of the box itself. This ties together top/bottom and left/right to be
            // opposites of each other.
            //
            // See http://www.w3.org/TR/CSS2/visuren.html#relative-positioning
            //
            // Specifically;
            //   Since boxes are not split or stretched as a result of 'left' or
            //   'right', the used values are always: left = -right.
            // and
            //   Since boxes are not split or stretched as a result of 'top' or
            //   'bottom', the used values are always: top = -bottom.

            if constexpr (propertyID == CSSPropertyID::Top)
                return box.relativePositionOffset().height();
            else if constexpr (propertyID == CSSPropertyID::Right)
                return -(box.relativePositionOffset().width());
            else if constexpr (propertyID == CSSPropertyID::Bottom)
                return -(box.relativePositionOffset().height());
            else if constexpr (propertyID == CSSPropertyID::Left)
                return box.relativePositionOffset().width();
        };

        // The property won't be over-constrained if its computed value is "auto", so the "used value" can be returned.
        if (box->isRelativelyPositioned())
            return functor(unzoomed<Length<>>(state, insetUsedStyleRelative(*box)));

        auto insetUsedStyleOutOfFlowPositioned = [&](auto& container, auto& box) {
            // For out-of-flow positioned boxes, the inset is how far an box's margin
            // edge is inset below the edge of the box's containing block.
            // See http://www.w3.org/TR/CSS2/visuren.html#position-props
            //
            // Margins are included in offsetTop/offsetLeft so we need to remove them here.

            // Per spec, when position-area or anchor-center is used, the used value
            // of any auto inset properties and auto margin properties resolves to 0.
            // See https://drafts.csswg.org/css-anchor-position-1/#position-area.
            if (AnchorPositionEvaluator::isLayoutTimeAnchorPositioned(box.style()) && AnchorPositionEvaluator::defaultAnchorForBox(box)) [[unlikely]]
                return LayoutUnit { };

            if (CheckedPtr grid = dynamicDowncast<RenderGrid>(container)) {
                auto writingMode = grid->writingMode();
                auto physicalRange = [&](BoxAxis physicalAxis) {
                    bool usesColumns = (physicalAxis == BoxAxis::Horizontal) == writingMode.isHorizontal();
                    auto range = grid->gridAreaRangeForOutOfFlow(box, usesColumns ? Style::GridTrackSizingDirection::Columns : Style::GridTrackSizingDirection::Rows);
                    if (usesColumns ? writingMode.isInlineFlipped() : writingMode.isBlockFlipped()) {
                        auto containerSize = physicalAxis == BoxAxis::Horizontal ? grid->borderBoxWidth() : grid->borderBoxHeight();
                        range.moveTo(containerSize - range.max());
                    }
                    return range;
                };
                auto horizontalRange = physicalRange(BoxAxis::Horizontal);
                auto verticalRange = physicalRange(BoxAxis::Vertical);
                auto gridArea = LayoutRect(horizontalRange.min(), verticalRange.min(), horizontalRange.size(), verticalRange.size());

                if constexpr (propertyID == CSSPropertyID::Top)
                    return box.offsetTop() - box.marginTop() - (gridArea.y() - grid->borderTop());
                else if constexpr (propertyID == CSSPropertyID::Right)
                    return (gridArea.maxX() - grid->borderLeft()) - (box.offsetLeft() + box.offsetWidth() + box.marginRight());
                else if constexpr (propertyID == CSSPropertyID::Bottom)
                    return (gridArea.maxY() - grid->borderTop()) - (box.offsetTop() + box.offsetHeight() + box.marginBottom());
                else if constexpr (propertyID == CSSPropertyID::Left)
                    return box.offsetLeft() - box.marginLeft() - (gridArea.x() - grid->borderLeft());
            }

            auto paddingBoxWidth = [&]() -> LayoutUnit {
                return container.writingMode().isHorizontal() ? container.paddingBoxLogicalWidth() : container.paddingBoxLogicalHeight();
            };
            auto paddingBoxHeight = [&]() -> LayoutUnit {
                return container.writingMode().isHorizontal() ? container.paddingBoxLogicalHeight() : container.paddingBoxLogicalWidth();
            };
            if constexpr (propertyID == CSSPropertyID::Top)
                return box.offsetTop() - box.marginTop();
            else if constexpr (propertyID == CSSPropertyID::Right)
                return paddingBoxWidth() - (box.offsetLeft() + box.offsetWidth()) - box.marginRight();
            else if constexpr (propertyID == CSSPropertyID::Bottom)
                return paddingBoxHeight() - (box.offsetTop() + box.offsetHeight()) - box.marginBottom();
            else if constexpr (propertyID == CSSPropertyID::Left)
                return box.offsetLeft() - box.marginLeft();
        };

        if (containingBlock && box->isOutOfFlowPositioned())
            return functor(unzoomed<Length<>>(state, insetUsedStyleOutOfFlowPositioned(*containingBlock, *box)));

        return functor(CSS::Keyword::Auto { });
    }
};

template<CSSPropertyID propertyID> struct MarginEdgeSharedAdaptor {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, const MarginEdge& value, NOESCAPE const F& functor) const
    {
        auto usedValue = [](auto& box) {
            if constexpr (propertyID == CSSPropertyID::MarginTop)
                return box.marginTop();
            else if constexpr (propertyID == CSSPropertyID::MarginRight)
                return box.marginRight();
            else if constexpr (propertyID == CSSPropertyID::MarginBottom)
                return box.marginBottom();
            else if constexpr (propertyID == CSSPropertyID::MarginLeft)
                return box.marginLeft();
        };

        CheckedPtr box = dynamicDowncast<RenderBox>(state.renderer);
        if (!box)
            return functor(value);

        if constexpr (propertyID == CSSPropertyID::MarginRight) {
            if (value.isFixed())
                return functor(value);

            if (value.isPercentOrCalculated()) {
                // RenderBox gives a marginRight() that is the distance between the right-edge of the child box
                // and the right-edge of the containing box, when display == DisplayType::BlockFlow. Let's calculate the absolute
                // value of the specified margin-right % instead of relying on RenderBox's marginRight() value.
                return functor(unzoomed<Length<>>(state, evaluateMinimum<float>(value, box->containingBlockLogicalWidthForContent(), state.style->usedZoomForLength())));
            }
        }

        return functor(unzoomed<Length<>>(state, usedValue(*box)));
    }
};

template<CSSPropertyID propertyID> struct PaddingEdgeSharedAdaptor {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, const PaddingEdge& value, NOESCAPE const F& functor) const
    {
        CheckedPtr box = dynamicDowncast<RenderBox>(state.renderer);
        if (!box || value.value.isFixed())
            return functor(value);

        auto usedValue = [&](auto& box) {
            if constexpr (propertyID == CSSPropertyID::PaddingTop)
                return box.computedCSSPaddingTop();
            else if constexpr (propertyID == CSSPropertyID::PaddingRight)
                return box.computedCSSPaddingRight();
            else if constexpr (propertyID == CSSPropertyID::PaddingBottom)
                return box.computedCSSPaddingBottom();
            else if constexpr (propertyID == CSSPropertyID::PaddingLeft)
                return box.computedCSSPaddingLeft();
        };

        return functor(unzoomed<Length<>>(state, usedValue(*box)));
    }
};

template<CSSPropertyID propertyID> struct PreferredSizeSharedAdaptor {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, const PreferredSize& value, NOESCAPE const F& functor) const
    {
        auto sizingBox = [](auto& renderer) -> LayoutRect {
            if (auto* svgModelObject = dynamicDowncast<RenderSVGModelObject>(renderer))
                return svgModelObject->borderBoxRectEquivalent();
            auto* box = dynamicDowncast<RenderBox>(renderer);
            if (box)
                return box->style().boxSizing() == BoxSizing::BorderBox ? box->borderBoxRect() : box->computedCSSContentBoxRect();
            return LayoutRect();
        };

        auto isNonReplacedInline = [](auto& renderer) {
            return renderer.isInline() && !renderer.isBlockLevelReplacedOrAtomicInline();
        };

        // In SVG, width/height are geometry properties that only apply to specific elements
        // (svg, rect, image, foreignObject, inner svg). For those, the resolved value is the
        // used value. For other SVG elements (text, g, etc.), the resolved value is the computed value.
        // SVG shapes and inner svg elements that are not RenderBox subclasses need their CSS
        // values resolved directly via SVGLengthContext rather than from the bounding box.
        auto isSVGNonBoxGeometryElement = [](auto& renderer) {
            return renderer.isRenderOrLegacyRenderSVGImage()
                || renderer.isRenderOrLegacyRenderSVGRect();
        };

        if (state.renderer) {
            if (state.renderer->isSVGRenderer() && isSVGNonBoxGeometryElement(*state.renderer)) {
                // For SVG geometry elements that are not RenderBox subclasses, resolve the CSS
                // value directly using SVGLengthContext rather than reading from the bounding box,
                // because the bounding box may be empty when only one dimension is set. Per the
                // SVG2 sizing spec, keywords like 'auto' resolve to 0 for these elements; that
                // happens via SVGLengthContext's non-numeric fallback path.
                if (RefPtr svgElement = dynamicDowncast<SVGElement>(state.element.get())) {
                    SVGLengthContext lengthContext(svgElement.get());
                    if constexpr (propertyID == CSSPropertyID::Width)
                        return functor(Length<> { lengthContext.valueForLength(state.style->width(), ZoomFactor::none(), SVGLengthMode::Width) });
                    else if constexpr (propertyID == CSSPropertyID::Height)
                        return functor(Length<> { lengthContext.valueForLength(state.style->height(), ZoomFactor::none(), SVGLengthMode::Height) });
                }
            } else if (!state.renderer->isSVGRenderer() || state.renderer->isRenderOrLegacyRenderSVGRoot() || state.renderer->isRenderOrLegacyRenderSVGForeignObject()) {
                // For non-SVG elements (and SVG root / foreignObject which are proper RenderBox
                // subclasses), use the sizing box. Per CSS2 the "height"/"width" property does
                // not apply for non-replaced inline elements.
                if (!isNonReplacedInline(*state.renderer)) {
                    if constexpr (propertyID == CSSPropertyID::Height)
                        return functor(unzoomed<Length<>>(state, sizingBox(*state.renderer).height()));
                    else if constexpr (propertyID == CSSPropertyID::Width)
                        return functor(unzoomed<Length<>>(state, sizingBox(*state.renderer).width()));
                }
            }
        }
        return functor(value);
    }
};

template<CSSPropertyID> struct MaximumSizeSharedAdaptor {
    template<typename F> decltype(auto) computedValue(ExtractorState&, const MaximumSize& value, NOESCAPE const F& functor) const
    {
        if (value.isNone())
            return functor(CSS::Keyword::None { });
        return functor(value);
    }
};

template<CSSPropertyID> struct MinimumSizeSharedAdaptor {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, const MinimumSize& value, NOESCAPE const F& functor) const
    {
        auto isFlexOrGridItem = [](const RenderElement* renderer) {
            auto* box = dynamicDowncast<RenderBox>(renderer);
            return box && (box->isFlexItem() || box->isGridItem());
        };

        if (value.isAuto()) {
            if (isFlexOrGridItem(state.renderer))
                return functor(CSS::Keyword::Auto { });
            return functor(Length<> { 0 });
        }
        return functor(value);
    }
};

template<CSSPropertyID> struct PageBreakSharedAdaptor {
    template<typename F> decltype(auto) computedValue(ExtractorState&, BreakBetween value, NOESCAPE const F& functor) const
    {
        switch (value) {
        case BreakBetween::Page:
        case BreakBetween::LeftPage:
        case BreakBetween::RightPage:
        case BreakBetween::RectoPage:
        case BreakBetween::VersoPage:
            // CSS 2.1 allows us to map these to always.
            return functor(CSS::Keyword::Always { });
        case BreakBetween::Avoid:
        case BreakBetween::AvoidPage:
            return functor(CSS::Keyword::Avoid { });
        case BreakBetween::AvoidColumn:
        case BreakBetween::Column:
        case BreakBetween::Auto:
            return functor(CSS::Keyword::Auto { });
        }
        RELEASE_ASSERT_NOT_REACHED();
    }

    template<typename F> decltype(auto) computedValue(ExtractorState&, BreakInside value, NOESCAPE const F& functor) const
    {
        switch (value) {
        case BreakInside::Avoid:
        case BreakInside::AvoidPage:
            return functor(CSS::Keyword::Avoid { });
        case BreakInside::AvoidColumn:
        case BreakInside::Auto:
            return functor(CSS::Keyword::Auto { });
        }
        RELEASE_ASSERT_NOT_REACHED();
    }
};

template<CSSPropertyID> struct WebkitColumnBreakSharedAdaptor {
    template<typename F> decltype(auto) computedValue(ExtractorState&, BreakBetween value, NOESCAPE const F& functor) const
    {
        switch (value) {
        case BreakBetween::Column:
            return functor(CSS::Keyword::Always { });
        case BreakBetween::Avoid:
        case BreakBetween::AvoidColumn:
            return functor(CSS::Keyword::Avoid { });
        case BreakBetween::Page:
        case BreakBetween::LeftPage:
        case BreakBetween::RightPage:
        case BreakBetween::RectoPage:
        case BreakBetween::VersoPage:
        case BreakBetween::AvoidPage:
        case BreakBetween::Auto:
            return functor(CSS::Keyword::Auto { });
        }
        RELEASE_ASSERT_NOT_REACHED();
    }

    template<typename F> decltype(auto) computedValue(ExtractorState&, BreakInside value, NOESCAPE const F& functor) const
    {
        switch (value) {
        case BreakInside::Avoid:
        case BreakInside::AvoidColumn:
            return functor(CSS::Keyword::Avoid { });
        case BreakInside::AvoidPage:
        case BreakInside::Auto:
            return functor(CSS::Keyword::Auto { });
        }
        RELEASE_ASSERT_NOT_REACHED();
    }
};

// Text zoom is part of the exposed font size. Pages read it to detect text zoom.
inline float fontSizeIncludingTextZoom(const ExtractorState& state)
{
    auto size = state.style->fontDescription().unzoomedUsedSize();
    if (is<SVGElement>(state.element))
        return size;
    return size * textZoomFactorForFontSize(state.style, state.element->document());
}

// MARK: - Adaptors

// Adaptors are used to implement the logic for extracting a value from a ComputedStyle and performing some operation of the CSS value equivalent. This allows the same code to be used for CSS creation and serialization.

template<CSSPropertyID> struct PropertyExtractorAdaptor;

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Direction> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        if (state.element.ptr() == state.element->document().documentElement() && !state.style->hasExplicitlySetDirection())
            return functor(ComputedStyle::initialDirection());
        return functor(state.style->writingMode().computedTextDirection());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::WritingMode> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        if (state.element.ptr() == state.element->document().documentElement() && !state.style->hasExplicitlySetWritingMode())
            return functor(ComputedStyle::initialWritingMode());
        return functor(state.style->writingMode().computedWritingMode());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Float> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        if (state.style->hasOutOfFlowPosition())
            return functor(CSS::Keyword::None { });
        return functor(state.style->floating());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Content> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        if (state.style->hasUsedContentNone())
            return functor(CSS::Keyword::None { });
        return functor(state.style->content());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::LetterSpacing> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        // "For legacy reasons, a computed letter-spacing of zero yields a
        //  resolved value (getComputedStyle() return value) of `normal`."
        // https://www.w3.org/TR/css-text-4/#letter-spacing-property

        auto& spacing = state.style->computedLetterSpacing();
        if (auto fixedSpacing = spacing.tryFixed(); fixedSpacing && fixedSpacing->isZero())
            return functor(CSS::Keyword::Normal { });
        return functor(spacing);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::WordSpacing> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(state.style->computedWordSpacing());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::BaselineShift> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        // When 'vertical-align' is a shorthand, the legacy SVG `baseline` keyword computes to `0`, as CSS Inline 3
        // allows. It is still the initial value, so it can be stored regardless of the setting.
        // https://drafts.csswg.org/css-inline-3/#propdef-baseline-shift
        auto& baselineShift = state.style->baselineShift();
        if (baselineShift.isBaseline() && state.element->document().settings().cssVerticalAlignShorthandEnabled())
            return functor(BaselineShift { CSS::ValueLiteral<CSS::LengthUnit::Px> { 0 } });
        return functor(baselineShift);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::LineHeight> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return WTF::switchOn(state.style->textAutosizingAdjustedLineHeight(),
            [&](const CSS::Keyword::Normal& keyword) {
                return functor(keyword);
            },
            [&](const LineHeight::Length& fixed) {
                return functor(fixed);
            },
            [&](const LineHeight::Number& number) {
                if (state.valueType == ExtractorState::PropertyValueType::Computed)
                    return functor(number);

                return functor(LineHeight::Length { number.value * fontSizeIncludingTextZoom(state) });
            }
        );
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::FontFamily> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto fontFamily = state.style->fontFamily();
        if (fontFamily.size() == 1)
            return functor(fontFamily.first());
        return functor(fontFamily);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::FontSize> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(Length<CSS::Nonnegative> { fontSizeIncludingTextZoom(state) });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Top> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return InsetEdgeSharedAdaptor<CSSPropertyID::Top> { }.computedValue(state, state.style->top(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Right> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return InsetEdgeSharedAdaptor<CSSPropertyID::Right> { }.computedValue(state, state.style->right(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Bottom> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return InsetEdgeSharedAdaptor<CSSPropertyID::Bottom> { }.computedValue(state, state.style->bottom(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Left> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return InsetEdgeSharedAdaptor<CSSPropertyID::Left> { }.computedValue(state, state.style->left(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::MarginTop> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return MarginEdgeSharedAdaptor<CSSPropertyID::MarginTop> { }.computedValue(state, state.style->marginTop(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::MarginRight> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return MarginEdgeSharedAdaptor<CSSPropertyID::MarginRight> { }.computedValue(state, state.style->marginRight(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::MarginBottom> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return MarginEdgeSharedAdaptor<CSSPropertyID::MarginBottom> { }.computedValue(state, state.style->marginBottom(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::MarginLeft> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return MarginEdgeSharedAdaptor<CSSPropertyID::MarginLeft> { }.computedValue(state, state.style->marginLeft(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::PaddingTop> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return PaddingEdgeSharedAdaptor<CSSPropertyID::PaddingTop> { }.computedValue(state, state.style->paddingTop(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::PaddingRight> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return PaddingEdgeSharedAdaptor<CSSPropertyID::PaddingRight> { }.computedValue(state, state.style->paddingRight(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::PaddingBottom> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return PaddingEdgeSharedAdaptor<CSSPropertyID::PaddingBottom> { }.computedValue(state, state.style->paddingBottom(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::PaddingLeft> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return PaddingEdgeSharedAdaptor<CSSPropertyID::PaddingLeft> { }.computedValue(state, state.style->paddingLeft(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::BorderTopWidth> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(Style::effectiveBorderWidths(state.style.get()).top());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::BorderRightWidth> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(Style::effectiveBorderWidths(state.style.get()).right());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::BorderBottomWidth> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(Style::effectiveBorderWidths(state.style.get()).bottom());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::BorderLeftWidth> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(Style::effectiveBorderWidths(state.style.get()).left());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Height> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return PreferredSizeSharedAdaptor<CSSPropertyID::Height> { }.computedValue(state, state.style->height(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Width> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return PreferredSizeSharedAdaptor<CSSPropertyID::Width> { }.computedValue(state, state.style->width(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::MaxHeight> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return MaximumSizeSharedAdaptor<CSSPropertyID::MaxHeight> { }.computedValue(state, state.style->maxHeight(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::MaxWidth> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return MaximumSizeSharedAdaptor<CSSPropertyID::MaxWidth> { }.computedValue(state, state.style->maxWidth(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::MinHeight> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return MinimumSizeSharedAdaptor<CSSPropertyID::MinHeight> { }.computedValue(state, state.style->minHeight(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::MinWidth> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return MinimumSizeSharedAdaptor<CSSPropertyID::MinWidth> { }.computedValue(state, state.style->minWidth(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::GridAutoFlow> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        // FIXME: Adjust this once CSSWG clarifies exactly how the initial value should compute.
        // For now, this gives the most backwards-compatible behavior.
        auto gridFlow = state.style->gridAutoFlow();
        switch (gridFlow.direction()) {
        case GridAutoFlow::Direction::Column:
            switch (gridFlow.packing()) {
            case GridAutoFlow::Packing::Dense:
                return functor(SpaceSeparatedTuple { CSS::Keyword::Column { }, CSS::Keyword::Dense { } });
            case GridAutoFlow::Packing::Sparse:
                return functor(CSS::Keyword::Column { });
            }
        case GridAutoFlow::Direction::Row:
            switch (gridFlow.packing()) {
            case GridAutoFlow::Packing::Dense:
                if (!state.style->gridTemplateRows().isNone() && state.style->gridTemplateColumns().isNone()
                    && (state.style->display() == DisplayType::BlockGridLanes || state.style->display() == DisplayType::InlineGridLanes))
                    return functor(SpaceSeparatedTuple { CSS::Keyword::Row { }, CSS::Keyword::Dense { } });
                return functor(CSS::Keyword::Dense { });
            case GridAutoFlow::Packing::Sparse:
                return functor(CSS::Keyword::Row { });
            }
        default:
            ASSERT(state.style->display() != DisplayType::BlockGridLanes && state.style->display() != DisplayType::InlineGridLanes
                && state.style->display() != DisplayType::BlockGrid && state.style->display() != DisplayType::InlineGrid);
            switch (gridFlow.packing()) {
            case GridAutoFlow::Packing::Dense:
                return functor(CSS::Keyword::Dense { });
            case GridAutoFlow::Packing::Sparse:
                return functor(CSS::Keyword::Normal { });
            }
        }
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Rotate> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        if (state.renderer && state.renderer->isInlineBox())
            return functor(CSS::Keyword::None { });
        return functor(state.style->rotate());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Scale> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        if (state.renderer && state.renderer->isInlineBox())
            return functor(CSS::Keyword::None { });
        return functor(state.style->scale());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Translate> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        if (state.renderer && state.renderer->isInlineBox())
            return functor(CSS::Keyword::None { });
        return functor(state.style->translate());
    }
};

// FIXME: if 'auto' value is removed then this can likely also be removed.
template<> struct PropertyExtractorAdaptor<CSSPropertyID::Widows> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(state.style->widows().tryValue().value_or(2));
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Orphans> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(state.style->orphans().tryValue().value_or(2));
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::WebkitTextCombine> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto textCombine = state.style->textCombine();
        if (textCombine == TextCombine::All)
            return functor(CSS::Keyword::Horizontal { });
        return functor(textCombine);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::WebkitRubyPosition> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        switch (state.style->rubyPosition()) {
        case RubyPosition::Over:
            return functor(CSS::Keyword::Before { });
        case RubyPosition::Under:
            return functor(CSS::Keyword::After { });
        case RubyPosition::InterCharacter:
        case RubyPosition::LegacyInterCharacter:
            return functor(CSS::Keyword::InterCharacter { });
        }
        RELEASE_ASSERT_NOT_REACHED();
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::BlockStep> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto blockStepSize = state.style->blockStepSize();
        bool hasBlockStepSize = blockStepSize != ComputedStyle::initialBlockStepSize();
        auto blockStepSizeValue = [&] -> std::optional<BlockStepSize> {
            return hasBlockStepSize ? std::make_optional(blockStepSize) : std::nullopt;
        };

        auto blockStepInsert = state.style->blockStepInsert();
        bool hasBlockStepInsert = blockStepInsert != ComputedStyle::initialBlockStepInsert();
        auto blockStepInsertValue = [&] -> std::optional<BlockStepInsert> {
            return hasBlockStepInsert ? std::make_optional(blockStepInsert) : std::nullopt;
        };

        auto blockStepAlign = state.style->blockStepAlign();
        bool hasBlockStepAlign = blockStepAlign != ComputedStyle::initialBlockStepAlign();
        auto blockStepAlignValue = [&] -> std::optional<BlockStepAlign> {
            return hasBlockStepAlign ? std::make_optional(blockStepAlign) : std::nullopt;
        };

        auto blockStepRound = state.style->blockStepRound();
        bool hasBlockStepRound = blockStepRound != ComputedStyle::initialBlockStepRound();
        auto blockStepRoundValue = [&] -> std::optional<BlockStepRound> {
            return hasBlockStepRound ? std::make_optional(blockStepRound) : std::nullopt;
        };

        if (!hasBlockStepSize && !hasBlockStepInsert && !hasBlockStepAlign && !hasBlockStepRound)
            return functor(CSS::Keyword::None { });

        return functor(SpaceSeparatedTuple { blockStepSizeValue(), blockStepInsertValue(), blockStepAlignValue(), blockStepRoundValue() });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::FontSynthesis> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto& description = state.style->fontDescription();

        bool hasWeight = description.hasAutoFontSynthesisWeight();
        auto weightValue = [&] -> std::optional<CSS::Keyword::Weight> {
            return hasWeight ? std::make_optional(CSS::Keyword::Weight { }) : std::nullopt;
        };

        bool hasStyle = description.hasAutoFontSynthesisStyle();
        auto styleValue = [&] -> std::optional<CSS::Keyword::Style> {
            return hasStyle ? std::make_optional(CSS::Keyword::Style { }) : std::nullopt;
        };

        bool hasSmallCaps = description.hasAutoFontSynthesisSmallCaps();
        auto smallCapsValue = [&] -> std::optional<CSS::Keyword::SmallCaps> {
            return hasSmallCaps ? std::make_optional(CSS::Keyword::SmallCaps { }) : std::nullopt;
        };

        if (!hasWeight && !hasStyle && !hasSmallCaps)
            return functor(CSS::Keyword::None { });
        return functor(SpaceSeparatedTuple { weightValue(), styleValue(), smallCapsValue() });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::LineClamp> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto maxLines = state.style->maxLines().tryValue();
        if (!maxLines)
            return functor(CSS::Keyword::None { });
        return functor(SpaceSeparatedTuple { *maxLines, state.style->blockEllipsis() });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::MaskBorder> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(state.style->maskBorder());
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::OverscrollBehavior> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto overscrollBehaviorX = state.style->overscrollBehaviorX();
        auto overscrollBehaviorY = state.style->overscrollBehaviorY();
        if (overscrollBehaviorX == overscrollBehaviorY)
            return functor(overscrollBehaviorX);
        return functor(SpaceSeparatedTuple { overscrollBehaviorX, overscrollBehaviorY });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::PageBreakAfter> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return PageBreakSharedAdaptor<CSSPropertyID::PageBreakAfter> { }.computedValue(state, state.style->breakAfter(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::PageBreakBefore> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return PageBreakSharedAdaptor<CSSPropertyID::PageBreakBefore> { }.computedValue(state, state.style->breakBefore(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::PageBreakInside> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return PageBreakSharedAdaptor<CSSPropertyID::PageBreakInside> { }.computedValue(state, state.style->breakInside(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::WebkitColumnBreakAfter> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return WebkitColumnBreakSharedAdaptor<CSSPropertyID::WebkitColumnBreakAfter> { }.computedValue(state, state.style->breakAfter(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::WebkitColumnBreakBefore> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return WebkitColumnBreakSharedAdaptor<CSSPropertyID::WebkitColumnBreakBefore> { }.computedValue(state, state.style->breakBefore(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::WebkitColumnBreakInside> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return WebkitColumnBreakSharedAdaptor<CSSPropertyID::WebkitColumnBreakInside> { }.computedValue(state, state.style->breakInside(), functor);
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::PerspectiveOrigin> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        if (state.renderer) {
            auto box = state.renderer->transformReferenceBoxRect(state.style);
            auto zoom = state.style->usedZoomForLength();

            auto perspectiveOriginX = unzoomed<Length<>>(state, evaluate<float>(state.style->perspectiveOriginX(), box.width(), zoom));
            auto perspectiveOriginY = unzoomed<Length<>>(state, evaluate<float>(state.style->perspectiveOriginY(), box.height(), zoom));

            return functor(SpaceSeparatedTuple { perspectiveOriginX, perspectiveOriginY });
        }

        return functor(SpaceSeparatedTuple { state.style->perspectiveOriginX(), state.style->perspectiveOriginY() });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::TextBox> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto textBoxTrim = state.style->textBoxTrim();
        auto textBoxEdge = state.style->textBoxEdge();

        auto hasDefaultTextBoxTrim = textBoxTrim == ComputedStyle::initialTextBoxTrim();
        auto hasDefaultTextBoxEdge = textBoxEdge == ComputedStyle::initialTextBoxEdge();

        if (hasDefaultTextBoxTrim && hasDefaultTextBoxEdge)
            return functor(CSS::Keyword::Normal { });
        if (hasDefaultTextBoxEdge)
            return functor(textBoxTrim);
        if (textBoxTrim == TextBoxTrim::TrimBoth)
            return functor(textBoxEdge);

        return functor(SpaceSeparatedTuple { textBoxTrim, textBoxEdge });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::TextDecoration> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto textDecorationLine = state.style->textDecorationLine();
        bool hasTextDecorationLine = textDecorationLine != ComputedStyle::initialTextDecorationLine();
        auto textDecorationLineValue = [&] -> std::optional<TextDecorationLine> {
            return hasTextDecorationLine ? std::make_optional(textDecorationLine) : std::nullopt;
        };

        auto textDecorationThickness = state.style->textDecorationThickness();
        bool hasTextDecorationThickness = state.style->textDecorationThickness() != ComputedStyle::initialTextDecorationThickness();
        auto textDecorationThicknessValue = [&] -> std::optional<TextDecorationThickness> {
            return hasTextDecorationThickness ? std::make_optional(textDecorationThickness) : std::nullopt;
        };

        auto textDecorationStyle = state.style->textDecorationStyle();
        bool hasTextDecorationStyle = state.style->textDecorationStyle() != ComputedStyle::initialTextDecorationStyle();
        auto textDecorationStyleValue = [&] -> std::optional<TextDecorationStyle> {
            return hasTextDecorationStyle ? std::make_optional(textDecorationStyle) : std::nullopt;
        };

        auto textDecorationColor = state.style->textDecorationColor();
        bool hasTextDecorationColor = !textDecorationColor.isCurrentColor();
        auto textDecorationColorValue = [&] -> std::optional<Color> {
            return hasTextDecorationColor ? std::make_optional(textDecorationColor) : std::nullopt;
        };

        if (!hasTextDecorationLine && !hasTextDecorationStyle && !hasTextDecorationColor && !hasTextDecorationThickness)
            return functor(CSS::Keyword::None { });

        return functor(SpaceSeparatedTuple { textDecorationLineValue(), textDecorationThicknessValue(), textDecorationStyleValue(), textDecorationColorValue() });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::TextWrap> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto textWrapMode = state.style->textWrapMode();
        auto textWrapStyle = state.style->textWrapStyle();

        // Omit default longhand values.
        if (textWrapStyle == ComputedStyle::initialTextWrapStyle())
            return functor(textWrapMode);
        if (textWrapMode == ComputedStyle::initialTextWrapMode())
            return functor(textWrapStyle);

        return functor(SpaceSeparatedTuple { textWrapMode, textWrapStyle });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::TransformOrigin> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        if (state.renderer) {
            auto box = state.renderer->transformReferenceBoxRect(state.style);
            auto zoom = state.style->usedZoomForLength();

            auto transformOriginX = unzoomed<Length<>>(state, evaluate<float>(state.style->transformOriginX(), box.width(), zoom));
            auto transformOriginY = unzoomed<Length<>>(state, evaluate<float>(state.style->transformOriginY(), box.height(), zoom));

            if (auto transformOriginZ = state.style->transformOriginZ(); !transformOriginZ.isZero())
                return functor(SpaceSeparatedTuple { transformOriginX, transformOriginY, transformOriginZ });
            return functor(SpaceSeparatedTuple { transformOriginX, transformOriginY });
        }

        if (auto transformOriginZ = state.style->transformOriginZ(); !transformOriginZ.isZero())
            return functor(SpaceSeparatedTuple { state.style->transformOriginX(), state.style->transformOriginY(), transformOriginZ });
        return functor(SpaceSeparatedTuple { state.style->transformOriginX(), state.style->transformOriginY() });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::WhiteSpace> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        auto whiteSpaceCollapse = state.style->whiteSpaceCollapse();
        auto textWrapMode = state.style->textWrapMode();
        auto whiteSpaceTrim = state.style->whiteSpaceTrim();

        if (whiteSpaceTrim.isNone()) {
            // Convert to backwards-compatible keywords if possible.
            if (whiteSpaceCollapse == WhiteSpaceCollapse::Collapse && textWrapMode == TextWrapMode::Wrap)
                return functor(CSS::Keyword::Normal { });
            if (whiteSpaceCollapse == WhiteSpaceCollapse::Preserve && textWrapMode == TextWrapMode::NoWrap)
                return functor(CSS::Keyword::Pre { });
            if (whiteSpaceCollapse == WhiteSpaceCollapse::Preserve && textWrapMode == TextWrapMode::Wrap)
                return functor(CSS::Keyword::PreWrap { });
            if (whiteSpaceCollapse == WhiteSpaceCollapse::PreserveBreaks && textWrapMode == TextWrapMode::Wrap)
                return functor(CSS::Keyword::PreLine { });

            // Omit default longhand values.
            if (whiteSpaceCollapse == ComputedStyle::initialWhiteSpaceCollapse())
                return functor(textWrapMode);
            if (textWrapMode == ComputedStyle::initialTextWrapMode())
                return functor(whiteSpaceCollapse);

            return functor(SpaceSeparatedTuple { whiteSpaceCollapse, textWrapMode });
        }

        // white-space-trim has a non-initial value, so the backwards-compatible keywords don't apply.
        // Omit default longhand values.
        if (whiteSpaceCollapse == ComputedStyle::initialWhiteSpaceCollapse() && textWrapMode == ComputedStyle::initialTextWrapMode())
            return functor(whiteSpaceTrim);
        if (whiteSpaceCollapse == ComputedStyle::initialWhiteSpaceCollapse())
            return functor(SpaceSeparatedTuple { textWrapMode, whiteSpaceTrim });
        if (textWrapMode == ComputedStyle::initialTextWrapMode())
            return functor(SpaceSeparatedTuple { whiteSpaceCollapse, whiteSpaceTrim });

        return functor(SpaceSeparatedTuple { whiteSpaceCollapse, textWrapMode, whiteSpaceTrim });
    }
};

// The CSS Inline 3 'vertical-align' shorthand, which 'vertical-align' resolves to when CSSVerticalAlignShorthandEnabled is enabled.
template<> struct PropertyExtractorAdaptor<CSSPropertyID::InternalVerticalAlign> {
    // The legacy SVG values of 'alignment-baseline' are not allowed in the shorthand, so it can't represent them.
    static bool canRepresent(const ExtractorState& state)
    {
        switch (state.style->alignmentBaseline()) {
        case AlignmentBaseline::BeforeEdge:
        case AlignmentBaseline::TextBeforeEdge:
        case AlignmentBaseline::AfterEdge:
        case AlignmentBaseline::TextAfterEdge:
        case AlignmentBaseline::Hanging:
            return false;
        default:
            return true;
        }
    }

    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        // https://drafts.csswg.org/css-inline-3/#transverse-alignment
        ASSERT(canRepresent(state));

        auto baselineSource = state.style->baselineSource();
        auto alignmentBaseline = state.style->alignmentBaseline();
        auto& baselineShift = state.style->baselineShift();

        // Omit initial values, in the canonical order of the grammar. The legacy SVG `baseline` keyword of 'baseline-shift'
        // computes to its initial value of 0.
        bool hasInitialBaselineSource = baselineSource == ComputedStyle::initialBaselineSource();
        bool hasInitialAlignmentBaseline = alignmentBaseline == ComputedStyle::initialAlignmentBaseline();
        bool hasInitialBaselineShift = [&] {
            if (baselineShift.isBaseline())
                return true;
            auto lengthPercentage = baselineShift.tryLengthPercentage();
            if (!lengthPercentage)
                return false;
            auto fixed = lengthPercentage->tryFixed();
            return fixed && fixed->isZero();
        }();

        if (hasInitialBaselineSource && hasInitialAlignmentBaseline && hasInitialBaselineShift)
            return functor(CSS::Keyword::Baseline { });
        if (hasInitialBaselineSource && hasInitialAlignmentBaseline)
            return functor(baselineShift);
        if (hasInitialBaselineSource && hasInitialBaselineShift)
            return functor(alignmentBaseline);
        if (hasInitialAlignmentBaseline && hasInitialBaselineShift)
            return functor(baselineSource);
        if (hasInitialBaselineSource)
            return functor(SpaceSeparatedTuple { alignmentBaseline, baselineShift });
        if (hasInitialAlignmentBaseline)
            return functor(SpaceSeparatedTuple { baselineSource, baselineShift });
        if (hasInitialBaselineShift)
            return functor(SpaceSeparatedTuple { baselineSource, alignmentBaseline });
        return functor(SpaceSeparatedTuple { baselineSource, alignmentBaseline, baselineShift });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::Color> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(Style::Color { state.style->color() });
    }
};

template<> struct PropertyExtractorAdaptor<CSSPropertyID::CaretColor> {
    template<typename F> decltype(auto) computedValue(ExtractorState& state, NOESCAPE const F& functor) const
    {
        return functor(state.style->caretColor().colorOrCurrentColor());
    }
};

// MARK: - Adaptor Invokers

template<CSSPropertyID propertyID> Ref<CSSValue> extractCSSValue(ExtractorState& state)
{
    return PropertyExtractorAdaptor<propertyID> { }.computedValue(state, [&](auto&& value) {
        return createCSSValue(state.pool, state.style, value);
    });
}

template<CSSPropertyID propertyID> void extractSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    PropertyExtractorAdaptor<propertyID> { }.computedValue(state, [&](auto&& value) {
        serializationForCSS(builder, context, state.style, value);
    });
}

// MARK: - Utilities

template<CSSPropertyID propertyID, typename List, typename Mapper> Ref<CSSValue> extractCoordinatedValueListValue(ExtractorState& state, const List& list, NOESCAPE const Mapper& mapper)
{
    using PropertyAccessor = CoordinatedValueListPropertyConstAccessor<propertyID>;

    CSSValueListBuilder resultListBuilder;

    if (!list.isInitial()) {
        for (auto& value : list.template computedValuesForProperty<propertyID>())
            resultListBuilder.append(mapper(state, PropertyAccessor { value }.get(), value, list));
    } else
        resultListBuilder.append(mapper(state, PropertyAccessor::initial(), std::nullopt, list));

    return CSSValueList::createCommaSeparated(WTF::move(resultListBuilder));
}

template<CSSPropertyID propertyID, typename List, typename Mapper> void extractCoordinatedValueListSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, const List& list, NOESCAPE const Mapper& mapper)
{
    using PropertyAccessor = CoordinatedValueListPropertyConstAccessor<propertyID>;

    bool includeComma = false;

    if (!list.isInitial()) {
        for (auto& value : list.template computedValuesForProperty<propertyID>()) {
            if (includeComma)
                builder.append(", "_s);
            mapper(state, builder, context, PropertyAccessor { value }.get(), value, list);
            includeComma = true;
        }
    } else
        mapper(state, builder, context, PropertyAccessor::initial(), std::nullopt, list);
}

template<GridTrackSizingDirection direction> Ref<CSSValue> extractGridTemplateValue(ExtractorState& state)
{
    auto addValuesForNamedGridLinesAtIndex = [&](auto& list, auto& collector, auto i, auto renderEmpty) {
        if (collector.isEmpty() && !renderEmpty)
            return;

        GridLineNames lineNames;
        collector.collectLineNamesForIndex(lineNames, i);
        if (!lineNames.isEmpty() || renderEmpty)
            list.append(toCSS(lineNames, state.style));
    };

    CheckedPtr renderGrid = dynamicDowncast<RenderGrid>(state.renderer);

    auto& tracks = state.style->gridTemplateList(direction);
    auto& trackSizes = tracks.sizes;
    auto& autoRepeatTrackSizes = tracks.autoRepeatSizes;
    bool isSubgrid = tracks.subgrid;

    // Handle the 'none' case.
    bool trackListIsEmpty = trackSizes.isEmpty() && autoRepeatTrackSizes.isEmpty();
    if (renderGrid && trackListIsEmpty && !isSubgrid) {
        // For grids we should consider every listed track, whether implicitly or explicitly created.
        trackListIsEmpty = renderGrid->trackSizesForComputedStyle(direction).isEmpty();
    }

    if (trackListIsEmpty && !isSubgrid)
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });

    // If the element is a grid container, the resolved value is the used value,
    // specifying track sizes in pixels and expanding the repeat() notation.
    // If subgrid was specified, but the element isn't a subgrid (due to not having
    // an appropriate grid parent), then we fall back to using the specified value.
    if (renderGrid && (!isSubgrid || renderGrid->isSubgrid(direction))) {
        if (isSubgrid) {
            CSS::GridSubgrid subgrid;

            OrderedNamedLinesCollectorInSubgridLayout collector(state, tracks, renderGrid->numTracks(direction));
            for (int i = 0; i < collector.namedGridLineCount(); i++)
                addValuesForNamedGridLinesAtIndex(subgrid.value.value, collector, i, true);

            return CSS::createCSSValue(state.pool, CSS::GridTemplateList { WTF::move(subgrid) });
        }

        CSS::GridTrackList trackList;

        OrderedNamedLinesCollectorInGridLayout collector(state, tracks, renderGrid->autoRepeatCountForDirection(direction), autoRepeatTrackSizes.size());
        auto& computedTrackSizes = renderGrid->trackSizesForComputedStyle(direction);
        // Named grid line indices are relative to the explicit grid, but we are including all tracks.
        // So we need to subtract the number of leading implicit tracks in order to get the proper line index.
        int offset = -renderGrid->explicitGridStartForDirection(direction);

        int start = 0;
        int end = computedTrackSizes.size();
        ASSERT(start <= end);
        ASSERT(static_cast<unsigned>(end) <= computedTrackSizes.size());
        for (int i = start; i < end; ++i) {
            if (i + offset >= 0)
                addValuesForNamedGridLinesAtIndex(trackList.value.value, collector, i + offset, false);

            trackList.value.value.append(CSS::GridTrackSize { CSS::GridTrackBreadth {
                toCSS(LengthPercentage<CSS::Nonnegative> {
                    unzoomed<Length<CSS::Nonnegative>>(state, computedTrackSizes[i])
                }, state.style)
            } });
        }
        if (end + offset >= 0)
            addValuesForNamedGridLinesAtIndex(trackList.value.value, collector, end + offset, false);

        return CSS::createCSSValue(state.pool, CSS::GridTemplateList { WTF::move(trackList) });
    }

    // Otherwise, the resolved value is the computed value, preserving repeat().
    auto& computedTracks = tracks.list;

    if (isSubgrid) {
        CSS::GridSubgrid subgrid;

        auto addRepeatEntry = [&](auto& repeated, const RepeatEntry& entry) {
            WTF::switchOn(entry,
                [&](const GridLineNames& names) {
                    repeated.value.append(toCSS(names, state.style));
                },
                [&](const GridTrackSize&) {
                    ASSERT_NOT_REACHED();
                }
            );
        };

        for (auto& entry : computedTracks) {
            WTF::switchOn(entry,
                [&](const GridTrackSize&) {
                    ASSERT_NOT_REACHED();
                },
                [&](const GridLineNames& names) {
                    // Subgrids don't have track sizes specified, so empty line names sets
                    // need to be serialized, as they are meaningful placeholders.
                    subgrid.value.value.append(toCSS(names, state.style));
                },
                [&](const GridTrackEntryRepeat& repeat) {
                    using Repetitions = CSS::GridNameRepeatFunctionParameters::Repetitions;
                    SpaceSeparatedVector<CSS::GridNameRepeatFunctionParameters::Repeated> repeated;
                    for (auto& repeatEntry : repeat.list)
                        addRepeatEntry(repeated, repeatEntry);

                    subgrid.value.value.append(CSS::GridNameRepeatFunction {
                        .parameters {
                            .repetitions = Repetitions { toCSS(Integer<CSS::Positive, unsigned> { repeat.repeats }, state.style) },
                            .repeated = WTF::move(repeated),
                        }
                    });
                },
                [&](const GridTrackEntryAutoRepeat& repeat) {
                    ASSERT(repeat.type == AutoRepeatType::Fill);
                    using Repetitions = CSS::GridNameRepeatFunctionParameters::Repetitions;
                    SpaceSeparatedVector<CSS::GridNameRepeatFunctionParameters::Repeated> repeated;
                    for (auto& repeatEntry : repeat.list)
                        addRepeatEntry(repeated, repeatEntry);

                    subgrid.value.value.append(CSS::GridNameRepeatFunction {
                        .parameters {
                            .repetitions = Repetitions { CSS::Keyword::AutoFill { } },
                            .repeated = WTF::move(repeated),
                        }
                    });
                },
                [&](const GridTrackEntrySubgrid&) {
                    // Nothing to do.
                }
            );
        }

        return CSS::createCSSValue(state.pool, CSS::GridTemplateList { WTF::move(subgrid) });
    }

    auto addRepeatEntry = [&](auto& repeated, const RepeatEntry& entry) {
        WTF::switchOn(entry,
            [&](const GridLineNames& names) {
                if (names.isEmpty())
                    return;
                repeated.value.append(toCSS(names, state.style));
            },
            [&](const GridTrackSize& trackSize) {
                repeated.value.append(toCSS(trackSize, state.style));
            }
        );
    };

    CSS::GridTrackList trackList;

    for (auto& entry : computedTracks) {
        WTF::switchOn(entry,
            [&](const GridTrackSize& size) {
                trackList.value.value.append(toCSS(size, state.style));
            },
            [&](const GridLineNames& names) {
                if (names.isEmpty())
                    return;
                trackList.value.value.append(toCSS(names, state.style));
            },
            [&](const GridTrackEntryRepeat& repeat) {
                using Repetitions = CSS::GridTrackRepeatFunctionParameters::Repetitions;
                SpaceSeparatedVector<CSS::GridTrackRepeatFunctionParameters::Repeated> repeated;
                for (auto& repeatEntry : repeat.list)
                    addRepeatEntry(repeated, repeatEntry);

                trackList.value.value.append(CSS::GridTrackRepeatFunction {
                    .parameters {
                        .repetitions = Repetitions { toCSS(Integer<CSS::Positive, unsigned> { repeat.repeats }, state.style) },
                        .repeated = WTF::move(repeated),
                    }
                });
            },
            [&](const GridTrackEntryAutoRepeat& repeat) {
                using Repetitions = CSS::GridTrackRepeatFunctionParameters::Repetitions;
                SpaceSeparatedVector<CSS::GridTrackRepeatFunctionParameters::Repeated> repeated;
                for (auto& repeatEntry : repeat.list)
                    addRepeatEntry(repeated, repeatEntry);

                trackList.value.value.append(CSS::GridTrackRepeatFunction {
                    .parameters {
                        .repetitions = repeat.type == AutoRepeatType::Fill ? Repetitions { CSS::Keyword::AutoFill { } } : Repetitions { CSS::Keyword::AutoFit { } },
                        .repeated = WTF::move(repeated),
                    }
                });
            },
            [&](const GridTrackEntrySubgrid&) {
                ASSERT_NOT_REACHED();
            }
        );
    }

    return CSS::createCSSValue(state.pool, CSS::GridTemplateList { WTF::move(trackList) });
}

template<GridTrackSizingDirection direction> void extractGridTemplateSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
    builder.append(extractGridTemplateValue<direction>(state)->cssText(context));
}

// MARK: Shorthand Utilities

inline Ref<CSSValue> extractSingleShorthand(ExtractorState& state, const StylePropertyShorthand& shorthand)
{
    ASSERT(shorthand.length() == 1);
    return ExtractorGenerated::extractValue(state, *shorthand.begin()).releaseNonNull();
}

inline void extractSingleShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, const StylePropertyShorthand& shorthand)
{
    ASSERT(shorthand.length() == 1);
    ExtractorGenerated::extractValueSerialization(state, builder, context, *shorthand.begin());
}

inline Ref<CSSValueList> extractStandardSpaceSeparatedShorthand(ExtractorState& state, const StylePropertyShorthand& shorthand)
{
    CSSValueListBuilder list;
    for (auto longhand : shorthand)
        list.append(ExtractorGenerated::extractValue(state, longhand).releaseNonNull());
    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

inline void extractStandardSpaceSeparatedShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, const StylePropertyShorthand& shorthand)
{
    builder.append(interleave(shorthand, [&](auto& builder, const auto& longhand) {
        ExtractorGenerated::extractValueSerialization(state, builder, context, longhand);
    }, ' '));
}

inline Ref<CSSValue> extractStandardSlashSeparatedShorthand(ExtractorState& state, const StylePropertyShorthand& shorthand)
{
    CSSValueListBuilder builder;
    for (auto longhand : shorthand)
        builder.append(ExtractorGenerated::extractValue(state, longhand).releaseNonNull());
    return CSSValueList::createSlashSeparated(WTF::move(builder));
}

inline void extractStandardSlashSeparatedShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, const StylePropertyShorthand& shorthand)
{
    builder.append(interleave(shorthand, [&](auto& builder, const auto& longhand) {
        ExtractorGenerated::extractValueSerialization(state, builder, context, longhand);
    }, " / "_s));
}

inline RefPtr<CSSValue> extractCoalescingPairShorthand(ExtractorState& state, const StylePropertyShorthand& shorthand)
{
    // Assume the properties are in the usual order start, end.
    auto longhands = shorthand.properties();
    auto startValue = ExtractorGenerated::extractValue(state, longhands[0]);
    auto endValue = ExtractorGenerated::extractValue(state, longhands[1]);

    // All 2 properties must be specified.
    if (!startValue || !endValue)
        return nullptr;

    return CSSValuePair::create(startValue.releaseNonNull(), endValue.releaseNonNull());
}

inline void extractCoalescingPairShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, const StylePropertyShorthand& shorthand)
{
    auto longhands = shorthand.properties();

    auto offsetBeforeFirst = builder.length();
    ExtractorGenerated::extractValueSerialization(state, builder, context, longhands[0]);
    auto offsetAfterFirst = builder.length();

    if (offsetBeforeFirst == offsetAfterFirst)
        return;

    builder.append(' ');

    auto offsetBeforeSecond = builder.length();
    ExtractorGenerated::extractValueSerialization(state, builder, context, longhands[1]);
    auto offsetAfterSecond = builder.length();

    if (offsetBeforeSecond == offsetAfterSecond) {
        builder.shrink(offsetBeforeFirst);
        return;
    }

    StringView stringView = builder;
    StringView stringViewFirst = stringView.substring(offsetBeforeFirst, offsetAfterFirst - offsetBeforeFirst);
    StringView stringViewSecond = stringView.substring(offsetBeforeSecond, offsetAfterSecond - offsetBeforeSecond);

    // If the two longhands serialized to the same value, shrink the builder to right after the first longhand.
    if (stringViewFirst == stringViewSecond)
        builder.shrink(offsetAfterFirst);
}

inline RefPtr<CSSValue> extractCoalescingQuadShorthand(ExtractorState& state, const StylePropertyShorthand& shorthand)
{
    // Assume the properties are in the usual order top, right, bottom, left.
    auto longhands = shorthand.properties();
    auto topValue = ExtractorGenerated::extractValue(state, longhands[0]);
    auto rightValue = ExtractorGenerated::extractValue(state, longhands[1]);
    auto bottomValue = ExtractorGenerated::extractValue(state, longhands[2]);
    auto leftValue = ExtractorGenerated::extractValue(state, longhands[3]);

    // All 4 properties must be specified.
    if (!topValue || !rightValue || !bottomValue || !leftValue)
        return nullptr;

    bool showLeft = !compareCSSValuePtr(rightValue, leftValue);
    bool showBottom = !compareCSSValuePtr(topValue, bottomValue) || showLeft;
    bool showRight = !compareCSSValuePtr(topValue, rightValue) || showBottom;

    CSSValueListBuilder list;
    list.append(topValue.releaseNonNull());
    if (showRight)
        list.append(rightValue.releaseNonNull());
    if (showBottom)
        list.append(bottomValue.releaseNonNull());
    if (showLeft)
        list.append(leftValue.releaseNonNull());
    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

inline void extractCoalescingQuadShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, const StylePropertyShorthand& shorthand)
{
    auto longhands = shorthand.properties();

    // All 4 properties must be specified.

    auto offsetBeforeTop = builder.length();
    ExtractorGenerated::extractValueSerialization(state, builder, context, longhands[0]);
    auto offsetAfterTop = builder.length();
    if (offsetBeforeTop == offsetAfterTop)
        return;

    builder.append(' ');

    auto offsetBeforeRight = builder.length();
    ExtractorGenerated::extractValueSerialization(state, builder, context, longhands[1]);
    auto offsetAfterRight = builder.length();
    if (offsetBeforeRight == offsetAfterRight) {
        builder.shrink(offsetBeforeTop);
        return;
    }

    builder.append(' ');

    auto offsetBeforeBottom = builder.length();
    ExtractorGenerated::extractValueSerialization(state, builder, context, longhands[2]);
    auto offsetAfterBottom = builder.length();
    if (offsetBeforeBottom == offsetAfterBottom) {
        builder.shrink(offsetBeforeTop);
        return;
    }

    builder.append(' ');

    auto offsetBeforeLeft = builder.length();
    ExtractorGenerated::extractValueSerialization(state, builder, context, longhands[3]);
    auto offsetAfterLeft = builder.length();
    if (offsetBeforeLeft == offsetAfterLeft) {
        builder.shrink(offsetBeforeTop);
        return;
    }

    StringView stringView = builder;
    StringView stringViewTop = stringView.substring(offsetBeforeTop, offsetAfterTop - offsetBeforeTop);
    StringView stringViewRight = stringView.substring(offsetBeforeRight, offsetAfterRight - offsetBeforeRight);
    StringView stringViewBottom = stringView.substring(offsetBeforeBottom, offsetAfterBottom - offsetBeforeBottom);
    StringView stringViewLeft = stringView.substring(offsetBeforeLeft, offsetAfterLeft - offsetBeforeLeft);

    // Include everything.
    if (stringViewRight != stringViewLeft)
        return;

    // Shrink to include top, right and bottom.
    if (stringViewBottom != stringViewTop) {
        builder.shrink(offsetAfterBottom);
        return;
    }

    // Shrink to include top and right.
    if (stringViewRight != stringViewTop) {
        builder.shrink(offsetAfterRight);
        return;
    }

    // Shrink to just include top.
    builder.shrink(offsetAfterTop);
}

// MARK: - Corner / corner-* shorthand extractors
//
// The corner shorthands compose the border-radius and corner-shape
// serializations, omitting a component that is at its initial value.
// https://drafts.csswg.org/css-borders-4/#corner-shorthands

inline bool isRoundCornerShapeValue(const CSSValue& shape)
{
    if (RefPtr keyword = dynamicDowncast<CSSKeywordValue>(shape))
        return keyword->valueID() == CSSValueID::Round;

    // Computed corner shapes serialize as superellipse(), where round is superellipse(1).
    RefPtr function = dynamicDowncast<CSSFunctionValue>(shape);
    if (!function || function->name() != CSSValueID::Superellipse || function->size() != 1)
        return false;
    RefPtr parameter = dynamicDowncast<CSSPrimitiveValue>(function->item(0));
    return parameter && parameter->isNumber() && parameter->isOne().value_or(false);
}

// Only a zero length is the initial radius. A zero percentage is kept in the
// computed value and must still be serialized.
inline bool isZeroCornerRadiusValue(const CSSValue& radius)
{
    RefPtr pair = dynamicDowncast<CSSValuePair>(radius);
    if (!pair)
        return false;
    auto isZeroLength = [](const CSSValue& value) {
        RefPtr primitive = dynamicDowncast<CSSPrimitiveValue>(value);
        return primitive && primitive->isLength() && primitive->isZero().value_or(false);
    };
    return isZeroLength(pair->first()) && isZeroLength(pair->second());
}

// Drops trailing values that the corner copy rules would reconstruct.
inline unsigned lastCornerIndexToSerialize(std::span<const RefPtr<CSSValue>> values)
{
    unsigned lastIndex = values.size() - 1;
    while (lastIndex && compareCSSValuePtr(values[lastIndex], values[lastIndex == 3 ? 1 : 0]))
        --lastIndex;
    return lastIndex;
}

inline RefPtr<CSSValue> cornerRadiiValue(std::span<const RefPtr<CSSValue>> radii)
{
    if (radii.size() == 1)
        return radii[0];

    CSSValueListBuilder horizontal;
    CSSValueListBuilder vertical;
    Vector<RefPtr<CSSValue>> horizontalValues;
    Vector<RefPtr<CSSValue>> verticalValues;
    bool serializeVertical = false;
    for (auto& radius : radii) {
        RefPtr pair = dynamicDowncast<CSSValuePair>(radius);
        if (!pair)
            return nullptr;
        RefPtr first = &pair->first();
        RefPtr second = &pair->second();
        if (!serializeVertical && !compareCSSValuePtr(first, second))
            serializeVertical = true;
        horizontalValues.append(WTF::move(first));
        verticalValues.append(WTF::move(second));
    }

    auto appendAxis = [&](CSSValueListBuilder& list, const Vector<RefPtr<CSSValue>>& values) {
        auto lastIndex = lastCornerIndexToSerialize(values.span());
        for (unsigned i = 0; i <= lastIndex; ++i)
            list.append(Ref { *values[i] });
    };
    appendAxis(horizontal, horizontalValues);
    if (!serializeVertical)
        return CSSValueList::createSlashSeparated(CSSValueList::createSpaceSeparated(WTF::move(horizontal)));
    appendAxis(vertical, verticalValues);
    return CSSValueList::createSlashSeparated(CSSValueList::createSpaceSeparated(WTF::move(horizontal)), CSSValueList::createSpaceSeparated(WTF::move(vertical)));
}

inline RefPtr<CSSValue> cornerShapesValue(std::span<const RefPtr<CSSValue>> shapes)
{
    if (shapes.size() == 1)
        return shapes[0];

    CSSValueListBuilder list;
    auto lastIndex = lastCornerIndexToSerialize(shapes);
    for (unsigned i = 0; i <= lastIndex; ++i)
        list.append(Ref { *shapes[i] });
    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

inline RefPtr<CSSValue> extractCornerShapeAndRadiusShorthand(ExtractorState& state, const StylePropertyShorthand& shorthand)
{
    auto longhands = shorthand.properties();
    ASSERT(!(longhands.size() % 2));
    auto count = longhands.size() / 2;

    Vector<RefPtr<CSSValue>> radii;
    Vector<RefPtr<CSSValue>> shapes;
    bool radiusIsInitial = true;
    bool shapeIsInitial = true;
    for (size_t i = 0; i < count; ++i) {
        auto radius = ExtractorGenerated::extractValue(state, longhands[i]);
        auto shape = ExtractorGenerated::extractValue(state, longhands[count + i]);
        if (!radius || !shape)
            return nullptr;
        if (!isZeroCornerRadiusValue(*radius))
            radiusIsInitial = false;
        if (!isRoundCornerShapeValue(*shape))
            shapeIsInitial = false;
        radii.append(WTF::move(radius));
        shapes.append(WTF::move(shape));
    }

    auto shapeValue = cornerShapesValue(shapes.span());
    auto radiusValue = cornerRadiiValue(radii.span());
    if (!radiusValue || !shapeValue)
        return nullptr;

    if (shapeIsInitial)
        return radiusValue;
    if (radiusIsInitial)
        return shapeValue;
    return CSSValueList::createSpaceSeparated(shapeValue.releaseNonNull(), radiusValue.releaseNonNull());
}

inline void extractCornerShapeAndRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, const StylePropertyShorthand& shorthand)
{
    if (auto value = extractCornerShapeAndRadiusShorthand(state, shorthand))
        builder.append(value->cssText(context));
}

inline RefPtr<CSSValue> extractBorderShorthand(ExtractorState& state, std::span<const CSSPropertyID> sections)
{
    auto value = ExtractorGenerated::extractValue(state, sections[0]);
    for (auto& section : sections.subspan(1)) {
        if (!compareCSSValuePtr<CSSValue>(value, ExtractorGenerated::extractValue(state, section)))
            return nullptr;
    }
    return value;
}

inline void extractBorderShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, std::span<const CSSPropertyID> sections)
{
    // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
    if (auto value = extractBorderShorthand(state, sections))
        builder.append(value->cssText(context));
}

inline Ref<CSSValue> extractBorderRadiusShorthand(ExtractorState& state, CSSPropertyID propertyID)
{
    auto itemsEqual = [](const CSSValueListBuilder& a, const CSSValueListBuilder& b) -> bool {
        auto size = a.size();
        if (size != b.size())
            return false;
        for (unsigned i = 0; i < size; ++i) {
            if (!protect(a[i])->equals(b[i]))
                return false;
        }
        return true;
    };

    auto extractBorderRadiusCornerValues = [&](CSSPropertyID longhand) {
        Ref value = downcast<CSSValuePair>(ExtractorGenerated::extractValue(state, longhand).releaseNonNull());
        return std::pair<Ref<CSSValue>, Ref<CSSValue>> { value->first(), value->second() };
    };

    auto [topLeftRadiusX, topLeftRadiusY] = extractBorderRadiusCornerValues(CSSPropertyID::BorderTopLeftRadius);
    auto [topRightRadiusX, topRightRadiusY] = extractBorderRadiusCornerValues(CSSPropertyID::BorderTopRightRadius);
    auto [bottomRightRadiusX, bottomRightRadiusY] = extractBorderRadiusCornerValues(CSSPropertyID::BorderBottomRightRadius);
    auto [bottomLeftRadiusX, bottomLeftRadiusY] = extractBorderRadiusCornerValues(CSSPropertyID::BorderBottomLeftRadius);

    bool showHorizontalBottomLeft = !topRightRadiusX->equals(bottomLeftRadiusX);
    bool showHorizontalBottomRight = showHorizontalBottomLeft || !bottomRightRadiusX->equals(topLeftRadiusX);
    bool showHorizontalTopRight = showHorizontalBottomRight || !topRightRadiusX->equals(topLeftRadiusX);

    bool showVerticalBottomLeft = !topRightRadiusY->equals(bottomLeftRadiusY);
    bool showVerticalBottomRight = showVerticalBottomLeft || !bottomRightRadiusY->equals(topLeftRadiusY);
    bool showVerticalTopRight = showVerticalBottomRight || !topRightRadiusY->equals(topLeftRadiusY);

    CSSValueListBuilder horizontalRadii;
    horizontalRadii.append(WTF::move(topLeftRadiusX));
    if (showHorizontalTopRight)
        horizontalRadii.append(WTF::move(topRightRadiusX));
    if (showHorizontalBottomRight)
        horizontalRadii.append(WTF::move(bottomRightRadiusX));
    if (showHorizontalBottomLeft)
        horizontalRadii.append(WTF::move(bottomLeftRadiusX));

    CSSValueListBuilder verticalRadii;
    verticalRadii.append(WTF::move(topLeftRadiusY));
    if (showVerticalTopRight)
        verticalRadii.append(WTF::move(topRightRadiusY));
    if (showVerticalBottomRight)
        verticalRadii.append(WTF::move(bottomRightRadiusY));
    if (showVerticalBottomLeft)
        verticalRadii.append(WTF::move(bottomLeftRadiusY));

    bool includeVertical = false;
    if (!itemsEqual(horizontalRadii, verticalRadii))
        includeVertical = true;
    else if (propertyID == CSSPropertyID::WebkitBorderRadius && showHorizontalTopRight && !showHorizontalBottomRight)
        horizontalRadii.append(WTF::move(bottomRightRadiusX));

    if (!includeVertical)
        return CSSValueList::createSlashSeparated(CSSValueList::createSpaceSeparated(WTF::move(horizontalRadii)));
    return CSSValueList::createSlashSeparated(CSSValueList::createSpaceSeparated(WTF::move(horizontalRadii)), CSSValueList::createSpaceSeparated(WTF::move(verticalRadii)));
}

inline void extractBorderRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, CSSPropertyID propertyID)
{
    // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
    builder.append(extractBorderRadiusShorthand(state, propertyID)->cssText(context));
}

inline RefPtr<CSSValue> extractBorderRadiusSideShorthand(ExtractorState& state, const StylePropertyShorthand& shorthand)
{
    auto longhands = shorthand.properties();
    RefPtr firstValue = dynamicDowncast<CSSValuePair>(ExtractorGenerated::extractValue(state, longhands[0]));
    RefPtr secondValue = dynamicDowncast<CSSValuePair>(ExtractorGenerated::extractValue(state, longhands[1]));
    if (!firstValue || !secondValue)
        return nullptr;

    Ref firstX = firstValue->first();
    Ref firstY = firstValue->second();
    Ref secondX = secondValue->first();
    Ref secondY = secondValue->second();

    bool showHorizontalSecond = !firstX->equals(secondX);
    bool showVerticalSecond = !firstY->equals(secondY);

    CSSValueListBuilder horizontalRadii;
    horizontalRadii.append(firstX.copyRef());
    if (showHorizontalSecond)
        horizontalRadii.append(secondX.copyRef());

    CSSValueListBuilder verticalRadii;
    verticalRadii.append(firstY.copyRef());
    if (showVerticalSecond)
        verticalRadii.append(secondY.copyRef());

    bool includeVertical = horizontalRadii.size() != verticalRadii.size();
    if (!includeVertical) {
        for (unsigned i = 0; i < horizontalRadii.size(); ++i) {
            if (!protect(horizontalRadii[i])->equals(verticalRadii[i])) {
                includeVertical = true;
                break;
            }
        }
    }

    if (!includeVertical)
        return CSSValueList::createSlashSeparated(CSSValueList::createSpaceSeparated(WTF::move(horizontalRadii)));
    return CSSValueList::createSlashSeparated(CSSValueList::createSpaceSeparated(WTF::move(horizontalRadii)), CSSValueList::createSpaceSeparated(WTF::move(verticalRadii)));
}

inline void extractBorderRadiusSideShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, const StylePropertyShorthand& shorthand)
{
    if (auto value = extractBorderRadiusSideShorthand(state, shorthand))
        builder.append(value->cssText(context));
}

template<CSSPropertyID property> inline Ref<CSSValue> extractFillLayerPropertyShorthand(ExtractorState& state, const StylePropertyShorthand& propertiesBeforeSlashSeparator, const StylePropertyShorthand& propertiesAfterSlashSeparator, CSSPropertyID lastLayerProperty)
{
    static_assert(property == CSSPropertyID::Background || property == CSSPropertyID::Mask);

    auto computeRenderStyle = [&](std::unique_ptr<ComputedStyle>& ownedStyle) -> const ComputedStyle* {
        if (CheckedPtr renderer = state.element->renderer(); renderer && renderer->isComposited() && Interpolation::isAccelerated(property, protect(state.element->document().settings()))) {
            ownedStyle = renderer->animatedStyle();
            if (state.pseudoElementIdentifier) {
                // FIXME: This cached pseudo style will only exist if the animation has been run at least once.
                return ownedStyle->pseudoElementStyle(*state.pseudoElementIdentifier);
            }
            return ownedStyle.get();
        }

        return state.element->computedStyle(state.pseudoElementIdentifier);
    };

    auto layerCount = [&] -> size_t {
        // FIXME: Why does this not use state.style?

        std::unique_ptr<ComputedStyle> ownedStyle;
        CheckedPtr style = computeRenderStyle(ownedStyle);
        if (!style)
            return 0;

        const auto& layers = [&] {
            if constexpr (property == CSSPropertyID::Mask)
                return style->maskLayers();
            else
                return style->backgroundLayers();
        }();

        if constexpr (property == CSSPropertyID::Mask) {
            if (layers.usedLength() == 1 && !layers.usedFirst().hasImage())
                return 0;
        }

        return layers.usedLength();
    }();
    if (!layerCount) {
        ASSERT(property == CSSPropertyID::Mask);
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });
    }

    auto lastValue = lastLayerProperty != CSSPropertyID::Invalid ? ExtractorGenerated::extractValue(state, lastLayerProperty) : nullptr;
    auto before = extractStandardSpaceSeparatedShorthand(state, propertiesBeforeSlashSeparator);
    auto after = extractStandardSpaceSeparatedShorthand(state, propertiesAfterSlashSeparator);

    // The computed properties are returned as lists of properties, with a list of layers in each.
    // We want to swap that around to have a list of layers, with a list of properties in each.

    // A coordinated list longhand only serializes its specified values, which may be fewer
    // than layerCount. The used value for a given layer repeats those values (modulo their
    // count), so index into the longhand list by the layer index modulo its size.
    auto valueForLayer = [&](const CSSValue& shorthandValue, size_t layerIndex) -> CSSValue& {
        if (layerCount == 1)
            return const_cast<CSSValue&>(shorthandValue);
        auto& list = downcast<CSSValueList>(shorthandValue);
        return const_cast<CSSValue&>(*list.item(layerIndex % list.size()));
    };

    CSSValueListBuilder layers;
    for (size_t i = 0; i < layerCount; i++) {
        CSSValueListBuilder beforeList;
        if (i == layerCount - 1 && lastValue)
            beforeList.append(*lastValue);
        for (size_t j = 0; j < propertiesBeforeSlashSeparator.length(); j++)
            beforeList.append(Ref { valueForLayer(*before->item(j), i) });
        CSSValueListBuilder afterList;
        for (size_t j = 0; j < propertiesAfterSlashSeparator.length(); j++)
            afterList.append(Ref { valueForLayer(*after->item(j), i) });
        auto list = CSSValueList::createSlashSeparated(CSSValueList::createSpaceSeparated(WTF::move(beforeList)), CSSValueList::createSpaceSeparated(WTF::move(afterList)));
        if (layerCount == 1)
            return list;
        layers.append(WTF::move(list));
    }
    return CSSValueList::createCommaSeparated(WTF::move(layers));
}

template<CSSPropertyID property> inline void extractFillLayerPropertyShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context, const StylePropertyShorthand& propertiesBeforeSlashSeparator, const StylePropertyShorthand& propertiesAfterSlashSeparator, CSSPropertyID lastLayerProperty)
{
    // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
    builder.append(extractFillLayerPropertyShorthand<property>(state, propertiesBeforeSlashSeparator, propertiesAfterSlashSeparator, lastLayerProperty)->cssText(context));
}

// MARK: - Custom Extractors

inline Ref<CSSValue> ExtractorCustom::extractDirection(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Direction>(state);
}

inline void ExtractorCustom::extractDirectionSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Direction>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractWritingMode(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::WritingMode>(state);
}

inline void ExtractorCustom::extractWritingModeSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::WritingMode>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractFloat(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Float>(state);
}

inline void ExtractorCustom::extractFloatSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Float>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractContent(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Content>(state);
}

inline void ExtractorCustom::extractContentSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Content>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractLetterSpacing(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::LetterSpacing>(state);
}

inline void ExtractorCustom::extractLetterSpacingSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::LetterSpacing>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractWordSpacing(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::WordSpacing>(state);
}

inline void ExtractorCustom::extractWordSpacingSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::WordSpacing>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractBaselineShift(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::BaselineShift>(state);
}

inline void ExtractorCustom::extractBaselineShiftSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::BaselineShift>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractLineHeight(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::LineHeight>(state);
}

inline void ExtractorCustom::extractLineHeightSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::LineHeight>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractFontFamily(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::FontFamily>(state);
}

inline void ExtractorCustom::extractFontFamilySerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::FontFamily>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractFontSize(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::FontSize>(state);
}

inline void ExtractorCustom::extractFontSizeSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::FontSize>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractTop(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Top>(state);
}

inline void ExtractorCustom::extractTopSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Top>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractRight(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Right>(state);
}

inline void ExtractorCustom::extractRightSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Right>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractBottom(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Bottom>(state);
}

inline void ExtractorCustom::extractBottomSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Bottom>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractLeft(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Left>(state);
}

inline void ExtractorCustom::extractLeftSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Left>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractMarginTop(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::MarginTop>(state);
}

inline void ExtractorCustom::extractMarginTopSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::MarginTop>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractMarginRight(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::MarginRight>(state);
}

inline void ExtractorCustom::extractMarginRightSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::MarginRight>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractMarginBottom(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::MarginBottom>(state);
}

inline void ExtractorCustom::extractMarginBottomSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::MarginBottom>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractMarginLeft(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::MarginLeft>(state);
}

inline void ExtractorCustom::extractMarginLeftSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::MarginLeft>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractPaddingTop(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::PaddingTop>(state);
}

inline void ExtractorCustom::extractPaddingTopSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::PaddingTop>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractPaddingRight(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::PaddingRight>(state);
}

inline void ExtractorCustom::extractPaddingRightSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::PaddingRight>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractPaddingBottom(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::PaddingBottom>(state);
}

inline void ExtractorCustom::extractPaddingBottomSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::PaddingBottom>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractPaddingLeft(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::PaddingLeft>(state);
}

inline void ExtractorCustom::extractPaddingLeftSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::PaddingLeft>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractBorderTopWidth(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::BorderTopWidth>(state);
}

inline void ExtractorCustom::extractBorderTopWidthSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::BorderTopWidth>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractBorderRightWidth(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::BorderRightWidth>(state);
}

inline void ExtractorCustom::extractBorderRightWidthSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::BorderRightWidth>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractBorderBottomWidth(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::BorderBottomWidth>(state);
}

inline void ExtractorCustom::extractBorderBottomWidthSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::BorderBottomWidth>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractBorderLeftWidth(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::BorderLeftWidth>(state);
}

inline void ExtractorCustom::extractBorderLeftWidthSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::BorderLeftWidth>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractHeight(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Height>(state);
}

inline void ExtractorCustom::extractHeightSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Height>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractWidth(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Width>(state);
}

inline void ExtractorCustom::extractWidthSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Width>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractMaxHeight(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::MaxHeight>(state);
}

inline void ExtractorCustom::extractMaxHeightSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::MaxHeight>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractMaxWidth(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::MaxWidth>(state);
}

inline void ExtractorCustom::extractMaxWidthSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::MaxWidth>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractMinHeight(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::MinHeight>(state);
}

inline void ExtractorCustom::extractMinHeightSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::MinHeight>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractMinWidth(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::MinWidth>(state);
}

inline void ExtractorCustom::extractMinWidthSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::MinWidth>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractGridAutoFlow(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::GridAutoFlow>(state);
}

inline void ExtractorCustom::extractGridAutoFlowSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::GridAutoFlow>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderImageWidth(ExtractorState& state)
{
    auto& borderImageWidth = state.style->borderImageWidth();
    if (borderImageWidth.overridesBorderWidths())
        return nullptr;
    return createCSSValue(state.pool, state.style, borderImageWidth);
}

inline void ExtractorCustom::extractBorderImageWidthSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto& borderImageWidth = state.style->borderImageWidth();
    if (borderImageWidth.overridesBorderWidths())
        return;
    serializationForCSS(builder, context, state.style, borderImageWidth);
}

inline Ref<CSSValue> ExtractorCustom::extractTransform(ExtractorState& state)
{
    if (state.style->transform().isNone() && state.style->offsetPath().isNone())
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });

    if (state.renderer) {
        auto transform = TransformResolver::computeTransform(state.style, TransformOperationData(state.renderer->transformReferenceBoxRect(state.style), state.renderer), { });
        transform.unzoom(state.style->usedZoomForLength().value);

        return CSSTransformListValue::create(createCSSValue(state.pool, state.style, transform));
    }

    // https://w3c.github.io/csswg-drafts/css-transforms-1/#serialization-of-the-computed-value
    // If we don't have a renderer, then the value should be "none" if we're asking for the
    // resolved value (such as when calling getComputedStyle()).
    if (state.valueType == ExtractorState::PropertyValueType::Resolved)
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });

    return createCSSValue(state.pool, state.style, state.style->transform());
}

inline void ExtractorCustom::extractTransformSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (state.style->transform().isNone() && state.style->offsetPath().isNone()) {
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
        return;
    }

    if (state.renderer) {
        auto transform = TransformResolver::computeTransform(state.style, TransformOperationData(state.renderer->transformReferenceBoxRect(state.style), state.renderer), { });
        transform.unzoom(state.style->usedZoomForLength().value);

        serializationForCSS(builder, context, state.style, transform);
        return;
    }

    // https://w3c.github.io/csswg-drafts/css-transforms-1/#serialization-of-the-computed-value
    // If we don't have a renderer, then the value should be "none" if we're asking for the
    // resolved value (such as when calling getComputedStyle()).
    if (state.valueType == ExtractorState::PropertyValueType::Resolved) {
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
        return;
    }

    serializationForCSS(builder, context, state.style, state.style->transform());
}

inline Ref<CSSValue> ExtractorCustom::extractTranslate(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Translate>(state);
}

inline void ExtractorCustom::extractTranslateSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Translate>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractScale(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Scale>(state);
}

inline void ExtractorCustom::extractScaleSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Scale>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractRotate(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Rotate>(state);
}

inline void ExtractorCustom::extractRotateSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Rotate>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractGridTemplateColumns(ExtractorState& state)
{
    return extractGridTemplateValue<GridTrackSizingDirection::Columns>(state);
}

inline void ExtractorCustom::extractGridTemplateColumnsSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractGridTemplateSerialization<GridTrackSizingDirection::Columns>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractGridTemplateRows(ExtractorState& state)
{
    return extractGridTemplateValue<GridTrackSizingDirection::Rows>(state);
}

inline void ExtractorCustom::extractGridTemplateRowsSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractGridTemplateSerialization<GridTrackSizingDirection::Rows>(state, builder, context);
}

inline Ref<CSSValue> convertSingleAnimationDuration(ExtractorState& state, const SingleAnimationDuration& duration, const std::optional<Animation>& animation, const Animations& animationList)
{
    auto animationListHasMultipleExplicitTimelines = [&] {
        if (animationList.computedLength() <= 1)
            return false;
        auto explicitTimelines = 0;
        for (auto& animation : animationList.computedValues()) {
            if (animation.isTimelineSet())
                ++explicitTimelines;
            if (explicitTimelines > 1)
                return true;
        }
        return false;
    };

    auto animationHasExplicitNonAutoTimeline = [&] {
        if (!animation || !animation->isTimelineSet())
            return false;
        return !animation->timeline().isAuto();
    };

    // https://drafts.csswg.org/css-animations-2/#animation-duration
    // For backwards-compatibility with Level 1, when the computed value of animation-timeline is auto
    // (i.e. only one list value, and that value being auto), the resolved value of auto for
    // animation-duration is 0s whenever its used value would also be 0s.
    if (duration.isAuto() && (animationListHasMultipleExplicitTimelines() || animationHasExplicitNonAutoTimeline()))
        return createCSSValue(state.pool, state.style, CSS::Keyword::Auto { });
    return createCSSValue(state.pool, state.style, duration.tryTime().value_or(0_css_s));
}

inline Ref<CSSValue> ExtractorCustom::extractAnimationDuration(ExtractorState& state)
{
    auto mapper = [](auto& state, const auto& value, const std::optional<Animation>& animation, const auto& animations) -> Ref<CSSValue> {
        return convertSingleAnimationDuration(state, value, animation, animations);
    };
    return extractCoordinatedValueListValue<CSSPropertyID::AnimationDuration>(state, state.style->animations(), mapper);
}

inline void ExtractorCustom::extractAnimationDurationSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto mapper = [&](auto& state, auto& builder, const auto& context, const auto& value, const std::optional<Animation>& animation, const auto& animations) {
        // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
        builder.append(convertSingleAnimationDuration(state, value, animation, animations)->cssText(context));
    };
    return extractCoordinatedValueListSerialization<CSSPropertyID::AnimationDuration>(state, builder, context, state.style->animations(), mapper);
}

inline Ref<CSSValue> ExtractorCustom::extractWidows(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Widows>(state);
}

inline void ExtractorCustom::extractWidowsSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Widows>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractOrphans(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::Orphans>(state);
}

inline void ExtractorCustom::extractOrphansSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::Orphans>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractWebkitTextCombine(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::WebkitTextCombine>(state);
}

inline void ExtractorCustom::extractWebkitTextCombineSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::WebkitTextCombine>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractWebkitRubyPosition(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::WebkitRubyPosition>(state);
}

inline void ExtractorCustom::extractWebkitRubyPositionSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::WebkitRubyPosition>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractWebkitMaskComposite(ExtractorState& state)
{
    auto mapper = [](auto&, const auto& value, const std::optional<MaskLayers::value_type>&, const auto&) -> Ref<CSSValue> {
        return CSSKeywordValue::create(toCSSValueIDForWebkitMaskComposite(value));
    };
    return extractCoordinatedValueListValue<CSSPropertyID::MaskComposite>(state, state.style->maskLayers(), mapper);
}

inline void ExtractorCustom::extractWebkitMaskCompositeSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto mapper = [](auto&, auto& builder, const auto&, const auto& value, const std::optional<MaskLayers::value_type>&, const auto&) {
        builder.append(nameLiteralForSerialization(toCSSValueIDForWebkitMaskComposite(value)));
    };
    extractCoordinatedValueListSerialization<CSSPropertyID::MaskComposite>(state, builder, context, state.style->maskLayers(), mapper);
}

inline Ref<CSSValue> ExtractorCustom::extractWebkitMaskSourceType(ExtractorState& state)
{
    auto mapper = [](auto&, const auto& value, const std::optional<MaskLayers::value_type>&, const auto&) -> Ref<CSSValue> {
        return CSSKeywordValue::create(toCSSValueIDForWebkitMaskSourceType(value));
    };
    return extractCoordinatedValueListValue<CSSPropertyID::MaskMode>(state, state.style->maskLayers(), mapper);
}

inline void ExtractorCustom::extractWebkitMaskSourceTypeSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto mapper = [](auto&, auto& builder, const auto&, const auto& value, const std::optional<MaskLayers::value_type>&, const auto&) {
        builder.append(nameLiteralForSerialization(toCSSValueIDForWebkitMaskSourceType(value)));
    };
    extractCoordinatedValueListSerialization<CSSPropertyID::MaskMode>(state, builder, context, state.style->maskLayers(), mapper);
}

inline Ref<CSSValue> ExtractorCustom::extractColor(ExtractorState& state)
{
    if (state.allowVisitedStyle)
        return state.pool.createColorValue(state.style->visitedDependentColor());
    return extractCSSValue<CSSPropertyID::Color>(state);
}

inline void ExtractorCustom::extractColorSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (state.allowVisitedStyle) {
        builder.append(WebCore::serializationForCSS(state.style->visitedDependentColor()));
        return;
    }
    extractSerialization<CSSPropertyID::Color>(state, builder, context);
}

inline Ref<CSSValue> ExtractorCustom::extractCaretColor(ExtractorState& state)
{
    if (state.allowVisitedStyle)
        return state.pool.createColorValue(state.style->visitedDependentCaretColor());
    return extractCSSValue<CSSPropertyID::CaretColor>(state);
}

inline void ExtractorCustom::extractCaretColorSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (state.allowVisitedStyle) {
        builder.append(WebCore::serializationForCSS(state.style->visitedDependentCaretColor()));
        return;
    }
    extractSerialization<CSSPropertyID::CaretColor>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractOutlineOffset(ExtractorState& state)
{
    return createCSSValue(state.pool, state.style, state.style->outline().outlineOffset);
}

inline void ExtractorCustom::extractOutlineOffsetSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    serializationForCSS(builder, context, state.style, state.style->outline().outlineOffset);
}

// MARK: - Shorthands

inline Ref<CSSValue> convertSingleAnimation(ExtractorState& state, const Animation& animation, const Animations& animations)
{
    static NeverDestroyed<EasingFunction> initialTimingFunction(Animation::initialTimingFunction());
    static NeverDestroyed<WTF::String> alternate { "alternate"_s };
    static NeverDestroyed<WTF::String> alternateReverse { "alternate-reverse"_s };
    static NeverDestroyed<WTF::String> backwards { "backwards"_s };
    static NeverDestroyed<WTF::String> both { "both"_s };
    static NeverDestroyed<WTF::String> ease { "ease"_s };
    static NeverDestroyed<WTF::String> easeIn { "ease-in"_s };
    static NeverDestroyed<WTF::String> easeInOut { "ease-in-out"_s };
    static NeverDestroyed<WTF::String> easeOut { "ease-out"_s };
    static NeverDestroyed<WTF::String> forwards { "forwards"_s };
    static NeverDestroyed<WTF::String> infinite { "infinite"_s };
    static NeverDestroyed<WTF::String> linear { "linear"_s };
    static NeverDestroyed<WTF::String> normal { "normal"_s };
    static NeverDestroyed<WTF::String> paused { "paused"_s };
    static NeverDestroyed<WTF::String> reverse { "reverse"_s };
    static NeverDestroyed<WTF::String> running { "running"_s };
    static NeverDestroyed<WTF::String> stepEnd { "step-end"_s };
    static NeverDestroyed<WTF::String> stepStart { "step-start"_s };

    // If we have an animation-delay but no animation-duration set, we must serialize
    // the animation-duration because they're both <time> values and animation-delay
    // comes first.
    auto showsDelay = animation.delay() != Animation::initialDelay();
    auto showsDuration = showsDelay || animation.duration() != Animation::initialDuration();

    auto name = [&] -> WTF::String {
        if (auto keyframesName = animation.name().tryKeyframesName())
            return keyframesName->name;
        return nullString();
    }();

    auto showsTimingFunction = [&] {
        if (animation.timingFunction() != initialTimingFunction.get())
            return true;
        return name == ease || name == easeIn || name == easeInOut || name == easeOut || name == linear || name == stepEnd || name == stepStart;
    };

    auto showsIterationCount = [&] {
        if (animation.iterationCount() != Animation::initialIterationCount())
            return true;
        return name == infinite;
    };

    auto showsDirection = [&] {
        if (animation.direction() != Animation::initialDirection())
            return true;
        return name == normal || name == reverse || name == alternate || name == alternateReverse;
    };

    auto showsFillMode = [&] {
        if (animation.fillMode() != Animation::initialFillMode())
            return true;
        return name == forwards || name == backwards || name == both;
    };

    auto showsPlaysState = [&] {
        if (animation.playState() != Animation::initialPlayState())
            return true;
        return name == running || name == paused;
    };

    CSSValueListBuilder list;
    if (showsDuration)
        list.append(convertSingleAnimationDuration(state, animation.duration(), animation, animations));
    if (showsTimingFunction())
        list.append(createCSSValue(state.pool, state.style, animation.timingFunction()));
    if (showsDelay)
        list.append(createCSSValue(state.pool, state.style, animation.delay()));
    if (showsIterationCount())
        list.append(createCSSValue(state.pool, state.style, animation.iterationCount()));
    if (showsDirection())
        list.append(createCSSValue(state.pool, state.style, animation.direction()));
    if (showsFillMode())
        list.append(createCSSValue(state.pool, state.style, animation.fillMode()));
    if (showsPlaysState())
        list.append(createCSSValue(state.pool, state.style, animation.playState()));
    if (animation.name() != Animation::initialName())
        list.append(createCSSValue(state.pool, state.style, animation.name()));
    if (animation.timeline() != Animation::initialTimeline())
        list.append(createCSSValue(state.pool, state.style, animation.timeline()));
    if (animation.compositeOperation() != Animation::initialCompositeOperation())
        list.append(createCSSValue(state.pool, state.style, animation.compositeOperation()));
    if (list.isEmpty())
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });
    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

inline RefPtr<CSSValue> ExtractorCustom::extractAnimationShorthand(ExtractorState& state)
{
    auto& animations = state.style->animations();
    if (animations.isInitial())
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });

    CSSValueListBuilder list;
    for (auto& animation : animations.computedValues()) {
        // If any of the reset-only longhands are set, we cannot serialize this value.
        if (animation.isTimelineSet() || animation.isRangeStartSet() || animation.isRangeEndSet()) {
            list.clear();
            break;
        }
        list.append(convertSingleAnimation(state, animation, animations));
    }
    return CSSValueList::createCommaSeparated(WTF::move(list));
}

inline void ExtractorCustom::extractAnimationShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto& animations = state.style->animations();
    if (animations.isInitial()) {
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
        return;
    }

    for (auto& animation : animations.computedValues()) {
        // If any of the reset-only longhands are set, we cannot serialize this value.
        if (animation.isTimelineSet() || animation.isRangeStartSet() || animation.isRangeEndSet())
            return;
    }

    builder.append(interleave(animations.computedValues(), [&](auto& builder, const auto& animation) {
        // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
        builder.append(convertSingleAnimation(state, animation, animations)->cssText(context));
    }, ", "_s));
}

static Ref<CSSValueList> convertAnimationRange(ExtractorState& state, const SingleAnimationRange& range)
{
    CSSValueListBuilder list;

    auto createRangeValue = [&](auto& edge) -> Ref<CSSValueList> {
        Ref value = createCSSValue(state.pool, state.style, edge);
        if (auto* list = dynamicDowncast<CSSValueList>(value))
            return *list;
        return CSSValueList::createSpaceSeparated(WTF::move(value));
    };

    Ref startValue = createRangeValue(range.start);
    Ref endValue = createRangeValue(range.end);

    if (startValue->length())
        list.append(WTF::move(startValue));

    // The end is only omitted if it is equivalent to what an omitted end parses to, which is the <timeline-range-name> of
    // the start with its default offset if the start has one, and `normal` otherwise. An end without a <timeline-range-name>
    // at its default offset is equivalent to `normal`.
    bool startHasRangeName = range.start.name() != SingleAnimationRangeName::Normal && range.start.name() != SingleAnimationRangeName::Omitted;
    bool hasSameNameAsStartAndDefaultOffset = range.end.name() == range.start.name() && range.end.hasDefaultOffset();
    bool endIsImplied = hasSameNameAsStartAndDefaultOffset || (!startHasRangeName && range.end.isNormal());
    if (endValue->length() && !endIsImplied)
        list.append(WTF::move(endValue));

    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

inline RefPtr<CSSValue> ExtractorCustom::extractAnimationRangeShorthand(ExtractorState& state)
{
    auto mapper = [](auto& state, const auto& value, const std::optional<Animation>&, const auto&) -> Ref<CSSValue> {
        return convertAnimationRange(state, value);
    };
    return extractCoordinatedValueListValue<CSSPropertyID::AnimationRange>(state, state.style->animations(), mapper);
}

inline void ExtractorCustom::extractAnimationRangeShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto mapper = [&](auto& state, auto& builder, const auto& context, const auto& value, const std::optional<Animation>&, const auto&) {
        // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
        builder.append(convertAnimationRange(state, value)->cssText(context));
    };
    return extractCoordinatedValueListSerialization<CSSPropertyID::AnimationRange>(state, builder, context, state.style->animations(), mapper);
}

inline RefPtr<CSSValue> ExtractorCustom::extractTimelineTriggerActivationRangeShorthand(ExtractorState& state)
{
    auto mapper = [](auto& state, const auto& value, const std::optional<TimelineTrigger>&, const auto&) -> Ref<CSSValue> {
        return convertAnimationRange(state, value);
    };
    return extractCoordinatedValueListValue<CSSPropertyID::TimelineTriggerActivationRange>(state, state.style->timelineTriggers(), mapper);
}

inline void ExtractorCustom::extractTimelineTriggerActivationRangeShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto mapper = [&](auto& state, auto& builder, const auto& context, const auto& value, const std::optional<TimelineTrigger>&, const auto&) {
        // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
        builder.append(convertAnimationRange(state, value)->cssText(context));
    };
    return extractCoordinatedValueListSerialization<CSSPropertyID::TimelineTriggerActivationRange>(state, builder, context, state.style->timelineTriggers(), mapper);
}

static Ref<CSSValueList> convertTimelineTriggerActiveRange(ExtractorState& state, const TimelineTriggerActiveRange& range)
{
    // The end is only omitted if it is what an omitted end parses to: the <timeline-range-name> of the start
    // with its default offset if the start has one, `auto` otherwise.
    auto start = range.start.tryValue();
    bool startHasRangeName = start && start->name() != SingleAnimationRangeName::Normal && start->name() != SingleAnimationRangeName::Omitted;
    bool omitEnd = [&] {
        if (!startHasRangeName)
            return range.end.isAuto();
        auto end = range.end.tryValue();
        return end && end->name() == start->name() && end->hasDefaultOffset();
    }();

    CSSValueListBuilder list;
    list.append(createCSSValue(state.pool, state.style, range.start));
    if (!omitEnd)
        list.append(createCSSValue(state.pool, state.style, range.end));
    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

inline RefPtr<CSSValue> ExtractorCustom::extractTimelineTriggerActiveRangeShorthand(ExtractorState& state)
{
    auto mapper = [](auto& state, const auto& value, const std::optional<TimelineTrigger>&, const auto&) -> Ref<CSSValue> {
        return convertTimelineTriggerActiveRange(state, value);
    };
    return extractCoordinatedValueListValue<CSSPropertyID::TimelineTriggerActiveRange>(state, state.style->timelineTriggers(), mapper);
}

inline void ExtractorCustom::extractTimelineTriggerActiveRangeShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto mapper = [&](auto& state, auto& builder, const auto& context, const auto& value, const std::optional<TimelineTrigger>&, const auto&) {
        // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
        builder.append(convertTimelineTriggerActiveRange(state, value)->cssText(context));
    };
    return extractCoordinatedValueListSerialization<CSSPropertyID::TimelineTriggerActiveRange>(state, builder, context, state.style->timelineTriggers(), mapper);
}

static bool timelineTriggerLonghandsHaveMatchingLengths(const TimelineTriggers& timelineTriggers)
{
    auto numberOfTriggers = timelineTriggers.computedLengthForProperty<CSSPropertyID::TimelineTriggerName>();
    return allOfCoordinatedValueListProperties<TimelineTrigger>([&]<CSSPropertyID propertyID> {
        return timelineTriggers.computedLengthForProperty<propertyID>() == numberOfTriggers;
    });
}

static Ref<CSSValue> convertSingleTimelineTrigger(ExtractorState& state, const TimelineTrigger& timelineTrigger)
{
    bool serializeSource = timelineTrigger.source() != TimelineTrigger::initialSource();
    bool serializeActivationRange = timelineTrigger.activationRange() != TimelineTrigger::initialActivationRange();
    bool serializeActiveRange = timelineTrigger.activeRange() != TimelineTrigger::initialActiveRange();
    bool sourceCouldBeName = timelineTrigger.source().isNone() || timelineTrigger.source().isScopedName();
    bool serializeName = timelineTrigger.name() != TimelineTrigger::initialName() || (serializeSource && sourceCouldBeName) || (!serializeSource && !serializeActivationRange);

    CSSValueListBuilder list;
    if (serializeName)
        list.append(createCSSValue(state.pool, state.style, timelineTrigger.name()));
    if (serializeSource)
        list.append(createCSSValue(state.pool, state.style, timelineTrigger.source()));
    if (serializeActivationRange)
        list.append(convertAnimationRange(state, timelineTrigger.activationRange()));

    Ref valueBeforeActiveRange = CSSValueList::createSpaceSeparated(WTF::move(list));
    if (!serializeActiveRange)
        return valueBeforeActiveRange;
    return CSSValueList::createSlashSeparated(WTF::move(valueBeforeActiveRange), convertTimelineTriggerActiveRange(state, timelineTrigger.activeRange()));
}

inline RefPtr<CSSValue> ExtractorCustom::extractTimelineTriggerShorthand(ExtractorState& state)
{
    auto& timelineTriggers = state.style->timelineTriggers();
    if (timelineTriggers.isInitial())
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });

    if (!timelineTriggerLonghandsHaveMatchingLengths(timelineTriggers))
        return nullptr;

    CSSValueListBuilder list;
    for (auto& timelineTrigger : timelineTriggers.computedValuesForProperty<CSSPropertyID::TimelineTriggerName>())
        list.append(convertSingleTimelineTrigger(state, timelineTrigger));
    return CSSValueList::createCommaSeparated(WTF::move(list));
}

inline void ExtractorCustom::extractTimelineTriggerShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto& timelineTriggers = state.style->timelineTriggers();
    if (timelineTriggers.isInitial()) {
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
        return;
    }

    if (!timelineTriggerLonghandsHaveMatchingLengths(timelineTriggers))
        return;

    builder.append(interleave(timelineTriggers.computedValuesForProperty<CSSPropertyID::TimelineTriggerName>(), [&](auto& builder, const auto& timelineTrigger) {
        // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
        builder.append(convertSingleTimelineTrigger(state, timelineTrigger)->cssText(context));
    }, ", "_s));
}

inline RefPtr<CSSValue> ExtractorCustom::extractBackgroundShorthand(ExtractorState& state)
{
    static constexpr std::array propertiesBeforeSlashSeparator { CSSPropertyID::BackgroundImage, CSSPropertyID::BackgroundRepeat, CSSPropertyID::BackgroundAttachment, CSSPropertyID::BackgroundPosition };
    static constexpr std::array propertiesAfterSlashSeparator { CSSPropertyID::BackgroundSize, CSSPropertyID::BackgroundOrigin, CSSPropertyID::BackgroundClip };

    return extractFillLayerPropertyShorthand<CSSPropertyID::Background>(
        state,
        StylePropertyShorthand(CSSPropertyID::Background, std::span { propertiesBeforeSlashSeparator }),
        StylePropertyShorthand(CSSPropertyID::Background, std::span { propertiesAfterSlashSeparator }),
        CSSPropertyID::BackgroundColor
    );
}

inline void ExtractorCustom::extractBackgroundShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    static constexpr std::array propertiesBeforeSlashSeparator { CSSPropertyID::BackgroundImage, CSSPropertyID::BackgroundRepeat, CSSPropertyID::BackgroundAttachment, CSSPropertyID::BackgroundPosition };
    static constexpr std::array propertiesAfterSlashSeparator { CSSPropertyID::BackgroundSize, CSSPropertyID::BackgroundOrigin, CSSPropertyID::BackgroundClip };

    extractFillLayerPropertyShorthandSerialization<CSSPropertyID::Background>(
        state,
        builder,
        context,
        StylePropertyShorthand(CSSPropertyID::Background, std::span { propertiesBeforeSlashSeparator }),
        StylePropertyShorthand(CSSPropertyID::Background, std::span { propertiesAfterSlashSeparator }),
        CSSPropertyID::BackgroundColor
    );
}

inline RefPtr<CSSValue> ExtractorCustom::extractBackgroundPositionShorthand(ExtractorState& state)
{
    auto mapper = [](auto& state, const auto& value, const std::optional<BackgroundLayer>&, const auto&) -> Ref<CSSValue> {
        return createCSSValue(state.pool, state.style, value);
    };
    return extractCoordinatedValueListValue<CSSPropertyID::BackgroundPosition>(state, state.style->backgroundLayers(), mapper);
}

inline void ExtractorCustom::extractBackgroundPositionShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto mapper = [](auto& state, auto& builder, const auto& context, const auto& value, const std::optional<BackgroundLayer>&, const auto&) {
        serializationForCSS(builder, context, state.style, value);
    };
    extractCoordinatedValueListSerialization<CSSPropertyID::BackgroundPosition>(state, builder, context, state.style->backgroundLayers(), mapper);
}

inline RefPtr<CSSValue> ExtractorCustom::extractBlockStepShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::BlockStep>(state);
}

inline void ExtractorCustom::extractBlockStepShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::BlockStep>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderShorthand(ExtractorState& state)
{
    static constexpr std::array properties { CSSPropertyID::BorderTop, CSSPropertyID::BorderRight, CSSPropertyID::BorderBottom, CSSPropertyID::BorderLeft };
    return WebCore::Style::extractBorderShorthand(state, std::span { properties });
}

inline void ExtractorCustom::extractBorderShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    static constexpr std::array properties { CSSPropertyID::BorderTop, CSSPropertyID::BorderRight, CSSPropertyID::BorderBottom, CSSPropertyID::BorderLeft };
    WebCore::Style::extractBorderShorthandSerialization(state, builder, context, std::span { properties });
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderBlockShorthand(ExtractorState& state)
{
    static constexpr std::array properties { CSSPropertyID::BorderBlockStart, CSSPropertyID::BorderBlockEnd };
    return WebCore::Style::extractBorderShorthand(state, std::span { properties });
}

inline void ExtractorCustom::extractBorderBlockShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    static constexpr std::array properties { CSSPropertyID::BorderBlockStart, CSSPropertyID::BorderBlockEnd };
    WebCore::Style::extractBorderShorthandSerialization(state, builder, context, std::span { properties });
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderImageShorthand(ExtractorState& state)
{
    auto& borderImage = state.style->borderImage();
    if (borderImage.borderImageSource.isNone())
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });
    if (borderImage.borderImageWidth.overridesBorderWidths())
        return nullptr;
    return createCSSValue(state.pool, state.style, borderImage);
}

inline void ExtractorCustom::extractBorderImageShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto& borderImage = state.style->borderImage();
    if (borderImage.borderImageSource.isNone()) {
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
        return;
    }
    if (borderImage.borderImageWidth.overridesBorderWidths())
        return;
    serializationForCSS(builder, context, state.style, borderImage);
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderInlineShorthand(ExtractorState& state)
{
    static constexpr std::array properties { CSSPropertyID::BorderInlineStart, CSSPropertyID::BorderInlineEnd };
    return WebCore::Style::extractBorderShorthand(state, std::span { properties });
}

inline void ExtractorCustom::extractBorderInlineShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    static constexpr std::array properties { CSSPropertyID::BorderInlineStart, CSSPropertyID::BorderInlineEnd };
    WebCore::Style::extractBorderShorthandSerialization(state, builder, context, std::span { properties });
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusShorthand(state, CSSPropertyID::BorderRadius);
}

inline void ExtractorCustom::extractBorderRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
    builder.append(extractBorderRadiusShorthand(state)->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderBlockEndRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusSideShorthand(state, borderBlockEndRadiusShorthand());
}

inline void ExtractorCustom::extractBorderBlockEndRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (auto value = extractBorderBlockEndRadiusShorthand(state))
        builder.append(value->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderBlockStartRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusSideShorthand(state, borderBlockStartRadiusShorthand());
}

inline void ExtractorCustom::extractBorderBlockStartRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (auto value = extractBorderBlockStartRadiusShorthand(state))
        builder.append(value->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderBottomRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusSideShorthand(state, borderBottomRadiusShorthand());
}

inline void ExtractorCustom::extractBorderBottomRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (auto value = extractBorderBottomRadiusShorthand(state))
        builder.append(value->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderInlineEndRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusSideShorthand(state, borderInlineEndRadiusShorthand());
}

inline void ExtractorCustom::extractBorderInlineEndRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (auto value = extractBorderInlineEndRadiusShorthand(state))
        builder.append(value->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderInlineStartRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusSideShorthand(state, borderInlineStartRadiusShorthand());
}

inline void ExtractorCustom::extractBorderInlineStartRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (auto value = extractBorderInlineStartRadiusShorthand(state))
        builder.append(value->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderLeftRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusSideShorthand(state, borderLeftRadiusShorthand());
}

inline void ExtractorCustom::extractBorderLeftRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (auto value = extractBorderLeftRadiusShorthand(state))
        builder.append(value->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderRightRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusSideShorthand(state, borderRightRadiusShorthand());
}

inline void ExtractorCustom::extractBorderRightRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (auto value = extractBorderRightRadiusShorthand(state))
        builder.append(value->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractBorderTopRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusSideShorthand(state, borderTopRadiusShorthand());
}

inline void ExtractorCustom::extractBorderTopRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (auto value = extractBorderTopRadiusShorthand(state))
        builder.append(value->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractColumnsShorthand(ExtractorState& state)
{
    if (state.style->columnCount() == ComputedStyle::initialColumnCount())
        return createCSSValue(state.pool, state.style, state.style->columnWidth());
    if (state.style->columnWidth() == ComputedStyle::initialColumnWidth())
        return createCSSValue(state.pool, state.style, state.style->columnCount());
    return extractStandardSpaceSeparatedShorthand(state, columnsShorthand());
}

inline void ExtractorCustom::extractColumnsShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (state.style->columnCount() == ComputedStyle::initialColumnCount()) {
        serializationForCSS(builder, context, state.style, state.style->columnWidth());
        return;
    }
    if (state.style->columnWidth() == ComputedStyle::initialColumnWidth()) {
        serializationForCSS(builder, context, state.style, state.style->columnCount());
        return;
    }
    extractStandardSpaceSeparatedShorthandSerialization(state, builder, context, columnsShorthand());
}

inline RefPtr<CSSValue> ExtractorCustom::extractContainerShorthand(ExtractorState& state)
{
    auto name = [&]() -> Ref<CSSValue> {
        if (state.style->containerNames().isNone())
            return createCSSValue(state.pool, state.style, CSS::Keyword::None { });
        return ExtractorGenerated::extractValue(state, CSSPropertyID::ContainerName).releaseNonNull();
    }();

    if (state.style->containerType().isNormal())
        return CSSValueList::createSlashSeparated(WTF::move(name));

    return CSSValueList::createSlashSeparated(
        WTF::move(name),
        ExtractorGenerated::extractValue(state, CSSPropertyID::ContainerType).releaseNonNull()
    );
}

inline void ExtractorCustom::extractContainerShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (state.style->containerNames().isNone())
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
    else
        ExtractorGenerated::extractValueSerialization(state, builder, context, CSSPropertyID::ContainerName);

    if (state.style->containerType().isNormal())
        return;

    builder.append(" / "_s);
    ExtractorGenerated::extractValueSerialization(state, builder, context, CSSPropertyID::ContainerType);
}

inline RefPtr<CSSValue> ExtractorCustom::extractFlexFlowShorthand(ExtractorState& state)
{
    if (state.style->flexWrap() == ComputedStyle::initialFlexWrap())
        return createCSSValue(state.pool, state.style, state.style->flexDirection());
    if (state.style->flexDirection() == ComputedStyle::initialFlexDirection())
        return createCSSValue(state.pool, state.style, state.style->flexWrap());
    return extractStandardSpaceSeparatedShorthand(state, flexFlowShorthand());
}

inline void ExtractorCustom::extractFlexFlowShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (state.style->flexWrap() == ComputedStyle::initialFlexWrap()) {
        serializationForCSS(builder, context, state.style, state.style->flexDirection());
        return;
    }
    if (state.style->flexDirection() == ComputedStyle::initialFlexDirection()) {
        serializationForCSS(builder, context, state.style, state.style->flexWrap());
        return;
    }
    extractStandardSpaceSeparatedShorthandSerialization(state, builder, context, flexFlowShorthand());
}

inline RefPtr<CSSValue> ExtractorCustom::extractFontShorthand(ExtractorState& state)
{
    auto& description = state.style->fontDescription();
    auto fontWidth = fontWidthKeyword(description.width());
    auto fontStyle = fontStyleKeyword(description.fontStyleSlope(), description.fontStyleAxis());

    auto propertiesResetByShorthandAreExpressible = [&] {
        // The font shorthand can express "font-variant-caps: small-caps". Overwrite with "normal" so we can use isAllNormal to check that all the other settings are normal.
        auto variantSettingsOmittingExpressible = description.variantSettings();
        if (variantSettingsOmittingExpressible.caps == FontVariantCaps::Small)
            variantSettingsOmittingExpressible.caps = FontVariantCaps::Normal;

        // When we add font-language-override, also add code to check for non-expressible values for it here.
        return variantSettingsOmittingExpressible.isAllNormal()
            && fontWidth
            && fontStyle
            && description.fontSizeAdjust().isNone()
            && description.kerning() == Kerning::Auto
            && description.featureSettings().isEmpty()
            && description.opticalSizing() == FontOpticalSizing::Auto
            && description.variationSettings().isEmpty();
    };

    auto computedFont = CSSFontValue::create();

    if (!propertiesResetByShorthandAreExpressible())
        return computedFont;

    computedFont->size = createCSSValue(state.pool, state.style, Length<> { fontSizeIncludingTextZoom(state) });

    auto computedLineHeight = ExtractorGenerated::extractValue(state, CSSPropertyID::LineHeight);
    if (computedLineHeight && !isValueID(*computedLineHeight, CSSValueID::Normal))
        computedFont->lineHeight = computedLineHeight.releaseNonNull();

    if (description.variantCaps() == FontVariantCaps::Small)
        computedFont->variant = CSSKeywordValue::create(CSSValueID::SmallCaps);
    if (float weight = description.weight(); weight != 400)
        computedFont->weight = CSSPrimitiveValue::create(weight);
    if (*fontWidth != CSSValueID::Normal)
        computedFont->width = CSSKeywordValue::create(*fontWidth);
    if (*fontStyle != CSSValueID::Normal)
        computedFont->style = CSSKeywordValue::create(*fontStyle);

    computedFont->family = createCSSValue(state.pool, state.style, state.style->fontFamily());

    return computedFont;
}

inline void ExtractorCustom::extractFontShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
    builder.append(extractFontShorthand(state)->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractFontSynthesisShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::FontSynthesis>(state);
}

inline void ExtractorCustom::extractFontSynthesisShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::FontSynthesis>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractFontVariantShorthand(ExtractorState& state)
{
    CSSValueListBuilder list;
    for (auto longhand : fontVariantShorthand()) {
        auto value = ExtractorGenerated::extractValue(state, longhand);
        // We may not have a value if the longhand is disabled.
        if (!value || isValueID(value, CSSValueID::Normal))
            continue;
        list.append(value.releaseNonNull());
    }
    if (list.isEmpty())
        return createCSSValue(state.pool, state.style, CSS::Keyword::Normal { });
    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

inline void ExtractorCustom::extractFontVariantShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
    builder.append(extractFontVariantShorthand(state)->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractHyphenateLimitCharsShorthand(ExtractorState& state)
{
    auto& style = state.style;
    auto total = style->internalHyphenateLimitCharsWord();
    auto before = style->hyphenateLimitBefore();
    auto after = style->hyphenateLimitAfter();

    bool showAfter = after != before;
    bool showBefore = showAfter || !before.isAuto();

    CSSValueListBuilder list;
    list.append(createCSSValue(state.pool, style, total));
    if (showBefore)
        list.append(createCSSValue(state.pool, style, before));
    if (showAfter)
        list.append(createCSSValue(state.pool, style, after));
    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

inline void ExtractorCustom::extractHyphenateLimitCharsShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto& style = state.style;
    auto total = style->internalHyphenateLimitCharsWord();
    auto before = style->hyphenateLimitBefore();
    auto after = style->hyphenateLimitAfter();

    bool showAfter = after != before;
    bool showBefore = showAfter || !before.isAuto();

    serializationForCSS(builder, context, style, total);
    if (showBefore) {
        builder.append(' ');
        serializationForCSS(builder, context, style, before);
    }
    if (showAfter) {
        builder.append(' ');
        serializationForCSS(builder, context, style, after);
    }
}

inline RefPtr<CSSValue> ExtractorCustom::extractInsetShorthand(ExtractorState& state)
{
#if ENABLE(SPATIAL_PORTAL)
    bool hasFront = !state.style->insetFront().isAuto();
    if (hasFront || !state.style->insetBack().isAuto()) {
        RefPtr sides = extractCoalescingQuadShorthand(state, insetShorthand());
        if (!sides)
            return nullptr;

        CSSValueListBuilder depth;
        depth.append(ExtractorGenerated::extractValue(state, CSSPropertyID::InsetBack).releaseNonNull());
        if (hasFront)
            depth.append(ExtractorGenerated::extractValue(state, CSSPropertyID::InsetFront).releaseNonNull());
        return CSSValueList::createSlashSeparated(sides.releaseNonNull(), CSSValueList::createSpaceSeparated(WTF::move(depth)));
    }
#endif
    return extractCoalescingQuadShorthand(state, insetShorthand());
}

inline void ExtractorCustom::extractInsetShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
#if ENABLE(SPATIAL_PORTAL)
    bool hasFront = !state.style->insetFront().isAuto();
    if (hasFront || !state.style->insetBack().isAuto()) {
        auto offsetBeforeSides = builder.length();
        extractCoalescingQuadShorthandSerialization(state, builder, context, insetShorthand());
        if (builder.length() == offsetBeforeSides)
            return;

        builder.append(" / "_s);
        ExtractorGenerated::extractValueSerialization(state, builder, context, CSSPropertyID::InsetBack);
        if (hasFront) {
            builder.append(' ');
            ExtractorGenerated::extractValueSerialization(state, builder, context, CSSPropertyID::InsetFront);
        }
        return;
    }
#endif
    extractCoalescingQuadShorthandSerialization(state, builder, context, insetShorthand());
}

inline RefPtr<CSSValue> ExtractorCustom::extractLineClampShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::LineClamp>(state);
}

inline RefPtr<CSSValue> ExtractorCustom::extractWebkitLineClampShorthand(ExtractorState& state)
{
    if (auto maxLines = state.style->maxLines().tryValue()) {
        if (state.style->overflowContinue() == OverflowContinue::WebkitLegacy && state.style->blockEllipsis().isEllipsis())
            return createCSSValue(state.pool, state.style, *maxLines);
    } else if (state.style->overflowContinue() == OverflowContinue::Normal && state.style->blockEllipsis().isNone())
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });
    return nullptr;
}

inline void ExtractorCustom::extractLineClampShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::LineClamp>(state, builder, context);
}

inline void ExtractorCustom::extractWebkitLineClampShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (auto maxLines = state.style->maxLines().tryValue()) {
        if (state.style->overflowContinue() == OverflowContinue::WebkitLegacy && state.style->blockEllipsis().isEllipsis())
            serializationForCSS(builder, context, state.style, *maxLines);
    } else if (state.style->overflowContinue() == OverflowContinue::Normal && state.style->blockEllipsis().isNone())
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
}

inline RefPtr<CSSValue> ExtractorCustom::extractMaskShorthand(ExtractorState& state)
{
    static constexpr std::array propertiesBeforeSlashSeparator { CSSPropertyID::MaskImage, CSSPropertyID::MaskPosition };
    static constexpr std::array propertiesAfterSlashSeparator { CSSPropertyID::MaskSize, CSSPropertyID::MaskRepeat, CSSPropertyID::MaskOrigin, CSSPropertyID::MaskClip, CSSPropertyID::MaskComposite, CSSPropertyID::MaskMode };

    return extractFillLayerPropertyShorthand<CSSPropertyID::Mask>(
        state,
        StylePropertyShorthand(CSSPropertyID::Mask, std::span { propertiesBeforeSlashSeparator }),
        StylePropertyShorthand(CSSPropertyID::Mask, std::span { propertiesAfterSlashSeparator }),
        CSSPropertyID::Invalid
    );
}

inline void ExtractorCustom::extractMaskShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    static constexpr std::array propertiesBeforeSlashSeparator { CSSPropertyID::MaskImage, CSSPropertyID::MaskPosition };
    static constexpr std::array propertiesAfterSlashSeparator { CSSPropertyID::MaskSize, CSSPropertyID::MaskRepeat, CSSPropertyID::MaskOrigin, CSSPropertyID::MaskClip, CSSPropertyID::MaskComposite, CSSPropertyID::MaskMode };

    extractFillLayerPropertyShorthandSerialization<CSSPropertyID::Mask>(
        state,
        builder,
        context,
        StylePropertyShorthand(CSSPropertyID::Mask, std::span { propertiesBeforeSlashSeparator }),
        StylePropertyShorthand(CSSPropertyID::Mask, std::span { propertiesAfterSlashSeparator }),
        CSSPropertyID::Invalid
    );
}

inline RefPtr<CSSValue> ExtractorCustom::extractMaskBorderShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::MaskBorder>(state);
}

inline void ExtractorCustom::extractMaskBorderShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::MaskBorder>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractMaskPositionShorthand(ExtractorState& state)
{
    auto mapper = [](auto& state, const auto& value, const std::optional<MaskLayer>&, const auto&) -> Ref<CSSValue> {
        return createCSSValue(state.pool, state.style, value);
    };
    return extractCoordinatedValueListValue<CSSPropertyID::MaskPosition>(state, state.style->maskLayers(), mapper);
}

inline void ExtractorCustom::extractMaskPositionShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto mapper = [](auto& state, auto& builder, const auto& context, const auto& value, const std::optional<MaskLayer>&, const auto&) {
        serializationForCSS(builder, context, state.style, value);
    };
    extractCoordinatedValueListSerialization<CSSPropertyID::MaskPosition>(state, builder, context, state.style->maskLayers(), mapper);
}

inline RefPtr<CSSValue> ExtractorCustom::extractOffsetShorthand(ExtractorState& state)
{
    // [ <'offset-position'>? [ <'offset-path'> [ <'offset-distance'> || <'offset-rotate'> ]? ]? ]! [ / <'offset-anchor'> ]?

    // The first four elements are serialized in a space separated CSSValueList.
    // This is then combined with offset-anchor in a slash separated CSSValueList.

    CSSValueListBuilder innerList;

    WTF::switchOn(state.style->offsetPosition(),
        [&](const CSS::Keyword::Auto&) { },
        [&](const CSS::Keyword::Normal&) { },
        [&](const Position& position) {
            innerList.append(createCSSValue(state.pool, state.style, position));
        }
    );

    bool nonInitialDistance = state.style->offsetDistance() != ComputedStyle::initialOffsetDistance();
    bool nonInitialRotate = state.style->offsetRotate() != ComputedStyle::initialOffsetRotate();

    if (!state.style->offsetPath().isNone() || nonInitialDistance || nonInitialRotate)
        innerList.append(createCSSValue(state.pool, state.style, state.style->offsetPath()));

    if (nonInitialDistance)
        innerList.append(createCSSValue(state.pool, state.style, state.style->offsetDistance()));
    if (nonInitialRotate)
        innerList.append(createCSSValue(state.pool, state.style, state.style->offsetRotate()));

    auto inner = innerList.isEmpty()
        ? Ref<CSSValue> { createCSSValue(state.pool, state.style, CSS::Keyword::Auto { }) }
        : Ref<CSSValue> { CSSValueList::createSpaceSeparated(WTF::move(innerList)) };

    return WTF::switchOn(state.style->offsetAnchor(),
        [&](const CSS::Keyword::Auto&) -> Ref<CSSValue> {
            return inner;
        },
        [&](const Position& position) -> Ref<CSSValue> {
            return CSSValueList::createSlashSeparated(
                WTF::move(inner),
                createCSSValue(state.pool, state.style, position)
            );
        }
    );
}

inline void ExtractorCustom::extractOffsetShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
    builder.append(extractOffsetShorthand(state)->cssText(context));
}

inline RefPtr<CSSValue> ExtractorCustom::extractOverscrollBehaviorShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::OverscrollBehavior>(state);
}

inline void ExtractorCustom::extractOverscrollBehaviorShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::OverscrollBehavior>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractPageBreakAfterShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::PageBreakAfter>(state);
}

inline void ExtractorCustom::extractPageBreakAfterShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::PageBreakAfter>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractPageBreakBeforeShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::PageBreakBefore>(state);
}

inline void ExtractorCustom::extractPageBreakBeforeShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::PageBreakBefore>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractPageBreakInsideShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::PageBreakInside>(state);
}

inline void ExtractorCustom::extractPageBreakInsideShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::PageBreakInside>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractPerspectiveOriginShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::PerspectiveOrigin>(state);
}

inline void ExtractorCustom::extractPerspectiveOriginShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::PerspectiveOrigin>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractPositionTryShorthand(ExtractorState& state)
{
    if (state.style->positionTryOrder() == ComputedStyle::initialPositionTryOrder())
        return ExtractorGenerated::extractValue(state, CSSPropertyID::PositionTryFallbacks);
    return extractStandardSpaceSeparatedShorthand(state, positionTryShorthand());
}

inline void ExtractorCustom::extractPositionTryShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (state.style->positionTryOrder() == ComputedStyle::initialPositionTryOrder()) {
        ExtractorGenerated::extractValueSerialization(state, builder, context, CSSPropertyID::PositionTryFallbacks);
        return;
    }
    return extractStandardSpaceSeparatedShorthandSerialization(state, builder, context, positionTryShorthand());
}

inline RefPtr<CSSValue> ExtractorCustom::extractScrollTimelineShorthand(ExtractorState& state)
{
    auto& scrollTimelines = state.style->scrollTimelines();
    if (scrollTimelines.isInitial())
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });

    // If there is more than one scroll timeline and any scroll timeline has any
    // property not set, there is no serialization that will round-trip, so the
    // extraction fails.
    if (scrollTimelines.computedLength() > 1) {
        for (auto& scrollTimeline : scrollTimelines.computedValues()) {
            if (!allPropertiesAreSet(scrollTimeline))
                return nullptr;
        }
    }

    CSSValueListBuilder list;
    for (auto& scrollTimeline : scrollTimelines.computedValues()) {
        auto& name = scrollTimeline.name();
        auto axis = scrollTimeline.axis();

        auto hasDefaultAxis = axis == ProgressTimelineAxis::Block;

        if (hasDefaultAxis)
            list.append(createCSSValue(state.pool, state.style, name));
        else {
            list.append(CSSValuePair::createNoncoalescing(
                createCSSValue(state.pool, state.style, name),
                createCSSValue(state.pool, state.style, axis)
            ));
        }
    }
    return CSSValueList::createCommaSeparated(WTF::move(list));
}

inline void ExtractorCustom::extractScrollTimelineShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto& scrollTimelines = state.style->scrollTimelines();
    if (scrollTimelines.isInitial()) {
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
        return;
    }

    // If there is more than one scroll timeline and any scroll timeline has any
    // property not set, there is no serialization that will round-trip, so the
    // extraction fails.
    if (scrollTimelines.computedLength() > 1) {
        for (auto& scrollTimeline : scrollTimelines.computedValues()) {
            if (!allPropertiesAreSet(scrollTimeline))
                return;
        }
    }

    builder.append(interleave(scrollTimelines.computedValues(), [&](auto& builder, auto& scrollTimeline) {
        auto& name = scrollTimeline.name();
        auto axis = scrollTimeline.axis();

        auto hasDefaultAxis = axis == ProgressTimelineAxis::Block;

        if (hasDefaultAxis)
            serializationForCSS(builder, context, state.style, name);
        else {
            serializationForCSS(builder, context, state.style, name);
            builder.append(' ');
            serializationForCSS(builder, context, state.style, axis);
        }
    }, ", "_s));
}

inline RefPtr<CSSValue> ExtractorCustom::extractTextBoxShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::TextBox>(state);
}

inline void ExtractorCustom::extractTextBoxShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::TextBox>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractTextDecorationShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::TextDecoration>(state);
}

inline void ExtractorCustom::extractTextDecorationShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::TextDecoration>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractTextDecorationSkipShorthand(ExtractorState& state)
{
    switch (state.style->textDecorationSkipInk()) {
    case TextDecorationSkipInk::None:
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });
    case TextDecorationSkipInk::Auto:
        return createCSSValue(state.pool, state.style, CSS::Keyword::Auto { });
    case TextDecorationSkipInk::All:
        return nullptr;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

inline void ExtractorCustom::extractTextDecorationSkipShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    switch (state.style->textDecorationSkipInk()) {
    case TextDecorationSkipInk::None:
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
        return;
    case TextDecorationSkipInk::Auto:
        serializationForCSS(builder, context, state.style, CSS::Keyword::Auto { });
        return;
    case TextDecorationSkipInk::All:
        return;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

inline RefPtr<CSSValue> ExtractorCustom::extractTextWrapShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::TextWrap>(state);
}

inline void ExtractorCustom::extractTextWrapShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::TextWrap>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractTransformOriginShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::TransformOrigin>(state);
}

inline void ExtractorCustom::extractTransformOriginShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::TransformOrigin>(state, builder, context);
}

inline Ref<CSSValue> convertSingleTransition(ExtractorState& state, const Transition& transition)
{
    static NeverDestroyed<EasingFunction> initialTimingFunction(Transition::initialTimingFunction());

    // If we have a transition-delay but no transition-duration set, we must serialize
    // the transition-duration because they're both <time> values and transition-delay
    // comes first.
    auto showsDelay = transition.delay() != Transition::initialDelay();
    auto showsDuration = showsDelay || transition.duration() != Transition::initialDuration();

    CSSValueListBuilder list;
    if (transition.property() != Transition::initialProperty())
        list.append(createCSSValue(state.pool, state.style, transition.property()));
    if (showsDuration)
        list.append(createCSSValue(state.pool, state.style, transition.duration()));
    if (transition.timingFunction() != initialTimingFunction.get())
        list.append(createCSSValue(state.pool, state.style, transition.timingFunction()));
    if (showsDelay)
        list.append(createCSSValue(state.pool, state.style, transition.delay()));
    if (transition.behavior() != Transition::initialBehavior())
        list.append(createCSSValue(state.pool, state.style, transition.behavior()));
    if (list.isEmpty())
        return createCSSValue(state.pool, state.style, CSS::Keyword::All { });
    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

inline RefPtr<CSSValue> ExtractorCustom::extractTransitionShorthand(ExtractorState& state)
{
    auto& transitions = state.style->transitions();
    if (transitions.isInitial())
        return createCSSValue(state.pool, state.style, CSS::Keyword::All { });

    CSSValueListBuilder list;
    for (auto& transition : transitions.computedValues())
        list.append(convertSingleTransition(state, transition));
    ASSERT(!list.isEmpty());
    return CSSValueList::createCommaSeparated(WTF::move(list));
}

inline void ExtractorCustom::extractTransitionShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto& transitions = state.style->transitions();
    if (transitions.isInitial()) {
        serializationForCSS(builder, context, state.style, CSS::Keyword::All { });
        return;
    }

    builder.append(interleave(transitions.computedValues(), [&](auto& builder, auto& transition) {
        // FIXME: Do this more efficiently without creating and destroying a CSSValue object.
        builder.append(convertSingleTransition(state, transition)->cssText(context));
    }, ", "_s));
}

inline RefPtr<CSSValue> ExtractorCustom::extractViewTimelineShorthand(ExtractorState& state)
{
    auto& viewTimelines = state.style->viewTimelines();
    if (viewTimelines.isInitial())
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });

    // If there is more than one view timeline and any view timeline has any
    // property not set, there is no serialization that will round-trip, so the
    // extraction fails.
    if (viewTimelines.computedLength() > 1) {
        for (auto& viewTimeline : viewTimelines.computedValues()) {
            if (!allPropertiesAreSet(viewTimeline))
                return nullptr;
        }
    }

    CSSValueListBuilder list;
    for (auto& viewTimeline : viewTimelines.computedValues()) {
        auto& name = viewTimeline.name();
        auto axis = viewTimeline.axis();
        auto& inset = viewTimeline.inset();

        auto hasDefaultAxis = axis == ProgressTimelineAxis::Block;
        auto hasDefaultInset = inset.start().isAuto() && inset.end().isAuto();

        if (hasDefaultAxis && hasDefaultInset)
            list.append(createCSSValue(state.pool, state.style, name));
        else if (hasDefaultAxis) {
            list.append(CSSValuePair::createNoncoalescing(
                createCSSValue(state.pool, state.style, name),
                createCSSValue(state.pool, state.style, inset)
            ));
        } else if (hasDefaultInset) {
            list.append(CSSValuePair::createNoncoalescing(
                createCSSValue(state.pool, state.style, name),
                createCSSValue(state.pool, state.style, axis)
            ));
        } else {
            list.append(CSSValueList::createSpaceSeparated(
                createCSSValue(state.pool, state.style, name),
                createCSSValue(state.pool, state.style, axis),
                createCSSValue(state.pool, state.style, inset)
            ));
        }
    }
    return CSSValueList::createCommaSeparated(WTF::move(list));
}

inline void ExtractorCustom::extractViewTimelineShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto& viewTimelines = state.style->viewTimelines();
    if (viewTimelines.isInitial()) {
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
        return;
    }

    // If there is more than one view timeline and any view timeline has any
    // property not set, there is no serialization that will round-trip, so the
    // extraction fails.
    if (viewTimelines.computedLength() > 1) {
        for (auto& viewTimeline : viewTimelines.computedValues()) {
            if (!allPropertiesAreSet(viewTimeline))
                return;
        }
    }

    builder.append(interleave(viewTimelines.computedValues(), [&](auto& builder, auto& viewTimeline) {
        auto& name = viewTimeline.name();
        auto axis = viewTimeline.axis();
        auto& inset = viewTimeline.inset();

        auto hasDefaultAxis = axis == ProgressTimelineAxis::Block;
        auto hasDefaultInset = inset.start().isAuto() && inset.end().isAuto();

        if (hasDefaultAxis && hasDefaultInset)
            serializationForCSS(builder, context, state.style, name);
        else if (hasDefaultAxis) {
            serializationForCSS(builder, context, state.style, name);
            builder.append(' ');
            serializationForCSS(builder, context, state.style, inset);
        } else if (hasDefaultInset) {
            serializationForCSS(builder, context, state.style, name);
            builder.append(' ');
            serializationForCSS(builder, context, state.style, axis);
        } else {
            serializationForCSS(builder, context, state.style, name);
            builder.append(' ');
            serializationForCSS(builder, context, state.style, axis);
            builder.append(' ');
            serializationForCSS(builder, context, state.style, inset);
        }
    }, ", "_s));
}

inline RefPtr<CSSValue> ExtractorCustom::extractWhiteSpaceShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::WhiteSpace>(state);
}

inline void ExtractorCustom::extractWhiteSpaceShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::WhiteSpace>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractInternalVerticalAlignShorthand(ExtractorState& state)
{
    if (!PropertyExtractorAdaptor<CSSPropertyID::InternalVerticalAlign>::canRepresent(state))
        return nullptr;
    return extractCSSValue<CSSPropertyID::InternalVerticalAlign>(state);
}

inline void ExtractorCustom::extractInternalVerticalAlignShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    if (!PropertyExtractorAdaptor<CSSPropertyID::InternalVerticalAlign>::canRepresent(state))
        return;
    extractSerialization<CSSPropertyID::InternalVerticalAlign>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractWebkitBorderImageShorthand(ExtractorState& state)
{
    auto& borderImage = state.style->borderImage();
    if (borderImage.borderImageSource.isNone())
        return createCSSValue(state.pool, state.style, CSS::Keyword::None { });
    // -webkit-border-image has a legacy behavior that makes fixed border slices also set the border widths.
    bool overridesBorderWidths = borderImage.borderImageWidth.values.anyOf([](const auto& side) { return side.isFixed(); });
    if (overridesBorderWidths != borderImage.borderImageWidth.overridesBorderWidths())
        return nullptr;
    return createCSSValue(state.pool, state.style, borderImage);
}

inline void ExtractorCustom::extractWebkitBorderImageShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto& borderImage = state.style->borderImage();
    if (borderImage.borderImageSource.isNone()) {
        serializationForCSS(builder, context, state.style, CSS::Keyword::None { });
        return;
    }
    // -webkit-border-image has a legacy behavior that makes fixed border slices also set the border widths.
    bool overridesBorderWidths = borderImage.borderImageWidth.values.anyOf([](const auto& side) { return side.isFixed(); });
    if (overridesBorderWidths != borderImage.borderImageWidth.overridesBorderWidths())
        return;
    serializationForCSS(builder, context, state.style, borderImage);
}

inline RefPtr<CSSValue> ExtractorCustom::extractWebkitBorderRadiusShorthand(ExtractorState& state)
{
    return WebCore::Style::extractBorderRadiusShorthand(state, CSSPropertyID::WebkitBorderRadius);
}

inline void ExtractorCustom::extractWebkitBorderRadiusShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    WebCore::Style::extractBorderRadiusShorthandSerialization(state, builder, context, CSSPropertyID::WebkitBorderRadius);
}

inline RefPtr<CSSValue> ExtractorCustom::extractWebkitColumnBreakAfterShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::WebkitColumnBreakAfter>(state);
}

inline void ExtractorCustom::extractWebkitColumnBreakAfterShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::WebkitColumnBreakAfter>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractWebkitColumnBreakBeforeShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::WebkitColumnBreakBefore>(state);
}

inline void ExtractorCustom::extractWebkitColumnBreakBeforeShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::WebkitColumnBreakBefore>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractWebkitColumnBreakInsideShorthand(ExtractorState& state)
{
    return extractCSSValue<CSSPropertyID::WebkitColumnBreakInside>(state);
}

inline void ExtractorCustom::extractWebkitColumnBreakInsideShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractSerialization<CSSPropertyID::WebkitColumnBreakInside>(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractWebkitMaskBoxImageShorthand(ExtractorState& state)
{
    return extractMaskBorderShorthand(state);
}

inline void ExtractorCustom::extractWebkitMaskBoxImageShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractMaskBorderShorthandSerialization(state, builder, context);
}

inline RefPtr<CSSValue> ExtractorCustom::extractWebkitMaskPositionShorthand(ExtractorState& state)
{
    return extractMaskPositionShorthand(state);
}

inline void ExtractorCustom::extractWebkitMaskPositionShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    extractMaskPositionShorthandSerialization(state, builder, context);
}

inline void ExtractorCustom::extractMarkerShorthandSerialization(ExtractorState& state, StringBuilder& builder, const CSS::SerializationContext& context)
{
    auto markerStart = state.style->markerStart();
    auto markerMid = state.style->markerMid();
    auto markerEnd = state.style->markerEnd();
    if (markerStart == markerMid && markerMid == markerEnd)
        serializationForCSS(builder, context, state.style, markerStart);
}

inline RefPtr<CSSValue> ExtractorCustom::extractMarkerShorthand(ExtractorState& state)
{
    auto markerStart = state.style->markerStart();
    auto markerMid = state.style->markerMid();
    auto markerEnd = state.style->markerEnd();
    if (markerStart == markerMid && markerMid == markerEnd)
        return createCSSValue(state.pool, state.style, markerStart);
    return nullptr;
}

// MARK: - Custom Initial Value Conditions

inline bool ExtractorCustom::hidesThemeBorderRadius(ExtractorState& state)
{
#if PLATFORM(IOS_FAMILY)
    if (state.style->nativeAppearanceDisabled())
        return false;

    switch (state.style->usedAppearance()) {
    case StyleAppearance::Button:
    case StyleAppearance::DefaultButton:
    case StyleAppearance::PushButton:
    case StyleAppearance::SquareButton:
    case StyleAppearance::Menulist:
        return true;
    case StyleAppearance::MenulistButton:
        return !state.style->hasExplicitlySetBorderRadius();
    default:
        return false;
    }
#else
    UNUSED_PARAM(state);
    return false;
#endif
}

} // namespace Style
} // namespace WebCore
