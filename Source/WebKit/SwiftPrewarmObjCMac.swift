// What WebKitSwift and _WebKit_SwiftUI import on macOS, plus the SDK frameworks that
// WebKit's headers pull in (ImageCaptureCore, PDFKit, Quartz, QuickLook, QuickLookUI).

import AppKit
import Foundation
import ImageCaptureCore
import Metal
import OSLog
import PDFKit
import Quartz
import QuickLook
import QuickLookUI
import SwiftUI
import simd

#if HAVE_AVEXPERIENCECONTROLLER
import AVKit
import AVKit_Private
#endif

#if HAVE_CREDENTIAL_UPDATE_API
import AuthenticationServices
#endif

#if ENABLE_MEDIA_SESSION_COORDINATOR && HAVE_GROUP_ACTIVITIES
import AVFoundation
import Combine
import GroupActivities
#if !USE_APPLE_INTERNAL_SDK
import GroupActivities_SPI
#endif
#endif

#if HAVE_DIGITAL_CREDENTIALS_UI
import IdentityDocumentServices
import IdentityDocumentServicesUI
#endif

#if HAVE_MARKETPLACE_KIT
import MarketplaceKit
#endif

#if ENABLE_QUICKLOOK_FULLSCREEN && !USE_APPLE_INTERNAL_SDK
import QuickLook_SPI_Temp
#endif

#if ENABLE_MODEL_PROCESS
import RealityKit
import Spatial
#endif

#if ENABLE_WEBXR
import ARKit
import CompositorServices
import _ARKit_SwiftUI
import _CompositorServices_SwiftUI
#endif

#if ENABLE_WRITING_TOOLS
#if USE_APPLE_INTERNAL_SDK
import WritingTools
import WritingToolsUI_Private._WTTextEffectView
import WritingToolsUI_Private._WTSweepTextEffect
import WritingToolsUI_Private._WTReplaceTextEffect
#else
import WritingTools_SPI
import WritingToolsUI_Private_SPI
#endif
#endif

#if ENABLE_GPU_PROCESS_MODEL && canImport(RealityCoreDeformation, _version: 23.0.2) && canImport(ShaderGraph, _version: 159.0.3) && arch(arm64)
import QuartzCore
import RealityKit
import Spatial
import USDKit
import UniformTypeIdentifiers
import _USDKit_RealityKit
#endif
