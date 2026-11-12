// Copyright (C) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

import Security
private import TestWebKitAPILibrary.Helpers.cocoa.HTTPServer.TestCertificates

import struct Swift.String

#if USE_APPLE_INTERNAL_SDK
@_spi(HTTP) @_spi(OHTTP) @_spi(ConnectionExperimental) import Network
#else
import Network
import Network_SPI
private import TestWebKitAPILibrary.Helpers.cocoa.NetworkSPI
#endif

@MainActor
final class HTTPServerCore {
    enum `Protocol`: Sendable {
        case http
        case https
        case httpsWithTLS10
        case httpsWith3DES
        case http2Raw
        case http2
        case http3
        case httpsProxy
        case httpsProxyWithAuthentication
        case http2Proxy
    }

    enum Error: Swift.Error {
        case invalidPath(String)
    }

    private struct ManagedConnection {
        let connection: NWConnection
        var isTerminated = false
    }

    private let listener: NWListener
    private let `protocol`: `Protocol`
    private let customHandler: ((HTTPServerCore, NWConnection) -> Void)?

    private var connections: [ManagedConnection] = []
    private var responses: [String: HTTPResponseData] = [:]

    // Includes the held responses of replaced routes, whose requests may still wait for them.
    private var heldResponses: [HeldResponse] = []

    private(set) var requestCount = 0
    private(set) var receivedRequests: [(request: HTTPRequest, body: Data)] = []
    private(set) var lastRequestCookies = ""
    private(set) var sawAuthorizationHeader = false
    private(set) var closedUnfinishedResponseCount = 0

    /// The first error thrown by the connection handler of a server created with `HTTPServer(protocol:connectionHandler:)`.
    var connectionHandlerError: (any Swift.Error)?

    var port: UInt16 { listener.port?.rawValue ?? 0 }
    var totalConnections: Int { connections.count }
    var totalRequests: Int { requestCount }

    init(
        protocol: `Protocol`,
        responses: [String: HTTPResponseData] = [:],
        customHandler: ((HTTPServerCore, NWConnection) -> Void)? = nil,
        port: UInt16? = nil,
        identity: SecIdentity? = nil,
        verifier: sec_protocol_verify_t? = nil
    ) throws {
        self.protocol = `protocol`
        self.responses = responses
        self.heldResponses = responses.values.compactMap(\.heldResponse)
        self.customHandler = customHandler

        let parameters = Self.makeParameters(protocol: `protocol`, identity: identity, verifier: verifier)
        let endpointPort: NWEndpoint.Port = port.flatMap { NWEndpoint.Port(rawValue: $0) } ?? .any
        self.listener = try NWListener(using: parameters, on: endpointPort)

        // Weak capture because `cancel()` is the only thing that clears this handler and most servers are simply destroyed instead.
        self.listener.newConnectionHandler = { [weak self] connection in
            MainActor.assumeIsolated {
                guard let self else {
                    connection.cancel()
                    return
                }
                self.didReceive(connection: connection)
            }
        }
    }

    deinit {
        listener.cancel()

        for managed in connections where !managed.isTerminated {
            managed.connection.cancel()
        }
    }

    // MARK: - Listener lifecycle

    func startListening() async throws {
        try await withCheckedThrowingContinuation { continuation in
            listener.stateUpdateHandler = { [self] state in
                MainActor.assumeIsolated {
                    switch state {
                    case .ready:
                        listener.stateUpdateHandler = nil
                        continuation.resume()
                    case .failed(let error):
                        continuation.resume(throwing: error)
                    default:
                        break
                    }
                }
            }
            listener.start(queue: .main)
        }
    }

    func cancel() async {
        await withCheckedContinuation { continuation in
            listener.stateUpdateHandler = { state in
                MainActor.assumeIsolated {
                    guard case .cancelled = state else { return }
                    continuation.resume()
                }
            }
            listener.cancel()
        }

        listener.stateUpdateHandler = nil
        listener.newConnectionHandler = nil

        for heldResponse in exchange(&heldResponses, with: []) {
            heldResponse.abandon()
        }

        await terminateAllConnections()
    }

    func terminateAllConnections() async {
        let terminating = exchange(&connections, with: [])
            .filter { !$0.isTerminated }
            .map(\.connection)

        await withTaskGroup { group in
            for connection in terminating {
                group.addTask {
                    await connection.terminate()
                }
            }
        }
    }

    func terminateIfNeeded(_ connection: NWConnection) async {
        let index = connections.firstIndex { $0.connection === connection }
        guard let index, !connections[index].isTerminated else {
            return
        }

        connections[index].isTerminated = true
        await connection.terminate()
    }

    // MARK: - Routes

    func addResponse(_ response: HTTPResponseData, for path: String) {
        precondition(responses[path] == nil, "\(path) already has a response")
        responses[path] = response
        trackHeldResponse(of: response)
    }

    func setResponse(_ response: HTTPResponseData, for path: String) {
        precondition(responses[path] != nil)
        responses[path] = response
        trackHeldResponse(of: response)
    }

    private func trackHeldResponse(of response: HTTPResponseData) {
        guard let heldResponse = response.heldResponse, !heldResponses.contains(where: { $0 === heldResponse }) else {
            return
        }

        heldResponses.append(heldResponse)
    }

    // MARK: - Connections

    private func didReceive(connection: NWConnection) {
        connections.append(ManagedConnection(connection: connection))
        connection.start(queue: .main)

        if let customHandler {
            customHandler(self, connection)
        } else if `protocol` == .http2 || `protocol` == .http3 || `protocol` == .http2Proxy {
            #if HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING
            Task {
                do {
                    try await respondToHTTPMessagingRequests(on: connection)
                } catch NWError.posix(.ECANCELED) {
                    // `cancel()` cancels every connection when the server shuts down, including any still sending a response.
                } catch {
                    // FIXME: Handle errors better.
                    fatalError("\(error)")
                }
            }
            #else
            fatalError("HTTP messaging is not available in this configuration")
            #endif // HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING
        } else {
            Task {
                do {
                    try await respondToRequests(on: connection)
                } catch NWError.posix(.ECANCELED) {
                    // `cancel()` cancels every connection when the server shuts down, including any still sending a response.
                } catch {
                    // FIXME: Handle errors better.
                    fatalError("\(error)")
                }
            }
        }
    }

    private func respondToRequests(on connection: NWConnection) async throws {
        while true {
            let request = await connection.receiveHTTPRequest()
            guard !request.isEmpty else {
                return
            }

            let parser = HTTPRequestComponentParser(request: request)

            requestCount += 1
            lastRequestCookies = parser.cookies

            if !parser.authorization.isEmpty {
                sawAuthorizationHeader = true
            }

            let path = try parser.path
            guard let response = responses[path] else {
                throw Self.Error.invalidPath(path)
            }

            if response.shouldRespondWith304ToConditionalRequests && parser.isConditionalRequest {
                let fields = response.headerFieldsFor304.map { (name: $0.key, value: $0.value) }
                let response = HTTPResponseData(statusCode: 304, headerFields: fields)
                let data = response.serialize(includingContentLength: false)
                try await connection.send(data)

                continue
            }

            switch response.behavior {
            case .terminateConnectionAfterReceivingRequest:
                await terminateIfNeeded(connection)
                return

            case .sendResponseNormally:
                if let heldResponse = response.heldResponse, !(await heldResponse.waitUntilSent()) {
                    return
                }
                try await connection.send(response.serialize())

            case .neverSendResponse:
                continue

            case .neverFinishResponse:
                let contentLength = (name: "Content-Length", value: "\(response.body.count + 1)")
                let head = HTTPResponseData(
                    statusCode: response.statusCode,
                    headerFields: response.headerFields.filter { $0.name.lowercased() != "content-length" } + [contentLength],
                    body: response.body
                )
                try await connection.send(head.serialize(includingContentLength: false))

                while !(await connection.receiveBytes()).isEmpty {}
                closedUnfinishedResponseCount += 1
                return
            }
        }
    }

    // Each HTTP/2 stream (i.e. each request) arrives as its own one-shot pseudo-connection via
    // attachProtocolListener; unlike respondToRequests(), this must not recurse
    // to await a second message on the same connection, since a second request never arrives here.
    private func respondToHTTPMessagingRequests(on connection: NWConnection) async throws {
        guard let (request, body) = await connection.receiveHTTPMessagingRequest(), let path = request.path else {
            return
        }

        requestCount += 1
        receivedRequests.append((request, body))
        lastRequestCookies = request.headerFields[.cookie] ?? ""

        if request.headerFields[.authorization] != nil {
            sawAuthorizationHeader = true
        }

        guard let response = responses[path] else {
            throw Self.Error.invalidPath(path)
        }

        if response.shouldRespondWith304ToConditionalRequests && request.headerFields.contains(.ifNoneMatch) {
            let fields = response.headerFieldsFor304.map { (name: $0.key, value: $0.value) }
            let response = HTTPResponseData(statusCode: 304, headerFields: fields)
            try await connection.sendHTTPMessagingResponse(response)

            return
        }

        switch response.behavior {
        case .terminateConnectionAfterReceivingRequest:
            await terminateIfNeeded(connection)

        case .sendResponseNormally:
            if let heldResponse = response.heldResponse, !(await heldResponse.waitUntilSent()) {
                return
            }
            try await connection.sendHTTPMessagingResponse(response)

        case .neverSendResponse:
            break

        case .neverFinishResponse:
            preconditionFailure("HTTPServer rejects unfinished responses for this protocol")
        }
    }
}

extension HTTPServerCore {
    /// `NWProtocolHTTP` is`@_spi(OHTTP)` and cannot be redeclared in `Network_SPI`, because its nested `Options`
    /// subclasses the non-open `NWProtocolOptions`, so the public-SDK path goes through the C function.
    #if HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING
    private static func makeHTTPMessagingOptions() -> NWProtocolOptions {
        #if USE_APPLE_INTERNAL_SDK
        NWProtocolHTTP.Options()
        #else
        // swift-format-ignore: NeverForceUnwrap
        NWProtocolOptions.__fromNW(nw_http_messaging_create_options())!
        #endif
    }
    #endif // HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING

    fileprivate static func makeParameters(protocol: `Protocol`, identity: SecIdentity?, verifier: sec_protocol_verify_t?) -> NWParameters {
        func tls() -> NWProtocolTLS.Options {
            makeTLSOptions(protocol: `protocol`, identity: identity ?? TestCertificates.identity, verifier: verifier)
        }

        switch `protocol` {
        case .http:
            return .tcp

        case .https, .httpsWithTLS10, .httpsWith3DES, .http2Raw:
            return NWParameters(tls: tls())

        case .httpsProxy, .httpsProxyWithAuthentication:
            let parameters = NWParameters(tls: nil)
            let framerDefinition = `protocol` == .httpsProxy ? HTTPSProxyFramer.definition : HTTPSProxyWithAuthenticationFramer.definition

            parameters.defaultProtocolStack.applicationProtocols.insert(NWProtocolFramer.Options(definition: framerDefinition), at: 0)
            parameters.defaultProtocolStack.applicationProtocols.insert(tls(), at: 0)

            return parameters

        case .http2Proxy:
            #if HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING
            let parameters = NWParameters(tls: nil)
                .serverMode(true)
                .attachProtocolListener(true)

            parameters.defaultProtocolStack.applicationProtocols.insert(
                NWProtocolFramer.Options(definition: HTTPSProxyFramer.definition),
                at: 0
            )
            parameters.defaultProtocolStack.applicationProtocols.insert(tls(), at: 0)
            parameters.defaultProtocolStack.applicationProtocols.insert(Self.makeHTTPMessagingOptions(), at: 0)

            return parameters
            #else
            fatalError("HTTP messaging is not available in this configuration")
            #endif // HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING

        case .http2:
            #if HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING
            let parameters = NWParameters(tls: tls())
                .serverMode(true)
                .attachProtocolListener(true)

            parameters.defaultProtocolStack.applicationProtocols.insert(Self.makeHTTPMessagingOptions(), at: 0)

            return parameters
            #else
            fatalError("HTTP messaging is not available in this configuration")
            #endif // HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING

        case .http3:
            #if HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING
            let quic = makeQUICOptions(identity: identity ?? TestCertificates.identity, verifier: verifier)

            let parameters = NWParameters(quic: quic)
                .serverMode(true)
                .attachProtocolListener(true)
            parameters.defaultProtocolStack.applicationProtocols.insert(Self.makeHTTPMessagingOptions(), at: 0)

            return parameters
            #else
            fatalError("HTTP messaging is not available in this configuration")
            #endif // HAVE_NETWORK_FRAMEWORK_HTTP_MESSAGING
        }
    }

    fileprivate static func makeQUICOptions(
        identity: SecIdentity,
        verifier: sec_protocol_verify_t?
    ) -> NWProtocolQUIC.Options {
        let options = NWProtocolQUIC.Options(alpn: ["h3"])
        options.direction = .unidirectional

        let securityOptions = options.securityProtocolOptions

        // `sec_identity_create` nullability is mis-annotated when exposed to Swift.
        // swift-format-ignore: NeverForceUnwrap
        sec_protocol_options_set_local_identity(securityOptions, sec_identity_create(identity)!)

        if let verifier {
            sec_protocol_options_set_peer_authentication_optional(securityOptions, true)
            sec_protocol_options_set_verify_block(securityOptions, verifier, .main)
        }

        return options
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses deprecated TLS version")
    #endif
    fileprivate static func makeTLSOptions(
        protocol: `Protocol`,
        identity: SecIdentity,
        verifier: sec_protocol_verify_t?
    ) -> NWProtocolTLS.Options {
        let options = NWProtocolTLS.Options()
        let securityOptions = options.securityProtocolOptions

        // `sec_identity_create` nullability is mis-annotated when exposed to Swift.
        // swift-format-ignore: NeverForceUnwrap
        sec_protocol_options_set_local_identity(securityOptions, sec_identity_create(identity)!)

        if `protocol` == .httpsWithTLS10 {
            sec_protocol_options_set_min_tls_protocol_version(securityOptions, .TLSv10)
            sec_protocol_options_set_max_tls_protocol_version(securityOptions, .TLSv10)
        }

        if `protocol` == .httpsWith3DES {
            sec_protocol_options_set_max_tls_protocol_version(securityOptions, .TLSv12)
            sec_protocol_options_append_tls_ciphersuite(securityOptions, .ECDHE_RSA_WITH_3DES_EDE_CBC_SHA)
            sec_protocol_options_append_tls_ciphersuite(securityOptions, .RSA_WITH_3DES_EDE_CBC_SHA)
        }

        if let verifier {
            sec_protocol_options_set_peer_authentication_optional(securityOptions, true)
            sec_protocol_options_set_verify_block(securityOptions, verifier, .main)
        }

        if `protocol` == .http2Raw || `protocol` == .http2 || `protocol` == .http2Proxy {
            unsafe sec_protocol_options_add_tls_application_protocol(securityOptions, "h2")
        }

        return options
    }
}
