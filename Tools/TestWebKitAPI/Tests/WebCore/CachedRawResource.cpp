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

#include "Helpers/Test.h"
#include <WebCore/CachedRawResource.h>
#include <WebCore/CachedRawResourceClient.h>
#include <WebCore/CachedResourceRequest.h>
#include <WebCore/NetworkLoadMetrics.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/SharedBuffer.h>
#include <pal/SessionID.h>
#include <wtf/MainThread.h>
#include <wtf/RefCounted.h>
#include <wtf/text/StringBuilder.h>

namespace TestWebKitAPI {

using namespace WebCore;

class TestRawResourceClient final : public CachedRawResourceClient, public RefCounted<TestRawResourceClient> {
public:
    static Ref<TestRawResourceClient> create() { return adoptRef(*new TestRawResourceClient); }

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    void setOnDataReceived(Function<void(const SharedBuffer&)>&& callback) { m_onDataReceived = WTF::move(callback); }

    String receivedText() const { return m_received.toStringPreserveCapacity(); }
    unsigned dataReceivedCount() const { return m_dataReceivedCount; }
    bool finished() const { return m_finished; }

private:
    TestRawResourceClient() = default;

    void dataReceived(CachedResource&, const SharedBuffer& buffer) final
    {
        ++m_dataReceivedCount;
        m_received.append(byteCast<Latin1Character>(buffer.span()));
        if (m_onDataReceived)
            m_onDataReceived(buffer);
    }

    void notifyFinished(CachedResource&, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess) final
    {
        m_finished = true;
    }

    StringBuilder m_received;
    unsigned m_dataReceivedCount { 0 };
    bool m_finished { false };
    Function<void(const SharedBuffer&)> m_onDataReceived;
};

static Ref<CachedRawResource> createBufferedRawResource()
{
    WTF::initializeMainThread();

    URL url { "https://example.com/resource"_s };
    ResourceLoaderOptions options;
    options.dataBufferingPolicy = DataBufferingPolicy::BufferData;
    CachedResourceRequest request { ResourceRequest { URL { url } }, options };
    request.setOrigin(SecurityOrigin::create(url));

    Ref resource = adoptRef(*new CachedRawResource(WTF::move(request), CachedResource::Type::RawResource, PAL::SessionID::defaultSessionID(), nullptr));
    resource->setLoading(true);
    return resource;
}

TEST(CachedRawResource, FinishLoadingDeliversAllSegments)
{
    Ref resource = createBufferedRawResource();
    Ref client = TestRawResourceClient::create();
    resource->addClient(client.get());

    SharedBufferBuilder builder;
    builder.append(byteCast<uint8_t>("first-"_span));
    builder.append(byteCast<uint8_t>("second-"_span));
    builder.append(byteCast<uint8_t>("third"_span));
    Ref buffer = builder.takeBuffer();
    ASSERT_GT(buffer->size(), 0u);
    EXPECT_FALSE(buffer->isContiguous());

    static_cast<CachedResource&>(resource.get()).finishLoading(buffer.ptr(), { });

    EXPECT_TRUE(client->finished());
    EXPECT_EQ(client->dataReceivedCount(), 3u);
    EXPECT_EQ(client->receivedText(), "first-second-third"_s);
    EXPECT_EQ(resource->encodedSize(), buffer->size());

    resource->removeClient(client.get());
}

TEST(CachedRawResource, FinishLoadingAfterUpdateBufferDeliversRemainingSegments)
{
    Ref resource = createBufferedRawResource();
    Ref client = TestRawResourceClient::create();
    resource->addClient(client.get());

    SharedBufferBuilder builder;
    builder.append(byteCast<uint8_t>("chunk1-"_span));
    static_cast<CachedResource&>(resource.get()).updateBuffer(*builder.buffer());

    EXPECT_EQ(client->receivedText(), "chunk1-"_s);
    EXPECT_FALSE(client->finished());

    builder.append(byteCast<uint8_t>("chunk2-"_span));
    builder.append(byteCast<uint8_t>("chunk3"_span));
    Ref completeBuffer = builder.takeBuffer();
    EXPECT_FALSE(completeBuffer->isContiguous());
    static_cast<CachedResource&>(resource.get()).finishLoading(completeBuffer.ptr(), { });

    EXPECT_TRUE(client->finished());
    EXPECT_EQ(client->dataReceivedCount(), 3u);
    EXPECT_EQ(client->receivedText(), "chunk1-chunk2-chunk3"_s);
    EXPECT_EQ(resource->encodedSize(), completeBuffer->size());

    resource->removeClient(client.get());
}

TEST(CachedRawResource, DelayedFinishLoadingDeliversAllRemainingSegments)
{
    Ref resource = createBufferedRawResource();
    Ref client = TestRawResourceClient::create();
    resource->addClient(client.get());

    SharedBufferBuilder firstBuilder;
    firstBuilder.append(byteCast<uint8_t>("part1-"_span));
    Ref firstBuffer = firstBuilder.takeBuffer();

    SharedBufferBuilder finalBuilder;
    finalBuilder.append(byteCast<uint8_t>("part1-"_span));
    finalBuilder.append(byteCast<uint8_t>("part2-"_span));
    finalBuilder.append(byteCast<uint8_t>("part3"_span));
    Ref finalBuffer = finalBuilder.takeBuffer();
    EXPECT_FALSE(finalBuffer->isContiguous());

    bool triggeredNestedFinish = false;
    client->setOnDataReceived([&](const SharedBuffer&) {
        if (triggeredNestedFinish)
            return;
        triggeredNestedFinish = true;
        // Simulate a nested runloop receiving additional chunks and finishing before updateBuffer returns.
        static_cast<CachedResource&>(resource.get()).updateBuffer(finalBuffer.get());
        static_cast<CachedResource&>(resource.get()).finishLoading(finalBuffer.ptr(), { });
    });

    static_cast<CachedResource&>(resource.get()).updateBuffer(firstBuffer.get());

    EXPECT_TRUE(triggeredNestedFinish);
    EXPECT_TRUE(client->finished());
    EXPECT_EQ(client->dataReceivedCount(), 3u);
    EXPECT_EQ(client->receivedText(), "part1-part2-part3"_s);
    EXPECT_EQ(resource->encodedSize(), finalBuffer->size());

    resource->removeClient(client.get());
}

} // namespace TestWebKitAPI
