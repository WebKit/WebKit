/*
 *  Copyright (C) 2003-2023 Apple Inc. All rights reserved.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Library General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Library General Public License for more details.
 *
 *  You should have received a copy of the GNU Library General Public License
 *  along with this library; see the file COPYING.LIB.  If not, write to
 *  the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 *  Boston, MA 02110-1301, USA.
 *
 */

#include "config.h"
#include "CommonIdentifiers.h"

#include "BuiltinNames.h"
#include "IdentifierInlines.h"
#include "SmallStrings.h"
#include <wtf/TZoneMallocInlines.h>

namespace JSC {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CommonIdentifiers);

#define INITIALIZE_PROPERTY_NAME(name) , name { Identifier::fromString(#name ""_s) }
#define INITIALIZE_KEYWORD(name) , name##Keyword(Identifier::fromString(#name ""_s))
#define INITIALIZE_PRIVATE_NAME(name) , name##PrivateName(m_builtinNames->name##PrivateName())
#define INITIALIZE_SYMBOL(name) , name##Symbol(m_builtinNames->name##Symbol())
#define INITIALIZE_PRIVATE_FIELD_NAME(name) , name##PrivateField(Identifier::fromString("#" #name ""_s))

Lock CommonIdentifiers::s_sharedLock;
SUPPRESS_UNCOUNTED_LOCAL const CommonIdentifiers* CommonIdentifiers::s_shared;

Ref<const CommonIdentifiers> CommonIdentifiers::ensureShared()
{
    Locker locker { s_sharedLock };
    if (!s_shared) {
        // A VM interns on the order of two thousand identifiers while starting up: CommonIdentifiers,
        // BuiltinNames, SmallStrings, and whatever the embedder adds on top. In a process that has no
        // atoms yet, the shared atom string table would rehash its way up to that size, so size it once
        // up front instead. Otherwise, most of these identifiers are already in the table.
        AtomStringImpl::reserveTableCapacityIfEmpty(2048);
        s_shared = new CommonIdentifiers;
    }
    // ref() takes s_sharedLock, so increment the reference count directly.
    ++s_shared->m_refCount;
    return adoptRef(*s_shared);
}

void CommonIdentifiers::ref() const
{
    Locker locker { s_sharedLock };
    ASSERT(m_refCount);
    ++m_refCount;
}

void CommonIdentifiers::deref() const
{
    {
        Locker locker { s_sharedLock };
        ASSERT(m_refCount);
        if (--m_refCount)
            return;
        ASSERT(s_shared == this);
        s_shared = nullptr;
    }
    delete this;
}

CommonIdentifiers::CommonIdentifiers()
    : nullIdentifier()
    , emptyIdentifier(Identifier::EmptyIdentifierFlag::EmptyIdentifier)
    , underscoreProto(Identifier::fromString("__proto__"_s))
    , useStrictIdentifier(Identifier::fromString("use strict"_s))
    , negativeOneIdentifier(Identifier::fromString("-1"_s))
    , usingIdentifier(Identifier::fromString("using"_s))
    , derefIdentifier(Identifier::fromString("deref"_s))
    , andIdentifier(Identifier::fromString("and"_s))
    , orIdentifier(Identifier::fromString("or"_s))
    , xorIdentifier(Identifier::fromString("xor"_s))
    , unionIdentifier(Identifier::fromString("union"_s))
    , m_builtinNames(makeUnique<BuiltinNames>(this))
    , m_smallStringAtoms(makeUnique<SmallStringAtoms>())
    JSC_PARSER_PRIVATE_NAMES(INITIALIZE_PRIVATE_NAME)
    JSC_COMMON_IDENTIFIERS_EACH_KEYWORD(INITIALIZE_KEYWORD)
    JSC_COMMON_IDENTIFIERS_EACH_PROPERTY_NAME(INITIALIZE_PROPERTY_NAME)
    JSC_COMMON_PRIVATE_IDENTIFIERS_EACH_WELL_KNOWN_SYMBOL(INITIALIZE_SYMBOL)
    JSC_COMMON_PRIVATE_IDENTIFIERS_EACH_EXPLICIT_RESOURCE_MANAGEMENT_WELL_KNOWN_SYMBOL(INITIALIZE_SYMBOL)
    JSC_COMMON_IDENTIFIERS_EACH_PRIVATE_FIELD(INITIALIZE_PRIVATE_FIELD_NAME)
{
}

CommonIdentifiers::~CommonIdentifiers() = default;

} // namespace JSC
