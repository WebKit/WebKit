// swift-format-ignore-file: AlwaysUseLowerCamelCase
//
// Copyright (c) 2023-2026 Apple Inc. All rights reserved.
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
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

import Testing
import WGSL

private struct TranslationError: Error {
    let errors: [CompilationMessage]
}

private func translate(
    _ wgsl: String,
    _ entryPointName: String,
    appleGPUFamily: UInt32 = 4,
    applySampleMask: Bool = false
) -> Result<String, TranslationError> {
    onCompileThread { compileThread in
        switch compileThread.staticCheck(wtfSource(wgsl), configuration: noFeaturesConfiguration) {
        case .failure(let maybeError):
            return .failure(TranslationError(errors: maybeError.errors))
        case .success(let ast):
            switch ast.prepare(entryPoints: [Name(entryPointName)]) {
            case .failed(let maybeError, _):
                return .failure(TranslationError(errors: [maybeError]))
            case .prepared(let prepareResult):
                switch prepareResult.generate(
                    overrides: [],
                    deviceState: DeviceState(
                        appleGPUFamily: appleGPUFamily,
                        shaderValidationEnabled: false,
                        applySampleMask: applySampleMask
                    )
                ) {
                case .failed(let maybeError, _):
                    return .failure(TranslationError(errors: [maybeError]))
                case .generated(let generationResult, _):
                    return .success(generationResult.msl.string)
                }
            }
        }
    }
}

private func expectMSL(_ mslSource: Result<String, TranslationError>, _ expected: String, sourceLocation: SourceLocation = #_sourceLocation)
{
    switch mslSource {
    case .failure(let error):
        Issue.record("translate failed: \(error.errors.map(\.dumpDescription))", sourceLocation: sourceLocation)
    case .success(let msl):
        #expect(msl.utf8.elementsEqual(expected.utf8), "\(msl)", sourceLocation: sourceLocation)
    }
}

@Suite
struct WGSLMetalGenerationTests {
    // A predeclared address space, access mode or texel format as the value of a phony assignment: C++ prints its name,
    // which Metal rejects, and so does Swift (the name is `.builtin`).
    @Test
    func PhonyAssignmentOfPredeclaredValue() {
        let mslSource = translate(
            """
            @compute @workgroup_size(1)
            fn main() {
                _ = workgroup;
                _ = (rgba8unorm);
                _ = read_write;
            }
            """,
            "main"
        )

        expectMSL(
            mslSource,
            """
            #include <metal_stdlib>
            #include <metal_types>

            using namespace metal;

            template<typename T>
            struct __UnpackedTypeImpl;

            template<typename T>
            struct __PackedTypeImpl;

            template<typename T>
            using __UnpackedType = typename __UnpackedTypeImpl<T>::Type;

            template<typename T>
            using __PackedType = typename __PackedTypeImpl<T>::Type;

            [[kernel]]  void function0()
            {
                (void)(workgroup);
                (void)(rgba8unorm);
                (void)(read_write);
            }


            """
        )
    }

    @Test
    func RedFrag() {
        let mslSource = translate(
            """
            @fragment
            fn main() -> @location(0) vec4<f32> {
                return vec4<f32>(1.0, 0.0, 0.0, 1.0);
            }
            """,
            "main"
        )

        expectMSL(
            mslSource,
            """
            #include <metal_stdlib>
            #include <metal_types>

            using namespace metal;

            template<typename T>
            struct __UnpackedTypeImpl;

            template<typename T>
            struct __PackedTypeImpl;

            template<typename T>
            using __UnpackedType = typename __UnpackedTypeImpl<T>::Type;

            template<typename T>
            using __PackedType = typename __PackedTypeImpl<T>::Type;

            struct __function0_FragmentOutput {
                vec<float, 4> __value [[color(0)]];

                template<typename T>
                __function0_FragmentOutput(T value)
                    : __value(value)
                { }
            };

            [[fragment]] __function0_FragmentOutput function0()
            {
                return vec<float, 4>(1., 0., 0., 1.);
            }


            """
        )
    }

    @Test
    func BuiltinSampleMask() {
        let mslSource = translate(
            """
            @fragment
            fn main(@builtin(position) position : vec4<f32>,
                    @builtin(sample_index) sample_index : u32,
                    @builtin(sample_mask) sample_mask : u32) {
                let foo : vec4<f32> = position;
                let bar : u32 = (sample_index + sample_mask);
            }
            """,
            "main"
        )

        expectMSL(
            mslSource,
            """
            #include <metal_stdlib>
            #include <metal_types>

            using namespace metal;

            template<typename T>
            struct __UnpackedTypeImpl;

            template<typename T>
            struct __PackedTypeImpl;

            template<typename T>
            using __UnpackedType = typename __UnpackedTypeImpl<T>::Type;

            template<typename T>
            using __PackedType = typename __PackedTypeImpl<T>::Type;

            [[fragment]] void function0(vec<float, 4> parameter0 [[position]], unsigned parameter1 [[sample_id]], \
            unsigned parameter2 [[sample_mask]], const constant unsigned* __DynamicOffsets [[buffer(8)]])
            {
                vec<float, 4> local0 = parameter0;
                unsigned local1 = (parameter1 + parameter2);
            }


            """
        )
    }

    private static let mixedArgumentShader = """

        fn mixed(x : f32, y : f32) -> f32 { return sin(x) * y; }
        fn unrelated(x : f32) -> f32 { return x + 1.0; }

        @group(0) @binding(0) var<storage, read_write> out : array<f32>;
        @group(0) @binding(1) var<uniform> inp : vec4f;

        @compute @workgroup_size(1)
        fn main() {
            out[0] = mixed(2.0, inp.x) + mixed(inp.y, inp.x) + unrelated(inp.z) + unrelated(inp.w);
        }
        """

    @Test
    func ForcesInliningWhenParameterMixesConstantAndRuntimeArguments() throws {
        let family9 = try translate(Self.mixedArgumentShader, "main", appleGPUFamily: 9).get()
        #expect(family9.contains("__attribute__((always_inline)) float function0("))
        #expect(!family9.contains("__attribute__((always_inline)) float function1("))

        let family8 = try translate(Self.mixedArgumentShader, "main", appleGPUFamily: 8).get()
        #expect(!family8.contains("__attribute__((always_inline)) float function"))
    }

    @Test
    func DoesNotForceInliningWhenArgumentsAreAllConstantOrAllRuntime() throws {
        let mslSource = try translate(
            """

            fn allConstant(x : f32) -> f32 { return x + 1.0; }
            fn allRuntime(x : f32) -> f32 { return x + 2.0; }

            @group(0) @binding(0) var<storage, read_write> out : array<f32>;
            @group(0) @binding(1) var<uniform> inp : vec4f;

            @compute @workgroup_size(1)
            fn main() {
                out[0] = allConstant(1.0) + allConstant(2.0) + allRuntime(inp.x) + allRuntime(inp.y);
            }
            """,
            "main",
            appleGPUFamily: 9
        )
        .get()
        #expect(!mslSource.contains("__attribute__((always_inline)) float function"))
    }

    @Test
    func RepeatedGenerationIsDeterministic() {
        // Every pipeline created from a GPUShaderModule prepares and generates from the same AST,
        // so repeated generation must produce the same code for the Metal shader cache to hit.
        let generated = onCompileThread { compileThread -> [String]? in
            let result = compileThread.staticCheck(
                wtfSource(
                    """

                    @vertex
                    fn main(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
                        var positions = array<vec2<f32>, 3>(vec2<f32>(-1.0, -1.0), vec2<f32>(3.0, -1.0), vec2<f32>(-1.0, 3.0));
                        return vec4<f32>(positions[i], 0.0, 1.0);
                    }
                    """
                ),
                configuration: noFeaturesConfiguration
            )
            var ast: CheckedModule
            switch consume result {
            case .failure:
                return nil
            case .success(let successfulCheck):
                ast = successfulCheck
            }

            func generate(_ ast: inout CheckedModule) -> String {
                let rolledBack: CheckedModule
                var generated = ""
                switch (consume ast).prepare(entryPoints: [Name("main")]) {
                case .failed(_, let module):
                    rolledBack = module
                case .prepared(let prepareResult):
                    switch prepareResult.generate(
                        overrides: [],
                        deviceState: DeviceState(appleGPUFamily: 4, shaderValidationEnabled: false)
                    ) {
                    case .failed(_, let module):
                        rolledBack = module
                    case .generated(let generationResult, let module):
                        generated = generationResult.msl.string
                        rolledBack = module
                    }
                }
                ast = rolledBack
                return generated
            }

            return [generate(&ast), generate(&ast), generate(&ast)]
        }
        guard let generated else {
            Issue.record("staticCheck failed")
            return
        }

        let first = generated[0]
        #expect(!first.isEmpty)
        #expect(first.utf8.elementsEqual(generated[1].utf8))
        #expect(first.utf8.elementsEqual(generated[2].utf8))
    }

    @Test
    func Int32MinimumIsIntTyped() throws {
        // MSL follows the C++ integer literal rules: -2147483648 is the unary minus applied to 2147483648,
        // which does not fit in int, so the expression has type long.
        let mslSource = try translate(
            """

            override o: i32 = -2147483648;

            @group(0) @binding(0) var<storage, read_write> out : array<i32>;

            @compute @workgroup_size(1)
            fn main() {
                let v = out[0];
                out[1] = max(v, -2147483648);
                out[2] = max(v, i32(-0x80000000));
                out[3] = max(v, o);
                out[4] = max(vec2(v), vec2(-2147483648, 2147483647)).x;
                const a = array(-2147483648, 1);
                out[5] = a[v];
            }
            """,
            "main"
        )
        .get()
        #expect(!mslSource.contains("-2147483648"))
        #expect(mslSource.contains(" = max(local0, (-2147483647 - 1));"))
        #expect(mslSource.contains(" = max(local0, ((-2147483647 - 1)));"))
        #expect(mslSource.contains("max(vec<int, 2>(local0), vec<int, 2>((-2147483647 - 1), 2147483647))"))
        #expect(mslSource.contains("array<int, 2>{(-2147483647 - 1), 1}"))
    }

    @Test
    func ApplyPipelineSampleMask() {
        // Wrapper fragment output (@location(0) return value).
        expectMSL(
            translate(
                """
                @fragment
                fn main() -> @location(0) vec4<f32> {
                    return vec4<f32>(1.0, 0.0, 0.0, 1.0);
                }
                """,
                "main",
                applySampleMask: true
            ),
            """
            #include <metal_stdlib>
            #include <metal_types>

            using namespace metal;

            template<typename T>
            struct __UnpackedTypeImpl;

            template<typename T>
            struct __PackedTypeImpl;

            template<typename T>
            using __UnpackedType = typename __UnpackedTypeImpl<T>::Type;

            template<typename T>
            using __PackedType = typename __PackedTypeImpl<T>::Type;

            struct __function0_FragmentOutput {
                vec<float, 4> __value [[color(0)]];
                unsigned __wgslSampleMask [[sample_mask]];

                template<typename T>
                __function0_FragmentOutput(T value)
                    : __value(value)
                    , __wgslSampleMask(0xFFFFFFFFu)
                { }
            };

            [[fragment]] __function0_FragmentOutput function0(const constant unsigned* __DynamicOffsets [[buffer(8)]])
            {
                __function0_FragmentOutput __wgslFragmentReturnResult =  vec<float, 4>(1., 0., 0., 1.);
            __wgslFragmentReturnResult.__wgslSampleMask = __DynamicOffsets[2];
            return __wgslFragmentReturnResult;
            }


            """
        )

        // Struct fragment output with @builtin(frag_depth).
        expectMSL(
            translate(
                """

                struct FragOut {
                    @location(0) color : vec4<f32>,
                    @builtin(frag_depth) depth : f32,
                }
                @fragment
                fn main() -> FragOut {
                    return FragOut(vec4<f32>(1.0), 0.5);
                }
                """,
                "main",
                applySampleMask: true
            ),
            """
            #include <metal_stdlib>
            #include <metal_types>

            using namespace metal;

            template<typename T>
            struct __UnpackedTypeImpl;

            template<typename T>
            struct __PackedTypeImpl;

            template<typename T>
            using __UnpackedType = typename __UnpackedTypeImpl<T>::Type;

            template<typename T>
            using __PackedType = typename __PackedTypeImpl<T>::Type;

            struct type0 {
                vec<float, 4> field0 ;
                float field1 ;
            };

            struct __type0_FragmentOutput {
                vec<float, 4> field0 [[color(0)]];
                float field1 [[depth(any)]];
                unsigned __wgslSampleMask [[sample_mask]];

                template<typename T>
                __type0_FragmentOutput(const thread T& other)
                    : field0(other.field0)
                    , field1(other.field1)
                    , __wgslSampleMask(0xFFFFFFFFu)
                {
                }
            };

            [[fragment]] __type0_FragmentOutput function0(const constant unsigned* __DynamicOffsets [[buffer(8)]])
            {
                __type0_FragmentOutput __wgslFragmentReturnResult =  type0 { .field0 = vec<float, 4>(1., 1., 1., 1.), .field1 = 0.5,  };
            __wgslFragmentReturnResult.field1 = clamp(__wgslFragmentReturnResult.field1, as_type<float>(__DynamicOffsets[0]), \
            as_type<float>(__DynamicOffsets[1]));
            ;
            __wgslFragmentReturnResult.__wgslSampleMask = __DynamicOffsets[2];
            return __wgslFragmentReturnResult;
            }


            """
        )

        // Void fragment output (early return and fallthrough) plus @builtin(sample_mask) input.
        expectMSL(
            translate(
                """

                @group(0) @binding(0) var<storage, read_write> outMask : u32;
                @fragment
                fn main(@builtin(sample_mask) maskIn : u32) {
                    outMask = maskIn;
                    if (maskIn == 0u) {
                        return;
                    }
                }
                """,
                "main",
                applySampleMask: true
            ),
            """
            #include <metal_stdlib>
            #include <metal_types>

            using namespace metal;

            template<typename T>
            struct __UnpackedTypeImpl;

            template<typename T>
            struct __PackedTypeImpl;

            template<typename T>
            using __UnpackedType = typename __UnpackedTypeImpl<T>::Type;

            template<typename T>
            using __PackedType = typename __PackedTypeImpl<T>::Type;

            struct __ArgumentBufferT_0_0 {
                device unsigned& global0 [[id(0)]];
                unsigned __global0_ArrayLength [[id(1)]];
            };

            static_assert(sizeof(__ArgumentBufferT_0_0::global0) == 4);

            static_assert(sizeof(__ArgumentBufferT_0_0::__global0_ArrayLength) == 4);

            struct __wgslSampleMaskFragmentOutput {
                unsigned __wgslSampleMask [[sample_mask]];
            };

            [[fragment]] __wgslSampleMaskFragmentOutput function0(unsigned parameter0 [[sample_mask]], \
            constant __ArgumentBufferT_0_0& __ArgumentBuffer_0 [[buffer(0)]], const constant unsigned* __DynamicOffsets [[buffer(8)]])
            {
                parameter0 &= __DynamicOffsets[2];
                device unsigned& global0 = __ArgumentBuffer_0.global0;
                global0 = parameter0;
                if ((parameter0 == 0u)) {
                    return __wgslSampleMaskFragmentOutput { __DynamicOffsets[2] };
                }
                return __wgslSampleMaskFragmentOutput { __DynamicOffsets[2] };
            }


            """
        )

        // Fragment output that already declares @builtin(sample_mask) must not inject a second one.
        expectMSL(
            translate(
                """

                struct FragOut {
                    @location(0) color : vec4<f32>,
                    @builtin(sample_mask) mask : u32,
                }
                @fragment
                fn main() -> FragOut {
                    return FragOut(vec4<f32>(1.0), 3u);
                }
                """,
                "main",
                applySampleMask: true
            ),
            """
            #include <metal_stdlib>
            #include <metal_types>

            using namespace metal;

            template<typename T>
            struct __UnpackedTypeImpl;

            template<typename T>
            struct __PackedTypeImpl;

            template<typename T>
            using __UnpackedType = typename __UnpackedTypeImpl<T>::Type;

            template<typename T>
            using __PackedType = typename __PackedTypeImpl<T>::Type;

            struct type0 {
                vec<float, 4> field0 ;
                unsigned field1 ;
            };

            struct __type0_FragmentOutput {
                vec<float, 4> field0 [[color(0)]];
                unsigned field1 [[sample_mask]];

                template<typename T>
                __type0_FragmentOutput(const thread T& other)
                    : field0(other.field0)
                    , field1(other.field1)
                {
                }
            };

            [[fragment]] __type0_FragmentOutput function0(const constant unsigned* __DynamicOffsets [[buffer(8)]])
            {
                __type0_FragmentOutput __wgslFragmentReturnResult =  type0 { .field0 = vec<float, 4>(1., 1., 1., 1.), .field1 = 3u,  };
            __wgslFragmentReturnResult.field1 = (__wgslFragmentReturnResult.field1 & __DynamicOffsets[2]);
            return __wgslFragmentReturnResult;
            }


            """
        )
    }
}
