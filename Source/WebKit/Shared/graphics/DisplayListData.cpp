/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "config.h"
#include "DisplayListData.h"

#if ENABLE(GPU_PROCESS)

#include "SharedFont.h"
#include <WebCore/DisplayListRecorderImpl.h>
#include <WebCore/DisplayListResourceCache.h>
#include <WebCore/FEImage.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/NativeImage.h>
#include <WebCore/Pattern.h>
#include <wtf/Borrow.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>

namespace WebKit {
using namespace WebCore;

namespace {

class DisplayListDataEncoder {
public:
    std::optional<DisplayListData> encode(const DisplayList::DisplayList& displayList)
    {
        if (!encodeDisplayList(displayList))
            return std::nullopt;
        return DisplayListData { WTF::move(m_customFonts), WTF::move(m_fonts), WTF::move(m_nativeImages), WTF::move(m_imageBuffers), WTF::move(m_pdfDocuments), WTF::move(m_bottomUpDisplayLists) };
    }

private:
    std::optional<uint64_t> encodeDisplayList(const DisplayList::DisplayList& displayList)
    {
        if (auto iterator = m_indices.find(&displayList); iterator != m_indices.end())
            return iterator->value;

        // A placeholder can draw anything, including a display list that draws it.
        if (!m_displayListsBeingEncoded.add(Ref { displayList }).isNewEntry)
            return std::nullopt;

        Vector<DisplayListDataItem> items;
        bool success = appendItems(displayList.items(), items);
        m_displayListsBeingEncoded.remove(&displayList);
        if (!success)
            return std::nullopt;

        m_bottomUpDisplayLists.append(WTF::move(items));
        uint64_t index = m_bottomUpDisplayLists.size() - 1;
        m_indices.add(Ref { displayList }, index);
        return index;
    }

    bool appendItems(std::span<const DisplayList::Item> items, Vector<DisplayListDataItem>& result)
    {
        for (auto& item : items) {
            if (!appendItem(item, result))
                return false;
        }
        return true;
    }

    bool appendItem(const DisplayList::Item& item, Vector<DisplayListDataItem>& result)
    {
        return WTF::switchOn(item,
            [&](const DisplayList::DrawDisplayList& item) {
                auto index = encodeDisplayList(item.displayList());
                if (!index)
                    return false;
                result.append(DisplayList::DrawDisplayList { *index });
                return true;
            },
            [&](const DisplayList::DrawPlaceholder& item) {
                Ref recorder = DisplayList::RecorderImpl::create(FloatRect { });
                item.apply(recorder.get());
                Ref contents = recorder->takeDisplayList();
                return appendItems(contents->items(), result);
            },
            [&](const DisplayList::DrawGlyphs& item) {
                Ref font = item.font();
                auto glyphs = item;
                glyphs.setFontIndex(fontIndex(font));
                result.append(WTF::move(glyphs));
                return true;
            },
            [&](const DisplayList::DrawSystemImage& item) {
#if USE(SYSTEM_PREVIEW)
                if (item.systemImage().systemImageType() == SystemImageType::ARKitBadge)
                    return false;
#endif
                result.append(item);
                return true;
            },
            [&](const DisplayList::SetState& item) {
                DisplayListDataSetState setState { item.state(), std::nullopt, std::nullopt };
                if (!movePatternOut(setState.state.fillBrush(), setState.fillPattern) || !movePatternOut(setState.state.strokeBrush(), setState.strokePattern))
                    return false;
                result.append(WTF::move(setState));
                return true;
            },
            [&](const DisplayList::DrawFilteredImageBuffer& item) {
                if (RefPtr sourceImage = item.sourceImage(); sourceImage && !addImage(*sourceImage))
                    return false;
                Ref filter = item.filter();
                for (auto& effect : filter->effectsOfType(FilterFunction::Type::FEImage)) {
                    Ref feImage = downcast<FEImage>(effect);
                    if (!addImage(feImage->sourceImage()))
                        return false;
                }
                result.append(item);
                return true;
            },
            [&](const DisplayList::ClipToNativeImage& item) {
                return appendItemWithImage(item, protect(item.nativeImage()), result);
            },
            [&](const DisplayList::DrawImageBuffer& item) {
                return appendItemWithImage(item, protect(item.imageBuffer()), result);
            },
            [&](const DisplayList::DrawNativeImage& item) {
                return appendItemWithImage(item, protect(item.nativeImage()), result);
            },
            [&](const DisplayList::DrawPatternNativeImage& item) {
                return appendItemWithImage(item, protect(item.nativeImage()), result);
            },
            [&](const DisplayList::DrawPatternImageBuffer& item) {
                return appendItemWithImage(item, protect(item.imageBuffer()), result);
            },
            [&](const DisplayList::DrawPDFPage& item) {
                Ref document = item.document();
                if (m_pdfDocumentIdentifiers.add(document->renderingResourceIdentifier()).isNewEntry)
                    m_pdfDocuments.append({ document->renderingResourceIdentifier(), Ref { document->data() } });
                result.append(item);
                return true;
            },
#if USE(SKIA)
            [](const DisplayList::DrawTextBlob&) { return false; },
#endif
            [&](const auto& item) {
                result.constructAndAppend(WTF::InPlaceType<std::decay_t<decltype(item)>>, item);
                return true;
            });
    }

    bool appendItemWithImage(const auto& item, const auto& image, Vector<DisplayListDataItem>& result)
    {
        if (!addImage(image.get()))
            return false;
        result.append(item);
        return true;
    }

    // Moves the pattern of a pattern brush into `result`, with its tile image by identifier, and leaves a color brush.
    bool movePatternOut(SourceBrush& brush, std::optional<DisplayListDataPattern>& result)
    {
        RefPtr pattern = brush.pattern();
        if (!pattern)
            return true;
        Ref tileImage = pattern->tileImage();
        if (!addImage(tileImage.get()))
            return false;
        result = DisplayListDataPattern { tileImage->renderingResourceIdentifier(), pattern->parameters() };
        brush = SourceBrush { brush.color() };
        return true;
    }

    bool addImage(const SourceImage& image)
    {
        if (RefPtr nativeImage = image.nativeImageIfExists())
            return addImage(*nativeImage);
        if (RefPtr imageBuffer = image.imageBufferIfExists())
            return addImage(*imageBuffer);
        return false;
    }

    bool addImage(const NativeImage& image)
    {
        auto identifier = image.renderingResourceIdentifier();
        if (m_imageIdentifiers.contains(identifier))
            return true;
        auto handle = createHandle(image);
        if (!handle)
            return false;
        m_nativeImages.append(DisplayListDataNativeImage { identifier, WTF::move(*handle) });
        m_imageIdentifiers.add(identifier);
        return true;
    }

    bool addImage(ImageBuffer& imageBuffer)
    {
        auto identifier = imageBuffer.renderingResourceIdentifier();
        if (m_imageIdentifiers.contains(identifier))
            return true;
        RefPtr image = imageBuffer.copyNativeImage();
        if (!image)
            return false;
        auto handle = createHandle(*image);
        if (!handle)
            return false;
        m_imageBuffers.append(DisplayListDataImageBuffer { identifier, WTF::move(*handle), imageBuffer.parameters() });
        m_imageIdentifiers.add(identifier);
        return true;
    }

    static std::optional<ShareableBitmapHandle> createHandle(const NativeImage& image)
    {
        RefPtr<ShareableBitmap> bitmap;
#if USE(CG)
        bitmap = ShareableBitmap::createFromImagePixels(image);
#endif
        if (!bitmap)
            bitmap = image.toShareableBitmap();
        if (!bitmap)
            return std::nullopt;
        return bitmap->createReadOnlyHandle();
    }

    uint64_t fontIndex(const FontBase& font)
    {
        return m_fontIndices.ensure(Ref { font }, [&] {
            std::optional<uint64_t> customFontIndex;
            if (RefPtr customFont = font.platformData().customPlatformData()) {
                customFontIndex = m_customFontIndices.ensure(Ref { *customFont }, [&] {
                    m_customFonts.append(customFont->serializedData());
                    return m_customFonts.size() - 1;
                }).iterator->value;
            }
            m_fonts.append(DisplayListDataFont { font.attributes(), font.platformData().attributes(), customFontIndex });
            return m_fonts.size() - 1;
        }).iterator->value;
    }

    Vector<FontCustomPlatformSerializedData> m_customFonts;
    Vector<DisplayListDataFont> m_fonts;
    Vector<DisplayListDataNativeImage> m_nativeImages;
    Vector<DisplayListDataImageBuffer> m_imageBuffers;
    Vector<DisplayListDataPDFDocument> m_pdfDocuments;
    Vector<Vector<DisplayListDataItem>> m_bottomUpDisplayLists;
    HashMap<Ref<const FontCustomPlatformData>, uint64_t> m_customFontIndices;
    HashMap<Ref<const FontBase>, uint64_t> m_fontIndices;
    HashSet<RenderingResourceIdentifier> m_imageIdentifiers;
    HashSet<RenderingResourceIdentifier> m_pdfDocumentIdentifiers;
    HashMap<Ref<const DisplayList::DisplayList>, uint64_t> m_indices;
    HashSet<Ref<const DisplayList::DisplayList>> m_displayListsBeingEncoded;
};

} // namespace

static bool cacheFonts(DisplayList::ResourceCache& resourceCache, const Vector<FontCustomPlatformSerializedData>& customFontData, const Vector<DisplayListDataFont>& fontData, bool shouldUseLockdownFontParser)
{
    Vector<Ref<FontCustomPlatformData>> customFonts(ReserveCapacityTag { }, customFontData.size());
    for (auto data : borrow(customFontData)) {
        auto customFont = FontCustomPlatformData::tryMakeFromSerializationData(WTF::move(data), shouldUseLockdownFontParser);
        if (!customFont)
            return false;
        customFonts.append(WTF::move(*customFont));
    }

    for (auto& data : borrow(fontData)) {
        RefPtr<FontCustomPlatformData> customFont;
        if (data.customFontIndex) {
            if (*data.customFontIndex >= customFonts.size())
                return false;
            customFont = customFonts[*data.customFontIndex].ptr();
        }
        auto platformData = FontPlatformData::create(data.platformData, customFont.get());
        resourceCache.appendFont(SharedFont::create(platformData, data.attributes.origin, data.attributes.isInterstitial, data.attributes.visibility, data.attributes.isTextOrientationFallback, data.attributes.isSmallCapsFace, data.attributes.renderingResourceIdentifier));
    }
    return true;
}

static RefPtr<NativeImage> createNativeImage(ShareableBitmapHandle&& handle)
{
    RefPtr bitmap = ShareableBitmap::create(WTF::move(handle), SharedMemory::Protection::ReadOnly);
    if (!bitmap)
        return nullptr;
    return NativeImage::create(bitmap->createPlatformImage(DontCopyBackingStore, ShouldInterpolate::Yes));
}

static bool cacheNativeImages(DisplayList::ResourceCache& resourceCache, Vector<DisplayListDataNativeImage>&& nativeImages)
{
    for (auto& data : borrow(nativeImages)) {
        RefPtr nativeImage = createNativeImage(WTF::move(data.handle));
        if (!nativeImage || !resourceCache.cacheNativeImage(data.identifier, nativeImage.releaseNonNull()))
            return false;
    }
    return true;
}

static bool cacheImageBuffers(DisplayList::ResourceCache& resourceCache, Vector<DisplayListDataImageBuffer>&& imageBuffers)
{
    for (auto& data : borrow(imageBuffers)) {
        RefPtr nativeImage = createNativeImage(WTF::move(data.handle));
        if (!nativeImage)
            return false;
        auto& parameters = data.parameters;
        if (nativeImage->size() != parameters.backendSize())
            return false;
        RefPtr imageBuffer = ImageBuffer::create(parameters.logicalSize, RenderingMode::Unaccelerated, parameters.purpose, parameters.resolutionScale, parameters.colorSpace, parameters.bufferFormat);
        if (!imageBuffer)
            return false;
        imageBuffer->context().drawNativeImage(*nativeImage, FloatRect { { }, parameters.logicalSize }, FloatRect { { }, nativeImage->size() }, { CompositeOperator::Copy });
        if (!resourceCache.cacheImageBuffer(data.identifier, imageBuffer.releaseNonNull()))
            return false;
    }
    return true;
}

static bool setPattern(SourceBrush& brush, const std::optional<DisplayListDataPattern>& pattern, const DisplayList::ResourceCache& resourceCache)
{
    if (!pattern)
        return true;
    RefPtr tileImage = resourceCache.nativeImage(pattern->tileImageIdentifier);
    if (!tileImage)
        return false;
    brush.setPattern(WebCore::Pattern::create(tileImage.releaseNonNull(), pattern->parameters));
    return true;
}

static std::optional<DisplayList::SetState> createSetState(DisplayListDataSetState&& setState, const DisplayList::ResourceCache& resourceCache)
{
    auto& state = setState.state;
    if (!setPattern(state.fillBrush(), setState.fillPattern, resourceCache) || !setPattern(state.strokeBrush(), setState.strokePattern, resourceCache))
        return std::nullopt;
    return DisplayList::SetState { state };
}

std::optional<DisplayListData> DisplayListData::create(const DisplayList::DisplayList& displayList)
{
    return DisplayListDataEncoder { }.encode(displayList);
}

DisplayListData::DisplayListData(Vector<FontCustomPlatformSerializedData>&& customFonts, Vector<DisplayListDataFont>&& fonts, Vector<DisplayListDataNativeImage>&& nativeImages, Vector<DisplayListDataImageBuffer>&& imageBuffers, Vector<DisplayListDataPDFDocument>&& pdfDocuments, Vector<Vector<DisplayListDataItem>>&& bottomUpDisplayLists)
    : m_customFonts(WTF::move(customFonts))
    , m_fonts(WTF::move(fonts))
    , m_nativeImages(WTF::move(nativeImages))
    , m_imageBuffers(WTF::move(imageBuffers))
    , m_pdfDocuments(WTF::move(pdfDocuments))
    , m_bottomUpDisplayLists(WTF::move(bottomUpDisplayLists))
{
}

void DisplayListData::setOwnershipOfMemory(const ProcessIdentity& processIdentity) const
{
    for (auto& image : borrow(m_nativeImages))
        image.handle.setOwnershipOfMemory(processIdentity, MemoryLedger::Graphics);
    for (auto& imageBuffer : borrow(m_imageBuffers))
        imageBuffer.handle.setOwnershipOfMemory(processIdentity, MemoryLedger::Graphics);
}

RefPtr<const DisplayList::DisplayList> DisplayListData::createDisplayList(bool shouldUseLockdownFontParser, NOESCAPE const PDFDocumentFactory& createPDFDocument) &&
{
    DisplayList::ResourceCache resourceCache;
    if (!cacheFonts(resourceCache, m_customFonts, m_fonts, shouldUseLockdownFontParser))
        return nullptr;

    if (!cacheNativeImages(resourceCache, WTF::move(m_nativeImages)) || !cacheImageBuffers(resourceCache, WTF::move(m_imageBuffers)))
        return nullptr;

    for (auto& pdfDocument : borrow(m_pdfDocuments)) {
        if (!resourceCache.cachePDFDocument(pdfDocument.identifier, createPDFDocument(pdfDocument.data.copyRef())))
            return nullptr;
    }

    RefPtr<const DisplayList::DisplayList> displayList;
    for (auto& dataItems : borrow(m_bottomUpDisplayLists)) {
        Vector<DisplayList::Item> items(ReserveCapacityTag { }, dataItems.size());
        for (auto& dataItem : borrow(dataItems)) {
            bool success = WTF::switchOn(dataItem,
                [&](DisplayListDataSetState& setState) {
                    auto item = createSetState(WTF::move(setState), resourceCache);
                    if (!item)
                        return false;
                    items.append(WTF::move(*item));
                    return true;
                },
                [&](auto& item) {
                    items.constructAndAppend(WTF::InPlaceType<std::decay_t<decltype(item)>>, WTF::move(item));
                    return true;
                });
            if (!success)
                return nullptr;
        }
        displayList = DisplayList::DisplayList::createResolved(WTF::move(items), resourceCache);
        if (!displayList)
            return nullptr;
        resourceCache.appendDisplayList(*displayList);
    }
    return displayList;
}

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS)
