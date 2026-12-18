//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// WGSLOutput_test.cpp:
//   Tests for correct WGSL translations.
//
#include <regex>

#include "GLSLANG/ShaderLang.h"
#include "angle_gl.h"
#include "gtest/gtest.h"
#include "tests/test_utils/compiler_test.h"

using namespace sh;

class WGSLVertexOutputTest : public MatchOutputCodeTest
{
  public:
    WGSLVertexOutputTest() : MatchOutputCodeTest(GL_VERTEX_SHADER, SH_WGSL_OUTPUT)
    {
        ShCompileOptions defaultCompileOptions = {};
        defaultCompileOptions.validateAST      = true;
        defaultCompileOptions.outputDebugInfo  = true;
        setDefaultCompileOptions(defaultCompileOptions);
    }
};

class WGSLOutputTest : public MatchOutputCodeTest
{
  public:
    WGSLOutputTest() : MatchOutputCodeTest(GL_FRAGMENT_SHADER, SH_WGSL_OUTPUT)
    {
        ShCompileOptions defaultCompileOptions = {};
        defaultCompileOptions.validateAST      = true;
        defaultCompileOptions.outputDebugInfo  = true;
        setDefaultCompileOptions(defaultCompileOptions);

        getResources()->MaxDrawBuffers = 2;
    }
};

TEST_F(WGSLOutputTest, BasicTranslation)
{
    const std::string &shaderString =
        R"(#version 310 es
        precision highp float;

        out vec4 outColor;

        struct Foo {
            float x;
            float y;
            vec3 multiArray[2][3];
            mat3 aMatrix;
        };

        vec4 doFoo(Foo foo, float zw);

        vec4 doFoo(Foo foo, float zw)
        {
            return vec4(foo.x, foo.y, zw, zw);
        }

        Foo returnFoo(Foo foo) {
          return foo;
        }

        float returnFloat(float x) {
          return x;
        }

        float takeArgs(vec2 x, float y) {
          return y;
        }

        void main()
        {
            Foo foo;
            // Struct field accesses.
            foo.x = 2.0;
            foo.y = 2.0;
            // Complicated constUnion should be emitted correctly.
            foo.multiArray = vec3[][](
              vec3[](
                vec3(1.0, 2.0, 3.0),
                vec3(1.0, 2.0, 3.0),
                vec3(1.0, 2.0, 3.0)),
              vec3[](
                vec3(4.0, 5.0, 6.0),
                vec3(4.0, 5.0, 6.0),
                vec3(4.0, 5.0, 6.0)
              )
            );
            int arrIndex = 1;
            // Access an array index with a constant index.
            float f = foo.multiArray[0][1].x;
            // Access an array index with a non-const index, should clamp by default.
            float f2 = foo.multiArray[0][arrIndex].x;
            gl_FragDepth = f + f2;
            doFoo(returnFoo(foo), returnFloat(3.0));
            takeArgs(vec2(1.0, 2.0), foo.x);
            returnFloat(doFoo(foo, 7.0 + 9.0).x);

            vec3 comp1 = vec3(0.0, 0.0, 0.0);
            float f3 = float(comp1 == foo.multiArray[0][0]);

            outColor = vec4(f3, 0.0, 0.0, 0.0);
        })";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _uoutColor : vec4<f32>,
  gl_FragDepth_ : f32,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _uoutColor : vec4<f32>,
  @builtin(frag_depth) gl_FragDepth_ : f32,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

struct _uFoo_0
{
  _ux : f32,
  _uy : f32,
  _umultiArray : array<array<vec3<f32>, 3>, 2>,
  _uaMatrix : mat3x3<f32>,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;
;

fn _udoFoo(_ufoo : _uFoo_0, _uzw : f32) -> vec4<f32>
{
  return vec4<f32>((_ufoo)._ux, (_ufoo)._uy, _uzw, _uzw);
}

fn _ureturnFoo(_ufoo : _uFoo_0) -> _uFoo_0
{
  return _ufoo;
}

fn _ureturnFloat(_ux : f32) -> f32
{
  return _ux;
}

fn _utakeArgs(_ux : vec2<f32>, _uy : f32) -> f32
{
  return _uy;
}

fn _umain()
{
  var _ufoo : _uFoo_0;
  ((_ufoo)._ux) = (2.0f);
  ((_ufoo)._uy) = (2.0f);
  ((_ufoo)._umultiArray) = (array<array<vec3<f32>, 3>, 2>(array<vec3<f32>, 3>(vec3<f32>(1.0f, 2.0f, 3.0f), vec3<f32>(1.0f, 2.0f, 3.0f), vec3<f32>(1.0f, 2.0f, 3.0f)), array<vec3<f32>, 3>(vec3<f32>(4.0f, 5.0f, 6.0f), vec3<f32>(4.0f, 5.0f, 6.0f), vec3<f32>(4.0f, 5.0f, 6.0f))));
  var _uarrIndex : i32 = (1i);
  var _uf : f32 = (((((_ufoo)._umultiArray)[0i])[1i]).x);
  var _uf2 : f32 = (((((_ufoo)._umultiArray)[0i])[clamp((_uarrIndex), 0, 2)]).x);
  (ANGLE_output_global.gl_FragDepth_) = ((_uf) + (_uf2));
  _udoFoo(_ureturnFoo(_ufoo), _ureturnFloat(3.0f));
  _utakeArgs(vec2<f32>(1.0f, 2.0f), (_ufoo)._ux);
  _ureturnFloat((_udoFoo(_ufoo, 16.0f)).x);
  var _ucomp1 : vec3<f32> = (vec3<f32>(0.0f, 0.0f, 0.0f));
  var _uf3 : f32 = (f32(all((_ucomp1) == ((((_ufoo)._umultiArray)[0i])[0i]))));
  (ANGLE_output_global._uoutColor) = (vec4<f32>(_uf3, 0.0f, 0.0f, 0.0f));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._uoutColor = ANGLE_output_global._uoutColor;
  ANGLE_output_annotated.gl_FragDepth_ = ANGLE_output_global.gl_FragDepth_;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, OverloadedFunctions)
{
    const std::string &shaderString =
        R"(#version 310 es
        precision highp float;

        out vec4 outColor;

        struct Foo {
            float x;
            float y;
            vec3 multiArray[2][3];
            mat3 aMatrix;
        };

        vec4 doFoo(Foo foo)
        {
            return vec4(foo.x, foo.y, 0.0, 0.0);
        }

        vec4 doFoo(Foo foo, float zw)
        {
            return vec4(foo.x, foo.y, zw, zw);
        }

        vec4 doFoo(Foo[2] foo, float zw)
        {
            return vec4(foo[0].x, foo[0].y, zw, zw);
        }

        vec4 doFoo(Foo[3] foo, float zw)
        {
            return vec4(foo[0].x, foo[0].y, zw, zw);
        }

        vec4 doFoo(Foo[2][2] foo, float zw, mat2x2 a)
        {
            return vec4(foo[0][0].x, foo[0][0].y, zw, zw);
        }

        vec4 doFoo(Foo[2][2] foo, float zw, mat2x2 a, bvec2 b)
        {
            return vec4(foo[0][0].x, foo[0][0].y, zw, zw);
        }

        vec4 doFoo(Foo[2][2] foo, float zw, mat2x2 a, ivec2 b)
        {
            return vec4(foo[0][0].x, foo[0][0].y, zw, zw);
        }

        vec4 doFoo(Foo[2][2] foo, float zw, mat2x2 a, uvec2 b)
        {
            return vec4(foo[0][0].x, foo[0][0].y, zw, zw);
        }

        void main()
        {
            Foo foo;
            doFoo(foo);
            doFoo(foo, 3.0);
            doFoo(Foo[2](foo, foo), 3.0);
            doFoo(Foo[3](foo, foo, foo), 3.0);
            doFoo(Foo[2][2](Foo[2](foo, foo), Foo[2](foo, foo)), 3.0,
              mat2x2(1.0));
            doFoo(Foo[2][2](Foo[2](foo, foo), Foo[2](foo, foo)), 3.0,
              mat2x2(1.0), bvec2(true, false));
            doFoo(Foo[2][2](Foo[2](foo, foo), Foo[2](foo, foo)), 3.0,
              mat2x2(1.0), ivec2(1, 2));
            doFoo(Foo[2][2](Foo[2](foo, foo), Foo[2](foo, foo)), 3.0,
              mat2x2(1.0), uvec2(1, 2));

            outColor = vec4(foo.x, 0.0, 0.0, 0.0);
        })";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _uoutColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _uoutColor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

struct _uFoo_0
{
  _ux : f32,
  _uy : f32,
  _umultiArray : array<array<vec3<f32>, 3>, 2>,
  _uaMatrix : mat3x3<f32>,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _udoFoo(_ufoo : _uFoo_0) -> vec4<f32>
{
  return vec4<f32>((_ufoo)._ux, (_ufoo)._uy, 0.0f, 0.0f);
}

fn ANGLEfunc3005_udoFoo(_ufoo : _uFoo_0, _uzw : f32) -> vec4<f32>
{
  return vec4<f32>((_ufoo)._ux, (_ufoo)._uy, _uzw, _uzw);
}

fn ANGLEfunc3008_udoFoo(_ufoo : array<_uFoo_0, 2>, _uzw : f32) -> vec4<f32>
{
  return vec4<f32>(((_ufoo)[0i])._ux, ((_ufoo)[0i])._uy, _uzw, _uzw);
}

fn ANGLEfunc3011_udoFoo(_ufoo : array<_uFoo_0, 3>, _uzw : f32) -> vec4<f32>
{
  return vec4<f32>(((_ufoo)[0i])._ux, ((_ufoo)[0i])._uy, _uzw, _uzw);
}

fn ANGLEfunc3014_udoFoo(_ufoo : array<array<_uFoo_0, 2>, 2>, _uzw : f32, _ua : mat2x2<f32>) -> vec4<f32>
{
  return vec4<f32>((((_ufoo)[0i])[0i])._ux, (((_ufoo)[0i])[0i])._uy, _uzw, _uzw);
}

fn ANGLEfunc3018_udoFoo(_ufoo : array<array<_uFoo_0, 2>, 2>, _uzw : f32, _ua : mat2x2<f32>, _ub : vec2<bool>) -> vec4<f32>
{
  return vec4<f32>((((_ufoo)[0i])[0i])._ux, (((_ufoo)[0i])[0i])._uy, _uzw, _uzw);
}

fn ANGLEfunc3023_udoFoo(_ufoo : array<array<_uFoo_0, 2>, 2>, _uzw : f32, _ua : mat2x2<f32>, _ub : vec2<i32>) -> vec4<f32>
{
  return vec4<f32>((((_ufoo)[0i])[0i])._ux, (((_ufoo)[0i])[0i])._uy, _uzw, _uzw);
}

fn ANGLEfunc3028_udoFoo(_ufoo : array<array<_uFoo_0, 2>, 2>, _uzw : f32, _ua : mat2x2<f32>, _ub : vec2<u32>) -> vec4<f32>
{
  return vec4<f32>((((_ufoo)[0i])[0i])._ux, (((_ufoo)[0i])[0i])._uy, _uzw, _uzw);
}

fn _umain()
{
  var _ufoo : _uFoo_0;
  _udoFoo(_ufoo);
  ANGLEfunc3005_udoFoo(_ufoo, 3.0f);
  ANGLEfunc3008_udoFoo(array<_uFoo_0, 2>(_ufoo, _ufoo), 3.0f);
  ANGLEfunc3011_udoFoo(array<_uFoo_0, 3>(_ufoo, _ufoo, _ufoo), 3.0f);
  ANGLEfunc3014_udoFoo(array<array<_uFoo_0, 2>, 2>(array<_uFoo_0, 2>(_ufoo, _ufoo), array<_uFoo_0, 2>(_ufoo, _ufoo)), 3.0f, mat2x2<f32>(1.0f, 0.0f, 0.0f, 1.0f));
  ANGLEfunc3018_udoFoo(array<array<_uFoo_0, 2>, 2>(array<_uFoo_0, 2>(_ufoo, _ufoo), array<_uFoo_0, 2>(_ufoo, _ufoo)), 3.0f, mat2x2<f32>(1.0f, 0.0f, 0.0f, 1.0f), vec2<bool>(true, false));
  ANGLEfunc3023_udoFoo(array<array<_uFoo_0, 2>, 2>(array<_uFoo_0, 2>(_ufoo, _ufoo), array<_uFoo_0, 2>(_ufoo, _ufoo)), 3.0f, mat2x2<f32>(1.0f, 0.0f, 0.0f, 1.0f), vec2<i32>(1i, 2i));
  ANGLEfunc3028_udoFoo(array<array<_uFoo_0, 2>, 2>(array<_uFoo_0, 2>(_ufoo, _ufoo), array<_uFoo_0, 2>(_ufoo, _ufoo)), 3.0f, mat2x2<f32>(1.0f, 0.0f, 0.0f, 1.0f), vec2<u32>(1u, 2u));
  (ANGLE_output_global._uoutColor) = (vec4<f32>((_ufoo)._ux, 0.0f, 0.0f, 0.0f));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._uoutColor = ANGLE_output_global._uoutColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, ModifyFunctionParameters)
{
    const std::string &shaderString =
        R"(#version 310 es
        precision highp float;

        out vec4 outColor;

        struct Foo {
            float x;
            float y;
        };

        vec4 doFoo(Foo foo, float zw)
        {
            foo.x = foo.y;
            return vec4(foo.x, foo.y, zw, zw);
        }

        float returnFloat(float x) {
          x += 5.0;
          return x;
        }

        float takeArgs(vec2 x, float y, float z) {
          y -= x.x;
          z -= 1.0;
          return y;
        }

        void main()
        {
            Foo foo;
            // Struct field accesses.
            foo.x = 2.0;
            foo.y = 2.0;

            doFoo(foo, returnFloat(3.0));
            takeArgs(vec2(1.0, 2.0), foo.x, 7.0);
            float f3 = returnFloat(doFoo(foo, 7.0 + 9.0).x);

            outColor = vec4(f3, 0.0, 0.0, 0.0);
        })";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _uoutColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _uoutColor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

struct _uFoo_0
{
  _ux : f32,
  _uy : f32,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _udoFoo(_ufoo : _uFoo_0, _uzw : f32) -> vec4<f32>
{
  var sbc8 : _uFoo_0 = (_ufoo);
  ((sbc8)._ux) = ((sbc8)._uy);
  return vec4<f32>((sbc8)._ux, (sbc8)._uy, _uzw, _uzw);
}

fn _ureturnFloat(_ux : f32) -> f32
{
  var sbc9 : f32 = (_ux);
  (sbc9) += (5.0f);
  return sbc9;
}

fn _utakeArgs(_ux : vec2<f32>, _uy : f32, _uz : f32) -> f32
{
  var sbca : f32 = (_uy);
  var sbcb : f32 = (_uz);
  (sbca) -= ((_ux).x);
  (sbcb) -= (1.0f);
  return sbca;
}

fn _umain()
{
  var _ufoo : _uFoo_0;
  ((_ufoo)._ux) = (2.0f);
  ((_ufoo)._uy) = (2.0f);
  _udoFoo(_ufoo, _ureturnFloat(3.0f));
  _utakeArgs(vec2<f32>(1.0f, 2.0f), (_ufoo)._ux, 7.0f);
  var _uf3 : f32 = (_ureturnFloat((_udoFoo(_ufoo, 16.0f)).x));
  (ANGLE_output_global._uoutColor) = (vec4<f32>(_uf3, 0.0f, 0.0f, 0.0f));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._uoutColor = ANGLE_output_global._uoutColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, MultiElementSwizzle)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        in vec3 inVec;
        out vec4 outColor;

        void main()
        {
          outColor = vec4(0.0, 0.0, 0.0, 0.0);

          // Unimplemented or buggy:
          // outColor.xy += 0.25;
          // (outColor.xy + 0.25, outColor.yz) += 0.25;

          outColor.zx = vec2(1.0, 1.0);

          outColor.zx = inVec.xz;

          outColor.xy *= mat2(1.0, 0.0, 0.0, 1.0);
        })";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Input_Global {
  _uinVec : vec3<f32>,
};

var<private> ANGLE_input_global : ANGLE_Input_Global;

struct ANGLE_Input_Annotated {
  @location(@@@@@@) _uinVec : vec3<f32>,
};

struct ANGLE_Output_Global {
  _uoutColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _uoutColor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;
;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  (ANGLE_output_global._uoutColor) = (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f));
  var sbbc : vec2<f32> = (vec2<f32>(1.0f, 1.0f));
  ((ANGLE_output_global._uoutColor).z) = ((sbbc).x);
  ((ANGLE_output_global._uoutColor).x) = ((sbbc).y);
  var sbbd : vec2<f32> = ((ANGLE_input_global._uinVec).xz);
  ((ANGLE_output_global._uoutColor).z) = ((sbbd).x);
  ((ANGLE_output_global._uoutColor).x) = ((sbbd).y);
  var sbbe : mat2x2<f32> = (mat2x2<f32>(1.0f, 0.0f, 0.0f, 1.0f));
  ((ANGLE_output_global._uoutColor).x) = ((((ANGLE_output_global._uoutColor).xy) * (sbbe)).x);
  ((ANGLE_output_global._uoutColor).y) = ((((ANGLE_output_global._uoutColor).xy) * (sbbe)).y);
}
@fragment
fn wgslMain(ANGLE_input_annotated : ANGLE_Input_Annotated) -> ANGLE_Output_Annotated
{
  ANGLE_input_global._uinVec = ANGLE_input_annotated._uinVec;
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._uoutColor = ANGLE_output_global._uoutColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, ControlFlow)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        int ifElseDemo() {
          int x = 5;
          if (x == 5) {
            return 6;
          } else if (x == 6) {
            return 7;
          } else {
            return 8;
          }
        }

        void switchDemo() {
          int x = 5;
          switch (x) {
          case 5:
          case 6:
            discard;
          case 7: {
            return;
          }
          case 8:
          case 9:
            {
              x = 7;
            }
            return;
          default:
            return;
          }
        }

        void forLoopDemo() {
          for (int i = 0; i < 5; i++) {
            if (i == 4) {
              break;
            } else if (i == 5) {
              continue;
            }
          }
        }

        void whileLoopDemo() {
          int i = 0;
          while (i < 5) {
            i++;
          }

          do {
            i++;
          } while (i < 5);
        }

        void main()
        {
          ifElseDemo();
          switchDemo();
          forLoopDemo();
          whileLoopDemo();
        })";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _uifElseDemo() -> i32
{
  var _ux : i32 = (5i);
  if ((_ux) == (5i))
  {
    return 6i;
  }
  else
  {
    if ((_ux) == (6i))
    {
      return 7i;
    }
    else
    {
      return 8i;
    }
  }
}

fn _uswitchDemo()
{
  var _ux : i32 = (5i);
  switch _ux
  {
    case 5i, 6i:
    {
      discard;
    }
    case 7i:
    {
      {
        return;
      }
    }
    case 8i, 9i:
    {
      {
        (_ux) = (7i);
      }
      return;
    }
    case default:
    {
      return;
    }
  }
}

fn _uforLoopDemo()
{
  for (var _ui : i32 = (0i); (_ui) < (5i); (_ui)++)
  {
    if ((_ui) == (4i))
    {
      break;
    }
    else
    {
      if ((_ui) == (5i))
      {
        continue;
      }
    }
  }
}

fn _uwhileLoopDemo()
{
  var _ui : i32 = (0i);
  while ((_ui) < (5i))
  {
    (_ui)++;
  }
  loop {
    {
      (_ui)++;
    }
    continuing {
      break if !((_ui) < (5i));
    }
  }
}

fn _umain()
{
  _uifElseDemo();
  _uswitchDemo();
  _uforLoopDemo();
  _uwhileLoopDemo();
}
@fragment
fn wgslMain()
{
  _umain();
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, ChainedAssignment)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        in vec4 inColor;
        layout (location = 0) out vec4 color1;
        layout (location = 1) out vec4 color2;

        float globVar = 1.0;

        void main()
        {
          vec4 tempColor;
          if ((tempColor = inColor).x == 1.0) {
              color1 = color2 = inColor;
          }
        })";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
fn ANGLE_assignPriv_0(dest : ptr<private, vec4<f32>>, src : vec4<f32>) -> vec4<f32>  {
  *dest = src;
  return *dest;
}
fn ANGLE_assignFunc_0(dest : ptr<function, vec4<f32>>, src : vec4<f32>) -> vec4<f32>  {
  *dest = src;
  return *dest;
}
struct ANGLE_Input_Global {
  _uinColor : vec4<f32>,
};

var<private> ANGLE_input_global : ANGLE_Input_Global;

struct ANGLE_Input_Annotated {
  @location(@@@@@@) _uinColor : vec4<f32>,
};

struct ANGLE_Output_Global {
  _ucolor1 : vec4<f32>,
  _ucolor2 : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ucolor1 : vec4<f32>,
  @location(@@@@@@) _ucolor2 : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;
;
;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  var _utempColor : vec4<f32>;
  if (((ANGLE_assignFunc_0(&_utempColor, ANGLE_input_global._uinColor)).x) == (1.0f))
  {
    (ANGLE_output_global._ucolor1) = (ANGLE_assignPriv_0(&ANGLE_output_global._ucolor2, ANGLE_input_global._uinColor));
  }
}
@fragment
fn wgslMain(ANGLE_input_annotated : ANGLE_Input_Annotated) -> ANGLE_Output_Annotated
{
  ANGLE_input_global._uinColor = ANGLE_input_annotated._uinColor;
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ucolor1 = ANGLE_output_global._ucolor1;
  ANGLE_output_annotated._ucolor2 = ANGLE_output_global._ucolor2;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, IncrementDecrement)
{

    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        out vec4 color;

        float globVar = 1.0;

        void main()
        {
          for (int i = 0; i < 5; i++) {
              color.x++;
          }

          uint i = 0u;
          while (i++ < 5u) {
              color.y++;
          }

          color++;

          ivec4 iv = ivec4(1,2,3,4);
          iv++;
          ++iv;
          color.x += float(iv.x);

          mat2x2 m = mat2x2(4);
          m++;

          color.xy *= m;

          mat2x2 m2 = m++;

          color.xy *= m2;

          color++;

          globVar++;

          color.x += globVar;
        })";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
fn ANGLE_preIncPriv_4(x : ptr<private, vec4<i32>>) -> vec4<i32> {
  (*x) += vec4<i32>(1);
  return *x;
}
fn ANGLE_preIncFunc_4(x : ptr<function, vec4<i32>>) -> vec4<i32> {
  (*x) += vec4<i32>(1);
  return *x;
}
fn ANGLE_postIncPriv_0(x : ptr<private, f32>) -> f32 {
  var old = *x;
  (*x) += f32(1);
  return old;
}
fn ANGLE_postIncFunc_0(x : ptr<function, f32>) -> f32 {
  var old = *x;
  (*x) += f32(1);
  return old;
}
fn ANGLE_postIncPriv_5(x : ptr<private, mat2x2<f32>>) -> mat2x2<f32> {
  var old = *x;
  (*x) += mat2x2<f32>(1, 1, 1, 1);
  return old;
}
fn ANGLE_postIncFunc_5(x : ptr<function, mat2x2<f32>>) -> mat2x2<f32> {
  var old = *x;
  (*x) += mat2x2<f32>(1, 1, 1, 1);
  return old;
}
fn ANGLE_postIncPriv_2(x : ptr<private, vec4<f32>>) -> vec4<f32> {
  var old = *x;
  (*x) += vec4<f32>(1);
  return old;
}
fn ANGLE_postIncFunc_2(x : ptr<function, vec4<f32>>) -> vec4<f32> {
  var old = *x;
  (*x) += vec4<f32>(1);
  return old;
}
fn ANGLE_postIncPriv_3(x : ptr<private, vec4<i32>>) -> vec4<i32> {
  var old = *x;
  (*x) += vec4<i32>(1);
  return old;
}
fn ANGLE_postIncFunc_3(x : ptr<function, vec4<i32>>) -> vec4<i32> {
  var old = *x;
  (*x) += vec4<i32>(1);
  return old;
}
fn ANGLE_postIncPriv_1(x : ptr<private, u32>) -> u32 {
  var old = *x;
  (*x) += u32(1);
  return old;
}
fn ANGLE_postIncFunc_1(x : ptr<function, u32>) -> u32 {
  var old = *x;
  (*x) += u32(1);
  return old;
}
struct ANGLE_Output_Global {
  _ucolor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ucolor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;
var<private> _uglobVar : f32 = (1.0f);

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  for (var _ui : i32 = (0i); (_ui) < (5i); (_ui)++)
  {
    ANGLE_postIncPriv_0(&((ANGLE_output_global._ucolor).x));
  }
  var _ui : u32 = (0u);
  while ((ANGLE_postIncFunc_1(&(_ui))) < (5u))
  {
    ANGLE_postIncPriv_0(&((ANGLE_output_global._ucolor).y));
  }
  ANGLE_postIncPriv_2(&(ANGLE_output_global._ucolor));
  var _uiv : vec4<i32> = (vec4<i32>(1i, 2i, 3i, 4i));
  ANGLE_postIncFunc_3(&(_uiv));
  ANGLE_preIncFunc_4(&(_uiv));
  ((ANGLE_output_global._ucolor).x) += (f32((_uiv).x));
  var _um : mat2x2<f32> = (mat2x2<f32>(4.0f, 0.0f, 0.0f, 4.0f));
  ANGLE_postIncFunc_5(&(_um));
  var sbc1 : mat2x2<f32> = (_um);
  ((ANGLE_output_global._ucolor).x) = ((((ANGLE_output_global._ucolor).xy) * (sbc1)).x);
  ((ANGLE_output_global._ucolor).y) = ((((ANGLE_output_global._ucolor).xy) * (sbc1)).y);
  var _um2 : mat2x2<f32> = (ANGLE_postIncFunc_5(&(_um)));
  var sbc2 : mat2x2<f32> = (_um2);
  ((ANGLE_output_global._ucolor).x) = ((((ANGLE_output_global._ucolor).xy) * (sbc2)).x);
  ((ANGLE_output_global._ucolor).y) = ((((ANGLE_output_global._ucolor).xy) * (sbc2)).y);
  ANGLE_postIncPriv_2(&(ANGLE_output_global._ucolor));
  ANGLE_postIncPriv_0(&(_uglobVar));
  ((ANGLE_output_global._ucolor).x) += (_uglobVar);
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ucolor = ANGLE_output_global._ucolor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// Test that the shift amounts are converted into u32 or vecN<u32>, as WGSL requires, when they are
// signed, or scalars that shift vectors. The constant amounts are masked to 5 bits, as WGSL rejects
// the constant amounts that are not less than 32.
TEST_F(WGSLOutputTest, ShiftAmounts)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;
        precision highp int;

        uniform int i;
        uniform uint u;
        uniform ivec2 iv;
        uniform uvec2 uv;

        out vec4 color;

        void main()
        {
            int a = i << i;
            uint b = u >> i;
            int c = i << u;
            ivec2 d = iv << i;
            uvec2 e = uv >> iv;
            ivec2 f = iv << u;
            ivec2 g = iv >> uv;
            a <<= i;
            b >>= u;
            d >>= i;
            e <<= iv;
            f <<= u;
            int h = (a >>= i) + 1;
            int k = i << 3;
            int l = i >> 33;
            uint m = u << -1;
            ivec2 n = iv >> ivec2(1, -1);
            uvec2 o = uv << 2;
            uvec2 p = uv >> 34u;
            color = vec4(float(a + c + h + k + l + d.x + f.x + g.x + n.x),
                         float(b + e.x + m + o.x + p.x), 0.0, 0.0);
        })";
    const std::string &assignFunctionString =
        R"(fn ANGLE_assignPriv_0(dest : ptr<private, i32>, src : u32) -> i32  {
  *dest >>= src;
  return *dest;
}
fn ANGLE_assignFunc_0(dest : ptr<function, i32>, src : u32) -> i32  {
  *dest >>= src;
  return *dest;
}
)";
    const std::string &mainString =
        R"(fn _umain()
{
  var _ua : i32 = (((ANGLE_defaultUniformBlock)._ui) << (u32((ANGLE_defaultUniformBlock)._ui)));
  var _ub : u32 = (((ANGLE_defaultUniformBlock)._uu) >> (u32((ANGLE_defaultUniformBlock)._ui)));
  var _uc : i32 = (((ANGLE_defaultUniformBlock)._ui) << ((ANGLE_defaultUniformBlock)._uu));
  var _ud : vec2<i32> = (((ANGLE_defaultUniformBlock)._uiv) << (vec2<u32>(u32((ANGLE_defaultUniformBlock)._ui))));
  var _ue : vec2<u32> = (((ANGLE_defaultUniformBlock)._uuv) >> (vec2<u32>((ANGLE_defaultUniformBlock)._uiv)));
  var _uf : vec2<i32> = (((ANGLE_defaultUniformBlock)._uiv) << (vec2<u32>((ANGLE_defaultUniformBlock)._uu)));
  var _ug : vec2<i32> = (((ANGLE_defaultUniformBlock)._uiv) >> ((ANGLE_defaultUniformBlock)._uuv));
  (_ua) <<= (u32((ANGLE_defaultUniformBlock)._ui));
  (_ub) >>= ((ANGLE_defaultUniformBlock)._uu);
  (_ud) >>= (vec2<u32>(u32((ANGLE_defaultUniformBlock)._ui)));
  (_ue) <<= (vec2<u32>((ANGLE_defaultUniformBlock)._uiv));
  (_uf) <<= (vec2<u32>((ANGLE_defaultUniformBlock)._uu));
  var _uh : i32 = ((ANGLE_assignFunc_0(&_ua, u32((ANGLE_defaultUniformBlock)._ui))) + (1i));
  var _uk : i32 = (((ANGLE_defaultUniformBlock)._ui) << (3u));
  var _ul : i32 = (((ANGLE_defaultUniformBlock)._ui) >> (1u));
  var _um : u32 = (((ANGLE_defaultUniformBlock)._uu) << (31u));
  var _un : vec2<i32> = (((ANGLE_defaultUniformBlock)._uiv) >> (vec2<u32>(1u, 31u)));
  var _uo : vec2<u32> = (((ANGLE_defaultUniformBlock)._uuv) << (vec2<u32>(2u, 2u)));
  var _up : vec2<u32> = (((ANGLE_defaultUniformBlock)._uuv) >> (vec2<u32>(2u, 2u)));
  (ANGLE_output_global._ucolor) = (vec4<f32>(f32(((((((((_ua) + (_uc)) + (_uh)) + (_uk)) + (_ul)) + ((_ud).x)) + ((_uf).x)) + ((_ug).x)) + ((_un).x)), f32(((((_ub) + ((_ue).x)) + (_um)) + ((_uo).x)) + ((_up).x)), 0.0f, 0.0f));
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(assignFunctionString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that mod() of floats is a function of the prelude that computes x - y * floor(x / y), for
// each combination of argument types, instead of the % of WGSL, which truncates x / y.
TEST_F(WGSLOutputTest, ModFloat)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform float f;
        uniform vec3 v;

        out vec4 color;

        void main()
        {
            float a = mod(f, 2.0);
            vec3 b = mod(v, f);
            vec3 c = mod(v, v);
            vec3 d = mod(v, 3.0);
            color = vec4(a + b.x + c.x + d.x);
        })";
    const std::string &preludeString =
        R"(fn ANGLE_mod_0(x : f32, y : f32) -> f32 {
  return x - y * floor(x / y);
}
fn ANGLE_mod_1(x : vec3<f32>, y : f32) -> vec3<f32> {
  return x - y * floor(x / y);
}
fn ANGLE_mod_2(x : vec3<f32>, y : vec3<f32>) -> vec3<f32> {
  return x - y * floor(x / y);
}
)";
    const std::string &mainString =
        R"(fn _umain()
{
  var _ua : f32 = (ANGLE_mod_0((ANGLE_defaultUniformBlock)._uf, 2.0f));
  var _ub : vec3<f32> = (ANGLE_mod_1((ANGLE_defaultUniformBlock)._uv, (ANGLE_defaultUniformBlock)._uf));
  var _uc : vec3<f32> = (ANGLE_mod_2((ANGLE_defaultUniformBlock)._uv, (ANGLE_defaultUniformBlock)._uv));
  var _ud : vec3<f32> = (ANGLE_mod_1((ANGLE_defaultUniformBlock)._uv, 3.0f));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(preludeString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(notFoundInCode(" % ")) << outputCode(SH_WGSL_OUTPUT);
}

// Test that modf() is a function of the shader for each type, which sets the out parameter to the
// whole part, trunc(x), and returns the fractional part, x - trunc(x).
TEST_F(WGSLOutputTest, Modf)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform float f;
        uniform vec2 v;

        out vec4 color;

        void main()
        {
            float i;
            vec2 i2;
            float a = modf(f, i);
            vec2 b = modf(v, i2);
            color = vec4(a, i, b + i2);
        })";
    const std::string &functionsString =
        R"(fn sbc1(sbc2 : f32, sbc3 : ptr<function, f32>) -> f32
{
  ((*sbc3)) = (trunc(sbc2));
  return (sbc2) - ((*sbc3));
}

fn sbc4(sbc5 : vec2<f32>, sbc6 : ptr<function, vec2<f32>>) -> vec2<f32>
{
  ((*sbc6)) = (trunc(sbc5));
  return (sbc5) - ((*sbc6));
}
)";
    const std::string &mainString =
        R"(  var _ua : f32 = (sbc1((ANGLE_defaultUniformBlock)._uf, &_ui));
  var _ub : vec2<f32> = (sbc4((ANGLE_defaultUniformBlock)._uv, &_ui2));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(functionsString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(notFoundInCode("modf(")) << outputCode(SH_WGSL_OUTPUT);
}

// Test that == and != of arrays, and of structs that contain arrays, are functions of the prelude
// that compare all of the elements, and that != of vectors is true if any of the components
// differ.
TEST_F(WGSLOutputTest, ArrayEquality)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform vec2 u;

        struct S
        {
            vec2 v[2];
        };

        out vec4 color;

        void main()
        {
            vec2 a[2] = vec2[2](u, u);
            S s = S(a);
            bool b = a == vec2[2](u, vec2(1.0));
            bool c = s != S(a);
            bool d = u != vec2(1.0);
            color = vec4(b, c, d, 1.0);
        })";
    const std::string &preludeString =
        R"(fn ANGLE_equal_0(a : array<vec2<f32>, 2>, b : array<vec2<f32>, 2>) -> bool {
  for (var i = 0u; i < 2u; i++) {
    if (!(all(a[i] == b[i]))) {
      return false;
    }
  }
  return true;
}
fn ANGLE_equal_1(a : _uS_0, b : _uS_0) -> bool {
  return ANGLE_equal_0(a._uv, b._uv);
}
)";
    const std::string &mainString =
        R"(  var _ub : bool = (ANGLE_equal_0(_ua, array<vec2<f32>, 2>((ANGLE_defaultUniformBlock)._uu, vec2<f32>(1.0f, 1.0f))));
  var _uc : bool = (!ANGLE_equal_1(_us, _uS_0(_ua)));
  var _ud : bool = (any(((ANGLE_defaultUniformBlock)._uu) != (vec2<f32>(1.0f, 1.0f))));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(preludeString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that faceforward(), reflect() and refract() of floats are functions of the prelude, as the
// WGSL built-ins take vectors only.
TEST_F(WGSLOutputTest, GeometricFunctionsOfFloats)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform float f;
        uniform vec2 v;

        out vec4 color;

        void main()
        {
            float a = faceforward(f, 2.0, f);
            float b = reflect(f, 2.0);
            float c = refract(f, 2.0, f);
            vec2 d = faceforward(v, v, v) + reflect(v, v) + refract(v, v, f);
            color = vec4(a, b, c, d.x);
        })";
    const std::string &preludeString =
        R"(fn ANGLE_faceForward_0(x : f32, y : f32, z : f32) -> f32 {
  return select(-x, x, z * y < 0.0);
}
fn ANGLE_reflect_1(x : f32, y : f32) -> f32 {
  return x - 2.0 * y * x * y;
}
fn ANGLE_refract_2(x : f32, y : f32, z : f32) -> f32 {
  let k = 1.0 - z * z * (1.0 - y * x * y * x);
  if (k < 0.0) {
    return 0.0;
  }
  return z * x - (z * y * x + sqrt(k)) * y;
}
)";
    const std::string &mainString =
        R"(  var _ua : f32 = (ANGLE_faceForward_0((ANGLE_defaultUniformBlock)._uf, 2.0f, (ANGLE_defaultUniformBlock)._uf));
  var _ub : f32 = (ANGLE_reflect_1((ANGLE_defaultUniformBlock)._uf, 2.0f));
  var _uc : f32 = (ANGLE_refract_2((ANGLE_defaultUniformBlock)._uf, 2.0f, (ANGLE_defaultUniformBlock)._uf));
  var _ud : vec2<f32> = (((faceForward((ANGLE_defaultUniformBlock)._uv, (ANGLE_defaultUniformBlock)._uv, (ANGLE_defaultUniformBlock)._uv)) + (reflect((ANGLE_defaultUniformBlock)._uv, (ANGLE_defaultUniformBlock)._uv))) + (refract((ANGLE_defaultUniformBlock)._uv, (ANGLE_defaultUniformBlock)._uv, (ANGLE_defaultUniformBlock)._uf)));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(preludeString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that matrixCompMult() is a function of the prelude that multiplies the columns of the
// matrices.
TEST_F(WGSLOutputTest, MatrixCompMult)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform mat2 m2;
        uniform mat3x4 m34;

        out vec4 color;

        void main()
        {
            mat2 a = matrixCompMult(m2, m2);
            mat3x4 b = matrixCompMult(m34, m34);
            color = vec4(a[0], b[0].xy);
        })";
    const std::string &preludeString =
        R"(fn ANGLE_matrixCompMult_0(x : mat2x2<f32>, y : mat2x2<f32>) -> mat2x2<f32> {
  return mat2x2<f32>(x[0] * y[0], x[1] * y[1]);
}
fn ANGLE_matrixCompMult_1(x : mat3x4<f32>, y : mat3x4<f32>) -> mat3x4<f32> {
  return mat3x4<f32>(x[0] * y[0], x[1] * y[1], x[2] * y[2]);
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(preludeString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode("var _ub : mat3x4<f32> = (ANGLE_matrixCompMult_1("))
        << outputCode(SH_WGSL_OUTPUT);
}

// Test that outerProduct() is a function of the prelude whose column i is c * r[i].
TEST_F(WGSLOutputTest, OuterProduct)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform vec2 c;
        uniform vec3 r;

        out vec4 color;

        void main()
        {
            mat3x2 a = outerProduct(c, r);
            color = vec4(a[0], a[2]);
        })";
    const std::string &preludeString =
        R"(fn ANGLE_outerProduct_0(x : vec2<f32>, y : vec3<f32>) -> mat3x2<f32> {
  return mat3x2<f32>(x * y[0], x * y[1], x * y[2]);
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(preludeString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode("var _ua : mat3x2<f32> = (ANGLE_outerProduct_0("))
        << outputCode(SH_WGSL_OUTPUT);
}

// Test that inverse() is a function of the prelude for each size of matrix.
TEST_F(WGSLOutputTest, Inverse)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform mat2 m2;
        uniform mat3 m3;
        uniform mat4 m4;

        out vec4 color;

        void main()
        {
            mat2 a = inverse(m2);
            mat3 b = inverse(m3);
            mat4 c = inverse(m4);
            color = vec4(a[0], b[0].x, c[0].x);
        })";
    const std::string &preludeString =
        R"(fn ANGLE_inverse_0(x : mat2x2<f32>) -> mat2x2<f32> {
  let d = x[0][0] * x[1][1] - x[1][0] * x[0][1];
  return mat2x2<f32>(x[1][1], -x[0][1], -x[1][0], x[0][0]) * (1.0 / d);
}
fn ANGLE_inverse_1(x : mat3x3<f32>) -> mat3x3<f32> {
  let r0 = cross(x[1], x[2]);
  let r1 = cross(x[2], x[0]);
  let r2 = cross(x[0], x[1]);
  return transpose(mat3x3<f32>(r0, r1, r2)) * (1.0 / dot(x[0], r0));
}
fn ANGLE_inverse_2(x : mat4x4<f32>) -> mat4x4<f32> {
  let b00 = x[0][0] * x[1][1] - x[0][1] * x[1][0];
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(preludeString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode("var _uc : mat4x4<f32> = (ANGLE_inverse_2("))
        << outputCode(SH_WGSL_OUTPUT);
}

// Test that mix() with a bool or bvec selector is select(), whose arguments are in the same order.
TEST_F(WGSLOutputTest, MixWithBoolSelector)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform float f;
        uniform vec3 v;
        uniform bool b;
        uniform bvec3 bv;

        out vec4 color;

        void main()
        {
            float a = mix(f, 2.0, b);
            vec3 c = mix(v, vec3(1.0), bv);
            color = vec4(a, c);
        })";
    const std::string &mainString =
        R"(  var _ua : f32 = (select((ANGLE_defaultUniformBlock)._uf, 2.0f, bool((ANGLE_defaultUniformBlock)._ub)));
  var _uc : vec3<f32> = (select((ANGLE_defaultUniformBlock)._uv, vec3<f32>(1.0f, 1.0f, 1.0f), (vec3<u32>(0u) != (ANGLE_defaultUniformBlock)._ubv)));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the out and inout arguments that are components of vectors are passed through
// temporaries, and are assigned through a pointer to the vector, as WGSL can't take the address of
// a component of a vector.
TEST_F(WGSLOutputTest, OutArgumentsThatAreVectorComponents)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform int i;

        out vec4 color;

        void setToOne(out float x)
        {
            x = 1.0;
        }

        void main()
        {
            vec4 v = vec4(0.0);
            setToOne(v.y);
            setToOne(v[i]);
            color = v;
        })";
    const std::string &functionsString =
        R"(fn sbc4()
{
  let sbc1 : ptr<private, vec4<f32>> = (&(_uv));
  var sbc0 : f32;
  _usetToOne(&sbc0);
  (((*sbc1)).y) = (sbc0);
}

fn sbca()
{
  let sbc6 : ptr<private, vec4<f32>> = (&(_uv));
  var sbc9 : i32 = ((ANGLE_defaultUniformBlock)._ui);
  var sbc5 : f32;
  _usetToOne(&sbc5);
  (((*sbc6))[clamp((sbc9), 0, 3)]) = (sbc5);
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(functionsString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the out and inout arguments that are components of swizzles of vectors selected with
// indices are passed through temporaries, and are assigned through a pointer to the vector, with
// the offsets of the components in the vector.
TEST_F(WGSLOutputTest, OutArgumentsThatAreIndexedComponentsOfSwizzles)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform int i;

        out vec4 color;

        void setToOne(out float x)
        {
            x = 1.0;
        }

        void main()
        {
            vec4 v = vec4(0.0);
            setToOne(v.zyx[1]);
            setToOne(v.wzyx.yx[i]);
            color = v;
        })";
    const std::string &functionsString =
        R"(fn sbc4()
{
  let sbc1 : ptr<private, vec4<f32>> = (&(_uv));
  var sbc0 : f32;
  _usetToOne(&sbc0);
  (((*sbc1)).y) = (sbc0);
}

fn sbca()
{
  let sbc6 : ptr<private, vec4<f32>> = (&(_uv));
  var sbc9 : i32 = ((vec2<i32>(2i, 3i))[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 1)]);
  var sbc5 : f32;
  _usetToOne(&sbc5);
  (((*sbc6))[clamp((sbc9), 0, 3)]) = (sbc5);
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(functionsString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the constants that are infinities and NaNs are bitcasts of private variables, which are
// runtime expressions, as the WGSL const-expressions can't evaluate to infinities and NaNs. The
// constants and global variables initialized with them are variables initialized at runtime.
TEST_F(WGSLOutputTest, NonFiniteConstants)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform float f;

        const float kInf = 1e40;
        const float kValues[2] = float[2](-1e40, 0.0 / 0.0);
        float gInf = 1e40;

        out vec4 color;

        void main()
        {
            const float localValues[2] = float[2](1.0, -1e40);
            color = vec4(f * kInf, kValues[int(f)], gInf, localValues[int(f)]);
        })";
    const std::string &preludeString =
        R"(var<private> ANGLE_positiveInfinityBits : u32 = 0x7f800000u;
var<private> ANGLE_negativeInfinityBits : u32 = 0xff800000u;
var<private> ANGLE_NaNBits : u32 = 0x7fc00000u;
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(preludeString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode("var<private> _ukValues : array<f32, 2>;\n"))
        << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode("var<private> _ugInf : f32;\n")) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(
        foundInCode("  (_ukValues) = (array<f32, 2>(bitcast<f32>(ANGLE_negativeInfinityBits), "
                    "bitcast<f32>(ANGLE_NaNBits)));\n"))
        << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode("  (_ugInf) = (bitcast<f32>(ANGLE_positiveInfinityBits));\n"))
        << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(
        foundInCode("  var _ulocalValues : array<f32, 2> = (array<f32, 2>(1.0f, "
                    "bitcast<f32>(ANGLE_negativeInfinityBits)));\n"))
        << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(notFoundInCode("INVALID")) << outputCode(SH_WGSL_OUTPUT);
}

TEST_F(WGSLOutputTest, GLFragColorWithUniform)
{
    const std::string &shaderString =
        R"(
uniform mediump vec4 u_color;
void main(void)
{
    gl_FragColor = u_color;
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  gl_FragColor_ : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(0) gl_FragColor_ : vec4<f32>,
};

@group(0) @binding(1) var<uniform> ANGLE_defaultUniformBlock : ANGLE_DefaultUniformBlock;
@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

struct ANGLE_DefaultUniformBlock
{
  @align(16) _uu_color : vec4<f32>,
};

;

fn _umain()
{
  (ANGLE_output_global.gl_FragColor_) = ((ANGLE_defaultUniformBlock)._uu_color);
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated.gl_FragColor_ = ANGLE_output_global.gl_FragColor_;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, UniformsWithNestedStructs)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;
struct NestedUniforms {
    float x;
};
struct Uniforms {
    NestedUniforms a;
    float b;
    float c;
    float[5] d;
    float e;
    vec3 f[7];
    float[5] g;
};
uniform Uniforms unis;
out vec4 fragColor;
void main() {
    float[5] dCopy = unis.d;
    fragColor = vec4(unis.a.x, unis.b, unis.c, dCopy[1]);
    fragColor += vec4(unis.d[2], unis.e, unis.f[0][2], (unis.e > 0.5 ? unis.d : unis.g)[1]);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(0) @binding(1) var<uniform> ANGLE_defaultUniformBlock : ANGLE_DefaultUniformBlock;
@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLE_wrapped_float
{
  @align(16) elem : f32
};
fn ANGLE_Convert_Array5_ANGLE_wrapped_float_ElementsTo_float_Elements(wrappedArr : array<ANGLE_wrapped_float, 5>) -> array<f32, 5>
{
  var retVal : array<f32, 5>;
  for (var i : u32 = 0; i < 5; i++) {;
    retVal[i] = wrappedArr[i].elem;
  }
  return retVal;
}
struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

struct _uNestedUniforms_0
{
  @align(16) _ux : f32,
};

struct _uUniforms_0
{
  @align(16) _ua : _uNestedUniforms_0,
  @align(16) _ub : f32,
  _uc : f32,
  @align(16) _ud : array<ANGLE_wrapped_float, 5>,
  _ue : f32,
  @align(16) _uf : array<vec3<f32>, 7>,
  @align(16) _ug : array<ANGLE_wrapped_float, 5>,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;
;

struct ANGLE_DefaultUniformBlock
{
  @align(16) _uunis : _uUniforms_0,
};

;

fn _umain()
{
  var _udCopy : array<f32, 5> = (ANGLE_Convert_Array5_ANGLE_wrapped_float_ElementsTo_float_Elements(((ANGLE_defaultUniformBlock)._uunis)._ud));
  (ANGLE_output_global._ufragColor) = (vec4<f32>((((ANGLE_defaultUniformBlock)._uunis)._ua)._ux, ((ANGLE_defaultUniformBlock)._uunis)._ub, ((ANGLE_defaultUniformBlock)._uunis)._uc, (_udCopy)[1i]));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(((ANGLE_defaultUniformBlock)._uunis)._ud[2i].elem, ((ANGLE_defaultUniformBlock)._uunis)._ue, ((((ANGLE_defaultUniformBlock)._uunis)._uf)[0i])[2i], (sbc1())[1i]));
}

fn sbc1() -> array<f32, 5>
{
  if ((((ANGLE_defaultUniformBlock)._uunis)._ue) > (0.5f))
  {
    return ANGLE_Convert_Array5_ANGLE_wrapped_float_ElementsTo_float_Elements(((ANGLE_defaultUniformBlock)._uunis)._ud);
  }
  else
  {
    return ANGLE_Convert_Array5_ANGLE_wrapped_float_ElementsTo_float_Elements(((ANGLE_defaultUniformBlock)._uunis)._ug);
  }
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, Ternaries)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;

float globVar;

in float inVar;
out vec4 fragColor;
void main() {
  fragColor = vec4(0.0);
  // Basic ternary
  fragColor.x = inVar > 0.5 ? 1.0 : 0.0;
  // Ternary with reference to temp vars
  float x = inVar + 1.0;
  fragColor.y = x > 0.5 ? 1.0 + x : x - 1.0;
  // Ternary with reference to global vars or in vars
  globVar = inVar - 2.0;
  fragColor.z = x > globVar ? 1.0 + x : x - 1.0;

  float y = inVar - 7.0;
  fragColor.w = (x > globVar ? (x > globVar + 0.5 ? y + 0.5 : y - 0.5) : y);

  float z = (x > globVar ? y : x);
  fragColor.w += z;

  fragColor.w += (z > 0.5 ? z : z + 0.5);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Input_Global {
  _uinVar : f32,
};

var<private> ANGLE_input_global : ANGLE_Input_Global;

struct ANGLE_Input_Annotated {
  @location(@@@@@@) _uinVar : f32,
};

struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

var<private> _uglobVar : f32;
;
;
var<private> _ux : f32;
var<private> _uy : f32;
var<private> _uz : f32;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;
;
;
;
;
;
;
;

fn _umain()
{
  (ANGLE_output_global._ufragColor) = (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f));
  ((ANGLE_output_global._ufragColor).x) = (sbc3());
  (_ux) = ((ANGLE_input_global._uinVar) + (1.0f));
  ((ANGLE_output_global._ufragColor).y) = (sbc4());
  (_uglobVar) = ((ANGLE_input_global._uinVar) - (2.0f));
  ((ANGLE_output_global._ufragColor).z) = (sbc5());
  (_uy) = ((ANGLE_input_global._uinVar) - (7.0f));
  ((ANGLE_output_global._ufragColor).w) = (sbc6());
  (_uz) = (sbc7());
  ((ANGLE_output_global._ufragColor).w) += (_uz);
  ((ANGLE_output_global._ufragColor).w) += (sbc8());
}

fn sbc3() -> f32
{
  if ((ANGLE_input_global._uinVar) > (0.5f))
  {
    return 1.0f;
  }
  else
  {
    return 0.0f;
  }
}

fn sbc4() -> f32
{
  if ((_ux) > (0.5f))
  {
    return (1.0f) + (_ux);
  }
  else
  {
    return (_ux) - (1.0f);
  }
}

fn sbc5() -> f32
{
  if ((_ux) > (_uglobVar))
  {
    return (1.0f) + (_ux);
  }
  else
  {
    return (_ux) - (1.0f);
  }
}

fn sbc6() -> f32
{
  if ((_ux) > (_uglobVar))
  {
    return sbc9();
  }
  else
  {
    return _uy;
  }
}

fn sbc7() -> f32
{
  if ((_ux) > (_uglobVar))
  {
    return _uy;
  }
  else
  {
    return _ux;
  }
}

fn sbc8() -> f32
{
  if ((_uz) > (0.5f))
  {
    return _uz;
  }
  else
  {
    return (_uz) + (0.5f);
  }
}

fn sbc9() -> f32
{
  if ((_ux) > ((_uglobVar) + (0.5f)))
  {
    return (_uy) + (0.5f);
  }
  else
  {
    return (_uy) - (0.5f);
  }
}
@fragment
fn wgslMain(ANGLE_input_annotated : ANGLE_Input_Annotated) -> ANGLE_Output_Annotated
{
  ANGLE_input_global._uinVar = ANGLE_input_annotated._uinVar;
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, CommaOperator)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;

float globVar;

in float inVar;
out vec4 fragColor;

void setGlobVar() {
  globVar = 1.0;
}

void main() {
  fragColor = vec4(0.0);
  float tempVar;
  fragColor.x = (globVar = inVar, tempVar = globVar, tempVar);

  (tempVar = 5.0, globVar = 6.0, setGlobVar());

  float a,b,c,d,e;
  fragColor.x += ((a = 1.0, b = a), (c = b, (d = c)), (setGlobVar(), e = d, e));
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Input_Global {
  _uinVar : f32,
};

var<private> ANGLE_input_global : ANGLE_Input_Global;

struct ANGLE_Input_Annotated {
  @location(@@@@@@) _uinVar : f32,
};

struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

var<private> _uglobVar : f32;
;
;
var<private> _utempVar : f32;
var<private> _ua : f32;
var<private> _ub : f32;
var<private> _uc : f32;
var<private> _ud : f32;
var<private> _ue : f32;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;
;
;
;

fn _usetGlobVar()
{
  (_uglobVar) = (1.0f);
}

fn _umain()
{
  (ANGLE_output_global._ufragColor) = (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f));
  ((ANGLE_output_global._ufragColor).x) = (sbca());
  sbcb();
  ((ANGLE_output_global._ufragColor).x) += (sbcc());
}

fn sbca() -> f32
{
  (_uglobVar) = (ANGLE_input_global._uinVar);
  (_utempVar) = (_uglobVar);
  return _utempVar;
}

fn sbcb()
{
  (_utempVar) = (5.0f);
  (_uglobVar) = (6.0f);
  _usetGlobVar();
}

fn sbcc() -> f32
{
  (_ua) = (1.0f);
  (_ub) = (_ua);
  (_uc) = (_ub);
  (_ud) = (_uc);
  _usetGlobVar();
  (_ue) = (_ud);
  return _ue;
}
@fragment
fn wgslMain(ANGLE_input_annotated : ANGLE_Input_Annotated) -> ANGLE_Output_Annotated
{
  ANGLE_input_global._uinVar = ANGLE_input_annotated._uinVar;
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, DifficultMultiElementSwizzle)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;

float globVar;

in float inVar;
out vec4 fragColor;
void main() {
  fragColor.xy = vec2(1.0, 2.0);

  vec4[2] vecs;
  int i = 0;
  float a = 0.0;
  vecs[i++].yz = (vecs[i++].xy = vec2(a++, a++));
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
fn ANGLE_postIncPriv_1(x : ptr<private, f32>) -> f32 {
  var old = *x;
  (*x) += f32(1);
  return old;
}
fn ANGLE_postIncFunc_1(x : ptr<function, f32>) -> f32 {
  var old = *x;
  (*x) += f32(1);
  return old;
}
fn ANGLE_postIncPriv_0(x : ptr<private, i32>) -> i32 {
  var old = *x;
  (*x) += i32(1);
  return old;
}
fn ANGLE_postIncFunc_0(x : ptr<function, i32>) -> i32 {
  var old = *x;
  (*x) += i32(1);
  return old;
}
struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

var<private> _uinVar : f32;
;
var<private> _uvecs : array<vec4<f32>, 2>;
var<private> _ui : i32;
var<private> _ua : f32;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;
;
;
;
;

fn _umain()
{
  var sbd9 : vec2<f32> = (vec2<f32>(1.0f, 2.0f));
  ((ANGLE_output_global._ufragColor).x) = ((sbd9).x);
  ((ANGLE_output_global._ufragColor).y) = ((sbd9).y);
  (_ui) = (0i);
  (_ua) = (0.0f);
  sbca();
}

fn sbc4(sbc3 : ptr<function, vec4<f32>>) -> vec2<f32>
{
  var sbda : vec2<f32> = (sbd7(&(*sbc3)));
  (((*sbc3)).y) = ((sbda).x);
  (((*sbc3)).z) = ((sbda).y);
  return ((*sbc3)).yz;
}

fn sbca() -> vec2<f32>
{
  let sbc6 : ptr<private, vec4<f32>> = (&((_uvecs)[clamp((ANGLE_postIncPriv_0(&(_ui))), 0, 1)]));
  var sbc5 : vec4<f32>;
  var sbc9 : vec2<f32> = (sbc4(&sbc5));
  ((*sbc6)) = (sbc5);
  return sbc9;
}

fn sbcc(sbcb : ptr<function, vec4<f32>>, sbc3 : ptr<function, vec4<f32>>) -> vec2<f32>
{
  var sbdb : vec2<f32> = (vec2<f32>(ANGLE_postIncPriv_1(&(_ua)), ANGLE_postIncPriv_1(&(_ua))));
  (((*sbcb)).x) = ((sbdb).x);
  (((*sbcb)).y) = ((sbdb).y);
  return ((*sbcb)).xy;
}

fn sbd7(sbc3 : ptr<function, vec4<f32>>) -> vec2<f32>
{
  let sbcf : ptr<private, vec4<f32>> = (&((_uvecs)[clamp((ANGLE_postIncPriv_0(&(_ui))), 0, 1)]));
  var sbce : vec4<f32>;
  let sbd3 : ptr<function, vec4<f32>> = (&((*sbc3)));
  var sbd2 : vec4<f32>;
  var sbd6 : vec2<f32> = (sbcc(&sbce, &sbd2));
  ((*sbcf)) = (sbce);
  ((*sbd3)) = (sbd2);
  return sbd6;
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, UniformsWithMatCx2)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;
struct Uniforms {
    mat2 a;
    mat3x2 b;
    mat4x2 c;

    mat2[2] aArr;
    mat3x2[2] bArr;
    mat4x2[2] cArr;
};
uniform Uniforms unis;
out vec4 fragColor;
void main() {
  mat2 a = unis.a;
  mat3x2 b = unis.b;
  mat4x2 c = unis.c;

  mat2[2] aArr = unis.aArr;
  mat3x2[2] bArr = unis.bArr;
  mat4x2[2] cArr = unis.cArr;

  mat2 aIndexed = unis.aArr[1];
  mat3x2 bIndexed = unis.bArr[1];
  mat4x2 cIndexed = unis.cArr[1];

  fragColor = vec4(a[0][0], b[0][0], c[0][0], 1.0);
  fragColor += vec4(aArr[0][0][0], bArr[0][0][0], cArr[0][0][0], 1.0);
  fragColor += vec4(aIndexed[0][0], bIndexed[0][0], cIndexed[0][0], 1.0);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(0) @binding(1) var<uniform> ANGLE_defaultUniformBlock : ANGLE_DefaultUniformBlock;
@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLE_wrapped_vec2
{
  @align(16) elem : vec2<f32>
};
fn ANGLE_Convert_Mat2x2(mangledMatrix : array<ANGLE_wrapped_vec2, 2>) -> mat2x2<f32>
{
  var retVal : mat2x2<f32>;
  retVal = mat2x2<f32>(mangledMatrix[0].elem, mangledMatrix[1].elem);
  return retVal;
}
fn ANGLE_Convert_Array2_Mat2x2(mangledMatrix : array<array<ANGLE_wrapped_vec2, 2>, 2>) -> array<mat2x2<f32>, 2>
{
  var retVal : array<mat2x2<f32>, 2>;
  for (var i : u32 = 0; i < 2; i++) {;
    retVal[i] = mat2x2<f32>(mangledMatrix[i][0].elem, mangledMatrix[i][1].elem);
  }
  return retVal;
}
fn ANGLE_Convert_Mat3x2(mangledMatrix : array<ANGLE_wrapped_vec2, 3>) -> mat3x2<f32>
{
  var retVal : mat3x2<f32>;
  retVal = mat3x2<f32>(mangledMatrix[0].elem, mangledMatrix[1].elem, mangledMatrix[2].elem);
  return retVal;
}
fn ANGLE_Convert_Array2_Mat3x2(mangledMatrix : array<array<ANGLE_wrapped_vec2, 3>, 2>) -> array<mat3x2<f32>, 2>
{
  var retVal : array<mat3x2<f32>, 2>;
  for (var i : u32 = 0; i < 2; i++) {;
    retVal[i] = mat3x2<f32>(mangledMatrix[i][0].elem, mangledMatrix[i][1].elem, mangledMatrix[i][2].elem);
  }
  return retVal;
}
fn ANGLE_Convert_Mat4x2(mangledMatrix : array<ANGLE_wrapped_vec2, 4>) -> mat4x2<f32>
{
  var retVal : mat4x2<f32>;
  retVal = mat4x2<f32>(mangledMatrix[0].elem, mangledMatrix[1].elem, mangledMatrix[2].elem, mangledMatrix[3].elem);
  return retVal;
}
fn ANGLE_Convert_Array2_Mat4x2(mangledMatrix : array<array<ANGLE_wrapped_vec2, 4>, 2>) -> array<mat4x2<f32>, 2>
{
  var retVal : array<mat4x2<f32>, 2>;
  for (var i : u32 = 0; i < 2; i++) {;
    retVal[i] = mat4x2<f32>(mangledMatrix[i][0].elem, mangledMatrix[i][1].elem, mangledMatrix[i][2].elem, mangledMatrix[i][3].elem);
  }
  return retVal;
}
struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

struct _uUniforms_0
{
  @align(16) _ua : array<ANGLE_wrapped_vec2, 2>,
  @align(16) _ub : array<ANGLE_wrapped_vec2, 3>,
  @align(16) _uc : array<ANGLE_wrapped_vec2, 4>,
  @align(16) _uaArr : array<array<ANGLE_wrapped_vec2, 2>, 2>,
  @align(16) _ubArr : array<array<ANGLE_wrapped_vec2, 3>, 2>,
  @align(16) _ucArr : array<array<ANGLE_wrapped_vec2, 4>, 2>,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

struct ANGLE_DefaultUniformBlock
{
  @align(16) _uunis : _uUniforms_0,
};

;

fn _umain()
{
  var _ua : mat2x2<f32> = (ANGLE_Convert_Mat2x2(((ANGLE_defaultUniformBlock)._uunis)._ua));
  var _ub : mat3x2<f32> = (ANGLE_Convert_Mat3x2(((ANGLE_defaultUniformBlock)._uunis)._ub));
  var _uc : mat4x2<f32> = (ANGLE_Convert_Mat4x2(((ANGLE_defaultUniformBlock)._uunis)._uc));
  var _uaArr : array<mat2x2<f32>, 2> = (ANGLE_Convert_Array2_Mat2x2(((ANGLE_defaultUniformBlock)._uunis)._uaArr));
  var _ubArr : array<mat3x2<f32>, 2> = (ANGLE_Convert_Array2_Mat3x2(((ANGLE_defaultUniformBlock)._uunis)._ubArr));
  var _ucArr : array<mat4x2<f32>, 2> = (ANGLE_Convert_Array2_Mat4x2(((ANGLE_defaultUniformBlock)._uunis)._ucArr));
  var _uaIndexed : mat2x2<f32> = (ANGLE_Convert_Mat2x2(((ANGLE_defaultUniformBlock)._uunis)._uaArr[1i]));
  var _ubIndexed : mat3x2<f32> = (ANGLE_Convert_Mat3x2(((ANGLE_defaultUniformBlock)._uunis)._ubArr[1i]));
  var _ucIndexed : mat4x2<f32> = (ANGLE_Convert_Mat4x2(((ANGLE_defaultUniformBlock)._uunis)._ucArr[1i]));
  (ANGLE_output_global._ufragColor) = (vec4<f32>(((_ua)[0i])[0i], ((_ub)[0i])[0i], ((_uc)[0i])[0i], 1.0f));
  (ANGLE_output_global._ufragColor) += (vec4<f32>((((_uaArr)[0i])[0i])[0i], (((_ubArr)[0i])[0i])[0i], (((_ucArr)[0i])[0i])[0i], 1.0f));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(((_uaIndexed)[0i])[0i], ((_ubIndexed)[0i])[0i], ((_ucIndexed)[0i])[0i], 1.0f));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, UniformsWithBool)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;
struct Uniforms {
    bool a;

    bool[2] aArr;
};
uniform Uniforms unis;
out vec4 fragColor;
void main() {
  bool a = unis.a;

  bool[2] aArr = unis.aArr;

  bool aIndexed = unis.aArr[1];

  fragColor = vec4(a, aArr[0], aIndexed, 1.0);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(0) @binding(1) var<uniform> ANGLE_defaultUniformBlock : ANGLE_DefaultUniformBlock;
@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLE_wrapped_uint
{
  @align(16) elem : u32
};
fn ANGLE_Convert_Array2_ANGLE_wrapped_uint_ElementsTo_bool_Elements(wrappedArr : array<ANGLE_wrapped_uint, 2>) -> array<bool, 2>
{
  var retVal : array<bool, 2>;
  for (var i : u32 = 0; i < 2; i++) {;
    retVal[i] = bool(wrappedArr[i].elem);
  }
  return retVal;
}
struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

struct _uUniforms_0
{
  @align(16) _ua : u32,
  @align(16) _uaArr : array<ANGLE_wrapped_uint, 2>,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

struct ANGLE_DefaultUniformBlock
{
  @align(16) _uunis : _uUniforms_0,
};

;

fn _umain()
{
  var _ua : bool = (bool(((ANGLE_defaultUniformBlock)._uunis)._ua));
  var _uaArr : array<bool, 2> = (ANGLE_Convert_Array2_ANGLE_wrapped_uint_ElementsTo_bool_Elements(((ANGLE_defaultUniformBlock)._uunis)._uaArr));
  var _uaIndexed : bool = (bool(((ANGLE_defaultUniformBlock)._uunis)._uaArr[1i].elem));
  (ANGLE_output_global._ufragColor) = (vec4<f32>(f32(_ua), f32((_uaArr)[0i]), f32(_uaIndexed), 1.0f));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, BasicSamplers)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;
struct SamplerStruct {
  sampler2D samp1;
};
uniform SamplerStruct sampStruct;

uniform sampler2D samp2D;
uniform mediump sampler3D samp3D;
uniform mediump samplerCube sampCube;

out vec4 fragColor;
void main() {
  fragColor = texture(sampStruct.samp1, vec2(0.0, 0.0));

  // --- texture ---
  fragColor += texture(samp2D, vec2(0.0, 0.0));
  fragColor += texture(samp3D, vec3(0.0, 0.0, 0.0));
  fragColor += texture(sampCube, vec3(0.0, 0.0, 0.0));
  // --- texture with bias ---
  fragColor += texture(samp2D, vec2(0.0, 0.0), /*bias=*/1.0);
  fragColor += texture(samp3D, vec3(0.0, 0.0, 0.0), /*bias=*/1.0);
  fragColor += texture(sampCube, vec3(0.0, 0.0, 0.0), /*bias=*/1.0);

  // --- textureOffset ---
  fragColor += textureOffset(samp2D, vec2(0.0, 0.0), ivec2(5,6));
  fragColor += textureOffset(samp3D, vec3(0.0, 0.0, 0.0), ivec3(5,6,7));
  // --- textureOffset with bias ---
  fragColor += textureOffset(samp2D, vec2(0.0, 0.0), ivec2(5,6), /*bias=*/1.0);
  fragColor += textureOffset(samp3D, vec3(0.0, 0.0, 0.0), ivec3(5,6,7), /*bias=*/1.0);

  // --- textureProj ---
  // All coordinates should be divided by the last
  // --- textureProj with bias---
  fragColor += textureProj(samp2D, vec3(0.0, 0.0, 1.0), /*bias=*/1.0);
  fragColor += textureProj(samp2D, vec4(0.0, 0.0, 0.0, 1.0), /*bias=*/1.0); // 3rd coordinate ignored
  fragColor += textureProj(samp3D, vec4(0.0, 0.0, 0.0, 1.0), /*bias=*/1.0);

  // --- textureLod ---
  fragColor += textureLod(samp2D, vec2(0.5, 0.5), /*lod=*/0.0);
  fragColor += textureLod(samp3D, vec3(0.5, 0.5, 0.5), /*lod=*/0.0);
  fragColor += textureLod(sampCube, vec3(0.5, 0.5, 0.5), /*lod=*/0.0);

  // --- texelFetch ---
  ivec2 size2D = textureSize(samp2D, 0);
  ivec3 size3D = textureSize(samp3D, 0);
  fragColor += texelFetch(samp2D, ivec2(vec2(0.5, 0.5) * vec2(size2D)), 0);
  fragColor += texelFetch(samp3D, ivec3(vec3(0.5, 0.5, 0.5) * vec3(size3D)), 0);

  // --- texelFetchOffset ---
  fragColor += texelFetchOffset(samp2D, ivec2(vec2(0.5, 0.5) * vec2(size2D)), 0, ivec2(1, -2));
  fragColor += texelFetchOffset(samp3D, ivec3(vec3(0.5, 0.5, 0.5) * vec3(size3D)), 0, ivec3(1, -2, 3));

  // --- textureProjOffset ---
  fragColor += textureProjOffset(samp2D, vec3(0.5, 0.5, 1.0), ivec2(0, 0));
  fragColor += textureProjOffset(samp2D, vec4(0.5, 0.5, 0.0, 1.0), ivec2(0, 0));
  fragColor += textureProjOffset(samp3D, vec4(0.5, 0.5, 0.5, 1.0), ivec3(0, 0, 0));
  // --- textureProjOffset with bias ---
  fragColor += textureProjOffset(samp2D, vec3(0.5, 0.5, 1.0), ivec2(0, 0), /*bias=*/1.0);
  fragColor += textureProjOffset(samp2D, vec4(0.5, 0.5, 0.0, 1.0), ivec2(0, 0), /*bias=*/1.0);
  fragColor += textureProjOffset(samp3D, vec4(0.5, 0.5, 0.5, 1.0), ivec3(0, 0, 0), /*bias=*/1.0);

  // --- textureLodOffset ---
  fragColor += textureLodOffset(samp2D, vec2(0.5, 0.5), 0.0, ivec2(0, 0));
  fragColor += textureLodOffset(samp3D, vec3(0.5, 0.5, 0.5), 0.0, ivec3(0, 0, 0));

  // --- textureProjLod ---
  fragColor += textureProjLod(samp2D, vec3(0.5, 0.5, 1.0), /*lod=*/0.0);
  fragColor += textureProjLod(samp2D, vec4(0.5, 0.5, 0.0, 1.0), /*lod=*/0.0);
  fragColor += textureProjLod(samp3D, vec4(0.5, 0.5, 0.5, 1.0), /*lod=*/0.0);

  // --- textureProjLodOffset ---
  fragColor += textureProjLodOffset(samp2D, vec3(0.5, 0.5, 1.0), 0.0, ivec2(0, 0));
  fragColor += textureProjLodOffset(samp2D, vec4(0.5, 0.5, 0.0, 1.0), 0.0, ivec2(0, 0));
  fragColor += textureProjLodOffset(samp3D, vec4(0.5, 0.5, 0.5, 1.0), 0.0, ivec3(0, 0, 0));

  // --- textureGrad ---
  fragColor += textureGrad(samp2D, vec2(0.5, 0.5), vec2(0.0, 0.0), vec2(0.0, 0.0));
  fragColor += textureGrad(samp3D, vec3(0.5, 0.5, 0.5), vec3(0.0, 0.0, 0.0), vec3(0.0, 0.0, 0.0));
  fragColor += textureGrad(sampCube, vec3(0.5, 0.5, 0.5), vec3(0.0, 0.0, 0.0), vec3(0.0, 0.0, 0.0));

  // --- textureGradOffset ---
  fragColor += textureGradOffset(samp2D, vec2(0.5, 0.5), vec2(0.0, 0.0), vec2(0.0, 0.0), ivec2(0, 0));
  fragColor += textureGradOffset(samp3D, vec3(0.5, 0.5, 0.5), vec3(0.0, 0.0, 0.0), vec3(0.0, 0.0, 0.0), ivec3(0, 0, 0));

  // --- textureProjGrad ---
  fragColor += textureProjGrad(samp2D, vec3(0.5, 0.5, 1.0), vec2(0.0, 0.0), vec2(0.0, 0.0));
  fragColor += textureProjGrad(samp2D, vec4(0.5, 0.5, 0.0, 1.0), vec2(0.0, 0.0), vec2(0.0, 0.0));
  fragColor += textureProjGrad(samp3D, vec4(0.5, 0.5, 0.5, 1.0), vec3(0.0, 0.0, 0.0), vec3(0.0, 0.0, 0.0));

  // --- textureProjGradOffset ---
  fragColor += textureProjGradOffset(samp2D, vec3(0.5, 0.5, 1.0), vec2(0.0, 0.0), vec2(0.0, 0.0), ivec2(0, 0));
  fragColor += textureProjGradOffset(samp2D, vec4(0.5, 0.5, 0.0, 1.0), vec2(0.0, 0.0), vec2(0.0, 0.0), ivec2(0, 0));
  fragColor += textureProjGradOffset(samp3D, vec4(0.5, 0.5, 0.5, 1.0), vec3(0.0, 0.0, 0.0), vec3(0.0, 0.0, 0.0), ivec3(0, 0, 0));
}
)";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;
@group(1) @binding(@@@@@@) var ANGLE_sampler_samp2D : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_samp2D : texture_2d<f32>;
@group(1) @binding(@@@@@@) var ANGLE_sampler_samp3D : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_samp3D : texture_3d<f32>;
@group(1) @binding(@@@@@@) var ANGLE_sampler_sampCube : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_sampCube : texture_cube<f32>;
@group(1) @binding(@@@@@@) var ANGLE_sampler_extractedSampler_0 : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_extractedSampler_0 : texture_2d<f32>;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;
;
;
;
;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  (ANGLE_output_global._ufragColor) = (textureSample(ANGLE_texture_extractedSampler_0, ANGLE_sampler_extractedSampler_0, (vec2<f32>(0.0f, 0.0f)).xy));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.0f, 0.0f)).xy));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_sampCube, ANGLE_sampler_sampCube, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.0f, 0.0f)).xy, 1.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz, 1.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_sampCube, ANGLE_sampler_sampCube, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz, 1.0f));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.0f, 0.0f)).xy, vec2<i32>(5i, 6i)));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz, vec3<i32>(5i, 6i, 7i)));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.0f, 0.0f)).xy, 1.0f, vec2<i32>(5i, 6i)));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz, 1.0f, vec3<i32>(5i, 6i, 7i)));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.0f, 0.0f, 1.0f)).xy / (vec3<f32>(0.0f, 0.0f, 1.0f)).z, 1.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.0f, 0.0f, 0.0f, 1.0f)).xy / (vec4<f32>(0.0f, 0.0f, 0.0f, 1.0f)).w, 1.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec4<f32>(0.0f, 0.0f, 0.0f, 1.0f)).xyz / (vec4<f32>(0.0f, 0.0f, 0.0f, 1.0f)).w, 1.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.5f, 0.5f)).xy, 0.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec3<f32>(0.5f, 0.5f, 0.5f)).xyz, 0.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_sampCube, ANGLE_sampler_sampCube, (vec3<f32>(0.5f, 0.5f, 0.5f)).xyz, 0.0f));
  var _usize2D : vec2<i32> = (vec2<i32>(textureDimensions(ANGLE_texture_samp2D, 0i)));
  var _usize3D : vec3<i32> = (vec3<i32>(textureDimensions(ANGLE_texture_samp3D, 0i)));
  (ANGLE_output_global._ufragColor) += (textureLoad(ANGLE_texture_samp2D, (vec2<i32>((vec2<f32>(0.5f, 0.5f)) * (vec2<f32>(_usize2D)))), 0i));
  (ANGLE_output_global._ufragColor) += (textureLoad(ANGLE_texture_samp3D, (vec3<i32>((vec3<f32>(0.5f, 0.5f, 0.5f)) * (vec3<f32>(_usize3D)))), 0i));
  (ANGLE_output_global._ufragColor) += (textureLoad(ANGLE_texture_samp2D, (vec2<i32>((vec2<f32>(0.5f, 0.5f)) * (vec2<f32>(_usize2D)))) + (vec2<i32>(1i, -2i)), 0i));
  (ANGLE_output_global._ufragColor) += (textureLoad(ANGLE_texture_samp3D, (vec3<i32>((vec3<f32>(0.5f, 0.5f, 0.5f)) * (vec3<f32>(_usize3D)))) + (vec3<i32>(1i, -2i, 3i)), 0i));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.5f, 0.5f, 1.0f)).xy / (vec3<f32>(0.5f, 0.5f, 1.0f)).z, vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).w, vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xyz / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, vec3<i32>(0i, 0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.5f, 0.5f, 1.0f)).xy / (vec3<f32>(0.5f, 0.5f, 1.0f)).z, 1.0f, vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).w, 1.0f, vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xyz / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, 1.0f, vec3<i32>(0i, 0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.5f, 0.5f)).xy, 0.0f, vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec3<f32>(0.5f, 0.5f, 0.5f)).xyz, 0.0f, vec3<i32>(0i, 0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.5f, 0.5f, 1.0f)).xy / (vec3<f32>(0.5f, 0.5f, 1.0f)).z, 0.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).w, 0.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xyz / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, 0.0f));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.5f, 0.5f, 1.0f)).xy / (vec3<f32>(0.5f, 0.5f, 1.0f)).z, 0.0f, vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).w, 0.0f, vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xyz / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, 0.0f, vec3<i32>(0i, 0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.5f, 0.5f)).xy, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec3<f32>(0.5f, 0.5f, 0.5f)).xyz, vec3<f32>(0.0f, 0.0f, 0.0f), vec3<f32>(0.0f, 0.0f, 0.0f)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_sampCube, ANGLE_sampler_sampCube, (vec3<f32>(0.5f, 0.5f, 0.5f)).xyz, vec3<f32>(0.0f, 0.0f, 0.0f), vec3<f32>(0.0f, 0.0f, 0.0f)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.5f, 0.5f)).xy, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f), vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec3<f32>(0.5f, 0.5f, 0.5f)).xyz, vec3<f32>(0.0f, 0.0f, 0.0f), vec3<f32>(0.0f, 0.0f, 0.0f), vec3<i32>(0i, 0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.5f, 0.5f, 1.0f)).xy / (vec3<f32>(0.5f, 0.5f, 1.0f)).z, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).w, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xyz / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, vec3<f32>(0.0f, 0.0f, 0.0f), vec3<f32>(0.0f, 0.0f, 0.0f)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.5f, 0.5f, 1.0f)).xy / (vec3<f32>(0.5f, 0.5f, 1.0f)).z, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f), vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.0f, 1.0f)).w, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f), vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp3D, ANGLE_sampler_samp3D, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xyz / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, vec3<f32>(0.0f, 0.0f, 0.0f), vec3<f32>(0.0f, 0.0f, 0.0f), vec3<i32>(0i, 0i, 0i)));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, ShadowSamplers)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;

uniform mediump sampler2DShadow samp2DShadow;
uniform mediump samplerCubeShadow sampCubeShadow;

out vec4 fragColor;
void main() {
    fragColor = vec4(0.0);

    // --- textureSize ---
    fragColor += vec4(textureSize(samp2DShadow, 0), 0.0, 0.0);
    fragColor += vec4(textureSize(sampCubeShadow, 0), 0.0, 0.0);

    // --- texture ---
    fragColor += vec4(texture(samp2DShadow, vec3(0.5, 0.5, 0.5)));
    fragColor += vec4(texture(sampCubeShadow, vec4(0.5, 0.5, 0.5, 0.5)));
    // --- texture with bias ---
    fragColor += vec4(texture(samp2DShadow, vec3(0.5, 0.5, 0.5), /*bias=*/0.0));
    fragColor += vec4(texture(sampCubeShadow, vec4(0.5, 0.5, 0.5, 0.5), /*bias=*/0.0));

    // --- textureProj ---
    fragColor += vec4(textureProj(samp2DShadow, vec4(0.5, 0.5, 0.5, 1.0)));
    // --- textureProj with bias ---
    fragColor += vec4(textureProj(samp2DShadow, vec4(0.5, 0.5, 0.5, 1.0), /*bias=*/0.0));

    // --- textureLod ---
    fragColor += vec4(textureLod(samp2DShadow, vec3(0.5, 0.5, 0.5), /*lod=*/0.0));

    // --- textureOffset ---
    fragColor += vec4(textureOffset(samp2DShadow, vec3(0.5, 0.5, 0.5), ivec2(0, 0)));
    // --- textureOffset with bias ---
    fragColor += vec4(textureOffset(samp2DShadow, vec3(0.5, 0.5, 0.5), ivec2(0, 0), /*bias=*/0.0));

    // --- textureProjOffset ---
    fragColor += vec4(textureProjOffset(samp2DShadow, vec4(0.5, 0.5, 0.5, 1.0), ivec2(0, 0)));
    // --- textureProjOffset bias ---
    fragColor += vec4(textureProjOffset(samp2DShadow, vec4(0.5, 0.5, 0.5, 1.0), ivec2(0, 0), /*bias=*/0.0));

    // --- textureLodOffset ---
    fragColor += vec4(textureLodOffset(samp2DShadow, vec3(0.5, 0.5, 0.5), 0.0, ivec2(0, 0)));

    // --- textureProjLod ---
    fragColor += vec4(textureProjLod(samp2DShadow, vec4(0.5, 0.5, 0.5, 1.0), /*lod=*/0.0));

    // --- textureProjLodOffset ---
    fragColor += vec4(textureProjLodOffset(samp2DShadow, vec4(0.5, 0.5, 0.5, 1.0), 0.0, ivec2(0, 0)));

    // --- textureGrad ---
    fragColor += vec4(textureGrad(samp2DShadow, vec3(0.5, 0.5, 0.5), vec2(0.0, 0.0), vec2(0.0, 0.0)));
    fragColor += vec4(textureGrad(sampCubeShadow, vec4(0.5, 0.5, 0.5, 0.5), vec3(0.0, 0.0, 0.0), vec3(0.0, 0.0, 0.0)));

    // --- textureGradOffset ---
    fragColor += vec4(textureGradOffset(samp2DShadow, vec3(0.5, 0.5, 0.5), vec2(0.0, 0.0), vec2(0.0, 0.0), ivec2(0, 0)));

    // --- textureProjGrad ---
    fragColor += vec4(textureProjGrad(samp2DShadow, vec4(0.5, 0.5, 0.5, 1.0), vec2(0.0, 0.0), vec2(0.0, 0.0)));

    // --- textureProjGradOffset ---
    fragColor += vec4(textureProjGradOffset(samp2DShadow, vec4(0.5, 0.5, 0.5, 1.0), vec2(0.0, 0.0), vec2(0.0, 0.0), ivec2(0, 0)));
}
)";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;
@group(1) @binding(@@@@@@) var ANGLE_sampler_samp2DShadow : sampler_comparison;
@group(1) @binding(@@@@@@) var ANGLE_texture_samp2DShadow : texture_depth_2d;
@group(1) @binding(@@@@@@) var ANGLE_sampler_sampCubeShadow : sampler_comparison;
@group(1) @binding(@@@@@@) var ANGLE_texture_sampCubeShadow : texture_depth_cube;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;
;
;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  (ANGLE_output_global._ufragColor) = (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(vec2<f32>(vec2<i32>(textureDimensions(ANGLE_texture_samp2DShadow, 0i))), 0.0f, 0.0f));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(vec2<f32>(vec2<i32>(textureDimensions(ANGLE_texture_sampCubeShadow, 0i))), 0.0f, 0.0f));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(textureSampleCompare(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, (vec3<f32>(0.5f, 0.5f, 0.5f)).z)));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(textureSampleCompare(ANGLE_texture_sampCubeShadow, ANGLE_sampler_sampCubeShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).xyz, (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).w)));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_BIAS_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, (vec3<f32>(0.5f, 0.5f, 0.5f)).z, 0.0f)));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_BIAS_WITH_SHADOW_SAMPLER(ANGLE_texture_sampCubeShadow, ANGLE_sampler_sampCubeShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).xyz, (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).w, 0.0f)));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(textureSampleCompare(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).z / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w)));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_BIAS_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).z / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, 0.0f)));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_LOD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, (vec3<f32>(0.5f, 0.5f, 0.5f)).z, 0.0f)));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(textureSampleCompare(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, (vec3<f32>(0.5f, 0.5f, 0.5f)).z, vec2<i32>(0i, 0i))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_BIAS_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, (vec3<f32>(0.5f, 0.5f, 0.5f)).z, 0.0f, vec2<i32>(0i, 0i))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(textureSampleCompare(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).z / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, vec2<i32>(0i, 0i))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_BIAS_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).z / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, 0.0f, vec2<i32>(0i, 0i))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_LOD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, (vec3<f32>(0.5f, 0.5f, 0.5f)).z, 0.0f, vec2<i32>(0i, 0i))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_LOD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).z / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, 0.0f)));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_LOD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).z / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, 0.0f, vec2<i32>(0i, 0i))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_GRAD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, (vec3<f32>(0.5f, 0.5f, 0.5f)).z, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_GRAD_WITH_SHADOW_SAMPLER(ANGLE_texture_sampCubeShadow, ANGLE_sampler_sampCubeShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).xyz, (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).w, vec3<f32>(0.0f, 0.0f, 0.0f), vec3<f32>(0.0f, 0.0f, 0.0f))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_GRAD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, (vec3<f32>(0.5f, 0.5f, 0.5f)).z, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f), vec2<i32>(0i, 0i))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_GRAD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).z / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f))));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_GRAD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DShadow, ANGLE_sampler_samp2DShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).xy / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).z / (vec4<f32>(0.5f, 0.5f, 0.5f, 1.0f)).w, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f), vec2<i32>(0i, 0i))));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// Including arrays of shadow samplers.
TEST_F(WGSLOutputTest, ArraySamplers)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;

uniform mediump sampler2DArray samp2DArray;
uniform mediump sampler2DArrayShadow samp2DArrayShadow;

out vec4 fragColor;
void main() {
  fragColor = vec4(0.0);

  // --- textureSize ---
  fragColor += vec4(textureSize(samp2DArray, 0), 0.0);
  fragColor += vec4(textureSize(samp2DArrayShadow, 0), 0.0);

  // --- texture ---
  fragColor += texture(samp2DArray, vec3(0.5, 0.5, 0.5));
  fragColor += texture(samp2DArray, vec3(0.5, 0.5, 0.5), /*bias=*/0.0);
  fragColor += vec4(texture(samp2DArrayShadow, vec4(0.5, 0.5, 0.5, 0.5)));

  // --- textureLod ---
  fragColor += textureLod(samp2DArray, vec3(0.5, 0.5, 0.5), 0.0);

  // --- textureOffset ---
  fragColor += textureOffset(samp2DArray, vec3(0.5, 0.5, 0.5), ivec2(0, 0));
  fragColor += textureOffset(samp2DArray, vec3(0.5, 0.5, 0.5), ivec2(0, 0), /*bias=*/0.0);

  // --- texelFetch ---
  ivec3 size2DArray = textureSize(samp2DArray, 0);
  fragColor += texelFetch(samp2DArray, ivec3(vec3(0.5, 0.5, 0.5) * vec3(size2DArray)), /*lod=*/0);

  // --- texelFetchOffset ---
  fragColor += texelFetchOffset(samp2DArray, ivec3(vec3(0.5, 0.5, 0.5) * vec3(size2DArray)), 0, ivec2(1, -2));

  // --- textureLodOffset ---
  fragColor += textureLodOffset(samp2DArray, vec3(0.5, 0.5, 0.5), 0.0, ivec2(0, 0));

  // --- textureGrad ---
  fragColor += textureGrad(samp2DArray, vec3(0.5, 0.5, 0.5), vec2(0.0, 0.0), vec2(0.0, 0.0));
  fragColor += vec4(textureGrad(samp2DArrayShadow, vec4(0.5, 0.5, 0.5, 0.5), vec2(0.0, 0.0), vec2(0.0, 0.0)));

  // --- textureGradOffset ---
  fragColor += textureGradOffset(samp2DArray, vec3(0.5, 0.5, 0.5), vec2(0.0, 0.0), vec2(0.0, 0.0), ivec2(0, 0));
  fragColor += textureGradOffset(samp2DArrayShadow, vec4(0.5, 0.5, 0.5, 0.5), vec2(0.0, 0.0), vec2(0.0, 0.0), ivec2(0, 0));
}
)";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;
@group(1) @binding(@@@@@@) var ANGLE_sampler_samp2DArray : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_samp2DArray : texture_2d_array<f32>;
@group(1) @binding(@@@@@@) var ANGLE_sampler_samp2DArrayShadow : sampler_comparison;
@group(1) @binding(@@@@@@) var ANGLE_texture_samp2DArrayShadow : texture_depth_2d_array;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;
;
;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  (ANGLE_output_global._ufragColor) = (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(vec3<f32>(vec3<i32>(vec2<i32>(textureDimensions(ANGLE_texture_samp2DArray, 0i)), i32(textureNumLayers(ANGLE_texture_samp2DArray)))), 0.0f));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(vec3<f32>(vec3<i32>(vec2<i32>(textureDimensions(ANGLE_texture_samp2DArrayShadow, 0i)), i32(textureNumLayers(ANGLE_texture_samp2DArrayShadow)))), 0.0f));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_samp2DArray, ANGLE_sampler_samp2DArray, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec3<f32>(0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArray) - 1)))));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp2DArray, ANGLE_sampler_samp2DArray, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec3<f32>(0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArray) - 1))), 0.0f));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(textureSampleCompare(ANGLE_texture_samp2DArrayShadow, ANGLE_sampler_samp2DArrayShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArrayShadow) - 1))), (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).w)));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp2DArray, ANGLE_sampler_samp2DArray, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec3<f32>(0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArray) - 1))), 0.0f));
  (ANGLE_output_global._ufragColor) += (textureSample(ANGLE_texture_samp2DArray, ANGLE_sampler_samp2DArray, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec3<f32>(0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArray) - 1))), vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleBias(ANGLE_texture_samp2DArray, ANGLE_sampler_samp2DArray, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec3<f32>(0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArray) - 1))), 0.0f, vec2<i32>(0i, 0i)));
  var _usize2DArray : vec3<i32> = (vec3<i32>(vec2<i32>(textureDimensions(ANGLE_texture_samp2DArray, 0i)), i32(textureNumLayers(ANGLE_texture_samp2DArray))));
  (ANGLE_output_global._ufragColor) += (textureLoad(ANGLE_texture_samp2DArray, (vec3<i32>((vec3<f32>(0.5f, 0.5f, 0.5f)) * (vec3<f32>(_usize2DArray)))).xy, i32((vec3<i32>((vec3<f32>(0.5f, 0.5f, 0.5f)) * (vec3<f32>(_usize2DArray)))).z), 0i));
  (ANGLE_output_global._ufragColor) += (textureLoad(ANGLE_texture_samp2DArray, (vec3<i32>((vec3<f32>(0.5f, 0.5f, 0.5f)) * (vec3<f32>(_usize2DArray)))).xy + (vec2<i32>(1i, -2i)), i32((vec3<i32>((vec3<f32>(0.5f, 0.5f, 0.5f)) * (vec3<f32>(_usize2DArray)))).z), 0i));
  (ANGLE_output_global._ufragColor) += (textureSampleLevel(ANGLE_texture_samp2DArray, ANGLE_sampler_samp2DArray, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec3<f32>(0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArray) - 1))), 0.0f, vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp2DArray, ANGLE_sampler_samp2DArray, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec3<f32>(0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArray) - 1))), vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f)));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(TODO_CANNOT_USE_EXPLICIT_GRAD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DArrayShadow, ANGLE_sampler_samp2DArrayShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArrayShadow) - 1))), (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).w, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f))));
  (ANGLE_output_global._ufragColor) += (textureSampleGrad(ANGLE_texture_samp2DArray, ANGLE_sampler_samp2DArray, (vec3<f32>(0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec3<f32>(0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArray) - 1))), vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f), vec2<i32>(0i, 0i)));
  (ANGLE_output_global._ufragColor) += (TODO_CANNOT_USE_EXPLICIT_GRAD_WITH_SHADOW_SAMPLER(ANGLE_texture_samp2DArrayShadow, ANGLE_sampler_samp2DArrayShadow, (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).xy, i32(clamp(floor((vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).z + 0.5f), 0.0f, f32(textureNumLayers(ANGLE_texture_samp2DArrayShadow) - 1))), (vec4<f32>(0.5f, 0.5f, 0.5f, 0.5f)).w, vec2<f32>(0.0f, 0.0f), vec2<f32>(0.0f, 0.0f), vec2<i32>(0i, 0i)));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// ES2 versions.
TEST_F(WGSLOutputTest, SamplersES2)
{
    const std::string &shaderString =
        R"(precision mediump float;

uniform sampler2D samp2D;
uniform samplerCube sampCube;

void main() {
  gl_FragColor = vec4(0.0);

  // --- texture2D ---
  gl_FragColor += texture2D(samp2D, vec2(0.0, 0.0));
  gl_FragColor += texture2D(samp2D, vec2(0.0, 0.0), /*bias=*/0.0);

  // --- texture2DProj ---
  gl_FragColor += texture2DProj(samp2D, vec4(0.0, 0.0, 0.0, 0.0).xyz);
  gl_FragColor += texture2DProj(samp2D, vec4(0.0, 0.0, 0.0, 0.0));
  gl_FragColor += texture2DProj(samp2D, vec4(0.0, 0.0, 0.0, 0.0).xyz, /*bias=*/0.0);
  gl_FragColor += texture2DProj(samp2D, vec4(0.0, 0.0, 0.0, 0.0), /*bias=*/0.0);

  // --- textureCube ---
  gl_FragColor += textureCube(sampCube, vec3(0.0, 0.0, 0.0));
  gl_FragColor += textureCube(sampCube, vec3(0.0, 0.0, 0.0), /*bias=*/0.0);

  // Explicit LOD versions not available in fragment shaders.
}
)";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  gl_FragColor_ : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(0) gl_FragColor_ : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;
@group(1) @binding(@@@@@@) var ANGLE_sampler_samp2D : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_samp2D : texture_2d<f32>;
@group(1) @binding(@@@@@@) var ANGLE_sampler_sampCube : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_sampCube : texture_cube<f32>;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;
;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  (ANGLE_output_global.gl_FragColor_) = (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f));
  (ANGLE_output_global.gl_FragColor_) += (textureSample(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.0f, 0.0f)).xy));
  (ANGLE_output_global.gl_FragColor_) += (textureSampleBias(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.0f, 0.0f)).xy, 0.0f));
  (ANGLE_output_global.gl_FragColor_) += (textureSample(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.0f, 0.0f, 0.0f)).xy / (vec3<f32>(0.0f, 0.0f, 0.0f)).z));
  (ANGLE_output_global.gl_FragColor_) += (textureSample(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f)).xy / (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f)).w));
  (ANGLE_output_global.gl_FragColor_) += (textureSampleBias(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.0f, 0.0f, 0.0f)).xy / (vec3<f32>(0.0f, 0.0f, 0.0f)).z, 0.0f));
  (ANGLE_output_global.gl_FragColor_) += (textureSampleBias(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f)).xy / (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f)).w, 0.0f));
  (ANGLE_output_global.gl_FragColor_) += (textureSample(ANGLE_texture_sampCube, ANGLE_sampler_sampCube, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz));
  (ANGLE_output_global.gl_FragColor_) += (textureSampleBias(ANGLE_texture_sampCube, ANGLE_sampler_sampCube, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz, 0.0f));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated.gl_FragColor_ = ANGLE_output_global.gl_FragColor_;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLVertexOutputTest, SamplersES2)
{
    const std::string &shaderString =
        R"(precision mediump float;

uniform sampler2D samp2D;
uniform samplerCube sampCube;

void main() {
  gl_Position = vec4(0.0);

  // Bias versions not available in the vertex shader.

  // --- texture2D ---
  gl_Position += texture2D(samp2D, vec2(0.0, 0.0));

  // --- texture2DProj ---
  gl_Position += texture2DProj(samp2D, vec4(0.0, 0.0, 0.0, 0.0).xyz);
  gl_Position += texture2DProj(samp2D, vec4(0.0, 0.0, 0.0, 0.0));

  // --- textureCube ---
  gl_Position += textureCube(sampCube, vec3(0.0, 0.0, 0.0));

  // These explicit LOD versions only available in vertex shaders.

  // --- texture2DLod ---
  gl_Position += texture2DLod(samp2D, vec2(0.0, 0.0), /*lod=*/0.0);

  // --- texture2DProjLod ---
  gl_Position += texture2DProjLod(samp2D, vec4(0.0, 0.0, 0.0, 0.0).xyz, /*lod=*/0.0);
  gl_Position += texture2DProjLod(samp2D, vec4(0.0, 0.0, 0.0, 0.0), /*lod=*/0.0);

  // --- textureCubeLod ---
  gl_Position += textureCubeLod(sampCube, vec3(0.0, 0.0, 0.0), /*lod=*/0.0);
}
)";

    // Implicit-LOD lookups use an explicit LOD of 0 in vertex shaders.
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  gl_Position_ : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @builtin(position) gl_Position_ : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;
@group(1) @binding(@@@@@@) var ANGLE_sampler_samp2D : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_samp2D : texture_2d<f32>;
@group(1) @binding(@@@@@@) var ANGLE_sampler_sampCube : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_sampCube : texture_cube<f32>;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;
;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  (ANGLE_output_global.gl_Position_) = (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f));
  (ANGLE_output_global.gl_Position_) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.0f, 0.0f)).xy, 0.0f));
  (ANGLE_output_global.gl_Position_) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.0f, 0.0f, 0.0f)).xy / (vec3<f32>(0.0f, 0.0f, 0.0f)).z, 0.0f));
  (ANGLE_output_global.gl_Position_) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f)).xy / (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f)).w, 0.0f));
  (ANGLE_output_global.gl_Position_) += (textureSampleLevel(ANGLE_texture_sampCube, ANGLE_sampler_sampCube, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz, 0.0f));
  (ANGLE_output_global.gl_Position_) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec2<f32>(0.0f, 0.0f)).xy, 0.0f));
  (ANGLE_output_global.gl_Position_) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec3<f32>(0.0f, 0.0f, 0.0f)).xy / (vec3<f32>(0.0f, 0.0f, 0.0f)).z, 0.0f));
  (ANGLE_output_global.gl_Position_) += (textureSampleLevel(ANGLE_texture_samp2D, ANGLE_sampler_samp2D, (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f)).xy / (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f)).w, 0.0f));
  (ANGLE_output_global.gl_Position_) += (textureSampleLevel(ANGLE_texture_sampCube, ANGLE_sampler_sampCube, (vec3<f32>(0.0f, 0.0f, 0.0f)).xyz, 0.0f));
  ((ANGLE_output_global.gl_Position_).y) = (((ANGLE_output_global.gl_Position_).y) * ((unpack4x8snorm((ANGLEUniforms).flipXY)).w));
  if (bool((((ANGLEUniforms).misc) >> (20u)) & (1u)))
  {
    ((ANGLE_output_global.gl_Position_).z) = ((((ANGLE_output_global.gl_Position_).z) + ((ANGLE_output_global.gl_Position_).w)) * (0.5f));
  }
}
@vertex
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated.gl_Position_ = ANGLE_output_global.gl_Position_;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLVertexOutputTest, MatrixAttributesAndVaryings)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        in mat3 inMat;
        out mat3 outMatArr;

        void main()
        {
          outMatArr = inMat;
        })";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Input_Global {
  _uinMat : mat3x3<f32>,
};

var<private> ANGLE_input_global : ANGLE_Input_Global;

struct ANGLE_Input_Annotated {
  @location(@@@@@@) ANGLE_io_0_uinMat : vec3<f32>,
  @location(@@@@@@) ANGLE_io_1_uinMat : vec3<f32>,
  @location(@@@@@@) ANGLE_io_2_uinMat : vec3<f32>,
};

struct ANGLE_Output_Global {
  gl_Position_ : vec4<f32>,
  _uoutMatArr : mat3x3<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @builtin(position) gl_Position_ : vec4<f32>,
  @location(@@@@@@) ANGLE_io_0_uoutMatArr : vec3<f32>,
  @location(@@@@@@) ANGLE_io_1_uoutMatArr : vec3<f32>,
  @location(@@@@@@) ANGLE_io_2_uoutMatArr : vec3<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;
;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  (ANGLE_output_global._uoutMatArr) = (ANGLE_input_global._uinMat);
  ((ANGLE_output_global.gl_Position_).y) = (((ANGLE_output_global.gl_Position_).y) * ((unpack4x8snorm((ANGLEUniforms).flipXY)).w));
  if (bool((((ANGLEUniforms).misc) >> (20u)) & (1u)))
  {
    ((ANGLE_output_global.gl_Position_).z) = ((((ANGLE_output_global.gl_Position_).z) + ((ANGLE_output_global.gl_Position_).w)) * (0.5f));
  }
}
@vertex
fn wgslMain(ANGLE_input_annotated : ANGLE_Input_Annotated) -> ANGLE_Output_Annotated
{
  ANGLE_input_global._uinMat = mat3x3<f32>(ANGLE_input_annotated.ANGLE_io_0_uinMat, ANGLE_input_annotated.ANGLE_io_1_uinMat, ANGLE_input_annotated.ANGLE_io_2_uinMat);
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated.gl_Position_ = ANGLE_output_global.gl_Position_;
  ANGLE_output_annotated.ANGLE_io_0_uoutMatArr = ANGLE_output_global._uoutMatArr[0];
  ANGLE_output_annotated.ANGLE_io_1_uoutMatArr = ANGLE_output_global._uoutMatArr[1];
  ANGLE_output_annotated.ANGLE_io_2_uoutMatArr = ANGLE_output_global._uoutMatArr[2];
  return ANGLE_output_annotated;
})";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, BVecsUniforms)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;

uniform bvec2 uni_bvec;

uniform bvec2[2] uni_bvec_array;

out vec4 fragColor;

void main() {
  bvec2[2] local_bvec_array = uni_bvec_array;
  if (uni_bvec_array[0] == uni_bvec && uni_bvec == local_bvec_array[1]) {
    fragColor = vec4(1.0);
  } else {
    fragColor = vec4(0.0);
  }
}
)";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(0) @binding(1) var<uniform> ANGLE_defaultUniformBlock : ANGLE_DefaultUniformBlock;
@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLE_wrapped_uvec2
{
  @align(16) elem : vec2<u32>
};
fn ANGLE_Convert_Array2_ANGLE_wrapped_uvec2_ElementsTo_bvec2_Elements(wrappedArr : array<ANGLE_wrapped_uvec2, 2>) -> array<vec2<bool>, 2>
{
  var retVal : array<vec2<bool>, 2>;
  for (var i : u32 = 0; i < 2; i++) {;
    retVal[i] = (vec2<u32>(0u) != wrappedArr[i].elem);
  }
  return retVal;
}
struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

struct ANGLE_DefaultUniformBlock
{
  @align(16) _uuni_bvec : vec2<u32>,
  @align(16) _uuni_bvec_array : array<ANGLE_wrapped_uvec2, 2>,
};

;

fn _umain()
{
  var _ulocal_bvec_array : array<vec2<bool>, 2> = (ANGLE_Convert_Array2_ANGLE_wrapped_uvec2_ElementsTo_bvec2_Elements((ANGLE_defaultUniformBlock)._uuni_bvec_array));
  if ((all(((vec2<u32>(0u) != (ANGLE_defaultUniformBlock)._uuni_bvec_array[0i].elem)) == ((vec2<u32>(0u) != (ANGLE_defaultUniformBlock)._uuni_bvec)))) && (all(((vec2<u32>(0u) != (ANGLE_defaultUniformBlock)._uuni_bvec)) == ((_ulocal_bvec_array)[1i]))))
  {
    (ANGLE_output_global._ufragColor) = (vec4<f32>(1.0f, 1.0f, 1.0f, 1.0f));
  }
  else
  {
    (ANGLE_output_global._ufragColor) = (vec4<f32>(0.0f, 0.0f, 0.0f, 0.0f));
  }
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

TEST_F(WGSLOutputTest, DefaultUniformsNoStructWrapper)
{
    const std::string &shaderString =
        R"(#version 300 es
precision mediump float;

uniform float x1;
uniform int y1;
uniform vec2 z1;
uniform mat3x2 a1;
uniform mat4x4 b1;

uniform float[2] x2;
uniform int[2] y2;
uniform vec2[2] z2;
uniform mat3x2[2] a2;
uniform mat4x4[2] b2;

out vec4 fragColor;
void main() {
  fragColor = vec4(x1 + float(y1), z1.x, a1[0][0], b1[0][0]);
  fragColor += vec4(x2[0] + float(y2[0]), z2[0].x, a2[0][0][0], b2[0][0][0]);
}
)";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ufragColor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ufragColor : vec4<f32>,
};

@group(0) @binding(1) var<uniform> ANGLE_defaultUniformBlock : ANGLE_DefaultUniformBlock;
@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLE_wrapped_float
{
  @align(16) elem : f32
};
struct ANGLE_wrapped_vec2
{
  @align(16) elem : vec2<f32>
};
struct ANGLE_wrapped_int
{
  @align(16) elem : i32
};
fn ANGLE_Convert_Mat3x2(mangledMatrix : array<ANGLE_wrapped_vec2, 3>) -> mat3x2<f32>
{
  var retVal : mat3x2<f32>;
  retVal = mat3x2<f32>(mangledMatrix[0].elem, mangledMatrix[1].elem, mangledMatrix[2].elem);
  return retVal;
}
struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

struct ANGLE_DefaultUniformBlock
{
  @align(16) _ux1 : f32,
  _uy1 : i32,
  _uz1 : vec2<f32>,
  @align(16) _ua1 : array<ANGLE_wrapped_vec2, 3>,
  _ub1 : mat4x4<f32>,
  @align(16) _ux2 : array<ANGLE_wrapped_float, 2>,
  @align(16) _uy2 : array<ANGLE_wrapped_int, 2>,
  @align(16) _uz2 : array<ANGLE_wrapped_vec2, 2>,
  @align(16) _ua2 : array<array<ANGLE_wrapped_vec2, 3>, 2>,
  @align(16) _ub2 : array<mat4x4<f32>, 2>,
};

;

fn _umain()
{
  (ANGLE_output_global._ufragColor) = (vec4<f32>(((ANGLE_defaultUniformBlock)._ux1) + (f32((ANGLE_defaultUniformBlock)._uy1)), ((ANGLE_defaultUniformBlock)._uz1).x, (ANGLE_Convert_Mat3x2((ANGLE_defaultUniformBlock)._ua1)[0i])[0i], (((ANGLE_defaultUniformBlock)._ub1)[0i])[0i]));
  (ANGLE_output_global._ufragColor) += (vec4<f32>(((ANGLE_defaultUniformBlock)._ux2[0i].elem) + (f32((ANGLE_defaultUniformBlock)._uy2[0i].elem)), ((ANGLE_defaultUniformBlock)._uz2[0i].elem).x, ((ANGLE_Convert_Mat3x2((ANGLE_defaultUniformBlock)._ua2[0i]))[0i])[0i], ((((ANGLE_defaultUniformBlock)._ub2)[0i])[0i])[0i]));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ufragColor = ANGLE_output_global._ufragColor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// Test that each element of an array of samplers is a WGSL sampler and texture of its own, which
// the texture functions of the element indexed with a constant expression use.
TEST_F(WGSLOutputTest, SamplerArrays)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform sampler2D a[2];
        uniform samplerCube c[2];

        out vec4 color;

        void main()
        {
            const int k = 1;
            color = texture(a[0], vec2(0.5)) + texture(a[k], vec2(0.5)) +
                    texture(c[1], vec3(1.0));
        })";
    const std::string &declarationsString =
        R"(@group(1) @binding(@@@@@@) var ANGLE_sampler_a__0 : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_a__0 : texture_2d<f32>;
@group(1) @binding(@@@@@@) var ANGLE_sampler_a__1 : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_a__1 : texture_2d<f32>;
@group(1) @binding(@@@@@@) var ANGLE_sampler_c__0 : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_c__0 : texture_cube<f32>;
@group(1) @binding(@@@@@@) var ANGLE_sampler_c__1 : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_c__1 : texture_cube<f32>;
)";
    const std::string &mainString =
        R"(  (ANGLE_output_global._ucolor) = (((textureSample(ANGLE_texture_a__0, ANGLE_sampler_a__0, (vec2<f32>(0.5f, 0.5f)).xy)) + (textureSample(ANGLE_texture_a__1, ANGLE_sampler_a__1, (vec2<f32>(0.5f, 0.5f)).xy))) + (textureSample(ANGLE_texture_c__1, ANGLE_sampler_c__1, (vec3<f32>(1.0f, 1.0f, 1.0f)).xyz)));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(declarationsString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the texture function of an element of an array of samplers indexed with a loop index,
// which ESSL 1.00 allows, is the selection of the function of each element.
TEST_F(WGSLOutputTest, SamplerArraysIndexedWithLoopIndex)
{
    const std::string &shaderString =
        R"(precision highp float;

        uniform sampler2D a[3];

        void main()
        {
            vec4 color = vec4(0.0);
            for (int i = 0; i < 3; ++i)
            {
                color += texture2D(a[i], vec2(0.5));
            }
            gl_FragColor = color;
        })";
    const std::string &loopString =
        R"(select(select(textureSample(ANGLE_texture_a__0, ANGLE_sampler_a__0, (vec2<f32>(0.5f, 0.5f)).xy), textureSample(ANGLE_texture_a__1, ANGLE_sampler_a__1, (vec2<f32>(0.5f, 0.5f)).xy), (_ui) == 1i), textureSample(ANGLE_texture_a__2, ANGLE_sampler_a__2, (vec2<f32>(0.5f, 0.5f)).xy), (_ui) == 2i))";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(loopString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the texture functions of EXT_shader_texture_lod are textureSampleLevel() and
// textureSampleGrad().
TEST_F(WGSLOutputTest, ShaderTextureLodEXT)
{
    const std::string &shaderString =
        R"(#extension GL_EXT_shader_texture_lod : require
        precision highp float;

        uniform sampler2D s;
        uniform samplerCube c;
        uniform vec2 d;

        void main()
        {
            gl_FragColor = texture2DLodEXT(s, d, 1.0) + texture2DGradEXT(s, d, d, d) +
                           texture2DProjGradEXT(s, vec3(d, 2.0), d, d) +
                           textureCubeGradEXT(c, vec3(d, 1.0), vec3(d, 0.0), vec3(d, 0.0));
        })";
    const std::string &mainString =
        R"(  (ANGLE_output_global.gl_FragColor_) = ((((textureSampleLevel(ANGLE_texture_s, ANGLE_sampler_s, ((ANGLE_defaultUniformBlock)._ud).xy, 1.0f)) + (textureSampleGrad(ANGLE_texture_s, ANGLE_sampler_s, ((ANGLE_defaultUniformBlock)._ud).xy, (ANGLE_defaultUniformBlock)._ud, (ANGLE_defaultUniformBlock)._ud))) + (textureSampleGrad(ANGLE_texture_s, ANGLE_sampler_s, (vec3<f32>((ANGLE_defaultUniformBlock)._ud, 2.0f)).xy / (vec3<f32>((ANGLE_defaultUniformBlock)._ud, 2.0f)).z, (ANGLE_defaultUniformBlock)._ud, (ANGLE_defaultUniformBlock)._ud))) + (textureSampleGrad(ANGLE_texture_c, ANGLE_sampler_c, (vec3<f32>((ANGLE_defaultUniformBlock)._ud, 1.0f)).xyz, vec3<f32>((ANGLE_defaultUniformBlock)._ud, 0.0f), vec3<f32>((ANGLE_defaultUniformBlock)._ud, 0.0f))));
)";
    getResources()->EXT_shader_texture_lod = 1;
    compile(shaderString);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that gl_FragDepthEXT of EXT_frag_depth is the frag_depth output.
TEST_F(WGSLOutputTest, FragDepthEXT)
{
    const std::string &shaderString =
        R"(#extension GL_EXT_frag_depth : require
        precision highp float;

        uniform float f;

        void main()
        {
            gl_FragDepthEXT = f;
            gl_FragColor = vec4(1.0);
        })";
    getResources()->EXT_frag_depth = 1;
    compile(shaderString);
    EXPECT_TRUE(foundInCode("@builtin(frag_depth) gl_FragDepthEXT_ : f32,"))
        << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(
        foundInCode("(ANGLE_output_global.gl_FragDepthEXT_) = ((ANGLE_defaultUniformBlock)._uf);"))
        << outputCode(SH_WGSL_OUTPUT);
}

// Test that dFdx() and dFdy() are multiplied by the fragment flip of the driver uniforms, as the
// backend flips the framebuffer coordinates of WebGPU like gl_FragCoord, and that fwidth() is not.
TEST_F(WGSLOutputTest, Derivatives)
{
    const std::string &shaderString =
        R"(#extension GL_OES_standard_derivatives : enable
        precision highp float;

        varying vec2 v;

        void main()
        {
            gl_FragColor = vec4(dFdx(v.x), dFdy(v), fwidth(v.y));
        })";
    const std::string &mainString =
        R"(  (ANGLE_output_global.gl_FragColor_) = (vec4<f32>((dpdx((ANGLE_input_global._uv).x)) * ((unpack4x8snorm((ANGLEUniforms).flipXY)).x), (dpdy(ANGLE_input_global._uv)) * ((unpack4x8snorm((ANGLEUniforms).flipXY)).y), fwidth((ANGLE_input_global._uv).y)));
)";
    getResources()->OES_standard_derivatives = 1;
    compile(shaderString);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the shaders that use a construct that the WGSL translator doesn't support fail to
// compile, with an error that names the construct, instead of producing invalid WGSL.
TEST_F(WGSLOutputTest, UnsupportedConstructsFailCompilation)
{
    const char *kDepthRange = R"(precision highp float;
void main()
{
    gl_FragColor = vec4(gl_DepthRange.near, gl_DepthRange.far, 0.0, 1.0);
})";
    std::string code;
    std::string infoLog;
    EXPECT_FALSE(compileTestShader(GL_FRAGMENT_SHADER, SH_GLES2_SPEC, SH_WGSL_OUTPUT, kDepthRange,
                                   getResources(), {}, &code, &infoLog));
    EXPECT_NE(infoLog.find("ERROR: 'gl_DepthRange' : not supported by the WGSL translator"),
              std::string::npos)
        << infoLog;

    const char *kIsNaN = R"(#version 300 es
precision highp float;
uniform float f;
out vec4 color;
void main()
{
    color = vec4(isnan(f), 0.0, 0.0, 1.0);
})";
    infoLog.clear();
    EXPECT_FALSE(compileTestShader(GL_FRAGMENT_SHADER, SH_GLES3_SPEC, SH_WGSL_OUTPUT, kIsNaN,
                                   getResources(), {}, &code, &infoLog));
    EXPECT_NE(infoLog.find("ERROR: 'isnan' : not supported by the WGSL translator"),
              std::string::npos)
        << infoLog;
}
// Test that the scalar arguments of min(), max(), clamp(), step() and smoothstep() of vectors are
// converted into vectors, as the WGSL built-ins take arguments of a single type.
TEST_F(WGSLOutputTest, VectorFunctionsWithScalarArguments)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform float f;
        uniform vec3 v;
        uniform ivec2 iv;

        out vec4 color;

        void main()
        {
            vec3 a = min(v, f) + max(v, 1.0) + clamp(v, f, 1.0) + step(f, v) + smoothstep(0.0, f, v);
            ivec2 b = clamp(iv, 0, 1);
            color = vec4(a, b.x);
        })";
    const std::string &mainString =
        R"(  var _ua : vec3<f32> = (((((min((ANGLE_defaultUniformBlock)._uv, vec3<f32>((ANGLE_defaultUniformBlock)._uf))) + (max((ANGLE_defaultUniformBlock)._uv, vec3<f32>(1.0f)))) + (clamp((ANGLE_defaultUniformBlock)._uv, vec3<f32>((ANGLE_defaultUniformBlock)._uf), vec3<f32>(1.0f)))) + (step(vec3<f32>((ANGLE_defaultUniformBlock)._uf), (ANGLE_defaultUniformBlock)._uv))) + (smoothstep(vec3<f32>(0.0f), vec3<f32>((ANGLE_defaultUniformBlock)._uf), (ANGLE_defaultUniformBlock)._uv)));
  var _ub : vec2<i32> = (clamp((ANGLE_defaultUniformBlock)._uiv, vec2<i32>(0i), vec2<i32>(1i)));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the expression statements that WGSL doesn't accept as statements, such as the calls
// of built-in functions, are phony assignments.
TEST_F(WGSLOutputTest, ExpressionStatements)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform float f;

        out vec4 color;

        float g(float x)
        {
            return x;
        }

        void main()
        {
            float x = f;
            sin(g(x));
            g(x) + 1.0;
            vec2(g(x));
            g(x);
            color = vec4(x);
        })";
    const std::string &mainString =
        R"(  _ = sin(_ug(_ux));
  _ = (_ug(_ux)) + (1.0f);
  _ = vec2<f32>(_ug(_ux));
  _ug(_ux);
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the int constant -2147483648 is an AbstractInt converted into i32, as the literal
// 2147483648i is out of the range of i32.
TEST_F(WGSLOutputTest, MinimumIntConstant)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;
        precision highp int;

        uniform int i;

        out vec4 color;

        void main()
        {
            int m = i + int(0x80000000u);
            ivec2 v = ivec2(-2147483647 - 1, i);
            color = vec4(m, v, 1.0);
        })";
    compile(shaderString);
    EXPECT_TRUE(
        foundInCode("var _um : i32 = (((ANGLE_defaultUniformBlock)._ui) + (i32(-2147483648)));"))
        << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode("vec2<i32>(i32(-2147483648), (ANGLE_defaultUniformBlock)._ui)"))
        << outputCode(SH_WGSL_OUTPUT);
}

// Test that the integer functions of ESSL 3.10 are the WGSL built-ins, with u32 offsets and bits,
// and with their results converted into ints for uints.
TEST_F(WGSLOutputTest, IntegerFunctions)
{
    const std::string &shaderString =
        R"(#version 310 es
        precision highp float;
        precision highp int;

        uniform int i;
        uniform uvec2 u;

        out vec4 color;

        void main()
        {
            int a = bitfieldExtract(i, 1, i);
            uvec2 b = bitfieldInsert(u, u, i, 2);
            int c = bitfieldReverse(i) + bitCount(i) + findLSB(i) + findMSB(i);
            ivec2 d = bitCount(u) + findLSB(u) + findMSB(u);
            color = vec4(a, b.x, c, d.x);
        })";
    const std::string &preludeString =
        R"(fn ANGLE_bitfieldExtract_0(x : i32, y : i32, z : i32) -> i32 {
  return extractBits(x, u32(y), u32(z));
}
fn ANGLE_bitfieldInsert_1(x : vec2<u32>, y : vec2<u32>, z : i32, w : i32) -> vec2<u32> {
  return insertBits(x, y, u32(z), u32(w));
}
)";
    const std::string &mainString =
        R"(  var _ua : i32 = (ANGLE_bitfieldExtract_0((ANGLE_defaultUniformBlock)._ui, 1i, (ANGLE_defaultUniformBlock)._ui));
  var _ub : vec2<u32> = (ANGLE_bitfieldInsert_1((ANGLE_defaultUniformBlock)._uu, (ANGLE_defaultUniformBlock)._uu, (ANGLE_defaultUniformBlock)._ui, 2i));
  var _uc : i32 = ((((reverseBits((ANGLE_defaultUniformBlock)._ui)) + (countOneBits((ANGLE_defaultUniformBlock)._ui))) + (firstTrailingBit((ANGLE_defaultUniformBlock)._ui))) + (firstLeadingBit((ANGLE_defaultUniformBlock)._ui)));
  var _ud : vec2<i32> = (((vec2<i32>(countOneBits((ANGLE_defaultUniformBlock)._uu))) + (vec2<i32>(firstTrailingBit((ANGLE_defaultUniformBlock)._uu)))) + (vec2<i32>(firstLeadingBit((ANGLE_defaultUniformBlock)._uu))));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(preludeString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

class WGSLSampleVariablesOutputTest : public WGSLOutputTest
{
  public:
    WGSLSampleVariablesOutputTest()
    {
        getResources()->OES_sample_variables = 1;
        getResources()->MaxSamples           = 4;
    }
};

// Tests that gl_SampleID is the sample_index input, which makes the shader run per sample.
TEST_F(WGSLSampleVariablesOutputTest, SampleID)
{
    const std::string &shaderString =
        R"(#version 300 es
#extension GL_OES_sample_variables : require
precision highp float;
out vec4 color;
void main()
{
    color = vec4(float(gl_SampleID), 0.0, 0.0, 1.0);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Input_Global {
  gl_SampleID_ : i32,
};

var<private> ANGLE_input_global : ANGLE_Input_Global;

struct ANGLE_Input_Annotated {
  @builtin(sample_index) gl_SampleID_ : u32,
};

struct ANGLE_Output_Global {
  _ucolor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ucolor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  (ANGLE_output_global._ucolor) = (vec4<f32>(f32(ANGLE_input_global.gl_SampleID_), 0.0f, 0.0f, 1.0f));
}
@fragment
fn wgslMain(ANGLE_input_annotated : ANGLE_Input_Annotated) -> ANGLE_Output_Annotated
{
  ANGLE_input_global.gl_SampleID_ = i32(ANGLE_input_annotated.gl_SampleID_);
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ucolor = ANGLE_output_global._ucolor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// Tests that gl_SamplePosition is computed from the sample_index input and flipped like
// gl_FragCoord.
TEST_F(WGSLSampleVariablesOutputTest, SamplePosition)
{
    const std::string &shaderString =
        R"(#version 300 es
#extension GL_OES_sample_variables : require
precision highp float;
out vec4 color;
void main()
{
    color = vec4(gl_SamplePosition, 0.0, 1.0);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Input_Global {
  gl_SampleID_ : i32,
};

var<private> ANGLE_input_global : ANGLE_Input_Global;

struct ANGLE_Input_Annotated {
  @builtin(sample_index) gl_SampleID_ : u32,
};

struct ANGLE_Output_Global {
  _ucolor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ucolor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

var<private> ANGLE_samplePosition : vec2<f32>;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  {
    (ANGLE_samplePosition) = (vec2<f32>(0.5f, 0.5f));
    if (((((ANGLEUniforms).misc) >> (6u)) & (63u)) > (1u))
    {
      (ANGLE_samplePosition) = (vec2<f32>((vec4<f32>(0.375f, 0.875f, 0.125f, 0.625f))[clamp((ANGLE_input_global.gl_SampleID_), 0, 3)], (vec4<f32>(0.125f, 0.375f, 0.625f, 0.875f))[clamp((ANGLE_input_global.gl_SampleID_), 0, 3)]));
    }
    (ANGLE_samplePosition) = ((((ANGLE_samplePosition) - (0.5f)) * ((unpack4x8snorm((ANGLEUniforms).flipXY)).xy)) + (0.5f));
  }
  (ANGLE_output_global._ucolor) = (vec4<f32>(ANGLE_samplePosition, 0.0f, 1.0f));
}
@fragment
fn wgslMain(ANGLE_input_annotated : ANGLE_Input_Annotated) -> ANGLE_Output_Annotated
{
  ANGLE_input_global.gl_SampleID_ = i32(ANGLE_input_annotated.gl_SampleID_);
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ucolor = ANGLE_output_global._ucolor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// Tests that gl_SampleMaskIn is the sample_mask input without the samples that sample coverage
// excludes.
TEST_F(WGSLSampleVariablesOutputTest, SampleMaskIn)
{
    const std::string &shaderString =
        R"(#version 300 es
#extension GL_OES_sample_variables : require
precision highp float;
out vec4 color;
void main()
{
    color = vec4(float(gl_SampleMaskIn[0]), 0.0, 0.0, 1.0);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Input_Global {
  gl_SampleMaskIn_ : array<i32, 1>,
};

var<private> ANGLE_input_global : ANGLE_Input_Global;

struct ANGLE_Input_Annotated {
  @builtin(sample_mask) gl_SampleMaskIn_ : u32,
};

struct ANGLE_Output_Global {
  _ucolor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ucolor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

var<private> ANGLE_sampleMaskIn : array<i32, 1>;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  ((ANGLE_sampleMaskIn)[0i]) = (i32((u32((ANGLE_input_global.gl_SampleMaskIn_)[0i])) & ((((ANGLEUniforms).misc) >> (25u)) & (15u))));
  (ANGLE_output_global._ucolor) = (vec4<f32>(f32((ANGLE_sampleMaskIn)[0i]), 0.0f, 0.0f, 1.0f));
}
@fragment
fn wgslMain(ANGLE_input_annotated : ANGLE_Input_Annotated) -> ANGLE_Output_Annotated
{
  ANGLE_input_global.gl_SampleMaskIn_[0] = bitcast<i32>(ANGLE_input_annotated.gl_SampleMaskIn_);
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ucolor = ANGLE_output_global._ucolor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// Tests that gl_SampleMaskIn has only the bit of the current sample when the shader runs per
// sample.
TEST_F(WGSLSampleVariablesOutputTest, SampleMaskInPerSample)
{
    const std::string &shaderString =
        R"(#version 300 es
#extension GL_OES_sample_variables : require
precision highp float;
out vec4 color;
void main()
{
    color = vec4(float(gl_SampleMaskIn[0]), float(gl_SampleID), 0.0, 1.0);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Input_Global {
  gl_SampleMaskIn_ : array<i32, 1>,
  gl_SampleID_ : i32,
};

var<private> ANGLE_input_global : ANGLE_Input_Global;

struct ANGLE_Input_Annotated {
  @builtin(sample_mask) gl_SampleMaskIn_ : u32,
  @builtin(sample_index) gl_SampleID_ : u32,
};

struct ANGLE_Output_Global {
  _ucolor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ucolor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

var<private> ANGLE_sampleMaskIn : array<i32, 1>;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  ((ANGLE_sampleMaskIn)[0i]) = (i32(((u32((ANGLE_input_global.gl_SampleMaskIn_)[0i])) & ((((ANGLEUniforms).misc) >> (25u)) & (15u))) & ((1u) << (u32(ANGLE_input_global.gl_SampleID_)))));
  (ANGLE_output_global._ucolor) = (vec4<f32>(f32((ANGLE_sampleMaskIn)[0i]), f32(ANGLE_input_global.gl_SampleID_), 0.0f, 1.0f));
}
@fragment
fn wgslMain(ANGLE_input_annotated : ANGLE_Input_Annotated) -> ANGLE_Output_Annotated
{
  ANGLE_input_global.gl_SampleMaskIn_[0] = bitcast<i32>(ANGLE_input_annotated.gl_SampleMaskIn_);
  ANGLE_input_global.gl_SampleID_ = i32(ANGLE_input_annotated.gl_SampleID_);
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ucolor = ANGLE_output_global._ucolor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// Tests that gl_SampleMask is the sample_mask output, with all of the bits set for single-sampled
// framebuffers.
TEST_F(WGSLSampleVariablesOutputTest, SampleMask)
{
    const std::string &shaderString =
        R"(#version 300 es
#extension GL_OES_sample_variables : require
precision highp float;
uniform highp int u_mask;
out vec4 color;
void main()
{
    gl_SampleMask[0] = u_mask;
    color = vec4(1.0, 0.0, 0.0, 1.0);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ucolor : vec4<f32>,
  gl_SampleMask_ : array<i32, 1>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ucolor : vec4<f32>,
  @builtin(sample_mask) gl_SampleMask_ : u32,
};

@group(0) @binding(1) var<uniform> ANGLE_defaultUniformBlock : ANGLE_DefaultUniformBlock;
@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

struct ANGLE_DefaultUniformBlock
{
  @align(16) _uu_mask : i32,
};

;

fn _umain()
{
  ((ANGLE_output_global.gl_SampleMask_)[0i]) = ((ANGLE_defaultUniformBlock)._uu_mask);
  (ANGLE_output_global._ucolor) = (vec4<f32>(1.0f, 0.0f, 0.0f, 1.0f));
  if (((((ANGLEUniforms).misc) >> (6u)) & (63u)) == (1u))
  {
    ((ANGLE_output_global.gl_SampleMask_)[0i]) = (-1i);
  }
  if (bool((((ANGLEUniforms).misc) >> (21u)) & (1u)))
  {
    ((ANGLE_output_global.gl_SampleMask_)[0i]) &= (i32(((1030416u) >> ((u32(((clamp((ANGLE_output_global._ucolor).w, 0.0f, 1.0f)) * (4.0f)) + (0.5f))) << (2u))) & (15u)));
  }
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ucolor = ANGLE_output_global._ucolor;
  ANGLE_output_annotated.gl_SampleMask_ = bitcast<u32>(ANGLE_output_global.gl_SampleMask_[0]);
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// Tests that a shader that writes gl_SampleMask ANDs it with the coverage of the alpha of the
// output linked to color number zero when alpha to coverage is enabled, as WebGPU pipelines can't
// enable alpha to coverage when the fragment shader writes sample_mask.
TEST_F(WGSLSampleVariablesOutputTest, SampleMaskWithAlphaToCoverage)
{
    const std::string &shaderString =
        R"(#version 300 es
#extension GL_OES_sample_variables : require
precision highp float;
uniform highp int u_mask;
layout(location = 1) out vec4 color1;
layout(location = 0) out vec4 color0;
void main()
{
    gl_SampleMask[0] = u_mask;
    color0 = vec4(1.0, 0.0, 0.0, 0.5);
    color1 = vec4(0.0, 1.0, 0.0, 1.0);
})";
    const std::string &outputString =
        R"(fn _umain()
{
  ((ANGLE_output_global.gl_SampleMask_)[0i]) = ((ANGLE_defaultUniformBlock)._uu_mask);
  (ANGLE_output_global._ucolor0) = (vec4<f32>(1.0f, 0.0f, 0.0f, 0.5f));
  (ANGLE_output_global._ucolor1) = (vec4<f32>(0.0f, 1.0f, 0.0f, 1.0f));
  if (((((ANGLEUniforms).misc) >> (6u)) & (63u)) == (1u))
  {
    ((ANGLE_output_global.gl_SampleMask_)[0i]) = (-1i);
  }
  if (bool((((ANGLEUniforms).misc) >> (21u)) & (1u)))
  {
    ((ANGLE_output_global.gl_SampleMask_)[0i]) &= (i32(((1030416u) >> ((u32(((clamp((ANGLE_output_global._ucolor0).w, 0.0f, 1.0f)) * (4.0f)) + (0.5f))) << (2u))) & (15u)));
  }
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Tests that a shader that writes gl_SampleMask doesn't emulate alpha to coverage when the output
// linked to color number zero is an integer, as alpha to coverage is skipped for integer formats.
TEST_F(WGSLSampleVariablesOutputTest, SampleMaskWithIntegerColorZero)
{
    const std::string &shaderString =
        R"(#version 300 es
#extension GL_OES_sample_variables : require
precision highp float;
uniform highp int u_mask;
out uvec4 color;
void main()
{
    gl_SampleMask[0] = u_mask;
    color = uvec4(1u);
})";
    const std::string &outputString =
        R"(fn _umain()
{
  ((ANGLE_output_global.gl_SampleMask_)[0i]) = ((ANGLE_defaultUniformBlock)._uu_mask);
  (ANGLE_output_global._ucolor) = (vec4<u32>(1u, 1u, 1u, 1u));
  if (((((ANGLEUniforms).misc) >> (6u)) & (63u)) == (1u))
  {
    ((ANGLE_output_global.gl_SampleMask_)[0i]) = (-1i);
  }
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Tests that gl_NumSamples is the sample count of the driver uniforms.
TEST_F(WGSLSampleVariablesOutputTest, NumSamples)
{
    const std::string &shaderString =
        R"(#version 300 es
#extension GL_OES_sample_variables : require
precision highp float;
out vec4 color;
void main()
{
    color = vec4(float(gl_NumSamples), 0.0, 0.0, 1.0);
})";
    const std::string &outputString =
        R"(diagnostic(warning,derivative_uniformity);
struct ANGLE_Output_Global {
  _ucolor : vec4<f32>,
};

var<private> ANGLE_output_global : ANGLE_Output_Global;

struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ucolor : vec4<f32>,
};

@group(2) @binding(0) var<uniform> ANGLEUniforms : ANGLEUniformBlock;

struct ANGLEDepthRangeParams
{
  near : f32,
  far : f32,
  diff : f32,
};

;

struct ANGLEUniformBlock
{
  @align(16) depthRange : vec2<f32>,
  renderArea : u32,
  flipXY : u32,
  misc : u32,
  baseInstance : i32,
  acbBufferOffsets : vec2<u32>,
};

;

fn _umain()
{
  (ANGLE_output_global._ucolor) = (vec4<f32>(f32(i32((((ANGLEUniforms).misc) >> (6u)) & (63u))), 0.0f, 0.0f, 1.0f));
}
@fragment
fn wgslMain() -> ANGLE_Output_Annotated
{
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ucolor = ANGLE_output_global._ucolor;
  return ANGLE_output_annotated;
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(outputString.c_str()));
}

// Test that gl_FragCoord of ESSL 1.00 is the position input, flipped with the fragment flip of
// the driver uniforms around the center of the render area.
TEST_F(WGSLOutputTest, FragCoordESSL100)
{
    const std::string &shaderString =
        R"(precision highp float;

        void main()
        {
            gl_FragColor = gl_FragCoord + vec4(float(gl_FrontFacing));
        })";
    const std::string &inputString =
        R"(struct ANGLE_Input_Annotated {
  @builtin(position) gl_FragCoord_ : vec4<f32>,
  @builtin(front_facing) gl_FrontFacing_ : bool,
};
)";
    const std::string &mainString =
        R"(  (ANGLE_flippedFragCoord) = (vec4<f32>(((((ANGLE_input_global.gl_FragCoord_).xy) - ((vec2<f32>(f32(((ANGLEUniforms).renderArea) & (65535u)), f32(((ANGLEUniforms).renderArea) >> (16u)))) * (0.5f))) * ((unpack4x8snorm((ANGLEUniforms).flipXY)).xy)) + ((vec2<f32>(f32(((ANGLEUniforms).renderArea) & (65535u)), f32(((ANGLEUniforms).renderArea) >> (16u)))) * (0.5f)), (ANGLE_input_global.gl_FragCoord_).zw));
  (ANGLE_output_global.gl_FragColor_) = ((ANGLE_flippedFragCoord) + (vec4<f32>(f32(ANGLE_input_global.gl_FrontFacing_))));
)";
    const std::string &wgslMainString =
        R"(  ANGLE_input_global.gl_FragCoord_ = ANGLE_input_annotated.gl_FragCoord_;
  ANGLE_input_global.gl_FrontFacing_ = ANGLE_input_annotated.gl_FrontFacing_;
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(inputString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(wgslMainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that gl_FragCoord of ESSL 3.00, which is highp, unlike the gl_FragCoord of ESSL 1.00, is
// the position input, flipped as in ESSL 1.00, and that gl_FrontFacing and gl_FragDepth are the
// front_facing input and the frag_depth output.
TEST_F(WGSLOutputTest, FragCoordESSL300)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        out vec4 color;

        void main()
        {
            color = gl_FragCoord + vec4(float(gl_FrontFacing));
            gl_FragDepth = gl_FragCoord.z;
        })";
    const std::string &inputString =
        R"(struct ANGLE_Input_Annotated {
  @builtin(position) gl_FragCoord_ : vec4<f32>,
  @builtin(front_facing) gl_FrontFacing_ : bool,
};
)";
    const std::string &outputString =
        R"(struct ANGLE_Output_Annotated {
  @location(@@@@@@) _ucolor : vec4<f32>,
  @builtin(frag_depth) gl_FragDepth_ : f32,
};
)";
    const std::string &mainString =
        R"(  (ANGLE_flippedFragCoord) = (vec4<f32>(((((ANGLE_input_global.gl_FragCoord_).xy) - ((vec2<f32>(f32(((ANGLEUniforms).renderArea) & (65535u)), f32(((ANGLEUniforms).renderArea) >> (16u)))) * (0.5f))) * ((unpack4x8snorm((ANGLEUniforms).flipXY)).xy)) + ((vec2<f32>(f32(((ANGLEUniforms).renderArea) & (65535u)), f32(((ANGLEUniforms).renderArea) >> (16u)))) * (0.5f)), (ANGLE_input_global.gl_FragCoord_).zw));
  (ANGLE_output_global._ucolor) = ((ANGLE_flippedFragCoord) + (vec4<f32>(f32(ANGLE_input_global.gl_FrontFacing_))));
  (ANGLE_output_global.gl_FragDepth_) = ((ANGLE_flippedFragCoord).z);
)";
    const std::string &wgslMainString =
        R"(  ANGLE_input_global.gl_FragCoord_ = ANGLE_input_annotated.gl_FragCoord_;
  ANGLE_input_global.gl_FrontFacing_ = ANGLE_input_annotated.gl_FrontFacing_;
  _umain();
  var ANGLE_output_annotated : ANGLE_Output_Annotated;
  ANGLE_output_annotated._ucolor = ANGLE_output_global._ucolor;
  ANGLE_output_annotated.gl_FragDepth_ = ANGLE_output_global.gl_FragDepth_;
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(inputString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(outputString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(wgslMainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the arguments of the constructors of vectors, matrices and scalars are converted to the
// component type of the constructed type, that the runs of their components that the constructed
// type takes are swizzled out of them, and that the arguments that are not cheap to evaluate and
// are referenced more than once are the parameters of a helper function.
TEST_F(WGSLOutputTest, ConstructorsWithMixedTypes)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform float f;
        uniform int i;
        uniform uint u;
        uniform bool b;
        uniform ivec2 i2;
        uniform uvec3 u3;
        uniform bvec4 b4;
        uniform vec3 v3;
        uniform mat2 m2;
        uniform mat3 m3;

        out vec4 color;

        mat3 g() { return m3; }

        void main()
        {
            vec4 v = vec4(i2, f, b) + vec4(i) + vec4(b4) + vec4(f, u3) + vec4(m2) + vec4(v3.xy, i2.y, u);
            ivec3 iv = ivec3(v3) + ivec3(i2, f) + ivec3(b4) + ivec3(u, b, f);
            uvec2 uv = uvec2(i2) + uvec2(f) + uvec2(b4) + uvec2(i, b4);
            bool bv = all(bvec3(u3)) && any(bvec3(i2, f)) && all(bvec3(i)) && any(bvec3(v3.x, b4));
            float s = float(i2) + float(b4) + float(m2) + float(i) + float(b);
            int si = int(v3) + int(u3) + int(b) + int(f);
            uint su = uint(i2) + uint(b) + uint(f);
            bool sb = bool(i2) && bool(f) && bool(u);
            mat2 m = mat2(i) + mat2(b) + mat2(i2, b4.xy) + mat2(i, f, u, b) + mat2(v3, i) + mat2(m3);
            mat3 n = mat3(m2) + mat3(g()) + mat3(u3, i2, b, v3) + mat3(mat2(g()));
            mat2x3 p = mat2x3(u3, i2, b) + mat2x3(m2) + mat2x3(f);
            color = v + vec4(iv, 1.0) + vec4(uv, bv, sb) + vec4(s, si, su, 1.0) + vec4(m[0], n[1].xy) +
                    vec4(p[0], 1.0);
        })";
    const std::string &helpersString =
        R"(fn ANGLE_construct_0(p0 : mat2x2<f32>) -> mat3x3<f32>
{
  return mat3x3<f32>(vec3<f32>(p0[0], 0.0f), vec3<f32>(p0[1], 0.0f), vec3<f32>(0.0f, 0.0f, 1.0f));
}

fn ANGLE_construct_1(p0 : mat3x3<f32>) -> mat2x2<f32>
{
  return mat2x2<f32>(p0[0].xy, p0[1].xy);
}
)";
    const std::string &mainString =
        R"(  var _uv : vec4<f32> = ((((((vec4<f32>(vec2<f32>((ANGLE_defaultUniformBlock)._ui2), (ANGLE_defaultUniformBlock)._uf, f32(bool((ANGLE_defaultUniformBlock)._ub)))) + (vec4<f32>(f32((ANGLE_defaultUniformBlock)._ui)))) + (vec4<f32>((vec4<u32>(0u) != (ANGLE_defaultUniformBlock)._ub4)))) + (vec4<f32>((ANGLE_defaultUniformBlock)._uf, vec3<f32>((ANGLE_defaultUniformBlock)._uu3)))) + (vec4<f32>((ANGLE_Convert_Mat2x2((ANGLE_defaultUniformBlock)._um2))[0], (ANGLE_Convert_Mat2x2((ANGLE_defaultUniformBlock)._um2))[1]))) + (vec4<f32>(((ANGLE_defaultUniformBlock)._uv3).xy, f32(((ANGLE_defaultUniformBlock)._ui2).y), f32((ANGLE_defaultUniformBlock)._uu))));
  var _uiv : vec3<i32> = ((((vec3<i32>((ANGLE_defaultUniformBlock)._uv3)) + (vec3<i32>((ANGLE_defaultUniformBlock)._ui2, i32((ANGLE_defaultUniformBlock)._uf)))) + (vec3<i32>(((vec4<u32>(0u) != (ANGLE_defaultUniformBlock)._ub4)).xyz))) + (vec3<i32>(i32((ANGLE_defaultUniformBlock)._uu), i32(bool((ANGLE_defaultUniformBlock)._ub)), i32((ANGLE_defaultUniformBlock)._uf))));
  var _uuv : vec2<u32> = ((((vec2<u32>((ANGLE_defaultUniformBlock)._ui2)) + (vec2<u32>(u32((ANGLE_defaultUniformBlock)._uf)))) + (vec2<u32>(((vec4<u32>(0u) != (ANGLE_defaultUniformBlock)._ub4)).xy))) + (vec2<u32>(u32((ANGLE_defaultUniformBlock)._ui), u32(((vec4<u32>(0u) != (ANGLE_defaultUniformBlock)._ub4)).x))));
  var _ubv : bool = ((((all(vec3<bool>((ANGLE_defaultUniformBlock)._uu3))) && (any(vec3<bool>(vec2<bool>((ANGLE_defaultUniformBlock)._ui2), bool((ANGLE_defaultUniformBlock)._uf))))) && (all(vec3<bool>(bool((ANGLE_defaultUniformBlock)._ui))))) && (any(vec3<bool>(bool(((ANGLE_defaultUniformBlock)._uv3).x), ((vec4<u32>(0u) != (ANGLE_defaultUniformBlock)._ub4)).xy))));
  var _us : f32 = (((((f32(((ANGLE_defaultUniformBlock)._ui2).x)) + (f32(((vec4<u32>(0u) != (ANGLE_defaultUniformBlock)._ub4)).x))) + (f32((ANGLE_Convert_Mat2x2((ANGLE_defaultUniformBlock)._um2))[0].x))) + (f32((ANGLE_defaultUniformBlock)._ui))) + (f32(bool((ANGLE_defaultUniformBlock)._ub))));
  var _usi : i32 = ((((i32(((ANGLE_defaultUniformBlock)._uv3).x)) + (i32(((ANGLE_defaultUniformBlock)._uu3).x))) + (i32(bool((ANGLE_defaultUniformBlock)._ub)))) + (i32((ANGLE_defaultUniformBlock)._uf)));
  var _usu : u32 = (((u32(((ANGLE_defaultUniformBlock)._ui2).x)) + (u32(bool((ANGLE_defaultUniformBlock)._ub)))) + (u32((ANGLE_defaultUniformBlock)._uf)));
  var _usb : bool = (((bool(((ANGLE_defaultUniformBlock)._ui2).x)) && (bool((ANGLE_defaultUniformBlock)._uf))) && (bool((ANGLE_defaultUniformBlock)._uu)));
  var _um : mat2x2<f32> = ((((((mat2x2<f32>(vec2<f32>(f32((ANGLE_defaultUniformBlock)._ui), 0.0f), vec2<f32>(0.0f, f32((ANGLE_defaultUniformBlock)._ui)))) + (mat2x2<f32>(vec2<f32>(f32(bool((ANGLE_defaultUniformBlock)._ub)), 0.0f), vec2<f32>(0.0f, f32(bool((ANGLE_defaultUniformBlock)._ub)))))) + (mat2x2<f32>(vec2<f32>((ANGLE_defaultUniformBlock)._ui2), vec2<f32>(((vec4<u32>(0u) != (ANGLE_defaultUniformBlock)._ub4)).xy)))) + (mat2x2<f32>(f32((ANGLE_defaultUniformBlock)._ui), (ANGLE_defaultUniformBlock)._uf, f32((ANGLE_defaultUniformBlock)._uu), f32(bool((ANGLE_defaultUniformBlock)._ub))))) + (mat2x2<f32>(((ANGLE_defaultUniformBlock)._uv3).xy, vec2<f32>(((ANGLE_defaultUniformBlock)._uv3).z, f32((ANGLE_defaultUniformBlock)._ui))))) + (mat2x2<f32>(((ANGLE_defaultUniformBlock)._um3)[0].xy, ((ANGLE_defaultUniformBlock)._um3)[1].xy)));
  var _un : mat3x3<f32> = ((((mat3x3<f32>(vec3<f32>((ANGLE_Convert_Mat2x2((ANGLE_defaultUniformBlock)._um2))[0], 0.0f), vec3<f32>((ANGLE_Convert_Mat2x2((ANGLE_defaultUniformBlock)._um2))[1], 0.0f), vec3<f32>(0.0f, 0.0f, 1.0f))) + (mat3x3<f32>(_ug()))) + (mat3x3<f32>(vec3<f32>((ANGLE_defaultUniformBlock)._uu3), vec3<f32>(vec2<f32>((ANGLE_defaultUniformBlock)._ui2), f32(bool((ANGLE_defaultUniformBlock)._ub))), (ANGLE_defaultUniformBlock)._uv3))) + (ANGLE_construct_0(ANGLE_construct_1(_ug()))));
  var _up : mat2x3<f32> = (((mat2x3<f32>(vec3<f32>((ANGLE_defaultUniformBlock)._uu3), vec3<f32>(vec2<f32>((ANGLE_defaultUniformBlock)._ui2), f32(bool((ANGLE_defaultUniformBlock)._ub))))) + (mat2x3<f32>(vec3<f32>((ANGLE_Convert_Mat2x2((ANGLE_defaultUniformBlock)._um2))[0], 0.0f), vec3<f32>((ANGLE_Convert_Mat2x2((ANGLE_defaultUniformBlock)._um2))[1], 0.0f)))) + (mat2x3<f32>(vec3<f32>((ANGLE_defaultUniformBlock)._uf, 0.0f, 0.0f), vec3<f32>(0.0f, (ANGLE_defaultUniformBlock)._uf, 0.0f))));
  (ANGLE_output_global._ucolor) = ((((((_uv) + (vec4<f32>(vec3<f32>(_uiv), 1.0f))) + (vec4<f32>(vec2<f32>(_uuv), f32(_ubv), f32(_usb)))) + (vec4<f32>(_us, f32(_usi), f32(_usu), 1.0f))) + (vec4<f32>((_um)[0i], ((_un)[1i]).xy))) + (vec4<f32>((_up)[0i], 1.0f)));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(helpersString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that textureSize() is the conversion of textureDimensions() into ints, with the number of
// layers of textureNumLayers() for the array textures, for each type of sampler.
TEST_F(WGSLOutputTest, TextureSize)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform highp sampler2D s2D;
        uniform highp sampler3D s3D;
        uniform highp samplerCube sCube;
        uniform highp sampler2DArray s2DArray;
        uniform highp sampler2DShadow s2DShadow;
        uniform highp samplerCubeShadow sCubeShadow;
        uniform highp sampler2DArrayShadow s2DArrayShadow;
        uniform highp isampler2D i2D;
        uniform highp usampler2DArray u2DArray;
        uniform int lod;

        out vec4 color;

        void main()
        {
            ivec2 a = textureSize(s2D, lod) + textureSize(sCube, 1) + textureSize(s2DShadow, 0) +
                      textureSize(sCubeShadow, lod) + textureSize(i2D, 0);
            ivec3 b = textureSize(s3D, 0) + textureSize(s2DArray, lod) +
                      textureSize(s2DArrayShadow, 0) + textureSize(u2DArray, 0);
            color = vec4(float(a.x), float(b.z), 0.0, 1.0);
        })";
    const std::string &mainString =
        R"(  var _ua : vec2<i32> = (((((vec2<i32>(textureDimensions(ANGLE_texture_s2D, (ANGLE_defaultUniformBlock)._ulod))) + (vec2<i32>(textureDimensions(ANGLE_texture_sCube, 1i)))) + (vec2<i32>(textureDimensions(ANGLE_texture_s2DShadow, 0i)))) + (vec2<i32>(textureDimensions(ANGLE_texture_sCubeShadow, (ANGLE_defaultUniformBlock)._ulod)))) + (vec2<i32>(textureDimensions(ANGLE_texture_i2D, 0i))));
  var _ub : vec3<i32> = ((((vec3<i32>(textureDimensions(ANGLE_texture_s3D, 0i))) + (vec3<i32>(vec2<i32>(textureDimensions(ANGLE_texture_s2DArray, (ANGLE_defaultUniformBlock)._ulod)), i32(textureNumLayers(ANGLE_texture_s2DArray))))) + (vec3<i32>(vec2<i32>(textureDimensions(ANGLE_texture_s2DArrayShadow, 0i)), i32(textureNumLayers(ANGLE_texture_s2DArrayShadow))))) + (vec3<i32>(vec2<i32>(textureDimensions(ANGLE_texture_u2DArray, 0i)), i32(textureNumLayers(ANGLE_texture_u2DArray)))));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that texelFetch() and texelFetchOffset() of 2D array samplers pass the layer as the
// array_index argument of textureLoad(), and that texelFetchOffset() of 2D array and 3D samplers
// adds the offset to the coordinates, as textureLoad() has no offset argument.
TEST_F(WGSLOutputTest, TexelFetchOfArrayAnd3DSamplers)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform highp sampler2DArray a;
        uniform highp sampler3D t;
        uniform highp isampler2DArray ia;
        uniform highp usampler2DArray ua;
        uniform ivec3 p;
        uniform int lod;

        out vec4 color;

        void main()
        {
            color = texelFetch(a, p, lod) + texelFetchOffset(a, p, lod, ivec2(-3, 2));
            color += texelFetch(a, ivec3(p.xy, 2), 1);
            color += texelFetch(t, p, lod) + texelFetchOffset(t, p, lod, ivec3(-3, 2, 1));
            color += vec4(texelFetch(ia, p, lod)) + vec4(texelFetchOffset(ua, p, lod, ivec2(7, -8)));
        })";
    const std::string &mainString =
        R"(  (ANGLE_output_global._ucolor) = ((textureLoad(ANGLE_texture_a, ((ANGLE_defaultUniformBlock)._up).xy, i32(((ANGLE_defaultUniformBlock)._up).z), (ANGLE_defaultUniformBlock)._ulod)) + (textureLoad(ANGLE_texture_a, ((ANGLE_defaultUniformBlock)._up).xy + (vec2<i32>(-3i, 2i)), i32(((ANGLE_defaultUniformBlock)._up).z), (ANGLE_defaultUniformBlock)._ulod)));
  (ANGLE_output_global._ucolor) += (textureLoad(ANGLE_texture_a, (vec3<i32>(((ANGLE_defaultUniformBlock)._up).xy, 2i)).xy, i32((vec3<i32>(((ANGLE_defaultUniformBlock)._up).xy, 2i)).z), 1i));
  (ANGLE_output_global._ucolor) += ((textureLoad(ANGLE_texture_t, ((ANGLE_defaultUniformBlock)._up), (ANGLE_defaultUniformBlock)._ulod)) + (textureLoad(ANGLE_texture_t, ((ANGLE_defaultUniformBlock)._up) + (vec3<i32>(-3i, 2i, 1i)), (ANGLE_defaultUniformBlock)._ulod)));
  (ANGLE_output_global._ucolor) += ((vec4<f32>(textureLoad(ANGLE_texture_ia, ((ANGLE_defaultUniformBlock)._up).xy, i32(((ANGLE_defaultUniformBlock)._up).z), (ANGLE_defaultUniformBlock)._ulod))) + (vec4<f32>(textureLoad(ANGLE_texture_ua, ((ANGLE_defaultUniformBlock)._up).xy + (vec2<i32>(7i, -8i)), i32(((ANGLE_defaultUniformBlock)._up).z), (ANGLE_defaultUniformBlock)._ulod))));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the integer samplers other than the multisample ones have a texture and no WGSL
// sampler, that the integer cube maps are 2D array textures, and that the texture functions other
// than texelFetch() and textureSize() call the functions of the prelude that select the texel
// with the state of the sampler in its element of the uniform array of the integer samplers, with
// the arguments of the GLSL functions in their order.
TEST_F(WGSLOutputTest, IntegerSamplers)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform highp isampler2D i2D;
        uniform highp usampler3D u3D;
        uniform highp isamplerCube iCube;
        uniform highp usampler2DArray u2DArray;
        uniform highp isampler2D ia[2];
        uniform highp sampler2D f2D;
        uniform vec4 p;
        uniform float lod;

        out vec4 color;

        void main()
        {
            ivec4 a = texture(i2D, p.xy) + texture(i2D, p.xy, lod) + textureProj(i2D, p) +
                      textureLodOffset(i2D, p.xy, lod, ivec2(-8, 7)) + texture(iCube, p.xyz) +
                      textureLod(iCube, p.xyz, lod) + textureGrad(iCube, p.xyz, p.xyz, p.zyx) +
                      textureOffset(ia[1], p.xy, ivec2(1, 2), lod) + texelFetch(i2D, ivec2(p.xy), 0);
            uvec4 b = textureOffset(u3D, p.xyz, ivec3(1, -2, 3)) +
                      textureProjGradOffset(u3D, p, p.xyz, p.zyx, ivec3(3, 2, 1)) +
                      textureGrad(u2DArray, p.xyz, p.xy, p.yx) + textureProjLod(u3D, p, lod);
            color = vec4(a) + vec4(b) + texture(f2D, p.xy) +
                    vec4(textureSize(iCube, 0), textureSize(u2DArray, 0).z, 0.0);
        })";
    const std::string &declarationsString =
        R"(@group(1) @binding(@@@@@@) var ANGLE_texture_ia__0 : texture_2d<i32>;
const ANGLE_samplerIndex_ia__0 : u32 = @@@@@@-sampler-index-ANGLE_texture_ia__0;
@group(1) @binding(@@@@@@) var ANGLE_texture_ia__1 : texture_2d<i32>;
const ANGLE_samplerIndex_ia__1 : u32 = @@@@@@-sampler-index-ANGLE_texture_ia__1;
@group(1) @binding(@@@@@@) var ANGLE_sampler_f2D : sampler;
@group(1) @binding(@@@@@@) var ANGLE_texture_f2D : texture_2d<f32>;
@group(1) @binding(@@@@@@) var ANGLE_texture_i2D : texture_2d<i32>;
const ANGLE_samplerIndex_i2D : u32 = @@@@@@-sampler-index-ANGLE_texture_i2D;
@group(1) @binding(@@@@@@) var ANGLE_texture_u3D : texture_3d<u32>;
const ANGLE_samplerIndex_u3D : u32 = @@@@@@-sampler-index-ANGLE_texture_u3D;
@group(1) @binding(@@@@@@) var ANGLE_texture_iCube : texture_2d_array<i32>;
const ANGLE_samplerIndex_iCube : u32 = @@@@@@-sampler-index-ANGLE_texture_iCube;
@group(1) @binding(@@@@@@) var ANGLE_texture_u2DArray : texture_2d_array<u32>;
const ANGLE_samplerIndex_u2DArray : u32 = @@@@@@-sampler-index-ANGLE_texture_u2DArray;
@group(1) @binding(16) var<uniform> ANGLE_integerSamplerParams : array<vec4<u32>, 8>;
)";
    const std::string &mainString =
        R"(  var _ua : vec4<i32> = (((((((((ANGLE_integerTexture_0(ANGLE_texture_i2D, ANGLE_integerSamplerParams[ANGLE_samplerIndex_i2D], ((ANGLE_defaultUniformBlock)._up).xy)) + (ANGLE_integerTexture_1(ANGLE_texture_i2D, ANGLE_integerSamplerParams[ANGLE_samplerIndex_i2D], ((ANGLE_defaultUniformBlock)._up).xy, (ANGLE_defaultUniformBlock)._ulod))) + (ANGLE_integerTexture_2(ANGLE_texture_i2D, ANGLE_integerSamplerParams[ANGLE_samplerIndex_i2D], (ANGLE_defaultUniformBlock)._up))) + (ANGLE_integerTexture_3(ANGLE_texture_i2D, ANGLE_integerSamplerParams[ANGLE_samplerIndex_i2D], ((ANGLE_defaultUniformBlock)._up).xy, (ANGLE_defaultUniformBlock)._ulod, vec2<i32>(-8i, 7i)))) + (ANGLE_integerTexture_4(ANGLE_texture_iCube, ANGLE_integerSamplerParams[ANGLE_samplerIndex_iCube], ((ANGLE_defaultUniformBlock)._up).xyz))) + (ANGLE_integerTexture_5(ANGLE_texture_iCube, ANGLE_integerSamplerParams[ANGLE_samplerIndex_iCube], ((ANGLE_defaultUniformBlock)._up).xyz, (ANGLE_defaultUniformBlock)._ulod))) + (ANGLE_integerTexture_6(ANGLE_texture_iCube, ANGLE_integerSamplerParams[ANGLE_samplerIndex_iCube], ((ANGLE_defaultUniformBlock)._up).xyz, ((ANGLE_defaultUniformBlock)._up).xyz, ((ANGLE_defaultUniformBlock)._up).zyx))) + (ANGLE_integerTexture_7(ANGLE_texture_ia__1, ANGLE_integerSamplerParams[ANGLE_samplerIndex_ia__1], ((ANGLE_defaultUniformBlock)._up).xy, vec2<i32>(1i, 2i), (ANGLE_defaultUniformBlock)._ulod))) + (textureLoad(ANGLE_texture_i2D, (vec2<i32>(((ANGLE_defaultUniformBlock)._up).xy)), 0i)));
  var _ub : vec4<u32> = ((((ANGLE_integerTexture_8(ANGLE_texture_u3D, ANGLE_integerSamplerParams[ANGLE_samplerIndex_u3D], ((ANGLE_defaultUniformBlock)._up).xyz, vec3<i32>(1i, -2i, 3i))) + (ANGLE_integerTexture_9(ANGLE_texture_u3D, ANGLE_integerSamplerParams[ANGLE_samplerIndex_u3D], (ANGLE_defaultUniformBlock)._up, ((ANGLE_defaultUniformBlock)._up).xyz, ((ANGLE_defaultUniformBlock)._up).zyx, vec3<i32>(3i, 2i, 1i)))) + (ANGLE_integerTexture_10(ANGLE_texture_u2DArray, ANGLE_integerSamplerParams[ANGLE_samplerIndex_u2DArray], ((ANGLE_defaultUniformBlock)._up).xyz, ((ANGLE_defaultUniformBlock)._up).xy, ((ANGLE_defaultUniformBlock)._up).yx))) + (ANGLE_integerTexture_11(ANGLE_texture_u3D, ANGLE_integerSamplerParams[ANGLE_samplerIndex_u3D], (ANGLE_defaultUniformBlock)._up, (ANGLE_defaultUniformBlock)._ulod)));
  (ANGLE_output_global._ucolor) = ((((vec4<f32>(_ua)) + (vec4<f32>(_ub))) + (textureSample(ANGLE_texture_f2D, ANGLE_sampler_f2D, (((ANGLE_defaultUniformBlock)._up).xy).xy))) + (vec4<f32>(vec2<f32>(vec2<i32>(textureDimensions(ANGLE_texture_iCube, 0i))), f32((vec3<i32>(vec2<i32>(textureDimensions(ANGLE_texture_u2DArray, 0i)), i32(textureNumLayers(ANGLE_texture_u2DArray)))).z), 0.0f)));
)";
    const std::string &helpersString =
        R"(fn ANGLE_integerTextureLevel(params : vec4<u32>, lambda : f32, levelCount : u32) -> u32 {
  if ((params.x & 64u) == 0u) {
    return 0u;
  }
  let clampedLambda = clamp(lambda, bitcast<f32>(params.y), bitcast<f32>(params.z));
  return u32(clamp(ceil(clampedLambda + 0.5f) - 1.0f, 0.0f, f32(levelCount - 1u)));
}
fn ANGLE_integerTextureWrap(coord : f32, offset : i32, size : i32, mode : u32) -> i32 {
  let i = i32(floor(coord)) + offset;
  if (mode == 1u) {
    return clamp(i, 0, size - 1);
  }
  if (mode == 2u) {
    let m = ((i % (2 * size)) + 2 * size) % (2 * size) - size;
    return size - 1 - select(-(1 + m), m, m >= 0);
  }
  return ((i % size) + size) % size;
}
fn ANGLE_integerTextureLambda2(dx : vec2<f32>, dy : vec2<f32>) -> f32 {
  return 0.5f * log2(max(max(dot(dx, dx), dot(dy, dy)), 1e-30f));
}
)";
    const std::string &cubeFaceString =
        R"(  let m = dot(ma, r);
  let c = vec2<f32>(dot(sc, r), dot(tc, r));
  var result : ANGLE_CubeFaceCoords;
  result.st = 0.5f * c / m + 0.5f;
  result.layer = layer;
  result.dstdx = 0.5f * (vec2<f32>(dot(sc, drdx), dot(tc, drdx)) * m - c * dot(ma, drdx)) / (m * m);
  result.dstdy = 0.5f * (vec2<f32>(dot(sc, drdy), dot(tc, drdy)) * m - c * dot(ma, drdy)) / (m * m);
  return result;
}
)";
    // texture(), textureLodOffset() of a 2D sampler, texture() of a cube map sampler,
    // textureProjGradOffset() of a 3D sampler and textureGrad() of a 2D array sampler.
    const std::vector<std::string> functionStrings = {
        R"(fn ANGLE_integerTexture_0(t : texture_2d<i32>, params : vec4<u32>, P : vec2<f32>) -> vec4<i32> {
  let coord = P.xy;
  let size0 = vec2<f32>(textureDimensions(t, 0));
  let level = ANGLE_integerTextureLevel(params, ANGLE_integerTextureLambda2(dpdx(coord) * size0, dpdy(coord) * size0), textureNumLevels(t));
  let size = vec2<i32>(textureDimensions(t, level));
  let texel = vec2<i32>(ANGLE_integerTextureWrap(coord.x * f32(size.x), 0, size.x, (params.x >> 0u) & 3u), ANGLE_integerTextureWrap(coord.y * f32(size.y), 0, size.y, (params.x >> 2u) & 3u));
  return textureLoad(t, texel, level);
}
)",
        R"(fn ANGLE_integerTexture_3(t : texture_2d<i32>, params : vec4<u32>, P : vec2<f32>, lod : f32, offset : vec2<i32>) -> vec4<i32> {
  let coord = P.xy;
  let level = ANGLE_integerTextureLevel(params, lod, textureNumLevels(t));
  let size = vec2<i32>(textureDimensions(t, level));
  let texel = vec2<i32>(ANGLE_integerTextureWrap(coord.x * f32(size.x), offset.x, size.x, (params.x >> 0u) & 3u), ANGLE_integerTextureWrap(coord.y * f32(size.y), offset.y, size.y, (params.x >> 2u) & 3u));
  return textureLoad(t, texel, level);
}
)",
        R"(fn ANGLE_integerTexture_4(t : texture_2d_array<i32>, params : vec4<u32>, P : vec3<f32>) -> vec4<i32> {
  let face = ANGLE_cubeFaceCoords(P, dpdx(P), dpdy(P));
  let coord = face.st;
  let size0 = vec2<f32>(textureDimensions(t, 0));
  let level = ANGLE_integerTextureLevel(params, ANGLE_integerTextureLambda2(face.dstdx * size0, face.dstdy * size0), textureNumLevels(t));
  let size = vec2<i32>(textureDimensions(t, level));
  let texel = clamp(vec2<i32>(floor(coord * vec2<f32>(size))), vec2<i32>(0), size - 1);
  return textureLoad(t, texel, face.layer, level);
}
)",
        R"(fn ANGLE_integerTexture_9(t : texture_3d<u32>, params : vec4<u32>, P : vec4<f32>, dPdx : vec3<f32>, dPdy : vec3<f32>, offset : vec3<i32>) -> vec4<u32> {
  let coord = P.xyz / P.w;
  let size0 = vec3<f32>(textureDimensions(t, 0));
  let level = ANGLE_integerTextureLevel(params, ANGLE_integerTextureLambda3(dPdx.xyz * size0, dPdy.xyz * size0), textureNumLevels(t));
  let size = vec3<i32>(textureDimensions(t, level));
  let texel = vec3<i32>(ANGLE_integerTextureWrap(coord.x * f32(size.x), offset.x, size.x, (params.x >> 0u) & 3u), ANGLE_integerTextureWrap(coord.y * f32(size.y), offset.y, size.y, (params.x >> 2u) & 3u), ANGLE_integerTextureWrap(coord.z * f32(size.z), offset.z, size.z, (params.x >> 4u) & 3u));
  return textureLoad(t, texel, level);
}
)",
        R"(fn ANGLE_integerTexture_10(t : texture_2d_array<u32>, params : vec4<u32>, P : vec3<f32>, dPdx : vec2<f32>, dPdy : vec2<f32>) -> vec4<u32> {
  let coord = P.xy;
  let size0 = vec2<f32>(textureDimensions(t, 0));
  let level = ANGLE_integerTextureLevel(params, ANGLE_integerTextureLambda2(dPdx.xy * size0, dPdy.xy * size0), textureNumLevels(t));
  let size = vec2<i32>(textureDimensions(t, level));
  let texel = vec2<i32>(ANGLE_integerTextureWrap(coord.x * f32(size.x), 0, size.x, (params.x >> 0u) & 3u), ANGLE_integerTextureWrap(coord.y * f32(size.y), 0, size.y, (params.x >> 2u) & 3u));
  let layer = u32(clamp(floor(P.z + 0.5f), 0.0f, f32(textureNumLayers(t) - 1u)));
  return textureLoad(t, texel, layer, level);
}
)"};
    compile(shaderString);
    EXPECT_TRUE(foundInCode(declarationsString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(helpersString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(cubeFaceString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    for (const std::string &functionString : functionStrings)
    {
        EXPECT_TRUE(foundInCode(functionString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    }
    EXPECT_FALSE(foundInCode("ANGLE_sampler_i2D")) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the texture functions of the integer samplers with an implicit level of detail in a
// vertex shader select the level base, without derivatives.
TEST_F(WGSLVertexOutputTest, IntegerSamplers)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        uniform highp isampler2D i2D;
        uniform highp usamplerCube uCube;
        in vec4 p;
        flat out ivec4 a;
        flat out uvec4 b;

        void main()
        {
            a = texture(i2D, p.xy) + textureOffset(i2D, p.xy, ivec2(3, -3));
            b = texture(uCube, p.xyz);
            gl_Position = p;
        })";
    const std::vector<std::string> functionStrings = {
        R"(fn ANGLE_integerTexture_0(t : texture_2d<i32>, params : vec4<u32>, P : vec2<f32>) -> vec4<i32> {
  let coord = P.xy;
  let level = 0u;
  let size = vec2<i32>(textureDimensions(t, level));
  let texel = vec2<i32>(ANGLE_integerTextureWrap(coord.x * f32(size.x), 0, size.x, (params.x >> 0u) & 3u), ANGLE_integerTextureWrap(coord.y * f32(size.y), 0, size.y, (params.x >> 2u) & 3u));
  return textureLoad(t, texel, level);
}
)",
        R"(fn ANGLE_integerTexture_2(t : texture_2d_array<u32>, params : vec4<u32>, P : vec3<f32>) -> vec4<u32> {
  let face = ANGLE_cubeFaceCoords(P, vec3<f32>(0.0f), vec3<f32>(0.0f));
  let coord = face.st;
  let level = 0u;
  let size = vec2<i32>(textureDimensions(t, level));
  let texel = clamp(vec2<i32>(floor(coord * vec2<f32>(size))), vec2<i32>(0), size - 1);
  return textureLoad(t, texel, face.layer, level);
}
)",
        R"(  (ANGLE_output_global._ua) = ((ANGLE_integerTexture_0(ANGLE_texture_i2D, ANGLE_integerSamplerParams[ANGLE_samplerIndex_i2D], (ANGLE_input_global._up).xy)) + (ANGLE_integerTexture_1(ANGLE_texture_i2D, ANGLE_integerSamplerParams[ANGLE_samplerIndex_i2D], (ANGLE_input_global._up).xy, vec2<i32>(3i, -3i))));
  (ANGLE_output_global._ub) = (ANGLE_integerTexture_2(ANGLE_texture_uCube, ANGLE_integerSamplerParams[ANGLE_samplerIndex_uCube], (ANGLE_input_global._up).xyz));
)"};
    compile(shaderString);
    for (const std::string &functionString : functionStrings)
    {
        EXPECT_TRUE(foundInCode(functionString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    }
    EXPECT_FALSE(foundInCode("dpdx")) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the user uniform blocks, of named and unnamed instances and arrays of instances, are
// variables of the uniform address space in the bind group of the uniform blocks, with the binding
// marker of the name of the block, and the elements of the arrays variables of their own.
TEST_F(WGSLOutputTest, UniformBlocks)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        layout(std140) uniform Named { vec4 a; float b[2]; mat2 m; } named;
        uniform Unnamed { vec3 c; float d; };
        uniform Element { vec4 e; } elements[2];

        out vec4 color;

        void main()
        {
            color = named.a + vec4(named.b[1], d, named.m[1]) + vec4(c, 1.0) + elements[1].e;
        })";
    const std::string &declarationsString =
        R"(@group(3) @binding(@@@@@@-Element[0]) var<uniform> _uelements__0 : _bElement;
@group(3) @binding(@@@@@@-Element[1]) var<uniform> _uelements__1 : _bElement;
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(declarationsString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode("@group(3) @binding(@@@@@@-Named) var<uniform> _unamed : _bNamed;"))
        << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(
        foundInCode("@group(3) @binding(@@@@@@-Unnamed) var<uniform> "
                    "ANGLE_unnamed_interface_block_0 : _bUnnamed;"))
        << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode("(_uelements__1)._ue")) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the row-major matrices of a uniform block, which WGSL doesn't have, are the transposed
// column-major matrices, which have the same layout, and that the expressions that read them
// transpose them: as a whole, by column, by element, with dynamic indices, in a struct and in an
// array.
TEST_F(WGSLOutputTest, UniformBlockWithRowMajorMatrices)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        struct S { mat3x2 m; };
        layout(std140, row_major) uniform Block
        {
            mat2x3 a;
            layout(column_major) mat2x3 b;
            S s;
            mat4 c[2];
        } block;
        uniform int i;

        out vec4 color;

        vec3 f(mat2x3 m) { return m[1]; }

        void main()
        {
            color = vec4(f(block.a) + block.a[i] + block.b[0], block.a[1][2]);
            color += vec4(block.s.m[i], block.s.m[2][i], 1.0) + block.c[i][1] + block.c[1][i];
        })";
    const std::string &structsString =
        R"(struct sbc2
{
  @align(16) _um : mat2x3<f32>,
};

struct _bBlock
{
  @align(16) _ua : array<ANGLE_wrapped_vec2, 3>,
  _ub : mat2x3<f32>,
  @align(16) _us : sbc2,
  @align(16) _uc : array<mat4x4<f32>, 2>,
};
)";
    const std::string &mainString =
        R"(  (ANGLE_output_global._ucolor) = (vec4<f32>(((_uf(transpose(ANGLE_Convert_Mat3x2((_ublock)._ua)))) + (vec3<f32>((ANGLE_Convert_Mat3x2((_ublock)._ua)[0i])[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 1)], (ANGLE_Convert_Mat3x2((_ublock)._ua)[1i])[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 1)], (ANGLE_Convert_Mat3x2((_ublock)._ua)[2i])[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 1)]))) + (((_ublock)._ub)[0i]), (ANGLE_Convert_Mat3x2((_ublock)._ua)[2i])[1i]));
  (ANGLE_output_global._ucolor) += (((vec4<f32>(vec2<f32>(((((_ublock)._us)._um)[0i])[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 2)], ((((_ublock)._us)._um)[1i])[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 2)]), ((((_ublock)._us)._um)[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 1)])[2i], 1.0f)) + (vec4<f32>(((((_ublock)._uc)[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 1)])[0i])[1i], ((((_ublock)._uc)[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 1)])[1i])[1i], ((((_ublock)._uc)[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 1)])[2i])[1i], ((((_ublock)._uc)[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 1)])[3i])[1i]))) + (vec4<f32>(((((_ublock)._uc)[1i])[0i])[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 3)], ((((_ublock)._uc)[1i])[1i])[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 3)], ((((_ublock)._uc)[1i])[2i])[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 3)], ((((_ublock)._uc)[1i])[3i])[clamp(((ANGLE_defaultUniformBlock)._ui), 0, 3)])));
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(structsString.c_str())) << outputCode(SH_WGSL_OUTPUT);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}

// Test that the subscripts with side effects of the expressions that read row-major matrices are
// evaluated where the expressions are evaluated, here in the condition of a loop and in the right
// operand of &&, and that the subscripts that read row-major matrices are transformed too.
TEST_F(WGSLOutputTest, UniformBlockWithRowMajorMatricesInSubscripts)
{
    const std::string &shaderString =
        R"(#version 300 es
        precision highp float;

        layout(std140, row_major) uniform Block
        {
            mat4 m[2];
            mat4 n[2];
        } block;

        out vec4 color;

        void main()
        {
            color = vec4(0.0);
            for (int x = 0; x == 0 && block.m[x = 1][1][1] == 5.0;)
            {
                color = block.m[int(block.n[1][1][3])][2];
            }
        })";
    const std::string &mainString =
        R"(  for ((_ux) = (0i); ((_ux) == (0i)) && ((sbc3()) == (5.0f)); )
  {
    (ANGLE_output_global._ucolor) = (vec4<f32>(((((_ublock)._um)[clamp((i32(((((_ublock)._un)[1i])[3i])[1i])), 0, 1)])[0i])[2i], ((((_ublock)._um)[clamp((i32(((((_ublock)._un)[1i])[3i])[1i])), 0, 1)])[1i])[2i], ((((_ublock)._um)[clamp((i32(((((_ublock)._un)[1i])[3i])[1i])), 0, 1)])[2i])[2i], ((((_ublock)._um)[clamp((i32(((((_ublock)._un)[1i])[3i])[1i])), 0, 1)])[3i])[2i]));
  }
}

fn sbc3() -> f32
{
  (sbc0) = (ANGLE_assignPriv_0(&_ux, 1i));
  return ((((_ublock)._um)[clamp((sbc0), 0, 1)])[1i])[1i];
}
)";
    compile(shaderString);
    EXPECT_TRUE(foundInCode(mainString.c_str())) << outputCode(SH_WGSL_OUTPUT);
}
