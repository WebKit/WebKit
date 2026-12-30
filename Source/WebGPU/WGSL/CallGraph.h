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

#pragma once

#include "ASTForward.h"
#include "ASTFunction.h"
#include "ASTVariable.h"
#include "Types.h"
#include "WGSLEnums.h"
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WGSL {

class ShaderModule;
struct PipelineLayout;
struct PrepareResult;

class CallGraph {
    friend class CallGraphBuilder;
    friend class ShaderModule;

public:
    struct Global {
        struct Resource {
            unsigned group;
            unsigned binding;

            friend bool operator==(const Resource&, const Resource&) = default;
        };

        std::optional<Resource> resource;
        AST::Variable* declaration;
    };

    // A texture and a sampler are used together when both are passed to the same sampling
    // builtin. Which pairs a stage uses decides whether a pipeline layout is legal for it: a
    // filtering sampler may only be paired with a filterable texture.
    struct TextureSamplerPair {
        Global::Resource texture;
        Global::Resource sampler;

        friend bool operator==(const TextureSamplerPair&, const TextureSamplerPair&) = default;
    };

    struct Callee {
        AST::Function* target;
        Vector<std::tuple<AST::Function*, AST::CallExpression*>> callSites;
        HashSet<const Global*> usedGlobals { };
        Vector<TextureSamplerPair> textureSamplerPairs { };
    };

    struct EntryPoint {
        AST::Function& function;
        ShaderStage stage;
        RefPtr<StringImpl> originalName;
        HashSet<const Global*> usedGlobals { };
        Vector<TextureSamplerPair> textureSamplerPairs { };
        bool usesWorkgroupIndex { false };
        bool usesGlobalInvocationIndex { false };
    };

    Vector<EntryPoint>& entrypoints() LIFETIME_BOUND { return m_entrypoints; }
    const Vector<EntryPoint>& entrypoints() const LIFETIME_BOUND { return m_entrypoints; }
    const Vector<Callee>& callees(AST::Function& function) const LIFETIME_BOUND { return m_calleeMap.find(&function)->value; }

    const Global* addGlobal(Global&& global) const
    {
        m_globals.append(std::unique_ptr<Global>(new Global(WTF::move(global))));
        return m_globals.last().get();
    }

private:
    CallGraph() { }

    mutable Vector<std::unique_ptr<Global>> m_globals;
    Vector<EntryPoint> m_entrypoints;
    HashMap<RefPtr<StringImpl>, AST::Function*> m_functionsByName;
    HashMap<AST::Function*, Vector<Callee>> m_calleeMap;
};

void buildCallGraph(ShaderModule&);

} // namespace WGSL
