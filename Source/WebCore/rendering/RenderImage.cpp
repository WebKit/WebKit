/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 *           (C) 2006 Allan Sandfeld Jensen (kde@carewolf.com)
 *           (C) 2006-2026 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2003-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2010 Google Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2011-2012. All rights reserved.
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
#include "RenderImage.h"

#include "AXObjectCache.h"
#include "BitmapImage.h"
#include "CachedImage.h"
#include "DefaultSizing.h"
#include "DocumentView.h"
#include "DrawableImage.h"
#include "FocusController.h"
#include "Font.h"
#include "FontCache.h"
#include "FontCascadeInlines.h"
#include "FrameSelection.h"
#include "FrameSnapshotting.h"
#include "GeometryUtilities.h"
#include "GlyphPainter.h"
#include "GraphicsContext.h"
#include "HTMLImageElement.h"
#include "HTMLInputElement.h"
#include "HitTestResult.h"
#include "ImageBuffer.h"
#include "ImageMap.h"
#include "ImageOverlay.h"
#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorInlineBox.h"
#include "InlineIteratorLineBox.h"
#include "LayoutIntegrationLineLayout.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "NativeImage.h"
#include "NaturalDimensions.h"
#include "NaturalSize.h"
#include "Page.h"
#include "PaintInfo.h"
#include "PlatformRenderTheme.h"
#include "PlatformScreen.h"
#include "RenderBlockInlines.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderCounter.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFragmentedFlow.h"
#include "RenderObjectInlines.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "ReplacedElementIntrinsicSizing.h"
#include "SVGElementTypeHelpers.h"
#include "SelectionGeometry.h"
#include "Settings.h"
#include "ShareableBitmap.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+InitialInlines.h"
#include "TextPainter.h"
#include "TextUtil.h"
#include <wtf/NativePromise.h>
#include <wtf/ScopedLambda.h>
#include <wtf/StackStats.h>
#include <wtf/TypeCasts.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(MULTI_REPRESENTATION_HEIC)
#include "MultiRepresentationHEICMetrics.h"
#endif

#if USE(CG)
#include "PDFDocumentImage.h"
#endif

#if ENABLE(SPATIAL_IMAGE_CONTROLS)
#include "SpatialImageControls.h"
#endif

#if ENABLE(SPATIAL_SCENE_SELECTION)
#include <WebKitAdditions/SpatialSceneSelector.h>
#endif

#if ENABLE(ADAPTIVE_DARK_MODE)
#include <WebKitAdditions/AXCustomColorModeController.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderImage);

// FIXME: This doesn't behave correctly for floating or positioned images, but WebCore doesn't handle those well
// during selection creation yet anyway.
// FIXME: We can't tell whether or not we contain the start or end of the selected Range using only the offsets
// of the start and end, we need to know the whole Position.
void RenderImage::collectSelectionGeometries(Vector<SelectionGeometry>& geometries, unsigned, unsigned)
{
    CheckedPtr containingBlock = this->containingBlock();

    IntRect imageRect;
    // FIXME: It doesn't make sense to package line bounds into SelectionGeometry. We should find
    // the right and left extent of the selection once for the entire selected Range, perhaps
    // using the Range's common ancestor.
    IntRect lineExtentRect;
    bool isFirstOnLine = false;
    bool isLastOnLine = false;

    auto run = InlineIterator::boxFor(*this);
    if (!run) {
        // This is a block image.
        imageRect = IntRect(0, 0, borderBoxWidth(), borderBoxHeight());
        isFirstOnLine = true;
        isLastOnLine = true;
        lineExtentRect = imageRect;
        if (containingBlock->isHorizontalWritingMode()) {
            lineExtentRect.setX(containingBlock->x());
            lineExtentRect.setWidth(containingBlock->borderBoxWidth());
        } else {
            lineExtentRect.setY(containingBlock->y());
            lineExtentRect.setHeight(containingBlock->borderBoxHeight());
        }
    } else {
        auto lineRect = run->lineBox().contentAreaLogicalRectAdjustedForAdjacentLineBoxes();
        int selectionTop = !containingBlock->writingMode().isBlockFlipped() ? lineRect.y() - logicalTop() : logicalBottom() - lineRect.maxY();
        int selectionHeight = lineRect.height();
        imageRect = IntRect { 0,  selectionTop, logicalWidth(), selectionHeight };
        isFirstOnLine = !run->nextLineLeftwardOnLine();
        isLastOnLine = !run->nextLineRightwardOnLine();
        // An image on a line is laid out by the block that establishes its inline formatting context.
        CheckedRef formattingContextRoot = *LayoutIntegration::LineLayout::blockContainer(*this);
        LayoutUnit leftOffset = formattingContextRoot->logicalLeftOffsetForLine(LayoutUnit(run->logicalTop()));
        LayoutUnit rightOffset = formattingContextRoot->logicalRightOffsetForLine(LayoutUnit(run->logicalTop()));
        lineExtentRect = IntRect(leftOffset - logicalLeft(), imageRect.y(), rightOffset - leftOffset, imageRect.height());
        if (!run->isHorizontal()) {
            imageRect = imageRect.transposedRect();
            lineExtentRect = lineExtentRect.transposedRect();
        }
    }

    bool isFixed = false;
    auto absoluteQuad = localToAbsoluteQuad(FloatRect(imageRect), MapCoordinatesMode::UseTransforms, &isFixed);
    auto lineExtentBounds = localToAbsoluteQuad(FloatRect(lineExtentRect)).enclosingBoundingBox();
    if (!containingBlock->isHorizontalWritingMode())
        lineExtentBounds = lineExtentBounds.transposedRect();

    // FIXME: We should consider either making SelectionGeometry a struct or better organize its optional fields into
    // an auxiliary struct to simplify its initialization.
    geometries.append(SelectionGeometry(absoluteQuad, SelectionRenderingBehavior::CoalesceBoundingRects, containingBlock->writingMode().bidiDirection(), lineExtentBounds.x(), lineExtentBounds.maxX(), lineExtentBounds.maxY(), 0, false /* line break */, isFirstOnLine, isLastOnLine, false /* contains start */, false /* contains end */, containingBlock->writingMode().isHorizontal(), isFixed, view().pageNumberForBlockProgressionOffset(absoluteQuad.enclosingBoundingBox().x())));
}

RenderImage::RenderImage(Type type, Element& element, UniqueRef<Style::ComputedStyle>&& style, OptionSet<ReplacedFlag> flags, Style::Image* styleImage)
    : RenderReplaced(type, element, WTF::move(style), flags | ReplacedFlag::IsImage)
    , m_styleImage(styleImage)
    , m_hasImageOverlay([&] {
        auto* htmlElement = dynamicDowncast<HTMLElement>(element);
        return htmlElement && ImageOverlay::hasOverlay(*htmlElement);
    }())
{
#if ENABLE(SERVICE_CONTROLS)
    if (auto* image = dynamicDowncast<HTMLImageElement>(element))
        m_hasShadowControls = image->isImageMenuEnabled();
#endif
#if ENABLE(SPATIAL_IMAGE_CONTROLS)
    if (RefPtr image = dynamicDowncast<HTMLElement>(element))
        m_hasShadowControls = SpatialImageControls::hasSpatialImageControls(*image);
#endif
}

RenderImage::RenderImage(Type type, Element& element, UniqueRef<Style::ComputedStyle>&& style, Style::Image* styleImage)
    : RenderImage(type, element, WTF::move(style), ReplacedFlag::IsImage, styleImage)
{
}

RenderImage::RenderImage(Type type, Document& document, UniqueRef<Style::ComputedStyle>&& style, Style::Image* styleImage)
    : RenderReplaced(type, document, WTF::move(style), ReplacedFlag::IsImage)
    , m_styleImage(styleImage)
{
}

// Do not add any code in below destructor. Add it to willBeDestroyed() instead.
RenderImage::~RenderImage() = default;

#if ENABLE(ADAPTIVE_DARK_MODE)
void RenderImage::insertedIntoTree()
{
    RenderReplaced::insertedIntoTree();
    if (settings().axCustomColorModeEnabled())
        view().registerImageForSmartImageResizer(*this);
}
#endif

void RenderImage::willBeDestroyed()
{
#if ENABLE(ADAPTIVE_DARK_MODE)
    view().unregisterImageForSmartImageResizer(*this);
#endif
#if ENABLE(SPATIAL_SCENE_SELECTION)
    if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element()))
        protect(page())->spatialSceneSelector().forgetImage(*imageElement);
#endif
    loadedImageWillBeDestroyed(protect(m_styleImage).get());
    RenderReplaced::willBeDestroyed();
}

// If we'll be displaying either alt text or an image, add some padding.
static const unsigned short paddingWidth = 4;
static const unsigned short paddingHeight = 4;

// Alt text is restricted to this maximum size, in pixels.  These are
// signed integers because they are compared with other signed values.
static const float maxAltTextWidth = 1024;
static const int maxAltTextHeight = 256;

IntSize RenderImage::imageSizeForError(CachedImage* newImage) const
{
    ASSERT_ARG(newImage, newImage);
    ASSERT_ARG(newImage, newImage->image());

    FloatSize imageSize;
    if (newImage->willPaintBrokenImage()) {
        auto brokenImageAndImageScaleFactor = CachedImage::brokenImage(documentState().deviceScaleFactor);
        imageSize = protect(brokenImageAndImageScaleFactor.first)->size();
        imageSize.scale(1 / brokenImageAndImageScaleFactor.second);
    } else if (newImage->hasImage()) {
        auto naturalDimensions = imageNaturalDimensions();
        if (naturalDimensions.width && naturalDimensions.height)
            imageSize = { *naturalDimensions.width, *naturalDimensions.height };
    }

    // imageSize() returns 0 for the error image. We need the true size of the
    // error image, so we have to get it by grabbing image() directly.
    return IntSize(paddingWidth + imageSize.width() * style().usedZoom(), paddingHeight + imageSize.height() * style().usedZoom());
}

// Sets the image height and width to fit the alt text.  Returns true if the
// image size changed.
ImageSizeChangeType RenderImage::setImageSizeForAltText(CachedImage* newImage /* = 0 */)
{
    if (!hasFallbackContent())
        return ImageSizeChangeNone;

    IntSize imageSize;
    // An img that represents nothing is a replaced element with natural dimensions of 0.
    // https://html.spec.whatwg.org/multipage/rendering.html#images-3
    if (!imageRepresentsNothing()) {
        if (newImage && newImage->image())
            imageSize = imageSizeForError(newImage);
        else if (!altText().isEmpty() || newImage) {
            // If we'll be displaying either text or an image, add a little padding.
            imageSize = IntSize(paddingWidth, paddingHeight);
        }
    }

    // we have an alt and the user meant it (its not a text we invented)
    if (auto alt = altText(); !alt.isEmpty()) {
        CheckedRef style = this->style();
        auto& font = style->fontCascade();
        IntSize paddedTextSize(paddingWidth + std::min(ceilf(font.width(Layout::TextUtil::textRunForMeasuring(alt, style))), maxAltTextWidth), paddingHeight + std::min(font.metricsOfPrimaryFont().intHeight(), maxAltTextHeight));
        imageSize = imageSize.expandedTo(paddedTextSize);
    }

    if (imageSize == naturalSizeWithDefaultObjectSizeFallback())
        return ImageSizeChangeNone;

    m_zoomedNaturalDimensionsWithoutImage = NaturalDimensions::fixed(FloatSize { imageSize });
    return ImageSizeChangeForAltText;
}

bool RenderImage::imageRepresentsNothing() const
{
    // Only an img can represent nothing. The alt attribute carries no meaning on the arbitrary
    // elements that CSS `content` can replace with an image, and images with no associated
    // element do not fall under the category of unwanted content.
    if (!m_hasImageElementAltAttribute)
        return false;
    if (!imageErrorOccurred() || !altText().isEmpty())
        return false;
    return documentState().inNoQuirksMode() || (style().logicalWidth().isAuto() && style().logicalHeight().isAuto());
}

void RenderImage::forEachStyleImage(NOESCAPE const ScopedLambda<void(Style::Image&)>& function)
{
    RenderReplaced::forEachStyleImage(function);
    if (RefPtr image = m_styleImage)
        function(*image);
}

void RenderImage::imageChanged(const Style::Image& image, const IntRect* rect)
{
    if (renderTreeBeingDestroyed())
        return;

    if (hasVisibleBoxDecorations() || hasMask() || hasShapeOutside())
        RenderReplaced::imageChanged(image, rect);

    if (imageRepresentsNothing()) {
        // Image might need resizing when we are at the final state.
        setNeedsLayout();
    }

    if (&image != m_styleImage.get())
        return;

    auto paintedSize = hasDecodedImage() ? ReplacedElementIntrinsicSizing { }.resolve(imageNaturalDimensionsInImagePixels()).size() : FloatSize { };
    incrementVisuallyNonEmptyPixelCountIfNeeded(flooredIntSize(paintedSize));

    ImageSizeChangeType imageSizeChange = ImageSizeChangeNone;

    // Set image dimensions, taking into account the size of the alt text.
    if (imageErrorOccurred()) {
        if (element() && !altText().isEmpty() && document().hasPendingStyleRecalc()) {
            if (updateZoomedNaturalDimensions() && containingBlock())
                setNeedsLayoutIfNeededAfterNaturalSizeChange();
            m_needsToSetSizeForAltText = true;
            protect(element())->invalidateStyle();
            return;
        }
        imageSizeChange = setImageSizeForAltText(protect(cachedImage()));
    }
    repaintOrMarkForLayout(imageSizeChange, rect);
    if (CheckedPtr cache = document().existingAXObjectCache())
        cache->deferRecomputeIsIgnoredIfNeeded(protect(element()));

    if (RefPtr styleImage = m_styleImage; styleImage && styleImage->currentFrameIsComplete(this)) {
        if (auto styleable = Styleable::fromRenderer(*this))
            protect(document())->didLoadImage(styleable->element, styleImage.get());
    }
}

IntSize RenderImage::imageContainerSize() const
{
    return flooredIntSize(replacedContentRect().size());
}

NaturalDimensions RenderImage::zoomedImageNaturalDimensions() const
{
    return imageNaturalDimensions().zoomed(style().usedZoom());
}

bool RenderImage::updateZoomedNaturalDimensions()
{
    auto naturalDimensions = shouldUseImageNaturalDimensions() ? std::optional { zoomedImageNaturalDimensions() } : std::nullopt;
    return std::exchange(m_zoomedNaturalDimensions, naturalDimensions) != naturalDimensions;
}

NaturalDimensions RenderImage::zoomedNaturalDimensions() const
{
    return m_zoomedNaturalDimensions.value_or(m_zoomedNaturalDimensionsWithoutImage);
}

static bool isGeneratedImageInPseudoElement(const RenderImage& renderer)
{
    // The renderer of an image in the content of a ::before or ::after is anonymous, unlike that of an image that replaces
    // an element.
    if (!renderer.isAnonymous() || renderer.style().pseudoElementType())
        return false;
    RefPtr styleImage = renderer.styleImage();
    RefPtr selectedImage = styleImage ? styleImage->selectedImage() : nullptr;
    return selectedImage && selectedImage->isGeneratedImage();
}

bool RenderImage::shouldUseLegacyGeneratedImageSizing() const
{
    // Without CSSContentReplacementForBeforeAfterEnabled, a generated image in the content of a ::before or ::after isn't
    // sized by its natural dimensions.
    return !pageSettings().cssContentReplacementForBeforeAfterEnabled && isGeneratedImageInPseudoElement(*this);
}

NaturalSize RenderImage::zoomedNaturalLogicalSize() const
{
    // With legacy sizing, a generated image without a natural width or height fills its containing block.
    if (shouldUseLegacyGeneratedImageSizing() && hasDecodedImage() && !imageErrorOccurred()) {
        auto naturalDimensions = imageNaturalDimensions();
        CheckedPtr container = isOutOfFlowPositioned() ? this->container() : containingBlock();
        if (CheckedPtr containerBox = dynamicDowncast<RenderBox>(container); containerBox && (!naturalDimensions.width || !naturalDimensions.height))
            return { .width = containerBox->contentBoxLogicalWidth(), .height = containerBox->availableLogicalHeight(AvailableLogicalHeightType::IncludeMarginBorderPadding) };
    }
    return RenderReplaced::zoomedNaturalLogicalSize();
}

bool RenderImage::shouldUseImageNaturalDimensions() const
{
    if (!m_styleImage || imageErrorOccurred())
        return false;
    if (RefPtr selectedImage = protect(m_styleImage)->selectedImage(); selectedImage && selectedImage->isGeneratedImage()) {
        // Like an <img>, the element has no size until the images in a filter() or cross-fade() have loaded.
        return selectedImage->hasDecodedImage() && !shouldUseLegacyGeneratedImageSizing();
    }
    return protect(m_styleImage)->canDraw(*this);
}

std::optional<FloatSize> RenderImage::usedImageSize() const
{
    if (!hasDecodedImage())
        return std::nullopt;

    auto naturalDimensions = imageNaturalDimensionsInImagePixels();
    if (naturalDimensions.width && naturalDimensions.height)
        return FloatSize { *naturalDimensions.width, *naturalDimensions.height };

    auto containerSize = FloatSize { imageContainerSize() };
    if (containerSize.isEmpty())
        return std::nullopt;

    if (auto usedZoom = style().usedZoom(); usedZoom != 1)
        containerSize.scale(1 / usedZoom);
    return containerSize;
}

void RenderImage::initializeLoadedImage()
{
    RenderElement::initializeLoadedImage(protect(m_styleImage));
    // Don't wait for imageChanged() to do this. It is never called for an image with nothing to load, like a gradient.
    updateZoomedNaturalDimensions();
}

void RenderImage::setImage(RefPtr<Style::Image>&& image)
{
    ASSERT(hasInitializedStyle());
#if ENABLE(SPATIAL_SCENE_SELECTION)
    if (m_styleImage && image != m_styleImage) {
        if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element()))
            protect(page())->spatialSceneSelector().forgetImage(*imageElement);
    }
#endif
    bool removesImage = m_styleImage && !image;
    setLoadedImage(m_styleImage, WTF::move(image));

    bool sizeChanged = updateZoomedNaturalDimensions();
    if (removesImage && !isRenderMedia() && setImageSizeForAltText() != ImageSizeChangeNone)
        sizeChanged = true;
    if (sizeChanged && containingBlock())
        setNeedsLayoutIfNeededAfterNaturalSizeChange();
}

NaturalDimensions RenderImage::imageNaturalDimensions() const
{
#if ENABLE(MULTI_REPRESENTATION_HEIC)
    if (isMultiRepresentationHEIC())
        return NaturalDimensions::fixed(style().fontCascade().primaryFont().metricsForMultiRepresentationHEIC().size());
#endif

    RefPtr styleImage = m_styleImage;
    if (!styleImage)
        return NaturalDimensions::none();
    return styleImage->naturalDimensions(*this, ReplacedElementIntrinsicSizing { });
}

NaturalDimensions RenderImage::imageNaturalDimensionsInImagePixels() const
{
#if ENABLE(MULTI_REPRESENTATION_HEIC)
    if (isMultiRepresentationHEIC())
        return imageNaturalDimensions();
#endif

    if (RefPtr cachedImage = this->cachedImage())
        return cachedImage->naturalDimensions(protect(m_styleImage)->renditionOptionsForRenderer(*this), cachedImage->allowsOrientationOverride() ? imageOrientation() : ImageOrientation { ImageOrientation::Orientation::FromImage });
    return imageNaturalDimensions();
}

ConcreteObjectSize RenderImage::concreteObjectSizeForPainting() const
{
    return concreteObjectSizeForPainting(replacedContentRect());
}

ConcreteObjectSize RenderImage::concreteObjectSizeForPainting(const LayoutRect& replacedContentRect)
{
    return ConcreteObjectSize::fixed(FloatSize(flooredIntSize(replacedContentRect.size())));
}

ConcreteObjectSize RenderImage::concreteObjectSizeForInteractionRegion() const
{
    return ConcreteObjectSize::fixed(FloatSize(imageContainerSize()));
}

ConcreteObjectSize RenderImage::concreteObjectSizeForPasteboard() const
{
    static constexpr float maximumLength = 4096;

    auto size = defaultConcreteObjectSize().size();
    if (auto scale = maximumLength / size.maxDimension(); scale < 1)
        size.scale(scale);
    return ConcreteObjectSize::fixed(size);
}

ConcreteObjectSize RenderImage::concreteObjectSizeForAccessibility() const
{
    return defaultConcreteObjectSize();
}

ConcreteObjectSize RenderImage::concreteObjectSizeForImageAnalysis() const
{
    return defaultConcreteObjectSize();
}

ConcreteObjectSize RenderImage::concreteObjectSizeForDragImageOriginalSizeComparison() const
{
    return defaultConcreteObjectSize();
}

ConcreteObjectSize RenderImage::concreteObjectSizeForPositionInformation() const
{
    return defaultConcreteObjectSize();
}

ConcreteObjectSize RenderImage::concreteObjectSizeForElementImage() const
{
    return defaultConcreteObjectSize();
}

std::optional<DrawableImage> RenderImage::drawableImage(ConcreteObjectSize concreteObjectSize) const
{
    RefPtr styleImage = m_styleImage;
    RefPtr cachedImage = styleImage ? styleImage->cachedImage() : nullptr;
    if (!cachedImage || cachedImage->errorOccurred())
        return std::nullopt;
    RefPtr image = cachedImage->image();
    if (!image)
        return std::nullopt;
    return DrawableImage { image.releaseNonNull(), ImageDrawDescriptor { concreteObjectSize, styleImage->renditionOptionsForRenderer(*this), imageOrientation() } };
}

std::optional<DrawableImage> RenderImage::drawableImageForPasteboard() const
{
    return drawableImage(concreteObjectSizeForPasteboard());
}

std::optional<DrawableImage> RenderImage::drawableImageForElementImage() const
{
    return drawableImage(concreteObjectSizeForElementImage());
}

std::optional<DrawableImage> RenderImage::drawableImageForAccessibility() const
{
    return drawableImage(concreteObjectSizeForAccessibility());
}

ConcreteObjectSize RenderImage::defaultConcreteObjectSize() const
{
    return defaultConcreteObjectSize(imageNaturalDimensionsInImagePixels());
}

ConcreteObjectSize RenderImage::defaultConcreteObjectSize(NaturalDimensions naturalDimensions) const
{
    auto containerSize = FloatSize { imageContainerSize() };
    if (auto usedZoom = style().usedZoom(); usedZoom != 1)
        containerSize.scale(1 / usedZoom);
    return DefaultSizing { containerSize }.resolve(naturalDimensions);
}

RefPtr<ShareableBitmap> RenderImage::createShareableBitmap(const CreateShareableBitmapFromImageOptions& options) const
{
    Ref frame = this->frame();
    auto colorSpaceForBitmap = screenColorSpace(protect(protect(frame->mainFrame())->virtualView()).get());
    if (!isRenderMedia() && !opacity() && options.useSnapshotForTransparentImages == CreateShareableBitmapFromImageOptions::UseSnapshotForTransparentImages::Yes) {
        auto snapshotRect = absoluteBoundingBoxRect();
        if (snapshotRect.isEmpty())
            return { };

        OptionSet<SnapshotFlags> snapshotFlags { SnapshotFlags::ExcludeSelectionHighlighting, SnapshotFlags::PaintEverythingExcludingSelection };
        // FIXME: Should this be using colorSpaceForBitmap? If not, document why specifying sRGB makes sense.
        auto imageBuffer = snapshotFrameRect(frame.get(), snapshotRect, { snapshotFlags, PixelFormat::BGRA8, ColorSpace::SRGB() });
        if (!imageBuffer)
            return { };

        auto snapshotImage = ImageBuffer::sinkIntoNativeImage(WTF::move(imageBuffer));
        if (!snapshotImage)
            return { };

        auto bitmap = ShareableBitmap::create({ snapshotImage->size(), WTF::move(colorSpaceForBitmap) });
        if (!bitmap)
            return { };

        auto context = bitmap->createGraphicsContext();
        if (!context)
            return { };
        FloatRect imageRect { { }, snapshotImage->size() };
        context->drawNativeImage(*snapshotImage, imageRect, imageRect);
        return bitmap;
    }

    RefPtr styleImage = m_styleImage;
    if (!styleImage || styleImage->errorOccurred() || !styleImage->canDraw(*this))
        return { };

    if (options.allowAnimatedImages == CreateShareableBitmapFromImageOptions::AllowAnimatedImages::No && styleImage->isAnimated())
        return { };

    auto naturalDimensions = imageNaturalDimensionsInImagePixels();
    if ((naturalDimensions.width && *naturalDimensions.width <= 1) || (naturalDimensions.height && *naturalDimensions.height <= 1))
        return { };

    auto concreteObjectSize = defaultConcreteObjectSize(naturalDimensions);
    auto bitmapSize = concreteObjectSize.size();
    if (bitmapSize.isEmpty())
        return { };

    if (options.screenSizeInPixels) {
        auto scaledSize = largestRectWithAspectRatioInsideRect(bitmapSize.width() / bitmapSize.height(), { FloatPoint(), *options.screenSizeInPixels }).size();
        bitmapSize = scaledSize.width() < bitmapSize.width() ? scaledSize : bitmapSize;
    }

    if (options.resultColorSpace == CreateShareableBitmapFromImageOptions::ResultColorSpace::FromImage)
        colorSpaceForBitmap = styleImage->colorSpace().asRGBModelMayBeExtended().value_or(ColorSpace::SRGB());

    // FIXME: Only select ExtendedColor on images known to need wide gamut.
    auto sharedBitmap = ShareableBitmap::create({ IntSize(bitmapSize), WTF::move(colorSpaceForBitmap) });
    if (!sharedBitmap)
        return { };

    auto graphicsContext = sharedBitmap->createGraphicsContext();
    if (!graphicsContext)
        return { };

    styleImage->draw(*graphicsContext, *this, ImageDrawDescriptor { concreteObjectSize, styleImage->renditionOptionsForRenderer(*this), imageOrientation() }, FloatRect { { }, bitmapSize }, FloatRect { { }, concreteObjectSize.size() });
    return sharedBitmap;
}

Ref<NativePromise<Ref<ShareableBitmap>, void>> RenderImage::createShareableBitmapAsync(const CreateShareableBitmapFromImageOptions& options) const
{
    if (RefPtr shareableBitmap = createShareableBitmap(options))
        return NativePromise<Ref<ShareableBitmap>, void>::createAndResolve(shareableBitmap.releaseNonNull());
    return NativePromise<Ref<ShareableBitmap>, void>::createAndReject();
}

RefPtr<ShareableBitmap> RenderImage::createShareableBitmapForHitTestResult() const
{
    return createShareableBitmap();
}

RefPtr<ShareableBitmap> RenderImage::createShareableBitmapForPositionInformation(FloatSize screenSizeInPixels) const
{
    return createShareableBitmap({ screenSizeInPixels, CreateShareableBitmapFromImageOptions::AllowAnimatedImages::Yes, CreateShareableBitmapFromImageOptions::UseSnapshotForTransparentImages::Yes });
}

RefPtr<ShareableBitmap> RenderImage::createShareableBitmapForImageBitmapRequest() const
{
    return createShareableBitmap();
}

RefPtr<ShareableBitmap> RenderImage::createShareableBitmapForFullScreen() const
{
    CreateShareableBitmapFromImageOptions options;
    options.resultColorSpace = CreateShareableBitmapFromImageOptions::ResultColorSpace::FromImage;
    return createShareableBitmap(options);
}

RefPtr<ShareableBitmap> RenderImage::createShareableBitmapForImageServices() const
{
    return createShareableBitmap();
}

Ref<NativePromise<Ref<ShareableBitmap>, void>> RenderImage::createShareableBitmapAsyncForImageAnalysis(CreateShareableBitmapFromImageOptions::UseSnapshotForTransparentImages useSnapshotForTransparentImages) const
{
    return createShareableBitmapAsync({ std::nullopt, CreateShareableBitmapFromImageOptions::AllowAnimatedImages::No, useSnapshotForTransparentImages });
}

void RenderImage::repaintOrMarkForLayout(ImageSizeChangeType imageSizeChange, const IntRect* rect)
{
    LayoutSize oldNaturalSize = naturalSizeWithDefaultObjectSizeFallback();
    bool naturalDimensionsChanged = updateZoomedNaturalDimensions();
    if (cachedImage() && !imageErrorOccurred() && !protect(m_styleImage)->canDraw(*this))
        m_zoomedNaturalDimensionsWithoutImage = NaturalDimensions::zero();

    // In the case of generated image content using :before/:after/content, we might not be
    // in the render tree yet. In that case, we just need to update our natural size.
    // layout() will be called after we are inserted in the tree which will take care of
    // what we are doing here.
    if (!containingBlock())
        return;

    bool imageSourceHasChangedSize = naturalDimensionsChanged || oldNaturalSize != naturalSizeWithDefaultObjectSizeFallback() || imageSizeChange != ImageSizeChangeNone;

    if (imageSourceHasChangedSize && setNeedsLayoutIfNeededAfterNaturalSizeChange())
        return;

    if (parent()) {
        auto repaintRect = contentBoxRect();
        if (RefPtr styleImage = m_styleImage; styleImage && rect) {
            auto concreteObjectSize = concreteObjectSizeForPainting();
            if (!concreteObjectSize.isEmpty()) {
                auto changedRect = styleImage->mapChangedRectToSource(*this, concreteObjectSize, *rect);
                repaintRect.intersect(enclosingIntRect(mapRect(changedRect, FloatRect { { }, concreteObjectSize.size() }, replacedContentPaintRect())));
            }
        }
        // FIXME: This needs to account for filter outsets: webkit.org/b/293553.
        repaintRectangle(repaintRect);
    }

    // Tell any potential compositing layers that the image needs updating.
    contentChanged(ContentChangeType::Image);
}

void RenderImage::imageFinishedLoading(const Style::Image& image)
{
    if (renderTreeBeingDestroyed())
        return;

    invalidateBackgroundObscurationStatus();

    if (&image == m_styleImage.get()) {
        // tell any potential compositing layers
        // that the image is done and they can reference it directly.
        contentChanged(ContentChangeType::Image);
    }

    if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element()))
        protect(page())->didFinishLoadingImageForElement(*imageElement);

    RenderReplaced::imageFinishedLoading(image);
}

void RenderImage::naturalSizeChanged()
{
    if (RefPtr image = m_styleImage) {
        imageChanged(*image);
        return;
    }
    if (!renderTreeBeingDestroyed() && imageRepresentsNothing())
        setNeedsLayout();
}

bool RenderImage::isShowingMissingOrImageError() const
{
    return !m_styleImage || imageErrorOccurred();
}

bool RenderImage::isShowingAltText() const
{
    return isShowingMissingOrImageError() && hasFallbackContent() && !altText().isEmpty();
}

String RenderImage::accessibilityDescription() const
{
    RefPtr styleImage = m_styleImage;
    if (!styleImage)
        return { };
    return styleImage->accessibilityDescription();
}

bool RenderImage::hasFallbackContent() const
{
    return !isGeneratedContent() && element() && isAnyOf<HTMLImageElement, HTMLInputElement>(*element());
}

bool RenderImage::shouldDisplayBrokenImageIcon() const
{
    return imageErrorOccurred() && hasFallbackContent();
}

#if ENABLE(MULTI_REPRESENTATION_HEIC)
bool RenderImage::isMultiRepresentationHEIC() const
{
    RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element());
    if (!imageElement)
        return false;

    return imageElement->isMultiRepresentationHEIC();
}
#endif

void RenderImage::paintIncompleteImageOutline(PaintInfo& paintInfo, LayoutPoint paintOffset, LayoutUnit borderWidth) const
{
    auto contentSize = this->contentBoxSize();
    if (contentSize.width() <= 2 || contentSize.height() <= 2)
        return;

    auto borderWidths = this->borderWidths();
    auto padding = this->padding();

    // Draw an outline rect where the image should be.
    GraphicsContext& context = paintInfo.context();
    context.setStrokeStyle(StrokeStyle::SolidStroke);
    context.setStrokeColor(Color::lightGray);
    context.setFillColor(Color::transparentBlack);
    context.drawRect(snapRectToDevicePixels(LayoutRect({ paintOffset.x() + borderWidths.left() + padding.left(), paintOffset.y() + borderWidths.top() + padding.top() }, contentSize), documentState().deviceScaleFactor), borderWidth);
}

NODELETE static bool isDeferredImage(Element* element)
{
    auto* image = dynamicDowncast<HTMLImageElement>(element);
    return image && image->isDeferred();
}

void RenderImage::paintMissingImageState(PaintInfo& paintInfo, const LayoutPoint& paintOffset) const
{
    if (paintInfo.phase == PaintPhase::Selection)
        return;

    if (paintInfo.phase == PaintPhase::Foreground)
        protect(page())->addRelevantUnpaintedObject(*this, visualOverflowRect());

    float deviceScaleFactor = documentState().deviceScaleFactor;
    LayoutUnit missingImageBorderWidth(1 / deviceScaleFactor);

    paintIncompleteImageOutline(paintInfo, paintOffset, missingImageBorderWidth);

    auto contentSize = this->contentBoxSize();
    if (contentSize.width() <= 2 || contentSize.height() <= 2)
        return;

    auto borderWidths = this->borderWidths();
    auto padding = this->padding();

    bool errorPictureDrawn = false;
    LayoutSize imageOffset;
    // When calculating the usable dimensions, exclude the pixels of
    // the outline rect so the error image/alt text doesn't draw on it.
    LayoutSize usableSize = contentSize - LayoutSize(2 * missingImageBorderWidth, 2 * missingImageBorderWidth);

    RefPtr cachedImage = this->cachedImage();
    auto& context = paintInfo.context();

    if (shouldDisplayBrokenImageIcon() && cachedImage && cachedImage->willPaintBrokenImage()) {
        auto [weakBrokenImage, brokenImageScaleFactor] = CachedImage::brokenImage(deviceScaleFactor);
        RefPtr brokenImage = weakBrokenImage.get();
        FloatSize imageSize = brokenImage->size();
        imageSize.scale(1 / brokenImageScaleFactor);

        if (usableSize.width() >= imageSize.width() && usableSize.height() >= imageSize.height()) {
            // Center the error image, accounting for border and padding.
            LayoutUnit centerX { (usableSize.width() - imageSize.width()) / 2 };
            LayoutUnit centerY { (usableSize.height() - imageSize.height()) / 2 };
            imageOffset = LayoutSize(borderWidths.left() + padding.left() + centerX + missingImageBorderWidth, borderWidths.top() + padding.top() + centerY + missingImageBorderWidth);

            brokenImage->draw(context, snapRectToDevicePixels(LayoutRect(paintOffset + imageOffset, imageSize), deviceScaleFactor));
            errorPictureDrawn = true;
        }
    }

    auto altText = this->altText();
    if (altText.isEmpty())
        return;

    CheckedRef style = this->style();
    auto& fontCascade = style->fontCascade();
    CheckedRef fontMetrics = fontCascade.metricsOfPrimaryFont();
    auto isHorizontal = writingMode().isHorizontal();
    auto encodedDisplayString = protect(document())->displayStringModifiedByEncoding(altText);
    auto textRun = Layout::TextUtil::textRunForPainting(encodedDisplayString, style);
    auto textWidth = LayoutUnit { fontCascade.width(textRun) };

    auto hasRoomForAltText = [&] {
        // Only draw the alt text if it fits within the content box (content width) and above the error image (content height).
        // Error picture is always visually below the text regardless of writing direction.
        auto availableLogicalWidth = isHorizontal ? usableSize.width() : (errorPictureDrawn ? imageOffset.height() : usableSize.height());
        if (availableLogicalWidth < textWidth)
            return false;
        auto availableLogicalHeight = isHorizontal ? (errorPictureDrawn ? imageOffset.height() : usableSize.height()) : usableSize.width();
        return availableLogicalHeight >= fontMetrics->height();
    };

    if (!hasRoomForAltText())
        return;

    context.setFillColor(style->visitedDependentColorApplyingColorFilter());
    if (isHorizontal) {
        auto altTextLocation = [&]() -> LayoutPoint {
            auto contentHorizontalOffset = LayoutUnit { borderWidths.left() + padding.left() + (paddingWidth / 2) - missingImageBorderWidth };
            auto contentVerticalOffset = LayoutUnit { borderWidths.top() + padding.top() + fontMetrics->ascent() + (paddingHeight / 2) - missingImageBorderWidth };
            if (!style->writingMode().isInlineLeftToRight())
                contentHorizontalOffset += contentSize.width() - textWidth;
            return paintOffset + LayoutPoint { contentHorizontalOffset, contentVerticalOffset };
        };
        auto textOrigin = altTextLocation();
        textOrigin.setY(roundToDevicePixel(LayoutUnit { textOrigin.y() }, documentState().deviceScaleFactor));
        GlyphPainter::drawBidiText(context, fontCascade, textRun, textOrigin);
    } else {
        // FIXME: TextBoxPainter has this logic already, maybe we should transition to some painter class.
        auto contentLogicalHeight = fontMetrics->height();
        auto adjustedPaintOffset = LayoutPoint { paintOffset.x(), paintOffset.y() - contentLogicalHeight };

        auto visualLeft = borderBoxSize().width() / 2 - contentLogicalHeight / 2;
        auto visualRight = visualLeft + contentLogicalHeight;
        if (writingMode().isBlockFlipped())
            visualLeft = borderBoxSize().width() - visualRight;
        visualLeft += adjustedPaintOffset.x();

        visualLeft = roundToDevicePixel(visualLeft, documentState().deviceScaleFactor);
        adjustedPaintOffset.setY(roundToDevicePixel(adjustedPaintOffset.y(), documentState().deviceScaleFactor));

        auto rotationRect = LayoutRect { visualLeft, adjustedPaintOffset.y(), textWidth, contentLogicalHeight };
        context.concatCTM(Paint::rotation(rotationRect, RotationDirection::Clockwise));
        auto textOrigin = LayoutPoint { visualLeft, adjustedPaintOffset.y() + fontCascade.metricsOfPrimaryFont().ascent() };
        GlyphPainter::drawBidiText(context, fontCascade, textRun, roundPointToDevicePixels(textOrigin, documentState().deviceScaleFactor));
        context.concatCTM(Paint::rotation(rotationRect, RotationDirection::Counterclockwise));
    }
}

void RenderImage::paintReplaced(PaintInfo& paintInfo, const LayoutPoint& paintOffset) const
{
    ASSERT(!isSkippedContentRoot(*this));

    GraphicsContext& context = paintInfo.context();
    if (context.invalidatingImagesWithAsyncDecodes()) {
        if (RefPtr styleImage = m_styleImage; styleImage && existingStyleImageClient() && styleImage->isClientWaitingForAsyncDecoding(protect(*existingStyleImageClient())))
            styleImage->removeAllClientsWaitingForAsyncDecoding();
        return;
    }

    auto contentBoxRect = this->contentBoxRect();
    float deviceScaleFactor = documentState().deviceScaleFactor;
    LayoutUnit missingImageBorderWidth(1 / deviceScaleFactor);

    if (isDeferredImage(element()))
        return;

    if (context.detectingContentfulPaint()) {
        if (!context.contentfulPaintDetected() && cachedImage() && protect(cachedImage())->canRender() && !contentBoxRect.isEmpty())
            context.setContentfulPaintDetected();
        return;
    }

    if (!m_styleImage || shouldDisplayBrokenImageIcon()) {
        paintMissingImageState(paintInfo, paintOffset);
        return;
    }
    
    if (contentBoxRect.isEmpty())
        return;

    bool showBorderForIncompleteImage = pageSettings().incompleteImageBorderEnabled;

    RefPtr styleImage = m_styleImage;
    if (!styleImage || !styleImage->canDrawAtSize(*this, FloatSize { contentBoxRect.size() })) {
        if (showBorderForIncompleteImage)
            paintIncompleteImageOutline(paintInfo, paintOffset, missingImageBorderWidth);

        if (paintInfo.phase == PaintPhase::Foreground)
            protect(page())->addRelevantUnpaintedObject(*this, visualOverflowRect());
        return;
    }

    contentBoxRect.moveBy(paintOffset);

    auto naturalDimensions = zoomedNaturalDimensions();
    auto replacedContentRect = this->replacedContentRect(naturalDimensions);
    auto concreteObjectSize = concreteObjectSizeForPainting(replacedContentRect);
    auto paintRect = replacedContentPaintRect(replacedContentRect, naturalDimensions);

    replacedContentRect.moveBy(paintOffset);
    paintRect.moveBy(paintOffset);

    float snappingScaleFactor = documentState().pixelSnappingScaleFactor;
    bool clip = !contentBoxRect.contains(paintRect);
    GraphicsContextStateSaver stateSaver(context, clip);
    if (clip)
        context.clip(snapRectToDevicePixels(contentBoxRect, snappingScaleFactor));

    ImageDrawResult result = paintIntoRect(paintInfo, snapRectToDevicePixels(paintRect, snappingScaleFactor), concreteObjectSize);

    if (showBorderForIncompleteImage && (result != ImageDrawResult::DidDraw || (cachedImage() && cachedImage()->isLoading())))
        paintIncompleteImageOutline(paintInfo, paintOffset, missingImageBorderWidth);

    if (cachedImage() && paintInfo.phase == PaintPhase::Foreground && !context.paintingDisabled()) {
        // For now, count images as unpainted if they are still progressively loading. We may want
        // to refine this in the future to account for the portion of the image that has painted.
        LayoutRect visibleRect = intersection(replacedContentRect, contentBoxRect);
        if (cachedImage()->isLoading() || result == ImageDrawResult::DidRequestDecoding)
            protect(page())->addRelevantUnpaintedObject(*this, visibleRect);
        else
            protect(page())->addRelevantRepaintedObject(*this, visibleRect);

        if (protect(cachedImage())->currentFrameIsComplete()) {
            if (auto styleable = Styleable::fromRenderer(*this)) {
                auto localVisibleRect = visibleRect;
                localVisibleRect.moveBy(-paintOffset);
                protect(document())->didPaintImage(styleable->element, styleImage.get(), localVisibleRect);
            }
        }
    }
}

void RenderImage::paintAreaElementFocusRing(PaintInfo& paintInfo, const LayoutPoint& origin) const
{
    if (!m_imageMap || !m_imageMapFocusRing)
        return;

    if (documentState().printing || !frame().selection().isFocusedAndActive())
        return;

    if (paintInfo.context().paintingDisabled() && !paintInfo.context().performingPaintInvalidation())
        return;

    auto& focusRing = *m_imageMapFocusRing;
    auto outlineWidth = Style::evaluate<float>(focusRing.outlineWidth, focusRing.zoom, documentState().deviceScaleFactor);
    if (!outlineWidth)
        return;

    // Even if the theme handles focus ring drawing for entire elements, it won't do it for
    // an area within an image, so we don't call RenderTheme::supportsFocusRing here.
    auto path = m_imageMap->areas()[focusRing.areaIndex].shape.path(borderBoxSize());
    if (path.isEmpty())
        return;

    AffineTransform zoomTransform;
    zoomTransform.scale(style().usedZoom());
    path.transform(zoomTransform);

    path.translate(toFloatSize(origin));

    auto styleOptions = styleColorOptions(StyleColorOptionsPurpose::Rendering);
    styleOptions.add(StyleColorOptions::UseSystemAppearance);
    paintInfo.context().drawFocusRing(path, outlineWidth, RenderTheme::singleton().focusRingColor(styleOptions), style().usedZoom());
}

void RenderImage::setImageMap(RefPtr<ImageMap>&& imageMap, std::optional<ImageMapFocusRing> focusRing)
{
    auto focusRingShape = [](const ImageMap* map, const std::optional<ImageMapFocusRing>& ring) -> const ImageMapAreaShape* {
        return map && ring ? &map->areas()[ring->areaIndex].shape : nullptr;
    };
    auto* oldShape = focusRingShape(m_imageMap.get(), m_imageMapFocusRing);
    auto* newShape = focusRingShape(imageMap.get(), focusRing);
    bool focusRingChanged = m_imageMapFocusRing != focusRing || (oldShape && newShape && *oldShape != *newShape);

    m_imageMap = WTF::move(imageMap);
    m_imageMapFocusRing = focusRing;
    // It would be more efficient to only repaint the focus ring rectangle.
    if (focusRingChanged && parent())
        repaint();
}

RefPtr<NativeImage> RenderImage::createNativeImageAsPainted(float deviceScaleFactor, const FloatSize& maximumSize)
{
    auto contentBoxRect = this->contentBoxRect();
    if (contentBoxRect.isEmpty())
        return nullptr;

    FloatSize contentBoxSize = contentBoxRect.size();
    auto scaleFactor = deviceScaleFactor * std::min({ 1.0f, maximumSize.width() / contentBoxSize.width(), maximumSize.height() / contentBoxSize.height() });

    // FIXME: <https://webkit.org/b/329173> We should not have to hardcode the sRGB colorspace here.
    RefPtr imageBuffer = ImageBuffer::create(contentBoxRect.size(), RenderingMode::Unaccelerated, RenderingPurpose::Snapshot, scaleFactor, ColorSpace::SRGB(), PixelFormat::BGRA8);
    if (!imageBuffer)
        return nullptr;

    auto& context = imageBuffer->context();
    context.translate(-contentBoxRect.x().toFloat(), -contentBoxRect.y().toFloat());

    auto paintRect = replacedContentPaintRect();
    if (!contentBoxRect.contains(paintRect))
        context.clip(snapRectToDevicePixels(contentBoxRect, scaleFactor));

    PaintInfo paintInfo(context, LayoutRect::infiniteRect(), PaintPhase::Foreground, PaintBehavior::Snapshotting);
    if (paintIntoRect(paintInfo, snapRectToDevicePixels(paintRect, scaleFactor)) != ImageDrawResult::DidDraw)
        return nullptr;

    return ImageBuffer::sinkIntoNativeImage(WTF::move(imageBuffer));
}

ImageDrawResult RenderImage::paintIntoRect(PaintInfo& paintInfo, const FloatRect& rect) const
{
    return paintIntoRect(paintInfo, rect, concreteObjectSizeForPainting());
}

ImageDrawResult RenderImage::paintIntoRect(PaintInfo& paintInfo, const FloatRect& rect, const ConcreteObjectSize& concreteObjectSize) const
{
    if (isShowingMissingOrImageError() || rect.width() <= 0 || rect.height() <= 0)
        return ImageDrawResult::DidNothing;

    RefPtr styleImage = m_styleImage;
    if (!styleImage || !styleImage->canDrawAtSize(*this, rect.size()))
        return ImageDrawResult::DidNothing;

    if (paintInfo.paintBehavior.contains(PaintBehavior::RecordCanvasDrawable) && !styleImage->isOriginClean(protect(protect(document())->securityOrigin())))
        return ImageDrawResult::DidNothing;

    RefPtr cachedImage = this->cachedImage();

#if ENABLE(ADAPTIVE_DARK_MODE)
    auto invertContent = [&] {
        if (styleImage->drawsSVGImage())
            return AXCustomColorModeController::shouldInvertSVGImage(*this, *styleImage) ? InvertContent::Yes : InvertContent::No;

        if (AXCustomColorModeController::shouldForceInvertBitmapImage(*this, *styleImage))
            return InvertContent::Forced;

        return AXCustomColorModeController::shouldInvertContentImage(*this, rect.size()) ? InvertContent::Yes : InvertContent::No;
    };
#endif

    ImageDrawDescriptor descriptor {
        concreteObjectSize,
        styleImage->renditionOptionsForRenderer(*this),
        CompositeOperator::SourceOver,
        styleImage->decodingModeForImageDraw(*this, paintInfo),
        imageOrientation(),
        styleImage->interpolationQualityForImageDraw(paintInfo.context(), *this, concreteObjectSize, styleImage.get(), LayoutSize(rect.size())),
        pageSettings().imageSubsamplingEnabled ? AllowImageSubsampling::Yes : AllowImageSubsampling::No,
        pageSettings().showDebugBorders ? ShowDebugBackground::Yes : ShowDebugBackground::No,
#if ENABLE(ADAPTIVE_DARK_MODE)
        invertContent(),
#endif
#if USE(SKIA)
        StrictImageClamping::No,
#endif
        paintInfo.paintBehavior.contains(PaintBehavior::DrawsHDRContent) ? DrawsHDRContent::Yes : DrawsHDRContent::No,
        pageSettings().hdrAcceleratedApplyGainMapEnabled ? AllowAcceleratedApplyGainMap::Yes : AllowAcceleratedApplyGainMap::No,
        style().dynamicRangeLimit().toPlatformDynamicRangeLimit()
    };

    auto drawResult = ImageDrawResult::DidNothing;
#if ENABLE(MULTI_REPRESENTATION_HEIC)
    if (cachedImage && isMultiRepresentationHEIC())
        drawResult = protect(cachedImage->image())->adapter().drawMultiRepresentationHEIC(paintInfo.context(), style().fontCascade().primaryFont(), rect, descriptor);
#endif

    if (drawResult == ImageDrawResult::DidNothing)
        drawResult = styleImage->draw(paintInfo.context(), *this, descriptor, rect, FloatRect { { }, concreteObjectSize.size() });

    if (drawResult == ImageDrawResult::DidRequestDecoding)
        protect(m_styleImage.get())->addClientWaitingForAsyncDecoding(protect(styleImageClient()));

#if USE(SYSTEM_PREVIEW)
    RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element());
    if (RefPtr cachedImage = this->cachedImage(); cachedImage && imageElement && imageElement->isSystemPreviewImage() && drawResult == ImageDrawResult::DidDraw && imageElement->document().settings().systemPreviewEnabled())
        theme().paintSystemPreviewBadge(protect(cachedImage->image())->nativeImage(ImageDrawDescriptor { concreteObjectSize, descriptor.rendition }), paintInfo, rect);
#endif

    if (drawResult != ImageDrawResult::DidNothing && element() && !paintInfo.context().paintingDisabled())
        protect(element())->setHasEverPaintedImages(true);

    return drawResult;
}

bool RenderImage::foregroundIsKnownToBeOpaqueInRect(const LayoutRect& localRect, unsigned maxDepthToTest) const
{
    UNUSED_PARAM(maxDepthToTest);
    if (!cachedImage() || imageErrorOccurred())
        return false;
    if (cachedImage() && !cachedImage()->isLoaded())
        return false;
    if (!contentBoxRect().contains(localRect))
        return false;
    auto backgroundClip = style().backgroundLayers().usedFirst().clip();
    // Background paints under borders.
    if (backgroundClip == FillBox::BorderBox && style().border().hasBorder() && !borderObscuresBackground())
        return false;
    // Background shows in padding area.
    if ((backgroundClip == FillBox::BorderBox || backgroundClip == FillBox::PaddingBox) && !Style::isKnownZero(style().paddingBox()))
        return false;
    // Object-fit may leave parts of the content box empty.
    if (auto objectFit = style().objectFit(); objectFit != ObjectFit::Fill && objectFit != ObjectFit::Cover)
        return false;

    // object-view-box's inset() can be negative, making the view box a superset of the natural
    // size, in which case the painted image is smaller than replacedContentRect() and leaves gaps.
    if (!objectViewBoxIsContainedWithinNaturalSize())
        return false;

    if (style().objectPosition() != Style::ComputedStyle::initialObjectPosition())
        return false;

    // Check for image with alpha.
    return cachedImage() && protect(cachedImage())->currentFrameKnownToBeOpaque();
}

bool RenderImage::computeBackgroundIsKnownToBeObscured(const LayoutPoint& paintOffset) const
{
    if (!hasBackground())
        return false;

    LayoutRect paintedExtent;
    if (!getBackgroundPaintedExtent(paintOffset, paintedExtent))
        return false;
    return foregroundIsKnownToBeOpaqueInRect(paintedExtent, 0);
}

LayoutUnit RenderImage::minimumReplacedHeight() const
{
    return imageErrorOccurred() ? naturalSizeWithDefaultObjectSizeFallback().height() : 0_lu;
}

void RenderImage::setAltText(const String& elementAltText, bool hasImageElementAltAttribute)
{
    // We check isNull() and not isEmpty() because we don't want to override empty-string
    // alt text provided by the element.
    auto altText = elementAltText.isNull() ? style().content().altText() : elementAltText;
    if (m_altText == altText && m_hasImageElementAltAttribute == hasImageElementAltAttribute)
        return;
    m_altText = WTF::move(altText);
    m_hasImageElementAltAttribute = hasImageElementAltAttribute;

    // The alt text affects the size and painting of a broken image.
    if (parent() && imageErrorOccurred())
        repaintOrMarkForLayout(setImageSizeForAltText(protect(cachedImage())));
}

String RenderImage::altText() const
{
    if (!isAnonymous())
        return m_altText;

    for (CheckedPtr<const RenderElement> ancestor = this; ancestor; ancestor = ancestor->parent()) {
        if (ancestor->style().pseudoElementType())
            return RenderCounter::altText(*ancestor);
        if (!ancestor->isAnonymous())
            break;
    }
    return nullString();
}

bool RenderImage::canHaveChildren() const
{
    return hasShadowContent();
}

void RenderImage::layout()
{
#if ENABLE(ADAPTIVE_DARK_MODE)
    view().setSmartImageResizerNeedsUpdate();
#endif

    // Recomputing overflow is required only when child content is present.
    if (needsSimplifiedNormalFlowLayoutOnly() && !hasShadowContent()) {
        clearNeedsLayout();
        return;
    }

    ASSERT(usesImageNaturalDimensions() == shouldUseImageNaturalDimensions());

    StackStats::LayoutCheckPoint layoutCheckPoint;

    LayoutSize oldSize = contentBoxRect().size();
    RenderReplaced::layout();

    if (hasShadowContent())
        layoutShadowContent(oldSize);

#if ENABLE(SPATIAL_SCENE_SELECTION)
    if (contentBoxRect().size() != oldSize) {
        if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element()))
            protect(page())->spatialSceneSelector().scheduleReconsideration(*imageElement);
    }
#endif

    if (contentBoxRect().size().width() == oldSize.width())
        return;

    // https://html.spec.whatwg.org/multipage/images.html#relevant-mutations
    // "If the element allows auto-sizes: ... its concrete object size width changes"
    if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element())) {
        if (imageElement->allowsAutoSizes())
            imageElement->scheduleAutoSizesResolution();
    }
}

FloatSize RenderImage::preferredAspectRatioAsSize() const
{
    // Size containment suppresses intrinsic dimensions from content, but the
    // aspect ratio from the CSS aspect-ratio property is still available via the
    // base class (which doesn't query image data).
    if (shouldApplySizeOrInlineSizeContainment())
        return RenderReplaced::preferredAspectRatioAsSize();

    auto ratioFromStyle = [&] {
        return FloatSize::narrowPrecision(style().aspectRatioLogicalWidth().value, style().aspectRatioLogicalHeight().value);
    };

    if (isShowingAltText()) {
        if (style().aspectRatio().hasRatio() && style().display() != Style::DisplayType::InlineFlow)
            return ratioFromStyle();
        return { };
    }

    if (shouldDisplayBrokenImageIcon() && !imageRepresentsNothing()) {
        if (style().aspectRatio().hasRatio())
            return ratioFromStyle();

        return { 1.0, 1.0 };
    }

    return RenderReplaced::preferredAspectRatioAsSize();
}

} // namespace WebCore
