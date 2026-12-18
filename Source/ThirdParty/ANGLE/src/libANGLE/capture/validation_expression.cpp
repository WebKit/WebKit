//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// validation_expression.cpp:
//   Evaluates frame-capture validation checkpoint expressions (ANGLE_CAPTURE_VALIDATION_EXPR)
//   using ANGLE's built-in preprocessor constant-expression parser.
//

#include "libANGLE/capture/validation_expression.h"

#include "GLSLANG/ShaderLang.h"
#include "common/angleutils.h"
#include "common/debug.h"
#include "common/mathutil.h"
#include "compiler/preprocessor/DiagnosticsBase.h"
#include "compiler/preprocessor/ExpressionParser.h"
#include "compiler/preprocessor/Macro.h"
#include "compiler/preprocessor/MacroExpander.h"
#include "compiler/preprocessor/Preprocessor.h"
#include "compiler/preprocessor/Token.h"
#include "compiler/preprocessor/Tokenizer.h"

namespace angle
{
namespace
{

class ValidationExpressionDiagnostics final : public pp::Diagnostics, angle::NonCopyable
{
  public:
    bool hasError() const { return mHasError; }

  protected:
    void print(ID id, const pp::SourceLocation &, const std::string &text) override
    {
        mHasError = true;
        WARN() << "Validation expression error: " << message(id)
               << (text.empty() ? "" : ": " + text);
    }

  private:
    bool mHasError = false;
};

}  // namespace

bool EvaluateValidationExpression(const std::string &expression,
                                  uint32_t frameIndex,
                                  size_t callCount)
{
    ValidationExpressionDiagnostics diagnostics;
    pp::Tokenizer tokenizer(&diagnostics);

    const char *exprStr = expression.c_str();
    if (!tokenizer.init(1, &exprStr, nullptr))
    {
        return false;
    }

    pp::MacroSet macroSet;
    pp::PredefineMacro(&macroSet, "frame", gl::clampCast<int>(frameIndex));
    pp::PredefineMacro(&macroSet, "call", gl::clampCast<int>(callCount));

    const pp::PreprocessorSettings settings(SH_GLES3_SPEC,
                                            pp::WebGLExtensionDisableBehavior::Standard);
    pp::MacroExpander macroExpander(&tokenizer, &macroSet, &diagnostics, settings,
                                    /*parseDefined=*/false);

    pp::ExpressionParser expressionParser(&macroExpander, &diagnostics);
    pp::ExpressionParser::ErrorSettings errorSettings;
    errorSettings.integerLiteralsMustFit32BitSignedRange = true;
    errorSettings.unexpectedIdentifier                   = pp::Diagnostics::PP_UNEXPECTED_TOKEN;

    pp::Token token;
    int result = 0;
    bool valid = true;
    const bool parsed =
        expressionParser.parse(&token, &result, /*parsePresetToken=*/false, errorSettings, &valid);

    if (!parsed || !valid || diagnostics.hasError() || token.type != pp::Token::LAST)
    {
        if (!diagnostics.hasError() && token.type != pp::Token::LAST)
        {
            WARN() << "Validation expression error: unexpected token: " << token.text;
        }
        return false;
    }

    return result > 0;
}

}  // namespace angle
