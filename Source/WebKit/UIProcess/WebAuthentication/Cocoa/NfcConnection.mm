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

#import "config.h"
#import "NfcConnection.h"

#if ENABLE(WEB_AUTHN) && HAVE(NEAR_FIELD)

#import "NfcService.h"
#import "WKNFReaderSessionDelegate.h"
#import <WebCore/FidoConstants.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/StdLibExtras.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/Base64.h>

namespace WebKit {
using namespace fido;

namespace {
inline bool compareVersion(NSData *data, std::span<const uint8_t> version)
{
    return data && equalSpans(span(data), version);
}

class NFReaderSessionWrapper final : public NfcReaderSession {
public:
    static Ref<NFReaderSessionWrapper> create(RetainPtr<NFReaderSession>&& session)
    {
        return adoptRef(*new NFReaderSessionWrapper(WTF::move(session)));
    }

private:
    explicit NFReaderSessionWrapper(RetainPtr<NFReaderSession>&& session)
        : m_session(WTF::move(session))
    {
    }

    void setDelegate(WKNFReaderSessionDelegate *delegate) final
    {
        [m_session setDelegate:delegate];
    }

    void startPolling() final
    {
        NSError *error = nil;
        [m_session startPollingWithError:&error];
        if (error)
            LOG_ERROR("Couldn't start NFC reader polling: %@", error);
    }

    void stopPolling() final
    {
        [m_session stopPolling];
    }

    bool connectTag(NFTag *tag) final
    {
        return [m_session connectTag:tag];
    }

    void disconnectTag() final
    {
        [m_session disconnectTag];
    }

    RetainPtr<NSData> transceive(NSData *data) final
    {
        return [m_session transceive:data];
    }

    void endSession() final
    {
        [m_session endSession];
    }

    void endSessionWithCompletionHandler(Function<void()>&& completionHandler) final
    {
        [m_session endSessionWithCompletion:makeBlockPtr([completionHandler = WTF::move(completionHandler)] mutable {
            completionHandler();
        }).get()];
    }

    const RetainPtr<NFReaderSession> m_session;
};

// Confirm the FIDO applet is avaliable.
// https://fidoalliance.org/specs/fido-v2.0-ps-20190130/fido-client-to-authenticator-protocol-v2.0-ps-20190130.html#nfc-applet-selection
static bool trySelectFidoApplet(NfcReaderSession& session)
{
    RetainPtr versionData = session.transceive(toNSData(std::span { kCtapNfcAppletSelectionCommand }).get());
    if (compareVersion(versionData.get(), std::span { kCtapNfcAppletSelectionU2f })
        || compareVersion(versionData.get(), std::span { kCtapNfcAppletSelectionCtap }))
        return true;

    // Some legacy U2F keys such as Google T1 Titan don't understand the FIDO applet command. Instead,
    // they are configured to only have the FIDO applet. Therefore, when the above command fails, we
    // use U2F_VERSION command to double check if the connected tag can actually speak U2F, indicating
    // we are interacting with one of these legacy keys.
    versionData = session.transceive(toNSData(std::span { kCtapNfcU2fVersionCommand }).get());
    if (compareVersion(versionData.get(), std::span { kCtapNfcAppletSelectionU2f }))
        return true;

    return false;
}

} // namespace

Ref<NfcConnection> NfcConnection::create(RetainPtr<NFReaderSession>&& session, NfcService& service)
{
    return create(NFReaderSessionWrapper::create(WTF::move(session)), service);
}

Ref<NfcConnection> NfcConnection::create(Ref<NfcReaderSession>&& session, NfcService& service)
{
    return adoptRef(*new NfcConnection(WTF::move(session), service));
}

NfcConnection::NfcConnection(Ref<NfcReaderSession>&& session, NfcService& service)
    : m_session(WTF::move(session))
    , m_delegate(adoptNS([[WKNFReaderSessionDelegate alloc] initWithConnection:*this]))
    , m_service(service)
    , m_retryTimer(RunLoop::mainSingleton(), "NfcConnection::RetryTimer"_s, this, &NfcConnection::startPolling)
{
    m_session->setDelegate(m_delegate.get());
    startPolling();
}

NfcConnection::~NfcConnection()
{
    stop();
}

Vector<uint8_t> NfcConnection::transact(Vector<uint8_t>&& dataMoveIn) const
{
    const auto data = WTF::move(dataMoveIn);
    // The method will return an empty NSData if the tag is disconnected.
    RetainPtr responseData = m_session->transceive(toNSData(data.span()).get());
    return makeVector(responseData.get());
}

void NfcConnection::stop() const
{
    m_session->disconnectTag();
    m_session->stopPolling();
    m_session->endSession();
}

void NfcConnection::stopWithCompletionHandler(Function<void()>&& completionHandler)
{
    m_session->disconnectTag();
    m_session->stopPolling();
    m_session->endSessionWithCompletionHandler(WTF::move(completionHandler));
}

void NfcConnection::didDetectTags(NSArray *tags)
{
    RefPtr service = m_service.get();
    if (!service || !tags.count)
        return;

    // A physical NFC tag could have multiple interfaces.
    // Therefore, we use tagID to detect if there are multiple physical tags.
    RetainPtr<NSData> tagID = ((NFTag *)tags[0]).tagID;
    for (NFTag *tag : tags) {
        if ([tagID isEqualToData:retainPtr(tag.tagID).get()])
            continue;
        service->didDetectMultipleTags();
        restartPolling();
        return;
    }

    // FIXME(203234): Tell users to switch to a different tag if the tag is not supported or can't speak U2F/FIDO2.
    for (NFTag *tag : tags) {
        // FIDO tag is ISO-DEP which can be Tag4A, Tag4B, and DESFIRE (Tag4A).
        if ((tag.type != NFTagTypeGeneric4A && tag.type != NFTagTypeGeneric4B && tag.type != NFTagTypeMiFareDESFire) || !m_session->connectTag(tag))
            continue;

        if (!trySelectFidoApplet(m_session.get())) {
            m_session->disconnectTag();
            continue;
        }

        service->didConnectTag();
        return;
    }
    restartPolling();
}

// NearField polling is a one shot polling. It halts after tags are detected.
// Therefore, a restart process is needed to resume polling after error.
void NfcConnection::restartPolling()
{
    m_session->stopPolling();
    m_retryTimer.startOneShot(1_s); // Magic number to give users enough time for reactions.
}

void NfcConnection::startPolling()
{
    m_session->startPolling();
}

} // namespace WebKit

#endif // ENABLE(WEB_AUTHN) && HAVE(NEAR_FIELD)
