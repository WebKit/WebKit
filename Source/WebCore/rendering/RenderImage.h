/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2006 Allan Sandfeld Jensen (kde@carewolf.com) 
 *           (C) 2006-2026 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2004, 2005, 2006, 2007, 2009, 2010, 2011 Apple Inc. All rights reserved.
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

#include <WebCore/ImageMap.h>
#include <WebCore/NaturalDimensions.h>
#include <WebCore/RenderReplaced.h>
#include <WebCore/StyleImage.h>
#include <wtf/Platform.h>

namespace WebCore {

class ConcreteObjectSize;
class GraphicsContext;
class ImageBuffer;
class NativeImage;
class RenderTreeUpdater;
class ShareableBitmap;

struct DrawableImage;

enum ImageSizeChangeType {
    ImageSizeChangeNone,
    ImageSizeChangeForAltText
};

struct CreateShareableBitmapFromImageOptions {
    enum class AllowAnimatedImages : bool { No, Yes };
    enum class UseSnapshotForTransparentImages : bool { No, Yes };
    enum class ResultColorSpace : bool { Screen, FromImage };

    std::optional<FloatSize> screenSizeInPixels;
    AllowAnimatedImages allowAnimatedImages { AllowAnimatedImages::Yes };
    UseSnapshotForTransparentImages useSnapshotForTransparentImages { UseSnapshotForTransparentImages::No };
    ResultColorSpace resultColorSpace { ResultColorSpace::Screen };
};

namespace Paint {
class ReplacedPainter;
}

class RenderImage : public RenderReplaced {
    WTF_MAKE_TZONE_ALLOCATED(RenderImage);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderImage);
    friend class StyleChangeInvalidation;
    friend class Paint::ReplacedPainter;
    friend class RenderTreeUpdater;
public:
    RenderImage(Type, Element&, UniqueRef<Style::ComputedStyle>&&, Style::Image* = nullptr);
    RenderImage(Type, Document&, UniqueRef<Style::ComputedStyle>&&, Style::Image* = nullptr);
    virtual ~RenderImage();

    Style::Image* styleImage() const LIFETIME_BOUND { return m_styleImage.get(); }
    CachedImage* cachedImage() const { return m_styleImage ? m_styleImage->cachedImage() : nullptr; }
    void setImage(RefPtr<Style::Image>&&);
    void initializeLoadedImage();
    void resetImageAnimation() { resetLoadedImageAnimation(protect(m_styleImage).get()); }

    bool hasDecodedImage() const { return m_styleImage && protect(m_styleImage)->hasDecodedImage(); }
    bool imageErrorOccurred() const { return m_styleImage && m_styleImage->errorOccurred(); }
    NaturalDimensions imageNaturalDimensions() const;

    ImageSizeChangeType setImageSizeForAltText(CachedImage* newImage = nullptr);

    const ImageMap* imageMap() const LIFETIME_BOUND { return m_imageMap.get(); }
    const std::optional<ImageMapFocusRing>& imageMapFocusRing() const LIFETIME_BOUND { return m_imageMapFocusRing; }

    void collectSelectionGeometries(Vector<SelectionGeometry>&, unsigned, unsigned) override;

    void setIsGeneratedContent(bool generated = true) { m_isGeneratedContent = generated; }

    bool isGeneratedContent() const { return m_isGeneratedContent; }

    WEBCORE_EXPORT String altText() const;

    void setHasShadowControls(bool hasShadowControls) { m_hasShadowControls = hasShadowControls; }
    void setHasImageOverlay() { m_hasImageOverlay = true; }
    
    bool isShowingMissingOrImageError() const;
    bool isShowingAltText() const;

    virtual bool shouldDisplayBrokenImageIcon() const;

    String accessibilityDescription() const;

#if ENABLE(MULTI_REPRESENTATION_HEIC)
    bool isMultiRepresentationHEIC() const;
#endif

    void repaintOrMarkForLayout(ImageSizeChangeType, const IntRect* = nullptr);

    WEBCORE_EXPORT std::optional<FloatSize> usedImageSize() const final;

    // FIXME: Condense these into fewer concrete categories of sizing algorithms once we know all the different sizing rules needed.
    ConcreteObjectSize concreteObjectSizeForPainting() const;
    static ConcreteObjectSize concreteObjectSizeForPainting(const LayoutRect& replacedContentRect);
    ConcreteObjectSize concreteObjectSizeForInteractionRegion() const;
    WEBCORE_EXPORT ConcreteObjectSize concreteObjectSizeForPasteboard() const;
    ConcreteObjectSize concreteObjectSizeForAccessibility() const;
    ConcreteObjectSize concreteObjectSizeForImageAnalysis() const;
    ConcreteObjectSize concreteObjectSizeForDragImageOriginalSizeComparison() const;
    WEBCORE_EXPORT ConcreteObjectSize concreteObjectSizeForPositionInformation() const;
    WEBCORE_EXPORT ConcreteObjectSize concreteObjectSizeForElementImage() const;

    // FIXME: Condense these into fewer concrete categories of drawable images once we know all the different behaviors needed.
    WEBCORE_EXPORT std::optional<DrawableImage> drawableImageForPasteboard() const;
    WEBCORE_EXPORT std::optional<DrawableImage> drawableImageForElementImage() const;
    std::optional<DrawableImage> drawableImageForAccessibility() const;

    // FIXME: Condense these into fewer concrete categories of bitmap extraction once we know all the different behaviors needed.
    WEBCORE_EXPORT RefPtr<ShareableBitmap> createShareableBitmapForHitTestResult() const;
    WEBCORE_EXPORT RefPtr<ShareableBitmap> createShareableBitmapForPositionInformation(FloatSize screenSizeInPixels) const;
    WEBCORE_EXPORT RefPtr<ShareableBitmap> createShareableBitmapForImageBitmapRequest() const;
    WEBCORE_EXPORT RefPtr<ShareableBitmap> createShareableBitmapForFullScreen() const;
    WEBCORE_EXPORT RefPtr<ShareableBitmap> createShareableBitmapForImageServices() const;
    WEBCORE_EXPORT Ref<NativePromise<Ref<ShareableBitmap>, void>> createShareableBitmapAsyncForImageAnalysis(CreateShareableBitmapFromImageOptions::UseSnapshotForTransparentImages) const;

    // Returns an image as `paint()` would draw it. Sized and placed respecting 'object-fit', 'object-position', 'object-view-box', and orientation, and clipped to the content box.
    RefPtr<NativeImage> createNativeImageAsPainted(float deviceScaleFactor, const FloatSize& maximumSize);

    FloatSize preferredAspectRatioAsSize() const final;

protected:
    RenderImage(Type, Element&, UniqueRef<Style::ComputedStyle>&&, OptionSet<ReplacedFlag>, Style::Image* = nullptr);
    void willBeDestroyed() override;

#if ENABLE(ADAPTIVE_DARK_MODE)
    void insertedIntoTree() override;
#endif

    bool foregroundIsKnownToBeOpaqueInRect(const LayoutRect& localRect, unsigned maxDepthToTest) const override;

    void imageChanged(const Style::Image&, const IntRect* = nullptr) override;
    void forEachStyleImage(NOESCAPE const ScopedLambda<void(Style::Image&)>&) override final;

    ImageDrawResult paintIntoRect(PaintInfo&, const FloatRect&) const;
    ImageDrawResult paintIntoRect(PaintInfo&, const FloatRect&, const ConcreteObjectSize&) const;
    void layout() override;

    void naturalSizeChanged() override;

    NaturalDimensions zoomedNaturalDimensions() const final;
    NaturalSize zoomedNaturalLogicalSize() const final;
    bool usesImageNaturalDimensions() const { return !!m_zoomedNaturalDimensions; }
    NaturalDimensions zoomedNaturalDimensionsWithoutImage() const { return m_zoomedNaturalDimensionsWithoutImage; }
    void setZoomedNaturalDimensionsWithoutImage(NaturalDimensions naturalDimensions) { m_zoomedNaturalDimensionsWithoutImage = naturalDimensions; }

    virtual bool shouldUseImageNaturalDimensions() const;
    bool updateZoomedNaturalDimensions();

    NaturalDimensions imageNaturalDimensionsInImagePixels() const;
    ConcreteObjectSize defaultConcreteObjectSize() const;
    ConcreteObjectSize defaultConcreteObjectSize(NaturalDimensions) const;
    std::optional<DrawableImage> drawableImage(ConcreteObjectSize) const;

    virtual RefPtr<ShareableBitmap> createShareableBitmap(const CreateShareableBitmapFromImageOptions& = { }) const;
    virtual Ref<NativePromise<Ref<ShareableBitmap>, void>> createShareableBitmapAsync(const CreateShareableBitmapFromImageOptions& = { }) const;

private:
    // A null element alt text falls back to the alt text in the content property.
    void setAltText(const String& elementAltText, bool hasImageElementAltAttribute);
    void setImageMap(RefPtr<ImageMap>&&, std::optional<ImageMapFocusRing>);

    ASCIILiteral renderName() const override { return "RenderImage"_s; }

    bool canHaveChildren() const override;

    bool isImage() const override { return true; }

    void paintReplaced(PaintInfo&, const LayoutPoint&) const override;
    void paintIncompleteImageOutline(PaintInfo&, LayoutPoint, LayoutUnit) const;
    void paintMissingImageState(PaintInfo&, const LayoutPoint&) const;

    bool computeBackgroundIsKnownToBeObscured(const LayoutPoint& paintOffset) const final;

    LayoutUnit minimumReplacedHeight() const override;

    void imageFinishedLoading(const Style::Image&) override final;

    IntSize imageSizeForError(CachedImage*) const;

    NaturalDimensions zoomedImageNaturalDimensions() const;
    bool shouldUseLegacyGeneratedImageSizing() const;

    // Update the size of the image to be rendered. Object-fit may cause this to be different from the CSS box's content rect.
    IntSize imageContainerSize() const;

    void paintAreaElementFocusRing(PaintInfo&, const LayoutPoint& origin) const;

    bool hasShadowContent() const { return m_hasShadowControls || m_hasImageOverlay; }

    bool imageRepresentsNothing() const;
    bool hasFallbackContent() const;

    bool needsToSetSizeForAltText() const { return m_needsToSetSizeForAltText; }
    void setNeedsToSetSizeForAltText(bool needsToSetSizeForAltText) { m_needsToSetSizeForAltText = needsToSetSizeForAltText; }

    // The alt text of the element; 'content'-derived alt lives in style data.
    String m_altText;
    RefPtr<Style::Image> m_styleImage;
    RefPtr<ImageMap> m_imageMap;
    std::optional<ImageMapFocusRing> m_imageMapFocusRing;
    bool m_needsToSetSizeForAltText { false };
    bool m_isGeneratedContent { false };
    bool m_hasImageElementAltAttribute { false };
    bool m_hasShadowControls { false };
    bool m_hasImageOverlay { false };
    std::optional<NaturalDimensions> m_zoomedNaturalDimensions;
    // The natural dimensions of the alt text, the broken image icon or a video.
    NaturalDimensions m_zoomedNaturalDimensionsWithoutImage { NaturalDimensions::zero() };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderImage, isRenderImage())
