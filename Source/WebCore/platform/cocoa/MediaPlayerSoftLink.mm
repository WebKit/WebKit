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

#import "config.h"

#if PLATFORM(COCOA)

#import <wtf/SoftLinking.h>

SOFT_LINK_FRAMEWORK_FOR_SOURCE(WebCore, MediaPlayer)

SOFT_LINK_CLASS_FOR_SOURCE(WebCore, MediaPlayer, MPChangePlaybackPositionCommandEvent)
SOFT_LINK_CLASS_FOR_SOURCE(WebCore, MediaPlayer, MPMediaItemArtwork)
SOFT_LINK_CLASS_FOR_SOURCE(WebCore, MediaPlayer, MPNowPlayingInfoCenter)
SOFT_LINK_CLASS_FOR_SOURCE(WebCore, MediaPlayer, MPRemoteCommandCenter)
SOFT_LINK_CLASS_FOR_SOURCE(WebCore, MediaPlayer, MPSeekCommandEvent)
SOFT_LINK_CLASS_FOR_SOURCE(WebCore, MediaPlayer, MPSkipIntervalCommandEvent)

SOFT_LINK_CONSTANT_FOR_SOURCE(WebCore, MediaPlayer, MPMediaItemPropertyAlbumTitle, NSString *)
SOFT_LINK_CONSTANT_FOR_SOURCE(WebCore, MediaPlayer, MPMediaItemPropertyArtist, NSString *)
SOFT_LINK_CONSTANT_FOR_SOURCE(WebCore, MediaPlayer, MPMediaItemPropertyArtwork, NSString *)
SOFT_LINK_CONSTANT_FOR_SOURCE(WebCore, MediaPlayer, MPMediaItemPropertyPersistentID, NSString *)
SOFT_LINK_CONSTANT_FOR_SOURCE(WebCore, MediaPlayer, MPMediaItemPropertyPlaybackDuration, NSString *)
SOFT_LINK_CONSTANT_FOR_SOURCE(WebCore, MediaPlayer, MPMediaItemPropertyTitle, NSString *)
SOFT_LINK_CONSTANT_FOR_SOURCE(WebCore, MediaPlayer, MPNowPlayingInfoPropertyElapsedPlaybackTime, NSString *)
SOFT_LINK_CONSTANT_FOR_SOURCE(WebCore, MediaPlayer, MPNowPlayingInfoPropertyMediaType, NSString *)
SOFT_LINK_CONSTANT_FOR_SOURCE(WebCore, MediaPlayer, MPNowPlayingInfoPropertyPlaybackRate, NSString *)

#endif // PLATFORM(COCOA)
