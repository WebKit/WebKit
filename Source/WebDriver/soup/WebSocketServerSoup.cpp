/*
 * Copyright (C) 2024 Igalia S.L.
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
#include "WebSocketServer.h"

#include "CommandResult.h"
#include "HTTPServer.h"
#include "Logging.h"
#include <cstdio>
#include <glib-object.h>
#include <libsoup/soup-websocket-connection.h>
#include <libsoup/soup.h>
#include <optional>
#include <span>
#include <tuple>
#include <wtf/ASCIICType.h>
#include <wtf/URL.h>
#include <wtf/glib/GLibExtras.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/WTFString.h>

namespace WebDriver {

static bool soupServerListen(SoupServer* server, const String& host, unsigned port, GError** error)
{
    static const auto options = static_cast<SoupServerListenOptions>(0);

    if (!host || host == "local"_s)
        return soup_server_listen_local(server, port, options, error);

    if (host == "all"_s)
        return soup_server_listen_all(server, port, options, error);

    GRefPtr<GSocketAddress> address = adoptGRef(g_inet_socket_address_new_from_string(makeUTF8CString(host).legacyCStringPointer(), port));
    if (!address) {
        SAFE_G_SET_ERROR(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Invalid host IP address '%s'", makeUTF8CString(host));
        return false;
    }

    return soup_server_listen(server, address.get(), options, error);
}

static bool isForbiddenHostHeaderCharacter(char16_t character)
{
    // Reject characters that URL parsing could reinterpret as syntax.
    if (!WTF::isASCIIGraphic(character))
        return true;

    switch (character) {
    case '/':
    case '\\':
    case '@':
    case '?':
    case '#':
    case '%':
        return true;
    default:
        return false;
    }
}

static std::optional<String> parseHostHeader(const String& hostHeader)
{
    if (hostHeader.isEmpty() || hostHeader.endsWith(':') || hostHeader.contains(isForbiddenHostHeaderCharacter))
        return std::nullopt;

    URL url { makeString("http://"_s, hostHeader) };
    if (!url.isValid() || url.host().isEmpty() || url.hasCredentials() || url.path() != "/"_s || url.hasQuery() || url.hasFragmentIdentifier())
        return std::nullopt;
    return url.host().toString();
}

static bool matchesEffectiveRequestHost(const String& host, GUri* uri)
{
    if (!uri)
        return false;

    GUniquePtr<char> effectiveRequestURI(g_uri_to_string(uri));
    URL url { String::fromUTF8(effectiveRequestURI.get()) };
    return url.isValid() && url.protocolIsInHTTPFamily() && !url.hasCredentials() && url.host() == host;
}

static bool isValidHandshakeOrigin(const String& originHeader)
{
    if (!originHeader.containsOnlyASCII())
        return false;

    URL origin { originHeader };
    return origin.isValid() && origin.protocolIsInHTTPFamily() && !origin.host().isEmpty() && !origin.hasCredentials()
        && origin.path() == "/"_s && !origin.hasQuery() && !origin.hasFragmentIdentifier();
}

static void sendHandshakeErrorResponse(SoupServerMessage* message, unsigned statusCode, ASCIILiteral body)
{
    // Setting a status here prevents libsoup from upgrading the connection.
    soup_server_message_set_status(message, statusCode, nullptr);
    soup_message_headers_append(soup_server_message_get_response_headers(message), "Cache-Control", "no-cache");
    soup_server_message_set_response(message, "text/plain", SOUP_MEMORY_COPY, body.characters(), body.length());
}

static void handleIncomingHandshake(SoupServer*, SoupServerMessage* message, const char* path, GHashTable*, gpointer userData)
{
    if (!soup_websocket_server_check_handshake(message, nullptr, nullptr, nullptr, nullptr)) {
        sendHandshakeErrorResponse(message, SOUP_STATUS_BAD_REQUEST, "Bad Request"_s);
        return;
    }

    auto* requestHeaders = soup_server_message_get_request_headers(message);
    auto host = parseHostHeader(String::fromLatin1(soup_message_headers_get_one(requestHeaders, "Host")));
    if (!host || !matchesEffectiveRequestHost(*host, soup_server_message_get_uri(message))) {
        RELEASE_LOG_ERROR(WebDriverBiDi, "Rejected WebSocket handshake: Host header is invalid or does not match the request URI");
        sendHandshakeErrorResponse(message, SOUP_STATUS_FORBIDDEN, "Forbidden"_s);
        return;
    }

    auto originHeader = String::fromLatin1(soup_message_headers_get_one(requestHeaders, "Origin"));
    if (!originHeader.isNull() && !isValidHandshakeOrigin(originHeader)) {
        RELEASE_LOG_ERROR(WebDriverBiDi, "Rejected WebSocket handshake: invalid Origin header");
        sendHandshakeErrorResponse(message, SOUP_STATUS_FORBIDDEN, "Forbidden"_s);
        return;
    }

    auto& messageHandler = static_cast<WebSocketServer*>(userData)->messageHandler();
    auto result = messageHandler.validateHandshakeHeaders(*host, originHeader);
    if (!result) {
        RELEASE_LOG_ERROR(WebDriverBiDi, "Rejected WebSocket handshake: %s", makeUTF8CString(result.error()));
        sendHandshakeErrorResponse(message, SOUP_STATUS_FORBIDDEN, "Forbidden"_s);
        return;
    }

    GRefPtr<SoupServerMessage> protectedMessage = message;
    auto* requestBody = soup_server_message_get_request_body(message);
    HTTPRequestHandler::Request handshakeMessage = {
        String::fromUTF8(soup_server_message_get_method(message)),
        String::fromUTF8(path),
        requestBody->data,
        static_cast<size_t>(requestBody->length)
    };

    if (!messageHandler.acceptHandshake(WTF::move(handshakeMessage)))
        sendHandshakeErrorResponse(message, SOUP_STATUS_SERVICE_UNAVAILABLE, "Service Unavailable"_s);
}

static void sendTextMessage(SoupWebsocketConnection* connection, std::span<const uint8_t> payload)
{
    // A reply can complete after session cleanup or the peer started closing the connection, and
    // libsoup rejects sends on a connection that is no longer open.
    if (soup_websocket_connection_get_state(connection) != SOUP_WEBSOCKET_STATE_OPEN) {
        RELEASE_LOG(WebDriverBiDi, "Dropping message for a WebSocket connection that is not open");
        return;
    }

    GRefPtr rawMessage = gBytesNew(payload);
    // Using send_message to avoid dealing with null chars in the middle of the message
    soup_websocket_connection_send_message(connection, SOUP_WEBSOCKET_DATA_TEXT, rawMessage.get());
}

static void handleWebSocketMessage(SoupWebsocketConnection* connection, SoupWebsocketDataType messageType, GBytes* message, gpointer userData)
{
    // https://w3c.github.io/webdriver-bidi/#handle-an-incoming-message
    if (messageType != SOUP_WEBSOCKET_DATA_TEXT) {
        RELEASE_LOG(WebDriverBiDi, "websocket message handler received non-text message. error return");
        auto errorReply = WebSocketMessageHandler::Message::fail(CommandResult::ErrorCode::InvalidArgument, std::nullopt, { "Non-text message received"_s });
        sendTextMessage(connection, asBytes(errorReply.payload.span()));
        return;
    }
    auto webSocketServer = static_cast<WebSocketServer*>(userData);

    gsize messageSize;
    gconstpointer messageData = g_bytes_get_data(message, &messageSize);
    WebSocketMessageHandler::Message messageObj = { connection, UTF8CString { unsafeMakeSpan(static_cast<const char8_t*>(messageData), messageSize) } };
    webSocketServer->messageHandler().handleMessage(WTF::move(messageObj), [](WebSocketMessageHandler::Message&& message) {
        if (!message.connection) {
            RELEASE_LOG(WebDriverBiDi, "No connection found when trying to send message: %s", message.payload);
            return;
        }
        sendTextMessage(message.connection.get(), asBytes(message.payload.span()));
    });
}

// The same limit as the Cocoa HTTP server's for a classic command body. Each message is escaped again as
// a JSON string before it is relayed to the browser, which can make it several times larger, so a
// higher cap risks a failed allocation or a relay message over SocketConnection's 512 MB limit.
static constexpr uint64_t maximumIncomingMessageSize = 64 * MB;

static void handleWebSocketConnection(SoupServer*, SoupServerMessage*, const char* path, SoupWebsocketConnection* connection, gpointer userData)
{
    // Delayed steps from the end of the handshake, as now we have a connection object
    auto webSocketServer = static_cast<WebSocketServer*>(userData);
    if ("/session"_s == path)
        webSocketServer->addStaticConnection({ connection });
    else {
        auto sessionId = webSocketServer->getSessionID(String::fromLatin1(path));
        if (!webSocketServer->addConnection({ connection }, sessionId)) {
            RELEASE_LOG(WebDriverBiDi, "Session %s is no longer accepting WebSocket connections or already has an active connection. Closing connection.", makeUTF8CString(sessionId));
            soup_websocket_connection_close(connection, SOUP_WEBSOCKET_CLOSE_POLICY_VIOLATION, nullptr);
            return;
        }
    }

    // SoupServer fails the connection on any message over 128 KiB by default. BiDi commands can carry
    // much more than that, such as large script.callFunction arguments.
    soup_websocket_connection_set_max_incoming_payload_size(connection, maximumIncomingMessageSize);
#if SOUP_CHECK_VERSION(3, 7, 1)
    // Since 3.7.1, SoupServer also limits a whole message to 128 KiB.
    soup_websocket_connection_set_max_total_message_size(connection, maximumIncomingMessageSize);
#endif

    g_signal_connect(connection, "closed", G_CALLBACK(+[](SoupWebsocketConnection* connection, gpointer userData) {
        auto webSocketServer = static_cast<WebSocketServer*>(userData);
        webSocketServer->messageHandler().clientDisconnected(connection);
    }), webSocketServer);

    g_signal_connect(connection, "message", G_CALLBACK(handleWebSocketMessage), webSocketServer);
}

std::optional<String> WebSocketServer::listen(const String& host, unsigned port)
{
    m_soupServer = adoptGRef(soup_server_new("server-header", "WebKitWebDriver-WSS", nullptr));
    GUniqueOutPtr<GError> error;
    if (!soupServerListen(m_soupServer.get(), host, port, &error.outPtr())) {
        RELEASE_LOG(WebDriverBiDi, "Failed to start WebSocket server at port %u: %s", port, error->message);
        return std::nullopt;
    }

    unsigned boundPort = port;
    if (!boundPort) {
        if (GSList* uris = soup_server_get_uris(m_soupServer.get())) {
            int effectivePort = g_uri_get_port(static_cast<GUri*>(uris->data));
            if (effectivePort > 0)
                boundPort = effectivePort;
            g_slist_free_full(uris, reinterpret_cast<GDestroyNotify>(g_uri_unref));
        }
        ASSERT_WITH_MESSAGE(boundPort, "Failed to find actual WebSocket listening port");
        if (!boundPort) {
            soup_server_disconnect(m_soupServer.get());
            return std::nullopt;
        }
    }

    // Callback for handling incoming WebSocket handshake requests
    soup_server_add_handler(m_soupServer.get(), nullptr, handleIncomingHandshake, this, nullptr);

    // Callback called when the WebSocket handshake has finished and we have a valid WebSocket Connection object
    soup_server_add_websocket_handler(m_soupServer.get(), nullptr, nullptr, nullptr, handleWebSocketConnection, this, nullptr);

    // "/session" is the default resource to start bidi-only sessions
    m_listener = WebSocketListener::create(
        host.isNull() ? "localhost"_s : host,
        boundPort,
        false,
        { "/session"_s }
    );
    return getWebSocketURL(m_listener, nullString());
}

void WebSocketServer::sendMessage(WebSocketMessageHandler::Connection connection, const String& message)
{
    ASSERT(connection);
    RELEASE_LOG(WebDriverBiDi, "Sending message: %s", makeUTF8CString(message));
    sendTextMessage(connection.get(), asBytes(makeUTF8CString(message).span()));
}

void WebSocketServer::disconnect()
{
    if (!m_soupServer)
        return;

    for (const auto& connection : m_connectionToSession.keys()) {
        if (!connection)
            continue;
        g_signal_handlers_disconnect_by_data(connection.get(), this);
    }
    for (const auto& connection : m_staticConnections)
        g_signal_handlers_disconnect_by_data(connection.get(), this);

    for (const auto& connection : m_staticConnections) {
        if (!connection)
            continue;
        g_signal_handlers_disconnect_by_data(connection.get(), this);
    }

    soup_server_disconnect(m_soupServer.get());
    m_connectionToSession.clear();
    m_staticConnections.clear();
    if (m_listener)
        m_listener->resources.clear();
    m_soupServer = nullptr;
}

void WebSocketServer::closeSessionConnection(const WebSocketMessageHandler::Connection& connection)
{
    auto* webSocket = connection.get();
    if (!webSocket)
        return;

    g_signal_handlers_disconnect_by_data(webSocket, this);
    if (soup_websocket_connection_get_state(webSocket) == SOUP_WEBSOCKET_STATE_CLOSED)
        return;

    // The server holds the only reference to the connection, and dropping it closes the stream
    // at once, without the closing handshake. Keep a reference until the connection is closed.
    g_object_ref(webSocket);
    g_signal_connect(webSocket, "closed", G_CALLBACK(+[](SoupWebsocketConnection* closedWebSocket, gpointer) {
        g_object_unref(closedWebSocket);
    }), nullptr);

    // The closing handshake has started already if the client began it.
    if (soup_websocket_connection_get_state(webSocket) == SOUP_WEBSOCKET_STATE_OPEN)
        soup_websocket_connection_close(webSocket, SOUP_WEBSOCKET_CLOSE_NORMAL, nullptr);
}

} // namespace WebDriver
