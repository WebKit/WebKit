/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#include "WebKitSharedExportMacros.h"
#include <fcntl.h>
#include <wtf/FileHandle.h>

#if USE(UNIX_DOMAIN_SOCKETS)
#include <wtf/unix/UnixFileDescriptor.h>
#endif

namespace IPC {

class Decoder;
class Encoder;

class SharedFileHandle {
public:
    WEBKIT_SHARED_EXPORT static std::optional<SharedFileHandle> create(FileSystem::FileHandle&&);

#if PLATFORM(COCOA)
    explicit SharedFileHandle(MachSendRight&&);
    MachSendRight toMachSendRight() const;
#endif

#if USE(UNIX_DOMAIN_SOCKETS)
    explicit SharedFileHandle(UnixFileDescriptor&&);
    UnixFileDescriptor toUnixFileDescriptor() const;
#endif

    SharedFileHandle() = default;
    FileSystem::FileHandle release() { return std::exchange(m_handle, { }); }

private:
    explicit SharedFileHandle(FileSystem::FileHandle&& handle)
        : m_handle(WTF::move(handle))
    {
    }

    FileSystem::FileHandle m_handle;
};

} // namespace IPC


