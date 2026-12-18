//
// Copyright 2002 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "compiler/translator/glsl/OutputESSL.h"

namespace sh
{

TOutputESSL::TOutputESSL(TCompiler *compiler,
                         TInfoSinkBase &objSink,
                         const ShCompileOptions &compileOptions)
    : TOutputGLSLBase(compiler, objSink, compileOptions, false),
      mForceHighp(compileOptions.ignorePrecisionQualifiers)
{}

bool TOutputESSL::writeVariablePrecision(TPrecision precision)
{
    if (precision == EbpUndefined)
        return false;

    // Precision qualifiers cannot simply be dropped from ESSL.  TranslatorESSL makes the default
    // float and int precisions highp, but sampler2D and samplerCube default to lowp, and other
    // opaque types (such as sampler3D and images) have no default precision.  Instead, every
    // precision qualifier is output as highp.
    if (mForceHighp)
    {
        precision = EbpHigh;
    }

    TInfoSinkBase &out = objSink();
    out << getPrecisionString(precision);
    return true;
}

ImmutableString TOutputESSL::translateTextureFunction(const ImmutableString &name,
                                                      const ShCompileOptions &option)
{
    return name;
}

}  // namespace sh
