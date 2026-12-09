/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include <WebCore/GCOwnedRef.h>
#include <wtf/HashMap.h>
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>
#include <wtf/Seconds.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakRef.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/AtomStringHash.h>

namespace WebCore {

class CSSVariableData;
class Document;
class WeakPtrImplWithEventTargetData;

namespace Style {

class CustomProperty;
struct LinkParameters;

enum class UADefinedVariable {
    SafeAreaInsetTop,
    SafeAreaInsetRight,
    SafeAreaInsetBottom,
    SafeAreaInsetLeft,
    FullscreenInsetTop,
    FullscreenInsetRight,
    FullscreenInsetBottom,
    FullscreenInsetLeft,
    FullscreenAutoHideDuration,
};

class EnvironmentVariables {
    WTF_MAKE_TZONE_ALLOCATED(EnvironmentVariables);
public:
    explicit EnvironmentVariables(Document&);

    RefPtr<const CustomProperty> valueForName(const AtomString&, std::span<const unsigned> indices = { }) const;

    void didChangeSafeAreaInsets();
    void didChangeFullscreenInsets();
    void setFullscreenAutoHideDuration(Seconds);
    void didChangeViewportSegments();

    void setLinkParameters(const LinkParameters&);

private:
    // https://drafts.csswg.org/css-env-1/#env-function
    // A variable may be multi-dimensional, in which case it is referenced with one index per dimension.
    // The values of a multi-dimensional variable are stored with the first index varying slowest.
    struct Variable {
        Vector<unsigned, 2> dimensions;
        Vector<Ref<const CustomProperty>, 1> values;
    };

    using Values = HashMap<AtomString, Variable>;
    using LinkParameterValues = HashMap<AtomString, Ref<const CustomProperty>>;

    const Values& userAgentDefinedValues() const LIFETIME_BOUND;
    void buildValues();

    const AtomString& nameForVariable(UADefinedVariable) const;
    void setValueForVariable(UADefinedVariable, Ref<CSSVariableData>&&);

    void updateSafeAreaInsetVariables();
    void updateFullscreenVariables();
    void updateViewportSegmentVariables();

    std::optional<Values> m_values;

    LinkParameterValues m_linkParameterValues;

    GCOwnedRef<Document> m_document; // The owner (Document -> Style::DocumentScope -> this).
};

} // namespace Style
} // namespace WebCore
