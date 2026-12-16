/*
 * Copyright (C) 2014-2022 Apple Inc. All rights reserved.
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
#import "WebPasteboardProxy.h"

#import "Connection.h"
#import "LegacyWebArchiveCallbackAggregator.h"
#import "NetworkProcessMessages.h"
#import "PageLoadState.h"
#import "PasteboardAccessIntent.h"
#import "RemotePageProxy.h"
#import "SandboxExtension.h"
#import "WebFrameProxy.h"
#import "WebPageMessages.h"
#import "WebPageProxy.h"
#import "WebPageProxyIdentifier.h"
#import "WebPreferences.h"
#import "WebProcessMessages.h"
#import "WebProcessProxy.h"
#import "WriteWebArchiveToPasteBoardResult.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebCore/Color.h>
#import <WebCore/DataOwnerType.h>
#import <WebCore/ImageUtilities.h>
#import <WebCore/LegacyNSPasteboardTypes.h>
#import <WebCore/MIMETypeRegistry.h>
#import <WebCore/Pasteboard.h>
#import <WebCore/PasteboardItemInfo.h>
#import <WebCore/PlatformPasteboard.h>
#import <WebCore/Quirks.h>
#import <WebCore/SharedBuffer.h>
#import <WebCore/UTIUtilities.h>
#import <wtf/Borrow.h>
#import <wtf/URL.h>

#define MESSAGE_CHECK(assertion, connection) MESSAGE_CHECK_BASE(assertion, connection)
#define MESSAGE_CHECK_WITH_RETURN_VALUE(assertion, connection, returnValue) MESSAGE_CHECK_WITH_RETURN_VALUE_BASE(assertion, connection, returnValue)
#define MESSAGE_CHECK_COMPLETION(assertion, connection, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, connection, completion)

namespace WebKit {
using namespace WebCore;

static PasteboardDataLifetime determineDataLifetime(std::optional<WebPageProxyIdentifier> pageID)
{
    if (!pageID)
        return PasteboardDataLifetime::Persistent;

    if (auto* page = WebProcessProxy::webPage(*pageID))
        return page->sessionID().isEphemeral() ? PasteboardDataLifetime::Ephemeral : PasteboardDataLifetime::Persistent;

    return PasteboardDataLifetime::Persistent;
}

static bool shouldTranscodeHEICImagesForPage(std::optional<WebPageProxyIdentifier> pageID)
{
    if (!pageID)
        return false;

    RefPtr page = WebProcessProxy::webPage(*pageID);
    if (!page)
        return false;

    return protect(page->preferences())->needsSiteSpecificQuirks() && Quirks::shouldTranscodeHeicImagesForURL(URL { page->currentURL().impl() });
}

#if ENABLE(ATTACHMENT_ELEMENT)

static void addAllowedAttachmentFilePaths(const IPC::Connection& connection, std::optional<WebPageProxyIdentifier> pageID, const Vector<String>& paths)
{
    if (!pageID)
        return;

    RefPtr page = WebProcessProxy::webPage(*pageID);
    if (!page)
        return;

    for (auto& path : borrow(paths))
        WebProcessProxy::fromConnection(connection)->addAllowedAttachmentFilePath(path);
}

#endif // ENABLE(ATTACHMENT_ELEMENT)

#if PLATFORM(MAC)

static bool isOriginalImagePasteboardType(const String& type)
{
    if (type.isEmpty())
        return false;

    RetainPtr utType = [UTType typeWithIdentifier:type.createNSString()];
    return [utType conformsToType:UTTypeImage] && ![utType conformsToType:UTTypeTIFF];
}

UserInitiatedCopyGrantIdentifier WebPasteboardProxy::grantUserInitiatedCopy(WebProcessProxy& process, WebPageProxyIdentifier pageID)
{
    auto grantID = UserInitiatedCopyGrantIdentifier::generate();
    m_userInitiatedCopyGrants.set(process, std::pair { grantID, pageID });
    return grantID;
}

void WebPasteboardProxy::revokeUserInitiatedCopy(WebProcessProxy& process, UserInitiatedCopyGrantIdentifier grantID)
{
    auto it = m_userInitiatedCopyGrants.find(process);
    if (it != m_userInitiatedCopyGrants.end() && it->value.first == grantID)
        m_userInitiatedCopyGrants.remove(it);
}

bool WebPasteboardProxy::consumeUserInitiatedCopy(WebProcessProxy& process, std::optional<WebPageProxyIdentifier> pageID)
{
    auto it = m_userInitiatedCopyGrants.find(process);
    if (it == m_userInitiatedCopyGrants.end() || it->value.second != pageID)
        return false;

    m_userInitiatedCopyGrants.remove(it);
    return true;
}

#endif // PLATFORM(MAC)

void WebPasteboardProxy::grantAccessToCurrentTypes(WebProcessProxy& process, const String& pasteboardName)
{
    grantAccess(process, pasteboardName, PasteboardAccessType::Types);
}

std::optional<IPC::AsyncReplyID> WebPasteboardProxy::grantAccessToCurrentData(WebProcessProxy& process, const String& pasteboardName, CompletionHandler<void()>&& completionHandler)
{
    grantAccess(process, pasteboardName, PasteboardAccessType::TypesAndData);
    auto pasteboard = PlatformPasteboard(pasteboardName);
    const auto allInfo = pasteboard.allPasteboardItemInfo(pasteboard.changeCount());
    if (!allInfo) {
        completionHandler();
        return std::nullopt;
    }
    Vector<String> paths;
    for (auto& info : borrow(*allInfo)) {
        paths.appendVector(info.pathsForFileUpload);
    }
#if PLATFORM(MAC)
    if (!paths.size())
        pasteboard.getPathnamesForType(paths, legacyFilenamesPasteboardTypeSingleton());
#endif

    if (!paths.size()) {
        completionHandler();
        return std::nullopt;
    }
    auto processIdentifier = process.coreProcessIdentifier();
    return protect(protect(process.websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::AllowFilesAccessFromWebProcess(processIdentifier, paths), WTF::move(completionHandler));
}

void WebPasteboardProxy::grantAccess(WebProcessProxy& process, const String& pasteboardName, PasteboardAccessType type)
{
    if (!m_webProcessProxySet.contains(process))
        return;

    if (pasteboardName.isEmpty()) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto changeCount = PlatformPasteboard(pasteboardName).changeCount();
    {
        Borrow accessInformationMap { m_pasteboardNameToAccessInformationMap };
        auto changeCountsAndProcesses = accessInformationMap->find(pasteboardName);
        if (changeCountsAndProcesses != accessInformationMap->end() && changeCountsAndProcesses->value.changeCount == changeCount) {
            changeCountsAndProcesses->value.grantAccess(process, type);
            return;
        }
    }

    m_pasteboardNameToAccessInformationMap.set(pasteboardName, PasteboardAccessInformation { changeCount, {{ process, type }} });
}

void WebPasteboardProxy::revokeAccess(WebProcessProxy& process)
{
    for (auto& changeCountAndProcesses : borrow(m_pasteboardNameToAccessInformationMap).values())
        changeCountAndProcesses.revokeAccess(process);
}

bool WebPasteboardProxy::canAccessPasteboardTypes(IPC::Connection& connection, const String& pasteboardName) const
{
    return !!accessType(connection, pasteboardName);
}

bool WebPasteboardProxy::canAccessPasteboardData(IPC::Connection& connection, const String& pasteboardName) const
{
    auto type = accessType(connection, pasteboardName);
    return type && *type == PasteboardAccessType::TypesAndData;
}

std::optional<WebPasteboardProxy::PasteboardAccessType> WebPasteboardProxy::accessType(IPC::Connection& connection, const String& pasteboardName) const
{
    MESSAGE_CHECK_WITH_RETURN_VALUE(!pasteboardName.isEmpty(), connection, std::nullopt);

    RefPtr process = webProcessProxyForConnection(connection);
    MESSAGE_CHECK_WITH_RETURN_VALUE(process, connection, std::nullopt);

    for (Ref page : process->pages()) {
        Ref preferences = page->preferences();
        if (preferences->shouldSuppressTextInputFromEditingDuringProvisionalNavigation() && page->pageLoadState().isProvisional())
            continue;

        if (!preferences->domPasteAllowed() || !preferences->javaScriptCanAccessClipboard())
            continue;

        // If a web page already allows JavaScript to programmatically read pasteboard data,
        // then it is possible for any other web page residing in the same web process to send
        // IPC messages that can read pasteboard data by pretending to be the page that has
        // allowed unmitigated pasteboard access from script. As such, there is no security
        // benefit in limiting the scope of pasteboard data access to only the web page that
        // enables programmatic pasteboard access.
        return PasteboardAccessType::TypesAndData;
    }

    Borrow accessInformationMap { m_pasteboardNameToAccessInformationMap };
    auto changeCountAndProcesses = accessInformationMap->find(pasteboardName);
    if (changeCountAndProcesses == accessInformationMap->end())
        return std::nullopt;

    auto& information = changeCountAndProcesses->value;
    if (information.changeCount != PlatformPasteboard(pasteboardName).changeCount())
        return std::nullopt;

    return information.accessType(*process);
}

void WebPasteboardProxy::didModifyContentsOfPasteboard(IPC::Connection& connection, const String& pasteboardName, int64_t previousChangeCount, int64_t newChangeCount)
{
    RefPtr process = webProcessProxyForConnection(connection);
    MESSAGE_CHECK(process, connection);

    Borrow accessInformationMap { m_pasteboardNameToAccessInformationMap };
    auto changeCountAndProcesses = accessInformationMap->find(pasteboardName);
    if (changeCountAndProcesses != accessInformationMap->end() && previousChangeCount == changeCountAndProcesses->value.changeCount) {
        if (auto accessType = changeCountAndProcesses->value.accessType(*process))
            changeCountAndProcesses->value = PasteboardAccessInformation { newChangeCount, {{ *process, *accessType }} };
    }
}

void WebPasteboardProxy::getPasteboardTypes(IPC::Connection& connection, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
    if (!canAccessPasteboardTypes(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        Vector<String> pasteboardTypes;
        PlatformPasteboard(pasteboardName).getTypes(pasteboardTypes);
        completionHandler(WTF::move(pasteboardTypes));
    });
}

#ifndef RC_REMOVE_SEC_ACCEL_4
#if PLATFORM(MAC)
static Vector<SandboxExtension::Handle> createPasteboardFileReadingExtensions(WebProcessProxy& process, const Vector<String>& pathnames, bool needsExtensions)
{
    return pathnames.map([&](auto& filename) {
        if (!needsExtensions || ![[NSFileManager defaultManager] fileExistsAtPath:filename.createNSString().get()])
            return SandboxExtension::Handle { };
        process.addPreviouslyApprovedFileURL(URL::fileURLWithFileSystemPath(filename));
        return valueOrDefault(SandboxExtension::createHandle(filename, SandboxExtension::Type::ReadOnly));
    });
}
#endif // PLATFORM(MAC)
#endif // !RC_REMOVE_SEC_ACCEL_4

void WebPasteboardProxy::getPasteboardPathnamesForType(IPC::Connection& connection, const String& pasteboardName, const String& pasteboardType, std::optional<WebPageProxyIdentifier> pageID,
    CompletionHandler<void(Vector<String>&& pathnames, Vector<SandboxExtension::Handle>&& sandboxExtensions)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardType.isEmpty(), connection, completionHandler({ }, { }));

    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ }, { });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ }, { });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&, completionHandler = WTF::move(completionHandler)] mutable {
        Vector<String> pathnames;
        RefPtr process = webProcessProxyForConnection(connection);
        if (!process) {
            completionHandler({ }, { });
            return;
        }

        PlatformPasteboard(pasteboardName).getPathnamesForType(pathnames, pasteboardType);

#if PLATFORM(MAC)
        Vector<size_t> indicesToTranscode;
        if (shouldTranscodeHEICImagesForPage(pageID)) {
            Borrow borrowedPathnames = pathnames;
            for (size_t i = 0; i < pathnames.size(); ++i) {
                auto mimeType = WebCore::MIMETypeRegistry::mimeTypeForPath(borrowedPathnames[i]);
                if (mimeType == "image/heic"_s || mimeType == "image/heif"_s)
                    indicesToTranscode.append(i);
            }
        }

        if (indicesToTranscode.isEmpty()) {
            bool needsExtensions = pasteboardType == String(WebCore::legacyFilenamesPasteboardTypeSingleton());
#ifdef RC_REMOVE_SEC_ACCEL_4
            auto sandboxExtensions = pathnames.map([needsExtensions](auto& filename) {
                if (!needsExtensions || ![[NSFileManager defaultManager] fileExistsAtPath:filename.createNSString().get()])
                    return SandboxExtension::Handle { };
                return valueOrDefault(SandboxExtension::createHandle(filename, SandboxExtension::Type::ReadOnly));
            });
#else
            auto sandboxExtensions = createPasteboardFileReadingExtensions(*process, pathnames, needsExtensions);
#endif
#if ENABLE(ATTACHMENT_ELEMENT)
            addAllowedAttachmentFilePaths(connection, pageID, pathnames);
#endif
            completionHandler(WTF::move(pathnames), WTF::move(sandboxExtensions));
            return;
        }

        Vector pathsToTranscode = [&] {
            Vector<String> pathsToTranscode;
            Borrow borrowedPathnames = pathnames;
            for (auto index : borrow(indicesToTranscode))
                pathsToTranscode.append(borrowedPathnames[index]);
            return pathsToTranscode;
        }();

        auto transcodingMIMEType = "image/jpeg"_s;
        auto transcodingUTI = WebCore::UTIFromMIMEType(transcodingMIMEType);
        auto transcodingExtension = WebCore::MIMETypeRegistry::preferredExtensionForMIMEType(transcodingMIMEType);

        sharedImageTranscodingQueueSingleton().dispatch([process = WTF::move(process), pathnames = crossThreadCopy(WTF::move(pathnames)), pathsToTranscode = crossThreadCopy(WTF::move(pathsToTranscode)), indicesToTranscode = WTF::move(indicesToTranscode), transcodingUTI = crossThreadCopy(WTF::move(transcodingUTI)), transcodingExtension = crossThreadCopy(WTF::move(transcodingExtension)), pasteboardType = crossThreadCopy(pasteboardType), completionHandler = WTF::move(completionHandler)] mutable {
            assertIsCurrent(sharedImageTranscodingQueueSingleton());

            auto transcodedPaths = transcodeImages(pathsToTranscode, transcodingUTI, transcodingExtension);

            RunLoop::mainSingleton().dispatch([process = WTF::move(process), pathnames = crossThreadCopy(WTF::move(pathnames)), transcodedPaths = crossThreadCopy(WTF::move(transcodedPaths)), indicesToTranscode = WTF::move(indicesToTranscode), pasteboardType = WTF::move(pasteboardType), completionHandler = WTF::move(completionHandler)] mutable {
                Vector<String> transcodedFilePaths;
                for (size_t i = 0; i < indicesToTranscode.size(); ++i) {
                    if (!transcodedPaths[i].isEmpty()) {
                        Borrow borrowedPathnames = pathnames;
                        Borrow borrowedTranscodedPaths = transcodedPaths;
                        borrowedPathnames[indicesToTranscode[i]] = borrowedTranscodedPaths[i];
                        transcodedFilePaths.append(borrowedTranscodedPaths[i]);
                    }
                }

                if (!transcodedFilePaths.isEmpty())
                    protect(protect(process->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::AllowFilesAccessFromWebProcess(process->coreProcessIdentifier(), transcodedFilePaths), [] { });

                bool needsExtensions = pasteboardType == String(WebCore::legacyFilenamesPasteboardTypeSingleton());
#ifdef RC_REMOVE_SEC_ACCEL_4
                auto sandboxExtensions = pathnames.map([needsExtensions](auto& filename) {
                    if (!needsExtensions || ![[NSFileManager defaultManager] fileExistsAtPath:filename.createNSString().get()])
                        return SandboxExtension::Handle { };
                    return valueOrDefault(SandboxExtension::createHandle(filename, SandboxExtension::Type::ReadOnly));
                });
#else
                auto sandboxExtensions = createPasteboardFileReadingExtensions(*process, pathnames, needsExtensions);
#endif

                completionHandler(WTF::move(pathnames), WTF::move(sandboxExtensions));
            });
        });
        return;
#else
        completionHandler(WTF::move(pathnames), { });
#endif
    });
}

void WebPasteboardProxy::getPasteboardStringForType(IPC::Connection& connection, const String& pasteboardName, const String& pasteboardType, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(String&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardType.isEmpty(), connection, completionHandler({ }));

    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).stringForType(pasteboardType));
    });
}

void WebPasteboardProxy::getPasteboardStringsForType(IPC::Connection& connection, const String& pasteboardName, const String& pasteboardType, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardType.isEmpty(), connection, completionHandler({ }));

    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).allStringsForType(pasteboardType));
    });
}

void WebPasteboardProxy::getPasteboardBufferForType(IPC::Connection& connection, const String& pasteboardName, const String& pasteboardType, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(WebCore::PasteboardBuffer&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardType.isEmpty(), connection, completionHandler({ }));

    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto pasteboardBuffer = PlatformPasteboard(pasteboardName).bufferForType(pasteboardType);
        completionHandler(WTF::move(pasteboardBuffer));
    });
}

void WebPasteboardProxy::getPasteboardChangeCount(IPC::Connection& connection, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(0));

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler(0);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).changeCount());
    });
}

void WebPasteboardProxy::getPasteboardColor(IPC::Connection& connection, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(WebCore::Color&&)>&& completionHandler)
{
    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).color());
    });
}

void WebPasteboardProxy::getPasteboardURL(IPC::Connection& connection, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(const String&)>&& completionHandler)
{
    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).url().string());
    });
}

void WebPasteboardProxy::addPasteboardTypes(IPC::Connection& connection, const String& pasteboardName, const Vector<String>& pasteboardTypes, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(0));

    for (auto& type : borrow(pasteboardTypes))
        MESSAGE_CHECK_COMPLETION(!type.isEmpty(), connection, completionHandler(0));

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return completionHandler(0);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        auto newChangeCount = PlatformPasteboard(pasteboardName).addTypes(pasteboardTypes);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, newChangeCount);
        completionHandler(newChangeCount);
    });
}

void WebPasteboardProxy::setPasteboardTypes(IPC::Connection& connection, const String& pasteboardName, const Vector<String>& pasteboardTypes, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(0));

    for (auto& type : borrow(pasteboardTypes))
        MESSAGE_CHECK_COMPLETION(!type.isEmpty(), connection, completionHandler(0));

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return completionHandler(0);

    auto dataLifeTime = determineDataLifetime(pageID);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        auto newChangeCount = PlatformPasteboard(pasteboardName).setTypes(pasteboardTypes, dataLifeTime);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, newChangeCount);
        completionHandler(newChangeCount);
    });
}

#if PLATFORM(MAC)
void WebPasteboardProxy::setPasteboardTypesForImageCopy(IPC::Connection& connection, const String& pasteboardName, const Vector<String>& pasteboardTypes, RefPtr<SharedBuffer>&& originalImageDataMoveIn, const String& originalImageType, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t)>&& completionHandler)
{
    const RefPtr originalImageData = WTF::move(originalImageDataMoveIn);
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(0));

    for (auto& type : borrow(pasteboardTypes))
        MESSAGE_CHECK_COMPLETION(!type.isEmpty(), connection, completionHandler(0));

    RefPtr process = webProcessProxyForConnection(connection);
    MESSAGE_CHECK_COMPLETION(process, connection, completionHandler(0));

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return completionHandler(0);

    auto dataLifeTime = determineDataLifetime(pageID);
    auto types = pasteboardTypes;

    bool shouldWriteOriginalImageData = originalImageData && !originalImageData->isEmpty()
        && isOriginalImagePasteboardType(originalImageType)
        && pasteboardName == String(NSPasteboardNameGeneral)
        && consumeUserInitiatedCopy(*process, pageID);

    if (shouldWriteOriginalImageData)
        types.insert(0, originalImageType);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        PlatformPasteboard pasteboard(pasteboardName);
        auto previousChangeCount = pasteboard.changeCount();
        auto newChangeCount = pasteboard.setTypes(types, dataLifeTime);
        if (shouldWriteOriginalImageData) {
            if (auto changeCount = pasteboard.setBufferForType(originalImageData, originalImageType))
                newChangeCount = changeCount;
        }
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, newChangeCount);
        completionHandler(newChangeCount);
    });
}
#endif

void WebPasteboardProxy::setPasteboardURL(IPC::Connection& connection, const PasteboardURL& pasteboardURL, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(0));

    RefPtr process = webProcessProxyForConnection(connection);
    MESSAGE_CHECK_COMPLETION(process, connection, completionHandler(0));

    if (!pasteboardURL.url.isValid())
        return completionHandler(0);

    if (!process->checkURLReceivedFromWebProcess(pasteboardURL.url.string(), CheckBackForwardList::No))
        return completionHandler(0);

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return completionHandler(0);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        auto newChangeCount = PlatformPasteboard(pasteboardName).setURL(pasteboardURL);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, newChangeCount);
        completionHandler(newChangeCount);
    });
}

void WebPasteboardProxy::setPasteboardColor(IPC::Connection& connection, const String& pasteboardName, const WebCore::Color& color, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(0));

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return completionHandler(0);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        auto newChangeCount = PlatformPasteboard(pasteboardName).setColor(color);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, newChangeCount);
        completionHandler(newChangeCount);
    });
}

void WebPasteboardProxy::setPasteboardStringForType(IPC::Connection& connection, const String& pasteboardName, const String& pasteboardType, const String& string, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(0));
    MESSAGE_CHECK_COMPLETION(!pasteboardType.isEmpty(), connection, completionHandler(0));

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return completionHandler(0);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        auto newChangeCount = PlatformPasteboard(pasteboardName).setStringForType(string, pasteboardType);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, newChangeCount);
        completionHandler(newChangeCount);
    });
}

void WebPasteboardProxy::containsURLStringSuitableForLoading(IPC::Connection& connection, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(bool)>&& completionHandler)
{
    if (!canAccessPasteboardTypes(connection, pasteboardName))
        return completionHandler(false);

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler(false);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).containsURLStringSuitableForLoading());
    });
}

void WebPasteboardProxy::urlStringSuitableForLoading(IPC::Connection& connection, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(String&& url, String&& title)>&& completionHandler)
{
    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ }, { });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ }, { });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        String title;
        auto urlString = PlatformPasteboard(pasteboardName).urlStringSuitableForLoading(title);
        completionHandler(WTF::move(urlString), WTF::move(title));
    });
}

void WebPasteboardProxy::setPasteboardBufferForType(IPC::Connection& connection, const String& pasteboardName, const String& pasteboardType, RefPtr<SharedBuffer>&& bufferMoveIn, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t)>&& completionHandler)
{
    const RefPtr buffer = WTF::move(bufferMoveIn);
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(0));
    MESSAGE_CHECK_COMPLETION(!pasteboardType.isEmpty(), connection, completionHandler(0));

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return completionHandler(0);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        if (!buffer) {
            auto newChangeCount = PlatformPasteboard(pasteboardName).setBufferForType(nullptr, pasteboardType);
            didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, newChangeCount);
            return completionHandler(newChangeCount);
        }
        auto newChangeCount = PlatformPasteboard(pasteboardName).setBufferForType(buffer.get(), pasteboardType);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, newChangeCount);
        completionHandler(newChangeCount);
    });
}

void WebPasteboardProxy::getNumberOfFiles(IPC::Connection& connection, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(uint64_t)>&& completionHandler)
{
    if (!canAccessPasteboardTypes(connection, pasteboardName))
        return completionHandler(0);

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler(0);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).numberOfFiles());
    });
}

void WebPasteboardProxy::typesSafeForDOMToReadAndWrite(IPC::Connection& connection, const String& pasteboardName, const String& origin, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!origin.isNull(), connection, completionHandler({ }));

    if (!canAccessPasteboardTypes(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).typesSafeForDOMToReadAndWrite(origin));
    });
}

void WebPasteboardProxy::writeCustomData(IPC::Connection& connection, const Vector<PasteboardCustomData>& data, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(0));

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return completionHandler(0);

    auto dataLifeTime = determineDataLifetime(pageID);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        auto newChangeCount = PlatformPasteboard(pasteboardName).write(data, dataLifeTime);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, newChangeCount);
        completionHandler(newChangeCount);
    });
}

#if PLATFORM(IOS_FAMILY)
struct HEICTranscodingInfo {
    size_t infoIndex { 0 };
    size_t pathIndex { 0 };
    String path;
};

static Vector<String> extractPathsToTranscode(const Vector<HEICTranscodingInfo>& transcodingInfo)
{
    Vector<String> paths;
    for (auto& entry : borrow(transcodingInfo))
        paths.append(entry.path);
    return paths;
}

static std::pair<String, String> heicTranscodingParameters()
{
    auto transcodingMIMEType = "image/jpeg"_s;
    return { WebCore::UTIFromMIMEType(transcodingMIMEType), WebCore::MIMETypeRegistry::preferredExtensionForMIMEType(transcodingMIMEType) };
}

static void notifyNetworkProcessOfTranscodedFiles(RefPtr<WebProcessProxy>& process, const Vector<String>& transcodedPaths)
{
    Vector<String> nonEmptyPaths;
    for (auto& path : borrow(transcodedPaths)) {
        if (!path.isEmpty())
            nonEmptyPaths.append(path);
    }
    if (!nonEmptyPaths.isEmpty())
        protect(protect(process->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::AllowFilesAccessFromWebProcess(process->coreProcessIdentifier(), nonEmptyPaths), [] { });
}

static Vector<HEICTranscodingInfo> findHEICPathsForTranscoding(Vector<PasteboardItemInfo>& allInfo, std::optional<WebPageProxyIdentifier> pageID)
{
    Vector<HEICTranscodingInfo> transcodingInfo;
    if (!shouldTranscodeHEICImagesForPage(pageID))
        return transcodingInfo;

    Borrow borrowedAllInfo { allInfo };
    for (size_t infoIndex = 0; infoIndex < borrowedAllInfo->size(); ++infoIndex) {
        auto& info = borrowedAllInfo[infoIndex];
        Borrow paths { info.pathsForFileUpload };
        for (size_t pathIndex = 0; pathIndex < paths->size(); ++pathIndex) {
            auto& path = paths[pathIndex];
            if (path.isEmpty())
                continue;
            auto mimeType = WebCore::MIMETypeRegistry::mimeTypeForPath(path);
            if (mimeType == "image/heic"_s || mimeType == "image/heif"_s)
                transcodingInfo.append({ infoIndex, pathIndex, path });
        }
    }
    return transcodingInfo;
}

static Vector<HEICTranscodingInfo> findHEICPathsForTranscoding(PasteboardItemInfo& info, std::optional<WebPageProxyIdentifier> pageID)
{
    Vector<PasteboardItemInfo> items { info };
    return findHEICPathsForTranscoding(items, pageID);
}
#endif

void WebPasteboardProxy::allPasteboardItemInfo(IPC::Connection& connection, const String& pasteboardName, int64_t changeCount, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(std::optional<Vector<PasteboardItemInfo>>&&)>&& completionHandler)
{
    if (!canAccessPasteboardTypes(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    RefPtr process = webProcessProxyForConnection(connection);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&, completionHandler = WTF::move(completionHandler)] mutable {
        auto allInfo = PlatformPasteboard(pasteboardName).allPasteboardItemInfo(changeCount);

#if PLATFORM(IOS_FAMILY)
        if (!allInfo || !process) {
#if ENABLE(ATTACHMENT_ELEMENT)
            if (allInfo) {
                for (auto& info : borrow(*allInfo))
                    addAllowedAttachmentFilePaths(connection, pageID, info.pathsForFileUpload);
            }
#endif
            completionHandler(WTF::move(allInfo));
            return;
        }

        auto transcodingInfo = findHEICPathsForTranscoding(*allInfo, pageID);
        if (transcodingInfo.isEmpty()) {
#if ENABLE(ATTACHMENT_ELEMENT)
            for (auto& info : borrow(*allInfo))
                addAllowedAttachmentFilePaths(connection, pageID, info.pathsForFileUpload);
#endif
            completionHandler(WTF::move(allInfo));
            return;
        }

        auto pathsToTranscode = extractPathsToTranscode(transcodingInfo);
        auto [transcodingUTI, transcodingExtension] = heicTranscodingParameters();

        sharedImageTranscodingQueueSingleton().dispatch([protectedConnection = Ref { connection }, pageID, process = WTF::move(process), allInfo = WTF::move(*allInfo), pathsToTranscode = crossThreadCopy(WTF::move(pathsToTranscode)), transcodingInfo = WTF::move(transcodingInfo), transcodingUTI = crossThreadCopy(WTF::move(transcodingUTI)), transcodingExtension = crossThreadCopy(WTF::move(transcodingExtension)), completionHandler = WTF::move(completionHandler)] mutable {
            assertIsCurrent(sharedImageTranscodingQueueSingleton());

            auto transcodedPaths = transcodeImages(pathsToTranscode, transcodingUTI, transcodingExtension);

            RunLoop::mainSingleton().dispatch([protectedConnection = WTF::move(protectedConnection), pageID, process = WTF::move(process), allInfo = WTF::move(allInfo), transcodedPaths = crossThreadCopy(WTF::move(transcodedPaths)), transcodingInfo = WTF::move(transcodingInfo), completionHandler = WTF::move(completionHandler)] mutable {
                for (size_t i = 0; i < transcodingInfo.size(); ++i) {
                    if (!transcodedPaths[i].isEmpty())
                        borrow(allInfo[transcodingInfo[i].infoIndex].pathsForFileUpload)[transcodingInfo[i].pathIndex] = borrow(transcodedPaths)[i];
                }

                notifyNetworkProcessOfTranscodedFiles(process, transcodedPaths);

#if ENABLE(ATTACHMENT_ELEMENT)
                for (auto& info : borrow(allInfo))
                    addAllowedAttachmentFilePaths(protectedConnection.get(), pageID, info.pathsForFileUpload);
#endif

                completionHandler(WTF::move(allInfo));
            });
        });
#else
#if ENABLE(ATTACHMENT_ELEMENT)
        if (allInfo) {
            for (auto& info : borrow(*allInfo))
                addAllowedAttachmentFilePaths(connection, pageID, info.pathsForFileUpload);
        }
#endif
        completionHandler(WTF::move(allInfo));
#endif
    });
}

void WebPasteboardProxy::informationForItemAtIndex(IPC::Connection& connection, uint64_t index, const String& pasteboardName, int64_t changeCount, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(std::optional<PasteboardItemInfo>&&)>&& completionHandler)
{
    if (!canAccessPasteboardTypes(connection, pasteboardName))
        return completionHandler(std::nullopt);

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler(std::nullopt);

    RefPtr process = webProcessProxyForConnection(connection);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&, completionHandler = WTF::move(completionHandler)] mutable {
        auto info = PlatformPasteboard(pasteboardName).informationForItemAtIndex(index, changeCount);

#if PLATFORM(IOS_FAMILY)
        if (!info || !process) {
#if ENABLE(ATTACHMENT_ELEMENT)
            if (info)
                addAllowedAttachmentFilePaths(connection, pageID, info->pathsForFileUpload);
#endif
            completionHandler(WTF::move(info));
            return;
        }

        auto transcodingInfo = findHEICPathsForTranscoding(*info, pageID);
        if (transcodingInfo.isEmpty()) {
#if ENABLE(ATTACHMENT_ELEMENT)
            addAllowedAttachmentFilePaths(connection, pageID, info->pathsForFileUpload);
#endif
            completionHandler(WTF::move(info));
            return;
        }

        auto pathsToTranscode = extractPathsToTranscode(transcodingInfo);
        auto [transcodingUTI, transcodingExtension] = heicTranscodingParameters();

        sharedImageTranscodingQueueSingleton().dispatch([protectedConnection = Ref { connection }, pageID, process = WTF::move(process), info = WTF::move(*info), pathsToTranscode = crossThreadCopy(WTF::move(pathsToTranscode)), transcodingInfo = WTF::move(transcodingInfo), transcodingUTI = crossThreadCopy(WTF::move(transcodingUTI)), transcodingExtension = crossThreadCopy(WTF::move(transcodingExtension)), completionHandler = WTF::move(completionHandler)] mutable {
            assertIsCurrent(sharedImageTranscodingQueueSingleton());

            auto transcodedPaths = transcodeImages(pathsToTranscode, transcodingUTI, transcodingExtension);

            RunLoop::mainSingleton().dispatch([protectedConnection = WTF::move(protectedConnection), pageID, process = WTF::move(process), info = WTF::move(info), transcodedPaths = crossThreadCopy(WTF::move(transcodedPaths)), transcodingInfo = WTF::move(transcodingInfo), completionHandler = WTF::move(completionHandler)] mutable {
                for (size_t i = 0; i < transcodingInfo.size(); ++i) {
                    if (!transcodedPaths[i].isEmpty())
                        borrow(info.pathsForFileUpload)[transcodingInfo[i].pathIndex] = borrow(transcodedPaths)[i];
                }

                notifyNetworkProcessOfTranscodedFiles(process, transcodedPaths);

#if ENABLE(ATTACHMENT_ELEMENT)
                addAllowedAttachmentFilePaths(protectedConnection.get(), pageID, info.pathsForFileUpload);
#endif

                completionHandler(WTF::move(info));
            });
        });
#else
#if ENABLE(ATTACHMENT_ELEMENT)
        if (info)
            addAllowedAttachmentFilePaths(connection, pageID, info->pathsForFileUpload);
#endif
        completionHandler(WTF::move(info));
#endif
    });
}

void WebPasteboardProxy::getPasteboardItemsCount(IPC::Connection& connection, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(uint64_t)>&& completionHandler)
{
    if (!canAccessPasteboardTypes(connection, pasteboardName))
        return completionHandler(0);

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler(0);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).count());
    });
}

void WebPasteboardProxy::readStringFromPasteboard(IPC::Connection& connection, uint64_t index, const String& pasteboardType, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(String&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardType.isEmpty(), connection, completionHandler({ }));

    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).readString(index, pasteboardType));
    });
}

void WebPasteboardProxy::readURLFromPasteboard(IPC::Connection& connection, uint64_t index, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(String&& url, String&& title)>&& completionHandler)
{
    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ }, { });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ }, { });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        String title;
        String url = PlatformPasteboard(pasteboardName).readURL(index, title).string();
        completionHandler(WTF::move(url), WTF::move(title));
    });
}

void WebPasteboardProxy::readBufferFromPasteboard(IPC::Connection& connection, std::optional<uint64_t> index, const String& pasteboardType, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(RefPtr<SharedBuffer>&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardType.isEmpty(), connection, completionHandler({ }));

    if (!canAccessPasteboardData(connection, pasteboardName))
        return completionHandler({ });

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler({ });

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).readBuffer(index, pasteboardType));
    });
}

void WebPasteboardProxy::containsStringSafeForDOMToReadForType(IPC::Connection& connection, const String& type, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(bool)>&& completionHandler)
{
    if (!canAccessPasteboardTypes(connection, pasteboardName))
        return completionHandler(false);

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Read);
    if (!dataOwner)
        return completionHandler(false);

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        completionHandler(PlatformPasteboard(pasteboardName).containsStringSafeForDOMToReadForType(type));
    });
}

// Only allow exploring frames that descend from the provided root frame.
static bool validateFrameIdentifiers(FrameIdentifier rootFrameIdentifier, const HashMap<FrameIdentifier, Ref<WebCore::LegacyWebArchive>>& localFrameArchives, const Vector<FrameIdentifier>& remoteFrameIdentifiers)
{
    auto isInSubtree = [&](WebFrameProxy& frame) {
        for (RefPtr ancestor = &frame; ancestor; ancestor = ancestor->parentFrame()) {
            if (ancestor->frameID() == rootFrameIdentifier)
                return true;
        }
        return false;
    };

    auto isAllowed = [&](FrameIdentifier identifier) {
        if (identifier == rootFrameIdentifier)
            return true;
        RefPtr frame = WebFrameProxy::webFrame(identifier);
        return !frame || isInSubtree(*frame);
    };

    for (auto& [frameIdentifier, archive] : borrow(localFrameArchives)) {
        if (!isAllowed(frameIdentifier))
            return false;
        Ref protectedArchive = archive;
        if (auto archiveFrameIdentifier = protectedArchive->frameIdentifier(); archiveFrameIdentifier && !isAllowed(*archiveFrameIdentifier))
            return false;
        for (auto subframeIdentifier : protectedArchive->subframeIdentifiers()) {
            if (!isAllowed(subframeIdentifier))
                return false;
        }
    }

    for (auto identifier : borrow(remoteFrameIdentifiers)) {
        if (!isAllowed(identifier))
            return false;
    }

    return true;
}

#if PLATFORM(IOS_FAMILY)

void WebPasteboardProxy::writeURLToPasteboard(IPC::Connection& connection, const PasteboardURL& url, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID)
{
    MESSAGE_CHECK(!pasteboardName.isEmpty(), connection);

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return;

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        PlatformPasteboard(pasteboardName).write(url);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, PlatformPasteboard(pasteboardName).changeCount());
        if (auto process = webProcessProxyForConnection(connection))
            process->send(Messages::WebProcess::DidWriteToPasteboardAsynchronously(pasteboardName), 0);
    });
}

void WebPasteboardProxy::writeWebContentToPasteboardInternal(IPC::Connection& connection, const WebCore::PasteboardWebContent& content, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID)
{
    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return;

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        PlatformPasteboard(pasteboardName).write(content);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, PlatformPasteboard(pasteboardName).changeCount());
        if (auto process = webProcessProxyForConnection(connection))
            process->send(Messages::WebProcess::DidWriteToPasteboardAsynchronously(pasteboardName), 0);
    });
}

void WebPasteboardProxy::writeWebContentToPasteboard(IPC::Connection& connection, const WebCore::PasteboardWebContent& content, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID)
{
    MESSAGE_CHECK(!pasteboardName.isEmpty(), connection);

    RefPtr webArchive = content.webArchive;
    if (!webArchive) {
        writeWebContentToPasteboardInternal(connection, content, pasteboardName, pageID);
        return;
    }

    auto rootFrameIdentifier = webArchive->frameIdentifier();
    if (!rootFrameIdentifier) {
        writeWebContentToPasteboardInternal(connection, content, pasteboardName, pageID);
        return;
    }

    MESSAGE_CHECK(validateFrameIdentifiers(*rootFrameIdentifier, content.localFrameArchives, content.remoteFrameIdentifiers), connection);

    Ref senderProcess = WebProcessProxy::fromConnection(connection);
    auto localFrameArchives = content.localFrameArchives;
    createOneWebArchiveFromFrames(senderProcess.get(), *rootFrameIdentifier, WTF::move(localFrameArchives), content.remoteFrameIdentifiers, [connection = Ref { connection }, content, pasteboardName, pageID](auto result) mutable {
        auto updatedContent = content;
        if (result) {
            if (auto data = result->rawDataRepresentation())
                updatedContent.dataInWebArchiveFormat = WebCore::SharedBuffer::create(data.get()).ptr();
        }
        WebPasteboardProxy::singleton().writeWebContentToPasteboardInternal(connection, updatedContent, pasteboardName, pageID);
    });
}

void WebPasteboardProxy::writeImageToPasteboard(IPC::Connection& connection, const WebCore::PasteboardImage& pasteboardImage, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID)
{
    MESSAGE_CHECK(!pasteboardName.isEmpty(), connection);

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return;

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        PlatformPasteboard(pasteboardName).write(pasteboardImage);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, PlatformPasteboard(pasteboardName).changeCount());
        if (auto process = webProcessProxyForConnection(connection))
            process->send(Messages::WebProcess::DidWriteToPasteboardAsynchronously(pasteboardName), 0);
    });
}

void WebPasteboardProxy::writeStringToPasteboard(IPC::Connection& connection, const String& pasteboardType, const String& text, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID)
{
    MESSAGE_CHECK(!pasteboardName.isEmpty(), connection);
    MESSAGE_CHECK(!pasteboardType.isEmpty() || text.isEmpty(), connection);

    auto dataOwner = determineDataOwner(connection, pasteboardName, pageID, PasteboardAccessIntent::Write);
    if (!dataOwner)
        return;

    PlatformPasteboard::performAsDataOwner(*dataOwner, [&] {
        auto previousChangeCount = PlatformPasteboard(pasteboardName).changeCount();
        PlatformPasteboard(pasteboardName).write(pasteboardType, text);
        didModifyContentsOfPasteboard(connection, pasteboardName, previousChangeCount, PlatformPasteboard(pasteboardName).changeCount());
        if (auto process = webProcessProxyForConnection(connection))
            process->send(Messages::WebProcess::DidWriteToPasteboardAsynchronously(pasteboardName), 0);
    });
}

void WebPasteboardProxy::updateSupportedTypeIdentifiers(const Vector<String>& identifiers, const String& pasteboardName, std::optional<WebPageProxyIdentifier>)
{
    PlatformPasteboard(pasteboardName).updateSupportedTypeIdentifiers(identifiers);
}

#endif // PLATFORM(IOS_FAMILY)

std::optional<DataOwnerType> WebPasteboardProxy::determineDataOwner(IPC::Connection& connection, const String& pasteboardName, std::optional<WebPageProxyIdentifier> pageID, PasteboardAccessIntent intent) const
{
    MESSAGE_CHECK_WITH_RETURN_VALUE(!pasteboardName.isEmpty(), connection, std::nullopt);

    RefPtr process = webProcessProxyForConnection(connection);
    MESSAGE_CHECK_WITH_RETURN_VALUE(process, connection, std::nullopt);

    if (!pageID)
        return DataOwnerType::Undefined;

    if (RefPtr page = WebProcessProxy::webPage(*pageID))
        return page->dataOwnerForPasteboard(intent);

    MESSAGE_CHECK_WITH_RETURN_VALUE(process->isPagePendingClose(*pageID), connection, std::nullopt);
    return std::nullopt;
}

void WebPasteboardProxy::PasteboardAccessInformation::grantAccess(WebProcessProxy& process, PasteboardAccessType type)
{
    auto matchIndex = processes.findIf([&](auto& processAndType) {
        return processAndType.first == &process;
    });

    if (matchIndex == notFound) {
        processes.append({ process, type });
        return;
    }

    if (type == PasteboardAccessType::TypesAndData)
        processes[matchIndex].second = type;

    processes.removeAllMatching([](auto& processAndType) {
        return !processAndType.first;
    });
}

void WebPasteboardProxy::PasteboardAccessInformation::revokeAccess(WebProcessProxy& process)
{
    processes.removeFirstMatching([&](auto& processAndType) {
        return processAndType.first == &process;
    });
}

std::optional<WebPasteboardProxy::PasteboardAccessType> WebPasteboardProxy::PasteboardAccessInformation::accessType(WebProcessProxy& process) const
{
    auto matchIndex = processes.findIf([&](auto& processAndType) {
        return processAndType.first == &process;
    });

    if (matchIndex == notFound)
        return std::nullopt;

    return processes[matchIndex].second;
}

void WebPasteboardProxy::writeWebArchiveToPasteBoard(IPC::Connection& connection, const String& pasteboardName, WebCore::FrameIdentifier rootFrameIdentifier, HashMap<FrameIdentifier, Ref<LegacyWebArchive>>&& localFrameArchives, const Vector<FrameIdentifier>& remoteFrameIdentifiers, CompletionHandler<void(WriteWebArchiveToPasteBoardResult, int64_t)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(WriteWebArchiveToPasteBoardResult::FailureOther, 0));
    MESSAGE_CHECK_COMPLETION(validateFrameIdentifiers(rootFrameIdentifier, localFrameArchives, remoteFrameIdentifiers), connection, completionHandler(WriteWebArchiveToPasteBoardResult::FailureDueToInvalidFrameIdentifiers, 0));

    Ref senderProcess = WebProcessProxy::fromConnection(connection);
    RefPtr webFrame = WebFrameProxy::webFrame(rootFrameIdentifier);
    if (!webFrame)
        return completionHandler(WriteWebArchiveToPasteBoardResult::FailureOther, 0);

    RefPtr webPage = webFrame->page();
    if (!webPage)
        return completionHandler(WriteWebArchiveToPasteBoardResult::FailureOther, 0);

    createOneWebArchiveFromFrames(senderProcess.get(), rootFrameIdentifier, WTF::move(localFrameArchives), remoteFrameIdentifiers, [connection = Ref { connection }, pasteboardName, pageIdentifier = webPage->identifier(), completionHandler = WTF::move(completionHandler)](auto result) mutable {
        if (!result)
            return completionHandler(WriteWebArchiveToPasteBoardResult::FailureOther, 0);

        RetainPtr data = result->rawDataRepresentation();
        if (!data)
            return completionHandler(WriteWebArchiveToPasteBoardResult::FailureOther, 0);

        RefPtr buffer = SharedBuffer::create(data.get());
        WebPasteboardProxy::singleton().setPasteboardBufferForType(connection.get(), pasteboardName, String { WebCore::WebArchivePboardType }, RefPtr { buffer }, pageIdentifier, [connection, pasteboardName, pageIdentifier, buffer, completionHandler = WTF::move(completionHandler)](auto) mutable {
            WebPasteboardProxy::singleton().setPasteboardBufferForType(connection.get(), pasteboardName, UTTypeWebArchive.identifier, WTF::move(buffer), pageIdentifier, [completionHandler = WTF::move(completionHandler)](int64_t changeCount) mutable {
                completionHandler(WriteWebArchiveToPasteBoardResult::Success, changeCount);
            });
        });
    });
}

void WebPasteboardProxy::createOneWebArchiveFromFrames(WebProcessProxy& requestedProcess, FrameIdentifier rootFrameIdentifier, HashMap<FrameIdentifier, Ref<WebCore::LegacyWebArchive>>&& localFrameArchives, const Vector<FrameIdentifier>& remoteFrameIdentifiers, CompletionHandler<void(RefPtr<LegacyWebArchive>&&)>&& completionHandler)
{
    RefPtr webFrame = WebFrameProxy::webFrame(rootFrameIdentifier);
    if (!webFrame)
        return completionHandler(nullptr);

    if (&webFrame->process() != &requestedProcess)
        return completionHandler(nullptr);

    RefPtr webPage = webFrame->page();
    if (!webPage)
        return completionHandler(nullptr);

    auto callbackAggregator = LegacyWebArchiveCallbackAggregator::create(rootFrameIdentifier, WTF::move(localFrameArchives), WTF::move(completionHandler));
    HashMap<Ref<WebProcessProxy>, Vector<WebCore::FrameIdentifier>> frameByProcess;
    for (auto frameIdentifier : borrow(remoteFrameIdentifiers)) {
        RefPtr currentFrame = WebFrameProxy::webFrame(frameIdentifier);
        if (!currentFrame)
            continue;

        if (&currentFrame->process() == &requestedProcess) {
            // The frame is not remote to the sender process.
            // This is sync message so we must ensure no dead lock.
            continue;
        }

        if (currentFrame->page() != webPage) {
            // The frame is not on the same page as the root frame.
            continue;
        }

        frameByProcess.ensure(protect(currentFrame->process()), [&] {
            return Vector<WebCore::FrameIdentifier> { };
        }).iterator->value.append(frameIdentifier);
    }

    for (auto& [process, frameIDs] : borrow(frameByProcess)) {
        Ref protectedProcess = process;
        protectedProcess->sendWithAsyncReply(Messages::WebPage::GetWebArchivesForFrames(frameIDs, { }, { }), [frameIDs, callbackAggregator](auto&& result) {
            if (result.size() > frameIDs.size())
                return;
            callbackAggregator->addResult(WTF::move(result));
        }, webPage->webPageIDInProcess(protectedProcess));
    }
}

#if ENABLE(IPC_TESTING_API)
void WebPasteboardProxy::testIPCSharedMemory(IPC::Connection& connection, const String& pasteboardName, const String& pasteboardType, SharedMemory::Handle&& handle, std::optional<WebPageProxyIdentifier> pageID, CompletionHandler<void(int64_t, String&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!pasteboardName.isEmpty(), connection, completionHandler(-1, "error"_str));
    MESSAGE_CHECK_COMPLETION(!pasteboardType.isEmpty(), connection, completionHandler(-1, "error"_str));

    auto sharedMemoryBuffer = SharedMemory::map(WTF::move(handle), SharedMemory::Protection::ReadOnly);
    if (!sharedMemoryBuffer) {
        completionHandler(-1, "error EOM"_s);
        return;
    }

    completionHandler(sharedMemoryBuffer->size(), byteCast<Latin1Character>(sharedMemoryBuffer->span()));
}
#endif

} // namespace WebKit

#undef MESSAGE_CHECK_COMPLETION
#undef MESSAGE_CHECK_WITH_RETURN_VALUE
#undef MESSAGE_CHECK
