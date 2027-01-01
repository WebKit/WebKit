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

#include "config.h"
#include "CSSImageWrapper.h"

#include "DeprecatedCSSOMValue.h"

namespace WebCore::CSS {

// MARK: - CSSValue Visitation

auto CSSValueChildrenVisitor<ImageWrapper>::operator()(NOESCAPE const Function<IterationStatus(CSSValue&)>& function, const ImageWrapper& value) -> IterationStatus
{
    return function(protect(value.value));
}

// MARK: - DeprecatedCSSOMValue Creation

Ref<DeprecatedCSSOMValue> DeprecatedCSSOMValueCreation<ImageWrapper>::operator()(CSSValuePool&, CSSStyleDeclaration& owner, const ImageWrapper& value)
{
    return protect(value.value)->createDeprecatedCSSOMWrapper(owner);
}

// MARK: - Serialization

void Serialize<ImageWrapper>::operator()(StringBuilder& builder, const SerializationContext& context, const ImageWrapper& value)
{
    builder.append(protect(value.value)->cssText(context));
}

// MARK: - Computed Style Dependencies

void ComputedStyleDependenciesCollector<ImageWrapper>::operator()(ComputedStyleDependencies& dependencies, const ImageWrapper& value)
{
    protect(value.value)->collectComputedStyleDependencies(dependencies);
}

} // namespace WebCore::CSS
