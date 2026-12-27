/*
 * Copyright (C) 2026 Sam Weinig. All rights reserved.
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

#pragma once

#include "RenderObject.h"
#include <wtf/EnumSet.h>
#include <wtf/TypeSwitch.h>

namespace WebCore {

// macro(Class, BaseClass, RenderObject::Types...)
#define WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_COMMON(macro) \
    macro(RenderElement, RenderObject) \
    macro(LegacyRenderSVGModelObject, RenderElement) \
    macro(LegacyRenderSVGContainer, LegacyRenderSVGModelObject) \
    macro(LegacyRenderSVGHiddenContainer, LegacyRenderSVGContainer, LegacySVGHiddenContainer) \
    macro(LegacyRenderSVGResourceContainer, LegacyRenderSVGHiddenContainer) \
    macro(LegacyRenderSVGResourceClipper, LegacyRenderSVGResourceContainer, LegacySVGResourceClipper) \
    macro(LegacyRenderSVGResourceFilter, LegacyRenderSVGResourceContainer, LegacySVGResourceFilter) \
    macro(LegacyRenderSVGResourceGradient, LegacyRenderSVGResourceContainer) \
    macro(LegacyRenderSVGResourceLinearGradient, LegacyRenderSVGResourceGradient, LegacySVGResourceLinearGradient) \
    macro(LegacyRenderSVGResourceRadialGradient, LegacyRenderSVGResourceGradient, LegacySVGResourceRadialGradient) \
    macro(LegacyRenderSVGResourceMarker, LegacyRenderSVGResourceContainer, LegacySVGResourceMarker) \
    macro(LegacyRenderSVGResourceMasker, LegacyRenderSVGResourceContainer, LegacySVGResourceMasker) \
    macro(LegacyRenderSVGResourcePattern, LegacyRenderSVGResourceContainer, LegacySVGResourcePattern) \
    macro(LegacyRenderSVGResourceFilterPrimitive, LegacyRenderSVGHiddenContainer, LegacySVGResourceFilterPrimitive) \
    macro(LegacyRenderSVGResourceFEImage, LegacyRenderSVGResourceFilterPrimitive, LegacySVGResourceFEImage) \
    macro(LegacyRenderSVGTransformableContainer, LegacyRenderSVGContainer, LegacySVGTransformableContainer) \
    macro(LegacyRenderSVGViewportContainer, LegacyRenderSVGContainer, LegacySVGViewportContainer) \
    macro(LegacyRenderSVGImage, LegacyRenderSVGModelObject, LegacySVGImage) \
    macro(LegacyRenderSVGShape, LegacyRenderSVGModelObject) \
    macro(LegacyRenderSVGEllipse, LegacyRenderSVGShape, LegacySVGEllipse) \
    macro(LegacyRenderSVGPath, LegacyRenderSVGShape, LegacySVGPath) \
    macro(LegacyRenderSVGRect, LegacyRenderSVGShape, LegacySVGRect) \
    macro(RenderLayerModelObject, RenderElement) \
    macro(RenderBoxModelObject, RenderLayerModelObject, Inline) \
    macro(RenderBox, RenderBoxModelObject) \
    macro(RenderBlock, RenderBox) \
    macro(RenderBlockFlow, RenderBlock, BlockFlow) \
    macro(RenderButton, RenderBlockFlow, Button) \
    macro(RenderFileUploadControl, RenderBlockFlow, FileUploadControl) \
    macro(RenderFragmentContainer, RenderBlockFlow) \
    macro(RenderMultiColumnSet, RenderFragmentContainer, MultiColumnSet) \
    macro(RenderFragmentedFlow, RenderBlockFlow) \
    macro(RenderMultiColumnFlow, RenderFragmentedFlow, MultiColumnFlow) \
    macro(RenderListBox, RenderBlockFlow, ListBox) \
    macro(RenderListItem, RenderBlockFlow, ListItem) \
    macro(RenderMenuList, RenderBlockFlow, MenuList) \
    macro(RenderMeter, RenderBlockFlow, Meter) \
    macro(RenderProgress, RenderBlockFlow, Progress) \
    macro(RenderSVGBlock, RenderBlockFlow) \
    macro(LegacyRenderSVGForeignObject, RenderSVGBlock, LegacySVGForeignObject) \
    macro(RenderSVGForeignObject, RenderSVGBlock, SVGForeignObject) \
    macro(RenderSVGText, RenderSVGBlock, SVGText) \
    macro(RenderTableCaption, RenderBlockFlow, TableCaption) \
    macro(RenderTableCell, RenderBlockFlow, TableCell) \
    macro(RenderTextControl, RenderBlockFlow) \
    macro(RenderTextControlMultiLine, RenderTextControl, TextControlMultiLine) \
    macro(RenderTextControlSingleLine, RenderTextControl, TextControlSingleLine) \
    macro(RenderSearchField, RenderTextControlSingleLine, SearchField) \
    macro(RenderTextControlInnerBlock, RenderBlockFlow, TextControlInnerBlock) \
    macro(RenderVTTCue, RenderBlockFlow, VTTCue) \
    macro(RenderView, RenderBlockFlow, View) \
    macro(RenderDeprecatedFlexibleBox, RenderBlock, DeprecatedFlexibleBox) \
    macro(RenderFlexibleBox, RenderBlock, FlexibleBox) \
    macro(RenderSlider, RenderFlexibleBox, Slider) \
    macro(RenderSliderContainer, RenderFlexibleBox, SliderContainer) \
    macro(RenderTextControlInnerContainer, RenderFlexibleBox, TextControlInnerContainer) \
    macro(RenderGrid, RenderBlock, Grid) \
    macro(RenderScrollbarPart, RenderBlock, ScrollbarPart) \
    macro(RenderTable, RenderBlock, Table) \
    macro(RenderTableRow, RenderBlock, TableRow) \
    macro(RenderFrameSet, RenderBox, FrameSet) \
    macro(RenderMultiColumnSpannerPlaceholder, RenderBox, MultiColumnSpannerPlaceholder) \
    macro(RenderReplaced, RenderBox) \
    macro(LegacyRenderSVGRoot, RenderReplaced, LegacySVGRoot) \
    macro(RenderHTMLCanvas, RenderReplaced, HTMLCanvas) \
    macro(RenderImage, RenderReplaced, Image) \
    macro(RenderListMarkerImage, RenderImage, ListMarkerImage) \
    macro(RenderMedia, RenderImage, Media) \
    macro(RenderVideo, RenderMedia, Video) \
    macro(RenderSVGRoot, RenderReplaced, SVGRoot) \
    macro(RenderViewTransitionCapture, RenderReplaced, ViewTransitionCapture) \
    macro(RenderWidget, RenderReplaced) \
    macro(RenderEmbeddedObject, RenderWidget, EmbeddedObject) \
    macro(RenderFrameBase, RenderWidget) \
    macro(RenderFrame, RenderFrameBase, Frame) \
    macro(RenderIFrame, RenderFrameBase, IFrame) \
    macro(RenderReplica, RenderBox, Replica) \
    macro(RenderTableCol, RenderBox, TableCol) \
    macro(RenderTableSection, RenderBox, TableSection) \
    macro(RenderLineBreak, RenderBoxModelObject, LineBreak) \
    macro(RenderSVGInline, RenderBoxModelObject, SVGInline) \
    macro(RenderSVGTextPath, RenderSVGInline, SVGTextPath) \
    macro(RenderSVGModelObject, RenderLayerModelObject) \
    macro(RenderSVGContainer, RenderSVGModelObject) \
    macro(RenderSVGHiddenContainer, RenderSVGContainer, SVGHiddenContainer) \
    macro(RenderSVGResourceContainer, RenderSVGHiddenContainer) \
    macro(RenderSVGResourceClipper, RenderSVGResourceContainer, SVGResourceClipper) \
    macro(RenderSVGResourceMarker, RenderSVGResourceContainer, SVGResourceMarker) \
    macro(RenderSVGResourceMasker, RenderSVGResourceContainer, SVGResourceMasker) \
    macro(RenderSVGResourcePaintServer, RenderSVGResourceContainer) \
    macro(RenderSVGResourceFilter, RenderSVGResourcePaintServer, SVGResourceFilter) \
    macro(RenderSVGResourceGradient, RenderSVGResourcePaintServer) \
    macro(RenderSVGResourceLinearGradient, RenderSVGResourceGradient, SVGResourceLinearGradient) \
    macro(RenderSVGResourceRadialGradient, RenderSVGResourceGradient, SVGResourceRadialGradient) \
    macro(RenderSVGResourcePattern, RenderSVGResourcePaintServer, SVGResourcePattern) \
    macro(RenderSVGResourceFilterPrimitive, RenderSVGHiddenContainer, SVGResourceFilterPrimitive) \
    macro(RenderSVGResourceFEImage, RenderSVGResourceFilterPrimitive, SVGResourceFEImage) \
    macro(RenderSVGTransformableContainer, RenderSVGContainer, SVGTransformableContainer) \
    macro(RenderSVGViewportContainer, RenderSVGContainer, SVGViewportContainer) \
    macro(RenderSVGImage, RenderSVGModelObject, SVGImage) \
    macro(RenderSVGShape, RenderSVGModelObject) \
    macro(RenderSVGEllipse, RenderSVGShape, SVGEllipse) \
    macro(RenderSVGPath, RenderSVGShape, SVGPath) \
    macro(RenderSVGRect, RenderSVGShape, SVGRect) \
    macro(RenderSVGGradientStop, RenderElement, SVGGradientStop) \
    macro(RenderText, RenderObject, Text) \
    macro(RenderCounter, RenderText, Counter) \
    macro(RenderSVGInlineText, RenderText, SVGInlineText) \
    macro(RenderTextFragment, RenderText, TextFragment)

#if ENABLE(ATTACHMENT_ELEMENT)
#define WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_ATTACHMENT(macro) \
    macro(RenderAttachment, RenderReplaced, Attachment)
#else
#define WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_ATTACHMENT(macro)
#endif

#if ENABLE(MATHML)
#define WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_MATHML(macro) \
    macro(RenderMathMLBlock, RenderBlock, MathMLBlock) \
    macro(RenderMathMLRow, RenderMathMLBlock, MathMLRow) \
    macro(RenderMathMLFenced, RenderMathMLRow, MathMLFenced) \
    macro(RenderMathMLFraction, RenderMathMLRow, MathMLFraction) \
    macro(RenderMathMLMath, RenderMathMLRow, MathMLMath) \
    macro(RenderMathMLMenclose, RenderMathMLRow, MathMLMenclose) \
    macro(RenderMathMLPadded, RenderMathMLRow, MathMLPadded) \
    macro(RenderMathMLRoot, RenderMathMLRow, MathMLRoot) \
    macro(RenderMathMLScripts, RenderMathMLRow, MathMLScripts) \
    macro(RenderMathMLUnderOver, RenderMathMLScripts, MathMLUnderOver) \
    macro(RenderMathMLSpace, RenderMathMLBlock, MathMLSpace) \
    macro(RenderMathMLToken, RenderMathMLBlock, MathMLToken) \
    macro(RenderMathMLOperator, RenderMathMLToken, MathMLOperator) \
    macro(RenderMathMLFencedOperator, RenderMathMLOperator, MathMLFencedOperator) \
    macro(RenderMathMLTable, RenderTable, MathMLTable)
#else
#define WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_MATHML(macro)
#endif

#if ENABLE(MODEL_ELEMENT)
#define WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_MODEL(macro) \
    macro(RenderModel, RenderReplaced, Model)
#else
#define WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_MODEL(macro)
#endif

#define WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS(macro) \
    WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_COMMON(macro) \
    WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_ATTACHMENT(macro) \
    WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_MATHML(macro) \
    WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS_MODEL(macro)

#define WEBCORE_DECLARE_RENDER_OBJECT_CLASS(Class, ...) class Class;
WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS(WEBCORE_DECLARE_RENDER_OBJECT_CLASS)
#undef WEBCORE_DECLARE_RENDER_OBJECT_CLASS

using RenderObjectTypeSet = EnumSet<RenderObject::Type>;

namespace RenderObjectTypeSwitch {

template<typename> struct ClassInfo;

template<> struct ClassInfo<RenderObject> {
    static constexpr RenderObjectTypeSet ownTypes { };
};

#define WEBCORE_DEFINE_RENDER_OBJECT_CLASS_INFO(Class, BaseClass, ...) \
    template<> struct ClassInfo<Class> { \
        using Base = BaseClass; \
        static constexpr RenderObjectTypeSet ownTypes = [] { \
            using enum RenderObject::Type; \
            return RenderObjectTypeSet { __VA_ARGS__ }; \
        }(); \
    };
WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS(WEBCORE_DEFINE_RENDER_OBJECT_CLASS_INFO)
#undef WEBCORE_DEFINE_RENDER_OBJECT_CLASS_INFO

template<typename...> struct ClassList { };

#define WEBCORE_APPEND_RENDER_OBJECT_CLASS(Class, ...) , Class
using AllClasses = ClassList<RenderObject WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS(WEBCORE_APPEND_RENDER_OBJECT_CLASS)>;
#undef WEBCORE_APPEND_RENDER_OBJECT_CLASS

template<typename Class, typename Ancestor>
consteval bool isOrInherits()
{
    if constexpr (std::same_as<Class, Ancestor>)
        return true;
    else if constexpr (std::same_as<Class, RenderObject>)
        return false;
    else
        return isOrInherits<typename ClassInfo<Class>::Base, Ancestor>();
}

template<typename T, typename... Classes>
consteval RenderObjectTypeSet types(ClassList<Classes...>)
{
    static_assert(requires { ClassInfo<T>::ownTypes; }, "Add the class to WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS");
    RenderObjectTypeSet types;
    ((isOrInherits<Classes, T>() ? types.add(ClassInfo<Classes>::ownTypes) : void()), ...);
    return types;
}

template<typename... Classes>
consteval bool eachTypeHasOneClass(ClassList<Classes...>)
{
    RenderObjectTypeSet types;
    bool overlap = false;
    ((overlap |= types.containsAny(ClassInfo<Classes>::ownTypes), types.add(ClassInfo<Classes>::ownTypes)), ...);
    return !overlap && types.size() == static_cast<size_t>(RenderObject::Type::HighestEnumValue) + 1;
}

static_assert(eachTypeHasOneClass(AllClasses { }), "Each RenderObject::Type must be listed for exactly one class in WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS");

} // namespace RenderObjectTypeSwitch

template<typename T> inline constexpr RenderObjectTypeSet renderObjectTypes = RenderObjectTypeSwitch::types<T>(RenderObjectTypeSwitch::AllClasses { });

template<RenderObject::Type> struct RenderObjectClassForType;

#define WEBCORE_DEFINE_RENDER_OBJECT_CLASS_FOR_TYPE(Class, BaseClass, ...) \
    __VA_OPT__(template<> struct RenderObjectClassForType<RenderObject::Type::__VA_ARGS__> { using type = Class; };)
WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS(WEBCORE_DEFINE_RENDER_OBJECT_CLASS_FOR_TYPE)
#undef WEBCORE_DEFINE_RENDER_OBJECT_CLASS_FOR_TYPE

} // namespace WebCore

namespace WTF {

template<std::derived_from<WebCore::RenderObject> T>
struct TypeSwitchTagTraits<T> {
    using Tag = WebCore::RenderObject::Type;
    static Tag tag(const WebCore::RenderObject& renderer) { return renderer.type(); }
    static constexpr auto& tags = WebCore::renderObjectTypes<T>;
    template<Tag tag> using ClassForTag = typename WebCore::RenderObjectClassForType<tag>::type;
};

} // namespace WTF
