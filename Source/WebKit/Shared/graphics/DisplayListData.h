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

#pragma once

#if ENABLE(GPU_PROCESS)

#include "WebKitSharedExportMacros.h"
#include <WebCore/DisplayList.h>
#include <WebCore/DisplayListItems.h>
#include <WebCore/FontCustomPlatformData.h>
#include <WebCore/ImageBufferParameters.h>
#include <WebCore/Pattern.h>
#include <WebCore/ShareableBitmap.h>
#include <wtf/ArgumentCoder.h>
#include <wtf/Vector.h>

namespace WebKit {

struct DisplayListDataFont {
    WebCore::FontInternalAttributes attributes;
    WebCore::FontPlatformDataAttributes platformData;
    std::optional<uint64_t> customFontIndex;
};

struct DisplayListDataNativeImage {
    WebCore::RenderingResourceIdentifier identifier;
    WebCore::ShareableBitmapHandle handle;
};

struct DisplayListDataImageBuffer {
    WebCore::RenderingResourceIdentifier identifier;
    WebCore::ShareableBitmapHandle handle;
    WebCore::ImageBufferParameters parameters;
};

struct DisplayListDataPDFDocument {
    WebCore::RenderingResourceIdentifier identifier;
    Ref<WebCore::SharedBuffer> data;
};

struct DisplayListDataPattern {
    WebCore::RenderingResourceIdentifier tileImageIdentifier;
    WebCore::PatternParameters parameters;
};

// A SetState item that refers to the tile images of its fill and stroke patterns by identifier.
// The brushes in the state hold no patterns.
struct DisplayListDataSetState {
    WebCore::GraphicsContextState state;
    std::optional<DisplayListDataPattern> fillPattern;
    std::optional<DisplayListDataPattern> strokePattern;
};

using DisplayListDataItem = Variant
    < WebCore::DisplayList::ApplyDeviceScaleFactor
    , WebCore::DisplayList::BeginTransparencyLayer
    , WebCore::DisplayList::BeginTransparencyLayerWithCompositeMode
    , WebCore::DisplayList::ClearRect
    , WebCore::DisplayList::Clip
    , WebCore::DisplayList::ClipRoundedRect
    , WebCore::DisplayList::ClipOut
    , WebCore::DisplayList::ClipOutRoundedRect
    , WebCore::DisplayList::ClipOutToPath
    , WebCore::DisplayList::ClipPath
    , WebCore::DisplayList::ClipTransformedPath
    , WebCore::DisplayList::ClipToNativeImage
    , WebCore::DisplayList::ConcatenateCTM
    , WebCore::DisplayList::DrawControlPart
    , WebCore::DisplayList::DrawDotsForDocumentMarker
    , WebCore::DisplayList::DrawEllipse
    , WebCore::DisplayList::DrawFilteredImageBuffer
    , WebCore::DisplayList::DrawFocusRingPath
    , WebCore::DisplayList::DrawFocusRingRects
    , WebCore::DisplayList::DrawFreeformGradient
    , WebCore::DisplayList::DrawGlyphs
    , WebCore::DisplayList::DrawDisplayList
    , WebCore::DisplayList::DrawImageBuffer
    , WebCore::DisplayList::DrawLine
    , WebCore::DisplayList::DrawLinesForText
    , WebCore::DisplayList::DrawMeshGradient
    , WebCore::DisplayList::DrawNativeImage
    , WebCore::DisplayList::DrawPDFPage
    , WebCore::DisplayList::DrawPath
    , WebCore::DisplayList::DrawPatternNativeImage
    , WebCore::DisplayList::DrawPatternImageBuffer
    , WebCore::DisplayList::DrawRect
    , WebCore::DisplayList::DrawSystemImage
    , WebCore::DisplayList::EndTransparencyLayer
    , WebCore::DisplayList::FillCompositedRect
    , WebCore::DisplayList::FillEllipse
    , WebCore::DisplayList::FillPath
    , WebCore::DisplayList::FillRect
    , WebCore::DisplayList::FillRectWithColor
    , WebCore::DisplayList::FillRectWithGradient
    , WebCore::DisplayList::FillRectWithGradientAndSpaceTransform
    , WebCore::DisplayList::FillRectWithRoundedHole
    , WebCore::DisplayList::FillRoundedRect
    , WebCore::DisplayList::ResetClip
    , WebCore::DisplayList::Restore
    , WebCore::DisplayList::RestoreTransform
    , WebCore::DisplayList::Rotate
    , WebCore::DisplayList::Save
    , WebCore::DisplayList::SaveTransform
    , WebCore::DisplayList::Scale
    , WebCore::DisplayList::SetCTM
    , WebCore::DisplayList::SetInlineFillColor
    , WebCore::DisplayList::SetInlineStroke
    , WebCore::DisplayList::SetLineCap
    , WebCore::DisplayList::SetLineDash
    , WebCore::DisplayList::SetLineJoin
    , WebCore::DisplayList::SetMiterLimit
    , DisplayListDataSetState
    , WebCore::DisplayList::StrokeEllipse
    , WebCore::DisplayList::StrokePath
    , WebCore::DisplayList::StrokeRect
    , WebCore::DisplayList::Translate
    , WebCore::DisplayList::BeginPage
    , WebCore::DisplayList::EndPage
    , WebCore::DisplayList::SetURLForRect
>;

// A display list only draws display lists that come before it, and the last one is the root.
class DisplayListData {
public:
    // Placeholders are drawn into the result, so whatever they draw has to be ready.
    WEBKIT_SHARED_EXPORT static std::optional<DisplayListData> create(const WebCore::DisplayList::DisplayList&);

    WEBKIT_SHARED_EXPORT DisplayListData(Vector<WebCore::FontCustomPlatformSerializedData>&& customFonts, Vector<DisplayListDataFont>&&, Vector<DisplayListDataNativeImage>&&, Vector<DisplayListDataImageBuffer>&&, Vector<DisplayListDataPDFDocument>&&, Vector<Vector<DisplayListDataItem>>&& bottomUpDisplayLists);

    const Vector<WebCore::FontCustomPlatformSerializedData>& customFonts() const LIFETIME_BOUND { return m_customFonts; }
    const Vector<DisplayListDataFont>& fonts() const LIFETIME_BOUND { return m_fonts; }
    const Vector<DisplayListDataNativeImage>& nativeImages() const LIFETIME_BOUND { return m_nativeImages; }
    const Vector<DisplayListDataImageBuffer>& imageBuffers() const LIFETIME_BOUND { return m_imageBuffers; }
    const Vector<DisplayListDataPDFDocument>& pdfDocuments() const LIFETIME_BOUND { return m_pdfDocuments; }
    const Vector<Vector<DisplayListDataItem>>& bottomUpDisplayLists() const LIFETIME_BOUND { return m_bottomUpDisplayLists; }

    WEBKIT_SHARED_EXPORT void setOwnershipOfMemory(const WebCore::ProcessIdentity&) const;

    // The GPU process must not parse PDF data, so only the print process passes a factory whose documents draw.
    using PDFDocumentFactory = Function<Ref<WebCore::SharedPDFDocument>(Ref<WebCore::SharedBuffer>&&)>;
    WEBKIT_SHARED_EXPORT RefPtr<const WebCore::DisplayList::DisplayList> createDisplayList(bool shouldUseLockdownFontParser, NOESCAPE const PDFDocumentFactory&) &&;

private:
    friend struct IPC::ArgumentCoder<DisplayListData>;

    Vector<WebCore::FontCustomPlatformSerializedData> m_customFonts;
    Vector<DisplayListDataFont> m_fonts;
    Vector<DisplayListDataNativeImage> m_nativeImages;
    Vector<DisplayListDataImageBuffer> m_imageBuffers;
    Vector<DisplayListDataPDFDocument> m_pdfDocuments;
    Vector<Vector<DisplayListDataItem>> m_bottomUpDisplayLists;
};

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS)
