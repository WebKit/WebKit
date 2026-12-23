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

final class PointerRewriter {
    private let shaderModule: SwiftWGSLShaderModule
    private var scopes: [[String: ASTExpression?]] = [[:]]

    init(shaderModule: SwiftWGSLShaderModule) {
        self.shaderModule = shaderModule
    }

    static func rewrite(_ shaderModule: SwiftWGSLShaderModule) {
        if !shaderModule.needsPointerRewrite {
            return
        }
        PointerRewriter(shaderModule: shaderModule).run()
    }

    private func withScope(_ body: () -> Void) {
        scopes.append([:])
        defer { scopes.removeLast() }
        body()
    }

    private func introduce(_ name: String, _ expr: ASTExpression?) {
        scopes[scopes.count - 1].updateValue(expr, forKey: name)
    }

    private func lookup(_ name: String) -> ASTExpression? {
        for i in stride(from: scopes.count - 1, through: 0, by: -1) {
            if let entry = scopes[i][name] {
                return entry
            }
        }
        return nil
    }

    @inline(__always)
    private static func unwrapIdentity(_ expr: ASTExpression) -> ASTExpression {
        var current = expr
        while case .identity(let inner) = current.kind {
            current = inner
        }
        return current
    }

    private func run() {
        for decl in shaderModule.declarations {
            if case .function(let fn) = decl {
                withScope {
                    for param in fn.parameters {
                        introduce(param.name.id, nil)
                    }
                    rewriteStatements(&fn.body.statements)
                }
            }
        }
    }

    private func rewriteStatementsInCurrentScope(_ statements: inout [ASTStatement]) {
        var indicesToDelete: [Int] = []
        for i in 0..<statements.count where visitStatement(statements[i]) {
            indicesToDelete.append(i)
        }
        for idx in indicesToDelete.reversed() {
            statements.remove(at: idx)
        }
    }

    private func rewriteStatements(_ statements: inout [ASTStatement]) {
        withScope {
            rewriteStatementsInCurrentScope(&statements)
        }
    }

    private static func involvesBuffer(_ initialExpr: ASTExpression) -> Bool {
        let expr = unwrapIdentity(initialExpr)
        if let t = expr.inferredType {
            switch t.kind {
            case .buffer: return true
            case .reference(_, _, let elem, _):
                if case .buffer = elem.kind { return true }
            case .pointer(_, _, let elem):
                if case .buffer = elem.kind { return true }
            default:
                break
            }
        }
        switch expr.kind {
        case .identity(let e): return involvesBuffer(e)
        case .unary(let e, _): return involvesBuffer(e)
        case .pointerDereference(let t): return involvesBuffer(t)
        case .fieldAccess(let base, _, _): return involvesBuffer(base)
        case .indexAccess(let base, let idx): return involvesBuffer(base) || involvesBuffer(idx)
        case .call(let data):
            if data.isBufferViewCall { return true }
            return data.arguments.contains { involvesBuffer($0) }
        default:
            return false
        }
    }

    @discardableResult
    private func visitStatement(_ stmt: ASTStatement) -> Bool {
        switch stmt.kind {
        case .assignment(let l, let r):
            visitExpression(l)
            visitExpression(r)
        case .break, .continue, .discard:
            break
        case .call(let expr):
            visitExpression(expr)
        case .compoundAssignment(let l, let r, _):
            visitExpression(l)
            visitExpression(r)
        case .compound(let data):
            rewriteStatements(&data.statements)
        case .constAssert(let ca):
            visitExpression(ca.test)
        case .decrementIncrement(let expr, _):
            visitExpression(expr)
        case .for(let data):
            withScope {
                if let i = data.initializer, visitStatement(i) {
                    data.initializer = nil
                }
                if let t = data.test { visitExpression(t) }
                if let u = data.update, visitStatement(u) {
                    data.update = nil
                }
                rewriteStatements(&data.body.statements)
            }
        case .if(let test, let trueBody, let falseBody, _):
            visitExpression(test)
            rewriteStatements(&trueBody.statements)
            if let falseBody { _ = visitStatement(falseBody) }
        case .loop(let data):
            withScope {
                rewriteStatementsInCurrentScope(&data.body)
                if let cont = data.continuing {
                    withScope {
                        rewriteStatementsInCurrentScope(&cont.body)
                        if let bif = cont.breakIf { visitExpression(bif) }
                    }
                }
            }
        case .phonyAssignment(let rhs):
            visitExpression(rhs)
            if let t = rhs.inferredType, case .pointer = t.kind, !Self.involvesBuffer(rhs) {
                return true
            }
        case .return(let expr):
            if let expr { visitExpression(expr) }
        case .switch(let data):
            visitExpression(data.value)
            for clause in data.clauses {
                for sel in clause.selectors { visitExpression(sel) }
                rewriteStatements(&clause.body.statements)
            }
            for sel in data.defaultClause.selectors { visitExpression(sel) }
            rewriteStatements(&data.defaultClause.body.statements)
        case .variable(let v):
            if let initExpr = v.initializer {
                visitExpression(initExpr)
                guard let initType = initExpr.inferredType else {
                    introduce(v.name.id, nil)
                    return false
                }
                let isPointer: Bool = if case .pointer = initType.kind { true } else { false }
                let isHandle = initType.isTexture || initType.isSampler
                if !isPointer && !isHandle {
                    introduce(v.name.id, nil)
                    return false
                }
                introduce(v.name.id, Self.unwrapIdentity(initExpr))
                if isHandle || Self.involvesBuffer(initExpr) {
                    stmt.kind = .phonyAssignment(rhs: initExpr)
                    return false
                }
                return true
            } else {
                introduce(v.name.id, nil)
            }
        case .while(_, let test, let body):
            visitExpression(test)
            rewriteStatements(&body.statements)
        }
        return false
    }

    private func visitExpression(_ expr: ASTExpression) {
        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal:
            break
        case .identifier(let ident):
            if let replacement = lookup(ident.id) {
                expr.kind = .identity(Self.unwrapIdentity(replacement))
                expr.isIdentifier = false
            }
        case .binary(let l, let r, _):
            visitExpression(l)
            visitExpression(r)
        case .unary(let inner, let op):
            visitExpression(inner)
            if op == .dereference {
                let nested = Self.unwrapIdentity(inner)
                if case .unary(let addrInner, .addressOf) = nested.kind {
                    expr.kind = .identity(Self.unwrapIdentity(addrInner))
                }
            }
        case .call(let data):
            visitExpression(data.target)
            for arg in data.arguments { visitExpression(arg) }
        case .fieldAccess(let base, _, _):
            visitExpression(base)
        case .indexAccess(let base, let idx):
            visitExpression(base)
            visitExpression(idx)
        case .pointerDereference(let target):
            visitExpression(target)
        case .identity(let e):
            let inner = Self.unwrapIdentity(e)
            visitExpression(inner)
            let unwrapped = Self.unwrapIdentity(inner)
            if unwrapped !== e {
                expr.kind = .identity(unwrapped)
            }
        case .arrayType(let elem, let cnt):
            if let elem { visitExpression(elem) }
            if let cnt { visitExpression(cnt) }
        case .elaboratedType(_, let args):
            for arg in args { visitExpression(arg) }
        case .referenceType(let e):
            visitExpression(e)
        }
    }
}
