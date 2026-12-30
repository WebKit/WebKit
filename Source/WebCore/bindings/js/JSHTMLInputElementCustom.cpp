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
#include "JSHTMLInputElement.h"

#include "HTMLInputElement.h"
#include "JSDOMConvertDate.h"
#include "JSDOMConvertNullable.h"
#include "JSDOMExceptionHandling.h"
#include <JavaScriptCore/DateInstance.h>

namespace WebCore {
using namespace JSC;

// https://html.spec.whatwg.org/multipage/input.html#dom-input-valueasdate
void JSHTMLInputElement::setValueAsDate(JSGlobalObject& lexicalGlobalObject, JSValue value)
{
    auto& vm = JSC::getVM(&lexicalGlobalObject);
    auto throwScope = DECLARE_THROW_SCOPE(vm);

    if (!value.isUndefinedOrNull() && !value.isObject()) {
        throwTypeError(&lexicalGlobalObject, throwScope, "The provided value is not a Date"_s);
        return;
    }

    Ref input = wrapped();
    if (!input->isDateField() && !input->isMonthField() && !input->isTimeField() && !input->isWeekField()) {
        propagateException(lexicalGlobalObject, throwScope, Exception { ExceptionCode::InvalidStateError });
        return;
    }

    if (!value.isUndefinedOrNull() && !value.inherits<DateInstance>()) {
        throwTypeError(&lexicalGlobalObject, throwScope, "The provided value is not a Date"_s);
        return;
    }

    auto date = convert<IDLNullable<IDLDate>>(lexicalGlobalObject, value);
    if (date.hasException(throwScope)) [[unlikely]]
        return;

    auto result = input->setValueAsDate(date.releaseReturnValue());
    if (result.hasException()) [[unlikely]]
        propagateException(lexicalGlobalObject, throwScope, result.releaseException());
}

} // namespace WebCore
