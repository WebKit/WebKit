/*
 * Copyright (C) 2006, 2007, 2008, 2009 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include "RenderFlexibleBox.h"

namespace WebCore {

class HTMLInputElement;

class RenderSlider final : public RenderFlexibleBox {
    WTF_MAKE_TZONE_ALLOCATED(RenderSlider);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderSlider);
public:
    static const int defaultTrackLength;

    RenderSlider(HTMLInputElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderSlider();

    NODELETE HTMLInputElement& element() const;

    bool canHaveGeneratedChildren() const override { return false; }

    struct Values {
        double minimum { 0 };
        double maximum { 0 };
        double value { 0 };
        double thumbPosition { 0 };
        bool hasDataList { false };
        Vector<double> dataListValues;

        bool operator==(const Values&) const = default;
    };
    const Values& values() const LIFETIME_BOUND { return m_values; }
    void setValues(Values&&);

    double valueRatio() const;

    RenderBox* thumbRenderer() const;
    RenderBox* trackRenderer() const;
    void setThumbRenderer(RenderBox&);
    void setTrackRenderer(RenderBox&);

private:
    ASCIILiteral renderName() const override { return "RenderSlider"_s; }

    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidths() const override;
    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidthContributions() override;

    bool isFlexibleBoxImpl() const override { return true; }

    Values m_values;
    SingleThreadWeakPtr<RenderBox> m_thumbRenderer;
    SingleThreadWeakPtr<RenderBox> m_trackRenderer;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderSlider, isRenderSlider())
