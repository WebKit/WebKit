/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#include "Logging.h"
#include "WebKitSharedExportMacros.h"
#include <wtf/FileSystem.h>
#include <wtf/SoftLinking.h>
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#include <wtf/posix/POSIXExtras.h>

namespace WebKit {

extern void* WebKitSwiftLibrary(bool isOptional = false);
void* WebKitSwiftLibrary(bool isOptional)
{
    static void* library = [isOptional] {
        void* library = nullptr;
        // Start by searching for the library in DYLD_LIBRARY_PATH:
        if ((library = dlopen("libWebKitSwift.dylib", RTLD_NOW)))
            return library;

        // Then search in the Frameworks/ directory of the currently loaded version of WebKit.framework:
        Dl_info info { };
        if (dladdr((const void*)&WebKitSwiftLibrary, &info) && *info.dli_fname) {
            auto dliPath = String::fromUTF8(info.dli_fname);
            if (dliPath.isNull())
                return library;
            auto webkitFrameworkDirectory = WTF::FileSystemImpl::parentPath(dliPath.impl());
            auto dylibPath = WTF::FileSystemImpl::pathByAppendingComponent(webkitFrameworkDirectory, "Frameworks/libWebKitSwift.dylib"_s);
            if ((library = posixDlopen(makeUTF8CString(dylibPath), RTLD_NOW)))
                return library;
        }

        if (!isOptional)
            RELEASE_ASSERT_WITH_MESSAGE(library, "%s", dlerror());
        else
            RELEASE_LOG_ERROR(Process, "Failed to load libWebKitSwift.dylib: %s", dlerror());
        return library;
    }();
    return library;
}

}

SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKGroupSessionObserver, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKSExperienceController, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKSLinearMediaContentMetadata, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKSLinearMediaPlayer, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKSLinearMediaTimeRange, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKSLinearMediaTrack, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKPreviewWindowController, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKRKEntity, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIntelligenceReplacementTextEffectCoordinator, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIntelligenceSmartReplyTextEffectCoordinator, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKSLinearMediaSpatialVideoMetadata, WEBKIT_SHARED_EXPORT)
#if HAVE(CORE_RE)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKStageModeInteractionDriver, WEBKIT_SHARED_EXPORT)
#endif
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, CredentialUpdaterShim, WEBKIT_SHARED_EXPORT)
#if ENABLE(PHONE_NUMBER_POSSESSION)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKPhoneNumberPossessionPlatformManager, WEBKIT_SHARED_EXPORT)
#endif
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKMarketplaceKit, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_WITH_EXPORT_AND_IS_OPTIONAL(WebKit, WebKitSwift, WKIdentityDocumentRawRequestValidator, WEBKIT_SHARED_EXPORT, isInBaseSystem());
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKISO18013Request, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentRawRequest, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentMobileDocumentElementInfo, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentMobileDocumentPresentmentRequest, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_WITH_EXPORT_AND_IS_OPTIONAL(WebKit, WebKitSwift, WKIdentityDocumentPresentmentController, WEBKIT_SHARED_EXPORT, isInBaseSystem());
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentMobileDocumentIndividualDocumentRequest, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentMobileDocumentRequest, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentOpenID4VPClaimPathComponent, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentOpenID4VPClaimValue, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentOpenID4VPClaimsQuery, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentOpenID4VPCredentialQuery, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentOpenID4VPCredentialSetQuery, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentOpenID4VPRequest, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentOpenID4VPTrustedAuthoritiesQuery, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentOpenID4VPVerifierIdentity, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentRequest, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKIdentityDocumentPresentmentRequestAuthenticationCertificate, WEBKIT_SHARED_EXPORT);
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKTextAnimationManager, WEBKIT_SHARED_EXPORT)
#if ENABLE(WEBXR) && (PLATFORM(MAC) || PLATFORM(VISION))
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKWebXRImmersiveSpaceHost, WEBKIT_SHARED_EXPORT)
#endif

// Model API - Main Classes
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeUSDConfiguration, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeReceiver, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeModelLoader, WEBKIT_SHARED_EXPORT)

SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeMeshPart, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeVertexAttributeFormat, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeVertexLayout, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeMeshDescriptor, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeSkinningData, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeBlendShapeData, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeRenormalizationData, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeDeformationData, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeImageAsset, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeTextureLevelInfo, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeUpdateMesh, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeUpdateTexture, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeUpdateMaterial, WEBKIT_SHARED_EXPORT)

SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeInputOutput, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeEdge, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeBuiltin, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeValueString, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeConstantContainer, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeNode, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeMaterialGraph, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeRemovals, WEBKIT_SHARED_EXPORT)
SOFT_LINK_CLASS_FOR_SOURCE_OPTIONAL_WITH_EXPORT(WebKit, WebKitSwift, WKBridgeTypedResourceId, WEBKIT_SHARED_EXPORT)
