/*
 * Copyright (C) 2017-2023 Apple Inc. All rights reserved.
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

#include "config.h"
#include "InspectorShaderProgram.h"

#include "InspectorCanvas.h"
#include "InspectorObjectIdentifier.h"
#include "JSExecState.h"
#include "ScriptExecutionContext.h"
#include "WebGLProgram.h"
#include "WebGLRenderingContextBase.h"
#include "WebGLSampler.h"
#include "WebGLShader.h"
#include <JavaScriptCore/ConsoleMessage.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/ScriptCallStackFactory.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/text/MakeString.h>

#if ENABLE(WEBGPU)
#include "GPUComputePipeline.h"
#include "GPURenderPipeline.h"
#endif

namespace WebCore {

using namespace Inspector;

#if ENABLE(WEBGL)

Ref<InspectorShaderProgram> InspectorShaderProgram::create(WebGLProgram& program, InspectorCanvas& inspectorCanvas)
{
    return adoptRef(*new InspectorShaderProgram(program, inspectorCanvas));
}

InspectorShaderProgram::InspectorShaderProgram(WebGLProgram& program, InspectorCanvas& inspectorCanvas)
    : m_identifier(makeStringImpl("program:"_s, generateInspectorObjectIdentifierString()))
    , m_canvas(inspectorCanvas)
    , m_program(program)
{
    ASSERT(is<WebGLRenderingContextBase>(inspectorCanvas.canvasContext()));
}

#endif // ENABLE(WEBGL)

#if ENABLE(WEBGPU)

Ref<InspectorShaderProgram> InspectorShaderProgram::create(GPUComputePipeline& pipeline, InspectorCanvas& inspectorCanvas)
{
    return adoptRef(*new InspectorShaderProgram(pipeline, inspectorCanvas));
}

Ref<InspectorShaderProgram> InspectorShaderProgram::create(GPURenderPipeline& pipeline, InspectorCanvas& inspectorCanvas)
{
    return adoptRef(*new InspectorShaderProgram(pipeline, inspectorCanvas));
}

InspectorShaderProgram::InspectorShaderProgram(GPUComputePipeline& pipeline, InspectorCanvas& inspectorCanvas)
    : m_identifier(makeStringImpl("pipeline:"_s, generateInspectorObjectIdentifierString()))
    , m_canvas(inspectorCanvas)
    , m_program(pipeline)
{
    ASSERT(inspectorCanvas.deviceContext());
}

InspectorShaderProgram::InspectorShaderProgram(GPURenderPipeline& pipeline, InspectorCanvas& inspectorCanvas)
    : m_identifier(makeStringImpl("pipeline:"_s, generateInspectorObjectIdentifierString()))
    , m_canvas(inspectorCanvas)
    , m_program(pipeline)
{
    ASSERT(inspectorCanvas.deviceContext());
}

#endif // ENABLE(WEBGPU)

#if ENABLE(WEBGL)

WebGLProgram* InspectorShaderProgram::program() const
{
    auto* program = std::get_if<WeakRef<WebGLProgram>>(&m_program);
    return program ? program->ptr() : nullptr;
}

#endif // ENABLE(WEBGL)

#if ENABLE(WEBGPU)

GPUComputePipeline* InspectorShaderProgram::computePipeline() const
{
    auto* pipeline = std::get_if<WeakRef<GPUComputePipeline>>(&m_program);
    return pipeline ? pipeline->ptr() : nullptr;
}

GPURenderPipeline* InspectorShaderProgram::renderPipeline() const
{
    auto* pipeline = std::get_if<WeakRef<GPURenderPipeline>>(&m_program);
    return pipeline ? pipeline->ptr() : nullptr;
}

#endif // ENABLE(WEBGPU)

#if ENABLE(WEBGL)

NODELETE static RefPtr<WebGLShader> shaderForType(WebGLProgram& program, Inspector::Protocol::Canvas::ShaderType shaderType)
{
    switch (shaderType) {
    case Inspector::Protocol::Canvas::ShaderType::Fragment:
        return program.fragmentShader();

    case Inspector::Protocol::Canvas::ShaderType::Vertex:
        return program.vertexShader();

    // Compute shaders are a WebGPU concept.
    case Inspector::Protocol::Canvas::ShaderType::Compute:
        return nullptr;
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

#endif // ENABLE(WEBGL)

#if ENABLE(WEBGL) || ENABLE(WEBGPU)

String InspectorShaderProgram::requestShaderSource(Inspector::Protocol::Canvas::ShaderType shaderType)
{
    return WTF::switchOn(m_program
#if ENABLE(WEBGL)
        , [&](const WeakRef<WebGLProgram>& weakProgram) {
            Ref program = weakProgram.get();
            RefPtr shader = shaderForType(program.get(), shaderType);
            return shader ? shader->getSource() : nullString();
        }
#endif // ENABLE(WEBGL)
#if ENABLE(WEBGPU)
        , [&](const WeakRef<GPUComputePipeline>& weakPipeline) {
            Ref pipeline = weakPipeline.get();
            return shaderType == Inspector::Protocol::Canvas::ShaderType::Compute ? pipeline->shaderSource() : nullString();
        }
        , [&](const WeakRef<GPURenderPipeline>& weakPipeline) {
            Ref pipeline = weakPipeline.get();
            switch (shaderType) {
            case Inspector::Protocol::Canvas::ShaderType::Vertex:
                return pipeline->vertexShaderSource();
            case Inspector::Protocol::Canvas::ShaderType::Fragment:
                return pipeline->fragmentShaderSource();
            case Inspector::Protocol::Canvas::ShaderType::Compute:
                return nullString();
            }

            ASSERT_NOT_REACHED();
            return nullString();
        }
#endif // ENABLE(WEBGPU)
    );
}

void InspectorShaderProgram::updateShader(Inspector::Protocol::Canvas::ShaderType shaderType, const String& source, CompletionHandler<void(bool)>&& completionHandler)
{
    WTF::switchOn(m_program
#if ENABLE(WEBGL)
        , [&](const WeakRef<WebGLProgram>& weakProgram) {
            Ref program = weakProgram.get();
            RefPtr shader = shaderForType(program.get(), shaderType);
            if (!shader) {
                completionHandler(false);
                return;
            }

            Ref canvas = m_canvas.get();
            RefPtr context = dynamicDowncast<WebGLRenderingContextBase>(canvas->canvasContext());
            if (!context) {
                completionHandler(false);
                return;
            }

            context->shaderSource(*shader, source);
            context->compileShader(*shader);
            auto compileStatus = context->getShaderParameter(*shader, GraphicsContextGL::COMPILE_STATUS);
            if (!std::holds_alternative<bool>(compileStatus)) {
                completionHandler(false);
                return;
            }

            if (std::get<bool>(compileStatus))
                context->linkProgramWithoutInvalidatingAttribLocations(program.get());
            else {
                auto errors = context->getShaderInfoLog(*shader);
                RefPtr scriptContext = canvas->scriptExecutionContext();
                for (auto error : StringView(errors).split('\n')) {
                    auto message = makeString("WebGL: "_s, error);
                    scriptContext->addConsoleMessage(makeUnique<ConsoleMessage>(MessageSource::Rendering, MessageType::Log, MessageLevel::Error, message.releaseImpl()));
                }
            }
            completionHandler(true);
        }
#endif // ENABLE(WEBGL)
#if ENABLE(WEBGPU)
        , [&](const WeakRef<GPUComputePipeline>& weakPipeline) {
            Ref pipeline = weakPipeline.get();
            switch (shaderType) {
            case Inspector::Protocol::Canvas::ShaderType::Vertex:
            case Inspector::Protocol::Canvas::ShaderType::Fragment:
                completionHandler(false);
                return;
            case Inspector::Protocol::Canvas::ShaderType::Compute:
                pipeline->updateShader(source, WTF::move(completionHandler));
                return;
            }

            RELEASE_ASSERT_NOT_REACHED();
        }
        , [&](const WeakRef<GPURenderPipeline>& weakPipeline) {
            Ref pipeline = weakPipeline.get();
            auto didUpdateShader = [protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](bool updated) mutable {
                if (!updated) {
                    completionHandler(false);
                    return;
                }

                protectedThis->invalidateRenderPipelinesForHighlighting();
                if (!protectedThis->m_highlighted) {
                    completionHandler(true);
                    return;
                }

                protectedThis->prepareRenderPipelinesForHighlighting([completionHandler = WTF::move(completionHandler)]() mutable {
                    completionHandler(true);
                });
            };
            switch (shaderType) {
            case Inspector::Protocol::Canvas::ShaderType::Vertex:
                pipeline->updateVertexShader(source, WTF::move(didUpdateShader));
                return;
            case Inspector::Protocol::Canvas::ShaderType::Fragment:
                pipeline->updateFragmentShader(source, WTF::move(didUpdateShader));
                return;
            case Inspector::Protocol::Canvas::ShaderType::Compute:
                didUpdateShader(false);
                return;
            }

            RELEASE_ASSERT_NOT_REACHED();
        }
#endif // ENABLE(WEBGPU)
    );
}

bool InspectorShaderProgram::setDisabled(bool disabled)
{
    return WTF::switchOn(m_program
#if ENABLE(WEBGL)
        , [&](const WeakRef<WebGLProgram>&) {
            m_disabled = disabled;
            return true;
        }
#endif // ENABLE(WEBGL)
#if ENABLE(WEBGPU)
        , [](const WeakRef<GPUComputePipeline>&) { return false; }
        , [&](const WeakRef<GPURenderPipeline>&) {
            m_disabled = disabled;
            return true;
        }
#endif // ENABLE(WEBGPU)
    );
}

bool InspectorShaderProgram::setHighlighted(bool highlighted)
{
    bool supported = WTF::switchOn(m_program
#if ENABLE(WEBGL)
        , [](const WeakRef<WebGLProgram>&) { return true; }
#endif // ENABLE(WEBGL)
#if ENABLE(WEBGPU)
        , [](const WeakRef<GPUComputePipeline>&) { return false; }
        , [](const WeakRef<GPURenderPipeline>& weakPipeline) {
            return !weakPipeline->fragmentShaderSource().isNull();
        }
#endif // ENABLE(WEBGPU)
    );
    if (!supported)
        return false;

    m_highlighted = highlighted;
#if ENABLE(WEBGPU)
    if (!highlighted)
        invalidateRenderPipelinesForHighlighting();
#endif
    return true;
}

#else

String InspectorShaderProgram::requestShaderSource(Inspector::Protocol::Canvas::ShaderType)
{
    return nullString();
}

void InspectorShaderProgram::updateShader(Inspector::Protocol::Canvas::ShaderType, const String&, CompletionHandler<void(bool)>&& completionHandler)
{
    completionHandler(false);
}

bool InspectorShaderProgram::setDisabled(bool)
{
    return false;
}

bool InspectorShaderProgram::setHighlighted(bool)
{
    return false;
}

#endif // ENABLE(WEBGL) || ENABLE(WEBGPU)

#if ENABLE(WEBGPU)

void InspectorShaderProgram::invalidateRenderPipelinesForHighlighting()
{
    ++m_renderPipelineHighlightGeneration;
    m_renderPipelinesForHighlighting.clear();
    m_renderPipelineHighlightRequestGenerations.clear();
}

void InspectorShaderProgram::prepareRenderPipelinesForHighlighting(CompletionHandler<void()>&& completionHandler)
{
    Ref callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));
    for (auto canvasColorAttachmentMask : m_canvasColorAttachmentMasks)
        requestRenderPipelineForHighlighting(canvasColorAttachmentMask, [callbackAggregator = callbackAggregator.copyRef()] { });
}

void InspectorShaderProgram::requestRenderPipelineForHighlighting(unsigned canvasColorAttachmentMask, CompletionHandler<void()>&& completionHandler)
{
    if (!m_highlighted || m_renderPipelinesForHighlighting.contains(canvasColorAttachmentMask) || m_renderPipelineHighlightRequestGenerations.contains(canvasColorAttachmentMask)) {
        completionHandler();
        return;
    }

    RefPtr pipeline = renderPipeline();
    if (!pipeline) {
        completionHandler();
        return;
    }

    auto generation = m_renderPipelineHighlightGeneration;
    m_renderPipelineHighlightRequestGenerations.add(canvasColorAttachmentMask, generation);
    pipeline->createPipelineForInspectorHighlight(canvasColorAttachmentMask, [protectedThis = Ref { *this }, canvasColorAttachmentMask, generation, completionHandler = WTF::move(completionHandler)](RefPtr<WebGPU::RenderPipeline>&& pipeline) mutable {
        auto request = protectedThis->m_renderPipelineHighlightRequestGenerations.find(canvasColorAttachmentMask);
        if (request != protectedThis->m_renderPipelineHighlightRequestGenerations.end() && request->value == generation) {
            protectedThis->m_renderPipelineHighlightRequestGenerations.remove(request);
            if (pipeline && protectedThis->m_highlighted && protectedThis->m_renderPipelineHighlightGeneration == generation)
                protectedThis->m_renderPipelinesForHighlighting.add(canvasColorAttachmentMask, pipeline.releaseNonNull());
        }
        completionHandler();
    });
}

RefPtr<WebGPU::RenderPipeline> InspectorShaderProgram::renderPipelineForHighlighting(unsigned canvasColorAttachmentMask)
{
    if (!canvasColorAttachmentMask)
        return nullptr;

    m_canvasColorAttachmentMasks.add(canvasColorAttachmentMask);
    if (!m_highlighted)
        return nullptr;

    if (auto it = m_renderPipelinesForHighlighting.find(canvasColorAttachmentMask); it != m_renderPipelinesForHighlighting.end())
        return it->value.ptr();

    requestRenderPipelineForHighlighting(canvasColorAttachmentMask, [] { });

    if (auto it = m_renderPipelinesForHighlighting.find(canvasColorAttachmentMask); it != m_renderPipelinesForHighlighting.end())
        return it->value.ptr();
    return nullptr;
}

#endif // ENABLE(WEBGPU)

Ref<Inspector::Protocol::Canvas::ShaderProgram> InspectorShaderProgram::buildObjectForShaderProgram()
{
    auto programType = Inspector::Protocol::Canvas::ProgramType::Render;
    bool sharesVertexFragmentShader = false;
    String name;
#if ENABLE(WEBGL) || ENABLE(WEBGPU)
    WTF::switchOn(m_program
#if ENABLE(WEBGL)
        , [](const WeakRef<WebGLProgram>&) { }
#endif // ENABLE(WEBGL)
#if ENABLE(WEBGPU)
        , [&](const WeakRef<GPUComputePipeline>& weakPipeline) {
            Ref pipeline = weakPipeline.get();

            programType = Inspector::Protocol::Canvas::ProgramType::Compute;

            name = pipeline->label();
        }
        , [&](const WeakRef<GPURenderPipeline>& weakPipeline) {
            Ref pipeline = weakPipeline.get();

            const String& fragmentShaderSource = pipeline->fragmentShaderSource();
            if (fragmentShaderSource.isNull())
                programType = Inspector::Protocol::Canvas::ProgramType::Vertex;
            else
                sharesVertexFragmentShader = pipeline->sharesVertexFragmentShader();

            name = pipeline->label();
        }
#endif // ENABLE(WEBGPU)
    );
#endif // ENABLE(WEBGL) || ENABLE(WEBGPU)
    auto payload = Inspector::Protocol::Canvas::ShaderProgram::create()

        .setProgramId(m_identifier.copyRef())
        .setProgramType(programType)
        .setCanvasId(m_canvas->identifier())
        .release();
    if (sharesVertexFragmentShader)
        payload->setSharesVertexFragmentShader(true);
    if (!name.isEmpty())
        payload->setName(name.impl());
    return payload;
}

} // namespace WebCore
