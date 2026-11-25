/*
 * Copyright (C) 2018-2023 Apple Inc. All rights reserved.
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
#include "CSSParserContext.h"

#include "CSSPropertyNames.h"
#include "CSSURLProvenance.h"
#include "CSSValuePool.h"
#include "DocumentLoader.h"
#include "DocumentQuirks.h"
#include "DocumentSecurityOrigin.h"
#include "OriginAccessPatterns.h"
#include "Page.h"
#include "Settings.h"
#include <wtf/NeverDestroyed.h>

namespace WebCore {

const CSSParserContext& strictCSSParserContext()
{
    static MainThreadNeverDestroyed<CSSParserContext> strictContext(HTMLStandardMode);
    return strictContext;
}

NODELETE static void applyUASheetBehaviorsToContext(CSSParserContext& context)
{
    // FIXME: We should turn all of the features on from their WebCore Settings defaults.
    context.cssAppearanceBaseEnabled = true;
    context.cssRubyDisplayTypesEnabled = true;
    context.cssTextTransformMathAutoEnabled = true;
    // verticalAlignShorthand.css and mathmlVerticalAlignShorthand.css, which are only loaded when the setting is enabled,
    // use the 'vertical-align' longhand values it gates, and 'baseline-source'. This applies to every parse in user agent
    // mode, including html.css and <style> in user agent shadow trees, so whether 'vertical-align' is parsed as the
    // shorthand must not depend on it (see resolveVerticalAlignShorthand()). Otherwise html.css would always set the shorthand.
    context.cssVerticalAlignShorthandEnabled = true;
    context.propertySettings.cssBaselineSourceEnabled = true;
    context.popoverAttributeEnabled = true;
    context.propertySettings.cssInputSecurityEnabled = true;
    context.propertySettings.supportHDRDisplayEnabled = true;
    context.propertySettings.cssFieldSizingEnabled = true;
    context.propertySettings.cssDisplayVisibilityEnabled = true;
    context.cssMathDepthEnabled = true;
    context.propertySettings.cssMathDepthEnabled = true;
#if HAVE(CORE_MATERIAL)
    context.propertySettings.useSystemAppearance = true;
#endif
    context.cssInternalAutoBaseParsingEnabled = true;
    context.htmlEnhancedSelectEnabled = true;
    context.propertySettings.scopedViewTransitionsEnabled = true;
    context.openPseudoClassEnabled = true;
}

CSSParserContext::CSSParserContext(CSSParserMode mode, const URL& baseURL)
    : baseURL(baseURL)
    , mode(mode)
{
    if (isUASheetBehavior(mode))
        applyUASheetBehaviorsToContext(*this);

    StaticCSSValuePool::init();
}

CSSParserContext::CSSParserContext(const Document& document)
{
    *this = document.cssParserContext();
}

CSSParserContext::CSSParserContext(const Document& document, const URL& sheetBaseURL, ASCIILiteral charset, IsExternalStyleSheet isExternalStyleSheet, ReferrerPolicy referrerPolicy, LoadedFromOpaqueSource loadedFromOpaqueSource)
    : CSSParserContext(document.settings())
{
    baseURL = sheetBaseURL.isNull() ? document.baseURL() : sheetBaseURL;
    this->charset = charset;
    this->isExternalStyleSheet = isExternalStyleSheet == IsExternalStyleSheet::Yes;
    this->referrerPolicy = referrerPolicy;
    this->loadedFromOpaqueSource = loadedFromOpaqueSource;
    mode = document.inQuirksMode() ? HTMLQuirksMode : HTMLStandardMode;
    isHTMLDocument = document.isHTMLDocument();
    hasDocumentSecurityOrigin = sheetBaseURL.isNull() || protect(document.securityOrigin())->canRequest(baseURL, OriginAccessPatternsForWebProcess::singleton());
    marginTrimInlineSupportsQuirkEnabled = document.quirks().needsMarginTrimInlineSupportsQuirk();
    if (document.quirks().shouldDisableCSSSizeShorthandQuirk())
        propertySettings.cssSizeShorthandEnabled = false;
}

CSSParserContext::CSSParserContext(const Settings& settings)
    : mode { HTMLStandardMode }
    , useSystemAppearance { settings.useSystemAppearance() }
    , counterStyleAtRuleImageSymbolsEnabled { settings.cssCounterStyleAtRuleImageSymbolsEnabled() }
    , springTimingFunctionEnabled { settings.springTimingFunctionEnabled() }
#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    , cssTransformStyleSeparatedEnabled { settings.cssTransformStyleSeparatedEnabled() }
#endif
    , gridLanesEnabled { settings.gridLanesEnabled() }
    , cssAppearanceBaseEnabled { settings.cssAppearanceBaseEnabled() }
    , cssClassPrefixSelectorEnabled { settings.cssClassPrefixSelectorEnabled() }
    , cssPaintingAPIEnabled { settings.cssPaintingAPIEnabled() }
    , cssFlexWrapBalanceEnabled { settings.cssFlexWrapBalanceEnabled() }
    , cssWordBreakAutoPhraseEnabled { settings.cssWordBreakAutoPhraseEnabled() }
    , popoverAttributeEnabled { settings.popoverAttributeEnabled() }
    , cssTextWrapPrettyEnabled { settings.cssTextWrapPrettyEnabled() }
#if ENABLE(SERVICE_CONTROLS)
    , imageControlsEnabled { settings.imageControlsEnabled() }
#endif
    , colorLayersEnabled { settings.cssColorLayersEnabled() }
    , cssRec2100ColorSpacesEnabled { settings.cssRec2100ColorSpacesEnabled() }
    , cssPickerPseudoElementEnabled { settings.cssPickerPseudoElementEnabled() }
    , targetTextPseudoElementEnabled { settings.targetTextPseudoElementEnabled() }
    , htmlEnhancedSelectEnabled { settings.htmlEnhancedSelectEnabled() }
    , cssRandomFunctionEnabled { settings.cssRandomFunctionEnabled() }
    , cssRandomItemFunctionEnabled { settings.cssRandomItemFunctionEnabled() }
    , cssRubyDisplayTypesEnabled { settings.cssRubyDisplayTypesInAuthorStylesEnabled() }
    , cssTreeCountingFunctionsEnabled { settings.cssTreeCountingFunctionsEnabled() }
    , cssCalcSizeFunctionEnabled { settings.cssCalcSizeFunctionEnabled() }
    , cssFitContentFunctionEnabled { settings.cssFitContentFunctionEnabled() }
    , cssStretchFunctionEnabled { settings.cssStretchFunctionEnabled() }
    , cssURLIntegrityModifierEnabled { settings.cssURLIntegrityModifierEnabled() }
    , cssLinkParametersEnabled { settings.cssLinkParametersEnabled() }
    , cssAxisRelativePositionKeywordsEnabled { settings.cssAxisRelativePositionKeywordsEnabled() }
    , cssDynamicRangeLimitMixEnabled { settings.cssDynamicRangeLimitMixEnabled() }
    , cssConstrainedDynamicRangeLimitEnabled { settings.cssConstrainedDynamicRangeLimitEnabled() }
    , cssTextTransformMathAutoEnabled { settings.cssTextTransformMathAutoEnabled() }
    , cssFontSynthesisStyleObliqueOnlyEnabled { settings.cssFontSynthesisStyleObliqueOnlyEnabled() }
    , cssInternalAutoBaseParsingEnabled { settings.cssInternalAutoBaseParsingEnabled() }
    , cssMathDepthEnabled { settings.cssMathDepthEnabled() }
    , openPseudoClassEnabled { settings.openPseudoClassEnabled() }
    , cssScrollStateContainerQueriesEnabled { settings.cssScrollStateContainerQueriesEnabled() }
    , cssCalcMixEnabled { settings.cssCalcMixEnabled() }
    , cssIdentFunctionEnabled { settings.cssIdentFunctionEnabled() }
    , cssIfFunctionEnabled { settings.cssIfFunctionEnabled() }
    , cssInheritFunctionEnabled { settings.cssInheritFunctionEnabled() }
    , cssFontPaletteMixFunctionEnabled { settings.cssFontPaletteMixFunctionEnabled() }
    , cssSymbolsFunctionEnabled { settings.cssSymbolsFunctionEnabled() }
    , cssMeshGradientsEnabled { settings.cssMeshGradientsEnabled() }
    , cssFreeformGradientsEnabled { settings.cssFreeformGradientsEnabled() }
    , cssVerticalAlignShorthandEnabled { settings.cssVerticalAlignShorthandEnabled() }
    , viewportSegmentsAPIEnabled { settings.viewportSegmentsAPIEnabled() }
    , propertySettings { CSSPropertySettings { settings } }
{
    StaticCSSValuePool::init();
}

CSS::URLProvenance CSSParserContext::provenance() const
{
    return {
        .styleSheetURL = isExternalStyleSheet ? baseURL : URL { },
        .styleSheetReferrerPolicy = referrerPolicy,
        .isStyleSheetOriginClean = loadedFromOpaqueSource == LoadedFromOpaqueSource::No,
    };
}

void add(Hasher& hasher, const CSSParserContext& context)
{
    auto bits = WTF::packBools(
        context.isHTMLDocument,
        context.hasDocumentSecurityOrigin,
        static_cast<bool>(context.loadedFromOpaqueSource),
        context.isExternalStyleSheet,
        context.useSystemAppearance,
        context.shouldIgnoreImportRules,
        context.counterStyleAtRuleImageSymbolsEnabled,
        context.springTimingFunctionEnabled,
#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
        context.cssTransformStyleSeparatedEnabled,
#endif
        context.gridLanesEnabled,
        context.cssAppearanceBaseEnabled,
        context.cssClassPrefixSelectorEnabled,
        context.cssPaintingAPIEnabled,
        context.cssWordBreakAutoPhraseEnabled,
        context.popoverAttributeEnabled,
        context.cssTextWrapPrettyEnabled,
#if ENABLE(SERVICE_CONTROLS)
        context.imageControlsEnabled,
#endif
        context.colorLayersEnabled,
        context.cssRec2100ColorSpacesEnabled,
        context.cssPickerPseudoElementEnabled,
        context.targetTextPseudoElementEnabled,
        context.htmlEnhancedSelectEnabled,
        context.cssRandomFunctionEnabled,
        context.cssRandomItemFunctionEnabled,
        context.cssRubyDisplayTypesEnabled,
        context.cssTreeCountingFunctionsEnabled,
        context.cssCalcSizeFunctionEnabled,
        context.cssFitContentFunctionEnabled,
        context.cssStretchFunctionEnabled,
        context.cssURLIntegrityModifierEnabled,
        context.cssLinkParametersEnabled,
        context.cssAxisRelativePositionKeywordsEnabled,
        context.cssDynamicRangeLimitMixEnabled,
        context.cssConstrainedDynamicRangeLimitEnabled,
        context.cssFlexWrapBalanceEnabled,
        context.cssTextTransformMathAutoEnabled,
        context.cssFontSynthesisStyleObliqueOnlyEnabled,
        context.cssInternalAutoBaseParsingEnabled,
        context.marginTrimInlineSupportsQuirkEnabled,
        context.cssMathDepthEnabled,
        context.openPseudoClassEnabled,
        context.cssScrollStateContainerQueriesEnabled,
        context.cssCalcMixEnabled,
        context.cssIdentFunctionEnabled,
        context.cssIfFunctionEnabled,
        context.cssInheritFunctionEnabled,
        context.cssFontPaletteMixFunctionEnabled,
        context.cssSymbolsFunctionEnabled,
        context.cssMeshGradientsEnabled,
        context.cssFreeformGradientsEnabled,
        context.cssVerticalAlignShorthandEnabled,
        context.legacyFontFaceAttributeMode,
        context.viewportSegmentsAPIEnabled
    );
    add(hasher, context.baseURL, context.charset, context.referrerPolicy, context.propertySettings, context.mode, context.enclosingRuleType, bits);
}

void CSSParserContext::setUASheetMode()
{
    mode = UASheetMode;
    applyUASheetBehaviorsToContext(*this);
}

} // namespace WebCore
