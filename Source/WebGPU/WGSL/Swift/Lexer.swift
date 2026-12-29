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

enum WGSLSourceBuffer: Hashable, Sendable {
    case latin1(ContiguousArray<UInt8>)
    case utf16(ContiguousArray<UInt16>)

    static func == (lhs: WGSLSourceBuffer, rhs: WGSLSourceBuffer) -> Bool {
        switch (lhs, rhs) {
        case (.latin1(let a), .latin1(let b)):
            return a == b
        case (.utf16(let a), .utf16(let b)):
            return a == b
        default:
            return false
        }
    }

    func hash(into hasher: inout Hasher) {
        switch self {
        case .latin1(let arr):
            hasher.combine(UInt8(0))
            let span = arr.span
            let count = span.count
            hasher.combine(count)
            var i = 0
            while i &+ 8 <= count {
                let word =
                    UInt64(span[i])
                    | (UInt64(span[i &+ 1]) &<< 8)
                    | (UInt64(span[i &+ 2]) &<< 16)
                    | (UInt64(span[i &+ 3]) &<< 24)
                    | (UInt64(span[i &+ 4]) &<< 32)
                    | (UInt64(span[i &+ 5]) &<< 40)
                    | (UInt64(span[i &+ 6]) &<< 48)
                    | (UInt64(span[i &+ 7]) &<< 56)
                hasher.combine(word)
                i &+= 8
            }
            while i < count {
                hasher.combine(span[i])
                i &+= 1
            }
        case .utf16(let arr):
            hasher.combine(UInt8(1))
            let span = arr.span
            let count = span.count
            hasher.combine(count)
            var i = 0
            while i &+ 4 <= count {
                let word =
                    UInt64(span[i])
                    | (UInt64(span[i &+ 1]) &<< 16)
                    | (UInt64(span[i &+ 2]) &<< 32)
                    | (UInt64(span[i &+ 3]) &<< 48)
                hasher.combine(word)
                i &+= 4
            }
            while i < count {
                hasher.combine(span[i])
                i &+= 1
            }
        }
    }

    var count: Int {
        switch self {
        case .latin1(let arr): arr.count
        case .utf16(let arr): arr.count
        }
    }

    @inline(__always)
    func codeUnit(at index: Int) -> UInt16 {
        switch self {
        case .latin1(let arr): UInt16(arr[index])
        case .utf16(let arr): arr[index]
        }
    }

    func substring(from start: Int, length: Int) -> String {
        switch self {
        case .latin1(let arr):
            let end = start + length
            var isASCII = true
            var i = start
            while i < end {
                if arr[i] >= 0x80 {
                    isASCII = false
                    break
                }
                i &+= 1
            }
            if isASCII {
                return String(decoding: arr[start..<end], as: UTF8.self)
            }
            var scalars = String.UnicodeScalarView()
            scalars.reserveCapacity(length)
            for j in start..<end {
                scalars.append(Unicode.Scalar(arr[j]))
            }
            return String(scalars)
        case .utf16(let arr):
            return String(decoding: arr[start..<(start + length)], as: UTF16.self)
        }
    }

    func asciiString(from start: Int, length: Int) -> String {
        switch self {
        case .latin1(let arr):
            return String(decoding: arr[start..<(start + length)], as: UTF8.self)
        case .utf16(let arr):
            var bytes = ContiguousArray<UInt8>()
            bytes.reserveCapacity(length)
            for i in start..<(start + length) {
                bytes.append(UInt8(truncatingIfNeeded: arr[i]))
            }
            return String(decoding: bytes, as: UTF8.self)
        }
    }

    var isUTF16: Bool {
        if case .utf16 = self { return true }
        return false
    }
}

struct Lexer {
    private let source: WGSLSourceBuffer
    private let latin1: ContiguousArray<UInt8>?
    private let totalCount: Int
    private var index: Int = 0
    private var current: UInt16 = 0
    private var currentPosition = SourcePosition.start
    private var tokenStartingPosition = SourcePosition.zero
    private var identifiers: [ExactString] = []

    init(source: WGSLSourceBuffer, identifiers: [ExactString] = []) {
        self.source = source
        if case .latin1(let arr) = source {
            self.latin1 = arr
        } else {
            self.latin1 = nil
        }
        self.totalCount = source.count
        self.identifiers = identifiers
        if totalCount > 0 {
            self.current = source.codeUnit(at: 0)
        }
    }

    mutating func takeIdentifiers() -> [ExactString] {
        var out: [ExactString] = []
        swap(&out, &identifiers)
        return out
    }

    static let keywords: [String: TokenType] = [
        "_": .underbar,
        "alias": .keywordAlias,
        "break": .keywordBreak,
        "case": .keywordCase,
        "const": .keywordConst,
        "const_assert": .keywordConstAssert,
        "continue": .keywordContinue,
        "continuing": .keywordContinuing,
        "default": .keywordDefault,
        "diagnostic": .keywordDiagnostic,
        "discard": .keywordDiscard,
        "else": .keywordElse,
        "enable": .keywordEnable,
        "false": .keywordFalse,
        "fn": .keywordFn,
        "for": .keywordFor,
        "if": .keywordIf,
        "let": .keywordLet,
        "loop": .keywordLoop,
        "override": .keywordOverride,
        "requires": .keywordRequires,
        "return": .keywordReturn,
        "struct": .keywordStruct,
        "switch": .keywordSwitch,
        "true": .keywordTrue,
        "var": .keywordVar,
        "while": .keywordWhile,
    ]

    // https://www.w3.org/TR/WGSL/#reserved-words
    static let reservedWords: Set<String> = [
        "NULL", "Self", "abstract", "active", "alignas", "alignof", "as", "asm",
        "asm_fragment", "async", "attribute", "auto", "await", "become", "cast",
        "catch", "class", "co_await", "co_return", "co_yield", "coherent",
        "column_major", "common", "compile", "compile_fragment", "concept",
        "const_cast", "consteval", "constexpr", "constinit", "crate", "debugger",
        "decltype", "delete", "demote", "demote_to_helper", "do", "dynamic_cast",
        "enum", "explicit", "export", "extends", "extern", "external",
        "fallthrough", "filter", "final", "finally", "friend", "from", "fxgroup",
        "get", "goto", "groupshared", "highp", "impl", "implements", "import",
        "inline", "instanceof", "interface", "layout", "lowp", "macro",
        "macro_rules", "match", "mediump", "meta", "mod", "module", "move",
        "mut", "mutable", "namespace", "new", "nil", "noexcept", "noinline",
        "nointerpolation", "non_coherent", "noncoherent", "noperspective",
        "null", "nullptr", "of", "operator", "package", "packoffset",
        "partition", "pass", "patch", "pixelfragment", "precise", "precision",
        "premerge", "priv", "protected", "pub", "public", "readonly", "ref",
        "regardless", "register", "reinterpret_cast", "require", "resource",
        "restrict", "self", "set", "shared", "sizeof", "smooth", "snorm",
        "static", "static_assert", "static_cast", "std", "subroutine", "super",
        "target", "template", "this", "thread_local", "throw", "trait", "try",
        "type", "typedef", "typeid", "typename", "typeof", "union", "unless",
        "unorm", "unsafe", "unsized", "use", "using", "varying", "virtual",
        "volatile", "wgsl", "where", "with", "writeonly", "yield",
    ]

    private static let maxKeywordOrReservedWordLength = 16 // "reinterpret_cast", "demote_to_helper", "compile_fragment"

    static let keywordOrReservedTable: [ExactString: TokenType] = buildKeywordOrReservedTable()

    static func buildKeywordOrReservedTable() -> [ExactString: TokenType] {
        var table: [ExactString: TokenType] = [:]
        table.reserveCapacity(keywords.count + reservedWords.count)
        for (k, v) in keywords {
            table[ExactString(k)] = v
        }
        for w in reservedWords {
            table[ExactString(w)] = .reservedWord
        }
        return table
    }

    @inline(__always)
    private static func isASCIIIdentContinueByte(_ b: UInt8) -> Bool {
        (b >= 0x61 && b <= 0x7A) || (b >= 0x41 && b <= 0x5A) || (b >= 0x30 && b <= 0x39) || b == 0x5F
    }

    @inline(__always)
    private static func isASCIIIdentStartByte(_ b: UInt8) -> Bool {
        (b >= 0x61 && b <= 0x7A) || (b >= 0x41 && b <= 0x5A) || b == 0x5F
    }

    @inline(__always)
    private static func canStartKeywordOrReserved(_ firstUnit: UInt16) -> Bool {
        (firstUnit >= 0x61 && firstUnit <= 0x7A) || firstUnit == 0x4E || firstUnit == 0x53 // 'a'..'z', 'N' ("NULL"), 'S' ("Self")
    }

    @inline(__always)
    private static func packBytesLE(_ latin1: ContiguousArray<UInt8>, start: Int, len: Int) -> UInt64 {
        let s = latin1.span
        switch len {
        case 2:
            return UInt64(s[start]) | (UInt64(s[start &+ 1]) &<< 8)
        case 3:
            return UInt64(s[start]) | (UInt64(s[start &+ 1]) &<< 8) | (UInt64(s[start &+ 2]) &<< 16)
        case 4:
            return UInt64(s[start]) | (UInt64(s[start &+ 1]) &<< 8) | (UInt64(s[start &+ 2]) &<< 16) | (UInt64(s[start &+ 3]) &<< 24)
        case 5:
            return UInt64(s[start]) | (UInt64(s[start &+ 1]) &<< 8) | (UInt64(s[start &+ 2]) &<< 16) | (UInt64(s[start &+ 3]) &<< 24)
                | (UInt64(s[start &+ 4]) &<< 32)
        case 6:
            return UInt64(s[start]) | (UInt64(s[start &+ 1]) &<< 8) | (UInt64(s[start &+ 2]) &<< 16) | (UInt64(s[start &+ 3]) &<< 24)
                | (UInt64(s[start &+ 4]) &<< 32) | (UInt64(s[start &+ 5]) &<< 40)
        case 7:
            return UInt64(s[start]) | (UInt64(s[start &+ 1]) &<< 8) | (UInt64(s[start &+ 2]) &<< 16) | (UInt64(s[start &+ 3]) &<< 24)
                | (UInt64(s[start &+ 4]) &<< 32) | (UInt64(s[start &+ 5]) &<< 40) | (UInt64(s[start &+ 6]) &<< 48)
        case 8:
            return UInt64(s[start]) | (UInt64(s[start &+ 1]) &<< 8) | (UInt64(s[start &+ 2]) &<< 16) | (UInt64(s[start &+ 3]) &<< 24)
                | (UInt64(s[start &+ 4]) &<< 32) | (UInt64(s[start &+ 5]) &<< 40) | (UInt64(s[start &+ 6]) &<< 48)
                | (UInt64(s[start &+ 7]) &<< 56)
        default:
            var v: UInt64 = 0
            var i = 0
            while i < len {
                v |= UInt64(s[start &+ i]) &<< (UInt64(i) &* 8)
                i &+= 1
            }
            return v
        }
    }

    @inline(__always)
    private static func matchShortKeywordOrReserved(_ packed: UInt64) -> TokenType? {
        switch packed {
        // WGSL keywords (len 2..8):
        case 0x0000_0073_6169_6C61: return .keywordAlias // alias
        case 0x0000_006B_6165_7262: return .keywordBreak // break
        case 0x0000_0000_6573_6163: return .keywordCase // case
        case 0x0000_0074_736E_6F63: return .keywordConst // const
        case 0x6575_6E69_746E_6F63: return .keywordContinue // continue
        case 0x0074_6C75_6166_6564: return .keywordDefault // default
        case 0x0064_7261_6373_6964: return .keywordDiscard // discard
        case 0x0000_0000_6573_6C65: return .keywordElse // else
        case 0x0000_656C_6261_6E65: return .keywordEnable // enable
        case 0x0000_0065_736C_6166: return .keywordFalse // false
        case 0x0000_0000_0000_6E66: return .keywordFn // fn
        case 0x0000_0000_0072_6F66: return .keywordFor // for
        case 0x0000_0000_0000_6669: return .keywordIf // if
        case 0x0000_0000_0074_656C: return .keywordLet // let
        case 0x0000_0000_706F_6F6C: return .keywordLoop // loop
        case 0x6564_6972_7265_766F: return .keywordOverride // override
        case 0x7365_7269_7571_6572: return .keywordRequires // requires
        case 0x0000_6E72_7574_6572: return .keywordReturn // return
        case 0x0000_7463_7572_7473: return .keywordStruct // struct
        case 0x0000_6863_7469_7773: return .keywordSwitch // switch
        case 0x0000_0000_6575_7274: return .keywordTrue // true
        case 0x0000_0000_0072_6176: return .keywordVar // var
        case 0x0000_0065_6C69_6877: return .keywordWhile // while
        // Reserved words (len 2..8):
        case 0x666F, 0x6F64, 0x7361: return .reservedWord // of, do, as
        case 0x627570, 0x646F6D, 0x647473: return .reservedWord // pub, mod, std
        case 0x657375, 0x666572, 0x6C696E: return .reservedWord // use, ref, nil
        case 0x6D7361, 0x746567, 0x746573: return .reservedWord // asm, get, set
        case 0x74756D, 0x77656E, 0x797274: return .reservedWord // mut, new, try
        case 0x6174_656D, 0x6570_7974, 0x6576_6F6D: return .reservedWord // meta, type, move
        case 0x666C_6573, 0x6874_6977, 0x6C6C_756E: return .reservedWord // self, with, null
        case 0x6C70_6D69, 0x6C73_6777, 0x6D6F_7266: return .reservedWord // impl, wgsl, from
        case 0x6D75_6E65, 0x6F74_6F67, 0x6F74_7561: return .reservedWord // enum, goto, auto
        case 0x7077_6F6C, 0x7369_6874, 0x7373_6170: return .reservedWord // lowp, this, pass
        case 0x7473_6163, 0x7669_7270, 0x63_6E79_7361: return .reservedWord // cast, priv, async
        case 0x64_6C65_6979, 0x65_7265_6877, 0x65_7461_7263: return .reservedWord // yield, where, crate
        case 0x67_6E69_7375, 0x68_6374_6163, 0x68_6374_616D: return .reservedWord // using, catch, match
        case 0x68_6374_6170, 0x6C_616E_6966, 0x6D_726F_6E73: return .reservedWord // patch, final, snorm
        case 0x6D_726F_6E75, 0x6E_6F69_6E75, 0x6F_7263_616D: return .reservedWord // unorm, union, macro
        case 0x70_6867_6968, 0x72_6570_7573, 0x73_7361_6C63: return .reservedWord // highp, super, class
        case 0x74_6961_7274, 0x74_6961_7761, 0x77_6F72_6874: return .reservedWord // trait, await, throw
        case 0x6369_6C62_7570, 0x6369_7461_7473, 0x6465_7261_6873: return .reservedWord // public, static, shared
        case 0x6469_6570_7974, 0x646E_6569_7266, 0x6566_6173_6E75: return .reservedWord // typeid, friend, un-safe
        case 0x656C_7564_6F6D, 0x656D_6F63_6562, 0x656E_696C_6E69: return .reservedWord // module, become, inline
        case 0x6574_656C_6564, 0x6574_6F6D_6564, 0x6576_6974_6361: return .reservedWord // delete, demote, active
        case 0x666F_6570_7974, 0x666F_657A_6973, 0x6874_6F6F_6D73: return .reservedWord // typeof, sizeof, smooth
        case 0x6E6F_6D6D_6F63, 0x6E72_6574_7865, 0x7265_746C_6966: return .reservedWord // common, extern, filter
        case 0x7373_656C_6E75, 0x7465_6772_6174, 0x7472_6F70_6D69: return .reservedWord // unless, target, import
        case 0x7472_6F70_7865, 0x7475_6F79_616C, 0x64_657A_6973_6E75: return .reservedWord // export, layout, unsized
        case 0x65_6761_6B63_6170, 0x65_6C62_6174_756D, 0x65_6C69_706D_6F63: return .reservedWord // package, mutable, compile
        case 0x65_7269_7571_6572, 0x65_7369_6365_7270, 0x66_6564_6570_7974: return .reservedWord // require, precise, typedef
        case 0x66_6F6E_6769_6C61, 0x67_6E69_7972_6176, 0x6C_6175_7472_6976: return .reservedWord // alignof, varying, virtual
        case 0x70_6D75_6964_656D, 0x70_756F_7267_7866, 0x72_7470_6C6C_756E: return .reservedWord // mediump, fxgroup, nullptr
        case 0x73_616E_6769_6C61, 0x73_646E_6574_7865, 0x74_7065_636E_6F63: return .reservedWord // alignas, extends, concept
        case 0x79_6C6C_616E_6966, 0x646C_6569_795F_6F63, 0x6563_7275_6F73_6572: return .reservedWord // finally, co_yield, resource
        case 0x6567_7265_6D65_7270, 0x656C_6974_616C_6F76, 0x656D_616E_6570_7974: return .reservedWord // premerge, volatile, typename
        case 0x656E_696C_6E69_6F6E, 0x6570_7974_6C63_6564, 0x6574_616C_706D_6574: return .reservedWord // noinline, decltype, template
        case 0x6C61_6E72_6574_7865, 0x7265_6767_7562_6564, 0x7265_7473_6967_6572: return .reservedWord // external, debugger, register
        case 0x726F_7461_7265_706F, 0x7463_6172_7473_6261, 0x7463_6972_7473_6572: return .reservedWord // operator, abstract, restrict
        case 0x7469_6177_615F_6F63, 0x7469_6369_6C70_7865, 0x746E_6572_6568_6F63: return .reservedWord // co_await, explicit, coherent
        case 0x7470_6563_7865_6F6E, 0x796C_6E6F_6461_6572: return .reservedWord // noexcept, readonly
        default: return nil
        }
    }

    @inline(__always)
    private static func matchLongKeywordOrReserved(_ lo: UInt64, _ hi: UInt64) -> TokenType? {
        switch lo {
        case 0x7361_5F74_736E_6F63: return hi == 0x7472_6573 ? .keywordConstAssert : nil // const_assert
        case 0x6975_6E69_746E_6F63: return hi == 0x676E ? .keywordContinuing : nil // continuing
        case 0x7473_6F6E_6761_6964: return hi == 0x6369 ? .keywordDiagnostic : nil // diagnostic
        case 0x6761_7266_5F6D_7361: return hi == 0x746E_656D ? .reservedWord : nil // asm_fragment
        case 0x7475_6269_7274_7461: return hi == 0x65 ? .reservedWord : nil // attribute
        case 0x7275_7465_725F_6F63: return hi == 0x6E ? .reservedWord : nil // co_return
        case 0x6D5F_6E6D_756C_6F63: return hi == 0x726F_6A61 ? .reservedWord : nil // column_major
        case 0x5F65_6C69_706D_6F63: return hi == 0x746E_656D_6761_7266 ? .reservedWord : nil // compile_fragment
        case 0x6163_5F74_736E_6F63: return hi == 0x7473 ? .reservedWord : nil // const_cast
        case 0x6176_6574_736E_6F63: return hi == 0x6C ? .reservedWord : nil // consteval
        case 0x7078_6574_736E_6F63: return hi == 0x72 ? .reservedWord : nil // constexpr
        case 0x696E_6974_736E_6F63: return hi == 0x74 ? .reservedWord : nil // constinit
        case 0x745F_6574_6F6D_6564: return hi == 0x7265_706C_6568_5F6F ? .reservedWord : nil // demote_to_helper
        case 0x5F63_696D_616E_7964: return hi == 0x7473_6163 ? .reservedWord : nil // dynamic_cast
        case 0x6F72_6874_6C6C_6166: return hi == 0x686775 ? .reservedWord : nil // fallthrough
        case 0x6168_7370_756F_7267: return hi == 0x646572 ? .reservedWord : nil // groupshared
        case 0x6E65_6D65_6C70_6D69: return hi == 0x7374 ? .reservedWord : nil // implements
        case 0x6563_6E61_7473_6E69: return hi == 0x666F ? .reservedWord : nil // instanceof
        case 0x6361_6672_6574_6E69: return hi == 0x65 ? .reservedWord : nil // interface
        case 0x7572_5F6F_7263_616D: return hi == 0x73656C ? .reservedWord : nil // macro_rules
        case 0x6361_7073_656D_616E: return hi == 0x65 ? .reservedWord : nil // namespace
        case 0x7072_6574_6E69_6F6E: return hi == 0x6E_6F69_7461_6C6F ? .reservedWord : nil // nointerpolation
        case 0x6568_6F63_5F6E_6F6E: return hi == 0x746E_6572 ? .reservedWord : nil // non_coherent
        case 0x7265_686F_636E_6F6E: return hi == 0x746E65 ? .reservedWord : nil // noncoherent
        case 0x6570_7372_6570_6F6E: return hi == 0x65_7669_7463 ? .reservedWord : nil // noperspective
        case 0x7366_666F_6B63_6170: return hi == 0x7465 ? .reservedWord : nil // packoffset
        case 0x6F69_7469_7472_6170: return hi == 0x6E ? .reservedWord : nil // partition
        case 0x6172_666C_6578_6970: return hi == 0x74_6E65_6D67 ? .reservedWord : nil // pixelfragment
        case 0x6F69_7369_6365_7270: return hi == 0x6E ? .reservedWord : nil // precision
        case 0x6574_6365_746F_7270: return hi == 0x64 ? .reservedWord : nil // protected
        case 0x656C_6472_6167_6572: return hi == 0x7373 ? .reservedWord : nil // regardless
        case 0x7072_6574_6E69_6572: return hi == 0x7473_6163_5F74_6572 ? .reservedWord : nil // reinterpret_cast
        case 0x615F_6369_7461_7473: return hi == 0x74_7265_7373 ? .reservedWord : nil // static_assert
        case 0x635F_6369_7461_7473: return hi == 0x747361 ? .reservedWord : nil // static_cast
        case 0x6974_756F_7262_7573: return hi == 0x656E ? .reservedWord : nil // subroutine
        case 0x6C5F_6461_6572_6874: return hi == 0x6C61_636F ? .reservedWord : nil // thread_local
        case 0x6C6E_6F65_7469_7277: return hi == 0x79 ? .reservedWord : nil // writeonly
        default: return nil
        }
    }

    @inline(__always)
    private static func matchCommonIdentifier(_ packed: UInt64) -> String? {
        switch packed {
        case 0x323366: return "f32"
        case 0x323375: return "u32"
        case 0x323369: return "i32"
        case 0x363166: return "f16"
        case 0x6C6F_6F62: return "bool"
        case 0x3263_6576: return "vec2"
        case 0x3363_6576: return "vec3"
        case 0x3463_6576: return "vec4"
        case 0x66_3263_6576: return "vec2f"
        case 0x66_3363_6576: return "vec3f"
        case 0x66_3463_6576: return "vec4f"
        case 0x75_3263_6576: return "vec2u"
        case 0x75_3363_6576: return "vec3u"
        case 0x75_3463_6576: return "vec4u"
        case 0x69_3263_6576: return "vec2i"
        case 0x69_3363_6576: return "vec3i"
        case 0x69_3463_6576: return "vec4i"
        case 0x3278_3274_616D: return "mat2x2"
        case 0x3378_3374_616D: return "mat3x3"
        case 0x3478_3474_616D: return "mat4x4"
        case 0x79_6172_7261: return "array"
        case 0x727470: return "ptr"
        case 0x70_756F_7267: return "group"
        case 0x67_6E69_646E_6962: return "binding"
        case 0x6E6F_6974_6163_6F6C: return "location"
        case 0x6E_6974_6C69_7562: return "builtin"
        case 0x65_6761_726F_7473: return "storage"
        case 0x6D_726F_6669_6E75: return "uniform"
        case 0x65_7461_7669_7270: return "private"
        case 0x6E6F_6974_636E_7566: return "function"
        case 0x6461_6572: return "read"
        case 0x65_7469_7277: return "write"
        case 0x65_7475_706D_6F63: return "compute"
        case 0x746E_656D_6761_7266: return "fragment"
        case 0x7865_7472_6576: return "vertex"
        case 0x6E69_616D: return "main"
        case 0x78696D: return "mix"
        case 0x616D66: return "fma"
        case 0x736261: return "abs"
        case 0x6E696D: return "min"
        case 0x78616D: return "max"
        case 0x70_6D61_6C63: return "clamp"
        case 0x7463_656C_6573: return "select"
        case 0x746F64: return "dot"
        case 0x61: return "a"
        case 0x62: return "b"
        case 0x63: return "c"
        case 0x64: return "d"
        case 0x69: return "i"
        case 0x6A: return "j"
        case 0x6B: return "k"
        case 0x70: return "p"
        case 0x72: return "r"
        case 0x76: return "v"
        case 0x78: return "x"
        case 0x79: return "y"
        case 0x7A: return "z"
        case 0x77: return "w"
        default: return nil
        }
    }

    mutating func lex(into tokens: inout ContiguousArray<Token>) -> Bool {
        let estTokens = min(max(totalCount / 4, 32), 65536)
        if tokens.capacity < estTokens {
            tokens.reserveCapacity(estTokens)
        }
        let estIdents = estTokens / 3
        if identifiers.capacity < estIdents {
            identifiers.reserveCapacity(estIdents)
        }
        var hasLessThan = false

        while true {
            let token = nextToken()
            let tokenType = token.type
            tokens.append(token)
            switch tokenType {
            case .lt:
                hasLessThan = true
            case .gtGtEq:
                tokens.append(makeToken(.placeholder))
                tokens.append(makeToken(.placeholder))
            case .gtGt, .gtEq, .minusMinus:
                tokens.append(makeToken(.placeholder))
            default:
                break
            }
            if tokenType == .endOfFile || tokenType == .invalid {
                break
            }
        }
        return hasLessThan
    }

    @inline(__always)
    private var isAtEndOfFile: Bool {
        index >= totalCount
    }

    @inline(__always)
    private var currentTokenLength: UInt32 {
        currentPosition.offset - tokenStartingPosition.offset
    }

    @inline(__always)
    private func makeToken(_ type: TokenType) -> Token {
        Token(type, position: tokenStartingPosition, length: currentTokenLength)
    }

    @inline(__always)
    private func makeIntegerToken(_ type: TokenType, _ value: Int64) -> Token {
        Token(type, position: tokenStartingPosition, length: currentTokenLength, payloadBits: UInt64(bitPattern: value))
    }

    @inline(__always)
    private func makeFloatToken(_ type: TokenType, _ value: Double) -> Token {
        Token(type, position: tokenStartingPosition, length: currentTokenLength, payloadBits: value.bitPattern)
    }

    @inline(__always)
    private mutating func makeIdentifierToken(_ ident: ExactString) -> Token {
        let idx = UInt64(identifiers.count)
        identifiers.append(ident)
        return Token(.identifier, position: tokenStartingPosition, length: currentTokenLength, payloadBits: idx)
    }

    @inline(__always)
    @discardableResult
    private mutating func shift(_ count: Int = 1) -> UInt16 {
        let last = current
        let nextIdx = index &+ count
        index = nextIdx
        currentPosition.offset &+= UInt32(count)
        currentPosition.lineOffset &+= UInt32(count)
        if nextIdx < totalCount {
            if let latin1 {
                current = UInt16(latin1[nextIdx])
            } else {
                current = source.codeUnit(at: nextIdx)
            }
        } else {
            current = 0
        }
        return last
    }

    @inline(__always)
    private func peek(_ offset: Int = 0) -> UInt16 {
        let target = index &+ offset
        if target >= totalCount {
            return 0
        }
        if let latin1 {
            return UInt16(latin1[target])
        }
        return source.codeUnit(at: target)
    }

    @inline(__always)
    private mutating func newLine() {
        currentPosition.line &+= 1
        currentPosition.lineOffset = 0
    }

    @inline(__always)
    private static func isASCIIDigit(_ c: UInt16) -> Bool {
        c >= 0x30 && c <= 0x39
    }

    @inline(__always)
    private static func isASCIIHexDigit(_ c: UInt16) -> Bool {
        (c >= 0x30 && c <= 0x39) || (c >= 0x41 && c <= 0x46) || (c >= 0x61 && c <= 0x66)
    }

    @inline(__always)
    private static func isASCIIAlpha(_ c: UInt16) -> Bool {
        (c >= 0x41 && c <= 0x5A) || (c >= 0x61 && c <= 0x7A)
    }

    @inline(__always)
    private static func isASCIIAlphanumeric(_ c: UInt16) -> Bool {
        isASCIIAlpha(c) || isASCIIDigit(c)
    }

    @inline(__always)
    private static func isLineBreak(_ c: UInt16) -> Bool {
        c == 0x0A || c == 0x0B || c == 0x0C || c == 0x0D || c == 0x85 || c == 0x2028 || c == 0x2029
    }

    @inline(__always)
    private func isWhitespace(_ c: UInt16) -> Bool {
        if c == 0x20 || (c >= 0x09 && c <= 0x0D) || c == 0x85 {
            return true
        }
        if source.isUTF16 {
            return c == 0x200E || c == 0x200F || c == 0x2028 || c == 0x2029
        }
        return false
    }

    private func decodeScalarAtCurrent() -> (Unicode.Scalar, Int)? {
        if index >= totalCount {
            return nil
        }
        let unit = current
        if !source.isUTF16 {
            guard let scalar = Unicode.Scalar(unit) else {
                return nil
            }
            return (scalar, 1)
        }
        // Handle UTF-16 surrogate pairs
        if unit >= 0xD800 && unit <= 0xDBFF {
            if index + 1 < totalCount {
                let low = source.codeUnit(at: index + 1)
                if low >= 0xDC00 && low <= 0xDFFF {
                    let cp = 0x10000 + ((UInt32(unit - 0xD800) << 10) | UInt32(low - 0xDC00))
                    if let scalar = Unicode.Scalar(cp) {
                        return (scalar, 2)
                    }
                }
            }
            return nil
        }
        if unit >= 0xDC00 && unit <= 0xDFFF {
            return nil
        }
        guard let scalar = Unicode.Scalar(unit) else {
            return nil
        }
        return (scalar, 1)
    }

    private func identifierStartLength() -> Int {
        if Self.isASCIIAlpha(current) || current == 0x5F { // '_'
            return 1
        }
        if current < 0x80 {
            return 0
        }
        guard let (scalar, len) = decodeScalarAtCurrent() else {
            return 0
        }
        return scalar.properties.isXIDStart ? len : 0
    }

    private func identifierContinueLength() -> Int {
        if Self.isASCIIAlphanumeric(current) || current == 0x5F { // '_'
            return 1
        }
        if current < 0x80 {
            return 0
        }
        guard let (scalar, len) = decodeScalarAtCurrent() else {
            return 0
        }
        return (scalar.properties.isXIDContinue || scalar.properties.isXIDStart) ? len : 0
    }

    private mutating func skipBlockComments() -> Bool {
        shift(2) // '/*'
        var depth = 1
        while !isAtEndOfFile {
            let ch = shift()
            if ch == 0 {
                return false
            }
            if ch == 0x2F && peek() == 0x2A { // '/*'
                shift()
                depth += 1
            } else if ch == 0x2A && peek() == 0x2F { // '*/'
                shift()
                depth -= 1
                if depth == 0 {
                    return true
                }
            } else if ch == 0x0A { // '\n'
                newLine()
            }
        }
        return false
    }

    private mutating func skipLineComment() -> Bool {
        while !isAtEndOfFile && !Self.isLineBreak(peek()) {
            if peek() == 0 {
                return false
            }
            shift()
        }
        return true
    }

    private mutating func skipWhitespaceAndComments() -> Bool {
        if let latin1 {
            var i = index
            let n = totalCount
            while i < n {
                let b = latin1[i]
                if b == 0x20 || b == 0x09 || b == 0x0B || b == 0x0C || b == 0x0D || b == 0x85 {
                    i &+= 1
                    currentPosition.offset &+= 1
                    currentPosition.lineOffset &+= 1
                } else if b == 0x0A {
                    i &+= 1
                    currentPosition.offset &+= 1
                    currentPosition.line &+= 1
                    currentPosition.lineOffset = 0
                } else if b == 0x2F && i &+ 1 < n {
                    let next = latin1[i &+ 1]
                    guard next == 0x2F || next == 0x2A else {
                        break
                    }
                    index = i
                    current = 0x2F
                    if next == 0x2F {
                        if !skipLineComment() { return false }
                    } else {
                        if !skipBlockComments() { return false }
                    }
                    i = index
                } else {
                    break
                }
            }
            index = i
            current = i < n ? UInt16(latin1[i]) : 0
            return true
        }
        while !isAtEndOfFile {
            if isWhitespace(current) {
                if shift() == 0x0A {
                    newLine()
                }
            } else if current == 0x2F { // '/'
                let next = peek(1)
                if next == 0x2F { // '/'
                    if !skipLineComment() {
                        return false
                    }
                } else if next == 0x2A { // '*'
                    if !skipBlockComments() {
                        return false
                    }
                } else {
                    break
                }
            } else {
                break
            }
        }
        return true
    }

    private mutating func nextToken() -> Token {
        if !skipWhitespaceAndComments() {
            return makeToken(.invalid)
        }

        tokenStartingPosition = currentPosition

        if isAtEndOfFile {
            return makeToken(.endOfFile)
        }

        switch current {
        case 0x21: // '!'
            shift()
            if current == 0x3D {
                shift()
                return makeToken(.bangEq)
            }
            return makeToken(.bang)
        case 0x25: // '%'
            shift()
            if current == 0x3D {
                shift()
                return makeToken(.moduloEq)
            }
            return makeToken(.modulo)
        case 0x26: // '&'
            shift()
            if current == 0x26 {
                shift()
                return makeToken(.andAnd)
            }
            if current == 0x3D {
                shift()
                return makeToken(.andEq)
            }
            return makeToken(.and)
        case 0x28: // '('
            shift()
            return makeToken(.parenLeft)
        case 0x29: // ')'
            shift()
            return makeToken(.parenRight)
        case 0x7B: // '{'
            shift()
            return makeToken(.braceLeft)
        case 0x7D: // '}'
            shift()
            return makeToken(.braceRight)
        case 0x5B: // '['
            shift()
            return makeToken(.bracketLeft)
        case 0x5D: // ']'
            shift()
            return makeToken(.bracketRight)
        case 0x3A: // ':'
            shift()
            return makeToken(.colon)
        case 0x2C: // ','
            shift()
            return makeToken(.comma)
        case 0x3B: // ';'
            shift()
            return makeToken(.semicolon)
        case 0x3D: // '='
            shift()
            if current == 0x3D {
                shift()
                return makeToken(.eqEq)
            }
            return makeToken(.equal)
        case 0x3E: // '>'
            shift()
            if current == 0x3D {
                shift()
                return makeToken(.gtEq)
            }
            if current == 0x3E {
                shift()
                if current == 0x3D {
                    shift()
                    return makeToken(.gtGtEq)
                }
                return makeToken(.gtGt)
            }
            return makeToken(.gt)
        case 0x3C: // '<'
            shift()
            if current == 0x3D {
                shift()
                return makeToken(.ltEq)
            }
            if current == 0x3C {
                shift()
                if current == 0x3D {
                    shift()
                    return makeToken(.ltLtEq)
                }
                return makeToken(.ltLt)
            }
            return makeToken(.lt)
        case 0x40: // '@'
            shift()
            return makeToken(.attribute)
        case 0x2A: // '*'
            shift()
            if current == 0x3D {
                shift()
                return makeToken(.starEq)
            }
            return makeToken(.star)
        case 0x2F: // '/'
            shift()
            if current == 0x3D {
                shift()
                return makeToken(.slashEq)
            }
            return makeToken(.slash)
        case 0x2D: // '-'
            shift()
            if current == 0x3E {
                shift()
                return makeToken(.arrow)
            }
            if current == 0x2D {
                shift()
                return makeToken(.minusMinus)
            }
            if current == 0x3D {
                shift()
                return makeToken(.minusEq)
            }
            return makeToken(.minus)
        case 0x2B: // '+'
            shift()
            if current == 0x2B {
                shift()
                return makeToken(.plusPlus)
            }
            if current == 0x3D {
                shift()
                return makeToken(.plusEq)
            }
            return makeToken(.plus)
        case 0x5E: // '^'
            shift()
            if current == 0x3D {
                shift()
                return makeToken(.xorEq)
            }
            return makeToken(.xor)
        case 0x7C: // '|'
            shift()
            if current == 0x7C {
                shift()
                return makeToken(.orOr)
            }
            if current == 0x3D {
                shift()
                return makeToken(.orEq)
            }
            return makeToken(.or)
        case 0x7E: // '~'
            shift()
            return makeToken(.tilde)
        default:
            if Self.isASCIIDigit(current) || current == 0x2E { // '.'
                return lexNumber()
            }
            if let latin1, current < 0x80 && Self.isASCIIIdentStartByte(UInt8(truncatingIfNeeded: current)) {
                let startIdx = index
                let firstUnit = current
                var i = startIdx &+ 1
                var sawHighByte = false
                var onlyLowerOrUnderscore = (firstUnit >= 0x61 && firstUnit <= 0x7A)
                var fnvHash: UInt64 = (14_695_981_039_346_656_037 ^ UInt64(firstUnit)) &* 1_099_511_628_211
                while i < totalCount {
                    let b = latin1[i]
                    if (b >= 0x61 && b <= 0x7A) || b == 0x5F {
                        fnvHash = (fnvHash ^ UInt64(b)) &* 1_099_511_628_211
                        i &+= 1
                    } else if (b >= 0x41 && b <= 0x5A) || (b >= 0x30 && b <= 0x39) {
                        onlyLowerOrUnderscore = false
                        fnvHash = (fnvHash ^ UInt64(b)) &* 1_099_511_628_211
                        i &+= 1
                    } else if b >= 0x80 {
                        sawHighByte = true
                        break
                    } else {
                        break
                    }
                }
                let advance = i &- startIdx
                index = i
                currentPosition.offset &+= UInt32(advance)
                currentPosition.lineOffset &+= UInt32(advance)
                current = i < totalCount ? UInt16(latin1[i]) : 0
                var hasNonASCII = false
                if sawHighByte {
                    while !isAtEndOfFile {
                        let contLen = identifierContinueLength()
                        if contLen == 0 {
                            break
                        }
                        hasNonASCII = true
                        shift(contLen)
                    }
                }
                let tokenLen = index &- startIdx
                if tokenLen == 1 && firstUnit == 0x5F {
                    return makeToken(.underbar)
                }
                if tokenLen >= 2 && firstUnit == 0x5F && latin1[startIdx &+ 1] == 0x5F {
                    return makeToken(.invalid)
                }
                if !hasNonASCII {
                    if tokenLen <= 8 {
                        let packed = Self.packBytesLE(latin1, start: startIdx, len: tokenLen)
                        if onlyLowerOrUnderscore && tokenLen >= 2 {
                            if let kw = Self.matchShortKeywordOrReserved(packed) {
                                return makeToken(kw)
                            }
                        } else if tokenLen == 4 && (packed == 0x4C4C_554E || packed == 0x666C_6553) {
                            return makeToken(.reservedWord) // "NULL", "Self"
                        }
                        if let common = Self.matchCommonIdentifier(packed) {
                            return makeIdentifierToken(ExactString(uncheckedASCII: common, fnvHash: fnvHash))
                        }
                    } else if onlyLowerOrUnderscore && tokenLen <= Self.maxKeywordOrReservedWordLength {
                        let lo = Self.packBytesLE(latin1, start: startIdx, len: 8)
                        let hi = Self.packBytesLE(latin1, start: startIdx &+ 8, len: tokenLen &- 8)
                        if let kw = Self.matchLongKeywordOrReserved(lo, hi) {
                            return makeToken(kw)
                        }
                    }
                    return makeIdentifierToken(
                        ExactString(uncheckedASCII: String(decoding: latin1[startIdx..<index], as: UTF8.self), fnvHash: fnvHash)
                    )
                }
                return makeIdentifierToken(ExactString(source.substring(from: startIdx, length: tokenLen)))
            }
            let firstLen = identifierStartLength()
            if firstLen > 0 {
                let startIdx = index
                let firstUnit = current
                shift(firstLen)
                while !isAtEndOfFile {
                    let contLen = identifierContinueLength()
                    if contLen == 0 {
                        break
                    }
                    shift(contLen)
                }
                let tokenLen = index - startIdx
                if tokenLen == 1 && firstUnit == 0x5F {
                    return makeToken(.underbar)
                }
                if tokenLen >= 2 && firstUnit == 0x5F && source.codeUnit(at: startIdx + 1) == 0x5F {
                    return makeToken(.invalid)
                }
                let exact = ExactString(source.substring(from: startIdx, length: tokenLen))
                if tokenLen >= 2 && tokenLen <= Self.maxKeywordOrReservedWordLength && Self.canStartKeywordOrReserved(firstUnit) {
                    if let tok = Self.keywordOrReservedTable[exact] {
                        return makeToken(tok)
                    }
                }
                return makeIdentifierToken(exact)
            }
            return makeToken(.invalid)
        }
    }

    private enum NumberState {
        case start
        case initZero
        case decimal
        case float
        case floatFractNoIntegral
        case floatFract
        case floatExponent
        case floatExponentPostSign
        case floatExponentNonEmpty
        case hex
        case hexNonEmpty
        case hexFloatFractNoIntegral
        case hexFloatFract
        case hexFloatExponent
        case hexFloatExponentPostSign
        case hexFloatExponentNonEmpty
        case end
        case endNoShift
    }

    private mutating func lexNumber() -> Token {
        if let latin1, current >= 0x30 && current <= 0x39 {
            let startIdx = index
            let n = totalCount
            var i = startIdx
            let first = latin1[i]
            var val: UInt64 = UInt64(first &- 0x30)
            i &+= 1
            var digits = 1
            if first != 0x30 {
                while i < n && digits < 9 {
                    let b = latin1[i]
                    guard b >= 0x30 && b <= 0x39 else {
                        break
                    }
                    val = val &* 10 &+ UInt64(b &- 0x30)
                    i &+= 1
                    digits &+= 1
                }
            }
            if digits < 9 {
                let atEnd = i >= n
                let b: UInt8 = atEnd ? 0 : latin1[i]
                if atEnd || b == 0x20 || b == 0x29 || b == 0x2C || b == 0x3B || b == 0x5D || b == 0x0A || b == 0x0D || b == 0x09
                    || b == 0x7D || b == 0x3A
                {
                    let adv = i &- startIdx
                    index = i
                    currentPosition.offset &+= UInt32(adv)
                    currentPosition.lineOffset &+= UInt32(adv)
                    current = atEnd ? 0 : UInt16(b)
                    return makeIntegerToken(.integerLiteral, Int64(val))
                }
                if b == 0x69 || b == 0x75 { // 'i' or 'u'
                    let nextI = i &+ 1
                    let atEnd2 = nextI >= n
                    let b2: UInt8 = atEnd2 ? 0 : latin1[nextI]
                    if atEnd2 || b2 == 0x20 || b2 == 0x29 || b2 == 0x2C || b2 == 0x3B || b2 == 0x5D || b2 == 0x0A || b2 == 0x0D
                        || b2 == 0x09 || b2 == 0x7D || b2 == 0x3A
                    {
                        let adv = nextI &- startIdx
                        index = nextI
                        currentPosition.offset &+= UInt32(adv)
                        currentPosition.lineOffset &+= UInt32(adv)
                        current = atEnd2 ? 0 : UInt16(b2)
                        return makeIntegerToken(b == 0x69 ? .integerLiteralSigned : .integerLiteralUnsigned, Int64(val))
                    }
                }
            }
        }
        var state = NumberState.start
        var suffix: UInt16 = 0
        var isHex = false
        var hasFract = false
        var hasExponent = false
        let startIdx = index
        var integralStart = index

        while true {
            switch state {
            case .start:
                if current == 0x30 { // '0'
                    state = .initZero
                } else if current == 0x2E { // '.'
                    state = .floatFractNoIntegral
                } else {
                    state = .decimal
                }
            case .initZero:
                switch current {
                case 0x69, 0x75, 0x66, 0x68: // i, u, f, h
                    state = .end
                    suffix = current
                case 0x78, 0x58: // x, X
                    state = .hex
                case 0x2E: // '.'
                    state = .floatFract
                case 0x65, 0x45: // e, E
                    state = .floatExponent
                default:
                    if Self.isASCIIDigit(current) {
                        state = .float
                    } else {
                        state = .endNoShift
                    }
                }
            case .decimal:
                switch current {
                case 0x69, 0x75, 0x66, 0x68: // i, u, f, h
                    state = .end
                    suffix = current
                case 0x2E: // '.'
                    state = .floatFract
                case 0x65, 0x45: // e, E
                    state = .floatExponent
                default:
                    if !Self.isASCIIDigit(current) {
                        state = .endNoShift
                    }
                }
            case .float:
                switch current {
                case 0x2E:
                    state = .floatFract
                case 0x65, 0x45:
                    state = .floatExponent
                default:
                    if !Self.isASCIIDigit(current) {
                        return makeToken(.invalid)
                    }
                }
            case .floatFractNoIntegral:
                hasFract = true
                if !Self.isASCIIDigit(current) {
                    return makeToken(.period)
                }
                state = .floatFract
            case .floatFract:
                hasFract = true
                switch current {
                case 0x66, 0x68: // f, h
                    state = .end
                    suffix = current
                case 0x65, 0x45: // e, E
                    state = .floatExponent
                default:
                    if !Self.isASCIIDigit(current) {
                        state = .endNoShift
                    }
                }
            case .floatExponent:
                hasExponent = true
                if current == 0x2B || current == 0x2D { // +, -
                    state = .floatExponentPostSign
                } else if Self.isASCIIDigit(current) {
                    state = .floatExponentNonEmpty
                } else {
                    return makeToken(.invalid)
                }
            case .floatExponentPostSign:
                if !Self.isASCIIDigit(current) {
                    return makeToken(.invalid)
                }
                state = .floatExponentNonEmpty
            case .floatExponentNonEmpty:
                if current == 0x66 || current == 0x68 {
                    state = .end
                    suffix = current
                } else if !Self.isASCIIDigit(current) {
                    state = .endNoShift
                }
            case .hex:
                isHex = true
                integralStart = index
                if current == 0x2E {
                    state = .hexFloatFractNoIntegral
                } else if Self.isASCIIHexDigit(current) {
                    state = .hexNonEmpty
                } else {
                    return makeToken(.invalid)
                }
            case .hexNonEmpty:
                switch current {
                case 0x69, 0x75: // i, u
                    state = .end
                    suffix = current
                case 0x70, 0x50: // p, P
                    state = .hexFloatExponent
                case 0x2E:
                    state = .hexFloatFract
                default:
                    if !Self.isASCIIHexDigit(current) {
                        state = .endNoShift
                    }
                }
            case .hexFloatFractNoIntegral:
                hasFract = true
                if !Self.isASCIIHexDigit(current) {
                    return makeToken(.invalid)
                }
                state = .hexFloatFract
            case .hexFloatFract:
                hasFract = true
                if Self.isASCIIHexDigit(current) {
                    break
                } else if current == 0x70 || current == 0x50 {
                    state = .hexFloatExponent
                } else if current == 0x66 || current == 0x68 {
                    // In WGSL hex float with '.' requires p exponent before f/h suffix, wait:
                    // https://www.w3.org/TR/WGSL/#floating-point-literals
                    // 0[xX][0-9a-fA-F]*\.[0-9a-fA-F]+([pP][+-]?[0-9]+[fh]?)?
                    // So f/h is NOT allowed without p/P!
                    state = .endNoShift
                } else {
                    state = .endNoShift
                }
            case .hexFloatExponent:
                hasExponent = true
                if Self.isASCIIDigit(current) {
                    state = .hexFloatExponentNonEmpty
                } else if current == 0x2B || current == 0x2D {
                    state = .hexFloatExponentPostSign
                } else {
                    return makeToken(.invalid)
                }
            case .hexFloatExponentPostSign:
                guard Self.isASCIIDigit(current) else {
                    return makeToken(.invalid)
                }
                state = .hexFloatExponentNonEmpty
            case .hexFloatExponentNonEmpty:
                if Self.isASCIIDigit(current) {
                    break
                } else if current == 0x66 || current == 0x68 {
                    state = .end
                    suffix = current
                } else {
                    state = .endNoShift
                }
            case .end, .endNoShift:
                preconditionFailure("Unreachable")
            }

            if state == .endNoShift {
                break
            }
            shift()
            if state == .end {
                break
            }
        }

        let endIdx = index
        let numberLen = (endIdx - startIdx) - (suffix != 0 ? 1 : 0)

        if !hasFract && !hasExponent && suffix != 0x66 && suffix != 0x68 {
            let digitsEnd = endIdx &- (suffix != 0 ? 1 : 0)
            guard integralStart < digitsEnd else {
                return makeToken(.invalid)
            }
            var accum: UInt64 = 0
            if isHex {
                var j = integralStart
                while j < digitsEnd {
                    let c = if let latin1 { UInt16(latin1[j]) } else { source.codeUnit(at: j) }
                    let digit: UInt64
                    if c >= 0x30 && c <= 0x39 {
                        digit = UInt64(c &- 0x30)
                    } else if c >= 0x61 && c <= 0x66 {
                        digit = UInt64(c &- 0x57)
                    } else if c >= 0x41 && c <= 0x46 {
                        digit = UInt64(c &- 0x37)
                    } else {
                        return makeToken(.invalid)
                    }
                    if accum > (UInt64(Int64.max) >> 4) {
                        return makeToken(.invalid)
                    }
                    accum = (accum << 4) | digit
                    j &+= 1
                }
            } else {
                var j = integralStart
                while j < digitsEnd {
                    let c = if let latin1 { UInt16(latin1[j]) } else { source.codeUnit(at: j) }
                    guard c >= 0x30 && c <= 0x39 else {
                        return makeToken(.invalid)
                    }
                    let (mul, ov1) = accum.multipliedReportingOverflow(by: 10)
                    let (sum, ov2) = mul.addingReportingOverflow(UInt64(c &- 0x30))
                    if ov1 || ov2 || sum > UInt64(Int64.max) {
                        return makeToken(.invalid)
                    }
                    accum = sum
                    j &+= 1
                }
            }
            let val = Int64(bitPattern: accum)
            switch suffix {
            case 0x69: // 'i'
                guard let i32 = Int32(exactly: val) else {
                    return makeToken(.invalid)
                }
                return makeIntegerToken(.integerLiteralSigned, Int64(i32))
            case 0x75: // 'u'
                guard let u32 = UInt32(exactly: val) else {
                    return makeToken(.invalid)
                }
                return makeIntegerToken(.integerLiteralUnsigned, Int64(u32))
            default:
                return makeIntegerToken(.integerLiteral, val)
            }
        }

        // Float literal (decimal or hex)
        let parsed: Double
        if let latin1, !isHex, let fastVal = Self.parseExactShortDecimalFloat(latin1, start: startIdx, length: numberLen) {
            parsed = fastVal
        } else {
            var text = source.asciiString(from: startIdx, length: numberLen)
            var hexPrecision: HexFloatSignificandPrecision = .zero
            if isHex {
                if suffix == 0x66 || suffix == 0x68 {
                    hexPrecision = Self.hexFloatSignificandPrecision(text)
                    if hexPrecision == .inexactInDouble {
                        return makeToken(.invalid)
                    }
                }
                text = text.lowercased()
                if !hasExponent {
                    text.append("p0")
                }
            }
            guard let v = Double(text), v.isFinite else {
                return makeToken(.invalid)
            }
            if isHex && (suffix == 0x66 || suffix == 0x68) && hexPrecision != .zero && v == 0.0 {
                return makeToken(.invalid)
            }
            parsed = v
        }

        switch suffix {
        case 0x66: // 'f'
            guard let f32 = convertDoubleToFloat32(parsed) else {
                return makeToken(.invalid)
            }
            if isHex && Double(f32) != parsed {
                return makeToken(.invalid)
            }
            return makeFloatToken(.floatLiteral, Double(f32))
        case 0x68: // 'h'
            guard let f16 = convertDoubleToFloat16(parsed) else {
                return makeToken(.invalid)
            }
            if isHex && Double(f16) != parsed {
                return makeToken(.invalid)
            }
            return makeFloatToken(.halfLiteral, Double(f16))
        default:
            return makeFloatToken(.abstractFloatLiteral, parsed)
        }
    }

    private enum HexFloatSignificandPrecision: UInt8 {
        case zero
        case exactInDouble
        case inexactInDouble
    }

    private static func hexFloatSignificandPrecision(_ literal: String) -> HexFloatSignificandPrecision {
        let span = literal.utf8Span.span
        let count = span.count
        var bitIndex = 0
        var firstOneBit = -1
        var lastOneBit = 0
        var i = 2
        while i < count {
            let c = span[i]
            if c == 0x70 || c == 0x50 { // 'p' or 'P'
                break
            }
            if c == 0x2E { // '.'
                i &+= 1
                continue
            }
            let nibble: UInt8
            if c >= 0x30 && c <= 0x39 {
                nibble = c &- 0x30
            } else if c >= 0x61 && c <= 0x66 {
                nibble = c &- 0x57
            } else if c >= 0x41 && c <= 0x46 {
                nibble = c &- 0x37
            } else {
                nibble = 0
            }
            if nibble != 0 {
                var bit = 0
                while bit < 4 {
                    if (nibble & (8 &>> bit)) != 0 {
                        if firstOneBit < 0 {
                            firstOneBit = bitIndex &+ bit
                        }
                        lastOneBit = bitIndex &+ bit
                    }
                    bit &+= 1
                }
            }
            bitIndex &+= 4
            i &+= 1
        }
        if firstOneBit < 0 {
            return .zero
        }
        if (lastOneBit &- firstOneBit &+ 1) > Double.significandBitCount &+ 1 {
            return .inexactInDouble
        }
        return .exactInDouble
    }

    private static let exactPow10: [Double] = [
        1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10,
        1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22,
    ]

    /// Fast, provably exact IEEE-754 binary64 parser for common decimal float literals
    /// (up to 15 significant digits and effective base-10 exponent in -22...22).
    ///
    /// Returns nil to fall back to `Double(String)` for longer or extreme literals.
    private static func parseExactShortDecimalFloat(_ latin1: ContiguousArray<UInt8>, start: Int, length: Int) -> Double? {
        guard length > 0 && length <= 32 else { return nil }
        let span = latin1.span
        let end = start &+ length
        var i = start
        var mantissa: UInt64 = 0
        var sigDigits = 0
        var fracDigits = 0
        var hasDot = false
        var hasAnyDigit = false
        var sawExp = false

        while i < end {
            let b = span[i]
            if b >= 0x30 && b <= 0x39 {
                hasAnyDigit = true
                let d = UInt64(b &- 0x30)
                if mantissa != 0 || d != 0 {
                    sigDigits &+= 1
                    if sigDigits > 15 { return nil }
                    mantissa = mantissa &* 10 &+ d
                }
                if hasDot {
                    fracDigits &+= 1
                }
                i &+= 1
            } else if b == 0x2E && !hasDot {
                hasDot = true
                i &+= 1
            } else if b == 0x65 || b == 0x45 { // 'e' / 'E'
                sawExp = true
                i &+= 1
                break
            } else {
                return nil
            }
        }
        guard hasAnyDigit else { return nil }

        var expSign = 1
        var expVal = 0
        if sawExp {
            guard i < end else { return nil }
            var hasExpDigit = false
            if span[i] == 0x2D { // '-'
                expSign = -1
                i &+= 1
            } else if span[i] == 0x2B { // '+'
                i &+= 1
            }
            while i < end {
                let b = span[i]
                guard b >= 0x30 && b <= 0x39 else { return nil }
                hasExpDigit = true
                expVal = expVal &* 10 &+ Int(b &- 0x30)
                if expVal > 100 { return nil }
                i &+= 1
            }
            guard hasExpDigit else { return nil }
        }

        if mantissa == 0 {
            return 0.0
        }
        let totalExp = expSign * expVal - fracDigits
        if totalExp == 0 {
            return Double(mantissa)
        }
        if totalExp > 0 && totalExp <= 22 {
            return Double(mantissa) * exactPow10[totalExp]
        }
        if totalExp < 0 && -totalExp <= 22 {
            return Double(mantissa) / exactPow10[-totalExp]
        }
        return nil
    }
}

func convertDoubleToFloat32(_ value: Double) -> Float? {
    if value.isNaN || value > Double(Float.greatestFiniteMagnitude) || value < -Double(Float.greatestFiniteMagnitude) {
        return nil
    }
    let f = Float(value)
    if !f.isFinite {
        return nil
    }
    return f
}

func convertDoubleToFloat16(_ value: Double) -> Float16? {
    let maxHalf: Double = 65504.0 // 0x1.ffcp15
    if value.isNaN || value > maxHalf || value < -maxHalf {
        return nil
    }
    let h = Float16(value)
    if !h.isFinite {
        return nil
    }
    return h
}
