/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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

#import <WebCore/AttributedString.h>
#import <WebCore/FrameIdentifier.h>
#import <WebCore/SimpleRange.h>

namespace WebCore {

class Position;
struct BlockPresentationIntent;

enum class IgnoreUserSelectNone : bool;

// Marks a placeholder for the contents of a remote frame.
WEBCORE_EXPORT NSString *remoteFrameIdentifierAttributeName();

enum class MarkRemoteFrameContentPositions : bool { No, Yes };

WEBCORE_EXPORT RetainPtr<NSAttributedString> attributedStringByReplacingRemoteFrameMarkers(RetainPtr<NSAttributedString>&&, const HashMap<FrameIdentifier, AttributedString>& remoteFrameContent);

#if ASSERT_ENABLED
WEBCORE_EXPORT bool containsRemoteFrameContentMarkers(NSAttributedString *);
#endif

enum class TextKit1ListMarkerFormat : bool { No, Yes };

WEBCORE_EXPORT AttributedString attributedString(const SimpleRange&, IgnoreUserSelectNone, MarkRemoteFrameContentPositions = MarkRemoteFrameContentPositions::No, TextKit1ListMarkerFormat = TextKit1ListMarkerFormat::Yes);

// Overrides the __NSPresentationIntentHTMLInterchange default, or stops overriding it if the value is null.
WEBCORE_EXPORT void setPresentationIntentHTMLInterchangeEnabledForTesting(std::optional<bool>);
WEBCORE_EXPORT bool presentationIntentHTMLInterchangeEnabled();

Vector<BlockPresentationIntent> blockPresentationIntentsAtPosition(const Position&);

} // namespace WebCore
