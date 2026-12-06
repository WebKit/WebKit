/*
 * Copyright 2005 Maksim Orlovich <maksim@kde.org>
 * Copyright (C) 2006-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2019 Google Inc. All rights reserved.
 * Copyright (C) 2007 Alexey Proskuryakov <ap@webkit.org>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "XPathParser.h"

#include "ExceptionOr.h"
#include "XPathEvaluator.h"
#include "XPathNSResolver.h"
#include "XPathPath.h"
#include "XPathStep.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/RobinHoodHashMap.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringHash.h>

extern int xpathyyparse(WebCore::XPath::Parser&);

#include "XPathGrammar.h"

namespace WebCore::XPath {

struct Parser::Token {
    int type;
    using TokenValue = Variant<RefPtr<StringImpl>, Step::Axis, NumericOp::Opcode, EqTestOp::Opcode>;
    TokenValue value;

    Token() = delete;

    Token(int type)
        : type(type)
    { }
    Token(int type, TokenValue&& value)
        : type(type), value(WTF::move(value))
    { }

    RefPtr<StringImpl>& string() { return std::get<RefPtr<StringImpl>>(value); }
    Step::Axis axis() const { return std::get<Step::Axis>(value); }
    NumericOp::Opcode numericOpcode() const { return std::get<NumericOp::Opcode>(value); }
    EqTestOp::Opcode equalityTestOpcode() const { return std::get<EqTestOp::Opcode>(value); }
};

enum XMLCat { NameStart, NameCont, NotPartOfName };

static XMLCat charCat(char16_t character)
{
    if (character == '_')
        return NameStart;

    if (character == '.' || character == '-')
        return NameCont;
    unsigned characterTypeMask = U_GET_GC_MASK(character);
    if (characterTypeMask & (U_GC_LU_MASK | U_GC_LL_MASK | U_GC_LO_MASK | U_GC_LT_MASK | U_GC_NL_MASK))
        return NameStart;
    if (characterTypeMask & (U_GC_M_MASK | U_GC_LM_MASK | U_GC_ND_MASK))
        return NameCont;
    return NotPartOfName;
}

static MemoryCompactLookupOnlyRobinHoodHashMap<RefPtr<StringImpl>, Step::Axis> createAxisNamesMap()
{
    struct AxisName {
        ASCIILiteral name;
        Step::Axis axis;
    };
    static constexpr auto axisNameList = WTF::toArray<AxisName>({
        { "ancestor"_s, Step::AncestorAxis },
        { "ancestor-or-self"_s, Step::AncestorOrSelfAxis },
        { "attribute"_s, Step::AttributeAxis },
        { "child"_s, Step::ChildAxis },
        { "descendant"_s, Step::DescendantAxis },
        { "descendant-or-self"_s, Step::DescendantOrSelfAxis },
        { "following"_s, Step::FollowingAxis },
        { "following-sibling"_s, Step::FollowingSiblingAxis },
        { "namespace"_s, Step::NamespaceAxis },
        { "parent"_s, Step::ParentAxis },
        { "preceding"_s, Step::PrecedingAxis },
        { "preceding-sibling"_s, Step::PrecedingSiblingAxis },
        { "self"_s, Step::SelfAxis }
    });
    MemoryCompactLookupOnlyRobinHoodHashMap<RefPtr<StringImpl>, Step::Axis> map;
    for (auto& axisName : axisNameList)
        map.add(axisName.name, axisName.axis);
    return map;
}

static bool parseAxisName(StringImpl* name, Step::Axis& type)
{
    static NeverDestroyed axisNames = createAxisNamesMap();
    auto it = axisNames.get().find(name);
    if (it == axisNames.get().end())
        return false;
    type = it->value;
    return true;
}

// Returns whether the current token can possibly be a binary operator, given
// the previous token. Necessary to disambiguate some of the operators
// (* (multiply), div, and, or, mod) in the [32] Operator rule
// (check http://www.w3.org/TR/xpath#exprlex).
bool Parser::isBinaryOperatorContext() const
{
    switch (m_lastTokenType) {
    case 0:
    case '@': case AXISNAME: case '(': case '[': case ',':
    case AND: case OR: case MULOP:
    case '/': case SLASHSLASH: case '|': case PLUS: case MINUS:
    case EQOP: case RELOP:
        return false;
    default:
        return true;
    }
}

// See https://www.w3.org/TR/1999/REC-xpath-19991116/#NT-ExprWhitespace .
void Parser::skipWS()
{
    while (m_nextPos < length(m_data) && isASCIIWhitespaceWithoutFF(codeUnitAt(m_data, m_nextPos)))
        ++m_nextPos;
}

Parser::Token Parser::makeTokenAndAdvance(int code, int advance)
{
    m_nextPos += advance;
    return Token(code);
}

Parser::Token Parser::makeTokenAndAdvance(int code, NumericOp::Opcode val, int advance)
{
    m_nextPos += advance;
    return Token(code, val);
}

Parser::Token Parser::makeTokenAndAdvance(int code, EqTestOp::Opcode val, int advance)
{
    m_nextPos += advance;
    return Token(code, val);
}

// Returns next char if it's there and interesting, 0 otherwise.
char Parser::peekAheadHelper()
{
    if (m_nextPos + 1 >= length(m_data))
        return 0;
    char16_t next = codeUnitAt(m_data, m_nextPos + 1);
    if (next >= 0xff)
        return 0;
    return next;
}

char Parser::peekCurHelper()
{
    if (m_nextPos >= length(m_data))
        return 0;
    char16_t next = codeUnitAt(m_data, m_nextPos);
    if (next >= 0xff)
        return 0;
    return next;
}

Parser::Token Parser::lexString()
{
    char16_t delimiter = codeUnitAt(m_data, m_nextPos);
    int startPos = m_nextPos + 1;

    for (m_nextPos = startPos; m_nextPos < length(m_data); ++m_nextPos) {
        if (codeUnitAt(m_data, m_nextPos) == delimiter) {
            RefPtr<StringImpl> value = substring(m_data, startPos, m_nextPos - startPos);
            if (!value)
                value = emptyString();
            ++m_nextPos; // Consume the char.
            return Token(LITERAL, WTF::move(value));
        }
    }

    // Ouch, went off the end -- report error.
    return Token(XPATH_ERROR);
}

Parser::Token Parser::lexNumber()
{
    int startPos = m_nextPos;
    bool seenDot = false;

    // Go until end or a non-digits character.
    for (; m_nextPos < length(m_data); ++m_nextPos) {
        char16_t aChar = codeUnitAt(m_data, m_nextPos);
        if (aChar >= 0xff) break;

        if (!isASCIIDigit(aChar)) {
            if (aChar == '.' && !seenDot)
                seenDot = true;
            else
                break;
        }
    }

    return Token(NUMBER, substring(m_data, startPos, m_nextPos - startPos));
}

bool Parser::lexNCName(RefPtr<StringImpl>& name)
{
    int startPos = m_nextPos;
    if (m_nextPos >= length(m_data))
        return false;

    if (charCat(codeUnitAt(m_data, m_nextPos)) != NameStart)
        return false;

    // Keep going until we get a character that's not good for names.
    for (; m_nextPos < length(m_data); ++m_nextPos)
        if (charCat(codeUnitAt(m_data, m_nextPos)) == NotPartOfName)
            break;

    name = substring(m_data, startPos, m_nextPos - startPos);
    return true;
}

bool Parser::lexQName(RefPtr<StringImpl>& name)
{
    RefPtr<StringImpl> n1;
    if (!lexNCName(n1))
        return false;

    skipWS();

    // If the next character is :, what we just got it the prefix, if not,
    // it's the whole thing.
    if (peekAheadHelper() != ':') {
        name = n1;
        return true;
    }

    RefPtr<StringImpl> n2;
    if (!lexNCName(n2))
        return false;

    name = makeString(n1, ':', n2);
    return true;
}

inline Parser::Token Parser::nextTokenInternal()
{
    skipWS();

    if (m_nextPos >= length(m_data))
        return Token(0);

    char code = peekCurHelper();
    switch (code) {
    case '(': case ')': case '[': case ']':
    case '@': case ',': case '|':
        return makeTokenAndAdvance(code);
    case '\'':
    case '\"':
        return lexString();
    case '0': case '1': case '2': case '3': case '4':
    case '5': case '6': case '7': case '8': case '9':
        return lexNumber();
    case '.': {
        char next = peekAheadHelper();
        if (next == '.')
            return makeTokenAndAdvance(DOTDOT, 2);
        if (isASCIIDigit(next))
            return lexNumber();
        return makeTokenAndAdvance('.');
    }
    case '/':
        if (peekAheadHelper() == '/')
            return makeTokenAndAdvance(SLASHSLASH, 2);
        return makeTokenAndAdvance('/');
    case '+':
        return makeTokenAndAdvance(PLUS);
    case '-':
        return makeTokenAndAdvance(MINUS);
    case '=':
        return makeTokenAndAdvance(EQOP, EqTestOp::Opcode::Eq);
    case '!':
        if (peekAheadHelper() == '=')
            return makeTokenAndAdvance(EQOP, EqTestOp::Opcode::Ne, 2);
        return Token(XPATH_ERROR);
    case '<':
        if (peekAheadHelper() == '=')
            return makeTokenAndAdvance(RELOP, EqTestOp::Opcode::Le, 2);
        return makeTokenAndAdvance(RELOP, EqTestOp::Opcode::Lt);
    case '>':
        if (peekAheadHelper() == '=')
            return makeTokenAndAdvance(RELOP, EqTestOp::Opcode::Ge, 2);
        return makeTokenAndAdvance(RELOP, EqTestOp::Opcode::Gt);
    case '*':
        if (isBinaryOperatorContext())
            return makeTokenAndAdvance(MULOP, NumericOp::Opcode::Mul);
        ++m_nextPos;
        return Token(NAMETEST, "*"_s);
    case '$': { // $ QName
        m_nextPos++;
        RefPtr<StringImpl> name;
        if (!lexQName(name))
            return Token(XPATH_ERROR);
        return Token(VARIABLEREFERENCE, WTF::move(name));
    }
    }

    RefPtr<StringImpl> name;
    if (!lexNCName(name))
        return Token(XPATH_ERROR);

    skipWS();
    // If we're in an operator context, check for any operator names
    if (isBinaryOperatorContext()) {
        if (equal(name, "and"_s)) // ### hash?
            return Token(AND);
        if (equal(name, "or"_s))
            return Token(OR);
        if (equal(name, "mod"_s))
            return Token(MULOP, NumericOp::Opcode::Mod);
        if (equal(name, "div"_s))
            return Token(MULOP, NumericOp::Opcode::Div);
    }

    // See whether we are at a :
    if (peekCurHelper() == ':') {
        m_nextPos++;
        // Any chance it's an axis name?
        if (peekCurHelper() == ':') {
            m_nextPos++;
            
            //It might be an axis name.
            Step::Axis axis;
            if (parseAxisName(name, axis))
                return Token(AXISNAME, axis);
            // Ugh, :: is only valid in axis names -> error
            return Token(XPATH_ERROR);
        }

        // Seems like this is a fully qualified qname, or perhaps the * modified one from NameTest
        skipWS();
        if (peekCurHelper() == '*') {
            m_nextPos++;
            return Token(NAMETEST, makeString(name, ":*"_s));
        }
        
        // Make a full qname.
        RefPtr<StringImpl> n2;
        if (!lexNCName(n2))
            return Token(XPATH_ERROR);
        
        name = makeString(name, ':', n2);
    }

    skipWS();

    if (peekCurHelper() == '(') {
        // note: we don't swallow the '(' here!

        // Either node type oor function name.

        if (equal(name, "processing-instruction"_s))
            return Token(PI);
        if (equal(name, "node"_s))
            return Token(NODE);
        if (equal(name, "text"_s))
            return Token(TEXT_);
        if (equal(name, "comment"_s))
            return Token(COMMENT);

        return Token(FUNCTIONNAME, WTF::move(name));
    }

    // At this point, it must be NAMETEST.
    return Token(NAMETEST, WTF::move(name));
}

inline Parser::Token Parser::nextToken()
{
    Token token = nextTokenInternal();
    m_lastTokenType = token.type;
    return token;
}

Parser::Parser(StringImpl* statement, RefPtr<XPathNSResolver>&& resolver)
    : m_data(statement)
    , m_resolver(WTF::move(resolver))
{
}

int Parser::lex(YYSTYPE& yylval)
{
    Token token = nextToken();

    switch (token.type) {
    case AXISNAME:
        yylval.axis = token.axis();
        break;
    case MULOP:
        yylval.numericOpcode = token.numericOpcode();
        break;
    case RELOP:
    case EQOP:
        yylval.equalityTestOpcode = token.equalityTestOpcode();
        break;
    case NODETYPE:
    case FUNCTIONNAME:
    case LITERAL:
    case VARIABLEREFERENCE:
    case NUMBER:
    case NAMETEST:
        yylval.string = WTF::move(token.string()).leakRef();
        break;
    }

    return token.type;
}

bool Parser::expandQualifiedName(StringImpl* qualifiedName, RefPtr<AtomStringImpl>& localName, RefPtr<AtomStringImpl>& namespaceURI)
{
    size_t colon = find(qualifiedName, ':');
    if (colon != notFound) {
        if (!m_resolver) {
            m_sawNamespaceError = true;
            return false;
        }
        namespaceURI = m_resolver->lookupNamespaceURI(StringView(qualifiedName).left(colon).toAtomString());
        if (!namespaceURI) {
            m_sawNamespaceError = true;
            return false;
        }
        localName = StringView(qualifiedName).substring(colon + 1).toAtomString();
    } else
        localName = AtomStringImpl::add(qualifiedName);
    return true;
}

ExceptionOr<std::unique_ptr<Expression>> Parser::parseStatement(StringImpl* statement, RefPtr<XPathNSResolver>&& resolver)
{
    Parser parser { statement, WTF::move(resolver) };

    int parseError = xpathyyparse(parser);

    if (parser.m_sawNamespaceError)
        return Exception { ExceptionCode::NamespaceError };

    if (parseError)
        return Exception { ExceptionCode::SyntaxError };

    return WTF::move(parser.m_result);
}

} // namespace WebCore::XPath
