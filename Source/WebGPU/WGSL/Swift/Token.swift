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

enum TokenType: UInt8, Equatable, Hashable, Sendable {
    case invalid
    case endOfFile

    case abstractFloatLiteral
    case integerLiteral
    case integerLiteralSigned
    case integerLiteralUnsigned
    case floatLiteral
    case halfLiteral

    case identifier
    case reservedWord

    // Keywords
    case keywordAlias
    case keywordBreak
    case keywordCase
    case keywordConst
    case keywordConstAssert
    case keywordContinue
    case keywordContinuing
    case keywordDefault
    case keywordDiagnostic
    case keywordDiscard
    case keywordElse
    case keywordEnable
    case keywordFalse
    case keywordFn
    case keywordFor
    case keywordIf
    case keywordLet
    case keywordLoop
    case keywordOverride
    case keywordRequires
    case keywordReturn
    case keywordStruct
    case keywordSwitch
    case keywordTrue
    case keywordVar
    case keywordWhile

    // Punctuation / Operators
    case and
    case andAnd
    case andEq
    case arrow
    case attribute
    case bang
    case bangEq
    case braceLeft
    case braceRight
    case bracketLeft
    case bracketRight
    case colon
    case comma
    case equal
    case eqEq
    case gt
    case gtEq
    case gtGt
    case gtGtEq
    case lt
    case ltEq
    case ltLt
    case ltLtEq
    case minus
    case minusMinus
    case minusEq
    case modulo
    case moduloEq
    case or
    case orOr
    case orEq
    case parenLeft
    case parenRight
    case period
    case plus
    case plusPlus
    case plusEq
    case semicolon
    case slash
    case slashEq
    case star
    case starEq
    case tilde
    case underbar
    case xor
    case xorEq

    case placeholder
    case templateArgsLeft
    case templateArgsRight

    var description: String {
        switch self {
        case .invalid: "Invalid"
        case .endOfFile: "EOF"
        case .abstractFloatLiteral: "AbstractFloatLiteral"
        case .integerLiteral: "IntegerLiteral"
        case .integerLiteralSigned: "IntegerLiteralSigned"
        case .integerLiteralUnsigned: "IntegerLiteralUnsigned"
        case .floatLiteral: "FloatLiteral"
        case .halfLiteral: "HalfLiteral"
        case .identifier: "Identifier"
        case .reservedWord: "ReservedWord"
        case .keywordAlias: "alias"
        case .keywordBreak: "break"
        case .keywordCase: "case"
        case .keywordConst: "const"
        case .keywordConstAssert: "const_assert"
        case .keywordContinue: "continue"
        case .keywordContinuing: "continuing"
        case .keywordDefault: "default"
        case .keywordDiagnostic: "diagnostic"
        case .keywordDiscard: "discard"
        case .keywordElse: "else"
        case .keywordEnable: "enable"
        case .keywordFalse: "false"
        case .keywordFn: "fn"
        case .keywordFor: "for"
        case .keywordIf: "if"
        case .keywordLet: "let"
        case .keywordLoop: "loop"
        case .keywordOverride: "override"
        case .keywordRequires: "requires"
        case .keywordReturn: "return"
        case .keywordStruct: "struct"
        case .keywordSwitch: "switch"
        case .keywordTrue: "true"
        case .keywordVar: "var"
        case .keywordWhile: "while"
        case .and: "&"
        case .andAnd: "&&"
        case .andEq: "&="
        case .arrow: "->"
        case .attribute: "@"
        case .bang: "!"
        case .bangEq: "!="
        case .bracketLeft: "["
        case .bracketRight: "]"
        case .braceLeft: "{"
        case .braceRight: "}"
        case .colon: ":"
        case .comma: ","
        case .equal: "="
        case .eqEq: "=="
        case .templateArgsRight, .gt: ">"
        case .gtEq: ">="
        case .gtGt: ">>"
        case .gtGtEq: ">>="
        case .templateArgsLeft, .lt: "<"
        case .ltEq: "<="
        case .ltLt: "<<"
        case .ltLtEq: "<<="
        case .minus: "-"
        case .minusMinus: "--"
        case .minusEq: "-="
        case .modulo: "%"
        case .moduloEq: "%="
        case .or: "|"
        case .orOr: "||"
        case .orEq: "|="
        case .plus: "+"
        case .plusPlus: "++"
        case .plusEq: "+="
        case .period: "."
        case .parenLeft: "("
        case .parenRight: ")"
        case .semicolon: ";"
        case .slash: "/"
        case .slashEq: "/="
        case .star: "*"
        case .starEq: "*="
        case .tilde: "~"
        case .underbar: "_"
        case .xor: "^"
        case .xorEq: "^="
        case .placeholder: "<placeholder>"
        }
    }
}

/// Trivially-copyable (POD, zero-ARC) token representation.
///
/// Identifiers store an index into the Lexer's side `identifiers: [String]` table.
struct Token: Sendable {
    var span: SourceSpan
    var payloadBits: UInt64
    var type: TokenType

    @inline(__always)
    init(_ type: TokenType, position: SourcePosition, length: UInt32, payloadBits: UInt64 = 0) {
        self.span = SourceSpan(line: position.line, lineOffset: position.lineOffset, offset: position.offset, length: length)
        self.payloadBits = payloadBits
        self.type = type
    }

    @inline(__always)
    var integerValue: Int64 {
        Int64(bitPattern: payloadBits)
    }

    @inline(__always)
    var floatValue: Double {
        Double(bitPattern: payloadBits)
    }

    @inline(__always)
    var identifierIndex: Int {
        Int(payloadBits)
    }
}
