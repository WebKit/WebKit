/*
 * Copyright (C) 2023 Sony Interactive Entertainment Inc. All rights reserved.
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

#pragma once

#include <WebCore/FontCreationContext.h>
#include <WebCore/FontDescription.h>
#include <WebCore/FontPlatformData.h>
#include <WebCore/FontSelectionAlgorithm.h>
#include <WebCore/RenderingResourceIdentifier.h>
#include <wtf/Forward.h>
#include <wtf/Noncopyable.h>
#include <wtf/Platform.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(WIN)
#elif USE(CORE_TEXT)
#include <CoreFoundation/CFBase.h>
#include <wtf/RetainPtr.h>

typedef struct CGFont* CGFontRef;
typedef const struct __CTFontDescriptor* CTFontDescriptorRef;
#elif USE(CAIRO)
#include "RefPtrCairo.h"

typedef struct FT_FaceRec_*  FT_Face;
#elif USE(SKIA)
#include <skia/core/SkTypeface.h>
#endif

namespace WebCore {

class SharedBuffer;
class FontDescription;
class FontCreationContext;
enum class FontTechnology : uint8_t;

template<typename> class FontTaggedSettings;
using FontFeatureSettings = FontTaggedSettings<int>;

struct FontCustomPlatformSerializedData {
    Ref<SharedBuffer> fontFaceData;
    String itemInCollection;
    RenderingResourceIdentifier renderingResourceIdentifier;
};

struct FontCustomPlatformData : public ThreadSafeRefCounted<FontCustomPlatformData> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(FontCustomPlatformData);
    WTF_MAKE_NONCOPYABLE(FontCustomPlatformData);
public:
    WEBCORE_EXPORT static RefPtr<FontCustomPlatformData> create(SharedBuffer&, const String&);
    WEBCORE_EXPORT static RefPtr<FontCustomPlatformData> createMemorySafe(SharedBuffer&, const String&);

#if PLATFORM(WIN) && USE(CAIRO)
    FontCustomPlatformData(const String& name, FontPlatformData::CreationData&&);
#elif USE(CORE_TEXT)
    FontCustomPlatformData(CTFontDescriptorRef fontDescriptor, FontPlatformData::CreationData&& creationData)
        : fontDescriptor(fontDescriptor)
        , creationData(WTF::move(creationData))
        , m_renderingResourceIdentifier(RenderingResourceIdentifier::generate())
    {
    }
#elif USE(CAIRO)
    FontCustomPlatformData(FT_Face, FontPlatformData::CreationData&&);
#elif USE(SKIA)
    FontCustomPlatformData(sk_sp<SkTypeface>&&, FontPlatformData::CreationData&&);
#endif
    WEBCORE_EXPORT ~FontCustomPlatformData();

    FontPlatformData fontPlatformData(const FontDescription&, const FontCreationContext&);

    NODELETE WEBCORE_EXPORT FontCustomPlatformSerializedData serializedData() const;
    WEBCORE_EXPORT static std::optional<Ref<FontCustomPlatformData>> tryMakeFromSerializationData(FontCustomPlatformSerializedData, bool);

    const String& sourceURL() const LIFETIME_BOUND { return m_sourceURL; }
    void setSourceURL(String&& sourceURL)
    {
        ASSERT(m_sourceURL.isEmpty());
        m_sourceURL = WTF::move(sourceURL);
    }

#if USE(SKIA)
    sk_sp<SkTypeface> retrieveOrAddCachedTypeface(const Vector<SkFontArguments::VariationPosition::Coordinate>&, const Vector<SkFontArguments::Palette::Override>& = { });
    void clearVariationTypefacesCache() const;
    void clearUnusedVariationTypefacesCacheEntries() const;
#endif

    static bool supportsFormat(const String&);
    NODELETE static bool supportsTechnology(const FontTechnology&);

#if PLATFORM(WIN) && USE(CAIRO)
    String name;
#elif USE(CORE_TEXT)
    const RetainPtr<CTFontDescriptorRef> fontDescriptor;
#elif USE(CAIRO)
    const RefPtr<cairo_font_face_t> m_fontFace;
#elif USE(SKIA)
    sk_sp<SkTypeface> m_typeface;
    mutable HashMap<unsigned, sk_sp<SkTypeface>> m_variationTypefacesCache;
#endif
    FontPlatformData::CreationData creationData;

    RenderingResourceIdentifier m_renderingResourceIdentifier;

    String m_sourceURL;
};

inline bool computeSyntheticBold(bool hasWeightVariationAxis, const FontDescription& fontDescription, const FontCreationContext& fontCreationContext)
{
    auto explicitlyDeclaredWeight = fontCreationContext.fontFaceCapabilities().weight;
    // No explicit font-weight descriptor (auto): the variable font's wght axis handles weight, so don't synthesize.
    if (hasWeightVariationAxis && !explicitlyDeclaredWeight)
        return false;
    auto declaredWeightMax = explicitlyDeclaredWeight
        .transform([](auto range) { return range.maximum; })
        .value_or(normalWeightValue());
    return fontDescription.hasAutoFontSynthesisWeight()
        && isFontWeightBold(fontDescription.weight())
        && !isFontWeightBold(declaredWeightMax);
}

inline bool computeSyntheticItalic(bool hasSlopeVariationAxis, const FontDescription& fontDescription, const FontCreationContext& fontCreationContext)
{
    auto explicitlyDeclaredSlope = fontCreationContext.fontFaceCapabilities().slope;
    // No explicit font-style descriptor (auto): the variable font's slnt/ital axis handles slope, so don't synthesize.
    if (hasSlopeVariationAxis && !explicitlyDeclaredSlope)
        return false;
    auto declaredSlopeMax = explicitlyDeclaredSlope
        .transform([](auto range) { return range.maximum; })
        .value_or(normalItalicValue());
    return fontDescription.allowsItalicOrObliqueFontSynthesisStyle()
        && isItalic(fontDescription.fontStyleSlope())
        && !isItalic(declaredSlopeMax);
}

} // namespace WebCore
