/*
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2024 Samuel Weinig <sam@webkit.org>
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
#include "CSSFontFaceSet.h"

#include "CSSFontFaceSource.h"
#include "CSSFontFamilyNameValue.h"
#include "CSSFontSelector.h"
#include "CSSKeywordValue.h"
#include "CSSParser.h"
#include "CSSPrimitiveValue.h"
#include "CSSPropertyParserConsumer+Font.h"
#include "CSSSegmentedFontFace.h"
#include "CSSValueList.h"
#include "CSSValuePool.h"
#include "FontCache.h"
#include "FontSelectionValueInlines.h"
#include "StylePrimitiveNumericTypes+Conversions.h"
#include "StyleProperties.h"
#include <ranges>
#include <wtf/Borrow.h>

namespace WebCore {

CSSFontFaceSet::CSSFontFaceSet(CSSFontSelector* owningFontSelector)
    : m_owningFontSelector(owningFontSelector)
{
}

CSSFontFaceSet::~CSSFontFaceSet()
{
    for (Ref face : borrow(m_faces).get())
        face->removeClient(*this);

    for (auto& face : std::exchange(m_removedLoadingFaces, { }))
        face->removeClient(*this);

    for (auto& pair : m_locallyInstalledFacesLookupTable) {
        for (auto& face : pair.value)
            face->removeClient(*this);
    }
}

void CSSFontFaceSet::addFontModifiedObserver(const FontModifiedObserver& fontModifiedObserver)
{
    auto result = m_fontModifiedObservers.add(fontModifiedObserver);
    ASSERT_UNUSED(result, result.isNewEntry);
}

void CSSFontFaceSet::addFontEventClient(const FontEventClient& fontEventClient)
{
    auto result = m_fontEventClients.add(fontEventClient);
    ASSERT_UNUSED(result, result.isNewEntry);
}

void CSSFontFaceSet::incrementActiveCount()
{
    ++m_activeCount;
    if (m_activeCount == 1) {
        m_status = Status::Loading;
        m_fontEventClients.forEach([] (auto& client) {
            client.startedLoading();
        });
    }
}

void CSSFontFaceSet::decrementActiveCount()
{
    --m_activeCount;
    if (!m_activeCount) {
        m_status = Status::Loaded;
        m_fontEventClients.forEach([] (auto& client) {
            client.completedLoading();
        });
    }
}

bool CSSFontFaceSet::hasFace(const CSSFontFace& face) const
{
    for (auto& myFace : m_faces) {
        if (myFace.ptr() == &face)
            return true;
    }

    return false;
}

// Calling updateStyleIfNeeded() might delete |this|.
void CSSFontFaceSet::updateStyleIfNeeded()
{
    if (m_owningFontSelector)
        protect(*m_owningFontSelector)->updateStyleIfNeeded();
}

void CSSFontFaceSet::ensureLocalFontFacesForFamilyRegistered(const AtomString& familyName)
{
    ASSERT(m_owningFontSelector);
    if (m_locallyInstalledFacesLookupTable.contains(familyName))
        return;

    Ref owningFontSelector = *m_owningFontSelector;
    if (!owningFontSelector->scriptExecutionContext())
        return;
    auto allowUserInstalledFonts = protect(owningFontSelector->scriptExecutionContext())->settingsValues().shouldAllowUserInstalledFonts ? AllowUserInstalledFonts::Yes : AllowUserInstalledFonts::No;
    auto capabilities = protect(FontCache::forCurrentThread())->getFontSelectionCapabilitiesInFamily(familyName, allowUserInstalledFonts);
    if (capabilities.isEmpty())
        return;

    Vector<Ref<CSSFontFace>> faces;
    for (auto item : capabilities) {
        auto face = CSSFontFace::create(owningFontSelector, nullptr, nullptr, true);

        auto& pool = protect(owningFontSelector->scriptExecutionContext())->cssValuePool();
        face->setFamily(pool.createFontFamilyNameValue(familyName));
        face->setFontSelectionCapabilities(item);
        face->adoptSource(makeUniqueWithoutRefCountedCheck<CSSFontFaceSource>(face.get(), familyName));
        ASSERT(!face->computeFailureState());
        faces.append(WTF::move(face));
    }
    m_locallyInstalledFacesLookupTable.add(familyName, WTF::move(faces));
}

AtomString CSSFontFaceSet::familyName(const CSSValue& value)
{
    if (auto* fontFamilyNameValue = dynamicDowncast<CSSFontFamilyNameValue>(value))
        return fontFamilyNameValue->fontFamilyName().value;

    // We need to use the raw text for all the generic family types, since @font-face is a way of actually
    // defining what font to use for those types.
    if (auto* keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        switch (keywordValue->valueID()) {
        case CSSValueID::Serif:
            return serifFamily.get();
        case CSSValueID::SansSerif:
            return sansSerifFamily.get();
        case CSSValueID::Cursive:
            return cursiveFamily.get();
        case CSSValueID::Fantasy:
            return fantasyFamily.get();
        case CSSValueID::Monospace:
            return monospaceFamily.get();
        case CSSValueID::WebkitPictograph:
            return pictographFamily.get();
        case CSSValueID::SystemUi:
            return systemUiFamily.get();
        case CSSValueID::Math:
            return mathFamily.get();
        default:
            return { };
        }
    }

    return { };
}

void CSSFontFaceSet::addToFacesLookupTable(CSSFontFace& face)
{
    auto family = face.familyCSSValue();
    if (!family) {
        // If the font has failed, there's no point in actually adding it to m_facesLookupTable,
        // because no font requests can actually use it for anything. So, let's just ... not add it.
        return;
    }

    auto familyName = CSSFontFaceSet::familyName(*family);
    if (familyName.isNull())
        return;

    auto addResult = m_facesLookupTable.add(familyName, Vector<Ref<CSSFontFace>>());
    auto& familyFontFaces = addResult.iterator->value;
    if (addResult.isNewEntry) {
        // m_locallyInstalledFontFaces grows without bound, eventually incorporating every font installed on the system.
        // This is by design.
        if (m_owningFontSelector)
            ensureLocalFontFacesForFamilyRegistered(familyName);
        familyFontFaces = { };
    }

    familyFontFaces.append(face);
}

void CSSFontFaceSet::add(CSSFontFace& face)
{
    ASSERT(!hasFace(face));

    m_fontModifiedObservers.forEach([] (auto& observer) {
        observer();
    });

    if (!m_removedLoadingFaces.remove(face))
        face.addClient(*this);
    emptyCaches();

    if (face.cssConnection())
        m_faces.insert(m_facesPartitionIndex++, face);
    else
        m_faces.append(face);

    addToFacesLookupTable(face);

    if (face.status() == CSSFontFace::Status::Loading || face.status() == CSSFontFace::Status::TimedOut)
        incrementActiveCount();

    if (face.cssConnection()) {
        ASSERT(!m_constituentCSSConnections.contains(face.cssConnection()));
        m_constituentCSSConnections.add(face.cssConnection(), &face);
    }
}

void CSSFontFaceSet::removeFromFacesLookupTable(const CSSFontFace& face, const CSSValue& familyToSearchFor)
{
    auto familyName = CSSFontFaceSet::familyName(familyToSearchFor);
    if (familyName.isNull())
        return;

    auto iterator = m_facesLookupTable.find(familyName);
    if (iterator == m_facesLookupTable.end()) {
        // The font may have failed even before addToFacesLookupTable() was called on it,
        // which means we never added it (because there's no point in adding a failed font).
        // So, if it was never added, removing it is free! Woohoo!
        return;
    }
    bool found = false;
    for (size_t i = 0; i < iterator->value.size(); ++i) {
        if (iterator->value[i].ptr() == &face) {
            found = true;
            iterator->value.removeAt(i);
            break;
        }
    }
    ASSERT_UNUSED(found, found);
    if (!iterator->value.size())
        m_facesLookupTable.remove(iterator);
}

void CSSFontFaceSet::remove(const CSSFontFace& face)
{
    Ref protect { face };

    emptyCaches();

    m_fontModifiedObservers.forEach([](auto& observer) {
        observer();
    });
    
    if (auto family = face.familyCSSValue())
        removeFromFacesLookupTable(face, *family);

    if (face.cssConnection()) {
        ASSERT(m_constituentCSSConnections.get(face.cssConnection()) == &face);
        m_constituentCSSConnections.remove(face.cssConnection());
    }

    for (size_t i = 0; i < m_faces.size(); ++i) {
        if (m_faces[i].ptr() == &face) {
            if (i < m_facesPartitionIndex)
                --m_facesPartitionIndex;
            Ref removedFace = m_faces[i];
            m_faces.removeAt(i);
            if (face.status() == CSSFontFace::Status::Loading || face.status() == CSSFontFace::Status::TimedOut) {
                m_removedLoadingFaces.add(WTF::move(removedFace));
                decrementActiveCount();
            } else
                removedFace->removeClient(*this);
            return;
        }
    }
    ASSERT_NOT_REACHED();
}

CSSFontFace* CSSFontFaceSet::lookUpByCSSConnection(StyleRuleFontFace& target)
{
    return m_constituentCSSConnections.get(&target);
}

void CSSFontFaceSet::purge()
{
    Vector<Ref<CSSFontFace>> toRemove;
    for (auto& face : m_faces) {
        if (face->purgeable())
            toRemove.append(face.copyRef());
    }

    for (auto& item : toRemove)
        remove(item.get());
}

void CSSFontFaceSet::emptyCaches()
{
    m_cache.clear();
    m_smallCapsCache.clear();
}

void CSSFontFaceSet::clear()
{
    for (auto& face : m_faces)
        face->removeClient(*this);
    m_faces.clear();
    m_facesLookupTable.clear();
    m_locallyInstalledFacesLookupTable.clear();
    emptyCaches();
    m_constituentCSSConnections.clear();
    m_facesPartitionIndex = 0;
    m_status = Status::Loaded;
}

CSSFontFace& CSSFontFaceSet::operator[](size_t i)
{
    ASSERT(i < faceCount());
    return m_faces[i];
}

static FontSelectionRequest computeFontSelectionRequest(CSSPropertyParserHelpers::UnresolvedFont& font)
{
    auto weightSelectionValue = WTF::switchOn(font.weight,
        [&](CSSValueID keyword) {
            switch (keyword) {
            case CSSValueID::Normal:
                return normalWeightValue();
            case CSSValueID::Bold:
            case CSSValueID::Bolder:
                return boldWeightValue();
            case CSSValueID::Lighter:
                return lightWeightValue();
            default:
                ASSERT_NOT_REACHED();
                return normalWeightValue();
            }
        },
        [&](const CSSPropertyParserHelpers::UnresolvedFontWeightNumber& weight) {
            // FIXME: Figure out correct behavior when conversion data is required.
            if (requiresConversionData(weight))
                return normalWeightValue();
            return FontSelectionValue::clampFloat(Style::toStyleNoConversionDataRequired(weight).value);
        }
    );

    auto widthSelectionValue = WTF::switchOn(font.width,
        [&](CSSValueID ident) -> FontSelectionValue {
            return *fontWidthValue(ident);
        },
        [&](const CSSPropertyParserHelpers::UnresolvedFontWidthPercentage& percent) -> FontSelectionValue  {
            // FIXME: Figure out correct behavior when conversion data is required.
            if (requiresConversionData(percent))
                return normalWidthValue();
            return FontSelectionValue::clampFloat(Style::toStyleNoConversionDataRequired(percent).value);
        }
    );

    auto styleSelectionValue = WTF::switchOn(font.style,
        [&](CSSValueID ident) -> std::optional<FontSelectionValue> {
            switch (ident) {
            case CSSValueID::Normal:
                return std::nullopt;
            case CSSValueID::Italic:
                return italicValue();
            case CSSValueID::Oblique:
                return FontSelectionValue(0.0f); // FIXME: Spec says this should be 14deg.
            default:
                ASSERT_NOT_REACHED();
                return std::nullopt;
            }
        },
        [&](const CSSPropertyParserHelpers::UnresolvedFontStyleObliqueAngle& angle) -> std::optional<FontSelectionValue> {
            // FIXME: Figure out correct behavior when conversion data is required.
            if (requiresConversionData(angle))
                return std::nullopt;
            return FontSelectionValue::clampFloat(Style::toStyleNoConversionDataRequired(angle).value);
        }
    );

    return { weightSelectionValue, widthSelectionValue, styleSelectionValue };
}

using CodePointsMap = HashSet<uint32_t>;
static CodePointsMap codePointsFromString(StringView stringView)
{
    CodePointsMap result;
    auto graphemeClusters = stringView.graphemeClusters();
    for (auto cluster : graphemeClusters) {
        ASSERT(cluster.length() > 0);
        char32_t character = 0;
        if (cluster.is8Bit())
            character = cluster[0];
        else {
            auto characters = cluster.span16();
            U16_GET(characters, 0, 0, characters.size(), character);
        }
        result.add(character);
    }
    return result;
}

ExceptionOr<Vector<Ref<CSSFontFace>>> CSSFontFaceSet::matchingFacesExcludingPreinstalledFonts(ScriptExecutionContext& context, const String& fontShorthand, const String& string)
{
    auto font = CSSPropertyParserHelpers::parseUnresolvedFont(fontShorthand, context);
    if (!font)
        return Exception { ExceptionCode::SyntaxError };

    HashSet<AtomString> uniqueFamilies;
    Vector<AtomString> familyOrder;
    for (auto& familyRaw : font->family) {
        auto familyAtom = WTF::switchOn(familyRaw,
            [&](CSSValueID familyKeyword) -> AtomString {
                if (familyKeyword == CSSValueID::WebkitBody)
                    return AtomString { context.settingsValues().fontGenericFamilies.standardFontFamily() };
                return AtomString { familyNames->at(CSSPropertyParserHelpers::genericFontFamilyIndex(familyKeyword)) };
            },
            [&](const AtomString& familyString) -> AtomString  {
                return familyString;
            }
        );

        if (!familyAtom.isNull() && uniqueFamilies.add(familyAtom).isNewEntry)
            familyOrder.append(familyAtom);
    }

    HashSet<CSSFontFace*> resultConstituents;
    auto request = computeFontSelectionRequest(*font);
    auto variantCaps = font->variantCaps == CSSValueID::SmallCaps ? FontVariantCaps::Small : FontVariantCaps::Normal;
    for (auto codePoint : codePointsFromString(string)) {
        bool found = false;
        for (auto& family : familyOrder) {
            RefPtr faces = fontFace(request, variantCaps, family);
            if (!faces)
                continue;
            for (auto& constituentFace : faces->constituentFaces()) {
                if (constituentFace->isLocalFallback())
                    continue;
                if (constituentFace->rangesMatchCodePoint(codePoint)) {
                    resultConstituents.add(constituentFace.ptr());
                    found = true;
                    break;
                }
            }
            if (found)
                break;
        }
    }

    return WTF::map(resultConstituents, [](auto* constituent) -> Ref<CSSFontFace> {
        return *constituent;
    });
}

ExceptionOr<bool> CSSFontFaceSet::check(ScriptExecutionContext& context, const String& font, const String& text)
{
    // https://drafts.csswg.org/css-font-loading/#dom-fontfaceset-check
    //
    // 1. Let font face set be the FontFaceSet object this method was called on.
    // 2. Find the matching font faces from font face set using the font and text arguments passed to the function,
    //    and including system fonts, and let font face list be the returned list of font faces, and found faces be
    //    the returned found faces flag. If a syntax error was returned, throw a SyntaxError exception and terminate
    //    these steps.
    auto matchingFaces = this->matchingFacesExcludingPreinstalledFonts(context, font, text);
    if (matchingFaces.hasException())
        return matchingFaces.releaseException();

    // 3. If font face list is empty, or all fonts in the font face list either have a status attribute
    //    of "loaded" or are system fonts, return true. Otherwise, return false.
    for (auto& face : matchingFaces.releaseReturnValue()) {
        if (face.get().fontFaceLoadStatus() != FontFaceLoadStatus::Loaded)
            return false;
    }
    return true;
}

CSSSegmentedFontFace* CSSFontFaceSet::fontFace(FontSelectionRequest request, FontVariantCaps variantCaps, const AtomString& family)
{
    auto iterator = m_facesLookupTable.find(family);
    if (iterator == m_facesLookupTable.end())
        return nullptr;
    auto& familyFontFaces = iterator->value;

    auto& segmentedFontFaceCache = cache(variantCaps).add(family, FontSelectionHashMap()).iterator->value;

    return segmentedFontFaceCache.ensure(request, [&] {
        Ref face = CSSSegmentedFontFace::create();

        Vector<std::reference_wrapper<CSSFontFace>, 32> candidateFontFaces;
        for (int i = familyFontFaces.size() - 1; i >= 0; --i) {
            Ref candidate = familyFontFaces[i];
            if (candidate->status() == CSSFontFace::Status::Failure)
                continue;
            if (!candidate->supportsSVGVariantCaps(variantCaps))
                continue;
            candidateFontFaces.append(candidate);
        }

        auto localIterator = m_locallyInstalledFacesLookupTable.find(family);
        if (localIterator != m_locallyInstalledFacesLookupTable.end()) {
            for (auto& candidate : localIterator->value) {
                if (candidate->status() == CSSFontFace::Status::Failure)
                    continue;
                candidateFontFaces.append(candidate);
            }
        }

        if (candidateFontFaces.isEmpty())
            return face;

        auto capabilities = candidateFontFaces.map([](auto& face) {
            return face.get().fontSelectionCapabilities();
        });
        FontSelectionAlgorithm fontSelectionAlgorithm(request, WTF::move(capabilities));

        // Per CSS Fonts 5.2.6: Only faces with the best-matching width, style, and weight are eligible
        // to supply glyphs, even via unicode-range.
        const auto& eliminated = fontSelectionAlgorithm.eliminatedCapabilities();
        RELEASE_ASSERT(eliminated.size() == candidateFontFaces.size());
        size_t eliminatedIndex = 0;
        candidateFontFaces.removeAllMatching([&](auto&) {
            return eliminated[eliminatedIndex++];
        });
        if (candidateFontFaces.isEmpty())
            return face;

        std::ranges::stable_sort(candidateFontFaces, [&fontSelectionAlgorithm](auto& first, auto& second) {
            auto firstCapabilities = first.get().fontSelectionCapabilities();
            auto secondCapabilities = second.get().fontSelectionCapabilities();

            auto widthDistanceFirst = fontSelectionAlgorithm.widthDistance(firstCapabilities).distance;
            auto widthDistanceSecond = fontSelectionAlgorithm.widthDistance(secondCapabilities).distance;
            if (widthDistanceFirst < widthDistanceSecond)
                return true;
            if (widthDistanceFirst > widthDistanceSecond)
                return false;

            auto styleDistanceFirst = fontSelectionAlgorithm.styleDistance(firstCapabilities).distance;
            auto styleDistanceSecond = fontSelectionAlgorithm.styleDistance(secondCapabilities).distance;
            if (styleDistanceFirst < styleDistanceSecond)
                return true;
            if (styleDistanceFirst > styleDistanceSecond)
                return false;

            auto weightDistanceFirst = fontSelectionAlgorithm.weightDistance(firstCapabilities).distance;
            auto weightDistanceSecond = fontSelectionAlgorithm.weightDistance(secondCapabilities).distance;
            if (weightDistanceFirst < weightDistanceSecond)
                return true;
            return false;
        });
        RefPtr<CSSFontFace> previousCandidate;
        for (auto& candidate : candidateFontFaces) {
            if (&candidate.get() == previousCandidate.get())
                continue;
            previousCandidate = &candidate.get();
            face->appendFontFace(candidate.get());
        }

        return face;
    }).iterator->value.ptr();
}

void CSSFontFaceSet::fontStateChanged(CSSFontFace& face, CSSFontFace::Status oldState, CSSFontFace::Status newState)
{
    if (m_removedLoadingFaces.contains(face)) {
        ASSERT(!hasFace(face));
        if (newState != CSSFontFace::Status::Success && newState != CSSFontFace::Status::Failure)
            return;
        Ref protectedFace { face };
        m_removedLoadingFaces.remove(face);
        face.removeClient(*this);
        m_fontEventClients.forEach([&](auto& client) {
            client.faceFinished(face, newState);
        });
        return;
    }

    ASSERT(hasFace(face));
    if (oldState == CSSFontFace::Status::Pending) {
        ASSERT(newState == CSSFontFace::Status::Loading);
        incrementActiveCount();
    }
    if (newState == CSSFontFace::Status::Success || newState == CSSFontFace::Status::Failure) {
        ASSERT(oldState == CSSFontFace::Status::Loading || oldState == CSSFontFace::Status::TimedOut);
        m_fontEventClients.forEach([&] (auto& client) {
            client.faceFinished(face, newState);
        });
        decrementActiveCount();
    }
}

void CSSFontFaceSet::fontPropertyChanged(CSSFontFace& face, CSSValue* oldFamily)
{
    if (m_removedLoadingFaces.contains(face))
        return;

    emptyCaches();

    if (oldFamily) {
        removeFromFacesLookupTable(face, *oldFamily);
        addToFacesLookupTable(face);
    }

    m_fontModifiedObservers.forEach([](auto& observer) {
        observer();
    });
}

}
