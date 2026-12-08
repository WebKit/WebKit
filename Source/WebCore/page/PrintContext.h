/*
 * Copyright (C) 2007 Alp Toker <alp@atoker.com>
 * Copyright (C) 2007 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#include <WebCore/BoxExtents.h>
#include <WebCore/CSSUnits.h>
#include <WebCore/FrameDestructionObserver.h>
#include <WebCore/IntSize.h>
#include <wtf/Forward.h>
#include <wtf/HashMap.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class Document;
class Element;
class FloatRect;
class FloatSize;
class GraphicsContext;
class IntRect;
class LocalFrame;
class Node;
class RenderView;
struct ImageOrientation;

enum class PageOrientation : uint8_t;

class PrintContext : public FrameDestructionObserver, public RefCounted<PrintContext> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(PrintContext, WEBCORE_EXPORT);
public:
    NODELETE WEBCORE_EXPORT static Ref<PrintContext> create(LocalFrame*);
    ~PrintContext();

    // FrameDestructionObserver.
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    // Break up a page into rects without relayout.
    // FIXME: This means that CSS page breaks won't be on page boundary if the size is different than what was passed to begin(). That's probably not always desirable.
    // FIXME: Header and footer height should be applied before layout, not after.
    // FIXME: The printRect argument is only used to determine page aspect ratio, it would be better to pass a FloatSize with page dimensions instead.
    WEBCORE_EXPORT void computePageRects(const FloatRect& printRect, float headerHeight, float footerHeight, float userScaleFactor, float& outPageHeight, bool allowHorizontalTiling = false);

    // Deprecated. Page size computation is already in this class, clients shouldn't be copying it.
    WEBCORE_EXPORT void computePageRectsWithPageSize(const FloatSize& pageSizeInPixels, bool allowHorizontalTiling);

    // These are only valid after page rects are computed.
    size_t pageCount() const { return m_pageRects.size(); }
    const IntRect& pageRect(size_t pageNumber) const LIFETIME_BOUND { return m_pageRects[pageNumber]; }
    const Vector<IntRect>& pageRects() const LIFETIME_BOUND { return m_pageRects; }
    // In points for a page box of pageBoxSize points. Auto sides keep printMargin.
    WEBCORE_EXPORT FloatBoxExtent computedPageMargin(FloatSize pageBoxSize, const FloatBoxExtent& printMargin);

    WEBCORE_EXPORT float computeAutomaticScaleFactor(const FloatSize& availablePaperSize);

    // How page-orientation turns the page at this index in pageRects().
    WEBCORE_EXPORT ImageOrientation orientationForPage(size_t pageNumber) const;

    // Enter print mode, updating layout for new page size.
    // This function can be called multiple times to apply new print options without going back to screen mode.
    WEBCORE_EXPORT void begin(float width, float height = 0);

    // FIXME: eliminate width argument.
    WEBCORE_EXPORT void spoolPage(GraphicsContext& ctx, int pageNumber, float width);

    WEBCORE_EXPORT void spoolRect(GraphicsContext& ctx, const IntRect&);

    // Return to screen mode.
    WEBCORE_EXPORT void end();

    // Used by layout tests.
    WEBCORE_EXPORT static int pageNumberForElement(Element*, const FloatSize& pageSizeInPixels); // Returns -1 if page isn't found.
    WEBCORE_EXPORT static String pageProperty(LocalFrame*, const String& propertyName, int pageNumber);
    WEBCORE_EXPORT static bool isPageBoxVisible(LocalFrame*, int pageNumber);
    // Assumes untiled pages. Pages after the first need up-to-date layout.
    static AtomString pageName(const RenderView&, int pageIndex);
    WEBCORE_EXPORT static String pageSizeAndMarginsInPixels(LocalFrame*, int pageNumber, int width, int height, int marginTop, int marginRight, int marginBottom, int marginLeft);
    WEBCORE_EXPORT static int numberOfPages(LocalFrame&, const FloatSize& pageSizeInPixels);
    // Used by print reftests.
    WEBCORE_EXPORT IntSize beginCSSPageBoxes(const IntSize& defaultPageBoxSize, const IntBoxExtent& defaultPageMargin, const Vector<std::pair<unsigned, unsigned>>& pageRanges);
    WEBCORE_EXPORT void spoolCSSPageBoxes(GraphicsContext&);
    // Draw all pages into a graphics context with lines which mean page boundaries.
    // The height of the graphics context should be
    // (pageSizeInPixels.height() + 1) * number-of-pages - 1
    WEBCORE_EXPORT static void spoolAllPagesWithBoundaries(LocalFrame&, GraphicsContext&, const FloatSize& pageSizeInPixels);
    
    // In CSS px per point, like maximumShrinkFactor(). Printing passes page sizes in points,
    // so this lays out 96 CSS px per inch.
    static constexpr float minimumShrinkFactor() { return static_cast<float>(CSS::pixelsPerPt); }

    // This number determines how small we are willing to reduce the page content
    // in order to accommodate the widest line. If the page would have to be
    // reduced smaller to make the widest line fit, we just clip instead (this
    // behavior matches MacIE and Mozilla, at least)
    static constexpr float maximumShrinkFactor() { return 2; }

private:
    explicit PrintContext(LocalFrame*);

    enum class ReadPageOrientations : bool { No, Yes };
    void computePageRectsWithPageSizeInternal(const FloatSize& pageSizeInPixels, bool allowHorizontalTiling, ReadPageOrientations = ReadPageOrientations::No);
    bool beginAndComputePageRectsWithPageSize(LocalFrame&, const FloatSize& pageSizeInPixels);
    struct PrintBox {
        IntSize pageAreaSize;
        IntBoxExtent margin;
        Vector<unsigned> pageIndexes { };
        Vector<PageOrientation> pageOrientations { };

        IntSize pageSize() const;
        IntSize orientedPageSize(unsigned position) const;
        IntSize totalSize() const;
        IntRect pageRect(unsigned pageIndex) const;
    };
    std::optional<PrintBox> beginWithPrintBox(const PrintBox& defaultPrintBox);
    void collectLinkedDestinations(Document&);
    void outputLinkedDestinations(GraphicsContext&, Document&, const IntRect& pageRect);

    Vector<IntRect> m_pageRects;
    Vector<PageOrientation> m_pageOrientations;
    std::optional<PrintBox> m_cssPrintBox;
    std::unique_ptr<HashMap<String, Ref<Element>>> m_linkedDestinations;
    // Used to prevent misuses of begin() and end() (e.g., call end without begin).
    bool m_isPrinting { false };
};

} // namespace WebCore
