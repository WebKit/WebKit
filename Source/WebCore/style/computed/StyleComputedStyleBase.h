/*
 * Copyright (C) 2000 Lars Knoll (knoll@kde.org)
 *           (C) 2000 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2014-2021 Google Inc. All rights reserved.
 * Copyright (C) 2006 Graham Dennis (graham.dennis@gmail.com)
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

#pragma once

#include <WebCore/BoxExtents.h>
#include <WebCore/PseudoElementIdentifier.h>
#include <WebCore/StyleGridAutoFlow.h>
#include <WebCore/StylePrimitiveNumeric+Forward.h>
#include <WebCore/WritingMode.h>
#include <unicode/utypes.h>
#include <wtf/CheckedRef.h>
#include <wtf/DataRef.h>
#include <wtf/FixedVector.h>
#include <wtf/OptionSet.h>
#include <wtf/Vector.h>

namespace WebCore {

class AutosizeStatus;
class Color;
class Element;
class FloatPoint;
class FloatSize;
class FloatPoint3D;
class FloatRect;
class Font;
class FontCascade;
class FontCascadeDescription;
class FontMetrics;
class FontSelectionValue;
class HitTestRequest;
class IntSize;
class LayoutRect;
class LayoutSize;
class LayoutUnit;
class RenderElement;
class ScrollTimeline;
class TransformationMatrix;
class ViewTimeline;

enum class CSSPropertyID : uint16_t;

enum class AlignmentBaseline : uint8_t;
enum class ApplePayButtonStyle : uint8_t;
enum class ApplePayButtonType : uint8_t;
#if ENABLE(ADAPTIVE_DARK_MODE)
enum class AppleColorFilterOverride : uint8_t;
#endif
enum class AppleVisualEffect : uint8_t;
enum class BackfaceVisibility : uint8_t;
enum class BaselineSource : uint8_t;
enum class BlendMode : uint8_t;
enum class FlowDirection : uint8_t;
enum class BlockStepAlign : uint8_t;
enum class BlockStepInsert : uint8_t;
enum class BlockStepRound : uint8_t;
enum class BorderCollapse : bool;
enum class BorderRadiusPercentageBasis : bool;
enum class BorderStyle : uint8_t;
enum class BoxAlignment : uint8_t;
enum class BoxDecorationBreak : bool;
enum class BoxDirection : bool;
enum class BoxLines : bool;
enum class BoxOrient : bool;
enum class BoxPack : uint8_t;
enum class BoxSizing : bool;
enum class BreakBetween : uint8_t;
enum class BreakInside : uint8_t;
enum class BufferedRendering : uint8_t;
enum class CaptionSide : uint8_t;
enum class Clear : uint8_t;
enum class ColumnAxis : uint8_t;
enum class ColumnFill : bool;
enum class ColumnProgression : bool;
enum class ColumnSpan : bool;
enum class CompositeOperator : uint8_t;
enum class ContentDistribution : uint8_t;
enum class ContentPosition : uint8_t;
enum class ContentVisibility : uint8_t;
enum class CursorType : uint8_t;
enum class CursorVisibility : bool;
enum class DominantBaseline : uint8_t;
enum class EmptyCell : bool;
enum class EventListenerRegionType : uint64_t;
enum class FieldSizing : bool;
enum class DisplayVisibility : bool;
enum class FillAttachment : uint8_t;
enum class FillBox : uint8_t;
enum class FillSizeType : uint8_t;
enum class FlexDirection : uint8_t;
enum class Float : uint8_t;
enum class FontOpticalSizing : bool;
enum class FontOrientation : bool;
enum class FontSmoothingMode : uint8_t;
enum class FontSynthesisLonghandValue : uint8_t;
enum class FontSynthesisStyleLonghandValue : uint8_t;
enum class FontVariantCaps : uint8_t;
enum class FontVariantEmoji : uint8_t;
enum class FontVariantPosition : uint8_t;
enum class Hyphens : uint8_t;
enum class ImageRendering : uint8_t;
enum class InputSecurity : bool;
enum class InsideLink : uint8_t;
enum class InterpolateSize : bool;
enum class Isolation : bool;
enum class ItemPosition : uint8_t;
enum class Kerning : uint8_t;
enum class LineAlign : bool;
enum class LineBreak : uint8_t;
enum class LineCap : uint8_t;
enum class LineJoin : uint8_t;
enum class LineSnap : uint8_t;
enum class ListStylePosition : bool;
enum class MarqueeBehavior : uint8_t;
enum class MarqueeDirection : uint8_t;
enum class MaskType : uint8_t;
enum class MathShift : bool;
enum class MathStyle : bool;
enum class NBSPMode : bool;
enum class NinePieceImageRule : uint8_t;
enum class NonCJKGlyphOrientation : bool;
enum class ObjectFit : uint8_t;
enum class Order : bool;
enum class OutlineStyle : uint8_t;
enum class Overflow : uint8_t;
enum class OverflowAnchor : bool;
enum class OverflowContinue : uint8_t;
enum class OverflowWrap : uint8_t;
enum class OverscrollBehavior : uint8_t;
enum class PageOrientation : uint8_t;
enum class PaginationMode : uint8_t;
enum class PaintBehavior : uint32_t;
enum class PointerEvents : uint8_t;
enum class PositionType : uint8_t;
enum class PrintColorAdjust : bool;
enum class PseudoId : uint8_t;
enum class RubyPosition : uint8_t;
enum class RubyAlign : uint8_t;
enum class RubyOverhang : bool;
enum class ScrollAxisLock : uint8_t;
enum class ScrollAxis : uint8_t;
enum class ScrollSnapStop : bool;
enum class StyleAppearance : uint8_t;
enum class StyleColorOptions : uint8_t;
enum class StyleColorOptionsPurpose : bool;
enum class TableLayoutType : bool;
enum class TextBoxTrim : uint8_t;
enum class TextCombine : bool;
enum class TextDecorationSkipInk : uint8_t;
enum class TextDecorationStyle : uint8_t;
enum class TextGroupAlign : uint8_t;
enum class TextJustify : uint8_t;
enum class TextRenderingMode : uint8_t;
enum class TextSecurity : uint8_t;
enum class TextTransform : uint8_t;
enum class TextWrapMode : bool;
enum class TextWrapStyle : uint8_t;
enum class TextZoom : bool;
enum class TransformBox : uint8_t;
enum class TransformStyle3D : uint8_t;
enum class UnicodeBidi : uint8_t;
enum class UsedClear : uint8_t;
enum class UsedFloat : uint8_t;
enum class UserDrag : uint8_t;
enum class UserModify : uint8_t;
enum class UserSelect : uint8_t;
enum class VectorEffect : uint8_t;
enum class Visibility : uint8_t;
enum class WhiteSpace : uint8_t;
enum class WhiteSpaceCollapse : uint8_t;
enum class WindRule : bool;
enum class WordBreak : uint8_t;
enum class WrapInside : bool;

struct BorderData;
struct BorderValue;
struct CSSPropertiesBitSet;
struct CounterDirectiveMap;
struct GridTrackList;
struct OutlineValue;
struct TransformOperationData;

template<typename> class RectEdges;
template<typename> class RectCorners;
template<typename> struct MinimallySerializingSpaceSeparatedRectEdges;
template<typename> struct MinimallySerializingSpaceSeparatedSize;

using IntOutsets = RectEdges<int>;

namespace Style {
class ChangedAnimatablePropertiesFunctions;
class ComputedStyle;
class CustomProperty;
class CustomPropertyData;
class CustomPropertyRegistry;
class DifferenceFunctions;
class InheritedData;
class NonInheritedData;
class InheritedRareData;
class SVGData;

struct AccentColor;
struct AlignContent;
struct AlignItems;
struct AlignSelf;
struct Animation;
struct AnchorNames;
struct AppleColorFilter;
struct AspectRatio;
struct BackgroundLayer;
struct BackgroundSize;
struct BlockEllipsis;
struct BlockStepSize;
struct BorderImage;
struct BorderImageOutset;
struct BorderImageRepeat;
struct BorderImageSlice;
struct BorderImageSource;
struct BorderImageWidth;
struct BorderRadius;
struct BorderShape;
struct BoxShadow;
struct CaretColor;
struct Clip;
struct ClipPath;
struct Color;
struct ColorScheme;
struct ColumnCount;
struct ColumnWidth;
struct Contain;
struct ContainIntrinsicSize;
struct ContainerNames;
struct Content;
struct CornerShapeValue;
struct CounterIncrement;
struct CounterReset;
struct CounterSet;
struct Cursor;
struct Display;
struct DynamicRangeLimit;
#if ENABLE(SPATIAL_PORTAL)
struct EnvironmentMap;
#endif
struct Filter;
struct FitTolerance;
struct FlexBasis;
struct FlexWrap;
struct FontFamilies;
struct FontFeatureSettings;
struct FontPalette;
struct FontSizeAdjust;
struct FontStyle;
struct FontVariantAlternates;
struct FontVariantEastAsian;
struct FontVariantLigatures;
struct FontVariantNumeric;
struct FontVariationSettings;
struct FontWeight;
struct FontWidth;
struct GapGutter;
struct GridPosition;
struct GridTemplateAreas;
struct GridTemplateList;
struct GridTrackSizes;
struct HangingPunctuation;
struct HyphenateCharacter;
struct HyphenateLimitEdge;
struct HyphenateLimitLines;
struct ImageOrNone;
struct InsetEdge;
struct JustifyContent;
struct JustifyItems;
struct JustifySelf;
struct LetterSpacing;
struct LineHeight;
struct LineWidth;
struct LineFitEdge;
struct LinkParameters;
struct ListStyleType;
struct MarginEdge;
struct MarginTrim;
struct MaskBorder;
struct MaskBorderOutset;
struct MaskBorderRepeat;
struct MaskBorderSlice;
struct MaskBorderSource;
struct MaskBorderWidth;
struct MaskLayer;
struct MathDepth;
struct MaximumLines;
struct MaximumSize;
struct MinimumSize;
struct NameScope;
struct OffsetAnchor;
struct OffsetDistance;
struct OffsetPath;
struct OffsetPosition;
struct OffsetRotate;
struct Opacity;
struct Orphans;
struct ObjectViewBox;
struct OutlineOffset;
struct OverflowClipMargin;
struct PaddingEdge;
struct PageName;
struct PageSize;
struct Perspective;
struct PortalTransform;
struct Position;
struct PositionAnchor;
struct PositionArea;
struct PositionVisibility;
struct PositionX;
struct PositionY;
struct PositionTryFallbacks;
struct PreferredSize;
struct Quotes;
struct RepeatStyle;
struct Rotate;
struct SVGBaselineShift;
struct SVGCenterCoordinateComponent;
struct SVGCoordinateComponent;
struct SVGMarkerResource;
struct SVGPaint;
struct SVGPaintOrder;
struct SVGPathData;
struct SVGRadius;
struct SVGRadiusComponent;
struct SVGStrokeDasharray;
struct SVGStrokeDashoffset;
struct Scale;
struct ScopedName;
struct ScrollMarginEdge;
struct ScrollPaddingEdge;
struct ScrollSnapAlign;
struct ScrollSnapType;
struct ContainerType;
struct ScrollTimeline;
struct ScrollbarColor;
struct ScrollbarGutter;
struct ShapeMargin;
struct ShapeOutside;
struct SpeakAs;
struct StrokeMiterlimit;
struct StrokeWidth;
struct TabSize;
struct TextAutospace;
struct TextBoxEdge;
struct TextDecorationInset;
struct TextDecorationLine;
struct TextDecorationThickness;
struct TextEmphasisPosition;
struct TextEmphasisStyle;
struct TextIndent;
struct TextOverflow;
struct TextShadow;
struct TextSizeAdjust;
struct TextSpacingTrim;
struct TextTransform;
struct TextUnderlineOffset;
struct TextUnderlinePosition;
struct TimelineTrigger;
struct TouchAction;
struct Transform;
struct TransformOrigin;
struct Transition;
struct Translate;
struct UsedOutlineOffset;
struct VerticalAlign;
struct ViewTimeline;
struct ViewTransitionClasses;
struct ViewTransitionName;
struct WebkitBoxReflect;
struct WebkitInitialLetter;
struct WebkitLineBoxContain;
struct WebkitLineGrid;
struct WebkitLocale;
struct WebkitMarqueeIncrement;
struct WebkitMarqueeRepetition;
struct WebkitMarqueeSpeed;
struct WebkitTextStrokeWidth;
struct WhiteSpaceTrim;
struct Widows;
struct WillChange;
struct WordSpacing;
struct ZIndex;
struct Zoom;
struct ZoomFactor;

enum class Change : uint8_t;
enum class DisplayType : uint8_t;
enum class GridTrackSizingDirection : bool;
enum class ImageOrientation : bool;
enum class PositionTryOrder : uint8_t;
enum class Resize : uint8_t;
enum class SVGGlyphOrientationVertical : uint8_t;
enum class ScrollBehavior : bool;
enum class ScrollbarWidth : uint8_t;
enum class TextAlignLast : uint8_t;
enum class TextAlign : uint8_t;
enum class WebkitOverflowScrolling : bool;
enum class WebkitTouchCallout : bool;

template<typename> struct ColorPropertyTraits;
template<typename> struct CoordinatedValueList;
template<typename> struct Shadows;

using Animations = CoordinatedValueList<Animation>;
using BackgroundLayers = CoordinatedValueList<BackgroundLayer>;
using BorderRadiusValue = MinimallySerializingSpaceSeparatedSize<LengthPercentage<CSS::Nonnegative>>;
using BoxShadows = Shadows<BoxShadow>;
using FlexGrow = Number<CSS::Nonnegative, float>;
using FlexLineCount = Integer<CSS::Positive>;
using FlexShrink = Number<CSS::Nonnegative, float>;
using InsetBox = MinimallySerializingSpaceSeparatedRectEdges<InsetEdge>;
using LineWidthBox = MinimallySerializingSpaceSeparatedRectEdges<LineWidth>;
using MarginBox = MinimallySerializingSpaceSeparatedRectEdges<MarginEdge>;
using MaskLayers = CoordinatedValueList<MaskLayer>;
using ObjectPosition = Position;
using Order = Integer<>;
using PaddingBox = MinimallySerializingSpaceSeparatedRectEdges<PaddingEdge>;
using PerspectiveOrigin = Position;
using PerspectiveOriginX = PositionX;
using PerspectiveOriginY = PositionY;
using ScrollMarginBox = MinimallySerializingSpaceSeparatedRectEdges<ScrollMarginEdge>;
using ScrollPaddingBox = MinimallySerializingSpaceSeparatedRectEdges<ScrollPaddingEdge>;
using ScrollTimelines = CoordinatedValueList<ScrollTimeline>;
using ShapeImageThreshold = Number<CSS::ClosedUnitRangeClampBoth, float>;
using TextShadows = Shadows<TextShadow>;
using TimelineTriggers = CoordinatedValueList<TimelineTrigger>;
using TransformOriginX = PositionX;
using TransformOriginXY = Position;
using TransformOriginY = PositionY;
using TransformOriginZ = Length<>;
using Transitions = CoordinatedValueList<Transition>;
using ViewTimelines = CoordinatedValueList<ViewTimeline>;
using WebkitBorderSpacing = Length<CSS::Nonnegative>;
using WebkitBoxFlex = Number<CSS::All, float>;
using WebkitBoxFlexGroup = Integer<CSS::Nonnegative>;
using WebkitBoxOrdinalGroup = Integer<CSS::Positive>;

using PseudoElementStyles = HashMap<PseudoElementIdentifier, std::unique_ptr<ComputedStyle>>;

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(ComputedStyleBase);
class ComputedStyleBase : public CanMakeCheckedPtr<ComputedStyleBase> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(ComputedStyleBase, ComputedStyleBase);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(ComputedStyleBase);
public:
    enum CloneTag { Clone };
    enum CreateDefaultStyleTag { CreateDefaultStyle };

    WEBCORE_EXPORT ~ComputedStyleBase();

    ComputedStyleBase(const ComputedStyleBase&) = delete;
    ComputedStyleBase& operator=(const ComputedStyleBase&) = delete;

#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
    bool deletionHasBegun() const { return m_deletionHasBegun; }
#endif

    inline bool usesViewportUnits() const;
    inline void setUsesViewportUnits();

    inline bool isContainerDependent() const;
    inline void setIsContainerDependent();

    inline bool useTreeCountingFunctions() const;
    inline void setUsesTreeCountingFunctions();

    inline InsideLink insideLink() const;
    inline void setInsideLink(InsideLink);

    inline const Color& colorForHighlight() const;
    inline void setColorForHighlight(Color&&);

    inline bool hasAuthorHighlightColors() const;
    inline void setHasAuthorHighlightColors();

    inline bool isLink() const;
    inline void setIsLink(bool);

    inline bool firstChildState() const;
    inline void setFirstChildState();

    inline bool lastChildState() const;
    inline void setLastChildState();

    inline bool hasExplicitlyInheritedProperties() const;
    inline void setHasExplicitlyInheritedProperties();

    inline bool disallowsFastPathInheritance() const;
    inline void setDisallowsFastPathInheritance();

    inline bool hasDisplayAffectedByAnimations() const;
    inline void setHasDisplayAffectedByAnimations();

    inline bool transformStyleForcedToFlat() const;
    inline void setTransformStyleForcedToFlat(bool);

    inline void setUsesAnchorFunctions();
    inline bool usesAnchorFunctions() const;

    inline void setAnchorFunctionScrollCompensatedAxes(EnumSet<BoxAxis>);
    inline EnumSet<BoxAxis> anchorFunctionScrollCompensatedAxes() const;

    inline void setIsPopoverInvoker();
    inline bool isPopoverInvoker() const;

    inline bool nativeAppearanceDisabled() const;
    inline void setNativeAppearanceDisabled(bool);

    inline bool insideDefaultButton() const;
    inline void setInsideDefaultButton(bool);

    inline bool insideSubmitButton() const;
    inline void setInsideSubmitButton(bool);
    inline bool inBaseAppearanceSubtree() const;
    inline void setInBaseAppearanceSubtree(bool);

    inline OptionSet<EventListenerRegionType> eventListenerRegionTypes() const;
    inline void setEventListenerRegionTypes(OptionSet<EventListenerRegionType>);

    // No setter. Set via `ComputedStyleProperties::setBlendMode()`.
    inline bool isInSubtreeWithBlendMode() const;

    // Hidden together with all descendants, regardless of their 'visibility'.
    inline bool isForceHidden() const;
    // 'position-visibility' makes 'visibility' compute to 'force-hidden'.
    inline bool isForceHiddenByPositionVisibility() const;
    inline void setIsForceHiddenByPositionVisibility();
    // Hidden by the user. This must not be observable by the page.
    inline bool isHiddenByVisibilityAdjustment() const;
    inline void setIsHiddenByVisibilityAdjustment();

    inline bool autoRevealsWhenFound() const;
    inline void setAutoRevealsWhenFound();

    inline bool hasAttrContent() const;
    inline void setHasAttrContent();

    inline std::optional<size_t> usedPositionOptionIndex() const;
    inline void setUsedPositionOptionIndex(std::optional<size_t>);

    inline void setOverrideBlendMode(std::optional<BlendMode>);

    NODELETE inline bool effectiveInert() const;
    NODELETE bool effectiveInertOutOfLine() const;
    inline void setEffectiveInert(bool);

#if ENABLE(SMART_IMAGE_RESIZER)
    inline bool isAffectedBySmartImageResizer() const;
    inline void setIsAffectedBySmartImageResizer(bool);
#endif

#if ENABLE(ADAPTIVE_DARK_MODE)
    inline AppleColorFilterOverride appleColorFilterOverride() const;
    inline void setAppleColorFilterOverride(AppleColorFilterOverride);
#endif

    inline bool isEffectivelyTransparent() const; // This or any ancestor has opacity 0.
    inline void setIsEffectivelyTransparent(bool);

    inline bool effectiveWrapInsideAvoid() const; // This box or any ancestor has wrap-inside: avoid.
    inline void setEffectiveWrapInsideAvoid(bool);

    // No setter. Set via `ComputedStyleProperties::setDisplay()`.
    inline constexpr Display originalDisplay() const;

    // Sets the value of `display`, but leaves the value of `originalDisplay` unchanged.
    inline void setDisplayMaintainingOriginalDisplay(Display);

    inline StyleAppearance usedAppearance() const;
    inline void setUsedAppearance(StyleAppearance);

    inline void setOverrideBackgroundColor(std::optional<Color>&&);

    inline void setUsedUserSelect(UserSelect);

    inline UserSelect usedUserSelectIgnoringEffectivelyInert() const;

    // usedContentVisibility will return ContentVisibility::Hidden in a content-visibility: hidden subtree (overriding
    // content-visibility: auto at all times), ContentVisibility::Auto in a content-visibility: auto subtree (when the
    // content is not user relevant and thus skipped), and ContentVisibility::Visible otherwise.
    inline ContentVisibility usedContentVisibility() const;
    inline void setUsedContentVisibility(ContentVisibility);

    // 'touch-action' behavior depends on values in ancestors. We use an additional inherited property to implement that.
    inline TouchAction usedTouchAction() const;
    inline void setUsedTouchAction(TouchAction);

    inline ZIndex usedZIndex() const;
    inline void setUsedZIndex(ZIndex);

#if HAVE(CORE_MATERIAL)
    inline AppleVisualEffect usedAppleVisualEffectForSubtree() const;
    inline void setUsedAppleVisualEffectForSubtree(AppleVisualEffect);
#endif

    // MARK: - Text Autosizing

    NODELETE AutosizeStatus autosizeStatus() const;
    NODELETE void setAutosizeStatus(AutosizeStatus);

    // MARK: - Pseudo element/style

    inline std::optional<PseudoElementType> pseudoElementType() const;
    // True for the ::marker style itself and for the styles its content renderers inherit from it.
    inline bool isListMarkerStyle() const;
    const AtomString& pseudoElementNameArgument() const LIFETIME_BOUND;

    NODELETE std::optional<PseudoElementIdentifier> pseudoElementIdentifier() const;
    void setPseudoElementIdentifier(std::optional<PseudoElementIdentifier>&&);

    inline bool hasAnyPublicPseudoStyles() const;
    inline bool hasPseudoStyle(PseudoElementType) const;
    inline EnumSet<PseudoElementType> highlightPseudoElementTypes() const;
    inline void setHasPseudoStyles(EnumSet<PseudoElementType>, PseudoElementBoxGeneration);
    inline PseudoElementBoxGeneration pseudoElementBoxGeneration() const;

    NODELETE Style::ComputedStyle* pseudoElementStyle(const PseudoElementIdentifier&) const;
    Style::ComputedStyle* addPseudoElementStyle(std::unique_ptr<Style::ComputedStyle>);

    bool hasPseudoElementStyles() const { return !m_pseudoElementStyles.isEmpty(); }
    const PseudoElementStyles& pseudoElementStyles() const LIFETIME_BOUND { return m_pseudoElementStyles; }

    // MARK: - Custom properties

    inline const CustomPropertyData& inheritedCustomProperties() const LIFETIME_BOUND;
    inline const CustomPropertyData& nonInheritedCustomProperties() const LIFETIME_BOUND;
    const CustomProperty* customPropertyValue(const AtomString&) const;
    void setCustomPropertyValue(Ref<const CustomProperty>&&, bool isInherited);
    bool customPropertyValueEqual(const ComputedStyleBase&, const AtomString&) const;
    bool customPropertiesEqual(const ComputedStyleBase&) const;
    void deduplicateCustomProperties(const ComputedStyleBase&);

    // MARK: - Custom paint

    void addCustomPaintWatchProperty(const AtomString&);

    // MARK: - Zoom

    inline bool useSVGZoomRulesForLength() const;

    // All effective border widths are zero, or all padding edges are known zeros. These hold for any zoom
    // and device scale factor, so UsedStyle can skip evaluating them.
    inline bool hasZeroEffectiveBorderWidths() const;
    inline bool hasZeroPadding() const;
    inline void setUseSVGZoomRulesForLength(bool);

    inline float usedZoom() const;
    inline bool setUsedZoom(float);

    void setZoomFromAnimation(Zoom);

    inline ZoomFactor usedZoomForLength() const;

    // MARK: - Fonts

    inline const FontCascade& fontCascade() const;
    NODELETE const FontCascade& fontCascadeOutOfLine() const;
    WEBCORE_EXPORT FontCascade& mutableFontCascadeWithoutUpdate();
    void setFontCascade(FontCascade&&);

    NODELETE WEBCORE_EXPORT const FontCascadeDescription& fontDescription() const;
    WEBCORE_EXPORT FontCascadeDescription& mutableFontDescriptionWithoutUpdate();
    WEBCORE_EXPORT void setFontDescription(FontCascadeDescription&&);
    bool setFontDescriptionWithoutUpdate(FontCascadeDescription&&);

    WEBCORE_EXPORT const Font& primaryFont() const LIFETIME_BOUND;
    WEBCORE_EXPORT const FontMetrics& metricsOfPrimaryFont() const LIFETIME_BOUND;
    NODELETE std::pair<FontOrientation, NonCJKGlyphOrientation> fontAndGlyphOrientation() const;
    NODELETE float usedFontSize() const;
    inline WebkitLocale usedLocale() const;

    NODELETE const LineHeight& textAutosizingAdjustedLineHeight() const;
    void setTextAutosizingAdjustedLineHeight(LineHeight&&);
    void setLineHeightFromAnimation(LineHeight&&);

    void setLetterSpacingFromAnimation(LetterSpacing&&);
    void setWordSpacingFromAnimation(WordSpacing&&);

    void synchronizeLetterSpacingWithFontCascade();
    void synchronizeLetterSpacingWithFontCascadeWithoutUpdate();
    void synchronizeWordSpacingWithFontCascade();
    void synchronizeWordSpacingWithFontCascadeWithoutUpdate();

    inline float usedLetterSpacing() const;
    inline float usedWordSpacing() const;

    // MARK: - Used Counter Directives

    NODELETE const CounterDirectiveMap& usedCounterDirectives() const;
    void updateUsedCounterIncrementDirectives();
    void updateUsedCounterResetDirectives();
    void updateUsedCounterSetDirectives();

    // MARK: - Writing Modes

    // FIXME: Rename to something that doesn't conflict with a property name.
    // Aggregates `writing-mode`, `direction` and `text-orientation`.
    WritingMode writingMode() const
    {
        return m_inheritedFlags.writingMode;
    }

    // MARK: - Aggregates

    inline Animations& ensureAnimations() LIFETIME_BOUND;
    inline BackgroundLayers& ensureBackgroundLayers() LIFETIME_BOUND;
    inline MaskLayers& ensureMaskLayers() LIFETIME_BOUND;
    inline Transitions& ensureTransitions() LIFETIME_BOUND;
    inline ScrollTimelines& ensureScrollTimelines() LIFETIME_BOUND;
    inline ViewTimelines& ensureViewTimelines() LIFETIME_BOUND;
    inline TimelineTriggers& ensureTimelineTriggers() LIFETIME_BOUND;

    inline const BorderData& border() const LIFETIME_BOUND;
    inline const BorderValue& borderBottom() const LIFETIME_BOUND;
    inline const BorderValue& borderLeft() const LIFETIME_BOUND;
    inline const BorderValue& borderRight() const LIFETIME_BOUND;
    inline const BorderValue& borderTop() const LIFETIME_BOUND;
    inline const BorderValue& columnRule() const LIFETIME_BOUND;
    inline const OutlineValue& outline() const LIFETIME_BOUND;
    inline const Animations& animations() const LIFETIME_BOUND;
    inline const BackgroundLayers& backgroundLayers() const LIFETIME_BOUND;
    inline const BorderImage& borderImage() const LIFETIME_BOUND;
    inline const BorderRadius& borderRadii() const LIFETIME_BOUND;
    inline const InsetBox& insetBox() const LIFETIME_BOUND;
    inline const MarginBox& marginBox() const LIFETIME_BOUND;
    inline const MaskBorder& maskBorder() const LIFETIME_BOUND;
    inline const MaskLayers& maskLayers() const LIFETIME_BOUND;
    inline const PaddingBox& paddingBox() const LIFETIME_BOUND;
    inline const PerspectiveOrigin& perspectiveOrigin() const LIFETIME_BOUND;
    inline const ScrollMarginBox& scrollMarginBox() const LIFETIME_BOUND;
    inline const ScrollPaddingBox& scrollPaddingBox() const LIFETIME_BOUND;
    inline const ScrollTimelines& scrollTimelines() const LIFETIME_BOUND;
    inline const TimelineTriggers& timelineTriggers() const LIFETIME_BOUND;
    inline const TransformOrigin& transformOrigin() const LIFETIME_BOUND;
    inline const Transitions& transitions() const LIFETIME_BOUND;
    inline const ViewTimelines& viewTimelines() const LIFETIME_BOUND;

    inline void setBackgroundLayers(BackgroundLayers&&);
    inline void setBorderImage(BorderImage&&);
    inline void setBorderRadius(BorderRadiusValue&&);
    inline void setBorderTop(BorderValue&&);
    inline void setBorderRight(BorderValue&&);
    inline void setBorderBottom(BorderValue&&);
    inline void setBorderLeft(BorderValue&&);
    inline void setInsetBox(InsetBox&&);
    inline void setMarginBox(MarginBox&&);
    inline void setMaskBorder(MaskBorder&&);
    inline void setMaskLayers(MaskLayers&&);
    inline void setPaddingBox(PaddingBox&&);
    inline void setPerspectiveOrigin(PerspectiveOrigin&&);
    inline void setTransformOrigin(TransformOrigin&&);

    inline bool hasLegacyLineClamp() const;

    // The getters return the override color if set, otherwise they return the original color.
    inline WebCore::Color usedColor() const;
    inline WebCore::Color usedVisitedLinkColor() const;
    inline void setOverrideColor(std::optional<WebCore::Color>);
    inline void setOverrideVisitedLinkColor(std::optional<WebCore::Color>);

    // MARK: - Properties/descriptors that are not yet generated

    // `cursor`
    inline CursorType cursorType() const;

    // `@page size`
    inline const PageSize& pageSize() const LIFETIME_BOUND;
    inline void setPageSize(PageSize&&);

    // `@page page-orientation`
    inline PageOrientation pageOrientation() const;
    inline void setPageOrientation(PageOrientation);

    static constexpr auto PseudoElementTypeBits = 5;
    static constexpr auto PublicPseudoIDBits = 19;
    static constexpr auto TextTransformBits = 6;
    static constexpr auto TextDecorationLineBits = 5;

    struct NonInheritedFlags {
        bool operator==(const NonInheritedFlags&) const = default;

        inline void copyNonInheritedFrom(const NonInheritedFlags&);

        inline bool hasAnyPublicPseudoStyles() const;
        bool hasPseudoStyle(PseudoElementType) const;
        void setHasPseudoStyles(EnumSet<PseudoElementType>, PseudoElementBoxGeneration);

#if !LOG_DISABLED
        void dumpDifferences(TextStream&, const NonInheritedFlags&) const;
#endif

        // If you add more style bits here, update ComputedStyleBase::NonInheritedFlags::copyNonInheritedFrom().
        PREFERRED_TYPE(Style::DisplayType) unsigned display : 5;
        PREFERRED_TYPE(Style::DisplayType) unsigned originalDisplay : 5;
        PREFERRED_TYPE(Overflow) unsigned overflowX : 3;
        PREFERRED_TYPE(Overflow) unsigned overflowY : 3;
        PREFERRED_TYPE(PositionType) unsigned position : 3;
        PREFERRED_TYPE(Float) unsigned floating : 3;
        PREFERRED_TYPE(Clear) unsigned clear : 3;
        PREFERRED_TYPE(BoxSizing) unsigned boxSizing : 1;
        PREFERRED_TYPE(UnicodeBidi) unsigned unicodeBidi : 3;
        unsigned textDecorationLine : TextDecorationLineBits; // Text decorations defined *only* by this element. PREFERRED_TYPE elided to avoid header inclusion.

        PREFERRED_TYPE(bool) unsigned usesViewportUnits : 1;
        PREFERRED_TYPE(bool) unsigned isContainerDependent : 1;
        PREFERRED_TYPE(bool) unsigned useTreeCountingFunctions : 1;
        PREFERRED_TYPE(bool) unsigned hasExplicitlyInheritedProperties : 1; // Explicitly inherits a non-inherited property.
        PREFERRED_TYPE(bool) unsigned hasAuthorHighlightColors : 1; // Highlight pseudo-element color or background-color comes from the author origin.
        PREFERRED_TYPE(bool) unsigned disallowsFastPathInheritance : 1;
        PREFERRED_TYPE(bool) unsigned hasZeroEffectiveBorderWidths : 1; // Maintained by the border setters.
        PREFERRED_TYPE(bool) unsigned hasZeroPadding : 1; // Maintained by the padding setters.
        PREFERRED_TYPE(BorderRadiusPercentageBasis) unsigned borderRadiusPercentageBasis : 1;

        // Non-property related state bits. These do not get copied by copyNonInheritedFrom().
        PREFERRED_TYPE(bool) unsigned firstChildState : 1;
        PREFERRED_TYPE(bool) unsigned lastChildState : 1;
        PREFERRED_TYPE(bool) unsigned isLink : 1;
        PREFERRED_TYPE(PseudoElementType) unsigned pseudoElementType : PseudoElementTypeBits;
        unsigned pseudoBits : PublicPseudoIDBits;
        PREFERRED_TYPE(PseudoElementBoxGeneration) unsigned pseudoElementBoxGeneration : 1;
        PREFERRED_TYPE(bool) unsigned useSVGZoomRulesForLength : 1;
    };

    struct InheritedFlags {
        bool operator==(const InheritedFlags&) const = default;

#if !LOG_DISABLED
        void dumpDifferences(TextStream&, const InheritedFlags&) const;
#endif

        // Writing Mode = 8 bits (can be packed into 6 if needed)
        WritingMode writingMode;

        // Pay attention to field alignment here to make sure this stays compact.
        // See also static_assert in ComputedStyleBase::ComputedStyleBase(CreateDefaultStyleTag).

        // Text Formatting = 21 bits
        PREFERRED_TYPE(WhiteSpaceCollapse) unsigned char whiteSpaceCollapse : 3;
        PREFERRED_TYPE(TextWrapMode) unsigned char textWrapMode : 1;
        PREFERRED_TYPE(TextAlign) unsigned char textAlign : 4;
        PREFERRED_TYPE(TextWrapStyle) unsigned char textWrapStyle : 2;
        unsigned char textTransform : TextTransformBits; // PREFERRED_TYPE elided to avoid header inclusion.
        unsigned char textDecorationLineInEffect : TextDecorationLineBits; // PREFERRED_TYPE elided to avoid header inclusion.

        // Zoom = 1 bit
        PREFERRED_TYPE(bool) unsigned char isZoomed : 1;

        // Cursors and Visibility = 13 bits
        PREFERRED_TYPE(PointerEvents) unsigned char pointerEvents : 4;
        PREFERRED_TYPE(Visibility) unsigned char visibility : 2;
        PREFERRED_TYPE(CursorType) unsigned char cursorType : 6;
#if ENABLE(CURSOR_VISIBILITY)
        PREFERRED_TYPE(CursorVisibility) unsigned char cursorVisibility : 1;
#endif

        // Display Type-Specific = 5 bits
        PREFERRED_TYPE(ListStylePosition) unsigned char listStylePosition : 1;
        PREFERRED_TYPE(EmptyCell) unsigned char emptyCells : 1;
        PREFERRED_TYPE(BorderCollapse) unsigned char borderCollapse : 1;
        PREFERRED_TYPE(CaptionSide) unsigned char captionSide : 2;

        // -webkit- Stuff = 2 bits
        PREFERRED_TYPE(BoxDirection) unsigned char boxDirection : 1;
        PREFERRED_TYPE(WebCore::Order) unsigned char rtlOrdering : 1;

        // Color Stuff = 4 bits
        PREFERRED_TYPE(bool) unsigned char hasExplicitlySetColor : 1;
        PREFERRED_TYPE(PrintColorAdjust) unsigned char printColorAdjust : 1;
        PREFERRED_TYPE(InsideLink) unsigned char insideLink : 2;

        unsigned char autosizeStatus : 5;
        // Total = 59 bits (fits in 8 bytes)
    };

protected:
    WEBCORE_EXPORT bool computeHasZeroEffectiveBorderWidths() const;
    bool computeHasZeroPadding() const;
    void updateHasZeroEffectiveBorderWidths();
    void updateHasZeroPadding();

    friend class Adjuster;
    friend class ChangedAnimatablePropertiesFunctions;
    friend class DifferenceFunctions;

    ComputedStyleBase(ComputedStyleBase&&);

    ComputedStyleBase(CreateDefaultStyleTag);
    ComputedStyleBase(const ComputedStyleBase&, CloneTag);

    void swapData(ComputedStyleBase&);
    void cloneDataFrom(const ComputedStyleBase&);

    const NonInheritedFlags& nonInheritedFlags() const LIFETIME_BOUND { return m_nonInheritedFlags; }
    const NonInheritedData& nonInheritedData() const LIFETIME_BOUND { return m_nonInheritedData; }

    const InheritedFlags& inheritedFlags() const LIFETIME_BOUND { return m_inheritedFlags; }
    const InheritedData& inheritedData() const LIFETIME_BOUND { return m_inheritedData; }
    const InheritedRareData& inheritedRareData() const LIFETIME_BOUND { return m_inheritedRareData; }

    const SVGData& svgData() const LIFETIME_BOUND { return m_svgData; }

    // Non-inherited and inherited flags
    NonInheritedFlags m_nonInheritedFlags;
    InheritedFlags m_inheritedFlags;

    // Non-inherited data
    DataRef<NonInheritedData> m_nonInheritedData;

    // Inherited data
    DataRef<InheritedRareData> m_inheritedRareData;
    DataRef<InheritedData> m_inheritedData;

    // Non-inherited and inherited data specialized to SVG
    DataRef<SVGData> m_svgData;

    // Associated pseudo styles
    PseudoElementStyles m_pseudoElementStyles;

#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
    bool m_deletionHasBegun { false };
#endif
};

std::optional<PseudoElementType> pseudoElementType(const ComputedStyleBase&);

} // namespace Style
} // namespace WebCore
