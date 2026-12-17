/*
 * Copyright (C) 2010 University of Szeged
 * Copyright (C) 2010 Renata Hodovan (hodovan@inf.u-szeged.hu)
 * Copyright (C) 2012-2023 Apple Inc. All rights reserved.
 * All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY UNIVERSITY OF SZEGED ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL UNIVERSITY OF SZEGED OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "RegExpCache.h"

#include "HeapCellInlines.h"
#include "StrongInlines.h"
#include "WeakInlines.h"
#include <wtf/TZoneMallocInlines.h>

namespace JSC {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RegExpCache);

RegExp* RegExpCache::lookup(VM& vm, const WTF::String& patternString, OptionSet<Yarr::Flags> flags)
{
    return lookup(vm, patternString.impl(), flags);
}

RegExp* RegExpCache::lookup(VM&, StringImpl* patternString, OptionSet<Yarr::Flags> flags)
{
    Locker locker { m_lock };
    SUPPRESS_UNCOUNTED_ARG RegExpKey key(flags, patternString);
    return m_weakCache.get(key);
}

template<typename CharacterType>
struct RegExpPatternCharacters {
    std::span<const CharacterType> characters;
    OptionSet<Yarr::Flags> flags;
    unsigned hash;
};

struct RegExpPatternCharactersTranslator {
    template<typename CharacterType>
    static unsigned hash(const RegExpPatternCharacters<CharacterType>& key) { return key.hash; }

    template<typename CharacterType>
    static bool equal(const RegExpKey& key, const RegExpPatternCharacters<CharacterType>& characters)
    {
        return key.flagsValue == characters.flags && key.pattern && WTF::equal(key.pattern.get(), characters.characters);
    }
};

template<typename CharacterType>
RegExp* RegExpCache::lookupCharacters(std::span<const CharacterType> pattern, OptionSet<Yarr::Flags> flags)
{
    RegExpPatternCharacters<CharacterType> key { pattern, flags, StringHasher::computeHashAndMaskTop8Bits(pattern) };
    Locker locker { m_lock };
    return m_weakCache.get<RegExpPatternCharactersTranslator>(key);
}

RegExp* RegExpCache::lookup(StringView pattern, OptionSet<Yarr::Flags> flags)
{
    if (pattern.is8Bit())
        return lookupCharacters(pattern.span8(), flags);
    return lookupCharacters(pattern.span16(), flags);
}

RegExp* RegExpCache::lookupOrCreate(VM& vm, const String& patternString, OptionSet<Yarr::Flags> flags)
{
    RegExpKey key(flags, patternString);
    {
        Locker locker { m_lock };
        if (RegExp* regExp = m_weakCache.get(key))
            return regExp;
    }

    RegExp* regExp = RegExp::createWithoutCaching(vm, patternString, flags);
#if ENABLE(REGEXP_TRACING)
    vm.addRegExpToTrace(regExp);
#endif

    if (!regExp->isValid())
        return regExp;

    {
        Locker locker { m_lock };
        weakAdd(m_weakCache, key, Weak<RegExp>(regExp, this));
        return regExp;
    }
}

RegExp* RegExpCache::ensureEmptyRegExpSlow(VM& vm)
{
    RegExp* regExp = RegExp::create(vm, emptyString(), { });
    m_emptyRegExp = regExp;
    return regExp;
}

WeakHandleOwner::FinalizeResult RegExpCache::finalize(Handle<Unknown> handle, void*)
{
    Locker locker { m_lock };
    RegExp* regExp = static_cast<RegExp*>(handle.get().asCell());
    weakRemove(m_weakCache, regExp->key(), regExp);
    return FinalizeResult::KeepImpl;
}

void RegExpCache::addToStrongCache(RegExp* regExp)
{
    String pattern = regExp->pattern();
    if (pattern.length() > maxStrongCacheablePatternLength)
        return;

    m_strongCache[m_nextEntryInStrongCache] = regExp;
    m_nextEntryInStrongCache++;
    if (m_nextEntryInStrongCache == maxStrongCacheableEntries)
        m_nextEntryInStrongCache = 0;
}

void RegExpCache::deleteAllCode()
{
    m_strongCache.fill(nullptr);
    m_nextEntryInStrongCache = 0;

    Locker locker { m_lock };
    for (auto& [key, weakHandle] : m_weakCache) {
        RegExp* regExp = weakHandle.get();
        if (!regExp) // Skip zombies.
            continue;
        regExp->deleteCode();
    }
}

template<typename Visitor>
void RegExpCache::visitAggregateImpl(Visitor& visitor)
{
    for (auto cell : m_strongCache)
        visitor.appendUnbarriered(cell);
    visitor.appendUnbarriered(m_emptyRegExp);
}
DEFINE_VISIT_AGGREGATE(RegExpCache);

}
