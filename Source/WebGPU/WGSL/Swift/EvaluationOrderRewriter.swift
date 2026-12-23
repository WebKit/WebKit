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

final class EvaluationOrderRewriter {
    private let shaderModule: SwiftWGSLShaderModule
    private var userFunctions: Set<ExactString>? = nil
    private var hoisted: [ASTStatement] = []
    private var hoistCount: UInt32 = 0

    init(shaderModule: SwiftWGSLShaderModule) {
        self.shaderModule = shaderModule
    }

    static func rewrite(_ shaderModule: SwiftWGSLShaderModule) {
        EvaluationOrderRewriter(shaderModule: shaderModule).run()
    }

    private func ensureUserFunctions() -> Set<ExactString> {
        if let existing = userFunctions {
            return existing
        }
        var set: Set<ExactString> = []
        for decl in shaderModule.declarations {
            if case .function(let fn) = decl {
                set.insert(fn.name.exact)
            }
        }
        userFunctions = set
        return set
    }

    private func run() {
        for decl in shaderModule.declarations {
            if case .function(let fn) = decl, !fn.body.statements.isEmpty {
                rewriteStatements(&fn.body.statements)
            }
        }
    }

    private func rewriteStatements(_ statements: inout [ASTStatement]) {
        var insertions: [(index: Int, stmts: [ASTStatement])] = []

        for index in 0..<statements.count {
            hoistAssignmentTarget(statements[index])
            if !hoisted.isEmpty {
                insertions.append((index: index, stmts: hoisted))
                hoisted = []
            }
            visitChildren(statements[index])
        }

        for insertion in insertions.reversed() {
            statements.insert(contentsOf: insertion.stmts, at: insertion.index)
        }
    }

    private func visitChildren(_ stmt: ASTStatement) {
        switch stmt.kind {
        case .compound(let data):
            rewriteStatements(&data.statements)
        case .for(let data):
            rewriteStatements(&data.body.statements)
        case .if(_, let trueBody, let falseBody, _):
            rewriteStatements(&trueBody.statements)
            if let falseBody {
                visitChildren(falseBody)
            }
        case .loop(let data):
            rewriteStatements(&data.body)
            if let cont = data.continuing {
                rewriteStatements(&cont.body)
            }
        case .switch(let data):
            for clause in data.clauses {
                rewriteStatements(&clause.body.statements)
            }
            rewriteStatements(&data.defaultClause.body.statements)
        case .while(_, _, let body):
            rewriteStatements(&body.statements)
        default:
            break
        }
    }

    private func hoistAssignmentTarget(_ stmt: ASTStatement) {
        switch stmt.kind {
        case .assignment(let lhs, _):
            hoistIndices(lhs)
        case .compoundAssignment(let lhs, _, _):
            hoistIndices(lhs)
        case .variable(let v):
            if let initExpr = v.initializer, let t = initExpr.inferredType, case .pointer = t.kind {
                hoistIndices(initExpr)
            }
        default:
            break
        }
    }

    private func hoistIndices(_ expr: ASTExpression) {
        switch expr.kind {
        case .identity(let inner):
            hoistIndices(inner)
        case .unary(let inner, _):
            hoistIndices(inner)
        case .pointerDereference(let target):
            hoistIndices(target)
        case .fieldAccess(let base, _, _):
            hoistIndices(base)
        case .indexAccess(let base, let index):
            hoistIndices(base)
            if mayHaveSideEffects(index) {
                hoistIndex(expr, base: base, index: index)
            }
        case .call(let callData):
            if callData.isBufferViewCall {
                hoistIndices(callData.arguments[0])
                hoistBufferViewCall(callData)
            }
        default:
            break
        }
    }

    private func hoistBufferViewCall(_ callData: ASTCallExpressionData) {
        for i in 1..<callData.arguments.count {
            let arg = callData.arguments[i]
            if mayHaveSideEffects(arg) {
                let name = "__evalOrder\(hoistCount)"
                hoistCount += 1
                let variable = ASTVariable(
                    span: .empty,
                    flavor: .let,
                    name: ASTIdentifier(name),
                    initializer: arg
                )
                hoisted.append(ASTStatement(span: .empty, kind: .variable(variable)))
                let identExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(name)))
                identExpr.inferredType = arg.inferredType
                callData.arguments[i] = identExpr
            }
        }
    }

    private func hoistIndex(_ access: ASTExpression, base: ASTExpression, index: ASTExpression) {
        let name = "__evalOrder\(hoistCount)"
        hoistCount += 1
        let variable = ASTVariable(
            span: .empty,
            flavor: .let,
            name: ASTIdentifier(name),
            initializer: index
        )
        hoisted.append(ASTStatement(span: .empty, kind: .variable(variable)))
        let identExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(name)))
        identExpr.inferredType = index.inferredType
        access.kind = .indexAccess(base: base, index: identExpr)
        access.evaluation = nil
        access.constantValue = nil
    }

    private func mayHaveSideEffects(_ expr: ASTExpression) -> Bool {
        if expr.constantValue != nil { return false }
        guard let t = expr.inferredType else { return false }
        switch t.kind {
        case .reference, .pointer: return false
        default: break
        }
        return containsSideEffectingCall(expr)
    }

    private func containsSideEffectingCall(_ expr: ASTExpression) -> Bool {
        switch expr.kind {
        case .call(let data):
            if !data.isConstructor, case .identifier(let ident) = data.target.kind {
                if ensureUserFunctions().contains(ident.exact) || ident.id.hasPrefix("atomic") {
                    return true
                }
            }
            if containsSideEffectingCall(data.target) { return true }
            return data.arguments.contains { containsSideEffectingCall($0) }
        case .binary(let l, let r, _):
            return containsSideEffectingCall(l) || containsSideEffectingCall(r)
        case .unary(let e, _):
            return containsSideEffectingCall(e)
        case .fieldAccess(let base, _, _):
            return containsSideEffectingCall(base)
        case .indexAccess(let base, let idx):
            return containsSideEffectingCall(base) || containsSideEffectingCall(idx)
        case .pointerDereference(let target):
            return containsSideEffectingCall(target)
        case .identity(let e):
            return containsSideEffectingCall(e)
        default:
            return false
        }
    }
}
