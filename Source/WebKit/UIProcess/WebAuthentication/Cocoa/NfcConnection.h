/*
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

#if ENABLE(WEB_AUTHN) && HAVE(NEAR_FIELD)

#include <wtf/Function.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RetainPtr.h>
#include <wtf/RunLoop.h>

OBJC_CLASS NFReaderSession;
OBJC_CLASS NFTag;
OBJC_CLASS NSArray;
OBJC_CLASS NSData;
OBJC_CLASS WKNFReaderSessionDelegate;

namespace WebKit {

class NfcService;

// The NFReaderSession operations used by NfcConnection. This allows MockNfcService to provide
// its own session instead of a real NFReaderSession.
class NfcReaderSession : public RefCounted<NfcReaderSession> {
public:
    virtual ~NfcReaderSession() = default;

    virtual void setDelegate(WKNFReaderSessionDelegate *) = 0;
    virtual void startPolling() = 0;
    virtual void stopPolling() = 0;
    virtual bool connectTag(NFTag *) = 0;
    virtual void disconnectTag() = 0;
    virtual RetainPtr<NSData> transceive(NSData *) = 0;
    virtual void endSession() = 0;
    virtual void endSessionWithCompletionHandler(Function<void()>&&) = 0;
};

class NfcConnection : public RefCountedAndCanMakeWeakPtr<NfcConnection> {
public:
    static Ref<NfcConnection> create(RetainPtr<NFReaderSession>&&, NfcService&);
    static Ref<NfcConnection> create(Ref<NfcReaderSession>&&, NfcService&);
    ~NfcConnection();

    Vector<uint8_t> transact(Vector<uint8_t>&& data) const;
    void stop() const;
    void stopWithCompletionHandler(Function<void()>&&);

    // For WKNFReaderSessionDelegate
    void didDetectTags(NSArray *);

private:
    NfcConnection(Ref<NfcReaderSession>&&, NfcService&);

    void restartPolling();
    void startPolling();

    const Ref<NfcReaderSession> m_session;
    const RetainPtr<WKNFReaderSessionDelegate> m_delegate;
    WeakPtr<NfcService> m_service;
    RunLoop::Timer m_retryTimer;
};

} // namespace WebKit

#endif // ENABLE(WEB_AUTHN) && HAVE(NEAR_FIELD)
