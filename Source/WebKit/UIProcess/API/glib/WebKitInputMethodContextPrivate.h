/*
 * Copyright (C) 2019 Igalia S.L.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#include "WebKitInputMethodContext.h"
#include "WebKitWebView.h"
#include <WebCore/CompositionUnderline.h>
#include <span>
#include <wtf/Function.h>
#include <wtf/glib/GRefPtr.h>

struct _WebKitInputMethodUnderline {
    explicit _WebKitInputMethodUnderline(const WebCore::CompositionUnderline& underline)
        : underline(underline)
    {
    }

    _WebKitInputMethodUnderline(unsigned startOffset, unsigned endOffset)
    {
        underline.startOffset = startOffset;
        underline.endOffset = endOffset;
    }

    WebCore::CompositionUnderline underline;
};

const WebCore::CompositionUnderline& webkitInputMethodUnderlineGetCompositionUnderline(WebKitInputMethodUnderline*);
void webkitInputMethodContextSetWebView(WebKitInputMethodContext*, WebKitWebView*);
WebKitWebView* webkitInputMethodContextGetWebView(WebKitInputMethodContext*);
void webkitInputMethodContextSetSurroundingRequestHandler(WebKitInputMethodContext*, Function<void(GRefPtr<GTask>&&)>&&);
void webkitInputMethodContextSurroundingRequestSucceeded(GTask*, std::span<const char> text, unsigned cursorIndex, unsigned selectionIndex);
