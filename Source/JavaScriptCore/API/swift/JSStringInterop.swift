// Copyright (C) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

#if compiler(>=6.4)

private func withJSString<R>(_ string: String, _ body: (JSStringRef) throws -> R) rethrows -> R {
    let utf16 = Array(string.utf16)
    let jsString = utf16.withUnsafeBufferPointer { buffer in
        // swift-format-ignore: NeverForceUnwrap
        unsafe JSStringCreateWithCharacters(buffer.baseAddress, buffer.count)!
    }
    defer { unsafe JSStringRelease(jsString) }
    return try unsafe body(jsString)
}

func evaluateScriptC(_ source: String, in context: JSContextRef) -> (result: JSValueRef, isException: Bool) {
    unsafe withJSString(source) { script in
        var exception: JSValueRef?
        let result = unsafe JSEvaluateScript(context, script, nil, nil, 0, &exception)
        if let exception = unsafe exception {
            return unsafe (exception, true)
        }
        // swift-format-ignore: NeverForceUnwrap
        return unsafe (result!, false)
    }
}

func globalPropertyValue(_ name: String, in context: JSContextRef) -> JSValueRef {
    unsafe withJSString(name) { property in
        // swift-format-ignore: NeverForceUnwrap
        unsafe JSObjectGetProperty(context, JSContextGetGlobalObject(context), property, nil)!
    }
}

func setGlobalPropertyValue(_ name: String, to value: JSValueRef, in context: JSContextRef) {
    unsafe withJSString(name) { property in
        unsafe JSObjectSetProperty(context, JSContextGetGlobalObject(context), property, value, 0, nil)
    }
}

func makeErrorValue(_ message: String, in context: JSContextRef) -> JSValueRef {
    unsafe withJSString(message) { jsMessage in
        var argument: JSValueRef? = unsafe JSValueMakeString(context, jsMessage)
        // swift-format-ignore: NeverForceUnwrap
        return unsafe JSObjectMakeError(context, 1, &argument, nil)!
    }
}

func valueToString(_ value: JSValueRef, in context: JSContextRef) -> String {
    guard let jsString = unsafe JSValueToStringCopy(context, value, nil) else {
        return ""
    }
    defer { unsafe JSStringRelease(jsString) }
    let buffer = unsafe UnsafeBufferPointer(start: JSStringGetCharactersPtr(jsString), count: JSStringGetLength(jsString))
    return unsafe String(decoding: buffer, as: UTF16.self)
}

#endif // compiler(>=6.4)
