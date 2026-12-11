/*
 *  Copyright (C) 1999-2001 Harri Porten (porten@kde.org)
 *  Copyright (C) 2003-2018 Apple Inc. All rights reserved.
 *  Copyright (C) 2007 Samuel Weinig <sam@webkit.org>
 *  Copyright (C) 2009 Google, Inc. All rights reserved.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#pragma once

#include <JavaScriptCore/ErrorInstance.h>
#include <JavaScriptCore/JSDestructibleObject.h>
#include <JavaScriptCore/JSEmbedderArrayLike.h>
#include <WebCore/JSDOMGlobalObject.h>
#include <WebCore/NodeType.h>
#include <wtf/SignedPtr.h>

namespace JSC {
class Structure;
}

namespace WebCore {

class ScriptExecutionContext;

// JSC allows us to extend JSType. If the highest 3 bits are set, we can add any Object types and they are
// recognized as OtherObj in JSC. And we encode Node type into JSType if the given JSType is subclass of Node.
// offset | 7 | 6 | 5 | 4   3   2   1   0  |
// value  | 1 | 1 | 1 | Non-node DOM types |
// If the given JSType is a subclass of Node, the format is the following.
// offset | 7 | 6 | 5 | 4 | 3   2   1   0  |
// value  | 1 | 1 | 1 | 1 |    NodeType    |

static constexpr uint8_t JSEmbedderArrayLikeType        = JSC::EmbedderArrayLikeType;
static constexpr uint8_t JSDOMWrapperType                = 0b11101110;
static constexpr uint8_t JSEventType                     = 0b11101111;
static constexpr uint8_t JSNodeType                      = 0b11110000;
static constexpr uint8_t JSNodeTypeMask                  = 0b00001111;
static constexpr uint8_t JSTextNodeType                  = JSNodeType | std::to_underlying(NodeType::Text);
static constexpr uint8_t JSProcessingInstructionNodeType = JSNodeType | std::to_underlying(NodeType::ProcessingInstruction);
static constexpr uint8_t JSDocumentTypeNodeType          = JSNodeType | std::to_underlying(NodeType::DocumentType);
static constexpr uint8_t JSDocumentFragmentNodeType      = JSNodeType | std::to_underlying(NodeType::DocumentFragment);
static constexpr uint8_t JSDocumentWrapperType           = JSNodeType | std::to_underlying(NodeType::Document);
static constexpr uint8_t JSCommentNodeType               = JSNodeType | std::to_underlying(NodeType::Comment);
static constexpr uint8_t JSCDATASectionNodeType          = JSNodeType | std::to_underlying(NodeType::CDATASection);
static constexpr uint8_t JSAttrNodeType                  = JSNodeType | std::to_underlying(NodeType::Attribute);
static constexpr uint8_t JSElementType                   = 0b11110000 | std::to_underlying(NodeType::Element);

static_assert(JSDOMWrapperType > JSC::LastJSCObjectType, "JSC::JSType offers the highest bit.");
static_assert(JSEmbedderArrayLikeType > JSC::LastJSCObjectType, "EmbedderArrayLikeType must be above LastJSCObjectType.");
static_assert(JSEmbedderArrayLikeType != JSDOMWrapperType && JSC::EmbedderArrayLikeType != JSEventType, "EmbedderArrayLikeType must not collide with other WebCore types.");
static_assert(JSEmbedderArrayLikeType < JSNodeType, "EmbedderArrayLikeType must be below JSNodeType to avoid breaking node range checks.");
static_assert(lastNodeType <= JSNodeTypeMask, "NodeType should be represented in 4bit.");

class JSDOMObject : public JSC::JSDestructibleObject {
public:
    typedef JSC::JSDestructibleObject Base;

    template<typename, JSC::SubspaceAccess>
    static void subspaceFor(JSC::VM&) { RELEASE_ASSERT_NOT_REACHED(); }

    JSDOMGlobalObject* realm() const { return uncheckedDowncast<JSDOMGlobalObject>(JSC::JSNonFinalObject::realm()); }
    ScriptExecutionContext* scriptExecutionContext() const { return realm()->scriptExecutionContext(); }

protected:
    WEBCORE_EXPORT JSDOMObject(JSC::Structure*, JSC::JSGlobalObject&);
    WEBCORE_EXPORT void finishCreation(JSC::VM&);
};

template<typename ImplementationClass, typename PtrTraits = RawPtrTraits<ImplementationClass>>
class JSDOMWrapper : public JSDOMObject {
public:
    using Base = JSDOMObject;
    using DOMWrapped = ImplementationClass;

    ImplementationClass& wrapped() const LIFETIME_BOUND { return m_wrapped; }
    static constexpr ptrdiff_t offsetOfWrapped() { return OBJECT_OFFSETOF(JSDOMWrapper, m_wrapped); }
    constexpr static bool hasCustomPtrTraits() { return !std::is_same_v<PtrTraits, RawPtrTraits<ImplementationClass>>; };
    
protected:
    JSDOMWrapper(JSC::Structure* structure, JSC::JSGlobalObject& globalObject, Ref<ImplementationClass>&& impl)
        : Base(structure, globalObject)
        , m_wrapped(WTF::move(impl)) { }

private:
    const Ref<ImplementationClass, PtrTraits> m_wrapped;
};

template<typename ImplementationClass> struct JSDOMWrapperConverterTraits;

JSC::JSValue cloneAcrossWorlds(JSC::JSGlobalObject&, const JSDOMObject& owner, JSC::JSValue);

template<typename ImplementationClass>
class JSDOMEmbedderArrayLikeWrapper : public JSC::JSEmbedderArrayLike {
public:
    using Base = JSC::JSEmbedderArrayLike;
    using DOMWrapped = ImplementationClass;

    template<typename, JSC::SubspaceAccess>
    static void subspaceFor(JSC::VM&) { RELEASE_ASSERT_NOT_REACHED(); }

    JSDOMGlobalObject* realm() const { return uncheckedDowncast<JSDOMGlobalObject>(JSC::JSNonFinalObject::realm()); }
    ScriptExecutionContext* scriptExecutionContext() const { return realm()->scriptExecutionContext(); }

    ImplementationClass& wrapped() const LIFETIME_BOUND { return downcast<ImplementationClass>(embeddedArrayLike()); }
    constexpr static bool hasCustomPtrTraits() { return false; };

protected:
    JSDOMEmbedderArrayLikeWrapper(JSC::Structure* structure, JSC::JSGlobalObject& globalObject, Ref<ImplementationClass>&& impl)
        : Base(globalObject.vm(), structure, WTF::move(impl)) { }
};

// Wrapper base for IDL [Exception] interfaces (e.g. DOMException). It is a genuine
// JSC::ErrorInstance, so it has the [[ErrorData]] internal slot (Error.isError() returns
// true, Object.prototype.toString reports "Error"). It deliberately does not capture a JS
// stack trace: DOMException's WebIDL attributes and Error.prototype provide its surface.
template<typename ImplementationClass>
class JSDOMErrorWrapper : public JSC::ErrorInstance {
public:
    using Base = JSC::ErrorInstance;
    using DOMWrapped = ImplementationClass;

    template<typename, JSC::SubspaceAccess>
    static void subspaceFor(JSC::VM&) { RELEASE_ASSERT_NOT_REACHED(); }

    JSDOMGlobalObject* realm() const { return uncheckedDowncast<JSDOMGlobalObject>(JSC::JSNonFinalObject::realm()); }
    ScriptExecutionContext* scriptExecutionContext() const { return realm()->scriptExecutionContext(); }

    ImplementationClass& wrapped() const LIFETIME_BOUND { return m_wrapped; }
    static constexpr ptrdiff_t offsetOfWrapped() { return OBJECT_OFFSETOF(JSDOMErrorWrapper, m_wrapped); }
    constexpr static bool hasCustomPtrTraits() { return false; }

protected:
    JSDOMErrorWrapper(JSC::Structure* structure, JSC::JSGlobalObject& globalObject, Ref<ImplementationClass>&& impl)
        : Base(globalObject.vm(), structure, JSC::ErrorType::Error)
        , m_wrapped(WTF::move(impl)) { }

    void finishCreation(JSC::VM& vm)
    {
        // Capture a stack trace (so "stack" behaves as it does on a plain Error) but add no own
        // "message" property; DOMException exposes its name/message through WebIDL getters on
        // the prototype.
        Base::finishCreationForEmbedderError(vm);
    }

private:
    const Ref<ImplementationClass> m_wrapped;
};

} // namespace WebCore
