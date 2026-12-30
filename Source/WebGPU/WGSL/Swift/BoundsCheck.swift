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

final class BoundsCheckPass {
    private let shaderModule: SwiftWGSLShaderModule
    private var visited: Set<ObjectIdentifier> = []

    init(shaderModule: SwiftWGSLShaderModule) {
        self.shaderModule = shaderModule
    }

    static func run(_ shaderModule: SwiftWGSLShaderModule) {
        BoundsCheckPass(shaderModule: shaderModule).visitModule()
    }

    private static func makeU32Constant(_ size: UInt32, in module: SwiftWGSLShaderModule) -> ASTExpression {
        let lit = ASTExpression(span: .empty, kind: .unsigned32Literal(size))
        lit.inferredType = module.types.u32Type
        lit.setConstantValue(.u32(size))
        return lit
    }

    private static func replaceIndexAccess(
        _ access: ASTExpression,
        withClampedSize size: ASTExpression,
        in module: SwiftWGSLShaderModule
    ) {
        guard case .indexAccess(let base, var index) = access.kind else { preconditionFailure() }
        let u32Type = module.types.u32Type

        if index.inferredType !== u32Type {
            let u32Target = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("u32")))
            u32Target.inferredType = u32Type
            let callData = ASTCallExpressionData(target: u32Target, arguments: [index])
            callData.isConstructor = true
            let u32Call = ASTExpression(span: .empty, kind: .call(callData))
            u32Call.inferredType = u32Type
            index = u32Call
        }

        let minTarget = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("__wgslMin")))
        minTarget.inferredType = u32Type

        let one = makeU32Constant(1, in: module)
        let upperBound = ASTExpression(span: .empty, kind: .binary(lhs: size, rhs: one, op: .subtract))
        upperBound.inferredType = u32Type

        let minCallData = ASTCallExpressionData(target: minTarget, arguments: [index, upperBound])
        let minCall = ASTExpression(span: .empty, kind: .call(minCallData))
        minCall.inferredType = u32Type

        access.kind = .indexAccess(base: base, index: minCall)
        access.evaluation = nil
        access.constantValue = nil
        module.usesMin = true
    }

    private func visitAttributes(_ attrs: [ASTAttribute]) {
        for attr in attrs {
            switch attr.kind {
            case .align(let e), .binding(let e), .blendSrc(let e), .group(let e), .id(let e), .location(let e), .size(let e):
                visitExpression(e)
            case .workgroupSize(let x, let y, let z):
                visitExpression(x)
                if let y { visitExpression(y) }
                if let z { visitExpression(z) }
            case .builtin, .const, .diagnostic, .interpolate, .invariant, .mustUse, .stage:
                break
            }
        }
    }

    private func visitModule() {
        for decl in shaderModule.declarations {
            switch decl {
            case .function(let fn):
                visitAttributes(fn.attributes)
                for param in fn.parameters {
                    visitAttributes(param.attributes)
                    visitExpression(param.typeName)
                }
                visitAttributes(fn.returnAttributes)
                if let ret = fn.returnType { visitExpression(ret) }
                visitCompound(fn.body)
            case .variable(let v):
                visitVariable(v)
            case .typeAlias(let ta):
                visitExpression(ta.type)
            case .structure, .constAssert:
                break
            }
        }
    }

    private func visitVariable(_ v: ASTVariable) {
        if v.flavor == .override { return }
        visitAttributes(v.attributes)
        if let typeName = v.typeName {
            visitExpression(typeName)
        }
        if let initExpr = v.initializer {
            visitExpression(initExpr)
        }
    }

    private func visitCompound(_ data: ASTCompoundStatementData) {
        for stmt in data.statements {
            visitStatement(stmt)
        }
    }

    private func visitStatement(_ stmt: ASTStatement) {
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
            visitCompound(data)
        case .constAssert(let ca):
            visitExpression(ca.test)
        case .decrementIncrement(let expr, _):
            visitExpression(expr)
        case .for(let data):
            if let i = data.initializer { visitStatement(i) }
            if let t = data.test { visitExpression(t) }
            if let u = data.update { visitStatement(u) }
            visitCompound(data.body)
        case .if(let test, let trueBody, let falseBody, _):
            visitExpression(test)
            visitCompound(trueBody)
            if let falseBody { visitStatement(falseBody) }
        case .loop(let data):
            for s in data.body { visitStatement(s) }
            if let cont = data.continuing {
                for s in cont.body { visitStatement(s) }
                if let bif = cont.breakIf { visitExpression(bif) }
            }
        case .phonyAssignment(let rhs):
            visitExpression(rhs)
        case .return(let expr):
            if let expr { visitExpression(expr) }
        case .switch(let data):
            visitExpression(data.value)
            for clause in data.clauses {
                for sel in clause.selectors { visitExpression(sel) }
                visitCompound(clause.body)
            }
            for sel in data.defaultClause.selectors { visitExpression(sel) }
            visitCompound(data.defaultClause.body)
        case .variable(let v):
            visitVariable(v)
        case .while(_, let test, let body):
            visitExpression(test)
            visitCompound(body)
        }
    }

    private func visitExpression(_ expr: ASTExpression) {
        if expr.isLiteral || expr.isIdentifier || shaderModule.isPureConstant(expr) { return }
        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal, .identifier:
            break
        case .arrayType(let elem, let cnt):
            if let elem { visitExpression(elem) }
            if let cnt { visitExpression(cnt) }
        case .elaboratedType(_, let args):
            for arg in args { visitExpression(arg) }
        case .referenceType(let e):
            visitExpression(e)
        case .binary(let l, let r, _):
            visitExpression(l)
            visitExpression(r)
        case .unary(let e, _):
            visitExpression(e)
        case .call(let data):
            visitExpression(data.target)
            for arg in data.arguments { visitExpression(arg) }
        case .fieldAccess(let base, _, _):
            visitExpression(base)
        case .pointerDereference(let target):
            visitExpression(target)
        case .identity(var e):
            while case .identity(let inner) = e.kind {
                e = inner
            }
            visitExpression(e)
        case .indexAccess(let base, let index):
            if expr.constantValue != nil { return }
            if !visited.insert(ObjectIdentifier(expr)).inserted { return }

            visitExpression(base)
            visitExpression(index)

            guard var baseType = base.inferredType else { return }
            if case .reference(_, _, let elem, _) = baseType.kind { baseType = elem }
            if case .pointer(_, _, let elem) = baseType.kind { baseType = elem }

            let accessSpan = expr.span

            func addFixedBoundsValidation(_ indexExpr: ASTExpression, size: UInt32) {
                shaderModule.overrideValidations.append { module, constantValues in
                    if let idx = evaluateExpression(module, indexExpr, overrideValues: constantValues) {
                        let v = idx.integerValue
                        if v < 0 || v >= Int64(size) {
                            return CompilationMessage("index \(v) out of bounds[0..\(size - 1)]", accessSpan)
                        }
                    }
                    return nil
                }
            }

            if case .vector(_, let size) = baseType.kind {
                addFixedBoundsValidation(index, size: UInt32(size))
                Self.replaceIndexAccess(expr, withClampedSize: Self.makeU32Constant(UInt32(size), in: shaderModule), in: shaderModule)
                return
            }

            if case .matrix(_, let cols, _) = baseType.kind {
                addFixedBoundsValidation(index, size: UInt32(cols))
                Self.replaceIndexAccess(expr, withClampedSize: Self.makeU32Constant(UInt32(cols), in: shaderModule), in: shaderModule)
                return
            }

            guard case .array(_, let arraySize) = baseType.kind else { preconditionFailure() }
            var sizeConstant: UInt32? = nil
            var sizeExpression: ASTExpression? = nil

            switch arraySize {
            case .constant(let n):
                sizeConstant = n
            case .override(let szExpr):
                sizeExpression = szExpr
            case .runtime:
                let target = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("arrayLength")))
                target.inferredType = shaderModule.types.u32Type

                var argument = base
                if let bt = base.inferredType, case .reference(let space, let acc, let elem, _) = bt.kind {
                    let addrOf = ASTExpression(span: .empty, kind: .unary(expr: base, op: .addressOf))
                    addrOf.inferredType = shaderModule.types.pointerType(addressSpace: space, element: elem, accessMode: acc)
                    argument = addrOf
                }
                let callData = ASTCallExpressionData(target: target, arguments: [argument])
                let call = ASTExpression(span: .empty, kind: .call(callData))
                call.inferredType = shaderModule.types.u32Type
                Self.replaceIndexAccess(expr, withClampedSize: call, in: shaderModule)
            }

            shaderModule.hasMutatingBoundsCheckOverride = true
            shaderModule.overrideValidations.append { module, constantValues in
                let idxVal = evaluateExpression(module, index, overrideValues: constantValues)
                var size: Int64? = nil
                if let sc = sizeConstant {
                    size = Int64(sc)
                } else if let se = sizeExpression, let ev = evaluateExpression(module, se, overrideValues: constantValues) {
                    size = ev.integerValue
                }

                if let size, size < 1 {
                    return CompilationMessage("array count must be greater than 0", accessSpan)
                }

                if let idxVal {
                    let v = idxVal.integerValue
                    if v < 0 || (size.map { v >= $0 } ?? false) {
                        let bounds = size.map { " [0..\($0 - 1)]" } ?? ""
                        return CompilationMessage("index \(v) out of bounds\(bounds)", accessSpan)
                    }
                }

                if let szExpr = sizeExpression ?? sizeConstant.map({ Self.makeU32Constant($0, in: module) }),
                    idxVal == nil || size == nil
                {
                    var updated = expr
                    while case .identity(let inner) = updated.kind {
                        updated = inner
                    }
                    if case .indexAccess = updated.kind {
                        Self.replaceIndexAccess(updated, withClampedSize: szExpr, in: module)
                        return nil
                    }
                    guard case .call(let callData) = updated.kind, callData.arguments.count == 1 else {
                        preconditionFailure("Expected wrapped IndexAccessExpression in BoundsCheck override validation")
                    }
                    var innerArg = callData.arguments[0]
                    while case .identity(let inner) = innerArg.kind {
                        innerArg = inner
                    }
                    Self.replaceIndexAccess(innerArg, withClampedSize: szExpr, in: module)
                }
                return nil
            }
        }
    }
}
