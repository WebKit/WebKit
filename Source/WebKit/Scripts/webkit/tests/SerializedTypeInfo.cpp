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
#include "SerializedTypeInfo.h"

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
#include "GeneratedWebKitSecureCoding.h"
#include "HeaderWithoutCondition"
#include "LayerProperties.h"
#include "PlatformClass.h"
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

static_assert(std::is_same_v<WebCore::SharedStringHash,
    uint32_t
>);
static_assert(std::is_same_v<WebCore::UsingWithSemicolon,
    uint32_t
>);
#if OS(WINDOWS)
static_assert(std::is_same_v<WTF::ProcessID,
    int
>);
#endif
#if !(OS(WINDOWS))
static_assert(std::is_same_v<WTF::ProcessID,
    pid_t
>);
#endif
static_assert(std::is_same_v<WebCore::AliasOpaqueTypeWrapper,
    Variant<int, Vector<uint8_t>>
>);
static_assert(std::is_same_v<WebCore::ConditionalVariant,
    Variant<
        int,
#if USE(CHAR)
        char,
#endif
        double
    >
>);
static_assert(std::is_same_v<WebCore::NonConditionalVariant,
    Variant<int, double>
>);
static_assert(std::is_same_v<Namespace::SwiftVariant,
    Variant<std::monostate, uint64_t, String, Vector<String>, Namespace::SwiftInner, Ref<Namespace::SwiftNode>>
>);
static_assert(std::is_same_v<Namespace::SwiftMultiLineVariant,
    Variant<
        WebCore::FrameIdentifier,
        std::optional<Namespace::SwiftEnum>
    >
>);

#if ENABLE(IPC_TESTING_API)

namespace WebKit {

template<typename E> uint64_t enumValueForIPCTestAPI(E e)
{
    return static_cast<std::make_unsigned_t<std::underlying_type_t<E>>>(e);
}

Vector<SerializedTypeInfo> allSerializedTypes()
{
    return {
#if ENABLE(TEST_FEATURE)
        { "Namespace::Subnamespace::StructName"_s, {
            {
                "FirstMemberType"_s,
                "firstMemberName"_s
            },
#if ENABLE(SECOND_MEMBER)
            {
                "SecondMemberType"_s,
                "secondMemberName"_s
            },
#endif
            {
                "RetainPtr<CFTypeRef>"_s,
                "nullableTestMember"_s
            },
        } },
#endif // ENABLE(TEST_FEATURE)
        { "Namespace::OtherClass"_s, {
            {
                "int"_s,
                "a"_s
            },
            {
                "bool"_s,
                "b"_s
            },
            {
                "RetainPtr<NSArray>"_s,
                "dataDetectorResults"_s
            },
        } },
        { "Namespace::ClassWithMemberPrecondition"_s, {
            {
                "RetainPtr<PKPaymentMethod>"_s,
                "m_pkPaymentMethod"_s
            },
        } },
        { "Namespace::ReturnRefClass"_s, {
            {
                "double"_s,
                "functionCall().member1"_s
            },
            {
                "double"_s,
                "functionCall().member2"_s
            },
            {
                "std::unique_ptr<int>"_s,
                "uniqueMember"_s
            },
        } },
        { "Namespace::ConstMemberClass"_s, {
            {
                "Vector<int>"_s,
                "values()"_s
            },
            {
                "Vector<double>"_s,
                "segments"_s
            },
            {
                "std::unique_ptr<int>"_s,
                "uniqueMember"_s
            },
        } },
        { "Namespace::ReturnConstRefClass"_s, {
            {
                "double"_s,
                "member"_s
            },
        } },
        { "Namespace::ReturnUniqueRefClass"_s, {
            {
                "int"_s,
                "member"_s
            },
        } },
        { "Namespace::CreateUsingUniqueRefClass"_s, {
            {
                "int"_s,
                "member"_s
            },
        } },
        { "Namespace::EmptyConstructorStruct"_s, {
            {
                "int"_s,
                "m_int"_s
            },
            {
                "double"_s,
                "m_double"_s
            },
        } },
        { "Namespace::EmptyConstructorWithIf"_s, {
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
            {
                "MemberType"_s,
                "m_type"_s
            },
#endif
#if CONDITION_AROUND_M_TYPE_AND_M_VALUE
            {
                "OtherMemberType"_s,
                "m_value"_s
            },
#endif
        } },
        { "WithoutNamespace"_s, {
            {
                "int"_s,
                "a"_s
            },
        } },
        { "WithoutNamespaceWithAttributes"_s, {
            {
                "int"_s,
                "a"_s
            },
        } },
        { "WebCore::InheritsFrom"_s, {
            {
                "int"_s,
                "a"_s
            },
            {
                "float"_s,
                "b"_s
            },
        } },
        { "WebCore::InheritanceGrandchild"_s, {
            {
                "int"_s,
                "a"_s
            },
            {
                "float"_s,
                "b"_s
            },
            {
                "double"_s,
                "c"_s
            },
        } },
        { "Seconds"_s, {
            {
                "double"_s,
                "value()"_s
            },
        } },
        { "CreateUsingClass"_s, {
            {
                "double"_s,
                "value"_s
            },
        } },
        { "WebCore::FloatBoxExtent"_s, {
            {
                "float"_s,
                "top()"_s
            },
            {
                "float"_s,
                "right()"_s
            },
            {
                "float"_s,
                "bottom()"_s
            },
            {
                "float"_s,
                "left()"_s
            },
        } },
        { "SoftLinkedMember"_s, {
            {
                "RetainPtr<DDActionContext>"_s,
                "firstMember"_s
            },
            {
                "RetainPtr<DDActionContext>"_s,
                "secondMember"_s
            },
        } },
        { "WebCore::TimingFunction"_s, {
            { "Variant<"
                "WebCore::LinearTimingFunction"
                ", WebCore::CubicBezierTimingFunction"
#if CONDITION
                ", WebCore::StepsTimingFunction"
#endif
                ", WebCore::SpringTimingFunction"
            ">"_s, "subclasses"_s }
        } },
#if ENABLE(TEST_FEATURE)
        { "Namespace::ConditionalCommonClass"_s, {
            {
                "int"_s,
                "value"_s
            },
        } },
#endif // ENABLE(TEST_FEATURE)
        { "Namespace::CommonClass"_s, {
            {
                "int"_s,
                "value"_s
            },
            {
                "WebCore::TimingFunction"_s,
                "nonRefMemberWithSubclasses"_s
            },
        } },
        { "Namespace::AnotherCommonClass"_s, {
            {
                "int"_s,
                "value"_s
            },
        } },
        { "WebCore::MoveOnlyBaseClass"_s, {
            { "Variant<"
                "WebCore::MoveOnlyDerivedClass"
            ">"_s, "subclasses"_s }
        } },
        { "WebCore::MoveOnlyDerivedClass"_s, {
            {
                "int"_s,
                "firstMember"_s
            },
            {
                "int"_s,
                "secondMember"_s
            },
        } },
        { "WebKit::PlatformClass"_s, {
            {
                "int"_s,
                "value"_s
            },
        } },
        { "WebKit::CustomEncoded"_s, {
            {
                "int"_s,
                "value"_s
            },
        } },
        { "WebKit::LayerProperties"_s, {
            {
                "OptionalTuple<"
                    "String"
#if ENABLE(FEATURE)
                    ", std::unique_ptr<WebCore::TransformationMatrix>"
#endif
                    ", bool"
                ">"_s,
                "OptionalTuple<"
                    "name"
#if ENABLE(FEATURE)
                    ", featureEnabledMember"
#endif
                    ", bitFieldMember"
                ">"_s
            },
        } },
        { "WebKit::TemplateTest"_s, {
            {
                "bool"_s,
                "value"_s
            },
        } },
        { "WebCore::ScrollingStateFrameHostingNode"_s, {
            {
                "WebCore::ScrollingNodeID"_s,
                "scrollingNodeID()"_s
            },
            {
                "Vector<Ref<WebCore::ScrollingStateNode>>"_s,
                "children()"_s
            },
            {
                "OptionalTuple<"
                    "std::optional<WebCore::PlatformLayerIdentifier>"
                ">"_s,
                "OptionalTuple<"
                    "layer().layerIDForEncoding()"
                ">"_s
            },
        } },
        { "WebCore::ScrollingStateFrameHostingNodeWithStuffAfterTuple"_s, {
            {
                "WebCore::ScrollingNodeID"_s,
                "scrollingNodeID()"_s
            },
            {
                "Vector<Ref<WebCore::ScrollingStateNode>>"_s,
                "children()"_s
            },
            {
                "OptionalTuple<"
                    "std::optional<WebCore::PlatformLayerIdentifier>"
                    ", bool"
                ">"_s,
                "OptionalTuple<"
                    "layer().layerIDForEncoding()"
                    ", otherMember"
                ">"_s
            },
            {
                "int"_s,
                "memberAfterTuple"_s
            },
        } },
        { "RequestEncodedWithBody"_s, {
            {
                "WebCore::ResourceRequest"_s,
                "request"_s
            },
            {
                "IPC::FormDataReference"_s,
                "requestBody"_s
            },
        } },
        { "RequestEncodedWithBodyRValue"_s, {
            {
                "WebCore::ResourceRequest"_s,
                "request"_s
            },
            {
                "IPC::FormDataReference"_s,
                "requestBody"_s
            },
        } },
#if USE(AVFOUNDATION)
        { "WebKit::CoreIPCAVOutputContext"_s, {
            { "RetainPtr<NSString>"_s , "AVOutputContextSerializationKeyContextID"_s },
            { "RetainPtr<NSString>"_s , "AVOutputContextSerializationKeyContextType"_s },
        } },
        { "AVOutputContext"_s, {
            { "WebKit::CoreIPCAVOutputContext"_s, "wrapper"_s }
        } },
#endif // USE(AVFOUNDATION)
        { "WebKit::CoreIPCNSSomeFoundationType"_s, {
            { "RetainPtr<NSString>"_s , "StringKey"_s },
            { "RetainPtr<NSNumber>"_s , "NumberKey"_s },
            { "RetainPtr<NSNumber>"_s , "OptionalNumberKey"_s },
            { "RetainPtr<NSArray>"_s , "ArrayKey"_s },
            { "RetainPtr<NSArray>"_s , "OptionalArrayKey"_s },
            { "RetainPtr<NSDictionary>"_s , "DictionaryKey"_s },
            { "RetainPtr<NSDictionary>"_s , "OptionalDictionaryKey"_s },
        } },
        { "NSSomeFoundationType"_s, {
            { "WebKit::CoreIPCNSSomeFoundationType"_s, "wrapper"_s }
        } },
        { "WebKit::CoreIPCclass NSSomeOtherFoundationType"_s, {
            { "RetainPtr<NSDictionary>"_s , "DictionaryKey"_s },
        } },
        { "class NSSomeOtherFoundationType"_s, {
            { "WebKit::CoreIPCclass NSSomeOtherFoundationType"_s, "wrapper"_s }
        } },
#if ENABLE(DATA_DETECTION)
        { "WebKit::CoreIPCDDScannerResult"_s, {
            { "RetainPtr<NSString>"_s , "StringKey"_s },
            { "RetainPtr<NSNumber>"_s , "NumberKey"_s },
            { "RetainPtr<NSNumber>"_s , "OptionalNumberKey"_s },
            { "Vector<RetainPtr<DDScannerResult>>"_s , "ArrayKey"_s },
            { "std::optional<Vector<RetainPtr<DDScannerResult>>>"_s , "OptionalArrayKey"_s },
            { "Vector<std::pair<String, RetainPtr<Number>>>"_s , "DictionaryKey"_s },
            { "std::optional<Vector<std::pair<String, RetainPtr<DDScannerResult>>>>"_s , "OptionalDictionaryKey"_s },
            { "Vector<RetainPtr<NSData>>"_s , "DataArrayKey"_s },
            { "Vector<RetainPtr<SecTrustRef>>"_s , "SecTrustArrayKey"_s },
        } },
        { "DDScannerResult"_s, {
            { "WebKit::CoreIPCDDScannerResult"_s, "wrapper"_s }
        } },
#endif // ENABLE(DATA_DETECTION)
        { "CFFooRef"_s, {
            { "WebKit::FooWrapper"_s, "wrapper"_s }
        } },
#if USE(CFBAR)
        { "CFBarRef"_s, {
            { "WebKit::BarWrapper"_s, "wrapper"_s }
        } },
#endif // USE(CFBAR)
#if USE(CFSTRING)
        { "CFStringRef"_s, {
            { "String"_s, "wrapper"_s }
        } },
#endif // USE(CFSTRING)
#if USE(SKIA)
        { "SkFooBar"_s, {
            {
                "int"_s,
                "foo()"_s
            },
            {
                "double"_s,
                "bar()"_s
            },
        } },
#endif // USE(SKIA)
#if USE(GLIB)
        { "GRefPtr<GFooBar>"_s, {
            {
                "int"_s,
                "foo()"_s
            },
            {
                "double"_s,
                "bar()"_s
            },
        } },
#endif // USE(GLIB)
        { "WebKit::RValueWithFunctionCalls"_s, {
            {
                "SandboxExtensionHandle"_s,
                "callFunction()"_s
            },
        } },
        { "WebKit::RemoteVideoFrameReference"_s, {
            {
                "WebKit::RemoteVideoFrameIdentifier"_s,
                "identifier()"_s
            },
            {
                "uint64_t"_s,
                "version()"_s
            },
        } },
        { "WebKit::RemoteVideoFrameWriteReference"_s, {
            {
                "IPC::ObjectIdentifierReference<WebKit::RemoteVideoFrameIdentifier>"_s,
                "reference()"_s
            },
            {
                "uint64_t"_s,
                "pendingReads()"_s
            },
        } },
#if ENABLE(OUTER_CONDITION)
        { "Namespace::OuterClass"_s, {
            {
                "int"_s,
                "outerValue"_s
            },
        } },
#endif // ENABLE(OUTER_CONDITION)
#if !(ENABLE(OUTER_CONDITION))
        { "Namespace::OtherOuterClass"_s, {
            {
                "int"_s,
                "outerValue"_s
            },
        } },
#endif // !(ENABLE(OUTER_CONDITION))
#if USE(APPKIT)
        { "WebCore::AppKitControlSystemImage"_s, {
            {
                "WebCore::Color"_s,
                "m_tintColor"_s
            },
            {
                "bool"_s,
                "m_useDarkAppearance"_s
            },
        } },
#endif // USE(APPKIT)
        { "WebCore::RectEdges<bool>"_s, {
            {
                "bool"_s,
                "top()"_s
            },
            {
                "bool"_s,
                "right()"_s
            },
            {
                "bool"_s,
                "bottom()"_s
            },
            {
                "bool"_s,
                "left()"_s
            },
        } },
        { "WebCore::OpaqueTypeObject"_s, {
            {
                "NotDispatchableFromWebContent"_s,
                "member"_s
            },
        } },
        { "ObjectIdentifier"_s, {
            {
                "uint64_t"_s,
                "toUInt64()"_s
            },
        } },
        { "AtomicObjectIdentifier"_s, {
            {
                "uint64_t"_s,
                "toUInt64()"_s
            },
        } },
        { "Namespace::SwiftInner"_s, {
            {
                "int32_t"_s,
                "value"_s
            },
            {
                "String"_s,
                "label"_s
            },
        } },
        { "Namespace::SwiftStruct"_s, {
            {
                "bool"_s,
                "m_flag"_s
            },
            {
                "String"_s,
                "m_name"_s
            },
            {
                "Vector<uint64_t>"_s,
                "m_numbers"_s
            },
            {
                "Vector<String>"_s,
                "m_strings"_s
            },
            {
                "std::optional<double>"_s,
                "m_optionalDouble"_s
            },
            {
                "Markable<WebCore::FrameIdentifier>"_s,
                "m_markableFrameID"_s
            },
            {
                "WebCore::FrameIdentifier"_s,
                "m_frameID"_s
            },
            {
                "WebKit::SwiftAtomicTestIdentifier"_s,
                "m_atomicID"_s
            },
            {
                "Namespace::SwiftInner"_s,
                "m_inner"_s
            },
            {
                "std::optional<Namespace::SwiftInner>"_s,
                "m_optionalInner"_s
            },
            {
                "Namespace::SwiftEnum"_s,
                "m_enumValue"_s
            },
            {
                "Namespace::SwiftBoolEnum"_s,
                "m_boolEnum"_s
            },
            {
                "OptionSet<Namespace::SwiftOptionSet>"_s,
                "m_options"_s
            },
            {
                "Namespace::SwiftVariant"_s,
                "m_variant"_s
            },
            {
                "bool"_s,
                "m_default"_s
            },
            {
                "float"_s,
                "accessor()"_s
            },
        } },
        { "Namespace::SwiftNode"_s, {
            {
                "String"_s,
                "name()"_s
            },
            {
                "Vector<Ref<Namespace::SwiftNode>>"_s,
                "children()"_s
            },
            {
                "RefPtr<Namespace::SwiftLeaf>"_s,
                "optionalLeaf()"_s
            },
            {
                "Ref<Namespace::SwiftLeaf>"_s,
                "leaf()"_s
            },
        } },
        { "Namespace::SwiftLeaf"_s, {
            {
                "uint64_t"_s,
                "m_value"_s
            },
        } },
        { "Namespace::SwiftBase"_s, {
            {
                "uint32_t"_s,
                "baseValue"_s
            },
        } },
#if ENABLE(SWIFT_TYPE_CONDITION)
        { "Namespace::SwiftDerived"_s, {
            {
                "uint32_t"_s,
                "baseValue"_s
            },
            {
                "double"_s,
                "derivedValue"_s
            },
        } },
#endif // ENABLE(SWIFT_TYPE_CONDITION)
        { "ObjectIdentifier"_s, {
            {
                "uint64_t"_s,
                "toUInt64()"_s
            },
        } },
        { "AtomicObjectIdentifier"_s, {
            {
                "uint64_t"_s,
                "toUInt64()"_s
            },
        } },
        { "WebKit::TestPoint"_s, {
            {
                "int32_t"_s,
                "x"_s
            },
            {
                "int32_t"_s,
                "y"_s
            },
            {
                "std::optional<String>"_s,
                "label"_s
            },
            {
                "WebKit::TestKind"_s,
                "kind"_s
            },
            {
                "std::optional<WebCore::TestIdentifier>"_s,
                "owner"_s
            },
        } },
        { "WebKit::TestBase"_s, {
            {
                "uint32_t"_s,
                "baseValue"_s
            },
        } },
        { "WebKit::TestDerived"_s, {
            {
                "uint32_t"_s,
                "baseValue"_s
            },
            {
                "uint64_t"_s,
                "value()"_s
            },
            {
                "bool"_s,
                "m_protocol"_s
            },
            {
                "bool"_s,
                "m_inout"_s
            },
            {
                "Vector<std::optional<WebKit::TestKind>>"_s,
                "m_kinds"_s
            },
            {
                "WebKit::TestAtomicIdentifier"_s,
                "atomicID"_s
            },
        } },
#if ENABLE(TEST_IPC_TYPE_CONDITION)
        { "WebKit::TestConditional"_s, {
            {
                "WebKit::TestKind"_s,
                "kind"_s
            },
        } },
#endif // ENABLE(TEST_IPC_TYPE_CONDITION)
#if USE(PASSKIT)
        { "PKPaymentMethod"_s, {
            { "WebKit::CoreIPCPKPaymentMethod"_s, "wrapper"_s }
        } },
#endif // USE(PASSKIT)
        { "NSNull"_s, {
            { "WebKit::CoreIPCNull"_s, "wrapper"_s }
        } },
        { "WebCore::SharedStringHash"_s, {
        {
            "uint32_t"_s
            , "alias"_s }
        } },
        { "WebCore::UsingWithSemicolon"_s, {
        {
            "uint32_t"_s
            , "alias"_s }
        } },
#if OS(WINDOWS)
        { "WTF::ProcessID"_s, {
        {
            "int"_s
            , "alias"_s }
        } },
#endif
#if !(OS(WINDOWS))
        { "WTF::ProcessID"_s, {
        {
            "pid_t"_s
            , "alias"_s }
        } },
#endif
        { "WebCore::AliasOpaqueTypeWrapper"_s, {
        {
            "Variant<int, Vector<uint8_t>>"_s
            , "alias"_s }
        } },
        { "WebCore::ConditionalVariant"_s, {
        {
            "Variant<"
            "int, "
#if USE(CHAR)
            "char, "
#endif
            "double"
            ">"_s
            , "alias"_s }
        } },
        { "WebCore::NonConditionalVariant"_s, {
        {
            "Variant<int, double>"_s
            , "alias"_s }
        } },
        { "Namespace::SwiftVariant"_s, {
        {
            "Variant<std::monostate, uint64_t, String, Vector<String>, Namespace::SwiftInner, Ref<Namespace::SwiftNode>>"_s
            , "alias"_s }
        } },
        { "Namespace::SwiftMultiLineVariant"_s, {
        {
            "Variant<"
            "WebCore::FrameIdentifier, "
            "std::optional<Namespace::SwiftEnum>"
            ">"_s
            , "alias"_s }
        } },
    };
}

Vector<SerializedEnumInfo> allSerializedEnums()
{
    return {
#if ENABLE(BOOL_ENUM)
        { "EnumNamespace::BoolEnumType"_s, sizeof(EnumNamespace::BoolEnumType), false, {
            { 0, "false"_s },
            { 1, "true"_s }
        } },
#endif
        { "EnumWithoutNamespace"_s, sizeof(EnumWithoutNamespace), false, {
            { enumValueForIPCTestAPI(EnumWithoutNamespace::Value1), "Value1"_s },
            { enumValueForIPCTestAPI(EnumWithoutNamespace::Value2), "Value2"_s },
            { enumValueForIPCTestAPI(EnumWithoutNamespace::Value3), "Value3"_s },
        } },
#if ENABLE(UINT16_ENUM)
        { "EnumNamespace::EnumType"_s, sizeof(EnumNamespace::EnumType), false, {
            { enumValueForIPCTestAPI(EnumNamespace::EnumType::FirstValue), "FirstValue"_s },
#if ENABLE(ENUM_VALUE_CONDITION)
            { enumValueForIPCTestAPI(EnumNamespace::EnumType::SecondValue), "SecondValue"_s },
#endif
        } },
#endif
        { "EnumNamespace2::OptionSetEnumType"_s, sizeof(EnumNamespace2::OptionSetEnumType), true, {
            { enumValueForIPCTestAPI(EnumNamespace2::OptionSetEnumType::OptionSetFirstValue), "OptionSetFirstValue"_s },
#if ENABLE(OPTION_SET_SECOND_VALUE)
            { enumValueForIPCTestAPI(EnumNamespace2::OptionSetEnumType::OptionSetSecondValue), "OptionSetSecondValue"_s },
#endif
#if !(ENABLE(OPTION_SET_SECOND_VALUE))
            { enumValueForIPCTestAPI(EnumNamespace2::OptionSetEnumType::OptionSetSecondValueElse), "OptionSetSecondValueElse"_s },
#endif
            { enumValueForIPCTestAPI(EnumNamespace2::OptionSetEnumType::OptionSetThirdValue), "OptionSetThirdValue"_s },
        } },
        { "OptionSetEnumFirstCondition"_s, sizeof(OptionSetEnumFirstCondition), true, {
#if ENABLE(OPTION_SET_FIRST_VALUE)
            { enumValueForIPCTestAPI(OptionSetEnumFirstCondition::OptionSetFirstValue), "OptionSetFirstValue"_s },
#endif
            { enumValueForIPCTestAPI(OptionSetEnumFirstCondition::OptionSetSecondValue), "OptionSetSecondValue"_s },
            { enumValueForIPCTestAPI(OptionSetEnumFirstCondition::OptionSetThirdValue), "OptionSetThirdValue"_s },
        } },
        { "OptionSetEnumLastCondition"_s, sizeof(OptionSetEnumLastCondition), true, {
            { enumValueForIPCTestAPI(OptionSetEnumLastCondition::OptionSetFirstValue), "OptionSetFirstValue"_s },
            { enumValueForIPCTestAPI(OptionSetEnumLastCondition::OptionSetSecondValue), "OptionSetSecondValue"_s },
#if ENABLE(OPTION_SET_THIRD_VALUE)
            { enumValueForIPCTestAPI(OptionSetEnumLastCondition::OptionSetThirdValue), "OptionSetThirdValue"_s },
#endif
        } },
        { "OptionSetEnumAllCondition"_s, sizeof(OptionSetEnumAllCondition), true, {
#if ENABLE(OPTION_SET_FIRST_VALUE)
            { enumValueForIPCTestAPI(OptionSetEnumAllCondition::OptionSetFirstValue), "OptionSetFirstValue"_s },
#endif
#if ENABLE(OPTION_SET_SECOND_VALUE)
            { enumValueForIPCTestAPI(OptionSetEnumAllCondition::OptionSetSecondValue), "OptionSetSecondValue"_s },
#endif
#if ENABLE(OPTION_SET_THIRD_VALUE)
            { enumValueForIPCTestAPI(OptionSetEnumAllCondition::OptionSetThirdValue), "OptionSetThirdValue"_s },
#endif
        } },
#if (ENABLE(OUTER_CONDITION)) && (ENABLE(INNER_CONDITION))
        { "EnumNamespace::InnerEnumType"_s, sizeof(EnumNamespace::InnerEnumType), false, {
            { enumValueForIPCTestAPI(EnumNamespace::InnerEnumType::InnerValue), "InnerValue"_s },
#if ENABLE(INNER_INNER_CONDITION)
            { enumValueForIPCTestAPI(EnumNamespace::InnerEnumType::InnerInnerValue), "InnerInnerValue"_s },
#endif
#if !(ENABLE(INNER_INNER_CONDITION))
            { enumValueForIPCTestAPI(EnumNamespace::InnerEnumType::OtherInnerInnerValue), "OtherInnerInnerValue"_s },
#endif
        } },
#endif
#if (ENABLE(OUTER_CONDITION)) && (!(ENABLE(INNER_CONDITION)))
        { "EnumNamespace::InnerBoolType"_s, sizeof(EnumNamespace::InnerBoolType), false, {
            { 0, "false"_s },
            { 1, "true"_s }
        } },
#endif
        { "Namespace::SwiftEnum"_s, sizeof(Namespace::SwiftEnum), false, {
            { enumValueForIPCTestAPI(Namespace::SwiftEnum::FirstValue), "FirstValue"_s },
            { enumValueForIPCTestAPI(Namespace::SwiftEnum::HTTPSOnly), "HTTPSOnly"_s },
            { enumValueForIPCTestAPI(Namespace::SwiftEnum::URL), "URL"_s },
            { enumValueForIPCTestAPI(Namespace::SwiftEnum::Default), "Default"_s },
        } },
        { "Namespace::SwiftBoolEnum"_s, sizeof(Namespace::SwiftBoolEnum), false, {
            { 0, "false"_s },
            { 1, "true"_s }
        } },
        { "Namespace::SwiftOptionSet"_s, sizeof(Namespace::SwiftOptionSet), true, {
            { enumValueForIPCTestAPI(Namespace::SwiftOptionSet::FirstOption), "FirstOption"_s },
            { enumValueForIPCTestAPI(Namespace::SwiftOptionSet::SecondOption), "SecondOption"_s },
        } },
        { "WebKit::TestKind"_s, sizeof(WebKit::TestKind), false, {
            { enumValueForIPCTestAPI(WebKit::TestKind::First), "First"_s },
            { enumValueForIPCTestAPI(WebKit::TestKind::Second), "Second"_s },
        } },
    };
}

} // namespace WebKit

#endif // ENABLE(IPC_TESTING_API)
