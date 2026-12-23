/*
 * Copyright (C) 2004, 2005, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

#include "DOMMatrix2DInit.h"
#include "SVGTransform.h"
#include "SVGTransformValue.h"
#include "SVGValuePropertyList.h"

namespace WebCore {

class SVGTransformList final : public SVGValuePropertyList<SVGTransform> {
    using Base = SVGValuePropertyList<SVGTransform>;

public:
    static Ref<SVGTransformList> create()
    {
        return adoptRef(*new SVGTransformList());
    }

    static Ref<SVGTransformList> create(SVGPropertyOwner* owner, SVGPropertyAccess access)
    {
        return adoptRef(*new SVGTransformList(owner, access));
    }

    static Ref<SVGTransformList> create(const SVGTransformList& other, SVGPropertyAccess access)
    {
        return adoptRef(*new SVGTransformList(other, access));
    }

    ~SVGTransformList();

    ExceptionOr<Ref<SVGTransform>> createSVGTransformFromMatrix(DOMMatrix2DInit&& matrixInit)
    {
        Ref svgTransform =  SVGTransform::create();
        svgTransform->setMatrix(WTF::move(matrixInit));
        return svgTransform;
    }

    ExceptionOr<RefPtr<SVGTransform>> consolidate();
    NODELETE std::optional<AffineTransform> concatenate() const;

    // A transform function as read from the attribute, before it is written
    // into an SVGTransform. Holds no SVGMatrix.
    struct ParsedTransform {
        SVGTransformValue::SVGTransformType type;
        std::array<float, 6> values;
        int valueCount;
    };
    using ParsedTransforms = Vector<ParsedTransform, 4>;

    bool parse(StringView);
    String valueAsString() const override;

    // Stops at the first character that can't be parsed, such as the ')' that closes transform(...) in an svgView() fragment.
    static void parsePrefix(StringParsingBuffer<Latin1Character>&, ParsedTransforms&);
    static void parsePrefix(StringParsingBuffer<char16_t>&, ParsedTransforms&);
    using Base::append;
    void append(const ParsedTransforms&);

    static std::optional<SVGTransformValue::SVGTransformType> parseTransformType(StringView);
    NODELETE static std::optional<SVGTransformValue::SVGTransformType> parseTransformType(StringParsingBuffer<Latin1Character>&);
    NODELETE static std::optional<SVGTransformValue::SVGTransformType> parseTransformType(StringParsingBuffer<char16_t>&);

private:
    SVGTransformList();
    SVGTransformList(SVGPropertyOwner*, SVGPropertyAccess);
    SVGTransformList(const SVGTransformList&, SVGPropertyAccess);

    template<typename CharacterType>
    static std::optional<ParsedTransform> parseTransform(SVGTransformValue::SVGTransformType, StringParsingBuffer<CharacterType>&); // Defined in SVGTransformListInlines.h
    static void setTransformValue(SVGTransformValue&, const ParsedTransform&);

    template<typename CharacterType> static bool parseGeneric(StringParsingBuffer<CharacterType>&, ParsedTransforms&);
};

} // namespace WebCore
