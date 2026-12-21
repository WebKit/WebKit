/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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

#pragma once

#include "StyleRule.h"
#include <wtf/EnumSet.h>
#include <wtf/TypeSwitch.h>

namespace WebCore {

// macro(Class, BaseClass, StyleRuleType)
// StyleRuleBase is the base class of LayerStatement because StyleRuleBase::isGroupRule() is false for it.
#define WEBCORE_FOR_EACH_STYLE_RULE_CLASS_COMMON(macro) \
    macro(StyleRule, StyleRuleBase, Style) \
    macro(StyleRuleCharset, StyleRuleBase, Charset) \
    macro(StyleRuleImport, StyleRuleBase, Import) \
    macro(StyleRuleMedia, StyleRuleGroup, Media) \
    macro(StyleRuleFontFace, StyleRuleBase, FontFace) \
    macro(StyleRulePage, StyleRuleBase, Page) \
    macro(StyleRuleKeyframes, StyleRuleBase, Keyframes) \
    macro(StyleRuleKeyframe, StyleRuleBase, Keyframe) \
    macro(StyleRuleNamespace, StyleRuleBase, Namespace) \
    macro(StyleRuleCounterStyle, StyleRuleBase, CounterStyle) \
    macro(StyleRuleSupports, StyleRuleGroup, Supports) \
    macro(StyleRuleFontFeatureValues, StyleRuleBase, FontFeatureValues) \
    macro(StyleRuleViewTransition, StyleRuleBase, ViewTransition) \
    macro(StyleRuleLayer, StyleRuleGroup, LayerBlock) \
    macro(StyleRuleLayer, StyleRuleBase, LayerStatement) \
    macro(StyleRuleContainer, StyleRuleGroup, Container) \
    macro(StyleRuleFontPaletteValues, StyleRuleBase, FontPaletteValues) \
    macro(StyleRuleFontFeatureValuesBlock, StyleRuleBase, FontFeatureValuesBlock) \
    macro(StyleRuleProperty, StyleRuleBase, Property) \
    macro(StyleRuleWithNesting, StyleRule, StyleWithNesting) \
    macro(StyleRuleScope, StyleRuleGroup, Scope) \
    macro(StyleRuleStartingStyle, StyleRuleGroup, StartingStyle) \
    macro(StyleRuleNestedDeclarations, StyleRule, NestedDeclarations) \
    macro(StyleRulePositionTry, StyleRuleBase, PositionTry) \
    macro(StyleRuleFunction, StyleRuleGroup, Function) \
    macro(StyleRuleFunctionDeclarations, StyleRuleBase, FunctionDeclarations)

#if ENABLE(SPATIAL_PORTAL)
#define WEBCORE_FOR_EACH_STYLE_RULE_CLASS_ENVIRONMENT_MAP(macro) \
    macro(StyleRuleEnvironmentMap, StyleRuleBase, EnvironmentMap)
#else
#define WEBCORE_FOR_EACH_STYLE_RULE_CLASS_ENVIRONMENT_MAP(macro)
#endif

#define WEBCORE_FOR_EACH_STYLE_RULE_CLASS(macro) \
    WEBCORE_FOR_EACH_STYLE_RULE_CLASS_COMMON(macro) \
    WEBCORE_FOR_EACH_STYLE_RULE_CLASS_ENVIRONMENT_MAP(macro)

#define WEBCORE_DECLARE_STYLE_RULE_CLASS(Class, ...) class Class;
WEBCORE_FOR_EACH_STYLE_RULE_CLASS(WEBCORE_DECLARE_STYLE_RULE_CLASS)
#undef WEBCORE_DECLARE_STYLE_RULE_CLASS

using StyleRuleTypeSet = EnumSet<StyleRuleType>;

template<typename T> inline constexpr StyleRuleTypeSet styleRuleTypes = [] {
    StyleRuleTypeSet types;
#define WEBCORE_ADD_STYLE_RULE_TYPE(Class, BaseClass, Type) \
    if constexpr (std::same_as<T, Class> || std::same_as<T, BaseClass> || std::same_as<T, StyleRuleBase>) \
        types.add(StyleRuleType::Type);
    WEBCORE_FOR_EACH_STYLE_RULE_CLASS(WEBCORE_ADD_STYLE_RULE_TYPE)
#undef WEBCORE_ADD_STYLE_RULE_TYPE
    return types;
}();

template<StyleRuleType> struct StyleRuleClassForType;

#define WEBCORE_DEFINE_STYLE_RULE_CLASS_FOR_TYPE(Class, BaseClass, Type) \
    template<> struct StyleRuleClassForType<StyleRuleType::Type> { \
        using type = Class; \
    };
WEBCORE_FOR_EACH_STYLE_RULE_CLASS(WEBCORE_DEFINE_STYLE_RULE_CLASS_FOR_TYPE)
#undef WEBCORE_DEFINE_STYLE_RULE_CLASS_FOR_TYPE

} // namespace WebCore

namespace WTF {

template<std::derived_from<WebCore::StyleRuleBase> T>
struct TypeSwitchTagTraits<T> {
    static_assert(!WebCore::styleRuleTypes<T>.isEmpty(), "Add the class to WEBCORE_FOR_EACH_STYLE_RULE_CLASS");
    using Tag = WebCore::StyleRuleType;
    static Tag tag(const WebCore::StyleRuleBase& rule) { return rule.type(); }
    static constexpr auto& tags = WebCore::styleRuleTypes<T>;
    template<Tag tag> using ClassForTag = typename WebCore::StyleRuleClassForType<tag>::type;
};

} // namespace WTF
