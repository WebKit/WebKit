import AppIntents
import Combine
import Foundation
import Metal
import OSLog
import Security
import Spatial
import SwiftUI
import UIKit
import os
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

#if ENABLE_QUICKLOOK_FULLSCREEN
#if USE_APPLE_INTERNAL_SDK
import QuickLook
#elseif canImport(QuickLook_SPI_Temp)
import QuickLook_SPI_Temp
#endif
#endif

#if ENABLE_MODEL_PROCESS
import RealityKit
#endif

#if ENABLE_WEBXR && WTF_PLATFORM_VISION
import CompositorServices
import Synchronization
import _CompositorServices_SwiftUI
#endif

#if WTF_PLATFORM_VISION
import AVFoundation
import RealityKit
#if USE_APPLE_INTERNAL_SDK
import AVKit
#else
import AVKit_SPI
#endif
#endif

#if ENABLE_WRITING_TOOLS
#if USE_APPLE_INTERNAL_SDK
import WritingTools
#else
import WritingTools_SPI
import UIKit_SPI
#endif
#endif

#if ENABLE_GPU_PROCESS_MODEL && canImport(RealityCoreDeformation, _version: 23.0.2) && canImport(ShaderGraph, _version: 159.0.3) && arch(arm64)
import QuartzCore
import RealityKit
import USDKit
import UniformTypeIdentifiers
import _USDKit_RealityKit
#endif
