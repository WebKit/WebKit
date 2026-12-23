/*
 * Copyright (C) 2016-2023 Apple Inc. All rights reserved.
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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CSSPropertyParserConsumer+Shapes.h"

#include "CSSBasicShapeValue.h"
#include "CSSKeywordValueInlines.h"
#include "CSSParserTokenRange.h"
#include "CSSPathValue.h"
#include "CSSPrimitiveValue.h"
#include "CSSPropertyParserConsumer+AngleDefinitions.h"
#include "CSSPropertyParserConsumer+Background.h"
#include "CSSPropertyParserConsumer+Ident.h"
#include "CSSPropertyParserConsumer+Image.h"
#include "CSSPropertyParserConsumer+LengthPercentageDefinitions.h"
#include "CSSPropertyParserConsumer+MetaConsumer.h"
#include "CSSPropertyParserConsumer+Position.h"
#include "CSSPropertyParserConsumer+Primitives.h"
#include "CSSPropertyParserConsumer+URL.h"
#include "CSSPropertyParserState.h"
#include "CSSPropertyParsing.h"
#include "CSSValueKeywords.h"
#include "CSSValueList.h"
#include <array>
#include <wtf/SortedArrayMap.h>

namespace WebCore::CSSPropertyParserHelpers {

using namespace CSS::Literals;

template<CSSValueID Name, typename T> CSS::BasicShape toBasicShape(T&& parameters)
{
    return CSS::BasicShape { FunctionNotation<Name, T> { WTF::move(parameters) } };
}

template<CSSValueID Name, typename T> std::optional<CSS::BasicShape> toBasicShape(std::optional<T>&& parameters)
{
    if (!parameters)
        return { };
    return toBasicShape<Name>(WTF::move(*parameters));
}

template<CSSValueID Name, typename T> CSS::BasicShapeRect toBasicShapeRect(T&& parameters)
{
    return CSS::BasicShapeRect { FunctionNotation<Name, T> { WTF::move(parameters) } };
}

template<CSSValueID Name, typename T> std::optional<CSS::BasicShapeRect> toBasicShapeRect(std::optional<T>&& parameters)
{
    if (!parameters)
        return { };
    return toBasicShapeRect<Name>(WTF::move(*parameters));
}

static std::optional<CSS::FillRule> peekFillRule(CSSParserTokenRange& range)
{
    // <'fill-rule'> = nonzero | evenodd
    // https://svgwg.org/svg2-draft/painting.html#FillRuleProperty

    static constexpr SortedArrayMap fillRuleMap { WTF::toArray<std::pair<CSSValueID, CSS::FillRule>>({
        { CSSValueID::Nonzero, CSS::FillRule { CSS::Keyword::Nonzero { } } },
        { CSSValueID::Evenodd, CSS::FillRule { CSS::Keyword::Evenodd { } } },
    }) };

    return peekIdentUsingMapping(range, fillRuleMap);
}

static std::optional<CSS::FillRule> consumeFillRule(CSSParserTokenRange& range)
{
    auto result = peekFillRule(range);
    if (result)
        range.consumeIncludingWhitespace();
    return result;
}

template<typename Container> static std::optional<Container> consumePair(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    auto rangeCopy = range;

    auto p1 = MetaConsumer<typename Container::value_type>::consume(rangeCopy, state);
    if (!p1)
        return { };
    auto p2 = MetaConsumer<typename Container::value_type>::consume(rangeCopy, state);
    if (!p2)
        return { };

    range = rangeCopy;
    return Container { WTF::move(*p1), WTF::move(*p2) };
}

std::optional<CSS::CoordinatePair> consumeCoordinatePair(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <coordinate-pair> = <length-percentage>{2}
    // https://drafts.csswg.org/css-shapes-2/#typedef-shape-coordinate-pair

    return consumePair<CSS::CoordinatePair>(range, state);
}

static std::optional<CSS::RelativeControlPoint> consumeRelativeControlPoint(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <relative-control-point> = [<coordinate-pair> [from [start | end | origin]]?]
    // Specified https://github.com/w3c/csswg-drafts/issues/10649#issuecomment-2412816773

    using Anchor = CSS::RelativeControlPoint::Anchor;

    static constexpr SortedArrayMap anchorMap { WTF::toArray<std::pair<CSSValueID, Anchor>>({
        { CSSValueID::Start, Anchor { CSS::Keyword::Start { } } },
        { CSSValueID::End, Anchor { CSS::Keyword::End { } } },
        { CSSValueID::Origin, Anchor { CSS::Keyword::Origin { } } },
    }) };

    auto rangeCopy = range;

    auto offset = consumeCoordinatePair(rangeCopy, state);
    if (!offset)
        return { };

    std::optional<Anchor> anchor;
    if (consumeIdent<CSSValueID::From>(rangeCopy)) {
        anchor = consumeIdentUsingMapping(rangeCopy, anchorMap);
        if (!anchor)
            return { };
    }

    range = rangeCopy;

    return CSS::RelativeControlPoint {
        .offset = WTF::move(*offset),
        .anchor = WTF::move(anchor)
    };
}

static std::optional<CSS::AbsoluteControlPoint> consumeAbsoluteControlPoint(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <to-control-point> = [<position> | <relative-control-point>]
    // Specified https://github.com/w3c/csswg-drafts/issues/10649#issuecomment-2412816773

    // FIXME: [<length-percentage> <length-percentage>] is valid for both <position> and <relative-control-point>.
    // We currently try <relative-control-point> first, but this ambiguity should probably be explicitly resolved in the spec.

    if (auto relativeControlPoint = consumeRelativeControlPoint(range, state)) {
        return CSS::AbsoluteControlPoint {
            .offset = CSS::Position {
                CSS::TwoComponentPositionHorizontalVertical {
                    { relativeControlPoint->offset.x() },
                    { relativeControlPoint->offset.y() }
                }
            },
            .anchor = relativeControlPoint->anchor
        };
    }
    if (auto position = consumePositionUnresolved(range, state)) {
        return CSS::AbsoluteControlPoint {
            .offset = WTF::move(*position),
            .anchor = std::nullopt
        };
    }
    return { };
}

static CSS::Circle::RadialSize consumeCircleRadialSize(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // NOTE: For circle(), it uses a modified <radial-size> as the two `length-percentage` values are invalid as expressed in the text.
    // <radial-size>    = <radial-extent> | <length [0,∞]>
    // <radial-extent>  = closest-corner | closest-side | farthest-corner | farthest-side
    // Default to `farthest-corner` if no radial-size is provided.
    // https://drafts.csswg.org/css-images-3/#typedef-radial-size

    // FIXME: The above text is what the spec says, but the current implementation uses the following grammar:
    // <radial-size>    = <radial-extent> | <length-percentage [0,∞]>
    // <radial-extent>  = closest-corner | closest-side | farthest-corner | farthest-side
    // Default to `closest-side` if no radial-size is provided.

    static constexpr SortedArrayMap extentMap { WTF::toArray<std::pair<CSSValueID, CSS::Circle::Extent>>({
        { CSSValueID::ClosestSide, CSS::Circle::Extent { CSS::Keyword::ClosestSide { } } },
        { CSSValueID::ClosestCorner, CSS::Circle::Extent { CSS::Keyword::ClosestCorner { } } },
        { CSSValueID::FarthestSide, CSS::Circle::Extent { CSS::Keyword::FarthestSide { } } },
        { CSSValueID::FarthestCorner, CSS::Circle::Extent { CSS::Keyword::FarthestCorner { } } },
    }) };

    // Default to `closest-side` if no radial-size is provided.
    // FIXME: The spec says that `farthest-corner` should be the default, but this does not match the tests.
    auto defaultValue = [] {
        return CSS::Circle::RadialSize { CSS::Circle::Extent { CSS::Keyword::ClosestSide { } } };
    };

    if (range.peek().type() == IdentToken) {
        if (auto extent = consumeIdentUsingMapping(range, extentMap))
            return *extent;
        return defaultValue();
    }

    auto length = MetaConsumer<CSS::LengthPercentage<CSS::Nonnegative>>::consume(range, state);
    if (!length)
        return defaultValue();

    return CSS::Circle::RadialSize { *length };
}

static std::optional<CSS::Circle> consumeBasicShapeCircleFunctionParameters(CSSParserTokenRange& args, CSS::PropertyParserState& state)
{
    // <circle()> = circle( <radial-size>? [ at <position> ]? )
    // https://drafts.csswg.org/css-shapes/#funcdef-basic-shape-circle

    auto radius = consumeCircleRadialSize(args, state);

    std::optional<CSS::Position> position;
    if (consumeIdent<CSSValueID::At>(args)) {
        position = consumePositionUnresolved(args, state);
        if (!position)
            return { };
    }

    return CSS::Circle {
        .radius = WTF::move(radius),
        .position = WTF::move(position)
    };
}

static std::optional<CSS::Ellipse::RadialSize> consumeEllipseRadialSize(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <radial-size>    = <radial-extent> | <length [0,∞]> | <length-percentage [0,∞]>{2}
    // <radial-extent>  = closest-corner | closest-side | farthest-corner | farthest-side
    // Default to `farthest-corner` if no radial-size is provided.
    // https://drafts.csswg.org/css-images-3/#typedef-radial-size

    // FIXME: The above text is what the spec says, but the current implementation uses the following grammar:
    // <radial-size>    = <radial-extent> | <length-percentage [0,∞]>
    // <radial-extent>  = closest-corner | closest-side | farthest-corner | farthest-side
    // Default to `closest-side` if no radial-size is provided.

    static constexpr SortedArrayMap extentMap { WTF::toArray<std::pair<CSSValueID, CSS::Ellipse::Extent>>({
        { CSSValueID::ClosestSide, CSS::Ellipse::Extent { CSS::Keyword::ClosestSide { } } },
        { CSSValueID::ClosestCorner, CSS::Ellipse::Extent { CSS::Keyword::ClosestCorner { } } },
        { CSSValueID::FarthestSide, CSS::Ellipse::Extent { CSS::Keyword::FarthestSide { } } },
        { CSSValueID::FarthestCorner, CSS::Ellipse::Extent { CSS::Keyword::FarthestCorner { } } },
    }) };

    if (range.peek().type() == IdentToken) {
        if (auto extent = consumeIdentUsingMapping(range, extentMap))
            return CSS::Ellipse::RadialSize { *extent };
        return std::nullopt;
    }

    auto length = MetaConsumer<CSS::LengthPercentage<CSS::Nonnegative>>::consume(range, state);
    if (!length)
        return std::nullopt;

    return CSS::Ellipse::RadialSize { *length };
}

static std::optional<CSS::Ellipse> consumeBasicShapeEllipseFunctionParameters(CSSParserTokenRange& args, CSS::PropertyParserState& state)
{
    // <ellipse()>      = ellipse( <radial-size>? [ at <position> ]? )
    // <radial-size>    = <radial-extent> | <length [0,∞]> | <length-percentage [0,∞]>{2}
    // <radial-extent>  = closest-corner | closest-side | farthest-corner | farthest-side
    // Default to `farthest-corner` if no radial-size is provided.
    // https://drafts.csswg.org/css-shapes/#funcdef-basic-shape-ellipse

    // FIXME: The above text is what the spec says, but the current implementation uses the following grammar:
    // <ellipse()>      = ellipse( [<shape-radius>{2}]? [at <position>]? )
    // <radial-size>    = <radial-extent> | <length-percentage [0,∞]>
    // <radial-extent>  = closest-corner | closest-side | farthest-corner | farthest-side
    // Default to `closest-side closest-side` if no radial-size is provided.

    auto consumeRadialSizePair = [&] -> std::optional<SpaceSeparatedPair<CSS::Ellipse::RadialSize>> {
        if (auto radiusX = consumeEllipseRadialSize(args, state)) {
            auto radiusY = consumeEllipseRadialSize(args, state);
            if (!radiusY)
                return std::nullopt;
            return SpaceSeparatedPair<CSS::Ellipse::RadialSize> { WTF::move(*radiusX), WTF::move(*radiusY) };
        }

        return SpaceSeparatedPair<CSS::Ellipse::RadialSize> {
            CSS::Ellipse::RadialSize { CSS::Ellipse::Extent { CSS::Keyword::ClosestSide { } } },
            CSS::Ellipse::RadialSize { CSS::Ellipse::Extent { CSS::Keyword::ClosestSide { } } }
        };
    };
    auto radii = consumeRadialSizePair();
    if (!radii)
        return std::nullopt;

    std::optional<CSS::Position> position;
    if (consumeIdent<CSSValueID::At>(args)) {
        position = consumePositionUnresolved(args, state);
        if (!position)
            return { };
    }

    return CSS::Ellipse {
        .radii = WTF::move(*radii),
        .position = WTF::move(position)
    };
}

static std::optional<CSS::Polygon> consumeBasicShapePolygonFunctionParameters(CSSParserTokenRange& args, CSS::PropertyParserState& state)
{
    // <polygon()> = polygon( <'fill-rule'>? [ round <length> ]? , [<length-percentage> <length-percentage>]# )
    // https://drafts.csswg.org/css-shapes/#funcdef-basic-shape-polygon

    // FIXME: The above text is what the spec says, but the current implementation does not support the "round" clause.

    auto fillRule = consumeFillRule(args);

    // FIXME: Consume optional `round` clause here.

    if (fillRule) {
        if (!consumeCommaIncludingWhitespace(args))
            return { };
    }

    CSS::Polygon::Vertices::Container vertices;
    do {
        auto vertex = consumePair<CSS::Polygon::Vertex>(args, state);
        if (!vertex)
            return { };
        vertices.append(WTF::move(*vertex));
    } while (consumeCommaIncludingWhitespace(args));

    return CSS::Polygon {
        .fillRule = WTF::move(fillRule),
        .vertices = { WTF::move(vertices) }
    };
}

static std::optional<CSS::Path> consumeBasicShapePathFunctionParameters(CSSParserTokenRange& args, CSS::PropertyParserState&, OptionSet<BasicShapeParsingOptions> options)
{
    // <path()> = path( <'fill-rule'>? , <string> )
    // https://drafts.csswg.org/css-shapes/#funcdef-basic-shape-path

    if (options.contains(BasicShapeParsingOptions::RejectPathFunction))
        return { };

    auto fillRule = peekFillRule(args);
    if (fillRule) {
        if (options.contains(BasicShapeParsingOptions::RejectPathFunctionFillRule))
            return { };

        args.consumeIncludingWhitespace();
        if (!consumeCommaIncludingWhitespace(args))
            return { };
    }

    if (args.peek().type() != StringToken)
        return { };

    SVGPathByteStream byteStream;
    if (!buildSVGPathByteStreamFromString(args.consumeIncludingWhitespace().value(), byteStream, UnalteredParsing) || byteStream.isEmpty())
        return { };

    return CSS::Path {
        .fillRule = WTF::move(fillRule),
        .data = { .byteStream = WTF::move(byteStream) }
    };
}

static std::optional<CSS::CommandAffinity> consumeShapeCommandAffinity(CSSParserTokenRange& range, CSS::PropertyParserState&)
{
    // <by-to> = by | to
    // https://drafts.csswg.org/css-shapes-2/#typedef-shape-by-to

    static constexpr SortedArrayMap affinityMap { WTF::toArray<std::pair<CSSValueID, CSS::CommandAffinity>>({
        { CSSValueID::To, CSS::CommandAffinity { CSS::Keyword::To { } } },
        { CSSValueID::By, CSS::CommandAffinity { CSS::Keyword::By { } } },
    }) };

    return consumeIdentUsingMapping(range, affinityMap);
}

static std::optional<CSS::MoveCommand> consumeShapeMoveCommand(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <move-command> = move [to <position>] | [by <coordinate-pair>]
    // https://drafts.csswg.org/css-shapes-2/#typedef-shape-move-command
    // Modified by https://github.com/w3c/csswg-drafts/issues/10649#issuecomment-2412816773

    auto affinity = consumeShapeCommandAffinity(range, state);
    if (!affinity)
        return { };

    return WTF::switchOn(*affinity,
        [&](CSS::Keyword::To) -> std::optional<CSS::MoveCommand> {
            auto position = consumePositionUnresolved(range, state);
            if (!position)
                return std::nullopt;
            return CSS::MoveCommand {
                .toBy = CSS::MoveCommand::To { .offset = WTF::move(*position) }
            };
        },
        [&](CSS::Keyword::By) -> std::optional<CSS::MoveCommand> {
            auto coordinatePair = consumeCoordinatePair(range, state);
            if (!coordinatePair)
                return std::nullopt;
            return CSS::MoveCommand {
                .toBy = CSS::MoveCommand::By { .offset = WTF::move(*coordinatePair) }
            };
        }
    );
}

static std::optional<CSS::LineCommand> consumeShapeLineCommand(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <line-command> = line [to <position>] | [by <coordinate-pair>]
    // https://drafts.csswg.org/css-shapes-2/#typedef-shape-line-command
    // Modified by https://github.com/w3c/csswg-drafts/issues/10649#issuecomment-2412816773

    auto affinity = consumeShapeCommandAffinity(range, state);
    if (!affinity)
        return { };

    return WTF::switchOn(*affinity,
        [&](CSS::Keyword::To) -> std::optional<CSS::LineCommand> {
            auto position = consumePositionUnresolved(range, state);
            if (!position)
                return { };
            return CSS::LineCommand {
                .toBy = CSS::LineCommand::To { .offset = WTF::move(*position) }
            };
        },
        [&](CSS::Keyword::By) -> std::optional<CSS::LineCommand> {
            auto coordinatePair = consumeCoordinatePair(range, state);
            if (!coordinatePair)
                return { };
            return CSS::LineCommand {
                .toBy = CSS::LineCommand::By { .offset = WTF::move(*coordinatePair) }
            };
        }
    );
}

static std::optional<CSS::HLineCommand> consumeShapeHLineCommand(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <horizontal-line-command> = hline [ to [ <length-percentage> | left | center | right | x-start | x-end ] | by <length-percentage> ]
    // https://drafts.csswg.org/css-shapes-2/#typedef-shape-hv-line-command
    // Modified by https://github.com/w3c/csswg-drafts/issues/10649#issuecomment-2426552611
    auto affinity = consumeShapeCommandAffinity(range, state);
    if (!affinity)
        return { };

    return WTF::switchOn(*affinity,
        [&](CSS::Keyword::To) -> std::optional<CSS::HLineCommand> {
            auto offset = consumeTwoComponentPositionHorizontalUnresolved(range, state);
            if (!offset)
                return { };
            return CSS::HLineCommand {
                .toBy = CSS::HLineCommand::To { .offset = WTF::move(*offset) }
            };
        },
        [&](CSS::Keyword::By) -> std::optional<CSS::HLineCommand> {
            auto offset = MetaConsumer<CSS::LengthPercentage<>>::consume(range, state);
            if (!offset)
                return { };
            return CSS::HLineCommand {
                .toBy = CSS::HLineCommand::By { .offset = WTF::move(*offset) }
            };
        }
    );
}

static std::optional<CSS::VLineCommand> consumeShapeVLineCommand(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <hv-line-command> = [... | vline] <by-to> <length-percentage>
    // https://drafts.csswg.org/css-shapes-2/#typedef-shape-hv-line-command

    auto affinity = consumeShapeCommandAffinity(range, state);
    if (!affinity)
        return { };

    return WTF::switchOn(*affinity,
        [&](CSS::Keyword::To) -> std::optional<CSS::VLineCommand> {
            auto offset = consumeTwoComponentPositionVerticalUnresolved(range, state);
            if (!offset)
                return { };
            return CSS::VLineCommand {
                .toBy = CSS::VLineCommand::To { .offset = WTF::move(*offset) }
            };
        },
        [&](CSS::Keyword::By) -> std::optional<CSS::VLineCommand> {
            auto offset = MetaConsumer<CSS::LengthPercentage<>>::consume(range, state);
            if (!offset)
                return { };
            return CSS::VLineCommand {
                .toBy = CSS::VLineCommand::By { .offset = WTF::move(*offset) }
            };
        }
    );
}

static std::optional<CSS::CurveCommand> consumeShapeCurveCommand(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <curve-command> = curve [to <position> with <to-control-point> [/ <to-control-point>]?]
    //                       | [by <coordinate-pair> with <relative-control-point> [/ <relative-control-point>]?]
    // https://drafts.csswg.org/css-shapes-2/#typedef-shape-curve-command
    // Modified by https://github.com/w3c/csswg-drafts/issues/10649#issuecomment-2412816773

    auto affinity = consumeShapeCommandAffinity(range, state);
    if (!affinity)
        return { };

    return WTF::switchOn(*affinity,
        [&](CSS::Keyword::To) -> std::optional<CSS::CurveCommand> {
            auto position = consumePositionUnresolved(range, state);
            if (!position)
                return { };

            if (!consumeIdent<CSSValueID::With>(range))
                return { };

            auto controlPoint1 = consumeAbsoluteControlPoint(range, state);
            if (!controlPoint1)
                return { };

            if (consumeSlashIncludingWhitespace(range)) {
                auto controlPoint2 = consumeAbsoluteControlPoint(range, state);
                if (!controlPoint2)
                    return { };

                return CSS::CurveCommand {
                    .toBy = CSS::CurveCommand::To {
                        .offset = WTF::move(*position),
                        .controlPoint1 = WTF::move(*controlPoint1),
                        .controlPoint2 = WTF::move(*controlPoint2)
                    }
                };
            } else {
                return CSS::CurveCommand {
                    .toBy = CSS::CurveCommand::To {
                        .offset = WTF::move(*position),
                        .controlPoint1 = WTF::move(*controlPoint1),
                        .controlPoint2 = std::nullopt
                    }
                };
            }
        },
        [&](CSS::Keyword::By) -> std::optional<CSS::CurveCommand> {
            auto coordinatePair = consumeCoordinatePair(range, state);
            if (!coordinatePair)
                return { };

            if (!consumeIdent<CSSValueID::With>(range))
                return { };

            auto controlPoint1 = consumeRelativeControlPoint(range, state);
            if (!controlPoint1)
                return { };

            if (consumeSlashIncludingWhitespace(range)) {
                auto controlPoint2 = consumeRelativeControlPoint(range, state);
                if (!controlPoint2)
                    return { };

                return CSS::CurveCommand {
                    .toBy = CSS::CurveCommand::By {
                        .offset = WTF::move(*coordinatePair),
                        .controlPoint1 = WTF::move(*controlPoint1),
                        .controlPoint2 = WTF::move(*controlPoint2)
                    }
                };
            } else {
                return CSS::CurveCommand {
                    .toBy = CSS::CurveCommand::By {
                        .offset = WTF::move(*coordinatePair),
                        .controlPoint1 = WTF::move(*controlPoint1),
                        .controlPoint2 = std::nullopt
                    }
                };
            }
        }
    );
}

static std::optional<CSS::SmoothCommand> consumeShapeSmoothCommand(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <smooth-command> = smooth [to <position> [with <to-control-point>]?]
    //                         | [by <coordinate-pair> [with <relative-control-point>]?]
    // https://drafts.csswg.org/css-shapes-2/#typedef-shape-smooth-command
    // Modified by https://github.com/w3c/csswg-drafts/issues/10649#issuecomment-2412816773

    auto affinity = consumeShapeCommandAffinity(range, state);
    if (!affinity)
        return { };

    return WTF::switchOn(*affinity,
        [&](CSS::Keyword::To) -> std::optional<CSS::SmoothCommand> {
            auto position = consumePositionUnresolved(range, state);
            if (!position)
                return { };

            if (consumeIdent<CSSValueID::With>(range)) {
                auto controlPoint = consumeAbsoluteControlPoint(range, state);
                if (!controlPoint)
                    return { };

                return CSS::SmoothCommand {
                    .toBy = CSS::SmoothCommand::To {
                        .offset = WTF::move(*position),
                        .controlPoint = WTF::move(*controlPoint),
                    }
                };
            } else {
                return CSS::SmoothCommand {
                    .toBy = CSS::SmoothCommand::To {
                        .offset = WTF::move(*position),
                        .controlPoint = std::nullopt
                    }
                };
            }
        },
        [&](CSS::Keyword::By) -> std::optional<CSS::SmoothCommand> {
            auto coordinatePair = consumeCoordinatePair(range, state);
            if (!coordinatePair)
                return { };

            if (consumeIdent<CSSValueID::With>(range)) {
                auto controlPoint = consumeRelativeControlPoint(range, state);
                if (!controlPoint)
                    return { };

                return CSS::SmoothCommand {
                    .toBy = CSS::SmoothCommand::By {
                        .offset = WTF::move(*coordinatePair),
                        .controlPoint = WTF::move(*controlPoint),
                    }
                };
            } else {
                return CSS::SmoothCommand {
                    .toBy = CSS::SmoothCommand::By {
                        .offset = WTF::move(*coordinatePair),
                        .controlPoint = std::nullopt
                    }
                };
            }
        }
    );
}

static std::optional<CSS::ArcCommand> consumeShapeArcCommand(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <arc-command> = arc [to <position>] | [by <coordinate-pair>] of <length-percentage>{1,2} [<arc-sweep>? || <arc-size>? || [rotate <angle>]?]
    // https://drafts.csswg.org/css-shapes-2/#typedef-shape-arc-command
    // Modified by https://github.com/w3c/csswg-drafts/issues/10649#issuecomment-2412816773

    auto affinity = consumeShapeCommandAffinity(range, state);
    if (!affinity)
        return { };

    using ToBy = Variant<CSS::ArcCommand::To, CSS::ArcCommand::By>;
    auto toBy = WTF::switchOn(*affinity,
        [&](CSS::Keyword::To) -> std::optional<ToBy> {
            auto position = consumePositionUnresolved(range, state);
            if (!position)
                return { };
            return ToBy { CSS::ArcCommand::To { WTF::move(*position) } };
        },
        [&](CSS::Keyword::By) -> std::optional<ToBy> {
            auto coordinatePair = consumeCoordinatePair(range, state);
            if (!coordinatePair)
                return { };
            return ToBy { CSS::ArcCommand::By { WTF::move(*coordinatePair) } };
        }
    );
    if (!toBy)
        return { };

    if (!consumeIdent<CSSValueID::Of>(range))
        return { };

    auto length1 = MetaConsumer<CSS::LengthPercentage<>>::consume(range, state);
    if (!length1)
        return { };
    auto length2 = MetaConsumer<CSS::LengthPercentage<>>::consume(range, state);
    if (!length2)
        length2 = length1; // Copy `length1` to `length2` if there is only one length consumed.

    std::optional<CSS::ArcSweep> arcSweep;
    std::optional<CSS::ArcSize> arcSize;
    std::optional<CSS::Angle<>> angle;

    auto atEndOfCommand = [&] {
        return range.atEnd() || range.peek().type() == CommaToken;
    };

    while (!atEndOfCommand()) {
        auto ident = consumeIdent<CSSValueID::Cw, CSSValueID::Ccw, CSSValueID::Large, CSSValueID::Small, CSSValueID::Rotate>(range);
        if (!ident)
            return { };

        switch (ident->valueID()) {
        case CSSValueID::Cw:
            if (arcSweep)
                return { };
            arcSweep = CSS::Keyword::Cw { };
            break;
        case CSSValueID::Ccw:
            if (arcSweep)
                return { };
            arcSweep = CSS::Keyword::Ccw { };
            break;

        case CSSValueID::Large:
            if (arcSize)
                return { };
            arcSize = CSS::Keyword::Large { };
            break;

        case CSSValueID::Small:
            if (arcSize)
                return { };
            arcSize = CSS::Keyword::Small { };
            break;

        case CSSValueID::Rotate:
            if (angle)
                return { };

            angle = MetaConsumer<CSS::Angle<>>::consume(range, state);
            if (!angle)
                return { };
            break;

        default:
            break;
        }
    }

    return CSS::ArcCommand {
        .toBy = WTF::move(*toBy),
        .size = { WTF::move(*length1), WTF::move(*length2) },
        .arcSweep = arcSweep.value_or(CSS::ArcSweep { CSS::Keyword::Ccw { } }),
        .arcSize = arcSize.value_or(CSS::ArcSize { CSS::Keyword::Small { } }),
        .rotation = angle.value_or(0_css_deg)
    };
}

static std::optional<CSS::ShapeCommand> consumeShapeCommand(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    if (range.peek().type() != IdentToken)
        return { };

    auto id = range.consumeIncludingWhitespace().id();
    switch (id) {
    case CSSValueID::Move:
        if (auto command = consumeShapeMoveCommand(range, state))
            return CSS::ShapeCommand { WTF::move(*command) };
        break;

    case CSSValueID::Line:
        if (auto command = consumeShapeLineCommand(range, state))
            return CSS::ShapeCommand { WTF::move(*command) };
        break;

    case CSSValueID::Hline:
        if (auto command = consumeShapeHLineCommand(range, state))
            return CSS::ShapeCommand { WTF::move(*command) };
        break;

    case CSSValueID::Vline:
        if (auto command = consumeShapeVLineCommand(range, state))
            return CSS::ShapeCommand { WTF::move(*command) };
        break;

    case CSSValueID::Curve:
        if (auto command = consumeShapeCurveCommand(range, state))
            return CSS::ShapeCommand { WTF::move(*command) };
        break;

    case CSSValueID::Smooth:
        if (auto command = consumeShapeSmoothCommand(range, state))
            return CSS::ShapeCommand { WTF::move(*command) };
        break;

    case CSSValueID::Arc:
        if (auto command = consumeShapeArcCommand(range, state))
            return CSS::ShapeCommand { WTF::move(*command) };
        break;

    case CSSValueID::Close:
        return CSS::ShapeCommand { CSS::CloseCommand { } };

    default:
        break;
    }

    return { };
}

static std::optional<CSS::Shape> consumeBasicShapeShapeFunctionParameters(CSSParserTokenRange& args, CSS::PropertyParserState& state, OptionSet<BasicShapeParsingOptions> options)
{
    // shape() = shape( <'fill-rule'>? from <coordinate-pair>, <shape-command># )
    // https://drafts.csswg.org/css-shapes-2/#shape-function

    if (options.contains(BasicShapeParsingOptions::RejectShapeFunction))
        return { };

    auto fillRule = consumeFillRule(args);

    if (!consumeIdent<CSSValueID::From>(args))
        return { };

    // FIXME: The spec says this should be a <coordinate-pair>, but the tests and some comments indicate it has changed to position.
    auto startingPoint = consumePositionUnresolved(args, state);
    if (!startingPoint)
        return { };

    if (!consumeCommaIncludingWhitespace(args))
        return { };

    CSS::Shape::Commands::Container commands;
    do {
        auto command = consumeShapeCommand(args, state);
        if (!command)
            return { };

        commands.append(WTF::move(*command));
    } while (consumeCommaIncludingWhitespace(args));

    return CSS::Shape {
        .fillRule = WTF::move(fillRule),
        .startingPoint = WTF::move(*startingPoint),
        .commands = { WTF::move(commands) }
    };
}

// MARK: - <rect()>

static std::optional<CSS::Rect::Edge> consumeBasicShapeRectEdge(CSSParserTokenRange& args, CSS::PropertyParserState& state)
{
    // <rect-edge> = [ <length-percentage> | auto ]

    if (args.peek().type() == IdentToken) {
        if (args.peek().id() == CSSValueID::Auto) {
            args.consumeIncludingWhitespace();
            return { CSS::Keyword::Auto { } };
        }
        return { };
    }

    if (auto edge = MetaConsumer<CSS::LengthPercentage<>>::consume(args, state))
        return { WTF::move(*edge) };

    return { };
}

static std::optional<SpaceSeparatedRectEdges<CSS::Rect::Edge>> consumeBasicShapeRectEdges(CSSParserTokenRange& args, CSS::PropertyParserState& state)
{
    // <rect-edges> = <rect-edge>{4}

    auto top = consumeBasicShapeRectEdge(args, state);
    if (!top)
        return { };
    auto right = consumeBasicShapeRectEdge(args, state);
    if (!right)
        return { };
    auto bottom = consumeBasicShapeRectEdge(args, state);
    if (!bottom)
        return { };
    auto left = consumeBasicShapeRectEdge(args, state);
    if (!left)
        return { };
    return SpaceSeparatedRectEdges<CSS::Rect::Edge> { WTF::move(*top), WTF::move(*right), WTF::move(*bottom), WTF::move(*left) };
}

static std::optional<CSS::Rect> consumeBasicShapeRectFunctionParameters(CSSParserTokenRange& args, CSS::PropertyParserState& state)
{
    // <rect()> = rect( [ <length-percentage> | auto ]{4} [ round <'border-radius'> ]? )
    // https://drafts.csswg.org/css-shapes-1/#funcdef-basic-shape-rect

    auto edges = consumeBasicShapeRectEdges(args, state);
    if (!edges)
        return { };

    std::optional<CSS::BorderRadius> radii;
    if (consumeIdent<CSSValueID::Round>(args)) {
        radii = consumeUnresolvedBorderRadius(args, state);
        if (!radii)
            return { };
    }

    return CSS::Rect {
        .edges = WTF::move(*edges),
        .radii = radii.value_or(CSS::BorderRadius::defaultValue())
    };
}

// MARK: - <xywh()>

static std::optional<CSS::Xywh> consumeBasicShapeXywhFunctionParameters(CSSParserTokenRange& args, CSS::PropertyParserState& state)
{
    // <xywh()> = xywh( <length-percentage>{2} <length-percentage [0,∞]>{2} [ round <'border-radius'> ]? )
    // https://drafts.csswg.org/css-shapes-1/#funcdef-basic-shape-xywh

    auto location = consumePair<CSS::Xywh::Location>(args, state);
    if (!location)
        return { };
    auto size = consumePair<CSS::Xywh::Size>(args, state);
    if (!size)
        return { };

    std::optional<CSS::BorderRadius> radii;
    if (consumeIdent<CSSValueID::Round>(args)) {
        radii = consumeUnresolvedBorderRadius(args, state);
        if (!radii)
            return { };
    }

    return CSS::Xywh {
        .location = WTF::move(*location),
        .size = WTF::move(*size),
        .radii = radii.value_or(CSS::BorderRadius::defaultValue())
    };
}

// MARK: - <inset()>

static std::optional<CSS::Inset::Insets> consumeBasicShapeInsetInsets(CSSParserTokenRange& args, CSS::PropertyParserState& state)
{
    // <insets> = <length-percentage>{1,4}

    auto inset1 = MetaConsumer<CSS::LengthPercentage<>>::consume(args, state);
    if (!inset1)
        return { };

    auto inset2 = MetaConsumer<CSS::LengthPercentage<>>::consume(args, state);
    if (!inset2)
        return completeQuad<CSS::Inset::Insets>(WTF::move(*inset1));

    auto inset3 = MetaConsumer<CSS::LengthPercentage<>>::consume(args, state);
    if (!inset3)
        return completeQuad<CSS::Inset::Insets>(WTF::move(*inset1), WTF::move(*inset2));

    auto inset4 = MetaConsumer<CSS::LengthPercentage<>>::consume(args, state);
    if (!inset4)
        return completeQuad<CSS::Inset::Insets>(WTF::move(*inset1), WTF::move(*inset2), WTF::move(*inset3));

    return CSS::Inset::Insets { WTF::move(*inset1), WTF::move(*inset2), WTF::move(*inset3), WTF::move(*inset4) };
}

static std::optional<CSS::Inset> consumeBasicShapeInsetFunctionParameters(CSSParserTokenRange& args, CSS::PropertyParserState& state)
{
    // <inset()> = inset( <length-percentage>{1,4} [ round <'border-radius'> ]? )
    // https://drafts.csswg.org/css-shapes-1/#funcdef-basic-shape-inset

    auto insets = consumeBasicShapeInsetInsets(args, state);
    if (!insets)
        return { };

    std::optional<CSS::BorderRadius> radii;
    if (consumeIdent<CSSValueID::Round>(args)) {
        radii = consumeUnresolvedBorderRadius(args, state);
        if (!radii)
            return { };
    }

    return CSS::Inset {
        .insets = WTF::move(*insets),
        .radii = radii.value_or(CSS::BorderRadius::defaultValue())
    };
}

// MARK: - <basic-shape>

static constexpr std::array allBasicShapeFunctions = {
    CSSValueID::Circle,
    CSSValueID::Ellipse,
    CSSValueID::Inset,
    CSSValueID::Path,
    CSSValueID::Polygon,
    CSSValueID::Rect,
    CSSValueID::Shape,
    CSSValueID::Xywh,
};
static_assert(std::size(allBasicShapeFunctions) == allBasicShapeFunctionsCount);

Vector<CSSValueID, allBasicShapeFunctionsCount> enabledBasicShapeFunctions(const CSSParserContext&)
{
    return allBasicShapeFunctions;
}

static void validateBasicShapeFunction(CSSValueID functionId, const CSSParserContext& context)
{
    UNUSED_PARAM(functionId);
    UNUSED_PARAM(context);
#if ASSERT_ENABLED
    if (std::ranges::find(allBasicShapeFunctions, functionId) == allBasicShapeFunctions.end())
        return;

    auto enabledFunctionIds = enabledBasicShapeFunctions(context);
    RELEASE_ASSERT(std::ranges::find(enabledFunctionIds, functionId) != enabledFunctionIds.end());
#endif
}

RefPtr<CSSValue> consumeBasicShape(CSSParserTokenRange& range, CSS::PropertyParserState& state, OptionSet<BasicShapeParsingOptions> options)
{
    // <basic-shape> = <circle()> | <ellipse() | <inset()> | <path()> | <polygon()> | <rect()> | <shape()> | <xywh()>
    // https://drafts.csswg.org/css-shapes/#typedef-basic-shape

    auto rangeCopy = range;

    if (rangeCopy.peek().type() != FunctionToken)
        return { };

    auto id = rangeCopy.peek().functionId();
    auto args = consumeFunction(rangeCopy);

    std::optional<CSS::BasicShape> result;
    if (id == CSSValueID::Circle)
        result = toBasicShape<CSSValueID::Circle>(consumeBasicShapeCircleFunctionParameters(args, state));
    else if (id == CSSValueID::Ellipse)
        result = toBasicShape<CSSValueID::Ellipse>(consumeBasicShapeEllipseFunctionParameters(args, state));
    else if (id == CSSValueID::Polygon)
        result = toBasicShape<CSSValueID::Polygon>(consumeBasicShapePolygonFunctionParameters(args, state));
    else if (id == CSSValueID::Inset)
        result = toBasicShape<CSSValueID::Inset>(consumeBasicShapeInsetFunctionParameters(args, state));
    else if (id == CSSValueID::Rect)
        result = toBasicShape<CSSValueID::Rect>(consumeBasicShapeRectFunctionParameters(args, state));
    else if (id == CSSValueID::Xywh)
        result = toBasicShape<CSSValueID::Xywh>(consumeBasicShapeXywhFunctionParameters(args, state));
    else if (id == CSSValueID::Path)
        result = toBasicShape<CSSValueID::Path>(consumeBasicShapePathFunctionParameters(args, state, options));
    else if (id == CSSValueID::Shape)
        result = toBasicShape<CSSValueID::Shape>(consumeBasicShapeShapeFunctionParameters(args, state, options));

    if (!result || !args.atEnd())
        return { };

    validateBasicShapeFunction(id, state.context);
    range = rangeCopy;
    return CSSBasicShapeValue::create(WTF::move(*result));
}

// MARK: - <basic-shape-rect>

RefPtr<CSSValue> consumeBasicShapeRect(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <basic-shape-rect> = <inset()> | <rect()> | <xywh()>
    // https://drafts.csswg.org/css-shapes-1/#typedef-basic-shape-rect

    if (range.peek().type() != FunctionToken)
        return { };

    auto rangeCopy = range;
    auto id = rangeCopy.peek().functionId();
    auto args = consumeFunction(rangeCopy);

    std::optional<CSS::BasicShapeRect> result;
    if (id == CSSValueID::Inset)
        result = toBasicShapeRect<CSSValueID::Inset>(consumeBasicShapeInsetFunctionParameters(args, state));
    else if (id == CSSValueID::Rect)
        result = toBasicShapeRect<CSSValueID::Rect>(consumeBasicShapeRectFunctionParameters(args, state));
    else if (id == CSSValueID::Xywh)
        result = toBasicShapeRect<CSSValueID::Xywh>(consumeBasicShapeXywhFunctionParameters(args, state));

    if (!result || !args.atEnd())
        return { };

    range = rangeCopy;
    return CSSBasicShapeValue::create(WTF::switchOn(WTF::move(*result), [](auto&& shape) -> CSS::BasicShape {
        return { WTF::move(shape) };
    }));
}

RefPtr<CSSValue> consumePath(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <path()> = path( <'fill-rule'>? , <string> )
    // https://drafts.csswg.org/css-shapes/#funcdef-basic-shape-path

    if (range.peek().type() != FunctionToken)
        return nullptr;
    if (range.peek().functionId() != CSSValueID::Path)
        return nullptr;

    auto args = consumeFunction(range);
    auto result = consumeBasicShapePathFunctionParameters(args, state, { });
    if (!result || !args.atEnd())
        return nullptr;

    return CSSPathValue::create(
        CSS::PathFunction {
            .parameters = WTF::move(*result)
        }
    );
}

RefPtr<CSSValue> consumeShapeOutside(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'shape-outside'> = none | [ <basic-shape> || <shape-box> ] | <image>
    // https://drafts.csswg.org/css-shapes-1/#propdef-shape-outside

    constexpr auto options = OptionSet<BasicShapeParsingOptions> { };

    if (auto imageOrNoneValue = consumeImageOrNone(range, state))
        return imageOrNoneValue;

    CSSValueListBuilder list;
    auto boxValue = CSSPropertyParsing::consumeShapeBox(range);
    bool hasShapeValue = false;

    if (RefPtr basicShape = consumeBasicShape(range, state, options)) {
        list.append(basicShape.releaseNonNull());
        hasShapeValue = true;
    }
    if (!boxValue)
        boxValue = CSSPropertyParsing::consumeShapeBox(range);

    // margin-box is the default.
    if (boxValue && (!isValueID(boxValue, CSSValueID::MarginBox) || !hasShapeValue))
        list.append(boxValue.releaseNonNull());

    if (list.isEmpty())
        return nullptr;

    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

RefPtr<CSSValue> consumeBorderShape(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'border-shape'> = none | [ <basic-shape> <geometry-box>? ]{1,2}
    // https://drafts.csswg.org/css-borders-4/#propdef-border-shape

    if (range.peek().id() == CSSValueID::None)
        return consumeIdent(range);

    struct Group {
        Ref<CSSValue> shape;
        RefPtr<CSSValue> box;
    };
    Vector<Group, 2> groups;

    while (groups.size() < 2 && !range.atEnd()) {
        RefPtr shape = consumeBasicShape(range, state);
        if (!shape)
            break;
        groups.append({ shape.releaseNonNull(), CSSPropertyParsing::consumeGeometryBox(range) });
    }

    if (groups.isEmpty())
        return nullptr;

    auto defaultBox = [&](size_t index) {
        if (groups.size() == 1)
            return CSSValueID::HalfBorderBox;
        return index ? CSSValueID::PaddingBox : CSSValueID::BorderBox;
    };

    CSSValueListBuilder list;
    for (size_t index = 0; index < groups.size(); ++index) {
        auto group = WTF::move(groups[index]);
        if (!group.box || isValueID(group.box, defaultBox(index))) {
            list.append(WTF::move(group.shape));
            continue;
        }
        list.append(CSSValueList::createSpaceSeparated(WTF::move(group.shape), group.box.releaseNonNull()));
    }

    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

} // namespace WebCore::CSSPropertyParserHelpers
