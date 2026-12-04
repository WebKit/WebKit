/*
 * Copyright (C) 2020-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "ColorSpaceCG.h"

#if USE(CG)

#include <mutex>
#include <pal/spi/cg/CoreGraphicsSPI.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RetainPtr.h>

namespace WebCore {

template<const CFStringRef& colorSpaceNameGlobalConstant> static CGColorSpaceRef namedColorSpace()
{
    static LazyNeverDestroyed<RetainPtr<CGColorSpaceRef>> colorSpace;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        colorSpace.construct(adoptCF(CGColorSpaceCreateWithName(RetainPtr { colorSpaceNameGlobalConstant }.get())));
        ASSERT(colorSpace.get());
    });
    return colorSpace.get().get();
}

template<const CFStringRef& colorSpaceNameGlobalConstant> static CGColorSpaceRef extendedNamedColorSpace()
{
    static LazyNeverDestroyed<RetainPtr<CGColorSpaceRef>> colorSpace;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        colorSpace.construct(adoptCF(CGColorSpaceCreateExtended(RetainPtr { namedColorSpace<colorSpaceNameGlobalConstant>() }.get())));
        ASSERT(colorSpace.get());
    });
    return colorSpace.get().get();
}

CGColorSpaceRef sRGBColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceSRGB>();
}

CGColorSpaceRef adobeRGB1998ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceAdobeRGB1998>();
}

CGColorSpaceRef displayP3ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceDisplayP3>();
}

CGColorSpaceRef extendedAdobeRGB1998ColorSpaceSingleton()
{
    return extendedNamedColorSpace<kCGColorSpaceAdobeRGB1998>();
}

CGColorSpaceRef extendedDisplayP3ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceExtendedDisplayP3>();
}

CGColorSpaceRef extendedITUR_2020ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceExtendedITUR_2020>();
}

#if ENABLE(PREDEFINED_COLOR_SPACE_REC2100)
CGColorSpaceRef extendedLinearITUR_2020ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceExtendedLinearITUR_2020>();
}
#endif

CGColorSpaceRef extendedLinearDisplayP3ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceExtendedLinearDisplayP3>();
}

CGColorSpaceRef extendedLinearSRGBColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceExtendedLinearSRGB>();
}

CGColorSpaceRef extendedROMMRGBColorSpaceSingleton()
{
    return extendedNamedColorSpace<kCGColorSpaceROMMRGB>();
}

CGColorSpaceRef extendedSRGBColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceExtendedSRGB>();
}

CGColorSpaceRef ITUR_2020ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceITUR_2020>();
}

#if ENABLE(PREDEFINED_COLOR_SPACE_REC2100)
CGColorSpaceRef linearITUR_2020ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceLinearITUR_2020>();
}

CGColorSpaceRef ITUR_2100_HLGColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceITUR_2100_HLG>();
}

CGColorSpaceRef ITUR_2100_PQColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceITUR_2100_PQ>();
}
#endif

CGColorSpaceRef linearDisplayP3ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceLinearDisplayP3>();
}

CGColorSpaceRef linearSRGBColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceLinearSRGB>();
}

CGColorSpaceRef ROMMRGBColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceROMMRGB>();
}

CGColorSpaceRef xyzD50ColorSpaceSingleton()
{
    return namedColorSpace<kCGColorSpaceGenericXYZ>();
}

// FIXME: Figure out how to create a CoreGraphics XYZ-D65 color space and add a xyzD65ColorSpaceRef(). Perhaps CGColorSpaceCreateCalibratedRGB() with identify black point, D65 white point, and identity matrix.

std::optional<ColorSpaceName> colorSpaceForCGColorSpace(CGColorSpaceRef colorSpace)
{
    // First test for the four most common spaces, sRGB, Extended sRGB, DisplayP3 and Linear sRGB, and then test
    // the reset in alphabetical order.
    // FIXME: Consider using a HashMap (with CFHash based keys) rather than the linear set of tests.

    if (safeCFEqual(colorSpace, sRGBColorSpaceSingleton()))
        return ColorSpaceName::SRGB;

    if (safeCFEqual(colorSpace, extendedSRGBColorSpaceSingleton()))
        return ColorSpaceName::ExtendedSRGB;

    if (safeCFEqual(colorSpace, displayP3ColorSpaceSingleton()))
        return ColorSpaceName::DisplayP3;

    if (safeCFEqual(colorSpace, linearSRGBColorSpaceSingleton()))
        return ColorSpaceName::LinearSRGB;

    if (safeCFEqual(colorSpace, adobeRGB1998ColorSpaceSingleton()))
        return ColorSpaceName::A98RGB;

    if (safeCFEqual(colorSpace, extendedAdobeRGB1998ColorSpaceSingleton()))
        return ColorSpaceName::ExtendedA98RGB;

    if (safeCFEqual(colorSpace, extendedDisplayP3ColorSpaceSingleton()))
        return ColorSpaceName::ExtendedDisplayP3;

    if (safeCFEqual(colorSpace, extendedLinearDisplayP3ColorSpaceSingleton()))
        return ColorSpaceName::ExtendedLinearDisplayP3;

    if (safeCFEqual(colorSpace, extendedLinearSRGBColorSpaceSingleton()))
        return ColorSpaceName::ExtendedLinearSRGB;

    if (safeCFEqual(colorSpace, extendedITUR_2020ColorSpaceSingleton()))
        return ColorSpaceName::ExtendedRec2020;

    if (safeCFEqual(colorSpace, extendedROMMRGBColorSpaceSingleton()))
        return ColorSpaceName::ExtendedProPhotoRGB;

    if (safeCFEqual(colorSpace, ITUR_2020ColorSpaceSingleton()))
        return ColorSpaceName::Rec2020;

    if (safeCFEqual(colorSpace, linearDisplayP3ColorSpaceSingleton()))
        return ColorSpaceName::LinearDisplayP3;

    if (safeCFEqual(colorSpace, ROMMRGBColorSpaceSingleton()))
        return ColorSpaceName::ProPhotoRGB;

    if (safeCFEqual(colorSpace, xyzD50ColorSpaceSingleton()))
        return ColorSpaceName::XYZ_D50;

    // FIXME: Add support for remaining color spaces to support more direct conversions.

    return std::nullopt;
}

}

#endif // USE(CG)
