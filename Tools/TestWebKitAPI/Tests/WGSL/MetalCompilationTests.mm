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

#import "config.h"

#import "AST.h"
#import "Lexer.h"
#import "Parser.h"
#import "TestWGSLAPI.h"
#import <JavaScriptCore/InitializeThreading.h>
#import <thread>
#import <wtf/Assertions.h>

namespace TestWGSLAPI {

template<typename... Checks>
static void testCompilation(const String& wgsl, Checks&&... checks)
{
    auto staticCheckResult = staticCheck(wgsl);
    EXPECT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(staticCheckResult));
    auto& successfulCheck = std::get<WGSL::SuccessfulCheck>(staticCheckResult);

    auto maybePrepareResult = prepare(successfulCheck);
    EXPECT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepareResult));
    auto& prepareResult = std::get<WGSL::PrepareResult>(maybePrepareResult);

    auto generationResult = generate(successfulCheck, prepareResult);
    EXPECT_TRUE(std::holds_alternative<String>(generationResult));
    auto msl = std::get<String>(generationResult);

    auto metalCompilationResult = metalCompile(msl);
    EXPECT_TRUE(std::holds_alternative<id<MTLLibrary>>(metalCompilationResult));

    auto library = std::get<id<MTLLibrary>>(metalCompilationResult);
    EXPECT_TRUE(library != nil);

    performChecks(std::get<String>(generationResult), std::forward<Checks>(checks)...);
}

template<typename... Checks>
static void testCompilationForAppleGPUFamily(unsigned appleGPUFamily, const String& wgsl, Checks&&... checks)
{
    auto staticCheckResult = staticCheck(wgsl);
    EXPECT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(staticCheckResult));
    auto& successfulCheck = std::get<WGSL::SuccessfulCheck>(staticCheckResult);

    auto maybePrepareResult = prepare(successfulCheck);
    EXPECT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepareResult));
    auto& prepareResult = std::get<WGSL::PrepareResult>(maybePrepareResult);

    auto generationResult = generate(successfulCheck, prepareResult, WGSL::DeviceState { .appleGPUFamily = appleGPUFamily });
    EXPECT_TRUE(std::holds_alternative<String>(generationResult));
    auto msl = std::get<String>(generationResult);

    auto metalCompilationResult = metalCompile(msl, appleGPUFamily);
    EXPECT_TRUE(std::holds_alternative<id<MTLLibrary>>(metalCompilationResult));

    auto library = std::get<id<MTLLibrary>>(metalCompilationResult);
    EXPECT_TRUE(library != nil);

    performChecks(std::get<String>(generationResult), std::forward<Checks>(checks)...);
}

static void expectPrepareError(const String& wgsl, const String& errorMessage)
{
    auto staticCheckResult = staticCheck(wgsl);
    EXPECT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(staticCheckResult));
    auto& successfulCheck = std::get<WGSL::SuccessfulCheck>(staticCheckResult);

    auto maybePrepareResult = prepare(successfulCheck);
    EXPECT_TRUE(std::holds_alternative<WGSL::Error>(maybePrepareResult));
    auto error = std::get<WGSL::Error>(maybePrepareResult);
    EXPECT_EQ(String { error.message() }, errorMessage);
}

static void expectGenerateError(const String& wgsl, const String& errorMessage)
{
    auto staticCheckResult = staticCheck(wgsl);
    EXPECT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(staticCheckResult));
    auto& successfulCheck = std::get<WGSL::SuccessfulCheck>(staticCheckResult);

    auto maybePrepareResult = prepare(successfulCheck);
    EXPECT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepareResult));
    auto& prepareResult = std::get<WGSL::PrepareResult>(maybePrepareResult);

    auto generationResult = generate(successfulCheck, prepareResult);
    EXPECT_TRUE(std::holds_alternative<WGSL::Error>(generationResult));

    auto error = std::get<WGSL::Error>(generationResult);
    EXPECT_EQ(String { error.message() }, errorMessage);
}

static void expectNoGenerateError(const String& wgsl)
{
    auto staticCheckResult = staticCheck(wgsl);
    EXPECT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(staticCheckResult));
    auto& successfulCheck = std::get<WGSL::SuccessfulCheck>(staticCheckResult);

    auto maybePrepareResult = prepare(successfulCheck);
    EXPECT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepareResult));
    auto& prepareResult = std::get<WGSL::PrepareResult>(maybePrepareResult);

    auto generationResult = generate(successfulCheck, prepareResult);
    EXPECT_TRUE(std::holds_alternative<String>(generationResult));
}

class WGSLMetalCompilationTests : public testing::Test {
protected:
    static void SetUpTestSuite()
    {
        JSC::initialize();
    }
};

TEST_F(WGSLMetalCompilationTests, Empty)
{
    testCompilation(""_s);
}

TEST_F(WGSLMetalCompilationTests, ReturnTypePromotion)
{
    testCompilation(
        "fn testScalarPromotion() -> f32"
        "{"
        "    return 0;"
        "}"

        "fn testVectorPromotion() -> vec3f"
        "{"
        "    return vec3(0);"
        "}"

        "@compute"
        "@workgroup_size(1, 1, 1)"
        "fn main() {"
        "    _ = testScalarPromotion();"
        "    _ = testVectorPromotion();"
        "}"_s);
}

TEST_F(WGSLMetalCompilationTests, ConstantFunctionNotInOutput)
{
    testCompilation(
        "@compute @workgroup_size(1)"
        "fn main()"
        "{"
        "  const a = pow(2, 2);"
        "  _ = a;"
        "}"_s,
        checkNot("pow\\(.*\\)"_s),
        checkNot("float .* = \\d"_s),
        checkLiteral("(void)(4.)"_s));

}

TEST_F(WGSLMetalCompilationTests, BuiltinAliases)
{
    testCompilation(file("aliases.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, AccessExpression)
{
    testCompilation(file("access-expression.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ArrayAliasConstructor)
{
    testCompilation(file("array-alias-constructor.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ArrayCountExpression)
{
    testCompilation(file("array-count-expression.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ArrayLengthPointer)
{
    testCompilation(file("array-length-pointer.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ArrayLengthPointer2)
{
    testCompilation(file("array-length-pointer2.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ArrayLengthUnorderd)
{
    testCompilation(file("array-length-unordered.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ArrayLength)
{
    testCompilation(file("array-length.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ArrayPrimitiveStruct)
{
    testCompilation(file("array-primitive-struct.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ArrayVec3)
{
    testCompilation(file("array-vec3.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Atomics)
{
    testCompilation(file("atomics.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Attributes)
{
    testCompilation(file("attributes.wgsl"_s));

    testCompilation("struct S { @builtin(position) @invariant value : vec4f };"
        "@vertex fn main() -> S { return S(vec4<f32>()); }"_s,
        checkLiteral("[[invariant]]"_s));

    testCompilation("@vertex fn main() -> @invariant @builtin(position) vec4<f32> { return vec4<f32>(); }"_s,
        checkLiteral("[[invariant]]"_s));
}

TEST_F(WGSLMetalCompilationTests, BindingUIntMax)
{
    testCompilation(file("binding-uint-max.wgsl"_s));
}
TEST_F(WGSLMetalCompilationTests, Concretization)
{
    // Test variable inialization
    testCompilation(fn(
        "let x1: u32 = 0;"
        "let x2: vec2<u32> = vec2(0, 0);"
        "let x3: f32 = 0;"
        "let x4: f32 = 0.0;"
        "var v1 = vec2(0.0);"
        "v1 = vec2f(0);"_s));

    // Test concretization of arguments
    testCompilation(fn("let x = 0u + vec2(0, 0);"_s), checkLiteral("= vec<unsigned, 2>(0u, 0u);"_s));
    testCompilation(fn("let x = 0i + vec2(0, 0);"_s), checkLiteral("= vec<int, 2>(0, 0);"_s));
    testCompilation(fn("let x = 0f + vec2(0, 0);"_s), checkLiteral("= vec<float, 2>(0., 0.);"_s));

    // Test array concretization
    testCompilation(fn("let x = array<vec2<i32>, 1>(vec2(0, 0));"_s), checkLiteral("vec<int, 2>(0, 0)"_s));
    testCompilation(fn("let x = array<vec2<f32>, 1>(vec2(0, 0));"_s), checkLiteral("vec<float, 2>(0., 0.)"_s));
    testCompilation(fn("let x = array(vec2(0, 0), vec2(0.0, 0.0));"_s),
        checkLiteral("vec<float, 2>(0., 0.),"_s),
        checkLiteral("vec<float, 2>(0., 0.),"_s));
    testCompilation(fn("let x = array(vec2(0, 0), vec2(0u, 0u));"_s),
        checkLiteral("vec<unsigned, 2>(0u, 0u),"_s),
        checkLiteral("vec<unsigned, 2>(0u, 0u),"_s));

    // Test initializer concretization
    testCompilation(fn("let x = vec2(0, 0);"_s), checkLiteral(" = vec<int, 2>(0, 0);"_s));
    testCompilation(fn("let x : vec2<u32> = vec2(0, 0);"_s), checkLiteral(" = vec<unsigned, 2>(0u, 0u);"_s));

    // Test atomic materialization
    testCompilation(
        "@group(0) @binding(0) var<storage, read_write> a: array<atomic<i32>>;"
        "@compute @workgroup_size(1)"
        "fn testArrayAccessMaterialization()"
        "{"
        "    let i = 0;"
        "    let x = atomicLoad(&a[i]);"
        "}"_s);
}

TEST_F(WGSLMetalCompilationTests, ConstAssert)
{
    testCompilation(file("const-assert.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ConstantMatrix)
{
    testCompilation(fn(
        "let x = determinant(mat4x4("
        "    15,2,34,4,"
        "    18,2,3,4,"
        "    1,72,32,4,"
        "    17,2,3,4,"
        "));"_s),
        checkLiteral("8680"_s));

    testCompilation(fn(
        "let y = determinant(mat4x4("
        "    vec4(15,2,34,4),"
        "    vec4(18,2,3,4),"
        "    vec4(1,72,32,4),"
        "    vec4(17,2,3,4),"
        "));"_s),
        checkLiteral("8680"_s));


    testCompilation(fn(
        "const m2 = mat2x2("
        "  1,2,"
        "  3,4,"
        ");"
        "let tm2 = transpose(m2);"_s),
        checkLiteral("1., 3., 2., 4."_s));

    testCompilation(fn(
        "let tm3 = transpose(mat3x3("
        "    1,2,3,"
        "    4,5,6,"
        "    7,8,9,"
        "));"_s),
        checkLiteral("1., 4., 7., 2., 5., 8., 3., 6., 9."_s));

    testCompilation(fn(
        "const m2 = mat2x2("
        "  1,2,"
        "  3,4,"
        ");"
        "let x0 = m2 * 2;"_s),
        checkLiteral("2., 4., 6., 8."_s));

    testCompilation(fn(
        "const m2x3 = mat2x3("
        "    1,2,3,"
        "    4,5,6"
        ");"
        "let x1 = transpose(m2x3);"_s),
        checkLiteral("1., 4., 2., 5., 3., 6."_s));

    testCompilation(fn(
        "const m2x3 = mat2x3("
        "    1,2,3,"
        "    4,5,6"
        ");"
        "let x2 = m2x3 * vec2(2);"_s),
        checkLiteral("10., 14., 18."_s));

    testCompilation(fn(
        "const m2x3 = mat2x3("
        "    1,2,3,"
        "    4,5,6"
        ");"
        "let x3 = vec3(2) * m2x3;"_s),
        checkLiteral("12., 30."_s));

    testCompilation(fn(
        "let x4 = dot(vec3(1,2,3), vec3(4,5,6));"_s),
        checkLiteral("32"_s));

    testCompilation(fn(
        "let x5 = mat3x2(1,2,3,4,5,6) * mat4x3(12,11,10,9,8,7,6,5,4,3,2,1);"_s),
        checkLiteral("95., 128., 68., 92., 41., 56., 14., 20."_s));
}

TEST_F(WGSLMetalCompilationTests, ConstantsUtf16)
{
    testCompilation(file("constants-utf16.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ConstantsUtf8)
{
    testCompilation(file("constants-utf8.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Division)
{
    testCompilation(file("division.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, For)
{
    testCompilation(file("for.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, FragmentOutput)
{
    testCompilation(file("fragment-output.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, FuzzerTests)
{
    testCompilation(file("fuzz-127229681.wgsl"_s));
    testCompilation(file("fuzz-128785160.wgsl"_s));
    testCompilation(file("fuzz-130082002.wgsl"_s));
    testCompilation(file("fuzz-130088292.wgsl"_s));
    testCompilation(file("fuzz-130092499.wgsl"_s));
    testCompilation(file("fuzz-166715941.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, GlobalConstantVector)
{
    testCompilation(file("global-constant-vector.wgsl"_s),
        check("vec<float, 4> local0 = vec<float, 4>\\(0\\., 0\\., 0\\., 0\\.\\)"_s),
        check("\\(void\\)\\(local\\d+\\[__wgslMin\\(unsigned\\(0\\), \\(4u - 1u\\)\\)\\]"_s));
}

TEST_F(WGSLMetalCompilationTests, GlobalOrdering)
{
    testCompilation(file("global-ordering.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, GlobalSameBinding)
{
    testCompilation(file("global-same-binding.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, InlineLargeAggregateReturns)
{
    auto shader = makeString(
        "struct Big { v : array<vec4<u32>, 8> }"
        "struct Small { v : array<vec4<u32>, 2> }"
        "@group(0) @binding(0) var<storage, read> input : array<Big>;"
        "@group(0) @binding(1) var<storage, read_write> output : array<Big>;"
        "fn combineBig(a : Big, b : Big) -> Big { var r = a; for (var i = 0u; i < 8u; i++) { r.v[i] += b.v[i]; } return r; }"
        "fn combineSmall(a : Small, b : Small) -> Small { var r = a; for (var i = 0u; i < 2u; i++) { r.v[i] += b.v[i]; } return r; }"
        "fn sumBig(a : Big) -> u32 { var r = 0u; for (var i = 0u; i < 8u; i++) { r += a.v[i].x; } return r; }"_s,
        fn("var acc = input[0];"
            "var small = Small(array<vec4<u32>, 2>(input[0].v[0], input[0].v[1]));"
            "for (var i = 1u; i < 4u; i++) { acc = combineBig(acc, input[i]); small = combineSmall(small, small); }"
            "acc.v[0].x += sumBig(acc) + small.v[0].x;"
            "output[0] = acc;"_s));

    testCompilationForAppleGPUFamily(8, shader,
        checkNotLiteral("__attribute__((always_inline)) type0 function0"_s));

    testCompilationForAppleGPUFamily(9, shader,
        checkLiteral("__attribute__((always_inline)) type0 function0"_s),
        checkNotLiteral("__attribute__((always_inline)) type1 function1"_s),
        checkNotLiteral("__attribute__((always_inline)) unsigned function2"_s));
}

TEST_F(WGSLMetalCompilationTests, GlobalUsedByCallee)
{
    testCompilation(makeString(
        "var<private> x: i32;"_s,
        fn("_ = x;"_s)),
        check("int global\\d"_s));

    testCompilation(makeString(
        "var<private> y: i32;"
        "fn f() -> i32 { _ = y; return 0; }"_s,
        fn("_ = f();"_s)),
        check("int function\\d\\(thread int& global\\d\\)"_s),
        check("global\\d\\)"_s),
        check("return 0;"_s),
        check("function\\d\\(global\\d\\)"_s));

    testCompilation(makeString(
        "var<private> y: i32;"
        "fn g() -> i32 { let y = 42; return y; }"_s,
        fn("_ = g();"_s)),
        check("int function\\d\\(\\)"_s),
        checkNot("global\\d\\)"_s),
        check("return local\\d;"_s),
        check("function\\d\\(\\)"_s));

    testCompilation(makeString(
        "var<private> y: i32;"
        "override z = 42;"
        "fn h() -> i32 { _ = y; _ = z; return 0; }"_s,
        fn("_ = h();"_s)),
        check("int function\\d\\(thread int& global\\d, int global\\d\\)"_s),
        check("global\\d\\)"_s),
        check("return 0;"_s),
        check("function\\d\\(global\\d, \\(42\\)\\)"_s));

    testCompilation(makeString(
        "var<private> y: i32;"
        "fn f() -> i32 { _ = y; return 0; }"
        "fn i() -> i32 { _ = f(); return 0; }"_s,
        fn("_ = i();"_s)),
        check("int function\\d\\(thread int& global\\d\\)"_s),
        check("global\\d\\)"_s),
        check("int function\\d\\(thread int& global\\d\\)"_s),
        check("function\\d\\(global\\d\\)"_s),
        check("return 0;"_s),
        check("function\\d\\(global\\d\\)"_s));

    testCompilation(makeString(
        "var<private> y: i32;"
        "fn f() -> i32 { _ = y; return 0; }"
        "fn j(x: f32) -> f32 { _ = f(); return x; }"_s,
        fn("_ = j(j(42));"_s)),
        check("int function\\d\\(thread int& global\\d\\)"_s),
        check("global\\d\\)"_s),
        check("float function\\d\\(float parameter\\d, thread int& global\\d\\)"_s),
        check("function\\d\\(global\\d\\)"_s),
        check("return parameter\\d;"_s),
        check("function\\d\\(function\\d\\(42., global\\d\\), global\\d\\)"_s));
}

TEST_F(WGSLMetalCompilationTests, HexDoubleLChar)
{
    testCompilation(file("hex-double-lchar.wgsl"_s),
        checkLiteral("1.1754943508222875e-38"_s),
        checkLiteral("3.4028234663852886e+38"_s));
}

TEST_F(WGSLMetalCompilationTests, HexDoubleUChar)
{
    testCompilation(file("hex-double-uchar.wgsl"_s),
        checkLiteral("1.1754943508222875e-38"_s),
        checkLiteral("3.4028234663852886e+38"_s));
}

TEST_F(WGSLMetalCompilationTests, If)
{
    testCompilation(file("if.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Int32Minimum)
{
    // max() and select() have both int and long overloads in MSL, so these calls compile only if
    // the minimum i32 value is written as an int expression.
    testCompilation(
        "override o: i32 = -2147483648;"
        "@group(0) @binding(0) var<storage, read_write> out : array<i32>;"
        "@compute @workgroup_size(1)"
        "fn main()"
        "{"
        "    let v = out[0];"
        "    out[1] = max(v, -2147483648);"
        "    out[2] = select(v, i32(-0x80000000), v > 0);"
        "    out[3] = min(v, o);"
        "}"_s);
}

TEST_F(WGSLMetalCompilationTests, LargeStruct)
{
    expectPrepareError(file("large-struct.wgsl"_s), "The combined byte size of all variables in this function exceeds 32768 bytes"_s);
}

TEST_F(WGSLMetalCompilationTests, Limits)
{
    expectPrepareError(file("limits-function-vars.wgsl"_s), "The combined byte size of all variables in this function exceeds 32768 bytes"_s);
    testCompilation("@compute @workgroup_size(1) fn main() { var a: array<i32, 8192>; _ = a[0]; }"_s);
    expectPrepareError("@compute @workgroup_size(1) fn main() { var a: array<i32, 8193>; _ = a[0]; }"_s, "The combined byte size of all variables in this function exceeds 32768 bytes"_s);

    // These can depend on overrides, so they are only checked at generation time
    expectGenerateError(file("limits-private-vars.wgsl"_s), "The combined byte size of all variables in the private address space exceeds 32768 bytes"_s);
    testCompilation("var<private> a: array<i32, 8192>; @compute @workgroup_size(1) fn main() { _ = a[0]; }"_s);
    expectGenerateError("var<private> a: array<i32, 8193>; @compute @workgroup_size(1) fn main() { _ = a[0]; }"_s, "The combined byte size of all variables in the private address space exceeds 32768 bytes"_s);
    expectGenerateError(file("limits-workgroup-vars.wgsl"_s), "The combined byte size of all variables in the workgroup address space exceeds 16384 bytes"_s);
}

TEST_F(WGSLMetalCompilationTests, LocalConstantVector)
{
    testCompilation("@fragment fn main() { const a = vec2(0); _ = a; }"_s, checkLiteral("(void)(vec<int, 2>(0, 0))"_s));
}

TEST_F(WGSLMetalCompilationTests, Loop)
{
    testCompilation(file("loop.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, MinusMinusAmbiguity)
{
    testCompilation(file("minus-minus-ambiguity.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, NameMangling)
{
    testCompilation(file("name-mangling.wgsl"_s),
        checkNotLiteral("MyStruct1"_s),
        checkNotLiteral("myStructField1"_s),
        checkNotLiteral("MyStruct2"_s),
        checkNotLiteral("myStructField2"_s),
        checkNotLiteral("myGlobal1"_s),
        checkNotLiteral("myGlobal2"_s),
        checkNotLiteral("myHelperFunction"_s),
        checkNotLiteral("myComputeEntrypoint"_s));
}

TEST_F(WGSLMetalCompilationTests, Overload)
{
    testCompilation(file("overload.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Override)
{
    expectGenerateError(file("override.wgsl"_s), "array count must be greater than 0"_s);
}

TEST_F(WGSLMetalCompilationTests, OverrideComplexExpression)
{
    testCompilation(file("override-complex-expression.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, OverrideShortCircuit)
{
    auto shader = [](ASCIILiteral condition, ASCIILiteral operation) {
        return makeString(
            "override cond = "_s, condition, ";"
            "override shift = 32u;"
            "@compute @workgroup_size(1) "
            "fn main(@builtin(local_invocation_index) tid: u32) {"
            "    var r = 0u;"
            "    if (cond "_s, operation, " ((tid << shift) == 0u)) { r = 1u; }"
            "    _ = r;"
            "}"_s);
    };
    auto shiftError = "shift left value must be less than the bit width of the shifted value, which is 32"_s;

    expectGenerateError(shader("true"_s, "&&"_s), shiftError);
    expectGenerateError(shader("false"_s, "||"_s), shiftError);

    expectNoGenerateError(shader("false"_s, "&&"_s));
    expectNoGenerateError(shader("true"_s, "||"_s));

    expectNoGenerateError(
        "override shift = 32u;"
        "@compute @workgroup_size(1) "
        "fn main(@builtin(local_invocation_index) tid: u32) {"
        "    var r = 0u;"
        "    if (false && ((tid << shift) == 0u)) { r = 1u; }"
        "    _ = r;"
        "}"_s);

    expectGenerateError(
        "override cond = true;"
        "override shift = 32u;"
        "@compute @workgroup_size(1) "
        "fn main(@builtin(local_invocation_index) tid: u32) {"
        "    var r = 0u;"
        "    if (cond && (cond && ((tid << shift) == 0u))) { r = 1u; }"
        "    _ = r;"
        "}"_s, shiftError);
}

TEST_F(WGSLMetalCompilationTests, PackUnpack)
{
    testCompilation(file("pack-unpack.wgsl"_s),
        check("1., 0.50\\d*, -0.49\\d*, -1."_s),
        check("1., 0.50\\d*, 0.25\\d*, 0."_s),
        check("-128, 127, -128, 127"_s),
        check("0u, 255u, 128u, 64u"_s),
        check("127, 127, -128, -128"_s),
        check("255u, 255u, 128u, 64u"_s),
        check("0.50\\d*, -0.49\\d*"_s),
        check("0.50\\d*, 0."_s),
        check("0.5, -0.5"_s));
}

TEST_F(WGSLMetalCompilationTests, Packing)
{
    const auto prologue = [&](const String& wgsl) {
        return makeString(
            "struct Unpacked {"
            "  x: i32,"
            "}"
            "struct T {"
            "    v2f: vec2<f32>,"
            "    v3f: vec3<f32>,"
            "    v4f: vec4<f32>,"
            "    v2u: vec2<u32>,"
            "    v3u: vec3<u32>,"
            "    v4u: vec4<u32>,"
            "    f: f32,"
            "    u: u32,"
            "    unpacked: Unpacked,"
            "}"
            "struct U {"
            "    ts: array<T>,"
            "}"
            "var<private> t: T;"
            "var<private> m2: mat2x2<f32>;"
            "var<private> m3: mat3x3<f32>;"
            "@group(0) @binding(0) var<storage, read_write> t1: T;"
            "@group(0) @binding(1) var<storage, read_write> t2: T;"
            "@group(0) @binding(2) var<storage, read_write> v1: vec3<f32>;"
            "@group(0) @binding(3) var<storage, read_write> v2: vec3<f32>;"
            "@group(0) @binding(4) var<storage, read_write> at1: array<T, 2>;"
            "@group(0) @binding(5) var<storage, read_write> at2: array<T, 2>;"
            "@group(0) @binding(6) var<storage, read_write> av1: array<vec3f, 2>;"
            "@group(0) @binding(7) var<storage, read_write> av2: array<vec3f, 2>;"
            "@group(0) @binding(8) var<storage, read_write> u1: U;"_s,
            wgsl);
    };

    testCompilation(prologue("struct U2 { ts: array<T> }"_s), check("array<__PackedType<type\\d>, 1> field\\d"_s));

    testCompilation(prologue(fn(
        "{ let x = t.v3f * m3; }"
        "{ let x = m3 * t.v3f; }"
        "{ let x = t1.v2f * m2; }"
        "{ let x = m2 * t1.v2f; }"
        "{ let x = u1.ts[0].v3f * m3; }"
        "{ let x = m3 * u1.ts[0].v3f; }"
        "{ let x = av1[0] * m3; }"_s)));

    // Test packed struct assignment
    testCompilation(prologue(fn(
        "var t = t1;"
        "t = t1;"
        "t1 = t2;"
        "t2 = t;"_s)),
        check("local\\d+ = __unpack\\(global\\d+\\);"_s),
        check("local\\d+ = __unpack\\(global\\d+\\);"_s),
        check("global\\d+ = global\\d+;"_s),
        check("global\\d+ = __pack\\(local\\d+\\);"_s));

    // Test array of packed structs assignment
    testCompilation(prologue(fn(
        "var at = at1;"
        "at = at1;"
        "at1 = at2;"
        "at2 = at;"_s)),
        check("local\\d+ = __unpack\\(global\\d+\\);"_s),
        check("local\\d+ = __unpack\\(global\\d+\\);"_s),
        check("global\\d+ = global\\d+;"_s),
        check("global\\d+ = __pack\\(local\\d+\\);"_s));

    // Test array of vec3 assignment
    testCompilation(prologue(fn(
        "var av = av1;"
        "av = av1;"
        "av1 = av2;"
        "av2 = av;"_s)),
        check("local\\d+ = __unpack\\(global\\d+\\);"_s),
        check("local\\d+ = __unpack\\(global\\d+\\);"_s),
        check("global\\d+ = global\\d+;"_s),
        check("global\\d+ = __pack\\(local\\d+\\);"_s));


    // Test field access
    testCompilation(prologue(fn("t.v2f.x = t1.v2f.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t.v3f.x = t1.v3f.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t.v4f.x = t1.v4f.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t.v2u.x = t1.v2u.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t.v3u.x = t1.v3u.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t.v4u.x = t1.v4u.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t.v2f   = t1.v2f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t.v3f   = t1.v3f;"_s)), check("global\\d+\\.field\\d = __unpack\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.v4f   = t1.v4f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t.v2u   = t1.v2u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t.v3u   = t1.v3u;"_s)), check("global\\d+\\.field\\d = __unpack\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.v4u   = t1.v4u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t.f     = t1.f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t.u     = t1.u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));

    testCompilation(prologue(fn("t1.v2f.x = t2.v2f.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t1.v3f.x = t2.v3f.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t1.v4f.x = t2.v4f.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t1.v2u.x = t2.v2u.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t1.v3u.x = t2.v3u.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t1.v4u.x = t2.v4u.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t1.v2f   = t2.v2f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t1.v3f   = t2.v3f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t1.v4f   = t2.v4f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t1.v2u   = t2.v2u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t1.v3u   = t2.v3u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t1.v4u   = t2.v4u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t1.f     = t2.f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t1.u     = t2.u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));

    testCompilation(prologue(fn("t2.v2f.x = t.v2f.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t2.v3f.x = t.v3f.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t2.v4f.x = t.v4f.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t2.v2u.x = t.v2u.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t2.v3u.x = t.v3u.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t2.v4u.x = t.v4u.x;"_s)), check("global\\d+\\.field\\d\\.x = global\\d+\\.field\\d\\.x;"_s));
    testCompilation(prologue(fn("t2.v2f   = t.v2f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t2.v3f   = t.v3f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t2.v4f   = t.v4f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t2.v2u   = t.v2u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t2.v3u   = t.v3u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t2.v4u   = t.v4u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d;"_s));
    testCompilation(prologue(fn("t2.f     = t.f;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d"_s));
    testCompilation(prologue(fn("t2.u     = t.u;"_s)), check("global\\d+\\.field\\d = global\\d+\\.field\\d"_s));


    // Test index access
    testCompilation(prologue(makeString(
        "@group(0) @binding(9) var<storage, read_write> index: u32;"_s,
        fn(
            "var at = at1;"
            "at[0] = at1[0];"
            "at1[0] = at2[0];"
            "at2[0] = at[0];"
            "at2[index] = at[index];"_s))),
        check("local\\d+ = __unpack\\(global\\d+\\);"_s),
        check("local\\d+\\[0\\] = __unpack\\(global\\d+\\[0\\]\\);"_s),
        check("global\\d+\\[0\\] = global\\d+\\[0\\];"_s),
        check("global\\d+\\[0\\] = __pack\\(local\\d+\\[0\\]\\);"_s),
        check("global\\d+\\[__wgslMin\\(unsigned\\(global\\d+\\), \\(2u - 1u\\)\\)\\] = __pack\\(local\\d+\\[__wgslMin\\(unsigned\\(global\\d+\\), \\(2u - 1u\\)\\)\\]\\);"_s));

    // Indexing a packed matrix (rows == 3) yields a PackedVec3 column, which
    // must be unpacked before it can be swizzled or used as a vec3.
    testCompilation(prologue(makeString(
        "@group(0) @binding(9) var<storage, read_write> m43: mat4x3<f32>;"_s,
        fn(
            "t.v3f = m43[1].xyz;"
            "t.v3f = m43[1];"
            "t.v3f.x = m43[1].x;"_s))),
        check("__unpack\\(global\\d+\\.columns\\[__wgslMin\\(unsigned\\(1\\), \\(4u - 1u\\)\\)\\]\\)\\.xyz"_s),
        check("__unpack\\(global\\d+\\.columns\\[__wgslMin\\(unsigned\\(1\\), \\(4u - 1u\\)\\)\\]\\)"_s));

    // Test binary operations
    testCompilation(prologue(fn("t.v2f.x = 2 * t1.v2f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v3f.x = 2 * t1.v3f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v4f.x = 2 * t1.v4f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v2u.x = 2 * t1.v2u.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v3u.x = 2 * t1.v3u.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v4u.x = 2 * t1.v4u.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v2f   = 2 * t1.v2f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.v3f   = 2 * t1.v3f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* __unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t.v4f   = 2 * t1.v4f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.v2u   = 2 * t1.v2u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.v3u   = 2 * t1.v3u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* __unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t.v4u   = 2 * t1.v4u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.f     = 2 * t1.f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.u     = 2 * t1.u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));

    testCompilation(prologue(fn("t1.v2f.x = 2 * t2.v2f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v3f.x = 2 * t2.v3f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v4f.x = 2 * t2.v4f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v2u.x = 2 * t2.v2u.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v3u.x = 2 * t2.v3u.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v4u.x = 2 * t2.v4u.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v2f   = 2 * t2.v2f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.v3f   = 2 * t2.v3f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* __unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t1.v4f   = 2 * t2.v4f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.v2u   = 2 * t2.v2u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.v3u   = 2 * t2.v3u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* __unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t1.v4u   = 2 * t2.v4u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.f     = 2 * t2.f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.u     = 2 * t2.u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));

    testCompilation(prologue(fn("t2.v2f.x = 2 * t.v2f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v3f.x = 2 * t.v3f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v4f.x = 2 * t.v4f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2. \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v2u.x = 2 * t.v2u.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v3u.x = 2 * t.v3u.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v4u.x = 2 * t.v4u.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(2u \\* global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v2f   = 2 * t.v2f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v3f   = 2 * t.v3f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v4f   = 2 * t.v4f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v2u   = 2 * t.v2u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v3u   = 2 * t.v3u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v4u   = 2 * t.v4u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.f     = 2 * t.f;"_s)), check("global\\d+\\.field\\d = \\(2. \\* global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.u     = 2 * t.u;"_s)), check("global\\d+\\.field\\d = \\(2u \\* global\\d+\\.field\\d\\);"_s));

    // Test unary operations

    testCompilation(prologue(fn("t.v2f.x = -t1.v2f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v3f.x = -t1.v3f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v4f.x = -t1.v4f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v2f   = -t1.v2f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.v3f   = -t1.v3f;"_s)), check("global\\d+\\.field\\d = \\(-__unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t.v4f   = -t1.v4f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.f     = -t1.f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));

    testCompilation(prologue(fn("t1.v2f.x = -t2.v2f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v3f.x = -t2.v3f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v4f.x = -t2.v4f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v2f   = -t2.v2f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.v3f   = -t2.v3f;"_s)), check("global\\d+\\.field\\d = \\(-__unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t1.v4f   = -t2.v4f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.f     = -t2.f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));

    testCompilation(prologue(fn("t2.v2f.x = -t.v2f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v3f.x = -t.v3f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v4f.x = -t.v4f.x;"_s)), check("global\\d+\\.field\\d\\.x = \\(-global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v2f   = -t.v2f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v3f   = -t.v3f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v4f   = -t.v4f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.f     = -t.f;"_s)), check("global\\d+\\.field\\d = \\(-global\\d+\\.field\\d\\);"_s));

    // Test function calls
    testCompilation(prologue(fn("t.v2f.x = abs(t1.v2f.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v3f.x = abs(t1.v3f.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v4f.x = abs(t1.v4f.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v2u.x = abs(t1.v2u.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v3u.x = abs(t1.v3u.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v4u.x = abs(t1.v4u.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t.v2f   = abs(t1.v2f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.v3f   = abs(t1.v3f);"_s)), check("global\\d+\\.field\\d = abs\\(__unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t.v4f   = abs(t1.v4f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.v2u   = abs(t1.v2u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.v3u   = abs(t1.v3u);"_s)), check("global\\d+\\.field\\d = abs\\(__unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t.v4u   = abs(t1.v4u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.f     = abs(t1.f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t.u     = abs(t1.u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));

    testCompilation(prologue(fn("t1.v2f.x = abs(t2.v2f.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v3f.x = abs(t2.v3f.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v4f.x = abs(t2.v4f.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v2u.x = abs(t2.v2u.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v3u.x = abs(t2.v3u.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v4u.x = abs(t2.v4u.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t1.v2f   = abs(t2.v2f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.v3f   = abs(t2.v3f);"_s)), check("global\\d+\\.field\\d = abs\\(__unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t1.v4f   = abs(t2.v4f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.v2u   = abs(t2.v2u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.v3u   = abs(t2.v3u);"_s)), check("global\\d+\\.field\\d = abs\\(__unpack\\(global\\d+\\.field\\d\\)\\);"_s));
    testCompilation(prologue(fn("t1.v4u   = abs(t2.v4u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.f     = abs(t2.f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t1.u     = abs(t2.u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));

    testCompilation(prologue(fn("t2.v2f.x = abs(t.v2f.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v3f.x = abs(t.v3f.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v4f.x = abs(t.v4f.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v2u.x = abs(t.v2u.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v3u.x = abs(t.v3u.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v4u.x = abs(t.v4u.x);"_s)), check("global\\d+\\.field\\d\\.x = abs\\(global\\d+\\.field\\d\\.x\\);"_s));
    testCompilation(prologue(fn("t2.v2f   = abs(t.v2f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v3f   = abs(t.v3f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v4f   = abs(t.v4f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v2u   = abs(t.v2u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v3u   = abs(t.v3u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.v4u   = abs(t.v4u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.f     = abs(t.f);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));
    testCompilation(prologue(fn("t2.u     = abs(t.u);"_s)), check("global\\d+\\.field\\d = abs\\(global\\d+\\.field\\d\\);"_s));

    // Test runtime array
    testCompilation(prologue(makeString(
        "struct S {"
        "    @size(16) x: i32,"
        "    @align(32) y: array<i32>,"
        "}"
        "@group(0) @binding(10) var<storage, read_write> s: S;"_s,
        fn("s.x = 0; s.y[0] = 0;"_s))));

    // Test packed vec3 compound assignment
    testCompilation(prologue(makeString(
        "@group(0) @binding(11) var<storage,read_write> D: array<vec3f>;"_s,
        fn("D[0] += vec3f(1);"_s))));

    // Test inconstructible struct
    testCompilation(prologue(makeString(
        "struct InconstructibleS {"
        "    x: vec3f,"
        "    y: atomic<u32>"
        "}"
        "struct InconstructibleT {"
        "    x: InconstructibleS,"
        "}"
        "@group(0) @binding(12) var<storage, read_write> global: InconstructibleT;"_s,
        fn("var x = global.x.x;"_s))));
}

TEST_F(WGSLMetalCompilationTests, PackingNestedArray)
{
    testCompilation(file("packing-nested-array.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, PackingPointerArguments)
{
    testCompilation(file("packing-pointer-arguments.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, PointerRewritingConcreteType)
{
    testCompilation(fn("var h = vec2f(); _ = length(*&h);"_s),
        checkLiteral("length(local0)"_s));
}

TEST_F(WGSLMetalCompilationTests, Pointers)
{
    testCompilation(file("pointers.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, References)
{
    testCompilation(file("references.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Reordering)
{
    testCompilation(file("references.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, RuntimeSizedArray)
{
    testCompilation(file("runtime-sized-array-resource.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Scope)
{
    testCompilation(file("scope.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Shadowing)
{
    testCompilation(file("shadowing.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Struct)
{
    testCompilation(file("struct.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Switch)
{
    testCompilation(file("switch.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, Swizzle)
{
    testCompilation(file("swizzle.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, TextureExternal)
{
    testCompilation(file("texture-external.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, TypePromotion)
{
    testCompilation(file("type-promotion.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, VarInitialization)
{
    testCompilation(
        "fn f(x: f32) { }"
        "@compute @workgroup_size(1)"
        "fn main() {"
        "    var a = 1.0;"
        "    var b = a;"
        "    b = 0.0;"
        "    f(b);"
        "}"_s,
        check("float local\\d+ = 1"_s),
        check("float local\\d+ = local\\d"_s),
        check("local\\d+ = 0"_s),
        check("function\\d\\(local\\d+\\)"_s));
}

TEST_F(WGSLMetalCompilationTests, While)
{
    testCompilation(file("while.wgsl"_s));
}

TEST_F(WGSLMetalCompilationTests, ASTMemoryFootprintAndSharing)
{
    static_assert(sizeof(WGSL::AST::Expression) <= 48);

    auto smallResult = staticCheck("@compute @workgroup_size(1) fn main() { }"_s);
    ASSERT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(smallResult));
    size_t smallFootprint = std::get<WGSL::SuccessfulCheck>(smallResult).ast->memoryFootprint();
    EXPECT_GE(smallFootprint, 16384u);
    EXPECT_LT(smallFootprint, 65536u);

    auto constArrayShader =
        "const kTable = array<vec4f, 1024>();\n"
        "@group(0) @binding(0) var<storage, read_write> outBuf: vec4f;\n"
        "@compute @workgroup_size(1)\n"
        "fn main(@builtin(global_invocation_id) id: vec3u) {\n"
        "    let i = id.x & 255u;\n"
        "    outBuf = kTable[i] + kTable[i + 1u] + kTable[i + 2u] + kTable[i + 3u];\n"
        "}\n"_s;
    auto arrayResult = staticCheck(constArrayShader);
    ASSERT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(arrayResult));
    auto& arrayCheck = std::get<WGSL::SuccessfulCheck>(arrayResult);
    size_t arrayFootprint = arrayCheck.ast->memoryFootprint();
    EXPECT_GT(arrayFootprint, smallFootprint + 1024 * sizeof(WGSL::ConstantValue));
    EXPECT_LT(arrayFootprint, smallFootprint + 2 * 1024 * (5 * sizeof(WGSL::ConstantValue) + 32));

    size_t afterFirstPassFootprint = 0;
    for (unsigned pass = 0; pass < 3; ++pass) {
        auto maybePrepareResult = prepare(arrayCheck);
        ASSERT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepareResult));
        auto generationResult = generate(arrayCheck, std::get<WGSL::PrepareResult>(maybePrepareResult));
        ASSERT_TRUE(std::holds_alternative<String>(generationResult));
        auto metalCompilationResult = metalCompile(std::get<String>(generationResult));
        EXPECT_TRUE(std::holds_alternative<id<MTLLibrary>>(metalCompilationResult));
        if (!pass)
            afterFirstPassFootprint = arrayCheck.ast->memoryFootprint();
        else
            EXPECT_EQ(arrayCheck.ast->memoryFootprint(), afterFirstPassFootprint);
    }
}

TEST_F(WGSLMetalCompilationTests, ConcurrentStaticCheck)
{
    std::atomic<unsigned> failures { 0 };
    Vector<std::thread> workers;
    for (unsigned t = 0; t < 8; ++t) {
        workers.append(std::thread([&failures, t] {
            WGSL::Configuration config { .supportedExtensions = OptionSet<WGSL::Extension> { WGSL::Extension::F16 } };
            for (unsigned i = 0; i < 32; ++i) {
                String validCode = makeString(
                    "enable f16;\n"
                    "@group(0) @binding(0) var<storage, read_write> outBuf: vec4f;\n"
                    "@compute @workgroup_size(1) fn main(@builtin(global_invocation_id) id: vec3u) {\n"
                    "    let a = frexp(vec4f(f32(id.x + "_s, t * 32 + i, "u)));\n"
                    "    let b = modf(vec4h(1.5h));\n"
                    "    outBuf = clamp(a.fract + vec4f(b.whole), vec4f(0.0), vec4f(1.0));\n"
                    "}\n"_s);
                auto ok = WGSL::staticCheck(validCode.impl(), std::nullopt, config);
                if (!std::holds_alternative<WGSL::SuccessfulCheck>(ok))
                    ++failures;

                String invalidCode = "@compute @workgroup_size(1) fn main() { let x: i32 = 1.5; }"_s;
                auto bad = WGSL::staticCheck(invalidCode.impl(), std::nullopt, config);
                if (!std::holds_alternative<WGSL::FailedCheck>(bad))
                    ++failures;
            }
        }));
    }
    for (auto& worker : workers)
        worker.join();
    EXPECT_EQ(failures.load(), 0u);
}

TEST_F(WGSLMetalCompilationTests, FragDepthModes)
{
    testCompilation(
        "requires conservative_depth;\n"
        "@fragment fn fragLess() -> @builtin(frag_depth, less) f32 { return 0.5; }\n"_s,
        checkLiteral("[[depth(less)]]"_s));

    testCompilation(
        "requires conservative_depth;\n"
        "@fragment fn fragGreater() -> @builtin(frag_depth, greater) f32 { return 0.5; }\n"_s,
        checkLiteral("[[depth(greater)]]"_s));
}

TEST_F(WGSLMetalCompilationTests, TextureAndSamplerLet)
{
    testCompilation(
        "requires texture_and_sampler_let;\n"
        "@group(0) @binding(0) var tex: texture_2d<f32>;\n"
        "@group(0) @binding(1) var samp: sampler;\n"
        "fn sampleHelper(t: texture_2d<f32>, s: sampler) -> vec4f {\n"
        "    let tl = t;\n"
        "    let sl = s;\n"
        "    return textureSample(tl, sl, vec2f(0.5));\n"
        "}\n"
        "@fragment fn main() -> @location(0) vec4f {\n"
        "    let t = tex;\n"
        "    let s = samp;\n"
        "    return textureSample(t, s, vec2f(0.25)) + sampleHelper(t, s);\n"
        "}\n"_s,
        check("function\\d+\\("_s),
        checkLiteral(".sample("_s));
}

TEST_F(WGSLMetalCompilationTests, SwizzleCompoundAssignment)
{
    testCompilation(
        "requires swizzle_assignment;\n"
        "struct StorageVec3 { v: vec3<i32> }\n"
        "@group(0) @binding(0) var<storage, read_write> buf: StorageVec3;\n"
        "@compute @workgroup_size(1)\n"
        "fn main() {\n"
        "    var v = vec4<i32>(1, 2, 3, 4);\n"
        "    v.zx = vec2<i32>(9, 8);\n"
        "    buf.v.zx = vec2<i32>(7, 6);\n"
        "    let idx = u32(v.x) & 1u;\n"
        "    v.zyx[idx] = 11;\n"
        "    buf.v.zyx[idx] = 12;\n"
        "    v.x += 1;\n"
        "    v.yz += vec2<i32>(10, 20);\n"
        "    v.xw -= vec2<i32>(3, 4);\n"
        "    v.zy *= vec2<i32>(2, 3);\n"
        "    v.xy /= vec2<i32>(2, 1);\n"
        "    v.zw %= vec2<i32>(5, 3);\n"
        "    var f = vec3<f32>(4.0, 5.0, 6.0);\n"
        "    f.xz %= vec2<f32>(1.5, 2.5);\n"
        "    buf.v.y *= 2;\n"
        "    buf.v.xz += vec2<i32>(v.x, i32(f.x));\n"
        "}\n"_s,
        checkLiteral("__wgslSwizzleTarget"_s),
        checkLiteral("array<unsigned, 3>"_s),
        checkLiteral("__wgslAddInt"_s),
        checkLiteral("__wgslSubInt"_s),
        checkLiteral("__wgslMulInt"_s),
        checkLiteral("__wgslDiv"_s),
        checkLiteral("__wgslMod"_s),
        checkLiteral("fmod"_s));
}

TEST_F(WGSLMetalCompilationTests, BufferViewCalleeReadsAndSideEffects)
{
    auto shaderSource =
        "requires buffer_view;\n"
        "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
        "@group(0) @binding(1) var<storage, read_write> counter: atomic<u32>;\n"
        "fn nextOffset() -> u32 { return atomicAdd(&counter, 4u); }\n"
        "fn readFirst(tag: u32, p: ptr<storage, array<u32>, read_write>) -> u32 { return tag + (*p)[0]; }\n"
        "fn leafView() { *bufferView<vec4<u32>>(&globalBuf, 0u) = vec4<u32>(1u); }\n"
        "fn midHelper() { leafView(); }\n"
        "@compute @workgroup_size(1) fn ep1() { midHelper(); }\n"
        "@compute @workgroup_size(1) fn ep2() {\n"
        "    midHelper();\n"
        "    var i = 0u;\n"
        "    while ((*bufferArrayView<array<u32>>(&globalBuf, nextOffset(), 16u))[i] != 0u) { break; }\n"
        "    let v = (*bufferArrayView<array<u32>>(&globalBuf, nextOffset(), nextOffset()))[0];\n"
        "    let w = readFirst(nextOffset(), bufferArrayView<array<u32>>(&globalBuf, nextOffset(), 16u));\n"
        "    let x = nextOffset() + (*bufferView<u32>(&globalBuf, nextOffset()));\n"
        "    *bufferView<u32>(&globalBuf, 0u) = v + w + x;\n"
        "}\n"_s;
    testCompilation(
        shaderSource,
        checkLiteral("__wgslBufferArrayViewBounds"_s),
        checkLiteral("__wgslArg"_s));

    // Verify ep2 still inherits transitive callee minBindingSize even after ep1 already visited midHelper.
    auto ep2CheckResult = staticCheck(shaderSource);
    ASSERT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(ep2CheckResult));
    auto maybeEp2Prepare = prepare(std::get<WGSL::SuccessfulCheck>(ep2CheckResult));
    ASSERT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybeEp2Prepare));
    auto& ep2Prepare = std::get<WGSL::PrepareResult>(maybeEp2Prepare);
    auto ep2It = ep2Prepare.entryPoints.find("ep2"_si);
    ASSERT_TRUE(ep2It != ep2Prepare.entryPoints.end());
    ASSERT_TRUE(ep2It->value.defaultLayout.has_value());
    ASSERT_EQ(ep2It->value.defaultLayout->bindGroupLayouts.size(), 1u);
    const WGSL::BufferBindingLayout* ep2BufLayout = nullptr;
    for (const auto& entry : ep2It->value.defaultLayout->bindGroupLayouts[0].entries) {
        if (!entry.webBinding)
            ep2BufLayout = std::get_if<WGSL::BufferBindingLayout>(&entry.bindingMember);
    }
    ASSERT_TRUE(ep2BufLayout != nullptr);
    EXPECT_EQ(ep2BufLayout->minBindingSize, 16u);

    // Verify unsized buffer minimum binding size propagates across forward-declared callees.
    auto checkResult = staticCheck(
        "requires buffer_view;\n"
        "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
        "@compute @workgroup_size(1) fn main() { midForward(&globalBuf); }\n"
        "fn midForward(p: ptr<storage, buffer, read_write>) { leafForward(p); }\n"
        "fn leafForward(q: ptr<storage, buffer, read_write>) {\n"
        "    *bufferView<mat4x4<f32>>(q, 0u) = mat4x4<f32>();\n"
        "}\n"_s);
    ASSERT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(checkResult));
    auto maybePrepareResult = prepare(std::get<WGSL::SuccessfulCheck>(checkResult));
    ASSERT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepareResult));
    auto& prepareResult = std::get<WGSL::PrepareResult>(maybePrepareResult);
    auto entryIt = prepareResult.entryPoints.find("main"_si);
    ASSERT_TRUE(entryIt != prepareResult.entryPoints.end());
    ASSERT_TRUE(entryIt->value.defaultLayout.has_value());
    ASSERT_EQ(entryIt->value.defaultLayout->bindGroupLayouts.size(), 1u);
    ASSERT_FALSE(entryIt->value.defaultLayout->bindGroupLayouts[0].entries.isEmpty());
    auto* bufferLayout = std::get_if<WGSL::BufferBindingLayout>(&entryIt->value.defaultLayout->bindGroupLayouts[0].entries[0].bindingMember);
    ASSERT_TRUE(bufferLayout != nullptr);
    EXPECT_EQ(bufferLayout->minBindingSize, 64u);
}

TEST_F(WGSLMetalCompilationTests, BufferViewScopedMinBindingSize)
{
    auto checkResult = staticCheck(
        "requires buffer_view;\n"
        "@group(0) @binding(0) var<storage, read_write> big: buffer;\n"
        "@group(0) @binding(1) var<storage, read_write> decoy: buffer;\n"
        "fn f(p: ptr<storage, buffer, read_write>) {\n"
        "    loop { let p = &decoy; break; }\n"
        "    *bufferView<array<vec4<u32>, 16>>(p, 0u) = array<vec4<u32>, 16>();\n"
        "}\n"
        "fn g(p: ptr<storage, buffer, read_write>) {\n"
        "    let a = p;\n"
        "    {\n"
        "        let p = &decoy;\n"
        "        *bufferView<array<vec4<u32>, 32>>(a, 0u) = array<vec4<u32>, 32>();\n"
        "    }\n"
        "}\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "    f(&big);\n"
        "    g(&big);\n"
        "    *bufferView<u32>(&decoy, 0u) = 1u;\n"
        "}\n"_s);
    ASSERT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(checkResult));
    auto maybePrepare = prepare(std::get<WGSL::SuccessfulCheck>(checkResult));
    ASSERT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepare));
    auto& prepareResult = std::get<WGSL::PrepareResult>(maybePrepare);
    auto entryIt = prepareResult.entryPoints.find("main"_si);
    ASSERT_TRUE(entryIt != prepareResult.entryPoints.end());
    ASSERT_TRUE(entryIt->value.defaultLayout.has_value());
    ASSERT_EQ(entryIt->value.defaultLayout->bindGroupLayouts.size(), 1u);
    const WGSL::BufferBindingLayout* bigLayout = nullptr;
    const WGSL::BufferBindingLayout* decoyLayout = nullptr;
    for (const auto& entry : entryIt->value.defaultLayout->bindGroupLayouts[0].entries) {
        if (!entry.webBinding)
            bigLayout = std::get_if<WGSL::BufferBindingLayout>(&entry.bindingMember);
        else if (entry.webBinding == 1u)
            decoyLayout = std::get_if<WGSL::BufferBindingLayout>(&entry.bindingMember);
    }
    ASSERT_TRUE(bigLayout != nullptr);
    ASSERT_TRUE(decoyLayout != nullptr);
    EXPECT_EQ(bigLayout->minBindingSize, 512u);
    EXPECT_EQ(decoyLayout->minBindingSize, 4u);
}

TEST_F(WGSLMetalCompilationTests, BufferViewPaddingSafeMatrixAndVec3)
{
    testCompilation(
        "requires buffer_view;\n"
        "@group(0) @binding(0) var<storage, read_write> b: buffer;\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "    let m = mat3x3<f32>(vec3<f32>(1.0), vec3<f32>(2.0), vec3<f32>(3.0));\n"
        "    *bufferView<mat3x3<f32>>(&b, 0u) = m;\n"
        "    let arr = array<vec3<f32>, 2>(vec3<f32>(4.0), vec3<f32>(5.0));\n"
        "    *bufferView<array<vec3<f32>, 2>>(&b, 64u) = arr;\n"
        "    (*bufferView<array<vec3<f32>, 2>>(&b, 64u))[0] = vec3<f32>(6.0);\n"
        "    (*bufferView<mat3x3<f32>>(&b, 0u))[1] = vec3<f32>(7.0);\n"
        "}\n"_s,
        checkLiteral(".columns[0].x"_s),
        checkLiteral("__padIdx0"_s),
        checkLiteral("(*__wgslAssignDst).x = __wgslAssignSrc.x"_s));
}

TEST_F(WGSLMetalCompilationTests, BufferViewPackedBoundsPreserved)
{
    auto compileAndExtractEntryPoint = [](const String& wgsl) -> String {
        auto checkResult = staticCheck(wgsl);
        EXPECT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(checkResult));
        auto& successfulCheck = std::get<WGSL::SuccessfulCheck>(checkResult);
        auto maybePrepare = prepare(successfulCheck);
        EXPECT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepare));
        auto generationResult = generate(successfulCheck, std::get<WGSL::PrepareResult>(maybePrepare));
        EXPECT_TRUE(std::holds_alternative<String>(generationResult));
        auto msl = std::get<String>(generationResult);
        auto metalCompilationResult = metalCompile(msl);
        EXPECT_TRUE(std::holds_alternative<id<MTLLibrary>>(metalCompilationResult));
        if (std::holds_alternative<id<MTLLibrary>>(metalCompilationResult))
            EXPECT_TRUE(std::get<id<MTLLibrary>>(metalCompilationResult) != nil);
        auto kernelPos = msl.find("[[kernel]]"_s);
        EXPECT_NE(kernelPos, notFound);
        return kernelPos == notFound ? emptyString() : msl.substring(kernelPos);
    };

    // Reading a packed vec3 element from a bufferArrayView must keep the __wgsl_bv_bounds scope
    // after wrapping the IndexAccessExpression in __unpack, evaluating nextOffset() once.
    {
        auto entryPoint = compileAndExtractEntryPoint(
            "requires buffer_view;\n"
            "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
            "@group(0) @binding(1) var<storage, read_write> counter: atomic<u32>;\n"
            "@group(0) @binding(2) var<storage, read_write> idx: u32;\n"
            "@group(0) @binding(3) var<storage, read_write> outv: vec3<f32>;\n"
            "fn nextOffset() -> u32 { return atomicAdd(&counter, 16u); }\n"
            "@compute @workgroup_size(1) fn main() {\n"
            "    let i = idx;\n"
            "    let v = (*bufferArrayView<array<vec3<f32>>>(&globalBuf, nextOffset(), 16u))[i];\n"
            "    outv = v;\n"
            "}\n"_s);
        EXPECT_TRUE(entryPoint.contains("__wgsl_bv_bounds __wgslBV0 = __wgslBufferArrayViewBounds("_s));
        EXPECT_TRUE(entryPoint.contains("__wgslBV0.offset"_s));
        EXPECT_TRUE(entryPoint.contains("__wgslBV0.size"_s));
        EXPECT_FALSE(entryPoint.contains("__wgslBufferArrayViewOffset("_s));
        EXPECT_FALSE(entryPoint.contains("__wgslBufferArrayViewSize("_s));
        auto firstCall = entryPoint.find("function0("_s);
        EXPECT_NE(firstCall, notFound);
        EXPECT_EQ(entryPoint.find("function0("_s, firstCall + 1), notFound);
    }

    // Packed struct, fixed-size vec3 array, swizzle, and bufferView struct with runtime vec3 array.
    {
        auto entryPoint = compileAndExtractEntryPoint(
            "requires buffer_view;\n"
            "struct S { v: vec3<f32> };\n"
            "struct WithRuntime { header: u32, data: array<vec3<f32>> };\n"
            "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
            "@group(0) @binding(1) var<storage, read_write> counter: atomic<u32>;\n"
            "@group(0) @binding(2) var<storage, read_write> idx: u32;\n"
            "@group(0) @binding(3) var<storage, read_write> outv: vec3<f32>;\n"
            "fn nextOffset() -> u32 { return atomicAdd(&counter, 16u); }\n"
            "@compute @workgroup_size(1) fn main() {\n"
            "    let i = idx;\n"
            "    let s = (*bufferArrayView<array<S>>(&globalBuf, nextOffset(), 16u))[i];\n"
            "    let a = (*bufferArrayView<array<array<vec3<f32>, 2>>>(&globalBuf, nextOffset(), 32u))[i];\n"
            "    let sw = (*bufferArrayView<array<vec3<f32>>>(&globalBuf, nextOffset(), 16u))[i].xy;\n"
            "    let r = (*bufferView<WithRuntime>(&globalBuf, nextOffset())).data[i];\n"
            "    outv = s.v + a[0] + vec3<f32>(sw, 0.0) + r;\n"
            "}\n"_s);
        EXPECT_TRUE(entryPoint.contains("__wgslBufferArrayViewBounds("_s));
        EXPECT_TRUE(entryPoint.contains("__wgslBufferViewBounds("_s));
        EXPECT_FALSE(entryPoint.contains("__wgslBufferArrayViewOffset("_s));
        EXPECT_FALSE(entryPoint.contains("__wgslBufferArrayViewSize("_s));
        EXPECT_FALSE(entryPoint.contains("__wgslBufferViewOffset("_s));
        EXPECT_FALSE(entryPoint.contains("__wgslBufferViewSize("_s));
    }

    // CallExpression wrapped in __pack must retain its bound buffer views, and nested packed
    // bufferArrayView arguments must not be double-unpacked.
    {
        auto entryPoint = compileAndExtractEntryPoint(
            "requires buffer_view;\n"
            "struct S { v: vec3<f32> };\n"
            "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
            "@group(0) @binding(1) var<storage, read_write> counter: atomic<u32>;\n"
            "@group(0) @binding(2) var<storage, read_write> outS: S;\n"
            "fn nextOffset() -> u32 { return atomicAdd(&counter, 16u); }\n"
            "fn readStruct(p: ptr<storage, array<u32>, read_write>) -> S {\n"
            "    return S(vec3<f32>(f32((*p)[0]), f32(arrayLength(p)), 0.0));\n"
            "}\n"
            "@compute @workgroup_size(1) fn main() {\n"
            "    outS = readStruct(bufferArrayView<array<u32>>(&globalBuf, u32((*bufferArrayView<array<vec3<f32>>>(&globalBuf, nextOffset(), 16u))[0].xy.x), 16u));\n"
            "}\n"_s);
        auto firstBounds = entryPoint.find("__wgslBufferArrayViewBounds("_s);
        EXPECT_NE(firstBounds, notFound);
        auto secondBounds = entryPoint.find("__wgslBufferArrayViewBounds("_s, firstBounds + 1);
        EXPECT_NE(secondBounds, notFound);
        EXPECT_EQ(entryPoint.find("__wgslBufferArrayViewBounds("_s, secondBounds + 1), notFound);
        auto firstCall = entryPoint.find("function0("_s);
        EXPECT_NE(firstCall, notFound);
        EXPECT_EQ(entryPoint.find("function0("_s, firstCall + 1), notFound);
        EXPECT_FALSE(entryPoint.contains("__wgslBufferArrayViewOffset("_s));
        EXPECT_FALSE(entryPoint.contains("__wgslBufferArrayViewSize("_s));
        EXPECT_FALSE(entryPoint.contains("__unpack(__unpack("_s));
    }

    // A packed global used in the offset expression of a bufferArrayView passed to a call
    // must still be unpacked once (and not double-unpacked) when bounds-size packing is skipped.
    {
        auto entryPoint = compileAndExtractEntryPoint(
            "requires buffer_view;\n"
            "struct S { v: vec3<f32> };\n"
            "@group(0) @binding(0) var<storage, read_write> globalBuf: buffer;\n"
            "@group(0) @binding(1) var<storage, read_write> offsetSrc: S;\n"
            "@group(0) @binding(2) var<storage, read_write> outS: S;\n"
            "fn extractOffset(s: S) -> u32 { return u32(s.v.x); }\n"
            "fn readStruct(p: ptr<storage, array<u32>, read_write>) -> S {\n"
            "    return S(vec3<f32>(f32((*p)[0]), f32(arrayLength(p)), 0.0));\n"
            "}\n"
            "@compute @workgroup_size(1) fn main() {\n"
            "    outS = readStruct(bufferArrayView<array<u32>>(&globalBuf, extractOffset(offsetSrc), 16u));\n"
            "}\n"_s);
        EXPECT_TRUE(entryPoint.contains("__wgsl_bv_bounds __wgslBV0 = __wgslBufferArrayViewBounds("_s));
        EXPECT_TRUE(entryPoint.contains("__unpack("_s));
        EXPECT_FALSE(entryPoint.contains("__unpack(__unpack("_s));
        EXPECT_FALSE(entryPoint.contains("__wgslBufferArrayViewOffset("_s));
        EXPECT_FALSE(entryPoint.contains("__wgslBufferArrayViewSize("_s));
    }
}

TEST_F(WGSLMetalCompilationTests, ArrayLengthWithHeaderDoesNotEnableBufferView)
{
    auto checkResult = staticCheck(
        "struct S { header: u32, arr: array<u32> };\n"
        "@group(0) @binding(0) var<storage, read_write> s: S;\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "    s.header = arrayLength(&s.arr);\n"
        "}\n"_s);
    ASSERT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(checkResult));
    auto& successfulCheck = std::get<WGSL::SuccessfulCheck>(checkResult);
    auto maybePrepare = prepare(successfulCheck);
    ASSERT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepare));
    HashMap<RefPtr<StringImpl>, WGSL::ConstantValue> constantValues;
    auto maybeGenerated = WGSL::generate(successfulCheck.ast, std::get<WGSL::PrepareResult>(maybePrepare), constantValues, { });
    ASSERT_TRUE(std::holds_alternative<RefPtr<StringImpl>>(maybeGenerated));
    String metalSource = std::get<RefPtr<StringImpl>>(maybeGenerated).get();
    EXPECT_TRUE(metalSource.contains("__wgslSubSatU32"_s));
    EXPECT_FALSE(metalSource.contains("__wgsl_may_alias"_s));
}

TEST_F(WGSLMetalCompilationTests, ImmediateAddressSpaceStructPacking)
{
    testCompilation(
        "requires immediate_address_space;\n"
        "struct ImmediateData {\n"
        "    v: vec3<f32>,\n"
        "    s: f32,\n"
        "    m: mat2x3<f32>,\n"
        "}\n"
        "var<immediate> imm: ImmediateData;\n"
        "@group(0) @binding(0) var<storage, read_write> out: vec3<f32>;\n"
        "fn readMatrixColumn(p: ptr<immediate, ImmediateData>) -> vec3<f32> {\n"
        "    return (*p).v + (*p).m[1];\n"
        "}\n"
        "@compute @workgroup_size(1)\n"
        "fn main() {\n"
        "    out = imm.v * imm.s + imm.m[0] + readMatrixColumn(&imm);\n"
        "}\n"_s,
        checkLiteral("packed_float3"_s),
        checkLiteral("[[buffer(9)]]"_s));
}

TEST_F(WGSLMetalCompilationTests, LoopForwardProgressWithShaderValidation)
{
    auto staticCheckResult = staticCheck(
        "@group(0) @binding(0) var<uniform> limit: u32;\n"
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {\n"
        "    return vec4<f32>(f32(i), 0.0, 0.0, 1.0);\n"
        "}\n"
        "@fragment fn fs() -> @location(0) vec4<f32> {\n"
        "    var sum = 0u;\n"
        "    for (var i = 0u; i < limit; i++) {\n"
        "        sum += i;\n"
        "    }\n"
        "    var j = 0u;\n"
        "    while (j < limit) {\n"
        "        sum += j;\n"
        "        j++;\n"
        "    }\n"
        "    var k = 0u;\n"
        "    loop {\n"
        "        if (k >= limit) {\n"
        "            break;\n"
        "        }\n"
        "        sum += k;\n"
        "        k++;\n"
        "    }\n"
        "    return vec4<f32>(f32(sum), 0.0, 0.0, 1.0);\n"
        "}\n"_s);
    ASSERT_TRUE(std::holds_alternative<WGSL::SuccessfulCheck>(staticCheckResult));
    auto& successfulCheck = std::get<WGSL::SuccessfulCheck>(staticCheckResult);

    auto maybePrepareResult = prepare(successfulCheck);
    ASSERT_TRUE(std::holds_alternative<WGSL::PrepareResult>(maybePrepareResult));
    auto& prepareResult = std::get<WGSL::PrepareResult>(maybePrepareResult);

    auto generationResult = generate(successfulCheck, prepareResult, WGSL::DeviceState { .shaderValidationEnabled = true });
    ASSERT_TRUE(std::holds_alternative<String>(generationResult));
    const auto& msl = std::get<String>(generationResult);
    EXPECT_TRUE(msl.contains("uint32_t __wgslEnsureForwardProgress = 0;"_s));
    EXPECT_TRUE(msl.contains("if (++__wgslEnsureForwardProgress >= 1048576u) break;"_s));
    EXPECT_FALSE(msl.contains("__asm"_s));
    EXPECT_FALSE(msl.contains("volatile"_s));

    auto metalCompilationResult = metalCompile(msl);
    ASSERT_TRUE(std::holds_alternative<id<MTLLibrary>>(metalCompilationResult));
    RetainPtr<id<MTLLibrary>> library = std::get<id<MTLLibrary>>(metalCompilationResult);
    ASSERT_TRUE(library);

    auto vsIt = prepareResult.entryPoints.find("vs"_si);
    ASSERT_TRUE(vsIt != prepareResult.entryPoints.end());
    auto fsIt = prepareResult.entryPoints.find("fs"_si);
    ASSERT_TRUE(fsIt != prepareResult.entryPoints.end());

    RetainPtr vertexFunction = adoptNS([library.get() newFunctionWithName:createNSString(vsIt->value.mangledName.get()).get()]);
    RetainPtr fragmentFunction = adoptNS([library.get() newFunctionWithName:createNSString(fsIt->value.mangledName.get()).get()]);
    ASSERT_TRUE(vertexFunction);
    ASSERT_TRUE(fragmentFunction);

    RetainPtr<id<MTLDevice>> device = [library.get() device];
    ASSERT_TRUE(device);
    RetainPtr descriptor = adoptNS([MTLRenderPipelineDescriptor new]);
    descriptor.get().vertexFunction = vertexFunction.get();
    descriptor.get().fragmentFunction = fragmentFunction.get();
    descriptor.get().colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
#if ENABLE(WEBGPU_BY_DEFAULT)
    descriptor.get().shaderValidation = MTLShaderValidationEnabled;
#endif
    NSError *error = nil;
    RetainPtr pipelineState = adoptNS([device.get() newRenderPipelineStateWithDescriptor:descriptor.get() error:&error]);
    EXPECT_FALSE(error);
    EXPECT_TRUE(pipelineState);
}

}
