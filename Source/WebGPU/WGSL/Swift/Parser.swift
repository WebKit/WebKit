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

struct Parser {
    private static let maxParseDepth: Int = 128
    private static let maxExpressionChainDepth: Int = 512
    private static let maxCompositeTypeNestingDepth: Int = 15
    private static let maxStructMembers: Int = 1023
    private static let maxFunctionParameters: Int = 255
    private static let maxCaseSelectors: Int = 1023

    private let shaderModule: SwiftWGSLShaderModule
    private var tokens: ContiguousArray<Token>
    private var identifiers: [ExactString]
    private let hasLessThan: Bool
    private var warnings: [CompilationMessage] = []
    private var currentTokenIndex: Int = 0
    private var currentPosition: SourcePosition
    private var parseDepth: Int = 0
    private var compositeTypeDepth: Int = 0
    private var currentFunctionContainsLoop: Bool = false

    init(shaderModule: SwiftWGSLShaderModule, tokens: ContiguousArray<Token>, identifiers: [ExactString], hasLessThan: Bool) {
        self.shaderModule = shaderModule
        self.tokens = tokens
        self.identifiers = identifiers
        self.hasLessThan = hasLessThan
        if let first = self.tokens.first {
            self.currentPosition = SourcePosition(line: first.span.line, lineOffset: first.span.lineOffset, offset: first.span.offset)
        } else {
            self.tokens.append(Token(.endOfFile, position: .start, length: 0))
            self.currentPosition = .start
        }
    }

    @inline(__always)
    private func identExact(_ tok: Token) -> ExactString {
        identifiers[tok.identifierIndex]
    }

    @inline(__always)
    private func identString(_ tok: Token) -> String {
        identifiers[tok.identifierIndex].raw
    }

    static func parse(_ shaderModule: SwiftWGSLShaderModule, tables: WGSLThreadTables) -> FailedCheck? {
        var tokens = ContiguousArray<Token>()
        swap(&tokens, &tables.scratchTokens)
        var identifiers: [ExactString] = []
        swap(&identifiers, &tables.scratchIdentifiers)
        tokens.removeAll(keepingCapacity: true)
        identifiers.removeAll(keepingCapacity: true)

        var lexer = Lexer(source: shaderModule.source, identifiers: identifiers)
        identifiers = []
        let hasLessThan = lexer.lex(into: &tokens)
        let lexedIdents = lexer.takeIdentifiers()

        var parser = Parser(shaderModule: shaderModule, tokens: tokens, identifiers: lexedIdents, hasLessThan: hasLessThan)
        tokens = ContiguousArray<Token>()
        defer {
            if parser.tokens.capacity <= 16384 {
                parser.tokens.removeAll(keepingCapacity: true)
                tables.scratchTokens = parser.tokens
            }
            if parser.identifiers.capacity <= 4096 {
                parser.identifiers.removeAll(keepingCapacity: true)
                tables.scratchIdentifiers = parser.identifiers
            }
        }
        do {
            try parser.parseShader()
            if !parser.warnings.isEmpty {
                return FailedCheck(errors: [], warnings: parser.warnings)
            }
            return nil
        } catch let error as CompilationMessage {
            return FailedCheck(errors: [error], warnings: parser.warnings)
        } catch {
            return FailedCheck(errors: [CompilationMessage(String(describing: error), .empty)], warnings: parser.warnings)
        }
    }

    // MARK: - Token Access & Helpers

    @inline(__always)
    private var current: Token {
        tokens[currentTokenIndex]
    }

    @inline(__always)
    private mutating func consume() {
        repeat {
            guard currentTokenIndex &+ 1 < tokens.count else {
                break
            }
            currentTokenIndex &+= 1
        } while tokens[currentTokenIndex].type == .placeholder
        let span = tokens[currentTokenIndex].span
        currentPosition = SourcePosition(line: span.line, lineOffset: span.lineOffset, offset: span.offset)
    }

    @inline(__always)
    private func span(from start: SourcePosition) -> SourceSpan {
        SourceSpan(start: start, end: currentPosition)
    }

    @inline(never)
    private func fail(_ message: String, from start: SourcePosition) -> CompilationMessage {
        CompilationMessage(message, span(from: start))
    }

    @inline(never)
    private func failExpected(_ expected: TokenType, got: TokenType, from start: SourcePosition) -> CompilationMessage {
        CompilationMessage("Expected a \(expected.description), but got a \(got.description)", span(from: start))
    }

    @inline(__always)
    @discardableResult
    private mutating func consumeType(_ expected: TokenType, from start: SourcePosition) throws -> Token {
        let tok = current
        if tok.type == expected {
            consume()
            return tok
        }
        throw failExpected(expected, got: tok.type, from: start)
    }

    @inline(__always)
    private mutating func enterRecursion(from start: SourcePosition) throws {
        parseDepth &+= 1
        if parseDepth > Self.maxParseDepth {
            parseDepth &-= 1
            throw fail("maximum parser recursive depth reached", from: start)
        }
    }

    @inline(__always)
    private mutating func enterCompositeTypeNesting(from start: SourcePosition) throws {
        compositeTypeDepth &+= 1
        if compositeTypeDepth > Self.maxCompositeTypeNestingDepth {
            compositeTypeDepth &-= 1
            throw fail("composite type may not be nested more than \(Self.maxCompositeTypeNestingDepth) levels", from: start)
        }
    }

    private mutating func splitMinusMinus() {
        assert(currentTokenIndex + 1 < tokens.count)
        assert(tokens[currentTokenIndex + 1].type == .placeholder)
        tokens[currentTokenIndex].type = .minus
        tokens[currentTokenIndex + 1].type = .minus
    }

    // Reference algorithm: https://github.com/gpuweb/gpuweb/issues/3770
    private mutating func disambiguateTemplates() {
        guard hasLessThan else { return }
        let count = tokens.count
        guard count > 1 else { return }

        var expressionDepth = 0
        var stack: [(tokenIndex: Int, expressionDepth: Int)] = []
        stack.reserveCapacity(16)

        var span = tokens.mutableSpan
        let lastIdx = count &- 1
        var i = 0
        while i < lastIdx {
            switch span[i].type {
            case .identifier, .keywordVar:
                if span[i &+ 1].type == .lt {
                    stack.append((tokenIndex: i &+ 1, expressionDepth: expressionDepth))
                    i &+= 1
                }
            case .gt, .gtGt, .gtEq, .gtGtEq:
                if let top = stack.last, top.expressionDepth == expressionDepth {
                    switch span[i].type {
                    case .gtGt:
                        span[i &+ 1].type = .gt
                    case .gtEq:
                        span[i &+ 1].type = .equal
                    case .gtGtEq:
                        span[i &+ 1].type = .gtEq
                    default:
                        break
                    }
                    stack.removeLast()
                    span[top.tokenIndex].type = .templateArgsLeft
                    span[i].type = .templateArgsRight
                }
            case .parenLeft, .bracketLeft:
                expressionDepth &+= 1
            case .parenRight, .bracketRight:
                while let top = stack.last, top.expressionDepth == expressionDepth {
                    stack.removeLast()
                }
                if expressionDepth > 0 {
                    expressionDepth &-= 1
                }
            case .semicolon, .braceLeft, .equal, .colon:
                expressionDepth = 0
                stack.removeAll(keepingCapacity: true)
            case .orOr, .andAnd:
                while let top = stack.last, top.expressionDepth == expressionDepth {
                    stack.removeLast()
                }
            default:
                break
            }
            i &+= 1
        }
    }

    // MARK: - Operator Predicates

    private mutating func canBeginUnaryExpression(_ token: Token) -> Bool {
        switch token.type {
        case .and, .tilde, .star, .minus, .bang:
            return true
        case .minusMinus:
            splitMinusMinus()
            return true
        default:
            return false
        }
    }

    private static func canContinueMultiplicativeExpression(_ token: Token) -> Bool {
        switch token.type {
        case .modulo, .slash, .star: true
        default: false
        }
    }

    private mutating func canContinueAdditiveExpression(_ token: Token) -> Bool {
        switch token.type {
        case .minus, .plus:
            return true
        case .minusMinus:
            splitMinusMinus()
            return true
        default:
            return Self.canContinueMultiplicativeExpression(token)
        }
    }

    private static func canContinueBitwiseExpression(_ token: Token) -> Bool {
        switch token.type {
        case .and, .or, .xor: true
        default: false
        }
    }

    private static func canContinueRelationalExpression(_ token: Token) -> Bool {
        switch token.type {
        case .gt, .gtEq, .lt, .ltEq, .eqEq, .bangEq: true
        default: false
        }
    }

    private static func canContinueCompoundAssignmentStatement(_ token: Token) -> Bool {
        switch token.type {
        case .plusEq, .minusEq, .starEq, .slashEq, .moduloEq,
            .andEq, .orEq, .xorEq, .gtGtEq, .ltLtEq:
            true
        default:
            false
        }
    }

    private static func toBinaryOperation(_ token: Token) -> ASTBinaryOperation {
        switch token.type {
        case .and, .andEq: .and
        case .andAnd: .shortCircuitAnd
        case .bangEq: .notEqual
        case .eqEq: .equal
        case .gt: .greaterThan
        case .gtEq: .greaterEqual
        case .gtGt, .gtGtEq: .rightShift
        case .lt: .lessThan
        case .ltEq: .lessEqual
        case .ltLt, .ltLtEq: .leftShift
        case .minus, .minusEq: .subtract
        case .modulo, .moduloEq: .modulo
        case .or, .orEq: .or
        case .orOr: .shortCircuitOr
        case .plus, .plusEq: .add
        case .slash, .slashEq: .divide
        case .star, .starEq: .multiply
        case .xor, .xorEq: .xor
        default: preconditionFailure("Unexpected binary operator token: \(token.type)")
        }
    }

    private static func toUnaryOperation(_ token: Token) -> ASTUnaryOperation {
        switch token.type {
        case .and: .addressOf
        case .tilde: .complement
        case .star: .dereference
        case .minus: .negate
        case .bang: .not
        default: preconditionFailure("Unexpected unary operator token: \(token.type)")
        }
    }

    // MARK: - Top Level

    private mutating func parseShader() throws {
        let start = currentPosition
        disambiguateTemplates()

        directivesLoop: while current.type != .endOfFile {
            switch current.type {
            case .keywordEnable:
                try parseEnableDirective()
            case .keywordRequires:
                try parseRequireDirective()
            case .keywordDiagnostic:
                consume()
                let diagnostic = try parseDiagnostic()
                try consumeType(.semicolon, from: start)
                if let diagnostic {
                    shaderModule.directives.append(ASTDirective(span: span(from: start), diagnostic: diagnostic))
                }
            default:
                break directivesLoop
            }
        }

        if current.type != .endOfFile {
            shaderModule.declarations.reserveCapacity(8)
        }
        while current.type != .endOfFile {
            if current.type == .semicolon {
                consume()
                continue
            }
            let declaration = try parseDeclaration()
            shaderModule.declarations.append(declaration)
        }
    }

    private mutating func parseEnableDirective() throws {
        let start = currentPosition
        try consumeType(.keywordEnable, from: start)
        repeat {
            let identifier = try consumeType(.identifier, from: start)
            guard let ext = Extension.parse(identString(identifier)) else {
                throw fail("Expected 'clip_distances', 'dual_source_blending', 'f16', 'primitive_index', or 'subgroups'", from: start)
            }
            shaderModule.enabledExtensions.insert(ext)
            if current.type != .comma {
                break
            }
            try consumeType(.comma, from: start)
        } while current.type != .semicolon
        try consumeType(.semicolon, from: start)
    }

    private mutating func parseRequireDirective() throws {
        let start = currentPosition
        try consumeType(.keywordRequires, from: start)
        repeat {
            let identifier = try consumeType(.identifier, from: start)
            guard let feature = LanguageFeature.parse(identString(identifier)) else {
                throw fail(
                    "Expected 'clip_distances', 'readonly_and_readwrite_storage_textures', 'packed_4x8_integer_dot_product', 'unrestricted_pointer_parameters', 'texture_formats_tier1', 'subgroup_id', 'subgroup_uniformity', or 'pointer_composite_access'",
                    from: start
                )
            }
            shaderModule.requiredFeatures.insert(feature)
            if current.type != .comma {
                break
            }
            try consumeType(.comma, from: start)
        } while current.type != .semicolon
        try consumeType(.semicolon, from: start)
    }

    private mutating func parseIdentifier() throws -> ASTIdentifier {
        let start = currentPosition
        let name = try consumeType(.identifier, from: start)
        return ASTIdentifier(identExact(name), span: span(from: start))
    }

    private mutating func parseDeclaration() throws -> ASTDeclaration {
        let start = currentPosition

        switch current.type {
        case .keywordConst:
            let variable = try parseVariable()
            try consumeType(.semicolon, from: start)
            return .variable(variable)
        case .keywordAlias:
            return .typeAlias(try parseTypeAlias())
        case .keywordConstAssert:
            return .constAssert(try parseConstAssert())
        case .keywordStruct:
            return .structure(try parseStructure())
        default:
            break
        }

        let attributes = try parseAttributes()

        switch current.type {
        case .keywordOverride, .keywordVar:
            let variable = try parseVariable(attributes: attributes)
            try consumeType(.semicolon, from: start)
            return .variable(variable)
        case .keywordFn:
            return .function(try parseFunction(attributes: attributes))
        default:
            throw fail("Trying to parse a GlobalDecl, expected 'const', 'fn', 'override', 'struct' or 'var'.", from: start)
        }
    }

    private mutating func parseConstAssert() throws -> ASTConstAssert {
        let start = currentPosition
        try consumeType(.keywordConstAssert, from: start)
        let test = try parseExpression()
        try consumeType(.semicolon, from: start)
        return ASTConstAssert(span: span(from: start), test: test)
    }

    // MARK: - Attributes & Diagnostics

    private mutating func parseAttributes() throws -> [ASTAttribute] {
        if current.type != .attribute { return [] }
        var attributes: [ASTAttribute] = []
        attributes.reserveCapacity(2)
        while current.type == .attribute {
            if let attr = try parseAttribute() {
                attributes.append(attr)
            }
        }
        return attributes
    }

    private mutating func parseAttribute() throws -> ASTAttribute? {
        let start = currentPosition
        try consumeType(.attribute, from: start)

        if current.type == .keywordDiagnostic {
            consume()
            guard let diagnostic = try parseDiagnostic() else {
                return nil
            }
            return ASTAttribute(span: span(from: start), kind: .diagnostic(diagnostic))
        }

        let ident = identString(try consumeType(.identifier, from: start))

        switch ident {
        case "group":
            try consumeType(.parenLeft, from: start)
            let expr = try parseExpression()
            if current.type == .comma { consume() }
            try consumeType(.parenRight, from: start)
            return ASTAttribute(span: span(from: start), kind: .group(expr))

        case "binding":
            try consumeType(.parenLeft, from: start)
            let expr = try parseExpression()
            if current.type == .comma { consume() }
            try consumeType(.parenRight, from: start)
            return ASTAttribute(span: span(from: start), kind: .binding(expr))

        case "location":
            try consumeType(.parenLeft, from: start)
            let expr = try parseExpression()
            if current.type == .comma { consume() }
            try consumeType(.parenRight, from: start)
            return ASTAttribute(span: span(from: start), kind: .location(expr))

        case "blend_src":
            try consumeType(.parenLeft, from: start)
            let expr = try parseExpression()
            if current.type == .comma { consume() }
            try consumeType(.parenRight, from: start)
            return ASTAttribute(span: span(from: start), kind: .blendSrc(expr))

        case "builtin":
            try consumeType(.parenLeft, from: start)
            let name = try parseIdentifier()
            guard let builtin = Builtin.parse(name.id), builtin != .threadsPerThreadgroup else {
                throw fail(
                    "Unknown builtin value. Expected 'clip_distances', 'vertex_index', 'instance_index', 'position', 'primitive_index', 'front_facing', 'frag_depth', 'sample_index', 'sample_mask', 'local_invocation_id', 'local_invocation_index', 'global_invocation_id', 'global_invocation_index', 'workgroup_id', 'workgroup_index' or 'num_workgroups'",
                    from: start
                )
            }
            switch builtin {
            case .fragDepth: shaderModule.usesFragDepth = true
            case .sampleMask: shaderModule.usesSampleMask = true
            case .sampleIndex: shaderModule.usesSampleIndex = true
            case .frontFacing: shaderModule.usesFrontFacing = true
            default: break
            }

            var depthMode = DepthMode.any
            if current.type == .comma {
                consume()
                if current.type != .parenRight {
                    if builtin != .fragDepth {
                        throw fail("Unexpected parameter for @builtin attribute", from: start)
                    }
                    let depthModeIdent = try parseIdentifier()
                    if depthModeIdent.id == "less" {
                        depthMode = .less
                    } else if depthModeIdent.id == "greater" {
                        depthMode = .greater
                    } else {
                        throw fail("Unknown frag_depth mode. Expected 'less' or 'greater'", from: start)
                    }
                    if current.type == .comma { consume() }
                }
            }
            try consumeType(.parenRight, from: start)
            return ASTAttribute(span: span(from: start), kind: .builtin(builtin, depthMode))

        case "workgroup_size":
            try consumeType(.parenLeft, from: start)
            let x = try parseExpression()
            var maybeY: ASTExpression? = nil
            var maybeZ: ASTExpression? = nil
            if current.type == .comma {
                consume()
                if current.type != .parenRight {
                    maybeY = try parseExpression()
                    if current.type == .comma {
                        consume()
                        if current.type != .parenRight {
                            maybeZ = try parseExpression()
                            if current.type == .comma { consume() }
                        }
                    }
                }
            }
            try consumeType(.parenRight, from: start)
            return ASTAttribute(span: span(from: start), kind: .workgroupSize(x: x, y: maybeY, z: maybeZ))

        case "align":
            try consumeType(.parenLeft, from: start)
            let expr = try parseExpression()
            if current.type == .comma { consume() }
            try consumeType(.parenRight, from: start)
            return ASTAttribute(span: span(from: start), kind: .align(expr))

        case "interpolate":
            try consumeType(.parenLeft, from: start)
            let interpolateIdent = try parseIdentifier()
            guard let interpolationType = InterpolationType.parse(interpolateIdent.id) else {
                throw fail("Unknown interpolation type. Expected 'flat', 'linear' or 'perspective'", from: start)
            }
            var sampleType: InterpolationSampling? = nil
            if current.type == .comma {
                consume()
                if current.type == .identifier {
                    let samplingIdent = try parseIdentifier()
                    guard let parsedSampling = InterpolationSampling.parse(samplingIdent.id) else {
                        throw fail(
                            "Unknown interpolation sampling. Expected 'center', 'centroid', 'sample', 'first' or 'either",
                            from: start
                        )
                    }
                    sampleType = parsedSampling
                    if current.type == .comma { consume() }
                }
            }
            let resolvedSampling = sampleType ?? (interpolationType == .flat ? .first : .center)
            try consumeType(.parenRight, from: start)
            return ASTAttribute(
                span: span(from: start),
                kind: .interpolate(Interpolation(type: interpolationType, sampling: resolvedSampling))
            )

        case "size":
            try consumeType(.parenLeft, from: start)
            let expr = try parseExpression()
            if current.type == .comma { consume() }
            try consumeType(.parenRight, from: start)
            return ASTAttribute(span: span(from: start), kind: .size(expr))

        case "id":
            try consumeType(.parenLeft, from: start)
            let expr = try parseExpression()
            if current.type == .comma { consume() }
            try consumeType(.parenRight, from: start)
            return ASTAttribute(span: span(from: start), kind: .id(expr))

        case "invariant":
            return ASTAttribute(span: span(from: start), kind: .invariant)
        case "must_use":
            return ASTAttribute(span: span(from: start), kind: .mustUse)
        case "const":
            return ASTAttribute(span: span(from: start), kind: .const)
        case "vertex":
            return ASTAttribute(span: span(from: start), kind: .stage(.vertex))
        case "compute":
            return ASTAttribute(span: span(from: start), kind: .stage(.compute))
        case "fragment":
            return ASTAttribute(span: span(from: start), kind: .stage(.fragment))

        default:
            throw fail(
                "Unknown attribute. Supported attributes are 'align', 'binding', 'builtin', 'compute', 'const', 'diagnostic', 'fragment', 'group', 'id', 'interpolate', 'invariant', 'location', 'must_use', 'size', 'vertex', 'workgroup_size'.",
                from: start
            )
        }
    }

    private mutating func parseDiagnostic() throws -> ASTDiagnostic? {
        let start = currentPosition
        try consumeType(.parenLeft, from: start)
        let severityIdent = try parseIdentifier()
        guard let severityControl = SeverityControl.parse(severityIdent.id) else {
            throw fail("Unknown severity control. Expected 'error', 'info', 'off' or 'warning'", from: start)
        }
        try consumeType(.comma, from: start)

        let name = try parseIdentifier()
        var triggeringRule: TriggeringRule? = nil

        if current.type == .period {
            consume()
            _ = try parseIdentifier()
        } else if let rule = TriggeringRule.parse(name.id) {
            triggeringRule = rule
        }

        if current.type == .comma {
            consume()
        }
        try consumeType(.parenRight, from: start)

        guard let triggeringRule else {
            warnings.append(CompilationMessage("unrecognized diagnostic rule \(name.id)", name.span))
            return nil
        }

        return ASTDiagnostic(severity: severityControl, triggeringRule: triggeringRule)
    }

    // MARK: - Structures, Types, Variables, Functions

    private mutating func parseStructure() throws -> ASTStructure {
        let start = currentPosition
        try consumeType(.keywordStruct, from: start)
        let name = try parseIdentifier()
        try consumeType(.braceLeft, from: start)

        var members: [ASTStructureMember] = []
        var seenMembers: Set<ExactString> = []
        while current.type != .braceRight {
            let member = try parseStructureMember()
            if !seenMembers.insert(member.name.exact).inserted {
                throw fail("duplicate member '\(member.name.id)' in struct '\(name.id)'", from: start)
            }
            members.append(member)
            if members.count > Self.maxStructMembers {
                throw fail("struct cannot have more than \(Self.maxStructMembers) members", from: start)
            }
            guard current.type == .comma else {
                break
            }
            consume()
        }

        if members.isEmpty {
            throw fail("structures must have at least one member", from: start)
        }

        try consumeType(.braceRight, from: start)
        return ASTStructure(span: span(from: start), name: name, members: members, role: .userDefined)
    }

    private mutating func parseStructureMember() throws -> ASTStructureMember {
        let start = currentPosition
        let attributes = try parseAttributes()
        let name = try parseIdentifier()
        try consumeType(.colon, from: start)
        let type = try parseTypeName()
        return ASTStructureMember(span: span(from: start), name: name, type: type, attributes: attributes)
    }

    private mutating func parseTypeName() throws -> ASTExpression {
        let start = currentPosition
        if current.type == .identifier {
            let name = try parseIdentifier()
            if name.exact == ExactString.array {
                return try parseArrayType()
            }
            return try parseTypeNameAfterIdentifier(name, start: start)
        }
        throw fail("Tried parsing a type and it did not start with an identifier", from: start)
    }

    private mutating func parseTypeNameAfterIdentifier(_ name: ASTIdentifier, start: SourcePosition) throws -> ASTExpression {
        if name.exact == ExactString.buffer {
            if current.type == .templateArgsLeft {
                try enterCompositeTypeNesting(from: start)
                defer { compositeTypeDepth &-= 1 }
                consume()
                if current.type == .templateArgsRight {
                    throw fail("buffer<> requires a size expression", from: start)
                }
                let elementCount = try parseExpression()
                if current.type == .comma {
                    consume()
                }
                try consumeType(.templateArgsRight, from: start)
                return ASTExpression(span: span(from: start), kind: .elaboratedType(base: name, arguments: [elementCount]))
            }
            return ASTExpression(span: span(from: start), kind: .identifier(name))
        }

        if current.type == .templateArgsLeft {
            try enterCompositeTypeNesting(from: start)
            defer { compositeTypeDepth &-= 1 }
            consume()
            var arguments: [ASTExpression] = []
            arguments.reserveCapacity(2)
            repeat {
                arguments.append(try parseTypeName())
                if current.type != .comma {
                    break
                }
                consume()
            } while current.type != .templateArgsRight
            try consumeType(.templateArgsRight, from: start)
            return ASTExpression(span: span(from: start), kind: .elaboratedType(base: name, arguments: arguments))
        }
        return ASTExpression(span: span(from: start), kind: .identifier(name))
    }

    private mutating func parseArrayType() throws -> ASTExpression {
        let start = currentPosition
        var maybeElementType: ASTExpression? = nil
        var maybeElementCount: ASTExpression? = nil

        if current.type == .templateArgsLeft {
            try enterCompositeTypeNesting(from: start)
            defer { compositeTypeDepth &-= 1 }
            consume()
            maybeElementType = try parseTypeName()
            if current.type == .comma {
                consume()
                if current.type != .templateArgsRight {
                    maybeElementCount = try parseExpression()
                    if current.type == .comma {
                        consume()
                    }
                }
            }
            try consumeType(.templateArgsRight, from: start)
        }
        return ASTExpression(span: span(from: start), kind: .arrayType(elementType: maybeElementType, elementCount: maybeElementCount))
    }

    private mutating func parseVariable(attributes: [ASTAttribute] = []) throws -> ASTVariable {
        let start = currentPosition
        let varFlavor: ASTVariableFlavor
        switch current.type {
        case .keywordConst:
            consume()
            varFlavor = .const
        case .keywordLet:
            consume()
            varFlavor = .let
        case .keywordOverride:
            consume()
            varFlavor = .override
        case .keywordVar:
            consume()
            varFlavor = .var
        default:
            throw fail("Expected one of [const, override, let, var], but got a \(current.type.description)", from: start)
        }

        var maybeQualifier: ASTVariableQualifier? = nil
        if current.type == .templateArgsLeft {
            maybeQualifier = try parseVariableQualifier()
        }

        let name = try parseIdentifier()

        var maybeType: ASTExpression? = nil
        if current.type == .colon {
            consume()
            maybeType = try parseTypeName()
        }

        var maybeInitializer: ASTExpression? = nil
        if varFlavor == .const || varFlavor == .let || current.type == .equal {
            try consumeType(.equal, from: start)
            maybeInitializer = try parseExpression()
        }

        if maybeType == nil && maybeInitializer == nil {
            throw fail("\(varFlavor.name) declaration requires a type or initializer", from: start)
        }

        return ASTVariable(
            span: span(from: start),
            flavor: varFlavor,
            name: name,
            qualifier: maybeQualifier,
            typeName: maybeType,
            initializer: maybeInitializer,
            attributes: attributes
        )
    }

    private mutating func parseVariableQualifier() throws -> ASTVariableQualifier {
        let start = currentPosition
        try consumeType(.templateArgsLeft, from: start)
        let addressSpace = try parseAddressSpace()

        var accessMode = addressSpace.defaultAccessMode
        var hasExplicitAccessMode = false
        if current.type == .comma {
            consume()
            if current.type == .identifier {
                if addressSpace != .storage {
                    throw fail("only variables in the <storage> address space may specify an access mode", from: start)
                }
                accessMode = try parseAccessMode()
                hasExplicitAccessMode = true
                if current.type == .comma {
                    consume()
                }
            }
        }

        try consumeType(.templateArgsRight, from: start)
        return ASTVariableQualifier(
            span: span(from: start),
            addressSpace: addressSpace,
            accessMode: accessMode,
            hasExplicitAccessMode: hasExplicitAccessMode
        )
    }

    private mutating func parseAddressSpace() throws -> AddressSpace {
        let start = currentPosition
        let identifier = try consumeType(.identifier, from: start)
        if let addressSpace = AddressSpace.parse(identString(identifier)), addressSpace != .handle {
            return addressSpace
        }
        throw fail("Expected one of 'function'/'immediate'/'private'/'storage'/'uniform'/'workgroup'", from: start)
    }

    private mutating func parseAccessMode() throws -> AccessMode {
        let start = currentPosition
        let identifier = try consumeType(.identifier, from: start)
        if let accessMode = AccessMode.parse(identString(identifier)) {
            return accessMode
        }
        throw fail("Expected one of 'read'/'write'/'read_write'", from: start)
    }

    private mutating func parseTypeAlias() throws -> ASTTypeAlias {
        let start = currentPosition
        try consumeType(.keywordAlias, from: start)
        let name = try parseIdentifier()
        try consumeType(.equal, from: start)
        let type = try parseTypeName()
        try consumeType(.semicolon, from: start)
        return ASTTypeAlias(span: span(from: start), name: name, type: type)
    }

    private mutating func parseFunction(attributes: [ASTAttribute]) throws -> ASTFunction {
        let start = currentPosition
        try consumeType(.keywordFn, from: start)
        let name = try parseIdentifier()

        try consumeType(.parenLeft, from: start)
        var parameters: [ASTParameter] = []
        while current.type != .parenRight {
            let parameter = try parseParameter()
            parameters.append(parameter)
            if parameters.count > Self.maxFunctionParameters {
                throw fail("function cannot have more than \(Self.maxFunctionParameters) parameters", from: start)
            }
            guard current.type == .comma else {
                break
            }
            consume()
        }
        try consumeType(.parenRight, from: start)

        var returnAttributes: [ASTAttribute] = []
        var maybeReturnType: ASTExpression? = nil
        if current.type == .arrow {
            consume()
            returnAttributes = try parseAttributes()
            maybeReturnType = try parseTypeName()
        }

        currentFunctionContainsLoop = false
        let body = try parseCompoundStatementData()
        let fn = ASTFunction(
            span: span(from: start),
            name: name,
            parameters: parameters,
            returnType: maybeReturnType,
            body: body,
            attributes: attributes,
            returnAttributes: returnAttributes
        )
        fn.containsLoop = currentFunctionContainsLoop
        return fn
    }

    private mutating func parseParameter() throws -> ASTParameter {
        let start = currentPosition
        let attributes = try parseAttributes()
        let name = try parseIdentifier()
        try consumeType(.colon, from: start)
        let type = try parseTypeName()
        return ASTParameter(span: span(from: start), name: name, typeName: type, attributes: attributes, role: .userDefined)
    }

    // MARK: - Statements

    private mutating func parseStatement() throws -> ASTStatement {
        let start = currentPosition
        try enterRecursion(from: start)
        defer { parseDepth &-= 1 }
        switch current.type {
        case .keywordReturn:
            let returnStmt = try parseReturnStatement()
            try consumeType(.semicolon, from: start)
            return returnStmt
        case .keywordConst, .keywordLet, .keywordVar:
            let variable = try parseVariable()
            try consumeType(.semicolon, from: start)
            return ASTStatement(span: span(from: start), kind: .variable(variable))
        case .identifier:
            let statement = try parseCallOrVariableUpdatingStatement()
            try consumeType(.semicolon, from: start)
            return statement
        case .parenLeft, .and, .star:
            let stmt = try parseVariableUpdatingStatement()
            try consumeType(.semicolon, from: start)
            return stmt
        case .keywordBreak:
            consume()
            try consumeType(.semicolon, from: start)
            return ASTStatement(span: span(from: start), kind: .break)
        case .keywordContinue:
            consume()
            try consumeType(.semicolon, from: start)
            return ASTStatement(span: span(from: start), kind: .continue(isFromSwitchToContinuing: false))
        case .keywordDiscard:
            shaderModule.hasDiscardStatement = true
            consume()
            try consumeType(.semicolon, from: start)
            return ASTStatement(span: span(from: start), kind: .discard)
        case .underbar:
            let phony = try parsePhonyAssignmentStatement()
            try consumeType(.semicolon, from: start)
            return phony
        case .keywordConstAssert:
            let assertNode = try parseConstAssert()
            return ASTStatement(span: span(from: start), kind: .constAssert(assertNode))
        default:
            break
        }

        let attributes = try parseAttributes()

        switch current.type {
        case .keywordIf:
            return try parseIfStatement(attributes: attributes, start: start)
        case .keywordFor:
            return try parseForStatement(attributes: attributes)
        case .keywordLoop:
            return try parseLoopStatement(attributes: attributes)
        case .keywordSwitch:
            return try parseSwitchStatement(attributes: attributes)
        case .keywordWhile:
            return try parseWhileStatement(attributes: attributes)
        case .braceLeft:
            let data = try parseCompoundStatementData(attributes: attributes)
            return ASTStatement(span: data.span, kind: .compound(data))
        default:
            throw fail("Not a valid statement", from: start)
        }
    }

    private mutating func parseCompoundStatementData() throws -> ASTCompoundStatementData {
        let attributes = try parseAttributes()
        return try parseCompoundStatementData(attributes: attributes)
    }

    private mutating func parseCompoundStatementData(attributes: [ASTAttribute]) throws -> ASTCompoundStatementData {
        let start = currentPosition
        try consumeType(.braceLeft, from: start)

        var statements: [ASTStatement] = []
        if current.type != .braceRight {
            statements.reserveCapacity(4)
            while current.type != .braceRight {
                if current.type == .semicolon {
                    consume()
                    continue
                }
                statements.append(try parseStatement())
            }
        }

        try consumeType(.braceRight, from: start)
        return ASTCompoundStatementData(span: span(from: start), attributes: attributes, statements: statements)
    }

    private mutating func parseIfStatement(attributes: [ASTAttribute], start: SourcePosition) throws -> ASTStatement {
        try consumeType(.keywordIf, from: start)
        let testExpr = try parseExpression()
        let thenStmt = try parseCompoundStatementData()

        var maybeElseStmt: ASTStatement? = nil
        if current.type == .keywordElse {
            consume()
            if current.type == .keywordIf {
                try enterRecursion(from: start)
                defer { parseDepth &-= 1 }
                maybeElseStmt = try parseIfStatement(attributes: [], start: start)
            } else {
                let elseData = try parseCompoundStatementData()
                maybeElseStmt = ASTStatement(span: elseData.span, kind: .compound(elseData))
            }
        }

        return ASTStatement(
            span: span(from: start),
            kind: .if(test: testExpr, trueBody: thenStmt, falseBody: maybeElseStmt, attributes: attributes)
        )
    }

    private mutating func parseForStatement(attributes: [ASTAttribute]) throws -> ASTStatement {
        currentFunctionContainsLoop = true
        let start = currentPosition
        try consumeType(.keywordFor, from: start)

        var maybeInitializer: ASTStatement? = nil
        var maybeTest: ASTExpression? = nil
        var maybeUpdate: ASTStatement? = nil

        try consumeType(.parenLeft, from: start)

        if current.type != .semicolon {
            switch current.type {
            case .keywordConst, .keywordLet, .keywordVar:
                let variable = try parseVariable()
                maybeInitializer = ASTStatement(span: span(from: start), kind: .variable(variable))
            case .identifier:
                maybeInitializer = try parseCallOrVariableUpdatingStatement()
            case .parenLeft, .and, .star:
                maybeInitializer = try parseVariableUpdatingStatement()
            case .underbar:
                maybeInitializer = try parsePhonyAssignmentStatement()
            default:
                throw fail("Invalid for-loop initialization clause", from: start)
            }
        }
        try consumeType(.semicolon, from: start)

        if current.type != .semicolon {
            maybeTest = try parseExpression()
        }
        try consumeType(.semicolon, from: start)

        if current.type != .parenRight {
            switch current.type {
            case .identifier:
                maybeUpdate = try parseCallOrVariableUpdatingStatement()
            case .parenLeft, .and, .star:
                maybeUpdate = try parseVariableUpdatingStatement()
            case .underbar:
                maybeUpdate = try parsePhonyAssignmentStatement()
            default:
                throw fail("Invalid for-loop update clause", from: start)
            }
        }
        try consumeType(.parenRight, from: start)

        let body = try parseCompoundStatementData()
        let data = ASTForStatementData(
            attributes: attributes,
            initializer: maybeInitializer,
            test: maybeTest,
            update: maybeUpdate,
            body: body
        )
        return ASTStatement(span: span(from: start), kind: .for(data))
    }

    private mutating func parseLoopStatement(attributes: [ASTAttribute]) throws -> ASTStatement {
        currentFunctionContainsLoop = true
        let start = currentPosition
        try consumeType(.keywordLoop, from: start)
        let bodyAttributes = try parseAttributes()

        try consumeType(.braceLeft, from: start)
        var bodyStatements: [ASTStatement] = []
        var maybeContinuing: ASTContinuing? = nil

        while current.type != .braceRight {
            if current.type == .semicolon {
                consume()
                continue
            }

            if current.type != .keywordContinuing {
                bodyStatements.append(try parseStatement())
                continue
            }

            try consumeType(.keywordContinuing, from: start)
            var continuingStatements: [ASTStatement] = []
            var breakIf: ASTExpression? = nil
            let continuingAttributes = try parseAttributes()

            try consumeType(.braceLeft, from: start)
            while current.type != .braceRight {
                if current.type == .semicolon {
                    consume()
                    continue
                }

                if current.type != .keywordBreak {
                    continuingStatements.append(try parseStatement())
                    continue
                }

                try consumeType(.keywordBreak, from: start)
                if current.type != .keywordIf {
                    try consumeType(.semicolon, from: start)
                    continuingStatements.append(ASTStatement(span: span(from: start), kind: .break))
                    continue
                }

                try consumeType(.keywordIf, from: start)
                breakIf = try parseExpression()
                try consumeType(.semicolon, from: start)
                break
            }
            try consumeType(.braceRight, from: start)

            maybeContinuing = ASTContinuing(body: continuingStatements, attributes: continuingAttributes, breakIf: breakIf)
            // The continuing block closes the loop body.
            break
        }
        try consumeType(.braceRight, from: start)

        let data = ASTLoopStatementData(
            attributes: attributes,
            bodyAttributes: bodyAttributes,
            body: bodyStatements,
            continuing: maybeContinuing
        )
        return ASTStatement(span: span(from: start), kind: .loop(data))
    }

    private mutating func parseSwitchStatement(attributes: [ASTAttribute]) throws -> ASTStatement {
        let start = currentPosition
        try consumeType(.keywordSwitch, from: start)
        let value = try parseExpression()
        let bodyAttributes = try parseAttributes()

        try consumeType(.braceLeft, from: start)

        var clauses: [ASTSwitchClause] = []
        var defaultClause: ASTSwitchClause? = nil
        var selectorCount = 0

        while current.type != .braceRight {
            var selectors: [ASTExpression] = []
            var hasDefault = false

            if current.type == .keywordCase {
                consume()
                repeat {
                    if current.type == .keywordDefault {
                        if hasDefault {
                            throw fail("Case selector list contains more than one default selector", from: start)
                        }
                        consume()
                        hasDefault = true
                    } else {
                        selectorCount += 1
                        selectors.append(try parseExpression())
                    }
                    if current.type != .comma {
                        break
                    }
                    try consumeType(.comma, from: start)
                } while current.type != .braceLeft && current.type != .colon
            } else if current.type == .keywordDefault {
                consume()
                hasDefault = true
            } else {
                throw fail("Expected either a `case` or `default` switch clause", from: start)
            }

            if hasDefault && defaultClause != nil {
                throw fail("Switch statement contains more than one default clause", from: start)
            }

            if current.type == .colon {
                consume()
            }
            let body = try parseCompoundStatementData()
            let clause = ASTSwitchClause(selectors: selectors, body: body)
            if hasDefault {
                defaultClause = clause
            } else {
                clauses.append(clause)
            }

            if selectorCount > Self.maxCaseSelectors {
                throw fail("switch statement cannot have more than \(Self.maxCaseSelectors) case selector values", from: start)
            }
        }
        try consumeType(.braceRight, from: start)

        guard let defaultClause else {
            throw fail("Switch statement must have exactly one default clause, but it has none", from: start)
        }

        let data = ASTSwitchStatementData(
            attributes: attributes,
            value: value,
            bodyAttributes: bodyAttributes,
            clauses: clauses,
            defaultClause: defaultClause
        )
        return ASTStatement(span: span(from: start), kind: .switch(data))
    }

    private mutating func parseWhileStatement(attributes: [ASTAttribute]) throws -> ASTStatement {
        currentFunctionContainsLoop = true
        let start = currentPosition
        try consumeType(.keywordWhile, from: start)
        let test = try parseExpression()
        let body = try parseCompoundStatementData()
        return ASTStatement(span: span(from: start), kind: .while(attributes: attributes, test: test, body: body))
    }

    private mutating func parseReturnStatement() throws -> ASTStatement {
        let start = currentPosition
        try consumeType(.keywordReturn, from: start)
        if current.type == .semicolon {
            return ASTStatement(span: span(from: start), kind: .return(expr: nil))
        }
        let expr = try parseExpression()
        return ASTStatement(span: span(from: start), kind: .return(expr: expr))
    }

    private mutating func parseVariableUpdatingStatement() throws -> ASTStatement {
        let lhs = try parseLHSExpression()
        return try parseVariableUpdatingStatement(lhs: lhs)
    }

    private mutating func parseVariableUpdatingStatement(lhs: ASTExpression) throws -> ASTStatement {
        let start = currentPosition

        if current.type == .plusPlus {
            consume()
            return ASTStatement(span: span(from: start), kind: .decrementIncrement(expr: lhs, op: .increment))
        }
        if current.type == .minusMinus {
            consume()
            return ASTStatement(span: span(from: start), kind: .decrementIncrement(expr: lhs, op: .decrement))
        }

        var maybeOp: ASTBinaryOperation? = nil
        if Self.canContinueCompoundAssignmentStatement(current) {
            maybeOp = Self.toBinaryOperation(current)
            consume()
        } else if current.type == .equal {
            consume()
        } else {
            throw fail("Expected one of `=`, `++`, or `--`", from: start)
        }

        let rhs = try parseExpression()
        if let op = maybeOp {
            return ASTStatement(span: span(from: start), kind: .compoundAssignment(lhs: lhs, rhs: rhs, op: op))
        }
        return ASTStatement(span: span(from: start), kind: .assignment(lhs: lhs, rhs: rhs))
    }

    private mutating func parseCallOrVariableUpdatingStatement() throws -> ASTStatement {
        let start = currentPosition
        let ident = try parseIdentifier()

        if current.type == .templateArgsLeft || current.type == .parenLeft {
            let type = try parseTypeNameAfterIdentifier(ident, start: start)
            let arguments = try parseArgumentExpressionList()
            let call = ASTExpression(span: span(from: start), kind: .call(ASTCallExpressionData(target: type, arguments: arguments)))
            if current.type == .bracketLeft || current.type == .period {
                let lhs = try parsePostfixExpression(base: call, start: start)
                return try parseVariableUpdatingStatement(lhs: lhs)
            }
            return ASTStatement(span: span(from: start), kind: .call(call))
        }

        let identExpr = ASTExpression(span: span(from: start), kind: .identifier(ident))
        let lhs = try parsePostfixExpression(base: identExpr, start: start)
        return try parseVariableUpdatingStatement(lhs: lhs)
    }

    private mutating func parsePhonyAssignmentStatement() throws -> ASTStatement {
        let start = currentPosition
        try consumeType(.underbar, from: start)
        try consumeType(.equal, from: start)
        let rhs = try parseExpression()
        return ASTStatement(span: span(from: start), kind: .phonyAssignment(rhs: rhs))
    }

    // MARK: - Expressions

    @inline(__always)
    private static func isSimpleExprTerminator(_ type: TokenType) -> Bool {
        switch type {
        case .semicolon, .comma, .parenRight, .bracketRight, .braceRight, .colon:
            true
        default:
            false
        }
    }

    private mutating func parseExpression() throws -> ASTExpression {
        let nextIdx = currentTokenIndex &+ 1
        if nextIdx < tokens.count && Self.isSimpleExprTerminator(tokens[nextIdx].type) {
            let tok = current
            switch tok.type {
            case .integerLiteral:
                let start = currentPosition
                consume()
                return ASTExpression(span: span(from: start), kind: .abstractIntegerLiteral(tok.integerValue))
            case .integerLiteralSigned:
                let start = currentPosition
                consume()
                return ASTExpression(span: span(from: start), kind: .signed32Literal(Int32(truncatingIfNeeded: tok.integerValue)))
            case .integerLiteralUnsigned:
                let start = currentPosition
                consume()
                return ASTExpression(span: span(from: start), kind: .unsigned32Literal(UInt32(truncatingIfNeeded: tok.integerValue)))
            case .floatLiteral:
                let start = currentPosition
                consume()
                return ASTExpression(span: span(from: start), kind: .float32Literal(Float(tok.floatValue)))
            case .abstractFloatLiteral:
                let start = currentPosition
                consume()
                return ASTExpression(span: span(from: start), kind: .abstractFloatLiteral(tok.floatValue))
            case .keywordTrue:
                let start = currentPosition
                consume()
                return ASTExpression(span: span(from: start), kind: .boolLiteral(true))
            case .keywordFalse:
                let start = currentPosition
                consume()
                return ASTExpression(span: span(from: start), kind: .boolLiteral(false))
            case .identifier:
                let exact = identExact(tok)
                if exact != ExactString.array {
                    let start = currentPosition
                    consume()
                    let s = span(from: start)
                    return ASTExpression(span: s, kind: .identifier(ASTIdentifier(exact, span: s)))
                }
            default:
                break
            }
        }
        let unary = try parseUnaryExpression()
        if Self.canContinueBitwiseExpression(current) {
            return try parseBitwiseExpressionPostUnary(lhs: unary)
        }

        var relational = try parseRelationalExpressionPostUnary(lhs: unary)
        if current.type == .andAnd {
            relational = try parseShortCircuitExpression(lhs: relational, continuingToken: .andAnd, op: .shortCircuitAnd)
        } else if current.type == .orOr {
            relational = try parseShortCircuitExpression(lhs: relational, continuingToken: .orOr, op: .shortCircuitOr)
        }
        return relational
    }

    private mutating func parseShortCircuitExpression(
        lhs initialLHS: ASTExpression,
        continuingToken: TokenType,
        op: ASTBinaryOperation
    ) throws -> ASTExpression {
        let start = currentPosition
        var lhs = initialLHS
        var chainDepth = 0
        while current.type == continuingToken {
            chainDepth &+= 1
            if chainDepth > Self.maxExpressionChainDepth {
                throw fail("reached maximum expression depth of \(Self.maxExpressionChainDepth)", from: start)
            }
            consume()
            let rhs = try parseRelationalExpression()
            lhs = ASTExpression(span: span(from: start), kind: .binary(lhs: lhs, rhs: rhs, op: op))
        }
        return lhs
    }

    private mutating func parseRelationalExpression() throws -> ASTExpression {
        let unary = try parseUnaryExpression()
        return try parseRelationalExpressionPostUnary(lhs: unary)
    }

    private mutating func parseRelationalExpressionPostUnary(lhs initialLHS: ASTExpression) throws -> ASTExpression {
        let start = currentPosition
        var lhs = try parseShiftExpressionPostUnary(lhs: initialLHS)
        if Self.canContinueRelationalExpression(current) {
            let op = Self.toBinaryOperation(current)
            consume()
            let rhs = try parseShiftExpression()
            lhs = ASTExpression(span: span(from: start), kind: .binary(lhs: lhs, rhs: rhs, op: op))
        }
        return lhs
    }

    private mutating func parseShiftExpression() throws -> ASTExpression {
        let unary = try parseUnaryExpression()
        return try parseShiftExpressionPostUnary(lhs: unary)
    }

    private mutating func parseShiftExpressionPostUnary(lhs: ASTExpression) throws -> ASTExpression {
        if canContinueAdditiveExpression(current) {
            return try parseAdditiveExpressionPostUnary(lhs: lhs)
        }

        let start = currentPosition
        switch current.type {
        case .gtGt:
            consume()
            let rhs = try parseUnaryExpression()
            return ASTExpression(span: span(from: start), kind: .binary(lhs: lhs, rhs: rhs, op: .rightShift))
        case .ltLt:
            consume()
            let rhs = try parseUnaryExpression()
            return ASTExpression(span: span(from: start), kind: .binary(lhs: lhs, rhs: rhs, op: .leftShift))
        default:
            return lhs
        }
    }

    private mutating func parseAdditiveExpressionPostUnary(lhs initialLHS: ASTExpression) throws -> ASTExpression {
        let start = currentPosition
        var lhs = try parseMultiplicativeExpressionPostUnary(lhs: initialLHS)
        var chainDepth = 0
        while canContinueAdditiveExpression(current) {
            chainDepth &+= 1
            if chainDepth > Self.maxExpressionChainDepth {
                throw fail("reached maximum expression depth of \(Self.maxExpressionChainDepth)", from: start)
            }
            assert(current.type == .plus || current.type == .minus)
            let op = Self.toBinaryOperation(current)
            consume()
            let unary = try parseUnaryExpression()
            let rhs = try parseMultiplicativeExpressionPostUnary(lhs: unary)
            lhs = ASTExpression(span: span(from: start), kind: .binary(lhs: lhs, rhs: rhs, op: op))
        }
        return lhs
    }

    private mutating func parseBitwiseExpressionPostUnary(lhs initialLHS: ASTExpression) throws -> ASTExpression {
        let start = currentPosition
        let op = Self.toBinaryOperation(current)
        let continuingToken = current.type
        var lhs = initialLHS
        var chainDepth = 0
        while current.type == continuingToken {
            chainDepth &+= 1
            if chainDepth > Self.maxExpressionChainDepth {
                throw fail("reached maximum expression depth of \(Self.maxExpressionChainDepth)", from: start)
            }
            consume()
            let rhs = try parseUnaryExpression()
            lhs = ASTExpression(span: span(from: start), kind: .binary(lhs: lhs, rhs: rhs, op: op))
        }
        return lhs
    }

    private mutating func parseMultiplicativeExpressionPostUnary(lhs initialLHS: ASTExpression) throws -> ASTExpression {
        let start = currentPosition
        var lhs = initialLHS
        var chainDepth = 0
        while Self.canContinueMultiplicativeExpression(current) {
            chainDepth &+= 1
            if chainDepth > Self.maxExpressionChainDepth {
                throw fail("reached maximum expression depth of \(Self.maxExpressionChainDepth)", from: start)
            }
            let op: ASTBinaryOperation =
                switch current.type {
                case .modulo: .modulo
                case .slash: .divide
                case .star: .multiply
                default: preconditionFailure("Unexpected multiplicative operator")
                }
            consume()
            let rhs = try parseUnaryExpression()
            lhs = ASTExpression(span: span(from: start), kind: .binary(lhs: lhs, rhs: rhs, op: op))
        }
        return lhs
    }

    private mutating func parseUnaryExpression() throws -> ASTExpression {
        let start = currentPosition
        try enterRecursion(from: start)
        defer { parseDepth &-= 1 }
        if canBeginUnaryExpression(current) {
            let op = Self.toUnaryOperation(current)
            consume()
            let expr = try parseUnaryExpression()
            return ASTExpression(span: span(from: start), kind: .unary(expr: expr, op: op))
        }
        return try parseSingularExpression()
    }

    private mutating func parseSingularExpression() throws -> ASTExpression {
        let start = currentPosition
        let base = try parsePrimaryExpression()
        return try parsePostfixExpression(base: base, start: start)
    }

    private mutating func parsePostfixExpression(base: ASTExpression, start: SourcePosition) throws -> ASTExpression {
        let localStart = currentPosition
        var expr = base
        var chainDepth = 0
        while true {
            switch current.type {
            case .bracketLeft:
                chainDepth &+= 1
                if chainDepth > Self.maxExpressionChainDepth {
                    throw fail("reached maximum expression depth of \(Self.maxExpressionChainDepth)", from: start)
                }
                consume()
                let arrayIndex = try parseExpression()
                try consumeType(.bracketRight, from: localStart)
                expr = ASTExpression(
                    span: SourceSpan(start: start, end: currentPosition),
                    kind: .indexAccess(base: expr, index: arrayIndex)
                )
            case .period:
                chainDepth &+= 1
                if chainDepth > Self.maxExpressionChainDepth {
                    throw fail("reached maximum expression depth of \(Self.maxExpressionChainDepth)", from: start)
                }
                consume()
                let fieldName = try parseIdentifier()
                expr = ASTExpression(
                    span: SourceSpan(start: start, end: currentPosition),
                    kind: .fieldAccess(base: expr, fieldName: fieldName, originalFieldName: fieldName)
                )
            default:
                return expr
            }
        }
    }

    private mutating func parsePrimaryExpression() throws -> ASTExpression {
        let start = currentPosition

        switch current.type {
        case .parenLeft:
            consume()
            let expr = try parseExpression()
            try consumeType(.parenRight, from: start)
            return expr

        case .identifier:
            let ident = try parseIdentifier()
            if ident.exact == ExactString.array {
                let arrayType = try parseArrayType()
                let arguments = try parseArgumentExpressionList()
                return ASTExpression(span: span(from: start), kind: .call(ASTCallExpressionData(target: arrayType, arguments: arguments)))
            }
            if current.type == .templateArgsLeft || current.type == .parenLeft {
                let type = try parseTypeNameAfterIdentifier(ident, start: start)
                let arguments = try parseArgumentExpressionList()
                return ASTExpression(span: span(from: start), kind: .call(ASTCallExpressionData(target: type, arguments: arguments)))
            }
            return ASTExpression(span: span(from: start), kind: .identifier(ident))

        case .keywordTrue:
            consume()
            return ASTExpression(span: span(from: start), kind: .boolLiteral(true))

        case .keywordFalse:
            consume()
            return ASTExpression(span: span(from: start), kind: .boolLiteral(false))

        case .integerLiteral:
            let lit = current
            consume()
            return ASTExpression(span: span(from: start), kind: .abstractIntegerLiteral(lit.integerValue))

        case .integerLiteralSigned:
            let lit = current
            consume()
            return ASTExpression(span: span(from: start), kind: .signed32Literal(Int32(truncatingIfNeeded: lit.integerValue)))

        case .integerLiteralUnsigned:
            let lit = current
            consume()
            return ASTExpression(span: span(from: start), kind: .unsigned32Literal(UInt32(truncatingIfNeeded: lit.integerValue)))

        case .abstractFloatLiteral:
            let lit = current
            consume()
            return ASTExpression(span: span(from: start), kind: .abstractFloatLiteral(lit.floatValue))

        case .floatLiteral:
            let lit = current
            consume()
            return ASTExpression(span: span(from: start), kind: .float32Literal(Float(lit.floatValue)))

        case .halfLiteral:
            if !shaderModule.enabledExtensions.contains(.f16) {
                throw fail("f16 literal used without f16 extension enabled", from: start)
            }
            let lit = current
            consume()
            return ASTExpression(span: span(from: start), kind: .float16Literal(Float16(lit.floatValue)))

        default:
            throw fail("Expected one of '(', a literal, or an identifier", from: start)
        }
    }

    private mutating func parseLHSExpression() throws -> ASTExpression {
        let start = currentPosition
        try enterRecursion(from: start)
        defer { parseDepth &-= 1 }
        if current.type == .and || current.type == .star {
            let op = Self.toUnaryOperation(current)
            consume()
            let expr = try parseLHSExpression()
            return ASTExpression(span: span(from: start), kind: .unary(expr: expr, op: op))
        }
        let base = try parseCoreLHSExpression()
        return try parsePostfixExpression(base: base, start: start)
    }

    private mutating func parseCoreLHSExpression() throws -> ASTExpression {
        let start = currentPosition
        switch current.type {
        case .parenLeft:
            consume()
            let expr = try parseLHSExpression()
            try consumeType(.parenRight, from: start)
            return expr
        case .identifier:
            let ident = try parseIdentifier()
            if current.type == .templateArgsLeft || current.type == .parenLeft {
                let type = try parseTypeNameAfterIdentifier(ident, start: start)
                let arguments = try parseArgumentExpressionList()
                return ASTExpression(span: span(from: start), kind: .call(ASTCallExpressionData(target: type, arguments: arguments)))
            }
            return ASTExpression(span: span(from: start), kind: .identifier(ident))
        default:
            throw fail("Tried to parse the left-hand side of an assignment and failed", from: start)
        }
    }

    private mutating func parseArgumentExpressionList() throws -> [ASTExpression] {
        let start = currentPosition
        try enterRecursion(from: start)
        defer { parseDepth &-= 1 }
        try consumeType(.parenLeft, from: start)
        if current.type == .parenRight {
            consume()
            return []
        }
        var arguments: [ASTExpression] = []
        arguments.reserveCapacity(4)
        while current.type != .parenRight {
            arguments.append(try parseExpression())
            if current.type != .parenRight {
                try consumeType(.comma, from: start)
            }
        }
        consume()
        return arguments
    }
}
