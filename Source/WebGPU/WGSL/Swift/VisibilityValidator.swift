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

final class VisibilityValidator {
    private let shaderModule: SwiftWGSLShaderModule
    private var stage: ShaderStage = .vertex

    init(shaderModule: SwiftWGSLShaderModule) {
        self.shaderModule = shaderModule
    }

    static func validate(_ shaderModule: SwiftWGSLShaderModule) -> FailedCheck? {
        if !shaderModule.hasDiscardStatement && !shaderModule.hasRestrictedVisibilityCall {
            return nil
        }
        let validator = VisibilityValidator(shaderModule: shaderModule)
        do {
            for ep in shaderModule.callGraph.entrypoints {
                validator.stage = ep.stage
                var visited: Set<ObjectIdentifier> = []
                try validator.visitFunction(ep.function, visited: &visited)
            }
            return nil
        } catch let error as CompilationMessage {
            return FailedCheck(error: error)
        } catch {
            return FailedCheck(error: CompilationMessage(String(describing: error), .empty))
        }
    }

    private func visitFunction(_ fn: ASTFunction, visited: inout Set<ObjectIdentifier>) throws {
        if !visited.insert(ObjectIdentifier(fn)).inserted { return }
        for stmt in fn.body.statements {
            try visitStatement(stmt)
        }
        for callee in shaderModule.callGraph.callees(for: fn) {
            try visitFunction(callee.target, visited: &visited)
        }
    }

    private func visitStatement(_ stmt: ASTStatement) throws {
        switch stmt.kind {
        case .discard:
            if stage != .fragment {
                throw CompilationMessage("discard statement cannot be used by \(stage.name) pipeline stage", stmt.span)
            }
        case .assignment(let l, let r):
            try visitExpression(l)
            try visitExpression(r)
        case .break, .continue:
            break
        case .call(let expr):
            try visitExpression(expr)
        case .compoundAssignment(let l, let r, _):
            try visitExpression(l)
            try visitExpression(r)
        case .compound(let data):
            for s in data.statements { try visitStatement(s) }
        case .constAssert(let ca):
            try visitExpression(ca.test)
        case .decrementIncrement(let expr, _):
            try visitExpression(expr)
        case .for(let data):
            if let i = data.initializer { try visitStatement(i) }
            if let t = data.test { try visitExpression(t) }
            if let u = data.update { try visitStatement(u) }
            for s in data.body.statements { try visitStatement(s) }
        case .if(let test, let trueBody, let falseBody, _):
            try visitExpression(test)
            for s in trueBody.statements { try visitStatement(s) }
            if let falseBody { try visitStatement(falseBody) }
        case .loop(let data):
            for s in data.body { try visitStatement(s) }
            if let cont = data.continuing {
                for s in cont.body { try visitStatement(s) }
                if let bif = cont.breakIf { try visitExpression(bif) }
            }
        case .phonyAssignment(let rhs):
            try visitExpression(rhs)
        case .return(let expr):
            if let expr { try visitExpression(expr) }
        case .switch(let data):
            try visitExpression(data.value)
            for clause in data.clauses {
                for sel in clause.selectors { try visitExpression(sel) }
                for s in clause.body.statements { try visitStatement(s) }
            }
            for sel in data.defaultClause.selectors { try visitExpression(sel) }
            for s in data.defaultClause.body.statements { try visitStatement(s) }
        case .variable(let v):
            if let initExpr = v.initializer { try visitExpression(initExpr) }
        case .while(_, let test, let body):
            try visitExpression(test)
            for s in body.statements { try visitStatement(s) }
        }
    }

    private func visitExpression(_ expr: ASTExpression) throws {
        if expr.isLiteral || expr.isIdentifier || shaderModule.isPureConstant(expr) { return }
        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal, .identifier:
            break
        case .binary(let l, let r, _):
            try visitExpression(l)
            try visitExpression(r)
        case .unary(let e, _):
            try visitExpression(e)
        case .call(let data):
            try visitExpression(data.target)
            for arg in data.arguments { try visitExpression(arg) }
            if !data.visibility.contains(stage) {
                throw CompilationMessage("built-in cannot be used by \(stage.name) pipeline stage", expr.span)
            }
        case .fieldAccess(let base, _, _):
            try visitExpression(base)
        case .indexAccess(let base, let idx):
            try visitExpression(base)
            try visitExpression(idx)
        case .pointerDereference(let target):
            try visitExpression(target)
        case .identity(let e):
            try visitExpression(e)
        case .arrayType(let elem, let cnt):
            if let elem { try visitExpression(elem) }
            if let cnt { try visitExpression(cnt) }
        case .elaboratedType(_, let args):
            for arg in args { try visitExpression(arg) }
        case .referenceType(let e):
            try visitExpression(e)
        }
    }
}
