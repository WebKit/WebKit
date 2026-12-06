/*
 * Copyright (C) 2019 Sony Interactive Entertainment Inc.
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
#include "HTTPServer.h"

#include "Logging.h"
#include <wtf/text/StringBuilder.h>

namespace WebDriver {

bool HTTPServer::listen(const std::optional<RefPtr<StringImpl>>& host, unsigned port)
{
    auto& endpoint = RemoteInspectorSocketEndpoint::singleton();

    if (auto id = endpoint.listenInet(host ? makeUTF8CString(*host) : UTF8CString { }, port, *this)) {
        m_server = id;
        return true;
    }
    return false;
}

void HTTPServer::disconnect()
{
    auto& endpoint = RemoteInspectorSocketEndpoint::singleton();
    endpoint.disconnect(m_server.value());
}

std::optional<ConnectionID> HTTPServer::doAccept(RemoteInspectorSocketEndpoint& endpoint, PlatformSocketType socket)
{
    if (auto id = endpoint.createClient(socket, m_requestHandler)) {
        m_requestHandler.connect(id.value());
        return id;
    }

    return std::nullopt;
}

void HTTPServer::didChangeStatus(RemoteInspectorSocketEndpoint&, ConnectionID, RemoteInspectorSocketEndpoint::Listener::Status status)
{
    if (status == Status::Closed)
        m_server = std::nullopt;
}

void HTTPRequestHandler::connect(ConnectionID id)
{
    m_client = id;
    reset();
}

void HTTPRequestHandler::reset()
{
    m_parser = { };
}

static RefPtr<StringImpl> headerValue(const Vector<RefPtr<StringImpl>>& headers, ASCIILiteral name)
{
    for (const auto& header : headers) {
        if (length(header) > name.length() && codeUnitAt(header, name.length()) == ':' && startsWithIgnoringASCIICase(header, name))
            return trim(substring(header, name.length() + 1), isASCIIWhitespace<char16_t>);
    }
    return nullptr;
}

void HTTPRequestHandler::didReceive(RemoteInspectorSocketEndpoint&, ConnectionID, Vector<uint8_t>&& data)
{
    switch (m_parser.parse(WTF::move(data))) {
    case HTTPParser::Phase::Complete: {
        auto message = m_parser.pullMessage();
        auto& headers = message.requestHeaders;
        auto hostHeader = headerValue(headers, "Host"_s);
        auto originHeader = headerValue(headers, "Origin"_s);
        auto contentTypeHeader = headerValue(headers, "Content-Type"_s);
        auto result = validateRequestHeaders(hostHeader.get(), originHeader.get(), message.method.get(), contentTypeHeader.get());
        if (!result) {
            RELEASE_LOG_ERROR(WebDriverClassic, "Rejected HTTP request: %s", makeUTF8CString(result.error()));
            sendResponse(rejectedRequestResponse(result.error().get()));
            return;
        }

        HTTPRequestHandler::Request request {
            message.method,
            message.path,
            reinterpret_cast<const char*>(message.requestBody.span().data()),
            static_cast<size_t>(message.requestBody.size())
        };

        handleRequest(WTF::move(request), [this](HTTPRequestHandler::Response&& response) {
            sendResponse(WTF::move(response));
        });
        break;
    }
    case HTTPParser::Phase::Error: {
        HTTPRequestHandler::Response response {
            400,
            "text/html; charset=utf-8"_s,
            "<h1>Bad client</h1> Invalid HTML format"_s,
        };
        sendResponse(WTF::move(response));
        return;
    }
    default:
        return;
    }
}

void HTTPRequestHandler::sendResponse(HTTPRequestHandler::Response&& response)
{
    auto& endpoint = RemoteInspectorSocketEndpoint::singleton();
    endpoint.send(m_client.value(), utf8Bytes(packHTTPMessage(WTF::move(response))));
    reset();
}

RefPtr<StringImpl> HTTPRequestHandler::packHTTPMessage(HTTPRequestHandler::Response&& response) const
{
    StringBuilder builder;
    auto EOL = "\r\n"_s;

    builder.append("HTTP/1.0 "_s, response.statusCode, ' ', response.statusCode == 200 ? "OK"_s : "ERROR"_s, EOL);

    if (!response.data.isNull()) {
        builder.append("Content-Type: "_s, response.contentType, EOL,
            "Content-Length: "_s, response.data.length(), EOL,
            "Cache-Control: no-cache"_s, EOL);
    }

    builder.append(EOL);

    if (!response.data.isNull())
        builder.append(StringImpl::fromUTF8(response.data.span()));

    return builder.toString();
}

void HTTPRequestHandler::didClose(RemoteInspectorSocketEndpoint&, ConnectionID)
{
    m_client = std::nullopt;
    reset();
}

} // namespace WebDriver
