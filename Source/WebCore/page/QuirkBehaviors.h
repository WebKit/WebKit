/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include <WebCore/QuirkBehaviorID.h>
#include <WebCore/QuirkMatchPattern.h>
#include <wtf/Borrow.h>
#include <wtf/OptionSet.h>
#include <wtf/Vector.h>
#include <wtf/text/TextStream.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

enum class QuirkParametersNeeded : uint8_t {
    NeedsScript = 1 << 0,
    NeedsUserAgent = 1 << 1,
    NeedsChromeCompatibilityVersion = 1 << 2,
    NeedsCookieNames = 1 << 3,
    NeedsStyleSheet = 1 << 4,
    NeedsStyleOverride = 1 << 5,
};

enum class QuirkConditionsSupported : uint8_t {
    ElementSelector = 1 << 0,
    SecondaryURL = 1 << 1,
    DocumentSelector = 1 << 2,
    ComputedStyle = 1 << 3,
};

struct QuirkStyleDeclaration {
    String longhandProperty;
    String value;

    friend bool operator==(const QuirkStyleDeclaration&, const QuirkStyleDeclaration&) = default;
};

WEBCORE_EXPORT TextStream& operator<<(TextStream&, const QuirkStyleDeclaration&);

struct QuirkBehaviorDeclaration {
    QuirkBehaviorID id;
    bool isAvailable { false };
    OptionSet<QuirkParametersNeeded> quirkParametersNeeded { };
    OptionSet<QuirkConditionsSupported> quirkConditionsSupported { };
    OptionSet<QuirkConditionsSupported> quirkConditionsNeeded { };
};

struct QuirkBehavior {
    bool secondaryURLConditionMatches(const URLMatchContext& context) const
    {
        return secondaryURL.isEmpty() || anyPatternMatches(borrow(secondaryURL)->span(), context);
    }

    friend bool operator==(const QuirkBehavior&, const QuirkBehavior&) = default;

    QuirkBehaviorID id;

    String script { };
    String userAgent { };
    String chromeCompatibilityVersion { };
    Vector<String> cookieNames { };
    String styleSheet { };
    Vector<QuirkStyleDeclaration> styleOverride { };

    String elementSelector { };
    String documentSelector { };
    Vector<QuirkStyleDeclaration> computedStyle { };
    Vector<QuirkMatchPattern> secondaryURL { };
};

WEBCORE_EXPORT TextStream& operator<<(TextStream&, const QuirkBehavior&);

} // namespace WebCore
