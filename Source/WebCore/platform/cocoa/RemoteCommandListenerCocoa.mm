/*
 * Copyright (C) 2016-2021 Apple Inc. All rights reserved.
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
#import "RemoteCommandListenerCocoa.h"

#if PLATFORM(COCOA)

#import "Logging.h"
#import <wtf/MainThread.h>
#import <wtf/NeverDestroyed.h>

#import "MediaPlayerSoftLink.h"

namespace WebCore {

static RetainPtr<MPRemoteCommand> remoteCommandForPlatformCommand(PlatformMediaSession::RemoteControlCommandType command)
{
    RetainPtr center = [getMPRemoteCommandCenterClassSingleton() sharedCommandCenter];
    switch (command) {
    case PlatformMediaSession::RemoteControlCommandType::PlayCommand:
        return [center playCommand];
    case PlatformMediaSession::RemoteControlCommandType::PauseCommand:
        return [center pauseCommand];
    case PlatformMediaSession::RemoteControlCommandType::StopCommand:
        return [center stopCommand];
    case PlatformMediaSession::RemoteControlCommandType::TogglePlayPauseCommand:
        return [center togglePlayPauseCommand];
    case PlatformMediaSession::RemoteControlCommandType::BeginSeekingBackwardCommand:
        return [center seekBackwardCommand];
    case PlatformMediaSession::RemoteControlCommandType::BeginSeekingForwardCommand:
        return [center seekForwardCommand];
    case PlatformMediaSession::RemoteControlCommandType::SeekToPlaybackPositionCommand:
        return [center changePlaybackPositionCommand];
    case PlatformMediaSession::RemoteControlCommandType::SkipForwardCommand:
        return [center skipForwardCommand];
    case PlatformMediaSession::RemoteControlCommandType::SkipBackwardCommand:
        return [center skipBackwardCommand];
    case PlatformMediaSession::RemoteControlCommandType::NextTrackCommand:
        return [center nextTrackCommand];
    case PlatformMediaSession::RemoteControlCommandType::PreviousTrackCommand:
        return [center previousTrackCommand];
    // Delivered through the seek command registered for BeginSeeking*.
    case PlatformMediaSession::RemoteControlCommandType::EndSeekingBackwardCommand:
    case PlatformMediaSession::RemoteControlCommandType::EndSeekingForwardCommand:
    case PlatformMediaSession::RemoteControlCommandType::NoCommand:
    case PlatformMediaSession::RemoteControlCommandType::BeginScrubbingCommand:
    case PlatformMediaSession::RemoteControlCommandType::EndScrubbingCommand:
        break;
    }
    return nil;
}

Ref<RemoteCommandListenerCocoa> RemoteCommandListenerCocoa::create(RemoteCommandListenerClient& client)
{
    return adoptRef(*new RemoteCommandListenerCocoa(client));
}

static RemoteCommandListener::RemoteCommandsSet& defaultCommands()
{
    static NeverDestroyed<RemoteCommandListener::RemoteCommandsSet> commands(std::initializer_list<PlatformMediaSession::RemoteControlCommandType> {
        PlatformMediaSession::RemoteControlCommandType::PlayCommand,
        PlatformMediaSession::RemoteControlCommandType::PauseCommand,
        PlatformMediaSession::RemoteControlCommandType::TogglePlayPauseCommand,
        PlatformMediaSession::RemoteControlCommandType::BeginSeekingForwardCommand,
        PlatformMediaSession::RemoteControlCommandType::EndSeekingForwardCommand,
        PlatformMediaSession::RemoteControlCommandType::BeginSeekingBackwardCommand,
        PlatformMediaSession::RemoteControlCommandType::EndSeekingBackwardCommand,
        PlatformMediaSession::RemoteControlCommandType::SeekToPlaybackPositionCommand,
        PlatformMediaSession::RemoteControlCommandType::SkipForwardCommand,
        PlatformMediaSession::RemoteControlCommandType::SkipBackwardCommand,
    });

    return commands;
}

static RemoteCommandListener::RemoteCommandsSet& minimalCommands()
{
    static NeverDestroyed<RemoteCommandListener::RemoteCommandsSet> commands(std::initializer_list<PlatformMediaSession::RemoteControlCommandType> {
        PlatformMediaSession::RemoteControlCommandType::PlayCommand,
        PlatformMediaSession::RemoteControlCommandType::PauseCommand,
    });

    return commands;
}

NODELETE static bool isSeekCommand(PlatformMediaSession::RemoteControlCommandType command)
{
    return command == PlatformMediaSession::RemoteControlCommandType::SeekToPlaybackPositionCommand
        || command == PlatformMediaSession::RemoteControlCommandType::SkipForwardCommand
        || command == PlatformMediaSession::RemoteControlCommandType::SkipBackwardCommand
        || command == PlatformMediaSession::RemoteControlCommandType::BeginSeekingForwardCommand
        || command == PlatformMediaSession::RemoteControlCommandType::BeginSeekingBackwardCommand;
}

void RemoteCommandListenerCocoa::updateSupportedCommands()
{
    if (!isMediaPlayerFrameworkAvailable())
        return;

    auto currentCommands = !supportedCommands().isEmpty() ? supportedCommands().unionWith(minimalCommands()) : defaultCommands();
    if (m_currentCommands == currentCommands && m_currentSupportsSeeking == supportsSeeking())
        return;

    RemoteCommandListener::RemoteCommandsSet commandsToRegister;
    for (auto platformCommand : currentCommands) {
        if (isSeekCommand(platformCommand) && !supportsSeeking())
            continue;
        commandsToRegister.add(platformCommand);
    }

    m_commandTargets.removeAllMatching([&](auto& commandTarget) {
        if (commandsToRegister.contains(commandTarget.platformCommand))
            return false;
        [commandTarget.command removeTarget:commandTarget.target.get()];
        [commandTarget.command setEnabled:NO];
        return true;
    });

    for (auto platformCommand : commandsToRegister) {
        if (m_commandTargets.containsIf([&](auto& commandTarget) { return commandTarget.platformCommand == platformCommand; }))
            continue;

        RetainPtr command = remoteCommandForPlatformCommand(platformCommand);
        if (!command)
            continue;

        [command setEnabled:YES];
        m_commandTargets.append({ platformCommand, command, addTarget(command.get(), platformCommand) });
    }

    m_currentCommands = currentCommands;
    m_currentSupportsSeeking = supportsSeeking();
}

RetainPtr<NSObject> RemoteCommandListenerCocoa::addTarget(MPRemoteCommand *command, PlatformMediaSession::RemoteControlCommandType registeredCommand)
{
    ThreadSafeWeakPtr weakThis { *this };
    return checked_objc_cast<NSObject>([command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *event) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return MPRemoteCommandHandlerStatusCommandFailed;

        auto platformCommand = registeredCommand;
        PlatformMediaSession::RemoteCommandArgument argument;

        switch (registeredCommand) {
        case PlatformMediaSession::RemoteControlCommandType::BeginSeekingForwardCommand:
        case PlatformMediaSession::RemoteControlCommandType::BeginSeekingBackwardCommand: {
            RetainPtr seekEvent = dynamic_objc_cast<MPSeekCommandEvent>(event);
            if (!seekEvent)
                return MPRemoteCommandHandlerStatusCommandFailed;

            if ([seekEvent type] == MPSeekCommandEventTypeEndSeeking)
                platformCommand = registeredCommand == PlatformMediaSession::RemoteControlCommandType::BeginSeekingForwardCommand ? PlatformMediaSession::RemoteControlCommandType::EndSeekingForwardCommand : PlatformMediaSession::RemoteControlCommandType::EndSeekingBackwardCommand;
            break;
        }
        case PlatformMediaSession::RemoteControlCommandType::SeekToPlaybackPositionCommand: {
            if (!protectedThis->supportsSeeking())
                return MPRemoteCommandHandlerStatusCommandFailed;

            RetainPtr positionEvent = dynamic_objc_cast<MPChangePlaybackPositionCommandEvent>(event);
            if (!positionEvent)
                return MPRemoteCommandHandlerStatusCommandFailed;

            argument.time = [positionEvent positionTime];
            break;
        }
        case PlatformMediaSession::RemoteControlCommandType::SkipForwardCommand:
        case PlatformMediaSession::RemoteControlCommandType::SkipBackwardCommand:
            if (!protectedThis->supportsSeeking())
                return MPRemoteCommandHandlerStatusCommandFailed;

            if (RetainPtr skipEvent = dynamic_objc_cast<MPSkipIntervalCommandEvent>(event))
                argument.time = [skipEvent interval];
            break;
        default:
            break;
        }

        LOG(Media, "RemoteCommandListenerCocoa::addTarget - received command %u", static_cast<unsigned>(platformCommand));

        ensureOnMainThread([protectedThis = WTF::move(protectedThis), platformCommand, argument] {
            protectedThis->client().didReceiveRemoteControlCommand(platformCommand, argument);
        });

        return MPRemoteCommandHandlerStatusSuccess;
    }]);
}

void RemoteCommandListenerCocoa::removeAllTargets()
{
    for (auto& commandTarget : std::exchange(m_commandTargets, { })) {
        [commandTarget.command removeTarget:commandTarget.target.get()];
        [commandTarget.command setEnabled:NO];
    }
}

RemoteCommandListenerCocoa::RemoteCommandListenerCocoa(RemoteCommandListenerClient& client)
    : RemoteCommandListener(client)
{
    if (!isMediaPlayerFrameworkAvailable())
        return;

    RetainPtr center = [getMPRemoteCommandCenterClassSingleton() sharedCommandCenter];
    RetainPtr<NSArray<NSNumber *>> skipIntervals = @[@15.0];
    [[center skipForwardCommand] setPreferredIntervals:skipIntervals.get()];
    [[center skipBackwardCommand] setPreferredIntervals:skipIntervals.get()];

    scheduleSupportedCommandsUpdate();
}

RemoteCommandListenerCocoa::~RemoteCommandListenerCocoa()
{
    removeAllTargets();
}

}

#endif
