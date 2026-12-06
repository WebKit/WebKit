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

#include "config.h"
#include "QuirkBehaviors.h"

#include <wtf/text/TextStream.h>

namespace WebCore {

TextStream& operator<<(TextStream& textStream, const QuirkStyleDeclaration& declaration)
{
    return textStream << declaration.longhandProperty << ": " << declaration.value;
}

TextStream& operator<<(TextStream& textStream, const QuirkBehavior& quirkBehavior)
{
    textStream << WTF::enumName(quirkBehavior.id);
    const auto printIfExists = [&](ASCIILiteral name, const auto& object, auto projection) {
        const auto& field = std::invoke(projection, object);
        if constexpr (WTF::StringImplPointerLike<std::remove_cvref_t<decltype(field)>>) {
            if (WTF::isEmpty(field))
                return;
        } else if (field.isEmpty())
            return;
        textStream << "\n    " << name << ": " << field;
    };

    printIfExists("script"_s, quirkBehavior, &QuirkBehavior::script);
    printIfExists("userAgent"_s, quirkBehavior, &QuirkBehavior::userAgent);
    printIfExists("chromeCompatibilityVersion"_s, quirkBehavior, &QuirkBehavior::chromeCompatibilityVersion);
    printIfExists("cookieNames"_s, quirkBehavior, &QuirkBehavior::cookieNames);
    printIfExists("styleSheet"_s, quirkBehavior, &QuirkBehavior::styleSheet);
    printIfExists("styleOverride"_s, quirkBehavior, &QuirkBehavior::styleOverride);
    printIfExists("elementSelector"_s, quirkBehavior, &QuirkBehavior::elementSelector);
    printIfExists("documentSelector"_s, quirkBehavior, &QuirkBehavior::documentSelector);
    printIfExists("computedStyle"_s, quirkBehavior, &QuirkBehavior::computedStyle);
    printIfExists("secondaryURL"_s, quirkBehavior, &QuirkBehavior::secondaryURL);

    return textStream;
}

} // namespace WebCore
