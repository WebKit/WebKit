/*
 * Copyright (C) 2007 Eric Seidel <eric@webkit.org>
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
#include "SVGFontFaceNameElement.h"

#include "CSSFontFaceSrcValue.h"
#include "JSSVGElement.h"
#include "SVGElementInlines.h"
#include "SVGNames.h"
#include "SVGPropertyOwnerRegistry.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(SVGFontFaceNameElement, SVGElement);
    
inline SVGFontFaceNameElement::SVGFontFaceNameElement(const QualifiedName& tagName, Document& document)
    : SVGElement(tagName, document, PropertyRegistry::singleton())
{
    ASSERT(hasTagName(SVGNames::font_face_nameTag));
}

SVGFontFaceNameElement& SVGFontFaceNameElement::create(const QualifiedName& tagName, Document& document)
{
    return *new SVGFontFaceNameElement(tagName, document);
}

Ref<CSSFontFaceSrcLocalValue> SVGFontFaceNameElement::createSrcValue() const
{
    return CSSFontFaceSrcLocalValue::create(AtomString { attributeWithoutSynchronization(SVGNames::nameAttr) });
}

}
