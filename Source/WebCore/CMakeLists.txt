set_property(DIRECTORY . PROPERTY FOLDER "WebCore")

include(Headers.cmake)
include(WebCoreMacros.cmake)

add_subdirectory(PAL/pal)

list(APPEND WebCore_UNIFIED_SOURCE_LIST_FILES
    "Sources.txt"
)

set(WebCore_PRIVATE_INCLUDE_DIRECTORIES
    "${CMAKE_BINARY_DIR}"
    "${WebCore_PRIVATE_FRAMEWORK_HEADERS_DIR}"
    "${WebCore_DERIVED_SOURCES_DIR}"
    "${WEBCORE_DIR}"
    "${WEBCORE_DIR}/Modules/ShapeDetection"
    "${WEBCORE_DIR}/Modules/ShapeDetection/Interfaces"
    "${WEBCORE_DIR}/Modules/WebGPU"
    "${WEBCORE_DIR}/Modules/WebGPU/Implementation"
    "${WEBCORE_DIR}/Modules/airplay"
    "${WEBCORE_DIR}/Modules/applepay"
    "${WEBCORE_DIR}/Modules/applepay/paymentrequest"
    "${WEBCORE_DIR}/Modules/applicationmanifest"
    "${WEBCORE_DIR}/Modules/async-clipboard"
    "${WEBCORE_DIR}/Modules/audiosession"
    "${WEBCORE_DIR}/Modules/badge"
    "${WEBCORE_DIR}/Modules/beacon"
    "${WEBCORE_DIR}/Modules/cache"
    "${WEBCORE_DIR}/Modules/compression"
    "${WEBCORE_DIR}/Modules/contact-picker"
    "${WEBCORE_DIR}/Modules/cookie-store"
    "${WEBCORE_DIR}/Modules/credentialmanagement"
    "${WEBCORE_DIR}/Modules/device-posture"
    "${WEBCORE_DIR}/Modules/documentpip"
    "${WEBCORE_DIR}/Modules/encryptedmedia"
    "${WEBCORE_DIR}/Modules/encryptedmedia/legacy"
    "${WEBCORE_DIR}/Modules/entriesapi"
    "${WEBCORE_DIR}/Modules/fetch"
    "${WEBCORE_DIR}/Modules/filesystem"
    "${WEBCORE_DIR}/Modules/geolocation"
    "${WEBCORE_DIR}/Modules/highlight"
    "${WEBCORE_DIR}/Modules/identity"
    "${WEBCORE_DIR}/Modules/identity/dummy"
    "${WEBCORE_DIR}/Modules/identity/protocols"
    "${WEBCORE_DIR}/Modules/identity/protocols/ISO18013"
    "${WEBCORE_DIR}/Modules/identity/protocols/openid"
    "${WEBCORE_DIR}/Modules/indexeddb"
    "${WEBCORE_DIR}/Modules/indexeddb/client"
    "${WEBCORE_DIR}/Modules/indexeddb/server"
    "${WEBCORE_DIR}/Modules/indexeddb/shared"
    "${WEBCORE_DIR}/Modules/mediacapabilities"
    "${WEBCORE_DIR}/Modules/mediacontrols"
    "${WEBCORE_DIR}/Modules/mediarecorder"
    "${WEBCORE_DIR}/Modules/mediasession"
    "${WEBCORE_DIR}/Modules/mediasource"
    "${WEBCORE_DIR}/Modules/mediastream"
    "${WEBCORE_DIR}/Modules/model-element"
    "${WEBCORE_DIR}/Modules/model-element/dummy"
    "${WEBCORE_DIR}/Modules/navigatorcontentutils"
    "${WEBCORE_DIR}/Modules/notifications"
    "${WEBCORE_DIR}/Modules/paymentrequest"
    "${WEBCORE_DIR}/Modules/permissions"
    "${WEBCORE_DIR}/Modules/pictureinpicture"
    "${WEBCORE_DIR}/Modules/plugins"
    "${WEBCORE_DIR}/Modules/phonenumberpossession"
    "${WEBCORE_DIR}/Modules/push-api"
    "${WEBCORE_DIR}/Modules/remoteplayback"
    "${WEBCORE_DIR}/Modules/reporting"
    "${WEBCORE_DIR}/Modules/screen-wake-lock"
    "${WEBCORE_DIR}/Modules/speech"
    "${WEBCORE_DIR}/Modules/storage"
    "${WEBCORE_DIR}/Modules/streams"
    "${WEBCORE_DIR}/Modules/system-preview"
    "${WEBCORE_DIR}/Modules/url-pattern"
    "${WEBCORE_DIR}/Modules/web-locks"
    "${WEBCORE_DIR}/Modules/webaudio"
    "${WEBCORE_DIR}/Modules/webauthn"
    "${WEBCORE_DIR}/Modules/webauthn/apdu"
    "${WEBCORE_DIR}/Modules/webauthn/cbor"
    "${WEBCORE_DIR}/Modules/webauthn/fido"
    "${WEBCORE_DIR}/Modules/webcodecs"
    "${WEBCORE_DIR}/Modules/webdatabase"
    "${WEBCORE_DIR}/Modules/webdriver"
    "${WEBCORE_DIR}/Modules/websockets"
    "${WEBCORE_DIR}/Modules/webtransport"
    "${WEBCORE_DIR}/Modules/webxr"
    "${WEBCORE_DIR}/accessibility"
    "${WEBCORE_DIR}/accessibility/isolatedtree"
    "${WEBCORE_DIR}/animation"
    "${WEBCORE_DIR}/automation"
    "${WEBCORE_DIR}/bindings"
    "${WEBCORE_DIR}/bindings/js"
    "${WEBCORE_DIR}/bridge"
    "${WEBCORE_DIR}/bridge/c"
    "${WEBCORE_DIR}/bridge/jsc"
    "${WEBCORE_DIR}/contentextensions"
    "${WEBCORE_DIR}/crypto"
    "${WEBCORE_DIR}/crypto/algorithms"
    "${WEBCORE_DIR}/crypto/keys"
    "${WEBCORE_DIR}/crypto/parameters"
    "${WEBCORE_DIR}/css"
    "${WEBCORE_DIR}/css/calc"
    "${WEBCORE_DIR}/css/deprecated-cssom"
    "${WEBCORE_DIR}/css/parser"
    "${WEBCORE_DIR}/css/query"
    "${WEBCORE_DIR}/css/typedom"
    "${WEBCORE_DIR}/css/typedom/color"
    "${WEBCORE_DIR}/css/typedom/numeric"
    "${WEBCORE_DIR}/css/typedom/transform"
    "${WEBCORE_DIR}/css/values"
    "${WEBCORE_DIR}/css/values/backgrounds"
    "${WEBCORE_DIR}/css/values/borders"
    "${WEBCORE_DIR}/css/values/color"
    "${WEBCORE_DIR}/css/values/color-adjust"
    "${WEBCORE_DIR}/css/values/content"
    "${WEBCORE_DIR}/css/values/counter-styles"
    "${WEBCORE_DIR}/css/values/easing"
    "${WEBCORE_DIR}/css/values/filter-effects"
    "${WEBCORE_DIR}/css/values/flexbox"
    "${WEBCORE_DIR}/css/values/fonts"
    "${WEBCORE_DIR}/css/values/grid"
    "${WEBCORE_DIR}/css/values/images"
    "${WEBCORE_DIR}/css/values/link-params"
    "${WEBCORE_DIR}/css/values/masking"
    "${WEBCORE_DIR}/css/values/motion"
    "${WEBCORE_DIR}/css/values/non-standard"
    "${WEBCORE_DIR}/css/values/primitives"
    "${WEBCORE_DIR}/css/values/shapes"
    "${WEBCORE_DIR}/css/values/sizing"
    "${WEBCORE_DIR}/css/values/spatial"
    "${WEBCORE_DIR}/css/values/text-decoration"
    "${WEBCORE_DIR}/cssjit"
    "${WEBCORE_DIR}/dom"
    "${WEBCORE_DIR}/dom/messageports"
    "${WEBCORE_DIR}/domjit"
    "${WEBCORE_DIR}/editing"
    "${WEBCORE_DIR}/fileapi"
    "${WEBCORE_DIR}/history"
    "${WEBCORE_DIR}/html"
    "${WEBCORE_DIR}/html/canvas"
    "${WEBCORE_DIR}/html/closewatcher"
    "${WEBCORE_DIR}/html/forms"
    "${WEBCORE_DIR}/html/parser"
    "${WEBCORE_DIR}/html/shadow"
    "${WEBCORE_DIR}/html/track"
    "${WEBCORE_DIR}/inspector"
    "${WEBCORE_DIR}/inspector/agents"
    "${WEBCORE_DIR}/inspector/agents/frame"
    "${WEBCORE_DIR}/inspector/agents/page"
    "${WEBCORE_DIR}/inspector/agents/worker"
    "${WEBCORE_DIR}/inspector/hooks"
    "${WEBCORE_DIR}/layout"
    "${WEBCORE_DIR}/layout/formattingContexts"
    "${WEBCORE_DIR}/layout/formattingContexts/block"
    "${WEBCORE_DIR}/layout/formattingContexts/flex"
    "${WEBCORE_DIR}/layout/formattingContexts/grid"
    "${WEBCORE_DIR}/layout/floats"
    "${WEBCORE_DIR}/layout/formattingContexts/inline"
    "${WEBCORE_DIR}/layout/formattingContexts/inline/display"
    "${WEBCORE_DIR}/layout/formattingContexts/inline/invalidation"
    "${WEBCORE_DIR}/layout/formattingContexts/inline/ruby"
    "${WEBCORE_DIR}/layout/formattingContexts/inline/text"
    "${WEBCORE_DIR}/layout/integration"
    "${WEBCORE_DIR}/layout/integration/block"
    "${WEBCORE_DIR}/layout/integration/flex"
    "${WEBCORE_DIR}/layout/integration/grid"
    "${WEBCORE_DIR}/layout/integration/inline"
    "${WEBCORE_DIR}/layout/layouttree"
    "${WEBCORE_DIR}/loader"
    "${WEBCORE_DIR}/loader/archive"
    "${WEBCORE_DIR}/loader/archive/mhtml"
    "${WEBCORE_DIR}/loader/cache"
    "${WEBCORE_DIR}/loader/icon"
    "${WEBCORE_DIR}/loader/images"
    "${WEBCORE_DIR}/loader/images/bitmap"
    "${WEBCORE_DIR}/loader/images/sizing"
    "${WEBCORE_DIR}/loader/images/svg"
    "${WEBCORE_DIR}/mathml"
    "${WEBCORE_DIR}/page"
    "${WEBCORE_DIR}/page/csp"
    "${WEBCORE_DIR}/page/scrolling"
    "${WEBCORE_DIR}/page/text-extraction"
    "${WEBCORE_DIR}/platform"
    "${WEBCORE_DIR}/platform/animation"
    "${WEBCORE_DIR}/platform/animation/values"
    "${WEBCORE_DIR}/platform/animation/values/paths"
    "${WEBCORE_DIR}/platform/animation/values/shapes"
    "${WEBCORE_DIR}/platform/audio"
    "${WEBCORE_DIR}/platform/encryptedmedia"
    "${WEBCORE_DIR}/platform/gamepad"
    "${WEBCORE_DIR}/platform/graphics"
    "${WEBCORE_DIR}/platform/graphics/cpu/arm"
    "${WEBCORE_DIR}/platform/graphics/cpu/arm/filters"
    "${WEBCORE_DIR}/platform/graphics/displaylists"
    "${WEBCORE_DIR}/platform/graphics/filters"
    "${WEBCORE_DIR}/platform/graphics/filters/software"
    "${WEBCORE_DIR}/platform/graphics/controls"
    "${WEBCORE_DIR}/platform/graphics/iso"
    "${WEBCORE_DIR}/platform/graphics/opentype"
    "${WEBCORE_DIR}/platform/graphics/transforms"
    "${WEBCORE_DIR}/platform/mediacapabilities"
    "${WEBCORE_DIR}/platform/mediarecorder"
    "${WEBCORE_DIR}/platform/mediastream"
    "${WEBCORE_DIR}/platform/mediarecorder"
    "${WEBCORE_DIR}/platform/mock"
    "${WEBCORE_DIR}/platform/mock/mediasource"
    "${WEBCORE_DIR}/platform/network"
    "${WEBCORE_DIR}/platform/sql"
    "${WEBCORE_DIR}/platform/text"
    "${WEBCORE_DIR}/platform/xr"
    "${WEBCORE_DIR}/plugins"
    "${WEBCORE_DIR}/rendering"
    "${WEBCORE_DIR}/rendering/display"
    "${WEBCORE_DIR}/rendering/mathml"
    "${WEBCORE_DIR}/rendering/paint"
    "${WEBCORE_DIR}/rendering/shapes"
    "${WEBCORE_DIR}/rendering/style"
    "${WEBCORE_DIR}/rendering/svg"
    "${WEBCORE_DIR}/rendering/svg/legacy"
    "${WEBCORE_DIR}/rendering/text"
    "${WEBCORE_DIR}/rendering/updating"
    "${WEBCORE_DIR}/replay"
    "${WEBCORE_DIR}/storage"
    "${WEBCORE_DIR}/style"
    "${WEBCORE_DIR}/style/calc"
    "${WEBCORE_DIR}/style/computed"
    "${WEBCORE_DIR}/style/computed/data"
    "${WEBCORE_DIR}/style/values"
    "${WEBCORE_DIR}/style/values/align"
    "${WEBCORE_DIR}/style/values/anchor-position"
    "${WEBCORE_DIR}/style/values/animation-triggers"
    "${WEBCORE_DIR}/style/values/animations"
    "${WEBCORE_DIR}/style/values/backgrounds"
    "${WEBCORE_DIR}/style/values/borders"
    "${WEBCORE_DIR}/style/values/box"
    "${WEBCORE_DIR}/style/values/break"
    "${WEBCORE_DIR}/style/values/color-adjust"
    "${WEBCORE_DIR}/style/values/color"
    "${WEBCORE_DIR}/style/values/contain"
    "${WEBCORE_DIR}/style/values/content"
    "${WEBCORE_DIR}/style/values/counter-styles"
    "${WEBCORE_DIR}/style/values/css2"
    "${WEBCORE_DIR}/style/values/display"
    "${WEBCORE_DIR}/style/values/easing"
    "${WEBCORE_DIR}/style/values/fill-stroke"
    "${WEBCORE_DIR}/style/values/filter-effects"
    "${WEBCORE_DIR}/style/values/flexbox"
    "${WEBCORE_DIR}/style/values/fonts"
    "${WEBCORE_DIR}/style/values/grid"
    "${WEBCORE_DIR}/style/values/images"
    "${WEBCORE_DIR}/style/values/images/kinds"
    "${WEBCORE_DIR}/style/values/inline"
    "${WEBCORE_DIR}/style/values/line-grid"
    "${WEBCORE_DIR}/style/values/link-params"
    "${WEBCORE_DIR}/style/values/lists"
    "${WEBCORE_DIR}/style/values/masking"
    "${WEBCORE_DIR}/style/values/math"
    "${WEBCORE_DIR}/style/values/motion"
    "${WEBCORE_DIR}/style/values/multicol"
    "${WEBCORE_DIR}/style/values/non-standard"
    "${WEBCORE_DIR}/style/values/outline"
    "${WEBCORE_DIR}/style/values/overflow"
    "${WEBCORE_DIR}/style/values/page"
    "${WEBCORE_DIR}/style/values/pointerevents"
    "${WEBCORE_DIR}/style/values/position"
    "${WEBCORE_DIR}/style/values/primitives"
    "${WEBCORE_DIR}/style/values/rhythm"
    "${WEBCORE_DIR}/style/values/scroll-animations"
    "${WEBCORE_DIR}/style/values/scroll-snap"
    "${WEBCORE_DIR}/style/values/scrollbars"
    "${WEBCORE_DIR}/style/values/shapes"
    "${WEBCORE_DIR}/style/values/size-adjust"
    "${WEBCORE_DIR}/style/values/sizing"
    "${WEBCORE_DIR}/style/values/speech"
    "${WEBCORE_DIR}/style/values/svg"
    "${WEBCORE_DIR}/style/values/text"
    "${WEBCORE_DIR}/style/values/text-decoration"
    "${WEBCORE_DIR}/style/values/transforms"
    "${WEBCORE_DIR}/style/values/transforms/functions"
    "${WEBCORE_DIR}/style/values/transitions"
    "${WEBCORE_DIR}/style/values/ui"
    "${WEBCORE_DIR}/style/values/view-transitions"
    "${WEBCORE_DIR}/style/values/viewport"
    "${WEBCORE_DIR}/style/values/will-change"
    "${WEBCORE_DIR}/svg"
    "${WEBCORE_DIR}/svg/animation"
    "${WEBCORE_DIR}/svg/graphics"
    "${WEBCORE_DIR}/svg/graphics/filters"
    "${WEBCORE_DIR}/svg/properties"
    "${WEBCORE_DIR}/testing"
    "${WEBCORE_DIR}/websockets"
    "${WEBCORE_DIR}/workers"
    "${WEBCORE_DIR}/workers/service"
    "${WEBCORE_DIR}/workers/service/background-fetch"
    "${WEBCORE_DIR}/workers/service/context"
    "${WEBCORE_DIR}/workers/service/server"
    "${WEBCORE_DIR}/workers/shared"
    "${WEBCORE_DIR}/workers/shared/context"
    "${WEBCORE_DIR}/worklets"
    "${WEBCORE_DIR}/xml"
    "${WEBCORE_DIR}/xml/parser"
)

set(WebCore_IDL_INCLUDES
    css
    dom
    fileapi
    html
    inspector
    loader
    page
    plugins
    storage
    svg
    workers
    xml

    Modules/WebGPU
    Modules/airplay
    Modules/badge
    Modules/cache
    Modules/compression
    Modules/cookie-store
    Modules/credentialmanagement
    Modules/device-posture
    Modules/encryptedmedia/legacy
    Modules/entriesapi
    Modules/fetch
    Modules/filesystem
    Modules/geolocation
    Modules/highlight
    Modules/identity
    Modules/indexeddb
    Modules/mediacapabilities
    Modules/mediarecorder
    Modules/mediastream
    Modules/model-element
    Modules/notifications
    Modules/paymentrequest
    Modules/permissions
    Modules/push-api
    Modules/reporting
    Modules/speech
    Modules/storage
    Modules/streams
    Modules/web-locks
    Modules/webaudio
    Modules/webdatabase
    Modules/websockets
    Modules/webtransport

    bindings/js

    css/typedom

    css/typedom/color
    css/typedom/numeric
    css/typedom/transform

    html/canvas
    html/closewatcher
    html/shadow
    html/track

    loader/appcache
)

set(WebCore_NON_SVG_IDL_FILES
    Modules/airplay/WebKitPlaybackTargetAvailabilityEvent.idl

    Modules/async-clipboard/Clipboard.idl
    Modules/async-clipboard/ClipboardItem.idl

    Modules/audiosession/DOMAudioSession.idl

    Modules/cache/CacheQueryOptions.idl
    Modules/cache/DOMCache.idl
    Modules/cache/DOMCacheStorage.idl
    Modules/cache/MultiCacheQueryOptions.idl

    Modules/compression/CompressionStream.idl
    Modules/compression/CompressionStreamEncoder.idl
    Modules/compression/DecompressionStream.idl
    Modules/compression/DecompressionStreamDecoder.idl

    Modules/contact-picker/ContactInfo.idl
    Modules/contact-picker/ContactProperty.idl
    Modules/contact-picker/ContactsManager.idl
    Modules/contact-picker/ContactsSelectOptions.idl

    Modules/cookie-store/CookieChangeEvent.idl
    Modules/cookie-store/CookieChangeEventInit.idl
    Modules/cookie-store/CookieInit.idl
    Modules/cookie-store/CookieListItem.idl
    Modules/cookie-store/CookieSameSite.idl
    Modules/cookie-store/CookieStore.idl
    Modules/cookie-store/CookieStoreDeleteOptions.idl
    Modules/cookie-store/CookieStoreGetOptions.idl
    Modules/cookie-store/CookieStoreManager.idl
    Modules/cookie-store/ExtendableCookieChangeEvent.idl
    Modules/cookie-store/ExtendableCookieChangeEventInit.idl

    Modules/credentialmanagement/BasicCredential.idl
    Modules/credentialmanagement/CredentialCreationOptions.idl
    Modules/credentialmanagement/CredentialMediationRequirement.idl
    Modules/credentialmanagement/CredentialRequestOptions.idl
    Modules/credentialmanagement/CredentialsContainer.idl
    Modules/credentialmanagement/FederatedCredentialRequestOptions.idl
    Modules/credentialmanagement/IdentityCredentialRequestOptions.idl
    Modules/credentialmanagement/OTPCredentialRequestOptions.idl

    Modules/device-posture/DevicePosture.idl
    Modules/device-posture/DevicePostureType.idl
    Modules/device-posture/Navigator+DevicePosture.idl

    Modules/documentpip/DocumentPictureInPicture.idl
    Modules/documentpip/DocumentPictureInPictureEvent.idl

    Modules/encryptedmedia/MediaKeyEncryptionScheme.idl
    Modules/encryptedmedia/MediaKeyMessageEvent.idl
    Modules/encryptedmedia/MediaKeyMessageEventInit.idl
    Modules/encryptedmedia/MediaKeyMessageType.idl
    Modules/encryptedmedia/MediaKeySession.idl
    Modules/encryptedmedia/MediaKeySessionType.idl
    Modules/encryptedmedia/MediaKeyStatusMap.idl
    Modules/encryptedmedia/MediaKeySystemAccess.idl
    Modules/encryptedmedia/MediaKeySystemConfiguration.idl
    Modules/encryptedmedia/MediaKeySystemMediaCapability.idl
    Modules/encryptedmedia/MediaKeys.idl
    Modules/encryptedmedia/MediaKeysRequirement.idl

    Modules/entriesapi/DOMFileSystem.idl
    Modules/entriesapi/ErrorCallback.idl
    Modules/entriesapi/FileCallback.idl
    Modules/entriesapi/FileSystemDirectoryEntry.idl
    Modules/entriesapi/FileSystemDirectoryReader.idl
    Modules/entriesapi/FileSystemEntriesCallback.idl
    Modules/entriesapi/FileSystemEntry.idl
    Modules/entriesapi/FileSystemEntryCallback.idl
    Modules/entriesapi/FileSystemFileEntry.idl

    Modules/fetch/DOMWindow+FetchLater.idl
    Modules/fetch/DeferredRequestInit.idl
    Modules/fetch/FetchHeaders.idl
    Modules/fetch/FetchLaterResult.idl
    Modules/fetch/FetchReferrerPolicy.idl
    Modules/fetch/FetchRequest.idl
    Modules/fetch/FetchRequestCache.idl
    Modules/fetch/FetchRequestCredentials.idl
    Modules/fetch/FetchRequestDestination.idl
    Modules/fetch/FetchRequestDuplex.idl
    Modules/fetch/FetchRequestInit.idl
    Modules/fetch/FetchRequestMode.idl
    Modules/fetch/FetchRequestRedirect.idl
    Modules/fetch/FetchResponse.idl
    Modules/fetch/IPAddressSpace.idl
    Modules/fetch/RequestPriority.idl

    Modules/filesystem/FileSystemDirectoryHandle.idl
    Modules/filesystem/FileSystemFileHandle.idl
    Modules/filesystem/FileSystemHandle.idl
    Modules/filesystem/FileSystemSyncAccessHandle.idl
    Modules/filesystem/FileSystemWritableFileStream.idl

    Modules/geolocation/AccuracyMode.idl
    Modules/geolocation/Geolocation.idl
    Modules/geolocation/GeolocationCoordinates.idl
    Modules/geolocation/GeolocationPosition.idl
    Modules/geolocation/GeolocationPositionError.idl
    Modules/geolocation/PositionCallback.idl
    Modules/geolocation/PositionErrorCallback.idl
    Modules/geolocation/PositionOptions.idl

    Modules/highlight/Highlight.idl
    Modules/highlight/HighlightHitResult.idl
    Modules/highlight/HighlightRegistry.idl
    Modules/highlight/HighlightsFromPointOptions.idl

    Modules/identity/DigitalCredential.idl
    Modules/identity/DigitalCredentialGetRequest.idl
    Modules/identity/DigitalCredentialPresentationProtocol.idl
    Modules/identity/DigitalCredentialRequestOptions.idl

    Modules/identity/protocols/ISO18013/MobileDocumentRequest.idl

    Modules/identity/protocols/openid/OpenID4VPMultisignedRequest.idl
    Modules/identity/protocols/openid/OpenID4VPSignature.idl
    Modules/identity/protocols/openid/OpenID4VPSignedRequest.idl

    Modules/indexeddb/IDBCursor.idl
    Modules/indexeddb/IDBCursorDirection.idl
    Modules/indexeddb/IDBCursorWithValue.idl
    Modules/indexeddb/IDBDatabase.idl
    Modules/indexeddb/IDBFactory.idl
    Modules/indexeddb/IDBGetAllOptions.idl
    Modules/indexeddb/IDBIndex.idl
    Modules/indexeddb/IDBKeyRange.idl
    Modules/indexeddb/IDBObjectStore.idl
    Modules/indexeddb/IDBOpenDBRequest.idl
    Modules/indexeddb/IDBRecord.idl
    Modules/indexeddb/IDBRequest.idl
    Modules/indexeddb/IDBTransaction.idl
    Modules/indexeddb/IDBTransactionDurability.idl
    Modules/indexeddb/IDBTransactionMode.idl
    Modules/indexeddb/IDBVersionChangeEvent.idl

    Modules/mediacapabilities/AudioConfiguration.idl
    Modules/mediacapabilities/ColorGamut.idl
    Modules/mediacapabilities/HdrMetadataType.idl
    Modules/mediacapabilities/MediaCapabilities.idl
    Modules/mediacapabilities/MediaCapabilitiesDecodingInfo.idl
    Modules/mediacapabilities/MediaCapabilitiesEncodingInfo.idl
    Modules/mediacapabilities/MediaCapabilitiesInfo.idl
    Modules/mediacapabilities/MediaConfiguration.idl
    Modules/mediacapabilities/MediaDecodingConfiguration.idl
    Modules/mediacapabilities/MediaDecodingType.idl
    Modules/mediacapabilities/MediaEncodingConfiguration.idl
    Modules/mediacapabilities/MediaEncodingType.idl
    Modules/mediacapabilities/TransferFunction.idl
    Modules/mediacapabilities/VideoConfiguration.idl

    Modules/mediacontrols/MediaControlsContextMenuItem.idl
    Modules/mediacontrols/MediaControlsHost.idl
    Modules/mediacontrols/MediaControlsUtils.idl

    Modules/mediarecorder/BlobEvent.idl
    Modules/mediarecorder/MediaRecorder.idl
    Modules/mediarecorder/MediaRecorderErrorEvent.idl

    Modules/mediasession/CallToActionLabel.idl
    Modules/mediasession/MediaImage.idl
    Modules/mediasession/MediaMetadata.idl
    Modules/mediasession/MediaMetadataInit.idl
    Modules/mediasession/MediaPositionState.idl
    Modules/mediasession/MediaSession.idl
    Modules/mediasession/MediaSessionAction.idl
    Modules/mediasession/MediaSessionActionDetails.idl
    Modules/mediasession/MediaSessionActionHandler.idl
    Modules/mediasession/MediaSessionActionHandlerOptions.idl
    Modules/mediasession/MediaSessionCaptionTrack.idl
    Modules/mediasession/MediaSessionCoordinator.idl
    Modules/mediasession/MediaSessionCoordinatorState.idl
    Modules/mediasession/MediaSessionPlaybackState.idl
    Modules/mediasession/MediaSessionReadyState.idl

    Modules/mediasource/BufferedChangeEvent.idl
    Modules/mediasource/ManagedMediaSource.idl
    Modules/mediasource/ManagedSourceBuffer.idl
    Modules/mediasource/MediaSource.idl
    Modules/mediasource/MediaSourceHandle.idl
    Modules/mediasource/MediaSourceInit.idl
    Modules/mediasource/SourceBuffer.idl
    Modules/mediasource/SourceBufferList.idl
    Modules/mediasource/VideoPlaybackQuality.idl

    Modules/mediastream/CanvasCaptureMediaStreamTrack.idl
    Modules/mediastream/DoubleRange.idl
    Modules/mediastream/FillLightMode.idl
    Modules/mediastream/ImageCapture.idl
    Modules/mediastream/InputDeviceInfo.idl
    Modules/mediastream/LongRange.idl
    Modules/mediastream/MediaDeviceInfo.idl
    Modules/mediastream/MediaDevices.idl
    Modules/mediastream/MediaSettingsRange.idl
    Modules/mediastream/MediaStream.idl
    Modules/mediastream/MediaStreamTrack.idl
    Modules/mediastream/MediaStreamTrackEvent.idl
    Modules/mediastream/MediaStreamTrackHandle.idl
    Modules/mediastream/MediaStreamTrackProcessor.idl
    Modules/mediastream/MediaTrackCapabilities.idl
    Modules/mediastream/MediaTrackConstraints.idl
    Modules/mediastream/MediaTrackSupportedConstraints.idl
    Modules/mediastream/MeteringMode.idl
    Modules/mediastream/OverconstrainedError.idl
    Modules/mediastream/OverconstrainedErrorEvent.idl
    Modules/mediastream/PhotoCapabilities.idl
    Modules/mediastream/PhotoSettings.idl
    Modules/mediastream/RTCAnswerOptions.idl
    Modules/mediastream/RTCCertificate.idl
    Modules/mediastream/RTCConfiguration.idl
    Modules/mediastream/RTCDTMFSender.idl
    Modules/mediastream/RTCDTMFToneChangeEvent.idl
    Modules/mediastream/RTCDataChannel.idl
    Modules/mediastream/RTCDataChannelEvent.idl
    Modules/mediastream/RTCDegradationPreference.idl
    Modules/mediastream/RTCDtlsTransport.idl
    Modules/mediastream/RTCDtlsTransportState.idl
    Modules/mediastream/RTCEncodedAudioFrame.idl
    Modules/mediastream/RTCEncodedStreams.idl
    Modules/mediastream/RTCEncodedVideoFrame.idl
    Modules/mediastream/RTCError.idl
    Modules/mediastream/RTCErrorDetailType.idl
    Modules/mediastream/RTCErrorEvent.idl
    Modules/mediastream/RTCIceCandidate.idl
    Modules/mediastream/RTCIceCandidateInit.idl
    Modules/mediastream/RTCIceCandidateType.idl
    Modules/mediastream/RTCIceComponent.idl
    Modules/mediastream/RTCIceConnectionState.idl
    Modules/mediastream/RTCIceGatheringState.idl
    Modules/mediastream/RTCIceProtocol.idl
    Modules/mediastream/RTCIceRole.idl
    Modules/mediastream/RTCIceServer.idl
    Modules/mediastream/RTCIceServerTransportProtocol.idl
    Modules/mediastream/RTCIceTcpCandidateType.idl
    Modules/mediastream/RTCIceTransport.idl
    Modules/mediastream/RTCIceTransportState.idl
    Modules/mediastream/RTCLocalSessionDescriptionInit.idl
    Modules/mediastream/RTCOfferAnswerOptions.idl
    Modules/mediastream/RTCOfferOptions.idl
    Modules/mediastream/RTCPeerConnection.idl
    Modules/mediastream/RTCPeerConnectionIceErrorEvent.idl
    Modules/mediastream/RTCPeerConnectionIceEvent.idl
    Modules/mediastream/RTCPeerConnectionState.idl
    Modules/mediastream/RTCPriorityType.idl
    Modules/mediastream/RTCRtcpParameters.idl
    Modules/mediastream/RTCRtpCapabilities.idl
    Modules/mediastream/RTCRtpCodec.idl
    Modules/mediastream/RTCRtpCodecParameters.idl
    Modules/mediastream/RTCRtpCodingParameters.idl
    Modules/mediastream/RTCRtpContributingSource.idl
    Modules/mediastream/RTCRtpEncodingParameters.idl
    Modules/mediastream/RTCRtpHeaderExtensionParameters.idl
    Modules/mediastream/RTCRtpParameters.idl
    Modules/mediastream/RTCRtpReceiver.idl
    Modules/mediastream/RTCRtpSFrameTransformErrorEvent.idl
    Modules/mediastream/RTCRtpScriptTransform.idl
    Modules/mediastream/RTCRtpScriptTransformer.idl
    Modules/mediastream/RTCRtpSendParameters.idl
    Modules/mediastream/RTCRtpSender.idl
    Modules/mediastream/RTCRtpSynchronizationSource.idl
    Modules/mediastream/RTCRtpTransceiver.idl
    Modules/mediastream/RTCRtpTransceiverDirection.idl
    Modules/mediastream/RTCSctpTransport.idl
    Modules/mediastream/RTCSctpTransportState.idl
    Modules/mediastream/RTCSdpType.idl
    Modules/mediastream/RTCSessionDescription.idl
    Modules/mediastream/RTCSessionDescriptionInit.idl
    Modules/mediastream/RTCSignalingState.idl
    Modules/mediastream/RTCStatsReport.idl
    Modules/mediastream/RTCTrackEvent.idl
    Modules/mediastream/RTCTransformEvent.idl
    Modules/mediastream/RedEyeReduction.idl
    Modules/mediastream/VideoTrackGenerator.idl

    Modules/model-element/HTMLModelElement.idl
    Modules/model-element/HTMLModelElementCamera.idl

    Modules/notifications/Notification.idl
    Modules/notifications/NotificationDirection.idl
    Modules/notifications/NotificationEvent.idl
    Modules/notifications/NotificationOptions.idl
    Modules/notifications/NotificationPermission.idl
    Modules/notifications/NotificationPermissionCallback.idl

    Modules/paymentrequest/AddressErrors.idl
    Modules/paymentrequest/MerchantValidationEvent.idl
    Modules/paymentrequest/PayerErrorFields.idl
    Modules/paymentrequest/PaymentAddress.idl
    Modules/paymentrequest/PaymentComplete.idl
    Modules/paymentrequest/PaymentCompleteDetails.idl
    Modules/paymentrequest/PaymentCurrencyAmount.idl
    Modules/paymentrequest/PaymentDetailsBase.idl
    Modules/paymentrequest/PaymentDetailsInit.idl
    Modules/paymentrequest/PaymentDetailsModifier.idl
    Modules/paymentrequest/PaymentDetailsUpdate.idl
    Modules/paymentrequest/PaymentItem.idl
    Modules/paymentrequest/PaymentMethodChangeEvent.idl
    Modules/paymentrequest/PaymentMethodData.idl
    Modules/paymentrequest/PaymentOptions.idl
    Modules/paymentrequest/PaymentRequest.idl
    Modules/paymentrequest/PaymentRequestUpdateEvent.idl
    Modules/paymentrequest/PaymentRequestUpdateEventInit.idl
    Modules/paymentrequest/PaymentResponse.idl
    Modules/paymentrequest/PaymentShippingOption.idl
    Modules/paymentrequest/PaymentShippingType.idl
    Modules/paymentrequest/PaymentValidationErrors.idl

    Modules/permissions/PermissionDescriptor.idl
    Modules/permissions/PermissionName.idl
    Modules/permissions/PermissionState.idl
    Modules/permissions/PermissionStatus.idl
    Modules/permissions/Permissions.idl

    Modules/phonenumberpossession/PhoneNumberPossessionCredential.idl
    Modules/phonenumberpossession/PhoneNumberPossessionRequestOptions.idl
    Modules/phonenumberpossession/PhoneNumberPossessionResponseType.idl

    Modules/pictureinpicture/PictureInPictureEvent.idl
    Modules/pictureinpicture/PictureInPictureWindow.idl

    Modules/push-api/PushEncryptionKeyName.idl
    Modules/push-api/PushEvent.idl
    Modules/push-api/PushEventInit.idl
    Modules/push-api/PushManager.idl
    Modules/push-api/PushMessageData.idl
    Modules/push-api/PushPermissionState.idl
    Modules/push-api/PushSubscription.idl
    Modules/push-api/PushSubscriptionChangeEvent.idl
    Modules/push-api/PushSubscriptionChangeEventInit.idl
    Modules/push-api/PushSubscriptionJSON.idl
    Modules/push-api/PushSubscriptionOptions.idl
    Modules/push-api/PushSubscriptionOptionsInit.idl

    Modules/remoteplayback/RemotePlayback.idl
    Modules/remoteplayback/RemotePlaybackAvailabilityCallback.idl

    Modules/reporting/Report.idl
    Modules/reporting/ReportingObserver.idl
    Modules/reporting/ReportingObserverCallback.idl

    Modules/screen-wake-lock/WakeLock.idl
    Modules/screen-wake-lock/WakeLockSentinel.idl
    Modules/screen-wake-lock/WakeLockType.idl

    Modules/speech/SpeechRecognitionErrorEvent.idl
    Modules/speech/SpeechRecognition.idl
    Modules/speech/SpeechRecognitionAlternative.idl
    Modules/speech/SpeechRecognitionErrorCode.idl
    Modules/speech/SpeechRecognitionEvent.idl
    Modules/speech/SpeechRecognitionResult.idl
    Modules/speech/SpeechRecognitionResultList.idl
    Modules/speech/SpeechSynthesisErrorEventInit.idl
    Modules/speech/SpeechSynthesis.idl
    Modules/speech/SpeechSynthesisErrorCode.idl
    Modules/speech/SpeechSynthesisErrorEvent.idl
    Modules/speech/SpeechSynthesisEvent.idl
    Modules/speech/SpeechSynthesisEventInit.idl
    Modules/speech/SpeechSynthesisUtterance.idl
    Modules/speech/SpeechSynthesisVoice.idl

    Modules/storage/StorageManager.idl

    Modules/streams/ByteLengthQueuingStrategy.idl
    Modules/streams/CountQueuingStrategy.idl
    Modules/streams/QueuingStrategy.idl
    Modules/streams/QueuingStrategySize.idl
    Modules/streams/ReadableByteStreamController.idl
    Modules/streams/ReadableStreamBYOBReader.idl
    Modules/streams/ReadableStreamBYOBRequest.idl
    Modules/streams/ReadableStream.idl
    Modules/streams/ReadableStreamDefaultController.idl
    Modules/streams/ReadableStreamDefaultReader.idl
    Modules/streams/ReadableStreamReadResult.idl
    Modules/streams/ReadableStreamSource.idl
    Modules/streams/ReadableStreamType.idl
    Modules/streams/StreamPipeOptions.idl
    Modules/streams/TransformStream.idl
    Modules/streams/TransformStreamDefaultController.idl
    Modules/streams/UnderlyingSource.idl
    Modules/streams/UnderlyingSourceCancelCallback.idl
    Modules/streams/UnderlyingSourcePullCallback.idl
    Modules/streams/UnderlyingSourceStartCallback.idl
    Modules/streams/WritableStream.idl
    Modules/streams/WritableStreamDefaultController.idl
    Modules/streams/WritableStreamDefaultWriter.idl
    Modules/streams/WritableStreamSink.idl

    Modules/url-pattern/URLPattern.idl
    Modules/url-pattern/URLPatternInit.idl
    Modules/url-pattern/URLPatternOptions.idl
    Modules/url-pattern/URLPatternResult.idl

    Modules/web-locks/WebLock.idl
    Modules/web-locks/WebLockGrantedCallback.idl
    Modules/web-locks/WebLockManager.idl
    Modules/web-locks/WebLockManagerSnapshot.idl
    Modules/web-locks/WebLockMode.idl

    Modules/webaudio/AnalyserNode.idl
    Modules/webaudio/AnalyserOptions.idl
    Modules/webaudio/AudioBuffer.idl
    Modules/webaudio/AudioBufferOptions.idl
    Modules/webaudio/AudioBufferSourceNode.idl
    Modules/webaudio/AudioBufferSourceOptions.idl
    Modules/webaudio/AudioContext.idl
    Modules/webaudio/AudioContextLatencyCategory.idl
    Modules/webaudio/AudioContextOptions.idl
    Modules/webaudio/AudioContextState.idl
    Modules/webaudio/AudioDestinationNode.idl
    Modules/webaudio/AudioListener.idl
    Modules/webaudio/AudioNode.idl
    Modules/webaudio/AudioNodeOptions.idl
    Modules/webaudio/AudioParam.idl
    Modules/webaudio/AudioParamDescriptor.idl
    Modules/webaudio/AudioParamMap.idl
    Modules/webaudio/AudioProcessingEvent.idl
    Modules/webaudio/AudioProcessingEventInit.idl
    Modules/webaudio/AudioScheduledSourceNode.idl
    Modules/webaudio/AudioSinkInfo.idl
    Modules/webaudio/AudioSinkOptions.idl
    Modules/webaudio/AudioSinkType.idl
    Modules/webaudio/AudioTimestamp.idl
    Modules/webaudio/AudioWorklet.idl
    Modules/webaudio/AudioWorkletGlobalScope.idl
    Modules/webaudio/AudioWorkletNode.idl
    Modules/webaudio/AudioWorkletNodeOptions.idl
    Modules/webaudio/AudioWorkletProcessor.idl
    Modules/webaudio/AudioWorkletProcessorConstructor.idl
    Modules/webaudio/AutomationRate.idl
    Modules/webaudio/BaseAudioContext.idl
    Modules/webaudio/BiquadFilterNode.idl
    Modules/webaudio/BiquadFilterOptions.idl
    Modules/webaudio/BiquadFilterType.idl
    Modules/webaudio/ChannelCountMode.idl
    Modules/webaudio/ChannelInterpretation.idl
    Modules/webaudio/ChannelMergerNode.idl
    Modules/webaudio/ChannelMergerOptions.idl
    Modules/webaudio/ChannelSplitterNode.idl
    Modules/webaudio/ChannelSplitterOptions.idl
    Modules/webaudio/ConstantSourceNode.idl
    Modules/webaudio/ConstantSourceOptions.idl
    Modules/webaudio/ConvolverNode.idl
    Modules/webaudio/ConvolverOptions.idl
    Modules/webaudio/DecodeErrorCallback.idl
    Modules/webaudio/DecodeSuccessCallback.idl
    Modules/webaudio/DelayNode.idl
    Modules/webaudio/DelayOptions.idl
    Modules/webaudio/DistanceModelType.idl
    Modules/webaudio/DynamicsCompressorNode.idl
    Modules/webaudio/DynamicsCompressorOptions.idl
    Modules/webaudio/GainNode.idl
    Modules/webaudio/GainOptions.idl
    Modules/webaudio/IIRFilterNode.idl
    Modules/webaudio/IIRFilterOptions.idl
    Modules/webaudio/MediaElementAudioSourceNode.idl
    Modules/webaudio/MediaElementAudioSourceOptions.idl
    Modules/webaudio/MediaStreamAudioDestinationNode.idl
    Modules/webaudio/MediaStreamAudioSourceNode.idl
    Modules/webaudio/MediaStreamAudioSourceOptions.idl
    Modules/webaudio/OfflineAudioCompletionEvent.idl
    Modules/webaudio/OfflineAudioCompletionEventInit.idl
    Modules/webaudio/OfflineAudioContext.idl
    Modules/webaudio/OfflineAudioContextOptions.idl
    Modules/webaudio/OscillatorNode.idl
    Modules/webaudio/OscillatorOptions.idl
    Modules/webaudio/OscillatorType.idl
    Modules/webaudio/OverSampleType.idl
    Modules/webaudio/PannerNode.idl
    Modules/webaudio/PannerOptions.idl
    Modules/webaudio/PanningModelType.idl
    Modules/webaudio/PeriodicWave.idl
    Modules/webaudio/PeriodicWaveConstraints.idl
    Modules/webaudio/PeriodicWaveOptions.idl
    Modules/webaudio/StereoPannerNode.idl
    Modules/webaudio/StereoPannerOptions.idl
    Modules/webaudio/ScriptProcessorNode.idl
    Modules/webaudio/WaveShaperNode.idl
    Modules/webaudio/WaveShaperOptions.idl

    Modules/webauthn/AllAcceptedCredentialsOptions.idl
    Modules/webauthn/AttestationConveyancePreference.idl
    Modules/webauthn/AuthenticationExtensionsClientInputs.idl
    Modules/webauthn/AuthenticationExtensionsClientInputsJSON.idl
    Modules/webauthn/AuthenticationExtensionsClientOutputs.idl
    Modules/webauthn/AuthenticationExtensionsClientOutputsJSON.idl
    Modules/webauthn/AuthenticationResponseJSON.idl
    Modules/webauthn/AuthenticatorAssertionResponse.idl
    Modules/webauthn/AuthenticatorAttachment.idl
    Modules/webauthn/AuthenticatorAttestationResponse.idl
    Modules/webauthn/AuthenticatorResponse.idl
    Modules/webauthn/AuthenticatorSelectionCriteria.idl
    Modules/webauthn/AuthenticatorTransport.idl
    Modules/webauthn/CredentialPropertiesOutput.idl
    Modules/webauthn/CurrentUserDetailsOptions.idl
    Modules/webauthn/PublicKeyCredential.idl
    Modules/webauthn/PublicKeyCredentialCreationOptions.idl
    Modules/webauthn/PublicKeyCredentialCreationOptionsJSON.idl
    Modules/webauthn/PublicKeyCredentialDescriptor.idl
    Modules/webauthn/PublicKeyCredentialDescriptorJSON.idl
    Modules/webauthn/PublicKeyCredentialEntity.idl
    Modules/webauthn/PublicKeyCredentialParameters.idl
    Modules/webauthn/PublicKeyCredentialRequestOptions.idl
    Modules/webauthn/PublicKeyCredentialRequestOptionsJSON.idl
    Modules/webauthn/PublicKeyCredentialRpEntity.idl
    Modules/webauthn/PublicKeyCredentialType.idl
    Modules/webauthn/PublicKeyCredentialUserEntity.idl
    Modules/webauthn/PublicKeyCredentialUserEntityJSON.idl
    Modules/webauthn/RegistrationResponseJSON.idl
    Modules/webauthn/ResidentKeyRequirement.idl
    Modules/webauthn/UnknownCredentialOptions.idl
    Modules/webauthn/UserVerificationRequirement.idl
    Modules/webauthn/WebAuthnOperationErrorCode.idl
    Modules/webauthn/WebAuthnOperationException.idl

    Modules/webcodecs/AacEncoderConfig.idl
    Modules/webcodecs/AudioSampleFormat.idl
    Modules/webcodecs/AvcEncoderConfig.idl
    Modules/webcodecs/BitrateMode.idl
    Modules/webcodecs/FlacEncoderConfig.idl
    Modules/webcodecs/HardwareAcceleration.idl
    Modules/webcodecs/HevcEncoderConfig.idl
    Modules/webcodecs/LatencyMode.idl
    Modules/webcodecs/OpusEncoderConfig.idl
    Modules/webcodecs/PlaneLayout.idl
    Modules/webcodecs/VideoColorPrimaries.idl
    Modules/webcodecs/VideoColorSpace.idl
    Modules/webcodecs/VideoColorSpaceInit.idl
    Modules/webcodecs/VideoMatrixCoefficients.idl
    Modules/webcodecs/VideoPixelFormat.idl
    Modules/webcodecs/VideoTransferCharacteristics.idl
    Modules/webcodecs/WebCodecsAlphaOption.idl
    Modules/webcodecs/WebCodecsAudioData.idl
    Modules/webcodecs/WebCodecsAudioDataOutputCallback.idl
    Modules/webcodecs/WebCodecsAudioDecoder.idl
    Modules/webcodecs/WebCodecsAudioDecoderConfig.idl
    Modules/webcodecs/WebCodecsAudioDecoderSupport.idl
    Modules/webcodecs/WebCodecsAudioEncoder.idl
    Modules/webcodecs/WebCodecsAudioEncoderConfig.idl
    Modules/webcodecs/WebCodecsAudioEncoderSupport.idl
    Modules/webcodecs/WebCodecsCodecState.idl
    Modules/webcodecs/WebCodecsEncodedAudioChunk.idl
    Modules/webcodecs/WebCodecsEncodedAudioChunkMetadata.idl
    Modules/webcodecs/WebCodecsEncodedAudioChunkOutputCallback.idl
    Modules/webcodecs/WebCodecsEncodedAudioChunkType.idl
    Modules/webcodecs/WebCodecsEncodedVideoChunk.idl
    Modules/webcodecs/WebCodecsEncodedVideoChunkMetadata.idl
    Modules/webcodecs/WebCodecsEncodedVideoChunkOutputCallback.idl
    Modules/webcodecs/WebCodecsEncodedVideoChunkType.idl
    Modules/webcodecs/WebCodecsErrorCallback.idl
    Modules/webcodecs/WebCodecsImageDecodeResult.idl
    Modules/webcodecs/WebCodecsImageDecoder.idl
    Modules/webcodecs/WebCodecsImageTrack.idl
    Modules/webcodecs/WebCodecsImageTrackList.idl
    Modules/webcodecs/WebCodecsSvcOutputMetadata.idl
    Modules/webcodecs/WebCodecsVideoDecoder.idl
    Modules/webcodecs/WebCodecsVideoDecoderConfig.idl
    Modules/webcodecs/WebCodecsVideoDecoderSupport.idl
    Modules/webcodecs/WebCodecsVideoEncoder.idl
    Modules/webcodecs/WebCodecsVideoEncoderConfig.idl
    Modules/webcodecs/WebCodecsVideoEncoderEncodeOptions.idl
    Modules/webcodecs/WebCodecsVideoEncoderSupport.idl
    Modules/webcodecs/WebCodecsVideoFrame.idl
    Modules/webcodecs/WebCodecsVideoFrameOutputCallback.idl

    Modules/webdatabase/Database.idl
    Modules/webdatabase/DatabaseCallback.idl
    Modules/webdatabase/SQLError.idl
    Modules/webdatabase/SQLResultSet.idl
    Modules/webdatabase/SQLResultSetRowList.idl
    Modules/webdatabase/SQLStatementCallback.idl
    Modules/webdatabase/SQLStatementErrorCallback.idl
    Modules/webdatabase/SQLTransaction.idl
    Modules/webdatabase/SQLTransactionCallback.idl
    Modules/webdatabase/SQLTransactionErrorCallback.idl


    Modules/websockets/CloseEvent.idl
    Modules/websockets/WebSocket.idl

    Modules/webtransport/WebTransport.idl
    Modules/webtransport/WebTransportBidirectionalStream.idl
    Modules/webtransport/WebTransportCloseInfo.idl
    Modules/webtransport/WebTransportCongestionControl.idl
    Modules/webtransport/WebTransportConnectionStats.idl
    Modules/webtransport/WebTransportDatagramDuplexStream.idl
    Modules/webtransport/WebTransportDatagramStats.idl
    Modules/webtransport/WebTransportDatagramsWritable.idl
    Modules/webtransport/WebTransportError.idl
    Modules/webtransport/WebTransportErrorOptions.idl
    Modules/webtransport/WebTransportErrorSource.idl
    Modules/webtransport/WebTransportHash.idl
    Modules/webtransport/WebTransportOptions.idl
    Modules/webtransport/WebTransportReceiveStream.idl
    Modules/webtransport/WebTransportReceiveStreamStats.idl
    Modules/webtransport/WebTransportReliabilityMode.idl
    Modules/webtransport/WebTransportSendGroup.idl
    Modules/webtransport/WebTransportSendOptions.idl
    Modules/webtransport/WebTransportSendStream.idl
    Modules/webtransport/WebTransportSendStreamOptions.idl
    Modules/webtransport/WebTransportSendStreamStats.idl
    Modules/webtransport/WebTransportWriter.idl


    animation/AnimationEffect.idl
    animation/AnimationFrameRatePreset.idl
    animation/AnimationPlaybackEvent.idl
    animation/AnimationPlaybackEventInit.idl
    animation/AnimationTimeline.idl
    animation/AnimationTrigger.idl
    animation/AnimationTriggerAction.idl
    animation/CSSAnimation.idl
    animation/CSSAnimationEvent.idl
    animation/CSSTransition.idl
    animation/CSSTransitionEvent.idl
    animation/CompositeOperation.idl
    animation/CompositeOperationOrAuto.idl
    animation/ComputedEffectTiming.idl
    animation/CustomAnimationOptions.idl
    animation/CustomEffect.idl
    animation/CustomEffectCallback.idl
    animation/DocumentTimeline.idl
    animation/DocumentTimelineOptions.idl
    animation/EffectTiming.idl
    animation/FillMode.idl
    animation/GetAnimationsOptions.idl
    animation/IterationCompositeOperation.idl
    animation/KeyframeAnimationOptions.idl
    animation/KeyframeEffect.idl
    animation/KeyframeEffectOptions.idl
    animation/OptionalEffectTiming.idl
    animation/PlaybackDirection.idl
    animation/ScrollAxis.idl
    animation/ScrollTimeline.idl
    animation/ScrollTimelineOptions.idl
    animation/TimelineRangeOffset.idl
    animation/TimelineTrigger.idl
    animation/TimelineTriggerRange.idl
    animation/TimelineTriggerRangeInit.idl
    animation/ViewTimeline.idl
    animation/ViewTimelineOptions.idl
    animation/WebAnimation.idl

    crypto/CryptoAlgorithmParameters.idl
    crypto/CryptoKey.idl
    crypto/CryptoKeyPair.idl
    crypto/CryptoKeyUsage.idl
    crypto/JsonWebKey.idl
    crypto/RsaOtherPrimesInfo.idl
    crypto/SubtleCrypto.idl

    crypto/keys/CryptoAesKeyAlgorithm.idl
    crypto/keys/CryptoEcKeyAlgorithm.idl
    crypto/keys/CryptoHmacKeyAlgorithm.idl
    crypto/keys/CryptoKeyAlgorithm.idl
    crypto/keys/CryptoRsaHashedKeyAlgorithm.idl
    crypto/keys/CryptoRsaKeyAlgorithm.idl

    crypto/parameters/AesCbcCfbParams.idl
    crypto/parameters/AesCtrParams.idl
    crypto/parameters/AesGcmParams.idl
    crypto/parameters/AesKeyParams.idl
    crypto/parameters/EcKeyParams.idl
    crypto/parameters/EcdhKeyDeriveParams.idl
    crypto/parameters/EcdsaParams.idl
    crypto/parameters/HkdfParams.idl
    crypto/parameters/HmacKeyParams.idl
    crypto/parameters/Pbkdf2Params.idl
    crypto/parameters/RsaHashedImportParams.idl
    crypto/parameters/RsaHashedKeyGenParams.idl
    crypto/parameters/RsaKeyGenParams.idl
    crypto/parameters/RsaOaepParams.idl
    crypto/parameters/RsaPssParams.idl
    crypto/parameters/X25519Params.idl

    css/CSSConditionRule.idl
    css/CSSContainerRule.idl
    css/CSSCounterStyleRule.idl
    css/CSSEnvironmentMapRule.idl
    css/CSSFontFaceDescriptors.idl
    css/CSSFontFaceRule.idl
    css/CSSFontFeatureValuesRule.idl
    css/CSSFontPaletteValuesRule.idl
    css/CSSFunctionDeclarations.idl
    css/CSSFunctionDescriptors.idl
    css/CSSFunctionRule.idl
    css/CSSGroupingRule.idl
    css/CSSImportRule.idl
    css/CSSKeyframeRule.idl
    css/CSSKeyframesRule.idl
    css/CSSLayerBlockRule.idl
    css/CSSLayerStatementRule.idl
    css/CSSMediaRule.idl
    css/CSSNamespaceRule.idl
    css/CSSNestedDeclarations.idl
    css/CSSPageDescriptors.idl
    css/CSSPageRule.idl
    css/CSSPaintCallback.idl
    css/CSSPaintSize.idl
    css/CSSPositionTryDescriptors.idl
    css/CSSPositionTryRule.idl
    css/CSSPropertyRule.idl
    css/CSSRule.idl
    css/CSSRuleList.idl
    css/CSSScopeRule.idl
    css/CSSStartingStyleRule.idl
    css/CSSStyleDeclaration.idl
    css/CSSStyleProperties.idl
    css/CSSStyleRule.idl
    css/CSSStyleSheet.idl
    css/CSSSupportsRule.idl
    css/CSSViewTransitionRule.idl
    css/DOMCSSCustomPropertyDescriptor.idl
    css/DOMCSSNamespace.idl
    css/DOMMatrix.idl
    css/DOMMatrix2DInit.idl
    css/DOMMatrixInit.idl
    css/DOMMatrixReadOnly.idl
    css/FontFace.idl
    css/FontFaceLoadStatus.idl
    css/FontFaceSet.idl
    css/MediaList.idl
    css/MediaQueryList.idl
    css/MediaQueryListEvent.idl
    css/StyleMedia.idl
    css/StyleSheet.idl
    css/StyleSheetList.idl

    css/deprecated-cssom/DeprecatedCSSOMCounter.idl
    css/deprecated-cssom/DeprecatedCSSOMPrimitiveValue.idl
    css/deprecated-cssom/DeprecatedCSSOMRGBColor.idl
    css/deprecated-cssom/DeprecatedCSSOMRect.idl
    css/deprecated-cssom/DeprecatedCSSOMValue.idl
    css/deprecated-cssom/DeprecatedCSSOMValueList.idl

    css/typedom/CSSNumericValue.idl
    css/typedom/CSSOMKeywordValue.idl
    css/typedom/CSSOMVariableReferenceValue.idl
    css/typedom/CSSStyleImageValue.idl
    css/typedom/CSSStyleValue.idl
    css/typedom/CSSUnitValue.idl
    css/typedom/CSSUnparsedValue.idl
    css/typedom/StylePropertyMap.idl
    css/typedom/StylePropertyMapReadOnly.idl

    css/typedom/color/CSSHSL.idl
    css/typedom/color/CSSHWB.idl
    css/typedom/color/CSSLCH.idl
    css/typedom/color/CSSLab.idl
    css/typedom/color/CSSOKLCH.idl
    css/typedom/color/CSSOKLab.idl
    css/typedom/color/CSSOMColor.idl
    css/typedom/color/CSSOMColorValue.idl
    css/typedom/color/CSSRGB.idl

    css/typedom/numeric/CSSMathClamp.idl
    css/typedom/numeric/CSSMathInvert.idl
    css/typedom/numeric/CSSMathMax.idl
    css/typedom/numeric/CSSMathMin.idl
    css/typedom/numeric/CSSMathNegate.idl
    css/typedom/numeric/CSSMathOperator.idl
    css/typedom/numeric/CSSMathProduct.idl
    css/typedom/numeric/CSSMathSum.idl
    css/typedom/numeric/CSSMathValue.idl
    css/typedom/numeric/CSSNumericArray.idl
    css/typedom/numeric/CSSNumericBaseType.idl
    css/typedom/numeric/CSSNumericType.idl

    css/typedom/transform/CSSMatrixComponent.idl
    css/typedom/transform/CSSMatrixComponentOptions.idl
    css/typedom/transform/CSSPerspective.idl
    css/typedom/transform/CSSRotate.idl
    css/typedom/transform/CSSScale.idl
    css/typedom/transform/CSSSkew.idl
    css/typedom/transform/CSSSkewX.idl
    css/typedom/transform/CSSSkewY.idl
    css/typedom/transform/CSSTransformComponent.idl
    css/typedom/transform/CSSTransformValue.idl
    css/typedom/transform/CSSTranslate.idl

    dom/AbortAlgorithm.idl
    dom/AbortController.idl
    dom/AbortSignal.idl
    dom/AbstractRange.idl
    dom/AddEventListenerOptions.idl
    dom/AriaNotifyOptions.idl
    dom/Attr.idl
    dom/BeforeUnloadEvent.idl
    dom/BroadcastChannel.idl
    dom/CDATASection.idl
    dom/CaretPosition.idl
    dom/CaretPositionFromPointOptions.idl
    dom/CharacterData.idl
    dom/CheckVisibilityOptions.idl
    dom/ClipboardEvent.idl
    dom/CommandEvent.idl
    dom/Comment.idl
    dom/CompositionEvent.idl
    dom/ContentVisibilityAutoStateChangeEvent.idl
    dom/CreateHTMLCallback.idl
    dom/CreateScriptCallback.idl
    dom/CreateScriptURLCallback.idl
    dom/CustomElementRegistry.idl
    dom/CustomEvent.idl
    dom/CustomStateSet.idl
    dom/DOMException.idl
    dom/DOMImplementation.idl
    dom/DOMPoint.idl
    dom/DOMPointInit.idl
    dom/DOMPointReadOnly.idl
    dom/DOMQuad.idl
    dom/DOMQuadInit.idl
    dom/DOMRect.idl
    dom/DOMRectInit.idl
    dom/DOMRectList.idl
    dom/DOMRectReadOnly.idl
    dom/DOMStringList.idl
    dom/DOMStringMap.idl
    dom/DataTransfer.idl
    dom/DataTransferItem.idl
    dom/DataTransferItemList.idl
    dom/DeviceMotionEvent.idl
    dom/DeviceOrientationEvent.idl
    dom/DeviceOrientationOrMotionPermissionState.idl
    dom/Document.idl
    dom/DocumentFragment.idl
    dom/DocumentType.idl
    dom/DragEvent.idl
    dom/Element.idl
    dom/ElementCreationOptions.idl
    dom/ElementInternals.idl
    dom/ErrorEvent.idl
    dom/Event.idl
    dom/EventInit.idl
    dom/EventListenerOptions.idl
    dom/EventModifierInit.idl
    dom/EventTarget.idl
    dom/FocusEvent.idl
    dom/FocusOptions.idl
    dom/FormDataEvent.idl
    dom/FullscreenOptions.idl
    dom/GetHTMLOptions.idl
    dom/HashChangeEvent.idl
    dom/IdleDeadline.idl
    dom/IdleRequestCallback.idl
    dom/IdleRequestOptions.idl
    dom/ImportNodeOptions.idl
    dom/InputEvent.idl
    dom/KeyboardEvent.idl
    dom/MapperCallback.idl
    dom/MessageChannel.idl
    dom/MessageEvent.idl
    dom/MessagePort.idl
    dom/MouseEvent.idl
    dom/MouseEventInit.idl
    dom/MutationCallback.idl
    dom/MutationEvent.idl
    dom/MutationObserver.idl
    dom/MutationRecord.idl
    dom/NamedNodeMap.idl
    dom/Node.idl
    dom/NodeFilter.idl
    dom/NodeIterator.idl
    dom/NodeList.idl
    dom/Observable.idl
    dom/ObservableEventListenerOptions.idl
    dom/ObservableInspector.idl
    dom/ObservableInspectorAbortCallback.idl
    dom/PageRevealEvent.idl
    dom/PageSwapEvent.idl
    dom/PageTransitionEvent.idl
    dom/PointerEvent.idl
    dom/PointerLockOptions.idl
    dom/PopStateEvent.idl
    dom/PredicateCallback.idl
    dom/ProcessingInstruction.idl
    dom/ProgressEvent.idl
    dom/PromiseRejectionEvent.idl
    dom/QuotaExceededError.idl
    dom/QuotaExceededErrorOptions.idl
    dom/Range.idl
    dom/ReducerCallback.idl
    dom/RequestAnimationFrameCallback.idl
    dom/Scheduler.idl
    dom/SchedulerPostTaskCallback.idl
    dom/SchedulerPostTaskOptions.idl
    dom/SecurityPolicyViolationEvent.idl
    dom/SecurityPolicyViolationEventDisposition.idl
    dom/ShadowRoot.idl
    dom/ShadowRootInit.idl
    dom/ShadowRootMode.idl
    dom/SlotAssignmentMode.idl
    dom/StartViewTransitionOptions.idl
    dom/StaticRange.idl
    dom/StringCallback.idl
    dom/SubscribeOptions.idl
    dom/Subscriber.idl
    dom/SubscriberCallback.idl
    dom/SubscriptionObserver.idl
    dom/SubscriptionObserverCallback.idl
    dom/TaskPriority.idl
    dom/Text.idl
    dom/TextDecoder.idl
    dom/TextDecoderStream.idl
    dom/TextDecoderStreamDecoder.idl
    dom/TextEncoder.idl
    dom/TextEncoderStream.idl
    dom/TextEncoderStreamEncoder.idl
    dom/TextEvent.idl
    dom/ToggleEvent.idl
    dom/Touch.idl
    dom/TouchEvent.idl
    dom/TouchList.idl
    dom/TreeWalker.idl
    dom/TrustedHTML.idl
    dom/TrustedScript.idl
    dom/TrustedScriptURL.idl
    dom/TrustedTypePolicy.idl
    dom/TrustedTypePolicyFactory.idl
    dom/TrustedTypePolicyOptions.idl
    dom/UIEvent.idl
    dom/UIEventInit.idl
    dom/ValidityStateFlags.idl
    dom/ViewTransition.idl
    dom/ViewTransitionTypeSet.idl
    dom/ViewTransitionUpdateCallback.idl
    dom/VisibilityState.idl
    dom/VisitorCallback.idl
    dom/WheelEvent.idl
    dom/XMLDocument.idl

    fileapi/Blob.idl
    fileapi/BlobCallback.idl
    fileapi/BlobPropertyBag.idl
    fileapi/EndingType.idl
    fileapi/File.idl
    fileapi/FileList.idl
    fileapi/FileReader.idl
    fileapi/FileReaderSync.idl

    html/CameraMovedEvent.idl
    html/CaptionDisplaySettingsOptions.idl
    html/DOMFormData.idl
    html/DOMTokenList.idl
    html/DOMURL.idl
    html/HTMLAllCollection.idl
    html/HTMLAnchorElement.idl
    html/HTMLAreaElement.idl
    html/HTMLAttachmentElement.idl
    html/HTMLAudioElement.idl
    html/HTMLBRElement.idl
    html/HTMLBaseElement.idl
    html/HTMLBodyElement.idl
    html/HTMLButtonElement.idl
    html/HTMLCanvasElement.idl
    html/HTMLCollection.idl
    html/HTMLDListElement.idl
    html/HTMLDataElement.idl
    html/HTMLDataListElement.idl
    html/HTMLDetailsElement.idl
    html/HTMLDialogElement.idl
    html/HTMLDirectoryElement.idl
    html/HTMLDivElement.idl
    html/HTMLDocument.idl
    html/HTMLElement.idl
    html/HTMLEmbedElement.idl
    html/HTMLFieldSetElement.idl
    html/HTMLFontElement.idl
    html/HTMLFormControlsCollection.idl
    html/HTMLFormElement.idl
    html/HTMLFrameElement.idl
    html/HTMLFrameSetElement.idl
    html/HTMLHRElement.idl
    html/HTMLHeadElement.idl
    html/HTMLHeadingElement.idl
    html/HTMLHtmlElement.idl
    html/HTMLIFrameElement.idl
    html/HTMLImageElement.idl
    html/HTMLInputElement.idl
    html/HTMLLIElement.idl
    html/HTMLLabelElement.idl
    html/HTMLLegendElement.idl
    html/HTMLLinkElement.idl
    html/HTMLMapElement.idl
    html/HTMLMarqueeElement.idl
    html/HTMLMediaElement.idl
    html/HTMLMenuElement.idl
    html/HTMLMetaElement.idl
    html/HTMLMeterElement.idl
    html/HTMLModElement.idl
    html/HTMLOListElement.idl
    html/HTMLObjectElement.idl
    html/HTMLOptGroupElement.idl
    html/HTMLOptionElement.idl
    html/HTMLOptionsCollection.idl
    html/HTMLOutputElement.idl
    html/HTMLParagraphElement.idl
    html/HTMLParamElement.idl
    html/HTMLPictureElement.idl
    html/HTMLPreElement.idl
    html/HTMLProgressElement.idl
    html/HTMLQuoteElement.idl
    html/HTMLScriptElement.idl
    html/HTMLSelectElement.idl
    html/HTMLSelectedContentElement.idl
    html/HTMLSlotElement.idl
    html/HTMLSourceElement.idl
    html/HTMLSpanElement.idl
    html/HTMLStyleElement.idl
    html/HTMLTableCaptionElement.idl
    html/HTMLTableCellElement.idl
    html/HTMLTableColElement.idl
    html/HTMLTableElement.idl
    html/HTMLTableRowElement.idl
    html/HTMLTableSectionElement.idl
    html/HTMLTemplateElement.idl
    html/HTMLTextAreaElement.idl
    html/HTMLTimeElement.idl
    html/HTMLTitleElement.idl
    html/HTMLTrackElement.idl
    html/HTMLUListElement.idl
    html/HTMLUnknownElement.idl
    html/HTMLVideoElement.idl
    html/ImageBitmap.idl
    html/ImageBitmapOptions.idl
    html/ImageData.idl
    html/ImageDataPixelFormat.idl
    html/ImageDataSettings.idl
    html/MediaController.idl
    html/MediaEncryptedEvent.idl
    html/MediaError.idl
    html/OffscreenCanvas.idl
    html/Origin.idl
    html/RadioNodeList.idl
    html/ResolvedCaptionDisplaySettingsOptions.idl
    html/SubmitEvent.idl
    html/TextMetrics.idl
    html/TimeRanges.idl
    html/URLSearchParams.idl
    html/UserActivation.idl
    html/ValidityState.idl
    html/VideoFrameMetadata.idl
    html/VideoFrameRequestCallback.idl
    html/VoidCallback.idl

    html/canvas/CanvasDirection.idl
    html/canvas/CanvasElementGeometryUpdateEvent.idl
    html/canvas/CanvasElementImage.idl
    html/canvas/CanvasFillRule.idl
    html/canvas/CanvasFontKerning.idl
    html/canvas/CanvasFontStretch.idl
    html/canvas/CanvasFontVariantCaps.idl
    html/canvas/CanvasGradient.idl
    html/canvas/CanvasLineCap.idl
    html/canvas/CanvasLineJoin.idl
    html/canvas/CanvasPaintEvent.idl
    html/canvas/CanvasPattern.idl
    html/canvas/CanvasRenderingContext2D.idl
    html/canvas/CanvasRenderingContext2DSettings.idl
    html/canvas/CanvasTextAlign.idl
    html/canvas/CanvasTextBaseline.idl
    html/canvas/CanvasToneMapping.idl
    html/canvas/CanvasToneMappingMode.idl
    html/canvas/ImageBitmapRenderingContext.idl
    html/canvas/ImageBitmapRenderingContextSettings.idl
    html/canvas/ImageSmoothingQuality.idl
    html/canvas/OffscreenCanvasRenderingContext2D.idl
    html/canvas/PaintRenderingContext2D.idl
    html/canvas/Path2D.idl
    html/canvas/PredefinedColorSpace.idl
    html/canvas/RenderingMode.idl
    html/canvas/UpdateElementGeometryOptions.idl

    html/closewatcher/CloseWatcher.idl

    html/track/AudioTrack.idl
    html/track/AudioTrackConfiguration.idl
    html/track/AudioTrackList.idl
    html/track/DataCue.idl
    html/track/TextTrack.idl
    html/track/TextTrackCue.idl
    html/track/TextTrackCueGeneric.idl
    html/track/TextTrackCueList.idl
    html/track/TextTrackList.idl
    html/track/TrackEvent.idl
    html/track/VTTCue.idl
    html/track/VTTRegion.idl
    html/track/VTTRegionList.idl
    html/track/VideoTrack.idl
    html/track/VideoTrackConfiguration.idl
    html/track/VideoTrackList.idl

    inspector/CommandLineAPIHost.idl
    inspector/InspectorAuditAccessibilityObject.idl
    inspector/InspectorAuditDOMObject.idl
    inspector/InspectorAuditResourcesObject.idl
    inspector/InspectorFrontendHost.idl
    inspector/RTCLogsCallback.idl


    mathml/MathMLAnchorElement.idl
    mathml/MathMLElement.idl
    mathml/MathMLMathElement.idl

    page/BarProp.idl
    page/Crypto.idl
    page/DOMSelection.idl
    page/DOMWindow.idl
    page/EventCounts.idl
    page/EventSource.idl
    page/FragmentDirective.idl
    page/GetComposedRangesOptions.idl
    page/History.idl
    page/IsLoggedIn.idl
    page/IntersectionObserver.idl
    page/IntersectionObserverCallback.idl
    page/IntersectionObserverEntry.idl
    page/LargestContentfulPaint.idl
    page/Location.idl
    page/NavigateEvent.idl
    page/Navigation.idl
    page/NavigationActivation.idl
    page/NavigationCurrentEntryChangeEvent.idl
    page/NavigationDestination.idl
    page/NavigationHistoryBehavior.idl
    page/NavigationHistoryEntry.idl
    page/NavigationInterceptHandler.idl
    page/NavigationNavigateOptions.idl
    page/NavigationNavigationType.idl
    page/NavigationOptions.idl
    page/NavigationPrecommitController.idl
    page/NavigationPrecommitHandler.idl
    page/NavigationReloadOptions.idl
    page/NavigationTransition.idl
    page/Navigator.idl
    page/NavigatorUABrandVersion.idl
    page/NavigatorUAData.idl
    page/Performance.idl
    page/PerformanceEntry.idl
    page/PerformanceEventTiming.idl
    page/PerformanceMark.idl
    page/PerformanceMarkOptions.idl
    page/PerformanceMeasure.idl
    page/PerformanceMeasureOptions.idl
    page/PerformanceObserver.idl
    page/PerformanceObserverCallback.idl
    page/PerformanceObserverEntryList.idl
    page/PerformanceNavigation.idl
    page/PerformanceNavigationTiming.idl
    page/PerformancePaintTiming.idl
    page/PerformanceResourceTiming.idl
    page/PerformanceServerTiming.idl
    page/PerformanceTiming.idl
    page/ResizeObserver.idl
    page/ResizeObserverBoxOptions.idl
    page/ResizeObserverCallback.idl
    page/ResizeObserverEntry.idl
    page/ResizeObserverOptions.idl
    page/ResizeObserverSize.idl
    page/Screen.idl
    page/ScreenOrientation.idl
    page/ScrollBehavior.idl
    page/ScrollIntoViewContainer.idl
    page/ScrollIntoViewOptions.idl
    page/ScrollLogicalPosition.idl
    page/ScrollOptions.idl
    page/ScrollToOptions.idl
    page/ShareData.idl
    page/StructuredSerializeOptions.idl
    page/UADataValues.idl
    page/UALowEntropyJSON.idl
    page/UndoItem.idl
    page/UndoManager.idl
    page/Viewport.idl
    page/VisualViewport.idl
    page/WebKitBuffer.idl
    page/WebKitBufferNamespace.idl
    page/WebKitJSHandle.idl
    page/WebKitNodeSnapshot.idl
    page/WebKitPoint.idl
    page/WindowPostMessageOptions.idl
    page/WorkerNavigator.idl


    plugins/DOMMimeType.idl
    plugins/DOMMimeTypeArray.idl
    plugins/DOMPlugin.idl
    plugins/DOMPluginArray.idl

    storage/Storage.idl
    storage/StorageEvent.idl

    workers/DedicatedWorkerGlobalScope.idl
    workers/Worker.idl
    workers/WorkerGlobalScope.idl
    workers/WorkerLocation.idl
    workers/WorkerOptions.idl
    workers/WorkerType.idl

    workers/service/ExtendableEvent.idl
    workers/service/ExtendableEventInit.idl
    workers/service/ExtendableMessageEvent.idl
    workers/service/FetchEvent.idl
    workers/service/InstallEvent.idl
    workers/service/RouterCondition.idl
    workers/service/RouterRule.idl
    workers/service/RouterSourceDict.idl
    workers/service/RouterSourceEnum.idl
    workers/service/RunningStatus.idl
    workers/service/NavigationPreloadManager.idl
    workers/service/NavigationPreloadState.idl
    workers/service/ServiceWorker.idl
    workers/service/ServiceWorkerClient.idl
    workers/service/ServiceWorkerClientType.idl
    workers/service/ServiceWorkerClients.idl
    workers/service/ServiceWorkerContainer.idl
    workers/service/ServiceWorkerGlobalScope.idl
    workers/service/ServiceWorkerRegistration.idl
    workers/service/ServiceWorkerUpdateViaCache.idl
    workers/service/ServiceWorkerWindowClient.idl

    workers/service/background-fetch/BackgroundFetchEvent.idl
    workers/service/background-fetch/BackgroundFetchEventInit.idl
    workers/service/background-fetch/BackgroundFetchFailureReason.idl
    workers/service/background-fetch/BackgroundFetchManager.idl
    workers/service/background-fetch/BackgroundFetchOptions.idl
    workers/service/background-fetch/BackgroundFetchRecord.idl
    workers/service/background-fetch/BackgroundFetchRegistration.idl
    workers/service/background-fetch/BackgroundFetchResult.idl
    workers/service/background-fetch/BackgroundFetchUIOptions.idl
    workers/service/background-fetch/BackgroundFetchUpdateUIEvent.idl
    workers/service/background-fetch/ImageResource.idl

    workers/shared/SharedWorker.idl
    workers/shared/SharedWorkerGlobalScope.idl

    worklets/PaintWorkletGlobalScope.idl
    worklets/Worklet.idl
    worklets/WorkletGlobalScope.idl
    worklets/WorkletOptions.idl

    xml/CustomXPathNSResolver.idl
    xml/DOMParser.idl
    xml/XMLHttpRequest.idl
    xml/XMLHttpRequestEventTarget.idl
    xml/XMLHttpRequestProgressEvent.idl
    xml/XMLHttpRequestUpload.idl
    xml/XMLSerializer.idl
    xml/XPathEvaluator.idl
    xml/XPathExpression.idl
    xml/XPathNSResolver.idl
    xml/XPathResult.idl
    xml/XSLTProcessor.idl
)

set(WebCore_SVG_IDL_FILES
    svg/SVGAElement.idl
    svg/SVGAngle.idl
    svg/SVGAnimateElement.idl
    svg/SVGAnimateMotionElement.idl
    svg/SVGAnimateTransformElement.idl
    svg/SVGAnimatedAngle.idl
    svg/SVGAnimatedBoolean.idl
    svg/SVGAnimatedEnumeration.idl
    svg/SVGAnimatedInteger.idl
    svg/SVGAnimatedLength.idl
    svg/SVGAnimatedLengthList.idl
    svg/SVGAnimatedNumber.idl
    svg/SVGAnimatedNumberList.idl
    svg/SVGAnimatedPreserveAspectRatio.idl
    svg/SVGAnimatedRect.idl
    svg/SVGAnimatedString.idl
    svg/SVGAnimatedTransformList.idl
    svg/SVGAnimationElement.idl
    svg/SVGCircleElement.idl
    svg/SVGClipPathElement.idl
    svg/SVGComponentTransferFunctionElement.idl
    svg/SVGDefsElement.idl
    svg/SVGDescElement.idl
    svg/SVGElement.idl
    svg/SVGEllipseElement.idl
    svg/SVGFEBlendElement.idl
    svg/SVGFEColorMatrixElement.idl
    svg/SVGFEComponentTransferElement.idl
    svg/SVGFECompositeElement.idl
    svg/SVGFEConvolveMatrixElement.idl
    svg/SVGFEDiffuseLightingElement.idl
    svg/SVGFEDisplacementMapElement.idl
    svg/SVGFEDistantLightElement.idl
    svg/SVGFEDropShadowElement.idl
    svg/SVGFEFloodElement.idl
    svg/SVGFEFuncAElement.idl
    svg/SVGFEFuncBElement.idl
    svg/SVGFEFuncGElement.idl
    svg/SVGFEFuncRElement.idl
    svg/SVGFEGaussianBlurElement.idl
    svg/SVGFEImageElement.idl
    svg/SVGFEMergeElement.idl
    svg/SVGFEMergeNodeElement.idl
    svg/SVGFEMorphologyElement.idl
    svg/SVGFEOffsetElement.idl
    svg/SVGFEPointLightElement.idl
    svg/SVGFESpecularLightingElement.idl
    svg/SVGFESpotLightElement.idl
    svg/SVGFETileElement.idl
    svg/SVGFETurbulenceElement.idl
    svg/SVGFilterElement.idl
    svg/SVGForeignObjectElement.idl
    svg/SVGGElement.idl
    svg/SVGGeometryElement.idl
    svg/SVGGradientElement.idl
    svg/SVGGraphicsElement.idl
    svg/SVGImageElement.idl
    svg/SVGLength.idl
    svg/SVGLengthList.idl
    svg/SVGLineElement.idl
    svg/SVGLinearGradientElement.idl
    svg/SVGMPathElement.idl
    svg/SVGMarkerElement.idl
    svg/SVGMaskElement.idl
    svg/SVGMatrix.idl
    svg/SVGMetadataElement.idl
    svg/SVGNumber.idl
    svg/SVGNumberList.idl
    svg/SVGPathElement.idl
    svg/SVGPatternElement.idl
    svg/SVGPoint.idl
    svg/SVGPointList.idl
    svg/SVGPolygonElement.idl
    svg/SVGPolylineElement.idl
    svg/SVGPreserveAspectRatio.idl
    svg/SVGRadialGradientElement.idl
    svg/SVGRect.idl
    svg/SVGRectElement.idl
    svg/SVGSVGElement.idl
    svg/SVGScriptElement.idl
    svg/SVGSetElement.idl
    svg/SVGStopElement.idl
    svg/SVGStringList.idl
    svg/SVGStyleElement.idl
    svg/SVGSwitchElement.idl
    svg/SVGSymbolElement.idl
    svg/SVGTSpanElement.idl
    svg/SVGTextContentElement.idl
    svg/SVGTextElement.idl
    svg/SVGTextPathElement.idl
    svg/SVGTextPositioningElement.idl
    svg/SVGTitleElement.idl
    svg/SVGTransform.idl
    svg/SVGTransformList.idl
    svg/SVGUnitTypes.idl
    svg/SVGUseElement.idl
    svg/SVGViewElement.idl
    svg/SVGViewSpec.idl
)

list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES
    "${WEBCORE_DIR}/Modules/gamepad"
)

list(APPEND WebCore_IDL_INCLUDES
    Modules/gamepad
)

list(APPEND WebCore_NON_SVG_IDL_FILES
    Modules/gamepad/Gamepad.idl
    Modules/gamepad/GamepadButton.idl
    Modules/gamepad/GamepadEffectParameters.idl
    Modules/gamepad/GamepadEvent.idl
    Modules/gamepad/GamepadHapticActuator.idl
    Modules/gamepad/GamepadHapticEffectType.idl
)

if (ENABLE_GAMEPAD)
    list(APPEND WebCore_SOURCES
        Modules/gamepad/Gamepad.cpp
        Modules/gamepad/GamepadButton.cpp
        Modules/gamepad/GamepadEvent.cpp
        Modules/gamepad/GamepadHapticActuator.cpp
        Modules/gamepad/GamepadManager.cpp
        Modules/gamepad/NavigatorGamepad.cpp

        platform/gamepad/EmptyGamepadProvider.cpp
        platform/gamepad/GamepadProvider.cpp
    )
endif ()

list(APPEND WebCore_NON_SVG_IDL_FILES
    Modules/webxr/WebXRAnchor.idl
    Modules/webxr/WebXRAnchorSet.idl
    Modules/webxr/WebXRBoundedReferenceSpace.idl
    Modules/webxr/WebXRFrame+Anchors.idl
    Modules/webxr/WebXRFrame.idl
    Modules/webxr/WebXRHand.idl
    Modules/webxr/WebXRHitTestResult+Anchors.idl
    Modules/webxr/WebXRHitTestResult.idl
    Modules/webxr/WebXRHitTestSource.idl
    Modules/webxr/WebXRInputSource.idl
    Modules/webxr/WebXRInputSourceArray.idl
    Modules/webxr/WebXRJointPose.idl
    Modules/webxr/WebXRJointSpace.idl
    Modules/webxr/WebXRLayer.idl
    Modules/webxr/WebXRPlane.idl
    Modules/webxr/WebXRPlaneSet.idl
    Modules/webxr/WebXRPose.idl
    Modules/webxr/WebXRRay.idl
    Modules/webxr/WebXRReferenceSpace.idl
    Modules/webxr/WebXRRenderState.idl
    Modules/webxr/WebXRRigidTransform.idl
    Modules/webxr/WebXRSession.idl
    Modules/webxr/WebXRSpace.idl
    Modules/webxr/WebXRSystem.idl
    Modules/webxr/WebXRTransientInputHitTestResult.idl
    Modules/webxr/WebXRTransientInputHitTestSource.idl
    Modules/webxr/WebXRView.idl
    Modules/webxr/WebXRViewerPose.idl
    Modules/webxr/WebXRViewport.idl
    Modules/webxr/WebXRWebGLLayer.idl
    Modules/webxr/XRCompositionLayer.idl
    Modules/webxr/XRPlaneOrientation.idl
    Modules/webxr/XRCubeLayer.idl
    Modules/webxr/XRCubeLayerInit.idl
    Modules/webxr/XRCylinderLayer.idl
    Modules/webxr/XRCylinderLayerInit.idl
    Modules/webxr/XREquirectLayer.idl
    Modules/webxr/XREquirectLayerInit.idl
    Modules/webxr/XREnvironmentBlendMode.idl
    Modules/webxr/XREye.idl
    Modules/webxr/XRFrameRequestCallback.idl
    Modules/webxr/XRGPUBinding.idl
    Modules/webxr/XRGPULayerInit.idl
    Modules/webxr/XRGPUProjectionLayerInit.idl
    Modules/webxr/XRGPUSubImage.idl
    Modules/webxr/XRHandJoint.idl
    Modules/webxr/XRHandedness.idl
    Modules/webxr/XRHitTestOptionsInit.idl
    Modules/webxr/XRHitTestTrackableType.idl
    Modules/webxr/XRInputSourceEvent.idl
    Modules/webxr/XRInputSourcesChangeEvent.idl
    Modules/webxr/XRInteractionMode.idl
    Modules/webxr/XRLayerEvent.idl
    Modules/webxr/XRLayerInit.idl
    Modules/webxr/XRLayerLayout.idl
    Modules/webxr/XRLayerQuality.idl
    Modules/webxr/XRProjectionLayer.idl
    Modules/webxr/XRProjectionLayerInit.idl
    Modules/webxr/XRQuadLayer.idl
    Modules/webxr/XRQuadLayerInit.idl
    Modules/webxr/XRRayDirectionInit.idl
    Modules/webxr/XRReferenceSpaceEvent.idl
    Modules/webxr/XRReferenceSpaceType.idl
    Modules/webxr/XRRenderStateInit.idl
    Modules/webxr/XRSessionEvent.idl
    Modules/webxr/XRSessionInit.idl
    Modules/webxr/XRSessionMode.idl
    Modules/webxr/XRSubImage.idl
    Modules/webxr/XRTargetRayMode.idl
    Modules/webxr/XRTextureType.idl
    Modules/webxr/XRTransientInputHitTestOptionsInit.idl
    Modules/webxr/XRVisibilityState.idl
    Modules/webxr/XRWebGLBinding.idl
    Modules/webxr/XRWebGLLayerInit.idl
    Modules/webxr/XRWebGLSubImage.idl
)

list(APPEND WebCore_NON_SVG_IDL_FILES
    Modules/ShapeDetection/BarcodeDetector.idl
    Modules/ShapeDetection/BarcodeDetectorOptions.idl
    Modules/ShapeDetection/BarcodeFormat.idl
    Modules/ShapeDetection/DetectedBarcode.idl
    Modules/ShapeDetection/DetectedFace.idl
    Modules/ShapeDetection/DetectedText.idl
    Modules/ShapeDetection/FaceDetector.idl
    Modules/ShapeDetection/FaceDetectorOptions.idl
    Modules/ShapeDetection/Landmark.idl
    Modules/ShapeDetection/LandmarkType.idl
    Modules/ShapeDetection/Point2D.idl
    Modules/ShapeDetection/TextDetector.idl

    Modules/WebGPU/GPU.idl
    Modules/WebGPU/GPUAdapter.idl
    Modules/WebGPU/GPUAdapterInfo.idl
    Modules/WebGPU/GPUAddressMode.idl
    Modules/WebGPU/GPUAutoLayoutMode.idl
    Modules/WebGPU/GPUBindGroup.idl
    Modules/WebGPU/GPUBindGroupDescriptor.idl
    Modules/WebGPU/GPUBindGroupEntry.idl
    Modules/WebGPU/GPUBindGroupLayout.idl
    Modules/WebGPU/GPUBindGroupLayoutDescriptor.idl
    Modules/WebGPU/GPUBindGroupLayoutEntry.idl
    Modules/WebGPU/GPUBlendComponent.idl
    Modules/WebGPU/GPUBlendFactor.idl
    Modules/WebGPU/GPUBlendOperation.idl
    Modules/WebGPU/GPUBlendState.idl
    Modules/WebGPU/GPUBuffer.idl
    Modules/WebGPU/GPUBufferBinding.idl
    Modules/WebGPU/GPUBufferBindingLayout.idl
    Modules/WebGPU/GPUBufferBindingType.idl
    Modules/WebGPU/GPUBufferDescriptor.idl
    Modules/WebGPU/GPUBufferMapState.idl
    Modules/WebGPU/GPUBufferUsage.idl
    Modules/WebGPU/GPUCanvasAlphaMode.idl
    Modules/WebGPU/GPUCanvasConfiguration.idl
    Modules/WebGPU/GPUCanvasToneMapping.idl
    Modules/WebGPU/GPUCanvasToneMappingMode.idl
    Modules/WebGPU/GPUColorDict.idl
    Modules/WebGPU/GPUColorTargetState.idl
    Modules/WebGPU/GPUColorWrite.idl
    Modules/WebGPU/GPUCommandBuffer.idl
    Modules/WebGPU/GPUCommandBufferDescriptor.idl
    Modules/WebGPU/GPUCommandEncoder.idl
    Modules/WebGPU/GPUCommandEncoderDescriptor.idl
    Modules/WebGPU/GPUCompareFunction.idl
    Modules/WebGPU/GPUCompilationInfo.idl
    Modules/WebGPU/GPUCompilationMessage.idl
    Modules/WebGPU/GPUCompilationMessageType.idl
    Modules/WebGPU/GPUComputePassDescriptor.idl
    Modules/WebGPU/GPUComputePassEncoder.idl
    Modules/WebGPU/GPUComputePassTimestampWrites.idl
    Modules/WebGPU/GPUComputePipeline.idl
    Modules/WebGPU/GPUComputePipelineDescriptor.idl
    Modules/WebGPU/GPUCullMode.idl
    Modules/WebGPU/GPUDepthStencilState.idl
    Modules/WebGPU/GPUDevice.idl
    Modules/WebGPU/GPUDeviceDescriptor.idl
    Modules/WebGPU/GPUDeviceLostInfo.idl
    Modules/WebGPU/GPUDeviceLostReason.idl
    Modules/WebGPU/GPUDrawElementImageDestination.idl
    Modules/WebGPU/GPUDrawElementImageSource.idl
    Modules/WebGPU/GPUError.idl
    Modules/WebGPU/GPUErrorFilter.idl
    Modules/WebGPU/GPUExtent3DDict.idl
    Modules/WebGPU/GPUExternalTexture.idl
    Modules/WebGPU/GPUExternalTextureBindingLayout.idl
    Modules/WebGPU/GPUExternalTextureDescriptor.idl
    Modules/WebGPU/GPUFeatureName.idl
    Modules/WebGPU/GPUFilterMode.idl
    Modules/WebGPU/GPUFragmentState.idl
    Modules/WebGPU/GPUFrontFace.idl
    Modules/WebGPU/GPUImageCopyBuffer.idl
    Modules/WebGPU/GPUImageCopyExternalImage.idl
    Modules/WebGPU/GPUImageCopyTexture.idl
    Modules/WebGPU/GPUImageCopyTextureTagged.idl
    Modules/WebGPU/GPUImageDataLayout.idl
    Modules/WebGPU/GPUIndexFormat.idl
    Modules/WebGPU/GPUInternalError.idl
    Modules/WebGPU/GPULoadOp.idl
    Modules/WebGPU/GPUMapMode.idl
    Modules/WebGPU/GPUMipmapFilterMode.idl
    Modules/WebGPU/GPUMultisampleState.idl
    Modules/WebGPU/GPUObjectDescriptorBase.idl
    Modules/WebGPU/GPUOrigin2DDict.idl
    Modules/WebGPU/GPUOrigin3DDict.idl
    Modules/WebGPU/GPUOutOfMemoryError.idl
    Modules/WebGPU/GPUPipelineDescriptorBase.idl
    Modules/WebGPU/GPUPipelineError.idl
    Modules/WebGPU/GPUPipelineErrorInit.idl
    Modules/WebGPU/GPUPipelineErrorReason.idl
    Modules/WebGPU/GPUPipelineLayout.idl
    Modules/WebGPU/GPUPipelineLayoutDescriptor.idl
    Modules/WebGPU/GPUPowerPreference.idl
    Modules/WebGPU/GPUPrimitiveState.idl
    Modules/WebGPU/GPUPrimitiveTopology.idl
    Modules/WebGPU/GPUProgrammableStage.idl
    Modules/WebGPU/GPUQuerySet.idl
    Modules/WebGPU/GPUQuerySetDescriptor.idl
    Modules/WebGPU/GPUQueryType.idl
    Modules/WebGPU/GPUQueue.idl
    Modules/WebGPU/GPUQueueDescriptor.idl
    Modules/WebGPU/GPURenderBundle.idl
    Modules/WebGPU/GPURenderBundleDescriptor.idl
    Modules/WebGPU/GPURenderBundleEncoder.idl
    Modules/WebGPU/GPURenderBundleEncoderDescriptor.idl
    Modules/WebGPU/GPURenderPassColorAttachment.idl
    Modules/WebGPU/GPURenderPassDepthStencilAttachment.idl
    Modules/WebGPU/GPURenderPassDescriptor.idl
    Modules/WebGPU/GPURenderPassEncoder.idl
    Modules/WebGPU/GPURenderPassLayout.idl
    Modules/WebGPU/GPURenderPassTimestampWrites.idl
    Modules/WebGPU/GPURenderPipeline.idl
    Modules/WebGPU/GPURenderPipelineDescriptor.idl
    Modules/WebGPU/GPURequestAdapterOptions.idl
    Modules/WebGPU/GPUSampler.idl
    Modules/WebGPU/GPUSamplerBindingLayout.idl
    Modules/WebGPU/GPUSamplerBindingType.idl
    Modules/WebGPU/GPUSamplerDescriptor.idl
    Modules/WebGPU/GPUShaderModule.idl
    Modules/WebGPU/GPUShaderModuleCompilationHint.idl
    Modules/WebGPU/GPUShaderModuleDescriptor.idl
    Modules/WebGPU/GPUShaderStage.idl
    Modules/WebGPU/GPUStencilFaceState.idl
    Modules/WebGPU/GPUStencilOperation.idl
    Modules/WebGPU/GPUStorageTextureAccess.idl
    Modules/WebGPU/GPUStorageTextureBindingLayout.idl
    Modules/WebGPU/GPUStoreOp.idl
    Modules/WebGPU/GPUSupportedFeatures.idl
    Modules/WebGPU/GPUSupportedLimits.idl
    Modules/WebGPU/GPUTexture.idl
    Modules/WebGPU/GPUTextureAspect.idl
    Modules/WebGPU/GPUTextureBindingLayout.idl
    Modules/WebGPU/GPUTextureDescriptor.idl
    Modules/WebGPU/GPUTextureDimension.idl
    Modules/WebGPU/GPUTextureFormat.idl
    Modules/WebGPU/GPUTextureSampleType.idl
    Modules/WebGPU/GPUTextureUsage.idl
    Modules/WebGPU/GPUTextureView.idl
    Modules/WebGPU/GPUTextureViewDescriptor.idl
    Modules/WebGPU/GPUTextureViewDimension.idl
    Modules/WebGPU/GPUUncapturedErrorEvent.idl
    Modules/WebGPU/GPUUncapturedErrorEventInit.idl
    Modules/WebGPU/GPUValidationError.idl
    Modules/WebGPU/GPUVertexAttribute.idl
    Modules/WebGPU/GPUVertexBufferLayout.idl
    Modules/WebGPU/GPUVertexFormat.idl
    Modules/WebGPU/GPUVertexState.idl
    Modules/WebGPU/GPUVertexStepMode.idl
    Modules/WebGPU/WGSLLanguageFeatures.idl
)

set(WebCore_SUPPLEMENTAL_IDL_FILES
    Modules/WebGPU/GPUCommandsMixin.idl
    Modules/WebGPU/GPUDebugCommandsMixin.idl
    Modules/WebGPU/GPUDeviceError.idl
    Modules/WebGPU/GPUDeviceLost.idl
    Modules/WebGPU/GPUDeviceUncapturedError.idl
    Modules/WebGPU/GPUObjectBase.idl
    Modules/WebGPU/GPUPipelineBase.idl
    Modules/WebGPU/GPUProgrammablePassEncoder.idl
    Modules/WebGPU/GPURenderEncoderBase.idl
    Modules/WebGPU/NavigatorGPU.idl

    Modules/async-clipboard/Navigator+Clipboard.idl

    Modules/audiosession/Navigator+AudioSession.idl

    Modules/badge/NavigatorBadge.idl

    Modules/beacon/Navigator+Beacon.idl

    Modules/cache/WindowOrWorkerGlobalScope+Caches.idl

    Modules/contact-picker/Navigator+Contacts.idl

    Modules/cookie-store/DOMWindow+CookieStore.idl

    Modules/credentialmanagement/Navigator+Credentials.idl

    Modules/documentpip/DOMWindow+DocumentPictureInPicture.idl

    Modules/encryptedmedia/Navigator+EME.idl

    Modules/entriesapi/HTMLInputElement+EntriesAPI.idl

    Modules/fetch/FetchBody.idl
    Modules/fetch/WindowOrWorkerGlobalScope+Fetch.idl

    Modules/filesystem/StorageManager+FileSystem.idl

    Modules/gamepad/Navigator+Gamepad.idl
    Modules/gamepad/WindowEventHandlers+Gamepad.idl

    Modules/geolocation/Navigator+Geolocation.idl

    Modules/indexeddb/WindowOrWorkerGlobalScope+IndexedDatabase.idl

    Modules/mediacapabilities/Navigator+MediaCapabilities.idl
    Modules/mediacapabilities/WorkerNavigator+MediaCapabilities.idl

    Modules/mediacontrols/DOMWindow+MediaControls.idl

    Modules/mediasession/MediaMetadataPlaylistMixin.idl
    Modules/mediasession/MediaSessionCoordinatorMixin.idl
    Modules/mediasession/MediaSessionPlaylistMixin.idl
    Modules/mediasession/Navigator+MediaSession.idl

    Modules/mediasource/AudioTrack+MediaSource.idl
    Modules/mediasource/DOMURL+MediaSource.idl
    Modules/mediasource/TextTrack+MediaSource.idl
    Modules/mediasource/VideoTrack+MediaSource.idl

    Modules/mediastream/Navigator+MediaDevices.idl
    Modules/mediastream/RTCRtpReceiver+Transform.idl
    Modules/mediastream/RTCRtpScriptTransformProvider.idl
    Modules/mediastream/RTCRtpSender+Transform.idl

    Modules/permissions/Navigator+Permissions.idl
    Modules/permissions/WorkerNavigator+Permissions.idl

    Modules/pictureinpicture/Document+PictureInPicture.idl
    Modules/pictureinpicture/DocumentOrShadowRoot+PictureInPicture.idl
    Modules/pictureinpicture/HTMLVideoElement+PictureInPicture.idl

    Modules/push-api/ServiceWorkerGlobalScope+PushAPI.idl
    Modules/push-api/ServiceWorkerRegistration+PushAPI.idl
    Modules/push-api/WindowPush.idl

    Modules/remoteplayback/HTMLMediaElement+RemotePlayback.idl

    Modules/screen-wake-lock/Navigator+ScreenWakeLock.idl

    Modules/speech/DOMWindow+SpeechSynthesis.idl

    Modules/streams/GenericTransformStream.idl

    Modules/web-locks/NavigatorLocks.idl

    Modules/webdatabase/DOMWindow+WebDatabase.idl

    Modules/webdriver/Navigator+WebDriver.idl

    Modules/webxr/Navigator+WebXR.idl
    Modules/webxr/WebXRFrame+HandInput.idl
    Modules/webxr/WebXRFrame+HitTest.idl
    Modules/webxr/WebXRFrame+PlaneDetection.idl
    Modules/webxr/WebXRInputSource+Gamepad.idl
    Modules/webxr/WebXRInputSource+HandInput.idl
    Modules/webxr/WebXRRenderState+Layers.idl
    Modules/webxr/WebXRSession+AR.idl
    Modules/webxr/WebXRSession+HitTest.idl
    Modules/webxr/WebXRSession+PlaneDetection.idl
    Modules/webxr/WebXRSession+Layers.idl

    accessibility/AccessibilityRole.idl
    accessibility/AriaAttributes.idl

    animation/Animatable.idl
    animation/AnimationFrameProvider.idl
    animation/Document+WebAnimations.idl
    animation/DocumentOrShadowRoot+WebAnimations.idl
    animation/GlobalEventHandlers+CSSAnimations.idl
    animation/GlobalEventHandlers+CSSTransitions.idl

    css/CSSStyleRule+Typedom.idl
    css/DOMCSSNamespace+CSSNumericFactory.idl
    css/DOMCSSNamespace+CSSPainting.idl
    css/DOMCSSNamespace+CSSPropertiesandValues.idl
    css/ElementCSSInlineStyle+Typedom.idl
    css/ElementCSSInlineStyle.idl
    css/FontFaceSource.idl
    css/LinkStyle.idl

    dom/ChildNode.idl
    dom/Document+CSSOMView.idl
    dom/Document+CaretPositionFromPoint.idl
    dom/Document+Fullscreen.idl
    dom/Document+HTML.idl
    dom/Document+HTMLObsolete.idl
    dom/Document+Immersive.idl
    dom/Document+PageVisibility.idl
    dom/Document+PointerLock.idl
    dom/Document+Selection.idl
    dom/Document+StorageAccess.idl
    dom/Document+Touch.idl
    dom/Document+UndoMananger.idl
    dom/Document+ViewTransition.idl
    dom/DocumentAndElementEventHandlers.idl
    dom/DocumentOrShadowRoot+CSSOM.idl
    dom/DocumentOrShadowRoot+Fullscreen.idl
    dom/DocumentOrShadowRoot+PointerLock.idl
    dom/DocumentOrShadowRoot.idl
    dom/Element+CSSOMView.idl
    dom/Element+DOMParsing.idl
    dom/Element+Fullscreen.idl
    dom/Element+PointerEvents.idl
    dom/Element+PointerLock.idl
    dom/Element+Typedom.idl
    dom/Element+VolumetricScene.idl
    dom/ElementContentEditable.idl
    dom/EventTarget+Observable.idl
    dom/GlobalEventHandlers+PointerEvents.idl
    dom/GlobalEventHandlers+Selection.idl
    dom/GlobalEventHandlers.idl
    dom/InnerHTML.idl
    dom/NavigatorMaxTouchPoints.idl
    dom/NonDocumentTypeChildNode.idl
    dom/NonElementParentNode.idl
    dom/ParentNode.idl
    dom/Range+CSSOMView.idl
    dom/Range+DOMParsing.idl
    dom/Slotable.idl
    dom/ViewTransition+Types.idl
    dom/WindowOrWorkerGlobalScope+Scheduler.idl
    dom/WindowOrWorkerGlobalScope+TrustedTypes.idl

    html/HTMLBodyElement+Compat.idl
    html/HTMLElement+CSSOMView.idl
    html/HTMLHyperlinkElementUtils.idl
    html/HTMLImageElement+CSSOMView.idl
    html/HTMLMediaElement+AudioOutput.idl
    html/HTMLOrSVGOrMathMLElement.idl
    html/HTMLVideoElement+CaptionDisplaySettings.idl
    html/HTMLVideoElement+RequestVideoFrameCallback.idl
    html/HyperlinkElementUtils.idl
    html/PopoverInvokerElement.idl

    html/canvas/CanvasCompositing.idl
    html/canvas/CanvasDrawElementImage.idl
    html/canvas/CanvasDrawElementImageOptions.idl
    html/canvas/CanvasDrawImage.idl
    html/canvas/CanvasDrawPath.idl
    html/canvas/CanvasFillStrokeStyles.idl
    html/canvas/CanvasFilters.idl
    html/canvas/CanvasImageData.idl
    html/canvas/CanvasImageSmoothing.idl
    html/canvas/CanvasLayers.idl
    html/canvas/CanvasPath.idl
    html/canvas/CanvasPathDrawingStyles.idl
    html/canvas/CanvasRect.idl
    html/canvas/CanvasSettings.idl
    html/canvas/CanvasShadowStyles.idl
    html/canvas/CanvasState.idl
    html/canvas/CanvasText.idl
    html/canvas/CanvasTextDrawingStyles.idl
    html/canvas/CanvasTextRendering.idl
    html/canvas/CanvasTransform.idl
    html/canvas/CanvasUserInterface.idl
    html/canvas/WebGLRenderingContextBase.idl

    page/DOMWindow+CSSOM.idl
    page/DOMWindow+CSSOMView.idl
    page/DOMWindow+Compat.idl
    page/DOMWindow+DeviceMotion.idl
    page/DOMWindow+DeviceOrientation.idl
    page/DOMWindow+RequestIdleCallback.idl
    page/DOMWindow+Selection.idl
    page/DOMWindow+Viewport.idl
    page/DOMWindow+VisualViewport.idl
    page/Navigator+LoginStatus.idl
    page/Navigator+UserActivation.idl
    page/NavigatorCookies.idl
    page/NavigatorGlobalPrivacyControl.idl
    page/NavigatorID.idl
    page/NavigatorLanguage.idl
    page/NavigatorOnLine.idl
    page/NavigatorPlugins.idl
    page/NavigatorServiceWorker.idl
    page/NavigatorShare.idl
    page/NavigatorStorage.idl
    page/NavigatorUA.idl
    page/PaintTimingMixin.idl
    page/Performance+EventCounts.idl
    page/Performance+NavigationTiming.idl
    page/Performance+PerformanceTimeline.idl
    page/Performance+ResourceTiming.idl
    page/Performance+UserTiming.idl
    page/WindowEventHandlers.idl
    page/WindowLocalStorage.idl
    page/WindowOrWorkerGlobalScope+Crypto.idl
    page/WindowOrWorkerGlobalScope+Performance.idl
    page/WindowOrWorkerGlobalScope.idl
    page/WindowSessionStorage.idl

    svg/Document+SVG.idl
    svg/SVGFilterPrimitiveStandardAttributes.idl
    svg/SVGFitToViewBox.idl
    svg/SVGTests.idl
    svg/SVGURIReference.idl
    svg/SVGZoomAndPan.idl

    workers/AbstractWorker.idl

    workers/service/background-fetch/ServiceWorkerGlobalScope+BackgroundFetchAPI.idl
    workers/service/background-fetch/ServiceWorkerRegistration+BackgroundFetchAPI.idl

    xml/XPathEvaluatorBase.idl
)

# Apple Internal build uses separate touch events IDLs.
if (USE_APPLE_INTERNAL_SDK)
    list(REMOVE_ITEM WebCore_NON_SVG_IDL_FILES
        dom/Touch.idl
        dom/TouchEvent.idl
        dom/TouchList.idl
    )
    list(REMOVE_ITEM WebCore_SUPPLEMENTAL_IDL_FILES
        dom/Document+Touch.idl
    )
    list(APPEND WebCore_NON_SVG_IDL_FILES
        ${WebKitAdditions_HEADERS_DIR}/GestureEvent.idl
        ${WebKitAdditions_HEADERS_DIR}/Touch.idl
        ${WebKitAdditions_HEADERS_DIR}/TouchEvent.idl
        ${WebKitAdditions_HEADERS_DIR}/TouchList.idl
    )
    list(APPEND WebCore_SUPPLEMENTAL_IDL_FILES
        ${WebKitAdditions_FRAMEWORK_HEADERS_DIR}/WebKitAdditions/DocumentTouch.idl
    )
    set(WebCore_UNIFIED_SOURCE_EXCLUDES
        dom/DocumentTouch.cpp
        dom/Touch.cpp
        dom/TouchEvent.cpp
        dom/TouchList.cpp
    )
endif ()

set(WebCore_IDL_FILES
    ${WebCore_NON_SVG_IDL_FILES}
    ${WebCore_SVG_IDL_FILES}
)

set(WebCore_CSS_PROPERTY_NAMES
    ${WEBCORE_DIR}/css/CSSProperties.json
)

set(WebCore_CSS_VALUE_KEYWORDS
    ${WEBCORE_DIR}/css/CSSValueKeywords.in
)

set(WebCore_CSS_PSEUDO_SELECTORS
    ${WEBCORE_DIR}/css/CSSPseudoSelectors.json
)

set(WebCore_USER_AGENT_STYLE_SHEETS
    ${WEBCORE_DIR}/css/counterStyles.css
    ${WEBCORE_DIR}/css/fullscreen.css
    ${WEBCORE_DIR}/css/horizontalFormControls.css
    ${WEBCORE_DIR}/css/html.css
    ${WEBCORE_DIR}/css/htmlSwitchControl.css
    ${WEBCORE_DIR}/css/mathml.css
    ${WEBCORE_DIR}/css/mathmlCoreExtras.css
    ${WEBCORE_DIR}/css/mathmlCoreMathvariant.css
    ${WEBCORE_DIR}/css/mathmlFontSizeMath.css
    ${WEBCORE_DIR}/css/mathmlLegacyFontSizeMath.css
    ${WEBCORE_DIR}/css/popover.css
    ${WEBCORE_DIR}/css/quirks.css
    ${WEBCORE_DIR}/css/selectMultipleAndListBox.css
    ${WEBCORE_DIR}/css/svg.css
    ${WEBCORE_DIR}/css/viewTransitions.css
    ${WEBCORE_DIR}/html/shadow/attachmentElementInlineProgressShadow.css
    ${WEBCORE_DIR}/html/shadow/attachmentElementShadow.css
    ${WEBCORE_DIR}/html/shadow/detailsElementShadow.css
    ${WEBCORE_DIR}/html/shadow/imageOverlay.css
    ${WEBCORE_DIR}/html/shadow/meterElementShadow.css
    ${WEBCORE_DIR}/html/shadow/spatialImageControls.css
)

set(WebCore_LIBRARIES
    ICU::uc
    LibXml2::LibXml2
    SQLite3::SQLite3
    ZLIB::ZLIB
)
set(WebCore_FRAMEWORKS
    JavaScriptCore
    PAL
    WTF
    bmalloc
)
if (USE_APPLE_INTERNAL_SDK)
    list(APPEND WebCore_FRAMEWORKS WebKitAdditions)
    list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES ${WebKitAdditions_HEADERS_DIR})
endif ()

if (ENABLE_XSLT)
    list(APPEND WebCore_LIBRARIES LibXslt::LibXslt)
endif ()

if (UNIX AND NOT APPLE)
    check_function_exists(shm_open SHM_OPEN_EXISTS)
    if (NOT SHM_OPEN_EXISTS)
        set(CMAKE_REQUIRED_LIBRARIES rt)
        check_function_exists(shm_open SHM_OPEN_REQUIRES_LIBRT)
        if (SHM_OPEN_REQUIRES_LIBRT)
            list(APPEND WebCore_PRIVATE_LIBRARIES rt)
        endif ()
        unset(CMAKE_REQUIRED_LIBRARIES)
    endif ()
endif ()

# For platforms that want to use system-provided OpenGL (ES) / EGL headers,
# these include directories, libraries or definitions need to be
# added before the ANGLE directories.
if (USE_ANGLE_EGL)
    list(APPEND WebCore_LIBRARIES
        ANGLE::EGL
        ANGLE::GLES
    )
elseif (USE_LIBEPOXY)
    list(APPEND WebCore_LIBRARIES Epoxy::Epoxy)
else ()
    list(APPEND WebCore_LIBRARIES OpenGL::GLES)

    list(APPEND WebCore_SYSTEM_INCLUDE_DIRECTORIES
        ${EGL_INCLUDE_DIRS}
    )
    list(APPEND WebCore_LIBRARIES
        ${EGL_LIBRARIES}
    )
    add_definitions(${EGL_DEFINITIONS})
endif ()

set(WebCoreTestSupport_FRAMEWORKS ${WebCore_FRAMEWORKS})
set(WebCoreTestSupport_DEPENDENCIES WebCoreTestSupportBindings)
set(WebCoreTestSupport_PRIVATE_HEADERS
    testing/TestPage.h

    testing/js/WebCoreTestSupport.h
)

if (ENABLE_LEGACY_ENCRYPTED_MEDIA)
    list(APPEND WebCore_SOURCES
        Modules/encryptedmedia/legacy/LegacyCDM.cpp
        Modules/encryptedmedia/legacy/LegacyCDMPrivateClearKey.cpp
        Modules/encryptedmedia/legacy/LegacyCDMPrivateMediaPlayer.cpp
        Modules/encryptedmedia/legacy/LegacyCDMSessionClearKey.cpp

        Modules/encryptedmedia/legacy/WebKitMediaKeyMessageEvent.cpp
        Modules/encryptedmedia/legacy/WebKitMediaKeyNeededEvent.cpp
        Modules/encryptedmedia/legacy/WebKitMediaKeySession.cpp
        Modules/encryptedmedia/legacy/WebKitMediaKeys.cpp
    )
    list(APPEND WebCoreTestSupport_SOURCES
        testing/LegacyMockCDM.cpp
    )
endif ()

list(APPEND WebCore_IDL_FILES
    Modules/encryptedmedia/legacy/WebKitMediaKeyMessageEvent.idl
    Modules/encryptedmedia/legacy/WebKitMediaKeyNeededEvent.idl
    Modules/encryptedmedia/legacy/WebKitMediaKeySession.idl
    Modules/encryptedmedia/legacy/WebKitMediaKeys.idl

    html/WebKitMediaKeyError.idl
)

if (ENABLE_ENCRYPTED_MEDIA)
    list(APPEND WebCore_SOURCES
        Modules/encryptedmedia/CDM.cpp
        Modules/encryptedmedia/InitDataRegistry.cpp
        Modules/encryptedmedia/MediaKeyMessageEvent.cpp
        Modules/encryptedmedia/MediaKeySession.cpp
        Modules/encryptedmedia/MediaKeyStatusMap.cpp
        Modules/encryptedmedia/MediaKeySystemAccess.cpp
        Modules/encryptedmedia/MediaKeySystemController.cpp
        Modules/encryptedmedia/MediaKeySystemRequest.cpp
        Modules/encryptedmedia/MediaKeys.cpp
        Modules/encryptedmedia/NavigatorEME.cpp

        html/MediaEncryptedEvent.cpp
    )

    list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES
        "${WEBCORE_DIR}/platform/encryptedmedia/clearkey"
    )
endif ()

list(APPEND WebCore_CSS_VALUE_KEYWORDS
    ${WEBCORE_DIR}/css/SVGCSSValueKeywords.in
)

if (ENABLE_WEBGL)
    list(APPEND WebCore_SOURCES
        html/canvas/ANGLEInstancedArrays.cpp
        html/canvas/EXTBlendMinMax.cpp
        html/canvas/EXTClipControl.cpp
        html/canvas/EXTColorBufferFloat.cpp
        html/canvas/EXTColorBufferHalfFloat.cpp
        html/canvas/EXTConservativeDepth.cpp
        html/canvas/EXTDepthClamp.cpp
        html/canvas/EXTDisjointTimerQuery.cpp
        html/canvas/EXTDisjointTimerQueryWebGL2.cpp
        html/canvas/EXTFloatBlend.cpp
        html/canvas/EXTFragDepth.cpp
        html/canvas/EXTPolygonOffsetClamp.cpp
        html/canvas/EXTRenderSnorm.cpp
        html/canvas/EXTShaderTextureLOD.cpp
        html/canvas/EXTTextureCompressionBPTC.cpp
        html/canvas/EXTTextureCompressionRGTC.cpp
        html/canvas/EXTTextureFilterAnisotropic.cpp
        html/canvas/EXTTextureMirrorClampToEdge.cpp
        html/canvas/EXTTextureNorm16.cpp
        html/canvas/EXTsRGB.cpp
        html/canvas/KHRParallelShaderCompile.cpp
        html/canvas/NVShaderNoperspectiveInterpolation.cpp
        html/canvas/OESDrawBuffersIndexed.cpp
        html/canvas/OESElementIndexUint.cpp
        html/canvas/OESFBORenderMipmap.cpp
        html/canvas/OESSampleVariables.cpp
        html/canvas/OESShaderMultisampleInterpolation.cpp
        html/canvas/OESStandardDerivatives.cpp
        html/canvas/OESTextureFloat.cpp
        html/canvas/OESTextureFloatLinear.cpp
        html/canvas/OESTextureHalfFloat.cpp
        html/canvas/OESTextureHalfFloatLinear.cpp
        html/canvas/OESVertexArrayObject.cpp
        html/canvas/WebGL2RenderingContext.cpp
        html/canvas/WebGLBlendFuncExtended.cpp
        html/canvas/WebGLBuffer.cpp
        html/canvas/WebGLClipCullDistance.cpp
        html/canvas/WebGLColorBufferFloat.cpp
        html/canvas/WebGLCompressedTextureASTC.cpp
        html/canvas/WebGLCompressedTextureETC.cpp
        html/canvas/WebGLCompressedTextureETC1.cpp
        html/canvas/WebGLCompressedTexturePVRTC.cpp
        html/canvas/WebGLCompressedTextureS3TC.cpp
        html/canvas/WebGLCompressedTextureS3TCsRGB.cpp
        html/canvas/WebGLContextEvent.cpp
        html/canvas/WebGLDebugRendererInfo.cpp
        html/canvas/WebGLDebugShaders.cpp
        html/canvas/WebGLDefaultFramebuffer.cpp
        html/canvas/WebGLDepthTexture.cpp
        html/canvas/WebGLDrawBuffers.cpp
        html/canvas/WebGLDrawInstancedBaseVertexBaseInstance.cpp
        html/canvas/WebGLFramebuffer.cpp
        html/canvas/WebGLLoseContext.cpp
        html/canvas/WebGLMultiDraw.cpp
        html/canvas/WebGLMultiDrawInstancedBaseVertexBaseInstance.cpp
        html/canvas/WebGLObject.cpp
        html/canvas/WebGLPolygonMode.cpp
        html/canvas/WebGLProgram.cpp
        html/canvas/WebGLProvokingVertex.cpp
        html/canvas/WebGLQuery.cpp
        html/canvas/WebGLRenderSharedExponent.cpp
        html/canvas/WebGLRenderbuffer.cpp
        html/canvas/WebGLRenderingContext.cpp
        html/canvas/WebGLRenderingContextBase.cpp
        html/canvas/WebGLSampler.cpp
        html/canvas/WebGLShader.cpp
        html/canvas/WebGLShaderPrecisionFormat.cpp
        html/canvas/WebGLStencilTexturing.cpp
        html/canvas/WebGLSync.cpp
        html/canvas/WebGLTexture.cpp
        html/canvas/WebGLTimerQueryEXT.cpp
        html/canvas/WebGLTransformFeedback.cpp
        html/canvas/WebGLUniformLocation.cpp
        html/canvas/WebGLUtilities.cpp
        html/canvas/WebGLVertexArrayObject.cpp
        html/canvas/WebGLVertexArrayObjectBase.cpp
        html/canvas/WebGLVertexArrayObjectOES.cpp
    )
endif ()

list(APPEND WebCore_IDL_FILES
    html/canvas/ANGLEInstancedArrays.idl
    html/canvas/EXTBlendMinMax.idl
    html/canvas/EXTClipControl.idl
    html/canvas/EXTColorBufferFloat.idl
    html/canvas/EXTColorBufferHalfFloat.idl
    html/canvas/EXTConservativeDepth.idl
    html/canvas/EXTDepthClamp.idl
    html/canvas/EXTDisjointTimerQuery.idl
    html/canvas/EXTDisjointTimerQueryWebGL2.idl
    html/canvas/EXTFloatBlend.idl
    html/canvas/EXTFragDepth.idl
    html/canvas/EXTPolygonOffsetClamp.idl
    html/canvas/EXTRenderSnorm.idl
    html/canvas/EXTShaderTextureLOD.idl
    html/canvas/EXTTextureCompressionBPTC.idl
    html/canvas/EXTTextureCompressionRGTC.idl
    html/canvas/EXTTextureFilterAnisotropic.idl
    html/canvas/EXTTextureMirrorClampToEdge.idl
    html/canvas/EXTTextureNorm16.idl
    html/canvas/EXTsRGB.idl
    html/canvas/GPUCanvasContext.idl
    html/canvas/KHRParallelShaderCompile.idl
    html/canvas/NVShaderNoperspectiveInterpolation.idl
    html/canvas/OESDrawBuffersIndexed.idl
    html/canvas/OESElementIndexUint.idl
    html/canvas/OESFBORenderMipmap.idl
    html/canvas/OESSampleVariables.idl
    html/canvas/OESShaderMultisampleInterpolation.idl
    html/canvas/OESStandardDerivatives.idl
    html/canvas/OESTextureFloat.idl
    html/canvas/OESTextureFloatLinear.idl
    html/canvas/OESTextureHalfFloat.idl
    html/canvas/OESTextureHalfFloatLinear.idl
    html/canvas/OESVertexArrayObject.idl
    html/canvas/WebGL2RenderingContext.idl
    html/canvas/WebGLActiveInfo.idl
    html/canvas/WebGLBlendFuncExtended.idl
    html/canvas/WebGLBuffer.idl
    html/canvas/WebGLClipCullDistance.idl
    html/canvas/WebGLColorBufferFloat.idl
    html/canvas/WebGLCompressedTextureASTC.idl
    html/canvas/WebGLCompressedTextureETC.idl
    html/canvas/WebGLCompressedTextureETC1.idl
    html/canvas/WebGLCompressedTexturePVRTC.idl
    html/canvas/WebGLCompressedTextureS3TC.idl
    html/canvas/WebGLCompressedTextureS3TCsRGB.idl
    html/canvas/WebGLContextAttributes.idl
    html/canvas/WebGLContextEvent.idl
    html/canvas/WebGLCopyElementImageConfig.idl
    html/canvas/WebGLDebugRendererInfo.idl
    html/canvas/WebGLDebugShaders.idl
    html/canvas/WebGLDepthTexture.idl
    html/canvas/WebGLDrawBuffers.idl
    html/canvas/WebGLDrawInstancedBaseVertexBaseInstance.idl
    html/canvas/WebGLFramebuffer.idl
    html/canvas/WebGLLoseContext.idl
    html/canvas/WebGLMultiDraw.idl
    html/canvas/WebGLMultiDrawInstancedBaseVertexBaseInstance.idl
    html/canvas/WebGLPolygonMode.idl
    html/canvas/WebGLProgram.idl
    html/canvas/WebGLProvokingVertex.idl
    html/canvas/WebGLQuery.idl
    html/canvas/WebGLRenderSharedExponent.idl
    html/canvas/WebGLRenderbuffer.idl
    html/canvas/WebGLRenderingContext.idl
    html/canvas/WebGLSampler.idl
    html/canvas/WebGLShader.idl
    html/canvas/WebGLShaderPrecisionFormat.idl
    html/canvas/WebGLStencilTexturing.idl
    html/canvas/WebGLSync.idl
    html/canvas/WebGLTexture.idl
    html/canvas/WebGLTimerQueryEXT.idl
    html/canvas/WebGLTransformFeedback.idl
    html/canvas/WebGLUniformLocation.idl
    html/canvas/WebGLVertexArrayObject.idl
    html/canvas/WebGLVertexArrayObjectOES.idl
)

if (ENABLE_WEBGL)
    list(APPEND WebCore_SOURCES
        platform/graphics/FormatConverter.cpp
    )

    list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES
        ${WEBCORE_DIR}/platform/graphics/angle
    )
    list(APPEND WebCore_SOURCES
        platform/graphics/angle/ANGLEUtilities.cpp
        platform/graphics/angle/GraphicsContextGLANGLE.cpp
    )

    list(APPEND WebCore_PRIVATE_LIBRARIES ANGLE::GLES)
elseif (USE_ANGLE_EGL)
    list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES
        ${WEBCORE_DIR}/platform/graphics/angle
        ${WEBCORE_DIR}/platform/graphics/opengl
    )
endif ()

list(APPEND WebCore_IDL_FILES
    page/UserMessageHandler.idl
    page/UserMessageHandlersNamespace.idl
    page/WebKitNamespace.idl
)

if (ENABLE_USER_MESSAGE_HANDLERS)
    list(APPEND WebCore_SOURCES
        page/UserMessageHandler.cpp
        page/UserMessageHandlerDescriptor.cpp
        page/UserMessageHandlersNamespace.cpp
        page/WebKitNamespace.cpp
    )
endif ()

if (USE_BROTLI)
    list(APPEND WebCore_LIBRARIES
        Brotli::dec
        Brotli::enc
    )
endif ()

if (USE_LCMS)
    list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES
        "${WEBCORE_DIR}/platform/graphics/lcms"
    )

    list(APPEND WebCore_PRIVATE_FRAMEWORK_HEADERS
        platform/graphics/lcms/LCMSUniquePtr.h
    )

    list(APPEND WebCore_LIBRARIES LCMS2::LCMS2)
endif ()

if (USE_WOFF2)
    list(APPEND WebCore_LIBRARIES WOFF2::dec)
endif ()

if (USE_XDGMIME)
    list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES "${THIRDPARTY_DIR}/xdgmime/src")
    list(APPEND WebCore_LIBRARIES xdgmime)
endif ()

if (USE_LIBWEBRTC)
    add_definitions(-DWEBRTC_ALLOW_DEPRECATED_NAMESPACES)
    list(APPEND WebCore_SYSTEM_INCLUDE_DIRECTORIES
        "${THIRDPARTY_DIR}/libwebrtc/Source"
        "${THIRDPARTY_DIR}/libwebrtc/Source/webrtc"
        "${THIRDPARTY_DIR}/libwebrtc/Source/third_party/libvpx/source/libvpx"
        "${THIRDPARTY_DIR}/libwebrtc/Source/third_party/abseil-cpp"
    )
    list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES
        "${WEBCORE_DIR}/Modules/mediastream/libwebrtc"
        "${WEBCORE_DIR}/platform/libwebrtc"
        "${WEBCORE_DIR}/platform/mediastream/libwebrtc"
    )
    if (NOT APPLE)
        list(APPEND WebCore_LIBRARIES webrtc)
    endif ()
    list(APPEND WebCore_UNIFIED_SOURCE_LIST_FILES
        "platform/SourcesLibWebRTC.txt"
    )
endif ()

set(WebCoreTestSupport_PRIVATE_INCLUDE_DIRECTORIES
    "${WEBCORE_DIR}/platform/mock"
    "${WEBCORE_DIR}/testing"
    "${WEBCORE_DIR}/testing/js"
    "${WebCore_DERIVED_SOURCES_DIR}"
)

set(WebCoreTestSupport_IDL_INCLUDES
    testing
)

set(WebCoreTestSupport_IDL_FILES
    testing/InternalSettings.idl
    testing/Internals.idl
    testing/InternalsMapLike.idl
    testing/InternalsSetLike.idl
    testing/MallocStatistics.idl
    testing/MemoryInfo.idl
    testing/MockCDMFactory.idl
    testing/MockCaptionDisplaySettingsClientCallback.idl
    testing/MockContentFilterSettings.idl
    testing/MockMediaDeviceRoute.idl
    testing/MockMediaDeviceRouteController.idl
    testing/MockMediaDeviceRouteURLCallback.idl
    testing/MockPageOverlay.idl
    testing/MockPhoneNumberPossessionConfiguration.idl
    testing/MockWebAuthenticationConfiguration.idl
    testing/RequestedGPU.idl
    testing/ServiceWorkerInternals.idl
    testing/SimulatedWebGLContextEvent.idl
    testing/TypeConversions.idl
    testing/WorkerInternals.idl
)

list(APPEND WebCoreTestSupport_SOURCES
    bindings/js/JSMallocStatisticsCustom.cpp
    testing/EventTargetForTesting.cpp
    testing/InternalSettings.cpp
    testing/Internals.cpp
    testing/InternalsMapLike.cpp
    testing/InternalsSetLike.cpp
    testing/MockCDMFactory.cpp
    testing/MockCaptionDisplaySettingsClientCallback.cpp
    testing/MockGamepad.cpp
    testing/MockGamepadProvider.cpp
    testing/MockLibWebRTCPeerConnection.cpp
    testing/MockPageOverlay.cpp
    testing/MockPageOverlayClient.cpp
    testing/ServiceWorkerInternals.cpp
    testing/TestPage.cpp
    testing/WorkerInternals.cpp
    testing/js/WebCoreTestSupport.cpp
)

if (ENABLE_WEBXR)
    list(APPEND WebCoreTestSupport_IDL_FILES
        testing/FakeXRAnchorCreationCallback.idl
        testing/FakeXRAnchorCreationParameters.idl
        testing/FakeXRBoundsPoint.idl
        testing/FakeXRButtonStateInit.idl
        testing/FakeXRJointStateInit.idl
        testing/FakeXRInputSourceInit.idl
        testing/FakeXRRigidTransformInit.idl
        testing/FakeXRViewInit.idl
        testing/FakeXRWorldInit.idl
        testing/WebFakeXRAnchorController.idl
        testing/WebFakeXRDevice.idl
        testing/WebFakeXRInputController.idl
        testing/WebXRTest.idl
        testing/XRSimulateUserActivationFunction.idl
    )
    list(APPEND WebCoreTestSupport_SOURCES
        testing/WebFakeXRAnchorController.cpp
        testing/WebFakeXRDevice.cpp
        testing/WebFakeXRInputController.cpp
        testing/WebXRTest.cpp
    )
endif ()

# The style sheets below are concatenated into one sheet that every media element shares through
# the style sheet contents cache. Do not use CSS nesting in them: one nested rule makes the whole
# sheet uncacheable, and each media element would parse its own copy.
set(MODERN_MEDIA_CONTROLS_STYLE_SHEETS
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/activity-indicator.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/airplay-button.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/background-tint.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/button.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/buttons-container.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/controls-bar.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/inline-media-controls.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/ios-inline-media-controls.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/macos-fullscreen-media-controls.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/macos-inline-media-controls.css"
)

if (USE_THEME_ADWAITA)
    list(APPEND MODERN_MEDIA_CONTROLS_STYLE_SHEETS
        "${WEBCORE_DIR}/Modules/modern-media-controls/controls/adwaita-inline-media-controls.css"
        "${WEBCORE_DIR}/Modules/modern-media-controls/controls/adwaita-fullscreen-media-controls.css"
    )
endif ()

list(APPEND MODERN_MEDIA_CONTROLS_STYLE_SHEETS
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/media-controls.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/media-document.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/metadata-container.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/placard.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/slider-base.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/slider.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/status-label.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/text-tracks.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/time-control.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/time-label.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/tvos-media-controls.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/vision-media-controls.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/vision-slider.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/watchos-activity-indicator.css"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/watchos-media-controls.css"
)

if (USE_THEME_ADWAITA)
    list(APPEND MODERN_MEDIA_CONTROLS_STYLE_SHEETS
        "${WEBCORE_DIR}/Modules/modern-media-controls/controls/adwaita-overrides.css"
    )
endif ()

add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/ModernMediaControls.css
    DEPENDS ${MODERN_MEDIA_CONTROLS_STYLE_SHEETS}
    COMMAND ${CMAKE_COMMAND} -E cat ${MODERN_MEDIA_CONTROLS_STYLE_SHEETS} > ${WebCore_DERIVED_SOURCES_DIR}/ModernMediaControls.css
    VERBATIM)

set(MODERN_MEDIA_CONTROLS_SCRIPTS
    "${WEBCORE_DIR}/Modules/modern-media-controls/main.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/gesture-recognizers/gesture-recognizer.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/gesture-recognizers/tap.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/gesture-recognizers/pinch.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/scheduler.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/layout-traits.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/layout-node.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/layout-item.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/icon-service.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/background-tint.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/time-control.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/time-label.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/slider-base.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/slider.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/play-pause-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/skip-back-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/skip-forward-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/mute-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/airplay-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/pip-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/tracks-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/fullscreen-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/seek-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/rewind-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/forward-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/overflow-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/close-button.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/buttons-container.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/status-label.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/controls-bar.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/auto-hide-controller.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/media-controls.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/background-click-delegate-notifier.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/inline-media-controls.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/ios-inline-media-controls.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/ios-layout-traits.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/macos-inline-media-controls.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/macos-fullscreen-media-controls.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/macos-layout-traits.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/metadata-container.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/placard.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/airplay-placard.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/invalid-placard.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/pip-placard.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/fullscreen-placard.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/tvos-layout-traits.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/tvos-media-controls.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/vision-slider.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/vision-volume-container.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/vision-media-controls.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/vision-layout-traits.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/watchos-activity-indicator.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/watchos-media-controls.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/controls/watchos-layout-traits.js"
)

if (USE_THEME_ADWAITA)
    list(APPEND MODERN_MEDIA_CONTROLS_SCRIPTS
        "${WEBCORE_DIR}/Modules/modern-media-controls/controls/adwaita-inline-media-controls.js"
        "${WEBCORE_DIR}/Modules/modern-media-controls/controls/adwaita-fullscreen-media-controls.js"
        "${WEBCORE_DIR}/Modules/modern-media-controls/controls/adwaita-layout-traits.js"
    )
endif ()

list(APPEND MODERN_MEDIA_CONTROLS_SCRIPTS
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/media-controller-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/airplay-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/audio-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/close-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/controls-visibility-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/fullscreen-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/metadata-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/mute-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/overflow-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/pip-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/placard-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/playback-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/scrubbing-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/seek-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/seek-backward-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/seek-forward-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/skip-back-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/skip-forward-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/spatial-video-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/start-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/status-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/time-control-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/tracks-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/volume-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/media-document-controller.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/watchos-media-controls-support.js"
    "${WEBCORE_DIR}/Modules/modern-media-controls/media/media-controller.js"
)

add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/ModernMediaControls.js
    DEPENDS ${MODERN_MEDIA_CONTROLS_SCRIPTS}
    COMMAND ${CMAKE_COMMAND} -E cat ${MODERN_MEDIA_CONTROLS_SCRIPTS} > ${WebCore_DERIVED_SOURCES_DIR}/ModernMediaControls.js
    VERBATIM)

add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/QuirkTable.jsonl
    MAIN_DEPENDENCY ${WEBCORE_DIR}/page/QuirkTable.json
    DEPENDS ${WEBCORE_DIR}/Scripts/generate-quirk-table-jsonl.py
    COMMAND ${PYTHON_EXECUTABLE} ${WEBCORE_DIR}/Scripts/generate-quirk-table-jsonl.py ${WEBCORE_DIR}/page/QuirkTable.json -o ${WebCore_DERIVED_SOURCES_DIR}/QuirkTable.jsonl
    VERBATIM)
add_custom_target(WebCore_GenerateQuirkTable DEPENDS ${WebCore_DERIVED_SOURCES_DIR}/QuirkTable.jsonl)

# Generate process sync data files
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncData.cpp ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncData.h ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncClient.cpp ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncClient.h ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncData.serialization.in
    MAIN_DEPENDENCY ${WEBCORE_DIR}/page/DocumentSyncData.in
    DEPENDS ${WEBCORE_DIR}/Scripts/generate-process-sync-data.py
    COMMAND ${PYTHON_EXECUTABLE} ${WEBCORE_DIR}/Scripts/generate-process-sync-data.py "Document" ${WEBCORE_DIR}/page/DocumentSyncData.in ${WebCore_DERIVED_SOURCES_DIR}
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncData.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncData.h)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncClient.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncClient.h)

add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncData.cpp ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncData.h ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncClient.cpp ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncClient.h ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncData.serialization.in
    MAIN_DEPENDENCY ${WEBCORE_DIR}/page/FrameTreeSyncData.in
    DEPENDS ${WEBCORE_DIR}/Scripts/generate-process-sync-data.py
    COMMAND ${PYTHON_EXECUTABLE} ${WEBCORE_DIR}/Scripts/generate-process-sync-data.py "FrameTree" ${WEBCORE_DIR}/page/FrameTreeSyncData.in ${WebCore_DERIVED_SOURCES_DIR}
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncData.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncData.h)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncClient.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncClient.h)


# Modules that the bindings generator scripts may use
set(SCRIPTS_RESOLVE_SUPPLEMENTAL
    ${WEBCORE_DIR}/bindings/scripts/IDLParser.pm
)
set(SCRIPTS_BINDINGS
    ${WEBCORE_DIR}/bindings/scripts/CodeGenerator.pm
    ${WEBCORE_DIR}/bindings/scripts/CodeGeneratorJS.pm
    ${WEBCORE_DIR}/bindings/scripts/Hasher.pm
    ${WEBCORE_DIR}/bindings/scripts/IDLParser.pm
    ${WEBCORE_DIR}/bindings/scripts/InFilesParser.pm
    ${WEBCORE_DIR}/bindings/scripts/StaticString.pm
    ${WEBCORE_DIR}/bindings/scripts/preprocessor.pm
)

set(SUPPLEMENTAL_DEPENDENCY_FILE ${WebCore_DERIVED_SOURCES_DIR}/supplemental_dependency.tmp)
set(ISO_SUBSPACES_HEADER_FILE ${WebCore_DERIVED_SOURCES_DIR}/DOMIsoSubspaces.h)
set(CLIENT_ISO_SUBSPACES_HEADER_FILE ${WebCore_DERIVED_SOURCES_DIR}/DOMClientIsoSubspaces.h)
set(CONSTRUCTORS_HEADER_FILE ${WebCore_DERIVED_SOURCES_DIR}/DOMConstructors.h)
set(WINDOW_CONSTRUCTORS_FILE ${WebCore_DERIVED_SOURCES_DIR}/DOMWindowConstructors.idl)
set(WORKERGLOBALSCOPE_CONSTRUCTORS_FILE ${WebCore_DERIVED_SOURCES_DIR}/WorkerGlobalScopeConstructors.idl)
set(DEDICATEDWORKERGLOBALSCOPE_CONSTRUCTORS_FILE ${WebCore_DERIVED_SOURCES_DIR}/DedicatedWorkerGlobalScopeConstructors.idl)
set(SERVICEWORKERGLOBALSCOPE_CONSTRUCTORS_FILE ${WebCore_DERIVED_SOURCES_DIR}/ServiceWorkerGlobalScopeConstructors.idl)
set(SHAREDWORKERGLOBALSCOPE_CONSTRUCTORS_FILE ${WebCore_DERIVED_SOURCES_DIR}/SharedWorkerGlobalScopeConstructors.idl)
set(WORKLETGLOBALSCOPE_CONSTRUCTORS_FILE ${WebCore_DERIVED_SOURCES_DIR}/WorkletGlobalScopeConstructors.idl)
set(PAINTWORKLETGLOBALSCOPE_CONSTRUCTORS_FILE ${WebCore_DERIVED_SOURCES_DIR}/PaintWorkletGlobalScopeConstructors.idl)
set(AUDIOWORKLETGLOBALSCOPE_CONSTRUCTORS_FILE ${WebCore_DERIVED_SOURCES_DIR}/AudioWorkletGlobalScopeConstructors.idl)

set(WebCore_INTERFACE_LIBRARIES WebCore)
if (NOT USE_FRAMEWORK_BUNDLES)
    set(WebCore_INTERFACE_INCLUDE_DIRECTORIES ${WebCore_PRIVATE_FRAMEWORK_HEADERS_DIR})
endif ()

if (NOT APPLE)
    # The WebGPU C++ API header, <WebGPU/WebGPUCpp.h>, which ports without WebGPU.framework copy to
    # a plain include directory. WebCore headers include it, so the users of WebCore need it too.
    list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES ${WebGPU_PRIVATE_FRAMEWORK_HEADERS_DIR})
    list(APPEND WebCore_INTERFACE_INCLUDE_DIRECTORIES ${WebGPU_PRIVATE_FRAMEWORK_HEADERS_DIR})
    list(APPEND WebCore_DEPENDENCIES WebGPU_CopyCppAPIHeaders)
    list(APPEND WebCore_INTERFACE_DEPENDENCIES WebGPU_CopyCppAPIHeaders)
endif ()

set(WebCoreTestSupport_INTERFACE_LIBRARIES WebCoreTestSupport)
set(WebCoreTestSupport_INTERFACE_INCLUDE_DIRECTORIES
    ${WebCore_PRIVATE_FRAMEWORK_HEADERS_DIR}/WebCoreTestSupport
)

if (ENABLE_LAYOUT_TESTS OR ENABLE_API_TESTS)
    set(ENABLE_WEBCORE_TEST_SUPPORT ON)
else ()
    set(ENABLE_WEBCORE_TEST_SUPPORT OFF)
endif ()

WEBKIT_FRAMEWORK_DECLARE(WebCore)
if (ENABLE_WEBCORE_TEST_SUPPORT)
    WEBKIT_LIBRARY_DECLARE(WebCoreTestSupport)
endif ()
WEBKIT_INCLUDE_CONFIG_FILES_IF_EXISTS()
WEBKIT_ADD_TARGET_UNSAFE_BUFFER_WARNINGS(WebCore)
if (ENABLE_WEBCORE_TEST_SUPPORT)
    WEBKIT_ADD_TARGET_UNSAFE_BUFFER_WARNINGS(WebCoreTestSupport)
endif ()

if (ENABLE_MALLOC_HEAP_BREAKDOWN)
    list(APPEND WebCore_LIBRARIES ${MALLOC_HEAP_BREAKDOWN_LIBRARIES})
endif ()

list(APPEND WebCoreTestSupport_LIBRARIES ${WebCore_LIBRARIES})
list(APPEND WebCoreTestSupport_PRIVATE_LIBRARIES ${WebCore_PRIVATE_LIBRARIES})
list(APPEND WebCoreTestSupport_DEPENDENCIES WebCore)

MAKE_HASH_TOOLS(${WEBCORE_DIR}/platform/ColorData)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/ColorData.cpp)

# Generate DOMJITAbstractHeapRepository.h
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/DOMJITAbstractHeapRepository.h
    MAIN_DEPENDENCY ${WEBCORE_DIR}/domjit/DOMJITAbstractHeapRepository.yaml
    DEPENDS ${WEBCORE_DIR}/domjit/generate-abstract-heap.rb
    COMMAND ${Ruby_EXECUTABLE} ${WEBCORE_DIR}/domjit/generate-abstract-heap.rb ${WEBCORE_DIR}/domjit/DOMJITAbstractHeapRepository.yaml ${WebCore_DERIVED_SOURCES_DIR}/DOMJITAbstractHeapRepository.h
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/DOMJITAbstractHeapRepository.h)

# Generate XMLViewerCSS.h
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/XMLViewerCSS.h ${WebCore_DERIVED_SOURCES_DIR}/XMLViewer.min.css
    MAIN_DEPENDENCY ${WEBCORE_DIR}/xml/XMLViewer.css
    DEPENDS ${JavaScriptCore_SCRIPTS_DIR}/xxd.pl ${JavaScriptCore_SCRIPTS_DIR}/cssmin.py
    COMMAND ${PYTHON_EXECUTABLE} ${JavaScriptCore_SCRIPTS_DIR}/cssmin.py < ${WEBCORE_DIR}/xml/XMLViewer.css > ${WebCore_DERIVED_SOURCES_DIR}/XMLViewer.min.css
    COMMAND ${PERL_EXECUTABLE} ${JavaScriptCore_SCRIPTS_DIR}/xxd.pl XMLViewer_css ${WebCore_DERIVED_SOURCES_DIR}/XMLViewer.min.css ${WebCore_DERIVED_SOURCES_DIR}/XMLViewerCSS.h
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/XMLViewerCSS.h)

# Generate XMLViewerJS.h
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/XMLViewerJS.h ${WebCore_DERIVED_SOURCES_DIR}/XMLViewer.min.js
    MAIN_DEPENDENCY ${WEBCORE_DIR}/xml/XMLViewer.js
    DEPENDS ${JavaScriptCore_SCRIPTS_DIR}/xxd.pl ${JavaScriptCore_SCRIPTS_DIR}/jsmin.py
    COMMAND ${PYTHON_EXECUTABLE} ${JavaScriptCore_SCRIPTS_DIR}/jsmin.py < ${WEBCORE_DIR}/xml/XMLViewer.js > ${WebCore_DERIVED_SOURCES_DIR}/XMLViewer.min.js
    COMMAND ${PERL_EXECUTABLE} ${JavaScriptCore_SCRIPTS_DIR}/xxd.pl XMLViewer_js ${WebCore_DERIVED_SOURCES_DIR}/XMLViewer.min.js ${WebCore_DERIVED_SOURCES_DIR}/XMLViewerJS.h
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/XMLViewerJS.h)

# Generate HTML entity table
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/HTMLEntityTable.cpp
    MAIN_DEPENDENCY ${WEBCORE_DIR}/html/parser/HTMLEntityNames.in
    DEPENDS ${WEBCORE_DIR}/html/parser/create-html-entity-table
    COMMAND ${PYTHON_EXECUTABLE} ${WEBCORE_DIR}/html/parser/create-html-entity-table -o ${WebCore_DERIVED_SOURCES_DIR}/HTMLEntityTable.cpp ${WEBCORE_DIR}/html/parser/HTMLEntityNames.in
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/HTMLEntityTable.cpp)

# Generate HTTP header names
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/HTTPHeaderNames.cpp ${WebCore_DERIVED_SOURCES_DIR}/HTTPHeaderNames.gperf ${WebCore_DERIVED_SOURCES_DIR}/HTTPHeaderNames.h ${WebCore_DERIVED_SOURCES_DIR}/HTTPHeaderNames.serialization.in
    MAIN_DEPENDENCY ${WEBCORE_DIR}/platform/network/HTTPHeaderNames.in
    DEPENDS ${WEBCORE_DIR}/platform/network/create-http-header-name-table
    WORKING_DIRECTORY ${WebCore_DERIVED_SOURCES_DIR}
    COMMAND ${PYTHON_EXECUTABLE} ${WEBCORE_DIR}/platform/network/create-http-header-name-table ${WEBCORE_DIR}/platform/network/HTTPHeaderNames.in "${GPERF_EXECUTABLE}"
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/HTTPHeaderNames.cpp)

# Log messages
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/WebCoreLogDefinitions.h ${WebCore_DERIVED_SOURCES_DIR}/WebCoreVirtualLogFunctions.h
    MAIN_DEPENDENCY ${WEBCORE_DIR}/platform/LogMessages.in
    DEPENDS ${WEBCORE_DIR}/Scripts/generate-log-declarations.py
    WORKING_DIRECTORY ${WebCore_DERIVED_SOURCES_DIR}
    COMMAND ${PYTHON_EXECUTABLE} ${WEBCORE_DIR}/Scripts/generate-log-declarations.py ${WEBCORE_DIR}/platform/LogMessages.in ${WebCore_DERIVED_SOURCES_DIR}/WebCoreLogDefinitions.h ${WebCore_DERIVED_SOURCES_DIR}/WebCoreVirtualLogFunctions.h
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/WebCoreLogDefinitions.h)

# The generators never include Platform.h, so pass its feature defines through
# --defines-file.
set(_platform_defines_file_arg)
set(_platform_defines_file_dep)
if (WEBKIT_PLATFORM_FEATURE_DEFINES_FILE)
    set(_platform_defines_file_arg --defines-file "${WEBKIT_PLATFORM_FEATURE_DEFINES_FILE}")
    set(_platform_defines_file_dep "${WEBKIT_PLATFORM_FEATURE_DEFINES_FILE}")
endif ()

# Generate CSS property names
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/CSSProperties.json ${WebCore_DERIVED_SOURCES_DIR}/CSSPropertyInitialValuesGeneratedInlines.h ${WebCore_DERIVED_SOURCES_DIR}/CSSPropertyNames.h ${WebCore_DERIVED_SOURCES_DIR}/CSSPropertyNames.cpp ${WebCore_DERIVED_SOURCES_DIR}/CSSPropertyNames.gperf ${WebCore_DERIVED_SOURCES_DIR}/CSSPropertyParsing.h ${WebCore_DERIVED_SOURCES_DIR}/CSSPropertyParsing.cpp ${WebCore_DERIVED_SOURCES_DIR}/StyleBuilderGenerated.cpp ${WebCore_DERIVED_SOURCES_DIR}/StyleChangedAnimatablePropertiesGenerated.cpp ${WebCore_DERIVED_SOURCES_DIR}/StyleComputedStyleProperties.h ${WebCore_DERIVED_SOURCES_DIR}/StyleComputedStyleProperties.cpp ${WebCore_DERIVED_SOURCES_DIR}/StyleComputedStyleProperties+ConstructionInlines.h ${WebCore_DERIVED_SOURCES_DIR}/StyleComputedStyleProperties+GettersInlines.h ${WebCore_DERIVED_SOURCES_DIR}/StyleComputedStyleProperties+InitialInlines.h ${WebCore_DERIVED_SOURCES_DIR}/StyleComputedStyleProperties+SettersInlines.h ${WebCore_DERIVED_SOURCES_DIR}/StyleExtractorGenerated.cpp ${WebCore_DERIVED_SOURCES_DIR}/StyleInterpolationWrapperMap.h ${WebCore_DERIVED_SOURCES_DIR}/StyleInterpolationWrapperMap.cpp ${WebCore_DERIVED_SOURCES_DIR}/StylePropertyShorthandFunctions.h ${WebCore_DERIVED_SOURCES_DIR}/StylePropertyShorthandFunctions.cpp ${WebCore_DERIVED_SOURCES_DIR}/UsedStyleProperties.h ${WebCore_DERIVED_SOURCES_DIR}/UsedStyleProperties.cpp ${WebCore_DERIVED_SOURCES_DIR}/CSSStyleProperties+PropertyNames.idl
    MAIN_DEPENDENCY ${WEBCORE_DIR}/css/scripts/process-css-properties.py
    DEPENDS ${WebCore_CSS_PROPERTY_NAMES} ${_platform_defines_file_dep}
    WORKING_DIRECTORY ${WebCore_DERIVED_SOURCES_DIR}
    COMMAND ${PERL_EXECUTABLE} -ne "print" ${WebCore_CSS_PROPERTY_NAMES} > ${WebCore_DERIVED_SOURCES_DIR}/CSSProperties.json
    COMMAND ${PYTHON_EXECUTABLE} ${WEBCORE_DIR}/css/scripts/process-css-properties.py --defines "${FEATURE_DEFINES_WITH_SPACE_SEPARATOR} ${CSS_VALUE_PLATFORM_DEFINES}" ${_platform_defines_file_arg} --gperf-executable "${GPERF_EXECUTABLE}"
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/CSSPropertyNames.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/CSSPropertyParsing.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/StyleBuilderGenerated.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/StyleChangedAnimatablePropertiesGenerated.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/StyleComputedStyleProperties.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/StyleExtractorGenerated.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/StyleInterpolationWrapperMap.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/StylePropertyShorthandFunctions.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/UsedStyleProperties.cpp)
list(APPEND WebCore_SUPPLEMENTAL_IDL_FILES ${WebCore_DERIVED_SOURCES_DIR}/CSSStyleProperties+PropertyNames.idl)

# Generate CSS value keywords
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/CSSValueKeywords.in ${WebCore_DERIVED_SOURCES_DIR}/CSSValueKeywords.h ${WebCore_DERIVED_SOURCES_DIR}/CSSValueKeywords.cpp ${WebCore_DERIVED_SOURCES_DIR}/CSSValueKeywords.gperf ${WebCore_DERIVED_SOURCES_DIR}/CSSValueKeywords.serialization.in
    MAIN_DEPENDENCY ${WEBCORE_DIR}/css/scripts/process-css-values.py
    DEPENDS ${WebCore_CSS_VALUE_KEYWORDS} ${_platform_defines_file_dep}
    WORKING_DIRECTORY ${WebCore_DERIVED_SOURCES_DIR}
    COMMAND ${PERL_EXECUTABLE} -ne "print" ${WebCore_CSS_VALUE_KEYWORDS} > ${WebCore_DERIVED_SOURCES_DIR}/CSSValueKeywords.in
    COMMAND ${PYTHON_EXECUTABLE} ${WEBCORE_DIR}/css/scripts/process-css-values.py --defines "${FEATURE_DEFINES_WITH_SPACE_SEPARATOR} ${CSS_VALUE_PLATFORM_DEFINES}" ${_platform_defines_file_arg} --gperf-executable "${GPERF_EXECUTABLE}"
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/CSSValueKeywords.cpp)

# Generate code and maps for CSS pseudo class & element selectors.
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/CSSSelectorEnums.h ${WebCore_DERIVED_SOURCES_DIR}/CSSSelectorInlines.h ${WebCore_DERIVED_SOURCES_DIR}/SelectorPseudoClassAndCompatibilityElementMap.gperf ${WebCore_DERIVED_SOURCES_DIR}/SelectorPseudoClassAndCompatibilityElementMap.cpp ${WebCore_DERIVED_SOURCES_DIR}/SelectorPseudoElementMap.gperf ${WebCore_DERIVED_SOURCES_DIR}/SelectorPseudoElementMap.cpp ${WebCore_DERIVED_SOURCES_DIR}/UserAgentParts.cpp ${WebCore_DERIVED_SOURCES_DIR}/UserAgentParts.h
    MAIN_DEPENDENCY ${WEBCORE_DIR}/css/scripts/process-css-pseudo-selectors.py
    DEPENDS ${WebCore_CSS_PSEUDO_SELECTORS} ${_platform_defines_file_dep}
    WORKING_DIRECTORY ${WebCore_DERIVED_SOURCES_DIR}
    COMMAND ${PERL_EXECUTABLE} -ne "print" ${WebCore_CSS_PSEUDO_SELECTORS} > ${WebCore_DERIVED_SOURCES_DIR}/CSSPseudoSelectors.json
    COMMAND ${PYTHON_EXECUTABLE} ${WEBCORE_DIR}/css/scripts/process-css-pseudo-selectors.py --defines "${FEATURE_DEFINES_WITH_SPACE_SEPARATOR}" ${_platform_defines_file_arg} --gperf-executable "${GPERF_EXECUTABLE}"
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/SelectorPseudoClassAndCompatibilityElementMap.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/SelectorPseudoElementMap.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/UserAgentParts.cpp)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/UserAgentParts.h)

# Generate user agent styles
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/UserAgentStyleSheetsData.cpp ${WebCore_DERIVED_SOURCES_DIR}/UserAgentStyleSheets.h
    MAIN_DEPENDENCY ${WEBCORE_DIR}/css/make-css-file-arrays.pl
    DEPENDS ${WebCore_USER_AGENT_STYLE_SHEETS} ${WEBCORE_DIR}/bindings/scripts/preprocessor.pm ${_platform_defines_file_dep}
    COMMAND ${PERL_EXECUTABLE} ${WEBCORE_DIR}/css/make-css-file-arrays.pl --defines "${FEATURE_DEFINES_WITH_SPACE_SEPARATOR}" ${_platform_defines_file_arg} ${WebCore_DERIVED_SOURCES_DIR}/UserAgentStyleSheets.h ${WebCore_DERIVED_SOURCES_DIR}/UserAgentStyleSheetsData.cpp ${WebCore_USER_AGENT_STYLE_SHEETS}
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/UserAgentStyleSheetsData.cpp)

if (WebCore_USER_AGENT_SCRIPTS)
    # Necessary variables:
    # WebCore_USER_AGENT_SCRIPTS containing the JavaScript sources list
    # WebCore_USER_AGENT_SCRIPTS_DEPENDENCIES containing the source file that will load the scripts to add the proper
    #   dependency and having them built at the right moment

    MAKE_JS_FILE_ARRAYS(
        ${WebCore_DERIVED_SOURCES_DIR}/UserAgentScriptsData.cpp
        ${WebCore_DERIVED_SOURCES_DIR}/UserAgentScripts.h
        WebCore
        WebCore_USER_AGENT_SCRIPTS
        WebCore_USER_AGENT_SCRIPTS_DEPENDENCIES
    )
    list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/UserAgentScriptsData.cpp)
endif ()

set(FEATURE_DEFINES_JAVASCRIPT "LANGUAGE_JAVASCRIPT ${FEATURE_DEFINES_WITH_SPACE_SEPARATOR}")

set(SETTINGS_TEMPLATES
    ${WEBCORE_DIR}/Scripts/SettingsTemplates/InternalSettingsGenerated.cpp.erb
    ${WEBCORE_DIR}/Scripts/SettingsTemplates/InternalSettingsGenerated.idl.erb
    ${WEBCORE_DIR}/Scripts/SettingsTemplates/InternalSettingsGenerated.h.erb
    ${WEBCORE_DIR}/Scripts/SettingsTemplates/RenderTreePageSettings.cpp.erb
    ${WEBCORE_DIR}/Scripts/SettingsTemplates/RenderTreePageSettings.h.erb
    ${WEBCORE_DIR}/Scripts/SettingsTemplates/Settings.cpp.erb
    ${WEBCORE_DIR}/Scripts/SettingsTemplates/Settings.h.erb)
set(WTF_WEB_PREFERENCES ${WTF_SCRIPTS_DIR}/Preferences/UnifiedWebPreferences.yaml ${WEB_PREFERENCES_ADDITIONS})
set_source_files_properties(${WTF_WEB_PREFERENCES} PROPERTIES GENERATED TRUE)
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/Settings.h
       ${WebCore_DERIVED_SOURCES_DIR}/Settings.cpp
       ${WebCore_DERIVED_SOURCES_DIR}/InternalSettingsGenerated.h
       ${WebCore_DERIVED_SOURCES_DIR}/InternalSettingsGenerated.cpp
       ${WebCore_DERIVED_SOURCES_DIR}/InternalSettingsGenerated.idl
       ${WebCore_DERIVED_SOURCES_DIR}/RenderTreePageSettings.h
       ${WebCore_DERIVED_SOURCES_DIR}/RenderTreePageSettings.cpp
    MAIN_DEPENDENCY ${WEBCORE_DIR}/page/Settings.yaml
    DEPENDS ${WEBCORE_DIR}/Scripts/GenerateSettings.rb ${SETTINGS_TEMPLATES} WTF_CopyPreferences ${WTF_WEB_PREFERENCES} ${WEBKITADDITIONS_HEADERS_DEPENDENCIES}
    COMMAND ${Ruby_EXECUTABLE} ${WEBCORE_DIR}/Scripts/GenerateSettings.rb --write-if-changed --outputDir ${WebCore_DERIVED_SOURCES_DIR} --template "$<JOIN:${SETTINGS_TEMPLATES},;--template;>" ${WTF_WEB_PREFERENCES} ${WEBCORE_DIR}/page/Settings.yaml
    COMMAND_EXPAND_LISTS
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/RenderTreePageSettings.h)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/Settings.h)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/Settings.cpp)
list(APPEND WebCoreTestSupport_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/InternalSettingsGenerated.cpp)
list(APPEND WebCoreTestSupport_IDL_FILES ${WebCore_DERIVED_SOURCES_DIR}/InternalSettingsGenerated.idl)

set(QUIRK_BEHAVIORS_TEMPLATES
    ${WEBCORE_DIR}/Scripts/QuirkBehaviorsTemplates/QuirkBehaviorDeclarations.cpp.erb
    ${WEBCORE_DIR}/Scripts/QuirkBehaviorsTemplates/QuirkBehaviorDeclarations.h.erb
    ${WEBCORE_DIR}/Scripts/QuirkBehaviorsTemplates/QuirkBehaviorID.h.erb
    ${WEBCORE_DIR}/Scripts/QuirkBehaviorsTemplates/QuirkBehaviorID.serialization.in.erb
    ${WEBCORE_DIR}/Scripts/QuirkBehaviorsTemplates/QuirksAccessors.cpp.erb
    ${WEBCORE_DIR}/Scripts/QuirkBehaviorsTemplates/QuirksAccessors.h.erb)
add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/QuirkBehaviorDeclarations.cpp
       ${WebCore_DERIVED_SOURCES_DIR}/QuirkBehaviorDeclarations.h
       ${WebCore_DERIVED_SOURCES_DIR}/QuirkBehaviorID.h
       ${WebCore_DERIVED_SOURCES_DIR}/QuirkBehaviorID.serialization.in
       ${WebCore_DERIVED_SOURCES_DIR}/QuirksAccessors.cpp
       ${WebCore_DERIVED_SOURCES_DIR}/QuirksAccessors.h
    MAIN_DEPENDENCY ${WEBCORE_DIR}/page/QuirkBehaviors.yaml
    DEPENDS ${WEBCORE_DIR}/page/QuirkBuildConditions.yaml ${WEBCORE_DIR}/Scripts/GenerateQuirkBehaviors.rb ${QUIRK_BEHAVIORS_TEMPLATES}
    COMMAND ${Ruby_EXECUTABLE} ${WEBCORE_DIR}/Scripts/GenerateQuirkBehaviors.rb --outputDir ${WebCore_DERIVED_SOURCES_DIR} --template "$<JOIN:${QUIRK_BEHAVIORS_TEMPLATES},;--template;>" ${WEBCORE_DIR}/page/QuirkBehaviors.yaml ${WEBCORE_DIR}/page/QuirkBuildConditions.yaml
    COMMAND_EXPAND_LISTS
    VERBATIM)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/QuirkBehaviorDeclarations.h)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/QuirkBehaviorID.h)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/QuirksAccessors.h)

set(WebCore_BINDINGS_PP_INPUT_FILES ${WebCore_IDL_FILES} ${WebCore_SUPPLEMENTAL_IDL_FILES})
if (ENABLE_WEBCORE_TEST_SUPPORT)
    list(APPEND WebCore_BINDINGS_PP_INPUT_FILES ${WebCoreTestSupport_IDL_FILES})
endif ()

GENERATE_BINDINGS(WebCoreBindings
    OUTPUT_SOURCE WebCore_SOURCES
    INPUT_FILES ${WebCore_IDL_FILES}
    SUPPLEMENTAL_IDL_FILES ${WebCore_SUPPLEMENTAL_IDL_FILES}
    PP_INPUT_FILES ${WebCore_BINDINGS_PP_INPUT_FILES}
    BASE_DIR ${WEBCORE_DIR}
    FEATURES ${FEATURE_DEFINES_JAVASCRIPT}
    DESTINATION ${WebCore_DERIVED_SOURCES_DIR}
    GENERATOR JS
    SUPPLEMENTAL_DEPFILE ${SUPPLEMENTAL_DEPENDENCY_FILE}
    INSPECTOR_NATIVE_FUNCTION_PARAMETERS_FILE ${WebCore_DERIVED_SOURCES_DIR}/InspectorNativeFunctionParameters.json
    # Auxiliary translation unit emitted alongside JSDOMWindow.cpp by
    # CodeGeneratorJS.pm to keep JSDOMWindow.cpp's compile time off the build's
    # critical path.
    EXTRA_OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/JSDOMWindowConstructorAttributes.cpp
    PP_EXTRA_OUTPUT
    ${ISO_SUBSPACES_HEADER_FILE} ${CLIENT_ISO_SUBSPACES_HEADER_FILE} ${CONSTRUCTORS_HEADER_FILE} ${WINDOW_CONSTRUCTORS_FILE} ${WORKERGLOBALSCOPE_CONSTRUCTORS_FILE} ${DEDICATEDWORKERGLOBALSCOPE_CONSTRUCTORS_FILE}
    PP_EXTRA_ARGS
        --isoSubspacesHeaderFile ${ISO_SUBSPACES_HEADER_FILE}
        --clientISOSubspacesHeaderFile ${CLIENT_ISO_SUBSPACES_HEADER_FILE}
        --constructorsHeaderFile ${CONSTRUCTORS_HEADER_FILE}
        --windowConstructorsFile ${WINDOW_CONSTRUCTORS_FILE}
        --workerGlobalScopeConstructorsFile ${WORKERGLOBALSCOPE_CONSTRUCTORS_FILE}
        --dedicatedWorkerGlobalScopeConstructorsFile ${DEDICATEDWORKERGLOBALSCOPE_CONSTRUCTORS_FILE}
        --serviceWorkerGlobalScopeConstructorsFile ${SERVICEWORKERGLOBALSCOPE_CONSTRUCTORS_FILE}
        --sharedWorkerGlobalScopeConstructorsFile ${SHAREDWORKERGLOBALSCOPE_CONSTRUCTORS_FILE}
        --workletGlobalScopeConstructorsFile ${WORKLETGLOBALSCOPE_CONSTRUCTORS_FILE}
        --paintWorkletGlobalScopeConstructorsFile ${PAINTWORKLETGLOBALSCOPE_CONSTRUCTORS_FILE}
        --audioWorkletGlobalScopeConstructorsFile ${AUDIOWORKLETGLOBALSCOPE_CONSTRUCTORS_FILE})

list(APPEND WebCore_DEPENDENCIES WebCoreBindings WebCore_CopyPrivateHeaders)

if (ENABLE_WEBINSPECTORUI)
    list(APPEND WebCore_DEPENDENCIES WebInspectorUI)
endif ()

if (ENABLE_WEBCORE_TEST_SUPPORT)
    GENERATE_BINDINGS(WebCoreTestSupportBindings
        OUTPUT_SOURCE WebCoreTestSupport_SOURCES
        INPUT_FILES ${WebCoreTestSupport_IDL_FILES}
        BASE_DIR ${WEBCORE_DIR}
        INCLUDED_FILES ${WebCore_IDL_FILES} ${WebCore_SUPPLEMENTAL_IDL_FILES}
        FEATURES ${FEATURE_DEFINES_JAVASCRIPT}
        DESTINATION ${WebCore_DERIVED_SOURCES_DIR}
        GENERATOR JS)

    # WebCoreTestSupportBindings needs to have a direct or indirect
    # dependency to WebCoreBindings for CMake Visual Studio generator to
    # eliminate duplicated custom commands. Otherwise,
    # GenerateSettings.rb will be triggered in both projects.
    add_dependencies(WebCoreTestSupportBindings WebCoreBindings)
endif ()

# WebCore JS Builtins

set(WebCore_BUILTINS_SOURCES
    ${WEBCORE_DIR}/Modules/compression/CompressionStream.js
    ${WEBCORE_DIR}/Modules/compression/DecompressionStream.js
    ${WEBCORE_DIR}/Modules/streams/ByteLengthQueuingStrategy.js
    ${WEBCORE_DIR}/Modules/streams/CountQueuingStrategy.js
    ${WEBCORE_DIR}/Modules/streams/ReadableStreamDefaultController.js
    ${WEBCORE_DIR}/Modules/streams/ReadableStreamInternals.js
    ${WEBCORE_DIR}/Modules/streams/ReadableStreamDefaultReader.js
    ${WEBCORE_DIR}/Modules/streams/StreamInternals.js
    ${WEBCORE_DIR}/Modules/streams/TransformStreamDefaultController.js
    ${WEBCORE_DIR}/Modules/streams/TransformStreamInternals.js
    ${WEBCORE_DIR}/Modules/streams/WritableStreamDefaultController.js
    ${WEBCORE_DIR}/Modules/streams/WritableStreamInternals.js
    ${WEBCORE_DIR}/dom/TextDecoderStream.js
    ${WEBCORE_DIR}/dom/TextEncoderStream.js
    ${WEBCORE_DIR}/bindings/js/JSDOMBindingInternals.js
    ${WEBCORE_DIR}/inspector/CommandLineAPIModuleSource.js
)

set(BUILTINS_GENERATOR_SCRIPTS
    ${JavaScriptCore_SCRIPTS_DIR}/wkbuiltins.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generator.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_model.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_templates.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_combined_header.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_combined_implementation.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_separate_header.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_separate_implementation.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_wrapper_header.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_wrapper_implementation.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_internals_wrapper_header.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_internals_wrapper_implementation.py
    ${JavaScriptCore_SCRIPTS_DIR}/generate-js-builtins.py
    ${JavaScriptCore_SCRIPTS_DIR}/lazywriter.py
)

foreach (_builtinSource ${WebCore_BUILTINS_SOURCES})
    get_filename_component(_objectName ${_builtinSource} NAME_WE)
    add_custom_command(
        OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/${_objectName}Builtins.cpp
               ${WebCore_DERIVED_SOURCES_DIR}/${_objectName}Builtins.h
        MAIN_DEPENDENCY ${_builtinSource}
        DEPENDS ${BUILTINS_GENERATOR_SCRIPTS}
        COMMAND ${PYTHON_EXECUTABLE} ${JavaScriptCore_SCRIPTS_DIR}/generate-js-builtins.py --framework WebCore --output-directory ${WebCore_DERIVED_SOURCES_DIR} ${_builtinSource}
        VERBATIM)
    list(APPEND WebCore_DERIVED_BUILTIN_HEADERS ${WebCore_DERIVED_SOURCES_DIR}/${_objectName}Builtins.h)
endforeach ()

add_custom_command(
    OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/WebCoreJSBuiltins.cpp
           ${WebCore_DERIVED_SOURCES_DIR}/WebCoreJSBuiltinInternals.cpp
           ${WebCore_DERIVED_SOURCES_DIR}/WebCoreJSBuiltins.h
           ${WebCore_DERIVED_SOURCES_DIR}/WebCoreJSBuiltinInternals.h
    DEPENDS ${BUILTINS_GENERATOR_SCRIPTS} ${WebCore_DERIVED_BUILTIN_HEADERS} ${WebCore_BUILTINS_SOURCES}
    COMMAND ${PYTHON_EXECUTABLE} ${JavaScriptCore_SCRIPTS_DIR}/generate-js-builtins.py --wrappers-only --framework WebCore --output-directory ${WebCore_DERIVED_SOURCES_DIR} ${WebCore_BUILTINS_SOURCES}
    VERBATIM)
list(APPEND WebCore_SOURCES
    ${WebCore_DERIVED_SOURCES_DIR}/WebCoreJSBuiltins.cpp
    ${WebCore_DERIVED_SOURCES_DIR}/WebCoreJSBuiltinInternals.cpp)


GENERATE_DOM_NAMES(HTML ${WEBCORE_DIR}/html/HTMLAttributeNames.in ${WEBCORE_DIR}/html/HTMLTagNames.in)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/HTMLNames.cpp ${WebCore_DERIVED_SOURCES_DIR}/HTMLElementFactory.cpp ${WebCore_DERIVED_SOURCES_DIR}/JSHTMLElementWrapperFactory.cpp)


GENERATE_EVENT_FACTORY(${WEBCORE_DIR}/dom/EventInterfaces.in Event)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/EventInterfaces.h)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/EventFactory.cpp)


GENERATE_EVENT_FACTORY(${WEBCORE_DIR}/dom/EventTargetFactory.in EventTarget)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/EventTargetInterfaces.h)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/EventTargetFactory.cpp)


GENERATE_EVENT_NAMES(${WEBCORE_DIR}/dom/EventNames.json)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/EventNames.h)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/EventNames.cpp)


GENERATE_FONT_NAMES(${WEBCORE_DIR}/css/WebKitFontFamilyNames.in)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/WebKitFontFamilyNames.cpp)


GENERATE_DOM_NAMES(MathML ${WEBCORE_DIR}/mathml/mathattrs.in ${WEBCORE_DIR}/mathml/mathtags.in)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/MathMLNames.cpp)
if (ENABLE_MATHML)
    list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/MathMLElementFactory.cpp ${WebCore_DERIVED_SOURCES_DIR}/JSMathMLElementWrapperFactory.cpp)
endif ()

GENERATE_DOM_NAMES(SVG ${WEBCORE_DIR}/svg/svgattrs.in ${WEBCORE_DIR}/svg/svgtags.in)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/SVGNames.cpp)

list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/SVGElementFactory.cpp ${WebCore_DERIVED_SOURCES_DIR}/JSSVGElementWrapperFactory.cpp)

GENERATE_DOM_NAMES(XLink ${WEBCORE_DIR}/svg/xlinkattrs.in)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/XLinkNames.cpp)


GENERATE_DOM_NAMES(XMLNS ${WEBCORE_DIR}/xml/xmlnsattrs.in)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/XMLNSNames.cpp)

GENERATE_DOM_NAMES(XML ${WEBCORE_DIR}/xml/xmlattrs.in)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/XMLNames.cpp)

GENERATE_DOM_NAME_ENUM(TagName)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/TagName.cpp)

GENERATE_DOM_NAME_ENUM(NodeName)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/NodeName.cpp)

GENERATE_DOM_NAME_ENUM(Namespace)
list(APPEND WebCore_SOURCES ${WebCore_DERIVED_SOURCES_DIR}/Namespace.cpp)

if (SWIFT_REQUIRED AND APPLE)
    # C++ sources that include WebCoreSwift-Generated.h. They build in WebCore_SwiftInterop, so keep them out of WebCore's own sources.
    set(WebCore_SWIFT_INTEROP_SOURCES SwiftStubInterop.cpp platform/graphics/cocoa/VideoTargetCocoa.mm)
    foreach (_f IN LISTS WebCore_SWIFT_INTEROP_SOURCES)
        cmake_path(GET _f FILENAME _fn)
        list(APPEND WebCore_UNIFIED_SOURCE_EXCLUDES "(^|[/\\\\])${_fn}( |$)")
    endforeach ()
endif ()

WEBKIT_COMPUTE_SOURCES(WebCore)

WEBKIT_DEFINE_SUBTARGET_WITH_PREFIX(WebCore WebCoreJSBindings
    PREFIX WebCoreJSBindingsPrefix.h
    PREFIX_LANGUAGES CXX
    DIRS JSBindings bindings)
# WebCoreStyle takes precedence but only has a C++ prefix header. So, when a
# folder appears in both WebCoreStyle and WebCoreDOMAndRendering, WebCoreStyle
# claims its .cpp files and WebCoreDOMAndRendering claims its .mm files.
WEBKIT_DEFINE_SUBTARGET_WITH_PREFIX(WebCore WebCoreStyle
    PREFIX WebCoreStylePrefix.h
    PREFIX_LANGUAGES CXX
    DIRS css cssjit layout rendering style
    CHAIN_PARENT WebCoreDOMAndRendering)
WEBKIT_DEFINE_SUBTARGET_WITH_PREFIX(WebCore WebCoreDOMAndRendering
    PREFIX WebCoreDOMAndRenderingPrefix.h
    PREFIX_LANGUAGES CXX OBJCXX
    DIRS accessibility animation css cssjit dom domjit editing history html
         layout loader page plugins rendering storage style svg workers
         worklets xml)
WEBKIT_DEFINE_SUBTARGET_WITH_PREFIX(WebCore WebCoreInspector
    PREFIX WebCoreInspectorPrefix.h
    PREFIX_LANGUAGES CXX
    DIRS inspector)
WEBKIT_DEFINE_SUBTARGET_WITH_PREFIX(WebCore WebCoreAVFoundation
    PREFIX WebCoreAVFoundationPrefix.h
    PREFIX_LANGUAGES OBJCXX
    DIRS avfoundation)

WEBKIT_ADD_PREFIX_HEADER(WebCore WebCorePrefix.h PREFIX_LANGUAGES CXX OBJCXX)

list(APPEND WebCore_PRIVATE_FRAMEWORK_HEADERS
    ${WebCore_DERIVED_SOURCES_DIR}/DocumentSyncData.serialization.in
    ${WebCore_DERIVED_SOURCES_DIR}/FrameTreeSyncData.serialization.in
    ${WebCore_DERIVED_SOURCES_DIR}/InspectorNativeFunctionParameters.json

    Modules/WebGPU/WebGPU.serialization.in
    Modules/indexeddb/IndexedDB.serialization.in

    page/ActivityState.serialization.in
    page/DragActions.serialization.in
    page/LayoutMilestones.serialization.in
    page/MediaProducer.serialization.in

    platform/LLVMProfiling.h
    platform/PlatformEvent.serialization.in
    platform/PlatformScreen.serialization.in
    platform/PlatformWheelEvent.serialization.in
    platform/ScrollTypes.serialization.in
    platform/SharedTimebase.serialization.in

    platform/audio/PlatformMediaSession.serialization.in

    platform/graphics/InbandTextTrackPrivate.serialization.in

    platform/mediastream/MDNSRegisterError.serialization.in
    platform/network/ProtectionSpaceBase.serialization.in
)

WEBKIT_SYMLINK_FILES(WebCore_CopyPrivateHeaders
    DESTINATION ${WebCore_PRIVATE_HEADERS_DIR}
    FILES ${WebCore_PRIVATE_FRAMEWORK_HEADERS}
    FLATTENED
)
if (APPLE)
    # WebCore_Private.modulemap's umbrella is PrivateHeaders.
    WEBKIT_ADD_UMBRELLA_INVALIDATION_HEADER(WebCore_CopyPrivateHeaders
        DESTINATION ${WebCore_PRIVATE_HEADERS_DIR}
        FILES ${WebCore_PRIVATE_FRAMEWORK_HEADERS}
    )
endif ()
if (NOT USE_HEADER_MAPS)
    list(APPEND WebCore_INTERFACE_DEPENDENCIES WebCore_CopyPrivateHeaders)
    if (ENABLE_WEBCORE_TEST_SUPPORT)
        list(APPEND WebCoreTestSupport_INTERFACE_DEPENDENCIES WebCore_CopyPrivateHeaders)
    endif ()
endif ()

if (SWIFT_REQUIRED AND APPLE)
    # FIXME: Remove SwiftStub.swift once WebCore has real Swift sources.
    target_sources(WebCore PRIVATE
        ${WEBCORE_DIR}/SwiftStub.swift
        ${WEBCORE_DIR}/platform/graphics/cocoa/MediaTargetWrapper.swift
    )

    webkit_target_add_swift_options(WebCore
        "-library-level spi"
        # WTF's Swift module, which shadows the wtf Clang module.
        "-I$<TARGET_PROPERTY:WTF,BINARY_DIR>"
    )

    WEBKIT_SETUP_SWIFT_AND_GENERATE_SWIFT_CPP_INTEROP_HEADER(WebCore WebCore
        "${WebCore_PRIVATE_HEADERS_DIR}"
        "WebCoreSwift-Generated.h")
endif ()

WEBKIT_FRAMEWORK(WebCore)

if (DEFINED WebCore_SWIFT_INTEROP_SOURCES)
    WEBKIT_DEFINE_SUBTARGET(WebCore_SwiftInterop WebCore ${WebCore_SWIFT_INTEROP_SOURCES})
    WEBKIT_REUSE_PREFIX_HEADER(WebCore_SwiftInterop WebCore WebCorePrefix.h PREFIX_LANGUAGES CXX OBJCXX)
    target_compile_definitions(WebCore_SwiftInterop PRIVATE WEBCORE_COMPILING_SWIFT_INTEROP_SUBTARGET)

    set(_interop_objs "$<FILTER:$<TARGET_OBJECTS:WebCore_SwiftInterop>,EXCLUDE,\\.(g|p)ch$>")
    set(_interop_rsp "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/WebCore_SwiftInterop.dir/$<CONFIG>/objects.rsp")
    file(GENERATE OUTPUT "${_interop_rsp}" CONTENT "$<JOIN:${_interop_objs},\n>")
    target_link_options(WebCore PRIVATE "@${_interop_rsp}")
    set_property(TARGET WebCore APPEND PROPERTY LINK_DEPENDS "${_interop_objs};${_interop_rsp}")
endif ()

if (USE_APPLE_INTERNAL_SDK)
    WEBKIT_TARGET_USE_PGO(WebCore PROFILE WebCore)
endif ()

# Specify dependencies explicitly so we can generate derived sources before our
# upstream targets finish linking.
set(_WebCore_generated_sources ${WebCore_SOURCES})
string(REPLACE "." "\\." _WebCore_derived_re "${WebCore_DERIVED_SOURCES_DIR}")
list(FILTER _WebCore_generated_sources INCLUDE REGEX "^${_WebCore_derived_re}/")
add_custom_target(WebCoreGeneratedSources DEPENDS
    ${_WebCore_generated_sources}
    ${WebCore_DERIVED_BUILTIN_HEADERS}
    ${WebCore_DERIVED_SOURCES_DIR}/ModernMediaControls.css
    ${WebCore_DERIVED_SOURCES_DIR}/ModernMediaControls.js
)
unset(_WebCore_generated_sources)
unset(_WebCore_derived_re)
add_dependencies(WebCoreGeneratedSources JavaScriptCoreSharedScripts WTF_CopyPreferences)
add_dependencies(WebCore WebCoreGeneratedSources WebCore_GenerateQuirkTable)

if (DEFINED WebCore_EXTRA_LINK_OPTIONS)
    target_link_options(WebCore PRIVATE ${WebCore_EXTRA_LINK_OPTIONS})
endif ()

# When SWIFT_REQUIRED is ON, CMake selects the Swift linker for targets that
# have Swift sources or transitively depend on Swift libraries (PAL). Force the
# CXX linker -- swiftc mishandles -I include paths during linking.
set_target_properties(WebCore PROPERTIES LINKER_LANGUAGE CXX)

if (APPLE)
    if (USE_LIBWEBRTC)
        target_link_options(WebCore PRIVATE
            "LINKER:-weak_library,$<TARGET_FILE:webrtc>")
        add_dependencies(WebCore webrtc)
    endif ()

    if (TARGET ANGLE-shared)
        # ANGLE arrives through the ANGLE::* interface targets, so override the
        # link feature rather than the link itself.
        set_property(TARGET WebCore PROPERTY LINK_LIBRARY_OVERRIDE_ANGLE-shared WEAK_LIBRARY)
    endif ()

    # Use target_link_options with LINKER: so CMake translates these for
    # whichever linker driver is used (clang or swiftc).
    target_link_options(WebCore PRIVATE
        "LINKER:-sub_library,libobjc"
        "LINKER:-umbrella,WebKit"
        "LINKER:-weak-lxslt"
        "LINKER:-allowable_client,WebCoreTestSupport"
        "LINKER:-allowable_client,WebKit2"
        "LINKER:-allowable_client,WebKitLegacy"
        "LINKER:-allowable_client,WebKitTestRunner"
        "LINKER:-allowable_client,WebKitTestRunnerApp"
        "LINKER:-allowable_client,WebKitTestRunnerInjectedBundle"
        "LINKER:-allowable_client,DumpRenderTree"
        "LINKER:-allowable_client,InjectedBundleTestWebKitAPI"
        "LINKER:-allowable_client,TestIPC"
        "LINKER:-allowable_client,TestWebCore"
        "LINKER:-allowable_client,TestWebKitAPI"
        "LINKER:-allowable_client,TestWebKitAPIPlugIn"
        "LINKER:-allowable_client,TestWebKitLegacy"
    )
endif ()

# The -ftree-sra optimization (implicit with -O2) causes crashes when
# allocating large chunks of memory using bmalloc on Intel 32bit.
# See https://bugs.webkit.org/show_bug.cgi?id=146440
string(TOLOWER ${CMAKE_HOST_SYSTEM_PROCESSOR} LOWERCASE_CMAKE_HOST_SYSTEM_PROCESSOR)
if (CMAKE_COMPILER_IS_GNUCXX AND "${LOWERCASE_CMAKE_HOST_SYSTEM_PROCESSOR}" MATCHES "(i[3-6]86|x86)$")
    WEBKIT_ADD_TARGET_CXX_FLAGS(WebCore -fno-tree-sra)
endif ()
# These files are very large and exhaust virtual memory on 32-bit ARM.
if (WTF_CPU_ARM AND NOT CMAKE_CROSSCOMPILING)
    set(DerivedSources_COMPILE_OPTIONS -O0 -DRELEASE_WITHOUT_OPTIMIZATIONS=ON)
    set_source_files_properties(${WebCore_DERIVED_SOURCES_DIR}/JSDOMWindow.cpp ${WebCore_DERIVED_SOURCES_DIR}/JSDOMWindowConstructorAttributes.cpp PROPERTIES
        COMPILE_OPTIONS "${DerivedSources_COMPILE_OPTIONS}"
        SKIP_PRECOMPILE_HEADERS ON)
endif ()

if (ENABLE_WEBCORE_TEST_SUPPORT)
    WEBKIT_ADD_PREFIX_HEADER(WebCoreTestSupport WebCorePrefix.h PREFIX_NO_CODEGEN PREFIX_LANGUAGES CXX OBJCXX)

    WEBKIT_COPY_FILES(Copy_WebCoreTestSupportPrivateHeaders
        DESTINATION ${WebCore_PRIVATE_FRAMEWORK_HEADERS_DIR}/WebCoreTestSupport
        FILES ${WebCoreTestSupport_PRIVATE_HEADERS}
        FLATTENED
    )
    if (NOT USE_HEADER_MAPS)
        list(APPEND WebCoreTestSupport_INTERFACE_DEPENDENCIES Copy_WebCoreTestSupportPrivateHeaders)
    endif ()

    list(APPEND WebCoreTestSupport_INCLUDE_DIRECTORIES ${WebCore_INCLUDE_DIRECTORIES})
    list(APPEND WebCoreTestSupport_PRIVATE_INCLUDE_DIRECTORIES ${WebCore_PRIVATE_INCLUDE_DIRECTORIES})
    list(APPEND WebCoreTestSupport_SYSTEM_INCLUDE_DIRECTORIES ${WebCore_SYSTEM_INCLUDE_DIRECTORIES})

    WEBKIT_LIBRARY(WebCoreTestSupport)
    set_target_properties(WebCoreTestSupport PROPERTIES LINKER_LANGUAGE CXX)

    if (APPLE AND USE_LIBWEBRTC)
        # testing/MockLibWebRTCPeerConnection.cpp subclasses webrtc interfaces, so
        # this library and TestWebCore (SharedVideoFrame.mm) resolve those symbols from libwebrtc.dylib.
        target_link_options(WebCoreTestSupport PUBLIC
            "LINKER:-weak_library,$<TARGET_FILE:webrtc>")
        add_dependencies(WebCoreTestSupport webrtc)
    endif ()
endif ()

if (${WebCore_LIBRARY_TYPE} MATCHES "SHARED")
    # Unquoted empty PROJECT_VERSION_MAJOR makes CMake parse SOVERSION as VERSION's value
    # -> Versions/SOVERSION/ instead of Versions/A/. Mac builds set FRAMEWORK_VERSION directly.
    if (APPLE)
        set_target_properties(WebCore PROPERTIES FRAMEWORK_VERSION A)
    elseif (PROJECT_VERSION)
        set_target_properties(WebCore PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR})
    endif ()
    install(TARGETS WebCore DESTINATION "${LIB_INSTALL_DIR}")
endif ()
