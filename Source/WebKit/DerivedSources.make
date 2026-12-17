# Copyright (C) 2010-2025 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#     notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#     notice, this list of conditions and the following disclaimer in the
#     documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

VPATH = \
    $(WebKit2) \
    $(WebKit2)/GPUProcess \
    $(WebKit2)/GPUProcess/graphics \
    $(WebKit2)/GPUProcess/mac \
    $(WebKit2)/GPUProcess/media \
    $(WebKit2)/GPUProcess/media/ios \
    $(WebKit2)/GPUProcess/webrtc \
    $(WebKit2)/ModelProcess \
    $(WebKit2)/NetworkProcess \
    $(WebKit2)/NetworkProcess/Cookies \
    $(WebKit2)/NetworkProcess/cache \
    $(WebKit2)/NetworkProcess/CustomProtocols \
    $(WebKit2)/NetworkProcess/mac \
    $(WebKit2)/NetworkProcess/webrtc \
    $(WebKit2)/NetworkProcess/IndexedDB \
    $(WebKit2)/NetworkProcess/ServiceWorker \
    $(WebKit2)/NetworkProcess/WebStorage \
    $(WebKit2)/NetworkProcess/storage \
    $(WebKit2)/Platform \
    $(WebKit2)/Resources/SandboxProfiles/ios \
    $(WebKit2)/Shared \
    $(WebKit2)/Shared/API/Cocoa \
    $(WebKit2)/Shared/ApplePay \
    $(WebKit2)/Shared/Authentication \
    $(WebKit2)/Shared/mac \
    $(WebKit2)/Shared/Notifications \
    $(WebKit2)/WebProcess/ApplePay \
    $(WebKit2)/WebProcess/Automation \
    $(WebKit2)/WebProcess/Cache \
    $(WebKit2)/WebProcess/Databases/IndexedDB \
    $(WebKit2)/WebProcess/DigitalCredentials \
    $(WebKit2)/WebProcess/Extensions/Interfaces \
    $(WebKit2)/WebProcess/FullScreen \
    $(WebKit2)/WebProcess/Geolocation \
    $(WebKit2)/WebProcess/GPU \
    $(WebKit2)/WebProcess/GPU/graphics \
    $(WebKit2)/WebProcess/GPU/media \
    $(WebKit2)/WebProcess/GPU/media/ios \
    $(WebKit2)/WebProcess/GPU/webrtc \
    $(WebKit2)/WebProcess/IconDatabase \
    $(WebKit2)/WebProcess/Inspector \
    $(WebKit2)/WebProcess/MediaCache \
    $(WebKit2)/WebProcess/MediaSession \
    $(WebKit2)/WebProcess/MediaStream \
    $(WebKit2)/WebProcess/Model \
    $(WebKit2)/WebProcess/Network \
    $(WebKit2)/WebProcess/Network/webrtc \
    $(WebKit2)/WebProcess/Notifications \
    $(WebKit2)/WebProcess/OriginData \
    $(WebKit2)/WebProcess/Plugins \
    $(WebKit2)/WebProcess/ResourceCache \
	$(WebKit2)/WebProcess/Speech \
    $(WebKit2)/WebProcess/Storage \
    $(WebKit2)/WebProcess/UserContent \
    $(WebKit2)/WebProcess/WebAuthentication \
    $(WebKit2)/WebProcess/WebCoreSupport \
    $(WebKit2)/WebProcess/WebPage \
    $(WebKit2)/WebProcess/WebPage/Cocoa \
    $(WebKit2)/WebProcess/WebPage/RemoteLayerTree \
    $(WebKit2)/WebProcess/WebStorage \
    $(WebKit2)/WebProcess/cocoa \
    $(WebKit2)/WebProcess/ios \
    $(WebKit2)/WebProcess \
    $(WebKit2)/UIProcess \
    $(WebKit2)/UIProcess/Automation \
    $(WebKit2)/UIProcess/Cocoa \
    $(WebKit2)/UIProcess/Databases \
    $(WebKit2)/UIProcess/DigitalCredentials \
    $(WebKit2)/UIProcess/Downloads \
    $(WebKit2)/UIProcess/GPU \
    $(WebKit2)/UIProcess/Inspector \
    $(WebKit2)/UIProcess/Inspector/Agents \
    $(WebKit2)/UIProcess/Media \
    $(WebKit2)/UIProcess/Media/cocoa \
    $(WebKit2)/UIProcess/MediaStream \
    $(WebKit2)/UIProcess/Model \
    $(WebKit2)/UIProcess/Network \
    $(WebKit2)/UIProcess/Network/CustomProtocols \
    $(WebKit2)/UIProcess/Notifications \
    $(WebKit2)/UIProcess/PDF \
    $(WebKit2)/UIProcess/PhoneNumberPossession \
    $(WebKit2)/UIProcess/RemoteLayerTree \
    $(WebKit2)/UIProcess/Storage \
    $(WebKit2)/UIProcess/UserContent \
    $(WebKit2)/UIProcess/WebAuthentication \
    $(WebKit2)/UIProcess/mac \
    $(WebKit2)/UIProcess/ios \
    $(WebKit2)/webpushd \
    $(WebKit2)/webpushd/mac \
    $(WEBKITADDITIONS_HEADER_SEARCH_PATHS) \
#

# Workaround for rdar://84212106.
find_tool = $(realpath $(shell xcrun --sdk $(SDK_NAME) -f $(1)))

PYTHON := $(call find_tool,python3)
PERL := perl
RUBY := ruby

ifeq ($(OS),Windows_NT)
    DELETE = cmd //C del
else
    DELETE = rm -f
endif

to-pattern = $(join $(basename $1), $(subst .,%,$(suffix $1)))

# Only the first match is used, since the file can be present both in the build output and in the SDK;
# use the file from the build.
find-webkitadditions-file = $(firstword $(wildcard $(addsuffix /$1,$(WEBKITADDITIONS_HEADER_SEARCH_PATHS))))

WEBKITADDITIONS_SERIALIZATION_IN_FILES :=
WEBKITADDITIONS_EXTENSION_INTERFACES :=
WEBKITADDITIONS_EXTENSION_PARTIAL_IDLS :=
WEBKITADDITIONS_MESSAGES_IN_FILES :=
-include $(call find-webkitadditions-file,WebExtensionAdditions.make)

MESSAGE_RECEIVERS = \
	LogStream \
	NetworkProcess/Authentication/AuthenticationManager \
	NetworkProcess/NetworkBroadcastChannelRegistry \
	NetworkProcess/NetworkConnectionToWebProcess \
	NetworkProcess/NetworkContentRuleListManager \
	NetworkProcess/CustomProtocols/LegacyCustomProtocolManager \
	NetworkProcess/NetworkSocketChannel \
	NetworkProcess/ServiceWorker/WebSWServerConnection \
	NetworkProcess/ServiceWorker/ServiceWorkerDownloadTask \
	NetworkProcess/ServiceWorker/ServiceWorkerFetchTask \
	NetworkProcess/ServiceWorker/WebSWServerToContextConnection \
	NetworkProcess/SharedWorker/WebSharedWorkerServerConnection \
	NetworkProcess/SharedWorker/WebSharedWorkerServerToContextConnection \
	NetworkProcess/NetworkProcess \
	NetworkProcess/NetworkResourceLoader \
	NetworkProcess/webrtc/NetworkMDNSRegister \
	NetworkProcess/webrtc/NetworkRTCProvider \
	NetworkProcess/webrtc/NetworkRTCMonitor \
	NetworkProcess/webrtc/RTCDataChannelRemoteManagerProxy \
	NetworkProcess/webtransport/NetworkTransportSession \
	NetworkProcess/Cookies/WebCookieManager \
	NetworkProcess/storage/NetworkStorageManager \
	Shared/AuxiliaryProcess \
	Shared/API/Cocoa/RemoteObjectRegistry \
	Shared/ApplePay/WebPaymentCoordinatorProxy \
	Shared/Notifications/NotificationManagerMessageHandler \
	Shared/IPCConnectionTester \
	Shared/IPCStreamTester \
	Shared/IPCTester \
	Shared/IPCTesterReceiver \
	UIProcess/WebFullScreenManagerProxy \
	UIProcess/RemoteLayerTree/RemoteLayerTreeDrawingAreaProxy \
	UIProcess/GPU/GPUProcessProxy \
	UIProcess/WebAuthentication/WebAuthenticatorCoordinatorProxy \
	UIProcess/WebPasteboardProxy \
	UIProcess/Inspector/WebInspectorBackendProxy \
	UIProcess/Inspector/Agents/ProxyingNetworkAgent \
	UIProcess/Inspector/Agents/ProxyingPageAgent \
	UIProcess/Inspector/WebInspectorUIProxy \
	UIProcess/Inspector/RemoteWebInspectorUIProxy \
	UIProcess/Inspector/WebInspectorUIExtensionControllerProxy \
	UIProcess/DrawingAreaProxy \
	UIProcess/WebFrameProxy \
	UIProcess/WebFrameProxyFromNetworkProcess \
	UIProcess/Network/NetworkProcessProxy \
	UIProcess/Network/CustomProtocols/LegacyCustomProtocolManagerProxy \
	UIProcess/WebPageProxy \
	UIProcess/VisitedLinkStore \
	UIProcess/ios/WebDeviceOrientationUpdateProviderProxy \
	UIProcess/ios/SmartMagnificationController \
	UIProcess/Cocoa/SecItemShimProxy \
	UIProcess/WebGeolocationManagerProxy \
	UIProcess/WebLockRegistryProxy \
	UIProcess/WebPermissionControllerProxy \
	UIProcess/Cocoa/PlaybackSessionManagerProxy \
	UIProcess/Cocoa/VideoPresentationManagerProxy \
	UIProcess/ViewGestureController \
	UIProcess/WebProcessProxy \
	UIProcess/Automation/WebAutomationSession \
	UIProcess/WebProcessPool \
	UIProcess/WebScreenOrientationManagerProxy \
	UIProcess/Downloads/DownloadProxy \
	UIProcess/Extensions/WebExtensionContext \
	UIProcess/Extensions/WebExtensionController \
	UIProcess/Media/AudioSessionRoutingArbitratorProxy \
	UIProcess/Media/RemoteMediaSessionCoordinatorProxy \
	UIProcess/Media/RemoteMediaSessionManagerProxy \
	UIProcess/Model/ModelProcessProxy \
	UIProcess/PhoneNumberPossession/WebPhoneNumberPossessionCoordinatorProxy \
	UIProcess/SpeechRecognitionRemoteRealtimeMediaSourceManager \
	UIProcess/SpeechRecognitionServer \
	UIProcess/XR/PlatformXRSystem \
	UIProcess/WebBackForwardList \
	WebProcess/Databases/IndexedDB/WebIDBConnectionToServer \
	WebProcess/DigitalCredentials/DigitalCredentialsCoordinator \
	WebProcess/Extensions/WebExtensionContextProxy \
	WebProcess/Extensions/WebExtensionControllerProxy \
	WebProcess/Media/RemoteMediaSessionManager \
	WebProcess/GPU/GPUProcessConnection \
	WebProcess/GPU/graphics/RemoteImageBufferProxy \
	WebProcess/GPU/graphics/RemoteRenderingBackendProxy \
	WebProcess/GPU/graphics/RemoteGraphicsContextGLProxy \
	WebProcess/GPU/graphics/WebGPU/RemoteGPUProxy \
	WebProcess/GPU/webrtc/LibWebRTCCodecs \
	WebProcess/GPU/webrtc/SampleBufferDisplayLayer \
	WebProcess/GPU/media/AudioVideoRendererRemoteMessageReceiver \
	WebProcess/GPU/media/MediaPlayerPrivateRemote \
	WebProcess/GPU/media/RemoteAudioHardwareListener \
	WebProcess/GPU/media/RemoteAudioSession \
	WebProcess/GPU/media/RemoteAudioSourceProviderManager \
	WebProcess/GPU/media/RemoteCDMInstance \
	WebProcess/GPU/media/RemoteCDMInstanceSession \
	WebProcess/GPU/media/RemoteImageDecoderAVFManager \
	WebProcess/GPU/media/RemoteLegacyCDMSession \
	WebProcess/GPU/media/RemoteMediaResourceLoaderProxy \
	WebProcess/GPU/media/RemoteRemoteCommandListener \
	WebProcess/GPU/media/ios/RemoteMediaSessionHelper \
	WebProcess/GPU/webrtc/RemoteVideoFrameObjectHeapProxyProcessor \
	WebProcess/WebStorage/StorageAreaMap \
	WebProcess/UserContent/WebUserContentController \
	WebProcess/Inspector/WasmDebuggerDispatcher \
	WebProcess/Inspector/WebInspectorBackend \
	WebProcess/Inspector/WebInspectorInterruptDispatcher \
	WebProcess/Inspector/WebInspectorUI \
	WebProcess/Inspector/WebInspectorUIExtensionController \
	WebProcess/Inspector/RemoteWebInspectorUI \
	WebProcess/MediaSession/RemoteMediaSessionCoordinator \
	WebProcess/Model/ModelProcessConnection \
	WebProcess/Model/ModelProcessModelPlayer \
	WebProcess/Network/WebSocketChannel \
	WebProcess/Network/NetworkProcessConnection \
	WebProcess/Network/WebResourceLoader \
	WebProcess/Network/WebTransportSession \
	WebProcess/Network/webrtc/LibWebRTCNetwork \
	WebProcess/Network/webrtc/RTCDataChannelRemoteManager \
	WebProcess/Network/webrtc/WebRTCMonitor \
	WebProcess/Network/webrtc/WebRTCResolver \
	WebProcess/WebCoreSupport/RemoteWebLockRegistry \
	WebProcess/WebCoreSupport/WebBroadcastChannelRegistry \
	WebProcess/WebCoreSupport/WebDeviceOrientationUpdateProvider \
	WebProcess/WebCoreSupport/WebFileSystemStorageConnection \
	WebProcess/WebCoreSupport/WebPermissionController \
	WebProcess/WebCoreSupport/WebScreenOrientationManager \
	WebProcess/WebCoreSupport/WebSpeechRecognitionConnection \
	WebProcess/Speech/SpeechRecognitionRealtimeMediaSourceManager \
	WebProcess/Storage/WebSharedWorkerContextManagerConnection \
	WebProcess/Storage/WebSharedWorkerObjectConnection \
	WebProcess/Storage/WebSWContextManagerConnection \
	WebProcess/Storage/WebSWClientConnection \
	WebProcess/WebProcess \
	WebProcess/cocoa/PlaybackSessionManager \
	WebProcess/cocoa/RemoteCaptureSampleManager \
	WebProcess/cocoa/UserMediaCaptureManager \
	WebProcess/cocoa/VideoPresentationManager \
	WebProcess/Geolocation/WebGeolocationManager \
	WebProcess/Automation/WebAutomationSessionProxy \
	WebProcess/FullScreen/WebFullScreenManager \
	WebProcess/ApplePay/WebPaymentCoordinator \
	WebProcess/Notifications/WebNotificationManager \
	WebProcess/WebPage/EventDispatcher \
	WebProcess/WebPage/RemoteLayerTree/RemoteScrollingCoordinator \
	WebProcess/WebPage/ViewGestureGeometryCollector \
	WebProcess/WebPage/DrawingArea \
	WebProcess/WebPage/WebFrame \
	WebProcess/WebPage/WebPage \
	WebProcess/WebPage/WebPageTesting \
	WebProcess/WebPage/VisitedLinkTableController \
	WebProcess/WebPage/Cocoa/TextCheckingControllerProxy \
	WebProcess/WebPage/ViewUpdateDispatcher \
	WebProcess/XR/PlatformXRSystemProxy \
	GPUProcess/GPUConnectionToWebProcess \
	GPUProcess/RemoteSharedResourceCache \
	GPUProcess/ShapeDetection/RemoteBarcodeDetector \
	GPUProcess/ShapeDetection/RemoteFaceDetector \
	GPUProcess/ShapeDetection/RemoteTextDetector \
	GPUProcess/graphics/Model/RemoteMesh \
	GPUProcess/graphics/RemoteGraphicsContext \
	GPUProcess/graphics/RemoteGraphicsContextGL \
	GPUProcess/graphics/RemoteImageBuffer \
	GPUProcess/graphics/RemoteImageBufferSet \
	GPUProcess/graphics/RemoteRenderingBackend \
	GPUProcess/graphics/RemoteSnapshotRecorder \
	GPUProcess/graphics/WebGPU/RemoteAdapter \
	GPUProcess/graphics/WebGPU/RemoteBindGroup \
	GPUProcess/graphics/WebGPU/RemoteBindGroupLayout \
	GPUProcess/graphics/WebGPU/RemoteBuffer \
	GPUProcess/graphics/WebGPU/RemoteCommandBuffer \
	GPUProcess/graphics/WebGPU/RemoteCommandEncoder \
	GPUProcess/graphics/WebGPU/RemoteCompositorIntegration \
	GPUProcess/graphics/WebGPU/RemoteComputePassEncoder \
	GPUProcess/graphics/WebGPU/RemoteComputePipeline \
	GPUProcess/graphics/WebGPU/RemoteDevice \
	GPUProcess/graphics/WebGPU/RemoteExternalTexture \
	GPUProcess/graphics/WebGPU/RemoteGPU \
	GPUProcess/graphics/WebGPU/RemotePipelineLayout \
	GPUProcess/graphics/WebGPU/RemotePresentationContext \
	GPUProcess/graphics/WebGPU/RemoteQuerySet \
	GPUProcess/graphics/WebGPU/RemoteQueue \
	GPUProcess/graphics/WebGPU/RemoteRenderBundle \
	GPUProcess/graphics/WebGPU/RemoteRenderBundleEncoder \
	GPUProcess/graphics/WebGPU/RemoteRenderPassEncoder \
	GPUProcess/graphics/WebGPU/RemoteRenderPipeline \
	GPUProcess/graphics/WebGPU/RemoteSampler \
	GPUProcess/graphics/WebGPU/RemoteShaderModule \
	GPUProcess/graphics/WebGPU/RemoteTexture \
	GPUProcess/graphics/WebGPU/RemoteTextureView \
	GPUProcess/graphics/WebGPU/RemoteXRBinding \
	GPUProcess/graphics/WebGPU/RemoteXRProjectionLayer \
	GPUProcess/graphics/WebGPU/RemoteXRSubImage \
	GPUProcess/graphics/WebGPU/RemoteXRView \
	GPUProcess/webrtc/LibWebRTCCodecsProxy \
	GPUProcess/webrtc/RemoteSampleBufferDisplayLayerManager \
	GPUProcess/webrtc/RemoteSampleBufferDisplayLayer \
	GPUProcess/webrtc/RemoteAudioMediaStreamTrackRendererInternalUnitManager \
	GPUProcess/webrtc/UserMediaCaptureManagerProxy \
	GPUProcess/GPUProcess \
	GPUProcess/media/RemoteImageDecoderAVFProxy \
	GPUProcess/media/RemoteLegacyCDMSessionProxy \
	GPUProcess/media/RemoteLegacyCDMFactoryProxy \
	GPUProcess/media/RemoteAudioSessionProxy \
	GPUProcess/media/RemoteAudioVideoRendererProxyManager \
	GPUProcess/media/RemoteCDMInstanceSessionProxy \
	GPUProcess/media/RemoteCDMProxy \
	GPUProcess/media/ios/RemoteMediaSessionHelperProxy \
	GPUProcess/media/RemoteAudioDestinationManager \
	GPUProcess/media/RemoteCDMFactoryProxy \
	GPUProcess/media/RemoteCDMInstanceProxy \
	GPUProcess/media/RemoteLegacyCDMProxy \
	GPUProcess/media/RemoteMediaEngineConfigurationFactoryProxy \
	GPUProcess/media/RemoteMediaPlayerManagerProxy \
	GPUProcess/media/RemoteMediaPlayerProxy \
	GPUProcess/media/RemoteMediaResourceLoader \
	GPUProcess/media/RemoteVideoFrameObjectHeap \
	GPUProcess/media/RemoteRemoteCommandListenerProxy \
	ModelProcess/ModelConnectionToWebProcess \
	ModelProcess/ModelProcess \
	ModelProcess/ModelProcessModelPlayerManagerProxy \
	ModelProcess/cocoa/ModelProcessModelPlayerProxy \
	webpushd/PushClientConnection \
#

GENERATE_MESSAGE_RECEIVER_SCRIPT = $(WebKit2)/Scripts/generate-message-receiver.py
GENERATE_MESSAGE_RECEIVER_SCRIPTS = \
    $(GENERATE_MESSAGE_RECEIVER_SCRIPT) \
    $(WebKit2)/Scripts/webkit/__init__.py \
    $(WebKit2)/Scripts/webkit/messages.py \
    $(WebKit2)/Scripts/webkit/model.py \
    $(WebKit2)/Scripts/webkit/parser.py \
    $(WebKit2)/Scripts/webkit/opaque_ipc_types.py \
    $(WebKit2)/Scripts/webkit/opaque_ipc_types.tracking.in \
    $(WebKit2)/Scripts/webkit/output.py \
    $(WebKit2)/Scripts/webkit/swift_types.py \
    $(WebKit2)/Scripts/webkit/untrusted_origins.py \
    $(WebKit2)/DerivedSources.make \
#

ifneq ($(SDKROOT),)
	SDK_FLAGS=-isysroot $(SDKROOT)
endif

ifeq ($(ENABLE_ADDRESS_SANITIZER),YES)
	SANITIZE_FLAGS += -fsanitize=address
endif

ifeq ($(ENABLE_UNDEFINED_BEHAVIOR_SANITIZER),YES)
	SANITIZE_FLAGS += -fsanitize=undefined
endif

# Track SANITIZE_FLAGS changes so .sb files are regenerated when switching
# between sanitizer and non-sanitizer builds. Use $(shell ...) to update the
# stamp file at Makefile parse time, avoiding .PHONY which would cause Make to
# always consider the stamp (and its dependents) out of date.
SANITIZE_FLAGS_STAMP = .sanitize-flags.stamp
$(shell echo '$(SANITIZE_FLAGS)' | cmp -s - $(SANITIZE_FLAGS_STAMP) || echo '$(SANITIZE_FLAGS)' > $(SANITIZE_FLAGS_STAMP))

WK_CURRENT_ARCH=$(word 1, $(ARCHS))
TARGET_TRIPLE_FLAGS=-target $(WK_CURRENT_ARCH)-$(LLVM_TARGET_TRIPLE_VENDOR)-$(LLVM_TARGET_TRIPLE_OS_VERSION)$(LLVM_TARGET_TRIPLE_SUFFIX)

FRAMEWORK_FLAGS := $(addprefix -F, $(BUILT_PRODUCTS_DIR) $(FRAMEWORK_SEARCH_PATHS) $(SYSTEM_FRAMEWORK_SEARCH_PATHS))
HEADER_FLAGS := $(addprefix -I, $(BUILT_PRODUCTS_DIR) $(HEADER_SEARCH_PATHS) $(SYSTEM_HEADER_SEARCH_PATHS))
EXTERNAL_FLAGS := -DRELEASE_WITHOUT_OPTIMIZATIONS $(addprefix -D, $(GCC_PREPROCESSOR_DEFINITIONS))

platform_h_compiler_command = $(CC) -std=c++2b -x c++ $(1) $(SANITIZE_FLAGS) $(SDK_FLAGS) $(TARGET_TRIPLE_FLAGS) $(FRAMEWORK_FLAGS) $(HEADER_FLAGS) $(EXTERNAL_FLAGS) -include "wtf/Platform.h" /dev/null

FEATURE_AND_PLATFORM_FLAGS_RESPONSE_FILE = platform-enabled-swift-args.$(WK_CURRENT_ARCH).resp
FEATURE_AND_PLATFORM_FLAGS := $(shell cat $(FEATURE_AND_PLATFORM_FLAGS_RESPONSE_FILE))
FEATURE_AND_PLATFORM_DEFINES := $(patsubst -D%, %, $(filter -D%, $(FEATURE_AND_PLATFORM_FLAGS)))

MESSAGE_RECEIVER_FILES := $(addsuffix MessageReceiver.cpp,$(notdir $(MESSAGE_RECEIVERS)))
MESSAGES_FILES := $(addsuffix Messages.h,$(notdir $(MESSAGE_RECEIVERS)))

GENERATED_MESSAGES_FILES := $(addprefix IPC/,$(MESSAGE_RECEIVER_FILES) $(MESSAGES_FILES) MessageNames.h MessageNames.cpp MessageNamesGPU.cpp MessageNamesLookup.cpp MessageNamesModel.cpp MessageNamesNetworking.cpp MessageArgumentDescriptions.cpp)
GENERATED_MESSAGES_FILES_AS_PATTERNS := $(call to-pattern, $(GENERATED_MESSAGES_FILES))

MESSAGES_IN_FILES := $(addsuffix .messages.in,$(MESSAGE_RECEIVERS))

SANDBOX_IMPORT_DIR=$(SDKROOT)/usr/local/share/sandbox/profiles/embedded/imports
ifeq ($(RC_XBS),YES)
	RC_XBS_PREPROCESSOR_FLAG=-DRC_XBS=1
else
	RC_XBS_PREPROCESSOR_FLAG=-DRC_XBS=0
endif

.PHONY : all

# Log messages

all : WebKitLogDefinitions.h

WEBKIT_LOG_DECLARATIONS_FILES = \
    WebKitLogDefinitions.h \
    WebKitVirtualLogFunctions.h \

$(WEBKIT_LOG_DECLARATIONS_FILES) : Platform/LogMessages.in
	@echo Creating WebKit log definitions $@
	$(PYTHON) $(WebCorePrivateHeaders)/generate-log-declarations.py $< $(WEBKIT_LOG_DECLARATIONS_FILES)

LOG_OUTPUT_FILES = \
    LogStream.messages.in \
    LogMessagesDeclarations.h \
    LogMessagesImplementations.h \
    WebKitLogClientDeclarations.h \
    WebCoreLogClientDeclarations.h \

LOG_IN_FILES = \
	$(WebKit2)/Platform/LogMessages.in \
	$(WebCorePrivateHeaders)/LogMessages.in \

GENERATE_DERIVED_LOG_SOURCES_SCRIPT = $(WebKit2)/Scripts/generate-derived-log-sources.py

$(LOG_OUTPUT_FILES) : $(GENERATE_DERIVED_LOG_SOURCES_SCRIPT) $(LOG_IN_FILES) $(FEATURE_AND_PLATFORM_DEFINE_DEPENDENCIES)
	@echo Generating derived log sources from $(LOG_IN_FILES)
	PYTHONPATH=$(WebCorePrivateHeaders) $(PYTHON) $(GENERATE_DERIVED_LOG_SOURCES_SCRIPT) $(LOG_IN_FILES) $(LOG_OUTPUT_FILES) "$(FEATURE_AND_PLATFORM_DEFINES)"

all : $(GENERATED_MESSAGES_FILES)

# A receiver may be extended by a <Receiver>Additions.messages.in fragment in WebKitAdditions; see
# splice_additions() in generate-message-receiver.py. The script finds them by receiver name, but
# they are listed here as well so make and DerivedSources-input.xcfilelist both track them.
WEBKITADDITIONS_MESSAGES_IN_FILES += WebPageProxyAdditions.messages.in

MESSAGES_IN_ADDITIONS_ARGS := $(foreach D,$(WEBKITADDITIONS_HEADER_SEARCH_PATHS),--additions-dir $D)
MESSAGES_IN_ADDITIONS_FILES := $(foreach I,$(WEBKITADDITIONS_MESSAGES_IN_FILES),$(call find-webkitadditions-file,$I))

$(GENERATED_MESSAGES_FILES_AS_PATTERNS) : $(LOG_OUTPUT_FILES) $(MESSAGES_IN_FILES) $(MESSAGES_IN_ADDITIONS_FILES) $(GENERATE_MESSAGE_RECEIVER_SCRIPTS)
	$(PYTHON) $(GENERATE_MESSAGE_RECEIVER_SCRIPT) $(WebKit2) --output-dir=IPC $(MESSAGES_IN_ADDITIONS_ARGS) $(MESSAGE_RECEIVERS)

TEXT_PREPROCESSOR_FLAGS=-E -P -w

ifeq ($(USE_SYSTEM_CONTENT_PATH),YES)
	SANDBOX_DEFINES = -DUSE_SYSTEM_CONTENT_PATH=1 -DSYSTEM_CONTENT_PATH=$(SYSTEM_CONTENT_PATH)
endif

SANDBOX_PROFILES_WITHOUT_WEBPUSHD = \
	com.apple.WebProcess.sb \
	com.apple.WebProcess.x86.sb \
	com.apple.WebKit.NetworkProcess.sb \
	com.apple.WebKit.GPUProcess.sb

ifeq ($(WK_RELOCATABLE_WEBPUSHD),YES)
WEBPUSHD_SANDBOX_PROFILE = \
	com.apple.WebKit.webpushd.relocatable.mac.sb
else
WEBPUSHD_SANDBOX_PROFILE = \
	com.apple.WebKit.webpushd.mac.sb
endif

SANDBOX_PROFILES_EMBEDDED = \
	com.apple.WebKit.adattributiond.sb \
	com.apple.WebKit.webpushd.sb \
	com.apple.WebKit.GPU.sb \
	com.apple.WebKit.Networking.sb \
	com.apple.WebKit.WebContent.sb

ifneq ($(filter xr%,$(WK_PLATFORM_NAME)),)
SANDBOX_PROFILES_EMBEDDED += com.apple.WebKit.Model.sb
endif

ifeq ($(WK_PLATFORM_NAME), iphoneos)
SANDBOX_PROFILES_EMBEDDED += com.apple.WebKit.GPU.Development.sb \
	com.apple.WebKit.Networking.Development.sb \
	com.apple.WebKit.WebContent.Development.sb
endif

sandbox-profiles-embedded : $(SANDBOX_PROFILES_EMBEDDED)

all : $(SANDBOX_PROFILES_WITHOUT_WEBPUSHD) $(WEBPUSHD_SANDBOX_PROFILE) $(SANDBOX_PROFILES_EMBEDDED)

NOTIFICATION_ALLOW_LISTS = \
	Resources/cocoa/NotificationAllowList/EmbeddedForwardedNotifications.def \
	Resources/cocoa/NotificationAllowList/ForwardedNotifications.def \
	Resources/cocoa/NotificationAllowList/MacForwardedNotifications.def \
	Resources/cocoa/NotificationAllowList/NonForwardedNotifications.def

%.sb : %.sb.in $(NOTIFICATION_ALLOW_LISTS)
	@echo Pre-processing $* sandbox profile...
	grep -o '^[^;]*' $< | $(CC) $(RC_XBS_PREPROCESSOR_FLAG) $(SANITIZE_FLAGS) $(SDK_FLAGS) $(TARGET_TRIPLE_FLAGS) $(SANDBOX_DEFINES) $(TEXT_PREPROCESSOR_FLAGS) $(FRAMEWORK_FLAGS) $(HEADER_FLAGS) $(EXTERNAL_FLAGS) -include "wtf/Platform.h" - > $@.tmp
	$(WebKit2)/Scripts/compile-sandbox.sh $@.tmp $* $(SDK_NAME) $(SANDBOX_IMPORT_DIR)
	mv $@.tmp $@

# Only these sandbox profiles use ASAN_ENABLED or UBSAN_ENABLED and need
# regeneration when SANITIZE_FLAGS changes.
com.apple.WebKit.GPUProcess.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebKit.NetworkProcess.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebProcess.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebProcess.x86.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebKit.GPU.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebKit.GPU.Development.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebKit.Model.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebKit.Networking.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebKit.Networking.Development.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebKit.WebContent.sb : $(SANITIZE_FLAGS_STAMP)
com.apple.WebKit.WebContent.Development.sb : $(SANITIZE_FLAGS_STAMP)

JSON_RPC_GENERATOR_SCRIPTS = \
	$(JavaScriptCore_SCRIPTS_DIR)/cpp_generator_templates.py \
	$(JavaScriptCore_SCRIPTS_DIR)/cpp_generator.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generate_cpp_backend_dispatcher_header.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generate_cpp_backend_dispatcher_implementation.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generate_cpp_frontend_dispatcher_header.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generate_cpp_frontend_dispatcher_implementation.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generate_cpp_protocol_types_header.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generate_cpp_protocol_types_implementation.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generator_templates.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generator.py \
	$(JavaScriptCore_SCRIPTS_DIR)/models.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generate-inspector-protocol-bindings.py \
	$(JavaScriptCore_SCRIPTS_DIR)/generate-combined-inspector-json.py \
	$(JavaScriptCore_SCRIPTS_DIR)/UpdateContents.py \
#

AUTOMATION_PROTOCOL_INPUT_FILES = \
    $(WebKit2)/UIProcess/Automation/Automation.json \
#

AUTOMATION_PROTOCOL_OUTPUT_FILES = \
    AutomationBackendDispatchers.h \
    AutomationBackendDispatchers.cpp \
    AutomationFrontendDispatchers.h \
    AutomationFrontendDispatchers.cpp \
    AutomationProtocolObjects.h \
    AutomationProtocolObjects.cpp \
#
AUTOMATION_PROTOCOL_OUTPUT_PATTERNS = $(call to-pattern, $(AUTOMATION_PROTOCOL_OUTPUT_FILES))

# Files for the Automation protocol which implements WebDriver Classic commands.
$(AUTOMATION_PROTOCOL_OUTPUT_PATTERNS) : $(AUTOMATION_PROTOCOL_INPUT_FILES) $(JSON_RPC_GENERATOR_SCRIPTS)
	$(PYTHON) $(JavaScriptCore_SCRIPTS_DIR)/generate-inspector-protocol-bindings.py --framework WebKit --backend --outputDir . $(AUTOMATION_PROTOCOL_INPUT_FILES)

all : $(AUTOMATION_PROTOCOL_OUTPUT_FILES)

# For JavaScript Selenium / WebDriver atoms, generate symbols with byte arrays that contain the minified file contents.
%ScriptSource.h : %.js $(JavaScriptCore_SCRIPTS_DIR)/jsmin.py $(JavaScriptCore_SCRIPTS_DIR)/xxd.pl
	echo "//# sourceURL=__InjectedScript_$(notdir $<)" > $(basename $(notdir $<)).min.js
	$(PYTHON) $(JavaScriptCore_SCRIPTS_DIR)/jsmin.py < $< >> $(basename $(notdir $<)).min.js
	$(PERL) $(JavaScriptCore_SCRIPTS_DIR)/xxd.pl $(basename $(notdir $<))ScriptSource $(basename $(notdir $<)).min.js $@
	$(DELETE) $(basename $(notdir $<)).min.js

all : WebAutomationSessionProxyScriptSource.h

WEBDRIVER_BIDI_PROTOCOL_INPUT_FILES = \
    $(WebKit2)/UIProcess/Automation/protocol/BidiBrowser.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiBrowsingContext.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiDigitalCredentials.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiEmulation.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiInput.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiLog.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiNetwork.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiPermissions.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiScript.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiSession.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiStorage.json \
    $(WebKit2)/UIProcess/Automation/protocol/BidiWebExtension.json \
#

WEBDRIVER_BIDI_PROTOCOL_OUTPUT_FILES = \
    WebDriverBidiBackendDispatchers.h \
    WebDriverBidiBackendDispatchers.cpp \
    WebDriverBidiFrontendDispatchers.h \
    WebDriverBidiFrontendDispatchers.cpp \
    WebDriverBidiProtocolObjects.h \
    WebDriverBidiProtocolObjects.cpp \
#

# The combined JSON file depends on the actual set of domains and their file contents, so that
# adding, modifying, or removing domains will trigger regeneration of inspector files.
.PHONY: force
EnabledWebDriverBidiDomains : $(JavaScriptCore_SCRIPTS_DIR)/UpdateContents.py force
	$(PYTHON) $(JavaScriptCore_SCRIPTS_DIR)/UpdateContents.py '$(WEBDRIVER_BIDI_PROTOCOL_INPUT_FILES)' $@

CombinedWebDriverBidiDomains.json : $(JavaScriptCore_SCRIPTS_DIR)/generate-combined-inspector-json.py $(WEBDRIVER_BIDI_PROTOCOL_INPUT_FILES) EnabledWebDriverBidiDomains
	$(PYTHON) $(JavaScriptCore_SCRIPTS_DIR)/generate-combined-inspector-json.py $(WEBDRIVER_BIDI_PROTOCOL_INPUT_FILES) "$(FEATURE_AND_PLATFORM_DEFINES)" > ./CombinedWebDriverBidiDomains.json

WEBDRIVER_BIDI_PROTOCOL_OUTPUT_PATTERNS = $(call to-pattern, $(WEBDRIVER_BIDI_PROTOCOL_OUTPUT_FILES))

# Files for the WebDriverBidi protocol which implements WebDriver BiDi commands.
$(WEBDRIVER_BIDI_PROTOCOL_OUTPUT_PATTERNS) : CombinedWebDriverBidiDomains.json $(JSON_RPC_GENERATOR_SCRIPTS)
	$(PYTHON) $(JavaScriptCore_SCRIPTS_DIR)/generate-inspector-protocol-bindings.py --framework WebDriverBidi --backend --outputDir . ./CombinedWebDriverBidiDomains.json

all : $(WEBDRIVER_BIDI_PROTOCOL_OUTPUT_FILES)

# WebPreferences generation

# Only the first match is used, since the file can be present both in the build output and in the SDK.
WEB_PREFERENCES_ADDITIONS = $(firstword $(wildcard $(addsuffix /WebPreferencesAdditions.yaml, $(WEBKITADDITIONS_HEADER_SEARCH_PATHS))))

WEB_PREFERENCES = \
    $(WTF_BUILD_SCRIPTS_DIR)/Preferences/UnifiedWebPreferences.yaml \
    $(WEB_PREFERENCES_ADDITIONS) \
    $(ADDITIONAL_WEB_PREFERENCES_INPUT_FILES) \
#

WEB_PREFERENCES_TEMPLATES = \
    $(WebKit2)/Scripts/PreferencesTemplates/SharedPreferencesForWebProcess.h.erb \
    $(WebKit2)/Scripts/PreferencesTemplates/SharedPreferencesForWebProcess.cpp.erb \
    $(WebKit2)/Scripts/PreferencesTemplates/SharedPreferencesForWebProcess.serialization.in.erb \
    $(WebKit2)/Scripts/PreferencesTemplates/WebPageUpdatePreferences.cpp.erb \
    $(WebKit2)/Scripts/PreferencesTemplates/WebPreferencesDefinitions.h.erb \
    $(WebKit2)/Scripts/PreferencesTemplates/WebPreferencesFeatures.cpp.erb \
    $(WebKit2)/Scripts/PreferencesTemplates/WebPreferencesGetterSetters.cpp.erb \
    $(WebKit2)/Scripts/PreferencesTemplates/WebPreferencesKeys.cpp.erb \
    $(WebKit2)/Scripts/PreferencesTemplates/WebPreferencesKeys.h.erb \
    $(WebKit2)/Scripts/PreferencesTemplates/WebPreferencesStoreDefaultsMap.cpp.erb \
#
WEB_PREFERENCES_FILES = $(basename $(notdir $(WEB_PREFERENCES_TEMPLATES)))
WEB_PREFERENCES_PATTERNS = $(call to-pattern, $(WEB_PREFERENCES_FILES))

all : $(WEB_PREFERENCES_FILES)

$(WEB_PREFERENCES_PATTERNS) : $(WTF_BUILD_SCRIPTS_DIR)/GeneratePreferences.rb $(WEB_PREFERENCES_TEMPLATES) $(WEB_PREFERENCES)
	$(RUBY) $< --frontend WebKit $(addprefix --template , $(WEB_PREFERENCES_TEMPLATES)) $(WEB_PREFERENCES)

# Security flag generation

SECURITY_FLAGS = \
    $(WTF_BUILD_SCRIPTS_DIR)/Preferences/SecurityFlags.yaml \
#

SECURITY_FLAGS_TEMPLATES = \
    $(WebKit2)/Scripts/SecurityFlagsTemplates/SecurityFlags.h.erb \
    $(WebKit2)/Scripts/SecurityFlagsTemplates/SecurityFlags.cpp.erb \
    $(WebKit2)/Scripts/SecurityFlagsTemplates/SecurityFlags.serialization.in.erb \
#
SECURITY_FLAGS_FILES = $(basename $(notdir $(SECURITY_FLAGS_TEMPLATES)))
SECURITY_FLAGS_PATTERNS = $(call to-pattern, $(SECURITY_FLAGS_FILES))

all : $(SECURITY_FLAGS_FILES)

$(SECURITY_FLAGS_PATTERNS) : $(WTF_BUILD_SCRIPTS_DIR)/GenerateSecurityFlags.rb $(SECURITY_FLAGS_TEMPLATES) $(SECURITY_FLAGS)
	$(RUBY) $< $(addprefix --template , $(SECURITY_FLAGS_TEMPLATES)) $(SECURITY_FLAGS)

SERIALIZATION_DESCRIPTION_FILES = \
	GPUProcess/GPUProcessCreationParameters.serialization.in \
	GPUProcess/GPUProcessPreferences.serialization.in \
	GPUProcess/GPUProcessSessionParameters.serialization.in \
	GPUProcess/graphics/PathSegment.serialization.in \
	GPUProcess/graphics/RemoteGraphicsContextGLInitializationState.serialization.in \
	GPUProcess/graphics/WebGPU/RemoteGPURequestAdapterResponse.serialization.in \
	GPUProcess/media/AudioTrackPrivateRemoteConfiguration.serialization.in \
	GPUProcess/media/InitializationSegmentInfo.serialization.in \
	GPUProcess/media/MediaDescriptionInfo.serialization.in \
	GPUProcess/media/RemoteMediaPlayerProxyConfiguration.serialization.in \
	GPUProcess/media/TextTrackPrivateRemoteConfiguration.serialization.in \
	GPUProcess/media/TrackPrivateRemoteConfiguration.serialization.in \
	GPUProcess/media/VideoTrackPrivateRemoteConfiguration.serialization.in \
	ModelProcess/ModelProcessCreationParameters.serialization.in \
	NetworkProcess/NetworkActivityTracker.serialization.in \
	NetworkProcess/NetworkProcessCreationParameters.serialization.in \
	NetworkProcess/NetworkResourceLoadParameters.serialization.in \
	NetworkProcess/NetworkSessionCreationParameters.serialization.in \
	NetworkProcess/PreconnectRequest.serialization.in \
	NetworkProcess/Classifier/ITPThirdPartyData.serialization.in \
	NetworkProcess/Classifier/ITPThirdPartyDataForSpecificFirstParty.serialization.in \
	NetworkProcess/PrivateClickMeasurement/PrivateClickMeasurementManagerInterface.serialization.in \
	NetworkProcess/storage/FileSystemStorageError.serialization.in \
	NetworkProcess/webtransport/WebTransport.serialization.in \
	Platform/IPC/ConnectionHandle.serialization.in \
	Platform/IPC/FormDataReference.serialization.in \
	Platform/IPC/IPCEvent.serialization.in \
	Platform/IPC/IPCSemaphore.serialization.in \
	Platform/IPC/MessageFlags.serialization.in \
	Platform/IPC/ObjectIdentifierReference.serialization.in \
	Platform/IPC/SharedBufferReference.serialization.in \
	Platform/IPC/SharedFileHandle.serialization.in \
	Platform/IPC/StreamServerConnection.serialization.in \
	Platform/IPC/TransferString.serialization.in \
	Platform/cocoa/MediaPlaybackTargetContextSerialized.serialization.in \
	Shared/Automation/BidiScriptResultOwnership.serialization.in \
	Shared/AuxiliaryProcessCreationParameters.serialization.in \
	Shared/Automation/BidiPreloadScripts.serialization.in \
	Shared/JavaScriptEvaluationResult.serialization.in \
	Shared/API/APIArray.serialization.in \
	Shared/API/APIData.serialization.in \
	Shared/API/APIDictionary.serialization.in \
	Shared/API/APIError.serialization.in \
	Shared/API/APIFrameHandle.serialization.in \
	Shared/API/APIGeometry.serialization.in \
	Shared/API/APINumber.serialization.in \
	Shared/API/APIObject.serialization.in \
	Shared/API/APIPageHandle.serialization.in \
	Shared/API/APIString.serialization.in \
	Shared/API/APIURL.serialization.in \
	Shared/API/APIURLRequest.serialization.in \
	Shared/API/APIURLResponse.serialization.in \
	Shared/API/APIUserContentURLPattern.serialization.in \
	Shared/AccessibilityPreferences.serialization.in \
	Shared/AdditionalFonts.serialization.in \
	Shared/AlternativeTextClient.serialization.in \
	Shared/AppPrivacyReportTestingData.serialization.in \
	Shared/Authentication/AuthenticationChallengeDisposition.serialization.in \
	Shared/BackgroundFetchChange.serialization.in \
	Shared/BackgroundFetchState.serialization.in \
	Shared/CacheModel.serialization.in \
	Shared/Cocoa/CacheStoragePolicy.serialization.in \
	Shared/Cocoa/CoreIPCAVOutputContext.serialization.in \
	Shared/Cocoa/CoreIPCArray.serialization.in \
	Shared/Cocoa/CoreIPCAuditToken.serialization.in \
	Shared/Cocoa/CoreIPCCFType.serialization.in \
	Shared/Cocoa/CoreIPCCFURL.serialization.in \
	Shared/Cocoa/CoreIPCColor.serialization.in \
	Shared/Cocoa/CoreIPCContacts.serialization.in \
	Shared/Cocoa/CoreIPCDDScannerResult.serialization.in \
	Shared/Cocoa/CoreIPCData.serialization.in \
	Shared/Cocoa/CoreIPCDate.serialization.in \
	Shared/Cocoa/CoreIPCDateComponents.serialization.in \
	Shared/Cocoa/CoreIPCDictionary.serialization.in \
	Shared/Cocoa/CoreIPCError.serialization.in \
	Shared/Cocoa/CoreIPCCVPixelBufferRef.serialization.in \
	Shared/Cocoa/CoreIPCLocale.serialization.in \
	Shared/Cocoa/CoreIPCNSCFObject.serialization.in \
	Shared/Cocoa/CoreIPCNSShadow.serialization.in \
	Shared/Cocoa/CoreIPCNSURLCredential.serialization.in \
	Shared/Cocoa/CoreIPCNSURLProtectionSpace.serialization.in \
	Shared/Cocoa/CoreIPCNSURLRequest.serialization.in \
	Shared/Cocoa/CoreIPCNSValue.serialization.in \
	Shared/Cocoa/CoreIPCNull.serialization.in \
	Shared/Cocoa/CoreIPCPassKit.serialization.in \
	Shared/Cocoa/CoreIPCPersonNameComponents.serialization.in \
	Shared/Cocoa/CoreIPCPKDateComponentsRange.serialization.in \
	Shared/Cocoa/CoreIPCPKPayment.serialization.in \
	Shared/Cocoa/CoreIPCPKPaymentMerchantSession.serialization.in \
	Shared/Cocoa/CoreIPCPKPaymentMethod.serialization.in \
	Shared/Cocoa/CoreIPCPKPaymentSetupFeature.serialization.in \
	Shared/Cocoa/CoreIPCPKPaymentToken.serialization.in \
	Shared/Cocoa/CoreIPCPKShippingMethod.serialization.in \
	Shared/Cocoa/CoreIPCPlist.serialization.in \
	Shared/Cocoa/CoreIPCPresentationIntent.serialization.in \
	Shared/Cocoa/CoreIPCString.serialization.in \
	Shared/Cocoa/CoreIPCStringSet.serialization.in \
	Shared/Cocoa/CoreIPCURL.serialization.in \
	Shared/Cocoa/CoreIPCCFCharacterSet.serialization.in \
	Shared/Cocoa/CursorContext.serialization.in \
	Shared/Cocoa/DataDetectionResult.serialization.in \
	Shared/Cocoa/GestureTypes.serialization.in \
	Shared/Cocoa/InsertTextOptions.serialization.in \
	Shared/Cocoa/InteractionInformationAtPosition.serialization.in \
	Shared/Cocoa/InteractionInformationRequest.serialization.in \
	Shared/Cocoa/RemoteObjectInvocation.serialization.in \
	Shared/Cocoa/RevealItem.serialization.in \
	Shared/Cocoa/SecItemRequestData.serialization.in \
	Shared/Cocoa/SecItemResponseData.serialization.in \
	Shared/Cocoa/SharedCARingBuffer.serialization.in \
	Shared/Cocoa/WebCoreArgumentCodersCocoa.serialization.in \
	Shared/CallbackID.serialization.in \
	Shared/ContentInversion.serialization.in \
	Shared/ContentWorldData.serialization.in \
	Shared/ContextMenuContextData.serialization.in \
	Shared/CoordinateSystem.serialization.in \
	Shared/DebuggableInfoData.serialization.in \
	Shared/DocumentEditingContext.serialization.in \
	Shared/DragControllerAction.serialization.in \
	Shared/DragEventForwardingData.serialization.in \
	Shared/DrawingAreaInfo.serialization.in \
	Shared/EditingRange.serialization.in \
	Shared/EditorState.serialization.in \
	Shared/KeyEventInterpretationContext.serialization.in \
	Shared/Extensions/WebExtensionActionClickBehavior.serialization.in \
	Shared/Extensions/WebExtensionAlarmParameters.serialization.in \
	Shared/Extensions/WebExtensionBookmarkParameters.serialization.in \
	Shared/Extensions/WebExtensionCommandParameters.serialization.in \
	Shared/Extensions/WebExtensionContentWorldType.serialization.in \
	Shared/Extensions/WebExtensionContext.serialization.in \
	Shared/Extensions/WebExtensionContextParameters.serialization.in \
	Shared/Extensions/WebExtensionControllerParameters.serialization.in \
	Shared/Extensions/WebExtensionCookieParameters.serialization.in \
	Shared/Extensions/WebExtensionDynamicScripts.serialization.in \
	Shared/Extensions/WebExtensionEventListenerType.serialization.in \
	Shared/Extensions/WebExtensionFrameParameters.serialization.in \
	Shared/Extensions/WebExtensionMatchedRuleParameters.serialization.in \
	Shared/Extensions/WebExtensionMenuItem.serialization.in \
	Shared/Extensions/WebExtensionMessage.serialization.in \
	Shared/Extensions/WebExtensionMessageSenderParameters.serialization.in \
	Shared/Extensions/WebExtensionMessageTargetParameters.serialization.in \
	Shared/Extensions/WebExtensionNotification.serialization.in \
	Shared/Extensions/WebExtensionOffscreenDocumentParameters.serialization.in \
	Shared/Extensions/WebExtensionSidebarParameters.serialization.in \
	Shared/Extensions/WebExtensionStorage.serialization.in \
	Shared/Extensions/WebExtensionTab.serialization.in \
	Shared/Extensions/WebExtensionWindow.serialization.in \
	Shared/FileSystemHandleInfo.serialization.in \
	Shared/FileSystemSyncAccessHandleInfo.serialization.in \
	Shared/FocusedElementInformation.serialization.in \
	Shared/FrameInfoData.serialization.in \
	Shared/FrameTreeCreationParameters.serialization.in \
	Shared/FrameTreeNodeData.serialization.in \
	Shared/FullScreenMediaDetails.serialization.in \
	Shared/Gamepad/GamepadData.serialization.in \
	Shared/GPUProcessConnectionParameters.serialization.in \
	Shared/GPUProcessMediaCodecCapabilities.serialization.in \
	Shared/GoToBackForwardItemParameters.serialization.in \
	Shared/ImageOptions.serialization.in \
	Shared/ImmersiveElementDetails.serialization.in \
	Shared/InspectorExtensionTypes.serialization.in \
	Shared/InspectorNetworkTypes.serialization.in \
	Shared/InspectorPageTypes.serialization.in \
	Shared/IPCTester.serialization.in \
	Shared/ios/DynamicViewportSizeUpdate.serialization.in \
	Shared/ios/HardwareKeyboardState.serialization.in \
	Shared/ios/DragInitiationResult.serialization.in \
	Shared/ios/WebAutocorrectionContext.serialization.in \
	Shared/ios/WebAutocorrectionData.serialization.in \
	Shared/mac/CoreIPCDDSecureActionContext.serialization.in \
	Shared/JavaScriptCore.serialization.in \
	Shared/LayerTreeContext.serialization.in \
	Shared/LoadParameters.serialization.in \
	Shared/LoginDetectionMethod.serialization.in \
	Shared/MediaPlaybackState.serialization.in \
	Shared/Model.serialization.in \
	Shared/ModelProcessConnectionParameters.serialization.in \
	Shared/MonotonicObjectIdentifier.serialization.in \
	Shared/NavigationActionData.serialization.in \
	Shared/NavigationResponseProcessSwap.serialization.in \
	Shared/NetworkProcessConnectionParameters.serialization.in \
	Shared/NodeHitTestResult.serialization.in \
	Shared/PDFAccessibilityDisplayModeState.serialization.in \
	Shared/PDFDisplayMode.serialization.in \
	Shared/Pasteboard.serialization.in \
	Shared/PlatformPopupMenuData.serialization.in \
	Shared/PolicyDecision.serialization.in \
	Shared/PrintInfo.serialization.in \
	Shared/ProcessQualified.serialization.in \
	Shared/ProfiledScriptSource.serialization.in \
	Shared/ProvisionalFrameCreationParameters.serialization.in \
	Shared/PushMessageForTesting.serialization.in \
	Shared/RTCNetwork.serialization.in \
	Shared/RTCPacketOptions.serialization.in \
	Shared/RemoteWebTouchEvent.serialization.in \
	Shared/RemoteWorkerInitializationData.serialization.in \
	Shared/RemoteWorkerType.serialization.in \
	Shared/ResourceLoadInfo.serialization.in \
	Shared/ResourceLoadStatisticsParameters.serialization.in \
	Shared/RotationMonitoringReason.serialization.in \
	Shared/RunJavaScriptParameters.serialization.in \
	Shared/SameDocumentNavigationType.serialization.in \
	Shared/SandboxExtension.serialization.in \
	Shared/ScriptTrackingPrivacyFilter.serialization.in \
	Shared/ScrollingAccelerationCurve.serialization.in \
	Shared/SerializedNode.serialization.in \
	Shared/ServiceWorkerTimingInfo.serialization.in \
	Shared/SessionState.serialization.in \
	Shared/ShareableSpatialImage.serialization.in \
	Shared/SyntheticEditingCommandType.serialization.in \
	Shared/TextFlags.serialization.in \
	Shared/TextAnimationTypes.serialization.in \
	Shared/TextManipulationParameters.serialization.in \
	Shared/TextRecognitionResult.serialization.in \
	Shared/TextRecognitionUpdateResult.serialization.in \
	Shared/URLSchemeTaskParameters.serialization.in \
	Shared/UndoOrRedo.serialization.in \
	Shared/UserContentControllerParameters.serialization.in \
	Shared/UserData.serialization.in \
	Shared/UserInterfaceIdiom.serialization.in \
	Shared/WebCompiledContentRuleListData.serialization.in \
	Shared/ViewWindowCoordinates.serialization.in \
	Shared/VisibleContentRectUpdateInfo.serialization.in \
	Shared/VolumetricSceneContentContext.serialization.in \
	Shared/WTFArgumentCoders.serialization.in \
	Shared/WebBackForwardListCounts.serialization.in \
	Shared/WebContextMenuItemData.serialization.in \
	Shared/WebCoreArgumentCoders.serialization.in \
	Shared/WebCoreArgumentCodersAuth.serialization.in \
	Shared/WebCoreArgumentCodersMedia.serialization.in \
	Shared/WebCoreArgumentCodersNetwork.serialization.in \
	Shared/WebCoreArgumentCodersPayment.serialization.in \
	Shared/WebCoreArgumentCodersStorage.serialization.in \
	Shared/WebCoreFont.serialization.in \
	Shared/WebEvent.serialization.in \
	Shared/WebFindOptions.serialization.in \
	Shared/WebFoundTextRange.serialization.in \
	Shared/WebFrameMetrics.serialization.in \
	Shared/WebGL.serialization.in \
	Shared/WebHitTestResultData.serialization.in \
	Shared/WebImage.serialization.in \
	Shared/WebNavigationDataStore.serialization.in \
	Shared/WebPageCreationParameters.serialization.in \
	Shared/WebPageNetworkParameters.serialization.in \
	Shared/WebPageGroupData.serialization.in \
	Shared/WebPopupItem.serialization.in \
	Shared/WebPreferencesStore.serialization.in \
	Shared/WebProcessCreationParameters.serialization.in \
	Shared/WebProcessDataStoreParameters.serialization.in \
	Shared/WebPushDaemonConnectionConfiguration.serialization.in \
	Shared/WebPushMessage.serialization.in \
	Shared/WebsiteAutoplayPolicy.serialization.in \
	Shared/WebsiteAutoplayQuirk.serialization.in \
	Shared/WebsitePoliciesData.serialization.in \
	Shared/WebsitePopUpPolicy.serialization.in \
	Shared/WebsitePushAndNotificationsEnabledPolicy.serialization.in \
	Shared/WriteWebArchiveToPasteBoardResult.serialization.in \
	Shared/ApplePay/ApplePayPaymentSetupFeatures.serialization.in \
	Shared/ApplePay/PaymentSetupConfiguration.serialization.in \
	Shared/ApplePay/WebPaymentCoordinatorProxy.serialization.in \
	Shared/Databases/IndexedDB/WebIDBResult.serialization.in \
	Shared/RemoteLayerTree/RemoteLayerTree.serialization.in \
	Shared/RemoteLayerTree/BufferAndBackendInfo.serialization.in \
	Shared/RemoteLayerTree/RemoteScrollingCoordinatorTransaction.serialization.in \
	Shared/RemoteLayerTree/RemoteScrollingUIState.serialization.in \
	Shared/cf/CFTypes.serialization.in \
	Shared/cf/CoreIPCBoolean.serialization.in \
	Shared/cf/CoreIPCCFArray.serialization.in \
	Shared/cf/CoreIPCCFDictionary.serialization.in \
	Shared/cf/CoreIPCCGColorSpace.serialization.in \
	Shared/cf/CoreIPCNumber.serialization.in \
	Shared/cf/CoreIPCSecAccessControl.serialization.in \
	Shared/cf/CoreIPCSecCertificate.serialization.in \
	Shared/cf/CoreIPCSecKeychainItem.serialization.in \
	Shared/cf/CoreIPCSecTrust.serialization.in \
	Shared/graphics/BufferIdentifierSet.serialization.in \
	Shared/graphics/DisplayListData.serialization.in \
	Shared/graphics/PrepareBackingStoreBuffersData.serialization.in \
	Shared/graphics/RemoteImageBufferSetConfiguration.serialization.in \
	Shared/mac/PDFContextMenuItem.serialization.in \
	Shared/mac/WebHitTestResultPlatformData.serialization.in \
	Shared/WebsiteDataStoreParameters.serialization.in \
	Shared/WebsiteData/TimeBasedEvictionMode.serialization.in \
	Shared/WebsiteData/UnifiedOriginStorageLevel.serialization.in \
	Shared/WebsiteData/WebsiteData.serialization.in \
	Shared/WebsiteData/WebsiteDataFetchOption.serialization.in \
	Shared/WebsiteData/WebsiteDataType.serialization.in \
	Shared/WebGPU/WebGPUBindGroupDescriptor.serialization.in \
	Shared/WebGPU/WebGPUBindGroupLayoutDescriptor.serialization.in \
	Shared/WebGPU/WebGPUBindGroupLayoutEntry.serialization.in \
	Shared/WebGPU/WebGPUBufferDescriptor.serialization.in \
	Shared/WebGPU/WebGPUCommandBufferDescriptor.serialization.in \
	Shared/WebGPU/WebGPUCommandEncoderDescriptor.serialization.in \
	Shared/WebGPU/WebGPUCompilationMessage.serialization.in \
	Shared/WebGPU/WebGPUComputePassDescriptor.serialization.in \
	Shared/WebGPU/WebGPUComputePipelineDescriptor.serialization.in \
	Shared/WebGPU/WebGPUDepthStencilState.serialization.in \
	Shared/WebGPU/WebGPUDeviceDescriptor.serialization.in \
	Shared/WebGPU/WebGPUExtent3D.serialization.in \
	Shared/WebGPU/WebGPUExternalTextureBindingLayout.serialization.in \
	Shared/WebGPU/WebGPUExternalTextureDescriptor.serialization.in \
	Shared/WebGPU/WebGPUFeatureName.serialization.in \
	Shared/WebGPU/WebGPUFragmentState.serialization.in \
	Shared/WebGPU/WebGPUImageCopyBuffer.serialization.in \
	Shared/WebGPU/WebGPUImageCopyExternalImage.serialization.in \
	Shared/WebGPU/WebGPUImageCopyTexture.serialization.in \
	Shared/WebGPU/WebGPUImageCopyTextureTagged.serialization.in \
	Shared/WebGPU/WebGPUImageDataLayout.serialization.in \
	Shared/WebGPU/WebGPUMultisampleState.serialization.in \
	Shared/WebGPU/WebGPUOrigin2D.serialization.in \
	Shared/WebGPU/WebGPUPipelineDescriptorBase.serialization.in \
	Shared/WebGPU/WebGPUPipelineLayoutDescriptor.serialization.in \
	Shared/WebGPU/WebGPUPresentationContextDescriptor.serialization.in \
	Shared/WebGPU/WebGPUQuerySetDescriptor.serialization.in \
	Shared/WebGPU/WebGPURenderBundleDescriptor.serialization.in \
	Shared/WebGPU/WebGPURenderBundleEncoderDescriptor.serialization.in \
	Shared/WebGPU/WebGPURenderPassDescriptor.serialization.in \
	Shared/WebGPU/WebGPURenderPassLayout.serialization.in \
	Shared/WebGPU/WebGPURenderPipelineDescriptor.serialization.in \
	Shared/WebGPU/WebGPURequestAdapterOptions.serialization.in \
	Shared/WebGPU/WebGPUSamplerBindingLayout.serialization.in \
	Shared/WebGPU/WebGPUSamplerDescriptor.serialization.in \
	Shared/WebGPU/WebGPUShaderModuleCompilationHint.serialization.in \
	Shared/WebGPU/WebGPUShaderModuleDescriptor.serialization.in \
	Shared/WebGPU/WebGPUTextureDescriptor.serialization.in \
	Shared/WebGPU/WebGPUTextureViewDescriptor.serialization.in \
	Shared/WebGPU/WebGPUVertexState.serialization.in \
	Shared/WebGPU/WebGPUVertexBufferLayout.serialization.in \
	Shared/WebGPU/WebGPUVertexAttribute.serialization.in \
	Shared/WebGPU/WebGPUTextureBindingLayout.serialization.in \
	Shared/WebGPU/WebGPUSupportedLimits.serialization.in \
	Shared/WebGPU/WebGPUStorageTextureBindingLayout.serialization.in \
	Shared/WebGPU/WebGPUStencilFaceState.serialization.in \
	Shared/WebGPU/WebGPURenderPassTimestampWrites.serialization.in \
	Shared/WebGPU/WebGPURenderPassDepthStencilAttachment.serialization.in \
	Shared/WebGPU/WebGPURenderPassColorAttachment.serialization.in \
	Shared/WebGPU/WebGPUProgrammableStage.serialization.in \
	Shared/WebGPU/WebGPUPrimitiveState.serialization.in \
	Shared/WebGPU/WebGPUOrigin3D.serialization.in \
	Shared/WebGPU/WebGPUObjectDescriptorBase.serialization.in \
	Shared/WebGPU/WebGPUComputePassTimestampWrites.serialization.in \
	Shared/WebGPU/WebGPUColorTargetState.serialization.in \
	Shared/WebGPU/WebGPUColor.serialization.in \
	Shared/WebGPU/WebGPUCanvasConfiguration.serialization.in \
	Shared/WebGPU/WebGPUBufferBindingLayout.serialization.in \
	Shared/WebGPU/WebGPUBufferBinding.serialization.in \
	Shared/WebGPU/WebGPUBlendState.serialization.in \
	Shared/WebGPU/WebGPUBlendComponent.serialization.in \
	Shared/WebGPU/WebGPUBindGroupEntry.serialization.in \
	Shared/XR/PlatformXR.serialization.in \
	Shared/XR/XRSystem.serialization.in \
	Shared/WebUserContentControllerDataTypes.serialization.in \
	UIProcess/Extensions/WebExtension.serialization.in \
	WebProcess/GPU/GPUProcessConnectionInfo.serialization.in \
	WebProcess/GPU/media/MediaOverridesForTesting.serialization.in \
	WebProcess/GPU/media/MediaTimeUpdateData.serialization.in \
	WebProcess/GPU/media/RemoteCDMConfiguration.serialization.in \
	WebProcess/GPU/media/RemoteCDMInstanceConfiguration.serialization.in \
	WebProcess/GPU/media/RemoteAudioSessionConfiguration.serialization.in \
	WebProcess/GPU/media/RemoteMediaPlayerConfiguration.serialization.in \
	WebProcess/GPU/media/RemoteAudioVideoRendererState.serialization.in \
	WebProcess/GPU/media/RemoteMediaPlayerState.serialization.in \
	WebProcess/GPU/media/RemoteVideoFrameProxyProperties.serialization.in \
	WebProcess/GPU/webrtc/SharedVideoFrame.serialization.in \
	WebProcess/Media/RemoteMediaSessionState.serialization.in \
	WebProcess/MediaStream/MediaDeviceSandboxExtensions.serialization.in \
	WebProcess/Model/ModelProcessConnectionInfo.serialization.in \
	WebProcess/Network/NetworkProcessConnectionInfo.serialization.in \
	WebProcess/UserContent/InjectUserScriptImmediately.serialization.in \
	WebProcess/WebCoreSupport/WebSpeechSynthesisVoice.serialization.in \
	WebProcess/WebPage/RemoteLayerTree/PlatformCAAnimationRemoteProperties.serialization.in \
	SharedPreferencesForWebProcess.serialization.in \
	SecurityFlags.serialization.in \
#

WEBCORE_SERIALIZATION_DESCRIPTION_FILES = \
	CSSValueKeywords.serialization.in \
	HTTPHeaderNames.serialization.in \
	QuirkBehaviorID.serialization.in \
	ActivityState.serialization.in \
	DocumentSyncData.serialization.in \
	DragActions.serialization.in \
	FrameTreeSyncData.serialization.in \
	InbandTextTrackPrivate.serialization.in \
	IndexedDB.serialization.in \
	LayoutMilestones.serialization.in \
	MediaProducer.serialization.in \
	MDNSRegisterError.serialization.in \
	PlatformEvent.serialization.in \
	PlatformMediaSession.serialization.in \
	PlatformScreen.serialization.in \
	PlatformWheelEvent.serialization.in \
	PlaybackSessionModel.serialization.in \
	ProtectionSpaceBase.serialization.in \
	ScrollTypes.serialization.in \
	SharedTimebase.serialization.in \
	WebGPU.serialization.in \
#

WEBCORE_SERIALIZATION_DESCRIPTION_FILES_FULLPATH := $(foreach I,$(WEBCORE_SERIALIZATION_DESCRIPTION_FILES),$(WebCorePrivateHeaders)/$I)

all : IPC/GeneratedSerializers.h IPC/GeneratedSerializers.swift IPC/GeneratedSerializersShared.mm IPC/GeneratedSerializersSharedExtensions.mm IPC/GeneratedSerializersSharedWebGPU.mm IPC/GeneratedSerializersSharedWebCoreArgumentCodersAuth.mm IPC/GeneratedSerializersSharedWebCoreArgumentCodersMedia.mm IPC/GeneratedSerializersSharedWebCoreArgumentCodersNetwork.mm IPC/GeneratedSerializersSharedWebCoreArgumentCodersPayment.mm IPC/GeneratedSerializersSharedWebCoreArgumentCodersStorage.mm IPC/GeneratedSerializersWebProcess.mm IPC/GeneratedSerializersGPUProcess.mm IPC/GeneratedSerializersNetworkProcess.mm IPC/GeneratedSerializersPlatform.mm IPC/GeneratedSerializersModelProcess.mm IPC/GeneratedSerializersUIProcess.mm IPC/GeneratedSerializersCommon.mm IPC/GeneratedWebKitSecureCoding.h IPC/GeneratedWebKitSecureCoding.mm IPC/SerializedTypeInfo.mm IPC/WebKitPlatformGeneratedSerializers.mm

GENERATED_SERIALIZERS_OUTPUT_FILES = \
    IPC/GeneratedSerializers.h \
    IPC/GeneratedSerializers.swift \
    IPC/GeneratedSerializersShared.mm \
    IPC/GeneratedSerializersSharedExtensions.mm \
    IPC/GeneratedSerializersSharedWebGPU.mm \
    IPC/GeneratedSerializersSharedWebCoreArgumentCodersAuth.mm \
    IPC/GeneratedSerializersSharedWebCoreArgumentCodersMedia.mm \
    IPC/GeneratedSerializersSharedWebCoreArgumentCodersNetwork.mm \
    IPC/GeneratedSerializersSharedWebCoreArgumentCodersPayment.mm \
    IPC/GeneratedSerializersSharedWebCoreArgumentCodersStorage.mm \
    IPC/GeneratedSerializersWebProcess.mm \
    IPC/GeneratedSerializersGPUProcess.mm \
    IPC/GeneratedSerializersNetworkProcess.mm \
    IPC/GeneratedSerializersPlatform.mm \
    IPC/GeneratedSerializersModelProcess.mm \
    IPC/GeneratedSerializersUIProcess.mm \
    IPC/GeneratedSerializersCommon.mm \
    IPC/GeneratedWebKitSecureCoding.h \
    IPC/GeneratedWebKitSecureCoding.mm \
    IPC/SerializedTypeInfo.mm \
    IPC/WebKitPlatformGeneratedSerializers.mm \
#

GENERATED_SERIALIZERS_OUTPUT_PATTERNS = $(call to-pattern, $(GENERATED_SERIALIZERS_OUTPUT_FILES))

SERIALIZATION_ADDITIONS_FILES := $(foreach I,$(WEBKITADDITIONS_SERIALIZATION_IN_FILES),$(call find-webkitadditions-file,$I))
OPAQUE_IPC_TYPES_ADDITIONS_FILES := $(call find-webkitadditions-file,OpaqueIPCTypesAdditions.tracking.in)

$(GENERATED_SERIALIZERS_OUTPUT_PATTERNS) : $(WebKit2)/Scripts/generate-serializers.py $(SERIALIZATION_DESCRIPTION_FILES) $(SERIALIZATION_ADDITIONS_FILES) $(OPAQUE_IPC_TYPES_ADDITIONS_FILES) $(WebKit2)/DerivedSources.make $(WEBCORE_SERIALIZATION_DESCRIPTION_FILES_FULLPATH) $(WebKit2)/Scripts/webkit/opaque_ipc_types.py $(WebKit2)/Scripts/webkit/opaque_ipc_types.tracking.in $(WebKit2)/Scripts/webkit/output.py $(WebKit2)/Scripts/webkit/swift_types.py
	$(PYTHON) $(WebKit2)/Scripts/generate-serializers.py mm --split-by-directory --output-dir=IPC $(addprefix --opaque-ipc-types-tracking-file=,$(OPAQUE_IPC_TYPES_ADDITIONS_FILES)) $(filter %.serialization.in,$^)

EXTENSIONS_DIR = $(WebKit2)/WebProcess/Extensions
EXTENSIONS_SCRIPTS_DIR = $(EXTENSIONS_DIR)/Bindings/Scripts
EXTENSIONS_INTERFACES_DIR = $(EXTENSIONS_DIR)/Interfaces
IDL_ATTRIBUTES_FILE = $(EXTENSIONS_SCRIPTS_DIR)/IDLAttributes.json
IDL_FILE_NAMES_LIST = WebExtensionIDLFileNamesList.txt
CPP_IDL_FILE_NAMES_LIST = WebExtensionCPPIDLFileNamesList.txt

BINDINGS_SCRIPTS = \
    $(WebCorePrivateHeaders)/generate-bindings.pl \
    $(WebCorePrivateHeaders)/IDLParser.pm \
    $(WebCorePrivateHeaders)/CodeGenerator.pm \
    $(EXTENSIONS_SCRIPTS_DIR)/CodeGeneratorExtensions.pm \
    $(EXTENSIONS_SCRIPTS_DIR)/GenerateImports.pl \
#

EXTENSION_INTERFACES = \
    WebExtensionAPIAction \
    WebExtensionAPIBookmarks \
    WebExtensionAPICommands \
    WebExtensionAPICookies \
    WebExtensionAPIDeclarativeNetRequest \
    WebExtensionAPIDevTools \
    WebExtensionAPIDevToolsExtensionPanel \
    WebExtensionAPIDevToolsInspectedWindow \
    WebExtensionAPIDevToolsNetwork \
    WebExtensionAPIDevToolsPanels \
    WebExtensionAPIDOM \
    WebExtensionAPIExtension \
    WebExtensionAPILocalization \
    WebExtensionAPIMenus \
    WebExtensionAPINotifications \
    WebExtensionAPIOffscreen \
    WebExtensionAPIPermissions \
    WebExtensionAPIPort \
    WebExtensionAPIScripting \
    WebExtensionAPISidePanel \
    WebExtensionAPISidebarAction \
    WebExtensionAPITabs \
    WebExtensionAPIWebNavigation \
    WebExtensionAPIWebNavigationEvent \
    WebExtensionAPIWebRequest \
    WebExtensionAPIWebRequestEvent \
    WebExtensionAPIWindows \
    WebExtensionAPIWindowsEvent \
#

EXTENSION_INTERFACES += $(foreach I,$(WEBKITADDITIONS_EXTENSION_INTERFACES),$(if $(call find-webkitadditions-file,$I.idl),$I))

partial-idl-files-for-target = $(foreach P,$(filter $1:%,$(WEBKITADDITIONS_EXTENSION_PARTIAL_IDLS)),$(call find-webkitadditions-file,$(lastword $(subst :, ,$P))))
WEBKITADDITIONS_PARTIAL_IDL_TARGETS := $(sort $(foreach P,$(WEBKITADDITIONS_EXTENSION_PARTIAL_IDLS),$(firstword $(subst :, ,$P))))
WEBKITADDITIONS_PARTIAL_IDL_FILES := $(foreach T,$(WEBKITADDITIONS_PARTIAL_IDL_TARGETS),$(call partial-idl-files-for-target,$T))
SUPPLEMENTAL_DEPENDENCY_FILE = WebExtensionSupplementalDependencies.txt

CPP_EXTENSION_INTERFACES = \
	WebExtensionAPIAlarms \
    WebExtensionAPIEvent \
    WebExtensionAPIExtensionTypes \
	WebExtensionAPINamespace \
    WebExtensionAPIRuntime \
    WebExtensionAPIStorage \
    WebExtensionAPIStorageArea \
    WebExtensionAPITest \
	WebExtensionAPIWebPageNamespace \
    WebExtensionAPIWebPageRuntime \
#

$(SUPPLEMENTAL_DEPENDENCY_FILE) : $(WebKit2)/DerivedSources.make $(WEBKITADDITIONS_PARTIAL_IDL_FILES)
	: > $@
	$(foreach T,$(WEBKITADDITIONS_PARTIAL_IDL_TARGETS),$(if $(call partial-idl-files-for-target,$T),echo "$T.idl $(call partial-idl-files-for-target,$T)" >> $@;))

$(IDL_FILE_NAMES_LIST) : $(EXTENSION_INTERFACES:%=%.idl)
	echo $^ | tr " " "\n" > $@

$(CPP_IDL_FILE_NAMES_LIST) : $(CPP_EXTENSION_INTERFACES:%=%.idl)
	echo $^ | tr " " "\n" > $@

JS%.h JS%.mm : %.idl $(BINDINGS_SCRIPTS) $(IDL_ATTRIBUTES_FILE) $(FEATURE_AND_PLATFORM_FLAGS_RESPONSE_FILE) $(IDL_FILE_NAMES_LIST) $(SUPPLEMENTAL_DEPENDENCY_FILE) $(WEBKITADDITIONS_PARTIAL_IDL_FILES)
	@echo Generating bindings for $*...
	$(PERL) -I $(WebCorePrivateHeaders) -I $(EXTENSIONS_SCRIPTS_DIR) $(WebCorePrivateHeaders)/generate-bindings.pl --defines "$(FEATURE_AND_PLATFORM_DEFINES)" --outputDir . --generator Extensions --idlAttributesFile $(IDL_ATTRIBUTES_FILE) --idlFileNamesList $(IDL_FILE_NAMES_LIST) --supplementalDependencyFile $(SUPPLEMENTAL_DEPENDENCY_FILE) $<

JS%.h JS%.cpp : %.idl $(BINDINGS_SCRIPTS) $(IDL_ATTRIBUTES_FILE) $(FEATURE_AND_PLATFORM_FLAGS_RESPONSE_FILE) $(CPP_IDL_FILE_NAMES_LIST) $(SUPPLEMENTAL_DEPENDENCY_FILE) $(WEBKITADDITIONS_PARTIAL_IDL_FILES)
	@echo Generating bindings for $*...
	$(PERL) -I $(WebCorePrivateHeaders) -I $(EXTENSIONS_SCRIPTS_DIR) $(WebCorePrivateHeaders)/generate-bindings.pl --defines "$(FEATURE_AND_PLATFORM_DEFINES)" --outputDir . --generator Extensions --idlAttributesFile $(IDL_ATTRIBUTES_FILE) --idlFileNamesList $(CPP_IDL_FILE_NAMES_LIST) --supplementalDependencyFile $(SUPPLEMENTAL_DEPENDENCY_FILE) $<

JSWebExtensionAPIUnified.mm: $(BINDINGS_SCRIPTS) $(EXTENSION_INTERFACES:%=JS%.mm)
	@echo "Generating $@..."
	$(PERL) $(EXTENSIONS_SCRIPTS_DIR)/GenerateImports.pl --output=$@ -- $(EXTENSION_INTERFACES:%=JS%.mm)

JSWebExtensionAPIUnified.cpp: $(BINDINGS_SCRIPTS) $(CPP_EXTENSION_INTERFACES:%=JS%.cpp)
	@echo "Generating $@..."
	$(PERL) $(EXTENSIONS_SCRIPTS_DIR)/GenerateImports.pl --output=$@ --cpp -- $(CPP_EXTENSION_INTERFACES:%=JS%.cpp)

all : JSWebExtensionAPIUnified.mm $(EXTENSION_INTERFACES:%=JS%.h) $(EXTENSION_INTERFACES:%=JS%.mm) JSWebExtensionAPIUnified.cpp $(CPP_EXTENSION_INTERFACES:%=JS%.h) $(CPP_EXTENSION_INTERFACES:%=JS%.cpp)

ifeq ($(USE_INTERNAL_SDK),YES)
WEBKIT_ADDITIONS_SWIFT_FILES = \
	UIWindowScene+Extras.swift \
	WKWebView+SystemTextExtraction.swift \
#

$(WEBKIT_ADDITIONS_SWIFT_FILES): %.swift : %.swift.in
	cp -f $< $@

all : $(WEBKIT_ADDITIONS_SWIFT_FILES)

# WebKitAdditions may predate DigitalCredentialsExtras.swift.in. Its call sites are behind
# HAVE(DIGITAL_CREDENTIALS_OPENID4VP), which the same WebKitAdditions defines, so an empty file stands in.
DIGITAL_CREDENTIALS_EXTRAS = $(call find-webkitadditions-file,DigitalCredentialsExtras.swift.in)

DigitalCredentialsExtras.swift : $(DIGITAL_CREDENTIALS_EXTRAS)
	$(if $(DIGITAL_CREDENTIALS_EXTRAS),cp -f $< $@,: > $@)

all : DigitalCredentialsExtras.swift

PHONE_NUMBER_POSSESSION_EXTRAS = $(call find-webkitadditions-file,PhoneNumberPossessionExtras.swift.in)

PhoneNumberPossessionExtras.swift : $(PHONE_NUMBER_POSSESSION_EXTRAS)
	$(if $(PHONE_NUMBER_POSSESSION_EXTRAS),cp -f $< $@,: > $@)

all : PhoneNumberPossessionExtras.swift

PANORAMA_ENVIRONMENT = $(call find-webkitadditions-file,WKPanoramaEnvironment.swift.in)
PANORAMA_ENVIRONMENT_VIEW = $(call find-webkitadditions-file,WKPanoramaEnvironmentView.swift.in)

WKPanoramaEnvironment.swift : $(PANORAMA_ENVIRONMENT)
	$(if $(PANORAMA_ENVIRONMENT),cp -f $< $@,: > $@)

WKPanoramaEnvironmentView.swift : $(PANORAMA_ENVIRONMENT_VIEW)
	$(if $(PANORAMA_ENVIRONMENT_VIEW),cp -f $< $@,: > $@)

all : WKPanoramaEnvironment.swift WKPanoramaEnvironmentView.swift
endif
