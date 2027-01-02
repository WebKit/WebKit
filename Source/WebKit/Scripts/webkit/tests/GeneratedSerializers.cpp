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

#include "config.h"
#include "GeneratedSerializers.h"
#include "GeneratedWebKitSecureCoding.h"
#include <wtf/IsIncreasing.h>

#include "CommonHeader.h"
#if ENABLE(TEST_FEATURE)
#include "CommonHeader.h"
#endif
#if USE(GLIB)
#include "CoreIPCGFooBar.h"
#endif
#include "CustomEncoded.h"
#if ENABLE(TEST_FEATURE)
#include "FirstMemberType.h"
#endif
#include "FooWrapper.h"
#include "FormDataReference.h"
#include "HeaderWithoutCondition"
#include "LayerProperties.h"
#include "RValueWithFunctionCalls.h"
#include "RemoteVideoFrameIdentifier.h"
#if ENABLE(TEST_FEATURE)
#include "SecondMemberType.h"
#endif
#if ENABLE(TEST_FEATURE)
#include "StructHeader.h"
#endif
#include "SwiftTypes.h"
#include "TemplateTest.h"
#include "TestBase.h"
#if ENABLE(TEST_IPC_TYPE_CONDITION)
#include "TestConditional.h"
#endif
#include "TestDerived.h"
#include "TestPoint.h"
#include <Namespace/ConstMemberClass.h>
#include <Namespace/CreateUsingUniqueRefClass.h>
#include <Namespace/EmptyConstructorStruct.h>
#include <Namespace/EmptyConstructorWithIf.h>
#if !(ENABLE(OUTER_CONDITION))
#include <Namespace/OtherOuterClass.h>
#endif
#if ENABLE(OUTER_CONDITION)
#include <Namespace/OuterClass.h>
#endif
#include <Namespace/ReturnConstRefClass.h>
#include <Namespace/ReturnRefClass.h>
#include <Namespace/ReturnUniqueRefClass.h>
#if USE(APPKIT)
#include <WebCore/AppKitControlSystemImage.h>
#endif
#include <WebCore/FloatBoxExtent.h>
#include <WebCore/InheritanceGrandchild.h>
#include <WebCore/InheritsFrom.h>
#include <WebCore/MoveOnlyBaseClass.h>
#include <WebCore/MoveOnlyDerivedClass.h>
#include <WebCore/OpaqueTypeObject.h>
#if USE(APPKIT)
#include <WebCore/ScrollbarTrackCornerSystemImageMac.h>
#endif
#include <WebCore/ScrollingStateFrameHostingNode.h>
#include <WebCore/ScrollingStateFrameHostingNodeWithStuffAfterTuple.h>
#include <WebCore/TimingFunction.h>
#include <wtf/CreateUsingClass.h>
#include <wtf/ObjectIdentifier.h>
#include <wtf/Seconds.h>
#if USE(AVFOUNDATION)
#include <pal/cocoa/AVFoundationSoftLink.h>
#endif
#if ENABLE(DATA_DETECTION)
#include <pal/cocoa/DataDetectorsCoreSoftLink.h>
#endif

template<uint64_t...> struct BitsInIncreasingOrder;
template<uint64_t onlyBit> struct BitsInIncreasingOrder<onlyBit> {
    static constexpr bool value = true;
};
template<uint64_t firstBit, uint64_t secondBit, uint64_t... remainingBits> struct BitsInIncreasingOrder<firstBit, secondBit, remainingBits...> {
    static constexpr bool value = firstBit == secondBit >> 1 && BitsInIncreasingOrder<secondBit, remainingBits...>::value;
};

template<bool, bool> struct VirtualTableAndRefCountOverhead;
template<> struct VirtualTableAndRefCountOverhead<true, true> : public RefCounted<VirtualTableAndRefCountOverhead<true, true>> {
    virtual ~VirtualTableAndRefCountOverhead() { }
};
template<> struct VirtualTableAndRefCountOverhead<false, true> : public RefCounted<VirtualTableAndRefCountOverhead<false, true>> { };
template<> struct VirtualTableAndRefCountOverhead<true, false> {
    virtual ~VirtualTableAndRefCountOverhead() { }
};
template<> struct VirtualTableAndRefCountOverhead<false, false> { };

IGNORE_WARNINGS_BEGIN("invalid-offsetof")

namespace IPC {


template<> struct ArgumentCoder<Namespace::OtherClass> {
    static void encode(Encoder&, const Namespace::OtherClass&);
    static std::optional<Namespace::OtherClass> decode(Decoder&);
};

template<> struct ArgumentCoder<Namespace::ClassWithMemberPrecondition> {
    static void encode(Encoder&, const Namespace::ClassWithMemberPrecondition&);
    static std::optional<Namespace::ClassWithMemberPrecondition> decode(Decoder&);
};

#if ENABLE(TEST_FEATURE)
void ArgumentCoder<Namespace::Subnamespace::StructName>::encode(Encoder& encoder, const Namespace::Subnamespace::StructName& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.firstMemberName)>, FirstMemberType>);
#if ENABLE(SECOND_MEMBER)
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.secondMemberName)>, SecondMemberType>);
#endif
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.nullableTestMember)>, RetainPtr<CFTypeRef>>);
    struct ShouldBeSameSizeAsStructName : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::Subnamespace::StructName>, false> {
        FirstMemberType firstMemberName;
#if ENABLE(SECOND_MEMBER)
        SecondMemberType secondMemberName;
#endif
        RetainPtr<CFTypeRef> nullableTestMember;
    };
    static_assert(sizeof(ShouldBeSameSizeAsStructName) == sizeof(Namespace::Subnamespace::StructName));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::Subnamespace::StructName, firstMemberName)
#if ENABLE(SECOND_MEMBER)
        , offsetof(Namespace::Subnamespace::StructName, secondMemberName)
#endif
        , offsetof(Namespace::Subnamespace::StructName, nullableTestMember)
    >);

    encoder << instance.firstMemberName;
#if ENABLE(SECOND_MEMBER)
    encoder << instance.secondMemberName;
#endif
    encoder << instance.nullableTestMember;
}

void ArgumentCoder<Namespace::Subnamespace::StructName>::encode(OtherEncoder& encoder, const Namespace::Subnamespace::StructName& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.firstMemberName)>, FirstMemberType>);
#if ENABLE(SECOND_MEMBER)
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.secondMemberName)>, SecondMemberType>);
#endif
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.nullableTestMember)>, RetainPtr<CFTypeRef>>);
    struct ShouldBeSameSizeAsStructName : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::Subnamespace::StructName>, false> {
        FirstMemberType firstMemberName;
#if ENABLE(SECOND_MEMBER)
        SecondMemberType secondMemberName;
#endif
        RetainPtr<CFTypeRef> nullableTestMember;
    };
    static_assert(sizeof(ShouldBeSameSizeAsStructName) == sizeof(Namespace::Subnamespace::StructName));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::Subnamespace::StructName, firstMemberName)
#if ENABLE(SECOND_MEMBER)
        , offsetof(Namespace::Subnamespace::StructName, secondMemberName)
#endif
        , offsetof(Namespace::Subnamespace::StructName, nullableTestMember)
    >);

    encoder << instance.firstMemberName;
#if ENABLE(SECOND_MEMBER)
    encoder << instance.secondMemberName;
#endif
    encoder << instance.nullableTestMember;
}

std::optional<Namespace::Subnamespace::StructName> ArgumentCoder<Namespace::Subnamespace::StructName>::decode(Decoder& decoder)
{
    bool addedDecodingFailureIndex = false;
    auto firstMemberName = decoder.decode<FirstMemberType>();
    if (!firstMemberName && !addedDecodingFailureIndex) [[unlikely]] {
        decoder.addIndexOfDecodingFailure(0);
        addedDecodingFailureIndex = true;
    }
#if ENABLE(SECOND_MEMBER)
    auto secondMemberName = decoder.decode<SecondMemberType>();
    if (!secondMemberName && !addedDecodingFailureIndex) [[unlikely]] {
        decoder.addIndexOfDecodingFailure(1);
        addedDecodingFailureIndex = true;
    }
#endif
    auto nullableTestMember = decoder.decode<RetainPtr<CFTypeRef>>();
    if (!nullableTestMember && !addedDecodingFailureIndex) [[unlikely]] {
        decoder.addIndexOfDecodingFailure(2);
        addedDecodingFailureIndex = true;
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::Subnamespace::StructName {
            WTF::move(*firstMemberName),
#if ENABLE(SECOND_MEMBER)
            WTF::move(*secondMemberName),
#endif
            WTF::move(*nullableTestMember)
        }
    };
}

#endif

void ArgumentCoder<Namespace::OtherClass>::encode(Encoder& encoder, const Namespace::OtherClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.a)>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.b)>, bool>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.dataDetectorResults)>, RetainPtr<NSArray>>);
    struct ShouldBeSameSizeAsOtherClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::OtherClass>, false> {
        int a;
        bool b : 1;
        RetainPtr<NSArray> dataDetectorResults;
    };
    static_assert(sizeof(ShouldBeSameSizeAsOtherClass) == sizeof(Namespace::OtherClass));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::OtherClass, a)
        , offsetof(Namespace::OtherClass, dataDetectorResults)
    >);

    encoder << instance.a;
    encoder << instance.b;
    ASSERT(!isInWebProcess());
    encoder << instance.dataDetectorResults;
}

std::optional<Namespace::OtherClass> ArgumentCoder<Namespace::OtherClass>::decode(Decoder& decoder)
{
    auto a = decoder.decode<int>();
    auto b = decoder.decode<bool>();
    auto dataDetectorResults = decoder.decode<RetainPtr<NSArray>>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::OtherClass {
            WTF::move(*a),
            WTF::move(*b),
            WTF::move(*dataDetectorResults)
        }
    };
}

void ArgumentCoder<Namespace::ClassWithMemberPrecondition>::encode(Encoder& encoder, const Namespace::ClassWithMemberPrecondition& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_pkPaymentMethod)>, RetainPtr<PKPaymentMethod>>);
    struct ShouldBeSameSizeAsClassWithMemberPrecondition : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::ClassWithMemberPrecondition>, false> {
        RetainPtr<PKPaymentMethod> m_pkPaymentMethod;
    };
    static_assert(sizeof(ShouldBeSameSizeAsClassWithMemberPrecondition) == sizeof(Namespace::ClassWithMemberPrecondition));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::ClassWithMemberPrecondition, m_pkPaymentMethod)
    >);

    encoder << instance.m_pkPaymentMethod;
}

std::optional<Namespace::ClassWithMemberPrecondition> ArgumentCoder<Namespace::ClassWithMemberPrecondition>::decode(Decoder& decoder)
{
    if (!(PAL::isPassKitCoreFrameworkAvailable()))
        return std::nullopt;
    auto m_pkPaymentMethod = decoder.decode<RetainPtr<PKPaymentMethod>>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::ClassWithMemberPrecondition {
            WTF::move(*m_pkPaymentMethod)
        }
    };
}

void ArgumentCoder<Namespace::ReturnRefClass>::encode(Encoder& encoder, const Namespace::ReturnRefClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.functionCall().member1)>, double>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.functionCall().member2)>, double>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.uniqueMember)>, std::unique_ptr<int>>);

    encoder << instance.functionCall().member1;
    encoder << instance.functionCall().member2;
    encoder << instance.uniqueMember;
}

std::optional<Ref<Namespace::ReturnRefClass>> ArgumentCoder<Namespace::ReturnRefClass>::decode(Decoder& decoder)
{
    auto functionCallmember1 = decoder.decode<double>();
    auto functionCallmember2 = decoder.decode<double>();
    auto uniqueMember = decoder.decode<std::unique_ptr<int>>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::ReturnRefClass::create(
            WTF::move(*functionCallmember1),
            WTF::move(*functionCallmember2),
            WTF::move(*uniqueMember)
        )
    };
}

void ArgumentCoder<Namespace::ConstMemberClass>::encode(Encoder& encoder, const Namespace::ConstMemberClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.values())>, Vector<int>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.segments)>, Vector<double>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.uniqueMember)>, std::unique_ptr<int>>);

    encoder << instance.values();
    encoder << instance.segments;
    encoder << instance.uniqueMember;
}

std::optional<Ref<Namespace::ConstMemberClass>> ArgumentCoder<Namespace::ConstMemberClass>::decode(Decoder& decoder)
{
    const auto values = decoder.decode<Vector<int>>();
    const auto segments = decoder.decode<Vector<double>>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;

    if (!(!segments->isEmpty())) {
#if ENABLE(IPC_TESTING_API)
        decoder.setErrorString("Validation failed: !segments->isEmpty()"_s);
#endif
        return std::nullopt;
    }
    auto uniqueMember = decoder.decode<std::unique_ptr<int>>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::ConstMemberClass::create(
            *values,
            *segments,
            WTF::move(*uniqueMember)
        )
    };
}

void ArgumentCoder<Namespace::ReturnConstRefClass>::encode(Encoder& encoder, const Namespace::ReturnConstRefClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.member)>, double>);
    struct ShouldBeSameSizeAsReturnConstRefClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::ReturnConstRefClass>, true> {
        double member;
    };
    static_assert(sizeof(ShouldBeSameSizeAsReturnConstRefClass) == sizeof(Namespace::ReturnConstRefClass));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::ReturnConstRefClass, member)
    >);

    encoder << instance.member;
}

std::optional<Ref<const Namespace::ReturnConstRefClass>> ArgumentCoder<Namespace::ReturnConstRefClass>::decode(Decoder& decoder)
{
    auto member = decoder.decode<double>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::ReturnConstRefClass::create(
            WTF::move(*member)
        )
    };
}

void ArgumentCoder<Namespace::ReturnUniqueRefClass>::encode(Encoder& encoder, const Namespace::ReturnUniqueRefClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.member)>, int>);
    struct ShouldBeSameSizeAsReturnUniqueRefClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::ReturnUniqueRefClass>, false> {
        int member;
    };
    static_assert(sizeof(ShouldBeSameSizeAsReturnUniqueRefClass) == sizeof(Namespace::ReturnUniqueRefClass));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::ReturnUniqueRefClass, member)
    >);

    encoder << instance.member;
}

std::optional<UniqueRef<Namespace::ReturnUniqueRefClass>> ArgumentCoder<Namespace::ReturnUniqueRefClass>::decode(Decoder& decoder)
{
    auto member = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        makeUniqueRef<Namespace::ReturnUniqueRefClass>(
            WTF::move(*member)
        )
    };
}

void ArgumentCoder<Namespace::CreateUsingUniqueRefClass>::encode(Encoder& encoder, const Namespace::CreateUsingUniqueRefClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.member)>, int>);
    struct ShouldBeSameSizeAsCreateUsingUniqueRefClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::CreateUsingUniqueRefClass>, false> {
        int member;
    };
    static_assert(sizeof(ShouldBeSameSizeAsCreateUsingUniqueRefClass) == sizeof(Namespace::CreateUsingUniqueRefClass));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::CreateUsingUniqueRefClass, member)
    >);

    encoder << instance.member;
}

std::optional<UniqueRef<Namespace::CreateUsingUniqueRefClass>> ArgumentCoder<Namespace::CreateUsingUniqueRefClass>::decode(Decoder& decoder)
{
    auto member = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::CreateUsingUniqueRefClass::create(
            WTF::move(*member)
        )
    };
}

void ArgumentCoder<Namespace::EmptyConstructorStruct>::encode(Encoder& encoder, const Namespace::EmptyConstructorStruct& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_int)>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_double)>, double>);
    struct ShouldBeSameSizeAsEmptyConstructorStruct : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::EmptyConstructorStruct>, false> {
        int m_int;
        double m_double;
    };
    static_assert(sizeof(ShouldBeSameSizeAsEmptyConstructorStruct) == sizeof(Namespace::EmptyConstructorStruct));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::EmptyConstructorStruct, m_int)
        , offsetof(Namespace::EmptyConstructorStruct, m_double)
    >);

    encoder << instance.m_int;
    encoder << instance.m_double;
}

std::optional<Namespace::EmptyConstructorStruct> ArgumentCoder<Namespace::EmptyConstructorStruct>::decode(Decoder& decoder)
{
    auto m_int = decoder.decode<int>();
    auto m_double = decoder.decode<double>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    Namespace::EmptyConstructorStruct result;
    result.m_int = WTF::move(*m_int);
    result.m_double = WTF::move(*m_double);
    return { WTF::move(result) };
}

void ArgumentCoder<Namespace::EmptyConstructorWithIf>::encode(Encoder& encoder, const Namespace::EmptyConstructorWithIf& instance)
{
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_type)>, MemberType>);
#endif
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_value)>, OtherMemberType>);
#endif
    struct ShouldBeSameSizeAsEmptyConstructorWithIf : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::EmptyConstructorWithIf>, false> {
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
        MemberType m_type;
#endif
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
        OtherMemberType m_value;
#endif
    };
    static_assert(sizeof(ShouldBeSameSizeAsEmptyConstructorWithIf) == sizeof(Namespace::EmptyConstructorWithIf));
    static_assert(IsIncreasing < 0
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
        , offsetof(Namespace::EmptyConstructorWithIf, m_type)
#endif
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
        , offsetof(Namespace::EmptyConstructorWithIf, m_value)
#endif
    >);

#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
    encoder << instance.m_type;
#endif
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
    encoder << instance.m_value;
#endif
}

std::optional<Namespace::EmptyConstructorWithIf> ArgumentCoder<Namespace::EmptyConstructorWithIf>::decode(Decoder& decoder)
{
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
    auto m_type = decoder.decode<MemberType>();
#endif
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
    auto m_value = decoder.decode<OtherMemberType>();
#endif
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    Namespace::EmptyConstructorWithIf result;
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
    result.m_type = WTF::move(*m_type);
#endif
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
    result.m_value = WTF::move(*m_value);
#endif
    return { WTF::move(result) };
}

void ArgumentCoder<WithoutNamespace>::encode(Encoder& encoder, const WithoutNamespace& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.a)>, int>);
    struct ShouldBeSameSizeAsWithoutNamespace : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WithoutNamespace>, false> {
        int a;
    };
    static_assert(sizeof(ShouldBeSameSizeAsWithoutNamespace) == sizeof(WithoutNamespace));
    static_assert(IsIncreasing < 0
        , offsetof(WithoutNamespace, a)
    >);

    encoder << instance.a;
}

std::optional<WithoutNamespace> ArgumentCoder<WithoutNamespace>::decode(Decoder& decoder)
{
    auto a = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WithoutNamespace {
            WTF::move(*a)
        }
    };
}

void ArgumentCoder<WithoutNamespaceWithAttributes>::encode(Encoder& encoder, const WithoutNamespaceWithAttributes& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.a)>, int>);
    struct ShouldBeSameSizeAsWithoutNamespaceWithAttributes : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WithoutNamespaceWithAttributes>, false> {
        int a;
    };
    static_assert(sizeof(ShouldBeSameSizeAsWithoutNamespaceWithAttributes) == sizeof(WithoutNamespaceWithAttributes));
    static_assert(IsIncreasing < 0
        , offsetof(WithoutNamespaceWithAttributes, a)
    >);

    encoder << instance.a;
}

void ArgumentCoder<WithoutNamespaceWithAttributes>::encode(OtherEncoder& encoder, const WithoutNamespaceWithAttributes& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.a)>, int>);
    struct ShouldBeSameSizeAsWithoutNamespaceWithAttributes : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WithoutNamespaceWithAttributes>, false> {
        int a;
    };
    static_assert(sizeof(ShouldBeSameSizeAsWithoutNamespaceWithAttributes) == sizeof(WithoutNamespaceWithAttributes));
    static_assert(IsIncreasing < 0
        , offsetof(WithoutNamespaceWithAttributes, a)
    >);

    encoder << instance.a;
}

std::optional<WithoutNamespaceWithAttributes> ArgumentCoder<WithoutNamespaceWithAttributes>::decode(Decoder& decoder)
{
    auto a = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WithoutNamespaceWithAttributes {
            WTF::move(*a)
        }
    };
}

void ArgumentCoder<WebCore::InheritsFrom>::encode(Encoder& encoder, const WebCore::InheritsFrom& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.a)>, int>);
    static_assert(IsIncreasing < 0
        , offsetof(WithoutNamespace, a)
    >);

    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.b)>, float>);
    static_assert(IsIncreasing < 0
        , offsetof(WebCore::InheritsFrom, b)
    >);

    encoder << instance.a;
    encoder << instance.b;
}

std::optional<WebCore::InheritsFrom> ArgumentCoder<WebCore::InheritsFrom>::decode(Decoder& decoder)
{
    auto a = decoder.decode<int>();
    auto b = decoder.decode<float>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebCore::InheritsFrom {
            WithoutNamespace {
                WTF::move(*a)
            },
            WTF::move(*b)
        }
    };
}

void ArgumentCoder<WebCore::InheritanceGrandchild>::encode(Encoder& encoder, const WebCore::InheritanceGrandchild& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.a)>, int>);
    static_assert(IsIncreasing < 0
        , offsetof(WithoutNamespace, a)
    >);

    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.b)>, float>);
    static_assert(IsIncreasing < 0
        , offsetof(WebCore::InheritsFrom, b)
    >);

    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.c)>, double>);
    static_assert(IsIncreasing < 0
        , offsetof(WebCore::InheritanceGrandchild, c)
    >);

    encoder << instance.a;
    encoder << instance.b;
    encoder << instance.c;
}

std::optional<WebCore::InheritanceGrandchild> ArgumentCoder<WebCore::InheritanceGrandchild>::decode(Decoder& decoder)
{
    auto a = decoder.decode<int>();
    auto b = decoder.decode<float>();
    auto c = decoder.decode<double>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebCore::InheritanceGrandchild {
            WebCore::InheritsFrom {
                WithoutNamespace {
                    WTF::move(*a)
                },
                WTF::move(*b)
            },
            WTF::move(*c)
        }
    };
}

void ArgumentCoder<WTF::Seconds>::encode(Encoder& encoder, const WTF::Seconds& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value())>, double>);

    encoder << instance.value();
}

std::optional<WTF::Seconds> ArgumentCoder<WTF::Seconds>::decode(Decoder& decoder)
{
    auto value = decoder.decode<double>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WTF::Seconds {
            WTF::move(*value)
        }
    };
}

void ArgumentCoder<WTF::CreateUsingClass>::encode(Encoder& encoder, const WTF::CreateUsingClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value)>, double>);
    struct ShouldBeSameSizeAsCreateUsingClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WTF::CreateUsingClass>, false> {
        double value;
    };
    static_assert(sizeof(ShouldBeSameSizeAsCreateUsingClass) == sizeof(WTF::CreateUsingClass));
    static_assert(IsIncreasing < 0
        , offsetof(WTF::CreateUsingClass, value)
    >);

    encoder << instance.value;
}

std::optional<WTF::CreateUsingClass> ArgumentCoder<WTF::CreateUsingClass>::decode(Decoder& decoder)
{
    auto value = decoder.decode<double>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WTF::CreateUsingClass::fromDouble(
            WTF::move(*value)
        )
    };
}

void ArgumentCoder<WebCore::FloatBoxExtent>::encode(Encoder& encoder, const WebCore::FloatBoxExtent& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.top())>, float>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.right())>, float>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.bottom())>, float>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.left())>, float>);

    encoder << instance.top();
    encoder << instance.right();
    encoder << instance.bottom();
    encoder << instance.left();
}

std::optional<WebCore::FloatBoxExtent> ArgumentCoder<WebCore::FloatBoxExtent>::decode(Decoder& decoder)
{
    auto top = decoder.decode<float>();
    auto right = decoder.decode<float>();
    auto bottom = decoder.decode<float>();
    auto left = decoder.decode<float>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebCore::FloatBoxExtent {
            WTF::move(*top),
            WTF::move(*right),
            WTF::move(*bottom),
            WTF::move(*left)
        }
    };
}

void ArgumentCoder<SoftLinkedMember>::encode(Encoder& encoder, const SoftLinkedMember& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.firstMember)>, RetainPtr<DDActionContext>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.secondMember)>, RetainPtr<DDActionContext>>);
    struct ShouldBeSameSizeAsSoftLinkedMember : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<SoftLinkedMember>, false> {
        RetainPtr<DDActionContext> firstMember;
        RetainPtr<DDActionContext> secondMember;
    };
    static_assert(sizeof(ShouldBeSameSizeAsSoftLinkedMember) == sizeof(SoftLinkedMember));
    static_assert(IsIncreasing < 0
        , offsetof(SoftLinkedMember, firstMember)
        , offsetof(SoftLinkedMember, secondMember)
    >);

    encoder << instance.firstMember;
    encoder << instance.secondMember;
}

std::optional<SoftLinkedMember> ArgumentCoder<SoftLinkedMember>::decode(Decoder& decoder)
{
    auto firstMember = decoder.decode<RetainPtr<DDActionContext>>();
    auto secondMember = decoder.decode<RetainPtr<DDActionContext>>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        SoftLinkedMember {
            WTF::move(*firstMember),
            WTF::move(*secondMember)
        }
    };
}

enum class WebCore_TimingFunction_Subclass : IPC::EncodedVariantIndex {
    LinearTimingFunction
    , CubicBezierTimingFunction
#if CONDITION
    , StepsTimingFunction
#endif
    , SpringTimingFunction
};

IGNORE_WARNINGS_BEGIN("missing-noreturn")
void ArgumentCoder<WebCore::TimingFunction>::encode(Encoder& encoder, const WebCore::TimingFunction& instance)
{
    if (auto* subclass = dynamicDowncast<WebCore::LinearTimingFunction>(instance)) {
        encoder << WebCore_TimingFunction_Subclass::LinearTimingFunction;
        encoder << *subclass;
        return;
    }
    if (auto* subclass = dynamicDowncast<WebCore::CubicBezierTimingFunction>(instance)) {
        encoder << WebCore_TimingFunction_Subclass::CubicBezierTimingFunction;
        encoder << *subclass;
        return;
    }
#if CONDITION
    if (auto* subclass = dynamicDowncast<WebCore::StepsTimingFunction>(instance)) {
        encoder << WebCore_TimingFunction_Subclass::StepsTimingFunction;
        encoder << *subclass;
        return;
    }
#endif
    if (auto* subclass = dynamicDowncast<WebCore::SpringTimingFunction>(instance)) {
        encoder << WebCore_TimingFunction_Subclass::SpringTimingFunction;
        encoder << *subclass;
        return;
    }
    ASSERT_NOT_REACHED();
}
IGNORE_WARNINGS_END

std::optional<Ref<WebCore::TimingFunction>> ArgumentCoder<WebCore::TimingFunction>::decode(Decoder& decoder)
{
    auto type = decoder.decode<WebCore_TimingFunction_Subclass>();
    UNUSED_PARAM(type);
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;

    if (type == WebCore_TimingFunction_Subclass::LinearTimingFunction) {
        auto result = decoder.decode<Ref<WebCore::LinearTimingFunction>>();
        if (!decoder.isValid()) [[unlikely]]
            return std::nullopt;
        return WTF::move(*result);
    }
    if (type == WebCore_TimingFunction_Subclass::CubicBezierTimingFunction) {
        auto result = decoder.decode<Ref<WebCore::CubicBezierTimingFunction>>();
        if (!decoder.isValid()) [[unlikely]]
            return std::nullopt;
        return WTF::move(*result);
    }
#if CONDITION
    if (type == WebCore_TimingFunction_Subclass::StepsTimingFunction) {
        auto result = decoder.decode<Ref<WebCore::StepsTimingFunction>>();
        if (!decoder.isValid()) [[unlikely]]
            return std::nullopt;
        return WTF::move(*result);
    }
#endif
    if (type == WebCore_TimingFunction_Subclass::SpringTimingFunction) {
        auto result = decoder.decode<Ref<WebCore::SpringTimingFunction>>();
        if (!decoder.isValid()) [[unlikely]]
            return std::nullopt;
        return WTF::move(*result);
    }
    ASSERT_NOT_REACHED();
    return std::nullopt;
}

#if ENABLE(TEST_FEATURE)
void ArgumentCoder<Namespace::ConditionalCommonClass>::encode(Encoder& encoder, const Namespace::ConditionalCommonClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value)>, int>);
    struct ShouldBeSameSizeAsConditionalCommonClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::ConditionalCommonClass>, false> {
        int value;
    };
    static_assert(sizeof(ShouldBeSameSizeAsConditionalCommonClass) == sizeof(Namespace::ConditionalCommonClass));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::ConditionalCommonClass, value)
    >);

    encoder << instance.value;
}

std::optional<Namespace::ConditionalCommonClass> ArgumentCoder<Namespace::ConditionalCommonClass>::decode(Decoder& decoder)
{
    auto value = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::ConditionalCommonClass {
            WTF::move(*value)
        }
    };
}

#endif

void ArgumentCoder<Namespace::CommonClass>::encode(Encoder& encoder, const Namespace::CommonClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value)>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.nonRefMemberWithSubclasses)>, WebCore::TimingFunction>);
    struct ShouldBeSameSizeAsCommonClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::CommonClass>, false> {
        int value;
        WebCore::TimingFunction nonRefMemberWithSubclasses;
    };
    static_assert(sizeof(ShouldBeSameSizeAsCommonClass) == sizeof(Namespace::CommonClass));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::CommonClass, value)
        , offsetof(Namespace::CommonClass, nonRefMemberWithSubclasses)
    >);

    encoder << instance.value;
    encoder << instance.nonRefMemberWithSubclasses;
}

std::optional<Namespace::CommonClass> ArgumentCoder<Namespace::CommonClass>::decode(Decoder& decoder)
{
    auto value = decoder.decode<int>();
    auto nonRefMemberWithSubclasses = decoder.decode<Ref<WebCore::TimingFunction>>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::CommonClass {
            WTF::move(*value),
            WTF::move(*nonRefMemberWithSubclasses)
        }
    };
}

void ArgumentCoder<Namespace::AnotherCommonClass>::encode(Encoder& encoder, const Namespace::AnotherCommonClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value)>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.notSerialized)>, double>);
    struct ShouldBeSameSizeAsAnotherCommonClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::AnotherCommonClass>, true> {
        int value;
        double notSerialized;
    };
    static_assert(sizeof(ShouldBeSameSizeAsAnotherCommonClass) == sizeof(Namespace::AnotherCommonClass));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::AnotherCommonClass, value)
        , offsetof(Namespace::AnotherCommonClass, notSerialized)
    >);

    encoder << instance.value;
}

std::optional<Ref<Namespace::AnotherCommonClass>> ArgumentCoder<Namespace::AnotherCommonClass>::decode(Decoder& decoder)
{
    auto value = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::AnotherCommonClass::create(
            WTF::move(*value)
        )
    };
}

enum class WebCore_MoveOnlyBaseClass_Subclass : IPC::EncodedVariantIndex {
    MoveOnlyDerivedClass
};

IGNORE_WARNINGS_BEGIN("missing-noreturn")
void ArgumentCoder<WebCore::MoveOnlyBaseClass>::encode(Encoder& encoder, WebCore::MoveOnlyBaseClass&& instance)
{
    if (auto* subclass = dynamicDowncast<WebCore::MoveOnlyDerivedClass>(instance)) {
        encoder << WebCore_MoveOnlyBaseClass_Subclass::MoveOnlyDerivedClass;
        encoder << WTF::move(*subclass);
        return;
    }
    ASSERT_NOT_REACHED();
}
IGNORE_WARNINGS_END

std::optional<WebCore::MoveOnlyBaseClass> ArgumentCoder<WebCore::MoveOnlyBaseClass>::decode(Decoder& decoder)
{
    auto type = decoder.decode<WebCore_MoveOnlyBaseClass_Subclass>();
    UNUSED_PARAM(type);
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;

    if (type == WebCore_MoveOnlyBaseClass_Subclass::MoveOnlyDerivedClass) {
        auto result = decoder.decode<Ref<WebCore::MoveOnlyDerivedClass>>();
        if (!decoder.isValid()) [[unlikely]]
            return std::nullopt;
        return WTF::move(*result);
    }
    ASSERT_NOT_REACHED();
    return std::nullopt;
}

void ArgumentCoder<WebCore::MoveOnlyDerivedClass>::encode(Encoder& encoder, WebCore::MoveOnlyDerivedClass&& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.firstMember)>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.secondMember)>, int>);
    struct ShouldBeSameSizeAsMoveOnlyDerivedClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebCore::MoveOnlyDerivedClass>, false> {
        int firstMember;
        int secondMember;
    };
    static_assert(sizeof(ShouldBeSameSizeAsMoveOnlyDerivedClass) == sizeof(WebCore::MoveOnlyDerivedClass));
    static_assert(IsIncreasing < 0
        , offsetof(WebCore::MoveOnlyDerivedClass, firstMember)
        , offsetof(WebCore::MoveOnlyDerivedClass, secondMember)
    >);

    encoder << WTF::move(instance.firstMember);
    encoder << WTF::move(instance.secondMember);
}

std::optional<WebCore::MoveOnlyDerivedClass> ArgumentCoder<WebCore::MoveOnlyDerivedClass>::decode(Decoder& decoder)
{
    auto firstMember = decoder.decode<int>();
    auto secondMember = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebCore::MoveOnlyDerivedClass {
            WTF::move(*firstMember),
            WTF::move(*secondMember)
        }
    };
}

std::optional<WebKit::CustomEncoded> ArgumentCoder<WebKit::CustomEncoded>::decode(Decoder& decoder)
{
    auto value = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::CustomEncoded {
            WTF::move(*value)
        }
    };
}

void ArgumentCoder<WebKit::LayerProperties>::encode(Encoder& encoder, const WebKit::LayerProperties& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.changedProperties)>, OptionSet<WebKit::LayerChange>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.nonSerializedMember)>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.name)>, String>);
#if ENABLE(FEATURE)
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.featureEnabledMember)>, std::unique_ptr<WebCore::TransformationMatrix>>);
#endif
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.bitFieldMember)>, bool>);
    struct ShouldBeSameSizeAsLayerProperties : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebKit::LayerProperties>, false> {
        OptionSet<WebKit::LayerChange> changedProperties;
        int nonSerializedMember;
        String name;
#if ENABLE(FEATURE)
        std::unique_ptr<WebCore::TransformationMatrix> featureEnabledMember;
#endif
        bool bitFieldMember : 1;
    };
    static_assert(sizeof(ShouldBeSameSizeAsLayerProperties) == sizeof(WebKit::LayerProperties));
    static_assert(IsIncreasing < 0
        , offsetof(WebKit::LayerProperties, changedProperties)
        , offsetof(WebKit::LayerProperties, nonSerializedMember)
        , offsetof(WebKit::LayerProperties, name)
#if ENABLE(FEATURE)
        , offsetof(WebKit::LayerProperties, featureEnabledMember)
#endif
    >);
    static_assert(static_cast<uint64_t>(WebKit::LayerChange::NameChanged) == 1);
    static_assert(BitsInIncreasingOrder<
        static_cast<uint64_t>(WebKit::LayerChange::NameChanged)
#if ENABLE(FEATURE)
        , static_cast<uint64_t>(WebKit::LayerChange::TransformChanged)
#endif
        , static_cast<uint64_t>(WebKit::LayerChange::FeatureEnabledMember)
    >::value);

    encoder << instance.changedProperties;
    if (instance.changedProperties & WebKit::LayerChange::NameChanged)
        encoder << instance.name;
#if ENABLE(FEATURE)
    if (instance.changedProperties & WebKit::LayerChange::TransformChanged)
        encoder << instance.featureEnabledMember;
#endif
    if (instance.changedProperties & WebKit::LayerChange::FeatureEnabledMember)
        encoder << instance.bitFieldMember;
}

std::optional<WebKit::LayerProperties> ArgumentCoder<WebKit::LayerProperties>::decode(Decoder& decoder)
{
    WebKit::LayerProperties result;
    auto changedProperties = decoder.decode<OptionSet<WebKit::LayerChange>>();
    if (!changedProperties)
        return std::nullopt;
    result.changedProperties = *changedProperties;
    if (*changedProperties & WebKit::LayerChange::NameChanged) {
        if (auto deserialized = decoder.decode<String>())
            result.name = WTF::move(*deserialized);
        else
            return std::nullopt;
    }
#if ENABLE(FEATURE)
    if (*changedProperties & WebKit::LayerChange::TransformChanged) {
        if (auto deserialized = decoder.decode<std::unique_ptr<WebCore::TransformationMatrix>>())
            result.featureEnabledMember = WTF::move(*deserialized);
        else
            return std::nullopt;
    }
#endif
    if (*changedProperties & WebKit::LayerChange::FeatureEnabledMember) {
        if (auto deserialized = decoder.decode<bool>())
            result.bitFieldMember = WTF::move(*deserialized);
        else
            return std::nullopt;
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return { WTF::move(result) };
}

void ArgumentCoder<WebKit::TemplateTest<WebKit::Fabulous>>::encode(Encoder& encoder, const WebKit::TemplateTest<WebKit::Fabulous>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value)>, bool>);
    struct ShouldBeSameSizeAsTemplateTest : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebKit::TemplateTest>, false> {
        bool value;
    };
    static_assert(sizeof(ShouldBeSameSizeAsTemplateTest) == sizeof(WebKit::TemplateTest));
    static_assert(IsIncreasing < 0
        , offsetof(WebKit::TemplateTest, value)
    >);

    encoder << instance.value;
}

std::optional<WebKit::TemplateTest<WebKit::Fabulous>> ArgumentCoder<WebKit::TemplateTest<WebKit::Fabulous>>::decode(Decoder& decoder)
{
    auto value = decoder.decode<bool>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::TemplateTest<WebKit::Fabulous> {
            WTF::move(*value)
        }
    };
}

void ArgumentCoder<WebKit::TemplateTest<WebCore::Amazing>>::encode(Encoder& encoder, const WebKit::TemplateTest<WebCore::Amazing>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value)>, bool>);
    struct ShouldBeSameSizeAsTemplateTest : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebKit::TemplateTest>, false> {
        bool value;
    };
    static_assert(sizeof(ShouldBeSameSizeAsTemplateTest) == sizeof(WebKit::TemplateTest));
    static_assert(IsIncreasing < 0
        , offsetof(WebKit::TemplateTest, value)
    >);

    encoder << instance.value;
}

std::optional<WebKit::TemplateTest<WebCore::Amazing>> ArgumentCoder<WebKit::TemplateTest<WebCore::Amazing>>::decode(Decoder& decoder)
{
    auto value = decoder.decode<bool>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::TemplateTest<WebCore::Amazing> {
            WTF::move(*value)
        }
    };
}

void ArgumentCoder<WebKit::TemplateTest<JSC::Incredible>>::encode(Encoder& encoder, const WebKit::TemplateTest<JSC::Incredible>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value)>, bool>);
    struct ShouldBeSameSizeAsTemplateTest : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebKit::TemplateTest>, false> {
        bool value;
    };
    static_assert(sizeof(ShouldBeSameSizeAsTemplateTest) == sizeof(WebKit::TemplateTest));
    static_assert(IsIncreasing < 0
        , offsetof(WebKit::TemplateTest, value)
    >);

    encoder << instance.value;
}

std::optional<WebKit::TemplateTest<JSC::Incredible>> ArgumentCoder<WebKit::TemplateTest<JSC::Incredible>>::decode(Decoder& decoder)
{
    auto value = decoder.decode<bool>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::TemplateTest<JSC::Incredible> {
            WTF::move(*value)
        }
    };
}

void ArgumentCoder<WebKit::TemplateTest<Testing::StorageSize>>::encode(Encoder& encoder, const WebKit::TemplateTest<Testing::StorageSize>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value)>, bool>);
    struct ShouldBeSameSizeAsTemplateTest : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebKit::TemplateTest>, false> {
        bool value;
    };
    static_assert(sizeof(ShouldBeSameSizeAsTemplateTest) == sizeof(WebKit::TemplateTest));
    static_assert(IsIncreasing < 0
        , offsetof(WebKit::TemplateTest, value)
    >);

    encoder << instance.value;
}

std::optional<WebKit::TemplateTest<Testing::StorageSize>> ArgumentCoder<WebKit::TemplateTest<Testing::StorageSize>>::decode(Decoder& decoder)
{
    auto value = decoder.decode<bool>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::TemplateTest<Testing::StorageSize> {
            WTF::move(*value)
        }
    };
}

void ArgumentCoder<WebCore::ScrollingStateFrameHostingNode>::encode(Encoder& encoder, const WebCore::ScrollingStateFrameHostingNode& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.scrollingNodeID())>, WebCore::ScrollingNodeID>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.children())>, Vector<Ref<WebCore::ScrollingStateNode>>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.changedProperties())>, OptionSet<WebCore::ScrollingStateNodeProperty>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.layer().layerIDForEncoding())>, std::optional<WebCore::PlatformLayerIdentifier>>);
    static_assert(static_cast<uint64_t>(WebCore::ScrollingStateNode::Property::Layer) == 1);
    static_assert(BitsInIncreasingOrder<
        static_cast<uint64_t>(WebCore::ScrollingStateNode::Property::Layer)
    >::value);

    encoder << instance.scrollingNodeID();
    encoder << instance.children();
    encoder << instance.changedProperties();
    if (instance.changedProperties() & WebCore::ScrollingStateNode::Property::Layer)
        encoder << instance.layer().layerIDForEncoding();
}

std::optional<Ref<WebCore::ScrollingStateFrameHostingNode>> ArgumentCoder<WebCore::ScrollingStateFrameHostingNode>::decode(Decoder& decoder)
{
    auto scrollingNodeID = decoder.decode<WebCore::ScrollingNodeID>();
    auto children = decoder.decode<Vector<Ref<WebCore::ScrollingStateNode>>>();
    auto changedProperties = decoder.decode<OptionSet<WebCore::ScrollingStateNodeProperty>>();
    if (!changedProperties)
        return std::nullopt;

    std::optional<WebCore::PlatformLayerIdentifier> layerlayerIDForEncoding { };
    if (*changedProperties & WebCore::ScrollingStateNode::Property::Layer) {
        if (auto deserialized = decoder.decode<std::optional<WebCore::PlatformLayerIdentifier>>())
            layerlayerIDForEncoding = WTF::move(*deserialized);
        else
            return std::nullopt;
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebCore::ScrollingStateFrameHostingNode::create(
            WTF::move(*scrollingNodeID),
            WTF::move(*children),
            WTF::move(*changedProperties),
            WTF::move(layerlayerIDForEncoding)
        )
    };
}

void ArgumentCoder<WebCore::ScrollingStateFrameHostingNodeWithStuffAfterTuple>::encode(Encoder& encoder, const WebCore::ScrollingStateFrameHostingNodeWithStuffAfterTuple& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.scrollingNodeID())>, WebCore::ScrollingNodeID>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.children())>, Vector<Ref<WebCore::ScrollingStateNode>>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.changedProperties())>, OptionSet<WebCore::ScrollingStateNodeProperty>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.layer().layerIDForEncoding())>, std::optional<WebCore::PlatformLayerIdentifier>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.otherMember)>, bool>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.memberAfterTuple)>, int>);
    static_assert(static_cast<uint64_t>(WebCore::ScrollingStateNode::Property::Layer) == 1);
    static_assert(BitsInIncreasingOrder<
        static_cast<uint64_t>(WebCore::ScrollingStateNode::Property::Layer)
        , static_cast<uint64_t>(WebCore::ScrollingStateNode::Property::Other)
    >::value);

    encoder << instance.scrollingNodeID();
    encoder << instance.children();
    encoder << instance.changedProperties();
    if (instance.changedProperties() & WebCore::ScrollingStateNode::Property::Layer)
        encoder << instance.layer().layerIDForEncoding();
    if (instance.changedProperties() & WebCore::ScrollingStateNode::Property::Other)
        encoder << instance.otherMember;
    encoder << instance.memberAfterTuple;
}

std::optional<Ref<WebCore::ScrollingStateFrameHostingNodeWithStuffAfterTuple>> ArgumentCoder<WebCore::ScrollingStateFrameHostingNodeWithStuffAfterTuple>::decode(Decoder& decoder)
{
    auto scrollingNodeID = decoder.decode<WebCore::ScrollingNodeID>();
    auto children = decoder.decode<Vector<Ref<WebCore::ScrollingStateNode>>>();
    auto changedProperties = decoder.decode<OptionSet<WebCore::ScrollingStateNodeProperty>>();
    if (!changedProperties)
        return std::nullopt;

    std::optional<WebCore::PlatformLayerIdentifier> layerlayerIDForEncoding { };
    if (*changedProperties & WebCore::ScrollingStateNode::Property::Layer) {
        if (auto deserialized = decoder.decode<std::optional<WebCore::PlatformLayerIdentifier>>())
            layerlayerIDForEncoding = WTF::move(*deserialized);
        else
            return std::nullopt;
    }

    bool otherMember { };
    if (*changedProperties & WebCore::ScrollingStateNode::Property::Other) {
        if (auto deserialized = decoder.decode<bool>())
            otherMember = WTF::move(*deserialized);
        else
            return std::nullopt;
    }
    auto memberAfterTuple = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebCore::ScrollingStateFrameHostingNodeWithStuffAfterTuple::create(
            WTF::move(*scrollingNodeID),
            WTF::move(*children),
            WTF::move(*changedProperties),
            WTF::move(layerlayerIDForEncoding),
            WTF::move(otherMember),
            WTF::move(*memberAfterTuple)
        )
    };
}

void ArgumentCoder<RequestEncodedWithBody>::encode(Encoder& encoder, const RequestEncodedWithBody& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.request)>, WebCore::ResourceRequest>);
    struct ShouldBeSameSizeAsRequestEncodedWithBody : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<RequestEncodedWithBody>, false> {
        WebCore::ResourceRequest request;
    };
    static_assert(sizeof(ShouldBeSameSizeAsRequestEncodedWithBody) == sizeof(RequestEncodedWithBody));
    static_assert(IsIncreasing < 0
        , offsetof(RequestEncodedWithBody, request)
    >);

    encoder << instance.request;
    encoder << IPC::FormDataReference { instance.request.httpBody() };
}

std::optional<RequestEncodedWithBody> ArgumentCoder<RequestEncodedWithBody>::decode(Decoder& decoder)
{
    auto request = decoder.decode<WebCore::ResourceRequest>();
    if (request) {
        if (auto requestBody = decoder.decode<IPC::FormDataReference>())
            request->setHTTPBody(requestBody->takeData());
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        RequestEncodedWithBody {
            WTF::move(*request)
        }
    };
}

void ArgumentCoder<RequestEncodedWithBodyRValue>::encode(Encoder& encoder, RequestEncodedWithBodyRValue&& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.request)>, WebCore::ResourceRequest>);
    struct ShouldBeSameSizeAsRequestEncodedWithBodyRValue : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<RequestEncodedWithBodyRValue>, false> {
        WebCore::ResourceRequest request;
    };
    static_assert(sizeof(ShouldBeSameSizeAsRequestEncodedWithBodyRValue) == sizeof(RequestEncodedWithBodyRValue));
    static_assert(IsIncreasing < 0
        , offsetof(RequestEncodedWithBodyRValue, request)
    >);

    RefPtr requestBody = instance.request.httpBody();
    encoder << WTF::move(instance.request);
    encoder << IPC::FormDataReference { WTF::move(requestBody) };
}

std::optional<RequestEncodedWithBodyRValue> ArgumentCoder<RequestEncodedWithBodyRValue>::decode(Decoder& decoder)
{
    auto request = decoder.decode<WebCore::ResourceRequest>();
    if (request) {
        if (auto requestBody = decoder.decode<IPC::FormDataReference>())
            request->setHTTPBody(requestBody->takeData());
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        RequestEncodedWithBodyRValue {
            WTF::move(*request)
        }
    };
}

void ArgumentCoder<CFFooRef>::encode(Encoder& encoder, CFFooRef instance)
{
    encoder << WebKit::FooWrapper { instance };
}

void ArgumentCoder<RetainPtr<CFFooRef>>::encode(Encoder& encoder, const RetainPtr<CFFooRef>& retainPtr)
{
    if (!retainPtr) {
        encoder << false;
        return;
    }
    encoder << true;
    ArgumentCoder<CFFooRef>::encode(encoder, retainPtr.get());
}

std::optional<RetainPtr<CFFooRef>> ArgumentCoder<RetainPtr<CFFooRef>>::decode(Decoder& decoder)
{
    auto isEngaged = decoder.template decode<bool>();
    if (!isEngaged)
        return std::nullopt;
    if (!*isEngaged)
        return { nullptr };
    auto result = decoder.decode<WebKit::FooWrapper>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return result->toCF();
}

#if USE(CFBAR)
void ArgumentCoder<CFBarRef>::encode(Encoder& encoder, CFBarRef instance)
{
    encoder << WebKit::BarWrapper::createFromCF(instance);
}

void ArgumentCoder<CFBarRef>::encode(StreamConnectionEncoder& encoder, CFBarRef instance)
{
    encoder << WebKit::BarWrapper::createFromCF(instance);
}

void ArgumentCoder<RetainPtr<CFBarRef>>::encode(Encoder& encoder, const RetainPtr<CFBarRef>& retainPtr)
{
    if (!retainPtr) {
        encoder << false;
        return;
    }
    encoder << true;
    ArgumentCoder<CFBarRef>::encode(encoder, retainPtr.get());
}

void ArgumentCoder<RetainPtr<CFBarRef>>::encode(StreamConnectionEncoder& encoder, const RetainPtr<CFBarRef>& retainPtr)
{
    if (!retainPtr) {
        encoder << false;
        return;
    }
    encoder << true;
    ArgumentCoder<CFBarRef>::encode(encoder, retainPtr.get());
}

std::optional<RetainPtr<CFBarRef>> ArgumentCoder<RetainPtr<CFBarRef>>::decode(Decoder& decoder)
{
    auto isEngaged = decoder.template decode<bool>();
    if (!isEngaged)
        return std::nullopt;
    if (!*isEngaged)
        return { nullptr };
    auto result = decoder.decode<WebKit::BarWrapper>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return createCFBar(*result);
}

#endif

#if USE(SKIA)
void ArgumentCoder<SkFooBar>::encode(Encoder& encoder, const SkFooBar& passedInstance)
{
    auto instance = CoreIPCSkFooBar(passedInstance);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.foo())>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.bar())>, double>);

    encoder << instance.foo();
    encoder << instance.bar();
}

void ArgumentCoder<SkFooBar>::encode(OtherEncoder& encoder, const SkFooBar& passedInstance)
{
    auto instance = CoreIPCSkFooBar(passedInstance);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.foo())>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.bar())>, double>);

    encoder << instance.foo();
    encoder << instance.bar();
}

std::optional<SkFooBar> ArgumentCoder<SkFooBar>::decode(Decoder& decoder)
{
    auto foo = decoder.decode<int>();
    auto bar = decoder.decode<double>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        CoreIPCSkFooBar {
            WTF::move(*foo),
            WTF::move(*bar)
        }
    };
}

#endif

#if USE(GLIB)
void ArgumentCoder<GRefPtr<GFooBar>>::encode(Encoder& encoder, const GRefPtr<GFooBar>& passedInstance)
{
    if (!passedInstance) {
        encoder << false;
        return;
    }
    encoder << true;
    auto instance = WebKit::CoreIPCGFooBar(passedInstance);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.foo())>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.bar())>, double>);

    encoder << instance.foo();
    encoder << instance.bar();
}

std::optional<GRefPtr<GFooBar>> ArgumentCoder<GRefPtr<GFooBar>>::decode(Decoder& decoder)
{
    auto isEngaged = decoder.decode<bool>();
    if (!isEngaged) [[unlikely]]
        return std::nullopt;
    if (!*isEngaged)
        return GRefPtr<GFooBar> { };
    auto foo = decoder.decode<int>();
    auto bar = decoder.decode<double>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::CoreIPCGFooBar {
            WTF::move(*foo),
            WTF::move(*bar)
        }
    };
}

#endif

void ArgumentCoder<WebKit::RValueWithFunctionCalls>::encode(Encoder& encoder, WebKit::RValueWithFunctionCalls&& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.callFunction())>, SandboxExtensionHandle>);

    encoder << instance.callFunction();
}

std::optional<WebKit::RValueWithFunctionCalls> ArgumentCoder<WebKit::RValueWithFunctionCalls>::decode(Decoder& decoder)
{
    auto callFunction = decoder.decode<SandboxExtensionHandle>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::RValueWithFunctionCalls {
            WTF::move(*callFunction)
        }
    };
}

void ArgumentCoder<WebKit::RemoteVideoFrameReference>::encode(Encoder& encoder, const WebKit::RemoteVideoFrameReference& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.identifier())>, WebKit::RemoteVideoFrameIdentifier>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.version())>, uint64_t>);

    encoder << instance.identifier();
    encoder << instance.version();
}

void ArgumentCoder<WebKit::RemoteVideoFrameReference>::encode(StreamConnectionEncoder& encoder, const WebKit::RemoteVideoFrameReference& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.identifier())>, WebKit::RemoteVideoFrameIdentifier>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.version())>, uint64_t>);

    encoder << instance.identifier();
    encoder << instance.version();
}

std::optional<WebKit::RemoteVideoFrameReference> ArgumentCoder<WebKit::RemoteVideoFrameReference>::decode(Decoder& decoder)
{
    auto identifier = decoder.decode<WebKit::RemoteVideoFrameIdentifier>();
    auto version = decoder.decode<uint64_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::RemoteVideoFrameReference {
            WTF::move(*identifier),
            WTF::move(*version)
        }
    };
}

void ArgumentCoder<WebKit::RemoteVideoFrameWriteReference>::encode(Encoder& encoder, const WebKit::RemoteVideoFrameWriteReference& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.reference())>, IPC::ObjectIdentifierReference<WebKit::RemoteVideoFrameIdentifier>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.pendingReads())>, uint64_t>);

    encoder << instance.reference();
    encoder << instance.pendingReads();
}

void ArgumentCoder<WebKit::RemoteVideoFrameWriteReference>::encode(StreamConnectionEncoder& encoder, const WebKit::RemoteVideoFrameWriteReference& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.reference())>, IPC::ObjectIdentifierReference<WebKit::RemoteVideoFrameIdentifier>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.pendingReads())>, uint64_t>);

    encoder << instance.reference();
    encoder << instance.pendingReads();
}

std::optional<WebKit::RemoteVideoFrameWriteReference> ArgumentCoder<WebKit::RemoteVideoFrameWriteReference>::decode(Decoder& decoder)
{
    auto reference = decoder.decode<IPC::ObjectIdentifierReference<WebKit::RemoteVideoFrameIdentifier>>();
    auto pendingReads = decoder.decode<uint64_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::RemoteVideoFrameWriteReference {
            WTF::move(*reference),
            WTF::move(*pendingReads)
        }
    };
}

#if ENABLE(OUTER_CONDITION)
void ArgumentCoder<Namespace::OuterClass>::encode(Encoder& encoder, const Namespace::OuterClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.outerValue)>, int>);
    struct ShouldBeSameSizeAsOuterClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::OuterClass>, false> {
        int outerValue;
    };
    static_assert(sizeof(ShouldBeSameSizeAsOuterClass) == sizeof(Namespace::OuterClass));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::OuterClass, outerValue)
    >);

    encoder << instance.outerValue;
}

std::optional<Namespace::OuterClass> ArgumentCoder<Namespace::OuterClass>::decode(Decoder& decoder)
{
    auto outerValue = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::OuterClass {
            WTF::move(*outerValue)
        }
    };
}

#endif

#if !(ENABLE(OUTER_CONDITION))
void ArgumentCoder<Namespace::OtherOuterClass>::encode(Encoder& encoder, const Namespace::OtherOuterClass& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.outerValue)>, int>);
    struct ShouldBeSameSizeAsOtherOuterClass : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::OtherOuterClass>, false> {
        int outerValue;
    };
    static_assert(sizeof(ShouldBeSameSizeAsOtherOuterClass) == sizeof(Namespace::OtherOuterClass));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::OtherOuterClass, outerValue)
    >);

    encoder << instance.outerValue;
}

std::optional<Namespace::OtherOuterClass> ArgumentCoder<Namespace::OtherOuterClass>::decode(Decoder& decoder)
{
    auto outerValue = decoder.decode<int>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::OtherOuterClass {
            WTF::move(*outerValue)
        }
    };
}

#endif

#if USE(APPKIT)
void ArgumentCoder<WebCore::AppKitControlSystemImage>::encode(Encoder& encoder, const WebCore::AppKitControlSystemImage& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_controlType)>, WebCore::AppKitControlSystemImageType>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_tintColor)>, WebCore::Color>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_useDarkAppearance)>, bool>);
    struct ShouldBeSameSizeAsAppKitControlSystemImage : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebCore::AppKitControlSystemImage>, true> {
        WebCore::AppKitControlSystemImageType m_controlType;
        WebCore::Color m_tintColor;
        bool m_useDarkAppearance;
    };
    static_assert(sizeof(ShouldBeSameSizeAsAppKitControlSystemImage) == sizeof(WebCore::AppKitControlSystemImage));
    static_assert(IsIncreasing < 0
        , offsetof(WebCore::AppKitControlSystemImage, m_controlType)
        , offsetof(WebCore::AppKitControlSystemImage, m_tintColor)
        , offsetof(WebCore::AppKitControlSystemImage, m_useDarkAppearance)
    >);

    encoder << instance.m_tintColor;
    encoder << instance.m_useDarkAppearance;
}

void ArgumentCoder<WebCore::AppKitControlSystemImage>::encode(StreamConnectionEncoder& encoder, const WebCore::AppKitControlSystemImage& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_controlType)>, WebCore::AppKitControlSystemImageType>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_tintColor)>, WebCore::Color>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_useDarkAppearance)>, bool>);
    struct ShouldBeSameSizeAsAppKitControlSystemImage : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebCore::AppKitControlSystemImage>, true> {
        WebCore::AppKitControlSystemImageType m_controlType;
        WebCore::Color m_tintColor;
        bool m_useDarkAppearance;
    };
    static_assert(sizeof(ShouldBeSameSizeAsAppKitControlSystemImage) == sizeof(WebCore::AppKitControlSystemImage));
    static_assert(IsIncreasing < 0
        , offsetof(WebCore::AppKitControlSystemImage, m_controlType)
        , offsetof(WebCore::AppKitControlSystemImage, m_tintColor)
        , offsetof(WebCore::AppKitControlSystemImage, m_useDarkAppearance)
    >);

    encoder << instance.m_tintColor;
    encoder << instance.m_useDarkAppearance;
}

std::optional<Ref<WebCore::AppKitControlSystemImage>> ArgumentCoder<WebCore::AppKitControlSystemImage>::decode(Decoder& decoder)
{
    auto m_tintColor = decoder.decode<WebCore::Color>();
    auto m_useDarkAppearance = decoder.decode<bool>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebCore::ScrollbarTrackCornerSystemImageMac::create(
            WTF::move(*m_tintColor),
            WTF::move(*m_useDarkAppearance)
        )
    };
}

#endif

void ArgumentCoder<WebCore::RectEdges<bool>>::encode(Encoder& encoder, const WebCore::RectEdges<bool>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.top())>, bool>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.right())>, bool>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.bottom())>, bool>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.left())>, bool>);

    encoder << instance.top();
    encoder << instance.right();
    encoder << instance.bottom();
    encoder << instance.left();
}

std::optional<WebCore::RectEdges<bool>> ArgumentCoder<WebCore::RectEdges<bool>>::decode(Decoder& decoder)
{
    auto top = decoder.decode<bool>();
    auto right = decoder.decode<bool>();
    auto bottom = decoder.decode<bool>();
    auto left = decoder.decode<bool>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebCore::RectEdges<bool> {
            WTF::move(*top),
            WTF::move(*right),
            WTF::move(*bottom),
            WTF::move(*left)
        }
    };
}

void ArgumentCoder<WebCore::OpaqueTypeObject>::encode(Encoder& encoder, const WebCore::OpaqueTypeObject& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.member)>, NotDispatchableFromWebContent>);
    struct ShouldBeSameSizeAsOpaqueTypeObject : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebCore::OpaqueTypeObject>, false> {
        NotDispatchableFromWebContent member;
    };
    static_assert(sizeof(ShouldBeSameSizeAsOpaqueTypeObject) == sizeof(WebCore::OpaqueTypeObject));
    static_assert(IsIncreasing < 0
        , offsetof(WebCore::OpaqueTypeObject, member)
    >);

    ASSERT(!isInWebProcess());
    encoder << instance.member;
}

std::optional<WebCore::OpaqueTypeObject> ArgumentCoder<WebCore::OpaqueTypeObject>::decode(Decoder& decoder)
{
    auto member = decoder.decode<NotDispatchableFromWebContent>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebCore::OpaqueTypeObject {
            WTF::move(*member)
        }
    };
}

void ArgumentCoder<WTF::ObjectIdentifier<WebCore::FrameIdentifierType>>::encode(Encoder& encoder, const WTF::ObjectIdentifier<WebCore::FrameIdentifierType>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.toUInt64())>, uint64_t>);

    encoder << instance.toUInt64();
}

std::optional<WTF::ObjectIdentifier<WebCore::FrameIdentifierType>> ArgumentCoder<WTF::ObjectIdentifier<WebCore::FrameIdentifierType>>::decode(Decoder& decoder)
{
    auto toUInt64 = decoder.decode<uint64_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;

    if (!(WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64))) {
#if ENABLE(IPC_TESTING_API)
        decoder.setErrorString("Validation failed: WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)"_s);
#endif
        return std::nullopt;
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WTF::ObjectIdentifier<WebCore::FrameIdentifierType> {
            WTF::move(*toUInt64)
        }
    };
}

void ArgumentCoder<WTF::ObjectIdentifier<WebKit::NotAnIdentifierTag>>::encode(Encoder& encoder, const WTF::ObjectIdentifier<WebKit::NotAnIdentifierTag>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.toUInt64())>, uint64_t>);

    encoder << instance.toUInt64();
}

std::optional<WTF::ObjectIdentifier<WebKit::NotAnIdentifierTag>> ArgumentCoder<WTF::ObjectIdentifier<WebKit::NotAnIdentifierTag>>::decode(Decoder& decoder)
{
    auto toUInt64 = decoder.decode<uint64_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;

    if (!(WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64))) {
#if ENABLE(IPC_TESTING_API)
        decoder.setErrorString("Validation failed: WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)"_s);
#endif
        return std::nullopt;
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WTF::ObjectIdentifier<WebKit::NotAnIdentifierTag> {
            WTF::move(*toUInt64)
        }
    };
}

void ArgumentCoder<WTF::AtomicObjectIdentifier<WebKit::SwiftAtomicTestIdentifierType>>::encode(Encoder& encoder, const WTF::AtomicObjectIdentifier<WebKit::SwiftAtomicTestIdentifierType>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.toUInt64())>, uint64_t>);

    encoder << instance.toUInt64();
}

std::optional<WTF::AtomicObjectIdentifier<WebKit::SwiftAtomicTestIdentifierType>> ArgumentCoder<WTF::AtomicObjectIdentifier<WebKit::SwiftAtomicTestIdentifierType>>::decode(Decoder& decoder)
{
    auto toUInt64 = decoder.decode<uint64_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;

    if (!(WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64))) {
#if ENABLE(IPC_TESTING_API)
        decoder.setErrorString("Validation failed: WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)"_s);
#endif
        return std::nullopt;
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WTF::AtomicObjectIdentifier<WebKit::SwiftAtomicTestIdentifierType> {
            WTF::move(*toUInt64)
        }
    };
}

void ArgumentCoder<Namespace::SwiftInner>::encode(Encoder& encoder, const Namespace::SwiftInner& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value)>, int32_t>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.label)>, String>);
    struct ShouldBeSameSizeAsSwiftInner : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::SwiftInner>, false> {
        int32_t value;
        String label;
    };
    static_assert(sizeof(ShouldBeSameSizeAsSwiftInner) == sizeof(Namespace::SwiftInner));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::SwiftInner, value)
        , offsetof(Namespace::SwiftInner, label)
    >);

    encoder << instance.value;
    encoder << instance.label;
}

std::optional<Namespace::SwiftInner> ArgumentCoder<Namespace::SwiftInner>::decode(Decoder& decoder)
{
    auto value = decoder.decode<int32_t>();
    auto label = decoder.decode<String>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::SwiftInner {
            WTF::move(*value),
            WTF::move(*label)
        }
    };
}

void ArgumentCoder<Namespace::SwiftStruct>::encode(Encoder& encoder, const Namespace::SwiftStruct& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_flag)>, bool>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_name)>, String>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_numbers)>, Vector<uint64_t>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_strings)>, Vector<String>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_optionalDouble)>, std::optional<double>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_markableFrameID)>, Markable<WebCore::FrameIdentifier>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_frameID)>, WebCore::FrameIdentifier>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_atomicID)>, WebKit::SwiftAtomicTestIdentifier>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_inner)>, Namespace::SwiftInner>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_optionalInner)>, std::optional<Namespace::SwiftInner>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_enumValue)>, Namespace::SwiftEnum>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_boolEnum)>, Namespace::SwiftBoolEnum>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_options)>, OptionSet<Namespace::SwiftOptionSet>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_variant)>, Namespace::SwiftVariant>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_default)>, bool>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_notSerialized)>, int>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.accessor())>, float>);

    encoder << instance.m_flag;
    encoder << instance.m_name;
    encoder << instance.m_numbers;
    encoder << instance.m_strings;
    encoder << instance.m_optionalDouble;
    encoder << instance.m_markableFrameID;
    encoder << instance.m_frameID;
    encoder << instance.m_atomicID;
    encoder << instance.m_inner;
    encoder << instance.m_optionalInner;
    encoder << instance.m_enumValue;
    encoder << instance.m_boolEnum;
    encoder << instance.m_options;
    encoder << instance.m_variant;
    encoder << instance.m_default;
    encoder << instance.accessor();
}

std::optional<Namespace::SwiftStruct> ArgumentCoder<Namespace::SwiftStruct>::decode(Decoder& decoder)
{
    auto m_flag = decoder.decode<bool>();
    auto m_name = decoder.decode<String>();
    auto m_numbers = decoder.decode<Vector<uint64_t>>();
    auto m_strings = decoder.decode<Vector<String>>();
    auto m_optionalDouble = decoder.decode<std::optional<double>>();
    auto m_markableFrameID = decoder.decode<Markable<WebCore::FrameIdentifier>>();
    auto m_frameID = decoder.decode<WebCore::FrameIdentifier>();
    auto m_atomicID = decoder.decode<WebKit::SwiftAtomicTestIdentifier>();
    auto m_inner = decoder.decode<Namespace::SwiftInner>();
    auto m_optionalInner = decoder.decode<std::optional<Namespace::SwiftInner>>();
    auto m_enumValue = decoder.decode<Namespace::SwiftEnum>();
    auto m_boolEnum = decoder.decode<Namespace::SwiftBoolEnum>();
    auto m_options = decoder.decode<OptionSet<Namespace::SwiftOptionSet>>();
    auto m_variant = decoder.decode<Namespace::SwiftVariant>();
    auto m_default = decoder.decode<bool>();
    auto accessor = decoder.decode<float>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::SwiftStruct {
            WTF::move(*m_flag),
            WTF::move(*m_name),
            WTF::move(*m_numbers),
            WTF::move(*m_strings),
            WTF::move(*m_optionalDouble),
            WTF::move(*m_markableFrameID),
            WTF::move(*m_frameID),
            WTF::move(*m_atomicID),
            WTF::move(*m_inner),
            WTF::move(*m_optionalInner),
            WTF::move(*m_enumValue),
            WTF::move(*m_boolEnum),
            WTF::move(*m_options),
            WTF::move(*m_variant),
            WTF::move(*m_default),
            WTF::move(*accessor)
        }
    };
}

void ArgumentCoder<Namespace::SwiftNode>::encode(Encoder& encoder, const Namespace::SwiftNode& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.name())>, String>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.children())>, Vector<Ref<Namespace::SwiftNode>>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.optionalLeaf())>, RefPtr<Namespace::SwiftLeaf>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.leaf())>, Ref<Namespace::SwiftLeaf>>);

    encoder << instance.name();
    encoder << instance.children();
    encoder << instance.optionalLeaf();
    encoder << instance.leaf();
}

std::optional<Ref<Namespace::SwiftNode>> ArgumentCoder<Namespace::SwiftNode>::decode(Decoder& decoder)
{
    auto name = decoder.decode<String>();
    auto children = decoder.decode<Vector<Ref<Namespace::SwiftNode>>>();
    auto optionalLeaf = decoder.decode<RefPtr<Namespace::SwiftLeaf>>();
    auto leaf = decoder.decode<Ref<Namespace::SwiftLeaf>>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::SwiftNode::create(
            WTF::move(*name),
            WTF::move(*children),
            WTF::move(*optionalLeaf),
            WTF::move(*leaf)
        )
    };
}

void ArgumentCoder<Namespace::SwiftLeaf>::encode(Encoder& encoder, const Namespace::SwiftLeaf& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_value)>, uint64_t>);
    struct ShouldBeSameSizeAsSwiftLeaf : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::SwiftLeaf>, true> {
        uint64_t m_value;
    };
    static_assert(sizeof(ShouldBeSameSizeAsSwiftLeaf) == sizeof(Namespace::SwiftLeaf));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::SwiftLeaf, m_value)
    >);

    encoder << instance.m_value;
}

std::optional<Ref<Namespace::SwiftLeaf>> ArgumentCoder<Namespace::SwiftLeaf>::decode(Decoder& decoder)
{
    auto m_value = decoder.decode<uint64_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::SwiftLeaf::create(
            WTF::move(*m_value)
        )
    };
}

void ArgumentCoder<Namespace::SwiftBase>::encode(Encoder& encoder, const Namespace::SwiftBase& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.baseValue)>, uint32_t>);
    struct ShouldBeSameSizeAsSwiftBase : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<Namespace::SwiftBase>, false> {
        uint32_t baseValue;
    };
    static_assert(sizeof(ShouldBeSameSizeAsSwiftBase) == sizeof(Namespace::SwiftBase));
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::SwiftBase, baseValue)
    >);

    encoder << instance.baseValue;
}

std::optional<Namespace::SwiftBase> ArgumentCoder<Namespace::SwiftBase>::decode(Decoder& decoder)
{
    auto baseValue = decoder.decode<uint32_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::SwiftBase {
            WTF::move(*baseValue)
        }
    };
}

#if ENABLE(SWIFT_TYPE_CONDITION)
void ArgumentCoder<Namespace::SwiftDerived>::encode(Encoder& encoder, const Namespace::SwiftDerived& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.baseValue)>, uint32_t>);
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::SwiftBase, baseValue)
    >);

    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.derivedValue)>, double>);
    static_assert(IsIncreasing < 0
        , offsetof(Namespace::SwiftDerived, derivedValue)
    >);

    encoder << instance.baseValue;
    encoder << instance.derivedValue;
}

std::optional<Namespace::SwiftDerived> ArgumentCoder<Namespace::SwiftDerived>::decode(Decoder& decoder)
{
    auto baseValue = decoder.decode<uint32_t>();
    auto derivedValue = decoder.decode<double>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        Namespace::SwiftDerived {
            Namespace::SwiftBase {
                WTF::move(*baseValue)
            },
            WTF::move(*derivedValue)
        }
    };
}

#endif

void ArgumentCoder<WTF::ObjectIdentifier<WebCore::TestIdentifierType>>::encode(Encoder& encoder, const WTF::ObjectIdentifier<WebCore::TestIdentifierType>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.toUInt64())>, uint64_t>);

    encoder << instance.toUInt64();
}

std::optional<WTF::ObjectIdentifier<WebCore::TestIdentifierType>> ArgumentCoder<WTF::ObjectIdentifier<WebCore::TestIdentifierType>>::decode(Decoder& decoder)
{
    auto toUInt64 = decoder.decode<uint64_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;

    if (!(WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64))) {
#if ENABLE(IPC_TESTING_API)
        decoder.setErrorString("Validation failed: WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)"_s);
#endif
        return std::nullopt;
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WTF::ObjectIdentifier<WebCore::TestIdentifierType> {
            WTF::move(*toUInt64)
        }
    };
}

void ArgumentCoder<WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType>>::encode(Encoder& encoder, const WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType>& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.toUInt64())>, uint64_t>);

    encoder << instance.toUInt64();
}

std::optional<WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType>> ArgumentCoder<WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType>>::decode(Decoder& decoder)
{
    auto toUInt64 = decoder.decode<uint64_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;

    if (!(WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64))) {
#if ENABLE(IPC_TESTING_API)
        decoder.setErrorString("Validation failed: WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)"_s);
#endif
        return std::nullopt;
    }
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType> {
            WTF::move(*toUInt64)
        }
    };
}

void ArgumentCoder<WebKit::TestPoint>::encode(Encoder& encoder, const WebKit::TestPoint& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.x)>, int32_t>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.y)>, int32_t>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.label)>, std::optional<String>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.kind)>, WebKit::TestKind>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.owner)>, std::optional<WebCore::TestIdentifier>>);
    struct ShouldBeSameSizeAsTestPoint : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebKit::TestPoint>, false> {
        int32_t x;
        int32_t y;
        std::optional<String> label;
        WebKit::TestKind kind;
        std::optional<WebCore::TestIdentifier> owner;
    };
    static_assert(sizeof(ShouldBeSameSizeAsTestPoint) == sizeof(WebKit::TestPoint));
    static_assert(IsIncreasing < 0
        , offsetof(WebKit::TestPoint, x)
        , offsetof(WebKit::TestPoint, y)
        , offsetof(WebKit::TestPoint, label)
        , offsetof(WebKit::TestPoint, kind)
        , offsetof(WebKit::TestPoint, owner)
    >);

    encoder << instance.x;
    encoder << instance.y;
    encoder << instance.label;
    encoder << instance.kind;
    encoder << instance.owner;
}

std::optional<WebKit::TestPoint> ArgumentCoder<WebKit::TestPoint>::decode(Decoder& decoder)
{
    auto x = decoder.decode<int32_t>();
    auto y = decoder.decode<int32_t>();
    auto label = decoder.decode<std::optional<String>>();
    auto kind = decoder.decode<WebKit::TestKind>();
    auto owner = decoder.decode<std::optional<WebCore::TestIdentifier>>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::TestPoint {
            WTF::move(*x),
            WTF::move(*y),
            WTF::move(*label),
            WTF::move(*kind),
            WTF::move(*owner)
        }
    };
}

void ArgumentCoder<WebKit::TestBase>::encode(Encoder& encoder, const WebKit::TestBase& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.baseValue)>, uint32_t>);
    struct ShouldBeSameSizeAsTestBase : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebKit::TestBase>, false> {
        uint32_t baseValue;
    };
    static_assert(sizeof(ShouldBeSameSizeAsTestBase) == sizeof(WebKit::TestBase));
    static_assert(IsIncreasing < 0
        , offsetof(WebKit::TestBase, baseValue)
    >);

    encoder << instance.baseValue;
}

std::optional<WebKit::TestBase> ArgumentCoder<WebKit::TestBase>::decode(Decoder& decoder)
{
    auto baseValue = decoder.decode<uint32_t>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::TestBase {
            WTF::move(*baseValue)
        }
    };
}

void ArgumentCoder<WebKit::TestDerived>::encode(Encoder& encoder, const WebKit::TestDerived& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.baseValue)>, uint32_t>);
    static_assert(IsIncreasing < 0
        , offsetof(WebKit::TestBase, baseValue)
    >);

    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.value())>, uint64_t>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_cache)>, uint32_t>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_protocol)>, bool>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_inout)>, bool>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_kinds)>, Vector<std::optional<WebKit::TestKind>>>);
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.atomicID)>, WebKit::TestAtomicIdentifier>);

    encoder << instance.baseValue;
    encoder << instance.value();
    encoder << instance.m_protocol;
    encoder << instance.m_inout;
    encoder << instance.m_kinds;
    encoder << instance.atomicID;
}

std::optional<WebKit::TestDerived> ArgumentCoder<WebKit::TestDerived>::decode(Decoder& decoder)
{
    auto baseValue = decoder.decode<uint32_t>();
    auto value = decoder.decode<uint64_t>();
    auto m_protocol = decoder.decode<bool>();
    auto m_inout = decoder.decode<bool>();
    auto m_kinds = decoder.decode<Vector<std::optional<WebKit::TestKind>>>();
    auto atomicID = decoder.decode<WebKit::TestAtomicIdentifier>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::TestDerived {
            WebKit::TestBase {
                WTF::move(*baseValue)
            },
            WTF::move(*value),
            WTF::move(*m_protocol),
            WTF::move(*m_inout),
            WTF::move(*m_kinds),
            WTF::move(*atomicID)
        }
    };
}

#if ENABLE(TEST_IPC_TYPE_CONDITION)
void ArgumentCoder<WebKit::TestConditional>::encode(Encoder& encoder, const WebKit::TestConditional& instance)
{
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.kind)>, WebKit::TestKind>);
    struct ShouldBeSameSizeAsTestConditional : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<WebKit::TestConditional>, false> {
        WebKit::TestKind kind;
    };
    static_assert(sizeof(ShouldBeSameSizeAsTestConditional) == sizeof(WebKit::TestConditional));
    static_assert(IsIncreasing < 0
        , offsetof(WebKit::TestConditional, kind)
    >);

    encoder << instance.kind;
}

std::optional<WebKit::TestConditional> ArgumentCoder<WebKit::TestConditional>::decode(Decoder& decoder)
{
    auto kind = decoder.decode<WebKit::TestKind>();
    if (!decoder.isValid()) [[unlikely]]
        return std::nullopt;
    return {
        WebKit::TestConditional {
            WTF::move(*kind)
        }
    };
}

#endif

} // namespace IPC

namespace WTF {

template<> bool isValidEnum<IPC::WebCore_TimingFunction_Subclass>(IPC::EncodedVariantIndex value)
{
IGNORE_WARNINGS_BEGIN("switch-unreachable")
    switch (static_cast<IPC::WebCore_TimingFunction_Subclass>(value)) {
    case IPC::WebCore_TimingFunction_Subclass::LinearTimingFunction:
    case IPC::WebCore_TimingFunction_Subclass::CubicBezierTimingFunction:
#if CONDITION
    case IPC::WebCore_TimingFunction_Subclass::StepsTimingFunction:
#endif
    case IPC::WebCore_TimingFunction_Subclass::SpringTimingFunction:
        return true;
    }
IGNORE_WARNINGS_END
    return false;
}

template<> bool isValidEnum<IPC::WebCore_MoveOnlyBaseClass_Subclass>(IPC::EncodedVariantIndex value)
{
IGNORE_WARNINGS_BEGIN("switch-unreachable")
    switch (static_cast<IPC::WebCore_MoveOnlyBaseClass_Subclass>(value)) {
    case IPC::WebCore_MoveOnlyBaseClass_Subclass::MoveOnlyDerivedClass:
        return true;
    }
IGNORE_WARNINGS_END
    return false;
}

#if ENABLE(SWIFT_IPC)
static_assert(std::is_same_v<WebCore::TestIdentifier, WTF::ObjectIdentifier<WebCore::TestIdentifierType>>, "IPCTypes.TestIdentifier in GeneratedIPCTypes.swift encodes WebCore::TestIdentifier as the WTF::ObjectIdentifier of its template: line in .serialization.in");
#endif

#if ENABLE(SWIFT_IPC)
static_assert(std::is_same_v<WebKit::TestAtomicIdentifier, WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType>>, "IPCTypes.TestAtomicIdentifier in GeneratedIPCTypes.swift encodes WebKit::TestAtomicIdentifier as the WTF::AtomicObjectIdentifier of its template: line in .serialization.in");
#endif

#if ENABLE(BOOL_ENUM)
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<EnumNamespace::BoolEnumType>(uint8_t value)
{
    switch (value) {
    case 0:
    case 1:
        return true;
    }
    return false;
}
#endif

template<> WEBKIT_SHARED_EXPORT bool isValidEnum<EnumWithoutNamespace>(uint8_t value)
{
    switch (static_cast<EnumWithoutNamespace>(value)) {
    case EnumWithoutNamespace::Value1:
    case EnumWithoutNamespace::Value2:
    case EnumWithoutNamespace::Value3:
        return true;
    }
    return false;
}

#if ENABLE(UINT16_ENUM)
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<EnumNamespace::EnumType>(uint16_t value)
{
    switch (static_cast<EnumNamespace::EnumType>(value)) {
    case EnumNamespace::EnumType::FirstValue:
#if ENABLE(ENUM_VALUE_CONDITION)
    case EnumNamespace::EnumType::SecondValue:
#endif
        return true;
    }
    return false;
}
#endif

template<> WEBKIT_SHARED_EXPORT bool isValidOptionSet<EnumNamespace2::OptionSetEnumType>(OptionSet<EnumNamespace2::OptionSetEnumType> value)
{
    // Empty switch to catch missing values.
    switch (static_cast<EnumNamespace2::OptionSetEnumType>(value.toRaw())) {
    case EnumNamespace2::OptionSetEnumType::OptionSetFirstValue:
#if ENABLE(OPTION_SET_SECOND_VALUE)
    case EnumNamespace2::OptionSetEnumType::OptionSetSecondValue:
#endif
#if !(ENABLE(OPTION_SET_SECOND_VALUE))
    case EnumNamespace2::OptionSetEnumType::OptionSetSecondValueElse:
#endif
    case EnumNamespace2::OptionSetEnumType::OptionSetThirdValue:
        (void)0;
    }

    constexpr uint8_t allValidBitsValue = 0
        | static_cast<uint8_t>(EnumNamespace2::OptionSetEnumType::OptionSetFirstValue)
#if ENABLE(OPTION_SET_SECOND_VALUE)
        | static_cast<uint8_t>(EnumNamespace2::OptionSetEnumType::OptionSetSecondValue)
#endif
#if !(ENABLE(OPTION_SET_SECOND_VALUE))
        | static_cast<uint8_t>(EnumNamespace2::OptionSetEnumType::OptionSetSecondValueElse)
#endif
        | static_cast<uint8_t>(EnumNamespace2::OptionSetEnumType::OptionSetThirdValue)
        | 0;
    return (value.toRaw() | allValidBitsValue) == allValidBitsValue;
}

template<> WEBKIT_SHARED_EXPORT bool isValidOptionSet<OptionSetEnumFirstCondition>(OptionSet<OptionSetEnumFirstCondition> value)
{
    // Empty switch to catch missing values.
    switch (static_cast<OptionSetEnumFirstCondition>(value.toRaw())) {
#if ENABLE(OPTION_SET_FIRST_VALUE)
    case OptionSetEnumFirstCondition::OptionSetFirstValue:
#endif
    case OptionSetEnumFirstCondition::OptionSetSecondValue:
    case OptionSetEnumFirstCondition::OptionSetThirdValue:
        (void)0;
    }

    constexpr uint32_t allValidBitsValue = 0
#if ENABLE(OPTION_SET_FIRST_VALUE)
        | static_cast<uint32_t>(OptionSetEnumFirstCondition::OptionSetFirstValue)
#endif
        | static_cast<uint32_t>(OptionSetEnumFirstCondition::OptionSetSecondValue)
        | static_cast<uint32_t>(OptionSetEnumFirstCondition::OptionSetThirdValue)
        | 0;
    return (value.toRaw() | allValidBitsValue) == allValidBitsValue;
}

template<> WEBKIT_SHARED_EXPORT bool isValidOptionSet<OptionSetEnumLastCondition>(OptionSet<OptionSetEnumLastCondition> value)
{
    // Empty switch to catch missing values.
    switch (static_cast<OptionSetEnumLastCondition>(value.toRaw())) {
    case OptionSetEnumLastCondition::OptionSetFirstValue:
    case OptionSetEnumLastCondition::OptionSetSecondValue:
#if ENABLE(OPTION_SET_THIRD_VALUE)
    case OptionSetEnumLastCondition::OptionSetThirdValue:
#endif
        (void)0;
    }

    constexpr uint32_t allValidBitsValue = 0
        | static_cast<uint32_t>(OptionSetEnumLastCondition::OptionSetFirstValue)
        | static_cast<uint32_t>(OptionSetEnumLastCondition::OptionSetSecondValue)
#if ENABLE(OPTION_SET_THIRD_VALUE)
        | static_cast<uint32_t>(OptionSetEnumLastCondition::OptionSetThirdValue)
#endif
        | 0;
    return (value.toRaw() | allValidBitsValue) == allValidBitsValue;
}

template<> WEBKIT_SHARED_EXPORT bool isValidOptionSet<OptionSetEnumAllCondition>(OptionSet<OptionSetEnumAllCondition> value)
{
    // Empty switch to catch missing values.
    switch (static_cast<OptionSetEnumAllCondition>(value.toRaw())) {
#if ENABLE(OPTION_SET_FIRST_VALUE)
    case OptionSetEnumAllCondition::OptionSetFirstValue:
#endif
#if ENABLE(OPTION_SET_SECOND_VALUE)
    case OptionSetEnumAllCondition::OptionSetSecondValue:
#endif
#if ENABLE(OPTION_SET_THIRD_VALUE)
    case OptionSetEnumAllCondition::OptionSetThirdValue:
#endif
        (void)0;
    }

    constexpr uint32_t allValidBitsValue = 0
#if ENABLE(OPTION_SET_FIRST_VALUE)
        | static_cast<uint32_t>(OptionSetEnumAllCondition::OptionSetFirstValue)
#endif
#if ENABLE(OPTION_SET_SECOND_VALUE)
        | static_cast<uint32_t>(OptionSetEnumAllCondition::OptionSetSecondValue)
#endif
#if ENABLE(OPTION_SET_THIRD_VALUE)
        | static_cast<uint32_t>(OptionSetEnumAllCondition::OptionSetThirdValue)
#endif
        | 0;
    return (value.toRaw() | allValidBitsValue) == allValidBitsValue;
}

#if (ENABLE(OUTER_CONDITION)) && (ENABLE(INNER_CONDITION))
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<EnumNamespace::InnerEnumType>(uint8_t value)
{
    switch (static_cast<EnumNamespace::InnerEnumType>(value)) {
    case EnumNamespace::InnerEnumType::InnerValue:
#if ENABLE(INNER_INNER_CONDITION)
    case EnumNamespace::InnerEnumType::InnerInnerValue:
#endif
#if !(ENABLE(INNER_INNER_CONDITION))
    case EnumNamespace::InnerEnumType::OtherInnerInnerValue:
#endif
        return true;
    }
    return false;
}
#endif

#if (ENABLE(OUTER_CONDITION)) && (!(ENABLE(INNER_CONDITION)))
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<EnumNamespace::InnerBoolType>(uint8_t value)
{
    switch (value) {
    case 0:
    case 1:
        return true;
    }
    return false;
}
#endif

static_assert(sizeof(std::underlying_type_t<Namespace::SwiftEnum>) == sizeof(uint8_t), "IPCTypes.SwiftEnum in GeneratedSerializers.swift has the size of the underlying type in .serialization.in");
static_assert(!static_cast<uint8_t>(Namespace::SwiftEnum::FirstValue), "IPCTypes.SwiftEnum in GeneratedSerializers.swift numbers values in .serialization.in order");
static_assert(static_cast<uint8_t>(Namespace::SwiftEnum::HTTPSOnly) == 1, "IPCTypes.SwiftEnum in GeneratedSerializers.swift numbers values in .serialization.in order");
static_assert(static_cast<uint8_t>(Namespace::SwiftEnum::URL) == 2, "IPCTypes.SwiftEnum in GeneratedSerializers.swift numbers values in .serialization.in order");
static_assert(static_cast<uint8_t>(Namespace::SwiftEnum::Default) == 3, "IPCTypes.SwiftEnum in GeneratedSerializers.swift numbers values in .serialization.in order");
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<Namespace::SwiftEnum>(uint8_t value)
{
    switch (static_cast<Namespace::SwiftEnum>(value)) {
    case Namespace::SwiftEnum::FirstValue:
    case Namespace::SwiftEnum::HTTPSOnly:
    case Namespace::SwiftEnum::URL:
    case Namespace::SwiftEnum::Default:
        return true;
    }
    return false;
}

static_assert(sizeof(std::underlying_type_t<Namespace::SwiftBoolEnum>) == sizeof(bool), "IPCTypes.SwiftBoolEnum in GeneratedSerializers.swift has the size of the underlying type in .serialization.in");
static_assert(!static_cast<bool>(Namespace::SwiftBoolEnum::No), "IPCTypes.SwiftBoolEnum in GeneratedSerializers.swift numbers values in .serialization.in order");
static_assert(static_cast<bool>(Namespace::SwiftBoolEnum::Yes) == 1, "IPCTypes.SwiftBoolEnum in GeneratedSerializers.swift numbers values in .serialization.in order");
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<Namespace::SwiftBoolEnum>(bool value)
{
    switch (static_cast<uint8_t>(value)) {
    case 0:
    case 1:
        return true;
    }
    return false;
}

static_assert(sizeof(std::underlying_type_t<Namespace::SwiftOptionSet>) == sizeof(uint16_t), "IPCTypes.SwiftOptionSet in GeneratedSerializers.swift has the size of the underlying type in .serialization.in");
static_assert(static_cast<uint16_t>(Namespace::SwiftOptionSet::FirstOption) == (1ull << 0), "IPCTypes.SwiftOptionSet in GeneratedSerializers.swift numbers values in .serialization.in order");
static_assert(static_cast<uint16_t>(Namespace::SwiftOptionSet::SecondOption) == (1ull << 1), "IPCTypes.SwiftOptionSet in GeneratedSerializers.swift numbers values in .serialization.in order");
template<> WEBKIT_SHARED_EXPORT bool isValidOptionSet<Namespace::SwiftOptionSet>(OptionSet<Namespace::SwiftOptionSet> value)
{
    // Empty switch to catch missing values.
    switch (static_cast<Namespace::SwiftOptionSet>(value.toRaw())) {
    case Namespace::SwiftOptionSet::FirstOption:
    case Namespace::SwiftOptionSet::SecondOption:
        (void)0;
    }

    constexpr uint16_t allValidBitsValue = 0
        | static_cast<uint16_t>(Namespace::SwiftOptionSet::FirstOption)
        | static_cast<uint16_t>(Namespace::SwiftOptionSet::SecondOption)
        | 0;
    return (value.toRaw() | allValidBitsValue) == allValidBitsValue;
}

static_assert(sizeof(std::underlying_type_t<WebKit::TestKind>) == sizeof(uint8_t), "IPCTypes.TestKind in GeneratedIPCTypes.swift has the size of the underlying type in .serialization.in");
static_assert(!static_cast<uint8_t>(WebKit::TestKind::First), "IPCTypes.TestKind in GeneratedIPCTypes.swift numbers values in .serialization.in order");
static_assert(static_cast<uint8_t>(WebKit::TestKind::Second) == 1, "IPCTypes.TestKind in GeneratedIPCTypes.swift numbers values in .serialization.in order");
template<> WEBKIT_SHARED_EXPORT bool isValidEnum<WebKit::TestKind>(uint8_t value)
{
    switch (static_cast<WebKit::TestKind>(value)) {
    case WebKit::TestKind::First:
    case WebKit::TestKind::Second:
        return true;
    }
    return false;
}

} // namespace WTF

IGNORE_WARNINGS_END
