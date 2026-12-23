/*
 * Copyright (C) 2015 Yusuke Suzuki <utatane.tea@gmail.com>.
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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
#include "GeneratorPrototype.h"

#include "FunctionExecutable.h"
#include "IteratorOperations.h"
#include "JSCInlines.h"
#include "JSGenerator.h"

namespace JSC {

static JSC_DECLARE_HOST_FUNCTION(generatorPrototypeThrow);

} // namespace JSC

#include "GeneratorPrototype.lut.h"

namespace JSC {

const ClassInfo GeneratorPrototype::s_info = { "Generator"_s, &Base::s_info, &generatorPrototypeTable, nullptr, CREATE_METHOD_TABLE(GeneratorPrototype) };

/* Source for GeneratorPrototype.lut.h
@begin generatorPrototypeTable
  next      JSBuiltin                  DontEnum|Function 1
  return    JSBuiltin                  DontEnum|Function 1
  throw     generatorPrototypeThrow    DontEnum|Function 1
@end
*/

void GeneratorPrototype::finishCreation(VM& vm)
{
    Base::finishCreation(vm);
    ASSERT(inherits(info()));
    JSC_TO_STRING_TAG_WITHOUT_TRANSITION();
}

JSC_DEFINE_HOST_FUNCTION(generatorPrototypeThrow, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    auto* generator = dynamicDowncast<JSGenerator>(callFrame->thisValue());
    if (!generator) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "|this| should be a generator"_s);

    int32_t state = generator->state();
    if (state == static_cast<int32_t>(JSGenerator::State::Executing)) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Generator is executing"_s);

    JSValue exception = callFrame->argument(0);
    if (state == static_cast<int32_t>(JSGenerator::State::Init)) {
        generator->setState(static_cast<int32_t>(JSGenerator::State::Completed));
        throwException(globalObject, scope, exception);
        return { };
    }
    if (state == static_cast<int32_t>(JSGenerator::State::Completed)) {
        throwException(globalObject, scope, exception);
        return { };
    }

    generator->setState(static_cast<int32_t>(JSGenerator::State::Executing));

    JSValue nextFunction = generator->next();
    auto callData = JSC::getCallData(nextFunction);
    ASSERT(callData.type != CallData::Type::None);

    auto arguments = WTF::toArray<EncodedJSValue>({
        JSValue::encode(generator),
        JSValue::encode(jsNumber(state)),
        JSValue::encode(exception),
        JSValue::encode(jsNumber(static_cast<int32_t>(JSGenerator::ResumeMode::ThrowMode))),
    });

    JSValue value = call(globalObject, nextFunction, callData, generator->thisValue(), ArgList { arguments.data(), arguments.size() });
    if (scope.exception()) [[unlikely]] {
        generator->setState(static_cast<int32_t>(JSGenerator::State::Completed));
        return { };
    }

    bool done = generator->state() == static_cast<int32_t>(JSGenerator::State::Executing);
    if (done)
        generator->setState(static_cast<int32_t>(JSGenerator::State::Completed));
    return JSValue::encode(createIteratorResultObject(globalObject, value, done));
}

} // namespace JSC
