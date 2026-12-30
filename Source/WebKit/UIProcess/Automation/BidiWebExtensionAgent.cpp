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
#include "BidiWebExtensionAgent.h"

#if ENABLE(WEBDRIVER_BIDI)

#include "APIAutomationSessionClient.h"
#include "AutomationProtocolObjects.h"
#include "WebAutomationSession.h"
#include "WebAutomationSessionMacros.h"
#include "WebDriverBidiProtocolObjects.h"
#include <utility>
#include <wtf/FileSystem.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/Base64.h>

namespace WebKit {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiWebExtensionAgent);

BidiWebExtensionAgent::BidiWebExtensionAgent(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
    : m_session(session)
    , m_webExtensionDomainDispatcher(BidiWebExtensionBackendDispatcher::create(backendDispatcher, this))
{
}

BidiWebExtensionAgent::~BidiWebExtensionAgent() = default;

void BidiWebExtensionAgent::sessionWillEnd()
{
#if ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
    auto installedExtensionIDs = std::exchange(m_installedExtensionIDs, { });
    RefPtr session = m_session;
    // Cleanup here is best-effort: if the embedder cleared the session delegate before
    // detaching the session from the process pool, canUnloadWebExtension() is false and
    // the delegate is responsible for unloading its own extensions.
    if (!session || !session->canUnloadWebExtension())
        return;

    for (const auto& extensionID : installedExtensionIDs)
        session->unloadWebExtensionWithIdentifier(extensionID.get(), [](bool) { });
#endif
}

void BidiWebExtensionAgent::install(Ref<JSON::Object>&& extensionData, CommandCallback<Inspector::Protocol::BidiWebExtension::Extension>&& callback)
{
    RefPtr session = m_session;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    RefPtr typeValue = extensionData->getValue("type"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!typeValue, InvalidParameter, "The parameter 'extensionData.type' was not found."_s);

    RefPtr<StringImpl> typeString;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!typeValue->asString(typeString), InvalidParameter, "The parameter 'extensionData.type' must be a string."_s);

    using ExtensionDataType = Inspector::Protocol::BidiWebExtension::ExtensionDataType;
    auto type = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<ExtensionDataType>(typeString.get());
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!type, InvalidParameter, "The parameter 'extensionData.type' has an unknown value."_s);

    RefPtr<StringImpl> resourceValue;
    switch (*type) {
    case ExtensionDataType::Path:
    case ExtensionDataType::ArchivePath: {
        RefPtr pathValue = extensionData->getValue("path"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!pathValue, InvalidParameter, "The parameter 'extensionData.path' was not found."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!pathValue->asString(resourceValue), InvalidParameter, "The parameter 'extensionData.path' must be a string."_s);
        break;
    }
    case ExtensionDataType::Base64: {
        RefPtr value = extensionData->getValue("value"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!value, InvalidParameter, "The parameter 'extensionData.value' was not found."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!value->asString(resourceValue), InvalidParameter, "The parameter 'extensionData.value' must be a string."_s);
        break;
    }
    }
    String resource { WTF::move(resourceValue) };

#if !ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
    UNUSED_VARIABLE(resource);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "Installing web extensions is not supported."_s);
#else
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!session->canLoadWebExtension(), NotImplemented, "Installing web extensions is not supported."_s);

    String base64Resource;
    switch (*type) {
    case ExtensionDataType::Path: {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(resource.isEmpty() || !FileSystem::fileExists(resource.impl()), InternalError, "Extension path does not exist."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(FileSystem::fileTypeFollowingSymlinks(resource.impl()) != FileSystem::FileType::Directory, InvalidWebExtension, "Extension path is not a directory."_s);

        auto temporaryArchivePath = FileSystem::createTemporaryZipArchive(resource.impl());
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(isEmpty(temporaryArchivePath), InternalError, "Failed to archive extension directory."_s);

        const auto archiveData = FileSystem::readEntireFile(temporaryArchivePath.get());
        FileSystem::deleteFile(temporaryArchivePath.get());
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!archiveData, InternalError, "Failed to read archived extension directory."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(archiveData->isEmpty(), InvalidWebExtension, "Archived extension directory is empty."_s);

        base64Resource = base64EncodeToString(archiveData->span());
        break;
    }
    case ExtensionDataType::ArchivePath: {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(resource.isEmpty() || !FileSystem::fileExists(resource.impl()), InternalError, "Extension archive path does not exist."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(FileSystem::fileTypeFollowingSymlinks(resource.impl()) == FileSystem::FileType::Directory, InvalidWebExtension, "Extension archive path is a directory."_s);

        const auto archiveData = FileSystem::readEntireFile(resource.impl());
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!archiveData, InternalError, "Failed to read extension archive."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(archiveData->isEmpty(), InvalidWebExtension, "Extension archive is empty."_s);

        base64Resource = base64EncodeToString(archiveData->span());
        break;
    }
    case ExtensionDataType::Base64: {
        auto decoded = WTF::base64Decode(resource, { Base64DecodeOption::ValidatePadding });
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!decoded, InternalError, "Extension base64 data could not be decoded."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(decoded->isEmpty(), InvalidWebExtension, "Extension base64 data is empty."_s);
        base64Resource = WTF::move(resource);
        break;
    }
    }

    session->loadWebExtensionWithOptions(API::AutomationSessionWebExtensionResourceOptionsBase64, base64Resource.impl(), [weakThis = WeakPtr { *this }, callback = WTF::move(callback)](const String& extensionID) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(extensionID.isEmpty(), InvalidWebExtension, "Failed to install web extension."_s);

        if (CheckedPtr protectedThis = weakThis)
            protectedThis->m_installedExtensionIDs.add(extensionID.impl());

        callback(extensionID.impl());
    });
#endif
}

void BidiWebExtensionAgent::uninstall(StringImpl* extension, CommandCallback<void>&& callback)
{
    RefPtr session = m_session;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

#if !ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
    UNUSED_PARAM(extension);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NoSuchExtension, "No web extension with that identifier is installed."_s);
#else
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(isEmpty(extension) || !m_installedExtensionIDs.contains(extension) || !session->canUnloadWebExtension(), NoSuchExtension, "No web extension with that identifier is installed."_s);

    session->unloadWebExtensionWithIdentifier(extension, [weakThis = WeakPtr { *this }, extension = RefPtr { extension }, callback = WTF::move(callback)](bool success) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!success, NoSuchExtension, "No web extension with that identifier is installed."_s);

        if (CheckedPtr protectedThis = weakThis)
            protectedThis->m_installedExtensionIDs.remove(extension);

        callback({ });
    });
#endif
}

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
