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

#include <wtf/spi/darwin/XPCSPI.h>

#ifdef __cplusplus

#if !defined(__swift__)
// IPC::MessageLog accessor functions for TAPI verification
namespace IPC {
template<size_t> class MessageLog;
struct MessageLogMetadata;
MessageLog<256>& messageLog();
const MessageLogMetadata& messageLogMetadata();
}
#endif

extern "C" {
#endif

// FIXME: Remove these after <rdar://problem/30772033> is fixed.
void NetworkServiceInitializer();
void WebContentServiceInitializer();
void GPUServiceInitializer();
void ModelServiceInitializer();

void ExtensionEventHandler(xpc_connection_t);

// FIXME: Remove "|| PLATFORM(MAC)" once EXTENSIONKIT is enabled on MacOS.
#if USE(EXTENSIONKIT) || PLATFORM(MAC)
// Declared in WKProcessExtension.h for use in extension targets. Must be declared in project
//  headers because the extension targets cannot import the entire WebKit module (rdar://119162443).
@interface WKGrant : NSObject
@end

@interface WKProcessExtension : NSObject
@end
#endif

#ifdef __cplusplus
}
#endif
