/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#pragma once

#include <wtf/NeverDestroyed.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/AtomStrings.h>

namespace WebCore {

#define WEBCORE_COMMON_ATOM_STRINGS_FOR_EACH_KEYWORD(macro) \
    macro(all, "all") \
    macro(any, "any") \
    macro(applicationXHTMLContentType, "application/xhtml+xml") \
    macro(applicationXMLContentType, "application/xml") \
    macro(applicationOctetStream, "application/octet-stream") \
    macro(auto, "auto") \
    macro(captions, "captions")                             \
    macro(closerequest, "closerequest") \
    macro(commentary, "commentary") \
    macro(cssContentType, "text/css") \
    macro(date, "date") \
    macro(email, "email") \
    macro(hint, "hint") \
    macro(imageSVGContentType, "image/svg+xml") \
    macro(ltr, "ltr") \
    macro(manual, "manual") \
    macro(mixed, "mixed") \
    macro(none, "none") \
    macro(off, "off") \
    macro(on, "on") \
    macro(other, "other") \
    macro(pickerSelect, "picker(select)") \
    macro(plaintextOnly, "plaintext-only") \
    macro(print, "print") \
    macro(reset, "reset") \
    macro(rtl, "rtl") \
    macro(screen, "screen") \
    macro(submit, "submit") \
    macro(subtitles, "subtitles") \
    macro(tel, "tel") \
    macro(text, "text") \
    macro(textHTMLContentType, "text/html") \
    macro(textPlainContentType, "text/plain") \
    macro(textXMLContentType, "text/xml") \
    macro(xml, "xml") \
    macro(xmlns, "xmlns")


#define DEFINE_COMMON_ATOM(atomName, atomValue) \
    NODELETE inline const AtomString& atomName ## Atom() \
    { \
        static NeverDestroyed<const AtomString> atom(ASCIILiteral { atomValue }); \
        return atom; \
    }

WEBCORE_COMMON_ATOM_STRINGS_FOR_EACH_KEYWORD(DEFINE_COMMON_ATOM)

#undef DEFINE_COMMON_ATOM

inline const AtomString& detailAtom() { return WTF::AtomStrings::detailAtom(); }
inline const AtomString& falseAtom() { return WTF::AtomStrings::falseAtom(); }
inline const AtomString& monthAtom() { return WTF::AtomStrings::monthAtom(); }
inline const AtomString& numberAtom() { return WTF::AtomStrings::numberAtom(); }
inline const AtomString& searchAtom() { return WTF::AtomStrings::searchAtom(); }
inline const AtomString& starAtom() { return WTF::AtomStrings::singleCharacterAtom('*'); }
inline const AtomString& timeAtom() { return WTF::AtomStrings::timeAtom(); }
inline const AtomString& trueAtom() { return WTF::AtomStrings::trueAtom(); }
inline const AtomString& urlAtom() { return WTF::AtomStrings::urlAtom(); }
inline const AtomString& weekAtom() { return WTF::AtomStrings::weekAtom(); }

} // namespace WebCore
