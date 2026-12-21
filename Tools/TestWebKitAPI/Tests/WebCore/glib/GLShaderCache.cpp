/*
 * Copyright (C) 2026 Igalia S.L.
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
#include <WebCore/GLContext.h>
#include <WebCore/GLDisplay.h>
#include <WebCore/GLShaderCache.h>
#include <WebCore/PlatformDisplaySurfaceless.h>

#if USE(LIBEPOXY)
#include <epoxy/gl.h>
#else
#include <GLES2/gl2.h>
#endif

namespace TestWebKitAPI {

using namespace WebCore;

static Vector<uint8_t> makeKey(unsigned index)
{
    Vector<uint8_t> key(FillWith { }, 20, 0);
    for (unsigned i = 0; i < sizeof(index); ++i)
        key[i] = (index >> (8 * i)) & 0xff;
    return key;
}

static size_t get(const Vector<uint8_t>& key, Vector<uint8_t>& buffer)
{
    return GLShaderCache::singleton().get(key.span(), buffer.mutableSpan());
}

static GLuint compileShader(GLenum type, const char* source)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    return shader;
}

static void recreateSharedDisplay()
{
    PlatformDisplay::destroySharedDisplay();
    PlatformDisplay::setSharedDisplay(PlatformDisplaySurfaceless::create());
}

class GLShaderCacheTest : public testing::Test {
public:
    void SetUp() final { GLShaderCache::singleton().releaseMemory(WTF::Critical::Yes); }
    void TearDown() final { GLShaderCache::singleton().releaseMemory(WTF::Critical::Yes); }
};

TEST_F(GLShaderCacheTest, SetAndGet)
{
    auto& cache = GLShaderCache::singleton();
    Vector<uint8_t> value(FillWith { }, 100, 7);
    cache.set(makeKey(1).span(), value.span());

    Vector<uint8_t> buffer(FillWith { }, GLShaderCache::maximumValueSize, 0);
    EXPECT_EQ(get(makeKey(1), buffer), 100u);
    EXPECT_TRUE(equalSpans(buffer.span().first(100), value.span()));
    EXPECT_EQ(get(makeKey(2), buffer), 0u);

    Vector<uint8_t> newValue(FillWith { }, 50, 9);
    cache.set(makeKey(1).span(), newValue.span());
    EXPECT_EQ(get(makeKey(1), buffer), 50u);
    EXPECT_TRUE(equalSpans(buffer.span().first(50), newValue.span()));
}

TEST_F(GLShaderCacheTest, GetWithSmallBuffer)
{
    Vector<uint8_t> value(FillWith { }, 100, 7);
    GLShaderCache::singleton().set(makeKey(1).span(), value.span());

    Vector<uint8_t> emptyBuffer;
    EXPECT_EQ(get(makeKey(1), emptyBuffer), 100u);

    Vector<uint8_t> smallBuffer(FillWith { }, 99, 0);
    EXPECT_EQ(get(makeKey(1), smallBuffer), 0u);
    EXPECT_FALSE(smallBuffer.span().front());
    EXPECT_FALSE(smallBuffer.span().back());
}

TEST_F(GLShaderCacheTest, RejectsInvalidEntries)
{
    auto& cache = GLShaderCache::singleton();
    Vector<uint8_t> tooLargeValue(FillWith { }, GLShaderCache::maximumValueSize + 1, 1);
    cache.set(makeKey(1).span(), tooLargeValue.span());
    cache.set(makeKey(2).span(), { });
    Vector<uint8_t> value(FillWith { }, 10, 1);
    cache.set({ }, value.span());
    Vector<uint8_t> tooLargeKey(FillWith { }, GLShaderCache::maximumKeySize + 1, 1);
    cache.set(tooLargeKey.span(), value.span());

    Vector<uint8_t> buffer(FillWith { }, GLShaderCache::maximumValueSize, 0);
    Vector<uint8_t> emptyBuffer;
    EXPECT_EQ(get(makeKey(1), emptyBuffer), 0u);
    EXPECT_EQ(get(makeKey(2), emptyBuffer), 0u);
    EXPECT_EQ(get(tooLargeKey, emptyBuffer), 0u);

    Vector<uint8_t> largestValue(FillWith { }, GLShaderCache::maximumValueSize, 1);
    cache.set(makeKey(3).span(), largestValue.span());
    EXPECT_EQ(get(makeKey(3), buffer), GLShaderCache::maximumValueSize);
}

TEST_F(GLShaderCacheTest, EvictsLeastRecentlyUsed)
{
    auto& cache = GLShaderCache::singleton();
    Vector<uint8_t> value(FillWith { }, GLShaderCache::maximumValueSize, 1);
    size_t entrySize = makeKey(0).size() + value.size();
    unsigned capacity = GLShaderCache::maximumSize / entrySize;

    for (unsigned i = 0; i < capacity; ++i)
        cache.set(makeKey(i).span(), value.span());

    Vector<uint8_t> emptyBuffer;
    EXPECT_EQ(get(makeKey(0), emptyBuffer), value.size());

    cache.set(makeKey(capacity).span(), value.span());
    cache.set(makeKey(capacity + 1).span(), value.span());

    EXPECT_EQ(get(makeKey(0), emptyBuffer), value.size());
    EXPECT_EQ(get(makeKey(1), emptyBuffer), 0u);
    EXPECT_EQ(get(makeKey(2), emptyBuffer), 0u);
    EXPECT_EQ(get(makeKey(3), emptyBuffer), value.size());
    EXPECT_EQ(get(makeKey(capacity + 1), emptyBuffer), value.size());
}

TEST_F(GLShaderCacheTest, AddEntries)
{
    auto& cache = GLShaderCache::singleton();
    Vector<uint8_t> value(FillWith { }, 10, 1);
    cache.set(makeKey(1).span(), value.span());

    Vector<GLShaderCache::Entry> entries;
    entries.append({ makeKey(1), Vector<uint8_t>(FillWith { }, 20, 2) });
    entries.append({ makeKey(2), Vector<uint8_t>(FillWith { }, 30, 3) });
    entries.append({ makeKey(3), Vector<uint8_t>(FillWith { }, GLShaderCache::maximumValueSize + 1, 4) });
    entries.append({ { }, Vector<uint8_t>(FillWith { }, 30, 5) });
    cache.addEntries(WTF::move(entries));

    Vector<uint8_t> emptyBuffer;
    EXPECT_EQ(get(makeKey(1), emptyBuffer), 10u);
    EXPECT_EQ(get(makeKey(2), emptyBuffer), 30u);
    EXPECT_EQ(get(makeKey(3), emptyBuffer), 0u);
}

TEST_F(GLShaderCacheTest, ReleaseMemory)
{
    auto& cache = GLShaderCache::singleton();
    Vector<uint8_t> value(FillWith { }, GLShaderCache::maximumValueSize, 1);
    size_t entrySize = makeKey(0).size() + value.size();
    unsigned capacity = GLShaderCache::maximumSize / entrySize;
    for (unsigned i = 0; i < capacity; ++i)
        cache.set(makeKey(i).span(), value.span());

    cache.releaseMemory(WTF::Critical::No);
    Vector<uint8_t> emptyBuffer;
    unsigned remaining = 0;
    for (unsigned i = 0; i < capacity; ++i) {
        if (get(makeKey(i), emptyBuffer))
            remaining++;
    }
    EXPECT_GT(remaining, 0u);
    EXPECT_LE(remaining * entrySize, GLShaderCache::maximumSize / 4);
    EXPECT_EQ(get(makeKey(capacity - 1), emptyBuffer), value.size());

    cache.releaseMemory(WTF::Critical::Yes);
    for (unsigned i = 0; i < capacity; ++i)
        EXPECT_EQ(get(makeKey(i), emptyBuffer), 0u);
}

static Vector<GLShaderCache::Entry> makeEntries(unsigned count)
{
    Vector<GLShaderCache::Entry> entries;
    for (unsigned i = 0; i < count; ++i)
        entries.append({ makeKey(i), Vector<uint8_t>(FillWith { }, 10 + i, i) });
    return entries;
}

static Ref<SharedMemory> makeSharedMemory(std::span<const uint8_t> data)
{
    RefPtr sharedMemory = SharedMemory::allocate(data.size());
    RELEASE_ASSERT(sharedMemory);
    memcpySpan(sharedMemory->mutableSpan(), data);
    return sharedMemory.releaseNonNull();
}

TEST_F(GLShaderCacheTest, EncodeAndDecodeEntries)
{
    auto entries = makeEntries(3);
    auto data = GLShaderCache::encodeEntries(entries.span());
    auto decodedEntries = GLShaderCache::decodeEntries(data.span());
    ASSERT_TRUE(decodedEntries);
    ASSERT_EQ(decodedEntries->size(), entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        EXPECT_TRUE(equalSpans(decodedEntries->at(i).first, entries[i].first.span()));
        EXPECT_TRUE(equalSpans(decodedEntries->at(i).second, entries[i].second.span()));
    }

    auto emptyData = GLShaderCache::encodeEntries({ });
    auto decodedEmptyEntries = GLShaderCache::decodeEntries(emptyData.span());
    ASSERT_TRUE(decodedEmptyEntries);
    EXPECT_TRUE(decodedEmptyEntries->isEmpty());
}

TEST_F(GLShaderCacheTest, DecodeRejectsInvalidData)
{
    auto data = GLShaderCache::encodeEntries(makeEntries(3).span());
    EXPECT_FALSE(GLShaderCache::decodeEntries({ }));
    EXPECT_FALSE(GLShaderCache::decodeEntries(data.span().first(data.size() - 1)));

    auto corruptedData = data;
    corruptedData[corruptedData.size() / 2] ^= 0xff;
    EXPECT_FALSE(GLShaderCache::decodeEntries(corruptedData.span()));

    Vector<GLShaderCache::Entry> invalidEntries;
    invalidEntries.append({ makeKey(1), Vector<uint8_t>(FillWith { }, GLShaderCache::maximumValueSize + 1, 1) });
    auto invalidData = GLShaderCache::encodeEntries(invalidEntries.span());
    EXPECT_FALSE(GLShaderCache::decodeEntries(invalidData.span()));
}

TEST_F(GLShaderCacheTest, SharedEntries)
{
    auto& cache = GLShaderCache::singleton();
    auto entries = makeEntries(3);
    auto data = GLShaderCache::encodeEntries(entries.span());
    EXPECT_FALSE(cache.setSharedEntries(makeSharedMemory(data.span().first(data.size() - 1))));
    ASSERT_TRUE(cache.setSharedEntries(makeSharedMemory(data.span())));

    Vector<uint8_t> buffer(FillWith { }, GLShaderCache::maximumValueSize, 0);
    for (auto& [key, value] : entries) {
        EXPECT_EQ(get(key, buffer), value.size());
        EXPECT_TRUE(equalSpans(buffer.span().first(value.size()), value.span()));
    }
    EXPECT_EQ(get(makeKey(3), buffer), 0u);
    EXPECT_EQ(cache.size(), 0u);

    cache.set(entries[0].first.span(), entries[0].second.span());
    Vector<GLShaderCache::Entry> sharedEntries;
    sharedEntries.append({ entries[1].first, Vector<uint8_t>(FillWith { }, 5, 42) });
    cache.addEntries(WTF::move(sharedEntries));
    EXPECT_EQ(cache.size(), 0u);
    EXPECT_EQ(get(entries[1].first, buffer), entries[1].second.size());

    Vector<uint8_t> newValue(FillWith { }, 7, 99);
    cache.set(entries[2].first.span(), newValue.span());
    EXPECT_GT(cache.size(), 0u);
    EXPECT_EQ(get(entries[2].first, buffer), newValue.size());
    EXPECT_TRUE(equalSpans(buffer.span().first(newValue.size()), newValue.span()));

    cache.releaseMemory(WTF::Critical::Yes);
    for (auto& [key, value] : entries)
        EXPECT_EQ(get(key, buffer), 0u);
}

TEST_F(GLShaderCacheTest, StoresEntriesOfTheDriver)
{
    auto& cache = GLShaderCache::singleton();
    if (!cache.isEnabled())
        cache.enable(nullptr);

    recreateSharedDisplay();
    auto& display = PlatformDisplay::sharedDisplay();
    if (!display.glDisplay().extensions().ANDROID_blob_cache)
        GTEST_SKIP() << "EGL_ANDROID_blob_cache is not supported";

    auto* context = display.sharingGLContext();
    ASSERT_NE(context, nullptr);
    {
        GLContext::ScopedGLContextCurrent scopedCurrent(*context);
        GLuint vertexShader = compileShader(GL_VERTEX_SHADER, "attribute vec4 position; void main() { gl_Position = position; }");
        GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER, "#ifdef GL_ES\nprecision mediump float;\n#endif\nvoid main() { gl_FragColor = vec4(0.25, 0.5, 0.75, 1.0); }");
        GLuint program = glCreateProgram();
        glAttachShader(program, vertexShader);
        glAttachShader(program, fragmentShader);
        glLinkProgram(program);
        GLint linkStatus = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
        EXPECT_EQ(linkStatus, GL_TRUE);
        glDeleteProgram(program);
        glDeleteShader(fragmentShader);
        glDeleteShader(vertexShader);
    }
    recreateSharedDisplay();

    EXPECT_GT(cache.size(), 0u);
}

} // namespace TestWebKitAPI
