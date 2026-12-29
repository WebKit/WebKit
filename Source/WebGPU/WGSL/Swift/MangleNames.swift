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

private enum MangledKind: Int {
    case type = 0
    case local = 1
    case global = 2
    case parameter = 3
    case function = 4
    case field = 5

    var prefix: String {
        switch self {
        case .type: "type"
        case .local: "local"
        case .global: "global"
        case .parameter: "parameter"
        case .function: "function"
        case .field: "field"
        }
    }
}

struct NameMangler {
    static let cachedNames: [[ExactString]] = buildCachedNames()

    static func buildCachedNames() -> [[ExactString]] {
        [
            (0..<64).map { ExactString("type\($0)") },
            (0..<128).map { ExactString("local\($0)") },
            (0..<64).map { ExactString("global\($0)") },
            (0..<64).map { ExactString("parameter\($0)") },
            (0..<64).map { ExactString("function\($0)") },
            (0..<64).map { ExactString("field\($0)") },
        ]
    }

    private let shaderModule: SwiftWGSLShaderModule
    private var mangledMap: [ExactString: ExactString]
    private var scopeUndoStack: [(ExactString, ExactString?)]
    private var scopeDepth: Int = 0
    private var structFieldMapping: [ObjectIdentifier: [ExactString: ExactString]] = [:]
    private var counters: (UInt32, UInt32, UInt32, UInt32, UInt32, UInt32) = (0, 0, 0, 0, 0, 0)

    init(shaderModule: SwiftWGSLShaderModule, mangledMap: [ExactString: ExactString], scopeUndoStack: [(ExactString, ExactString?)]) {
        self.shaderModule = shaderModule
        self.mangledMap = mangledMap
        self.scopeUndoStack = scopeUndoStack
    }

    static func mangle(_ shaderModule: SwiftWGSLShaderModule, tables: WGSLThreadTables) {
        var map: [ExactString: ExactString] = [:]
        swap(&map, &tables.scratchMangledMap)
        map.removeAll(keepingCapacity: true)
        var undo: [(ExactString, ExactString?)] = []
        swap(&undo, &tables.scratchMangledUndoStack)
        undo.removeAll(keepingCapacity: true)

        var mangler = NameMangler(shaderModule: shaderModule, mangledMap: map, scopeUndoStack: undo)
        map = [:]
        undo = []
        mangler.run()
        if mangler.mangledMap.capacity <= 512 {
            mangler.mangledMap.removeAll(keepingCapacity: true)
            tables.scratchMangledMap = mangler.mangledMap
        }
        if mangler.scopeUndoStack.capacity <= 512 {
            mangler.scopeUndoStack.removeAll(keepingCapacity: true)
            tables.scratchMangledUndoStack = mangler.scopeUndoStack
        }
    }

    @inline(__always)
    private mutating func pushScope() -> Int {
        scopeDepth &+= 1
        return scopeUndoStack.count
    }

    @inline(__always)
    private mutating func popScope(to mark: Int) {
        scopeDepth &-= 1
        while scopeUndoStack.count > mark {
            let (key, prev) = scopeUndoStack.removeLast()
            if let prev {
                mangledMap[key] = prev
            } else {
                mangledMap.removeValue(forKey: key)
            }
        }
    }

    @inline(__always)
    private mutating func makeMangledName(_ kind: MangledKind) -> ExactString {
        let idx: UInt32
        switch kind {
        case .type:
            idx = counters.0
            counters.0 &+= 1
        case .local:
            idx = counters.1
            counters.1 &+= 1
        case .global:
            idx = counters.2
            counters.2 &+= 1
        case .parameter:
            idx = counters.3
            counters.3 &+= 1
        case .function:
            idx = counters.4
            counters.4 &+= 1
        case .field:
            idx = counters.5
            counters.5 &+= 1
        }
        let table = Self.cachedNames[kind.rawValue]
        if Int(idx) < table.count {
            return table[Int(idx)]
        }
        return ExactString("\(kind.prefix)\(idx)")
    }

    @inline(__always)
    private mutating func introduce(_ ident: inout ASTIdentifier, kind: MangledKind) {
        let mangled = makeMangledName(kind)
        let key = ident.exact
        let prev = mangledMap.updateValue(mangled, forKey: key)
        if scopeDepth > 0 {
            scopeUndoStack.append((key, prev))
        }
        ident.exact = mangled
    }

    @inline(__always)
    private func lookup(_ name: ExactString) -> ExactString? {
        mangledMap[name]
    }

    private mutating func run() {
        for decl in shaderModule.declarations {
            switch decl {
            case .function(let fn):
                visitFunction(fn)
            case .variable(let v):
                visitVariable(v, kind: .global)
            case .structure(let s):
                visitStructure(s)
            case .typeAlias(let ta):
                visitExpression(ta.type)
            case .constAssert(let ca):
                visitExpression(ca.test)
            }
        }
    }

    private mutating func visitFunction(_ fn: ASTFunction) {
        introduce(&fn.name, kind: .function)
        visitAttributes(fn.attributes)
        for param in fn.parameters {
            visitAttributes(param.attributes)
            visitExpression(param.typeName)
        }
        visitAttributes(fn.returnAttributes)
        if let ret = fn.returnType { visitExpression(ret) }
        let mark = pushScope()
        for param in fn.parameters {
            introduce(&param.name, kind: .parameter)
        }
        visitCompoundData(fn.body)
        popScope(to: mark)
    }

    private mutating func visitStructure(_ structure: ASTStructure) {
        introduce(&structure.name, kind: .type)
        var fieldMap: [ExactString: ExactString] = [:]
        fieldMap.reserveCapacity(structure.members.count)
        for member in structure.members {
            visitAttributes(member.attributes)
            visitExpression(member.type)
            let orig = member.name.exact
            let mangled = makeMangledName(.field)
            fieldMap[orig] = mangled
            member.name.exact = mangled
        }
        structFieldMapping[ObjectIdentifier(structure)] = fieldMap
    }

    private mutating func visitVariable(_ v: ASTVariable, kind: MangledKind) {
        visitAttributes(v.attributes)
        if let t = v.typeName { visitExpression(t) }
        if let initExpr = v.initializer { visitExpression(initExpr) }
        introduce(&v.name, kind: kind)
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
            default:
                break
            }
        }
    }

    private mutating func visitCompoundData(_ data: ASTCompoundStatementData) {
        let mark = pushScope()
        for stmt in data.statements {
            visitStatement(stmt)
        }
        popScope(to: mark)
    }

    private mutating func visitStatement(_ stmt: ASTStatement) {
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
            visitCompoundData(data)
        case .constAssert(let ca):
            visitExpression(ca.test)
        case .decrementIncrement(let expr, _):
            visitExpression(expr)
        case .for(let data):
            let mark = pushScope()
            if let i = data.initializer { visitStatement(i) }
            if let t = data.test { visitExpression(t) }
            if let u = data.update { visitStatement(u) }
            visitCompoundData(data.body)
            popScope(to: mark)
        case .if(let test, let trueBody, let falseBody, _):
            visitExpression(test)
            visitCompoundData(trueBody)
            if let falseBody { visitStatement(falseBody) }
        case .loop(let data):
            let mark = pushScope()
            for s in data.body { visitStatement(s) }
            if let cont = data.continuing {
                let cMark = pushScope()
                for s in cont.body { visitStatement(s) }
                if let bif = cont.breakIf { visitExpression(bif) }
                popScope(to: cMark)
            }
            popScope(to: mark)
        case .phonyAssignment(let rhs):
            visitExpression(rhs)
        case .return(let expr):
            if let expr { visitExpression(expr) }
        case .switch(let data):
            visitExpression(data.value)
            for clause in data.clauses {
                for sel in clause.selectors { visitExpression(sel) }
                visitCompoundData(clause.body)
            }
            for sel in data.defaultClause.selectors { visitExpression(sel) }
            visitCompoundData(data.defaultClause.body)
        case .variable(let v):
            visitVariable(v, kind: .local)
        case .while(_, let test, let body):
            visitExpression(test)
            visitCompoundData(body)
        }
    }

    private func visitExpression(_ expr: ASTExpression) {
        if expr.isLiteral || shaderModule.isPureConstant(expr) { return }
        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal:
            break
        case .identifier(var ident):
            if let mangled = lookup(ident.exact) {
                ident.exact = mangled
                expr.kind = .identifier(ident)
            }
        case .binary(let l, let r, _):
            visitExpression(l)
            visitExpression(r)
        case .unary(let e, _):
            visitExpression(e)
        case .call(let data):
            visitExpression(data.target)
            for arg in data.arguments { visitExpression(arg) }
        case .fieldAccess(let base, var fieldName, let origFieldName):
            visitExpression(base)
            var baseType = base.inferredType
            if let t = baseType, case .reference(_, _, let elem, _) = t.kind { baseType = elem }
            if let t = baseType, case .pointer(_, _, let elem) = t.kind { baseType = elem }
            if let t = baseType, case .structure(let structure, _) = t.kind {
                guard let fieldMap = structFieldMapping[ObjectIdentifier(structure)] else {
                    preconditionFailure("Missing struct field mapping for '\(structure.name.id)'")
                }
                guard let mangled = fieldMap[fieldName.exact] else {
                    preconditionFailure("Missing mangled field name for '\(fieldName.id)' in struct '\(structure.name.id)'")
                }
                fieldName.exact = mangled
                expr.kind = .fieldAccess(base: base, fieldName: fieldName, originalFieldName: origFieldName)
            }
        case .indexAccess(let base, let idx):
            visitExpression(base)
            visitExpression(idx)
        case .pointerDereference(let target):
            visitExpression(target)
        case .identity(let e):
            visitExpression(e)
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
