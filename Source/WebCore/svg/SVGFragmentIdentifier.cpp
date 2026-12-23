/*
 * Copyright (C) 2007, 2010 Rob Buis <buis@kde.org>
 * Copyright (C) 2018-2019 Apple Inc. All rights reserved.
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
#include "SVGFragmentIdentifier.h"

#include "SVGFitToViewBox.h"
#include "SVGZoomAndPan.h"
#include <wtf/text/ParsingUtilities.h>
#include <wtf/text/StringParsingBuffer.h>

namespace WebCore {

template<typename CharacterType> static constexpr std::array<CharacterType, 7> svgViewSpec { 's', 'v', 'g', 'V', 'i', 'e', 'w' };
template<typename CharacterType> static constexpr std::array<CharacterType, 7> viewBoxSpec { 'v', 'i', 'e', 'w', 'B', 'o', 'x' };
template<typename CharacterType> static constexpr std::array<CharacterType, 19> preserveAspectRatioSpec { 'p', 'r', 'e', 's', 'e', 'r', 'v', 'e', 'A', 's', 'p', 'e', 'c', 't', 'R', 'a', 't', 'i', 'o' };
template<typename CharacterType> static constexpr std::array<CharacterType, 9> transformSpec { 't', 'r', 'a', 'n', 's', 'f', 'o', 'r', 'm' };
template<typename CharacterType> static constexpr std::array<CharacterType, 10> zoomAndPanSpec { 'z', 'o', 'o', 'm', 'A', 'n', 'd', 'P', 'a', 'n' };
template<typename CharacterType> static constexpr std::array<CharacterType, 10> viewTargetSpec { 'v', 'i', 'e', 'w', 'T', 'a', 'r', 'g', 'e', 't' };

static std::optional<SVGFragmentIdentifier::ViewSpecification> parseViewSpecification(StringView string)
{
    return readCharactersForParsing(string, [&]<typename CharacterType>(StringParsingBuffer<CharacterType> buffer) -> std::optional<SVGFragmentIdentifier::ViewSpecification> {
        if (buffer.atEnd())
            return std::nullopt;

        if (!skipCharactersExactly(buffer, std::span { svgViewSpec<CharacterType> }))
            return std::nullopt;

        if (!skipExactly(buffer, '('))
            return std::nullopt;

        SVGFragmentIdentifier::ViewSpecification viewSpecification;
        while (buffer.hasCharactersRemaining() && *buffer != ')') {
            if (*buffer == 'v') {
                if (skipCharactersExactly(buffer, std::span { viewBoxSpec<CharacterType> })) {
                    if (!skipExactly(buffer, '('))
                        return std::nullopt;
                    viewSpecification.viewBox = SVGFitToViewBox::parseViewBoxPrefix(buffer);
                    if (!viewSpecification.viewBox)
                        return std::nullopt;
                    if (!skipExactly(buffer, ')'))
                        return std::nullopt;
                } else if (skipCharactersExactly(buffer, std::span { viewTargetSpec<CharacterType> })) {
                    // viewTarget is removed from SVG2 but we still need to skip over it
                    // to avoid failing the entire svgView() fragment parse.
                    if (!skipExactly(buffer, '('))
                        return std::nullopt;
                    skipUntil(buffer, ')');
                    if (buffer.atEnd())
                        return std::nullopt;
                    ++buffer;
                } else
                    return std::nullopt;
            } else if (*buffer == 'z') {
                if (!skipCharactersExactly(buffer, std::span { zoomAndPanSpec<CharacterType> }))
                    return std::nullopt;
                if (!skipExactly(buffer, '('))
                    return std::nullopt;
                viewSpecification.zoomAndPan = SVGZoomAndPan::parseZoomAndPan(buffer);
                if (!viewSpecification.zoomAndPan)
                    return std::nullopt;
                if (!skipExactly(buffer, ')'))
                    return std::nullopt;
            } else if (*buffer == 'p') {
                if (!skipCharactersExactly(buffer, std::span { preserveAspectRatioSpec<CharacterType> }))
                    return std::nullopt;
                if (!skipExactly(buffer, '('))
                    return std::nullopt;
                SVGPreserveAspectRatioValue preserveAspectRatio;
                if (!preserveAspectRatio.parse(buffer, false))
                    return std::nullopt;
                viewSpecification.preserveAspectRatio = preserveAspectRatio;
                if (!skipExactly(buffer, ')'))
                    return std::nullopt;
            } else if (*buffer == 't') {
                if (!skipCharactersExactly(buffer, std::span { transformSpec<CharacterType> }))
                    return std::nullopt;
                if (!skipExactly(buffer, '('))
                    return std::nullopt;
                SVGTransformList::parsePrefix(buffer, viewSpecification.transforms);
                if (!skipExactly(buffer, ')'))
                    return std::nullopt;
            } else
                return std::nullopt;

            skipExactly(buffer, ';');
        }

        if (buffer.atEnd() || *buffer != ')')
            return std::nullopt;

        return viewSpecification;
    });
}

static SVGFragmentIdentifier::Value parseFragmentIdentifier(StringView fragmentIdentifier)
{
    if (fragmentIdentifier.startsWith("svgView("_s)) {
        if (auto viewSpecification = parseViewSpecification(fragmentIdentifier))
            return WTF::move(*viewSpecification);
        return SVGFragmentIdentifier::InvalidViewSpecification { };
    }
    return SVGFragmentIdentifier::IdentifierOrMediaFragment { fragmentIdentifier.toString(), SpatialMediaFragment::parseFragmentIdentifier(fragmentIdentifier) };
}

SVGFragmentIdentifier::SVGFragmentIdentifier(StringView fragmentIdentifier)
    : m_value(parseFragmentIdentifier(fragmentIdentifier))
{
}

} // namespace WebCore
