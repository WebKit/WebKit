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

#pragma once

#if PLATFORM(COCOA)

#import <MediaPlayer/MPMediaItem.h>
#import <MediaPlayer/MPNowPlayingInfoCenter.h>
#import <MediaPlayer/MPRemoteCommand.h>
#import <MediaPlayer/MPRemoteCommandCenter.h>
#import <MediaPlayer/MPRemoteCommandEvent.h>
#import <wtf/SoftLinking.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

SOFT_LINK_FRAMEWORK_FOR_HEADER(WebCore, MediaPlayer)

SOFT_LINK_CLASS_FOR_HEADER(WebCore, MPChangePlaybackPositionCommandEvent)
SOFT_LINK_CLASS_FOR_HEADER(WebCore, MPMediaItemArtwork)
SOFT_LINK_CLASS_FOR_HEADER(WebCore, MPNowPlayingInfoCenter)
SOFT_LINK_CLASS_FOR_HEADER(WebCore, MPRemoteCommandCenter)
SOFT_LINK_CLASS_FOR_HEADER(WebCore, MPSeekCommandEvent)
SOFT_LINK_CLASS_FOR_HEADER(WebCore, MPSkipIntervalCommandEvent)

SOFT_LINK_CONSTANT_FOR_HEADER(WebCore, MediaPlayer, MPMediaItemPropertyAlbumTitle, NSString *)
#define MPMediaItemPropertyAlbumTitle WebCore::get_MediaPlayer_MPMediaItemPropertyAlbumTitleSingleton()
SOFT_LINK_CONSTANT_FOR_HEADER(WebCore, MediaPlayer, MPMediaItemPropertyArtist, NSString *)
#define MPMediaItemPropertyArtist WebCore::get_MediaPlayer_MPMediaItemPropertyArtistSingleton()
SOFT_LINK_CONSTANT_FOR_HEADER(WebCore, MediaPlayer, MPMediaItemPropertyArtwork, NSString *)
#define MPMediaItemPropertyArtwork WebCore::get_MediaPlayer_MPMediaItemPropertyArtworkSingleton()
SOFT_LINK_CONSTANT_FOR_HEADER(WebCore, MediaPlayer, MPMediaItemPropertyPersistentID, NSString *)
#define MPMediaItemPropertyPersistentID WebCore::get_MediaPlayer_MPMediaItemPropertyPersistentIDSingleton()
SOFT_LINK_CONSTANT_FOR_HEADER(WebCore, MediaPlayer, MPMediaItemPropertyPlaybackDuration, NSString *)
#define MPMediaItemPropertyPlaybackDuration WebCore::get_MediaPlayer_MPMediaItemPropertyPlaybackDurationSingleton()
SOFT_LINK_CONSTANT_FOR_HEADER(WebCore, MediaPlayer, MPMediaItemPropertyTitle, NSString *)
#define MPMediaItemPropertyTitle WebCore::get_MediaPlayer_MPMediaItemPropertyTitleSingleton()
SOFT_LINK_CONSTANT_FOR_HEADER(WebCore, MediaPlayer, MPNowPlayingInfoPropertyElapsedPlaybackTime, NSString *)
#define MPNowPlayingInfoPropertyElapsedPlaybackTime WebCore::get_MediaPlayer_MPNowPlayingInfoPropertyElapsedPlaybackTimeSingleton()
SOFT_LINK_CONSTANT_FOR_HEADER(WebCore, MediaPlayer, MPNowPlayingInfoPropertyMediaType, NSString *)
#define MPNowPlayingInfoPropertyMediaType WebCore::get_MediaPlayer_MPNowPlayingInfoPropertyMediaTypeSingleton()
SOFT_LINK_CONSTANT_FOR_HEADER(WebCore, MediaPlayer, MPNowPlayingInfoPropertyPlaybackRate, NSString *)
#define MPNowPlayingInfoPropertyPlaybackRate WebCore::get_MediaPlayer_MPNowPlayingInfoPropertyPlaybackRateSingleton()

SPECIALIZE_OBJC_TYPE_TRAITS(MPChangePlaybackPositionCommandEvent, WebCore::getMPChangePlaybackPositionCommandEventClassSingleton())
SPECIALIZE_OBJC_TYPE_TRAITS(MPNowPlayingInfoCenter, WebCore::getMPNowPlayingInfoCenterClassSingleton())
SPECIALIZE_OBJC_TYPE_TRAITS(MPSeekCommandEvent, WebCore::getMPSeekCommandEventClassSingleton())
SPECIALIZE_OBJC_TYPE_TRAITS(MPSkipIntervalCommandEvent, WebCore::getMPSkipIntervalCommandEventClassSingleton())

#endif // PLATFORM(COCOA)
