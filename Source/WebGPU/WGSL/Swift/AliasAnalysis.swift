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

private enum MemoryLocation: Hashable {
    case local(UInt32)
    case global(UInt32)
    case parameter(UInt32)

    var isParameter: Bool {
        if case .parameter = self { return true }
        return false
    }

    var isGlobal: Bool {
        if case .global = self { return true }
        return false
    }
}

private final class AliasFunctionInfo {
    var parameters: [MemoryLocation] = []
    var readParameters: Set<MemoryLocation> = []
    var writtenParameters: Set<MemoryLocation> = []
    var readGlobals: Set<MemoryLocation> = []
    var writtenGlobals: Set<MemoryLocation> = []
}

final class AliasAnalysis {
    @inline(__always)
    private static func isAtomicWriteFunction(_ name: String) -> Bool {
        guard name.utf8.first == 0x61 else { return false }
        switch name {
        case "atomicAdd", "atomicAnd", "atomicCompareExchangeWeak", "atomicExchange",
            "atomicMax", "atomicMin", "atomicOr", "atomicStore", "atomicSub", "atomicXor":
            return true
        default:
            return false
        }
    }

    private let shaderModule: SwiftWGSLShaderModule
    private var scopes: [[ExactString: MemoryLocation]] = [[:]]
    private var functions: [ExactString: AliasFunctionInfo] = [:]
    private var currentFunction: AliasFunctionInfo? = nil
    private var globalID: UInt32 = 0
    private var localID: UInt32 = 0
    private var parameterID: UInt32 = 0

    init(shaderModule: SwiftWGSLShaderModule) {
        self.shaderModule = shaderModule
    }

    static func analyze(_ shaderModule: SwiftWGSLShaderModule) -> FailedCheck? {
        var hasPointerParam = false
        outer: for decl in shaderModule.declarations {
            if case .function(let fn) = decl {
                for param in fn.parameters {
                    if let t = param.typeName.inferredType, case .pointer = t.kind {
                        hasPointerParam = true
                        break outer
                    }
                }
            }
        }
        if !hasPointerParam {
            return nil
        }
        let analysis = AliasAnalysis(shaderModule: shaderModule)
        do {
            try analysis.run()
            return nil
        } catch let error as CompilationMessage {
            return FailedCheck(error: error)
        } catch {
            return FailedCheck(error: CompilationMessage(String(describing: error), .empty))
        }
    }

    private func withScope(_ body: () throws -> Void) throws {
        scopes.append([:])
        defer { scopes.removeLast() }
        try body()
    }

    @inline(__always)
    private func introduce(_ name: ExactString, _ loc: MemoryLocation) {
        scopes[scopes.count &- 1][name] = loc
    }

    @inline(__always)
    private func lookup(_ name: ExactString) -> MemoryLocation? {
        var i = scopes.count &- 1
        while i >= 0 {
            if !scopes[i].isEmpty, let loc = scopes[i][name] {
                return loc
            }
            i &-= 1
        }
        return nil
    }

    private func run() throws {
        for decl in shaderModule.declarations {
            switch decl {
            case .variable(let globalVar):
                let loc = MemoryLocation.global(globalID)
                globalID &+= 1
                introduce(globalVar.name.exact, loc)
            case .function(let fn):
                try visitFunction(fn)
            default:
                break
            }
        }
    }

    private func visitFunction(_ fn: ASTFunction) throws {
        try withScope {
            let info = AliasFunctionInfo()
            info.parameters.reserveCapacity(fn.parameters.count)
            functions[fn.name.exact] = info
            currentFunction = info
            defer {
                currentFunction = nil
                localID = 0
                parameterID = 0
            }

            for param in fn.parameters {
                let loc = MemoryLocation.parameter(parameterID)
                parameterID &+= 1
                info.parameters.append(loc)
                introduce(param.name.exact, loc)
            }
            try visitCompoundData(fn.body)
        }
    }

    private func visitCompoundData(_ data: ASTCompoundStatementData) throws {
        try withScope {
            for stmt in data.statements {
                try visitStatement(stmt)
            }
        }
    }

    private func visitStatement(_ stmt: ASTStatement) throws {
        switch stmt.kind {
        case .assignment(let lhs, let rhs):
            try writeExpr(lhs)
            try visitExpression(rhs)
        case .compoundAssignment(let lhs, let rhs, _):
            try writeExpr(lhs)
            if let loc = getRootIdentifier(lhs) {
                read(loc)
            }
            try visitExpression(rhs)
        case .decrementIncrement(let expr, _):
            try writeExpr(expr)
            if let loc = getRootIdentifier(expr) {
                read(loc)
            }
        case .variable(let v):
            if let initExpr = v.initializer {
                try visitExpression(initExpr)
            }
            let loc = MemoryLocation.local(localID)
            localID &+= 1
            introduce(v.name.exact, loc)
        case .call(let expr):
            try visitExpression(expr)
        case .compound(let data):
            try visitCompoundData(data)
        case .for(let data):
            try withScope {
                if let i = data.initializer { try visitStatement(i) }
                if let t = data.test { try visitExpression(t) }
                if let u = data.update { try visitStatement(u) }
                try visitCompoundData(data.body)
            }
        case .if(let test, let trueBody, let falseBody, _):
            try visitExpression(test)
            try visitCompoundData(trueBody)
            if let falseBody { try visitStatement(falseBody) }
        case .loop(let data):
            try withScope {
                for s in data.body { try visitStatement(s) }
                if let cont = data.continuing {
                    try withScope {
                        for s in cont.body { try visitStatement(s) }
                        if let bif = cont.breakIf { try visitExpression(bif) }
                    }
                }
            }
        case .phonyAssignment(let rhs):
            try visitExpression(rhs)
        case .return(let expr):
            if let expr { try visitExpression(expr) }
        case .switch(let data):
            try visitExpression(data.value)
            for clause in data.clauses {
                for sel in clause.selectors { try visitExpression(sel) }
                try visitCompoundData(clause.body)
            }
            for sel in data.defaultClause.selectors { try visitExpression(sel) }
            try visitCompoundData(data.defaultClause.body)
        case .while(_, let test, let body):
            try visitExpression(test)
            try visitCompoundData(body)
        case .break, .continue, .discard, .constAssert:
            break
        }
    }

    private func visitExpression(_ expr: ASTExpression) throws {
        if expr.isLiteral { return }
        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal:
            break
        case .identifier(let ident):
            if let loc = lookup(ident.exact) {
                read(loc)
            }
        case .binary(let l, let r, _):
            try visitExpression(l)
            try visitExpression(r)
        case .unary(let e, _):
            try visitExpression(e)
        case .fieldAccess(let base, _, _):
            try visitExpression(base)
        case .indexAccess(let base, let idx):
            try visitExpression(base)
            try visitExpression(idx)
        case .pointerDereference(let target):
            try visitExpression(target)
        case .identity(let e):
            try visitExpression(e)
        case .call(let data):
            if case .identifier(let ident) = data.target.kind, let calleeInfo = functions[ident.exact] {
                currentFunction?.writtenGlobals.formUnion(calleeInfo.writtenGlobals)
                currentFunction?.readGlobals.formUnion(calleeInfo.readGlobals)

                var writtenArguments: Set<MemoryLocation> = []
                var readArguments: Set<MemoryLocation> = []

                for i in 0..<data.arguments.count {
                    let arg = data.arguments[i]
                    guard let t = arg.inferredType, case .pointer = t.kind else {
                        try visitExpression(arg)
                        continue
                    }
                    try visitSubexpressionsOfAddress(arg)
                    guard let argLoc = getRootIdentifier(arg) else { continue }

                    let param = calleeInfo.parameters[i]
                    let isParamRead = calleeInfo.readParameters.contains(param)
                    let isParamWritten = calleeInfo.writtenParameters.contains(param)

                    if isParamWritten { write(argLoc) }
                    if isParamRead { read(argLoc) }

                    let alreadyWritten = isParamWritten ? !writtenArguments.insert(argLoc).inserted : writtenArguments.contains(argLoc)
                    let alreadyRead = isParamRead ? !readArguments.insert(argLoc).inserted : readArguments.contains(argLoc)

                    if (isParamWritten && (alreadyWritten || alreadyRead)) || (isParamRead && alreadyWritten) {
                        throw CompilationMessage("invalid aliased pointer argument", arg.span)
                    }

                    if argLoc.isGlobal {
                        let isGlobalRead = calleeInfo.readGlobals.contains(argLoc)
                        let isGlobalWritten = calleeInfo.writtenGlobals.contains(argLoc)
                        if (isGlobalWritten && isParamWritten) || (isGlobalWritten && isParamRead) || (isGlobalRead && isParamWritten) {
                            throw CompilationMessage("invalid aliased pointer argument", arg.span)
                        }
                    }
                }
                return
            }

            let targetName: String? =
                switch data.target.kind {
                case .identifier(let ident): ident.id
                case .elaboratedType(let base, _): base.id
                default: data.resolvedTarget.isEmpty ? nil : data.resolvedTarget
                }
            if !data.isConstructor, let targetName, Self.isAtomicWriteFunction(targetName), !data.arguments.isEmpty {
                try writeExpr(data.arguments[0])
            }
            try visitExpression(data.target)
            for arg in data.arguments { try visitExpression(arg) }
        case .arrayType, .elaboratedType, .referenceType:
            break
        }
    }

    private func visitSubexpressionsOfAddress(_ initialExpr: ASTExpression) throws {
        var current = initialExpr
        while true {
            switch current.kind {
            case .identity(let e):
                current = e
            case .unary(let e, _):
                current = e
            case .pointerDereference(let t):
                current = t
            case .fieldAccess(let base, _, _):
                current = base
            case .indexAccess(let base, let idx):
                try visitExpression(idx)
                current = base
            case .call(let data) where data.isBufferViewCall && !data.arguments.isEmpty:
                for i in 1..<data.arguments.count {
                    try visitExpression(data.arguments[i])
                }
                current = data.arguments[0]
            default:
                return
            }
        }
    }

    private func getRootIdentifier(_ initialExpr: ASTExpression) -> MemoryLocation? {
        var current = initialExpr
        while true {
            switch current.kind {
            case .identity(let e): current = e
            case .unary(let e, _): current = e
            case .pointerDereference(let t): current = t
            case .fieldAccess(let base, _, _): current = base
            case .indexAccess(let base, _): current = base
            case .call(let data) where data.isBufferViewCall && !data.arguments.isEmpty:
                current = data.arguments[0]
            case .identifier(let ident):
                return lookup(ident.exact)
            default:
                return nil
            }
        }
    }

    private func read(_ loc: MemoryLocation) {
        if loc.isParameter {
            currentFunction?.readParameters.insert(loc)
        } else if loc.isGlobal {
            currentFunction?.readGlobals.insert(loc)
        }
    }

    private func writeExpr(_ expr: ASTExpression) throws {
        try visitSubexpressionsOfAddress(expr)
        if let loc = getRootIdentifier(expr) {
            write(loc)
        }
    }

    private func write(_ loc: MemoryLocation) {
        if loc.isParameter {
            currentFunction?.writtenParameters.insert(loc)
        } else if loc.isGlobal {
            currentFunction?.writtenGlobals.insert(loc)
        }
    }
}
