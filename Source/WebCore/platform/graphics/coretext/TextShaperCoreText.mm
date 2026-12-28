/*
 * Copyright (C) 2007-2024 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "TextShaper.h"

#import "Font.h"
#import "FontDescription.h"
#import "Logging.h"
#import "SimpleFontDataCoreText.h"
#import <CoreText/CoreText.h>
#import <mutex>
#import <pal/spi/cf/CoreTextSPI.h>
#import <wtf/Borrow.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/SoftLinking.h>

namespace WebCore {

static std::span<const CFIndex> CTRunGetStringIndicesPtrSpan(CTRunRef ctRun)
{
    auto* coreTextIndicesPtr = CTRunGetStringIndicesPtr(ctRun);
    if (!coreTextIndicesPtr)
        return { };
    return unsafeMakeSpan(coreTextIndicesPtr, CTRunGetGlyphCount(ctRun));
}

static std::span<const CGGlyph> CTRunGetGlyphsSpan(CTRunRef ctRun)
{
    auto* glyphsPtr = CTRunGetGlyphsPtr(ctRun);
    if (!glyphsPtr)
        return { };
    return unsafeMakeSpan(glyphsPtr, CTRunGetGlyphCount(ctRun));
}

static std::span<const CGSize> CTRunGetAdvancesSpan(CTRunRef ctRun)
{
    auto* baseAdvances = CTRunGetAdvancesPtr(ctRun);
    if (!baseAdvances)
        return { };
    return unsafeMakeSpan(baseAdvances, CTRunGetGlyphCount(ctRun));
}

static FloatSize flipped(CGSize size)
{
    return FloatSize(size.width, -size.height);
}

static FloatPoint flipped(CGPoint point)
{
    return FloatPoint(point.x, -point.y);
}

static void fillShapedGlyphRun(ShapedGlyphRun& run, CTRunRef ctRun, std::span<const unsigned> originalIndices)
{
    unsigned glyphCount = CTRunGetGlyphCount(ctRun);
    run.initialAdvance = flipped(CTRunGetInitialAdvance(ctRun));
    run.isLTR = !(CTRunGetStatus(ctRun) & kCTRunStatusRightToLeft);

    auto coreTextIndicesSpan = CTRunGetStringIndicesPtrSpan(ctRun);
    Vector<CFIndex> coreTextIndices;
    if (!coreTextIndicesSpan.data()) {
        coreTextIndices.grow(glyphCount);
        CTRunGetStringIndices(ctRun, CFRangeMake(0, 0), coreTextIndices.mutableSpan().data());
        coreTextIndicesSpan = coreTextIndices.span();
    }
    if (originalIndices.empty())
        run.stringIndices = coreTextIndicesSpan;
    else {
        run.stringIndices = Vector<unsigned, 64>(glyphCount, [&](size_t i) {
            return originalIndices[coreTextIndicesSpan[i]];
        });
    }

    if (auto glyphsSpan = CTRunGetGlyphsSpan(ctRun); glyphsSpan.data())
        run.glyphs = glyphsSpan;
    else {
        run.glyphs.grow(glyphCount);
        CTRunGetGlyphs(ctRun, CFRangeMake(0, 0), run.glyphs.mutableSpan().data());
    }

    if (CTRunGetStatus(ctRun) & kCTRunStatusHasOrigins) {
        Vector<CGSize, 64> baseAdvances(glyphCount);
        Vector<CGPoint, 64> glyphOrigins(glyphCount);
        CTRunGetBaseAdvancesAndOrigins(ctRun, CFRangeMake(0, 0), baseAdvances.mutableSpan().data(), glyphOrigins.mutableSpan().data());
        run.advances = Vector<FloatSize, 64>::map(baseAdvances, [](auto& advance) {
            return flipped(advance);
        });
        run.origins = Vector<FloatPoint, 64>::map(glyphOrigins, [](auto& origin) {
            return flipped(origin);
        });
    } else {
        auto baseAdvancesSpan = CTRunGetAdvancesSpan(ctRun);
        Vector<CGSize, 64> baseAdvances;
        if (!baseAdvancesSpan.data()) {
            baseAdvances.grow(glyphCount);
            CTRunGetAdvances(ctRun, CFRangeMake(0, 0), baseAdvances.mutableSpan().data());
            baseAdvancesSpan = baseAdvances.span();
        }
        run.advances = Vector<FloatSize, 64>::map(baseAdvancesSpan, [](auto& advance) {
            return flipped(advance);
        });
    }

    auto runRange = CTRunGetStringRange(ctRun);
    auto originalIndex = [&](CFIndex index) -> unsigned {
        return originalIndices.empty() ? index : originalIndices[index];
    };
    run.stringBegin = originalIndex(runRange.location);
    run.stringEnd = originalIndex(runRange.location + runRange.length);

    LOG_WITH_STREAM(TextShaping,
        stream << "Shaping result: " << glyphCount << " glyphs.\n";
        stream << "Glyphs:";
        for (auto glyph : run.glyphs)
            stream << " " << glyph;
        stream << "\n";
        stream << "Advances:";
        for (auto& advance : run.advances)
            stream << " " << advance;
        stream << "\n";
        stream << "Origins:";
        if (run.origins.isEmpty())
            stream << " empty";
        else {
            for (auto& origin : run.origins)
                stream << " " << origin;
        }
        stream << "\n";
        stream << "Offsets:";
        for (auto index : run.stringIndices)
            stream << " " << index;
        stream << "\n";
        stream << "Initial advance: " << run.initialAdvance;
    );
}

class CoreTextSubstitutedFont final : public TextShaper::SubstitutedFont {
public:
    CoreTextSubstitutedFont(CTFontRef font, RetainPtr<CFTypeRef>&& objectForEqualityCheck)
        : m_font(font)
        , m_objectForEqualityCheck(WTF::move(objectForEqualityCheck))
    {
    }

    bool isLastResort() const final
    {
        RetainPtr fontName = adoptCF(CTFontCopyPostScriptName(m_font.get()));
        return CFEqual(fontName.get(), CFSTR("LastResort"));
    }

    bool isSameFont(const FontPlatformData& fontPlatformData) const final
    {
        return safeCFEqual(fontPlatformData.objectForEqualityCheck().get(), m_objectForEqualityCheck.get());
    }

    FontPlatformData platformData() const final
    {
        return FontPlatformData(m_font.get(), CTFontGetSize(m_font.get()));
    }

private:
    RetainPtr<CTFontRef> m_font;
    RetainPtr<CFTypeRef> m_objectForEqualityCheck;
};

struct ProviderInfo {
    std::span<const char16_t> characters;
    RetainPtr<CFDictionaryRef> attributes;
};

NODELETE static const UniChar* provideStringAndAttributes(CFIndex stringIndex, CFIndex* charCount, CFDictionaryRef* attributes, void* refCon)
{
    ProviderInfo* info = static_cast<struct ProviderInfo*>(refCon);
    if (stringIndex < 0 || static_cast<size_t>(stringIndex) >= info->characters.size())
        return 0;

    *charCount = info->characters.size() - stringIndex;
    *attributes = info->attributes.get();
    return reinterpret_cast<const UniChar*>(info->characters.subspan(stringIndex).data());
}

enum class CoreTextTypesetterEmbeddingLevel : short { LTR = 0, RTL = 1 };

NEVER_INLINE static RetainPtr<CFDictionaryRef> buildCoreTextTypesetterEmbeddingLevelDictionary(CoreTextTypesetterEmbeddingLevel embeddingLevel)
{
    auto embeddingLevelValue = std::to_underlying(embeddingLevel);
    static_assert(std::is_same_v<short, decltype(embeddingLevelValue)>);
    const void* optionKeys[] = { kCTTypesetterOptionForcedEmbeddingLevel };
    RetainPtr cfEmbeddingLevelValue = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberShortType, &embeddingLevelValue));
    const void* optionValues[] = { cfEmbeddingLevelValue.get() };
    return adoptCF(CFDictionaryCreate(kCFAllocatorDefault, optionKeys, optionValues, std::size(optionKeys), &kCFCopyStringDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
}

template<CoreTextTypesetterEmbeddingLevel embeddingLevel>
static CFDictionaryRef typesetterOptionsSingleton()
{
    static LazyNeverDestroyed<RetainPtr<CFDictionaryRef>> options;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [&] {
        options.construct(buildCoreTextTypesetterEmbeddingLevelDictionary(embeddingLevel));
    });
    return options.get().get();
}

static Vector<unsigned, 64> replacePrecomposedClusters(std::span<const char16_t> characters, std::span<const PrecomposedCluster> precomposedClusters, Vector<char16_t, 64>& charactersToShape)
{
    Vector<unsigned, 64> originalIndices;
    unsigned offset = 0;
    auto appendUnchanged = [&](unsigned end) {
        charactersToShape.append(characters.subspan(offset, end - offset));
        originalIndices.appendUsingFunctor(end - offset, [&](size_t i) {
            return offset + i;
        });
        offset = end;
    };

    for (auto& cluster : precomposedClusters) {
        appendUnchanged(cluster.start);

        if (U_IS_BMP(cluster.character)) {
            charactersToShape.append(static_cast<char16_t>(cluster.character));
            originalIndices.append(cluster.start);
        } else {
            charactersToShape.appendList({ U16_LEAD(cluster.character), U16_TRAIL(cluster.character) });
            originalIndices.appendList({ cluster.start, cluster.start });
        }
        offset = cluster.end;
    }
    appendUnchanged(characters.size());
    originalIndices.append(characters.size());
    return originalIndices;
}

void TextShaper::shape(const Font& font, std::span<const char16_t> originalCharacters, bool allowsPlatformFontFallback, std::span<const PrecomposedCluster> precomposedClusters, ShapedGlyphRuns& runs, NOESCAPE const ScopedLambda<void(ShapedGlyphRun&, const SubstitutedFont&)>& didSubstituteFont) const
{
    auto characters = originalCharacters;
    Vector<char16_t, 64> charactersToShape;
    Vector<unsigned, 64> originalIndices;
    if (!precomposedClusters.empty()) {
        originalIndices = replacePrecomposedClusters(originalCharacters, precomposedClusters, charactersToShape);
        characters = charactersToShape.span();
    }

    RetainPtr<CFDictionaryRef> stringAttributes;
    if (allowsPlatformFontFallback) {
        stringAttributes = adoptCF(CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, getCFStringAttributes(font, m_parameters.enableKerning, font.platformData().orientation(), m_fontDescription.usedLocale()).get()));
        // We don't know which font should be used to render this grapheme cluster, so enable CoreText's fallback mechanism by using the CTFont which doesn't have CoreText's fallback disabled.
        CFDictionarySetValue(const_cast<CFMutableDictionaryRef>(stringAttributes.get()), kCTFontAttributeName, font.platformData().ctFont());
    } else
        stringAttributes = getCFStringAttributes(font, m_parameters.enableKerning, font.platformData().orientation(), m_fontDescription.usedLocale());

    bool isLTR = m_parameters.direction == TextDirection::LTR;

    LOG_WITH_STREAM(TextShaping,
        stream << "Complex shaping " << characters.size() << " code units with info " << String(adoptCF(CFCopyDescription(stringAttributes.get())).get()) << ".\n";
        stream << "Font attributes: " << String(adoptCF(CFCopyDescription(adoptCF(CTFontDescriptorCopyAttributes(adoptCF(CTFontCopyFontDescriptor(font.platformData().ctFont())).get())).get())).get()) << "\n";
        stream << "Code Units:";
        for (auto codePoint : characters)
            stream << " " << codePoint;
        stream << "\n";
    );

    RetainPtr<CTLineRef> line;
    ProviderInfo info { characters, stringAttributes.get() };
    if (!m_parameters.mayUseNaturalWritingDirection || m_parameters.directionalOverride) {
        // FIXME: Some SDKs complain that the second parameter below cannot be null.
        IGNORE_NULL_CHECK_WARNINGS_BEGIN
        RetainPtr typesetter = adoptCF(CTTypesetterCreateWithUniCharProviderAndOptions(&provideStringAndAttributes, 0, &info, isLTR ? typesetterOptionsSingleton<CoreTextTypesetterEmbeddingLevel::LTR>() : typesetterOptionsSingleton<CoreTextTypesetterEmbeddingLevel::RTL>()));
        IGNORE_NULL_CHECK_WARNINGS_END

        if (!typesetter)
            return;

        LOG_WITH_STREAM(TextShaping, stream << "Forcing " << (isLTR ? "ltr" : "rtl"));

        line = adoptCF(CTTypesetterCreateLine(typesetter.get(), CFRangeMake(0, 0)));
    } else {
        LOG_WITH_STREAM(TextShaping, stream << "Not forcing direction");

        line = adoptCF(CTLineCreateWithUniCharProvider(&provideStringAndAttributes, nullptr, &info));
    }

    if (!line)
        return;

    RetainPtr runArray = CTLineGetGlyphRuns(line.get());
    if (!runArray)
        return;

    CFIndex runCount = CFArrayGetCount(runArray.get());

    LOG_WITH_STREAM(TextShaping, stream << "Result: " << runCount << " runs.");

    for (CFIndex r = 0; r < runCount; r++) {
        RetainPtr ctRun = static_cast<CTRunRef>(CFArrayGetValueAtIndex(runArray.get(), isLTR ? r : runCount - 1 - r));
        ASSERT(CFGetTypeID(ctRun.get()) == CTRunGetTypeID());

        LOG_WITH_STREAM(TextShaping, stream << "Run " << r << ":");

        runs.constructAndAppend();
        auto borrowedRuns = borrow(runs);
        auto& run = borrowedRuns->last();
        fillShapedGlyphRun(run, ctRun.get(), originalIndices.span());

        // Without platform fallback, CoreText's font fallback is disabled, so every run uses the font.
        if (allowsPlatformFontFallback) {
            RetainPtr runAttributes = CTRunGetAttributes(ctRun.get());
            RetainPtr runCTFont = static_cast<CTFontRef>(CFDictionaryGetValue(runAttributes.get(), kCTFontAttributeName));
            ASSERT(runCTFont && CFGetTypeID(runCTFont.get()) == CTFontGetTypeID());
            auto runFontEqualityObject = FontPlatformData::objectForEqualityCheck(runCTFont.get());
            if (!safeCFEqual(runFontEqualityObject.get(), font.platformData().objectForEqualityCheck().get())) {
                CoreTextSubstitutedFont substitutedFont { runCTFont.get(), WTF::move(runFontEqualityObject) };
                didSubstituteFont(run, substitutedFont);
                continue;
            }
        }

        run.font = &font;
    }
}

} // namespace WebCore
