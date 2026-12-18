/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include <wtf/SHA1.h>
#include <wtf/StdLibExtras.h>
#include <wtf/Vector.h>
#include <wtf/text/CString.h>

namespace TestWebKitAPI {

static void expectSHA1(const ASCIICString& input, int repeat, const ASCIICString& expected)
{
    SHA1 sha1;
    for (int i = 0; i < repeat; ++i)
        sha1.addBytes(std::as_bytes(input.span()));
    ASCIICString actual = sha1.computeHexDigest();

    ASSERT_EQ(expected.length(), actual.length());
    ASSERT_STREQ(expected.data(), actual.data());
}

TEST(WTF_SHA1, Computation)
{
    // Examples taken from sample code in RFC 3174.
    expectSHA1("abc"_s, 1, "A9993E364706816ABA3E25717850C26C9CD0D89D"_s);
    expectSHA1("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"_s, 1, "84983E441C3BD26EBAAE4AA1F95129E5E54670F1"_s);
    expectSHA1("a"_s, 1000000, "34AA973CD4C4DAA4F61EEB2BDBAD27316534016F"_s);
    expectSHA1("0123456701234567012345670123456701234567012345670123456701234567"_s, 10, "DEA356A2CDDD90C7A7ECEDC5EBB563934F460452"_s);
}

TEST(WTF_SHA1, ChunkedInput)
{
    Vector<uint8_t> input(100000, [](size_t i) {
        return static_cast<uint8_t>(i % 251);
    });
    for (size_t chunkSize : { 1, 7, 63, 64, 65, 1000, 100000 }) {
        SHA1 sha1;
        for (size_t i = 0; i < input.size(); i += chunkSize)
            sha1.addBytes(input.subspan(i, std::min(chunkSize, input.size() - i)));
        EXPECT_STREQ("23A1065A0F6A485119049BF2799179DD0154EFBB", sha1.computeHexDigest().data()) << "chunk size " << chunkSize;
    }
}

#if !PLATFORM(COCOA)
// CommonCrypto does not reset the context after computing the hash, so reuse is only supported on non-Cocoa ports.
TEST(WTF_SHA1, ReuseAfterComputeHash)
{
    Vector<uint8_t> input { 'a', 'b', 'c' };
    SHA1 sha1;
    for (int i = 0; i < 3; ++i) {
        sha1.addBytes(input.span());
        EXPECT_STREQ("A9993E364706816ABA3E25717850C26C9CD0D89D", sha1.computeHexDigest().data()) << "iteration " << i;
    }
}
#endif

} // namespace TestWebKitAPI
