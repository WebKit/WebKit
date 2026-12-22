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

#include <WebCore/DocumentClasses.h>
#include <WebCore/DocumentEnums.h>

namespace WebCore {

// Document-level state the render tree depends on, so rendering code doesn't need to read it from the Document.
// RenderTreeUpdater transfers it to RenderView.
struct RenderTreeDocumentState {
    DocumentCompatibilityMode compatibilityMode { DocumentCompatibilityMode::NoQuirksMode };
    float deviceScaleFactor { 1 };
    // The scale of the backing store pixel grid that painting snaps to. It is the device scale factor, except on Mac
    // when the UI process does page scaling. The page scale is then applied to the layer instead of layout, so the
    // grid is deviceScaleFactor * pageScaleFactor. See Document::pixelSnappingScaleFactor().
    float pixelSnappingScaleFactor { 1 };
    bool printing { false };
    bool paginated { false };
    bool needsGridIntrinsicMinimumsToUseMinimumContributionQuirk { false };
    DocumentClasses documentClasses { };

    constexpr bool inQuirksMode() const { return compatibilityMode == DocumentCompatibilityMode::QuirksMode; }
    constexpr bool inLimitedQuirksMode() const { return compatibilityMode == DocumentCompatibilityMode::LimitedQuirksMode; }
    constexpr bool inNoQuirksMode() const { return compatibilityMode == DocumentCompatibilityMode::NoQuirksMode; }

    constexpr bool isImageDocument() const { return documentClasses.contains(DocumentClass::Image); }
    constexpr bool isSVGDocument() const { return documentClasses.contains(DocumentClass::SVG); }
    constexpr bool isPluginDocument() const { return documentClasses.contains(DocumentClass::Plugin); }
    constexpr bool isMediaDocument() const { return documentClasses.contains(DocumentClass::Media); }

    bool operator==(const RenderTreeDocumentState&) const = default;
};

} // namespace WebCore
