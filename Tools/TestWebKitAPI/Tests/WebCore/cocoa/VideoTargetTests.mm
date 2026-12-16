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

#if HAVE(SWIFT_MEDIA_FRAMEWORK)

#include "Helpers/Test.h"
#include <WebCore/VideoTargetCocoa.h>

namespace TestWebKitAPI {

using WebCore::VideoTargetCocoa;

TEST(VideoTargetCocoa, RejectsAnEmptyDictionary)
{
    xpc_object_t notAnEndpoint = xpc_dictionary_create_empty();

    EXPECT_EQ(nullptr, VideoTargetCocoa::create(notAnEndpoint).get());
}

TEST(VideoTargetCocoa, RejectsAnObjectThatIsNotADictionary)
{
    xpc_object_t notAnEndpoint = xpc_null_create();

    EXPECT_EQ(nullptr, VideoTargetCocoa::create(notAnEndpoint).get());
}

TEST(VideoTargetCocoa, RejectsADictionaryWithAnIdThatIsNotAUUID)
{
    xpc_object_t notAnEndpoint = xpc_dictionary_create_empty();
    xpc_dictionary_set_string(notAnEndpoint, "id", "not a uuid");

    EXPECT_EQ(nullptr, VideoTargetCocoa::create(notAnEndpoint).get());
}

} // namespace TestWebKitAPI

#endif // HAVE(SWIFT_MEDIA_FRAMEWORK)
