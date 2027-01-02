/*
 * Copyright (C) 2022-2023 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "WebKitSharedExportMacros.h"
#include <wtf/ArgumentCoder.h>
#include <wtf/OptionSet.h>
#include <wtf/Ref.h>
#include <wtf/RetainPtr.h>
#if USE(CF)
#ifdef __swift__
#include <Security/SecTrust.h>
#else
typedef struct CF_BRIDGED_TYPE(id) __SecTrust *SecTrustRef;
#endif
#endif
#if USE(GLIB)
#include <wtf/glib/GRefPtr.h>
#endif

namespace EnumNamespace {
#if ENABLE(BOOL_ENUM)
enum class BoolEnumType : bool;
#endif
#if ENABLE(UINT16_ENUM)
enum class EnumType : uint16_t;
#endif
#if (ENABLE(OUTER_CONDITION)) && (ENABLE(INNER_CONDITION))
enum class InnerEnumType : uint8_t;
#endif
#if (ENABLE(OUTER_CONDITION)) && (!(ENABLE(INNER_CONDITION)))
enum class InnerBoolType : bool;
#endif
}

namespace JSC {
enum class Incredible;
}

namespace Namespace {
enum class SwiftEnum : uint8_t;
enum class SwiftBoolEnum : bool;
enum class SwiftOptionSet : uint16_t;
class ReturnRefClass;
class ConstMemberClass;
class ReturnConstRefClass;
class ReturnUniqueRefClass;
class CreateUsingUniqueRefClass;
struct EmptyConstructorStruct;
class EmptyConstructorWithIf;
#if ENABLE(TEST_FEATURE)
class ConditionalCommonClass;
#endif
class CommonClass;
class AnotherCommonClass;
#if ENABLE(OUTER_CONDITION)
class OuterClass;
#endif
#if !(ENABLE(OUTER_CONDITION))
class OtherOuterClass;
#endif
struct SwiftInner;
struct SwiftStruct;
class SwiftNode;
class SwiftLeaf;
class SwiftBase;
#if ENABLE(SWIFT_TYPE_CONDITION)
class SwiftDerived;
#endif
}

namespace Namespace::Subnamespace {
#if ENABLE(TEST_FEATURE)
struct StructName;
#endif
}

namespace Testing {
enum class StorageSize : uint8_t;
}

namespace WTF {
class Seconds;
class CreateUsingClass;
}

namespace WebCore {
class InheritsFrom;
class InheritanceGrandchild;
class TimingFunction;
class MoveOnlyBaseClass;
class MoveOnlyDerivedClass;
class ScrollingStateFrameHostingNode;
class ScrollingStateFrameHostingNodeWithStuffAfterTuple;
#if USE(APPKIT)
class AppKitControlSystemImage;
#endif
template<typename> class RectEdges;
class OpaqueTypeObject;
struct Amazing;
struct FrameIdentifierType;
struct TestIdentifierType;
}

namespace WebKit {
enum class TestKind : uint8_t;
class PlatformClass;
class CustomEncoded;
class LayerProperties;
#if USE(AVFOUNDATION)
class CoreIPCAVOutputContext;
#endif
class CoreIPCNSSomeFoundationType;
class CoreIPCclass NSSomeOtherFoundationType;
#if ENABLE(DATA_DETECTION)
class CoreIPCDDScannerResult;
#endif
class RValueWithFunctionCalls;
struct TestPoint;
class TestBase;
class TestDerived;
#if ENABLE(TEST_IPC_TYPE_CONDITION)
struct TestConditional;
#endif
class Fabulous;
class NotAnIdentifierTag;
struct SwiftAtomicTestIdentifierType;
struct TestAtomicIdentifierType;
}

enum class EnumWithoutNamespace : uint8_t;
enum class OptionSetEnumFirstCondition : uint32_t;
enum class OptionSetEnumLastCondition : uint32_t;
enum class OptionSetEnumAllCondition : uint32_t;
class WithoutNamespace;
class WithoutNamespaceWithAttributes;
struct SoftLinkedMember;
struct RequestEncodedWithBody;
struct RequestEncodedWithBodyRValue;
#if USE(SKIA)
class SkFooBar;
#endif

#if USE(CFBAR)
typedef struct __CFBar * CFBarRef;
#endif
#if USE(GLIB)
typedef struct _GFooBar GFooBar;
#endif
namespace IPC { template<typename> class ObjectIdentifierReference; };
namespace IPC { template<typename> class ObjectIdentifierWriteReference; };
namespace WebKit { using RemoteVideoFrameIdentifier = AtomicObjectIdentifier<RemoteVideoFrameIdentifierType>; };
namespace WebCore {
template<typename, typename> class ScrollSnapOffsetsInfo;
using FloatBoxExtent = ScrollSnapOffsetsInfo<float, double>;
}
namespace WebKit {
using RemoteVideoFrameReference = IPC::ObjectIdentifierReference<RemoteVideoFrameIdentifier>;
}
namespace WebKit {
using RemoteVideoFrameWriteReference = IPC::ObjectIdentifierWriteReference<RemoteVideoFrameIdentifier>;
}

namespace IPC {

class Decoder;
class Encoder;
class StreamConnectionEncoder;

#if ENABLE(TEST_FEATURE)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::Subnamespace::StructName> {
    static void encode(Encoder&, const Namespace::Subnamespace::StructName&);
    static void encode(OtherEncoder&, const Namespace::Subnamespace::StructName&);
    static std::optional<Namespace::Subnamespace::StructName> decode(Decoder&);
};
#endif

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::ReturnRefClass> {
    static void encode(Encoder&, const Namespace::ReturnRefClass&);
    static std::optional<Ref<Namespace::ReturnRefClass>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::ConstMemberClass> {
    static void encode(Encoder&, const Namespace::ConstMemberClass&);
    static std::optional<Ref<Namespace::ConstMemberClass>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::ReturnConstRefClass> {
    static void encode(Encoder&, const Namespace::ReturnConstRefClass&);
    static std::optional<Ref<const Namespace::ReturnConstRefClass>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::ReturnUniqueRefClass> {
    static void encode(Encoder&, const Namespace::ReturnUniqueRefClass&);
    static std::optional<UniqueRef<Namespace::ReturnUniqueRefClass>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::CreateUsingUniqueRefClass> {
    static void encode(Encoder&, const Namespace::CreateUsingUniqueRefClass&);
    static std::optional<UniqueRef<Namespace::CreateUsingUniqueRefClass>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::EmptyConstructorStruct> {
    static void encode(Encoder&, const Namespace::EmptyConstructorStruct&);
    static std::optional<Namespace::EmptyConstructorStruct> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::EmptyConstructorWithIf> {
    static void encode(Encoder&, const Namespace::EmptyConstructorWithIf&);
    static std::optional<Namespace::EmptyConstructorWithIf> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WithoutNamespace> {
    static void encode(Encoder&, const WithoutNamespace&);
    static std::optional<WithoutNamespace> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WithoutNamespaceWithAttributes> {
    static void encode(Encoder&, const WithoutNamespaceWithAttributes&);
    static void encode(OtherEncoder&, const WithoutNamespaceWithAttributes&);
    static std::optional<WithoutNamespaceWithAttributes> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::InheritsFrom> {
    static void encode(Encoder&, const WebCore::InheritsFrom&);
    static std::optional<WebCore::InheritsFrom> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::InheritanceGrandchild> {
    static void encode(Encoder&, const WebCore::InheritanceGrandchild&);
    static std::optional<WebCore::InheritanceGrandchild> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WTF::Seconds> {
    static void encode(Encoder&, const WTF::Seconds&);
    static std::optional<WTF::Seconds> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WTF::CreateUsingClass> {
    static void encode(Encoder&, const WTF::CreateUsingClass&);
    static std::optional<WTF::CreateUsingClass> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::FloatBoxExtent> {
    static void encode(Encoder&, const WebCore::FloatBoxExtent&);
    static std::optional<WebCore::FloatBoxExtent> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<SoftLinkedMember> {
    static void encode(Encoder&, const SoftLinkedMember&);
    static std::optional<SoftLinkedMember> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::TimingFunction> {
    static void encode(Encoder&, const WebCore::TimingFunction&);
    static std::optional<Ref<WebCore::TimingFunction>> decode(Decoder&);
};

#if ENABLE(TEST_FEATURE)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::ConditionalCommonClass> {
    static void encode(Encoder&, const Namespace::ConditionalCommonClass&);
    static std::optional<Namespace::ConditionalCommonClass> decode(Decoder&);
};
#endif

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::CommonClass> {
    static void encode(Encoder&, const Namespace::CommonClass&);
    static std::optional<Namespace::CommonClass> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::AnotherCommonClass> {
    static void encode(Encoder&, const Namespace::AnotherCommonClass&);
    static std::optional<Ref<Namespace::AnotherCommonClass>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::MoveOnlyBaseClass> {
    static void encode(Encoder&, WebCore::MoveOnlyBaseClass&&);
    static std::optional<WebCore::MoveOnlyBaseClass> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::MoveOnlyDerivedClass> {
    static void encode(Encoder&, WebCore::MoveOnlyDerivedClass&&);
    static std::optional<WebCore::MoveOnlyDerivedClass> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::PlatformClass> {
    static void encode(Encoder&, const WebKit::PlatformClass&);
    static std::optional<WebKit::PlatformClass> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::CustomEncoded> {
    static void encode(Encoder&, const WebKit::CustomEncoded&);
    static std::optional<WebKit::CustomEncoded> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::LayerProperties> {
    static void encode(Encoder&, const WebKit::LayerProperties&);
    static std::optional<WebKit::LayerProperties> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::TemplateTest<WebKit::Fabulous>> {
    static void encode(Encoder&, const WebKit::TemplateTest<WebKit::Fabulous>&);
    static std::optional<WebKit::TemplateTest<WebKit::Fabulous>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::TemplateTest<WebCore::Amazing>> {
    static void encode(Encoder&, const WebKit::TemplateTest<WebCore::Amazing>&);
    static std::optional<WebKit::TemplateTest<WebCore::Amazing>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::TemplateTest<JSC::Incredible>> {
    static void encode(Encoder&, const WebKit::TemplateTest<JSC::Incredible>&);
    static std::optional<WebKit::TemplateTest<JSC::Incredible>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::TemplateTest<Testing::StorageSize>> {
    static void encode(Encoder&, const WebKit::TemplateTest<Testing::StorageSize>&);
    static std::optional<WebKit::TemplateTest<Testing::StorageSize>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::ScrollingStateFrameHostingNode> {
    static void encode(Encoder&, const WebCore::ScrollingStateFrameHostingNode&);
    static std::optional<Ref<WebCore::ScrollingStateFrameHostingNode>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::ScrollingStateFrameHostingNodeWithStuffAfterTuple> {
    static void encode(Encoder&, const WebCore::ScrollingStateFrameHostingNodeWithStuffAfterTuple&);
    static std::optional<Ref<WebCore::ScrollingStateFrameHostingNodeWithStuffAfterTuple>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<RequestEncodedWithBody> {
    static void encode(Encoder&, const RequestEncodedWithBody&);
    static std::optional<RequestEncodedWithBody> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<RequestEncodedWithBodyRValue> {
    static void encode(Encoder&, RequestEncodedWithBodyRValue&&);
    static std::optional<RequestEncodedWithBodyRValue> decode(Decoder&);
};

#if USE(AVFOUNDATION)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::CoreIPCAVOutputContext> {
    static void encode(Encoder&, const WebKit::CoreIPCAVOutputContext&);
    static std::optional<WebKit::CoreIPCAVOutputContext> decode(Decoder&);
};
#endif

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::CoreIPCNSSomeFoundationType> {
    static void encode(Encoder&, const WebKit::CoreIPCNSSomeFoundationType&);
    static std::optional<WebKit::CoreIPCNSSomeFoundationType> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::CoreIPCclass NSSomeOtherFoundationType> {
    static void encode(Encoder&, const WebKit::CoreIPCclass NSSomeOtherFoundationType&);
    static std::optional<WebKit::CoreIPCclass NSSomeOtherFoundationType> decode(Decoder&);
};

#if ENABLE(DATA_DETECTION)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::CoreIPCDDScannerResult> {
    static void encode(Encoder&, const WebKit::CoreIPCDDScannerResult&);
    static std::optional<WebKit::CoreIPCDDScannerResult> decode(Decoder&);
};
#endif

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<CFFooRef> {
    static void encode(Encoder&, CFFooRef);
};
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<RetainPtr<CFFooRef>> {
    static void encode(Encoder&, const RetainPtr<CFFooRef>&);
    static std::optional<RetainPtr<CFFooRef>> decode(Decoder&);
};

#if USE(CFBAR)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<CFBarRef> {
    static void encode(Encoder&, CFBarRef);
    static void encode(StreamConnectionEncoder&, CFBarRef);
};
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<RetainPtr<CFBarRef>> {
    static void encode(Encoder&, const RetainPtr<CFBarRef>&);
    static void encode(StreamConnectionEncoder&, const RetainPtr<CFBarRef>&);
    static std::optional<RetainPtr<CFBarRef>> decode(Decoder&);
};
#endif

#if USE(CFSTRING)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<CFStringRef> {
    static void encode(Encoder&, CFStringRef);
    static void encode(StreamConnectionEncoder&, CFStringRef);
};
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<RetainPtr<CFStringRef>> {
    static void encode(Encoder&, const RetainPtr<CFStringRef>&);
    static void encode(StreamConnectionEncoder&, const RetainPtr<CFStringRef>&);
    static std::optional<RetainPtr<CFStringRef>> decode(Decoder&);
};
#endif

#if USE(SKIA)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<SkFooBar> {
    static void encode(Encoder&, const SkFooBar&);
    static void encode(OtherEncoder&, const SkFooBar&);
    static std::optional<SkFooBar> decode(Decoder&);
};
#endif

#if USE(GLIB)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<GRefPtr<GFooBar>> {
    static void encode(Encoder&, const GRefPtr<GFooBar>&);
    static std::optional<GRefPtr<GFooBar>> decode(Decoder&);
};
#endif

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::RValueWithFunctionCalls> {
    static void encode(Encoder&, WebKit::RValueWithFunctionCalls&&);
    static std::optional<WebKit::RValueWithFunctionCalls> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::RemoteVideoFrameReference> {
    static void encode(Encoder&, const WebKit::RemoteVideoFrameReference&);
    static void encode(StreamConnectionEncoder&, const WebKit::RemoteVideoFrameReference&);
    static std::optional<WebKit::RemoteVideoFrameReference> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::RemoteVideoFrameWriteReference> {
    static void encode(Encoder&, const WebKit::RemoteVideoFrameWriteReference&);
    static void encode(StreamConnectionEncoder&, const WebKit::RemoteVideoFrameWriteReference&);
    static std::optional<WebKit::RemoteVideoFrameWriteReference> decode(Decoder&);
};

#if ENABLE(OUTER_CONDITION)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::OuterClass> {
    static void encode(Encoder&, const Namespace::OuterClass&);
    static std::optional<Namespace::OuterClass> decode(Decoder&);
};
#endif

#if !(ENABLE(OUTER_CONDITION))
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::OtherOuterClass> {
    static void encode(Encoder&, const Namespace::OtherOuterClass&);
    static std::optional<Namespace::OtherOuterClass> decode(Decoder&);
};
#endif

#if USE(APPKIT)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::AppKitControlSystemImage> {
    static void encode(Encoder&, const WebCore::AppKitControlSystemImage&);
    static void encode(StreamConnectionEncoder&, const WebCore::AppKitControlSystemImage&);
    static std::optional<Ref<WebCore::AppKitControlSystemImage>> decode(Decoder&);
};
#endif

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::RectEdges<bool>> {
    static void encode(Encoder&, const WebCore::RectEdges<bool>&);
    static std::optional<WebCore::RectEdges<bool>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebCore::OpaqueTypeObject> {
    static void encode(Encoder&, const WebCore::OpaqueTypeObject&);
    static std::optional<WebCore::OpaqueTypeObject> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WTF::ObjectIdentifier<WebCore::FrameIdentifierType>> {
    static void encode(Encoder&, const WTF::ObjectIdentifier<WebCore::FrameIdentifierType>&);
    static std::optional<WTF::ObjectIdentifier<WebCore::FrameIdentifierType>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WTF::ObjectIdentifier<WebKit::NotAnIdentifierTag>> {
    static void encode(Encoder&, const WTF::ObjectIdentifier<WebKit::NotAnIdentifierTag>&);
    static std::optional<WTF::ObjectIdentifier<WebKit::NotAnIdentifierTag>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WTF::AtomicObjectIdentifier<WebKit::SwiftAtomicTestIdentifierType>> {
    static void encode(Encoder&, const WTF::AtomicObjectIdentifier<WebKit::SwiftAtomicTestIdentifierType>&);
    static std::optional<WTF::AtomicObjectIdentifier<WebKit::SwiftAtomicTestIdentifierType>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::SwiftInner> {
    static void encode(Encoder&, const Namespace::SwiftInner&);
    static std::optional<Namespace::SwiftInner> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::SwiftStruct> {
    static void encode(Encoder&, const Namespace::SwiftStruct&);
    static std::optional<Namespace::SwiftStruct> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::SwiftNode> {
    static void encode(Encoder&, const Namespace::SwiftNode&);
    static std::optional<Ref<Namespace::SwiftNode>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::SwiftLeaf> {
    static void encode(Encoder&, const Namespace::SwiftLeaf&);
    static std::optional<Ref<Namespace::SwiftLeaf>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::SwiftBase> {
    static void encode(Encoder&, const Namespace::SwiftBase&);
    static std::optional<Namespace::SwiftBase> decode(Decoder&);
};

#if ENABLE(SWIFT_TYPE_CONDITION)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<Namespace::SwiftDerived> {
    static void encode(Encoder&, const Namespace::SwiftDerived&);
    static std::optional<Namespace::SwiftDerived> decode(Decoder&);
};
#endif

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WTF::ObjectIdentifier<WebCore::TestIdentifierType>> {
    static void encode(Encoder&, const WTF::ObjectIdentifier<WebCore::TestIdentifierType>&);
    static std::optional<WTF::ObjectIdentifier<WebCore::TestIdentifierType>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType>> {
    static void encode(Encoder&, const WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType>&);
    static std::optional<WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType>> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::TestPoint> {
    static void encode(Encoder&, const WebKit::TestPoint&);
    static std::optional<WebKit::TestPoint> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::TestBase> {
    static void encode(Encoder&, const WebKit::TestBase&);
    static std::optional<WebKit::TestBase> decode(Decoder&);
};

template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::TestDerived> {
    static void encode(Encoder&, const WebKit::TestDerived&);
    static std::optional<WebKit::TestDerived> decode(Decoder&);
};

#if ENABLE(TEST_IPC_TYPE_CONDITION)
template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::TestConditional> {
    static void encode(Encoder&, const WebKit::TestConditional&);
    static std::optional<WebKit::TestConditional> decode(Decoder&);
};
#endif

} // namespace IPC


namespace WTF {

template<> WEBKIT_SHARED_EXPORT bool isValidEnum<EnumWithoutNamespace>(uint8_t);
#if ENABLE(UINT16_ENUM)
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<EnumNamespace::EnumType>(uint16_t);
#endif
template<> WEBKIT_SHARED_EXPORT bool isValidOptionSet<OptionSetEnumFirstCondition>(OptionSet<OptionSetEnumFirstCondition>);
template<> WEBKIT_SHARED_EXPORT bool isValidOptionSet<OptionSetEnumLastCondition>(OptionSet<OptionSetEnumLastCondition>);
template<> WEBKIT_SHARED_EXPORT bool isValidOptionSet<OptionSetEnumAllCondition>(OptionSet<OptionSetEnumAllCondition>);
#if (ENABLE(OUTER_CONDITION)) && (ENABLE(INNER_CONDITION))
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<EnumNamespace::InnerEnumType>(uint8_t);
#endif
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<Namespace::SwiftEnum>(uint8_t);
template<> WEBKIT_SHARED_EXPORT bool isValidOptionSet<Namespace::SwiftOptionSet>(OptionSet<Namespace::SwiftOptionSet>);
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<WebKit::TestKind>(uint8_t);

} // namespace WTF
