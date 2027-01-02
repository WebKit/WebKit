/*
 * Copyright (C) 2022-2024 Apple Inc. All rights reserved.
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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "DecompressionStreamDecoder.h"

#include "BufferSource.h"
#include "ExceptionOr.h"
#include "SharedBuffer.h"
#include <JavaScriptCore/GenericTypedArrayViewInlines.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSGenericTypedArrayViewInlines.h>
#include <wtf/Borrow.h>

namespace WebCore {

ExceptionOr<Ref<DecompressionStreamDecoder>> DecompressionStreamDecoder::create(unsigned char formatChar)
{
    auto format = static_cast<Formats::CompressionFormat>(formatChar);
#if !PLATFORM(COCOA) && !USE(BROTLI)
    if (format == Formats::CompressionFormat::Brotli)
        return Exception { ExceptionCode::NotSupportedError, "Unsupported algorithm"_s };
#endif
    Ref decoder = adoptRef(*new DecompressionStreamDecoder(format));
#if USE(BROTLI)
    if (format == Formats::CompressionFormat::Brotli && !decoder->initializeBrotli())
        return Exception { ExceptionCode::TypeError, "Initialization Failed."_s };
#endif
    return decoder;
}

ExceptionOr<RefPtr<Uint8Array>> DecompressionStreamDecoder::decode(const BufferSource&& input)
{
    auto compressedDataCheck = decompress(input.span());
    if (compressedDataCheck.hasException())
        return compressedDataCheck.releaseException();

    Ref compressedData = compressedDataCheck.releaseReturnValue();
    if (!compressedData->byteLength())
        return nullptr;
    
    return RefPtr { Uint8Array::create(WTF::move(compressedData)) };
}

ExceptionOr<RefPtr<Uint8Array>> DecompressionStreamDecoder::flush()
{
    m_didFinish = true;

    auto compressedDataCheck = decompress({ });
    if (compressedDataCheck.hasException())
        return compressedDataCheck.releaseException();

    Ref compressedData = compressedDataCheck.releaseReturnValue();
    if (!compressedData->byteLength())
        return nullptr;

    return RefPtr { Uint8Array::create(WTF::move(compressedData)) };
}

ExceptionOr<Ref<JSC::ArrayBuffer>> DecompressionStreamDecoder::decompress(std::span<const uint8_t> input)
{
#if PLATFORM(COCOA)
    if (m_format == Formats::CompressionFormat::Brotli)
        return decompressAppleCompressionFramework(input);
#elif USE(BROTLI)
    if (m_format == Formats::CompressionFormat::Brotli)
        return decompressBrotli(input);
#endif
    return decompressZlib(input);
}

// The decompression algorithm is broken up into 2 steps.
// 1. Decompression of Data
// 2. Flush Remaining Data
//
// When avail_in is empty we can normally exit performing compression, but during the flush
// step we may have data buffered and will need to continue to keep flushing out the rest.
bool DecompressionStreamDecoder::didInflateFinish(int result) const
{
    return !m_zstream.getPlatformStream().avail_in && (!m_didFinish || (m_didFinish && result == Z_STREAM_END));
}

// See https://www.zlib.net/manual.html#Constants
NODELETE static bool didInflateFail(int result)
{
    return result != Z_OK && result != Z_STREAM_END && result != Z_BUF_ERROR;
}

bool DecompressionStreamDecoder::didInflateContainExtraBytes(int result) const
{
    return result == Z_STREAM_END && m_zstream.getPlatformStream().avail_in;
}

NODELETE static bool didInflateIncompleteInput(int result, bool didFinish)
{
    return result == Z_BUF_ERROR && didFinish;
}

NODELETE static ZStream::Algorithm decompressionAlgorithm(Formats::CompressionFormat format)
{
    switch (format) {
    case Formats::CompressionFormat::Brotli:
        RELEASE_ASSERT_NOT_REACHED();
    case Formats::CompressionFormat::Gzip:
        return ZStream::Algorithm::Gzip;
    case Formats::CompressionFormat::Zlib:
        return ZStream::Algorithm::Zlib;
    case Formats::CompressionFormat::Deflate:
        return ZStream::Algorithm::Deflate;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

ExceptionOr<Ref<JSC::ArrayBuffer>> DecompressionStreamDecoder::decompressZlib(std::span<const uint8_t> input)
{
    size_t allocateSize = startingAllocationSize;
    auto storage = SharedBufferBuilder();

    int result;    
    bool shouldDecompress = true;

    if (!m_zstream.initializeIfNecessary(decompressionAlgorithm(m_format), ZStream::Operation::Decompression))
        return Exception { ExceptionCode::TypeError, "Initialization Failed."_s };

    m_zstream.getPlatformStream().next_in = const_cast<z_const Bytef*>(input.data());
    m_zstream.getPlatformStream().avail_in = input.size();

    while (shouldDecompress) {
        Vector<uint8_t> output;
        if (!output.tryReserveInitialCapacity(allocateSize)) {
            allocateSize /= 4;

            if (allocateSize < startingAllocationSize)
                return Exception { ExceptionCode::OutOfMemoryError };

            continue;
        }

        output.grow(allocateSize);

        m_zstream.getPlatformStream().next_out = output.mutableSpan().data();
        m_zstream.getPlatformStream().avail_out = output.size();

        result = inflate(&m_zstream.getPlatformStream(), m_didFinish ? Z_FINISH : Z_NO_FLUSH);
        
        if (didInflateFail(result))
            return Exception { ExceptionCode::TypeError, "Failed to Decode Data."_s };

        if (didInflateIncompleteInput(result, m_didFinish))
            return Exception { ExceptionCode::TypeError, "Incomplete compressed input."_s };

        if (didInflateContainExtraBytes(result)) {
            m_didDetectExtraBytes = true;
            shouldDecompress = false;
            output.shrink(allocateSize - m_zstream.getPlatformStream().avail_out);
            storage.append(borrow(output)->span());
            break;
        }

        if (didInflateFinish(result)) {
            shouldDecompress = false;
            output.shrink(allocateSize - m_zstream.getPlatformStream().avail_out);
        } else {
            if (allocateSize < maxAllocationSize)
                allocateSize *= 2;
        }

        storage.append(borrow(output)->span());
    }

    RefPtr decompressedData = storage.takeBufferAsArrayBuffer();
    if (!decompressedData)
        return Exception { ExceptionCode::OutOfMemoryError };

    return decompressedData.releaseNonNull();
}

#if USE(BROTLI)
bool DecompressionStreamDecoder::initializeBrotli()
{
    m_brotliDecoder.reset(BrotliDecoderCreateInstance(nullptr, nullptr, nullptr));
    return !!m_brotliDecoder;
}

ExceptionOr<Ref<JSC::ArrayBuffer>> DecompressionStreamDecoder::decompressBrotli(std::span<const uint8_t> input)
{
    // Only kept for the next call if the stream continues.
    auto decoder = std::exchange(m_brotliDecoder, nullptr);
    if (!decoder && !m_didReachBrotliStreamEnd)
        return Exception { ExceptionCode::TypeError, "Failed to Decode Data."_s };

    size_t allocateSize = startingAllocationSize;
    SharedBufferBuilder storage;

    size_t availableIn = input.size();
    const uint8_t* nextIn = input.data();
    bool didReachStreamEnd = m_didReachBrotliStreamEnd;
    bool shouldDecompress = !didReachStreamEnd;

    while (shouldDecompress) {
        Vector<uint8_t> output;
        if (!output.tryReserveInitialCapacity(allocateSize)) {
            allocateSize /= 4;

            if (allocateSize < startingAllocationSize)
                return Exception { ExceptionCode::OutOfMemoryError };

            continue;
        }

        output.grow(allocateSize);

        size_t availableOut = output.size();
        uint8_t* nextOut = output.mutableSpan().data();

        auto result = BrotliDecoderDecompressStream(decoder.get(), &availableIn, &nextIn, &availableOut, &nextOut, nullptr);
        if (result == BROTLI_DECODER_RESULT_ERROR)
            return Exception { ExceptionCode::TypeError, "Failed to Decode Data."_s };

        didReachStreamEnd = result == BROTLI_DECODER_RESULT_SUCCESS;

        // The decoder can ask for more input while it still has output.
        shouldDecompress = result == BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT || BrotliDecoderHasMoreOutput(decoder.get());

        if (!shouldDecompress && m_didFinish && !didReachStreamEnd)
            return Exception { ExceptionCode::TypeError, "Incomplete compressed input."_s };

        output.shrink(output.size() - availableOut);
        storage.append(WTF::move(output));

        // An ArrayBuffer cannot be created from more data than this.
        if (storage.size() > std::numeric_limits<unsigned>::max())
            return Exception { ExceptionCode::OutOfMemoryError };

        if (allocateSize < maxAllocationSize)
            allocateSize *= 2;
    }

    RefPtr decompressedData = storage.takeBufferAsArrayBuffer();
    if (!decompressedData)
        return Exception { ExceptionCode::OutOfMemoryError };

    m_didReachBrotliStreamEnd = didReachStreamEnd;
    if (!didReachStreamEnd)
        m_brotliDecoder = WTF::move(decoder);
    else if (availableIn)
        m_didDetectExtraBytes = true;

    return decompressedData.releaseNonNull();
}
#endif // USE(BROTLI)

} // namespace WebCore
