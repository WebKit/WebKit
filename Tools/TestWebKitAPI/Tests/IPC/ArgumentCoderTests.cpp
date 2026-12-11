/*
 * Copyright (C) 2022 Igalia S.L.
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#include "config.h"

#include "ArgumentCoders.h"
#include "Decoder.h"
#include "EditingRange.h"
#include "Encoder.h"
#include "GeneratedSerializers.h"
#include "SecurityFlags.h"
#include "StreamConnectionEncoder.h"
#include "Helpers/Test.h"
#include <WebCore/PermissionsPolicy.h>
#include <WebCore/QuirkTable.h>
#include <WebCore/ShareableResource.h>
#include <WebCore/SharedBuffer.h>
#include <WebCore/SharedMemory.h>
#include <WebCore/TransformationMatrix.h>
#include <limits>
#include <wtf/RefCounted.h>
#include <wtf/StdLibExtras.h>

#if PLATFORM(COCOA)
#include <mach/mach.h>
#include <wtf/spi/cocoa/MachVMSPI.h>
#endif

namespace TestWebKitAPI {

// ArgumentCoderEncoderDecoderTest internally constructs the encoder object specified
// as the template parameter, into which each test can encode the desired objects.
// It then uses that Encoder's internal buffer to create a Decoder object, intended for
// the test to decode those objects.

struct EncoderDecoderTest {
    static constexpr IPC::MessageName name()  { return IPC::MessageName::IPCTester_EmptyMessage; }
};

struct EncoderTypeNames {
    template<typename T>
    static std::string GetName(int)
    {
        if (std::is_same_v<T, IPC::Encoder>)
            return "Encoder";
        if (std::is_same_v<T, IPC::StreamConnectionEncoder>)
            return "StreamConnectionEncoder";
        return "<unknown>";
    }
};

using EncoderTypes = ::testing::Types<IPC::Encoder, IPC::StreamConnectionEncoder>;

template<typename T> class ArgumentCoderEncoderDecoderTest;

template<>
class ArgumentCoderEncoderDecoderTest<IPC::Encoder> : public ::testing::Test {
public:
    void SetUp() override
    {
        m_encoder = makeUnique<IPC::Encoder>(EncoderDecoderTest::name(), 0);
        ASSERT_EQ(m_encoder->span().size(), headerSize());
    }

    IPC::Encoder& encoder() const { return *m_encoder; }
    size_t headerSize() const { return 16; }
    size_t encoderSize() const { return m_encoder->span().size(); }

    std::unique_ptr<IPC::Decoder> createDecoder() const
    {
        return IPC::Decoder::create(m_encoder->span(), { });
    }

private:
    std::unique_ptr<IPC::Encoder> m_encoder;
};

template<>
class ArgumentCoderEncoderDecoderTest<IPC::StreamConnectionEncoder> : public ::testing::Test {
public:
    void SetUp() override
    {
        m_impl = makeUnique<Impl>();
        ASSERT_EQ(m_impl->encoder.size(), headerSize());
    }

    IPC::StreamConnectionEncoder& encoder() const { return m_impl->encoder; }
    size_t headerSize() const { return 2; }
    size_t encoderSize() const { return m_impl->encoder.size(); }

    std::unique_ptr<IPC::Decoder> createDecoder() const
    {
        auto decoder = makeUnique<IPC::Decoder>(m_impl->buffer.span(), 0);
        return decoder;
    }

private:
    struct Impl {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(Impl);

        Impl()
            : buffer(FillWith { }, 1024, static_cast<uint8_t>(0))
            , encoder(EncoderDecoderTest::name(), buffer.mutableSpan())
        { }

        Vector<uint8_t> buffer;
        IPC::StreamConnectionEncoder encoder;
    };
    std::unique_ptr<Impl> m_impl;
};


struct EncodingCounter {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(EncodingCounter);

    struct CounterValues {
        CounterValues() = default;
        CounterValues(unsigned encodingLValue, unsigned encodingRValue)
            : encodingLValue(encodingLValue)
            , encodingRValue(encodingRValue)
        { }

        unsigned encodingLValue { 0 };
        unsigned encodingRValue { 0 };

        bool operator==(const CounterValues& other) const
        {
            return encodingLValue == other.encodingLValue && encodingRValue == other.encodingRValue;
        }
    };

    EncodingCounter(CounterValues& counterValues)
        : m_counterValues(counterValues)
    { }

    void encode(IPC::Encoder& encoder) const & {
        encoder << static_cast<uint32_t>(0);
        ++m_counterValues.encodingLValue;
    }

    void encode(IPC::Encoder& encoder) && {
        encoder << static_cast<uint32_t>(0);
        ++m_counterValues.encodingRValue;
    }

    static std::optional<EncodingCounter> decode(IPC::Decoder&) { return std::nullopt; }

    CounterValues& m_counterValues;
};

} // namespace TestWebKitAPI

namespace IPC {

template<> struct ArgumentCoder<TestWebKitAPI::EncodingCounter> {
    static void encode(Encoder& encoder, const TestWebKitAPI::EncodingCounter& counter)
    {
        counter.encode(encoder);
    }
    static void encode(Encoder& encoder, TestWebKitAPI::EncodingCounter&& counter)
    {
        WTF::move(counter).encode(encoder);
    }
};

} // namespace IPC

namespace TestWebKitAPI {

enum class EncodingCounterTestType {
    LValue,
    RValue,
    MovedRValue,
};

void PrintTo(EncodingCounterTestType value, ::std::ostream* o)
{
    switch (value) {
    case EncodingCounterTestType::LValue:
        *o << "LValue";
        return;
    case EncodingCounterTestType::RValue:
        *o << "RValue";
        return;
    case EncodingCounterTestType::MovedRValue:
        *o << "MovedRValue";
        return;
    default:
        break;
    }

    *o << "Unknown";
}

class ArgumentCoderEncodingCounterTest : public ::testing::TestWithParam<std::tuple<EncodingCounterTestType>> {
public:
    ArgumentCoderEncodingCounterTest()
        : m_encoder(static_cast<IPC::MessageName>(0), 42)
    { }

    template<typename F>
    void testEncoding(unsigned expectedEncodingCount, const F& createFunctor)
    {
        EncodingCounter::CounterValues counterValues;

        switch (std::get<0>(GetParam())) {
        case EncodingCounterTestType::LValue: {
            auto object = createFunctor(counterValues);
            m_encoder << object;

            ASSERT_EQ(counterValues, EncodingCounter::CounterValues(expectedEncodingCount, 0));
            break;
        }
        case EncodingCounterTestType::RValue: {
            m_encoder << createFunctor(counterValues);

            ASSERT_EQ(counterValues, EncodingCounter::CounterValues(0, expectedEncodingCount));
            break;
        }
        case EncodingCounterTestType::MovedRValue: {
            auto object = createFunctor(counterValues);
            m_encoder << WTF::move(object);

            ASSERT_EQ(counterValues, EncodingCounter::CounterValues(0, expectedEncodingCount));
            break;
        }
        }
    }

private:
    IPC::Encoder m_encoder;
};

TEST_P(ArgumentCoderEncodingCounterTest, EncodeRawObject)
{
    testEncoding(1,
        [](auto& counterValues)
        {
            return EncodingCounter { counterValues };
        });
}

TEST_P(ArgumentCoderEncodingCounterTest, EncodeOptional)
{
    testEncoding(1,
        [](auto& counterValues)
        {
            return std::optional<EncodingCounter> { EncodingCounter { counterValues } };
        });
}

TEST_P(ArgumentCoderEncodingCounterTest, EncodePair)
{
    testEncoding(1,
        [](auto& counterValues)
        {
            return std::pair<unsigned, EncodingCounter> { 0, EncodingCounter { counterValues } };
        });
}

TEST_P(ArgumentCoderEncodingCounterTest, EncodeTuple)
{
    testEncoding(2,
        [](auto& counterValues)
        {
            return std::tuple<EncodingCounter, unsigned, EncodingCounter> {
                EncodingCounter { counterValues }, 0,
                EncodingCounter { counterValues },
            };
        });
}

TEST_P(ArgumentCoderEncodingCounterTest, EncodeArray)
{
    testEncoding(4,
        [](auto& counterValues)
        {
            return std::array<EncodingCounter, 4> {
                EncodingCounter { counterValues },
                EncodingCounter { counterValues },
                EncodingCounter { counterValues },
                EncodingCounter { counterValues },
            };
        });
}

TEST_P(ArgumentCoderEncodingCounterTest, EncodeVector)
{
    testEncoding(16,
        [](auto& counterValues)
        {
            Vector<EncodingCounter> counters;
            for (unsigned i = 0; i < 16; ++i)
                counters.append(EncodingCounter { counterValues });
            return counters;
        });
}

TEST_P(ArgumentCoderEncodingCounterTest, EncodeVariant)
{
    testEncoding(1,
        [](auto& counterValues)
        {
            return Variant<EncodingCounter, unsigned> { EncodingCounter { counterValues } };
        });
}

TEST_P(ArgumentCoderEncodingCounterTest, EncodeUniquePtr)
{
    testEncoding(1,
        [](auto& counterValues)
        {
            return makeUnique<EncodingCounter>(counterValues);
        });
}

INSTANTIATE_TEST_SUITE_P(ArgumentCoderTest,
    ArgumentCoderEncodingCounterTest,
    testing::Values(EncodingCounterTestType::LValue, EncodingCounterTestType::RValue, EncodingCounterTestType::MovedRValue),
    TestParametersToStringFormatter());


template<typename T> class ArgumentCoderDecodingMoveCounterTest : public ArgumentCoderEncoderDecoderTest<T> { };
TYPED_TEST_SUITE_P(ArgumentCoderDecodingMoveCounterTest);

// DecodingMoveCounter is a move-only class whose move constructor and
// move assignment operator increase the moved-in object's move counter.

struct DecodingMoveCounter {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(DecodingMoveCounter);

    DecodingMoveCounter() = default;

    DecodingMoveCounter(const DecodingMoveCounter&) = delete;
    DecodingMoveCounter& operator=(const DecodingMoveCounter&) = delete;

    DecodingMoveCounter(DecodingMoveCounter&& o)
    {
        moveCounter = o.moveCounter + 1;
    }

    DecodingMoveCounter& operator=(DecodingMoveCounter&& o)
    {
        moveCounter = o.moveCounter + 1;
        return *this;
    }

    template<typename Encoder>
    void encode(Encoder& encoder)
    {
        encoder << static_cast<uint64_t>(42);
    }

    template<typename Decoder>
    static std::optional<DecodingMoveCounter> decode(Decoder& decoder)
    {
        auto value = decoder.template decode<uint64_t>();
        if (!value || *value != 42)
            return std::nullopt;
        return std::make_optional<DecodingMoveCounter>();
    }

    unsigned moveCounter { 0 };
};

} // namespace TestWebKitAPI

namespace IPC {

template<> struct ArgumentCoder<TestWebKitAPI::DecodingMoveCounter> {
    template<typename Encoder>
    static void encode(Encoder& encoder, TestWebKitAPI::DecodingMoveCounter&& counter)
    {
        WTF::move(counter).encode(encoder);
    }
    static std::optional<TestWebKitAPI::DecodingMoveCounter> decode(Decoder& decoder)
    {
        return TestWebKitAPI::DecodingMoveCounter::decode(decoder);
    }
};

} // namespace IPC

namespace TestWebKitAPI {

TYPED_TEST_P(ArgumentCoderDecodingMoveCounterTest, DecodeDirectly)
{
    TestFixture::encoder() << DecodingMoveCounter { };

    auto decoder = TestFixture::createDecoder();
    auto counter = DecodingMoveCounter::decode(*decoder);
    ASSERT_TRUE(!!counter);
    ASSERT_EQ(counter->moveCounter, 0u);
}

TYPED_TEST_P(ArgumentCoderDecodingMoveCounterTest, DecodeValue)
{
    TestFixture::encoder() << DecodingMoveCounter { } << DecodingMoveCounter { };

    auto decoder = TestFixture::createDecoder();
    {
        std::optional<DecodingMoveCounter> counter;
        *decoder >> counter;
        ASSERT_TRUE(!!counter);
        ASSERT_EQ(counter->moveCounter, 1u);
    }
    {
        auto counter = decoder->template decode<DecodingMoveCounter>();
        ASSERT_TRUE(!!counter);
        ASSERT_EQ(counter->moveCounter, 0u);
    }
}

TYPED_TEST_P(ArgumentCoderDecodingMoveCounterTest, DecodeOptional)
{
    TestFixture::encoder() << std::make_optional<DecodingMoveCounter>();
    TestFixture::encoder() << std::make_optional<DecodingMoveCounter>();

    auto decoder = TestFixture::createDecoder();
    {
        std::optional<std::optional<DecodingMoveCounter>> optional;
        *decoder >> optional;
        ASSERT_TRUE(!!optional);

        auto& counter = *optional;
        ASSERT_TRUE(!!counter);
        ASSERT_EQ(counter->moveCounter, 2u);
    }
    {
        auto optional = decoder->template decode<std::optional<DecodingMoveCounter>>();
        ASSERT_TRUE(!!optional);

        auto& counter = *optional;
        ASSERT_TRUE(!!counter);
        ASSERT_EQ(counter->moveCounter, 1u);
    }
}

TYPED_TEST_P(ArgumentCoderDecodingMoveCounterTest, DecodePair)
{
    TestFixture::encoder() << std::pair { static_cast<uint64_t>(0), DecodingMoveCounter { } };
    TestFixture::encoder() << std::pair { static_cast<uint64_t>(0), DecodingMoveCounter { } };

    auto decoder = TestFixture::createDecoder();
    {
        std::optional<std::pair<uint64_t, DecodingMoveCounter>> pair;
        *decoder >> pair;
        ASSERT_TRUE(!!pair);
        ASSERT_EQ(pair->second.moveCounter, 2u);
    }
    {
        auto pair = decoder->template decode<std::pair<uint64_t, DecodingMoveCounter>>();
        ASSERT_TRUE(!!pair);
        ASSERT_EQ(pair->second.moveCounter, 1u);
    }
}

TYPED_TEST_P(ArgumentCoderDecodingMoveCounterTest, DecodeTuple)
{
    using TupleType = std::tuple<DecodingMoveCounter, uint64_t, DecodingMoveCounter>;
    TestFixture::encoder() << TupleType { DecodingMoveCounter { }, 42, DecodingMoveCounter { } };
    TestFixture::encoder() << TupleType { DecodingMoveCounter { }, 42, DecodingMoveCounter { } };

    auto decoder = TestFixture::createDecoder();
    {
        std::optional<TupleType> tuple;
        *decoder >> tuple;
        ASSERT_TRUE(!!tuple);
        ASSERT_EQ(std::get<0>(*tuple).moveCounter, 2u);
        ASSERT_EQ(std::get<2>(*tuple).moveCounter, 2u);
    }
    {
        auto tuple = decoder->template decode<TupleType>();
        ASSERT_TRUE(!!tuple);
        ASSERT_EQ(std::get<0>(*tuple).moveCounter, 1u);
        ASSERT_EQ(std::get<2>(*tuple).moveCounter, 1u);
    }
}

TYPED_TEST_P(ArgumentCoderDecodingMoveCounterTest, DecodeArray)
{
    TestFixture::encoder() << std::array<DecodingMoveCounter, 2> { DecodingMoveCounter { }, DecodingMoveCounter { } };
    TestFixture::encoder() << std::array<DecodingMoveCounter, 2> { DecodingMoveCounter { }, DecodingMoveCounter { } };

    auto decoder = TestFixture::createDecoder();
    {
        std::optional<std::array<DecodingMoveCounter, 2>> array;
        *decoder >> array;
        ASSERT_TRUE(!!array);
        for (auto&& entry : *array)
            ASSERT_EQ(entry.moveCounter, 3u);
    }
    {
        auto array = decoder->template decode<std::array<DecodingMoveCounter, 2>>();
        ASSERT_TRUE(!!array);
        for (auto&& entry : *array)
            ASSERT_EQ(entry.moveCounter, 2u);
    }
}

TYPED_TEST_P(ArgumentCoderDecodingMoveCounterTest, DecodeVector)
{
    TestFixture::encoder() << Vector<DecodingMoveCounter>::from(DecodingMoveCounter { }, DecodingMoveCounter { });
    TestFixture::encoder() << Vector<DecodingMoveCounter>::from(DecodingMoveCounter { }, DecodingMoveCounter { });

    auto decoder = TestFixture::createDecoder();
    {
        std::optional<Vector<DecodingMoveCounter>> vector;
        *decoder >> vector;
        ASSERT_TRUE(!!vector);
        ASSERT_EQ(vector->size(), 2u);
        for (auto&& entry : *vector)
            ASSERT_EQ(entry.moveCounter, 1u);
    }
    {
        auto vector = decoder->template decode<Vector<DecodingMoveCounter>>();
        ASSERT_TRUE(!!vector);
        ASSERT_EQ(vector->size(), 2u);
        for (auto&& entry : *vector)
            ASSERT_EQ(entry.moveCounter, 1u);
    }
}

TYPED_TEST_P(ArgumentCoderDecodingMoveCounterTest, DecodeVariant)
{
    using VariantType = Variant<DecodingMoveCounter, uint64_t>;
    TestFixture::encoder() << VariantType { DecodingMoveCounter { } };
    TestFixture::encoder() << VariantType { DecodingMoveCounter { } };

    auto decoder = TestFixture::createDecoder();
    {
        std::optional<VariantType> variant;
        *decoder >> variant;
        ASSERT_TRUE(!!variant);
        ASSERT_EQ(variant->index(), 0u);
        ASSERT_EQ(std::get<0>(*variant).moveCounter, 2u);
    }
    {
        auto variant = decoder->template decode<VariantType>();
        ASSERT_TRUE(!!variant);
        ASSERT_EQ(variant->index(), 0u);
        ASSERT_EQ(std::get<0>(*variant).moveCounter, 1u);
    }
}

TYPED_TEST_P(ArgumentCoderDecodingMoveCounterTest, DecodeUniquePtr)
{
    TestFixture::encoder() << makeUnique<DecodingMoveCounter>() << makeUnique<DecodingMoveCounter>();

    auto decoder = TestFixture::createDecoder();
    {
        std::optional<std::unique_ptr<DecodingMoveCounter>> pointer;
        *decoder >> pointer;
        ASSERT_TRUE(!!pointer);

        auto& counter = *pointer;
        ASSERT_TRUE(!!counter);
        ASSERT_EQ(counter->moveCounter, 1u);
    }
    {
        auto pointer = decoder->template decode<std::unique_ptr<DecodingMoveCounter>>();
        ASSERT_TRUE(!!pointer);

        auto& counter = *pointer;
        ASSERT_TRUE(!!counter);
        ASSERT_EQ(counter->moveCounter, 1u);
    }
}

REGISTER_TYPED_TEST_SUITE_P(ArgumentCoderDecodingMoveCounterTest,
    DecodeDirectly, DecodeValue, DecodeOptional, DecodePair, DecodeTuple,
    DecodeArray, DecodeVector, DecodeVariant, DecodeUniquePtr);
INSTANTIATE_TYPED_TEST_SUITE_P(ArgumentCoderTest, ArgumentCoderDecodingMoveCounterTest, EncoderTypes, EncoderTypeNames);


template<typename T> class ArgumentCoderSpanTest : public ArgumentCoderEncoderDecoderTest<T> { };
TYPED_TEST_SUITE_P(ArgumentCoderSpanTest);

TYPED_TEST_P(ArgumentCoderSpanTest, SimpleSpan)
{
    std::array<uint8_t, 16> data8 { 0, 0, 0, 1, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144, 233 };
    std::array<uint32_t, 16> data32 { 0, 0, 0, 1, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144, 233 };
    TestFixture::encoder() << std::span<const uint8_t> { data8 } << std::span<const uint32_t> { data32 } << std::span<const uint64_t> { };

    auto decoder = TestFixture::createDecoder();
    {
        auto span = decoder->template decode<std::span<const uint8_t>>();
        ASSERT_TRUE(!!span);
        ASSERT_EQ(data8.size(), span->size());
        ASSERT_EQ(data8.size() * sizeof(uint8_t), span->size_bytes());
        ASSERT_TRUE(equalSpans(std::span { data8 }, *span));
    }
    {
        auto span = decoder->template decode<std::span<const uint32_t>>();
        ASSERT_TRUE(!!span);
        ASSERT_EQ(data32.size(), span->size());
        ASSERT_EQ(data32.size() * sizeof(uint32_t), span->size_bytes());
        ASSERT_TRUE(equalSpans(std::span { data32 }, *span));
    }
    {
        auto span = decoder->template decode<std::span<const uint64_t>>();
        ASSERT_TRUE(!!span);
        ASSERT_EQ(span->data(), nullptr);
        ASSERT_EQ(span->size(), 0u);
    }
}

template<typename T, size_t S>
struct EncodedValue {
    using Type = T;
    static constexpr size_t Size = S;
};

template<typename EncodedValueType, typename... EncodedValueTypes>
static size_t calculateEncodedSize(size_t value, EncodedValueType, EncodedValueTypes...)
{
    value = roundUpToMultipleOf<alignof(typename EncodedValueType::Type)>(value) + EncodedValueType::Size * sizeof(typename EncodedValueType::Type);
    if constexpr (sizeof...(EncodedValueTypes) > 0)
        return calculateEncodedSize(value, EncodedValueTypes { }...);
    else
        return value;
}

struct alignas(16) AlignedStructure { };

TYPED_TEST_P(ArgumentCoderSpanTest, AlignedSpan)
{
    ASSERT_EQ(alignof(AlignedStructure), 16u);

    auto& encoder = TestFixture::encoder();
    {
        // This one byte will misalign the encoded data, making proper aligning of AlignedStructure properly testable.
        encoder << static_cast<uint8_t>(42);
        ASSERT_EQ(TestFixture::encoderSize(), calculateEncodedSize(TestFixture::headerSize(), EncodedValue<uint8_t, 1> { }));
        ASSERT_TRUE(!!(TestFixture::encoderSize() % alignof(AlignedStructure)));
    }
    {
        // Span over the array data is encoded. Encoded data now includes the header, the previous byte, the span size, and array data.
        std::array<AlignedStructure, 2> alignedData { AlignedStructure { }, AlignedStructure { } };
        encoder << std::span<const AlignedStructure> { alignedData };
        ASSERT_EQ(TestFixture::encoderSize(), calculateEncodedSize(TestFixture::headerSize(),
            EncodedValue<uint8_t, 1> { }, EncodedValue<uint64_t, 1> { }, EncodedValue<AlignedStructure, 2> { }));
    }

    auto decoder = TestFixture::createDecoder();
    ASSERT_EQ(decoder->currentBufferOffset(), TestFixture::headerSize());
    {
        auto byte = decoder->template decode<uint8_t>();
        ASSERT_TRUE(!!byte);
        ASSERT_EQ(*byte, 42);
        ASSERT_EQ(decoder->currentBufferOffset(), calculateEncodedSize(TestFixture::headerSize(), EncodedValue<uint8_t, 1> { }));
    }
    {
        auto alignedData = decoder->template decode<std::span<const AlignedStructure>>();
        ASSERT_TRUE(!!alignedData);
        ASSERT_NE(alignedData->data(), nullptr);
        ASSERT_EQ(alignedData->size(), 2u);
        ASSERT_EQ(decoder->currentBufferOffset(), calculateEncodedSize(TestFixture::headerSize(),
            EncodedValue<uint8_t, 1> { }, EncodedValue<uint64_t, 1> { }, EncodedValue<AlignedStructure, 2> { }));
    }
}

TYPED_TEST_P(ArgumentCoderSpanTest, AlignedEmptySpan)
{
    ASSERT_EQ(alignof(AlignedStructure), 16u);

    auto& encoder = TestFixture::encoder();
    {
        // Only data about the empty span that's encoded is the 64-bit size value, and nothing more.
        encoder << std::span<const AlignedStructure> { };
        ASSERT_EQ(TestFixture::encoderSize(), calculateEncodedSize(TestFixture::headerSize(), EncodedValue<uint64_t, 1> { }));
    }
    {
        // Another byte is encoded tightly after the span size.
        encoder << static_cast<uint8_t>(42);
        ASSERT_EQ(TestFixture::encoderSize(), calculateEncodedSize(TestFixture::headerSize(), EncodedValue<uint64_t, 1> { }, EncodedValue<uint8_t, 1> { }));
    }

    auto decoder = TestFixture::createDecoder();
    ASSERT_EQ(decoder->currentBufferOffset(), TestFixture::headerSize());
    {
        // A valid but empty span should be decoded, meaning a null data pointer and 0 size.
        auto alignedData = decoder->template decode<std::span<const AlignedStructure>>();
        ASSERT_TRUE(!!alignedData);
        ASSERT_EQ(alignedData->data(), nullptr);
        ASSERT_EQ(alignedData->size(), 0u);
        ASSERT_EQ(decoder->currentBufferOffset(), calculateEncodedSize(TestFixture::headerSize(), EncodedValue<uint64_t, 1> { }));
    }
    {
        auto byte = decoder->template decode<uint8_t>();
        ASSERT_TRUE(!!byte);
        ASSERT_EQ(*byte, 42);
        ASSERT_EQ(decoder->currentBufferOffset(), calculateEncodedSize(TestFixture::headerSize(), EncodedValue<uint64_t, 1> { }, EncodedValue<uint8_t, 1> { }));
    }
}

REGISTER_TYPED_TEST_SUITE_P(ArgumentCoderSpanTest,
    SimpleSpan, AlignedSpan, AlignedEmptySpan);
INSTANTIATE_TYPED_TEST_SUITE_P(ArgumentCoderTest, ArgumentCoderSpanTest, EncoderTypes, EncoderTypeNames);

template<typename T> class ArgumentCoderVectorTest : public ArgumentCoderEncoderDecoderTest<T> { };
TYPED_TEST_SUITE_P(ArgumentCoderVectorTest);

TYPED_TEST_P(ArgumentCoderVectorTest, VectorTooBig)
{
    std::array<uint8_t, 9> bytes { 255, 255, 255, 255, 255, 255, 255, 255, 255 };
    TestFixture::encoder() << std::span<uint8_t, 9>(bytes);
    auto optionalVector = TestFixture::createDecoder()->template decode<Vector<String>>();
    ASSERT_FALSE(optionalVector);
}

REGISTER_TYPED_TEST_SUITE_P(ArgumentCoderVectorTest,
    VectorTooBig);
INSTANTIATE_TYPED_TEST_SUITE_P(ArgumentCoderTest, ArgumentCoderVectorTest, EncoderTypes, EncoderTypeNames);

TEST(ArgumentCoderEditingRange, OverflowingRangeIsRejectedNotCrashed)
{
    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WebKit::EditingRange { std::numeric_limits<uint64_t>::max(), 1 };

    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);

    auto editingRange = decoder->decode<WebKit::EditingRange>();
    EXPECT_FALSE(editingRange.has_value());
    EXPECT_FALSE(decoder->isValid());
}

TEST(EditingRangeFirstLineClamp, NeverProducesOverflowingRange)
{
    constexpr auto max = std::numeric_limits<uint64_t>::max();

    EXPECT_TRUE(WebKit::EditingRange::clampedFirstLineRange({ 0, 5 }, { max, 0 }).isValid());
    EXPECT_TRUE(WebKit::EditingRange::clampedFirstLineRange({ 100, 10 }, { max - 2, 0 }).isValid());
    EXPECT_TRUE(WebKit::EditingRange::clampedFirstLineRange({ max, max }, { max, max }).isValid());
    EXPECT_TRUE(WebKit::EditingRange::clampedFirstLineRange({ max - 3, 10 }, { 5, max }).isValid());

    auto unchanged = WebKit::EditingRange::clampedFirstLineRange({ 5, 3 }, { 2, 20 });
    EXPECT_EQ(unchanged.location, 5u);
    EXPECT_EQ(unchanged.length, 3u);

    auto trimmed = WebKit::EditingRange::clampedFirstLineRange({ 5, 100 }, { 2, 10 });
    EXPECT_TRUE(trimmed.isValid());
    EXPECT_EQ(trimmed.location, 5u);
    EXPECT_EQ(trimmed.location + trimmed.length, 12u);
}

#if ENABLE(SHAREABLE_RESOURCE)
TEST(ArgumentCoderShareableResourceHandle, OverflowingOffsetAndSizeIsRejectedNotCrashed)
{
    auto sharedMemory = WebCore::SharedMemory::allocate(4096);
    ASSERT_TRUE(sharedMemory);
    auto memoryHandle = sharedMemory->createHandle(WebCore::SharedMemory::Protection::ReadOnly);
    ASSERT_TRUE(memoryHandle);

    WebCore::ShareableResourceHandle handle { WTF::move(*memoryHandle), std::numeric_limits<unsigned>::max(), 1 };

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(handle);

    auto decoder = IPC::Decoder::create(encoder.span(), encoder.releaseAttachments());
    ASSERT_TRUE(decoder);

    auto result = decoder->decode<WebCore::ShareableResourceHandle>();
    EXPECT_FALSE(result.has_value());
}
#endif // ENABLE(SHAREABLE_RESOURCE)

TEST(ArgumentCoderSecurityFlags, SecureDefaultRoundTrips)
{
    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WebKit::SecurityFlags::Storage { };

    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);

    auto flags = decoder->decode<WebKit::SecurityFlags::Storage>();
    ASSERT_TRUE(flags.has_value());
    EXPECT_TRUE(*flags == WebKit::SecurityFlags::Storage { });
}

TEST(ArgumentCoderSecurityFlags, DisabledFlagRoundTrips)
{
    std::array<uint64_t, WebKit::SecurityFlags::Storage::ipcWordCount> words { };
    words[0] |= 1ULL;
    auto original = WebKit::SecurityFlags::Storage::fromDisabledFlagsForIPC(words);
    ASSERT_TRUE(original.has_value());
    EXPECT_FALSE(*original == WebKit::SecurityFlags::Storage { });

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << *original;

    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);

    auto flags = decoder->decode<WebKit::SecurityFlags::Storage>();
    ASSERT_TRUE(flags.has_value());
    EXPECT_TRUE(*flags == *original);
    EXPECT_EQ(flags->disabledFlagsForIPC(), words);
}

TEST(ArgumentCoderSecurityFlags, BitBelongingToNoFlagIsRejectedNotCrashed)
{
    // A flag count that fills the last word leaves no bit for this test to set, and flagCount / 64 would then
    // index one past the end.
    if constexpr (!(WebKit::SecurityFlags::Storage::flagCount % 64))
        GTEST_SKIP() << "every bit belongs to a flag at this flag count";
    else {
        std::array<uint64_t, WebKit::SecurityFlags::Storage::ipcWordCount> words { };
        words[WebKit::SecurityFlags::Storage::flagCount / 64] |= 1ULL << (WebKit::SecurityFlags::Storage::flagCount % 64);

        IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
        encoder << words;

        auto decoder = IPC::Decoder::create(encoder.span(), { });
        ASSERT_TRUE(decoder);

        auto flags = decoder->decode<WebKit::SecurityFlags::Storage>();
        EXPECT_FALSE(flags.has_value());
    }
}

TEST(PermissionsPolicyIPC, EnabledFeaturesRoundTrip)
{
    WebCore::PermissionsPolicy::InheritedPolicy enabledFeatures;
    enabledFeatures.set(static_cast<size_t>(WebCore::PermissionsPolicy::Feature::Camera));
    enabledFeatures.set(static_cast<size_t>(WebCore::PermissionsPolicy::Feature::CrossOriginIsolated));
    WebCore::PermissionsPolicy original { enabledFeatures };

    auto words = original.enabledFeaturesForIPC();
    auto policy = WebCore::PermissionsPolicy::fromEnabledFeaturesForIPC(words);
    ASSERT_TRUE(policy.has_value());
    EXPECT_EQ(policy->enabledFeaturesForIPC(), words);
}

TEST(PermissionsPolicyIPC, BitBelongingToNoFeatureIsRejected)
{
    constexpr size_t featureCount = WebCore::PermissionsPolicy::InheritedPolicy::size();
    if constexpr (!(featureCount % 64))
        GTEST_SKIP() << "every bit belongs to a feature at this feature count";
    else {
        std::array<uint64_t, WebCore::PermissionsPolicy::ipcWordCount> words { };
        words[featureCount / 64] |= 1ULL << (featureCount % 64);
        EXPECT_FALSE(WebCore::PermissionsPolicy::fromEnabledFeaturesForIPC(words).has_value());
    }
}

template<size_t expectedDoubleCount>
static void testTransformationMatrixCoding(const WebCore::TransformationMatrix& matrix)
{
    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << matrix;

    constexpr size_t messageHeaderSize = 16;
    size_t expectedSize = calculateEncodedSize(messageHeaderSize, EncodedValue<uint8_t, 1> { });
    if constexpr (expectedDoubleCount)
        expectedSize = calculateEncodedSize(expectedSize, EncodedValue<double, expectedDoubleCount> { });
    EXPECT_EQ(expectedSize, encoder.span().size());

    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    auto decoded = decoder->decode<WebCore::TransformationMatrix>();
    ASSERT_TRUE(decoded.has_value());

    EXPECT_TRUE(matrix == *decoded);
}

TEST(ArgumentCoderTransformationMatrix, IdentityCostsOnlyTheVariantTag)
{
    testTransformationMatrixCoding<0>(WebCore::TransformationMatrix { });
}

TEST(ArgumentCoderTransformationMatrix, Translation2DCostsTwoDoubles)
{
    testTransformationMatrixCoding<2>(WebCore::TransformationMatrix { 10.5, -20.25 });

    WebCore::TransformationMatrix zeroZ;
    zeroZ.translate3d(1.0, 2.0, 0.0);
    testTransformationMatrixCoding<2>(zeroZ);
}

TEST(ArgumentCoderTransformationMatrix, Translation3DCostsThreeDoubles)
{
    WebCore::TransformationMatrix translated3D;
    translated3D.translate3d(1.0, 2.0, 3.0);
    testTransformationMatrixCoding<3>(translated3D);
}

TEST(ArgumentCoderTransformationMatrix, AffineCostsSixDoubles)
{
    testTransformationMatrixCoding<6>(WebCore::TransformationMatrix { 6.0, 5.0, 4.0, 3.0, 2.0, 1.0 });
}

TEST(ArgumentCoderTransformationMatrix, NonAffineCostsSixteenDoubles)
{
    testTransformationMatrixCoding<16>(WebCore::TransformationMatrix {
        16.0, 15.0, 14.0, 13.0,
        12.0, 11.0, 10.0, 9.0,
        8.0, 7.0, 6.0, 5.0,
        4.0, 3.0, 2.0, 1.0
    });
}

static WebCore::QuirkMatchPattern quirkMatchPattern(ASCIILiteral string)
{
    auto pattern = WebCore::QuirkMatchPattern::parse(string);
    EXPECT_TRUE(pattern.has_value());
    return WTF::move(*pattern);
}

TEST(ArgumentCoderQuirkTable, RoundTripsEveryField)
{
    WebCore::QuirkBehavior behavior;
    behavior.id = WebCore::QuirkBehaviorID::NeedsYouTubeCaptionQuirk;
    behavior.script = "script"_s;
    behavior.userAgent = "userAgent"_s;
    behavior.chromeCompatibilityVersion = "123"_s;
    behavior.cookieNames = { "a"_s, "b"_s };
    behavior.styleSheet = "body { color: red; }"_s;
    behavior.elementSelector = ".element"_s;
    behavior.documentSelector = "#document"_s;
    behavior.secondaryURL = { quirkMatchPattern("*://*.example.com/*"_s) };

    WebCore::Quirk quirk;
    quirk.matches = { quirkMatchPattern("*://*.theguardian.com/*"_s), quirkMatchPattern("*://*.theguardian.*/*"_s) };
    quirk.embeddedMatches = { quirkMatchPattern("*://*.youtube.com/*"_s) };
    quirk.excludeMatches = { quirkMatchPattern("https://www.theguardian.com/excluded/*"_s) };
    quirk.queryContains = "query"_s;
    quirk.fragmentContains = "fragment"_s;
    quirk.environment = WebCore::URLEnvironment::LensApp;
    quirk.behaviors = { WTF::move(behavior) };

    WebCore::Quirk withoutEnvironment;
    withoutEnvironment.matches = { quirkMatchPattern("*://example.com/*"_s) };

    WebCore::QuirkTable table;
    table.quirks = { WTF::move(quirk), WTF::move(withoutEnvironment) };

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << table;
    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    auto decoded = decoder->decode<WebCore::QuirkTable>();
    ASSERT_TRUE(decoded.has_value());

    EXPECT_EQ(table.quirks, decoded->quirks);
}

TEST(ArgumentCoderQuirkTable, DecodedPatternsKeepMatching)
{
    WebCore::Quirk quirk;
    quirk.matches = { quirkMatchPattern("*://*.theguardian.*/*"_s), quirkMatchPattern("*://*.example.com/path/*"_s) };
    WebCore::QuirkTable table;
    table.quirks = { WTF::move(quirk) };

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << table;
    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    auto decoded = decoder->decode<WebCore::QuirkTable>();
    ASSERT_TRUE(decoded.has_value());
    ASSERT_EQ(1u, decoded->quirks.size());

    auto matches = [&](ASCIILiteral url) {
        return WebCore::anyPatternMatches(decoded->quirks[0].matches.span(), WebCore::URLMatchContext { URL { url } });
    };
    EXPECT_TRUE(matches("https://www.theguardian.com/film"_s));
    EXPECT_TRUE(matches("https://www.theguardian.co.uk/film"_s));
    EXPECT_TRUE(matches("https://sub.example.com/path/x"_s));
    EXPECT_FALSE(matches("https://sub.example.com/other"_s));
    EXPECT_FALSE(matches("https://www.example.org/"_s));
}

TEST(ArgumentCoderQuirkTable, MalformedPatternRejectsTheWholeTable)
{
    WebCore::Quirk quirk;
    quirk.matches = { quirkMatchPattern("*://*.example.com/*"_s) };
    WebCore::QuirkTable table;
    table.quirks = { quirk };

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << table;
    Vector<uint8_t> bytes { encoder.span() };

    auto original = "*://*.example.com/*"_s;
    auto found = std::search(bytes.begin(), bytes.end(), original.span8().begin(), original.span8().end());
    ASSERT_NE(bytes.end(), found);
    *found = 'f'; // "f://*.example.com/*" has no valid scheme.

    auto decoder = IPC::Decoder::create(bytes.span(), { });
    ASSERT_TRUE(decoder);
    EXPECT_FALSE(decoder->decode<WebCore::QuirkTable>().has_value());
}

TEST(ArgumentCoderQuirkTable, NumberOfIDsIsNotADecodableBehaviorID)
{
    WebCore::QuirkBehavior behavior;
    behavior.id = WebCore::QuirkBehaviorID::NumberOfIDs;
    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << behavior;
    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    EXPECT_FALSE(decoder->decode<WebCore::QuirkBehavior>().has_value());
}

static NEVER_INLINE void encodeBoolArgument(IPC::Encoder& encoder, bool value)
{
    encoder << value;
}

TEST(ArgumentCoderBool, NonCanonicalBoolIsEncodedAsTrue)
{
    // Calling a BOOL API through an untyped objc_msgSend() or -performSelector:withObject: leaves
    // the whole register in the bool argument. Call a bool function the same way.
    auto encodeUntypedArgument = std::bit_cast<void(*)(IPC::Encoder&, uintptr_t)>(&encodeBoolArgument);

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encodeUntypedArgument(encoder, 0x12345603);

    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    auto value = decoder->decode<bool>();
    ASSERT_TRUE(value.has_value());
    EXPECT_TRUE(*value);
    EXPECT_TRUE(decoder->isValid());
}

TEST(ArgumentCoderBool, NonCanonicalByteIsRejected)
{
    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << static_cast<uint8_t>(0x50);

    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    EXPECT_FALSE(decoder->decode<bool>().has_value());
    EXPECT_FALSE(decoder->isValid());
}

struct ConsumableObject : public RefCounted<ConsumableObject> {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(ConsumableObject);

    using IPCData = uint32_t;
    enum class Transferable : bool { No, Yes };

    static Ref<ConsumableObject> create(uint32_t value, Transferable transferable = Transferable::Yes) { return adoptRef(*new ConsumableObject(value, transferable)); }

    static std::optional<IPCData> takeIPCData(RefPtr<ConsumableObject>& object)
    {
        ++takeCount;
        if (object->transferable == Transferable::No || !object->hasOneRef())
            return { };
        ++transferCount;
        auto value = object->value;
        object = nullptr;
        return value;
    }

    ConsumableObject(uint32_t value, Transferable transferable)
        : value(value)
        , transferable(transferable)
    { }

    ~ConsumableObject() { ++destroyedCount; }

    uint32_t value;
    Transferable transferable;

    static inline unsigned takeCount { 0 };
    static inline unsigned transferCount { 0 };
    static inline unsigned destroyedCount { 0 };
    static inline std::optional<unsigned> destroyedCountWhenEncoded;
};

struct DerivedConsumableObject : public ConsumableObject {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(DerivedConsumableObject);
};

} // namespace TestWebKitAPI

namespace IPC {

template<> struct ArgumentCoder<TestWebKitAPI::ConsumableObject> {
    static void encode(Encoder& encoder, const TestWebKitAPI::ConsumableObject& object)
    {
        TestWebKitAPI::ConsumableObject::destroyedCountWhenEncoded = TestWebKitAPI::ConsumableObject::destroyedCount;
        encoder << object.value;
    }

    template<typename Decoder>
    static std::optional<Ref<TestWebKitAPI::ConsumableObject>> decode(Decoder& decoder)
    {
        auto value = decoder.template decode<uint32_t>();
        if (!value)
            return std::nullopt;
        return TestWebKitAPI::ConsumableObject::create(*value);
    }
};

} // namespace IPC

namespace TestWebKitAPI {

static_assert(IPC::HasConsumingIPCData<ConsumableObject>);
static_assert(!IPC::HasConsumingIPCData<const ConsumableObject>);
static_assert(!IPC::HasConsumingIPCData<DerivedConsumableObject>);
static_assert(IPC::HasConsumingIPCData<WebCore::FragmentedSharedBuffer>);
static_assert(!IPC::HasConsumingIPCData<WebCore::SharedBuffer>);

static RefPtr<ConsumableObject> decodeConsumableObject(IPC::Encoder& encoder)
{
    auto decoder = IPC::Decoder::create(encoder.span(), { });
    if (!decoder)
        return nullptr;
    auto result = decoder->decode<RefPtr<ConsumableObject>>();
    if (!result)
        return nullptr;
    return *result;
}

TEST(ArgumentCoderConsumingIPCData, RValueRefPtrIsTransferred)
{
    auto initialTakeCount = ConsumableObject::takeCount;
    auto initialTransferCount = ConsumableObject::transferCount;
    RefPtr object = ConsumableObject::create(7);

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(object);

    EXPECT_NULL(object);
    EXPECT_EQ(ConsumableObject::takeCount, initialTakeCount + 1);
    EXPECT_EQ(ConsumableObject::transferCount, initialTransferCount + 1);
    RefPtr decoded = decodeConsumableObject(encoder);
    ASSERT_NOT_NULL(decoded);
    EXPECT_EQ(decoded->value, 7u);
}

TEST(ArgumentCoderConsumingIPCData, RValueRefPtrSharedElsewhereIsEncodedAsUsual)
{
    auto initialTakeCount = ConsumableObject::takeCount;
    auto initialTransferCount = ConsumableObject::transferCount;
    Ref retained = ConsumableObject::create(8);
    RefPtr<ConsumableObject> object = retained.copyRef();

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(object);

    EXPECT_EQ(ConsumableObject::takeCount, initialTakeCount + 1);
    EXPECT_EQ(ConsumableObject::transferCount, initialTransferCount);
    EXPECT_TRUE(retained->hasOneRef());
    RefPtr decoded = decodeConsumableObject(encoder);
    ASSERT_NOT_NULL(decoded);
    EXPECT_EQ(decoded->value, 8u);
}

TEST(ArgumentCoderConsumingIPCData, DeclinedRValueRefPtrStaysAliveUntilEncoded)
{
    auto initialTransferCount = ConsumableObject::transferCount;
    RefPtr object = ConsumableObject::create(11, ConsumableObject::Transferable::No);
    auto initialDestroyedCount = ConsumableObject::destroyedCount;
    ConsumableObject::destroyedCountWhenEncoded.reset();

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(object);

    EXPECT_NULL(object);
    EXPECT_EQ(ConsumableObject::transferCount, initialTransferCount);
    EXPECT_EQ(ConsumableObject::destroyedCountWhenEncoded, std::optional { initialDestroyedCount });
    EXPECT_EQ(ConsumableObject::destroyedCount, initialDestroyedCount + 1);
    RefPtr decoded = decodeConsumableObject(encoder);
    ASSERT_NOT_NULL(decoded);
    EXPECT_EQ(decoded->value, 11u);
}

TEST(ArgumentCoderConsumingIPCData, RValueRefIsTransferred)
{
    auto initialTakeCount = ConsumableObject::takeCount;
    auto initialTransferCount = ConsumableObject::transferCount;
    Ref object = ConsumableObject::create(9);

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(object);

    EXPECT_EQ(ConsumableObject::takeCount, initialTakeCount + 1);
    EXPECT_EQ(ConsumableObject::transferCount, initialTransferCount + 1);

    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    auto decoded = decoder->decode<Ref<ConsumableObject>>();
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ((*decoded)->value, 9u);
}

TEST(ArgumentCoderConsumingIPCData, DeclinedRValueRefStaysAliveUntilEncoded)
{
    auto initialTransferCount = ConsumableObject::transferCount;
    Ref object = ConsumableObject::create(12, ConsumableObject::Transferable::No);
    auto initialDestroyedCount = ConsumableObject::destroyedCount;
    ConsumableObject::destroyedCountWhenEncoded.reset();

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(object);

    EXPECT_EQ(ConsumableObject::transferCount, initialTransferCount);
    EXPECT_EQ(ConsumableObject::destroyedCountWhenEncoded, std::optional { initialDestroyedCount });
    EXPECT_EQ(ConsumableObject::destroyedCount, initialDestroyedCount + 1);

    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    auto decoded = decoder->decode<Ref<ConsumableObject>>();
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ((*decoded)->value, 12u);
}

TEST(ArgumentCoderConsumingIPCData, LValueRefPtrIsKept)
{
    auto initialTakeCount = ConsumableObject::takeCount;
    RefPtr object = ConsumableObject::create(10);

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << object;

    ASSERT_NOT_NULL(object);
    EXPECT_EQ(ConsumableObject::takeCount, initialTakeCount);
    RefPtr decoded = decodeConsumableObject(encoder);
    ASSERT_NOT_NULL(decoded);
    EXPECT_EQ(decoded->value, 10u);
}

TEST(ArgumentCoderConsumingIPCData, NullRValueRefPtr)
{
    auto initialTakeCount = ConsumableObject::takeCount;
    RefPtr<ConsumableObject> object;

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(object);

    EXPECT_EQ(ConsumableObject::takeCount, initialTakeCount);
    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    auto decoded = decoder->decode<RefPtr<ConsumableObject>>();
    ASSERT_TRUE(decoded.has_value());
    EXPECT_NULL(*decoded);
}

#if PLATFORM(COCOA)
static void fillPattern(std::span<uint8_t> data, uint8_t seed)
{
    for (size_t i = 0; i < data.size(); ++i)
        data[i] = static_cast<uint8_t>(seed + i);
}

static bool hasPattern(std::span<const uint8_t> data, uint8_t seed)
{
    for (size_t i = 0; i < data.size(); ++i) {
        if (data[i] != static_cast<uint8_t>(seed + i))
            return false;
    }
    return true;
}

static std::optional<unsigned> vmObjectIdentifier(std::span<const uint8_t> data)
{
    mach_vm_address_t address = reinterpret_cast<mach_vm_address_t>(data.data());
    mach_vm_size_t size = 0;
    uint32_t depth = 0;
    vm_region_submap_short_info_data_64_t info { };
    mach_msg_type_number_t count = VM_REGION_SUBMAP_SHORT_INFO_COUNT_64;
    if (mach_vm_region_recurse(mach_task_self(), &address, &size, &depth, reinterpret_cast<vm_region_recurse_info_t>(&info), &count) != KERN_SUCCESS)
        return { };
    return info.object_id;
}

static constexpr size_t sharedMemoryBufferSize = 16 * KB;

struct SharedMemoryBackedBuffer {
    Ref<WebCore::FragmentedSharedBuffer> buffer;
    std::optional<unsigned> vmObject;
};

static SharedMemoryBackedBuffer createSharedMemoryBackedBuffer(uint8_t seed, size_t size = sharedMemoryBufferSize)
{
    RefPtr memory = WebCore::SharedMemory::allocate(size);
    RELEASE_ASSERT(memory);
    fillPattern(memory->mutableSpan(), seed);
    auto vmObject = vmObjectIdentifier(memory->span());
    return { memory->createSharedBuffer(size), vmObject };
}

static RefPtr<WebCore::FragmentedSharedBuffer> decodeFragmentedSharedBuffer(IPC::Encoder& encoder)
{
    auto decoder = IPC::Decoder::create(encoder.span(), encoder.releaseAttachments());
    if (!decoder)
        return nullptr;
    auto result = decoder->decode<Ref<WebCore::FragmentedSharedBuffer>>();
    if (!result)
        return nullptr;
    return WTF::move(*result);
}

TEST(ArgumentCoderFragmentedSharedBuffer, RValueSharedMemoryBufferIsMoved)
{
    auto [buffer, sourceObject] = createSharedMemoryBackedBuffer(21);
    ASSERT_TRUE(sourceObject.has_value());

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(buffer);

    RefPtr decoded = decodeFragmentedSharedBuffer(encoder);
    ASSERT_NOT_NULL(decoded);
    Ref contiguous = decoded->makeContiguous();
    EXPECT_EQ(contiguous->size(), sharedMemoryBufferSize);
#if HAVE(SAFE_MEMORY_TRANSFER)
    EXPECT_EQ(vmObjectIdentifier(contiguous->span()), sourceObject);
#endif
    EXPECT_TRUE(hasPattern(contiguous->span(), 21));
}

TEST(ArgumentCoderFragmentedSharedBuffer, RetainedRValueSharedMemoryBufferIsCopied)
{
    auto [buffer, sourceObject] = createSharedMemoryBackedBuffer(22);
    ASSERT_TRUE(sourceObject.has_value());
    Ref retained = buffer.copyRef();

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(buffer);

    EXPECT_TRUE(retained->hasOneRef());
    EXPECT_TRUE(hasPattern(retained->makeContiguous()->span(), 22));
    RefPtr decoded = decodeFragmentedSharedBuffer(encoder);
    ASSERT_NOT_NULL(decoded);
    Ref contiguous = decoded->makeContiguous();
    EXPECT_EQ(contiguous->size(), sharedMemoryBufferSize);
    EXPECT_NE(vmObjectIdentifier(contiguous->span()), sourceObject);
    EXPECT_TRUE(hasPattern(contiguous->span(), 22));
}

TEST(ArgumentCoderFragmentedSharedBuffer, LValueSharedMemoryBufferIsCopied)
{
    auto [buffer, sourceObject] = createSharedMemoryBackedBuffer(23);
    ASSERT_TRUE(sourceObject.has_value());

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << buffer;

    EXPECT_TRUE(buffer->hasOneRef());
    EXPECT_TRUE(hasPattern(buffer->makeContiguous()->span(), 23));
    RefPtr decoded = decodeFragmentedSharedBuffer(encoder);
    ASSERT_NOT_NULL(decoded);
    Ref contiguous = decoded->makeContiguous();
    EXPECT_EQ(contiguous->size(), sharedMemoryBufferSize);
    EXPECT_NE(vmObjectIdentifier(contiguous->span()), sourceObject);
    EXPECT_TRUE(hasPattern(contiguous->span(), 23));
}

TEST(ArgumentCoderFragmentedSharedBuffer, SmallRValueSharedMemoryBufferIsSentInline)
{
    static constexpr size_t smallSize = 1024;
    auto [buffer, sourceObject] = createSharedMemoryBackedBuffer(24, smallSize);

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(buffer);

    EXPECT_TRUE(encoder.releaseAttachments().isEmpty());
    RefPtr decoded = decodeFragmentedSharedBuffer(encoder);
    ASSERT_NOT_NULL(decoded);
    Ref contiguous = decoded->makeContiguous();
    EXPECT_EQ(contiguous->size(), smallSize);
    EXPECT_TRUE(hasPattern(contiguous->span(), 24));
}

TEST(ArgumentCoderFragmentedSharedBuffer, RValueVectorOfRefPtrIsMoved)
{
    auto [buffer, sourceObject] = createSharedMemoryBackedBuffer(25);
    ASSERT_TRUE(sourceObject.has_value());

    Vector<RefPtr<WebCore::FragmentedSharedBuffer>> buffers;
    buffers.append(WTF::move(buffer));

    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << WTF::move(buffers);

    auto decoder = IPC::Decoder::create(encoder.span(), encoder.releaseAttachments());
    ASSERT_TRUE(decoder);
    auto decoded = decoder->decode<Vector<RefPtr<WebCore::FragmentedSharedBuffer>>>();
    ASSERT_TRUE(decoded.has_value());
    ASSERT_EQ(decoded->size(), 1u);
    ASSERT_NOT_NULL((*decoded)[0]);
    Ref contiguous = (*decoded)[0]->makeContiguous();
    EXPECT_EQ(contiguous->size(), sharedMemoryBufferSize);
#if HAVE(SAFE_MEMORY_TRANSFER)
    EXPECT_EQ(vmObjectIdentifier(contiguous->span()), sourceObject);
#endif
    EXPECT_TRUE(hasPattern(contiguous->span(), 25));
}
#endif // PLATFORM(COCOA)

} // namespace TestWebKitAPI
