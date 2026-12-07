/*
 * Copyright (C) 2007 Alp Toker <alp@atoker.com>
 * Copyright (C) 2007-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "PrintContext.h"

#include "AXIsolatedTree.h"
#include "AXObjectCacheInlines.h"
#include "CommonAtomStrings.h"
#include "ContainerNodeInlines.h"
#include "DocumentView.h"
#include "ElementTraversal.h"
#include "FrameDestructionObserverInlines.h"
#include "GraphicsContext.h"
#include "ImageOrientation.h"
#include "InlineIteratorLineBox.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "LocalFrameViewInlines.h"
#include "Logging.h"
#include "NodeDocument.h"
#include "RenderBlockFlow.h"
#include "RenderView.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleDocumentScope.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleResolver.h"
#include <wtf/IndexedRange.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(PrintContext);

Ref<PrintContext> PrintContext::create(LocalFrame* frame)
{
    return adoptRef(*new PrintContext(frame));
}

PrintContext::PrintContext(LocalFrame* frame)
    : FrameDestructionObserver(frame)
{
}

PrintContext::~PrintContext()
{
    if (m_isPrinting)
        end();
}

void PrintContext::computePageRects(const FloatRect& printRect, float headerHeight, float footerHeight, float userScaleFactor, float& outPageHeight, bool allowHorizontalTiling)
{
    if (!frame())
        return;

    RELEASE_LOG(Printing, "Computing page rects and clearing existing page rects. Existing page rects size = %zu", m_pageRects.size());

    Ref frame = *this->frame();
    m_pageRects.clear();
    m_pageOrientations.clear();
    outPageHeight = 0;

    if (!frame->document() || !frame->view() || !frame->document()->renderView())
        return;

    if (userScaleFactor <= 0) {
        LOG_ERROR("userScaleFactor has bad value %.2f", userScaleFactor);
        return;
    }

    CheckedPtr view = frame->document()->renderView();
    const IntRect& documentRect = view->documentRect();
    FloatSize pageSize = frame->resizePageRectsKeepingRatio(FloatSize(printRect.width(), printRect.height()), FloatSize(documentRect.width(), documentRect.height()));
    float pageWidth = pageSize.width();
    float pageHeight = pageSize.height();

    outPageHeight = pageHeight; // this is the height of the page adjusted by margins
    pageHeight -= headerHeight + footerHeight;

    if (pageWidth <= 0 || pageHeight <= 0) {
        LOG_ERROR("pageSize has bad values: width=%.2f height=%.2f", pageWidth, pageHeight);
        return;
    }

    computePageRectsWithPageSizeInternal(FloatSize(pageWidth / userScaleFactor, pageHeight / userScaleFactor), allowHorizontalTiling, ReadPageOrientations::Yes);
}

FloatBoxExtent PrintContext::computedPageMargin(FloatSize pageBoxSize, const FloatBoxExtent& printMargin)
{
    RefPtr document = frame() ? frame()->document() : nullptr;
    if (!document)
        return printMargin;
    // FIXME: Use each page's own @page margins (rdar://191464090).
    auto margin = document->pageMarginInPixels(0, pageBoxSize * static_cast<float>(CSS::pixelsPerPt));
    constexpr float pixelToPointScaleFactor = 1.0f / CSS::pixelsPerPt;
    auto toPoints = [&](std::optional<float> side, float printSide) {
        return side ? *side * pixelToPointScaleFactor : printSide;
    };
    return {
        toPoints(margin.top(), printMargin.top()),
        toPoints(margin.right(), printMargin.right()),
        toPoints(margin.bottom(), printMargin.bottom()),
        toPoints(margin.left(), printMargin.left()),
    };
}

void PrintContext::computePageRectsWithPageSize(const FloatSize& pageSizeInPixels, bool allowHorizontalTiling)
{
    RELEASE_LOG(Printing, "Computing page rects with page size and clearing existing page rects. Existing page rects size = %zu", m_pageRects.size());
    m_pageRects.clear();
    m_pageOrientations.clear();
    computePageRectsWithPageSizeInternal(pageSizeInPixels, allowHorizontalTiling);
}

void PrintContext::computePageRectsWithPageSizeInternal(const FloatSize& pageSizeInPixels, bool allowInlineDirectionTiling, ReadPageOrientations readPageOrientations)
{
    if (!frame())
        return;

    Ref frame = *this->frame();
    if (!frame->document() || !frame->view() || !frame->document()->renderView())
        return;

    CheckedPtr view = frame->document()->renderView();

    IntRect docRect = view->documentRect();

    int pageWidth = pageSizeInPixels.width();
    int pageHeight = pageSizeInPixels.height();

    bool isHorizontal = view->writingMode().isHorizontal();

    int docLogicalHeight = isHorizontal ? docRect.height() : docRect.width();
    int pageLogicalHeight = isHorizontal ? pageHeight : pageWidth;
    int pageLogicalWidth = isHorizontal ? pageWidth : pageHeight;

    int inlineDirectionStart;
    int inlineDirectionEnd;
    int blockDirectionStart;
    int blockDirectionEnd;
    if (isHorizontal) {
        if (view->writingMode().isBlockFlipped()) {
            blockDirectionStart = docRect.maxY();
            blockDirectionEnd = docRect.y();
        } else {
            blockDirectionStart = docRect.y();
            blockDirectionEnd = docRect.maxY();
        }
        inlineDirectionStart = view->writingMode().isInlineLeftToRight() ? docRect.x() : docRect.maxX();
        inlineDirectionEnd = view->writingMode().isInlineLeftToRight() ? docRect.maxX() : docRect.x();
    } else {
        if (view->writingMode().isBlockFlipped()) {
            blockDirectionStart = docRect.maxX();
            blockDirectionEnd = docRect.x();
        } else {
            blockDirectionStart = docRect.x();
            blockDirectionEnd = docRect.maxX();
        }
        inlineDirectionStart = view->writingMode().isInlineTopToBottom() ? docRect.y() : docRect.maxY();
        inlineDirectionEnd = view->writingMode().isInlineTopToBottom() ? docRect.maxY() : docRect.y();
    }

    // Read now so drawing does no style or layout work.
    auto pageAreaLogicalSize = view->printedPageAreaLogicalSize();
    bool pageRectsAreCSSPages = pageAreaLogicalSize && std::abs(pageAreaLogicalSize->height().toInt() - pageLogicalHeight) <= 1;
    bool readsPageOrientations = readPageOrientations == ReadPageOrientations::Yes && pageRectsAreCSSPages && frame->settings().cssPageOrientationEnabled();

    unsigned pageCount = ceilf((float)docLogicalHeight / pageLogicalHeight);
    for (unsigned i = 0; i < pageCount; ++i) {
        auto pageOrientation = readsPageOrientations ? protect(frame->document())->pageOrientation(i) : PageOrientation::Upright;
        int pageLogicalTop = blockDirectionEnd > blockDirectionStart ?
                                blockDirectionStart + i * pageLogicalHeight : 
                                blockDirectionStart - (i + 1) * pageLogicalHeight;
        if (allowInlineDirectionTiling) {
            for (int currentInlinePosition = inlineDirectionStart;
                 inlineDirectionEnd > inlineDirectionStart ? currentInlinePosition < inlineDirectionEnd : currentInlinePosition > inlineDirectionEnd;
                 currentInlinePosition += (inlineDirectionEnd > inlineDirectionStart ? pageLogicalWidth : -pageLogicalWidth)) {
                int pageLogicalLeft = inlineDirectionEnd > inlineDirectionStart ? currentInlinePosition : currentInlinePosition - pageLogicalWidth;
                IntRect pageRect(pageLogicalLeft, pageLogicalTop, pageLogicalWidth, pageLogicalHeight);
                if (!isHorizontal)
                    pageRect = pageRect.transposedRect();
                m_pageRects.append(pageRect);
                if (readsPageOrientations)
                    m_pageOrientations.append(pageOrientation);
            }
        } else {
            int pageLogicalLeft = inlineDirectionEnd > inlineDirectionStart ? inlineDirectionStart : inlineDirectionStart - pageLogicalWidth;
            IntRect pageRect(pageLogicalLeft, pageLogicalTop, pageLogicalWidth, pageLogicalHeight);
            if (!isHorizontal)
                pageRect = pageRect.transposedRect();
            m_pageRects.append(pageRect);
            if (readsPageOrientations)
                m_pageOrientations.append(pageOrientation);
        }
    }

    RELEASE_LOG(Printing, "Computed page rects with page size. Page rects count = %zu pageCount = %u", m_pageRects.size(), pageCount);
}

void PrintContext::begin(float width, float height)
{
    if (!frame())
        return;

    Ref frame = *this->frame();
    // This function can be called multiple times to adjust printing parameters without going back to screen mode.
    m_isPrinting = true;

    FloatSize originalPageSize = FloatSize(width, height);
    FloatSize minLayoutSize = frame->resizePageRectsKeepingRatio(originalPageSize, FloatSize(width * minimumShrinkFactor(), height * minimumShrinkFactor()));

    // This changes layout, so callers need to make sure that they don't paint to screen while in printing mode.
    frame->setPrinting(true, minLayoutSize, originalPageSize, maximumShrinkFactor() / minimumShrinkFactor(), AdjustViewSize::Yes);
}

float PrintContext::computeAutomaticScaleFactor(const FloatSize& availablePaperSize)
{
    if (!frame())
        return 1;

    Ref frame = *this->frame();
    if (!frame->view())
        return 1;

    bool useViewWidth = true;
    if (frame->document() && frame->document()->renderView())
        useViewWidth = frame->document()->renderView()->writingMode().isHorizontal();

    float viewLogicalWidth = useViewWidth ? protect(frame->view())->contentsWidth() : protect(frame->view())->contentsHeight();
    if (viewLogicalWidth < 1)
        return 1;

    float maxShrinkToFitScaleFactor = 1 / maximumShrinkFactor();
    float shrinkToFitScaleFactor = (useViewWidth ? availablePaperSize.width() : availablePaperSize.height()) / viewLogicalWidth;
    return std::max(maxShrinkToFitScaleFactor, shrinkToFitScaleFactor);
}

void PrintContext::spoolPage(GraphicsContext& ctx, int pageNumber, float width)
{
    if (!frame())
        return;

    Ref frame = *this->frame();
    if (!frame->view())
        return;

    RELEASE_LOG(Printing, "Spooling page. pageNumber = %d pageRects size = %zu", pageNumber, m_pageRects.size());

    RELEASE_ASSERT(pageNumber < static_cast<int>(m_pageRects.size()));

    // FIXME: Not correct for vertical text.
    IntRect pageRect = m_pageRects[pageNumber];
    float scale = width / pageRect.width();

    ctx.save();
    ctx.scale(scale);
    ctx.translate(-pageRect.x(), -pageRect.y());
    ctx.clip(pageRect);
    protect(frame->view())->paintContents(ctx, pageRect);
    outputLinkedDestinations(ctx, *protect(frame->document()), pageRect);
    ctx.restore();
}

void PrintContext::spoolRect(GraphicsContext& ctx, const IntRect& rect)
{
    if (!frame())
        return;

    Ref frame = *this->frame();
    if (!frame->view())
        return;

    // FIXME: Not correct for vertical text.
    ctx.save();
    ctx.translate(-rect.x(), -rect.y());
    ctx.clip(rect);
    protect(frame->view())->paintContents(ctx, rect);
    outputLinkedDestinations(ctx, *protect(frame->document()), rect);
    ctx.restore();
}

void PrintContext::end()
{
    if (!frame())
        return;

    Ref frame = *this->frame();
    ASSERT(m_isPrinting);
    m_isPrinting = false;
    frame->setPrinting(false, FloatSize(), FloatSize(), 0, AdjustViewSize::Yes);
    m_cssPrintBox = std::nullopt;
    m_linkedDestinations = nullptr;
}

NODELETE static inline RenderBoxModelObject* enclosingBoxModelObject(RenderElement* renderer)
{
    while (renderer && !is<RenderBoxModelObject>(*renderer))
        renderer = renderer->parent();
    return downcast<RenderBoxModelObject>(renderer);
}

int PrintContext::pageNumberForElement(Element* element, const FloatSize& pageSizeInPixels)
{
    // Make sure the element is not freed during the layout.
    RefPtr<Element> elementRef(element);
    protect(element->document())->updateLayout();

    CheckedPtr box = enclosingBoxModelObject(element->renderer());
    if (!box)
        return -1;

    RefPtr frame = element->document().frame();
    FloatRect pageRect(FloatPoint(0, 0), pageSizeInPixels);
    Ref printContext = PrintContext::create(frame.get());
    printContext->begin(pageRect.width(), pageRect.height());
    FloatSize scaledPageSize = pageSizeInPixels;
    scaledPageSize.scale(protect(frame->view())->contentsSize().width() / pageRect.width());
    printContext->computePageRectsWithPageSize(scaledPageSize, false);

    int top = roundToInt(box->offsetTop());
    int left = roundToInt(box->offsetLeft());
    size_t pageNumber = 0;
    for (; pageNumber < printContext->pageCount(); pageNumber++) {
        const IntRect& page = printContext->pageRect(pageNumber);
        if (page.x() <= left && left < page.maxX() && page.y() <= top && top < page.maxY())
            return pageNumber;
    }
    return -1;
}

void PrintContext::collectLinkedDestinations(Document& document)
{
    for (RefPtr child = document.documentElement(); child; child = ElementTraversal::next(*child)) {
        String outAnchorName;
        if (RefPtr element = child->findAnchorElementForLink(outAnchorName))
            m_linkedDestinations->add(outAnchorName, *element);
    }
}

void PrintContext::outputLinkedDestinations(GraphicsContext& graphicsContext, Document& document, const IntRect& pageRect)
{
    if (!graphicsContext.supportsInternalLinks())
        return;

    if (!m_linkedDestinations) {
        m_linkedDestinations = makeUnique<HashMap<String, Ref<Element>>>();
        collectLinkedDestinations(document);
    }

    for (const auto& it : *m_linkedDestinations) {
        CheckedPtr renderer = it.value->renderer();
        if (!renderer)
            continue;

        FloatPoint point = renderer->absoluteAnchorRect().minXMinYCorner();
        point = point.expandedTo(FloatPoint());

        if (!pageRect.contains(roundedIntPoint(point)))
            continue;

        graphicsContext.addDestinationAtPoint(it.key, point);
    }
}

String PrintContext::pageProperty(LocalFrame* frame, const String& propertyName, int pageNumber)
{
    ASSERT(frame);
    ASSERT(frame->document());

    Ref protectedFrame { *frame };

    RefPtr document = frame->document();
    Ref printContext = PrintContext::create(frame);
    printContext->begin(800); // Any width is OK here.
    document->updateLayout();
    auto style = protect(document->styleScope().resolver())->styleForPage(pageNumber);

    // Implement formatters for properties we care about.
    if (propertyName == "margin-left"_s) {
        if (auto marginLeft = style->marginLeft().tryFixed())
            return makeString(marginLeft->resolveZoom(style->usedZoomForLength()));
        return autoAtom();
    }
    if (propertyName == "line-height"_s) {
        return WTF::switchOn(style->textAutosizingAdjustedLineHeight(),
            [&](const CSS::Keyword::Normal&) -> String {
                return "0"_s;
            },
            [&](const Style::LineHeight::Length& length) -> String {
                return makeString(length.resolveZoom(style->usedZoomForLength()));
            },
            [&](const Style::LineHeight::Number& number) -> String {
                return makeString(number.value);
            }
        );
    }
    if (propertyName == "font-size"_s)
        return makeString(style->fontDescription().usedSize());
    if (propertyName == "font-family"_s)
        return style->fontDescription().firstFamily().name;
    if (propertyName == "size"_s) {
        return WTF::switchOn(style->pageSize(),
            [&](const CSS::Keyword::Auto&) -> String {
                return "auto"_s;
            },
            [&](const CSS::Keyword::Landscape&) -> String {
                return "landscape"_s;
            },
            [&](const CSS::Keyword::Portrait&) -> String {
                return "portrait"_s;
            },
            [&](const Style::PageSize::Lengths& lengths) {
                return makeString(
                    Style::evaluate<float>(lengths.width(), Style::ZoomFactor::none()),
                    ' ',
                    Style::evaluate<float>(lengths.height(), Style::ZoomFactor::none())
                );
            }
        );
    }

    return makeString("pageProperty() unimplemented for: "_s, propertyName);
}

bool PrintContext::isPageBoxVisible(LocalFrame* frame, int pageNumber)
{
    return protect(frame->document())->isPageBoxVisible(pageNumber);
}

// Only in-flow content counts, including overflow the box doesn't clip in the block direction.
// FIXME: Content running onto a page from an earlier box wins over a box forced onto that page.
static bool contentReachesPast(const RenderBlockFlow& parent, const RenderBox& child, LayoutUnit logicalOffset)
{
    auto childLogicalTop = parent.logicalTopForChild(child);
    if (childLogicalTop + parent.logicalHeightForChild(child) > logicalOffset)
        return true;
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(child);
    if (!blockFlow || blockFlow->multiColumnFlow() || child.writingMode().blockDirection() != parent.writingMode().blockDirection())
        return false;
    bool isHorizontal = parent.isHorizontalWritingMode();
    if ((isHorizontal ? child.style().overflowY() : child.style().overflowX()) != Overflow::Visible)
        return false;
    if (blockFlow->childrenInline()) {
        auto lastLineBox = InlineIterator::lastLineBoxFor(*blockFlow);
        return lastLineBox && childLogicalTop + LayoutUnit { lastLineBox->logicalBottom() } > logicalOffset;
    }
    // Layout overflow also covers positioned boxes, so it can only rule a box out.
    auto layoutOverflow = child.layoutOverflowRect();
    if (childLogicalTop + (isHorizontal ? layoutOverflow.maxY() : layoutOverflow.maxX()) <= logicalOffset)
        return false;
    for (CheckedPtr grandchild = blockFlow->firstInFlowChildBox(); grandchild; grandchild = grandchild->nextInFlowSiblingBox()) {
        if (contentReachesPast(*blockFlow, *grandchild, logicalOffset - childLogicalTop))
            return true;
    }
    return false;
}

// https://drafts.csswg.org/css-page-3/#using-named-pages
// The spec names page 1 and pages after a forced break. Other pages continue with the box running onto them.
AtomString PrintContext::pageName(const RenderView& renderView, int pageIndex)
{
    if (!renderView.frameView().layoutContext().hasRenderersWithNamedPage())
        return emptyAtom();
    auto pageAreaLogicalSize = renderView.printedPageAreaLogicalSize();
    auto pageLogicalTop = pageAreaLogicalSize ? std::max(pageIndex, 0) * pageAreaLogicalSize->height() : 0_lu;
    // Layout positions since pages are cut before relative offsets and transforms apply.
    LayoutUnit boxLogicalTop;
    for (CheckedPtr<const RenderBox> box = &renderView; box;) {
        if (boxLogicalTop >= pageLogicalTop) {
            auto startName = RenderBlockFlow::startPageName(*box);
            return startName.isNull() ? RenderBlockFlow::usedPageValue(*box) : startName;
        }
        CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(*box);
        if (!blockFlow || blockFlow->childrenInline() || blockFlow->multiColumnFlow() || blockFlow->writingMode().blockDirection() != renderView.writingMode().blockDirection())
            return RenderBlockFlow::usedPageValue(*box);
        CheckedPtr child = blockFlow->firstInFlowChildBox();
        while (child && !contentReachesPast(*blockFlow, *child, pageLogicalTop - boxLogicalTop))
            child = child->nextInFlowSiblingBox();
        if (!child)
            return RenderBlockFlow::usedPageValue(*box);
        boxLogicalTop += blockFlow->logicalTopForChild(*child);
        box = child;
    }
    return emptyAtom();
}

String PrintContext::pageSizeAndMarginsInPixels(LocalFrame* frame, int pageNumber, int width, int height, int marginTop, int marginRight, int marginBottom, int marginLeft)
{
    IntSize pageSize(width, height);
    protect(frame->document())->pageSizeAndMarginsInPixels(pageNumber, pageSize, marginTop, marginRight, marginBottom, marginLeft);

    return makeString('(', pageSize.width(), ", "_s, pageSize.height(), ") "_s, marginTop, ' ', marginRight, ' ', marginBottom, ' ', marginLeft);
}

bool PrintContext::beginAndComputePageRectsWithPageSize(LocalFrame& frame, const FloatSize& pageSizeInPixels)
{
    if (!frame.document() || !frame.view() || !frame.document()->renderView())
        return false;

    protect(frame.document())->updateLayout();

    begin(pageSizeInPixels.width(), pageSizeInPixels.height());
    // Account for shrink-to-fit, rounding like begin() does.
    FloatSize scaledPageSize = frame.resizePageRectsKeepingRatio(pageSizeInPixels, FloatSize(protect(frame.view())->contentsSize()));
    computePageRectsWithPageSize(scaledPageSize, false);

    return true;
}

int PrintContext::numberOfPages(LocalFrame& frame, const FloatSize& pageSizeInPixels)
{
    Ref protectedFrame { frame };

    Ref printContext = PrintContext::create(&frame);
    if (!printContext->beginAndComputePageRectsWithPageSize(frame, pageSizeInPixels))
        return -1;

    return printContext->pageCount();
}

void PrintContext::spoolAllPagesWithBoundaries(LocalFrame& frame, GraphicsContext& graphicsContext, const FloatSize& pageSizeInPixels)
{
    Ref protectedFrame { frame };

    Ref printContext = PrintContext::create(&frame);
    if (!printContext->beginAndComputePageRectsWithPageSize(frame, pageSizeInPixels))
        return;

    const float pageWidth = pageSizeInPixels.width();
    const Vector<IntRect>& pageRects = printContext->pageRects();
    int totalHeight = pageRects.size() * (pageSizeInPixels.height() + 1) - 1;

    // Fill the whole background by white.
    graphicsContext.setFillColor(Color::white);
    graphicsContext.fillRect(FloatRect(0, 0, pageWidth, totalHeight));

    graphicsContext.save();

    int currentHeight = 0;
    for (size_t pageIndex = 0; pageIndex < pageRects.size(); pageIndex++) {
        // Draw a line for a page boundary if this isn't the first page.
        if (pageIndex > 0) {
#if PLATFORM(COCOA)
            int boundaryLineY = currentHeight;
#else
            int boundaryLineY = currentHeight - 1;
#endif
            graphicsContext.save();
            graphicsContext.setStrokeColor(Color::blue);
            graphicsContext.setFillColor(Color::blue);
            graphicsContext.drawLine(IntPoint(0, boundaryLineY), IntPoint(pageWidth, boundaryLineY));
            graphicsContext.restore();
        }

        graphicsContext.save();
        graphicsContext.translate(0, currentHeight);
        printContext->spoolPage(graphicsContext, pageIndex, pageWidth);
        graphicsContext.restore();

        currentHeight += pageSizeInPixels.height() + 1;
    }

    graphicsContext.restore();
}

static IntSize marginSize(const IntBoxExtent& margin)
{
    return { margin.left() + margin.right(), margin.top() + margin.bottom() };
}

IntSize PrintContext::PrintBox::pageSize() const
{
    return pageAreaSize + marginSize(margin);
}

// Page boxes are stacked vertically with a 1px line between them, like spoolAllPagesWithBoundaries().
static constexpr int pageBoxSeparatorHeight = 1;

static ImageOrientation imageOrientation(PageOrientation pageOrientation)
{
    switch (pageOrientation) {
    case PageOrientation::Upright:
        return ImageOrientation::Orientation::None;
    case PageOrientation::RotateLeft:
        return ImageOrientation::Orientation::OriginLeftBottom;
    case PageOrientation::RotateRight:
        return ImageOrientation::Orientation::OriginRightTop;
    }
    ASSERT_NOT_REACHED();
    return ImageOrientation::Orientation::None;
}

ImageOrientation PrintContext::orientationForPage(size_t pageNumber) const
{
    if (pageNumber >= m_pageOrientations.size())
        return ImageOrientation::Orientation::None;
    return imageOrientation(m_pageOrientations[pageNumber]);
}

IntSize PrintContext::PrintBox::orientedPageSize(unsigned position) const
{
    auto pageSize = this->pageSize();
    return imageOrientation(pageOrientations[position]).usesWidthAsHeight() ? pageSize.transposedSize() : pageSize;
}

IntSize PrintContext::PrintBox::totalSize() const
{
    // An empty snapshot would produce no image so draw one separator line. A match then fails and a mismatch passes as in wptrunner.
    if (pageIndexes.isEmpty())
        return { pageSize().width(), pageBoxSeparatorHeight };
    IntSize totalSize { 0, -pageBoxSeparatorHeight };
    for (unsigned position = 0; position < pageIndexes.size(); ++position) {
        auto pageSize = orientedPageSize(position);
        totalSize = { std::max(totalSize.width(), pageSize.width()), totalSize.height() + pageSize.height() + pageBoxSeparatorHeight };
    }
    return totalSize;
}

IntRect PrintContext::PrintBox::pageRect(unsigned position) const
{
    int y = 0;
    for (unsigned previous = 0; previous < position; ++previous)
        y += orientedPageSize(previous).height() + pageBoxSeparatorHeight;
    return { { 0, y }, orientedPageSize(position) };
}

auto PrintContext::beginWithPrintBox(const PrintBox& defaultPrintBox) -> std::optional<PrintBox>
{
    RefPtr frame = this->frame();
    if (!frame)
        return std::nullopt;

    RefPtr document = frame->document();
    if (!document || !frame->view() || !document->renderView())
        return std::nullopt;

    auto defaultPageAreaSize = defaultPrintBox.pageAreaSize;
    // The test runner passes the default page box, and its page area is never empty.
    ASSERT(!defaultPageAreaSize.isEmpty());

    m_isPrinting = true;
    frame->setPrinting(true, defaultPageAreaSize, defaultPageAreaSize, 1, AdjustViewSize::Yes);

    // FIXME: Lay out each page with its own @page size and margins (rdar://191464090). Every page uses the
    // first page's, so :left, :right and named pages can't change them.
    // FIXME: Size the page area with @page width and height, as css-page-3 does (rdar://191464115).
    // FIXME: Resolve margin: auto as for a block in normal flow, as css-page-3 does. It keeps the default margin.
    auto pageSize = defaultPrintBox.pageSize();
    auto margin = defaultPrintBox.margin;
    document->pageSizeAndMarginsInPixels(0, pageSize, margin.top(), margin.right(), margin.bottom(), margin.left());
    PrintBox printBox { pageSize - marginSize(margin), margin };
    // css/printing/zero-size-*-print.tentative.html expect a default page box as an empty page area can't be paginated.
    if (printBox.pageAreaSize.isEmpty())
        printBox = defaultPrintBox;

    // FIXME: Fixed-position boxes and boxes positioned against the view still size against the view, not the page area.
    if (printBox.pageAreaSize != defaultPageAreaSize)
        frame->setPrinting(true, printBox.pageAreaSize, printBox.pageAreaSize, 1, AdjustViewSize::Yes);

    computePageRectsWithPageSize(printBox.pageAreaSize, false);

    if (m_pageRects.isEmpty())
        m_pageRects.append({ { }, printBox.pageAreaSize });

    return printBox;
}

IntSize PrintContext::beginCSSPageBoxes(const IntSize& defaultPageBoxSize, const IntBoxExtent& defaultPageMargin, const Vector<std::pair<unsigned, unsigned>>& pageRanges)
{
    m_cssPrintBox = beginWithPrintBox({ defaultPageBoxSize - marginSize(defaultPageMargin), defaultPageMargin });
    if (!m_cssPrintBox)
        return { };

    for (unsigned pageIndex = 0; pageIndex < pageCount(); ++pageIndex) {
        unsigned pageNumber = pageIndex + 1;
        if (pageRanges.isEmpty() || std::ranges::any_of(pageRanges, [&](auto& range) { return range.first <= pageNumber && pageNumber <= range.second; }))
            m_cssPrintBox->pageIndexes.append(pageIndex);
    }

    RefPtr document = frame()->document();
    m_cssPrintBox->pageOrientations = m_cssPrintBox->pageIndexes.map([&document](unsigned pageIndex) {
        return document->pageOrientation(pageIndex);
    });

    return m_cssPrintBox->totalSize();
}

void PrintContext::spoolCSSPageBoxes(GraphicsContext& graphicsContext)
{
    ASSERT(m_cssPrintBox);
    if (!m_cssPrintBox)
        return;

    graphicsContext.fillRect({ { }, m_cssPrintBox->totalSize() }, Color::blue);

    for (auto [position, pageIndex] : indexedRange(m_cssPrintBox->pageIndexes)) {
        auto pageBoxRect = m_cssPrintBox->pageRect(position);
        graphicsContext.fillRect(pageBoxRect, Color::white);

        GraphicsContextStateSaver stateSaver(graphicsContext);
        graphicsContext.translate(pageBoxRect.x(), pageBoxRect.y());
        graphicsContext.concatCTM(imageOrientation(m_cssPrintBox->pageOrientations[position]).transformFromDefault(pageBoxRect.size()));
        graphicsContext.translate(m_cssPrintBox->margin.left(), m_cssPrintBox->margin.top());
        spoolPage(graphicsContext, pageIndex, pageRect(pageIndex).width());
    }
}

}
