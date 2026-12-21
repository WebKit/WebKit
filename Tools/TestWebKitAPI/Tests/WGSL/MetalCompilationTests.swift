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

import Foundation
import Synchronization
import Testing
@_spi(Testing) import WGSL

private func makeString(_ parts: String...) -> String {
    parts.joined()
}

@Suite
struct WGSLMetalCompilationTests {
    @Test
    func Empty() {
        testCompilation("")
    }

    @Test
    func ReturnTypePromotion() {
        testCompilation(
            "fn testScalarPromotion() -> f32"
                + "{"
                + "    return 0;"
                + "}"

                + "fn testVectorPromotion() -> vec3f"
                + "{"
                + "    return vec3(0);"
                + "}"

                + "@compute"
                + "@workgroup_size(1, 1, 1)"
                + "fn main() {"
                + "    _ = testScalarPromotion();"
                + "    _ = testVectorPromotion();"
                + "}"
        )
    }

    @Test
    func ConstantFunctionNotInOutput() {
        testCompilation(
            "@compute @workgroup_size(1)"
                + "fn main()"
                + "{"
                + "  const a = pow(2, 2);"
                + "  _ = a;"
                + "}",
            checkNot("pow\\(.*\\)"),
            checkNot("float .* = \\d"),
            checkLiteral("(void)(4.)")
        )
    }

    @Test
    func BuiltinAliases() {
        testCompilation(file("aliases.wgsl"))
    }

    @Test
    func AccessExpression() {
        testCompilation(file("access-expression.wgsl"))
    }

    @Test
    func ArrayAliasConstructor() {
        testCompilation(file("array-alias-constructor.wgsl"))
    }

    @Test
    func ArrayCountExpression() {
        testCompilation(file("array-count-expression.wgsl"))
    }

    @Test
    func ArrayLengthPointer() {
        testCompilation(file("array-length-pointer.wgsl"))
    }

    @Test
    func ArrayLengthPointer2() {
        testCompilation(file("array-length-pointer2.wgsl"))
    }

    @Test
    func ArrayLengthUnorderd() {
        testCompilation(file("array-length-unordered.wgsl"))
    }

    @Test
    func ArrayLength() {
        testCompilation(file("array-length.wgsl"))
    }

    @Test
    func ArrayPrimitiveStruct() {
        testCompilation(file("array-primitive-struct.wgsl"))
    }

    @Test
    func ArrayVec3() {
        testCompilation(file("array-vec3.wgsl"))
    }

    @Test
    func Atomics() {
        testCompilation(file("atomics.wgsl"))
    }

    @Test
    func Attributes() {
        testCompilation(file("attributes.wgsl"))

        testCompilation(
            "struct S { @builtin(position) @invariant value : vec4f };"
                + "@vertex fn main() -> S { return S(vec4<f32>()); }",
            checkLiteral("[[invariant]]")
        )

        testCompilation(
            "@vertex fn main() -> @invariant @builtin(position) vec4<f32> { return vec4<f32>(); }",
            checkLiteral("[[invariant]]")
        )
    }

    @Test
    func BindingUIntMax() {
        testCompilation(file("binding-uint-max.wgsl"))
    }
    @Test
    func Concretization() {
        // Test variable inialization
        testCompilation(
            fn(
                "let x1: u32 = 0;"
                    + "let x2: vec2<u32> = vec2(0, 0);"
                    + "let x3: f32 = 0;"
                    + "let x4: f32 = 0.0;"
                    + "var v1 = vec2(0.0);"
                    + "v1 = vec2f(0);"
            )
        )

        // Test concretization of arguments
        testCompilation(fn("let x = 0u + vec2(0, 0);"), checkLiteral("= vec<unsigned, 2>(0u, 0u);"))
        testCompilation(fn("let x = 0i + vec2(0, 0);"), checkLiteral("= vec<int, 2>(0, 0);"))
        testCompilation(fn("let x = 0f + vec2(0, 0);"), checkLiteral("= vec<float, 2>(0., 0.);"))

        // Test array concretization
        testCompilation(fn("let x = array<vec2<i32>, 1>(vec2(0, 0));"), checkLiteral("vec<int, 2>(0, 0)"))
        testCompilation(fn("let x = array<vec2<f32>, 1>(vec2(0, 0));"), checkLiteral("vec<float, 2>(0., 0.)"))
        testCompilation(
            fn("let x = array(vec2(0, 0), vec2(0.0, 0.0));"),
            checkLiteral("vec<float, 2>(0., 0.),"),
            checkLiteral("vec<float, 2>(0., 0.),")
        )
        testCompilation(
            fn("let x = array(vec2(0, 0), vec2(0u, 0u));"),
            checkLiteral("vec<unsigned, 2>(0u, 0u),"),
            checkLiteral("vec<unsigned, 2>(0u, 0u),")
        )

        // Test initializer concretization
        testCompilation(fn("let x = vec2(0, 0);"), checkLiteral(" = vec<int, 2>(0, 0);"))
        testCompilation(fn("let x : vec2<u32> = vec2(0, 0);"), checkLiteral(" = vec<unsigned, 2>(0u, 0u);"))

        // Test atomic materialization
        testCompilation(
            "@group(0) @binding(0) var<storage, read_write> a: array<atomic<i32>>;"
                + "@compute @workgroup_size(1)"
                + "fn testArrayAccessMaterialization()"
                + "{"
                + "    let i = 0;"
                + "    let x = atomicLoad(&a[i]);"
                + "}"
        )
    }

    @Test
    func ConstAssert() {
        testCompilation(file("const-assert.wgsl"))
    }

    @Test
    func ConstantMatrix() {
        testCompilation(
            fn(
                "let x = determinant(mat4x4("
                    + "    15,2,34,4,"
                    + "    18,2,3,4,"
                    + "    1,72,32,4,"
                    + "    17,2,3,4,"
                    + "));"
            ),
            checkLiteral("8680")
        )

        testCompilation(
            fn(
                "let y = determinant(mat4x4("
                    + "    vec4(15,2,34,4),"
                    + "    vec4(18,2,3,4),"
                    + "    vec4(1,72,32,4),"
                    + "    vec4(17,2,3,4),"
                    + "));"
            ),
            checkLiteral("8680")
        )

        testCompilation(
            fn(
                "const m2 = mat2x2("
                    + "  1,2,"
                    + "  3,4,"
                    + ");"
                    + "let tm2 = transpose(m2);"
            ),
            checkLiteral("1., 3., 2., 4.")
        )

        testCompilation(
            fn(
                "let tm3 = transpose(mat3x3("
                    + "    1,2,3,"
                    + "    4,5,6,"
                    + "    7,8,9,"
                    + "));"
            ),
            checkLiteral("1., 4., 7., 2., 5., 8., 3., 6., 9.")
        )

        testCompilation(
            fn(
                "const m2 = mat2x2("
                    + "  1,2,"
                    + "  3,4,"
                    + ");"
                    + "let x0 = m2 * 2;"
            ),
            checkLiteral("2., 4., 6., 8.")
        )

        testCompilation(
            fn(
                "const m2x3 = mat2x3("
                    + "    1,2,3,"
                    + "    4,5,6"
                    + ");"
                    + "let x1 = transpose(m2x3);"
            ),
            checkLiteral("1., 4., 2., 5., 3., 6.")
        )

        testCompilation(
            fn(
                "const m2x3 = mat2x3("
                    + "    1,2,3,"
                    + "    4,5,6"
                    + ");"
                    + "let x2 = m2x3 * vec2(2);"
            ),
            checkLiteral("10., 14., 18.")
        )

        testCompilation(
            fn(
                "const m2x3 = mat2x3("
                    + "    1,2,3,"
                    + "    4,5,6"
                    + ");"
                    + "let x3 = vec3(2) * m2x3;"
            ),
            checkLiteral("12., 30.")
        )

        testCompilation(
            fn(
                "let x4 = dot(vec3(1,2,3), vec3(4,5,6));"
            ),
            checkLiteral("32")
        )

        testCompilation(
            fn(
                "let x5 = mat3x2(1,2,3,4,5,6) * mat4x3(12,11,10,9,8,7,6,5,4,3,2,1);"
            ),
            checkLiteral("95., 128., 68., 92., 41., 56., 14., 20.")
        )
    }

    @Test
    func ConstantsUtf16() {
        testCompilation(file("constants-utf16.wgsl"))
    }

    @Test
    func ConstantsUtf8() {
        testCompilation(file("constants-utf8.wgsl"))
    }

    @Test
    func Division() {
        testCompilation(file("division.wgsl"))
    }

    @Test
    func For() {
        testCompilation(file("for.wgsl"))
    }

    @Test
    func FragmentOutput() {
        testCompilation(file("fragment-output.wgsl"))
    }

    @Test
    func FuzzerTests() {
        testCompilation(file("fuzz-127229681.wgsl"))
        testCompilation(file("fuzz-128785160.wgsl"))
        testCompilation(file("fuzz-130082002.wgsl"))
        testCompilation(file("fuzz-130088292.wgsl"))
        testCompilation(file("fuzz-130092499.wgsl"))
        testCompilation(file("fuzz-166715941.wgsl"))
    }

    @Test
    func GlobalConstantVector() {
        testCompilation(
            file("global-constant-vector.wgsl"),
            check("vec<float, 4> local0 = vec<float, 4>\\(0\\., 0\\., 0\\., 0\\.\\)"),
            check("\\(void\\)\\(local\\d+\\[__wgslMin\\(unsigned\\(0\\), \\(4u - 1u\\)\\)\\]")
        )
    }

    @Test
    func GlobalOrdering() {
        testCompilation(file("global-ordering.wgsl"))
    }

    @Test
    func GlobalSameBinding() {
        testCompilation(file("global-same-binding.wgsl"))
    }

    @Test
    func InlineLargeAggregateReturns() {
        let shader = makeString(
            "struct Big { v : array<vec4<u32>, 8> }"
                + "struct Small { v : array<vec4<u32>, 2> }"
                + "@group(0) @binding(0) var<storage, read> input : array<Big>;"
                + "@group(0) @binding(1) var<storage, read_write> output : array<Big>;"
                + "fn combineBig(a : Big, b : Big) -> Big { var r = a; for (var i = 0u; i < 8u; i++) { r.v[i] += b.v[i]; } return r; }"
                + "fn combineSmall(a : Small, b : Small) -> Small { var r = a; for (var i = 0u; i < 2u; i++) { r.v[i] += b.v[i]; } return r; }"
                + "fn sumBig(a : Big) -> u32 { var r = 0u; for (var i = 0u; i < 8u; i++) { r += a.v[i].x; } return r; }",
            fn(
                "var acc = input[0];"
                    + "var small = Small(array<vec4<u32>, 2>(input[0].v[0], input[0].v[1]));"
                    + "for (var i = 1u; i < 4u; i++) { acc = combineBig(acc, input[i]); small = combineSmall(small, small); }"
                    + "acc.v[0].x += sumBig(acc) + small.v[0].x;"
                    + "output[0] = acc;"
            )
        )

        testCompilationForAppleGPUFamily(
            8,
            shader,
            checkNotLiteral("__attribute__((always_inline)) type0 function0")
        )

        testCompilationForAppleGPUFamily(
            9,
            shader,
            checkLiteral("__attribute__((always_inline)) type0 function0"),
            checkNotLiteral("__attribute__((always_inline)) type1 function1"),
            checkNotLiteral("__attribute__((always_inline)) unsigned function2")
        )
    }

    @Test
    func GlobalUsedByCallee() {
        testCompilation(
            makeString(
                "var<private> x: i32;",
                fn("_ = x;")
            ),
            check("int global\\d")
        )

        testCompilation(
            makeString(
                "var<private> y: i32;"
                    + "fn f() -> i32 { _ = y; return 0; }",
                fn("_ = f();")
            ),
            check("int function\\d\\(thread int& global\\d\\)"),
            check("global\\d\\)"),
            check("return 0;"),
            check("function\\d\\(global\\d\\)")
        )

        testCompilation(
            makeString(
                "var<private> y: i32;"
                    + "fn g() -> i32 { let y = 42; return y; }",
                fn("_ = g();")
            ),
            check("int function\\d\\(\\)"),
            checkNot("global\\d\\)"),
            check("return local\\d;"),
            check("function\\d\\(\\)")
        )

        testCompilation(
            makeString(
                "var<private> y: i32;"
                    + "override z = 42;"
                    + "fn h() -> i32 { _ = y; _ = z; return 0; }",
                fn("_ = h();")
            ),
            check("int function\\d\\(thread int& global\\d, int global\\d\\)"),
            check("global\\d\\)"),
            check("return 0;"),
            check("function\\d\\(global\\d, \\(42\\)\\)")
        )

        testCompilation(
            makeString(
                "var<private> y: i32;"
                    + "fn f() -> i32 { _ = y; return 0; }"
                    + "fn i() -> i32 { _ = f(); return 0; }",
                fn("_ = i();")
            ),
            check("int function\\d\\(thread int& global\\d\\)"),
            check("global\\d\\)"),
            check("int function\\d\\(thread int& global\\d\\)"),
            check("function\\d\\(global\\d\\)"),
            check("return 0;"),
            check("function\\d\\(global\\d\\)")
        )

        testCompilation(
            makeString(
                "var<private> y: i32;"
                    + "fn f() -> i32 { _ = y; return 0; }"
                    + "fn j(x: f32) -> f32 { _ = f(); return x; }",
                fn("_ = j(j(42));")
            ),
            check("int function\\d\\(thread int& global\\d\\)"),
            check("global\\d\\)"),
            check("float function\\d\\(float parameter\\d, thread int& global\\d\\)"),
            check("function\\d\\(global\\d\\)"),
            check("return parameter\\d;"),
            check("function\\d\\(function\\d\\(42., global\\d\\), global\\d\\)")
        )
    }

    @Test
    func HexDoubleLChar() {
        testCompilation(
            file("hex-double-lchar.wgsl"),
            checkLiteral("1.1754943508222875e-38"),
            checkLiteral("3.4028234663852886e+38")
        )
    }

    @Test
    func HexDoubleUChar() {
        testCompilation(
            file("hex-double-uchar.wgsl"),
            checkLiteral("1.1754943508222875e-38"),
            checkLiteral("3.4028234663852886e+38")
        )
    }

    @Test
    func If() {
        testCompilation(file("if.wgsl"))
    }

    @Test
    func Int32Minimum() {
        // max() and select() have both int and long overloads in MSL, so these calls compile only if
        // the minimum i32 value is written as an int expression.
        testCompilation(
            "override o: i32 = -2147483648;"
                + "@group(0) @binding(0) var<storage, read_write> out : array<i32>;"
                + "@compute @workgroup_size(1)"
                + "fn main()"
                + "{"
                + "    let v = out[0];"
                + "    out[1] = max(v, -2147483648);"
                + "    out[2] = select(v, i32(-0x80000000), v > 0);"
                + "    out[3] = min(v, o);"
                + "}"
        )
    }

    @Test
    func LargeStruct() {
        expectPrepareError(file("large-struct.wgsl"), "The combined byte size of all variables in this function exceeds 32768 bytes")
    }

    @Test
    func Limits() {
        expectPrepareError(
            file("limits-function-vars.wgsl"),
            "The combined byte size of all variables in this function exceeds 32768 bytes"
        )
        testCompilation("@compute @workgroup_size(1) fn main() { var a: array<i32, 8192>; _ = a[0]; }")
        expectPrepareError(
            "@compute @workgroup_size(1) fn main() { var a: array<i32, 8193>; _ = a[0]; }",
            "The combined byte size of all variables in this function exceeds 32768 bytes"
        )

        // These can depend on overrides, so they are only checked at generation time
        expectGenerateError(
            file("limits-private-vars.wgsl"),
            "The combined byte size of all variables in the private address space exceeds 32768 bytes"
        )
        testCompilation("var<private> a: array<i32, 8192>; @compute @workgroup_size(1) fn main() { _ = a[0]; }")
        expectGenerateError(
            "var<private> a: array<i32, 8193>; @compute @workgroup_size(1) fn main() { _ = a[0]; }",
            "The combined byte size of all variables in the private address space exceeds 32768 bytes"
        )
        expectGenerateError(
            file("limits-workgroup-vars.wgsl"),
            "The combined byte size of all variables in the workgroup address space exceeds 16384 bytes"
        )
    }

    @Test
    func LocalConstantVector() {
        testCompilation("@fragment fn main() { const a = vec2(0); _ = a; }", checkLiteral("(void)(vec<int, 2>(0, 0))"))
    }

    @Test
    func Loop() {
        testCompilation(file("loop.wgsl"))
    }

    @Test
    func MinusMinusAmbiguity() {
        testCompilation(file("minus-minus-ambiguity.wgsl"))
    }

    @Test
    func NameMangling() {
        testCompilation(
            file("name-mangling.wgsl"),
            checkNotLiteral("MyStruct1"),
            checkNotLiteral("myStructField1"),
            checkNotLiteral("MyStruct2"),
            checkNotLiteral("myStructField2"),
            checkNotLiteral("myGlobal1"),
            checkNotLiteral("myGlobal2"),
            checkNotLiteral("myHelperFunction"),
            checkNotLiteral("myComputeEntrypoint")
        )
    }

    @Test
    func Overload() {
        testCompilation(file("overload.wgsl"))
    }

    @Test
    func Override() {
        expectGenerateError(file("override.wgsl"), "array count must be greater than 0")
    }

    @Test
    func OverrideComplexExpression() {
        testCompilation(file("override-complex-expression.wgsl"))
    }

    @Test
    func OverrideShortCircuit() {
        func shader(_ condition: String, _ operation: String) -> String {
            makeString(
                "override cond = ",
                condition,
                ";"
                    + "override shift = 32u;"
                    + "@compute @workgroup_size(1) "
                    + "fn main(@builtin(local_invocation_index) tid: u32) {"
                    + "    var r = 0u;"
                    + "    if (cond ",
                operation,
                " ((tid << shift) == 0u)) { r = 1u; }"
                    + "    _ = r;"
                    + "}"
            )
        }
        let shiftError = "shift left value must be less than the bit width of the shifted value, which is 32"

        expectGenerateError(shader("true", "&&"), shiftError)
        expectGenerateError(shader("false", "||"), shiftError)

        expectNoGenerateError(shader("false", "&&"))
        expectNoGenerateError(shader("true", "||"))

        expectNoGenerateError(
            "override shift = 32u;"
                + "@compute @workgroup_size(1) "
                + "fn main(@builtin(local_invocation_index) tid: u32) {"
                + "    var r = 0u;"
                + "    if (false && ((tid << shift) == 0u)) { r = 1u; }"
                + "    _ = r;"
                + "}"
        )

        expectGenerateError(
            "override cond = true;"
                + "override shift = 32u;"
                + "@compute @workgroup_size(1) "
                + "fn main(@builtin(local_invocation_index) tid: u32) {"
                + "    var r = 0u;"
                + "    if (cond && (cond && ((tid << shift) == 0u))) { r = 1u; }"
                + "    _ = r;"
                + "}",
            shiftError
        )
    }

    @Test
    func PackUnpack() {
        testCompilation(
            file("pack-unpack.wgsl"),
            check("1., 0.50\\d*, -0.49\\d*, -1."),
            check("1., 0.50\\d*, 0.25\\d*, 0."),
            check("-128, 127, -128, 127"),
            check("0u, 255u, 128u, 64u"),
            check("127, 127, -128, -128"),
            check("255u, 255u, 128u, 64u"),
            check("0.50\\d*, -0.49\\d*"),
            check("0.50\\d*, 0."),
            check("0.5, -0.5")
        )
    }

    @Test
    func Packing() {
        func prologue(_ wgsl: String) -> String {
            makeString(
                "struct Unpacked {"
                    + "  x: i32,"
                    + "}"
                    + "struct T {"
                    + "    v2f: vec2<f32>,"
                    + "    v3f: vec3<f32>,"
                    + "    v4f: vec4<f32>,"
                    + "    v2u: vec2<u32>,"
                    + "    v3u: vec3<u32>,"
                    + "    v4u: vec4<u32>,"
                    + "    f: f32,"
                    + "    u: u32,"
                    + "    unpacked: Unpacked,"
                    + "}"
                    + "struct U {"
                    + "    ts: array<T>,"
                    + "}"
                    + "var<private> t: T;"
                    + "var<private> m2: mat2x2<f32>;"
                    + "var<private> m3: mat3x3<f32>;"
                    + "@group(0) @binding(0) var<storage, read_write> t1: T;"
                    + "@group(0) @binding(1) var<storage, read_write> t2: T;"
                    + "@group(0) @binding(2) var<storage, read_write> v1: vec3<f32>;"
                    + "@group(0) @binding(3) var<storage, read_write> v2: vec3<f32>;"
                    + "@group(0) @binding(4) var<storage, read_write> at1: array<T, 2>;"
                    + "@group(0) @binding(5) var<storage, read_write> at2: array<T, 2>;"
                    + "@group(0) @binding(6) var<storage, read_write> av1: array<vec3f, 2>;"
                    + "@group(0) @binding(7) var<storage, read_write> av2: array<vec3f, 2>;"
                    + "@group(0) @binding(8) var<storage, read_write> u1: U;",
                wgsl
            )
        }

        testCompilation(prologue("struct U2 { ts: array<T> }"), check("array<__PackedType<type\\d>, 1> field\\d"))

        testCompilation(
            prologue(
                fn(
                    "{ let x = t.v3f * m3; }"
                        + "{ let x = m3 * t.v3f; }"
                        + "{ let x = t1.v2f * m2; }"
                        + "{ let x = m2 * t1.v2f; }"
                        + "{ let x = u1.ts[0].v3f * m3; }"
                        + "{ let x = m3 * u1.ts[0].v3f; }"
                        + "{ let x = av1[0] * m3; }"
                )
            )
        )

        // Test packed struct assignment
        testCompilation(
            prologue(
                fn(
                    "var t = t1;"
                        + "t = t1;"
                        + "t1 = t2;"
                        + "t2 = t;"
                )
            ),
            check("local\\d+ = __unpack\\(global\\d+\\);"),
            check("local\\d+ = __unpack\\(global\\d+\\);"),
            check("global\\d+ = global\\d+;"),
            check("global\\d+ = __pack\\(local\\d+\\);")
        )

        // Test array of packed structs assignment
        testCompilation(
            prologue(
                fn(
                    "var at = at1;"
                        + "at = at1;"
                        + "at1 = at2;"
                        + "at2 = at;"
                )
            ),
            check("local\\d+ = __unpack\\(global\\d+\\);"),
            check("local\\d+ = __unpack\\(global\\d+\\);"),
            check("global\\d+ = global\\d+;"),
            check("global\\d+ = __pack\\(local\\d+\\);")
        )

        // Test array of vec3 assignment
        testCompilation(
            prologue(
                fn(
                    "var av = av1;"
                        + "av = av1;"
                        + "av1 = av2;"
                        + "av2 = av;"
                )
            ),
            check("local\\d+ = __unpack\\(global\\d+\\);"),
            check("local\\d+ = __unpack\\(global\\d+\\);"),
            check("global\\d+ = global\\d+;"),
            check("global\\d+ = __pack\\(local\\d+\\);")
        )

        // Test field access
        testCompilation(prologue(fn("t.v2f.x = t1.v2f.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t.v3f.x = t1.v3f.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t.v4f.x = t1.v4f.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t.v2u.x = t1.v2u.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t.v3u.x = t1.v3u.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t.v4u.x = t1.v4u.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t.v2f   = t1.v2f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t.v3f   = t1.v3f;")), check("global\\d+\\.field\\d = __unpack\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.v4f   = t1.v4f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t.v2u   = t1.v2u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t.v3u   = t1.v3u;")), check("global\\d+\\.field\\d = __unpack\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.v4u   = t1.v4u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t.f     = t1.f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t.u     = t1.u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))

        testCompilation(prologue(fn("t1.v2f.x = t2.v2f.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t1.v3f.x = t2.v3f.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t1.v4f.x = t2.v4f.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t1.v2u.x = t2.v2u.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t1.v3u.x = t2.v3u.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t1.v4u.x = t2.v4u.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t1.v2f   = t2.v2f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t1.v3f   = t2.v3f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t1.v4f   = t2.v4f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t1.v2u   = t2.v2u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t1.v3u   = t2.v3u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t1.v4u   = t2.v4u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t1.f     = t2.f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t1.u     = t2.u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))

        testCompilation(prologue(fn("t2.v2f.x = t.v2f.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t2.v3f.x = t.v3f.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t2.v4f.x = t.v4f.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t2.v2u.x = t.v2u.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t2.v3u.x = t.v3u.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t2.v4u.x = t.v4u.x;")), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"))
        testCompilation(prologue(fn("t2.v2f   = t.v2f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t2.v3f   = t.v3f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t2.v4f   = t.v4f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t2.v2u   = t.v2u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t2.v3u   = t.v3u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t2.v4u   = t.v4u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"))
        testCompilation(prologue(fn("t2.f     = t.f;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d"))
        testCompilation(prologue(fn("t2.u     = t.u;")), check("global\\d+\\.field\\d = global\\d+\\.field\\d"))

        // Test index access
        testCompilation(
            prologue(
                makeString(
                    "@group(0) @binding(9) var<storage, read_write> index: u32;",
                    fn(
                        "var at = at1;"
                            + "at[0] = at1[0];"
                            + "at1[0] = at2[0];"
                            + "at2[0] = at[0];"
                            + "at2[index] = at[index];"
                    )
                )
            ),
            check("local\\d+ = __unpack\\(global\\d+\\);"),
            check("local\\d+\\[0\\] = __unpack\\(global\\d+\\[0\\]\\);"),
            check("global\\d+\\[0\\] = global\\d+\\[0\\];"),
            check("global\\d+\\[0\\] = __pack\\(local\\d+\\[0\\]\\);"),
            check(
                "global\\d+\\[__wgslMin\\(unsigned\\(global\\d+\\), \\(2u - 1u\\)\\)\\] = __pack\\(local\\d+\\[__wgslMin\\(unsigned\\(global\\d+\\), \\(2u - 1u\\)\\)\\]\\);"
            )
        )

        // Indexing a packed matrix (rows == 3) yields a PackedVec3 column, which
        // must be unpacked before it can be swizzled or used as a vec3.
        testCompilation(
            prologue(
                makeString(
                    "@group(0) @binding(9) var<storage, read_write> m43: mat4x3<f32>;",
                    fn(
                        "t.v3f = m43[1].xyz;"
                            + "t.v3f = m43[1];"
                            + "t.v3f.x = m43[1].x;"
                    )
                )
            ),
            check("__unpack\\(global\\d+\\.columns\\[__wgslMin\\(unsigned\\(1\\), \\(4u - 1u\\)\\)\\]\\)\\.xyz"),
            check("__unpack\\(global\\d+\\.columns\\[__wgslMin\\(unsigned\\(1\\), \\(4u - 1u\\)\\)\\]\\)")
        )

        // Test binary operations
        testCompilation(
            prologue(fn("t.v2f.x = 2 * t1.v2f.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t.v3f.x = 2 * t1.v3f.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t.v4f.x = 2 * t1.v4f.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t.v2u.x = 2 * t1.v2u.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t.v3u.x = 2 * t1.v3u.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t.v4u.x = 2 * t1.v4u.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(prologue(fn("t.v2f   = 2 * t1.v2f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(
            prologue(fn("t.v3f   = 2 * t1.v3f;")),
            check("global\\d+\\.field\\d = \\(2. \\* __unpack\\(global\\d+\\.field\\d\\)\\);")
        )
        testCompilation(prologue(fn("t.v4f   = 2 * t1.v4f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.v2u   = 2 * t1.v2u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))
        testCompilation(
            prologue(fn("t.v3u   = 2 * t1.v3u;")),
            check("global\\d+\\.field\\d = \\(2u \\* __unpack\\(global\\d+\\.field\\d\\)\\);")
        )
        testCompilation(prologue(fn("t.v4u   = 2 * t1.v4u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.f     = 2 * t1.f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.u     = 2 * t1.u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))

        testCompilation(
            prologue(fn("t1.v2f.x = 2 * t2.v2f.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t1.v3f.x = 2 * t2.v3f.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t1.v4f.x = 2 * t2.v4f.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t1.v2u.x = 2 * t2.v2u.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t1.v3u.x = 2 * t2.v3u.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t1.v4u.x = 2 * t2.v4u.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(prologue(fn("t1.v2f   = 2 * t2.v2f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(
            prologue(fn("t1.v3f   = 2 * t2.v3f;")),
            check("global\\d+\\.field\\d = \\(2. \\* __unpack\\(global\\d+\\.field\\d\\)\\);")
        )
        testCompilation(prologue(fn("t1.v4f   = 2 * t2.v4f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t1.v2u   = 2 * t2.v2u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))
        testCompilation(
            prologue(fn("t1.v3u   = 2 * t2.v3u;")),
            check("global\\d+\\.field\\d = \\(2u \\* __unpack\\(global\\d+\\.field\\d\\)\\);")
        )
        testCompilation(prologue(fn("t1.v4u   = 2 * t2.v4u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t1.f     = 2 * t2.f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t1.u     = 2 * t2.u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))

        testCompilation(
            prologue(fn("t2.v2f.x = 2 * t.v2f.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t2.v3f.x = 2 * t.v3f.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t2.v4f.x = 2 * t.v4f.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t2.v2u.x = 2 * t.v2u.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t2.v3u.x = 2 * t.v3u.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(
            prologue(fn("t2.v4u.x = 2 * t.v4u.x;")),
            check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);")
        )
        testCompilation(prologue(fn("t2.v2f   = 2 * t.v2f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v3f   = 2 * t.v3f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v4f   = 2 * t.v4f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v2u   = 2 * t.v2u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v3u   = 2 * t.v3u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v4u   = 2 * t.v4u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.f     = 2 * t.f;")), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.u     = 2 * t.u;")), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"))

        // Test unary operations

        testCompilation(prologue(fn("t.v2f.x = -t1.v2f.x;")), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t.v3f.x = -t1.v3f.x;")), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t.v4f.x = -t1.v4f.x;")), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t.v2f   = -t1.v2f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.v3f   = -t1.v3f;")), check("global\\d+\\.field\\d = \\(-__unpack\\(global\\d+\\.field\\d\\)\\);"))
        testCompilation(prologue(fn("t.v4f   = -t1.v4f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.f     = -t1.f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))

        testCompilation(prologue(fn("t1.v2f.x = -t2.v2f.x;")), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t1.v3f.x = -t2.v3f.x;")), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t1.v4f.x = -t2.v4f.x;")), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t1.v2f   = -t2.v2f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t1.v3f   = -t2.v3f;")), check("global\\d+\\.field\\d = \\(-__unpack\\(global\\d+\\.field\\d\\)\\);"))
        testCompilation(prologue(fn("t1.v4f   = -t2.v4f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t1.f     = -t2.f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))

        testCompilation(prologue(fn("t2.v2f.x = -t.v2f.x;")), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t2.v3f.x = -t.v3f.x;")), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t2.v4f.x = -t.v4f.x;")), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t2.v2f   = -t.v2f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v3f   = -t.v3f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v4f   = -t.v4f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.f     = -t.f;")), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"))

        // Test function calls
        testCompilation(prologue(fn("t.v2f.x = abs(t1.v2f.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t.v3f.x = abs(t1.v3f.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t.v4f.x = abs(t1.v4f.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t.v2u.x = abs(t1.v2u.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t.v3u.x = abs(t1.v3u.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t.v4u.x = abs(t1.v4u.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t.v2f   = abs(t1.v2f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(
            prologue(fn("t.v3f   = abs(t1.v3f);")),
            check("global\\d+\\.field\\d = abs\\(__unpack\\(global\\d+\\.field\\d\\)\\);")
        )
        testCompilation(prologue(fn("t.v4f   = abs(t1.v4f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.v2u   = abs(t1.v2u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(
            prologue(fn("t.v3u   = abs(t1.v3u);")),
            check("global\\d+\\.field\\d = abs\\(__unpack\\(global\\d+\\.field\\d\\)\\);")
        )
        testCompilation(prologue(fn("t.v4u   = abs(t1.v4u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.f     = abs(t1.f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t.u     = abs(t1.u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))

        testCompilation(prologue(fn("t1.v2f.x = abs(t2.v2f.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t1.v3f.x = abs(t2.v3f.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t1.v4f.x = abs(t2.v4f.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t1.v2u.x = abs(t2.v2u.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t1.v3u.x = abs(t2.v3u.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t1.v4u.x = abs(t2.v4u.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t1.v2f   = abs(t2.v2f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(
            prologue(fn("t1.v3f   = abs(t2.v3f);")),
            check("global\\d+\\.field\\d = abs\\(__unpack\\(global\\d+\\.field\\d\\)\\);")
        )
        testCompilation(prologue(fn("t1.v4f   = abs(t2.v4f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t1.v2u   = abs(t2.v2u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(
            prologue(fn("t1.v3u   = abs(t2.v3u);")),
            check("global\\d+\\.field\\d = abs\\(__unpack\\(global\\d+\\.field\\d\\)\\);")
        )
        testCompilation(prologue(fn("t1.v4u   = abs(t2.v4u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t1.f     = abs(t2.f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t1.u     = abs(t2.u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))

        testCompilation(prologue(fn("t2.v2f.x = abs(t.v2f.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t2.v3f.x = abs(t.v3f.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t2.v4f.x = abs(t.v4f.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t2.v2u.x = abs(t.v2u.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t2.v3u.x = abs(t.v3u.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t2.v4u.x = abs(t.v4u.x);")), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"))
        testCompilation(prologue(fn("t2.v2f   = abs(t.v2f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v3f   = abs(t.v3f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v4f   = abs(t.v4f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v2u   = abs(t.v2u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v3u   = abs(t.v3u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.v4u   = abs(t.v4u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.f     = abs(t.f);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))
        testCompilation(prologue(fn("t2.u     = abs(t.u);")), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"))

        // Test runtime array
        testCompilation(
            prologue(
                makeString(
                    "struct S {"
                        + "    @size(16) x: i32,"
                        + "    @align(32) y: array<i32>,"
                        + "}"
                        + "@group(0) @binding(10) var<storage, read_write> s: S;",
                    fn("s.x = 0; s.y[0] = 0;")
                )
            )
        )

        // Test packed vec3 compound assignment
        testCompilation(
            prologue(
                makeString(
                    "@group(0) @binding(11) var<storage,read_write> D: array<vec3f>;",
                    fn("D[0] += vec3f(1);")
                )
            )
        )

        // Test inconstructible struct
        testCompilation(
            prologue(
                makeString(
                    "struct InconstructibleS {"
                        + "    x: vec3f,"
                        + "    y: atomic<u32>"
                        + "}"
                        + "struct InconstructibleT {"
                        + "    x: InconstructibleS,"
                        + "}"
                        + "@group(0) @binding(12) var<storage, read_write> global: InconstructibleT;",
                    fn("var x = global.x.x;")
                )
            )
        )
    }

    @Test
    func PackingNestedArray() {
        testCompilation(file("packing-nested-array.wgsl"))
    }

    @Test
    func PackingPointerArguments() {
        testCompilation(file("packing-pointer-arguments.wgsl"))
    }

    @Test
    func PointerRewritingConcreteType() {
        testCompilation(
            fn("var h = vec2f(); _ = length(*&h);"),
            checkLiteral("length(local0)")
        )
    }

    @Test
    func Pointers() {
        testCompilation(file("pointers.wgsl"))
    }

    @Test
    func References() {
        testCompilation(file("references.wgsl"))
    }

    @Test
    func Reordering() {
        testCompilation(file("references.wgsl"))
    }

    @Test
    func RuntimeSizedArray() {
        testCompilation(file("runtime-sized-array-resource.wgsl"))
    }

    @Test
    func Scope() {
        testCompilation(file("scope.wgsl"))
    }

    @Test
    func Shadowing() {
        testCompilation(file("shadowing.wgsl"))
    }

    @Test
    func Struct() {
        testCompilation(file("struct.wgsl"))
    }

    @Test
    func Switch() {
        testCompilation(file("switch.wgsl"))
    }

    @Test
    func Swizzle() {
        testCompilation(file("swizzle.wgsl"))
    }

    @Test
    func TextureExternal() {
        testCompilation(file("texture-external.wgsl"))
    }

    @Test
    func TypePromotion() {
        testCompilation(file("type-promotion.wgsl"))
    }

    @Test
    func VarInitialization() {
        testCompilation(
            "fn f(x: f32) { }"
                + "@compute @workgroup_size(1)"
                + "fn main() {"
                + "    var a = 1.0;"
                + "    var b = a;"
                + "    b = 0.0;"
                + "    f(b);"
                + "}",
            check("float local\\d+ = 1"),
            check("float local\\d+ = local\\d"),
            check("local\\d+ = 0"),
            check("function\\d\\(local\\d+\\)")
        )
    }

    @Test
    func While() {
        testCompilation(file("while.wgsl"))
    }

    @Test
    func FragDepthModes() {
        testCompilation(
            "@fragment fn fragLess() -> @builtin(frag_depth, less) f32 { return 0.5; }\n",
            checkLiteral("[[depth(less)]]")
        )

        testCompilation(
            "@fragment fn fragGreater() -> @builtin(frag_depth, greater) f32 { return 0.5; }\n",
            checkLiteral("[[depth(greater)]]")
        )
    }

    @Test
    func TextureAndSamplerLet() {
        testCompilation(
            "requires texture_and_sampler_let;\n"
                + "@group(0) @binding(0) var tex: texture_2d<f32>;\n"
                + "@group(0) @binding(1) var samp: sampler;\n"
                + "fn sampleHelper(t: texture_2d<f32>, s: sampler) -> vec4f {\n"
                + "    let tl = t;\n"
                + "    let sl = s;\n"
                + "    return textureSample(tl, sl, vec2f(0.5));\n"
                + "}\n"
                + "@fragment fn main() -> @location(0) vec4f {\n"
                + "    let t = tex;\n"
                + "    let s = samp;\n"
                + "    return textureSample(t, s, vec2f(0.25)) + sampleHelper(t, s);\n"
                + "}\n",
            check("function\\d+\\("),
            checkLiteral(".sample(")
        )
    }

    @Test
    func LinearIndexing() {
        testCompilation(
            "requires linear_indexing;\n"
                + "@group(0) @binding(0) var<storage, read_write> out: array<u32>;\n"
                + "@compute @workgroup_size(4, 2, 1)\n"
                + "fn main(@builtin(workgroup_index) wi: u32, @builtin(global_invocation_index) gi: u32, @builtin(workgroup_id) wid: vec3u) {\n"
                + "    out[gi] = wi + wid.x;\n"
                + "}\n",
            checkLiteral("vec<unsigned, 3> __wgslNumWorkgroups [[threadgroups_per_grid]]"),
            checkLiteral("vec<unsigned, 3> __wgslGlobalInvocationId [[thread_position_in_grid]]"),
            checkLiteral("vec<unsigned, 3> __wgslThreadsPerThreadgroup [[threads_per_threadgroup]]"),
            check("unsigned __wgslWorkgroupIndex = \\(\\(\\(\\(parameter\\d+\\.z \\* __wgslNumWorkgroups\\.y\\)"),
            checkLiteral(
                "unsigned __wgslGlobalInvocationIndex = ((((__wgslGlobalInvocationId.z * (__wgslNumWorkgroups.y * __wgslThreadsPerThreadgroup.y)) + __wgslGlobalInvocationId.y) * (__wgslNumWorkgroups.x * __wgslThreadsPerThreadgroup.x)) + __wgslGlobalInvocationId.x);"
            )
        )
        expectTypeError(
            "@compute @workgroup_size(1) fn main(@builtin(threads_per_threadgroup) t: vec3u) { }",
            "Unknown builtin value. Expected 'clip_distances', 'vertex_index', 'instance_index', 'position', 'primitive_index', 'front_facing', 'frag_depth', 'sample_index', 'sample_mask', 'local_invocation_id', 'local_invocation_index', 'global_invocation_id', 'global_invocation_index', 'workgroup_id', 'workgroup_index' or 'num_workgroups'"
        )
    }

    @Test
    func SwizzleCompoundAssignment() {
        testCompilation(
            "requires swizzle_assignment;\n"
                + "struct StorageVec3 { v: vec3<i32> }\n"
                + "@group(0) @binding(0) var<storage, read_write> buf: StorageVec3;\n"
                + "@compute @workgroup_size(1)\n"
                + "fn main() {\n"
                + "    var v = vec4<i32>(1, 2, 3, 4);\n"
                + "    v.zx = vec2<i32>(9, 8);\n"
                + "    buf.v.zx = vec2<i32>(7, 6);\n"
                + "    let idx = u32(v.x) & 1u;\n"
                + "    v.zyx[idx] = 11;\n"
                + "    buf.v.zyx[idx] = 12;\n"
                + "    v.x += 1;\n"
                + "    v.yz += vec2<i32>(10, 20);\n"
                + "    v.xw -= vec2<i32>(3, 4);\n"
                + "    v.zy *= vec2<i32>(2, 3);\n"
                + "    v.xy /= vec2<i32>(2, 1);\n"
                + "    v.zw %= vec2<i32>(5, 3);\n"
                + "    var f = vec3<f32>(4.0, 5.0, 6.0);\n"
                + "    f.xz %= vec2<f32>(1.5, 2.5);\n"
                + "    buf.v.y *= 2;\n"
                + "    buf.v.xz += vec2<i32>(v.x, i32(f.x));\n"
                + "}\n",
            checkLiteral("__wgslSwizzleTarget"),
            checkLiteral("array<unsigned, 3>"),
            checkLiteral("__wgslAddInt"),
            checkLiteral("__wgslSubInt"),
            checkLiteral("__wgslMulInt"),
            checkLiteral("__wgslDiv"),
            checkLiteral("__wgslMod"),
            checkLiteral("fmod")
        )
    }

    @Test
    func ASTMemoryFootprintAndSharing() {
        let run = onCompileThread { compileThread -> (footprints: [Int], msl: [String])? in
            let small: CheckedModule
            switch compileThread.staticCheck(wtfSource("@compute @workgroup_size(1) fn main() { }")) {
            case .success(let value):
                small = value
            default:
                return nil
            }
            var footprints = [small.memoryFootprint]
            var msl: [String] = []

            let constArrayShader =
                "const kTable = array<vec4f, 1024>();\n"
                + "@group(0) @binding(0) var<storage, read_write> outBuf: vec4f;\n"
                + "@compute @workgroup_size(1)\n"
                + "fn main(@builtin(global_invocation_id) id: vec3u) {\n"
                + "    let i = id.x & 255u;\n"
                + "    outBuf = kTable[i] + kTable[i + 1u] + kTable[i + 2u] + kTable[i + 3u];\n"
                + "}\n"
            var arrayCheck: CheckedModule
            switch compileThread.staticCheck(wtfSource(constArrayShader)) {
            case .success(let value):
                arrayCheck = value
            default:
                return nil
            }
            footprints.append(arrayCheck.memoryFootprint)

            for _ in 0..<3 {
                var rolledBack: CheckedModule
                switch compileThread.prepare(arrayCheck) {
                case .failed(_, let module):
                    Issue.record("prepare failed")
                    rolledBack = module
                case .prepared(let prepared):
                    switch compileThread.generate(prepared) {
                    case .failed(_, let module):
                        Issue.record("generate failed")
                        rolledBack = module
                    case .generated(let library, let module):
                        msl.append(library.msl.string)
                        rolledBack = module
                    }
                }
                footprints.append(rolledBack.memoryFootprint)
                arrayCheck = rolledBack
            }
            return (footprints, msl)
        }
        guard let (footprints, msl) = run else {
            Issue.record("staticCheck failed")
            return
        }
        let smallFootprint = footprints[0]
        let arrayFootprint = footprints[1]
        #expect(smallFootprint > 0)
        #expect(smallFootprint < 65536)
        #expect(arrayFootprint > smallFootprint + 1024 * MemoryLayout<ConstantValue>.stride)
        #expect(arrayFootprint < smallFootprint + 2 * 1024 * (5 * MemoryLayout<ConstantValue>.stride + 32))
        #expect(footprints[3] == footprints[2])
        #expect(footprints[4] == footprints[2])
        #expect(msl.count == 3)
        for source in msl {
            if case .failure(let error) = metalCompile(source, appleGPUFamily: 8) {
                Issue.record(error, "Metal compilation failed")
            }
        }
    }

    @Test
    func ConcurrentStaticCheck() {
        let failures = Atomic<Int>(0)
        DispatchQueue.concurrentPerform(iterations: 8) { t in
            let configuration = Configuration(supportedExtensions: .f16)
            for i in 0..<32 {
                let validCode =
                    "enable f16;\n"
                    + "@group(0) @binding(0) var<storage, read_write> outBuf: vec4f;\n"
                    + "@compute @workgroup_size(1) fn main(@builtin(global_invocation_id) id: vec3u) {\n"
                    + "    let a = frexp(vec4f(f32(id.x + \(t * 32 + i)u)));\n"
                    + "    let b = modf(vec4h(1.5h));\n"
                    + "    outBuf = clamp(a.fract + vec4f(b.whole), vec4f(0.0), vec4f(1.0));\n"
                    + "}\n"
                let invalidCode = "@compute @workgroup_size(1) fn main() { let x: i32 = 1.5; }"
                let ok = onCompileThread { compileThread -> Bool in
                    if case .success = compileThread.staticCheck(wtfSource(validCode), configuration: configuration) {
                        return true
                    }
                    return false
                }
                if !ok {
                    failures.add(1, ordering: .relaxed)
                }
                let bad = onCompileThread { compileThread -> Bool in
                    if case .failure = compileThread.staticCheck(wtfSource(invalidCode), configuration: configuration) {
                        return true
                    }
                    return false
                }
                if !bad {
                    failures.add(1, ordering: .relaxed)
                }
            }
        }
        #expect(failures.load(ordering: .relaxed) == 0)
    }

    // Swift-only: Configuration.supportedExtensions, when set, replaces the features in the enable-directive check.
    @Test
    func SupportedExtensionsReplaceFeatures() {
        let source = "enable f16;\n@compute @workgroup_size(1) fn main() { let x = 1h; _ = x; }"
        func errors(_ configuration: Configuration) -> [String]? {
            onCompileThread { compileThread -> [String]? in
                switch compileThread.staticCheck(wtfSource(source), configuration: configuration) {
                case .success:
                    return nil
                case .failure(let failedCheck):
                    return failedCheck.errors.map(\.message)
                }
            }
        }
        #expect(errors(Configuration(supportedFeatures: .shaderF16)) == nil)
        #expect(errors(Configuration(supportedExtensions: .f16)) == nil)
        #expect(
            errors(Configuration(supportedFeatures: .shaderF16, supportedExtensions: [])) == [
                "Extension 'f16' requires feature 'shader-f16' which is not enabled on this device"
            ]
        )
        #expect(
            errors(Configuration(supportedFeatures: .shaderF16, supportedExtensions: .subgroups)) == [
                "Extension 'f16' requires feature 'shader-f16' which is not enabled on this device"
            ]
        )
    }

    @Test
    func BufferViewCalleeReadsAndSideEffects() {
        let shaderSource =
            "requires buffer_view;\n"
            + "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
            + "@group(0) @binding(1) var<storage, read_write> counter: atomic<u32>;\n"
            + "fn nextOffset() -> u32 { return atomicAdd(&counter, 4u); }\n"
            + "fn readFirst(tag: u32, p: ptr<storage, array<u32>, read_write>) -> u32 { return tag + (*p)[0]; }\n"
            + "fn leafView() { *bufferView<vec4<u32>>(&globalBuf, 0u) = vec4<u32>(1u); }\n"
            + "fn midHelper() { leafView(); }\n"
            + "@compute @workgroup_size(1) fn ep1() { midHelper(); }\n"
            + "@compute @workgroup_size(1) fn ep2() {\n"
            + "    midHelper();\n"
            + "    var i = 0u;\n"
            + "    while ((*bufferArrayView<array<u32>>(&globalBuf, nextOffset(), 16u))[i] != 0u) { break; }\n"
            + "    let v = (*bufferArrayView<array<u32>>(&globalBuf, nextOffset(), nextOffset()))[0];\n"
            + "    let w = readFirst(nextOffset(), bufferArrayView<array<u32>>(&globalBuf, nextOffset(), 16u));\n"
            + "    let x = nextOffset() + (*bufferView<u32>(&globalBuf, nextOffset()));\n"
            + "    *bufferView<u32>(&globalBuf, 0u) = v + w + x;\n"
            + "}\n"
        testCompilation(
            shaderSource,
            checkLiteral("__wgslBufferArrayViewBounds"),
            checkLiteral("__wgslArg")
        )

        // ep2 still inherits the transitive callee minBindingSize after ep1 already visited midHelper.
        let ep2Layout = defaultLayout(shaderSource, entryPoint: "ep2")
        #expect(ep2Layout?.bindGroupLayouts.count == 1)
        #expect(bufferLayout(ep2Layout, webBinding: 0)?.minBindingSize == 16)

        // An unsized buffer's minimum binding size propagates across forward-declared callees.
        let layout = defaultLayout(
            "requires buffer_view;\n"
                + "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
                + "@compute @workgroup_size(1) fn main() { midForward(&globalBuf); }\n"
                + "fn midForward(p: ptr<storage, buffer, read_write>) { leafForward(p); }\n"
                + "fn leafForward(q: ptr<storage, buffer, read_write>) {\n"
                + "    *bufferView<mat4x4<f32>>(q, 0u) = mat4x4<f32>();\n"
                + "}\n",
            entryPoint: "main"
        )
        #expect(layout?.bindGroupLayouts.count == 1)
        guard case .buffer(let firstBuffer) = layout?.bindGroupLayouts.first?.entries.first?.bindingMember else {
            Issue.record("the first entry is not a buffer")
            return
        }
        #expect(firstBuffer.minBindingSize == 64)
    }

    @Test
    func BufferViewScopedMinBindingSize() {
        let layout = defaultLayout(
            "requires buffer_view;\n"
                + "@group(0) @binding(0) var<storage, read_write> big: buffer;\n"
                + "@group(0) @binding(1) var<storage, read_write> decoy: buffer;\n"
                + "fn f(p: ptr<storage, buffer, read_write>) {\n"
                + "    loop { let p = &decoy; break; }\n"
                + "    *bufferView<array<vec4<u32>, 16>>(p, 0u) = array<vec4<u32>, 16>();\n"
                + "}\n"
                + "fn g(p: ptr<storage, buffer, read_write>) {\n"
                + "    let a = p;\n"
                + "    {\n"
                + "        let p = &decoy;\n"
                + "        *bufferView<array<vec4<u32>, 32>>(a, 0u) = array<vec4<u32>, 32>();\n"
                + "    }\n"
                + "}\n"
                + "@compute @workgroup_size(1) fn main() {\n"
                + "    f(&big);\n"
                + "    g(&big);\n"
                + "    *bufferView<u32>(&decoy, 0u) = 1u;\n"
                + "}\n",
            entryPoint: "main"
        )
        #expect(layout?.bindGroupLayouts.count == 1)
        #expect(bufferLayout(layout, webBinding: 0)?.minBindingSize == 512)
        #expect(bufferLayout(layout, webBinding: 1)?.minBindingSize == 4)
    }

    @Test
    func BufferViewPaddingSafeMatrixAndVec3() {
        testCompilation(
            "requires buffer_view;\n"
                + "@group(0) @binding(0) var<storage, read_write> b: buffer;\n"
                + "@compute @workgroup_size(1) fn main() {\n"
                + "    let m = mat3x3<f32>(vec3<f32>(1.0), vec3<f32>(2.0), vec3<f32>(3.0));\n"
                + "    *bufferView<mat3x3<f32>>(&b, 0u) = m;\n"
                + "    let arr = array<vec3<f32>, 2>(vec3<f32>(4.0), vec3<f32>(5.0));\n"
                + "    *bufferView<array<vec3<f32>, 2>>(&b, 64u) = arr;\n"
                + "    (*bufferView<array<vec3<f32>, 2>>(&b, 64u))[0] = vec3<f32>(6.0);\n"
                + "    (*bufferView<mat3x3<f32>>(&b, 0u))[1] = vec3<f32>(7.0);\n"
                + "}\n",
            checkLiteral(".columns[0].x"),
            checkLiteral("__padIdx0"),
            checkLiteral("(*__wgslAssignDst).x = __wgslAssignSrc.x")
        )
    }

    @Test
    func ArrayLengthWithHeaderDoesNotEnableBufferView() {
        let metalSource = generatedSource(
            "struct S { header: u32, arr: array<u32> };\n"
                + "@group(0) @binding(0) var<storage, read_write> s: S;\n"
                + "@compute @workgroup_size(1) fn main() {\n"
                + "    s.header = arrayLength(&s.arr);\n"
                + "}\n"
        )
        #expect(metalSource?.contains("__wgslSubSatU32") == true)
        #expect(metalSource?.contains("__wgsl_may_alias") == false)
    }

    @Test
    func ImmediateAddressSpaceStructPacking() {
        testCompilation(
            "requires immediate_address_space;\n"
                + "struct ImmediateData {\n"
                + "    v: vec3<f32>,\n"
                + "    s: f32,\n"
                + "    m: mat2x3<f32>,\n"
                + "}\n"
                + "var<immediate> imm: ImmediateData;\n"
                + "@group(0) @binding(0) var<storage, read_write> out: vec3<f32>;\n"
                + "fn readMatrixColumn(p: ptr<immediate, ImmediateData>) -> vec3<f32> {\n"
                + "    return (*p).v + (*p).m[1];\n"
                + "}\n"
                + "@compute @workgroup_size(1)\n"
                + "fn main() {\n"
                + "    out = imm.v * imm.s + imm.m[0] + readMatrixColumn(&imm);\n"
                + "}\n",
            checkLiteral("packed_float3"),
            checkLiteral("[[buffer(9)]]")
        )
    }

    @Test
    func BufferViewPackedBoundsPreserved() {
        func compileAndExtractEntryPoint(_ wgsl: String, sourceLocation: SourceLocation = #_sourceLocation) -> String {
            guard let msl = generatedSource(wgsl) else {
                Issue.record("generation failed", sourceLocation: sourceLocation)
                return ""
            }
            if case .failure(let error) = metalCompile(msl) {
                Issue.record("Metal compilation failed: \(error)", sourceLocation: sourceLocation)
            }
            guard let kernel = msl.range(of: "[[kernel]]") else {
                Issue.record("no [[kernel]] in the MSL", sourceLocation: sourceLocation)
                return ""
            }
            return String(msl[kernel.lowerBound...])
        }

        func occurrences(of needle: String, in haystack: String) -> Int {
            haystack.components(separatedBy: needle).count - 1
        }

        // Reading a packed vec3 element from a bufferArrayView must keep the __wgsl_bv_bounds scope
        // after wrapping the IndexAccessExpression in __unpack, evaluating nextOffset() once.
        do {
            let entryPoint = compileAndExtractEntryPoint(
                "requires buffer_view;\n"
                    + "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
                    + "@group(0) @binding(1) var<storage, read_write> counter: atomic<u32>;\n"
                    + "@group(0) @binding(2) var<storage, read_write> idx: u32;\n"
                    + "@group(0) @binding(3) var<storage, read_write> outv: vec3<f32>;\n"
                    + "fn nextOffset() -> u32 { return atomicAdd(&counter, 16u); }\n"
                    + "@compute @workgroup_size(1) fn main() {\n"
                    + "    let i = idx;\n"
                    + "    let v = (*bufferArrayView<array<vec3<f32>>>(&globalBuf, nextOffset(), 16u))[i];\n"
                    + "    outv = v;\n"
                    + "}\n"
            )
            #expect(entryPoint.contains("__wgsl_bv_bounds __wgslBV0 = __wgslBufferArrayViewBounds("))
            #expect(entryPoint.contains("__wgslBV0.offset"))
            #expect(entryPoint.contains("__wgslBV0.size"))
            #expect(!entryPoint.contains("__wgslBufferArrayViewOffset("))
            #expect(!entryPoint.contains("__wgslBufferArrayViewSize("))
            #expect(occurrences(of: "function0(", in: entryPoint) == 1)
        }

        // Packed struct, fixed-size vec3 array, swizzle, and bufferView struct with runtime vec3 array.
        do {
            let entryPoint = compileAndExtractEntryPoint(
                "requires buffer_view;\n"
                    + "struct S { v: vec3<f32> };\n"
                    + "struct WithRuntime { header: u32, data: array<vec3<f32>> };\n"
                    + "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
                    + "@group(0) @binding(1) var<storage, read_write> counter: atomic<u32>;\n"
                    + "@group(0) @binding(2) var<storage, read_write> idx: u32;\n"
                    + "@group(0) @binding(3) var<storage, read_write> outv: vec3<f32>;\n"
                    + "fn nextOffset() -> u32 { return atomicAdd(&counter, 16u); }\n"
                    + "@compute @workgroup_size(1) fn main() {\n"
                    + "    let i = idx;\n"
                    + "    let s = (*bufferArrayView<array<S>>(&globalBuf, nextOffset(), 16u))[i];\n"
                    + "    let a = (*bufferArrayView<array<array<vec3<f32>, 2>>>(&globalBuf, nextOffset(), 32u))[i];\n"
                    + "    let sw = (*bufferArrayView<array<vec3<f32>>>(&globalBuf, nextOffset(), 16u))[i].xy;\n"
                    + "    let r = (*bufferView<WithRuntime>(&globalBuf, nextOffset())).data[i];\n"
                    + "    outv = s.v + a[0] + vec3<f32>(sw, 0.0) + r;\n"
                    + "}\n"
            )
            #expect(entryPoint.contains("__wgslBufferArrayViewBounds("))
            #expect(entryPoint.contains("__wgslBufferViewBounds("))
            #expect(!entryPoint.contains("__wgslBufferArrayViewOffset("))
            #expect(!entryPoint.contains("__wgslBufferArrayViewSize("))
            #expect(!entryPoint.contains("__wgslBufferViewOffset("))
            #expect(!entryPoint.contains("__wgslBufferViewSize("))
        }
        // CallExpression wrapped in __pack must retain its bound buffer views, and nested packed
        // bufferArrayView arguments must not be double-unpacked.
        do {
            let entryPoint = compileAndExtractEntryPoint(
                "requires buffer_view;\n"
                    + "struct S { v: vec3<f32> };\n"
                    + "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
                    + "@group(0) @binding(1) var<storage, read_write> counter: atomic<u32>;\n"
                    + "@group(0) @binding(2) var<storage, read_write> outS: S;\n"
                    + "fn nextOffset() -> u32 { return atomicAdd(&counter, 16u); }\n"
                    + "fn readStruct(p: ptr<storage, array<u32>, read_write>) -> S {\n"
                    + "    return S(vec3<f32>(f32((*p)[0]), f32(arrayLength(p)), 0.0));\n"
                    + "}\n"
                    + "@compute @workgroup_size(1) fn main() {\n"
                    + "    outS = readStruct(bufferArrayView<array<u32>>(&globalBuf, "
                    + "u32((*bufferArrayView<array<vec3<f32>>>(&globalBuf, nextOffset(), 16u))[0].xy.x), 16u));\n"
                    + "}\n"
            )
            #expect(occurrences(of: "__wgslBufferArrayViewBounds(", in: entryPoint) == 2)
            #expect(occurrences(of: "function0(", in: entryPoint) == 1)
            #expect(!entryPoint.contains("__wgslBufferArrayViewOffset("))
            #expect(!entryPoint.contains("__wgslBufferArrayViewSize("))
            #expect(!entryPoint.contains("__unpack(__unpack("))
        }

        // A packed global used in the offset expression of a bufferArrayView passed to a call
        // must still be unpacked once (and not double-unpacked) when bounds-size packing is skipped.
        do {
            let entryPoint = compileAndExtractEntryPoint(
                "requires buffer_view;\n"
                    + "struct S { v: vec3<f32> };\n"
                    + "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
                    + "@group(0) @binding(1) var<storage, read_write> offsetSrc: S;\n"
                    + "@group(0) @binding(2) var<storage, read_write> outS: S;\n"
                    + "fn extractOffset(s: S) -> u32 { return u32(s.v.x); }\n"
                    + "fn readStruct(p: ptr<storage, array<u32>, read_write>) -> S {\n"
                    + "    return S(vec3<f32>(f32((*p)[0]), f32(arrayLength(p)), 0.0));\n"
                    + "}\n"
                    + "@compute @workgroup_size(1) fn main() {\n"
                    + "    outS = readStruct(bufferArrayView<array<u32>>(&globalBuf, extractOffset(offsetSrc), 16u));\n"
                    + "}\n"
            )
            #expect(entryPoint.contains("__wgsl_bv_bounds __wgslBV0 = __wgslBufferArrayViewBounds("))
            #expect(entryPoint.contains("__unpack("))
            #expect(!entryPoint.contains("__unpack(__unpack("))
            #expect(!entryPoint.contains("__wgslBufferArrayViewOffset("))
            #expect(!entryPoint.contains("__wgslBufferArrayViewSize("))
        }
    }
}

/// The default layout prepare computes for `entryPoint`, or nil when a step fails.
private func defaultLayout(_ wgsl: String, entryPoint: String) -> PipelineLayout? {
    onCompileThread { compileThread -> PipelineLayout? in
        let successfulCheck: CheckedModule
        switch compileThread.staticCheck(wtfSource(wgsl)) {
        case .success(let value):
            successfulCheck = value
        default:
            return nil
        }
        let prepareResult: PreparedModule
        switch compileThread.prepare(successfulCheck) {
        case .prepared(let value):
            prepareResult = value
        default:
            return nil
        }
        return prepareResult.entryPoint(named: Name(entryPoint))?.defaultLayout
    }
}

/// The buffer layout of the entry with `webBinding` in the first bind group of `layout`, if there is one.
private func bufferLayout(_ layout: PipelineLayout?, webBinding: UInt32) -> BufferBindingLayout? {
    var result: BufferBindingLayout?
    for entry in layout?.bindGroupLayouts.first?.entries ?? [] where entry.webBinding == webBinding {
        if case .buffer(let buffer) = entry.bindingMember {
            result = buffer
        }
    }
    return result
}

/// The MSL generate produces without compiling it, or nil when a step fails.
private func generatedSource(_ wgsl: String) -> String? {
    onCompileThread { compileThread -> String? in
        let successfulCheck: CheckedModule
        switch compileThread.staticCheck(wtfSource(wgsl)) {
        case .success(let value):
            successfulCheck = value
        default:
            return nil
        }
        let prepareResult: PreparedModule
        switch compileThread.prepare(successfulCheck) {
        case .prepared(let value):
            prepareResult = value
        default:
            return nil
        }
        guard case .generated(let library, _) = compileThread.generate(prepareResult) else {
            return nil
        }
        return library.msl.string
    }
}
