/*
 * Copyright (C) 2008-2021 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "SmallStrings.h"

#include "JSCJSValueInlines.h"
#include <mutex>
#include <wtf/NeverDestroyed.h>
#include <wtf/text/StringImpl.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace JSC {

SmallStrings::SmallStrings()
{
    static_assert(singleCharacterStringCount == sizeof(m_singleCharacterStrings) / sizeof(m_singleCharacterStrings[0]), "characters count is in sync with class usage");

    for (unsigned i = 0; i < singleCharacterStringCount; ++i)
        m_singleCharacterStrings[i] = nullptr;
}

void SmallStrings::initializeCommonStrings(VM& vm)
{
    ASSERT(!m_emptyString);
    m_emptyString = JSString::createEmptyString(vm);
    ASSERT(m_needsToBeVisited);

    static constexpr std::array namedStrings {
#define JSC_COMMON_STRINGS_ENTRY(name) std::pair { &SmallStrings::m_##name, #name ## _s },
        JSC_COMMON_STRINGS_EACH_NAME(JSC_COMMON_STRINGS_ENTRY)
#undef JSC_COMMON_STRINGS_ENTRY
        std::pair { &SmallStrings::m_objectStringStart, "[object "_s },
        std::pair { &SmallStrings::m_objectNullString, "[object Null]"_s },
        std::pair { &SmallStrings::m_objectUndefinedString, "[object Undefined]"_s },
        std::pair { &SmallStrings::m_objectObjectString, "[object Object]"_s },
        std::pair { &SmallStrings::m_objectArrayString, "[object Array]"_s },
        std::pair { &SmallStrings::m_objectFunctionString, "[object Function]"_s },
        std::pair { &SmallStrings::m_objectArgumentsString, "[object Arguments]"_s },
        std::pair { &SmallStrings::m_objectDateString, "[object Date]"_s },
        std::pair { &SmallStrings::m_objectRegExpString, "[object RegExp]"_s },
        std::pair { &SmallStrings::m_objectErrorString, "[object Error]"_s },
        std::pair { &SmallStrings::m_objectBooleanString, "[object Boolean]"_s },
        std::pair { &SmallStrings::m_objectNumberString, "[object Number]"_s },
        std::pair { &SmallStrings::m_objectStringString, "[object String]"_s },
        std::pair { &SmallStrings::m_boundPrefixString, "bound "_s },
        std::pair { &SmallStrings::m_notEqualString, "not-equal"_s },
        std::pair { &SmallStrings::m_timedOutString, "timed-out"_s },
        std::pair { &SmallStrings::m_okString, "ok"_s },
        std::pair { &SmallStrings::m_sentinelString, "$"_s },
        std::pair { &SmallStrings::m_fulfilledString, "fulfilled"_s },
        std::pair { &SmallStrings::m_rejectedString, "rejected"_s },
    };

    // The atoms behind these strings are the same for every VM since all threads share one atom
    // string table, so look them up once per process. Otherwise, every new VM would look all of them
    // up again, under the atom string table's lock, and VMs that start at the same time, like a
    // page's workers, would contend on it.
    struct Atoms {
        std::array<RefPtr<AtomStringImpl>, singleCharacterStringCount> singleCharacters;
        std::array<RefPtr<AtomStringImpl>, namedStrings.size()> named;
    };
    static LazyNeverDestroyed<Atoms> atoms;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        atoms.construct();
        for (unsigned i = 0; i < singleCharacterStringCount; ++i) {
            std::array<const Latin1Character, 1> string = { static_cast<Latin1Character>(i) };
            atoms->singleCharacters[i] = AtomStringImpl::add(string);
        }
        for (size_t i = 0; i < namedStrings.size(); ++i)
            atoms->named[i] = AtomStringImpl::add(namedStrings[i].second);
    });

    for (unsigned i = 0; i < singleCharacterStringCount; ++i) {
        ASSERT(!m_singleCharacterStrings[i]);
        m_singleCharacterStrings[i] = JSString::createHasOtherOwner(vm, Ref { *atoms->singleCharacters[i] });
        ASSERT(m_needsToBeVisited);
    }

    for (size_t i = 0; i < namedStrings.size(); ++i) {
        ASSERT(!(this->*namedStrings[i].first));
        this->*namedStrings[i].first = JSString::create(vm, Ref { *atoms->named[i] });
        ASSERT(m_needsToBeVisited);
    }

    setIsInitialized(true);
}

template<typename Visitor>
void SmallStrings::visitStrongReferences(Visitor& visitor)
{
    m_needsToBeVisited = false;
    visitor.appendUnbarriered(m_emptyString);
    for (unsigned i = 0; i <= maxSingleCharacterString; ++i)
        visitor.appendUnbarriered(m_singleCharacterStrings[i]);
#define JSC_COMMON_STRINGS_ATTRIBUTE_VISIT(name) visitor.appendUnbarriered(m_##name);
    JSC_COMMON_STRINGS_EACH_NAME(JSC_COMMON_STRINGS_ATTRIBUTE_VISIT)
#undef JSC_COMMON_STRINGS_ATTRIBUTE_VISIT
    visitor.appendUnbarriered(m_objectStringStart);
    visitor.appendUnbarriered(m_objectNullString);
    visitor.appendUnbarriered(m_objectUndefinedString);
    visitor.appendUnbarriered(m_objectObjectString);
    visitor.appendUnbarriered(m_objectArrayString);
    visitor.appendUnbarriered(m_objectFunctionString);
    visitor.appendUnbarriered(m_objectArgumentsString);
    visitor.appendUnbarriered(m_objectDateString);
    visitor.appendUnbarriered(m_objectRegExpString);
    visitor.appendUnbarriered(m_objectErrorString);
    visitor.appendUnbarriered(m_objectBooleanString);
    visitor.appendUnbarriered(m_objectNumberString);
    visitor.appendUnbarriered(m_objectStringString);
    visitor.appendUnbarriered(m_boundPrefixString);
    visitor.appendUnbarriered(m_notEqualString);
    visitor.appendUnbarriered(m_timedOutString);
    visitor.appendUnbarriered(m_okString);
    visitor.appendUnbarriered(m_sentinelString);
    visitor.appendUnbarriered(m_fulfilledString);
    visitor.appendUnbarriered(m_rejectedString);
}

template void SmallStrings::visitStrongReferences(AbstractSlotVisitor&);
template void SmallStrings::visitStrongReferences(SlotVisitor&);

SmallStrings::~SmallStrings() = default;

Ref<AtomStringImpl> SmallStrings::singleCharacterStringRep(unsigned char character)
{
    if (m_isInitialized) [[likely]]
        return *static_cast<AtomStringImpl*>(const_cast<StringImpl*>(m_singleCharacterStrings[character]->tryGetValueImpl()));
    std::array<const Latin1Character, 1> string = { static_cast<Latin1Character>(character) };
    return AtomStringImpl::add(string).releaseNonNull();
}

AtomStringImpl* SmallStrings::existingSingleCharacterStringRep(unsigned char character)
{
    if (!m_isInitialized) [[unlikely]]
        return nullptr;
    return static_cast<AtomStringImpl*>(const_cast<StringImpl*>(m_singleCharacterStrings[character]->tryGetValueImpl()));
}

} // namespace JSC

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
