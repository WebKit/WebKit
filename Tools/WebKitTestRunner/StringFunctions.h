/*
 * Copyright (C) 2010-2020 Apple Inc. All rights reserved.
 * Copyright (C) 2010 University of Szeged. All rights reserved.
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

#include "JSBasics.h"
#include <WebKit/WKRetainPtr.h>
#include <WebKit/WKString.h>
#include <WebKit/WKStringPrivate.h>
#include <WebKit/WKURL.h>
#include <string>
#include <wtf/Platform.h>
#include <wtf/StdLibExtras.h>
#include <wtf/UniqueArray.h>
#include <wtf/Vector.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/WTFString.h>

namespace WTR {

WKRetainPtr<WKStringRef> toWKString(JSContextRef, JSValueRef);
RefPtr<StringImpl> toWTFString(JSContextRef, JSValueRef);

inline WKRetainPtr<WKStringRef> toWK(JSStringRef string)
{
    return adoptWK(WKStringCreateWithJSString(string));
}

inline WKRetainPtr<WKStringRef> toWK(const RefPtr<OpaqueJSString>& string)
{
    return toWK(string.get());
}

inline WKRetainPtr<WKStringRef> toWK(const char* string)
{
    return adoptWK(WKStringCreateWithUTF8CString(string));
}

inline WKRetainPtr<WKStringRef> toWK(const std::string& string)
{
    return toWK(string.c_str());
}

inline WKRetainPtr<WKStringRef> toWK(const WTF::UTF8CString& string)
{
    return adoptWK(WKStringCreateWithUTF8CString(string.legacyCStringPointer()));
}

inline WKRetainPtr<WKStringRef> toWK(StringImpl* string)
{
    return toWK(makeUTF8CString(string));
}

inline WKRetainPtr<WKURLRef> toWKURL(const WTF::UTF8CString& string)
{
    return adoptWK(WKURLCreateWithUTF8CString(string.legacyCStringPointer()));
}

inline WKRetainPtr<WKURLRef> toWKURL(StringImpl* string)
{
    return toWKURL(makeUTF8CString(string));
}

inline WKRetainPtr<WKURLRef> toWKURL(WKURLRef baseURL, StringImpl* relativeURL)
{
    return adoptWK(WKURLCreateWithBaseURL(baseURL, makeUTF8CString(relativeURL).legacyCStringPointer()));
}

inline RefPtr<OpaqueJSString> toJS(WKStringRef string)
{
    return adoptRef(WKStringCopyJSString(string));
}

inline RefPtr<OpaqueJSString> toJS(const WKRetainPtr<WKStringRef>& string)
{
    return toJS(string.get());
}

inline std::string toSTD(WKStringRef string)
{
    size_t bufferSize = WKStringGetMaximumUTF8CStringSize(string);
    auto buffer = makeUniqueWithoutFastMallocCheck<char[]>(bufferSize);
    size_t stringLength = WKStringGetUTF8CString(string, buffer.get(), bufferSize);
    return std::string(buffer.get(), stringLength - 1);
}

inline std::string toSTD(const WKRetainPtr<WKStringRef>& string)
{
    return toSTD(string.get());
}

inline RefPtr<StringImpl> toWTFString(WKStringRef string)
{
    if (!string)
        return nullString();
    size_t bufferSize = WKStringGetMaximumUTF8CStringSize(string);
    auto buffer = makeUniqueWithoutFastMallocCheck<char[]>(bufferSize);
    size_t stringLength = WKStringGetUTF8CStringNonStrict(string, buffer.get(), bufferSize);
    if (!stringLength)
        return "(null)"_si;
    return StringImpl::fromUTF8WithLatin1Fallback({ buffer.get(), stringLength - 1 });
}
    
inline RefPtr<StringImpl> toWTFString(const WKRetainPtr<WKStringRef>& string)
{
    return toWTFString(string.get());
}

inline RefPtr<StringImpl> toWTFString(JSStringRef string)
{
    return toWTFString(toWK(string));
}

inline RefPtr<StringImpl> toWTFString(const RefPtr<OpaqueJSString>& string)
{
    return toWTFString(string.get());
}

inline RefPtr<StringImpl> toWTFString(const std::string& string)
{
    return StringImpl::fromUTF8(string.c_str());
}

inline WKRetainPtr<WKStringRef> toWKString(JSContextRef context, JSValueRef value)
{
    return toWK(createJSString(context, value).get());
}

inline RefPtr<StringImpl> toWTFString(JSContextRef context, JSValueRef value)
{
    // FIXME: Could make this efficient by using the WTFString inside OpaqueJSString if we wanted to.
    return toWTFString(createJSString(context, value));
}

template<typename StringType>
inline Vector<StringType> split(const StringType& string, char delimiter)
{
    Vector<StringType> result;

    size_t i = 0;
    while (i < string.size()) {
        auto foundIndex = string.find_first_of(delimiter, i);

        if (foundIndex != i)
            result.append(string.substr(i, foundIndex - i));

        if (foundIndex == StringType::npos)
            break;

        i = foundIndex + 1;
    }

    return result;
}

inline RefPtr<StringImpl> stripTrailingSpacesAddNewline(StringImpl* string)
{
    StringBuilder builder;
    for (auto line : StringView(string).splitAllowingEmptyEntries('\n')) {
        while (line.endsWith(' '))
            line = line.left(line.length() - 1);
        builder.append(line, '\n');
    }
    return builder.toString();
}

inline RefPtr<StringImpl> addLeadingSpaceStripTrailingSpacesAddNewline(StringImpl* string)
{
    auto result = stripTrailingSpacesAddNewline(string);
    return (isEmpty(result) || startsWith(result, '\n')) ? result : makeString(' ', result);
}

} // namespace WTR

namespace WTF {

template<> class StringTypeAdapter<WKStringRef> {
public:
    StringTypeAdapter(WKStringRef);
    unsigned length() const { return m_string ? WKStringGetLength(m_string) : 0; }
    bool is8Bit() const { return !m_string; }
    template<typename CharacterType> void writeTo(std::span<CharacterType>) const;

private:
    WKStringRef m_string;
};

inline StringTypeAdapter<WKStringRef>::StringTypeAdapter(WKStringRef string)
    : m_string { string }
{
}

template<> inline void StringTypeAdapter<WKStringRef>::writeTo<Latin1Character>(std::span<Latin1Character>) const
{
}

template<> inline void StringTypeAdapter<WKStringRef>::writeTo<char16_t>(std::span<char16_t> destination) const
{
    if (m_string)
        WKStringGetCharacters(m_string, reinterpret_cast<WKChar*>(destination.data()), WKStringGetLength(m_string));
}

}
