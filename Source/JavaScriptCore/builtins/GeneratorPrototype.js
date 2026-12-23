/*
 * Copyright (C) 2015-2016 Yusuke Suzuki <utatane.tea@gmail.com>.
 * Copyright (C) 2016-2024 Apple Inc. All rights reserved.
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

@alwaysInline
function next(value)
{
    "use strict";

    if (!@isGenerator(this))
        @throwTypeError("|this| should be a generator");

    var state = @getGeneratorInternalField(this, @generatorFieldState);
    if (state === @GeneratorStateExecuting)
        @throwTypeError("Generator is executing");

    if (state === @GeneratorStateCompleted)
        return { value: @undefined, done: true };

    @putGeneratorInternalField(this, @generatorFieldState, @GeneratorStateExecuting);

    try {
        value = @getGeneratorInternalField(this, @generatorFieldNext).@call(@getGeneratorInternalField(this, @generatorFieldThis), this, state, value, @GeneratorResumeModeNormal);
    } catch (error) {
        @putGeneratorInternalField(this, @generatorFieldState, @GeneratorStateCompleted);
        throw error;
    }

    var done = @getGeneratorInternalField(this, @generatorFieldState) === @GeneratorStateExecuting;
    if (done)
        @putGeneratorInternalField(this, @generatorFieldState, @GeneratorStateCompleted);
    return { value, done };
}

function return(value)
{
    "use strict";

    if (!@isGenerator(this))
        @throwTypeError("|this| should be a generator");

    var state = @getGeneratorInternalField(this, @generatorFieldState);
    if (state === @GeneratorStateExecuting)
        @throwTypeError("Generator is executing");

    if (state === @GeneratorStateCompleted)
        return { value, done: true };

    @putGeneratorInternalField(this, @generatorFieldState, @GeneratorStateExecuting);

    try {
        value = @getGeneratorInternalField(this, @generatorFieldNext).@call(@getGeneratorInternalField(this, @generatorFieldThis), this, state, value, @GeneratorResumeModeReturn);
    } catch (error) {
        @putGeneratorInternalField(this, @generatorFieldState, @GeneratorStateCompleted);
        throw error;
    }

    var done = @getGeneratorInternalField(this, @generatorFieldState) === @GeneratorStateExecuting;
    if (done)
        @putGeneratorInternalField(this, @generatorFieldState, @GeneratorStateCompleted);
    return { value, done };
}
