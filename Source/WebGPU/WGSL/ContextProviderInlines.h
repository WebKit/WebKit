/*
 * Copyright (c) 2023 Apple Inc. All rights reserved.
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

#pragma once

#include "ASTIdentifier.h"
#include "ContextProvider.h"

namespace WGSL {

template<typename Value>
ContextProvider<Value>::Context::Context(const Context* parent, const ContextMap* fallbackMap)
    : m_parent(parent)
    , m_fallbackMap(fallbackMap)
{
}

inline StringImpl* contextLookupKey(StringImpl* name) { return name; }
inline StringImpl* contextLookupKey(const AST::Identifier& name) { return name.id(); }

template<typename Value>
template<typename Name>
const Value* ContextProvider<Value>::Context::lookup(const Name& name) const
{
    if (!m_map.isEmpty()) {
        auto it = m_map.find(contextLookupKey(name));
        if (it != m_map.end())
            return &it->value;
    }
    if (m_parent)
        return m_parent->lookup(name);
    if (m_fallbackMap) {
        auto it = m_fallbackMap->find(contextLookupKey(name));
        if (it != m_fallbackMap->end())
            return &it->value;
    }
    return nullptr;
}

template<typename Value>
const Value* ContextProvider<Value>::Context::add(RefPtr<StringImpl>&& name, const Value& value)
{
    auto result = m_map.add(WTF::move(name), value);
    if (!result.isNewEntry) [[unlikely]]
        return nullptr;
    return &result.iterator->value;
}

template<typename Value>
ContextProvider<Value>::ContextScope::ContextScope(ContextProvider<Value>* provider)
    : m_provider(*provider)
    , m_previousContext(provider->m_context)
    , m_scopeContext(m_previousContext)
{
    m_provider.m_context = &m_scopeContext;
}

template<typename Value>
ContextProvider<Value>::ContextScope::ContextScope(ContextProvider<Value>* provider, const ContextMap* fallbackMap)
    : m_provider(*provider)
    , m_previousContext(provider->m_context)
    , m_scopeContext(m_previousContext, fallbackMap)
{
    m_provider.m_context = &m_scopeContext;
}

template<typename Value>
ContextProvider<Value>::ContextScope::~ContextScope()
{
    m_provider.m_context = m_previousContext;
}

template<typename Value>
ContextProvider<Value>::ContextProvider(const ContextMap* fallbackMap)
    : m_context(nullptr)
    , m_globalScope(this, fallbackMap)
{
}

template<typename Value>
const Value* ContextProvider<Value>::introduceVariable(RefPtr<StringImpl>&& name, const Value& value)
{
    return m_context->add(WTF::move(name), value);
}

template<typename Value>
auto ContextProvider<Value>::readVariable(StringImpl* name) const -> const Value*
{
    return m_context->lookup(name);
}

template<typename Value>
auto ContextProvider<Value>::readVariable(const AST::Identifier& name) const -> const Value*
{
    return m_context->lookup(name);
}

} // namespace WGSL
