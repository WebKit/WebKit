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

#pragma once

namespace WebCore {

// The Settings that the render tree depends on, so rendering code doesn't need to read them from the Settings object.
// RenderTreeUpdater transfers them to RenderView. A setting changing must schedule a render tree update, see
// SettingsBase::renderTreeSettingChanged().
struct RenderTreePageSettings {
    bool anonymousBlockGenerationDisabled { false };
    bool animatedImageAsyncDecodingEnabled { false };
    bool appleMailPaginationQuirkEnabled { false };
    bool backgroundShouldExtendBeyondPage { false };
    bool blockFormattingContextIntegrationEnabled { false };
    bool caretBrowsingEnabled { false };
    bool coreMathMLDeprecateLegacyMathvariant { false };
    bool coreMathMLEnabled { false };
    bool css3DTransformBackfaceVisibilityInteroperabilityEnabled { false };
    bool cssAlignmentBaselineOnInlineBoxesEnabled { false };
    bool cssContentReplacementForBeforeAfterEnabled { false };
    bool cssMarkerContentEnabled { false };
    bool cssScrollAnchoringEnabled { false };
    bool fixedBackgroundsPaintRelativeToDocument { false };
    bool formControlRefreshEnabled { false };
    bool gridFormattingContextIntegrationEnabled { false };
    bool hdrAcceleratedApplyGainMapEnabled { false };
    bool imageSubsamplingEnabled { false };
    bool incompleteImageBorderEnabled { false };
    bool largeImageAsyncDecodingEnabled { false };
    bool layerBasedSVGEngineEnabled { false };
    bool layerBasedSVGEngineForceLayerCreationEnabled { false };
    bool legacyLineLayoutVisualCoverageEnabled { false };
    float multiLineTextMultiplierCoefficient { 0 };
    float oneLineTextMultiplierCoefficient { 0 };
    double passwordEchoDurationInSeconds { 0 };
    bool punchOutWhiteBackgroundsInDarkMode { false };
    bool scrollToTextFragmentEnabled { false };
    bool selectionPaintWithoutOverlapEnabled { false };
    bool shouldPrintBackgrounds { false };
    bool showDebugBorders { false };
#if USE(SYSTEM_PREVIEW)
    bool systemPreviewEnabled { false };
#endif
    bool textShapingAcrossInlineBoxes { false };
    bool useSystemAppearance { false };
    bool visualViewportEnabled { false };

    bool operator==(const RenderTreePageSettings&) const = default;
};

} // namespace WebCore
