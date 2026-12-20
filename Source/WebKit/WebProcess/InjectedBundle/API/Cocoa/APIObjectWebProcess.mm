/*
 * Copyright (C) 2013-2024 Apple Inc. All rights reserved.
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

#import "config.h"
#import "APIObject.h"

#import "WKWebProcessPlugInBrowserContextControllerInternal.h"
#import "WKWebProcessPlugInCSSStyleDeclarationHandleInternal.h"
#import "WKWebProcessPlugInFrameInternal.h"
#import "WKWebProcessPlugInHitTestResultInternal.h"
#import "WKWebProcessPlugInInternal.h"
#import "WKWebProcessPlugInNodeHandleInternal.h"
#import "WKWebProcessPlugInRangeHandleInternal.h"
#import "WKWebProcessPlugInScriptWorldInternal.h"

namespace API {

void* Object::newWebProcessObject(size_t size, Type type)
{
    SUPPRESS_UNRETAINED_LOCAL CFTypeRef wrapper = nullptr;

    switch (type) {
    case Type::Bundle:
        static_assert(wrapperOwner(Type::Bundle) == WrapperOwner::WebProcess);
        wrapper = allocateWrapper(WKWebProcessPlugInController.class);
        break;

    case Type::BundlePage:
        static_assert(wrapperOwner(Type::BundlePage) == WrapperOwner::WebProcess);
        wrapper = allocateWrapper(WKWebProcessPlugInBrowserContextController.class);
        break;

    case Type::BundleFrame:
        static_assert(wrapperOwner(Type::BundleFrame) == WrapperOwner::WebProcess);
        wrapper = allocateWrapper(WKWebProcessPlugInFrame.class);
        break;

    case Type::BundleHitTestResult:
        static_assert(wrapperOwner(Type::BundleHitTestResult) == WrapperOwner::WebProcess);
        wrapper = allocateWrapper(WKWebProcessPlugInHitTestResult.class);
        break;

    case Type::BundleCSSStyleDeclarationHandle:
        static_assert(wrapperOwner(Type::BundleCSSStyleDeclarationHandle) == WrapperOwner::WebProcess);
        wrapper = allocateWrapper(WKWebProcessPlugInCSSStyleDeclarationHandle.class);
        break;

    case Type::BundleNodeHandle:
        static_assert(wrapperOwner(Type::BundleNodeHandle) == WrapperOwner::WebProcess);
        wrapper = allocateWrapper(WKWebProcessPlugInNodeHandle.class);
        break;

    case Type::BundleRangeHandle:
        static_assert(wrapperOwner(Type::BundleRangeHandle) == WrapperOwner::WebProcess);
        wrapper = allocateWrapper(WKWebProcessPlugInRangeHandle.class);
        break;

    case Type::BundleScriptWorld:
        static_assert(wrapperOwner(Type::BundleScriptWorld) == WrapperOwner::WebProcess);
        wrapper = allocateWrapper(WKWebProcessPlugInScriptWorld.class);
        break;

    default:
        ASSERT_NOT_REACHED();
        wrapper = allocateWKObject([WKObject class], size);
        break;
    }

    return registerWrapperUnderConstruction(wrapper);
}

} // namespace API
