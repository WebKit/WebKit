// Top-level imports
import AppKit
import Foundation

// SDK frameworks pulled in transitively
import AudioToolbox
import Carbon
import CoreAudio
import CoreMIDI
import CoreMedia
import ImageCaptureCore
import NaturalLanguage
import Network
import PDFKit
import Quartz
import QuickLook
import QuickLookUI

// Modules from the WebKit stack, used by WebKit
import JavaScriptCore
import JavaScriptCore_Internal
import JavaScriptCore_Private
import WebCore_Private
import bmalloc
import wtf

#if USE_APPLE_INTERNAL_SDK
@_weakLinked @_spi(Private) @_spi(ForAppKitOnly) import SwiftUI
#else
import SwiftUI_SPI
#endif
