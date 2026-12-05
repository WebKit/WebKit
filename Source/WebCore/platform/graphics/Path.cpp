/*
 * Copyright (C) 2003-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2006 Rob Buis <buis@kde.org>
 * Copyright (C) 2007 Eric Seidel <eric@webkit.org>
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
#include "Path.h"

#include "AffineTransform.h"
#include "PathArcLengthMapper.h"
#include "PathStream.h"
#include "PathTraversalState.h"
#include "PlatformPathImpl.h"
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(Path);

Path::Path(const Vector<FloatPoint>& points)
    : m_data(DataRef<PathImpl> { PathStream::create(points) })
{
}

Path::Path(Vector<PathSegment>&& segments)
{
    if (segments.isEmpty())
        return;

    if (segments.size() == 1)
        m_data = WTF::move(segments[0]);
    else
        m_data = DataRef<PathImpl> { PathStream::create(WTF::move(segments)) };
}

Path::Path(Ref<PathImpl>&& impl)
    : m_data(WTF::move(impl))
{
}

bool Path::definitelyEqual(const Path& other) const
{
    if (&other == this)
        return true;

    return WTF::switchOn(m_data,
        [&](std::monostate) {
            return other.isEmpty();
        },
        [&](const PathSegment& segment) {
            auto otherSegment = other.singleSegment();
            return otherSegment && segment == otherSegment.value();
        },
        [&](const DataRef<PathImpl>& impl) {
        if (auto singleSegment = Ref { impl.get() }->singleSegment()) {
                auto otherSegment = other.singleSegment();
                return otherSegment && singleSegment == otherSegment.value();
            }

        return impl.ptr() && other.asImpl() && Ref { impl.get() }->definitelyEqual(*protect(other.asImpl()));
        });
}

PathImpl& Path::setImpl(Ref<PathImpl>&& impl)
{
    // We can't use Ref here since we return a reference to PathImpl after moving impl into m_data, which keeps it alive.
    SUPPRESS_UNCOUNTED_LOCAL auto& platformPathImpl = impl.get();
    m_data = WTF::move(impl);
    return platformPathImpl;
}

PlatformPathImpl& Path::ensurePlatformPathImpl()
{
    if (auto* segment = asSingle())
        return downcast<PlatformPathImpl>(setImpl(PlatformPathImpl::create(singleElementSpan(*segment))));

    if (auto* platformPathImpl = dynamicDowncast<PlatformPathImpl>(asImpl()))
        return *platformPathImpl;

    if (RefPtr<const PathStream> stream = dynamicDowncast<PathStream>(asImpl()))
        return downcast<PlatformPathImpl>(setImpl(PlatformPathImpl::create(stream->segments())));

    ASSERT(!asImpl());
    // Generally platform path is never empty. This should only be called during Path::add() on an empty path.
    return downcast<PlatformPathImpl>(setImpl(PlatformPathImpl::create()));
}

PathImpl& Path::ensureImpl()
{
    if (auto segment = asSingle())
        return setImpl(PathStream::create(WTF::move(*segment)));

    if (auto* impl = asImpl())
        return *impl;
    ASSERT_NOT_REACHED(); // Impl is never empty.
    return setImpl(PathStream::create());
}

void Path::ensureImplForTesting()
{
    if (isEmpty())
        return;
    ensureImpl();
}

PathImpl* Path::asImpl()
{
    if (auto ref = std::get_if<DataRef<PathImpl>>(&m_data))
        return &ref->access();
    return nullptr;
}

const PathImpl* Path::asImpl() const
{
    if (auto ref = std::get_if<DataRef<PathImpl>>(&m_data))
        return ref->ptr();
    return nullptr;
}

Path Path::createNonTransient(Vector<PathSegment>&& segments)
{
    if (segments.size() <= 1)
        return Path { WTF::move(segments) };
    return Path { PathStream::create(WTF::move(segments), IsTransient::No) };
}

static FloatRoundedRect calculateEvenRoundedRect(const FloatRect& rect, const FloatSize& roundingRadii)
{
    FloatSize radius(roundingRadii);
    FloatSize halfSize = rect.size() / 2;

    // Apply the SVG corner radius constraints, per the rect section of the SVG shapes spec: if
    // one of rx,ry is negative, then the other corner radius value is used. If both values are
    // negative then rx = ry = 0. If rx is greater than half of the width of the rectangle
    // then set rx to half of the width; ry is handled similarly.

    if (radius.width() < 0)
        radius.setWidth(std::max<float>(radius.height(), 0));

    if (radius.height() < 0)
        radius.setHeight(radius.width());

    if (radius.width() > halfSize.width())
        radius.setWidth(halfSize.width());

    if (radius.height() > halfSize.height())
        radius.setHeight(halfSize.height());

    return FloatRoundedRect(rect, radius, radius, radius, radius);
}

void Path::addRoundedRect(const FloatRoundedRect& roundedRect, PathRoundedRect::Strategy strategy)
{
    if (roundedRect.isEmpty())
        return;

    if (!roundedRect.isRenderable()) {
        // If radii cannot be accommodated (e.g. due to floating-point precision
        // after constraint scaling), adjust them to fit rather than dropping them.
        auto adjustedRect = roundedRect;
        adjustedRect.adjustRadii();
        if (!adjustedRect.hasNonZeroRadii()) {
            addRect(adjustedRect.rect());
            return;
        }
        if (isEmpty())
            m_data = PathSegment(PathRoundedRect { adjustedRect, strategy });
        else
            protect(ensureImpl())->add(PathRoundedRect { adjustedRect, strategy });
        return;
    }

    if (isEmpty())
        m_data = PathSegment(PathRoundedRect { roundedRect, strategy });
    else
        protect(ensureImpl())->add(PathRoundedRect { roundedRect, strategy });
}

void Path::addRoundedRect(const FloatRect& rect, const FloatSize& roundingRadii, PathRoundedRect::Strategy strategy)
{
    if (rect.isEmpty())
        return;

    if (isEmpty())
        m_data = PathSegment(PathRoundedRect { calculateEvenRoundedRect(rect, roundingRadii), strategy });
    else
        protect(ensureImpl())->add(PathRoundedRect { calculateEvenRoundedRect(rect, roundingRadii), strategy });
}

void Path::addRoundedRect(const LayoutRoundedRect& rect)
{
    addRoundedRect(FloatRoundedRect(rect));
}

void Path::addContinuousRoundedRect(const FloatRect& rect, const float cornerRadius)
{
    if (rect.isEmpty())
        return;

    PathContinuousRoundedRect continuousRoundedRect { rect, cornerRadius, cornerRadius };
    if (isEmpty())
        m_data = PathSegment(continuousRoundedRect);
    else
        protect(ensureImpl())->add(continuousRoundedRect);
}

void Path::addContinuousRoundedRect(const FloatRect& rect, const float cornerWidth, const float cornerHeight)
{
    if (rect.isEmpty())
        return;

    PathContinuousRoundedRect continuousRoundedRect { rect, cornerWidth, cornerHeight };
    if (isEmpty())
        m_data = PathSegment(continuousRoundedRect);
    else
        protect(ensureImpl())->add(continuousRoundedRect);
}

void Path::addPath(const Path& path, const AffineTransform& transform)
{
    if (path.isEmpty() || !transform.isInvertible())
        return;

    // FIXME: This should inspect the incoming path and add just the segments if possible.
    protect(ensurePlatformPathImpl())->addPath(protect(const_cast<Path&>(path).ensurePlatformPathImpl()), transform);
}

void Path::applySegments(NOESCAPE const PathSegmentApplier& applier) const
{
    if (auto segment = asSingle())
        applier(*segment);
    else if (RefPtr impl = asImpl())
        impl->applySegments(applier);
}

void Path::applyElements(NOESCAPE const PathElementApplier& applier) const
{
    if (isEmpty())
        return;

    auto segment = asSingle();
    if (segment && segment->applyElements(applier))
        return;

    RefPtr impl = asImpl();
    if (impl && impl->applyElements(applier))
        return;

    protect(const_cast<Path&>(*this).ensurePlatformPathImpl())->applyElements(applier);
}

void Path::clear()
{
    m_data = std::monostate { };
}

void Path::translate(const FloatSize& delta)
{
    transform(AffineTransform::makeTranslation(delta));
}

void Path::transform(const AffineTransform& transform)
{
    if (transform.isIdentity() || isEmpty())
        return;

    auto segment = asSingle();
    if (segment && segment->transform(transform))
        return;

    RefPtr impl = asImpl();
    if (impl && impl->transform(transform))
        return;

    protect(ensurePlatformPathImpl())->transform(transform);
}

std::optional<PathSegment> Path::singleSegment() const
{
    if (auto segment = asSingle())
        return *segment;

    if (RefPtr impl = asImpl())
        return impl->singleSegment();

    return std::nullopt;
}

std::optional<PathDataLine> Path::singleDataLine() const
{
    if (auto segment = singleSegment()) {
        if (auto* line = std::get_if<PathDataLine>(&segment->data()))
            return *line;
    }
    return std::nullopt;
}

std::optional<PathArc> Path::pieWedgeArc() const
{
    auto* segments = segmentsIfExists();
    if (!segments || segments->size() != 3)
        return std::nullopt;

    auto* moveTo = std::get_if<PathMoveTo>(&(*segments)[0].data());
    auto* arc = std::get_if<PathArc>(&(*segments)[1].data());
    auto* lineTo = std::get_if<PathLineTo>(&(*segments)[2].data());
    if (!moveTo || !arc || !lineTo)
        return std::nullopt;

    if (moveTo->point != arc->center || lineTo->point != arc->center)
        return std::nullopt;

    return *arc;
}

bool Path::definitelySingleLine() const
{
    return !!singleDataLine();
}

PlatformPathPtr Path::platformPath() const
{
    if (isEmpty())
        return PlatformPathImpl::emptyPlatformPath();

#if USE(CG)
    return const_cast<Path&>(*this).ensurePlatformPathImpl().platformPath();
#else
    return const_cast<Path&>(*this).ensurePlatformPathImpl().platformPath();
#endif
}

const Vector<PathSegment>* Path::segmentsIfExists() const
{
    if (RefPtr impl = asImpl())
        return impl->segmentsIfExists();

    return nullptr;
}

Vector<PathSegment> Path::segments() const
{
    if (const auto* segments = segmentsIfExists())
        return *segments;

    Vector<PathSegment> segments;
    applySegments([&](const PathSegment& segment) {
        segments.append(segment);
    });

    return segments;
}

float Path::length() const
{
    PathTraversalState traversalState(PathTraversalState::Action::TotalLength);

    applyElements([&traversalState](const PathElement& element) {
        traversalState.processPathElement(element);
    });

    return traversalState.totalLength();
}

bool Path::isClosed() const
{
    if (auto segment = asSingle())
        return segment->closesSubpath();

    if (RefPtr impl = asImpl())
        return impl->isClosed();

    return false;
}

PathTraversalState Path::traversalStateAtLength(float length) const
{
    PathTraversalState traversalState(PathTraversalState::Action::VectorAtLength, length);

    applyElements([&traversalState](const PathElement& element) {
        traversalState.processPathElement(element);
    });

    return traversalState;
}

FloatPoint Path::pointAtLength(float length) const
{
    return traversalStateAtLength(length).current();
}

PathArcLengthMapper Path::arcLengthMapper() const
{
    PathArcLengthMapper mapper;
    applyElements([&mapper](const PathElement& element) {
        mapper.appendPathElement(element);
    });
    return mapper;
}

bool Path::contains(const FloatPoint& point, WindRule rule) const
{
    if (isEmpty())
        return false;

    return protect(const_cast<Path&>(*this).ensurePlatformPathImpl())->contains(point, rule);
}

bool Path::strokeContains(const FloatPoint& point, NOESCAPE const Function<void(GraphicsContext&)>& strokeStyleApplier) const
{
    ASSERT(strokeStyleApplier);

    if (isEmpty())
        return false;

    return protect(const_cast<Path&>(*this).ensurePlatformPathImpl())->strokeContains(point, strokeStyleApplier);
}

bool Path::hasSubpaths() const
{
    if (auto* segment = asSingle())
        return PathStream::computeHasSubpaths(singleElementSpan(*segment));

    if (RefPtr impl = asImpl())
        return impl->hasSubpaths();

    return false;
}

FloatRect Path::fastBoundingRect() const
{
    if (auto* segment = asSingle())
        return segment->fastBoundingRect();

    SUPPRESS_UNCOUNTED_LOCAL if (auto* impl = asImpl())
        return impl->fastBoundingRect();

    return { };
}

FloatRect Path::boundingRect() const
{
    if (auto* segment = asSingle())
        return PathStream::computeBoundingRect(singleElementSpan(*segment));

    if (RefPtr impl = asImpl())
        return impl->boundingRect();

    return { };
}

FloatRect Path::strokeBoundingRect(NOESCAPE const Function<void(GraphicsContext&)>& strokeStyleApplier) const
{
    if (isEmpty())
        return { };

#if USE(CG)
    // Unlike ensurePlatformPathImpl(), this keeps the segments used by display lists and GPU process.
    return PathCG::strokeBoundingRect(*this, strokeStyleApplier);
#else
    return protect(const_cast<Path&>(*this).ensurePlatformPathImpl())->strokeBoundingRect(strokeStyleApplier);
#endif
}

std::optional<Path> Path::strokeOutline(NOESCAPE const Function<void(GraphicsContext&)>& strokeStyleApplier) const
{
    ASSERT(strokeStyleApplier);

    if (isEmpty())
        return Path { };

#if USE(CG)
    // Unlike ensurePlatformPathImpl(), this keeps the segments used by display lists and GPU process.
    return PathCG::strokeOutline(*this, strokeStyleApplier);
#elif USE(SKIA)
    return protect(const_cast<Path&>(*this).ensurePlatformPathImpl())->strokeOutline(strokeStyleApplier);
#else
    UNUSED_PARAM(strokeStyleApplier);
    return std::nullopt;
#endif
}

std::optional<Path> Path::combinedWith(const Path& other, PathBooleanOperation operation) const
{
#if USE(CG)
    return PathCG::combine(*this, other, operation);
#elif USE(SKIA)
    return protect(const_cast<Path&>(*this).ensurePlatformPathImpl())->combine(protect(const_cast<Path&>(other).ensurePlatformPathImpl()), operation);
#else
    UNUSED_PARAM(other);
    UNUSED_PARAM(operation);
    return std::nullopt;
#endif
}

TextStream& operator<<(TextStream& ts, const Path& path)
{
    bool isFirst = true;
    path.applySegments([&ts, &isFirst](const PathSegment& segment) {
        if (!isFirst)
            ts << ", "_s;
        else
            isFirst = false;
        ts << segment;
    });
    return ts;
}

} // namespace WebCore
