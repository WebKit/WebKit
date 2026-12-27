/*
 * Copyright (C) 2007-2026 Apple Inc. All rights reserved.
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
#include "CSSFontFace.h"

#include "CSSFontFaceSource.h"
#include "CSSFontFaceSrcValue.h"
#include "CSSFontFamilyNameValue.h"
#include "CSSFontFeatureValue.h"
#include "CSSFontSelector.h"
#include "CSSFontStyleRangeValue.h"
#include "CSSMarkup.h"
#include "CSSUnicodeRangeValue.h"
#include "CSSValue.h"
#include "CSSValueList.h"
#include "CSSValuePair.h"
#include "CachedFont.h"
#include "ContextDestructionObserverInlines.h"
#include "Document.h"
#include "FloatConversion.h"
#include "Font.h"
#include "FontCache.h"
#include "FontDescription.h"
#include "FontFace.h"
#include "FontPaletteValues.h"
#include "SVGFontFaceElement.h"
#include "ScriptDisallowedScope.h"
#include "Settings.h"
#include "SharedBuffer.h"
#include "StyleFontMetricsOverride.h"
#include "StyleKeyword+Mappings.h"
#include "StylePrimitiveNumericTypes+Conversions.h"
#include "StylePrimitiveNumericTypes+DeprecatedCSSValueConversion.h"
#include "StylePrimitiveNumericTypes+DeprecatedConversions.h"
#include "StyleProperties.h"
#include "StylePropertiesInlines.h"
#include "StyleResolveForFont.h"
#include "StyleRule.h"
#include <wtf/Borrow.h>

namespace WebCore {

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(CSSFontFace);

static void iterateClients(WeakHashSet<CSSFontFaceClient>& clients, NOESCAPE const Function<void(CSSFontFaceClient&)>& callback)
{
    ScriptDisallowedScope scope;
    for (auto& client : copyToVectorOf<Ref<CSSFontFaceClient>>(clients)) {
        if (clients.contains(client))
            callback(client);
    }
}

void CSSFontFace::appendSources(CSSFontFace& fontFace, CSSValueList& srcList, ScriptExecutionContext* context, bool isInitiatingElementInUserAgentShadowTree)
{
    bool allowDownloading = context && (context->settingsValues().downloadableBinaryFontTrustedTypes != DownloadableBinaryFontTrustedTypes::None);
    for (Ref src : srcList) {
        // An item in the list either specifies a string (local font name) or a URL (remote font to download).
        if (RefPtr local = dynamicDowncast<CSSFontFaceSrcLocalValue>(src)) {
            if (!local->svgFontFaceElement())
                fontFace.adoptSource(makeUniqueWithoutRefCountedCheck<CSSFontFaceSource>(fontFace, local->fontFaceName()));
            else if (allowDownloading)
                fontFace.adoptSource(makeUniqueWithoutRefCountedCheck<CSSFontFaceSource>(fontFace, local->fontFaceName(),  CheckedRef { *local->svgFontFaceElement() }));
        } else {
            if (allowDownloading) {
                if (auto request = downcast<CSSFontFaceSrcResourceValue>(const_cast<CSSValue&>(src.get())).fontLoadRequest(*context, isInitiatingElementInUserAgentShadowTree))
                    fontFace.adoptSource(makeUniqueWithoutRefCountedCheck<CSSFontFaceSource>(fontFace, protect(*context->cssFontSelector()), request.releaseNonNull()));
            }
        }
    }
    fontFace.sourcesPopulated();
}

Ref<CSSFontFace> CSSFontFace::create(CSSFontSelector& fontSelector, StyleRuleFontFace* cssConnection, FontFace* wrapper, bool isLocalFallback)
{
    RefPtr context = fontSelector.scriptExecutionContext();
    const auto* settings = context ? &context->settingsValues() : nullptr;
    auto result = adoptRef(*new CSSFontFace(settings, cssConnection, wrapper, isLocalFallback));
    result->addClient(fontSelector);
    return result;
}

static Variant<Ref<MutableStyleProperties>, Ref<StyleRuleFontFace>> propertiesOrCSSConnection(StyleRuleFontFace* connection)
{
    if (connection)
        return protect(*connection);
    return MutableStyleProperties::create();
}

CSSFontFace::CSSFontFace(const SettingsValues* settings, StyleRuleFontFace* connection, FontFace* wrapper, bool isLocalFallback)
    : m_propertiesOrCSSConnection(propertiesOrCSSConnection(connection))
    , m_wrapper(wrapper)
    , m_isLocalFallback(isLocalFallback)
    , m_mayBePurged(!wrapper)
    , m_shouldIgnoreFontLoadCompletions(settings && settings->shouldIgnoreFontLoadCompletions)
    , m_fontLoadTimingOverride(settings ? settings->fontLoadTimingOverride : FontLoadTimingOverride::None)
    , m_allowUserInstalledFonts(settings && !settings->shouldAllowUserInstalledFonts ? AllowUserInstalledFonts::No : AllowUserInstalledFonts::Yes)
    , m_trustedType(settings ? settings->downloadableBinaryFontTrustedTypes : DownloadableBinaryFontTrustedTypes::Any)
    , m_timeoutTimer(*this, &CSSFontFace::timeoutFired)
{
}

CSSFontFace::~CSSFontFace() = default;

const StyleProperties& CSSFontFace::properties() const
{
    return WTF::switchOn(m_propertiesOrCSSConnection,
        [] (const Ref<MutableStyleProperties>& properties) -> const StyleProperties& {
            return properties;
        },
        [] (const Ref<StyleRuleFontFace>& connection) -> const StyleProperties& {
            return connection->properties();
        }
    );
}

MutableStyleProperties& CSSFontFace::mutableProperties()
{
    return WTF::switchOn(m_propertiesOrCSSConnection,
        [] (const Ref<MutableStyleProperties>& properties) -> MutableStyleProperties& {
            return properties;
        },
        [] (const Ref<StyleRuleFontFace>& connection) -> MutableStyleProperties& {
            return connection->mutableProperties();
        }
    );
}

FontFaceLoadStatus CSSFontFace::fontFaceLoadStatus() const
{
    switch (m_status) {
    case Status::Pending:
        return FontFaceLoadStatus::Unloaded;
    case Status::Loading:
        return FontFaceLoadStatus::Loading;
    case Status::TimedOut:
        return FontFaceLoadStatus::Error;
    case Status::Success:
        return FontFaceLoadStatus::Loaded;
    case Status::Failure:
        return FontFaceLoadStatus::Error;
    }
    ASSERT_NOT_REACHED();
    return FontFaceLoadStatus::Error;
}

StyleRuleFontFace* CSSFontFace::cssConnection() const
{
    return WTF::switchOn(m_propertiesOrCSSConnection,
        [] (const Ref<MutableStyleProperties>&) -> StyleRuleFontFace* {
            return nullptr;
        },
        [] (const Ref<StyleRuleFontFace>& connection) {
            return connection.ptr();
        }
    );
}

void CSSFontFace::setFamily(CSSValue& family)
{
    RefPtr oldFamily = std::exchange(m_family, &family);
    protect(mutableProperties())->setProperty(CSSPropertyID::FontFamily, family);

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this, oldFamily.get());
    });
}

FontFace* CSSFontFace::existingWrapper()
{
    return m_wrapper.get();
}

static FontSelectionRange calculateWeightRange(CSSValue& value)
{
    if (auto* pair = dynamicDowncast<CSSValuePair>(value)) {
        auto result0 = Style::fontWeightFromCSSValueDeprecated(pair->first());
        auto result1 = Style::fontWeightFromCSSValueDeprecated(pair->second());
        return { result0, result1 };
    }

    FontSelectionValue result = Style::fontWeightFromCSSValueDeprecated(value);
    return { result, result };
}

void CSSFontFace::setWeight(CSSValue& weight)
{
    protect(mutableProperties())->setProperty(CSSPropertyID::FontWeight, weight);

    auto range = calculateWeightRange(weight);
    if (m_fontSelectionCapabilities.weight == range)
        return;

    m_fontSelectionCapabilities.weight = range;

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

static FontSelectionRange calculateWidthRange(CSSValue& value)
{
    if (auto* pair = dynamicDowncast<CSSValuePair>(value)) {
        auto result0 = Style::fontWidthFromCSSValueDeprecated(pair->first());
        auto result1 = Style::fontWidthFromCSSValueDeprecated(pair->second());
        return { result0, result1 };
    }

    auto result = Style::fontWidthFromCSSValueDeprecated(value);
    return { result, result };
}

void CSSFontFace::setWidth(CSSValue& style)
{
    protect(mutableProperties())->setProperty(CSSPropertyID::FontWidth, style);

    auto range = calculateWidthRange(style);
    if (m_fontSelectionCapabilities.width == range)
        return;

    m_fontSelectionCapabilities.width = range;

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

struct FontFaceStyleInfo {
    FontSelectionRange range;
    FontStyleAxis axis;
};

static FontFaceStyleInfo calculateFontFaceStyleInfo(CSSValue& value)
{
    RefPtr rangeValue = dynamicDowncast<CSSFontStyleRangeValue>(value);
    if (!rangeValue) {
        auto slope = Style::fontStyleFromCSSValueDeprecated(value);
        if (!slope)
            return { FontSelectionRange { normalItalicValue() }, FontStyleAxis::normal };
        auto axis = isValueID(value, CSSValueID::Italic) ? FontStyleAxis::ital : FontStyleAxis::slnt;
        return { FontSelectionRange { *slope }, axis };
    }

    return WTF::switchOn(rangeValue->fontStyleRange(),
        [](const CSS::Keyword::Normal&) -> FontFaceStyleInfo {
            return { FontSelectionRange { normalItalicValue() }, FontStyleAxis::normal };
        },
        [](const CSS::Keyword::Italic&) -> FontFaceStyleInfo {
            return { FontSelectionRange { italicValue() }, FontStyleAxis::ital };
        },
        [](const CSS::FontStyleRange::Oblique& oblique) -> FontFaceStyleInfo {
            auto resolveAngle = [](auto& angle) {
                if (requiresConversionData(angle))
                    return FontSelectionValue { 0 };
                return FontSelectionValue { narrowPrecisionToFloat(Style::toStyle(angle, NoConversionDataRequiredToken { }).value) };
            };

            if (!oblique.angle)
                return { FontSelectionRange { italicValue() }, FontStyleAxis::slnt };
            return { FontSelectionRange { resolveAngle(oblique.angle->first()), resolveAngle(oblique.angle->second()) }, FontStyleAxis::slnt };
        }
    );
}

void CSSFontFace::setStyle(CSSValue& style)
{
    protect(mutableProperties())->setProperty(CSSPropertyID::FontStyle, style);

    auto [range, axis] = calculateFontFaceStyleInfo(style);
    if (m_fontSelectionCapabilities.slope == range && m_fontSelectionCapabilities.faceAxis == axis)
        return;

    m_fontSelectionCapabilities.slope = range;
    m_fontSelectionCapabilities.faceAxis = axis;

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

void CSSFontFace::setUnicodeRange(CSSValueList& list)
{
    protect(mutableProperties())->setProperty(CSSPropertyID::UnicodeRange, list);

    auto ranges = WTF::map(list, [](auto& rangeValue) {
        auto& range = downcast<CSSUnicodeRangeValue>(rangeValue);
        return UnicodeRange { range.from(), range.to() };
    });

    if (ranges == m_ranges)
        return;

    m_ranges = WTF::move(ranges);

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

void CSSFontFace::setFeatureSettings(CSSValue& featureSettings)
{
    // Can only call this with a primitive value of normal, or a value list containing font feature values.
    ASSERT(is<CSSKeywordValue>(featureSettings) || is<CSSValueList>(featureSettings));

    protect(mutableProperties())->setProperty(CSSPropertyID::FontFeatureSettings, featureSettings);

    FontFeatureSettings settings;

    if (auto* list = dynamicDowncast<CSSValueList>(featureSettings)) {
        for (Ref rangeValue : *list) {
            Ref feature = downcast<CSSFontFeatureValue>(rangeValue);
            settings.insert({
                feature->tag(),
                Style::deprecatedToStyle(feature->value()).value,
            });
        }
    }

    if (m_featureSettings == settings)
        return;

    m_featureSettings = WTF::move(settings);

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

void CSSFontFace::setSizeAdjust(CSSValue& value)
{
    protect(mutableProperties())->setProperty(CSSPropertyID::SizeAdjust, value);

    auto& sizeAdjustValue = downcast<CSSPrimitiveValue>(value);
    auto sizeAdjust = Style::deprecatedToStyleFromCSSValue<Style::Percentage<CSS::Nonnegative, float>>(sizeAdjustValue)->value / 100;

    if (m_sizeAdjust == sizeAdjust)
        return;

    m_sizeAdjust = sizeAdjust;

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

void CSSFontFace::setDisplay(CSSValue& loadingBehaviorValue)
{
    protect(mutableProperties())->setProperty(CSSPropertyID::FontDisplay, loadingBehaviorValue);

    auto loadingBehavior = fromCSSValue<FontLoadingBehavior>(loadingBehaviorValue);

    if (m_loadingBehavior == loadingBehavior)
        return;

    m_loadingBehavior = loadingBehavior;

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

void CSSFontFace::setAscentOverride(CSSValue& value)
{
    protect(mutableProperties())->setProperty(CSSPropertyID::AscentOverride, value);

    FontMetricsOverride ascentOverride;
    if (auto percentage = Style::deprecatedToStyleFromCSSValue<Style::FontMetricsOverride>(value)->tryValue())
        ascentOverride = { percentage->value / 100 };

    if (m_metricsOverrides.ascentOverride == ascentOverride)
        return;

    m_metricsOverrides.ascentOverride = ascentOverride;

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

void CSSFontFace::setDescentOverride(CSSValue& value)
{
    protect(mutableProperties())->setProperty(CSSPropertyID::DescentOverride, value);

    FontMetricsOverride descentOverride;
    if (auto percentage = Style::deprecatedToStyleFromCSSValue<Style::FontMetricsOverride>(value)->tryValue())
        descentOverride = { percentage->value / 100 };

    if (m_metricsOverrides.descentOverride == descentOverride)
        return;

    m_metricsOverrides.descentOverride = descentOverride;

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

void CSSFontFace::setLineGapOverride(CSSValue& value)
{
    protect(mutableProperties())->setProperty(CSSPropertyID::LineGapOverride, value);

    FontMetricsOverride lineGapOverride;
    if (auto percentage = Style::deprecatedToStyleFromCSSValue<Style::FontMetricsOverride>(value)->tryValue())
        lineGapOverride = { percentage->value / 100 };

    if (m_metricsOverrides.lineGapOverride == lineGapOverride)
        return;

    m_metricsOverrides.lineGapOverride = lineGapOverride;

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontPropertyChanged(*this);
    });
}

AtomString CSSFontFace::family() const
{
    RefPtr value = dynamicDowncast<CSSFontFamilyNameValue>(protect(properties())->getPropertyCSSValue(CSSPropertyID::FontFamily));
    if (!value)
        return { };
    return AtomString(serializeFontFamily(value->fontFamilyName().value));
}

String CSSFontFace::style() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::FontStyle);
}

String CSSFontFace::weight() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::FontWeight);
}

String CSSFontFace::width() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::FontWidth);
}

String CSSFontFace::unicodeRange() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::UnicodeRange);
}

String CSSFontFace::featureSettings() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::FontFeatureSettings);
}

String CSSFontFace::sizeAdjust() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::SizeAdjust);
}

String CSSFontFace::ascentOverride() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::AscentOverride);
}

String CSSFontFace::descentOverride() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::DescentOverride);
}

String CSSFontFace::lineGapOverride() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::LineGapOverride);
}

String CSSFontFace::display() const
{
    return protect(properties())->getPropertyValue(CSSPropertyID::FontDisplay);
}

RefPtr<CSSValue> CSSFontFace::familyCSSValue() const
{
    return m_family;
}

bool CSSFontFace::rangesMatchCodePoint(char32_t character) const
{
    if (m_ranges.isEmpty())
        return true;

    for (auto& range : m_ranges) {
        if (range.from <= character && character <= range.to)
            return true;
    }
    return false;
}

void CSSFontFace::fontLoadEventOccurred()
{
    // If the font is already in the cache, CSSFontFaceSource may report it's loaded before it is added here as a source.
    // Let's not pump the state machine until we've got all our sources. font() and load() are smart enough to act correctly
    // when a source is failed or succeeded before we have asked it to load.
    if (m_sourcesPopulated)
        pump(ExternalResourceDownloadPolicy::Forbid);

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontLoaded(*this);
    });
}

void CSSFontFace::timeoutFired()
{
    switch (status()) {
    case Status::Loading:
        setStatus(Status::TimedOut);
        break;
    case Status::TimedOut:
        // Cancelling the network request here could lead to a situation where a site's font never gets
        // shown as the user navigates around to different pages on the site. This would occur if the
        // download always takes longer than the timeout (even though the user may spend substantial time
        // on each page). Therefore, we shouldn't cancel the network request here, but should use the
        // loading infrastructure's timeout policies instead.
        setStatus(Status::Failure);
        break;
    default:
        ASSERT_NOT_REACHED();
        break;
    }

    fontLoadEventOccurred();
}

Document* CSSFontFace::document() const
{
    if (m_wrapper)
        return dynamicDowncast<Document>(m_wrapper->scriptExecutionContext());
    return nullptr;
}

bool CSSFontFace::computeFailureState() const
{
    if (status() == Status::Failure)
        return true;
    for (auto& source : m_sources) {
        if (source->status() != CSSFontFaceSource::Status::Failure)
            return false;
    }
    return true;
}

void CSSFontFace::addClient(CSSFontFaceClient& client)
{
    m_clients.add(client);
}

void CSSFontFace::removeClient(CSSFontFaceClient& client)
{
    ASSERT(m_clients.contains(client));
    m_clients.remove(client);
}

void CSSFontFace::initializeWrapper()
{
    Ref wrapper = *m_wrapper;
    switch (m_status) {
    case Status::Pending:
        break;
    case Status::Loading:
        wrapper->fontStateChanged(*this, Status::Pending, Status::Loading);
        break;
    case Status::TimedOut:
        wrapper->fontStateChanged(*this, Status::Pending, Status::Loading);
        wrapper->fontStateChanged(*this, Status::Loading, Status::TimedOut);
        break;
    case Status::Success:
        wrapper->fontStateChanged(*this, Status::Pending, Status::Loading);
        wrapper->fontStateChanged(*this, Status::Pending, Status::Success);
        break;
    case Status::Failure:
        wrapper->fontStateChanged(*this, Status::Pending, Status::Loading);
        wrapper->fontStateChanged(*this, Status::Pending, Status::Failure);
        break;
    }
    m_mayBePurged = false;
}

Ref<FontFace> CSSFontFace::wrapper(ScriptExecutionContext* context)
{
    if (m_wrapper) {
        ASSERT(m_wrapper->scriptExecutionContext() == context);
        return *m_wrapper.get();
    }

    auto wrapper = FontFace::create(context, *this);
    m_wrapper = wrapper;
    initializeWrapper();
    return wrapper;
}

void CSSFontFace::setWrapper(FontFace& newWrapper)
{
    m_wrapper = newWrapper;
    initializeWrapper();
}

void CSSFontFace::adoptSource(std::unique_ptr<CSSFontFaceSource> source)
{
    m_sources.append(WTF::move(source));

    // We should never add sources in the middle of loading.
    ASSERT(!m_sourcesPopulated);
}

auto CSSFontFace::fontLoadTiming() const -> FontLoadTiming
{
    switch (m_fontLoadTimingOverride) {
    case FontLoadTimingOverride::None:
        switch (m_loadingBehavior) {
        case FontLoadingBehavior::Auto:
        case FontLoadingBehavior::Block:
            return { 3_s, Seconds::infinity() };
        case FontLoadingBehavior::Swap:
            return { 0_s, Seconds::infinity() };
        case FontLoadingBehavior::Fallback:
            return { 0.1_s, 3_s };
        case FontLoadingBehavior::Optional:
            return { 0.1_s, 0_s };
        }
        RELEASE_ASSERT_NOT_REACHED();
    case FontLoadTimingOverride::Block:
        return { Seconds::infinity(), 0_s };
    case FontLoadTimingOverride::Swap:
        return { 0_s, Seconds::infinity() };
    case FontLoadTimingOverride::Failure:
        return { 0_s, 0_s };
    }
    RELEASE_ASSERT_NOT_REACHED();
}

void CSSFontFace::setStatus(Status newStatus)
{
    switch (newStatus) {
    case Status::Pending:
        ASSERT_NOT_REACHED();
        break;
    case Status::Loading:
        ASSERT(m_status == Status::Pending);
        break;
    case Status::TimedOut:
        ASSERT(m_status == Status::Loading);
        break;
    case Status::Success:
        ASSERT(m_status == Status::Loading || m_status == Status::TimedOut);
        break;
    case Status::Failure:
        ASSERT(m_status == Status::Loading || m_status == Status::TimedOut);
        break;
    }

    auto oldStatus = std::exchange(m_status, newStatus);

    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.fontStateChanged(*this, oldStatus, newStatus);
    });

    Seconds blockPeriodTimeout;
    Seconds swapPeriodTimeout;
    auto timeouts = fontLoadTiming();
    blockPeriodTimeout = timeouts.blockPeriod;
    swapPeriodTimeout = timeouts.swapPeriod;

    // Transfer across 0-delay timers synchronously. Layouts/script may
    // take arbitrarily long time, and we shouldn't be in a 0-duration
    // state for an arbitrarily long time. Also it's necessary for
    // testing so we don't have a race with the font load.
    switch (newStatus) {
    case Status::Pending:
        ASSERT_NOT_REACHED();
        break;
    case Status::Loading:
        if (blockPeriodTimeout == 0_s)
            setStatus(Status::TimedOut);
        else if (std::isfinite(blockPeriodTimeout.value()))
            m_timeoutTimer.startOneShot(blockPeriodTimeout);
        break;
    case Status::TimedOut:
        if (swapPeriodTimeout == 0_s)
            setStatus(Status::Failure);
        else if (std::isfinite(swapPeriodTimeout.value()))
            m_timeoutTimer.startOneShot(swapPeriodTimeout);
        break;
    case Status::Success:
    case Status::Failure:
        m_timeoutTimer.stop();
        break;
    }
}

void CSSFontFace::fontLoaded(CSSFontFaceSource&)
{
    Ref<CSSFontFace> protectedThis(*this);
    
    fontLoadEventOccurred();
}

void CSSFontFace::opportunisticallyStartFontDataURLLoading(DownloadableBinaryFontTrustedTypes trustedType)
{
    // We don't want to go crazy here and blow the cache. Usually these data URLs are the first item in the src: list, so let's just check that one.
    if (!m_sources.isEmpty())
        protect(*borrow(m_sources)[0])->opportunisticallyStartFontDataURLLoading(trustedType);
}

size_t CSSFontFace::pump(ExternalResourceDownloadPolicy policy)
{
    if (status() == Status::Failure)
        return 0;

    Borrow sources { m_sources };
    size_t i;
    for (i = 0; i < sources->size(); ++i) {
        auto& source = sources[i];

        if (source->status() == CSSFontFaceSource::Status::Pending) {
            ASSERT(m_status == Status::Pending || m_status == Status::Loading || m_status == Status::TimedOut);
            // This is a little tricky. After calling CSSFontFace::font(Forbid), a font must never fail later in
            // this turn of the runloop because the return value of CSSFontFace::font() shouldn't get nulled out
            // from under an existing FontRanges object. Remote fonts are all downloaded asynchronously, so this
            // isn't a problem for them because CSSFontFace::font() will always return the interstitial font.
            // However, local fonts may synchronously fail when you call load() on them. Therefore, we have to call
            // load() here in order to guarantee that, if the font synchronously fails, it happens now during the
            // first call to CSSFontFace::font() and the FontRanges object sees a consistent view of the
            // CSSFontFace. This means we eagerly create some internal font objects when they may not be needed,
            // but it seems that this behavior is a requirement of the design of FontRanges. FIXME: Perhaps rethink
            // this design.
            if (policy == ExternalResourceDownloadPolicy::Allow || !source->requiresExternalResource()) {
                if (policy == ExternalResourceDownloadPolicy::Allow && m_status == Status::Pending)
                    setStatus(Status::Loading);
                source->load(m_trustedType, protect(document()).get());
            }
        }

        switch (source->status()) {
        case CSSFontFaceSource::Status::Pending:
            ASSERT(policy == ExternalResourceDownloadPolicy::Forbid);
            return i;
        case CSSFontFaceSource::Status::Loading:
            ASSERT(m_status == Status::Pending || m_status == Status::Loading || m_status == Status::TimedOut || m_status == Status::Failure);
            if (policy == ExternalResourceDownloadPolicy::Allow && m_status == Status::Pending)
                setStatus(Status::Loading);
            return i;
        case CSSFontFaceSource::Status::Success:
            ASSERT(m_status == Status::Pending || m_status == Status::Loading || m_status == Status::TimedOut || m_status == Status::Success || m_status == Status::Failure);
            if (m_status == Status::Pending)
                setStatus(Status::Loading);
            if (m_status == Status::Loading || m_status == Status::TimedOut)
                setStatus(Status::Success);
            return i;
        case CSSFontFaceSource::Status::Failure:
            if (policy == ExternalResourceDownloadPolicy::Allow && m_status == Status::Pending)
                setStatus(Status::Loading);
            break;
        }
    }
    // All sources failed, possibly synchronously under the Forbid policy (local() only).
    if (m_status == Status::Pending)
        setStatus(Status::Loading);
    if (m_status == Status::Loading || m_status == Status::TimedOut)
        setStatus(Status::Failure);
    return m_sources.size();
}

void CSSFontFace::load()
{
    pump(ExternalResourceDownloadPolicy::Allow);
}

NODELETE static Font::Visibility visibility(CSSFontFace::Status status, CSSFontFace::FontLoadTiming timing)
{
    switch (status) {
    case CSSFontFace::Status::Pending:
        return timing.blockPeriod == 0_s ? Font::Visibility::Visible : Font::Visibility::Invisible;
    case CSSFontFace::Status::Loading:
        return Font::Visibility::Invisible;
    case CSSFontFace::Status::TimedOut:
    case CSSFontFace::Status::Failure:
    case CSSFontFace::Status::Success:
    default:
        return Font::Visibility::Visible;
    }
}

// The slnt variation implements oblique values and ital=1 implements italic values. WebKit treats italic as a synonym
// for oblique, which css-fonts-4 permits ("User agents may treat italic as a synonym for oblique"),
// so when italic is requested against a face that exposes its slope on the 'slnt' axis (an
// oblique-angle @font-face, no 'ital' axis) and no synthetic oblique applies, drive the 'slnt' axis
// rather than the absent 'ital' axis.
static FontStyleAxis resolveSlopeAxis(const FontDescription& fontDescription, const FontSelectionSpecifiedCapabilities& capabilities)
{
    auto axis = fontDescription.fontStyleAxis();
    if (axis != FontStyleAxis::ital || capabilities.faceAxis != FontStyleAxis::slnt)
        return axis;
    bool willSynthesizeOblique = fontDescription.allowsItalicOrObliqueFontSynthesisStyle()
        && capabilities.slope && !isItalic(capabilities.slope->maximum);
    return willSynthesizeOblique ? axis : FontStyleAxis::slnt;
}

// https://drafts.csswg.org/css-fonts-4/#apply-font-matching-variations
static FontAxisValues resolveAxisValues(const FontDescription& fontDescription, const FontSelectionSpecifiedCapabilities& capabilities)
{
    auto clamp = [](FontSelectionValue value, const std::optional<FontSelectionRange>& range) {
        return range ? std::clamp(value, range->minimum, range->maximum) : value;
    };

    auto values = fontDescription.axisValues();
    return {
        .weight = clamp(values.weight, capabilities.weight),
        .width = clamp(values.width, capabilities.width),
        .slope = clamp(values.slope, capabilities.slope),
        .slopeAxis = resolveSlopeAxis(fontDescription, capabilities),
    };
}

// Without an explicit descriptor (auto), a variable font's own axis provides the style, so only synthesize it for fonts without one.
static FontSynthesis resolveSyntheticBold(const FontDescription& fontDescription, const FontSelectionSpecifiedCapabilities& capabilities)
{
    if (!fontDescription.hasAutoFontSynthesisWeight() || !isFontWeightBold(fontDescription.weight()) || isFontWeightBold(capabilities.computeWeight().maximum))
        return FontSynthesis::No;
    return capabilities.weight ? FontSynthesis::Yes : FontSynthesis::IfNoAxis;
}

static FontSynthesis resolveSyntheticItalic(const FontDescription& fontDescription, const FontSelectionSpecifiedCapabilities& capabilities)
{
    if (!fontDescription.allowsItalicOrObliqueFontSynthesisStyle() || !isItalic(fontDescription.fontStyleSlope()) || isItalic(capabilities.computeSlope().maximum))
        return FontSynthesis::No;
    return capabilities.slope ? FontSynthesis::Yes : FontSynthesis::IfNoAxis;
}

static FontSynthesisValues resolveSynthesisValues(const FontDescription& fontDescription, const FontSelectionSpecifiedCapabilities& capabilities)
{
    return {
        .bold = resolveSyntheticBold(fontDescription, capabilities),
        .italic = resolveSyntheticItalic(fontDescription, capabilities),
    };
}

RefPtr<Font> CSSFontFace::font(const FontDescription& fontDescription, ExternalResourceDownloadPolicy policy, const FontPaletteValues& fontPaletteValues, const FontFeatureSettings& alternatesFeatures)
{
    if (computeFailureState())
        return nullptr;

    Ref<CSSFontFace> protectedThis(*this);
    
    // Our status is derived from the first non-failed source. However, this source may
    // return null from font(), which means we need to continue looping through the remainder
    // of the sources to try to find a font to use. These subsequent tries should not affect
    // our own state, though.
    size_t startIndex = pump(policy);

    if (computeFailureState())
        return nullptr;

    Borrow sources { m_sources };
    for (size_t i = startIndex; i < sources->size(); ++i) {
        auto& source = sources[i];
        if (source->status() == CSSFontFaceSource::Status::Pending && (policy == ExternalResourceDownloadPolicy::Allow || !source->requiresExternalResource()))
            source->load(m_trustedType, protect(document()).get());

        switch (source->status()) {
        case CSSFontFaceSource::Status::Pending:
        case CSSFontFaceSource::Status::Loading: {
            Font::Visibility visibility = WebCore::visibility(status(), fontLoadTiming());
            return Font::create(protect(FontCache::forCurrentThread())->lastResortFallbackFont(fontDescription)->platformData(), Font::Origin::Local, Font::IsInterstitial::Yes, visibility);
        }
        case CSSFontFaceSource::Status::Success: {
            auto features = m_featureSettings;
            features.insert(alternatesFeatures);
            // FIXME: Implement the font-named-instance and font-variation-settings descriptors.
            FontCreationContext fontCreationContext {
                WTF::move(features),
                resolveAxisValues(fontDescription, m_fontSelectionCapabilities),
                resolveSynthesisValues(fontDescription, m_fontSelectionCapabilities),
                fontPaletteValues,
                m_sizeAdjust,
                m_metricsOverrides,
            };
            if (auto result = source->font(fontDescription, fontCreationContext))
                return result;
            break;
        }
        case CSSFontFaceSource::Status::Failure:
            break;
        }
    }

    return nullptr;
}

bool CSSFontFace::purgeable() const
{
    return cssConnection() && m_mayBePurged;
}

void CSSFontFace::updateStyleIfNeeded()
{
    iterateClients(m_clients, [&](CSSFontFaceClient& client) {
        client.updateStyleIfNeeded(*this);
    });
}

bool CSSFontFace::supportsSVGVariantCaps(FontVariantCaps variantCaps) const
{
    return std::ranges::all_of(m_sources, [&](auto& source) {
        RefPtr element = source->svgFontFaceElement();
        return !element || element->supportsVariantCaps(variantCaps);
    });
}

void CSSFontFace::setErrorState()
{
    switch (m_status) {
    case Status::Pending:
        setStatus(Status::Loading);
        break;
    case Status::Success:
        ASSERT_NOT_REACHED();
        break;
    case Status::Failure:
        return;
    default:
        break;
    }
    
    setStatus(Status::Failure);
}

}
