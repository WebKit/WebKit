/*
 * Copyright (C) 2005-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2006 Alexey Proskuryakov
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
#include "Font.h"

#include "Color.h"
#include "DoublePoint.h"
#include "FloatRect.h"
#include "FontCache.h"
#include "FontCustomPlatformData.h"
#include "FontDescription.h"
#include "GraphicsContext.h"
#include "LocaleCocoa.h"
#include "Logging.h"
#include "OpenTypeCG.h"
#include "OpenTypeCPAL.h"
#include "PathCG.h"
#include "SharedBuffer.h"
#include "TextMatrixCoreText.h"
#include <CoreText/CoreText.h>
#include <float.h>
#include <pal/cocoa/SPIConstants.h>
#include <pal/spi/cf/CoreTextSPI.h>
#include <pal/spi/cg/CoreGraphicsSPI.h>
#include <unicode/uchar.h>
#include <wtf/Assertions.h>
#include <wtf/HexNumber.h>
#include <wtf/MathExtras.h>
#include <wtf/RetainPtr.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/StdLibExtras.h>
#include <wtf/Vector.h>
#include <wtf/cf/VectorCF.h>

#include <pal/cf/CoreTextSoftLink.h>

#if ENABLE(MULTI_REPRESENTATION_HEIC)
#include "MultiRepresentationHEICMetrics.h"
#endif

namespace WebCore {

static inline bool caseInsensitiveCompare(CFStringRef a, CFStringRef b)
{
    return a && CFStringCompare(a, b, kCFCompareCaseInsensitive) == kCFCompareEqualTo;
}

static bool fontHasEitherTable(CTFontRef ctFont, unsigned tableTag1, unsigned tableTag2)
{
    return CTFontHasTable(ctFont, tableTag1) || CTFontHasTable(ctFont, tableTag2);
}

static bool fontHasVerticalGlyphs(CTFontRef font)
{
    return fontHasEitherTable(font, kCTFontTableVhea, kCTFontTableVORG);
}

#if PLATFORM(IOS_FAMILY)
bool fontFamilyShouldNotBeUsedForArabic(CFStringRef fontFamilyName)
{
    if (!fontFamilyName)
        return false;

    // Times New Roman and Arial are not performant enough to use. <rdar://problem/21333326>
    // FIXME <rdar://problem/12096835> remove this function once the above bug is fixed.
    return (CFStringCompare(CFSTR("Times New Roman"), fontFamilyName, 0) == kCFCompareEqualTo)
        || (CFStringCompare(CFSTR("Arial"), fontFamilyName, 0) == kCFCompareEqualTo);
}
#endif

static bool needsAscentAdjustment(CFStringRef familyName)
{
    return familyName && (caseInsensitiveCompare(familyName, CFSTR("Times"))
        || caseInsensitiveCompare(familyName, CFSTR("Helvetica"))
        || caseInsensitiveCompare(familyName, CFSTR("Courier")));
}

static bool isAhemFont(CFStringRef familyName)
{
    return familyName && caseInsensitiveCompare(familyName, CFSTR("Ahem"));
}

void FontBase::platformInit()
{
    auto constexpr syntheticBoldScaleFactor = 36.0f;
    m_syntheticBoldOffset = m_platformData.syntheticBold() ? (m_platformData.size() / syntheticBoldScaleFactor) : 0.f;

    RetainPtr ctFont = this->ctFont();
    unsigned unitsPerEm = CTFontGetUnitsPerEm(ctFont.get());
    float pointSize = m_platformData.size();
    CGFloat capHeight = pointSize ? CTFontGetCapHeight(ctFont.get()) : 0;
    CGFloat lineGap = pointSize ? CTFontGetLeading(ctFont.get()) : 0;
    CGFloat ascent = pointSize ? CTFontGetAscent(ctFont.get()) : 0;
    CGFloat descent = pointSize ? CTFontGetDescent(ctFont.get()) : 0;

    // The Open Font Format describes the OS/2 USE_TYPO_METRICS flag as follows:
    // "If set, it is strongly recommended to use OS/2.sTypoAscender - OS/2.sTypoDescender+ OS/2.sTypoLineGap as a value for default line spacing for this font."
    // On macOS, we only apply this rule in the important case of fonts with a MATH table.
    if (CTFontHasTable(ctFont.get(), kCTFontTableMATH)) {
        short typoAscent, typoDescent, typoLineGap;
        if (OpenType::tryGetTypoMetrics(ctFont.get(), typoAscent, typoDescent, typoLineGap)) {
            ascent = scaleEmToUnits(typoAscent, unitsPerEm) * pointSize;
            descent = -scaleEmToUnits(typoDescent, unitsPerEm) * pointSize;
            lineGap = scaleEmToUnits(typoLineGap, unitsPerEm) * pointSize;
        }
    }

    auto familyName = adoptCF(CTFontCopyFamilyName(ctFont.get()));

    // Disable antialiasing when rendering with Ahem because many tests require this.
    if (isAhemFont(familyName.get()))
        m_allowsAntialiasing = false;

    // We need to adjust Times, Helvetica, and Courier to closely match the
    // vertical metrics of their Microsoft counterparts that are the de facto
    // web standard. The AppKit adjustment of 20% is too big and is
    // incorrectly added to line spacing, so we use a 15% adjustment instead
    // and add it to the ascent.
    if (origin() == Origin::Local && needsAscentAdjustment(familyName.get()))
        ascent += std::round((ascent + descent) * 0.15f);

    if (isAhemFont(familyName.get())) {
        auto tolerance = [&] (auto a, auto b) {
            auto toleranceInPixel = 0.01f;
            return toleranceInPixel / std::max(std::abs(a), std::abs(b)) * 100.f;
        };
        auto roundedAscent = std::round(ascent);
        if (WTF::areEssentiallyEqual(ascent, roundedAscent, tolerance(ascent, roundedAscent))) {
            ascent = roundedAscent;
            descent = std::round(descent);
        }
    }

    // Compute line spacing before the line metrics hacks are applied.
    float lineSpacing = std::lround(ascent) + std::lround(descent) + std::lround(lineGap);

    // Hack Hiragino line metrics to allow room for marked text underlines.
    // <rdar://problem/5386183>
    if (descent < 3 && lineGap >= 3 && familyName && CFStringHasPrefix(familyName.get(), CFSTR("Hiragino"))) {
        lineGap -= 3 - descent;
        descent = 3;
    }

    if (platformData().orientation() == FontOrientation::Vertical && !isTextOrientationFallback())
        m_hasVerticalGlyphs = fontHasVerticalGlyphs(ctFont.get());

#if PLATFORM(IOS_FAMILY)
    m_shouldNotBeUsedForArabic = fontFamilyShouldNotBeUsedForArabic(familyName.get());
#endif

    if (CTFontGetSymbolicTraits(ctFont.get()) & kCTFontTraitColorGlyphs) {
        if (RetainPtr cfBitVector = adoptCF(CTFontCopyColorGlyphCoverage(ctFont.get())))
            m_emojiType = SomeEmojiGlyphs { BitVector(cfBitVector.get()) };
        else
            m_emojiType = NoEmojiGlyphs { };
    } else
        m_emojiType = NoEmojiGlyphs { };

    m_fontMetrics.setUnitsPerEm(unitsPerEm);
    m_fontMetrics.setAscent(ascent);
    m_fontMetrics.setDescent(descent);
    m_fontMetrics.setCapHeight(capHeight);
    m_fontMetrics.setLineGap(lineGap);
    m_fontMetrics.setLineSpacing(lineSpacing);
    m_fontMetrics.setUnderlinePosition(-CTFontGetUnderlinePosition(ctFont.get()));
    m_fontMetrics.setUnderlineThickness(CTFontGetUnderlineThickness(ctFont.get()));
}

void Font::platformCharWidthInit()
{
    m_avgCharWidth = 0;
    m_maxCharWidth = 0;

    RetainPtr ctFont = this->ctFont();
    auto os2Table = adoptCF(CTFontCopyTable(ctFont.get(), kCTFontTableOS2, kCTFontTableOptionNoOptions));
    if (os2Table && CFDataGetLength(os2Table.get()) >= 4) {
        auto os2 = span(os2Table.get());
        SInt16 os2AvgCharWidth = os2[2] * 256 + os2[3];
        m_avgCharWidth = scaleEmToUnits(os2AvgCharWidth, m_fontMetrics.unitsPerEm()) * m_platformData.size();
    }

    auto headTable = adoptCF(CTFontCopyTable(ctFont.get(), kCTFontTableHead, kCTFontTableOptionNoOptions));
    if (headTable && CFDataGetLength(headTable.get()) >= 42) {
        auto head = span(headTable.get());
        unsigned uxMin = head[36] * 256 + head[37];
        unsigned uxMax = head[40] * 256 + head[41];
        SInt16 xMin = static_cast<SInt16>(uxMin);
        SInt16 xMax = static_cast<SInt16>(uxMax);
        float diff = static_cast<float>(xMax - xMin);
        m_maxCharWidth = scaleEmToUnits(diff, m_fontMetrics.unitsPerEm()) * m_platformData.size();
    }

    // Fallback to a cross-platform estimate, which will populate these values if they are non-positive.
    initCharWidths();
}

void Font::platformCharHeightInit()
{
    CGFloat xHeight = 0;
    if (m_platformData.size()) {
        if (platformData().orientation() == FontOrientation::Horizontal) {
            // Measure the actual character "x", since it's possible for it to extend below the baseline, and we need the
            // reported x-height to only include the portion of the glyph that is above the baseline.
            Glyph xGlyph = glyphForCharacter('x');
            if (xGlyph)
                xHeight = -CGRectGetMinY(platformBoundsForGlyph(xGlyph));
            else {
                RetainPtr ctFont = this->ctFont();
                xHeight = CTFontGetXHeight(ctFont);
            }
        } else
            xHeight = verticalRightOrientationFont().fontMetrics().xHeight().value_or(0);
    }

    m_fontMetrics.setXHeight(xHeight);
}

bool Font::variantCapsSupportedForSynthesis(FontVariantCaps fontVariantCaps) const
{
    switch (fontVariantCaps) {
    case FontVariantCaps::Small:
        return supportsSmallCaps();
    case FontVariantCaps::Petite:
        return supportsPetiteCaps();
    case FontVariantCaps::AllSmall:
        return supportsAllSmallCaps();
    case FontVariantCaps::AllPetite:
        return supportsAllPetiteCaps();
    default:
        // Synthesis only supports the variant-caps values listed above.
        return true;
    }
}

static RetainPtr<CFDictionaryRef> smallCapsOpenTypeDictionary(CFStringRef key, int rawValue)
{
    RetainPtr<CFNumberRef> value = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &rawValue));
    CFTypeRef keys[] = { kCTFontOpenTypeFeatureTag, kCTFontOpenTypeFeatureValue };
    CFTypeRef values[] = { key, value.get() };
    return adoptCF(CFDictionaryCreate(kCFAllocatorDefault, keys, values, std::size(keys), &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
}

static RetainPtr<CFDictionaryRef> smallCapsTrueTypeDictionary(int rawKey, int rawValue)
{
    RetainPtr<CFNumberRef> key = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &rawKey));
    RetainPtr<CFNumberRef> value = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &rawValue));
    CFTypeRef keys[] = { kCTFontFeatureTypeIdentifierKey, kCTFontFeatureSelectorIdentifierKey };
    CFTypeRef values[] = { key.get(), value.get() };
    return adoptCF(CFDictionaryCreate(kCFAllocatorDefault, keys, values, std::size(keys), &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
}

static void unionBitVectors(BitVector& result, CFBitVectorRef source)
{
    CFIndex length = CFBitVectorGetCount(source);
    result.ensureSize(length);
    CFIndex min = 0;
    while (min < length) {
        CFIndex nextIndex = CFBitVectorGetFirstIndexOfBit(source, CFRangeMake(min, length - min), 1);
        if (nextIndex == kCFNotFound)
            break;
        result.set(nextIndex, true);
        min = nextIndex + 1;
    }
}

static void injectOpenTypeCoverage(CFStringRef feature, CTFontRef font, BitVector& result)
{
    RetainPtr<CFBitVectorRef> source = adoptCF(CTFontCopyGlyphCoverageForFeature(font, smallCapsOpenTypeDictionary(feature, 1).get()));
    unionBitVectors(result, source.get());
}

static void injectTrueTypeCoverage(int type, int selector, CTFontRef font, BitVector& result)
{
    RetainPtr<CFBitVectorRef> source = adoptCF(CTFontCopyGlyphCoverageForFeature(font, smallCapsTrueTypeDictionary(type, selector).get()));
    unionBitVectors(result, source.get());
}

static bool supportsOpenTypeFeature(CTFontRef font, CFStringRef featureTag)
{
    RetainPtr<CFArrayRef> features = adoptCF(CTFontCopyFeatures(font));
    CFIndex featureCount = CFArrayGetCount(features.get());
    for (CFIndex featureIndex = 0; featureIndex < featureCount; ++featureIndex) {
        RetainPtr feature = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(features.get(), featureIndex));
        RetainPtr featureTypeIdentifier = static_cast<CFNumberRef>(CFDictionaryGetValue(feature.get(), kCTFontFeatureTypeIdentifierKey));
        if (!featureTypeIdentifier)
            continue;

        int rawFeatureTypeIdentifier;
        CFNumberGetValue(featureTypeIdentifier.get(), kCFNumberIntType, &rawFeatureTypeIdentifier);
        if (rawFeatureTypeIdentifier != kTextSpacingType)
            continue;

        RetainPtr featureSelectors = static_cast<CFArrayRef>(CFDictionaryGetValue(feature.get(), kCTFontFeatureTypeSelectorsKey));
        if (!featureSelectors)
            continue;
        auto selectorsCount = CFArrayGetCount(featureSelectors.get());
        for (CFIndex selectorIndex = 0; selectorIndex < selectorsCount; ++selectorIndex) {
            RetainPtr featureSelector = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(featureSelectors.get(), selectorIndex));
            RetainPtr openTypeTag = static_cast<CFStringRef>(CFDictionaryGetValue(featureSelector.get(), kCTFontOpenTypeFeatureTag));
            if (!openTypeTag)
                continue;
            if (CFStringCompare(openTypeTag.get(), featureTag, 0) == kCFCompareEqualTo)
                return true;
        }
    }
    return false;
}

bool FontBase::supportsOpenTypeAlternateHalfWidths() const
{
    if (m_supportsOpenTypeAlternateHalfWidths == SupportsFeature::Unknown)
        m_supportsOpenTypeAlternateHalfWidths = supportsOpenTypeFeature(protect(ctFont()).get(), CFSTR("halt")) ? SupportsFeature::Yes : SupportsFeature::No;
    return m_supportsOpenTypeAlternateHalfWidths == SupportsFeature::Yes;
}

bool FontBase::supportsSmallCaps() const
{
    if (m_supportsSmallCaps == SupportsFeature::Unknown) {
        BitVector glyphsSupportedBySmallCaps;
        RetainPtr ctFont = this->ctFont();
        injectOpenTypeCoverage(CFSTR("smcp"), ctFont.get(), glyphsSupportedBySmallCaps);
        injectTrueTypeCoverage(kLowerCaseType, kLowerCaseSmallCapsSelector, ctFont.get(), glyphsSupportedBySmallCaps);
        m_supportsSmallCaps = glyphsSupportedBySmallCaps.isEmpty() ? SupportsFeature::No : SupportsFeature::Yes;
    }
    return m_supportsSmallCaps == SupportsFeature::Yes;
}

bool FontBase::supportsAllSmallCaps() const
{
    if (m_supportsAllSmallCaps == SupportsFeature::Unknown) {
        BitVector glyphsSupportedByAllSmallCaps;
        RetainPtr ctFont = this->ctFont();
        injectOpenTypeCoverage(CFSTR("smcp"), ctFont.get(), glyphsSupportedByAllSmallCaps);
        injectOpenTypeCoverage(CFSTR("c2sc"), ctFont.get(), glyphsSupportedByAllSmallCaps);
        injectTrueTypeCoverage(kLowerCaseType, kLowerCaseSmallCapsSelector, ctFont.get(), glyphsSupportedByAllSmallCaps);
        injectTrueTypeCoverage(kUpperCaseType, kUpperCaseSmallCapsSelector, ctFont.get(), glyphsSupportedByAllSmallCaps);
        m_supportsAllSmallCaps = glyphsSupportedByAllSmallCaps.isEmpty() ? SupportsFeature::No : SupportsFeature::Yes;
    }
    return m_supportsAllSmallCaps == SupportsFeature::Yes;
}

bool FontBase::supportsPetiteCaps() const
{
    if (m_supportsPetiteCaps == SupportsFeature::Unknown) {
        BitVector glyphsSupportedByPetiteCaps;
        RetainPtr ctFont = this->ctFont();
        injectOpenTypeCoverage(CFSTR("pcap"), ctFont.get(), glyphsSupportedByPetiteCaps);
        injectTrueTypeCoverage(kLowerCaseType, kLowerCasePetiteCapsSelector, ctFont.get(), glyphsSupportedByPetiteCaps);
        m_supportsPetiteCaps = glyphsSupportedByPetiteCaps.isEmpty() ? SupportsFeature::No : SupportsFeature::Yes;
    }
    return m_supportsPetiteCaps == SupportsFeature::Yes;
}

bool FontBase::supportsAllPetiteCaps() const
{
    if (m_supportsAllPetiteCaps == SupportsFeature::Unknown) {
        BitVector glyphsSupportedByAllPetiteCaps;
        RetainPtr ctFont = this->ctFont();
        injectOpenTypeCoverage(CFSTR("pcap"), ctFont.get(), glyphsSupportedByAllPetiteCaps);
        injectOpenTypeCoverage(CFSTR("c2pc"), ctFont.get(), glyphsSupportedByAllPetiteCaps);
        injectTrueTypeCoverage(kLowerCaseType, kLowerCasePetiteCapsSelector, ctFont.get(), glyphsSupportedByAllPetiteCaps);
        injectTrueTypeCoverage(kUpperCaseType, kUpperCasePetiteCapsSelector, ctFont.get(), glyphsSupportedByAllPetiteCaps);
        m_supportsAllPetiteCaps = glyphsSupportedByAllPetiteCaps.isEmpty() ? SupportsFeature::No : SupportsFeature::Yes;
    }
    return m_supportsAllPetiteCaps == SupportsFeature::Yes;
}

static RefPtr<Font> createDerivativeFont(CTFontRef font, float size, FontOrientation orientation, CTFontSymbolicTraits fontTraits, bool syntheticBold, bool syntheticItalic, FontWidthVariant fontWidthVariant, TextRenderingMode textRenderingMode, const FontCustomPlatformData* customPlatformData, const FontMetricsOverrides& metricsOverrides)
{
    if (!font)
        return nullptr;

    if (syntheticBold)
        fontTraits |= kCTFontBoldTrait;
    if (syntheticItalic)
        fontTraits |= kCTFontItalicTrait;

    CTFontSymbolicTraits scaledFontTraits = CTFontGetSymbolicTraits(font);

    bool usedSyntheticBold = (fontTraits & kCTFontBoldTrait) && !(scaledFontTraits & kCTFontTraitBold);
    bool usedSyntheticOblique = (fontTraits & kCTFontItalicTrait) && !(scaledFontTraits & kCTFontTraitItalic);
    FontPlatformData scaledFontData(font, size, usedSyntheticBold, usedSyntheticOblique, orientation, fontWidthVariant, textRenderingMode, metricsOverrides, customPlatformData);

    return Font::create(scaledFontData);
}

static inline bool isOpenTypeFeature(CFDictionaryRef feature)
{
    return CFDictionaryContainsKey(feature, kCTFontOpenTypeFeatureTag) && CFDictionaryContainsKey(feature, kCTFontOpenTypeFeatureValue);
}

static inline bool isTrueTypeFeature(CFDictionaryRef feature)
{
    return CFDictionaryContainsKey(feature, kCTFontFeatureTypeIdentifierKey) && CFDictionaryContainsKey(feature, kCTFontFeatureSelectorIdentifierKey);
}

static inline std::optional<CFStringRef> openTypeFeature(CFDictionaryRef feature)
{
    ASSERT(isOpenTypeFeature(feature));
    RetainPtr tag = static_cast<CFStringRef>(CFDictionaryGetValue(feature, kCTFontOpenTypeFeatureTag));
    int rawValue;
    RetainPtr value = static_cast<CFNumberRef>(CFDictionaryGetValue(feature, kCTFontOpenTypeFeatureValue));
    auto success = CFNumberGetValue(value.get(), kCFNumberIntType, &rawValue);
    ASSERT_UNUSED(success, success);
    return rawValue ? std::optional<CFStringRef>(tag.get()) : std::nullopt;
}

static inline std::pair<int, int> trueTypeFeature(CFDictionaryRef feature)
{
    ASSERT(isTrueTypeFeature(feature));
    int rawType;
    RetainPtr type = static_cast<CFNumberRef>(CFDictionaryGetValue(feature, kCTFontFeatureTypeIdentifierKey));
    auto success = CFNumberGetValue(type.get(), kCFNumberIntType, &rawType);
    ASSERT_UNUSED(success, success);
    int rawSelector;
    RetainPtr selector = static_cast<CFNumberRef>(CFDictionaryGetValue(feature, kCTFontFeatureSelectorIdentifierKey));
    success = CFNumberGetValue(selector.get(), kCFNumberIntType, &rawSelector);
    ASSERT_UNUSED(success, success);
    return std::make_pair(rawType, rawSelector);
}

static inline CFNumberRef defaultSelectorForTrueTypeFeature(int key, CTFontRef font)
{
    RetainPtr<CFArrayRef> features = adoptCF(CTFontCopyFeatures(font));
    CFIndex featureCount = CFArrayGetCount(features.get());
    for (CFIndex i = 0; i < featureCount; ++i) {
        RetainPtr featureType = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(features.get(), i));
        RetainPtr featureKey = static_cast<CFNumberRef>(CFDictionaryGetValue(featureType.get(), kCTFontFeatureTypeIdentifierKey));
        if (!featureKey)
            continue;
        int rawFeatureKey;
        CFNumberGetValue(featureKey.get(), kCFNumberIntType, &rawFeatureKey);
        if (rawFeatureKey != key)
            continue;

        RetainPtr featureSelectors = static_cast<CFArrayRef>(CFDictionaryGetValue(featureType.get(), kCTFontFeatureTypeSelectorsKey));
        if (!featureSelectors)
            continue;
        CFIndex selectorsCount = CFArrayGetCount(featureSelectors.get());
        for (CFIndex j = 0; j < selectorsCount; ++j) {
            RetainPtr featureSelector = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(featureSelectors.get(), j));
            RetainPtr isDefault = static_cast<CFNumberRef>(CFDictionaryGetValue(featureSelector.get(), kCTFontFeatureSelectorDefaultKey));
            if (!isDefault)
                continue;
            int rawIsDefault;
            CFNumberGetValue(isDefault.get(), kCFNumberIntType, &rawIsDefault);
            if (!rawIsDefault)
                continue;
            return static_cast<CFNumberRef>(CFDictionaryGetValue(featureSelector.get(), kCTFontFeatureSelectorIdentifierKey));
        }
    }
    return nullptr;
}

static inline RetainPtr<CFDictionaryRef> removedFeature(CFDictionaryRef feature, CTFontRef font)
{
    bool isOpenType = isOpenTypeFeature(feature);
    bool isTrueType = isTrueTypeFeature(feature);
    if (!isOpenType && !isTrueType)
        return feature; // We don't understand this font format.
    RetainPtr<CFMutableDictionaryRef> result = adoptCF(CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    if (isOpenType) {
        auto featureTag = openTypeFeature(feature);
        if (featureTag && (CFEqual(featureTag.value(), CFSTR("smcp"))
            || CFEqual(featureTag.value(), CFSTR("c2sc"))
            || CFEqual(featureTag.value(), CFSTR("pcap"))
            || CFEqual(featureTag.value(), CFSTR("c2pc")))) {
            int rawZero = 0;
            RetainPtr<CFNumberRef> zero = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &rawZero));
            CFDictionaryAddValue(result.get(), kCTFontOpenTypeFeatureTag, featureTag.value());
            CFDictionaryAddValue(result.get(), kCTFontOpenTypeFeatureValue, zero.get());
        } else {
            CFDictionaryAddValue(result.get(), kCTFontOpenTypeFeatureTag, CFDictionaryGetValue(feature, kCTFontOpenTypeFeatureTag));
            CFDictionaryAddValue(result.get(), kCTFontOpenTypeFeatureValue, CFDictionaryGetValue(feature, kCTFontOpenTypeFeatureValue));
        }
    }
    if (isTrueType) {
        auto trueTypeFeaturePair = trueTypeFeature(feature);
        if (trueTypeFeaturePair.first == kLowerCaseType && (trueTypeFeaturePair.second == kLowerCaseSmallCapsSelector || trueTypeFeaturePair.second == kLowerCasePetiteCapsSelector)) {
            CFDictionaryAddValue(result.get(), kCTFontFeatureTypeIdentifierKey, CFDictionaryGetValue(feature, kCTFontFeatureTypeIdentifierKey));
            if (RetainPtr defaultSelector = defaultSelectorForTrueTypeFeature(kLowerCaseType, font))
                CFDictionaryAddValue(result.get(), kCTFontFeatureSelectorIdentifierKey, defaultSelector.get());
            else
                CFDictionaryAddValue(result.get(), kCTFontFeatureSelectorIdentifierKey, CFDictionaryGetValue(feature, kCTFontFeatureSelectorIdentifierKey));
        } else if (trueTypeFeaturePair.first == kUpperCaseType && (trueTypeFeaturePair.second == kUpperCaseSmallCapsSelector || trueTypeFeaturePair.second == kUpperCasePetiteCapsSelector)) {
            CFDictionaryAddValue(result.get(), kCTFontFeatureTypeIdentifierKey, CFDictionaryGetValue(feature, kCTFontFeatureTypeIdentifierKey));
            if (RetainPtr defaultSelector = defaultSelectorForTrueTypeFeature(kUpperCaseType, font))
                CFDictionaryAddValue(result.get(), kCTFontFeatureSelectorIdentifierKey, defaultSelector.get());
            else
                CFDictionaryAddValue(result.get(), kCTFontFeatureSelectorIdentifierKey, CFDictionaryGetValue(feature, kCTFontFeatureSelectorIdentifierKey));
        } else {
            CFDictionaryAddValue(result.get(), kCTFontFeatureTypeIdentifierKey, CFDictionaryGetValue(feature, kCTFontFeatureTypeIdentifierKey));
            CFDictionaryAddValue(result.get(), kCTFontFeatureSelectorIdentifierKey, CFDictionaryGetValue(feature, kCTFontFeatureSelectorIdentifierKey));
        }
    }
    return result;
}

static RetainPtr<CTFontRef> createCTFontWithoutSynthesizableFeatures(CTFontRef font)
{
    RetainPtr<CFArrayRef> features = adoptCF(static_cast<CFArrayRef>(CTFontCopyAttribute(font, kCTFontFeatureSettingsAttribute)));
    if (!features)
        return font;
    CFIndex featureCount = CFArrayGetCount(features.get());
    RetainPtr<CFMutableArrayRef> newFeatures = adoptCF(CFArrayCreateMutable(kCFAllocatorDefault, featureCount, &kCFTypeArrayCallBacks));
    for (CFIndex i = 0; i < featureCount; ++i) {
        RetainPtr feature = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(features.get(), i));
        CFArrayAppendValue(newFeatures.get(), removedFeature(feature.get(), font).get());
    }
    CFTypeRef keys[] = { kCTFontFeatureSettingsAttribute };
    CFTypeRef values[] = { newFeatures.get() };
    RetainPtr<CFDictionaryRef> attributes = adoptCF(CFDictionaryCreate(kCFAllocatorDefault, keys, values, std::size(keys), &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    RetainPtr<CTFontDescriptorRef> newDescriptor = adoptCF(CTFontDescriptorCreateWithAttributes(attributes.get()));
    return adoptCF(CTFontCreateCopyWithAttributes(font, CTFontGetSize(font), nullptr, newDescriptor.get()));
}

RefPtr<Font> Font::createFontWithoutSynthesizableFeatures() const
{
    float size = m_platformData.size();
    RetainPtr ctFont = this->ctFont();
    CTFontSymbolicTraits fontTraits = CTFontGetSymbolicTraits(ctFont.get());
    RetainPtr newCTFont = createCTFontWithoutSynthesizableFeatures(ctFont.get());
    return createDerivativeFont(newCTFont.get(), size, m_platformData.orientation(), fontTraits, m_platformData.syntheticBold(), m_platformData.syntheticOblique(), m_platformData.widthVariant(), m_platformData.textRenderingMode(), protect(m_platformData.customPlatformData()).get(), m_platformData.metricsOverrides());
}

const Font& Font::nonSyntheticBoldFont() const
{
    if (!m_platformData.syntheticBold())
        return *this;
    DerivedFonts& derivedFontData = ensureDerivedFontData();
    if (!derivedFontData.nonSyntheticBoldFont)
        derivedFontData.nonSyntheticBoldFont = create(FontPlatformData::cloneWithSyntheticBold(m_platformData, false), origin(), isInterstitial() ? IsInterstitial::Yes : IsInterstitial::No, visibility(), isTextOrientationFallback() ? IsOrientationFallback::Yes : IsOrientationFallback::No);
    ASSERT(derivedFontData.nonSyntheticBoldFont != this);
    return *derivedFontData.nonSyntheticBoldFont;
}

RefPtr<Font> Font::platformCreateScaledFont(const FontDescription&, float scaleFactor) const
{
    float size = m_platformData.size() * scaleFactor;
    RetainPtr ctFont = this->ctFont();
    CTFontSymbolicTraits fontTraits = CTFontGetSymbolicTraits(ctFont.get());
    RetainPtr<CTFontDescriptorRef> fontDescriptor = adoptCF(CTFontCopyFontDescriptor(ctFont.get()));
    RetainPtr<CTFontRef> scaledFont = adoptCF(CTFontCreateWithFontDescriptor(fontDescriptor.get(), size, nullptr));

    return createDerivativeFont(scaledFont.get(), size, m_platformData.orientation(), fontTraits, m_platformData.syntheticBold(), m_platformData.syntheticOblique(), m_platformData.widthVariant(), m_platformData.textRenderingMode(), protect(m_platformData.customPlatformData()).get(), m_platformData.metricsOverrides());
}

RefPtr<Font> Font::platformCreateHalfWidthFont() const
{
    if (!supportsOpenTypeAlternateHalfWidths())
        return nullptr;

    RetainPtr ctFont = this->ctFont();
    RetainPtr<CTFontDescriptorRef> fontDescriptor = adoptCF(CTFontCopyFontDescriptor(ctFont.get()));
    auto size = m_platformData.size();
    auto fontTraits = CTFontGetSymbolicTraits(ctFont.get());
    int enableHaltValue = 1;
    auto featureName = CFSTR("halt");
    auto featureValue = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &enableHaltValue));

    const void* featureValues[] = { featureName, featureValue.get() };
    auto fontFeatureSettings = adoptCF(CFArrayCreate(kCFAllocatorDefault, featureValues, std::size(featureValues), &kCFTypeArrayCallBacks));

    CFTypeRef fontDescriptorKeys[] = { kCTFontFeatureSettingsAttribute };
    CFTypeRef fontDescriptorValues[] = { fontFeatureSettings.get() };
    auto attributes = adoptCF(CFDictionaryCreate(kCFAllocatorDefault, fontDescriptorKeys, fontDescriptorValues, std::size(fontDescriptorValues), &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));

    auto attributesDescriptor = adoptCF(CTFontDescriptorCreateWithAttributes(attributes.get()));
    auto halfWidthFont = adoptCF(CTFontCreateCopyWithAttributes(ctFont.get(), size, nullptr, attributesDescriptor.get()));

    return createDerivativeFont(halfWidthFont.get(), size, m_platformData.orientation(), fontTraits, m_platformData.syntheticBold(), m_platformData.syntheticOblique(), m_platformData.widthVariant(), m_platformData.textRenderingMode(), protect(m_platformData.customPlatformData()).get(), m_platformData.metricsOverrides());
}

float Font::platformWidthForGlyph(Glyph glyph) const
{
    CGSize advance = CGSizeZero;

    if (platformData().size()) {
        bool horizontal = platformData().orientation() == FontOrientation::Horizontal;
        CTFontOrientation orientation = horizontal || m_isBrokenIdeographFallback ? kCTFontOrientationHorizontal : kCTFontOrientationVertical;
        CTFontGetAdvancesForGlyphs(protect(ctFont()).get(), orientation, &glyph, &advance, 1);
    }
    return advance.width;
}

bool Font::canApplyTransforms(const FontTransformsRequest&) const
{
    return true;
}

bool Font::hasOnlyAATSubstitutions() const
{
    if (!m_hasOnlyAATSubstitutions) {
        RetainPtr ctFont = this->ctFont();
        m_hasOnlyAATSubstitutions = CTFontHasTable(ctFont.get(), kCTFontTableMorx) && !CTFontHasTable(ctFont.get(), kCTFontTableGSUB);
    }
    return *m_hasOnlyAATSubstitutions;
}

static bool mayContainCombiningMarksOrInvisibleCharacters(StringView text)
{
    return text.contains([](char16_t character) {
        if (character < space || (character > '~' && character < noBreakSpace) || character == softHyphen)
            return true;
        return character >= 0x300 && !(character >= 0x2010 && character <= 0x2027);
    });
}

GlyphBufferAdvance Font::applyTransforms(GlyphBuffer& glyphBuffer, unsigned beginningGlyphIndex, unsigned beginningStringIndex, bool enableKerning, bool requiresShaping, const AtomString& locale, StringView text, TextDirection textDirection) const
{
    UNUSED_PARAM(requiresShaping);

    if (!platformData().size())
        return makeGlyphBufferAdvance();

    auto handler = ^(CFRange range, CGGlyph** newGlyphsPointer, CGSize** newAdvancesPointer, CGPoint** newOffsetsPointer, CFIndex** newIndicesPointer)
    {
        range.location = std::min(std::max(range.location, static_cast<CFIndex>(0)), static_cast<CFIndex>(glyphBuffer.size()));
        if (range.length < 0) {
            range.length = std::min(range.location, -range.length);
            range.location = range.location - range.length;
            glyphBuffer.remove(beginningGlyphIndex + range.location, range.length);
            LOG_WITH_STREAM(TextShaping, stream << "Callback called to remove at location " << range.location << " and length " << range.length);
        } else {
            glyphBuffer.makeHole(beginningGlyphIndex + range.location, range.length, this);
            LOG_WITH_STREAM(TextShaping, stream << "Callback called to insert hole at location " << range.location << " and length " << range.length);
        }

        *newGlyphsPointer = glyphBuffer.glyphs(beginningGlyphIndex).data();
        *newAdvancesPointer = glyphBuffer.advances(beginningGlyphIndex).data();
        *newOffsetsPointer = glyphBuffer.origins(beginningGlyphIndex).data();
        *newIndicesPointer = glyphBuffer.offsetsInString(beginningGlyphIndex).data();
    };

    auto substring = text.substring(beginningStringIndex);
    constexpr unsigned bufferSize = 256;
    auto upconvertedCharacters = substring.upconvertedCharacters<bufferSize>();
    auto localeString = locale.isNull() ? nullptr : LocaleCocoa::canonicalLanguageIdentifierFromString(locale);
    auto numberOfInputGlyphs = glyphBuffer.size() - beginningGlyphIndex;
    // In AAT fonts, cluster composition only affects combining marks, control characters and invisible characters, but can take most of the shaping time.
    // FIXME: This works around a Core Text performance issue. Remove it once CTFontShapeGlyphs() skips cluster composition when the text does not need it.
    // Always use it for right-to-left text, because CTFontShapeGlyphs() can crash without it (seen on macOS 15).
    bool needsClusterComposition = textDirection == TextDirection::RTL || !hasOnlyAATSubstitutions() || mayContainCombiningMarksOrInvisibleCharacters(substring.left(numberOfInputGlyphs));
    // FIXME: Enable kerning for single glyphs when rdar://82195405 is fixed
    CTFontShapeOptions options = (needsClusterComposition ? kCTFontShapeWithClusterComposition : 0)
        | (enableKerning && numberOfInputGlyphs ? kCTFontShapeWithKerning : 0)
        | (textDirection == TextDirection::RTL ? kCTFontShapeRightToLeft : 0);

    // FIXME: This shouldn't actually be necessary, if we pass in a pointer to the base of the string.
    for (unsigned i = 0; i < glyphBuffer.size() - beginningGlyphIndex; ++i)
        glyphBuffer.offsetsInString(beginningGlyphIndex)[i] -= beginningStringIndex;

    RetainPtr ctFont = this->ctFont();
    LOG_WITH_STREAM(TextShaping,
        stream << "Simple shaping " << numberOfInputGlyphs << " glyphs in font " << String(adoptCF(CTFontCopyPostScriptName(ctFont.get())).get()) << ".\n";
        stream << "Font attributes: " << String(adoptCF(CFCopyDescription(adoptCF(CTFontDescriptorCopyAttributes(adoptCF(CTFontCopyFontDescriptor(ctFont.get())).get())).get())).get()) << "\n";
        stream << "Locale: " << String(localeString.get()) << "\n";
        stream << "Options: " << options << "\n";
        auto glyphs = glyphBuffer.glyphs(beginningGlyphIndex);
        stream << "Glyphs:";
        for (auto& glyph : glyphs)
            stream << " " << glyph;
        stream << "\n";
        auto advances = glyphBuffer.advances(beginningGlyphIndex);
        stream << "Advances:";
        for (auto& advance : advances)
            stream << " " << FloatSize(advance);
        stream << "\n";
        auto origins = glyphBuffer.origins(beginningGlyphIndex);
        stream << "Origins:";
        for (auto& origin : origins)
            stream << " " << FloatPoint(origin);
        stream << "\n";
        auto offsets = glyphBuffer.offsetsInString(beginningGlyphIndex);
        stream << "Offsets:";
        for (auto& offset : offsets)
            stream << " " << offset;
        stream << "\n";
        auto codeUnits = upconvertedCharacters.span();
        stream << "Code Units:";
        for (unsigned i = 0; i < numberOfInputGlyphs; ++i)
            stream << " U+" << hex(codeUnits[i], 4);
    );

    auto initialAdvance = CTFontShapeGlyphs(
        ctFont.get(),
        glyphBuffer.glyphs(beginningGlyphIndex).data(),
        glyphBuffer.advances(beginningGlyphIndex).data(),
        glyphBuffer.origins(beginningGlyphIndex).data(),
        glyphBuffer.offsetsInString(beginningGlyphIndex).data(),
        reinterpret_cast<const UniChar*>(upconvertedCharacters.get()),
        numberOfInputGlyphs,
        options,
        localeString.get(),
        handler);

    LOG_WITH_STREAM(TextShaping,
        stream << "Shaping result: " << glyphBuffer.size() - beginningGlyphIndex << " glyphs.\n";
        auto glyphs = glyphBuffer.glyphs(beginningGlyphIndex);
        stream << "Glyphs:";
        for (auto& glyph : glyphs)
            stream << " " << glyph;
        stream << "\n";
        auto advances = glyphBuffer.advances(beginningGlyphIndex);
        stream << "Advances:";
        for (auto& advance : advances)
            stream << " " << FloatSize(advance);
        stream << "\n";
        auto origins = glyphBuffer.origins(beginningGlyphIndex);
        stream << "Origins:";
        for (auto& origin : origins)
            stream << " " << FloatPoint(origin);
        stream << "\n";
        auto offsets = glyphBuffer.offsetsInString(beginningGlyphIndex);
        stream << "Offsets:";
        for (auto& offset : offsets)
            stream << " " << offset;
        stream << "\n";
        stream << "Initial advance: " << FloatSize(initialAdvance);
    );

    ASSERT(numberOfInputGlyphs || glyphBuffer.size() == beginningGlyphIndex);
    ASSERT(numberOfInputGlyphs || (!initialAdvance.width && !initialAdvance.height));

    for (unsigned i = 0; i < glyphBuffer.size() - beginningGlyphIndex; ++i)
        glyphBuffer.offsetsInString(beginningGlyphIndex)[i] += beginningStringIndex;

    if (textDirection == TextDirection::RTL)
        glyphBuffer.reverse(beginningGlyphIndex, glyphBuffer.size() - beginningGlyphIndex);

    return initialAdvance;
}

static int extractNumber(CFNumberRef number)
{
    int result = 0;
    if (number)
        CFNumberGetValue(number, kCFNumberIntType, &result);
    return result;
}

static bool extractBoolean(CFBooleanRef value)
{
    if (value)
        return CFBooleanGetValue(value);
    return false;
}

void Font::determinePitch()
{
    RetainPtr ctFont = this->ctFont();
    ASSERT(ctFont);

    // Special case Osaka-Mono.
    // According to <rdar://problem/3999467>, we should treat Osaka-Mono as fixed pitch.
    // Note that the AppKit does not report Osaka-Mono as fixed pitch.

    // Special case MS-PGothic.
    // According to <rdar://problem/4032938>, we should not treat MS-PGothic as fixed pitch.
    // Note that AppKit does report MS-PGothic as fixed pitch.

    // Special case MonotypeCorsiva
    // According to <rdar://problem/5454704>, we should not treat MonotypeCorsiva as fixed pitch.
    // Note that AppKit does report MonotypeCorsiva as fixed pitch.

    auto fullName = adoptCF(CTFontCopyFullName(ctFont.get()));
    auto familyName = adoptCF(CTFontCopyFamilyName(ctFont.get()));

    int fixedPitch = extractNumber(adoptCF(static_cast<CFNumberRef>(CTFontCopyAttribute(ctFont.get(), kCTFontFixedAdvanceAttribute))).get());
    bool userInstalled = extractBoolean(adoptCF(static_cast<CFBooleanRef>(CTFontCopyAttribute(ctFont.get(), PAL::kCTFontUserInstalledAttribute))).get());
    m_treatAsFixedPitch = (CTFontGetSymbolicTraits(ctFont.get()) & kCTFontMonoSpaceTrait) || fixedPitch || (caseInsensitiveCompare(fullName.get(), CFSTR("Osaka-Mono")) || caseInsensitiveCompare(fullName.get(), CFSTR("MS-PGothic")) || caseInsensitiveCompare(fullName.get(), CFSTR("MonotypeCorsiva")));
    if (familyName && caseInsensitiveCompare(familyName.get(), CFSTR("Courier New"))) {
#if PLATFORM(IOS_FAMILY)
        // Special case Courier New to not be treated as fixed pitch, as this will make use of a hacked space width which is undesireable for iPhone (see rdar://6269783).
        m_treatAsFixedPitch = false;
#endif
        // "Courier New" has many special case characters which does not have widths (u0181, u0182 etc.). Thus we disable fast content measuring for monospace fonts.
        m_canTakeFixedPitchFastContentMeasuring = false;
    } else
        m_canTakeFixedPitchFastContentMeasuring = m_treatAsFixedPitch && !userInstalled;
}

FloatRect Font::platformBoundsForGlyph(Glyph glyph) const
{
    FloatRect boundingBox;
    CGRect ignoredRect = { };
    boundingBox = CTFontGetBoundingRectsForGlyphs(protect(ctFont()).get(), platformData().orientation() == FontOrientation::Vertical ? kCTFontOrientationVertical : kCTFontOrientationHorizontal, &glyph, &ignoredRect, 1);
    boundingBox.setY(-boundingBox.maxY());
    boundingBox.setWidth(boundingBox.width() + m_syntheticBoldOffset);

    return boundingBox;
}

Vector<FloatRect, Font::inlineGlyphRunCapacity> Font::platformBoundsForGlyphs(const Vector<Glyph, inlineGlyphRunCapacity>& glyphs) const
{
    Vector<CGRect, inlineGlyphRunCapacity> rectsForGlyphs(glyphs.size());
    CTFontGetBoundingRectsForGlyphs(protect(ctFont()).get(), platformData().orientation() == FontOrientation::Vertical ? kCTFontOrientationVertical : kCTFontOrientationHorizontal, glyphs.span().data(), rectsForGlyphs.mutableSpan().data(), rectsForGlyphs.size());

    return rectsForGlyphs.map<Vector<FloatRect, inlineGlyphRunCapacity>>([&](const auto& rect) -> auto {
        FloatRect boundingBox(rect);
        boundingBox.setY(-boundingBox.maxY());
        boundingBox.setWidth(boundingBox.width() + m_syntheticBoldOffset);
        return boundingBox;
    });
}

Path Font::platformPathForGlyph(Glyph glyph) const
{
    // Core Text returns paths with y pointing up, but callers expect y to be pointing down.
    auto flipY = CGAffineTransformMakeScale(1, -1);
    RetainPtr result = adoptCF(CTFontCreatePathForGlyph(protect(ctFont()).get(), glyph, &flipY));
    if (!result)
        return { };

    auto syntheticBoldOffset = this->syntheticBoldOffset();
    if (syntheticBoldOffset) {
        auto newPath = adoptCF(CGPathCreateMutable());
        CGPathAddPath(newPath.get(), nullptr, result.get());
        auto translation = CGAffineTransformMakeTranslation(syntheticBoldOffset, 0);
        CGPathAddPath(newPath.get(), &translation, result.get());
        return { PathCG::create(WTF::move(newPath)) };
    }

    return { PathCG::create(adoptCF(CGPathCreateMutableCopy(result.get()))) };
}

bool Font::platformSupportsCodePoint(char32_t character, std::optional<char32_t> variation) const
{
    if (variation)
        return false;

    std::array<UniChar, 2> codeUnits;
    std::array<CGGlyph, 2> glyphs;
    CFIndex count = 0;
    U16_APPEND_UNSAFE(codeUnits, count, character);
    return CTFontGetGlyphsForCharacters(protect(ctFont()).get(), codeUnits.data(), glyphs.data(), count);
}

static bool hasGlyphsForCharacterRange(CTFontRef font, UniChar firstCharacter, UniChar lastCharacter, bool expectValidGlyphsForAllCharacters)
{
    const unsigned numberOfCharacters = lastCharacter - firstCharacter + 1;
    Vector<CGGlyph> glyphs(FillWith { }, numberOfCharacters, 0);
    CTFontGetGlyphsForCharacterRange(font, glyphs.begin(), CFRangeMake(firstCharacter, numberOfCharacters));
    glyphs.removeAll(0);

    if (glyphs.isEmpty())
        return false;

    Vector<CGRect> boundingRects(FillWith { }, glyphs.size(), CGRectZero);
    CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationDefault, glyphs.begin(), boundingRects.begin(), glyphs.size());

    unsigned validGlyphsCount = 0;
    for (auto& rect : boundingRects) {
        if (!CGRectIsEmpty(rect))
            ++validGlyphsCount;
    }

    if (expectValidGlyphsForAllCharacters)
        return validGlyphsCount == glyphs.size();

    return validGlyphsCount;
}

bool Font::isProbablyOnlyUsedToRenderIcons() const
{
    RetainPtr platformFont = ctFont();
    if (!platformFont)
        return false;

    // Allow most non-icon fonts to bail early here by testing a single character 'a', without iterating over all basic latin characters.
    UniChar lowercaseACharacter = 'a';
    CGGlyph lowercaseAGlyph;
    if (CTFontGetGlyphsForCharacters(platformFont.get(), &lowercaseACharacter, &lowercaseAGlyph, 1)) {
        CGRect ignoredRect = { };
        if (!CGRectIsEmpty(CTFontGetBoundingRectsForGlyphs(platformFont.get(), kCTFontOrientationDefault, &lowercaseAGlyph, &ignoredRect, 1)))
            return false;
    }

    auto supportedCharacters = adoptCF(CTFontCopyCharacterSet(platformFont.get()));
    if (CFCharacterSetHasMemberInPlane(supportedCharacters.get(), 1) || CFCharacterSetHasMemberInPlane(supportedCharacters.get(), 2))
        return false;

    return !hasGlyphsForCharacterRange(platformFont.get(), ' ', '~', false) && !hasGlyphsForCharacterRange(platformFont.get(), 0x0600, 0x06FF, true);
}

const PAL::OTSVGTable& FontBase::otSVGTable() const
{
    if (!m_otSVGTable) {
        if (auto tableData = adoptCF(CTFontCopyTable(protect(ctFont()).get(), kCTFontTableSVG, kCTFontTableOptionNoOptions)))
            m_otSVGTable = PAL::OTSVGTable(tableData.get(), fontMetrics().unitsPerEm(), platformData().size());
        else
            m_otSVGTable = {{ }};
    }
    return m_otSVGTable.value();
}

template<typename T>
static std::optional<T> readBigEndian(std::span<const uint8_t> bytes)
{
    if (bytes.size() < sizeof(T))
        return std::nullopt;
    T value = 0;
    for (size_t i = 0; i < sizeof(T); ++i)
        value = (value << 8) | bytes[i];
    return value;
}

static std::optional<unsigned> readBigEndian24(std::span<const uint8_t> bytes)
{
    if (bytes.size() < 3)
        return std::nullopt;
    return (bytes[0] << 16) | (bytes[1] << 8) | bytes[2];
}

static std::optional<std::span<const uint8_t>> childPaint(std::span<const uint8_t> paint, unsigned childOffset)
{
    if (!(childOffset && childOffset < paint.size()))
        return std::nullopt;
    return paint.subspan(childOffset);
}

bool colrPaintUsesForegroundColor(std::span<const uint8_t> root)
{
    // 64 stops a cycle from walking forever. The inline capacity matches that cap.
    Vector<size_t, 64> paints;
    paints.append(0);
    size_t visited = 0;
    while (!paints.isEmpty()) {
        if (++visited > 64)
            return true;

        auto offset = paints.takeLast();
        if (offset >= root.size())
            return true;
        auto paint = root.subspan(offset);
        if (paint.empty())
            return true;

        // PaintSolid and PaintVarSolid store the CPAL index after the format byte.
        // 0xFFFF is the foreground color. Formats that are not walked below are
        // treated as foreground so an unread 0xFFFF is not dropped.
        uint8_t format = paint[0];
        if (format == 2 || format == 3) {
            auto paletteIndex = readBigEndian<uint16_t>(paint.subspan(1));
            if (!paletteIndex)
                return true;
            if (*paletteIndex == 0xFFFF)
                return true;
            continue;
        }

        // PaintGlyph (10) and the transform formats (12-31) store the child
        // paint as an Offset24 immediately after the format byte.
        if (format == 10 || (format >= 12 && format <= 31)) {
            auto childOffset = readBigEndian24(paint.subspan(1));
            if (!childOffset)
                return true;
            if (!childPaint(paint, *childOffset))
                return true;
            paints.append(offset + *childOffset);
            continue;
        }

        // PaintComposite: format, source Offset24, mode, backdrop Offset24.
        if (format == 32) {
            auto sourceOffset = readBigEndian24(paint.subspan(1));
            auto backdropOffset = readBigEndian24(paint.subspan(5));
            if (!sourceOffset || !backdropOffset)
                return true;
            if (!childPaint(paint, *sourceOffset) || !childPaint(paint, *backdropOffset))
                return true;
            paints.append(offset + *sourceOffset);
            paints.append(offset + *backdropOffset);
            continue;
        }

        return true;
    }
    return false;
}

static std::optional<uint16_t> opaquePaletteIndexAt(std::span<const uint8_t> root, size_t offset, unsigned depth)
{
    if (!depth || offset >= root.size())
        return std::nullopt;
    auto paint = root.subspan(offset);
    if (paint.empty())
        return std::nullopt;

    uint8_t format = paint[0];
    if (format == 2 || format == 3) {
        auto paletteIndex = readBigEndian<uint16_t>(paint.subspan(1));
        auto alpha = readBigEndian<uint16_t>(paint.subspan(3));
        // 0x4000 is opaque in F2DOT14. 0xFFFF is the foreground color, not a palette entry.
        if (!paletteIndex || !alpha || *paletteIndex == 0xFFFF || *alpha != 0x4000)
            return std::nullopt;
        return *paletteIndex;
    }

    if (format == 10 || (format >= 12 && format <= 31)) {
        auto childOffset = readBigEndian24(paint.subspan(1));
        if (!childOffset || !childPaint(paint, *childOffset))
            return std::nullopt;
        return opaquePaletteIndexAt(root, offset + *childOffset, depth - 1);
    }

    // PaintComposite. Mode 1 is Src and mode 3 is SrcOver; an opaque source hides the backdrop.
    if (format == 32) {
        if (paint.size() < 5)
            return std::nullopt;
        uint8_t mode = paint[4];
        if (mode != 1 && mode != 3)
            return std::nullopt;
        auto sourceOffset = readBigEndian24(paint.subspan(1));
        if (!sourceOffset || !childPaint(paint, *sourceOffset))
            return std::nullopt;
        return opaquePaletteIndexAt(root, offset + *sourceOffset, depth - 1);
    }

    return std::nullopt;
}

std::optional<uint16_t> colrOpaquePaletteIndex(std::span<const uint8_t> root)
{
    return opaquePaletteIndexAt(root, 0, 64);
}

struct COLRGlyphInfo {
    BitVector baseGlyphs;
    BitVector foregroundGlyphs;
    HashMap<Glyph, uint32_t> staticFallbackColors;
};

static std::optional<COLRGlyphInfo> readCOLRGlyphInfo(CTFontRef ctFont)
{
    RetainPtr tableData = adoptCF(CTFontCopyTable(ctFont, kCTFontTableCOLR, kCTFontTableOptionNoOptions));
    if (!tableData)
        return std::nullopt;

    auto bytes = span(tableData.get());
    auto version = readBigEndian<uint16_t>(bytes);
    if (!version || !*version || bytes.size() < 34)
        return std::nullopt;

    auto baseGlyphListOffsetValue = readBigEndian<uint32_t>(bytes.subspan(14));
    if (!baseGlyphListOffsetValue)
        return std::nullopt;
    size_t baseGlyphListOffset = *baseGlyphListOffsetValue;
    if (baseGlyphListOffset > bytes.size())
        return std::nullopt;

    auto baseGlyphList = bytes.subspan(baseGlyphListOffset);
    auto glyphCountValue = readBigEndian<uint32_t>(baseGlyphList);
    if (!glyphCountValue || !*glyphCountValue)
        return std::nullopt;
    size_t glyphCount = *glyphCountValue;
    auto records = baseGlyphList.subspan(4);
    if (glyphCount > records.size() / 6)
        return std::nullopt;

    Vector<Color> palette;
    if (RetainPtr cpalData = adoptCF(CTFontCopyTable(ctFont, kCTFontTableCPAL, kCTFontTableOptionNoOptions))) {
        auto cpalBytes = span(cpalData.get());
        if (auto cpal = OpenTypeCPAL::parse(cpalBytes))
            palette = cpal->defaultColors();
    }

    COLRGlyphInfo info;
    for (size_t i = 0; i < glyphCount; ++i) {
        auto record = records.subspan(i * 6, 6);
        auto glyph = readBigEndian<uint16_t>(record);
        auto paintOffsetValue = readBigEndian<uint32_t>(record.subspan(2));
        if (!glyph || !paintOffsetValue)
            continue;
        info.baseGlyphs.set(*glyph);
        size_t paintOffset = *paintOffsetValue;
        auto paint = childPaint(baseGlyphList, paintOffset);
        if (!paint || colrPaintUsesForegroundColor(*paint))
            info.foregroundGlyphs.set(*glyph);
        else if (auto paletteIndex = colrOpaquePaletteIndex(*paint); paletteIndex && *paletteIndex < palette.size()) {
            auto components = asColorComponents(palette[*paletteIndex].toColorTypeLossy<SRGBA<uint8_t>>().resolved());
            info.staticFallbackColors.set(*glyph, (static_cast<uint32_t>(components[0]) << 24) | (static_cast<uint32_t>(components[1]) << 16) | (static_cast<uint32_t>(components[2]) << 8) | static_cast<uint32_t>(components[3]));
        }
    }
    return info;
}

void FontBase::ensureCOLRGlyphs() const
{
    if (m_didReadCOLRGlyphs)
        return;
    m_didReadCOLRGlyphs = true;
    RetainPtr<CTFontRef> ctFont = this->ctFont();
    if (ctFont) {
        if (auto info = readCOLRGlyphInfo(ctFont.get())) {
            m_colrBaseGlyphs = WTF::move(info->baseGlyphs);
            m_colrGlyphsUsingForegroundColor = WTF::move(info->foregroundGlyphs);
            m_colrStaticFallbackColors = WTF::move(info->staticFallbackColors);
        }
    }
}

std::optional<Color> FontBase::colrStaticFallbackFillColor(Glyph glyph) const
{
    ensureCOLRGlyphs();
    auto iterator = m_colrStaticFallbackColors.find(glyph);
    if (iterator == m_colrStaticFallbackColors.end())
        return std::nullopt;
    uint32_t packed = iterator->value;
    return { SRGBA<uint8_t> {
        static_cast<uint8_t>(packed >> 24),
        static_cast<uint8_t>(packed >> 16),
        static_cast<uint8_t>(packed >> 8),
        static_cast<uint8_t>(packed)
    } };
}

bool FontBase::hasCOLRv1Table() const
{
    if (!m_hasCOLRv1Table) {
        RetainPtr tableData = adoptCF(CTFontCopyTable(protect(ctFont()).get(), kCTFontTableCOLR, kCTFontTableOptionNoOptions));
        if (tableData && CFDataGetLength(tableData.get()) >= 2) {
            auto bytes = span(tableData.get());
            m_hasCOLRv1Table = bytes[0] || bytes[1];
        } else
            m_hasCOLRv1Table = false;
    }
    return *m_hasCOLRv1Table;
}

bool FontBase::glyphIsCOLRv1ColorGlyph(Glyph glyph) const
{
    if (!hasCOLRv1Table())
        return false;

    ensureCOLRGlyphs();
    if (m_colrBaseGlyphs && m_colrBaseGlyphs->get(glyph))
        return true;

    return WTF::switchOn(m_emojiType,
        [](const NoEmojiGlyphs&) {
            // Defensively treat all glyphs as color glyphs if CoreText reported no coverage despite a COLRv1 table.
            return true;
        },
        [](const AllEmojiGlyphs&) { return true; },
        [glyph](const SomeEmojiGlyphs& someEmoji) {
            return someEmoji.colorGlyphs.get(glyph);
        });
}

bool FontBase::colrGlyphUsesForegroundColor(Glyph glyph) const
{
    ensureCOLRGlyphs();
    if (!m_colrGlyphsUsingForegroundColor)
        return false;
    return m_colrGlyphsUsingForegroundColor->get(glyph);
}

bool FontBase::imageBufferGlyphNeedsContextFillColor(Glyph glyph) const
{
    if (auto svgTable = otSVGTable().table) {
        if (PAL::softLinkOTSVGOTSVGTableGetDocumentIndexForGlyph(svgTable, glyph) != kCFNotFound)
            return true;
    }

    if (glyphIsCOLRv1ColorGlyph(glyph))
        return colrGlyphUsesForegroundColor(glyph);

    return true;
}

Font::ComplexColorFormatGlyphs Font::ComplexColorFormatGlyphs::createWithNoRelevantTables()
{
    return { false, 0 };
}

Font::ComplexColorFormatGlyphs Font::ComplexColorFormatGlyphs::createWithRelevantTablesAndGlyphCount(unsigned glyphCount)
{
    return { true, glyphCount };
}

NODELETE bool Font::ComplexColorFormatGlyphs::hasValueFor(Glyph glyph) const
{
    return m_bits.contains(bitForInitialized(glyph));
}

NODELETE bool Font::ComplexColorFormatGlyphs::get(Glyph glyph) const
{
    ASSERT(hasValueFor(glyph));
    return m_bits.contains(bitForValue(glyph));
}

void Font::ComplexColorFormatGlyphs::set(Glyph glyph, bool value)
{
    ASSERT(m_hasRelevantTables);
    ASSERT(!hasValueFor(glyph));
    m_bits.set(bitForInitialized(glyph));
    if (value)
        m_bits.set(bitForValue(glyph));
}

bool FontBase::hasComplexColorFormatTables() const
{
    if (otSVGTable().table)
        return true;

    if (hasCOLRv1Table())
        return true;

#if HAVE(CORE_TEXT_SBIX_IMAGE_SIZE_FUNCTIONS)
    if (auto sbixTableData = adoptCF(CTFontCopyTable(protect(ctFont()).get(), kCTFontTableSbix, kCTFontTableOptionNoOptions)))
        return true;
#endif

    return false;
}

Font::ComplexColorFormatGlyphs& FontBase::glyphsWithComplexColorFormat() const
{
    if (!m_glyphsWithComplexColorFormat) {
        if (hasComplexColorFormatTables()) {
            CFIndex glyphCount = CTFontGetGlyphCount(protect(ctFont()).get());
            if (glyphCount >= 0) {
                m_glyphsWithComplexColorFormat = ComplexColorFormatGlyphs::createWithRelevantTablesAndGlyphCount(glyphCount);
                return m_glyphsWithComplexColorFormat.value();
            }
        }
        m_glyphsWithComplexColorFormat = ComplexColorFormatGlyphs::createWithNoRelevantTables();
    }
    return m_glyphsWithComplexColorFormat.value();
}

bool FontBase::glyphHasComplexColorFormat(Glyph glyphID) const
{
    if (glyphIsCOLRv1ColorGlyph(glyphID))
        return true;

#if HAVE(CORE_TEXT_GLYPHHASCOMPLEXCOLOR_FUNCTION)
    if (PAL::canLoad_CoreText_CTFontHasComplexColorFormatForGlyph())
        return PAL::softLink_CoreText_CTFontHasComplexColorFormatForGlyph(protect(ctFont()).get(), glyphID);
#endif

    if (auto svgTable = otSVGTable().table) {
        if (PAL::softLinkOTSVGOTSVGTableGetDocumentIndexForGlyph(svgTable, glyphID) != kCFNotFound)
            return true;
    }

#if HAVE(CORE_TEXT_SBIX_IMAGE_SIZE_FUNCTIONS)
    // There's no function to directly look up the sbix table, so use the fact that this one returns a non-zero value iff there's an sbix entry.
    if (CTFontGetSbixImageSizeForGlyphAndContentsScale(protect(ctFont()).get(), glyphID, 0))
        return true;
#endif

    return false;
}

std::optional<BitVector> FontBase::findGlyphsRequiringImageBuffer(std::span<const GlyphBufferGlyph> glyphs) const
{
    auto svgTable = otSVGTable().table;
    bool hasCOLRv1 = hasCOLRv1Table();
    if (!svgTable && !hasCOLRv1)
        return { };

    std::optional<BitVector> result;
    for (size_t i = 0; i < glyphs.size(); ++i) {
        bool requiresImageBuffer = (svgTable && PAL::softLinkOTSVGOTSVGTableGetDocumentIndexForGlyph(svgTable, glyphs[i]) != kCFNotFound)
            || (hasCOLRv1 && glyphIsCOLRv1ColorGlyph(glyphs[i]));
        if (requiresImageBuffer) {
            if (!result)
                result = BitVector(glyphs.size());
            result.value().quickSet(i);
        }
    }
    return result;
}

bool FontBase::hasAnyComplexColorFormatGlyphs(std::span<const GlyphBufferGlyph> glyphs) const
{
    auto& complexGlyphs = glyphsWithComplexColorFormat();
    if (!complexGlyphs.hasRelevantTables())
        return false;

    for (auto glyph : glyphs) {
        if (!complexGlyphs.hasValueFor(glyph))
            complexGlyphs.set(glyph, glyphHasComplexColorFormat(glyph));

        if (complexGlyphs.get(glyph))
            return true;
    }
    return false;
}

std::optional<Ref<Font>> Font::fromIPCData(IPCFontData&& data)
{
    return WTF::switchOn(WTF::move(data),
        [] (InstalledFont&& installedFont) -> std::optional<Ref<Font>> {
            return installedFont.toFont();
        },
        [] (CustomFontCreationData&& creationData) -> std::optional<Ref<Font>> {
            Ref fontFaceData = SharedBuffer::create(WTF::move(creationData.fontFaceData));
            RefPtr<FontCustomPlatformData> customPlatformData = FontCustomPlatformData::create(fontFaceData, creationData.itemInCollection);
            if (!customPlatformData)
                return std::nullopt;

            RetainPtr baseFontDescriptor = customPlatformData->fontDescriptor.get();
            if (!baseFontDescriptor)
                return std::nullopt;

            RetainPtr<CFDictionaryRef> attributesDictionary = creationData.attributes ? creationData.attributes->toCFDictionary() : nullptr;
            RetainPtr fontDescriptor = adoptCF(CTFontDescriptorCreateCopyWithAttributes(baseFontDescriptor.get(), attributesDictionary.get()));

            RetainPtr font = adoptCF(CTFontCreateWithFontDescriptor(fontDescriptor.get(), creationData.metadata.pointSize, nullptr));

            return Font::create(FontPlatformData(creationData.metadata, WTF::move(font), WTF::move(customPlatformData)));
        }
    );
}

std::optional<InstalledFont> Font::toSerializableInstalledFont() const
{
    RetainPtr ctFont = this->ctFont();
    if (!ctFont || m_platformData.creationData())
        return std::nullopt;

    SystemUIFontType fontType = CTFontGetUIFontType(ctFont.get());
    if (fontType != SystemUIFontTypeNone) {
        return InstalledFont {
            InstalledFont::SystemUIFont {
                fontType,
                adoptCF(checked_cf_cast<CFStringRef>(CTFontCopyAttribute(ctFont.get(), kCTFontDescriptorLanguageAttribute))).get()
            },
            platformData().metadata()
        };
    }

    RetainPtr fontDescriptor = adoptCF(CTFontCopyFontDescriptor(ctFont.get()));
    RetainPtr attributes = adoptCF(CTFontDescriptorCopyAttributes(fontDescriptor.get()));
    return InstalledFont {
        InstalledFont::PostScriptFont {
            String(adoptCF(CTFontCopyPostScriptName(ctFont.get())).get()),
            CTFontDescriptorGetOptions(fontDescriptor.get()),
            FontPlatformSerializedAttributes::fromCF(attributes.get())
        },
        platformData().metadata()
    };
}

IPCFontData Font::toSerializableFont() const
{
    std::optional<InstalledFont> installedFont = toSerializableInstalledFont();
    if (installedFont)
        return { *installedFont };

    RetainPtr font = ctFont();
    RetainPtr fontDescriptor = adoptCF(CTFontCopyFontDescriptor(font.get()));
    RetainPtr attributes = adoptCF(CTFontDescriptorCopyAttributes(fontDescriptor.get()));

    const auto& data = m_platformData.creationData();
    return { CustomFontCreationData { platformData().metadata(), { protect(data->fontFaceData)->span() }, FontPlatformSerializedAttributes::fromCF(attributes.get()), data->itemInCollection } };
}

#if ENABLE(MULTI_REPRESENTATION_HEIC)

MultiRepresentationHEICMetrics FontBase::metricsForMultiRepresentationHEIC() const
{
    CGRect bounds = CTFontGetTypographicBoundsForAdaptiveImageProvider(ctFont(), nullptr);

    MultiRepresentationHEICMetrics metrics;
    metrics.ascent = CGRectGetMaxY(bounds);
    metrics.descent = -CGRectGetMinY(bounds);
    metrics.width = CGRectGetMaxX(bounds);
    return metrics;
}

#endif

static void fillVectorWithHorizontalGlyphPositions(Vector<CGPoint, 256>& positions, std::span<const CGSize> advances, const FloatPoint& point, CGAffineTransform textMatrix)
{
    // Keep this in sync as the inverse of `DrawGlyphsRecorder::recordDrawGlyphs`.
    // The input positions are in the context's coordinate system, without the text matrix.
    // However, the positions that CT/CG accept are in the text matrix's coordinate system.
    // The text matrix maps from text's coordinate system to the context's (non-text) coordinate system.
    // We need to figure out what to deliver CT, inside the text's coordinate system, such that it ends up coincident with the input in the context's coordinate system.
    //
    // CTM * text matrix * positions we need to deliver to CT = CTM * input positions
    // Solving for the positions we need to deliver to CT, we get
    // positions we need to deliver to CT = inverse(text matrix) * input positions
    CGAffineTransform matrix = CGAffineTransformInvert(textMatrix);
    positions[0] = CGPointApplyAffineTransform(point, matrix);
    for (size_t i = 1; i < advances.size(); ++i) {
        CGSize advance = CGSizeApplyAffineTransform(advances[i - 1], matrix);
        positions[i].x = positions[i - 1].x + advance.width;
        positions[i].y = positions[i - 1].y + advance.height;
    }
}

static void fillVectorWithVerticalGlyphPositions(Vector<CGPoint, 256>& positions, std::span<const CGSize> translations, std::span<const CGSize> advances, const FloatPoint& point, float ascentDelta, CGAffineTransform textMatrix)
{
    // Keep this function in sync as the inverse of `DrawGlyphsRecorder::recordDrawGlyphs`.

    // It's important to realize we're dealing with 4 coordinate systems here:
    // 1. Physical coordinate system. This is what the user sees.
    // 2. User coordinate system. This is the coordinate system of just the CTM. For vertical text, this is just like the normal WebKit increasing-Y-down
    //        coordinate system, except we're rotated right, so logical right is physical down. (We do this so logical inline progression proceeds in the
    //        logically increasing-X dimension, just as it would if we weren't doing vertical stuff.)
    // 3. Text coordinate system. This is the coordinate of the text matrix concatenated with the CTM. For vertical text, this is rotated such that
    //        increasing Y goes physically up, and increasing X goes physically right. The control points in font contours are authored according to this
    //        increasing-Y-up coordinate system.
    // 4. Synthetic-oblique-less text coordinate system. This would be identical to the text coordinate system if synthetic oblique was not in effect. This
    //        is useful because, when we're moving glyphs around, we usually don't want to consider synthetic oblique. Instead, synthetic oblique is just
    //        a rasterization-time effect, and not used for glyph positioning/layout.
    //        FIXME: Does this mean that synthetic oblique should always be applied on the result of rotateLeftTransform() in computeTextMatrix(),
    //        rather than the other way around?

    // Imagine an vertical upright glyph:
    // +--------------------------+
    // |      ___       ___       |
    // |      \  \     /  /       |
    // |       \  \   /  /        |
    // |        \  \ /  /         |
    // |         \  V  /          |
    // |          \   /           |
    // |          |   |           |
    // |          |   |           |
    // |          |   |           |
    // |          |   |           |
    // |          |___|           |
    // |                          |
    // +--------------------------+
    //
    // The ideographic baseline lies in the center of the glyph, and the alphabetic baseline lies to the left of it:
    //     |        |
    // +---|--------|-------------+
    // |   |  ___   |   ___       |
    // |   |  \  \  |  /  /       |
    // |   |   \  \ | /  /        |
    // |   |    \  \|/  /         |
    // |   |     \  |  /          |
    // |   |      \ | /           |
    // |   |      | | |           |
    // |   |      | | |           |
    // |   |      | | |           |
    // |   |      | | |           |
    // |   |      |_|_|           |
    // |   |        |             |
    // +---|--------|-------------+
    //     |        | <== ideographic baseline
    //     | <== alphabetic baseline
    //
    // The glyph itself has a local origin, which is the position sent to Core Text. The control points of the contours are defined relative to this point.
    // +--------------------------+
    // |      ___       ___       |
    // |      \  \     /  /       |
    // |       \  \   /  /        |
    // |        \  \ /  /         |
    // |         \  V  /          |
    // |          \   /           |
    // |          |   |           |
    // |          |   |           |
    // |          |   |           |
    // * <= here  |   |           |
    // |          |___|           |
    // |                          |
    // +--------------------------+
    //
    // Now, for horizontal text, we can do the simple thing of just:
    // 1. Place the pen at a position. Record this position as the local origin of the first glyph
    // 2. Move the pen according to the glyph's advance
    // 3. Record a new position as the local origin of the next glyph
    // 4. Go to 2
    // However, for vertical text, we can't get away with this because the glyph origins are not on the baseline.
    // This is what the "vertical translation for a glyph" is for. It contains this vector:
    // +---A--------B-------------+
    // |           /              |
    // |          /               |
    // |        --                |
    // |       /                  |
    // |      /                   |
    // |    --                    |
    // |   /                      |
    // |  /                       |
    // ||_                        |
    // C                          |
    // |                          |
    // |                          |
    // +--------------------------+
    // It points from the pen position on the ideographic baseline to the glyph's local origin. This is (usually) physically
    // down-and-to-the-left. Core Text gives us these vectors in the text coordinate system, and so therefore these vectors (usually) have
    // both X and Y components negative.

    // The goal of this function is to produce glyph origins in the text coordinate system, because that's what Core Text expects. The "advances"
    // and "point" parameters to this function are in the user coordinate system. The "translations" parameter is in the "synthetic-oblique-less
    // text coordinate system."

    // The text matrix transforms points from text coordinates to user coordinates. However, we're trying to produce text coordinates from
    // user coordinates, so we invert it.
    CGAffineTransform transform = CGAffineTransformInvert(textMatrix);

    // Because the "vertical translation for a glyph" vector starts at the ideographic baseline (the point B in the above diagram), we have to
    // adjust the pen position to start there. WebKit's text routines start out using the alphabetic baseline (point A in the diagram above) so we
    // adjust the start position here, which has the effect of shifting the whole run altogether.
    //
    // ascentDelta is (usually) a negative number, and represents the distance between the ideographic baseline to the alphabetic baseline.
    // In user coordinates, we want to adjust the Y component to make a horizontal physical change. And, because the user coordinate system is
    // logically increasing-Y-down, we add the value, which is negative, to move us logically up, which is physically to the right. Now our position
    // is at the point labeled B in the above diagram, in user coordinates.
    auto position = CGPointMake(point.x(), point.y() + ascentDelta);

    static const auto constantSyntheticTextMatrixOmittingOblique = computeBaseVerticalTextMatrix(computeBaseOverallTextMatrix(std::nullopt)); // See fillVectorWithVerticalGlyphPositions(), which describes what this is.

    for (unsigned i = 0; i < translations.size(); ++i) {
        // The "translations" parameter is in the "synthetic-oblique-less text coordinate system" and we want to add it to the position in the user
        // coordinate system. Luckily, the text matrix (or, at least the version of the text matrix that doesn't include synthetic oblique) does exactly
        // this. So, we just create the synthetic-oblique-less text matrix, and run the translation through it. This gives us the translation in user
        // coordinates.
        auto translationInUserCoordinates = CGSizeApplyAffineTransform(translations[i], constantSyntheticTextMatrixOmittingOblique);

        // Now we can add the position in user coordinates with the translation in user coordinates.
        auto positionInUserCoordinates = CGPointMake(position.x + translationInUserCoordinates.width, position.y + translationInUserCoordinates.height);

        // And then put it back in font coordinates for submission to Core Text. Yay!
        positions[i] = CGPointApplyAffineTransform(positionInUserCoordinates, transform);

        // Advance the position to the next position in user coordinates. Both the advances and position are in user coordinates.
        position.x += advances[i].width;
        position.y += advances[i].height;
    }
}

namespace {
// CTFontDrawGlyphs state holder for invocations that call with same data but different points.
class RepeatedDrawGlyphs {
    WTF_MAKE_NONCOPYABLE(RepeatedDrawGlyphs);
public:
    RepeatedDrawGlyphs(const FontBase& font, std::span<const CGGlyph> glyphs, std::span<const CGSize> advances, const AffineTransform& textMatrix)
        : m_ctFont(font.platformData().ctFont())
        , m_glyphs(glyphs)
        , m_advances(advances)
        , m_textMatrix(textMatrix)
        , m_positions(glyphs.size())
    {
        if (font.platformData().orientation() != FontOrientation::Vertical || m_glyphs.empty())
            return;

        m_translations = Vector<CGSize, 256>(m_glyphs.size());
        CTFontGetVerticalTranslationsForGlyphs(m_ctFont.get(), m_glyphs.data(), m_translations->mutableSpan().data(), m_glyphs.size());
        m_ascentDelta = font.fontMetrics().ascent(FontBaseline::Ideographic) - font.fontMetrics().ascent();
    }

    void showGlyphsWithAdvances(const FloatPoint& point, CGContextRef context)
    {
        if (m_glyphs.empty())
            return;

        if (m_translations)
            fillVectorWithVerticalGlyphPositions(m_positions, m_translations->span(), m_advances, point, m_ascentDelta, m_textMatrix);
        else
            fillVectorWithHorizontalGlyphPositions(m_positions, m_advances, point, m_textMatrix);

        CTFontDrawGlyphs(m_ctFont.get(), m_glyphs.data(), m_positions.span().data(), m_glyphs.size(), context);
    }

private:
    const RetainPtr<CTFontRef> m_ctFont;
    const std::span<const CGGlyph> m_glyphs;
    std::span<const CGSize> m_advances;
    CGAffineTransform m_textMatrix;
    float m_ascentDelta { 0 };
    Vector<CGPoint, 256> m_positions;
    std::optional<Vector<CGSize, 256>> m_translations;
};
}

void FontBase::drawGlyphs(GraphicsContext& context, std::span<const GlyphBufferGlyph> glyphs, std::span<const GlyphBufferAdvance> advances, const FloatPoint& anchorPoint, FontSmoothingMode smoothingMode) const
{
    const auto& platformData = this->platformData();
    if (!platformData.size())
        return;

    if (isInGPUProcess() && hasAnyComplexColorFormatGlyphs(glyphs)) {
        ASSERT_NOT_REACHED();
        return;
    }

    if (!allowsAntialiasing())
        smoothingMode = FontSmoothingMode::None;

    auto textMatrix = computeTextMatrix(*this);
    auto shadow = context.dropShadow();
    bool shouldSubpixelQuantizeFonts = context.shouldSubpixelQuantizeFonts();
    bool shadowsIgnoreTransforms = context.shadowsIgnoreTransforms();
    AffineTransform contextCTM = context.getCTM();

    float syntheticBoldOffset = this->syntheticBoldOffset();
    if (syntheticBoldOffset && !contextCTM.isIdentityOrTranslationOrFlipped()) {
        FloatSize horizontalUnitSizeInDevicePixels = contextCTM.mapSize(FloatSize(1, 0));
        float horizontalUnitLengthInDevicePixels = sqrtf(horizontalUnitSizeInDevicePixels.width() * horizontalUnitSizeInDevicePixels.width() + horizontalUnitSizeInDevicePixels.height() * horizontalUnitSizeInDevicePixels.height());
        if (horizontalUnitLengthInDevicePixels) {
            // Make sure that a scaled down context won't blow up the gap between the glyphs.
            syntheticBoldOffset = std::min(syntheticBoldOffset, syntheticBoldOffset / horizontalUnitLengthInDevicePixels);
        }
    }

    bool hasSimpleShadow = context.textDrawingMode() == TextDrawingMode::Fill && shadow && shadow->color.isValid() && !shadow->radius && !platformData.isColorBitmapFont() && (!shadowsIgnoreTransforms || contextCTM.isIdentityOrTranslationOrFlipped()) && !context.isInTransparencyLayer();

    RetainPtr<CGContextRef> cgContext = context.platformContext();

#if !PLATFORM(IOS_FAMILY)
    bool shouldSmoothFonts = smoothingMode != FontSmoothingMode::Antialiased && smoothingMode != FontSmoothingMode::None;
    if (shouldSmoothFonts != context.shouldSmoothFonts()) {
        context.didInvalidatePlatformState(GraphicsContextState::Change::ShouldSmoothFonts);
        CGContextSetShouldSmoothFonts(cgContext.get(), shouldSmoothFonts);
    }
#endif

    bool shouldAntialias = smoothingMode != FontSmoothingMode::None;
    if (shouldAntialias != context.shouldAntialias()) {
        context.didInvalidatePlatformState(GraphicsContextState::Change::ShouldAntialias);
        CGContextSetShouldAntialias(cgContext.get(), shouldAntialias);
    }

    CGContextSetTextMatrix(cgContext.get(), textMatrix);
    CGContextSetFontSize(cgContext.get(), platformData.size());
    CGContextSetShouldAntialiasFonts(cgContext.get(), true);
    CGContextSetShouldSubpixelPositionFonts(cgContext.get(), true);

    CGAffineTransform contextTransform = CGContextGetCTM(cgContext.get());
    bool isTranslationOrIntegralScale = WTF::isIntegral(contextTransform.a) && WTF::isIntegral(contextTransform.d) && contextTransform.b == 0.f && contextTransform.c == 0.f;
    bool isRotated = ((contextTransform.b || contextTransform.c) && (contextTransform.a || contextTransform.d));
    CGContextSetShouldSubpixelQuantizeFonts(cgContext.get(), isTranslationOrIntegralScale || (!isRotated && shouldSubpixelQuantizeFonts));

    RepeatedDrawGlyphs repeatedDrawGlyphs { *this, glyphs, advances, textMatrix };

    if (hasSimpleShadow) {
        // Paint simple shadows ourselves instead of relying on CG shadows, to avoid losing subpixel antialiasing.
        context.didInvalidatePlatformState(GraphicsContextState::Change::DropShadow);
        auto shadowTextOffset = anchorPoint + context.platformShadowOffset(shadow->offset);
        RetainPtr shadowFillCGColor = cachedCGColorInDestinationStandardRange(shadow->color.colorWithAlphaMultipliedBy(context.fillColor().alphaAsFloat()), context.colorSpace());
        RetainPtr originalFillColor = CGContextGetFillColorAsColor(cgContext.get());
        CGContextSetStyle(cgContext.get(), nullptr);
        CGContextSetFillColorWithColor(cgContext.get(), shadowFillCGColor.get());
        repeatedDrawGlyphs.showGlyphsWithAdvances(shadowTextOffset, cgContext.get());
        if (syntheticBoldOffset)
            repeatedDrawGlyphs.showGlyphsWithAdvances(shadowTextOffset + FloatSize(syntheticBoldOffset, 0), cgContext.get());
        CGContextSetFillColorWithColor(cgContext.get(), originalFillColor.get());
    }

    repeatedDrawGlyphs.showGlyphsWithAdvances(anchorPoint, cgContext.get());

    if (syntheticBoldOffset)
        repeatedDrawGlyphs.showGlyphsWithAdvances(anchorPoint + FloatSize(syntheticBoldOffset, 0), cgContext.get());

    // For now, reset to identity: safe guard for platform draws that assume identity
    // text matrix.
    CGContextSetTextMatrix(cgContext.get(), CGAffineTransformIdentity);

    context.updatePlatformContextState();
}

} // namespace WebCore
