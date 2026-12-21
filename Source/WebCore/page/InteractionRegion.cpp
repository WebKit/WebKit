/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "InteractionRegion.h"

#include "AXObjectCache.h"
#include "AccessibilityObject.h"
#include "BitmapImage.h"
#include "BorderShapePainter.h"
#include "ContainerNodeInlines.h"
#include "Document.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementInlines.h"
#include "ElementRuleCollector.h"
#include "FrameSnapshotting.h"
#include "GeometryUtilities.h"
#include "HTMLAnchorElement.h"
#include "HTMLAttachmentElement.h"
#include "HTMLButtonElement.h"
#include "HTMLFieldSetElement.h"
#include "HTMLFormControlElement.h"
#include "HTMLInputElement.h"
#include "HTMLLabelElement.h"
#include "HitTestResult.h"
#include "IntRectHash.h"
#include "LayoutShape.h"
#include "LegacyRenderSVGShape.h"
#include "LegacyRenderSVGShapeInlines.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "NativeImage.h"
#include "NodeList.h"
#include "Page.h"
#include "PathOperation.h"
#include "PlatformMouseEvent.h"
#include "PseudoClassChangeInvalidation.h"
#include "RenderAncestorIterator.h"
#include "RenderBoxInlines.h"
#include "RenderChildIterator.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderImage.h"
#include "RenderLayer.h"
#include "RenderLayerBacking.h"
#include "RenderObjectStyle.h"
#include "RenderVideo.h"
#include "SVGSVGElement.h"
#include "Settings.h"
#include "SimpleRange.h"
#include "SliderThumbElement.h"
#include "StyleImage.h"
#include "StyleResolver.h"
#include "TextIterator.h"
#include <wtf/Borrow.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/text/MakeString.h>
#include "FrameDestructionObserverInlines.h"

#if ENABLE(FORM_CONTROL_REFRESH)
#include "PathCG.h"
#include "RenderThemeCocoa.h"
#endif

namespace WebCore {

InteractionRegion::~InteractionRegion() = default;

class InteractionRegionPathCache {
public:
    NODELETE static InteractionRegionPathCache& singleton();

    std::optional<Path> get(const Image&, const IntRect&, ImageOrientation, const ImageRenditionOptions&);
    void add(const Image&, const IntRect&, ImageOrientation, const ImageRenditionOptions&, Path);

    void clear();

private:
    friend class NeverDestroyed<InteractionRegionPathCache>;

    InteractionRegionPathCache() = default;

    struct Entry {
        IntRect rect;
        ImageOrientation orientation;
        ImageRenditionOptions rendition;
        Path path;
    };

    WeakHashMap<const Image, Vector<Entry>> m_imageCache;
};

InteractionRegionPathCache& InteractionRegionPathCache::singleton()
{
    static NeverDestroyed<InteractionRegionPathCache> cache;
    return cache;
}

std::optional<Path> InteractionRegionPathCache::get(const Image& image, const IntRect& rect, ImageOrientation orientation, const ImageRenditionOptions& rendition)
{
    if (rect.isEmpty())
        return std::nullopt;

    auto iterator = m_imageCache.find(image);
    if (iterator == m_imageCache.end())
        return std::nullopt;

    for (auto& entry : borrow(iterator->value)) {
        if (entry.rect == rect && entry.orientation == orientation && entry.rendition == rendition)
            return entry.path;
    }
    return std::nullopt;
}

void InteractionRegionPathCache::add(const Image& image, const IntRect& rect, ImageOrientation orientation, const ImageRenditionOptions& rendition, Path path)
{
    if (rect.isEmpty())
        return;

    m_imageCache.ensure(image, [] {
        return Vector<Entry>();
    }).iterator->value.append({ rect, orientation, rendition, WTF::move(path) });
}

void InteractionRegionPathCache::clear()
{
    m_imageCache.clear();
}

void InteractionRegion::clearCache()
{
    InteractionRegionPathCache::singleton().clear();
}

NODELETE static bool hasInteractiveCursorType(Element& element)
{
    auto* renderer = element.renderer();
    auto* style = renderer ? &renderer->style() : nullptr;
    auto cursorType = style ? style->cursorType() : CursorType::Auto;

    if (cursorType == CursorType::Auto && element.enclosingLinkEventParentOrSelf())
        cursorType = CursorType::Pointer;

    return cursorType == CursorType::Move
        || cursorType == CursorType::Pointer
        || cursorType == CursorType::Text
        || cursorType == CursorType::VerticalText;
}

NODELETE static bool shouldAllowElement(const Element& element)
{
    if (is<HTMLFieldSetElement>(element))
        return false;

    if (auto* input = dynamicDowncast<HTMLInputElement>(element)) {
        if (input->isDisabledFormControl())
            return false;

        // Do not allow regions for the <input type='range'>, because we make one for the thumb.
        if (input->isRangeControl())
            return false;

        // Do not allow regions for the <input type='file'>, because we make one for the button.
        if (input->isFileUpload())
            return false;
    }

    return true;
}

static bool shouldAllowAccessibilityRoleAsPointerCursorReplacement(const Element& element)
{
    switch (AccessibilityObject::ariaRoleToWebCoreRole(element.attributeWithoutSynchronization(HTMLNames::roleAttr))) {
    case AccessibilityRole::Button:
    case AccessibilityRole::Checkbox:
    case AccessibilityRole::Link:
    case AccessibilityRole::ListBoxOption:
    case AccessibilityRole::MenuItem:
    case AccessibilityRole::MenuItemCheckbox:
    case AccessibilityRole::MenuItemRadio:
    case AccessibilityRole::PopUpButton:
    case AccessibilityRole::RadioButton:
    case AccessibilityRole::Slider:
    case AccessibilityRole::Switch:
    case AccessibilityRole::TextField:
    case AccessibilityRole::ToggleButton:
        return true;
    default:
        return false;
    }
}

static bool shouldAllowAccessibilityRoleAsButtonOrLinkReplacement(const Element& element)
{
    auto& role = element.attributeWithoutSynchronization(HTMLNames::roleAttr);
    if (role.isEmpty())
        return false;

    switch (AccessibilityObject::ariaRoleToWebCoreRole(role)) {
    case AccessibilityRole::Button:
    case AccessibilityRole::Link:
        return true;
    default:
        return false;
    }
}

static Ref<Element> interactiveElementForRegion(Element& element, const RenderObject& styleRenderer)
{
    bool isLabelable = [&] {
        RefPtr htmlElement = dynamicDowncast<HTMLElement>(element);
        return htmlElement && htmlElement->isLabelable();
    }();
    // Content that paints its own box keeps its own region inside an ARIA button or link.
    bool canMatchOnRole = !styleRenderer.hasVisibleBoxDecorations();
    for (RefPtr<ContainerNode> node = &element; node; node = node->parentInComposedTree()) {
        RefPtr ancestor = dynamicDowncast<Element>(node);
        if (!ancestor)
            continue;
        bool matchedButton = is<HTMLButtonElement>(*ancestor);
        RefPtr label = dynamicDowncast<HTMLLabelElement>(*ancestor);
        bool matchedLabel = label && (isLabelable || hasInteractiveCursorType(*label) || label->control());
        bool matchedLink = ancestor->isLink();
        if (matchedButton || matchedLabel || matchedLink || (canMatchOnRole && shouldAllowAccessibilityRoleAsButtonOrLinkReplacement(*ancestor)))
            return ancestor.releaseNonNull();
    }
    return element;
}

static bool elementMatchesHoverRules(Element& element)
{
    bool foundHoverRules = false;
    bool initialValue = element.isUserActionElement() && element.document().userActionElements().isHovered(element);

    for (auto key : Style::makePseudoClassInvalidationKeys(CSSSelector::PseudoClass::Hover, element)) {
        auto& ruleSets = element.styleResolver().ruleSets();
        auto* invalidationRuleSets = ruleSets.pseudoClassInvalidationRuleSets(key);
        if (!invalidationRuleSets)
            continue;

        for (auto& invalidationRuleSet : borrow(*invalidationRuleSets)) {
            element.document().userActionElements().setHovered(element, invalidationRuleSet.isNegation == Style::IsNegation::No);
            Ref ruleSet = *invalidationRuleSet.ruleSet;
            Style::ElementRuleCollector ruleCollector(element, ruleSet, nullptr, SelectorChecker::Mode::StyleInvalidation);
            if (ruleCollector.matchesAnyAuthorRules()) {
                foundHoverRules = true;
                break;
            }
        }

        if (foundHoverRules)
            break;
    }

    element.document().userActionElements().setHovered(element, initialValue);
    return foundHoverRules;
}

static bool shouldAllowNonInteractiveCursorForElement(const Element& element)
{
#if ENABLE(ATTACHMENT_ELEMENT)
    if (is<HTMLAttachmentElement>(element))
        return true;
#endif

    if (RefPtr textElement = dynamicDowncast<HTMLTextFormControlElement>(element))
        return !textElement->focused() || !textElement->lastChangeWasUserEdit() || textElement->value()->isEmpty();

    if (is<HTMLFormControlElement>(element))
        return true;

    if (is<SliderThumbElement>(element))
        return true;

    if (is<HTMLAnchorElement>(element))
        return true;

    if (shouldAllowAccessibilityRoleAsPointerCursorReplacement(element))
        return true;

    return false;
}

NODELETE static bool shouldGetOcclusion(const RenderElement& renderer)
{
    if (auto* renderLayerModelObject = dynamicDowncast<RenderBox>(renderer)) {
        if (renderLayerModelObject->hasLayer() && renderLayerModelObject->layer()->isComposited())
            return false;
    }

    if (auto specifiedZIndexValue = renderer.style().specifiedZIndex().tryValue(); specifiedZIndexValue && *specifiedZIndexValue > 0)
        return true;

    if (renderer.isFixedPositioned())
        return true;

    return false;
}

static bool hasTransparentBoxDecorations(const Style::ComputedStyle& style)
{
    return !style.hasBackground()
        && !style.hasOutline()
        && style.boxShadow().isNone()
        && style.clipPath().isNone()
        // No visible borders or borders that do not create a complete box.
        && (!style.border().hasVisibleBorder()
            || !(Style::effectiveBorderWidths(style).top() && Style::effectiveBorderWidths(style).right() && Style::effectiveBorderWidths(style).bottom() && Style::effectiveBorderWidths(style).left()));
}

static bool hasTransparentContainerStyle(const Style::ComputedStyle& style)
{
    return hasTransparentBoxDecorations(style) && !style.hasExplicitlySetBorderRadius();
}

static bool canTweakShapeForStyle(const Style::ComputedStyle& style)
{
    if (!hasTransparentContainerStyle(style))
        return false;

    switch (style.usedAppearance()) {
    case StyleAppearance::TextField:
    case StyleAppearance::TextArea:
        return false;
    default:
        return true;
    }
}

static bool colorIsChallengingToHighlight(const Color& color)
{
    constexpr double luminanceThreshold = 0.01;

    return color.isValid()
        && ((color.luminance() < luminanceThreshold || std::abs(color.luminance() - 1) < luminanceThreshold));
}

static bool styleIsChallengingToHighlight(const Style::ComputedStyle& style)
{
    auto color = (style.fill().isNone() ? style.stroke() : style.fill()).tryColor();
    if (!color)
        return false;

    Style::ColorResolver colorResolver { style };
    return colorIsChallengingToHighlight(colorResolver.colorResolvingCurrentColor(*color));
}

static bool fillsContainer(const RenderBox& box, const RenderBox& container)
{
    return box.container() == &container && box.borderBoxRectInContainer() == container.borderBoxRect();
}

static CheckedPtr<const RenderBox> backgroundPaintedBySibling(const RenderElement& renderer, float maximumArea)
{
    CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
    if (!box)
        return nullptr;

    FloatSize size = box->borderBoxSize();
    if (size.area() > maximumArea)
        return nullptr;

    CheckedPtr parent = dynamicDowncast<RenderBox>(box->parent());
    if (!parent || !fillsContainer(*box, *parent))
        return nullptr;

    for (CheckedRef sibling : childrenOfType<RenderBox>(*parent)) {
        if (sibling.ptr() == box.get())
            continue;

        CheckedPtr<const RenderBox> container = parent;
        for (CheckedPtr candidate = sibling.ptr(); candidate && fillsContainer(*candidate, *container); candidate = childrenOfType<RenderBox>(*candidate).first()) {
            // The region takes the background's border shape, which a clip-path would not match.
            if (!candidate->style().clipPath().isNone())
                break;

            if (candidate->hasVisibleBoxDecorations()
                && candidate->usedPointerEvents() == PointerEvents::None
                && candidate->usedStyle().visibility() == UsedVisibility::Visible
                && !candidate->style().isEffectivelyTransparent())
                return candidate;
            container = candidate;
        }
    }

    return nullptr;
}

static bool guardedChildHasRegionInOwnLayer(const Element& container, Element& child, float maximumInteractionArea)
{
    CheckedPtr box = dynamicDowncast<RenderBox>(child.renderer());
    CheckedPtr layer = box ? box->layer() : nullptr;
    if (!layer || !layer->isComposited() || layer->backing()->paintsIntoCompositedAncestor())
        return false;

    // The child's own box must add a region. It doesn't if it's an <svg>, an iframe or a plugin, or if it can't be hit.
    if (box->isRenderOrLegacyRenderSVGRoot() || box->isRenderWidget() || !box->visibleToHitTesting())
        return false;

    // The region must belong to the container instead of the child itself.
    if (interactiveElementForRegion(child, *box).ptr() != &container)
        return false;

    FloatSize size = box->borderBoxSize();
    return !size.isEmpty() && size.area() <= maximumInteractionArea;
}

enum class GuardContainerStatus : uint8_t {
    No,
    Yes,
    YesWithCompositedContent,
};

struct GuardContainer {
    GuardContainerStatus status { GuardContainerStatus::No };
    // Set, with the status No, when a sibling paints the container's background, which then shapes the region.
    CheckedPtr<const RenderBox> siblingBackground { };
};

static GuardContainer guardContainerStatus(const Element& element, const RenderElement& renderer, float maximumInteractionArea)
{
    if (!is<HTMLButtonElement>(element) && !element.isLink())
        return { };

    RefPtr child = element.firstElementChild();
    if (!child || child != element.lastElementChild())
        return { };

    CheckedRef style = renderer.style();
    if (!hasTransparentContainerStyle(style)) {
        if (!hasTransparentBoxDecorations(style) || renderer.usedStyle().hasBorderRadius())
            return { };

        CheckedPtr childRenderer = child->renderer();
        if (!childRenderer || hasTransparentBoxDecorations(protect(childRenderer->style())))
            return { };
    }

    // A guard container lets its child shape the region, unless a sibling already paints its background.
    if (CheckedPtr siblingBackground = backgroundPaintedBySibling(renderer, maximumInteractionArea))
        return { GuardContainerStatus::No, WTF::move(siblingBackground) };

    if (guardedChildHasRegionInOwnLayer(element, *child, maximumInteractionArea))
        return { GuardContainerStatus::YesWithCompositedContent };

    return { GuardContainerStatus::Yes };
}

static FloatSize boundingSize(const RenderObject& renderer, const std::optional<AffineTransform>& transform)
{
    Vector<LayoutRect> rects;
    renderer.boundingRects(rects, LayoutPoint());

    if (!rects.size())
        return FloatSize();

    FloatSize size = unionRect(rects).size();
    if (transform)
        size.scale(transform->xScale(), transform->yScale());

    return size;
}

static LayoutRect imagePaintRect(const RenderImage& renderImage)
{
    if (!renderImage.imageNaturalDimensions().hasUsableAspectRatio())
        return renderImage.contentBoxRect();

    return renderImage.computePaintRectForObjectViewBox(renderImage.replacedContentRect());
}

static FloatRect iconImageRect(const RenderImage& renderImage, const std::optional<AffineTransform>& transform)
{
    FloatRect rect = imagePaintRect(renderImage);
    if (!transform)
        return rect;

    FloatSize borderBoxSize = renderImage.borderBoxSize();
    if (transform->a() < 0)
        rect.setX(borderBoxSize.width() - rect.maxX());
    if (transform->d() < 0)
        rect.setY(borderBoxSize.height() - rect.maxY());
    rect.scale(transform->xScale(), transform->yScale());
    return rect;
}

static bool cachedImageIsPhoto(const CachedImage& cachedImage)
{
    if (cachedImage.errorOccurred())
        return false;

    RefPtr bitmapImage = dynamicDowncast<BitmapImage>(cachedImage.image());
    if (!bitmapImage)
        return false;

    RefPtr nativeImage = bitmapImage->nativeImage();
    if (!nativeImage)
        return false;

    return !nativeImage->hasAlpha();
}

static RefPtr<Image> findIconImage(const RenderObject& renderer)
{
    if (const auto& renderImage = dynamicDowncast<RenderImage>(renderer)) {
        if (!renderImage->cachedImage() || renderImage->cachedImage()->errorOccurred() || !renderImage->styleImage())
            return nullptr;

        auto paintRect = snappedIntRect(imagePaintRect(*renderImage));
        if (paintRect.isEmpty() || !enclosingIntRect(renderImage->contentBoxRect()).contains(paintRect))
            return nullptr;

        RefPtr image = protect(*renderImage->cachedImage())->image();
        if (!image)
            return nullptr;

        if (image->isSVGImage())
            return image;

        RefPtr bitmapImage = dynamicDowncast<BitmapImage>(*image);
        if (!bitmapImage)
            return nullptr;

        RefPtr nativeImage = bitmapImage->nativeImage();
        if (!nativeImage)
            return nullptr;

        if (nativeImage->hasAlpha())
            return image;
    }

    return nullptr;
}

static std::optional<std::pair<Ref<SVGSVGElement>, Ref<SVGGraphicsElement>>> findSVGClipElements(const RenderObject& renderer)
{
    if (const auto& renderShape = dynamicDowncast<LegacyRenderSVGShape>(renderer)) {
        Ref shapeElement = renderShape->graphicsElement();
        if (RefPtr owner = shapeElement->ownerSVGElement())
            return std::make_pair(Ref { *owner }, shapeElement.copyRef());
    }

    return std::nullopt;
}

static RefPtr<Element> hostElementForGeneratedText(const RenderObject& renderer)
{
    if (!renderer.isRenderText())
        return nullptr;

    CheckedPtr ancestor = renderer.firstNonAnonymousAncestor();
    if (!ancestor || !ancestor->isPseudoElement())
        return nullptr;
    return ancestor->generatingElement();
}

#if ENABLE(INTERACTION_REGION_TEXT_CONTENT)
static String interactionRegionTextContentForNode(Node& node)
{
    if (auto nodeRange = makeRangeSelectingNode(node))
        return plainText(*nodeRange);
    return { };
}
#endif

std::optional<RenderedInteractionRegion> interactionRegionForRenderedRegion(const RenderObject& regionRenderer, const FloatRect& bounds, const FloatSize& clipOffset, const std::optional<AffineTransform>& transform)
{
    if (bounds.isEmpty())
        return std::nullopt;

    RefPtr regionNode = regionRenderer.node();

    // The decorations and the other properties read below aren't inherited. Text reads them from its parent.
    CheckedRef<const RenderObject> styleRenderer = regionRenderer.isRenderText() ? *regionRenderer.parent() : regionRenderer;

    RefPtr originalElement = dynamicDowncast<Element>(regionNode);
    if (originalElement && originalElement->isPseudoElement())
        return std::nullopt;

    RefPtr matchedElement = originalElement;
    if (!regionNode) {
        if (styleRenderer->style().isEffectivelyTransparent())
            return std::nullopt;
        matchedElement = hostElementForGeneratedText(regionRenderer);
    } else if (!matchedElement)
        matchedElement = regionNode->parentElement();
    if (!matchedElement)
        return std::nullopt;

    matchedElement = interactiveElementForRegion(*matchedElement, styleRenderer.get());

    if (!shouldAllowElement(*matchedElement))
        return std::nullopt;

    if (!matchedElement->renderer())
        return std::nullopt;
    CheckedRef renderer = *matchedElement->renderer();

    if (renderer->usedPointerEvents() == PointerEvents::None)
        return std::nullopt;

    if (renderer->style().isEffectivelyTransparent())
        return std::nullopt;

    bool isOriginalMatch = matchedElement == originalElement;

    // FIXME: Consider also allowing elements that only receive touch events.
    bool hasListener = renderer->style().eventListenerRegionTypes().contains(EventListenerRegionType::MouseClick);
    bool hasPointer = hasInteractiveCursorType(*matchedElement) || shouldAllowNonInteractiveCursorForElement(*matchedElement);

    RefPtr frame = regionRenderer.document().frame();
    if (!frame)
        return std::nullopt;
    RefPtr mainFrameView = protect(frame->mainFrame())->virtualView();
    if (!mainFrameView)
        return std::nullopt;

    auto viewportSize = [&] -> FloatSize {
        if (RefPtr localMainFrameView = dynamicDowncast<LocalFrameView>(*mainFrameView))
            return localMainFrameView->baseLayoutViewportSize();
        return mainFrameView->layoutViewportRect().size();
    }();
    if (viewportSize.isEmpty())
        return std::nullopt;

    auto viewportArea = viewportSize.area();
    auto maximumInteractionArea = viewportArea / 3;
    bool isTooBigForInteraction = bounds.area() > maximumInteractionArea;
    bool isTooBigForOcclusion = bounds.area() > viewportArea * 3;

    auto nodeIdentifier = matchedElement->nodeIdentifier();

    if (!hasPointer) {
        if (RefPtr labelElement = dynamicDowncast<HTMLLabelElement>(matchedElement)) {
            // Could be a `<label for="...">` or a label with a descendant.
            // In cases where both elements get a region we want to group them by the same `nodeIdentifier`.
            auto associatedElement = labelElement->control();
            if (associatedElement && !associatedElement->isDisabledFormControl()) {
                hasPointer = true;
                nodeIdentifier = associatedElement->nodeIdentifier();
            }
        }
    }

    bool detectedHoverRules = false;
    if (!hasPointer) {
        // The hover check can be expensive (it may end up doing selector matching), so we only run it on some elements.
        bool hasVisibleBoxDecorations = renderer->hasVisibleBoxDecorations();
        bool nonScrollable = [&] {
            CheckedPtr box = dynamicDowncast<RenderBox>(renderer.get());
            return !box || (!box->hasScrollableOverflowX() && !box->hasScrollableOverflowY());
        }();
        if (hasVisibleBoxDecorations && nonScrollable)
            detectedHoverRules = elementMatchesHoverRules(*matchedElement);
    }

    if (!hasListener || !(hasPointer || detectedHoverRules) || isTooBigForInteraction) {
        if (isOriginalMatch && shouldGetOcclusion(renderer.get()) && !isTooBigForOcclusion) {
            return RenderedInteractionRegion { {
                InteractionRegion::Type::Occlusion,
                nodeIdentifier,
                bounds
            } };
        }

        return std::nullopt;
    }

    bool isInlineNonBlock = renderer->isInline() && !renderer->isBlockLevelReplacedOrAtomicInline();
    bool isPhoto = false;

    float minimumContentHintArea = 200 * 200;
    bool needsContentHint = bounds.area() > minimumContentHintArea;
    if (needsContentHint) {
        if (CheckedPtr renderImage = dynamicDowncast<RenderImage>(regionRenderer)) {
            isPhoto = [&]() -> bool {
#if ENABLE(VIDEO)
                if (is<RenderVideo>(renderImage))
                    return true;
#endif
                if (!renderImage->cachedImage())
                    return false;

                return cachedImageIsPhoto(protect(*renderImage->cachedImage()));
            }();
        } else if (auto& backgroundLayers = styleRenderer->style().backgroundLayers(); Style::hasImageInAnyLayer(backgroundLayers)) {
            isPhoto = [&]() -> bool {
                RefPtr backgroundImage = backgroundLayers.usedFirst().image().tryStyleImage();
                if (!backgroundImage || !backgroundImage->cachedImage())
                    return false;

                return cachedImageIsPhoto(protect(*backgroundImage->cachedImage()));
            }();
        }
    }

    auto guardContainer = guardContainerStatus(*matchedElement, renderer.get(), maximumInteractionArea);
    bool matchedElementIsGuardContainer = guardContainer.status != GuardContainerStatus::No;

    if (isOriginalMatch && matchedElementIsGuardContainer) {
        return RenderedInteractionRegion {
            .region = {
                InteractionRegion::Type::Guard,
                nodeIdentifier,
                bounds
            },
            .guardsCompositedContent = guardContainer.status == GuardContainerStatus::YesWithCompositedContent
        };
    }

    // The parent will get its own InteractionRegion.
    if (!isOriginalMatch && !matchedElementIsGuardContainer && !isPhoto && !isInlineNonBlock && !renderer->style().display().isTableOrTablePart())
        return std::nullopt;

    // FIXME: Consider allowing rotation / skew - rdar://127499446.
    bool hasRotationOrShear = false;
    if (transform)
        hasRotationOrShear = transform->isRotateOrShear();

    RefPtr<Image> iconImage;
    std::optional<std::pair<Ref<SVGSVGElement>, Ref<SVGGraphicsElement>>> svgClipElements;
    if (!hasRotationOrShear && !needsContentHint)
        iconImage = findIconImage(regionRenderer);
    if (!hasRotationOrShear && !iconImage)
        svgClipElements = findSVGClipElements(regionRenderer);

    auto rect = bounds;
    float cornerRadius = 0;
    OptionSet<InteractionRegion::CornerMask> maskedCorners { };
    std::optional<Path> clipPath;
    bool shapeIsInset = false;

    CheckedPtr<const RenderBox> backgroundBox = isOriginalMatch ? guardContainer.siblingBackground.get() : nullptr;
    CheckedRef style = styleRenderer->style();
    CheckedPtr<const RenderBox> regionRendererBox;

    if (auto basicShapePath = style->clipPath().tryBasicShape(); !hasRotationOrShear && originalElement && basicShapePath) {
        auto size = boundingSize(regionRenderer, transform);
        auto path = Style::tryPath(*basicShapePath, TransformOperationData(FloatRect(FloatPoint(), size)), style->usedZoomForLength());

        if (path && !clipOffset.isZero())
            path->translate(clipOffset);

        clipPath = path;
    } else if (iconImage && originalElement) {
        CheckedRef renderImage = downcast<RenderImage>(regionRenderer);
        auto imageRect = snappedIntRect(LayoutRect(iconImageRect(renderImage, transform)));
        Ref styleImage = *renderImage->styleImage();
        auto orientation = renderImage->imageOrientation();
        auto rendition = styleImage->renditionOptionsForRenderer(renderImage);
        auto generateAndCachePath = [&] {
            Ref shape = LayoutShape::createRasterShape(styleImage, renderImage, 0, imageRect, imageRect, WritingMode(), 0, renderImage->concreteObjectSizeForInteractionRegion());
            LayoutShape::DisplayPaths paths;
            shape->buildDisplayPaths(paths);
            auto path = paths.shape;
            InteractionRegionPathCache::singleton().add(*iconImage.get(), imageRect, orientation, rendition, path);
            return path;
        };
        auto cachedPath = InteractionRegionPathCache::singleton().get(*iconImage.get(), imageRect, orientation, rendition);
        auto path = cachedPath ? *cachedPath : generateAndCachePath();

        if (!clipOffset.isZero())
            path.translate(clipOffset);

        clipPath = path;

        shapeIsInset = imagePaintRect(renderImage) != renderImage->borderBoxRect();
    } else if (svgClipElements) {
        auto& [svgSVGElement, shapeElement] = *svgClipElements;
        auto path = shapeElement->toClipPath();

        FloatSize size = svgSVGElement->currentViewportSizeExcludingZoom();
        auto viewBoxTransform = svgSVGElement->viewBoxToViewTransform(size.width(), size.height());

        auto shapeBoundingBox = shapeElement->getBBox(StyleUpdateStrategy::Disallow);
        path.transform(viewBoxTransform);
        shapeBoundingBox = viewBoxTransform.mapRect(shapeBoundingBox);

        constexpr float smallShapeDimension = 30;
        bool shouldFallbackToContainerRegion = shapeBoundingBox.size().minDimension() < smallShapeDimension
            && styleIsChallengingToHighlight(style)
            && matchedElementIsGuardContainer;

        // Bail out, we'll convert the guard container to Interaction.
        if (shouldFallbackToContainerRegion)
            return std::nullopt;

        path.translate(FloatSize(-shapeBoundingBox.x(), -shapeBoundingBox.y()));

        if (!clipOffset.isZero())
            path.translate(clipOffset);

        clipPath = path;
    } else if ((regionRendererBox = dynamicDowncast<RenderBox>(regionRenderer))) {
        CheckedRef shapeBox = backgroundBox ? *backgroundBox : *regionRendererBox;
        auto borderShape = Paint::BorderShapePainter::shapeForBorderRect(shapeBox->usedStyle(), shapeBox->borderBoxRect());
        auto borderRadii = borderShape.radii();
        auto minRadius = borderRadii.minimumRadius();
        auto maxRadius = borderRadii.maximumRadius();

        bool needsClipPath = false;
        auto checkIfClipPathNeeded = [&](auto radius) {
            if (radius != minRadius && radius != maxRadius)
                needsClipPath = true;
        };
        checkIfClipPathNeeded(borderRadii.topLeft().minDimension());
        checkIfClipPathNeeded(borderRadii.topRight().minDimension());
        checkIfClipPathNeeded(borderRadii.bottomLeft().minDimension());
        checkIfClipPathNeeded(borderRadii.bottomRight().minDimension());

        if (minRadius == maxRadius)
            cornerRadius = minRadius;
        else if (!minRadius && !needsClipPath) {
            cornerRadius = maxRadius;
            if (borderRadii.topLeft().minDimension() == maxRadius)
                maskedCorners.add(InteractionRegion::CornerMask::MinXMinYCorner);
            if (borderRadii.topRight().minDimension() == maxRadius)
                maskedCorners.add(InteractionRegion::CornerMask::MaxXMinYCorner);
            if (borderRadii.bottomLeft().minDimension() == maxRadius)
                maskedCorners.add(InteractionRegion::CornerMask::MinXMaxYCorner);
            if (borderRadii.bottomRight().minDimension() == maxRadius)
                maskedCorners.add(InteractionRegion::CornerMask::MaxXMaxYCorner);
        } else
            clipPath = borderShape.pathForOuterShape(protect(regionRendererBox->document())->deviceScaleFactor());
    }

    bool canTweakShape = !isPhoto
        && !clipPath
        && !backgroundBox
        && canTweakShapeForStyle(style.get());

    auto adjustForTheme = false;
    auto useContinuousCorners = false;

#if ENABLE(FORM_CONTROL_REFRESH)
    // Certain form controls with native appearance need to use a modified interaction region in order to
    // be shaped correctly. Check for them and use the correpsonding adjusted corner style, size, and radius,
    // if available.
    // FIXME: <rdar://154930959> The region for native textareas still needs to be adjusted.

    if (!regionRendererBox)
        regionRendererBox = dynamicDowncast<RenderBox>(regionRenderer);

    adjustForTheme = regionRendererBox
        && regionRendererBox->settings().formControlRefreshEnabled()
        && !style->hasTransformRelatedProperty();

    if (adjustForTheme) {
        // We only need the bounding path for the region if a clip path exists so that we can compute
        // the intersecting path and use it instead.
        const auto needsPath = clipPath ? ShouldComputePath::Yes : ShouldComputePath::No;
        if (auto themeShape = RenderThemeCocoa::shapeForInteractionRegion(*regionRendererBox, regionRendererBox->borderBoxRect(), needsPath)) {
            if (themeShape->cornerType == CornerType::Continuous)
                useContinuousCorners = true;

            cornerRadius = themeShape->cornerRadius;
            maskedCorners = { };

            if (auto themePath = themeShape->path) {
                // A clip path has already been set. Find the intersecting path between the existing
                // clip path and the bounding path for the adjusted interaction region for the control.
                Path adjustedPath = *themePath;
                if (!clipOffset.isZero())
                    adjustedPath.translate(clipOffset);

                RetainPtr intersectingPath = adoptCF(CGPathCreateCopyByIntersectingPath(protect(adjustedPath.platformPath()), protect(clipPath->platformPath()), false));
                clipPath = { PathCG::create(adoptCF(CGPathCreateMutableCopy(intersectingPath.get()))) };

                // No need for continuous corners if we're already going to clip.
                useContinuousCorners = false;
            }

            // Expand the interaction region by the width of the CSS border, if necessary.
            const auto rectOffset = RenderThemeCocoa::inflateRectForInteractionRegion(*regionRendererBox, rect);
            if (clipPath && !rectOffset.isZero())
                clipPath->translate(rectOffset);
        } else
            adjustForTheme = false;
    }
#endif

    if (canTweakShape && !adjustForTheme) {
        // We can safely tweak the bounds and radius without causing visual mismatch.
        cornerRadius = std::max<float>(cornerRadius, regionRenderer.document().settings().interactionRegionMinimumCornerRadius());
        if (isInlineNonBlock)
            rect.inflate(regionRenderer.document().settings().interactionRegionInlinePadding());
    }

    // A background painted by a sibling counts as the region's own decoration.
    bool hasNoVisualBorders = !regionRenderer.hasVisibleBoxDecorations() && !backgroundBox;

    return RenderedInteractionRegion { {
        InteractionRegion::Type::Interaction,
        nodeIdentifier,
        rect,
        cornerRadius,
        maskedCorners,
        isPhoto ? InteractionRegion::ContentHint::Photo : InteractionRegion::ContentHint::Default,
        clipPath,
        useContinuousCorners,
#if ENABLE(INTERACTION_REGION_TEXT_CONTENT)
        regionNode ? interactionRegionTextContentForNode(*regionNode) : String { }
#endif
    }, shapeIsInset, hasNoVisualBorders };
}

TextStream& operator<<(TextStream& ts, const InteractionRegion& interactionRegion)
{
    auto regionName = interactionRegion.type == InteractionRegion::Type::Interaction
        ? "interaction"_s
        : (interactionRegion.type == InteractionRegion::Type::Occlusion ? "occlusion"_s : "guard"_s);
    ts.dumpProperty(regionName, interactionRegion.rectInLayerCoordinates);
    if (interactionRegion.contentHint != InteractionRegion::ContentHint::Default)
        ts.dumpProperty("content hint"_s, "photo"_s);
    auto radius = interactionRegion.cornerRadius;
    if (radius > 0) {
        if (interactionRegion.maskedCorners.isEmpty()) {
            ts.dumpProperty("cornerRadius"_s, radius);
            auto useContinuousCorners = interactionRegion.useContinuousCorners;
            if (useContinuousCorners)
                ts.dumpProperty("useContinuousCorners"_s, true);
        } else  {
            auto mask = interactionRegion.maskedCorners;
            ts.dumpProperty("cornerRadius"_s, makeString(
                mask.contains(InteractionRegion::CornerMask::MinXMinYCorner) ? radius : 0, ' ',
                mask.contains(InteractionRegion::CornerMask::MaxXMinYCorner) ? radius : 0, ' ',
                mask.contains(InteractionRegion::CornerMask::MaxXMaxYCorner) ? radius : 0, ' ',
                mask.contains(InteractionRegion::CornerMask::MinXMaxYCorner) ? radius : 0
            ));
        }
    }
    if (interactionRegion.clipPath)
        ts.dumpProperty("clipPath"_s, interactionRegion.clipPath.value());
#if ENABLE(INTERACTION_REGION_TEXT_CONTENT)
    if (!interactionRegion.text.isEmpty())
        ts.dumpProperty("text"_s, interactionRegion.text);
#endif
    return ts;
}

}
