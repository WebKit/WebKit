// Copyright (c) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
// EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
// CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
// EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
// PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
// PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
// OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

private let metalPrologue = """
    #include <metal_stdlib>
    #include <metal_types>

    using namespace metal;


    """

private let hdrToSDRMetalSource = """
    static float3 __wgslDecodeHDR(float3 encoded, bool isHLG, float targetHeadroom)
    {
        float const referenceWhiteNits = targetHeadroom > 0.0f ? 203.0f + 237.0f / targetHeadroom : 203.0f;
        if (!isHLG) {
            constexpr float m1 = 0.1593017578125f, m2 = 78.84375f, c1 = 0.8359375f, c2 = 18.8515625f, c3 = 18.6875f;
            float3 const p = pow(encoded, 1.0f / m2);
            return pow(max(p - c1, 0.0f) / (c2 - c3 * p), 1.0f / m1) * (10000.0f / referenceWhiteNits);
        }
        constexpr float a = 0.17883277f, b = 0.28466892f, c = 0.55991073f;
        float3 const scene = select((exp((encoded - c) / a) + b) / 12.0f, encoded * encoded / 3.0f, encoded <= 0.5f);
        float const sceneLuminance = dot(scene, float3(0.2627f, 0.6780f, 0.0593f));
        return scene * pow(max(sceneLuminance, 1e-6f), 0.2f) * (1000.0f / referenceWhiteNits);
    }

    static float3 __wgslToneMapHDR(float3 linearLight, float targetHeadroom)
    {
        if (targetHeadroom <= 0.0f)
            return linearLight;
        float const knee = 0.5f * targetHeadroom;
        float const luminance = dot(linearLight, float3(0.2627f, 0.6780f, 0.0593f));
        if (luminance <= knee)
            return linearLight;
        float const excess = luminance - knee;
        float const mapped = knee + (targetHeadroom - knee) * excess / (excess + (targetHeadroom - knee));
        return linearLight * (mapped / luminance);
    }

    static float3 __wgslEncodeHDR(float3 linearLight, float targetHeadroom)
    {
        float3 const magnitude = abs(linearLight);
        float3 const gamma = pow(magnitude, 1.0f / 2.4f);
        float3 const srgb = select(1.055f * gamma - 0.055f, magnitude * 12.92f, magnitude <= 0.0031308f);
        float const blend = targetHeadroom > 0.0f ? saturate(targetHeadroom - 1.0f) : 1.0f;
        return sign(linearLight) * mix(gamma, srgb, blend);
    }

    """

private let declareOpaqueScope = "volatile uint32_t __wgslEnsureSwitchClauseScope = 0; if (!__wgslEnsureSwitchClauseScope)"

private struct MSLBuffer {
    var bytes = ContiguousArray<UInt8>()

    init(capacity: Int = 0) {
        if capacity > 0 {
            bytes.reserveCapacity(capacity)
        }
    }

    @inline(__always)
    mutating func removeAll(keepingCapacity: Bool) {
        bytes.removeAll(keepingCapacity: keepingCapacity)
    }

    @inline(__always)
    mutating func append(_ s: String) {
        bytes.append(contentsOf: s.utf8)
    }

    @inline(__always)
    mutating func append(_ other: MSLBuffer) {
        bytes.append(contentsOf: other.bytes)
    }

    @inline(__always)
    mutating func appendByte(_ b: UInt8) {
        bytes.append(b)
    }

    @inline(__always)
    mutating func appendIndent(_ level: Int) {
        var remaining = level * 4
        while remaining >= 4 {
            bytes.append(0x20)
            bytes.append(0x20)
            bytes.append(0x20)
            bytes.append(0x20)
            remaining &-= 4
        }
    }

    @inline(__always)
    mutating func appendUInt(_ value: UInt64) {
        if value < 10 {
            bytes.append(0x30 &+ UInt8(truncatingIfNeeded: value))
            return
        }
        let start = bytes.count
        var v = value
        while v > 0 {
            let q = v / 10
            let r = v &- q &* 10
            bytes.append(0x30 &+ UInt8(truncatingIfNeeded: r))
            v = q
        }
        var left = start
        var right = bytes.count &- 1
        while left < right {
            bytes.swapAt(left, right)
            left &+= 1
            right &-= 1
        }
    }

    @inline(__always)
    mutating func appendInt(_ value: Int64) {
        if value < 0 {
            bytes.append(0x2D) // '-'
            appendUInt(0 &- UInt64(bitPattern: value))
        } else {
            appendUInt(UInt64(bitPattern: value))
        }
    }

    @inline(__always)
    mutating func appendFloatWithTrailingPoint(_ value: Double) {
        let s = String(value)
        let span = s.utf8Span.span
        let count = span.count
        guard count > 0 else { return }
        if count >= 2 && span[count &- 2] == 0x2E && span[count &- 1] == 0x30 {
            // Ends with ".0" -> drop the trailing '0'
            let end = count &- 1
            bytes.reserveCapacity(bytes.count &+ end)
            var i = 0
            while i < end {
                bytes.append(span[i])
                i &+= 1
            }
            return
        }
        bytes.append(contentsOf: s.utf8)
        if !value.isFinite {
            return
        }
        var hasDotOrExp = false
        var i = 0
        while i < count {
            let b = span[i]
            if b == 0x2E || b == 0x65 || b == 0x45 {
                hasDotOrExp = true
                break
            }
            i &+= 1
        }
        if !hasDotOrExp {
            bytes.append(0x2E) // '.'
        }
    }

    @inline(__always)
    static func += (lhs: inout MSLBuffer, rhs: String) {
        lhs.append(rhs)
    }

    @inline(__always)
    static func += (lhs: inout MSLBuffer, rhs: MSLBuffer) {
        lhs.append(rhs)
    }
}

private struct MetalHelperEmitter {
    var emitted: Set<ExactString> = []

    mutating func emitOnce(_ key: String, _ text: String, into output: inout MSLBuffer) {
        if emitted.insert(ExactString(key)).inserted {
            output += text
        }
    }

    mutating func emitBoundHelper(_ capName: String, metalFn: String, lower: String, upper: String, into output: inout MSLBuffer) {
        emitOnce(
            capName,
            """
            template <typename T>
            T __wgsl\(capName)(T value)
            {
                return \(metalFn)(select(value, T(0), value < T(\(lower)) || value > T(\(upper))));
            }

            """,
            into: &output
        )
    }

    mutating func emitVolatileBoundHelper(_ capName: String, metalFn: String, lower: String, upper: String, into output: inout MSLBuffer) {
        emitOnce(
            capName,
            """
            template <typename T>
            T __wgsl\(capName)(T value)
            {
                if constexpr(__wgslMetalAppleGPUFamily < 9) {
                    volatile auto result = \(metalFn)(select(value, T(0), value < T(\(lower)) || value > T(\(upper))));
                    return result;
                } else {
                    return \(metalFn)(select(value, T(0), value < T(\(lower)) || value > T(\(upper))));
                }
            }

            """,
            into: &output
        )
    }

    mutating func emitVolatileHelper(_ capName: String, metalFn: String, into output: inout MSLBuffer) {
        emitOnce(
            capName,
            """
            template <typename T>
            auto __wgsl\(capName)(T value)
            {
                if constexpr(__wgslMetalAppleGPUFamily < 9) {
                    volatile auto result = \(metalFn)(value);
                    return result;
                } else {
                    auto result = \(metalFn)(value);
                    return result;
                }
            }

            """,
            into: &output
        )
    }

    mutating func emitTextureSampleBaseClampToEdge(into output: inout MSLBuffer) {
        emitOnce(
            "TextureSampleBaseClampToEdge",
            """
            float4 __wgslTextureSampleBaseClampToEdge(const constant texture2d<float>& __texture, sampler __sampler, float2 __coords)
            {
                float2 const __bounds = (float2(0.5f) / float2(uint2(__texture.get_width(), __texture.get_height())));
                return __texture.sample(__sampler, clamp(__coords, __bounds, float2(1.0f) - __bounds));
            }

            """,
            into: &output
        )
    }

    mutating func emitTextureExternalSampleBaseClampToEdge(into output: inout MSLBuffer) {
        emitOnce(
            "TextureExternalSampleBaseClampToEdge",
            """
            float4 __wgslTextureSampleBaseClampToEdge(texture_external __texture, sampler __sampler, float2 __inputCoords)
            {
                constexpr sampler __reconstructionSampler(coord::normalized, address::clamp_to_edge, filter::linear);
                uint2 const __firstPlaneSize = uint2(__texture.FirstPlane.get_width(), __texture.FirstPlane.get_height());
                uint2 const __secondPlaneSize = uint2(__texture.SecondPlane.get_width(), __texture.SecondPlane.get_height());
                float2 const __lumaBounds = (float2(0.5f) / float2(__firstPlaneSize));
                float2 const __chromaBounds = (float2(0.5f) / float2(__secondPlaneSize));
                float2 const __coords = clamp((__texture.UVRemapMatrix * float3(__inputCoords, 1)).xy, __lumaBounds, float2(1.0f) - __lumaBounds);
                float2 const __secondCoords = clamp(__coords, __chromaBounds, float2(1.0f) - __chromaBounds);
                float const __y = __texture.FirstPlane.sample(__sampler, __coords).r;
                float4 const __second = all(__secondPlaneSize == __firstPlaneSize)
                    ? __texture.SecondPlane.sample(__sampler, __secondCoords)
                    : __texture.SecondPlane.sample(__reconstructionSampler, __secondCoords);
                float3 const __rgb = __texture.ColorSpaceConversionMatrix * float4(float3(__y, __second.rg), 1);
                return __texture.to_destination_color_space(__rgb, __second.a, __second.b);
            }

            """,
            into: &output
        )
    }

    mutating func emitTextureSampleBiasWithOffset(kind: TextureKind, into output: inout MSLBuffer) -> Bool {
        switch kind {
        case .texture2d:
            emitOnce(
                "TextureSampleBiasWithOffset2d",
                """
                template<int __x, int __y>
                float4 __wgslTextureSampleBiasWithOffset(const constant texture2d<float>& __texture, sampler __sampler, float2 __coords, float __bias)
                {
                    if constexpr(__wgslMetalAppleGPUFamily <= 9) {
                        uint2 const __size = uint2(__texture.get_width(), __texture.get_height());
                        if (!all((__size & (__size - 1u)) == 0u)) {
                            uint const __levels = __texture.get_num_mip_levels();
                            float const __lod = clamp(__texture.calculate_clamped_lod(__sampler, __coords * exp2(__bias)), 0.0f, float(__levels - 1));
                            uint const __low = uint(__lod);
                            uint const __high = min(__low + 1u, __levels - 1u);
                            uint2 const __lowSize = uint2(__texture.get_width(__low), __texture.get_height(__low));
                            uint2 const __highSize = uint2(__texture.get_width(__high), __texture.get_height(__high));
                            if (!all(min(__lowSize, __highSize) >= 8u)) {
                                float2 const __offset = float2(__x, __y);
                                return mix(__texture.sample(__sampler, __coords + __offset / float2(__lowSize), level(float(__low))),
                                    __texture.sample(__sampler, __coords + __offset / float2(__highSize), level(float(__high))), __lod - float(__low));
                            }
                        }
                    }
                    return __texture.sample(__sampler, __coords, bias(__bias), int2(__x, __y));
                }

                """,
                into: &output
            )
            return true
        case .texture2dArray:
            emitOnce(
                "TextureSampleBiasWithOffset2dArray",
                """
                template<int __x, int __y>
                float4 __wgslTextureSampleBiasWithOffset(const constant texture2d_array<float>& __texture, sampler __sampler, float2 __coords, uint __arrayIndex, float __bias)
                {
                    if constexpr(__wgslMetalAppleGPUFamily <= 9) {
                        uint2 const __size = uint2(__texture.get_width(), __texture.get_height());
                        if (!all((__size & (__size - 1u)) == 0u)) {
                            uint const __levels = __texture.get_num_mip_levels();
                            float const __lod = clamp(__texture.calculate_clamped_lod(__sampler, __coords * exp2(__bias)), 0.0f, float(__levels - 1));
                            uint const __low = uint(__lod);
                            uint const __high = min(__low + 1u, __levels - 1u);
                            uint2 const __lowSize = uint2(__texture.get_width(__low), __texture.get_height(__low));
                            uint2 const __highSize = uint2(__texture.get_width(__high), __texture.get_height(__high));
                            if (!all(min(__lowSize, __highSize) >= 8u)) {
                                float2 const __offset = float2(__x, __y);
                                return mix(__texture.sample(__sampler, __coords + __offset / float2(__lowSize), __arrayIndex, level(float(__low))),
                                    __texture.sample(__sampler, __coords + __offset / float2(__highSize), __arrayIndex, level(float(__high))), __lod - float(__low));
                            }
                        }
                    }
                    return __texture.sample(__sampler, __coords, __arrayIndex, bias(__bias), int2(__x, __y));
                }

                """,
                into: &output
            )
            return true
        case .texture3d:
            emitOnce(
                "TextureSampleBiasWithOffset3d",
                """
                template<int __x, int __y, int __z>
                float4 __wgslTextureSampleBiasWithOffset(const constant texture3d<float>& __texture, sampler __sampler, float3 __coords, float __bias)
                {
                    if constexpr(__wgslMetalAppleGPUFamily <= 9) {
                        uint3 const __size = uint3(__texture.get_width(), __texture.get_height(), __texture.get_depth());
                        if (!all((__size & (__size - 1u)) == 0u)) {
                            uint const __levels = __texture.get_num_mip_levels();
                            float const __lod = clamp(__texture.calculate_clamped_lod(__sampler, __coords * exp2(__bias)), 0.0f, float(__levels - 1));
                            uint const __low = uint(__lod);
                            uint const __high = min(__low + 1u, __levels - 1u);
                            uint3 const __lowSize = uint3(__texture.get_width(__low), __texture.get_height(__low), __texture.get_depth(__low));
                            uint3 const __highSize = uint3(__texture.get_width(__high), __texture.get_height(__high), __texture.get_depth(__high));
                            if (!all(min(__lowSize, __highSize) >= 8u)) {
                                float3 const __offset = float3(__x, __y, __z);
                                return mix(__texture.sample(__sampler, __coords + __offset / float3(__lowSize), level(float(__low))),
                                    __texture.sample(__sampler, __coords + __offset / float3(__highSize), level(float(__high))), __lod - float(__low));
                            }
                        }
                    }
                    return __texture.sample(__sampler, __coords, bias(__bias), int3(__x, __y, __z));
                }

                """,
                into: &output
            )
            return true
        default:
            return false
        }
    }

    mutating func emitNegateInt(into output: inout MSLBuffer) {
        emitOnce(
            "NegateInt",
            """
            template<typename T>
            [[clang::always_inline]] static T __wgslNegateInt(T value)
            {
                return as_type<T>(make_unsigned_t<T>(0) - make_unsigned_t<T>(value));
            }

            """,
            into: &output
        )
    }

    mutating func emitAddInt(into output: inout MSLBuffer) {
        emitOnce(
            "AddInt",
            """
            template<typename T, typename U>
            [[clang::always_inline]] static auto __wgslAddInt(T lhs, U rhs)
            {
                using V = decltype(lhs + rhs);
                return as_type<V>(make_unsigned_t<V>(lhs) + make_unsigned_t<V>(rhs));
            }

            """,
            into: &output
        )
    }

    mutating func emitSubInt(into output: inout MSLBuffer) {
        emitOnce(
            "SubInt",
            """
            template<typename T, typename U>
            [[clang::always_inline]] static auto __wgslSubInt(T lhs, U rhs)
            {
                using V = decltype(lhs - rhs);
                return as_type<V>(make_unsigned_t<V>(lhs) - make_unsigned_t<V>(rhs));
            }

            """,
            into: &output
        )
    }

    mutating func emitMulInt(into output: inout MSLBuffer) {
        emitOnce(
            "MulInt",
            """
            template<typename T, typename U>
            [[clang::always_inline]] static auto __wgslMulInt(T lhs, U rhs)
            {
                using V = decltype(lhs * rhs);
                return as_type<V>(make_unsigned_t<V>(lhs) * make_unsigned_t<V>(rhs));
            }

            """,
            into: &output
        )
    }
}

private enum ArgumentKindFlag: UInt8 {
    case constant = 1
    case runtime = 2
}

private struct CallSiteArgInfo {
    var argumentKinds: [UInt8] = []
    var hasMixedArgument: Bool = false
}

struct MetalCodeGenerator {
    private static let indents: [String] = (0..<24).map { String(repeating: " ", count: $0 * 4) }

    private let shaderModule: SwiftWGSLShaderModule
    private let entryPoints: [String: EntryPointInformation]
    private let constantValues: [String: ConstantValue]
    private let deviceState: WGSLDeviceState

    private var helpers = MetalHelperEmitter()
    private var output = MSLBuffer(capacity: 4096)
    private var body = MSLBuffer(capacity: 4096)
    private var constants = MSLBuffer()
    private var indentLevel: Int = 0
    private var constID: UInt32 = 0

    private var structRole: ASTStructureRole? = nil
    private var variableRole: ASTVariableRole? = nil
    private var parameterRole: ASTParameterRole? = nil
    private var entryPointStage: ShaderStage? = nil
    private var currentFunction: ASTFunction? = nil
    private var continuing: ASTContinuing? = nil
    private var shouldDeclareForwardProgress: Bool = false
    private var emittedSampleMaskOutputStruct: Bool = false

    private var visitedFunctions: Set<ObjectIdentifier> = []
    private var collectedFunctions: Set<ObjectIdentifier> = []
    private var functionsCalleesFirst: [ASTFunction] = []
    private var callSiteInfo: [ObjectIdentifier: CallSiteArgInfo] = [:]
    private var forcedInliningCallees: Set<ObjectIdentifier> = []

    private var packedStructures: [ObjectIdentifier: ASTStructure] = [:]
    private var usedPackHelpers: Set<ObjectIdentifier> = []
    private var usedUnpackHelpers: Set<ObjectIdentifier> = []
    private var activeBufferViewBounds: [ObjectIdentifier: String] = [:]
    private var bufferViewBindingCounter: UInt32 = 0

    init(
        shaderModule: SwiftWGSLShaderModule,
        entryPoints: [String: EntryPointInformation],
        constantValues: [String: ConstantValue],
        deviceState: WGSLDeviceState
    ) {
        self.shaderModule = shaderModule
        self.entryPoints = entryPoints
        self.constantValues = constantValues
        self.deviceState = deviceState
    }

    static func generate(
        shaderModule: SwiftWGSLShaderModule,
        entryPoints: [String: EntryPointInformation],
        constantValues: [String: ConstantValue],
        deviceState: WGSLDeviceState
    ) -> String {
        let bytes = generateUTF8(
            shaderModule: shaderModule,
            entryPoints: entryPoints,
            constantValues: constantValues,
            deviceState: deviceState
        )
        return String(decoding: bytes, as: UTF8.self)
    }

    static func generateUTF8(
        shaderModule: SwiftWGSLShaderModule,
        entryPoints: [String: EntryPointInformation],
        constantValues: [String: ConstantValue],
        deviceState: WGSLDeviceState
    ) -> ContiguousArray<UInt8> {
        var gen = MetalCodeGenerator(
            shaderModule: shaderModule,
            entryPoints: entryPoints,
            constantValues: constantValues,
            deviceState: deviceState
        )
        return gen.run()
    }

    private var indent: String {
        indentLevel < Self.indents.count ? Self.indents[indentLevel] : String(repeating: " ", count: indentLevel * 4)
    }

    private mutating func run() -> ContiguousArray<UInt8> {
        output += metalPrologue
        emitNecessaryHelpers()

        for decl in shaderModule.declarations {
            if case .structure(let structure) = decl {
                emitStructure(structure)
                if structure.role == .packedResource, let orig = structure.original {
                    packedStructures[ObjectIdentifier(orig)] = structure
                }
            }
        }

        output += body
        body.removeAll(keepingCapacity: true)

        selectForcedInliningCallees()

        for ep in shaderModule.callGraph.entrypoints where entryPoints[ep.originalName] != nil {
            emitFunction(ep.function)
        }

        let functionsCode = body
        body = MSLBuffer()
        for decl in shaderModule.declarations {
            if case .structure(let structure) = decl {
                generatePackingHelpers(structure)
            }
        }

        output += body
        output += constants
        output += functionsCode
        return output.bytes
    }

    // MARK: - Helpers Emission

    private static func serializeAddressSpace(_ space: AddressSpace) -> String {
        switch space {
        case .function, .private: "thread"
        case .workgroup: "threadgroup"
        case .immediate, .uniform: "constant"
        case .storage: "device"
        case .handle: ""
        }
    }

    private static func isBufferViewAddressSpace(_ space: AddressSpace) -> Bool {
        space == .storage || space == .uniform || space == .workgroup
    }

    private static func isSignedIntegerArithmeticType(_ type: WGSLType?) -> Bool {
        guard var t = type else { return false }
        if case .reference(_, _, let elem, _) = t.kind { t = elem }
        if case .vector(let elem, _) = t.kind { t = elem }
        return t.isPrimitive(.i32)
    }

    private mutating func emitNecessaryHelpers() {
        output += """
            template<typename T>
            struct __UnpackedTypeImpl;

            template<typename T>
            struct __PackedTypeImpl;

            template<typename T>
            using __UnpackedType = typename __UnpackedTypeImpl<T>::Type;

            template<typename T>
            using __PackedType = typename __PackedTypeImpl<T>::Type;


            """

        if shaderModule.usesPackedVec3 {
            output += """
                template<typename T>
                struct PackedVec3 {
                    union { T x; T r; };
                    union { T y; T g; };
                    union { T z; T b; };
                    uint8_t __padding[sizeof(T)];

                    PackedVec3() { }

                    PackedVec3(packed_vec<T, 3> v) : x(v.x), y(v.y), z(v.z) { }

                    operator vec<T, 3>() const thread { return vec<T, 3>(x, y, z); }
                    operator vec<T, 3>() const device { return vec<T, 3>(x, y, z); }
                    operator vec<T, 3>() const constant { return vec<T, 3>(x, y, z); }
                    operator vec<T, 3>() const threadgroup { return vec<T, 3>(x, y, z); }
                    operator packed_vec<T, 3>() const thread { return packed_vec<T, 3>(x, y, z); }
                    operator packed_vec<T, 3>() const device { return packed_vec<T, 3>(x, y, z); }
                    operator packed_vec<T, 3>() const constant { return packed_vec<T, 3>(x, y, z); }
                    operator packed_vec<T, 3>() const threadgroup { return packed_vec<T, 3>(x, y, z); }

                    T operator[](int i) const { return i ? i == 2 ? z : y : x; }
                    T operator[](int i) const device { return i ? i == 2 ? z : y : x; }
                    device T& operator[](int i) device { return i ? i == 2 ? z : y : x; }
                    constant T& operator[](int i) constant { return i ? i == 2 ? z : y : x; }
                    thread T& operator[](int i) thread { return i ? i == 2 ? z : y : x; }
                    threadgroup T& operator[](int i) threadgroup { return i ? i == 2 ? z : y : x; }
                };

                template<typename T, int C>
                struct PackedMatrix {
                    PackedVec3<T> columns[C];
                };


                """
        }

        if shaderModule.usesExternalTextures {
            output += hdrToSDRMetalSource
            output += "\n"
            output += """
                struct texture_external {
                    texture2d<float> FirstPlane;
                    texture2d<float> SecondPlane;
                    float3x2 UVRemapMatrix;
                    float4x3 ColorSpaceConversionMatrix;
                    float3x4 PrimariesConversionMatrix;
                    uint2 VisibleSize;
                    uint get_width(uint lod = 0) const { return VisibleSize.x ? VisibleSize.x : FirstPlane.get_width(lod); }
                    uint get_height(uint lod = 0) const { return VisibleSize.y ? VisibleSize.y : FirstPlane.get_height(lod); }
                    float4 to_destination_color_space(float3 rgb, float alpha, float premultiplied) const
                    {
                        float const transfer = PrimariesConversionMatrix[0][3];
                        bool const isHDR = transfer != 0.0f;
                        bool const isLinearDestination = PrimariesConversionMatrix[1][3] != 0.0f;
                        float const targetHeadroom = PrimariesConversionMatrix[2][3];
                        bool const keepsPrimaries = PrimariesConversionMatrix[0][0] == 0.0f;
                        if (keepsPrimaries && !isHDR && !isLinearDestination)
                            return float4(rgb * mix(alpha, 1.0f, premultiplied), alpha);
                        float3 const straight = (premultiplied != 0.0f && alpha > 0.0f) ? rgb / alpha : rgb;
                        float3 linearLight;
                        if (isHDR)
                            linearLight = __wgslToneMapHDR(__wgslDecodeHDR(clamp(straight, 0.0f, 1.0f), transfer == 2.0f, targetHeadroom), targetHeadroom);
                        else {
                            float3 const magnitude = abs(straight);
                            linearLight = sign(straight) * select(pow((magnitude + 0.055f) / 1.055f, 2.4f), magnitude / 12.92f, magnitude <= 0.04045f);
                        }
                        float3x3 const primaries = keepsPrimaries ? float3x3(1.0f) : float3x3(PrimariesConversionMatrix[0].xyz, PrimariesConversionMatrix[1].xyz, PrimariesConversionMatrix[2].xyz);
                        float3 const converted = primaries * linearLight;
                        if (isLinearDestination)
                            return float4(converted * alpha, alpha);
                        float3 const convertedMagnitude = abs(converted);
                        float3 const encoded = isHDR
                            ? __wgslEncodeHDR(converted, targetHeadroom)
                            : sign(converted) * select(1.055f * pow(convertedMagnitude, 1.0f / 2.4f) - 0.055f, convertedMagnitude * 12.92f, convertedMagnitude <= 0.0031308f);
                        return float4(encoded * alpha, alpha);
                    }
                };


                """
        }

        if shaderModule.usesPackVector {
            output += """
                template<typename T>
                static __attribute__((always_inline)) packed_vec<T, 3> __pack(vec<T, 3> unpacked) { return unpacked; }


                """
            if shaderModule.usesPackedVec3 {
                output += """
                    template<typename T, int C>
                    static __attribute__((always_inline)) PackedMatrix<T, C> __pack(matrix<T, C, 3> unpacked)
                    {
                        PackedMatrix<T, C> packed;
                        for (int i = 0; i < C; i++)
                            packed.columns[i] = PackedVec3<T>(packed_vec<T, 3>(unpacked[i]));
                        return packed;
                    }


                    """
            }
        }

        if shaderModule.usesUnpackVector {
            output += """
                template<typename T>
                static __attribute__((always_inline)) vec<T, 3> __unpack(packed_vec<T, 3> packed) { return packed; }


                """
            if shaderModule.usesPackedVec3 {
                output += """
                    template<typename T>
                    static vec<T, 3> __unpack(PackedVec3<T> packed) { return packed; }

                    template<typename T, int C>
                    static __attribute__((always_inline)) matrix<T, C, 3> __unpack(PackedMatrix<T, C> packed)
                    {
                        matrix<T, C, 3> unpacked;
                        for (int i = 0; i < C; i++)
                            unpacked[i] = vec<T, 3>(packed.columns[i]);
                        return unpacked;
                    }


                    """
            }
        }

        if shaderModule.usesPackArray {
            output += """
                template<typename T, size_t N>
                struct __PackedTypeImpl<array<T, N>> {
                using Type = array<__PackedType<T>, N>;
                };


                """
            if shaderModule.usesPackedVec3 {
                output += """
                    template<typename T, size_t N>
                    struct __PackedTypeImpl<array<vec<T, 3>, N>> {using Type = array<PackedVec3<T>, N>;};

                    template<typename T, int C>
                    struct __PackedTypeImpl<matrix<T, C, 3>> {using Type = PackedMatrix<T, C>;};

                    template<typename T, size_t N>
                    static __attribute__((always_inline)) array<PackedVec3<T>, N> __pack(array<vec<T, 3>, N> unpacked)
                    {
                        array<PackedVec3<T>, N> packed;
                        for (size_t i = 0; i < N; ++i)
                            packed[i] = PackedVec3<T>(unpacked[i]);
                        return packed;
                    }


                    """
            }
            output += """
                template<typename T, size_t N>
                static __attribute__((always_inline)) array<__PackedType<T>, N> __pack(array<T, N> unpacked)
                {
                    array<__PackedType<T>, N> packed;
                    for (size_t i = 0; i < N; ++i)
                        packed[i] = __pack(unpacked[i]);
                    return packed;
                }


                """
        }

        if shaderModule.usesUnpackArray {
            output += """
                template<typename T, size_t N>
                struct __UnpackedTypeImpl<array<T, N>> {
                using Type = array<__UnpackedType<T>, N>;
                };


                """
            if shaderModule.usesPackedVec3 {
                output += """
                    template<typename T, size_t N>
                    struct __UnpackedTypeImpl<array<PackedVec3<T>, N>> {using Type = array<vec<T, 3>, N>;};

                    template<typename T, int C>
                    struct __UnpackedTypeImpl<PackedMatrix<T, C>> {using Type = matrix<T, C, 3>;};

                    template<typename T, size_t N>
                    static __attribute__((always_inline)) array<vec<T, 3>, N> __unpack(array<PackedVec3<T>, N> packed)
                    {
                        array<vec<T, 3>, N> unpacked;
                        for (size_t i = 0; i < N; ++i)
                            unpacked[i] = vec<T, 3>(packed[i]);
                        return unpacked;
                    }


                    """
            }
            output += """
                template<typename T, size_t N>
                static __attribute__((always_inline)) array<__UnpackedType<T>, N> __unpack(array<T, N> packed)
                {
                    array<__UnpackedType<T>, N> unpacked;
                    for (size_t i = 0; i < N; ++i)
                        unpacked[i] = __unpack(packed[i]);
                    return unpacked;
                }


                """
        }

        let optnone = deviceState.shaderValidationEnabled ? "[[clang::optnone]] " : ""
        if shaderModule.usesWorkgroupUniformLoad {
            output += """
                template<typename T>
                \(optnone)static T __workgroup_uniform_load(threadgroup T* const ptr)
                {
                    threadgroup_barrier(mem_flags::mem_threadgroup);
                    auto result = *ptr;
                    threadgroup_barrier(mem_flags::mem_threadgroup);
                    return result;
                }


                """
        }
        if shaderModule.usesWorkgroupUniformLoadAtomic {
            output += """
                template<typename T>
                \(optnone)static T __workgroup_uniform_load(threadgroup atomic<T>* const ptr)
                {
                    threadgroup_barrier(mem_flags::mem_threadgroup);
                    auto result = atomic_load_explicit(ptr, memory_order_relaxed);
                    threadgroup_barrier(mem_flags::mem_threadgroup);
                    return result;
                }


                """
        }

        if shaderModule.usesDivision {
            output += """
                template<typename T, typename U, typename V = conditional_t<is_scalar_v<U>, T, U>>
                static V __wgslDiv(T lhs, U rhs)
                {
                    auto predicate = V(rhs) == V(0);
                    if constexpr (is_signed_v<U>)
                        predicate = predicate || (V(lhs) == V(numeric_limits<T>::lowest()) && V(rhs) == V(-1));
                    return lhs / select(V(rhs), V(1), predicate);
                }


                """
        }

        if shaderModule.usesModulo {
            output += """
                template<typename T, typename U, typename V = conditional_t<is_scalar_v<U>, T, U>>
                static V __wgslMod(T lhs, U rhs)
                {
                    auto predicate = V(rhs) == V(0);
                    if constexpr (is_signed_v<U>)
                        predicate = predicate || (V(lhs) == V(numeric_limits<T>::lowest()) && V(rhs) == V(-1));
                    return select(lhs % V(rhs), V(0), predicate);
                }


                """
        }

        if shaderModule.usesFrexp {
            output += """
                template<typename T, typename U>
                struct __frexp_result {
                    T fract;
                    U exp;
                };

                template<typename T, typename U = conditional_t<is_vector_v<T>, vec<int, vec_elements<T>::value ?: 2>, int>>
                static __frexp_result<T, U> __wgslFrexp(T value)
                {
                    __frexp_result<T, U> result;
                    result.fract = frexp(value, result.exp);
                    return result;
                }


                """
        }

        if shaderModule.usesModf {
            output += """
                template<typename T, typename U>
                struct __modf_result {
                    T fract;
                    U whole;
                };

                template<typename T>
                static __modf_result<T, T> __wgslModf(T value)
                {
                    __modf_result<T, T> result;
                    result.fract = modf(value, result.whole);
                    return result;
                }


                """
        }

        if shaderModule.usesAtomicCompareExchange {
            output += """
                template<typename T, typename U = bool>
                struct __atomic_compare_exchange_result {
                    T old_value;
                    U exchanged;
                };

                template<typename T, typename S, typename V> __atomic_compare_exchange_result<S> __wgslAtomicCompareExchangeWeak(T atomic1, S compare, V value) {
                    auto innerCompare = compare;
                    bool exchanged = atomic_compare_exchange_weak_explicit(atomic1, &innerCompare, value, memory_order_relaxed, memory_order_relaxed);
                    return __atomic_compare_exchange_result<S> { innerCompare, exchanged };
                }

                """
        }

        if shaderModule.usesDot {
            output += """
                template<typename T, unsigned N>
                static T __wgslDot(vec<T, N> lhs, vec<T, N> rhs)
                {
                    if constexpr (is_floating_point_v<T>)
                        return dot(lhs, rhs);
                    if constexpr (is_integral_v<T>) {
                        using U = make_unsigned_t<T>;
                        vec<U, N> l = vec<U, N>(lhs);
                        vec<U, N> r = vec<U, N>(rhs);
                        U result = l[0] * r[0] + l[1] * r[1];
                        if constexpr (N > 2) result += l[2] * r[2];
                        if constexpr (N > 3) result += l[3] * r[3];
                        return as_type<T>(result);
                    }
                    auto result = lhs[0] * rhs[0] + lhs[1] * rhs[1];
                    if constexpr (N > 2) result += lhs[2] * rhs[2];
                    if constexpr (N > 3) result += lhs[3] * rhs[3];
                    return result;
                }

                """
        }

        if shaderModule.usesDot4I8Packed {
            output += """
                static int __wgslDot4I8Packed(uint lhs, uint rhs)
                {
                    auto vec1 = as_type<packed_char4>(lhs);
                    auto vec2 = as_type<packed_char4>(rhs);
                    return vec1[0] * vec2[0] + vec1[1] * vec2[1] + vec1[2] * vec2[2] + vec1[3] * vec2[3];
                }

                """
        }

        if shaderModule.usesDot4U8Packed {
            output += """
                static uint __wgslDot4U8Packed(uint lhs, uint rhs)
                {
                    auto vec1 = as_type<packed_uchar4>(lhs);
                    auto vec2 = as_type<packed_uchar4>(rhs);
                    return vec1[0] * vec2[0] + vec1[1] * vec2[1] + vec1[2] * vec2[2] + vec1[3] * vec2[3];
                }

                """
        }

        if shaderModule.usesFirstLeadingBit {
            output += """
                template<typename T>
                static T __wgslFirstLeadingBit(T e)
                {
                    if constexpr (is_signed_v<T>)
                        return select(T(31 - select(clz(e), clz(~e), e < T(0))), T(-1), e == T(0) || e == T(-1));
                    else
                        return select(T(31 - clz(e)), T(-1), e == T(0));
                }

                """
        }

        if shaderModule.usesFirstTrailingBit {
            output += """
                template<typename T>
                static T __wgslFirstTrailingBit(T e)
                {
                    return select(ctz(e), T(-1), e == T(0));
                }

                """
        }

        if shaderModule.usesSign {
            output += """
                template<typename T>
                static T __wgslSign(T e)
                {
                    return select(select(T(-1), T(1), e > 0), T(0), e == 0);
                }

                """
        }

        if shaderModule.usesExtractBits {
            output += """
                template<typename T>
                static T __wgslExtractBits(T e, uint offset, uint count)
                {
                    auto o = min(offset, 32u);
                    auto c = min(count, 32u - o);
                    return select((T)0, extract_bits(e, min(o, 31u), c), c);
                }

                """
        }

        if shaderModule.usesMin {
            output += """
                static uint __attribute__((always_inline)) __wgslMin(uint a, uint b)
                {
                    return min(a, b);
                }


                """
        }

        if shaderModule.usesFtoi {
            output += """
                template <typename T, typename S>
                static T __wgslFtoi(S value)
                {
                    if constexpr (is_same_v<make_scalar_t<S>, half>)
                        return T(select(clamp(value, max(S(numeric_limits<T>::min()), numeric_limits<S>::lowest()), numeric_limits<S>::max()), S(0), isnan(value)));
                    else
                        return T(select(clamp(value, S(numeric_limits<T>::min()), S(numeric_limits<T>::max() - ((128 << (!is_signed_v<T>)) - 1))), S(0), isnan(value)));
                }


                """
        }

        if shaderModule.usesInsertBits {
            output += """
                template <typename T>
                static T __wgslInsertBits(T e, T newBits, unsigned offset, unsigned count)
                {
                    constexpr unsigned w = 8 * static_cast<unsigned>(sizeof(make_scalar_t<T>));
                    const unsigned o = min(offset, w);
                    const unsigned c = min(count, w - o);
                    return insert_bits(e, newBits, min(o, w - 1), c);
                }


                """
        }

        if shaderModule.usesZeroWorkgroupVar {
            output += """
                template<typename T>
                static void __wgslZeroWorkgroupVar(threadgroup T& v)
                {
                    threadgroup char* p = (threadgroup char*)(&v);
                    for (uint i = 0u; i < sizeof(T); i++)
                        p[i] = 0;
                }


                """
        }

        if shaderModule.usesSubSatU32 || shaderModule.usesBufferView {
            output +=
                "static __attribute__((always_inline)) unsigned __wgslSubSatU32(unsigned __a, unsigned __b) { return __a > __b ? __a - __b : 0u; }\n\n"
        }

        if shaderModule.usesBufferView {
            output += """
                using __wgsl_buffer_t = uint8_t;
                template <size_t __N>
                struct alignas(16) __wgsl_workgroup_buffer {
                    uint8_t __data[__N];
                    operator threadgroup uint8_t&() threadgroup { return __data[0]; }
                    operator const threadgroup uint8_t&() const threadgroup { return __data[0]; }
                };
                template <typename __T>
                struct __wgsl_alias_impl {
                    typedef __T Type __attribute__((may_alias));
                };
                template <typename __T>
                using __wgsl_may_alias = typename __wgsl_alias_impl<__T>::Type;
                template <typename __T> static __attribute__((always_inline)) device __wgsl_may_alias<__T>& __wgslAliasRef(device __T& __r) { return reinterpret_cast<device __wgsl_may_alias<__T>&>(__r); }
                template <typename __T> static __attribute__((always_inline)) const device __wgsl_may_alias<__T>& __wgslAliasRef(const device __T& __r) { return reinterpret_cast<const device __wgsl_may_alias<__T>&>(__r); }
                template <typename __T> static __attribute__((always_inline)) const constant __wgsl_may_alias<__T>& __wgslAliasRef(const constant __T& __r) { return reinterpret_cast<const constant __wgsl_may_alias<__T>&>(__r); }
                template <typename __T> static __attribute__((always_inline)) threadgroup __wgsl_may_alias<__T>& __wgslAliasRef(threadgroup __T& __r) { return reinterpret_cast<threadgroup __wgsl_may_alias<__T>&>(__r); }
                template <typename __T> static __attribute__((always_inline)) const threadgroup __wgsl_may_alias<__T>& __wgslAliasRef(const threadgroup __T& __r) { return reinterpret_cast<const threadgroup __wgsl_may_alias<__T>&>(__r); }
                struct __wgsl_bv_bounds {
                    unsigned offset;
                    unsigned size;
                };
                template <typename __OffT>
                static __attribute__((always_inline)) unsigned __wgslBufferViewOffset(__OffT __off, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)
                {
                    if (__off < 0)
                        return 0u;
                    unsigned __aligned = static_cast<unsigned>(__off) & __alignMask;
                    return (__bufLen >= __minBytes && __aligned <= __bufLen - __minBytes) ? __aligned : 0u;
                }
                template <typename __OffT>
                static __attribute__((always_inline)) unsigned __wgslBufferViewSize(__OffT __off, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)
                {
                    return __bufLen - __wgslBufferViewOffset(__off, __alignMask, __bufLen, __minBytes);
                }
                template <typename __OffT>
                static __attribute__((always_inline)) __wgsl_bv_bounds __wgslBufferViewBounds(__OffT __off, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)
                {
                    unsigned __o = __wgslBufferViewOffset(__off, __alignMask, __bufLen, __minBytes);
                    return { __o, __bufLen - __o };
                }
                template <typename __OffT, typename __SizeT>
                static __attribute__((always_inline)) unsigned __wgslBufferArrayViewOffset(__OffT __off, __SizeT __sz, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)
                {
                    if (__off < 0 || __sz < 0)
                        return 0u;
                    unsigned __aligned = static_cast<unsigned>(__off) & __alignMask;
                    unsigned __usz = static_cast<unsigned>(__sz);
                    return (__usz >= __minBytes && __bufLen >= __usz && __aligned <= __bufLen - __usz) ? __aligned : 0u;
                }
                template <typename __OffT, typename __SizeT>
                static __attribute__((always_inline)) unsigned __wgslBufferArrayViewSize(__OffT __off, __SizeT __sz, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)
                {
                    if (__off < 0 || __sz < 0)
                        return __minBytes;
                    unsigned __aligned = static_cast<unsigned>(__off) & __alignMask;
                    unsigned __usz = static_cast<unsigned>(__sz);
                    return (__usz >= __minBytes && __bufLen >= __usz && __aligned <= __bufLen - __usz) ? __usz : __minBytes;
                }
                template <typename __OffT, typename __SizeT>
                static __attribute__((always_inline)) __wgsl_bv_bounds __wgslBufferArrayViewBounds(__OffT __off, __SizeT __sz, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)
                {
                    if (__off < 0 || __sz < 0)
                        return { 0u, __minBytes };
                    unsigned __aligned = static_cast<unsigned>(__off) & __alignMask;
                    unsigned __usz = static_cast<unsigned>(__sz);
                    if (__usz >= __minBytes && __bufLen >= __usz && __aligned <= __bufLen - __usz)
                        return { __aligned, __usz };
                    return { 0u, __minBytes };
                }


                """
        }
    }

    // MARK: - Forced Inlining Analysis

    private mutating func collectCallSiteInfo(_ fn: ASTFunction) {
        let fnID = ObjectIdentifier(fn)
        if !collectedFunctions.insert(fnID).inserted { return }
        for callee in shaderModule.callGraph.callees(for: fn) {
            let calleeID = ObjectIdentifier(callee.target)
            var info = callSiteInfo[calleeID] ?? CallSiteArgInfo()
            for (_, callExpr) in callee.callSites {
                guard case .call(let callData) = callExpr.kind else { continue }
                if info.argumentKinds.count < callData.arguments.count {
                    info.argumentKinds.append(contentsOf: repeatElement(0, count: callData.arguments.count - info.argumentKinds.count))
                }
                for (i, arg) in callData.arguments.enumerated() {
                    let flag: UInt8 = arg.constantValue != nil ? ArgumentKindFlag.constant.rawValue : ArgumentKindFlag.runtime.rawValue
                    info.argumentKinds[i] |= flag
                    if info.argumentKinds[i] == (ArgumentKindFlag.constant.rawValue | ArgumentKindFlag.runtime.rawValue) {
                        info.hasMixedArgument = true
                    }
                }
            }
            callSiteInfo[calleeID] = info
            collectCallSiteInfo(callee.target)
        }
        functionsCalleesFirst.append(fn)
    }

    private static func returnsLargeAggregate(_ fn: ASTFunction) -> Bool {
        if fn.stage != nil { return false }
        guard let t = fn.returnType?.inferredType else { return false }
        switch t.kind {
        case .structure, .array: break
        default: return false
        }
        guard let sz = t.maybeSize() else { return false }
        return sz >= 128
    }

    private mutating func selectForcedInliningCallees() {
        if deviceState.appleGPUFamily < 9 { return }
        for ep in shaderModule.callGraph.entrypoints where entryPoints[ep.originalName] != nil {
            collectCallSiteInfo(ep.function)
        }
        var remainingGrowth: UInt64 = 0
        for fn in functionsCalleesFirst {
            remainingGrowth += UInt64(fn.span.length)
        }
        remainingGrowth *= 4

        var bodyCounts: [ObjectIdentifier: UInt64] = [:]
        for fn in functionsCalleesFirst.reversed() {
            let fnID = ObjectIdentifier(fn)
            let bodies = max(bodyCounts[fnID] ?? 0, 1)
            var forced = Self.returnsLargeAggregate(fn)
            if !forced, let info = callSiteInfo[fnID], info.hasMixedArgument {
                let growth = (bodies - 1) * UInt64(fn.span.length)
                if growth <= remainingGrowth {
                    remainingGrowth -= growth
                    forced = true
                }
            }
            if forced {
                forcedInliningCallees.insert(fnID)
            }
            let inlinedBodies = forced ? bodies : 1
            for callee in shaderModule.callGraph.callees(for: fn) {
                let cID = ObjectIdentifier(callee.target)
                let added = UInt64(callee.callSites.count) * inlinedBodies
                bodyCounts[cID] = min((bodyCounts[cID] ?? 0) + added, UInt64(UInt32.max))
            }
        }
    }

    // MARK: - Structures & Packing Helpers

    private static func hasSampleMaskMember(_ structure: ASTStructure) -> Bool {
        for member in structure.members {
            if member.builtin == .sampleMask { return true }
            for attr in member.attributes {
                if case .builtin(.sampleMask, _) = attr.kind { return true }
            }
        }
        return false
    }

    private static func isSampleMaskBuiltin(_ param: ASTParameter) -> Bool {
        if param.builtin == .sampleMask { return true }
        for attr in param.attributes {
            if case .builtin(.sampleMask, _) = attr.kind { return true }
        }
        return false
    }

    private func shouldInjectSampleMaskOutput(_ structure: ASTStructure) -> Bool {
        if !deviceState.applySampleMask { return false }
        if structure.role != .fragmentOutput && structure.role != .fragmentOutputWrapper { return false }
        return !Self.hasSampleMaskMember(structure)
    }

    private static func isClipDistancesMember(_ member: ASTStructureMember) -> Bool {
        if member.builtin == .clipDistances { return true }
        for attr in member.attributes {
            if case .builtin(.clipDistances, _) = attr.kind { return true }
        }
        return false
    }

    private mutating func emitStructure(_ structDecl: ASTStructure) {
        structRole = structDecl.role
        defer { structRole = nil }

        let mayAliasMembers =
            shaderModule.usesBufferView
            && (structDecl.role == .userDefinedResource || structDecl.role == .packedResource)
        body += "\(indent)\(mayAliasMembers ? "struct __attribute__((may_alias)) " : "struct ")\(structDecl.name.id) {\n"

        indentLevel &+= 1
        do {
            var paddingID: UInt32 = 0
            let shouldPack = structDecl.role == .packedResource

            for member in structDecl.members {
                let name = member.name.id
                guard let type = member.type.inferredType else { continue }

                if type.isPrimitive(.textureExternal) || type.isPrimitiveReference(.textureExternal) {
                    var bindingIndex: Int64 = 0
                    for attr in member.attributes {
                        if case .binding(let expr) = attr.kind, let cv = expr.constantValue {
                            bindingIndex = cv.integerValue
                            break
                        }
                    }
                    body += "\(indent)texture2d<float> __\(name)_FirstPlane [[id(\(bindingIndex))]];\n"
                    body += "\(indent)texture2d<float> __\(name)_SecondPlane [[id(\(bindingIndex + 1))]];\n"
                    body += "\(indent)float3x2 __\(name)_UVRemapMatrix [[id(\(bindingIndex + 2))]];\n"
                    body += "\(indent)float4x3 __\(name)_ColorSpaceConversionMatrix [[id(\(bindingIndex + 3))]];\n"
                    body += "\(indent)float3x4 __\(name)_PrimariesConversionMatrix [[id(\(bindingIndex + 4))]];\n"
                    body += "\(indent)uint2 __\(name)_VisibleSize [[id(\(bindingIndex + 5))]];\n"
                    continue
                }

                body.appendIndent(indentLevel)
                if Self.isClipDistancesMember(member), case .array(let elem, let arrSize) = type.kind {
                    emitType(elem)
                    body += " "
                    body += name
                    for attr in member.attributes {
                        body += " "
                        emitAttribute(attr)
                    }
                    body += " ["
                    if case .constant(let n) = arrSize {
                        body.appendUInt(UInt64(n))
                    }
                    body += "]"
                } else {
                    if mayAliasMembers { body += "__wgsl_may_alias<" }
                    emitType(type)
                    if mayAliasMembers { body += ">" }
                    body += " "
                    body += name
                    for attr in member.attributes {
                        body += " "
                        emitAttribute(attr)
                    }
                }
                body += ";\n"

                if shouldPack && member.padding != 0 {
                    paddingID += 1
                    body += "\(indent)uint8_t __padding\(paddingID)[\(member.padding)]; \n"
                }
            }

            let injectSampleMask = shouldInjectSampleMaskOutput(structDecl)
            if injectSampleMask {
                body += "\(indent)unsigned __wgslSampleMask [[sample_mask]];\n"
            }

            if structDecl.role == .vertexOutput || structDecl.role == .fragmentOutput {
                body += "\n\(indent)template<typename T>\n\(indent)\(structDecl.name.id)(const thread T& other)\n"
                indentLevel &+= 1
                var prefix = ":"
                for member in structDecl.members {
                    if Self.isClipDistancesMember(member) { continue }
                    body += "\(indent)\(prefix) \(member.name.id)(other.\(member.name.id))\n"
                    prefix = ","
                }
                if injectSampleMask {
                    body += "\(indent)\(prefix) __wgslSampleMask(0xFFFFFFFFu)\n"
                }
                indentLevel &-= 1
                body += "\(indent){\n"
                indentLevel &+= 1
                for member in structDecl.members {
                    if Self.isClipDistancesMember(member),
                        let mt = member.type.inferredType,
                        case .array(_, .constant(let n)) = mt.kind
                    {
                        body +=
                            "\(indent)for (unsigned __i = 0; __i < \(n); ++__i) \(member.name.id)[__i] = other.\(member.name.id)[__i];\n"
                    }
                }
                indentLevel &-= 1
                body += "\(indent)}\n"
            } else if structDecl.role == .fragmentOutputWrapper || structDecl.role == .vertexOutputWrapper {
                let member = structDecl.members[0]
                body += "\n\(indent)template<typename T>\n\(indent)\(structDecl.name.id)(T value)\n"
                indentLevel &+= 1
                body += "\(indent): \(member.name.id)(value)\n"
                if injectSampleMask {
                    body += "\(indent), __wgslSampleMask(0xFFFFFFFFu)\n"
                }
                indentLevel &-= 1
                body += "\(indent){ }\n"
            }
        }
        indentLevel &-= 1
        body += "\(indent)};\n\n"

        if structDecl.role == .packedResource, let orig = structDecl.original {
            body += "\(indent)template<> struct __PackedTypeImpl<\(orig.name.id)> { using Type = \(structDecl.name.id); };\n"
            body += "\(indent)template<> struct __UnpackedTypeImpl<\(structDecl.name.id)> { using Type = \(orig.name.id); };\n\n"
        }

        if structDecl.role == .bindGroup {
            for member in structDecl.members {
                guard var t = member.type.inferredType else { continue }
                if case .reference(_, _, let elem, _) = t.kind { t = elem }
                if case .buffer = t.kind { continue }
                if let sz = t.maybeSize(), sz < UInt32.max {
                    body += "\(indent)static_assert(sizeof(\(structDecl.name.id)::\(member.name.id)) == \(sz));\n\n"
                }
            }
        }
    }

    private mutating func usePackingHelper(isPack: Bool, type: WGSLType?) {
        guard var t = type else { return }
        if case .reference(_, _, let elem, _) = t.kind { t = elem }
        if case .array(let elem, _) = t.kind {
            usePackingHelper(isPack: isPack, type: elem)
            return
        }
        guard case .structure(var structure, _) = t.kind else { return }
        if structure.role != .packedResource {
            guard let packed = packedStructures[ObjectIdentifier(structure)] else { return }
            structure = packed
        }
        let sID = ObjectIdentifier(structure)
        if isPack {
            if !usedPackHelpers.insert(sID).inserted { return }
        } else {
            if !usedUnpackHelpers.insert(sID).inserted { return }
        }
        for member in structure.members {
            usePackingHelper(isPack: isPack, type: member.type.inferredType)
        }
    }

    private mutating func generatePackingHelpers(_ structure: ASTStructure) {
        guard structure.role == .packedResource, structure.inferredType?.isConstructible == true, let orig = structure.original else {
            return
        }
        let packedName = structure.name.id
        let unpackedName = orig.name.id
        let sID = ObjectIdentifier(structure)

        func memberNeedsHelper(_ memberType: WGSLType) -> Bool {
            if !memberType.packing().intersection([.pStruct, .pArray]).isEmpty { return true }
            if case .matrix(_, _, let rows) = memberType.kind, rows == 3 { return true }
            return false
        }

        if usedPackHelpers.contains(sID) {
            body += "\(indent)static __attribute__((always_inline)) \(packedName) __pack(\(unpackedName) unpacked)\n\(indent){\n"
            indentLevel &+= 1
            body += "\(indent)\(packedName) packed;\n"
            for member in structure.members {
                let name = member.name.id
                if let memberType = member.type.inferredType, memberNeedsHelper(memberType) {
                    body += "\(indent)packed.\(name) = __pack(unpacked.\(name));\n"
                } else {
                    body += "\(indent)packed.\(name) = unpacked.\(name);\n"
                }
            }
            body += "\(indent)return packed;\n"
            indentLevel &-= 1
            body += "\(indent)}\n\n"
        }

        if usedUnpackHelpers.contains(sID) {
            body += "\(indent)static \(unpackedName) __unpack(\(packedName) packed)\n\(indent){\n"
            indentLevel &+= 1
            body += "\(indent)\(unpackedName) unpacked;\n"
            for member in structure.members {
                let name = member.name.id
                if let memberType = member.type.inferredType, memberNeedsHelper(memberType) {
                    body += "\(indent)unpacked.\(name) = __unpack(packed.\(name));\n"
                } else {
                    body += "\(indent)unpacked.\(name) = packed.\(name);\n"
                }
            }
            body += "\(indent)return unpacked;\n"
            indentLevel &-= 1
            body += "\(indent)}\n\n"
        }
    }

    // MARK: - Functions

    private mutating func emitFunction(_ fn: ASTFunction) {
        let fnID = ObjectIdentifier(fn)
        if !visitedFunctions.insert(fnID).inserted { return }

        for callee in shaderModule.callGraph.callees(for: fn) {
            emitFunction(callee.target)
        }

        let isFragmentWithSampleMask = deviceState.applySampleMask && fn.stage == .fragment
        let needsSyntheticSampleMaskReturnStruct = isFragmentWithSampleMask && fn.returnType == nil
        if needsSyntheticSampleMaskReturnStruct && !emittedSampleMaskOutputStruct {
            emittedSampleMaskOutputStruct = true
            body += "\(indent)struct __wgslSampleMaskFragmentOutput {\n"
            indentLevel &+= 1
            body += "\(indent)unsigned __wgslSampleMask [[sample_mask]];\n"
            indentLevel &-= 1
            body += "\(indent)};\n\n"
        }

        for attr in fn.attributes {
            emitAttribute(attr)
            body += " "
        }

        if entryPointStage == nil && forcedInliningCallees.contains(fnID) {
            body += "__attribute__((always_inline)) "
        }

        if let retType = fn.returnType?.inferredType {
            emitType(retType)
        } else if needsSyntheticSampleMaskReturnStruct {
            body += "__wgslSampleMaskFragmentOutput"
        } else {
            body += "void"
        }

        body += " \(fn.name.id)("
        var first = true
        var hasDynamicOffsetsParam = false
        var sampleMaskInputParamName = ""

        for param in fn.parameters {
            if param.name.id == "__DynamicOffsets" {
                hasDynamicOffsetsParam = true
            }
            if isFragmentWithSampleMask && Self.isSampleMaskBuiltin(param) {
                sampleMaskInputParamName = param.name.id
            }
            if !first { body += ", " }
            first = false
            switch param.role {
            case .userDefined, .packedResource:
                emitParameter(param)
            case .stageIn:
                emitParameter(param)
                body += " [[stage_in]]"
            case .bindGroup:
                emitArgumentBufferParameter(param)
            }
        }

        if isFragmentWithSampleMask && !hasDynamicOffsetsParam {
            if !first { body += ", " }
            body += "const constant unsigned* __DynamicOffsets [[buffer(\(shaderModule.configuration.maxBuffersForFragmentStage))]]"
        }

        entryPointStage = nil
        currentFunction = fn
        shouldDeclareForwardProgress = fn.containsLoop
        defer {
            shouldDeclareForwardProgress = false
            currentFunction = nil
        }

        body += ")\n"
        if isFragmentWithSampleMask && (!sampleMaskInputParamName.isEmpty || needsSyntheticSampleMaskReturnStruct) {
            body += "{\n"
            indentLevel &+= 1
            writeLoopForwardProgressDeclarationIfNeeded()
            if !sampleMaskInputParamName.isEmpty {
                body += "\(indent)\(sampleMaskInputParamName) &= __DynamicOffsets[2];\n"
            }
            emitStatements(fn.body.statements)
            if needsSyntheticSampleMaskReturnStruct {
                body += "\(indent)return __wgslSampleMaskFragmentOutput { __DynamicOffsets[2] };\n"
            }
            indentLevel &-= 1
            body += "\(indent)}"
        } else {
            emitCompound(fn.body)
        }
        body += "\n\n"
    }

    private mutating func emitParameter(_ param: ASTParameter) {
        let savedRole = parameterRole
        parameterRole = param.role
        defer { parameterRole = savedRole }

        guard let type = param.typeName.inferredType else { return }
        if !emitTextureReference(type) {
            emitType(type)
        }
        body += " \(param.name.id)"
        for attr in param.attributes {
            body += " "
            emitAttribute(attr)
        }
    }

    private mutating func emitArgumentBufferParameter(_ param: ASTParameter) {
        guard let type = param.typeName.inferredType else { return }
        body += "constant "
        emitType(type)
        body += "& \(param.name.id)"
        for attr in param.attributes {
            body += " "
            emitAttribute(attr)
        }
    }

    // MARK: - Types & Attributes

    private var shouldPackType: Bool {
        if let r = structRole, r == .packedResource || r == .bindGroup { return true }
        if variableRole == .packedResource { return true }
        if parameterRole == .packedResource { return true }
        return false
    }

    private mutating func emitTextureReference(_ initialType: WGSLType) -> Bool {
        var type = initialType
        if case .reference(let space, _, let elem, _) = type.kind {
            if space != .handle { return false }
            type = elem
        }
        switch type.kind {
        case .texture, .textureStorage, .textureDepth:
            body += "const constant "
            emitType(type)
            body += "&"
            return true
        default:
            return false
        }
    }

    private mutating func emitType(_ type: WGSLType, forcePack: Bool = false) {
        let shouldPack = forcePack || shouldPackType
        switch type.kind {
        case .primitive(let p):
            switch p {
            case .abstractInt, .i32: body += "int"
            case .u32: body += "unsigned"
            case .abstractFloat, .f32: body += "float"
            case .f16: body += "half"
            case .void: body += "void"
            case .bool: body += "bool"
            case .sampler, .samplerComparison: body += "sampler"
            case .textureExternal: body += "texture_external"
            default: preconditionFailure("Unexpected primitive in Metal type emission: \(p)")
            }

        case .vector(let elem, let size):
            if shouldPack && size == 3, case .primitive(let p) = elem.kind {
                switch p {
                case .abstractInt, .i32: body += "packed_int3"
                case .u32: body += "packed_uint3"
                case .abstractFloat, .f32: body += "packed_float3"
                case .f16: body += "packed_half3"
                default: preconditionFailure()
                }
                return
            }
            body += "vec<"
            emitType(elem, forcePack: shouldPack)
            body += ", \(size)>"

        case .matrix(let elem, let cols, let rows):
            if shouldPack && rows == 3 {
                body += "PackedMatrix<"
                emitType(elem, forcePack: shouldPack)
                body += ", \(cols)>"
            } else {
                body += "matrix<"
                emitType(elem, forcePack: shouldPack)
                body += ", \(cols), \(rows)>"
            }

        case .array(let elem, let arrSize):
            body += "array<"
            if shouldPack, case .vector(let vElem, let vSize) = elem.kind, vSize == 3 {
                body += "PackedVec3<"
                emitType(vElem, forcePack: shouldPack)
                body += ">"
            } else {
                emitType(elem, forcePack: shouldPack)
            }
            body += ", "
            switch arrSize {
            case .constant(let n): body += "\(n)"
            case .runtime: body += "1"
            case .override(let szExpr): emitExpression(szExpr)
            }
            body += ">"

        case .structure(let s, _):
            if shouldPack && s.role == .userDefinedResource {
                body += "__PackedType<\(s.name.id)>"
            } else {
                body += s.name.id
            }

        case .primitiveStruct(_, let name, let values):
            body += "\(name)<"
            for (i, v) in values.enumerated() {
                if i > 0 { body += ", " }
                emitType(v, forcePack: shouldPack)
            }
            body += ">"

        case .texture(let kind, let elem):
            let (base, access): (String, String) =
                switch kind {
                case .texture1d: ("texture1d", "sample")
                case .texture2d: ("texture2d", "sample")
                case .texture2dArray: ("texture2d_array", "sample")
                case .texture3d: ("texture3d", "sample")
                case .textureCube: ("texturecube", "sample")
                case .textureCubeArray: ("texturecube_array", "sample")
                case .textureMultisampled2d: ("texture2d_ms", "read")
                }
            body += "\(base)<"
            emitType(elem, forcePack: shouldPack)
            body += ", access::\(access)>"

        case .textureStorage(let kind, let format, let access):
            let base: String =
                switch kind {
                case .textureStorage1d: "texture1d"
                case .textureStorage2d: "texture2d"
                case .textureStorage2dArray: "texture2d_array"
                case .textureStorage3d: "texture3d"
                }
            let mode: String =
                switch access {
                case .read: "read"
                case .write: "write"
                case .readWrite: "read_write"
                }
            body += "\(base)<"
            emitType(shaderTypeForTexelFormat(format, types: shaderModule.types))
            body += ", access::\(mode)>"

        case .textureDepth(let kind):
            let base: String =
                switch kind {
                case .textureDepth2d: "depth2d"
                case .textureDepth2dArray: "depth2d_array"
                case .textureDepthCube: "depthcube"
                case .textureDepthCubeArray: "depthcube_array"
                case .textureDepthMultisampled2d: "depth2d_ms"
                }
            body += "\(base)<float>"

        case .reference(let space, let access, let elem, _):
            let spaceStr = Self.serializeAddressSpace(space)
            if spaceStr.isEmpty {
                emitType(elem)
                return
            }
            if access == .read { body += "const " }
            body += "\(spaceStr) "
            emitType(elem)
            body += "&"

        case .pointer(let space, let access, let elem):
            let spaceStr = Self.serializeAddressSpace(space)
            if access == .read { body += "const " }
            if !spaceStr.isEmpty { body += "\(spaceStr) " }
            let packElem =
                space == .storage || space == .uniform || space == .immediate
                || (space == .workgroup && (elem.containsRuntimeArray || (shaderModule.usesBufferView && elem.isHostShareable)))
            let isAtomicOrBuf: Bool =
                switch elem.kind {
                case .atomic, .buffer: true
                default: false
                }
            let useMayAlias = shaderModule.usesBufferView && Self.isBufferViewAddressSpace(space) && !isAtomicOrBuf
            if useMayAlias { body += "__wgsl_may_alias<" }
            emitType(elem, forcePack: packElem)
            body += useMayAlias ? ">*" : "*"

        case .atomic(let elem):
            body += (elem === shaderModule.types.i32Type) ? "atomic_int" : "atomic_uint"

        case .buffer:
            body += "__wgsl_buffer_t"

        case .function, .typeConstructor:
            preconditionFailure("Unexpected type in Metal type emission: \(type)")
        }
    }

    private mutating func emitAttribute(_ attr: ASTAttribute) {
        switch attr.kind {
        case .builtin(let builtin, let depthMode):
            if let sr = structRole,
                sr != .vertexOutput && sr != .vertexOutputWrapper && sr != .fragmentOutput && sr != .fragmentOutputWrapper
            {
                return
            }
            switch builtin {
            case .clipDistances: body += "[[clip_distance]]"
            case .fragDepth:
                switch depthMode {
                case .any: body += "[[depth(any)]]"
                case .less: body += "[[depth(less)]]"
                case .greater: body += "[[depth(greater)]]"
                }
            case .frontFacing: body += "[[front_facing]]"
            case .globalInvocationId: body += "[[thread_position_in_grid]]"
            case .instanceIndex: body += "[[instance_id]]"
            case .localInvocationId: body += "[[thread_position_in_threadgroup]]"
            case .localInvocationIndex: body += "[[thread_index_in_threadgroup]]"
            case .numWorkgroups: body += "[[threadgroups_per_grid]]"
            case .position: body += "[[position]]"
            case .primitiveIndex: body += "[[primitive_id]]"
            case .sampleIndex: body += "[[sample_id]]"
            case .sampleMask: body += "[[sample_mask]]"
            case .subgroupInvocationId: body += "[[thread_index_in_simdgroup]]"
            case .subgroupSize: body += "[[threads_per_simdgroup]]"
            case .subgroupId: body += "[[simdgroup_index_in_threadgroup]]"
            case .numSubgroups: body += "[[simdgroups_per_threadgroup]]"
            case .threadsPerThreadgroup: body += "[[threads_per_threadgroup]]"
            case .vertexIndex: body += "[[vertex_id]]"
            case .workgroupId: body += "[[threadgroup_position_in_grid]]"
            case .globalInvocationIndex, .workgroupIndex:
                preconditionFailure("Synthetic linear index builtin should have been lowered")
            }

        case .stage(let stage):
            entryPointStage = stage
            switch stage {
            case .vertex: body += "[[vertex]]"
            case .fragment: body += "[[fragment]]"
            case .compute: body += "[[kernel]]"
            }

        case .group(let expr):
            guard let cv = expr.constantValue else { return }
            var bufferIndex = UInt32(cv.integerValue)
            if entryPointStage == .vertex {
                let maxBuffers = shaderModule.configuration.maxBuffersPlusVertexBuffersForVertexStage
                if maxBuffers > 0 {
                    bufferIndex = vertexBufferIndexForBindGroup(bufferIndex, maxIndex: maxBuffers - 1)
                }
            }
            body += "[[buffer(\(bufferIndex))]]"

        case .binding(let expr):
            guard let cv = expr.constantValue else { return }
            body += "[[id(\(cv.integerValue))]]"

        case .location(let expr):
            guard let sr = structRole, let cv = expr.constantValue else { return }
            let loc = cv.integerValue
            switch sr {
            case .vertexOutput, .fragmentInput, .vertexOutputWrapper:
                body += "[[user(loc\(loc))]]"
            case .fragmentOutput, .fragmentOutputWrapper:
                body += "[[color(\(loc))]]"
            case .vertexInput:
                body += "[[attribute(\(loc))]]"
            default:
                break
            }

        case .blendSrc(let expr):
            if structRole == .fragmentOutput, let cv = expr.constantValue {
                body += "[[index(\(cv.integerValue))]]"
            }

        case .interpolate(let interp):
            let mode: String
            switch interp.type {
            case .flat:
                mode = "flat"
            case .linear:
                switch interp.sampling {
                case .center: mode = "center_no_perspective"
                case .centroid: mode = "centroid_no_perspective"
                case .sample: mode = "sample_no_perspective"
                default: mode = "flat"
                }
            case .perspective:
                switch interp.sampling {
                case .center: mode = "center_perspective"
                case .centroid: mode = "centroid_perspective"
                case .sample: mode = "sample_perspective"
                default: mode = "flat"
                }
            }
            body += "[[\(mode)]]"

        case .invariant:
            if structRole == .vertexOutput || structRole == .vertexOutputWrapper {
                body += "[[invariant]]"
            }

        case .workgroupSize, .size, .align, .const, .diagnostic, .mustUse, .id:
            break
        }
    }

    // MARK: - Variables & Statements

    private mutating func emitVariable(_ variable: ASTVariable) {
        if variable.flavor == .const { return }
        let savedRole = variableRole
        variableRole = variable.role
        defer { variableRole = savedRole }

        guard let type = variable.storeType else { return }
        if type.isPrimitiveReference(.textureExternal) {
            guard let initExpr = variable.initializer else { return }
            body += "texture_external \(variable.name.id) { "
            emitExpression(initExpr)
            body += "_FirstPlane, "
            emitExpression(initExpr)
            body += "_SecondPlane, "
            emitExpression(initExpr)
            body += "_UVRemapMatrix, "
            emitExpression(initExpr)
            body += "_ColorSpaceConversionMatrix, "
            emitExpression(initExpr)
            body += "_PrimariesConversionMatrix, "
            emitExpression(initExpr)
            body += "_VisibleSize }"
            return
        }

        if variable.qualifier?.addressSpace == .workgroup, case .buffer(let sz) = type.kind {
            body += "threadgroup __wgsl_workgroup_buffer<"
            switch sz {
            case .constant(let n): body += "\(n)"
            case .unsized: body += "1"
            case .override(let e): emitExpression(e)
            }
            body += "> \(variable.name.id) { }"
            return
        }

        if variable.qualifier?.addressSpace == .workgroup {
            body += "threadgroup "
        }

        if !emitTextureReference(type) {
            emitType(type)
        }
        body += " \(variable.name.id)"

        if variable.flavor == .override { return }
        if let initExpr = variable.initializer {
            body += " = "
            emitTypedExpression(type, initExpr)
        } else {
            body += " { }"
        }
    }

    private mutating func writeLoopForwardProgressDeclarationIfNeeded() {
        if !shouldDeclareForwardProgress { return }
        shouldDeclareForwardProgress = false
        body += "\(indent)uint32_t __wgslEnsureForwardProgress = 0;\n"
    }

    private mutating func writeLoopForwardProgressCheck() {
        body += "if (++__wgslEnsureForwardProgress >= 1048576u) break;"
    }

    private mutating func emitCompound(_ data: ASTCompoundStatementData) {
        body += "{\n"
        indentLevel &+= 1
        writeLoopForwardProgressDeclarationIfNeeded()
        emitStatements(data.statements)
        indentLevel &-= 1
        body.appendIndent(indentLevel)
        body.appendByte(0x7D) // '}'
    }

    private mutating func emitStatements(_ statements: [ASTStatement]) {
        for stmt in statements {
            body.appendIndent(indentLevel)
            emitStatement(stmt)
            switch stmt.kind {
            case .assignment, .break, .call, .compoundAssignment, .continue,
                .decrementIncrement, .discard, .phonyAssignment, .return, .variable:
                body.appendByte(0x3B) // ';'
            default:
                break
            }
            body.appendByte(0x0A) // '\n'
        }
    }

    private static func swizzleComponentName(_ index: UInt32) -> String {
        switch index {
        case 0: "x"
        case 1: "y"
        case 2: "z"
        case 3: "w"
        default: preconditionFailure()
        }
    }

    private static func unwrapSwizzleBase(_ expr: ASTExpression, unwrapUnpackCall: Bool) -> ASTExpression {
        var current = expr
        while true {
            if case .identity(let e) = current.kind {
                current = e
                continue
            }
            if unwrapUnpackCall, case .call(let data) = current.kind,
                case .identifier(let ident) = data.target.kind, ident.id == "__unpack"
            {
                current = data.arguments[0]
                continue
            }
            break
        }
        return current
    }

    private static func resolveVectorSwizzle(_ expr: ASTExpression, unwrapUnpackCall: Bool) -> (root: ASTExpression, components: [UInt32])?
    {
        let current = unwrapSwizzleBase(expr, unwrapUnpackCall: unwrapUnpackCall)
        guard case .fieldAccess(let base, let fieldName, _) = current.kind else { return nil }
        guard var baseType = base.inferredType else { return nil }
        if case .reference(_, _, let elem, _) = baseType.kind {
            baseType = elem
        } else if case .pointer(_, _, let elem) = baseType.kind {
            baseType = elem
        }
        guard case .vector = baseType.kind else { return nil }

        var currentSwizzle: [UInt32] = []
        for byte in fieldName.id.utf8 {
            guard let idx = vectorSwizzleComponentIndex(byte) else { return nil }
            currentSwizzle.append(idx)
        }
        if let parent = resolveVectorSwizzle(base, unwrapUnpackCall: unwrapUnpackCall) {
            return (parent.root, currentSwizzle.map { parent.components[Int($0)] })
        }
        return (unwrapSwizzleBase(base, unwrapUnpackCall: unwrapUnpackCall), currentSwizzle)
    }

    private static func typeHasPadding(_ type: WGSLType?) -> Bool {
        guard let type else { return false }
        switch type.kind {
        case .structure(let s, _):
            let layoutStruct = s.original ?? s
            var expectedOffset: UInt64 = 0
            for member in layoutStruct.members {
                guard let mt = member.type.inferredType else { continue }
                if UInt64(member.offset) != expectedOffset || typeHasPadding(mt) { return true }
                expectedOffset = UInt64(member.offset) + UInt64(mt.size())
            }
            return expectedOffset != layoutStruct.size.map(UInt64.init)
        case .array(let elem, let sz):
            if !sz.isCreationFixed { return false }
            if type.arrayStride() != UInt64(elem.size()) { return true }
            return typeHasPadding(elem)
        case .matrix(_, _, let rows):
            return rows == 3
        default:
            return false
        }
    }

    private static func isPackedVec3ElementTarget(_ lhs: ASTExpression, elementType: WGSLType) -> Bool {
        guard case .vector(_, let size) = elementType.kind, size == 3 else { return false }
        var current = lhs
        while case .identity(let e) = current.kind { current = e }
        guard case .indexAccess(let base, _) = current.kind, var bt = base.inferredType else { return false }
        if case .reference(_, _, let elem, _) = bt.kind { bt = elem } else if case .pointer(_, _, let elem) = bt.kind { bt = elem }
        switch bt.kind {
        case .array, .matrix: return true
        default: return false
        }
    }

    private mutating func emitPaddingSafeAssign(
        dstPath: String,
        srcPath: String,
        type: WGSLType,
        depth: Int = 0,
        isPackedVec3Element: Bool = false
    ) {
        switch type.kind {
        case .structure(let s, _):
            let layoutStruct = s.original ?? s
            for member in layoutStruct.members {
                guard let memberType = member.type.inferredType else { continue }
                let mName = member.name.id
                emitPaddingSafeAssign(
                    dstPath: "\(dstPath).\(mName)",
                    srcPath: "\(srcPath).\(mName)",
                    type: memberType,
                    depth: depth + 1,
                    isPackedVec3Element: false
                )
            }
        case .matrix(_, let cols, let rows) where rows == 3:
            for col in 0..<Int(cols) {
                body += "\(dstPath).columns[\(col)].x = \(srcPath).columns[\(col)].x; "
                body += "\(dstPath).columns[\(col)].y = \(srcPath).columns[\(col)].y; "
                body += "\(dstPath).columns[\(col)].z = \(srcPath).columns[\(col)].z; "
            }
        case .array(let elem, .constant(let count)) where Self.typeHasPadding(type):
            let idxVar = "__padIdx\(depth)"
            let elemIsPackedVec3: Bool = if case .vector(_, let sz) = elem.kind { sz == 3 } else { false }
            body += "for (unsigned \(idxVar) = 0u; \(idxVar) < \(count)u; ++\(idxVar)) { "
            emitPaddingSafeAssign(
                dstPath: "\(dstPath)[\(idxVar)]",
                srcPath: "\(srcPath)[\(idxVar)]",
                type: elem,
                depth: depth + 1,
                isPackedVec3Element: elemIsPackedVec3
            )
            body += " } "
        default:
            if isPackedVec3Element {
                body += "\(dstPath).x = \(srcPath).x; \(dstPath).y = \(srcPath).y; \(dstPath).z = \(srcPath).z; "
            } else {
                body += "\(dstPath) = \(srcPath); "
            }
        }
    }

    private func returnIdentifierForFunction(builtin: Builtin, fn: ASTFunction?) -> (structName: String, memberName: String)? {
        guard let fn, fn.stage == .fragment,
            let retType = fn.returnType?.inferredType,
            case .structure(let structure, _) = retType.kind
        else { return nil }
        for member in structure.members {
            if member.builtin == builtin { return (structure.name.id, member.name.id) }
            for attr in member.attributes {
                if case .builtin(let b, _) = attr.kind, b == builtin {
                    return (structure.name.id, member.name.id)
                }
            }
        }
        return nil
    }

    private mutating func emitStatement(_ stmt: ASTStatement) {
        switch stmt.kind {
        case .assignment(let lhs, let rhs):
            if let swizzle = Self.resolveVectorSwizzle(lhs, unwrapUnpackCall: true), swizzle.components.count > 1,
                var lhsElemType = lhs.inferredType
            {
                if case .reference(_, _, let elem, _) = lhsElemType.kind { lhsElemType = elem }
                let isPtr: Bool = if let rt = swizzle.root.inferredType, case .pointer = rt.kind { true } else { false }
                body += isPtr ? "{ auto __wgslSwizzleTarget = (" : "{ auto __wgslSwizzleTarget = &("
                emitExpression(swizzle.root)
                body += "); "
                emitType(lhsElemType)
                body += " __wgslSwizzleRhs = "
                emitTypedExpression(lhsElemType, rhs)
                for (i, c) in swizzle.components.enumerated() {
                    body += "; (*__wgslSwizzleTarget).\(Self.swizzleComponentName(c)) = __wgslSwizzleRhs[\(i)]"
                }
                body += "; }"
                return
            }

            if let assignType = lhs.inferredType, case .reference(let space, _, let elem, _) = assignType.kind {
                let packedVec3Target = Self.isPackedVec3ElementTarget(lhs, elementType: elem)
                if shaderModule.usesBufferView && (space == .storage || space == .workgroup)
                    && (Self.typeHasPadding(elem) || packedVec3Target)
                {
                    body += "{ auto __wgslAssignDst = &("
                    emitExpression(lhs)
                    body += "); auto __wgslAssignSrc = ("
                    emitTypedExpression(elem, rhs)
                    body += "); "
                    emitPaddingSafeAssign(
                        dstPath: "(*__wgslAssignDst)",
                        srcPath: "__wgslAssignSrc",
                        type: elem,
                        isPackedVec3Element: packedVec3Target
                    )
                    body += "}"
                    return
                }
                emitExpression(lhs)
                body += " = "
                emitTypedExpression(elem, rhs)
                return
            }

            emitExpression(lhs)
            body += " = "
            emitExpression(rhs)

        case .call(let callExpr):
            emitTypedExpression(callExpr.inferredType, callExpr)

        case .compoundAssignment(let lhs, let rhs, let op):
            var rawLhs = lhs
            while case .identity(let e) = rawLhs.kind { rawLhs = e }
            let directBase: ASTExpression? = if case .fieldAccess(let b, _, _) = rawLhs.kind { b } else { nil }
            if let swizzle = Self.resolveVectorSwizzle(lhs, unwrapUnpackCall: true),
                swizzle.components.count > 1 || directBase !== swizzle.root,
                var leftElemType = lhs.inferredType,
                var rhsType = rhs.inferredType
            {
                if case .reference(_, _, let elem, _) = leftElemType.kind { leftElemType = elem }
                if case .reference(_, _, let elem, _) = rhsType.kind { rhsType = elem }
                let isPtr: Bool = if let rt = swizzle.root.inferredType, case .pointer = rt.kind { true } else { false }

                body += isPtr ? "{ auto __wgslSwizzleTarget = (" : "{ auto __wgslSwizzleTarget = &("
                emitExpression(swizzle.root)
                body += "); "
                emitType(leftElemType)
                body += " __wgslSwizzleLhs = "
                if swizzle.components.count == 1 {
                    body += "(*__wgslSwizzleTarget).\(Self.swizzleComponentName(swizzle.components[0]))"
                } else {
                    emitType(leftElemType)
                    body += "("
                    for (i, c) in swizzle.components.enumerated() {
                        if i > 0 { body += ", " }
                        body += "(*__wgslSwizzleTarget).\(Self.swizzleComponentName(c))"
                    }
                    body += ")"
                }
                body += "; "
                emitType(rhsType)
                body += " __wgslSwizzleRhs = "
                emitTypedExpression(rhsType, rhs)
                body += "; "
                emitType(leftElemType)
                body += " __wgslSwizzleRes = "
                serializeSwizzleBinaryOperation(lhsType: leftElemType, op: op, rhsType: rhsType)
                if swizzle.components.count == 1 {
                    body += "; (*__wgslSwizzleTarget).\(Self.swizzleComponentName(swizzle.components[0])) = __wgslSwizzleRes"
                } else {
                    for (i, c) in swizzle.components.enumerated() {
                        body += "; (*__wgslSwizzleTarget).\(Self.swizzleComponentName(c)) = __wgslSwizzleRes[\(i)]"
                    }
                }
                body += "; }"
                return
            }

            var serialized = false
            var needsPack = false
            var leftExpr = lhs
            if case .identity(let e) = leftExpr.kind { leftExpr = e }
            if case .call(let callData) = leftExpr.kind,
                case .identifier(let ident) = callData.target.kind,
                ident.id == "__unpack"
            {
                serialized = true
                let rawExpr = callData.arguments[0]
                emitExpression(rawExpr)
                var rawType = rawExpr.inferredType
                if let t = rawType, case .reference(_, _, let elem, _) = t.kind { rawType = elem }
                if let t = rawType, case .matrix(_, _, let rows) = t.kind { needsPack = rows == 3 }
            }
            if !serialized {
                emitExpression(lhs)
            }
            body += " = "
            if needsPack { body += "__pack(" }
            serializeBinaryExpression(lhs, op, rhs)
            if needsPack { body += ")" }

        case .compound(let data):
            emitCompound(data)

        case .constAssert:
            break

        case .decrementIncrement(let expr, let op):
            let wraps = Self.isSignedIntegerArithmeticType(expr.inferredType)
            emitExpression(expr)
            switch op {
            case .increment: body += wraps ? " += 1u" : "++"
            case .decrement: body += wraps ? " -= 1u" : "--"
            }

        case .discard:
            #if arch(x86_64)
            body += "__asm volatile(\"\"); discard_fragment()"
            #else
            body += "discard_fragment();"
            #endif

        case .if(let test, let trueBody, let falseBody, _):
            body += "if ("
            emitExpression(test)
            body += ") "
            emitCompound(trueBody)
            if let falseBody {
                body += " else "
                emitStatement(falseBody)
            }

        case .phonyAssignment(let rhs):
            body += "(void)("
            emitExpression(rhs)
            body += ")"

        case .return(let expr):
            if deviceState.applySampleMask && currentFunction?.stage == .fragment && currentFunction?.returnType == nil {
                body += "return __wgslSampleMaskFragmentOutput { __DynamicOffsets[2] }"
                return
            }

            let fragDepthIdent = returnIdentifierForFunction(builtin: .fragDepth, fn: currentFunction)
            let sampleMaskIdent = returnIdentifierForFunction(builtin: .sampleMask, fn: currentFunction)
            var injectedSampleMaskStructName: String? = nil
            if sampleMaskIdent == nil && deviceState.applySampleMask && currentFunction?.stage == .fragment,
                let retType = currentFunction?.returnType?.inferredType,
                case .structure(let s, _) = retType.kind
            {
                injectedSampleMaskStructName = s.name.id
            }

            if let fd = fragDepthIdent {
                body += "\(fd.structName) __wgslFragmentReturnResult = "
            } else if let sm = sampleMaskIdent {
                body += "\(sm.structName) __wgslFragmentReturnResult = "
            } else if let name = injectedSampleMaskStructName {
                body += "\(name) __wgslFragmentReturnResult = "
            } else {
                body += "return"
            }

            if let expr {
                body += " "
                emitExpression(expr)
            }

            if let fd = fragDepthIdent {
                body +=
                    ";\n__wgslFragmentReturnResult.\(fd.memberName) = clamp(__wgslFragmentReturnResult.\(fd.memberName), as_type<float>(__DynamicOffsets[0]), as_type<float>(__DynamicOffsets[1]));\n"
            }
            if let sm = sampleMaskIdent {
                body +=
                    ";\n__wgslFragmentReturnResult.\(sm.memberName) = (__wgslFragmentReturnResult.\(sm.memberName) & __DynamicOffsets[2]);\n"
            } else if injectedSampleMaskStructName != nil {
                body += ";\n__wgslFragmentReturnResult.__wgslSampleMask = __DynamicOffsets[2];\n"
            }
            if fragDepthIdent != nil || sampleMaskIdent != nil || injectedSampleMaskStructName != nil {
                body += "return __wgslFragmentReturnResult"
            }

        case .for(let data):
            body += "for ("
            if let initStmt = data.initializer { emitStatement(initStmt) }
            body += ";"
            if let test = data.test {
                body += " "
                emitExpression(test)
            }
            body += ";"
            if let update = data.update {
                body += " "
                emitStatement(update)
            }
            if data.isInternallyGenerated {
                body += ")"
            } else {
                body += ") { "
                writeLoopForwardProgressCheck()
                body += " "
            }
            emitCompound(data.body)
            if !data.isInternallyGenerated {
                body += "}"
            }

        case .loop(let data):
            body += "while (true) { "
            writeLoopForwardProgressCheck()
            body += " \n"
            if data.containsSwitch {
                body += "bool __continuing = false;\n\(indent)"
            }
            let savedCont = continuing
            continuing = data.continuing
            defer { continuing = savedCont }
            indentLevel &+= 1
            emitStatements(data.body)
            if let cont = data.continuing {
                body.appendIndent(indentLevel)
                emitContinuing(cont)
            }
            indentLevel &-= 1
            body.appendIndent(indentLevel)
            body.appendByte(0x7D) // '}'

        case .while(_, let test, let bodyData):
            body += "while ("
            emitExpression(test)
            body += ") { "
            writeLoopForwardProgressCheck()
            body += " "
            emitCompound(bodyData)
            body += "}"

        case .switch(let data):
            body += "switch ("
            emitExpression(data.value)
            body += ") {"
            for clause in data.clauses {
                emitSwitchClause(clause, isDefault: false)
            }
            emitSwitchClause(data.defaultClause, isDefault: true)
            body += "\n"
            body.appendIndent(indentLevel)
            body.appendByte(0x7D) // '}'
            if data.isInsideLoop, let cont = continuing {
                body += "\n\(indent)if (__continuing) {"
                indentLevel &+= 1
                emitContinuing(cont)
                indentLevel &-= 1
                body += "\n\(indent)}"
            } else if data.isNestedInsideLoop {
                body += "\n\(indent)if (__continuing) {"
                indentLevel &+= 1
                body += "\n\(indent)break;"
                indentLevel &-= 1
                body += "\n\(indent)}"
            }

        case .break:
            body += "break"

        case .continue(let isFromSwitchToContinuing):
            if isFromSwitchToContinuing {
                body += "__continuing = true;\n\(indent)break"
                return
            }
            if let cont = continuing {
                emitContinuing(cont)
                body += indent
            }
            body += "continue"

        case .variable(let v):
            emitVariable(v)
        }
    }

    private mutating func emitSwitchClause(_ clause: ASTSwitchClause, isDefault: Bool) {
        for sel in clause.selectors {
            body += "\n"
            body.appendIndent(indentLevel)
            body += "case "
            emitExpression(sel)
            body.appendByte(0x3A) // ':'
        }
        if isDefault {
            body += "\n"
            body.appendIndent(indentLevel)
            body += "default:"
        }
        if deviceState.shaderValidationEnabled {
            body += "\n{ \(declareOpaqueScope)\n"
        } else {
            body.appendByte(0x20)
        }
        emitCompound(clause.body)
        indentLevel &+= 1
        if deviceState.shaderValidationEnabled {
            body += "\n"
            body.appendIndent(indentLevel)
            body += "\n}\nbreak;"
        } else {
            body += "\n"
            body.appendIndent(indentLevel)
            body += "break;"
        }
        indentLevel &-= 1
    }

    private mutating func emitContinuing(_ cont: ASTContinuing) {
        let savedCont = continuing
        continuing = nil
        defer { continuing = savedCont }

        body += "{\n"
        indentLevel &+= 1
        emitStatements(cont.body)
        if let breakIf = cont.breakIf {
            body.appendIndent(indentLevel)
            body += "if ("
            emitExpression(breakIf)
            body += ")\n"
            indentLevel &+= 1
            body.appendIndent(indentLevel)
            body += "break;\n"
            indentLevel &-= 1
        }
        indentLevel &-= 1
        body.appendIndent(indentLevel)
        body += "}\n"
    }

    // MARK: - Expressions

    private mutating func emitExpression(_ expr: ASTExpression) {
        emitTypedExpression(expr.inferredType, expr)
    }

    private mutating func outlineConstant(_ type: WGSLType?, _ expr: ASTExpression) -> Bool {
        guard let cv = expr.constantValue, case .array = cv, let type else { return false }
        let id = constID
        constID &+= 1
        swap(&body, &constants)
        body += "const constant "
        emitType(type)
        body += " __wgslConst"
        body.appendUInt(UInt64(id))
        body += " = "
        serializeConstant(type, cv)
        body += ";\n"
        swap(&body, &constants)
        body += "__wgslConst"
        body.appendUInt(UInt64(id))
        return true
    }

    private mutating func emitTypedExpression(_ type: WGSLType?, _ expr: ASTExpression) {
        if let cv = expr.constantValue, let type {
            if case .array = cv {
                _ = outlineConstant(type, expr)
                return
            }
            serializeConstant(type, cv)
            return
        }

        switch expr.kind {
        case .call(let data):
            emitCall(type, expr, data)
        case .identity(let inner):
            emitTypedExpression(type, inner)
        case .boolLiteral(let v):
            body += v ? "true" : "false"
        case .abstractIntegerLiteral(let v):
            if expr.inferredType?.isPrimitive(.u32) == true {
                body.appendInt(v)
                body.appendByte(0x75) // 'u'
            } else {
                serializeSignedInteger(v)
            }
        case .signed32Literal(let v):
            serializeSignedInteger(Int64(v))
        case .unsigned32Literal(let v):
            body.appendUInt(UInt64(v))
            body.appendByte(0x75) // 'u'
        case .abstractFloatLiteral(let v):
            body.appendFloatWithTrailingPoint(v)
        case .float32Literal(let v):
            body.appendFloatWithTrailingPoint(Double(v))
        case .float16Literal(let v):
            body.appendFloatWithTrailingPoint(Double(v))
        case .identifier(let ident):
            if !constantValues.isEmpty, let cv = constantValues[ident.id], let t = expr.inferredType {
                body.appendByte(0x28) // '('
                serializeConstant(t, cv)
                body.appendByte(0x29) // ')'
                return
            }
            body += ident.id
        case .binary(let l, let r, let op):
            serializeBinaryExpression(l, op, r)
        case .unary(let inner, let op):
            emitUnary(expr, inner: inner, op: op)
        case .fieldAccess(let base, let fieldName, _):
            emitFieldAccess(expr, base: base, fieldName: fieldName)
        case .indexAccess(let base, let index):
            emitIndexAccess(expr, base: base, index: index)
        case .pointerDereference(let target):
            body += "(*"
            emitExpression(target)
            body.appendByte(0x29) // ')'
        case .arrayType, .elaboratedType, .referenceType:
            preconditionFailure("Unexpected type expression in Metal expression emission")
        }
    }

    private mutating func emitUnary(_ unary: ASTExpression, inner: ASTExpression, op: ASTUnaryOperation) {
        if op == .negate && Self.isSignedIntegerArithmeticType(unary.inferredType) {
            helpers.emitNegateInt(into: &output)
            body += "__wgslNegateInt("
            emitExpression(inner)
            body += ")"
            return
        }
        if op == .addressOf && shaderModule.usesBufferView,
            let t = unary.inferredType,
            case .pointer(let space, _, let elem) = t.kind,
            Self.isBufferViewAddressSpace(space)
        {
            let isAtomic: Bool = if case .atomic = elem.kind { true } else { false }
            if !isAtomic {
                body += "reinterpret_cast<"
                emitType(t)
                body += ">(&("
                emitExpression(inner)
                body += "))"
                return
            }
        }
        body += "("
        switch op {
        case .complement: body += "~"
        case .negate: body += "-"
        case .not: body += "!"
        case .addressOf: body += "&"
        case .dereference: body += "*"
        }
        emitExpression(inner)
        body += ")"
    }

    @inline(__always)
    private mutating func binaryHelperName(lhsType: WGSLType?, op: ASTBinaryOperation, rhsType: WGSLType?) -> String? {
        if op == .divide || op == .modulo, var rt = rhsType {
            if case .reference(_, _, let elem, _) = rt.kind { rt = elem }
            if case .vector(let elem, _) = rt.kind { rt = elem }
            if satisfies(rt, .integer) {
                return op == .divide ? "__wgslDiv" : "__wgslMod"
            } else if op == .modulo {
                return "fmod"
            }
        }
        if Self.isSignedIntegerArithmeticType(lhsType) && Self.isSignedIntegerArithmeticType(rhsType) {
            switch op {
            case .add:
                helpers.emitAddInt(into: &output)
                return "__wgslAddInt"
            case .subtract:
                helpers.emitSubInt(into: &output)
                return "__wgslSubInt"
            case .multiply:
                helpers.emitMulInt(into: &output)
                return "__wgslMulInt"
            default:
                break
            }
        }
        return nil
    }

    private mutating func serializeSwizzleBinaryOperation(lhsType: WGSLType?, op: ASTBinaryOperation, rhsType: WGSLType?) {
        if let helperFn = binaryHelperName(lhsType: lhsType, op: op, rhsType: rhsType) {
            body += helperFn
            body += "(__wgslSwizzleLhs, __wgslSwizzleRhs)"
            return
        }
        body += "(__wgslSwizzleLhs "
        body += op.operatorName
        body += " __wgslSwizzleRhs)"
    }

    private mutating func serializeBinaryExpression(_ lhs: ASTExpression, _ op: ASTBinaryOperation, _ rhs: ASTExpression) {
        if let helperFn = binaryHelperName(lhsType: lhs.inferredType, op: op, rhsType: rhs.inferredType) {
            body += helperFn
            body.appendByte(0x28) // '('
            emitExpression(lhs)
            body += ", "
            emitExpression(rhs)
            body.appendByte(0x29) // ')'
            return
        }
        body.appendByte(0x28) // '('
        emitExpression(lhs)
        body.appendByte(0x20)
        body += op.operatorName
        body.appendByte(0x20)
        emitExpression(rhs)
        body.appendByte(0x29) // ')'
    }

    private mutating func emitFieldAccess(_ access: ASTExpression, base: ASTExpression, fieldName: ASTIdentifier) {
        var baseType = base.inferredType
        if let bt = baseType {
            if case .reference(_, _, let elem, _) = bt.kind {
                baseType = elem
            } else if case .pointer(_, _, let elem) = bt.kind {
                baseType = elem
            }
        }
        if let bt = baseType, case .vector = bt.kind {
            // Fast path for non-nested single swizzle (zero array allocation)
            var isNested = false
            switch base.kind {
            case .fieldAccess, .identity: isNested = true
            case .call(let d):
                if case .identifier(let id) = d.target.kind, id.id == "__unpack" { isNested = true }
            default: break
            }
            if !isNested {
                emitExpression(base)
                if let rbt = base.inferredType, case .pointer = rbt.kind {
                    body += "->"
                } else {
                    body.appendByte(0x2E) // '.'
                }
                for byte in fieldName.id.utf8 {
                    switch byte {
                    case 0x78, 0x72: body.appendByte(0x78) // x
                    case 0x79, 0x67: body.appendByte(0x79) // y
                    case 0x7A, 0x62: body.appendByte(0x7A) // z
                    case 0x77, 0x61: body.appendByte(0x77) // w
                    default: body.appendByte(byte)
                    }
                }
                return
            }
            if let swizzle = Self.resolveVectorSwizzle(access, unwrapUnpackCall: false) {
                emitExpression(swizzle.root)
                if let rbt = swizzle.root.inferredType, case .pointer = rbt.kind {
                    body += "->"
                } else {
                    body.appendByte(0x2E) // '.'
                }
                for c in swizzle.components {
                    body += Self.swizzleComponentName(c)
                }
                return
            }
        }
        emitExpression(base)
        if let rbt = base.inferredType, case .pointer = rbt.kind {
            body += "->"
        } else {
            body.appendByte(0x2E) // '.'
        }
        body += fieldName.id
    }

    private mutating func emitIndexAccess(_ access: ASTExpression, base: ASTExpression, index: ASTExpression) {
        if let swizzle = Self.resolveVectorSwizzle(base, unwrapUnpackCall: true) {
            let isPtr: Bool = if let rt = swizzle.root.inferredType, case .pointer = rt.kind { true } else { false }
            if isPtr { body += "(*(" }
            emitExpression(swizzle.root)
            if isPtr { body += "))" }
            body += "[array<unsigned, \(swizzle.components.count)>{ "
            for (i, c) in swizzle.components.enumerated() {
                if i > 0 { body += ", " }
                body += "\(c)u"
            }
            body += " }["
            emitExpression(index)
            body += "]]"
            return
        }

        guard let baseType = base.inferredType else {
            emitExpression(base)
            body += "["
            emitExpression(index)
            body += "]"
            return
        }
        let isPointer: Bool = if case .pointer = baseType.kind { true } else { false }
        var isPackedMatrix = false
        var needsAliasRef = false

        func isBufferViewExpr(_ expr: ASTExpression) -> Bool {
            var cur = expr
            while true {
                switch cur.kind {
                case .identity(let e): cur = e
                case .unary(let e, _): cur = e
                case .pointerDereference(let t): cur = t
                case .fieldAccess(let b, _, _): cur = b
                case .indexAccess(let b, _): cur = b
                default:
                    if case .call(let data) = cur.kind { return data.isBufferViewCall }
                    if let t = cur.inferredType, case .pointer(.workgroup, _, let elem) = t.kind {
                        return elem.containsRuntimeArray
                    }
                    return false
                }
            }
        }

        let fromBV = shaderModule.usesBufferView && isBufferViewExpr(base)
        let isPackedWorkgroup = shaderModule.usesBufferView || fromBV
        var packedElement: WGSLType? = nil
        var rawBaseElement = baseType
        if case .reference(let space, _, let elem, _) = baseType.kind {
            rawBaseElement = elem
            if space == .storage || space == .uniform || space == .immediate
                || (space == .workgroup && isPackedWorkgroup && elem.isHostShareable)
            {
                packedElement = elem
            }
        } else if case .pointer(let space, _, let elem) = baseType.kind {
            rawBaseElement = elem
            if space == .storage || space == .uniform || space == .immediate
                || (space == .workgroup && isPackedWorkgroup && elem.isHostShareable)
            {
                packedElement = elem
            }
        }
        if let pe = packedElement, case .matrix(_, _, let rows) = pe.kind {
            isPackedMatrix = rows == 3
        }
        if shaderModule.usesBufferView, case .array = rawBaseElement.kind,
            let accType = access.inferredType, case .reference(let space, _, let elem, _) = accType.kind,
            Self.isBufferViewAddressSpace(space)
        {
            let isAtomic: Bool = if case .atomic = elem.kind { true } else { false }
            if !isAtomic { needsAliasRef = true }
        }

        let bvBinding =
            shaderModule.usesBufferView && !shaderModule.boundBufferViewsForIndexAccess.isEmpty
            ? shaderModule.boundBufferViewsForIndexAccess[ObjectIdentifier(access)]
            : nil
        var activeBoundBV: ObjectIdentifier? = nil
        if let bvBinding {
            let bvID = ObjectIdentifier(bvBinding.bufferViewCall)
            if activeBufferViewBounds[bvID] == nil {
                let bvName = "__wgslBV\(bufferViewBindingCounter)"
                bufferViewBindingCounter += 1
                body += "(*({ __wgsl_bv_bounds \(bvName) = "
                emitExpression(bvBinding.boundsExpr)
                body += "; &("
                activeBufferViewBounds[bvID] = bvName
                activeBoundBV = bvID
            }
        }

        if needsAliasRef { body += "__wgslAliasRef(" }
        if isPointer { body += "(*(" }
        emitExpression(base)
        if isPointer { body += "))" }
        if isPackedMatrix { body += ".columns" }
        body += "["
        emitExpression(index)
        body += "]"
        if needsAliasRef { body += ")" }

        if let activeBoundBV {
            activeBufferViewBounds.removeValue(forKey: activeBoundBV)
            body += "); }))"
        }
    }

    // MARK: - Call Expressions & Builtins

    private static func isArrayTexture(_ type: WGSLType?) -> Bool {
        guard let type else { return false }
        switch type.kind {
        case .texture(let k, _): return k == .texture2dArray || k == .textureCubeArray
        case .textureStorage(let k, _, _): return k == .textureStorage2dArray
        case .textureDepth(let k): return k == .textureDepth2dArray || k == .textureDepthCubeArray
        default: return false
        }
    }

    private mutating func emitArrayIndexArgument(_ arg: ASTExpression) {
        if arg.inferredType?.isPrimitive(.u32) == true {
            emitExpression(arg)
            return
        }
        body += "max("
        emitExpression(arg)
        body += ", 0)"
    }

    private mutating func emitArguments(_ args: [ASTExpression], startOffset: Int = 0, arrayIndexOffset: Int = -1) {
        body += "("
        for i in startOffset..<args.count {
            if i != startOffset { body += ", " }
            if i == arrayIndexOffset {
                emitArrayIndexArgument(args[i])
            } else {
                emitExpression(args[i])
            }
        }
        body += ")"
    }

    private mutating func emitCall(_ type: WGSLType?, _ callExpr: ASTExpression, _ callData: ASTCallExpressionData) {
        if shaderModule.usesBufferView && !shaderModule.bufferViewBoundsSizeExprs.isEmpty,
            let boundBV = shaderModule.bufferViewBoundsSizeExprs[ObjectIdentifier(callExpr)],
            let bvName = activeBufferViewBounds[ObjectIdentifier(boundBV)]
        {
            body += "\(bvName).size"
            return
        }

        if case .elaboratedType(let base, _) = callData.target.kind {
            if base.id == "bitcast" {
                guard let targetType = callData.target.inferredType else { return }
                body += "as_type<"
                emitType(targetType)
                body += ">("
                emitExpression(callData.arguments[0])
                body.appendByte(0x29)
                return
            }
            if callData.isBufferViewCall {
                guard let callType = callExpr.inferredType, case .pointer(let space, let access, let elem) = callType.kind else {
                    preconditionFailure()
                }
                let spaceStr = Self.serializeAddressSpace(space)
                let constQual = access == .read ? "const " : ""
                body += "reinterpret_cast<\(constQual)\(spaceStr) __wgsl_may_alias<"
                emitType(elem, forcePack: true)
                body += ">*>(reinterpret_cast<\(constQual)\(spaceStr) uint8_t*>("
                emitExpression(callData.arguments[0])
                body += ") + ("
                if let bvName = activeBufferViewBounds[ObjectIdentifier(callExpr)] {
                    body += "\(bvName).offset"
                } else if let offsetExpr = callData.arguments.last {
                    emitExpression(offsetExpr)
                }
                body += "))"
                return
            }
        }

        if callData.isConstructor, let ctorType = type {
            let isArrayCtor: Bool = if case .array = ctorType.kind { true } else { false }
            let isStructCtor: Bool =
                if !isArrayCtor, let tt = callData.target.inferredType, case .structure = tt.kind { true } else { false }
            if isArrayCtor || isStructCtor {
                emitType(ctorType)
                body += "({\n"
                let elemType: WGSLType? = if isArrayCtor, case .array(let e, _) = ctorType.kind { e } else { nil }
                indentLevel &+= 1
                for arg in callData.arguments {
                    body.appendIndent(indentLevel)
                    if isStructCtor {
                        emitExpression(arg)
                    } else {
                        emitTypedExpression(elemType, arg)
                    }
                    body += ",\n"
                }
                indentLevel &-= 1
                body.appendIndent(indentLevel)
                body += "})"
                return
            }
        }

        if case .identifier(let targetIdent) = callData.target.kind {
            let name = targetIdent.id
            if emitSpecialBuiltin(name: name, callExpr: callExpr, callData: callData) {
                return
            }

            if callData.isConstructor {
                guard let ctorType = type else { return }
                if callData.isFloatToIntConversion(resultType: ctorType) {
                    body += "__wgslFtoi<"
                    emitType(ctorType)
                    body.appendByte(0x3E) // '>'
                } else {
                    emitType(ctorType)
                }
                emitArguments(callData.arguments)
                return
            }

            if let mapped = mapBuiltinName(name: name, callData: callData) {
                body += mapped
                emitArguments(callData.arguments)
                return
            }

            if !callData.arguments.isEmpty && name.utf8.first == 0x5F {
                if name == "__pack" {
                    usePackingHelper(isPack: true, type: callData.arguments[0].inferredType)
                } else if name == "__unpack" {
                    usePackingHelper(isPack: false, type: callData.arguments[0].inferredType)
                }
            }

            if shaderModule.usesBufferView && !shaderModule.boundBufferViewsForCall.isEmpty,
                let bindings = shaderModule.boundBufferViewsForCall[ObjectIdentifier(callExpr)], !bindings.isEmpty
            {
                var maxArgIndex: UInt32 = 0
                for b in bindings { maxArgIndex = max(maxArgIndex, b.argumentIndex) }
                var newlyBound: [ASTExpression] = []
                var boundArgNames = Array(repeating: "", count: Int(maxArgIndex) + 1)
                body += "({ "
                for i in 0...Int(maxArgIndex) where i < callData.arguments.count {
                    if let argBinding = bindings.first(where: { Int($0.argumentIndex) == i }) {
                        let bvID = ObjectIdentifier(argBinding.bufferViewCall)
                        if activeBufferViewBounds[bvID] == nil {
                            let bvName = "__wgslBV\(bufferViewBindingCounter)"
                            bufferViewBindingCounter += 1
                            body += "__wgsl_bv_bounds \(bvName) = "
                            emitExpression(argBinding.boundsExpr)
                            body += "; "
                            activeBufferViewBounds[bvID] = bvName
                            newlyBound.append(argBinding.bufferViewCall)
                        }
                    } else if i < Int(maxArgIndex) {
                        let argName = "__wgslArg\(bufferViewBindingCounter)"
                        bufferViewBindingCounter += 1
                        body += "auto \(argName) = "
                        emitExpression(callData.arguments[i])
                        body += "; "
                        boundArgNames[i] = argName
                    }
                }
                body += "\(name)("
                for (i, arg) in callData.arguments.enumerated() {
                    if i > 0 { body += ", " }
                    if i < boundArgNames.count && !boundArgNames[i].isEmpty {
                        body += boundArgNames[i]
                    } else {
                        emitExpression(arg)
                    }
                }
                body += "); })"
                for bv in newlyBound {
                    activeBufferViewBounds.removeValue(forKey: ObjectIdentifier(bv))
                }
                return
            }

            body += name
            emitArguments(callData.arguments)
            return
        }

        guard let ctorType = type else { return }
        if callData.isFloatToIntConversion(resultType: ctorType) {
            body += "__wgslFtoi<"
            emitType(ctorType)
            body += ">"
        } else {
            emitType(ctorType)
        }
        emitArguments(callData.arguments)
    }

    private mutating func emitSpecialBuiltin(name: String, callExpr: ASTExpression, callData: ASTCallExpressionData) -> Bool {
        guard let first = name.utf8.first else { return false }
        // Fast reject builtins/constructors/user calls whose first byte cannot match any special builtin.
        switch first {
        case 0x5F, 0x61, 0x64, 0x6C, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x77:
            break
        default:
            return false
        }
        let args = callData.arguments
        switch name {
        case "__dynamicOffset":
            guard let targetType = callData.target.inferredType, case .pointer(let space, _, _) = targetType.kind else {
                preconditionFailure()
            }
            let spaceStr = Self.serializeAddressSpace(space)
            body += "(*("
            emitType(targetType)
            body += ")(((\(spaceStr) uint8_t*)&("
            emitExpression(args[0])
            body += ")) + __DynamicOffsets["
            emitExpression(args[1])
            body += "]))"
            return true

        case "atomicLoad":
            if deviceState.appleGPUFamily >= 9 { body += "({ volatile auto __wgslAtomicLoadResult = " }
            emitAtomic("atomic_load_explicit", args)
            if deviceState.appleGPUFamily >= 9 { body += "; __wgslAtomicLoadResult; })" }
            return true
        case "atomicStore":
            emitAtomic("atomic_store_explicit", args)
            return true
        case "atomicAdd":
            emitAtomic("atomic_fetch_add_explicit", args)
            return true
        case "atomicSub":
            emitAtomic("atomic_fetch_sub_explicit", args)
            return true
        case "atomicMax":
            emitAtomic("atomic_fetch_max_explicit", args)
            return true
        case "atomicMin":
            emitAtomic("atomic_fetch_min_explicit", args)
            return true
        case "atomicAnd":
            emitAtomic("atomic_fetch_and_explicit", args)
            return true
        case "atomicOr":
            emitAtomic("atomic_fetch_or_explicit", args)
            return true
        case "atomicXor":
            emitAtomic("atomic_fetch_xor_explicit", args)
            return true
        case "atomicExchange":
            emitAtomic("atomic_exchange_explicit", args)
            return true

        case "storageBarrier":
            body += "threadgroup_barrier(mem_flags::mem_device)"
            return true
        case "textureBarrier":
            body += "threadgroup_barrier(mem_flags::mem_texture)"
            return true
        case "workgroupBarrier":
            body += "threadgroup_barrier(mem_flags::mem_threadgroup)"
            return true
        case "workgroupUniformLoad":
            body += "__workgroup_uniform_load("
            emitExpression(args[0])
            body += ")"
            return true

        case "subgroupBallot":
            body += "uint4(as_type<uint2>((uint64_t)(simd_vote::vote_t)simd_ballot("
            emitExpression(args[0])
            body += ")), 0u, 0u)"
            return true
        case "quadSwapDiagonal":
            emitQuadSwap(args[0], mask: 3)
            return true
        case "quadSwapX":
            emitQuadSwap(args[0], mask: 1)
            return true
        case "quadSwapY":
            emitQuadSwap(args[0], mask: 2)
            return true

        case "degrees":
            guard let resultType = callExpr.inferredType else { return true }
            body += "static_cast<"
            emitType(resultType)
            body += ">("
            emitExpression(args[0])
            body += " * \(180.0 / Double.pi))"
            return true
        case "radians":
            guard let resultType = callExpr.inferredType else { return true }
            body += "static_cast<"
            emitType(resultType)
            body += ">("
            emitExpression(args[0])
            body += " * \(Double.pi / 180.0))"
            return true
        case "distance":
            if let argType = args[0].inferredType, case .primitive = argType.kind {
                body += "abs("
                emitExpression(args[0])
                body += " - "
                emitExpression(args[1])
                body += ")"
            } else {
                emitExpression(callData.target)
                emitArguments(args)
            }
            return true
        case "length":
            if let argType = args[0].inferredType, case .vector = argType.kind {
                body += "length"
            } else {
                body += "abs"
            }
            emitArguments(args)
            return true

        case "pack2x16float":
            body += "as_type<uint>(half2("
            emitExpression(args[0])
            body += "))"
            return true
        case "unpack2x16float":
            body += "float2(as_type<half2>("
            emitExpression(args[0])
            body += "))"
            return true
        case "pack4xI8":
            body += "as_type<uint>(char4("
            emitExpression(args[0])
            body += "))"
            return true
        case "pack4xI8Clamp":
            body += "as_type<uint>(char4(clamp("
            emitExpression(args[0])
            body += ", -128, 127)))"
            return true
        case "unpack4xI8":
            body += "int4(as_type<char4>("
            emitExpression(args[0])
            body += "))"
            return true
        case "pack4xU8":
            body += "as_type<uint>(uchar4("
            emitExpression(args[0])
            body += "))"
            return true
        case "pack4xU8Clamp":
            body += "as_type<uint>(uchar4(min("
            emitExpression(args[0])
            body += ", 255)))"
            return true
        case "unpack4xU8":
            body += "uint4(as_type<uchar4>("
            emitExpression(args[0])
            body += "))"
            return true
        case "quantizeToF16":
            let suffix: String = if let argType = args[0].inferredType, case .vector(_, let sz) = argType.kind { "\(sz)" } else { "" }
            body += "float\(suffix)(half\(suffix)("
            emitExpression(args[0])
            body += "))"
            return true

        case "textureDimensions":
            emitTextureDimensions(callExpr, args)
            return true
        case "textureGather":
            emitTextureGather(args)
            return true
        case "textureGatherCompare":
            emitExpression(args[0])
            body += ".gather_compare"
            emitArguments(args, startOffset: 1, arrayIndexOffset: Self.isArrayTexture(args[0].inferredType) ? 3 : -1)
            return true
        case "textureLoad":
            emitTextureLoad(args)
            return true
        case "textureNumLayers":
            emitExpression(args[0])
            body += ".get_array_size()"
            return true
        case "textureNumLevels":
            emitExpression(args[0])
            body += ".get_num_mip_levels()"
            return true
        case "textureNumSamples":
            emitExpression(args[0])
            body += ".get_num_samples()"
            return true
        case "textureSample":
            emitExpression(args[0])
            body += ".sample"
            emitArguments(args, startOffset: 1, arrayIndexOffset: Self.isArrayTexture(args[0].inferredType) ? 3 : -1)
            return true
        case "textureSampleBias":
            emitTextureSampleBias(args)
            return true
        case "textureSampleCompare":
            emitExpression(args[0])
            body += ".sample_compare"
            emitArguments(args, startOffset: 1, arrayIndexOffset: Self.isArrayTexture(args[0].inferredType) ? 3 : -1)
            return true
        case "textureSampleCompareLevel":
            emitTextureSampleCompareLevel(args)
            return true
        case "textureSampleGrad":
            emitTextureSampleGrad(args)
            return true
        case "textureSampleLevel":
            emitTextureSampleLevel(args)
            return true
        case "textureStore":
            emitTextureStore(args)
            return true

        default:
            return false
        }
    }

    private mutating func emitAtomic(_ metalName: String, _ args: [ASTExpression]) {
        body += "\(metalName)("
        for (i, arg) in args.enumerated() {
            if i > 0 { body += ", " }
            emitExpression(arg)
        }
        body += ", memory_order_relaxed)"
    }

    private mutating func emitQuadSwap(_ arg: ASTExpression, mask: Int) {
        body += "quad_shuffle_xor("
        emitExpression(arg)
        body += ", \(mask))"
    }

    private mutating func emitTextureDimProp(_ prop: String, _ args: [ASTExpression], hasVecSize: Bool) {
        emitExpression(args[0])
        body += ".get_"
        body += prop
        body.appendByte(0x28) // '('
        if hasVecSize && args.count > 1 {
            body += "min("
            emitExpression(args[0])
            body += ".get_num_mip_levels() - 1, uint("
            emitExpression(args[1])
            body += "))"
        }
        body.appendByte(0x29) // ')'
    }

    private mutating func emitTextureDimensions(_ callExpr: ASTExpression, _ args: [ASTExpression]) {
        guard let callType = callExpr.inferredType, case .vector(_, let sz) = callType.kind else {
            emitTextureDimProp("width", args, hasVecSize: false)
            return
        }
        body += "uint"
        body.appendUInt(UInt64(sz))
        body.appendByte(0x28) // '('
        emitTextureDimProp("width", args, hasVecSize: true)
        body += ", "
        emitTextureDimProp("height", args, hasVecSize: true)
        if sz > 2 {
            body += ", "
            emitTextureDimProp("depth", args, hasVecSize: true)
        }
        body.appendByte(0x29) // ')'
    }

    private mutating func emitTextureGather(_ args: [ASTExpression]) {
        var offset = 0
        var component: String? = nil
        var hasOffset = true
        if let firstType = args[0].inferredType, case .primitive = firstType.kind {
            offset = 1
            if let compVal = args[0].constantValue {
                switch compVal.integerValue {
                case 0: component = "x"
                case 1: component = "y"
                case 2: component = "z"
                case 3: component = "w"
                default: preconditionFailure()
                }
            }
            if let texType = args[1].inferredType, case .texture(let kind, _) = texType.kind,
                kind == .texture2d || kind == .texture2dArray
            {
                if let lastType = args.last?.inferredType, case .vector(let elem, _) = lastType.kind, satisfies(elem, .integer) {
                    hasOffset = true
                } else {
                    hasOffset = false
                }
            }
        }
        emitExpression(args[offset])
        body += ".gather("
        let arrIdxOff = Self.isArrayTexture(args[offset].inferredType) ? (offset + 3) : -1
        for i in (offset + 1)..<args.count {
            if i != offset + 1 { body += ", " }
            if i == arrIdxOff {
                emitArrayIndexArgument(args[i])
            } else {
                emitExpression(args[i])
            }
        }
        if !hasOffset { body += ", int2(0)" }
        if let component { body += ", component::\(component)" }
        body += ")"
    }

    private mutating func emitTextureLoad(_ args: [ASTExpression]) {
        let texture = args[0]
        if texture.inferredType?.isPrimitive(.textureExternal) != true {
            emitExpression(texture)
            body += ".read("
            var is1d = true
            var cast = "uint"
            if let coordType = args[1].inferredType, case .vector(_, let sz) = coordType.kind {
                is1d = false
                cast = sz == 2 ? "uint2" : "uint3"
            }
            for i in 1..<args.count {
                if i == 1 {
                    body += "\(cast)("
                    emitExpression(args[i])
                    body += ")"
                } else if is1d && i == args.count - 1 {
                    continue
                } else {
                    body += ", "
                    emitExpression(args[i])
                }
            }
            body += ")"
            return
        }

        let coords = args[1]
        body += "({\n"
        indentLevel &+= 1
        body += "\(indent)auto __coords = uint2(("
        emitExpression(texture)
        body += ".UVRemapMatrix * float3(float2("
        emitExpression(coords)
        body += "), 1)).xy);\n"
        body += "\(indent)auto __y = float("
        emitExpression(texture)
        body += ".FirstPlane.read(__coords).r);\n"
        body += "\(indent)auto __xAdjustment = "
        emitExpression(texture)
        body += ".SecondPlane.get_width(0) / static_cast<float>("
        emitExpression(texture)
        body += ".FirstPlane.get_width(0));"
        body += "\(indent)auto __yAdjustment = "
        emitExpression(texture)
        body += ".SecondPlane.get_height(0) / static_cast<float>("
        emitExpression(texture)
        body += ".FirstPlane.get_height(0));"
        body += "\(indent)auto __second = "
        emitExpression(texture)
        body += ".SecondPlane.read(uint2(uint(__coords.x * __xAdjustment), uint(__coords.y * __yAdjustment)));\n"
        body += "\(indent)auto __ycbcr = float3(__y, float2(__second.rg));\n"
        body += "\(indent)float3 const __rgb = "
        emitExpression(texture)
        body += ".ColorSpaceConversionMatrix * float4(__ycbcr, 1);\n"
        body.appendIndent(indentLevel)
        emitExpression(texture)
        body += ".to_destination_color_space(__rgb, __second.a, __second.b);\n"
        indentLevel &-= 1
        body += "\(indent)})"
    }

    private mutating func emitTextureSampleCompareLevel(_ args: [ASTExpression]) {
        let arrIdxOff = Self.isArrayTexture(args[0].inferredType) ? 3 : -1
        let depthRefOff = arrIdxOff == -1 ? 3 : 4
        emitExpression(args[0])
        body += ".sample_compare("
        for i in 1...depthRefOff {
            if i != 1 { body += ", " }
            if i == arrIdxOff {
                emitArrayIndexArgument(args[i])
            } else {
                emitExpression(args[i])
            }
        }
        body += ", level(0)"
        for i in (depthRefOff + 1)..<args.count {
            body += ", "
            emitExpression(args[i])
        }
        body += ")"
    }

    private mutating func emitTextureSampleGrad(_ args: [ASTExpression]) {
        guard let textureType = args[0].inferredType, case .texture(let kind, _) = textureType.kind else { preconditionFailure() }
        let (gradIndex, gradFn): (Int, String) =
            switch kind {
            case .texture1d, .texture2d, .textureMultisampled2d: (3, "gradient2d")
            case .texture3d: (3, "gradient3d")
            case .textureCube: (3, "gradientcube")
            case .texture2dArray: (4, "gradient2d")
            case .textureCubeArray: (4, "gradientcube")
            }
        emitExpression(args[0])
        body += ".sample("
        for i in 1..<gradIndex {
            if i != 1 { body += ", " }
            if i == 3 {
                emitArrayIndexArgument(args[i])
            } else {
                emitExpression(args[i])
            }
        }
        body += ", \(gradFn)("
        emitExpression(args[gradIndex])
        body += ", "
        emitExpression(args[gradIndex + 1])
        body += ")"
        for i in (gradIndex + 2)..<args.count {
            body += ", "
            emitExpression(args[i])
        }
        body += ")"
    }

    private mutating func emitTextureSampleLevel(_ args: [ASTExpression]) {
        var isArray = false
        var is1d = false
        if let textureType = args[0].inferredType {
            switch textureType.kind {
            case .texture(let k, _):
                isArray = k == .texture2dArray || k == .textureCubeArray
                is1d = k == .texture1d
            case .textureStorage(let k, _, _):
                isArray = k == .textureStorage2dArray
                is1d = k == .textureStorage1d
            case .textureDepth(let k):
                isArray = k == .textureDepth2dArray || k == .textureDepthCubeArray
            default:
                break
            }
        }
        let levelIndex = isArray ? 4 : 3
        emitExpression(args[0])
        body += ".sample("
        for i in 1..<levelIndex {
            if i != 1 { body += "," }
            if i == 3 {
                emitArrayIndexArgument(args[i])
            } else {
                emitExpression(args[i])
            }
        }
        if !is1d {
            body += ", level("
            emitExpression(args[levelIndex])
            body += ")"
        }
        for i in (levelIndex + 1)..<args.count {
            body += ","
            emitExpression(args[i])
        }
        body += ")"
    }

    private mutating func emitTextureSampleBias(_ args: [ASTExpression]) {
        guard let textureType = args[0].inferredType, case .texture(let kind, _) = textureType.kind else { preconditionFailure() }
        let isArray = kind == .texture2dArray || kind == .textureCubeArray
        let biasIndex = isArray ? 4 : 3
        let offsetCV: ConstantValue? = args.count > biasIndex + 1 ? args[biasIndex + 1].constantValue : nil
        let useHelper = (offsetCV?.isVector == true) && helpers.emitTextureSampleBiasWithOffset(kind: kind, into: &output)

        if useHelper, let offsetCV {
            body += "__wgslTextureSampleBiasWithOffset<"
            for i in 0..<offsetCV.upperBound {
                if i > 0 { body += ", " }
                body += "\(offsetCV[i].integerValue)"
            }
            body += ">("
            emitExpression(args[0])
            body += ", "
        } else {
            emitExpression(args[0])
            body += ".sample("
        }

        for i in 1..<biasIndex {
            if i != 1 { body += ", " }
            if i == 3 {
                emitArrayIndexArgument(args[i])
            } else {
                emitExpression(args[i])
            }
        }
        body += useHelper ? ", clamp(" : ", bias(clamp("
        emitExpression(args[biasIndex])
        body += useHelper ? ", -16.0f, 15.99f)" : ", -16.0f, 15.99f))"

        if !useHelper {
            for i in (biasIndex + 1)..<args.count {
                body += ", "
                emitExpression(args[i])
            }
        }
        body += ")"
    }

    private mutating func emitTextureStore(_ args: [ASTExpression]) {
        var cast = "uint"
        if let coordType = args[1].inferredType, case .vector(_, let sz) = coordType.kind {
            cast = sz == 2 ? "uint2" : "uint3"
        }
        let texture = args[0]
        let coords = args[1]
        let arrayIndex: ASTExpression? = args.count == 4 ? args[2] : nil
        let value = args.count == 4 ? args[3] : args[2]

        emitExpression(texture)
        body += ".write("
        emitExpression(value)
        body += ", \(cast)("
        emitExpression(coords)
        body += ")"
        if let arrayIndex {
            body += ", "
            emitExpression(arrayIndex)
        }
        body += ")"

        if let textureType = texture.inferredType, case .textureStorage(_, _, .readWrite) = textureType.kind {
            body += ";\n\(indent)"
            emitExpression(texture)
            body += ".fence()"
        }
    }

    private mutating func mapBuiltinName(name: String, callData: ASTCallExpressionData) -> String? {
        guard let first = name.utf8.first else { return nil }
        switch first {
        case 0x61: // 'a'
            switch name {
            case "acos":
                helpers.emitBoundHelper("Acos", metalFn: "acos", lower: "-1", upper: "1", into: &output)
                return "__wgslAcos"
            case "acosh":
                helpers.emitBoundHelper("Acosh", metalFn: "acosh", lower: "1", upper: "numeric_limits<T>::max()", into: &output)
                return "__wgslAcosh"
            case "asin":
                helpers.emitBoundHelper("Asin", metalFn: "asin", lower: "-1", upper: "1", into: &output)
                return "__wgslAsin"
            case "atanh":
                helpers.emitBoundHelper("Atanh", metalFn: "atanh", lower: "-1", upper: "1", into: &output)
                return "__wgslAtanh"
            case "atomicCompareExchangeWeak": return "__wgslAtomicCompareExchangeWeak"
            default: return nil
            }
        case 0x63: // 'c'
            switch name {
            case "countLeadingZeros": return "clz"
            case "countOneBits": return "popcount"
            case "countTrailingZeros": return "ctz"
            default: return nil
            }
        case 0x64: // 'd'
            switch name {
            case "dot": return "__wgslDot"
            case "dot4I8Packed": return "__wgslDot4I8Packed"
            case "dot4U8Packed": return "__wgslDot4U8Packed"
            case "dpdx", "dpdxCoarse", "dpdxFine": return "dfdx"
            case "dpdy", "dpdyCoarse", "dpdyFine": return "dfdy"
            default: return nil
            }
        case 0x65: // 'e'
            return name == "extractBits" ? "__wgslExtractBits" : nil
        case 0x66: // 'f'
            switch name {
            case "faceForward": return "faceforward"
            case "firstLeadingBit": return "__wgslFirstLeadingBit"
            case "firstTrailingBit": return "__wgslFirstTrailingBit"
            case "frexp": return "__wgslFrexp"
            case "fwidthCoarse", "fwidthFine": return "fwidth"
            default: return nil
            }
        case 0x69: // 'i'
            if name == "inverseSqrt" {
                helpers.emitBoundHelper("InverseSqrt", metalFn: "rsqrt", lower: "0", upper: "numeric_limits<T>::infinity()", into: &output)
                return "__wgslInverseSqrt"
            }
            if name == "insertBits" { return "__wgslInsertBits" }
            return nil
        case 0x6C: // 'l'
            if name == "log" {
                helpers.emitVolatileBoundHelper("Log", metalFn: "log", lower: "0", upper: "numeric_limits<T>::infinity()", into: &output)
                return "__wgslLog"
            }
            if name == "log2" {
                helpers.emitBoundHelper("Log2", metalFn: "log2", lower: "0", upper: "numeric_limits<T>::infinity()", into: &output)
                return "__wgslLog2"
            }
            return nil
        case 0x6D: // 'm'
            return name == "modf" ? "__wgslModf" : nil
        case 0x70: // 'p'
            switch name {
            case "pack2x16snorm":
                helpers.emitVolatileHelper("PackFloatToSnorm2x16", metalFn: "pack_float_to_snorm2x16", into: &output)
                return "__wgslPackFloatToSnorm2x16"
            case "pack2x16unorm":
                helpers.emitVolatileHelper("PackFloatToUnorm2x16", metalFn: "pack_float_to_unorm2x16", into: &output)
                return "__wgslPackFloatToUnorm2x16"
            case "pack4x8snorm":
                helpers.emitVolatileHelper("PackFloatToSnorm4x8", metalFn: "pack_float_to_snorm4x8", into: &output)
                return "__wgslPackFloatToSnorm4x8"
            case "pack4x8unorm":
                helpers.emitVolatileHelper("PackFloatToUnorm4x8", metalFn: "pack_float_to_unorm4x8", into: &output)
                return "__wgslPackFloatToUnorm4x8"
            default: return nil
            }
        case 0x71: // 'q'
            return name == "quadBroadcast" ? "quad_broadcast" : nil
        case 0x72: // 'r'
            if name == "reverseBits" { return "reverse_bits" }
            if name == "round" { return "rint" }
            return nil
        case 0x73: // 's'
            switch name {
            case "sqrt":
                helpers.emitBoundHelper("Sqrt", metalFn: "sqrt", lower: "0", upper: "numeric_limits<T>::infinity()", into: &output)
                return "__wgslSqrt"
            case "sign": return "__wgslSign"
            case "subgroupAdd": return "simd_sum"
            case "subgroupAll": return "simd_all"
            case "subgroupAnd": return "simd_and"
            case "subgroupAny": return "simd_any"
            case "subgroupBroadcast": return "simd_broadcast"
            case "subgroupBroadcastFirst": return "simd_broadcast_first"
            case "subgroupElect": return "simd_is_first"
            case "subgroupExclusiveAdd": return "simd_prefix_exclusive_sum"
            case "subgroupExclusiveMul": return "simd_prefix_exclusive_product"
            case "subgroupInclusiveAdd": return "simd_prefix_inclusive_sum"
            case "subgroupInclusiveMul": return "simd_prefix_inclusive_product"
            case "subgroupMax": return "simd_max"
            case "subgroupMin": return "simd_min"
            case "subgroupMul": return "simd_product"
            case "subgroupOr": return "simd_or"
            case "subgroupShuffle": return "simd_shuffle"
            case "subgroupShuffleDown": return "simd_shuffle_down"
            case "subgroupShuffleUp": return "simd_shuffle_up"
            case "subgroupShuffleXor": return "simd_shuffle_xor"
            case "subgroupXor": return "simd_xor"
            default: return nil
            }
        case 0x74: // 't'
            if name == "textureSampleBaseClampToEdge" {
                if let argType = callData.arguments[0].inferredType, case .texture = argType.kind {
                    helpers.emitTextureSampleBaseClampToEdge(into: &output)
                } else {
                    helpers.emitTextureExternalSampleBaseClampToEdge(into: &output)
                }
                return "__wgslTextureSampleBaseClampToEdge"
            }
            return nil
        case 0x75: // 'u'
            switch name {
            case "unpack2x16snorm": return "unpack_snorm2x16_to_float"
            case "unpack2x16unorm": return "unpack_unorm2x16_to_float"
            case "unpack4x8snorm": return "unpack_snorm4x8_to_float"
            case "unpack4x8unorm": return "unpack_unorm4x8_to_float"
            default: return nil
            }
        default:
            return nil
        }
    }

    // MARK: - Constants & Numeric Formatting

    @inline(__always)
    private mutating func serializeSignedInteger(_ value: Int64) {
        if value == Int64(Int32.min) {
            body += "(-2147483647 - 1)"
            return
        }
        body.appendInt(value)
    }

    private mutating func serializeConstant(_ type: WGSLType, _ value: ConstantValue) {
        switch type.kind {
        case .primitive(let p):
            switch p {
            case .abstractInt:
                if case .abstractInt(let v) = value { serializeSignedInteger(v) } else { serializeSignedInteger(value.integerValue) }
            case .i32:
                if case .i32(let v) = value { serializeSignedInteger(Int64(v)) } else { serializeSignedInteger(value.integerValue) }
            case .u32:
                if case .u32(let v) = value {
                    body.appendUInt(UInt64(v))
                    body.appendByte(0x75)
                } else {
                    body.appendUInt(UInt64(UInt32(truncatingIfNeeded: value.integerValue)))
                    body.appendByte(0x75)
                }
            case .abstractFloat:
                if case .abstractFloat(let d) = value { body.appendFloatWithTrailingPoint(d) } else { preconditionFailure() }
            case .f32:
                if case .f32(let f) = value {
                    body.appendFloatWithTrailingPoint(Double(f))
                } else if case .abstractFloat(let d) = value {
                    body.appendFloatWithTrailingPoint(Double(Float(d)))
                } else {
                    preconditionFailure()
                }
            case .f16:
                if case .f16(let h) = value {
                    body.appendFloatWithTrailingPoint(Double(h))
                    body.appendByte(0x68)
                } else if case .f32(let f) = value {
                    body.appendFloatWithTrailingPoint(Double(Float16(f)))
                    body.appendByte(0x68)
                } else if case .abstractFloat(let d) = value {
                    body.appendFloatWithTrailingPoint(Double(Float16(d)))
                    body.appendByte(0x68)
                } else {
                    preconditionFailure()
                }
            case .bool:
                body += value.boolValue ? "true" : "false"
            default:
                preconditionFailure("Unexpected primitive constant type")
            }

        case .reference(_, _, let elem, _):
            serializeConstant(elem, value)

        case .vector(let elem, _):
            let vec = value.vectorValue
            emitType(type)
            body.appendByte(0x28) // '('
            for i in 0..<vec.elements.count {
                if i > 0 { body += ", " }
                serializeConstant(elem, vec.elements[i])
            }
            body.appendByte(0x29) // ')'

        case .array(let elem, _):
            let arr = value.arrayValue
            emitType(type)
            body.appendByte(0x7B) // '{'
            for i in 0..<arr.elements.count {
                if i > 0 { body += ", " }
                serializeConstant(elem, arr.elements[i])
            }
            body.appendByte(0x7D) // '}'

        case .matrix(let elem, let cols, let rows):
            let mat = value.matrixValue
            body += "matrix<"
            emitType(elem)
            body += ", "
            body.appendUInt(UInt64(cols))
            body += ", "
            body.appendUInt(UInt64(rows))
            body += ">("
            for i in 0..<mat.elements.count {
                if i > 0 { body += ", " }
                serializeConstant(elem, mat.elements[i])
            }
            body.appendByte(0x29) // ')'

        case .structure(let s, let fields):
            let cs = value.structValue
            body += s.name.id
            body += " { "
            for member in s.members {
                let key = member.originalName.exact
                guard let fieldType = fields[key], let fieldValue = cs.fields[key] else { continue }
                body.appendByte(0x2E) // '.'
                body += member.name.id
                body += " = "
                serializeConstant(fieldType, fieldValue)
                body += ", "
            }
            body += " }"

        case .primitiveStruct(let kind, let name, let values):
            let cs = value.structValue
            body += name
            body.appendByte(0x3C) // '<'
            for (i, v) in values.enumerated() {
                if i > 0 { body += ", " }
                emitType(v)
            }
            body += "> {"
            var first = true
            let sortedFields = cs.fields.sorted { (kind.fieldIndex(for: $0.key.raw) ?? 0) < (kind.fieldIndex(for: $1.key.raw) ?? 0) }
            for (k, v) in sortedFields {
                guard let idx = kind.fieldIndex(for: k.raw) else { continue }
                if !first { body += ", " }
                first = false
                body.appendByte(0x2E)
                body += k.raw
                body += " = "
                serializeConstant(values[idx], v)
            }
            body.appendByte(0x7D) // '}'

        default:
            preconditionFailure("Unexpected constant type \(type)")
        }
    }
}
