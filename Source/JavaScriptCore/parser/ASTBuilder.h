/*
 * Copyright (C) 2010-2019 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "BuiltinNames.h"
#include "BytecodeIntrinsicRegistry.h"
#include "MathCommon.h"
#include "NodeConstructors.h"
#include "Parser.h"
#include "SyntaxChecker.h"
#include "VariableEnvironment.h"
#include <utility>
#include <wtf/MathExtras.h>

namespace JSC {

class ASTBuilder {
    struct BinaryOpInfo {
        BinaryOpInfo() {}
        BinaryOpInfo(const JSTextPosition& otherStart, const JSTextPosition& otherDivot, const JSTextPosition& otherEnd, bool rhsHasAssignment)
            : start(otherStart)
            , divot(otherDivot)
            , end(otherEnd)
            , hasAssignment(rhsHasAssignment)
        {
        }
        BinaryOpInfo(const BinaryOpInfo& lhs, const BinaryOpInfo& rhs)
            : start(lhs.start)
            , divot(rhs.start)
            , end(rhs.end)
            , hasAssignment(lhs.hasAssignment || rhs.hasAssignment)
        {
        }
        JSTextPosition start;
        JSTextPosition divot;
        JSTextPosition end;
        bool hasAssignment;
    };
    
    
    struct AssignmentInfo {
        AssignmentInfo() {}
        AssignmentInfo(ExpressionNode* node, const JSTextPosition& start, const JSTextPosition& divot, int initAssignments, Operator op)
            : m_node(node)
            , m_start(start)
            , m_divot(divot)
            , m_initAssignments(initAssignments)
            , m_op(op)
        {
        }
        ExpressionNode* m_node;
        JSTextPosition m_start;
        JSTextPosition m_divot;
        int m_initAssignments;
        Operator m_op;
    };
public:
    ASTBuilder(VM& vm, ParserArena& parserArena, SourceCode* sourceCode)
        : m_vm(vm)
        , m_parserArena(parserArena)
        , m_sourceCode(sourceCode)
        , m_evalCount(0)
    {
    }
    
    struct BinaryExprContext {
        BinaryExprContext(ASTBuilder&) {}
    };
    struct UnaryExprContext {
        UnaryExprContext(ASTBuilder&) {}
    };

    typedef ExpressionNode* Expression;
    typedef JSC::SourceElements* SourceElements;
    typedef ArgumentsNode* Arguments;
    typedef CommaNode* Comma;
    typedef PropertyNode* Property;
    typedef PropertyListNode* PropertyList;
    typedef ElementNode* ElementList;
    typedef ArgumentListNode* ArgumentsList;
    typedef TemplateExpressionListNode* TemplateExpressionList;
    typedef TemplateStringNode* TemplateString;
    typedef TemplateStringListNode* TemplateStringList;
    typedef TemplateLiteralNode* TemplateLiteral;
    typedef FunctionParameters* FormalParameterList;
    typedef FunctionMetadataNode* FunctionBody;
    typedef ClassExprNode* ClassExpression;
    typedef ModuleNameNode* ModuleName;
    typedef ImportSpecifierNode* ImportSpecifier;
    typedef ImportSpecifierListNode* ImportSpecifierList;
    typedef ImportAttributesListNode* ImportAttributesList;
    typedef ExportSpecifierNode* ExportSpecifier;
    typedef ExportSpecifierListNode* ExportSpecifierList;
    typedef StatementNode* Statement;
    typedef ClauseListNode* ClauseList;
    typedef CaseClauseNode* Clause;
    typedef std::pair<ExpressionNode*, BinaryOpInfo> BinaryOperand;
    typedef DestructuringPatternNode* DestructuringPattern;
    typedef ArrayPatternNode* ArrayPattern;
    typedef ObjectPatternNode* ObjectPattern;
    typedef BindingNode* BindingPattern;
    typedef AssignmentElementNode* AssignmentElement;
    static constexpr bool CreatesAST = true;
    static constexpr bool NeedsFreeVariableInfo = true;
    static constexpr bool CanUseFunctionCache = true;
    static constexpr OptionSet<LexerFlags> DontBuildKeywords = { };
    static constexpr OptionSet<LexerFlags> DontBuildStrings = { };

    ExpressionNode* makeBinaryNode(const JSTokenLocation&, int token, std::pair<ExpressionNode*, BinaryOpInfo>, std::pair<ExpressionNode*, BinaryOpInfo>);
    ExpressionNode* makeStaticBlockFunctionCallNode(const JSTokenLocation&, ExpressionNode* func, const JSTextPosition& divot, const JSTextPosition& divotStart, const JSTextPosition& divotEnd);
    ExpressionNode* makeFunctionCallNode(const JSTokenLocation&, ExpressionNode* func, bool previousBaseWasSuper, ArgumentsNode* args, const JSTextPosition& divotStart, const JSTextPosition& divot, const JSTextPosition& divotEnd, size_t callOrApplyChildDepth, bool isOptionalCall);

    JSC::SourceElements* createSourceElements() { return m_parserArena.makeNode<JSC::SourceElements>(); }

    int features() const { return m_scope.m_features; }

    ExpressionNode* makeAssignNode(const JSTokenLocation&, ExpressionNode* left, Operator, ExpressionNode* right, bool leftHasAssignments, bool rightHasAssignments, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end);
    ExpressionNode* makePrefixNode(const JSTokenLocation&, ExpressionNode*, Operator, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end);
    ExpressionNode* makePostfixNode(const JSTokenLocation&, ExpressionNode*, Operator, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end);
    ExpressionNode* makeTypeOfNode(const JSTokenLocation&, ExpressionNode*, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end);
    ExpressionNode* makeDeleteNode(const JSTokenLocation&, ExpressionNode*, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end);
    ExpressionNode* makeNegateNode(const JSTokenLocation&, ExpressionNode*);
    ExpressionNode* makeBitwiseNotNode(const JSTokenLocation&, ExpressionNode*);
    ExpressionNode* makePowNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeMultNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeDivNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeModNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeAddNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeSubNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeBitXOrNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeBitAndNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeBitOrNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeCoalesceNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right);
    ExpressionNode* makeLeftShiftNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeRightShiftNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);
    ExpressionNode* makeURightShiftNode(const JSTokenLocation&, ExpressionNode* left, ExpressionNode* right, bool rightHasAssignments);

    ExpressionNode* createLogicalNot(const JSTokenLocation& location, ExpressionNode* expr)
    {
        if (expr->isNumber())
            return createBoolean(location, isZeroOrUnordered(static_cast<NumberNode*>(expr)->value()));

        return m_parserArena.makeNode<LogicalNotNode>(location, expr);
    }
<<<<<<< HEAD
    ExpressionNode* createUnaryPlus(const JSTokenLocation& location, ExpressionNode* expr)
    {
        // Unary plus is ToNumber, which is the identity for Number. For anything else, it is observable.
        if (expr->resultDescriptor().definitelyIsNumber())
            return expr;

        return new (m_parserArena) UnaryPlusNode(location, expr);
    }
    ExpressionNode* createVoid(const JSTokenLocation& location, ExpressionNode* expr)
    {
        return new (m_parserArena) VoidNode(location, expr);
=======
    ExpressionNode* createUnaryPlus(const JSTokenLocation& location, ExpressionNode* expr) { return m_parserArena.makeNode<UnaryPlusNode>(location, expr); }
    ExpressionNode* createVoid(const JSTokenLocation& location, ExpressionNode* expr)
    {
        incConstants();
        return m_parserArena.makeNode<VoidNode>(location, expr);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }
    ExpressionNode* createThisExpr(const JSTokenLocation& location)
    {
        usesThis();
        return m_parserArena.makeNode<ThisNode>(location);
    }
    ExpressionNode* createSuperExpr(const JSTokenLocation& location)
    {
        return m_parserArena.makeNode<SuperNode>(location);
    }
    ExpressionNode* createImportExpr(const JSTokenLocation& location, ExpressionNode* expr, ExpressionNode* option, bool deferred, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        auto* node = m_parserArena.makeNode<ImportNode>(location, expr, option, deferred);
        setExceptionLocation(node, start, divot, end);
        return node;
    }
    ExpressionNode* createNewTargetExpr(const JSTokenLocation location)
    {
        usesNewTarget();
        return m_parserArena.makeNode<NewTargetNode>(location);
    }
<<<<<<< HEAD
    ExpressionNode* createImportMetaExpr(const JSTokenLocation& location, ExpressionNode* expr) { return new (m_parserArena) ImportMetaNode(location, expr); }
    void setIsParenthesized(ExpressionNode* expr) { expr->setIsParenthesized(); }
=======
    ExpressionNode* createImportMetaExpr(const JSTokenLocation& location, ExpressionNode* expr) { return m_parserArena.makeNode<ImportMetaNode>(location, expr); }
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    bool isMetaProperty(ExpressionNode* node) { return node->isMetaProperty(); }
    bool isNewTarget(ExpressionNode* node) { return node->isNewTarget(); }
    bool isImportMeta(ExpressionNode* node) { return node->isImportMeta(); }
    ExpressionNode* createResolve(const JSTokenLocation& location, UniquedStringImpl* uid, const JSTextPosition& start, const JSTextPosition& end, const bool needToCheckUsesArguments = true)
    {
        if (needToCheckUsesArguments && uid == Identifiers::argumentsAtom().impl())
            usesArguments();

        if (uid->isSymbol()) {
            SUPPRESS_UNCOUNTED_ARG auto entry = m_vm.bytecodeIntrinsicRegistry().lookup(uid);
            if (entry)
<<<<<<< HEAD
                return new (m_parserArena) BytecodeIntrinsicNode(BytecodeIntrinsicNode::Type::Constant, location, entry.value(), uid, nullptr, start, start, end);
        }

        return new (m_parserArena) ResolveNode(location, uid, start);
=======
                return m_parserArena.makeNode<BytecodeIntrinsicNode>(BytecodeIntrinsicNode::Type::Constant, location, entry.value(), ident, nullptr, start, start, end);
        }

        return m_parserArena.makeNode<ResolveNode>(location, ident, start);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }
    ExpressionNode* createPrivateIdentifierNode(const JSTokenLocation& location, UniquedStringImpl* uid)
    {
<<<<<<< HEAD
        return new (m_parserArena) PrivateIdentifierNode(location, uid);
=======
        return m_parserArena.makeNode<PrivateIdentifierNode>(location, ident);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }
    ExpressionNode* createObjectLiteral(const JSTokenLocation& location) { return m_parserArena.makeNode<ObjectLiteralNode>(location); }
    ExpressionNode* createObjectLiteral(const JSTokenLocation& location, PropertyListNode* properties) { return m_parserArena.makeNode<ObjectLiteralNode>(location, properties); }

    ExpressionNode* createArray(const JSTokenLocation& location, int elisions)
    {
<<<<<<< HEAD
        return new (m_parserArena) ArrayNode(location, elisions);
    }

    ExpressionNode* createArray(const JSTokenLocation& location, ElementNode* elems) { return new (m_parserArena) ArrayNode(location, elems); }
    ExpressionNode* createConstantArray(const JSTokenLocation& location, std::span<const JSValue> values, IndexingType indexingType)
    {
        return new (m_parserArena) ArrayNode(location, new (m_parserArena) ConstantArrayElements(values, indexingType));
    }
    ExpressionNode* createConstantArrayElement(const JSTokenLocation& location, JSValue value, SourceCodeRepresentation representation)
    {
        return ConstantArrayElements::createNode(m_parserArena, location, value, representation);
    }
    ExpressionNode* createArray(const JSTokenLocation& location, int elisions, ElementNode* elems)
    {
        return new (m_parserArena) ArrayNode(location, elisions, elems);
    }
    ExpressionNode* createDoubleExpr(const JSTokenLocation& location, double d)
    {
        return new (m_parserArena) DoubleNode(location, d);
    }
    ExpressionNode* createIntegerExpr(const JSTokenLocation& location, double d)
    {
        return new (m_parserArena) IntegerNode(location, d);
=======
        if (elisions)
            incConstants();
        return m_parserArena.makeNode<ArrayNode>(location, elisions);
    }

    ExpressionNode* createArray(const JSTokenLocation& location, ElementNode* elems) { return m_parserArena.makeNode<ArrayNode>(location, elems); }
    ExpressionNode* createArray(const JSTokenLocation& location, int elisions, ElementNode* elems)
    {
        if (elisions)
            incConstants();
        return m_parserArena.makeNode<ArrayNode>(location, elisions, elems);
    }
    ExpressionNode* createDoubleExpr(const JSTokenLocation& location, double d)
    {
        incConstants();
        return m_parserArena.makeNode<DoubleNode>(location, d);
    }
    ExpressionNode* createIntegerExpr(const JSTokenLocation& location, double d)
    {
        incConstants();
        return m_parserArena.makeNode<IntegerNode>(location, d);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    ExpressionNode* createBigInt(const JSTokenLocation& location, UniquedStringImpl* bigInt, uint8_t radix)
    {
<<<<<<< HEAD
        return new (m_parserArena) BigIntNode(location, bigInt, radix);
=======
        incConstants();
        return m_parserArena.makeNode<BigIntNode>(location, *bigInt, radix);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    ExpressionNode* createString(const JSTokenLocation& location, UniquedStringImpl* string)
    {
        ASSERT(string);
<<<<<<< HEAD
        return new (m_parserArena) StringNode(location, string);
=======
        incConstants();
        return m_parserArena.makeNode<StringNode>(location, *string);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    ExpressionNode* createBoolean(const JSTokenLocation& location, bool b)
    {
<<<<<<< HEAD
        return new (m_parserArena) BooleanNode(location, b);
=======
        incConstants();
        return m_parserArena.makeNode<BooleanNode>(location, b);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    ExpressionNode* createNull(const JSTokenLocation& location)
    {
<<<<<<< HEAD
        return new (m_parserArena) NullNode(location);
=======
        incConstants();
        return m_parserArena.makeNode<NullNode>(location);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    ExpressionNode* createBracketAccess(const JSTokenLocation& location, ExpressionNode* base, ExpressionNode* property, bool propertyHasAssignments, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        if (base->isSuperNode())
            usesSuperProperty();

        BracketAccessorNode* node = m_parserArena.makeNode<BracketAccessorNode>(location, base, property, propertyHasAssignments);
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    ExpressionNode* createDotAccess(const JSTokenLocation& location, ExpressionNode* base, UniquedStringImpl* property, DotType type, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        if (base->isSuperNode())
            usesSuperProperty();
<<<<<<< HEAD

        DotAccessorNode* node = new (m_parserArena) DotAccessorNode(location, base, property, type);
=======
        
        DotAccessorNode* node = m_parserArena.makeNode<DotAccessorNode>(location, base, *property, type);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    ExpressionNode* createSpreadExpression(const JSTokenLocation& location, ExpressionNode* expression, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        auto node = m_parserArena.makeNode<SpreadExpressionNode>(location, expression);
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    ExpressionNode* createObjectSpreadExpression(const JSTokenLocation& location, ExpressionNode* expression, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        auto node = m_parserArena.makeNode<ObjectSpreadExpressionNode>(location, expression);
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    TemplateStringNode* createTemplateString(const JSTokenLocation& location, UniquedStringImpl* cooked, UniquedStringImpl* raw)
    {
        return m_parserArena.makeNode<TemplateStringNode>(location, cooked, raw);
    }

    TemplateStringListNode* createTemplateStringList(TemplateStringNode* templateString)
    {
        return m_parserArena.makeNode<TemplateStringListNode>(templateString);
    }

    TemplateStringListNode* createTemplateStringList(TemplateStringListNode* templateStringList, TemplateStringNode* templateString)
    {
        return m_parserArena.makeNode<TemplateStringListNode>(templateStringList, templateString);
    }

    TemplateExpressionListNode* createTemplateExpressionList(ExpressionNode* expression)
    {
        return m_parserArena.makeNode<TemplateExpressionListNode>(expression);
    }

    TemplateExpressionListNode* createTemplateExpressionList(TemplateExpressionListNode* templateExpressionListNode, ExpressionNode* expression)
    {
        return m_parserArena.makeNode<TemplateExpressionListNode>(templateExpressionListNode, expression);
    }

    TemplateLiteralNode* createTemplateLiteral(const JSTokenLocation& location, TemplateStringListNode* templateStringList)
    {
        return m_parserArena.makeNode<TemplateLiteralNode>(location, templateStringList);
    }

    TemplateLiteralNode* createTemplateLiteral(const JSTokenLocation& location, TemplateStringListNode* templateStringList, TemplateExpressionListNode* templateExpressionList)
    {
        return m_parserArena.makeNode<TemplateLiteralNode>(location, templateStringList, templateExpressionList);
    }

    ExpressionNode* createTaggedTemplate(const JSTokenLocation& location, ExpressionNode* base, TemplateLiteralNode* templateLiteral, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        auto node = m_parserArena.makeNode<TaggedTemplateNode>(location, base, templateLiteral);
        setExceptionLocation(node, start, divot, end);
        setEndOffset(node, end.offset);
        return node;
    }

    ExpressionNode* createRegExp(const JSTokenLocation& location, UniquedStringImpl* pattern, UniquedStringImpl* flags, const JSTextPosition& start, bool skipSyntaxCheck)
    {
        if (!skipSyntaxCheck && Yarr::hasError(Yarr::checkSyntax(StringView { pattern }, StringView { flags })))
            return nullptr;
<<<<<<< HEAD
        RegExpNode* node = new (m_parserArena) RegExpNode(location, pattern, flags);
        int size = pattern->length() + 2; // + 2 for the two /'s
=======
        RegExpNode* node = m_parserArena.makeNode<RegExpNode>(location, pattern, flags);
        int size = pattern.length() + 2; // + 2 for the two /'s
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        JSTextPosition end = start + size;
        setExceptionLocation(node, start, end, end);
        return node;
    }

    ExpressionNode* createNewExpr(const JSTokenLocation& location, ExpressionNode* expr, ArgumentsNode* arguments, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        NewExprNode* node = m_parserArena.makeNode<NewExprNode>(location, expr, arguments);
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    ExpressionNode* createNewExpr(const JSTokenLocation& location, ExpressionNode* expr, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        NewExprNode* node = m_parserArena.makeNode<NewExprNode>(location, expr);
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    ExpressionNode* createOptionalChain(const JSTokenLocation& location, ExpressionNode* base, ExpressionNode* expr, bool isOutermost)
    {
        if (base)
            base->setIsOptionalChainBase();
        return m_parserArena.makeNode<OptionalChainNode>(location, expr, isOutermost);
    }

    ExpressionNode* createConditionalExpr(const JSTokenLocation& location, ExpressionNode* condition, ExpressionNode* lhs, ExpressionNode* rhs)
    {
        return m_parserArena.makeNode<ConditionalNode>(location, condition, lhs, rhs);
    }

    ExpressionNode* createAssignResolve(const JSTokenLocation& location, UniquedStringImpl* uid, ExpressionNode* rhs, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end, AssignmentContext assignmentContext)
    {
        if (rhs->isBaseFuncExprNode()) {
            auto metadata = static_cast<BaseFuncExprNode*>(rhs)->metadata();
            metadata->setEcmaName(uid);
        } else if (rhs->isClassExprNode())
            static_cast<ClassExprNode*>(rhs)->setEcmaName(uid);
        if (assignmentContext == AssignmentContext::AwaitUsingDeclarationStatement)
            usesAwait();
<<<<<<< HEAD
        AssignResolveNode* node = new (m_parserArena) AssignResolveNode(location, uid, rhs, assignmentContext);
=======
        AssignResolveNode* node = m_parserArena.makeNode<AssignResolveNode>(location, ident, rhs, assignmentContext);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    YieldExprNode* createYield(const JSTokenLocation& location)
    {
        return m_parserArena.makeNode<YieldExprNode>(location, nullptr, /* delegate */ false);
    }

    YieldExprNode* createYield(const JSTokenLocation& location, ExpressionNode* argument, bool delegate, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        YieldExprNode* node = m_parserArena.makeNode<YieldExprNode>(location, argument, delegate);
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    AwaitExprNode* createAwait(const JSTokenLocation& location, ExpressionNode* argument, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
        ASSERT(argument);
        usesAwait();
        AwaitExprNode* node = m_parserArena.makeNode<AwaitExprNode>(location, argument);
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    DefineFieldNode* createDefineField(const JSTokenLocation& location, UniquedStringImpl* uid, ExpressionNode* initializer, DefineFieldNode::Type type)
    {
        if (initializer && type != DefineFieldNode::Type::ComputedName) {
            if (initializer->isBaseFuncExprNode())
                static_cast<BaseFuncExprNode*>(initializer)->metadata()->setEcmaName(uid);
            else if (initializer->isClassExprNode())
                static_cast<ClassExprNode*>(initializer)->setEcmaName(uid);
        }
<<<<<<< HEAD
        return new (m_parserArena) DefineFieldNode(location, uid, initializer, type);
=======
        return m_parserArena.makeNode<DefineFieldNode>(location, ident, initializer, type);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    ClassExprNode* createClassExpr(const JSTokenLocation& location, const ParserClassInfo<ASTBuilder>& classInfo, VariableEnvironment&& classHeadEnvironment, VariableEnvironment&& classEnvironment, ExpressionNode* constructor,
        ExpressionNode* parentClass, PropertyListNode* classElements, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
    {
<<<<<<< HEAD
        SourceCode source = m_sourceCode->subExpression(classInfo.startOffset, classInfo.endOffset);
        SUPPRESS_UNCOUNTED_ARG ClassExprNode* node = new (m_parserArena) ClassExprNode(location, classInfo.className, source, WTF::move(classHeadEnvironment), WTF::move(classEnvironment), constructor, parentClass, classElements);
=======
        SourceCode source = m_sourceCode->subExpression(classInfo.startOffset, classInfo.endOffset, classInfo.startLine, classInfo.startColumn);
        ClassExprNode* node = m_parserArena.makeNode<ClassExprNode>(location, *classInfo.className, source, WTF::move(classHeadEnvironment), WTF::move(classEnvironment), constructor, parentClass, classElements);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        setExceptionLocation(node, start, divot, end);
        return node;
    }

    ExpressionNode* createFunctionExpr(const JSTokenLocation& location, const ParserFunctionInfo<ASTBuilder>& functionInfo)
    {
<<<<<<< HEAD
        SUPPRESS_UNCOUNTED_ARG FuncExprNode* result = new (m_parserArena) FuncExprNode(location, functionInfo.name, functionInfo.body,
            m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset));
        functionInfo.body->setStartOffset(location.startOffset);
=======
        FuncExprNode* result = m_parserArena.makeNode<FuncExprNode>(location, *functionInfo.name, functionInfo.body,
            m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset, functionInfo.startLine, functionInfo.parametersStartColumn));
        functionInfo.body->setLoc(functionInfo.startLine, functionInfo.endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    ExpressionNode* createGeneratorFunctionBody(const JSTokenLocation& location, const ParserFunctionInfo<ASTBuilder>& functionInfo, UniquedStringImpl* name)
    {
        FuncExprNode* result = static_cast<FuncExprNode*>(createFunctionExpr(location, functionInfo));
        if (name)
            result->metadata()->setEcmaName(name);
        return result;
    }

    ExpressionNode* createAsyncFunctionBody(const JSTokenLocation& location, const ParserFunctionInfo<ASTBuilder>& functionInfo, SourceParseMode parseMode, UniquedStringImpl* name)
    {
        if (parseMode == SourceParseMode::AsyncArrowFunctionBodyMode) {
<<<<<<< HEAD
            SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.body->isArrowFunctionBodyExpression() ? functionInfo.endOffset - 1 : functionInfo.endOffset);
            SUPPRESS_UNCOUNTED_ARG FuncExprNode* result = new (m_parserArena) FuncExprNode(location, functionInfo.name, functionInfo.body, source);
            if (name)
=======
            SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.body->isArrowFunctionBodyExpression() ? functionInfo.endOffset - 1 : functionInfo.endOffset, functionInfo.startLine, functionInfo.parametersStartColumn);
            FuncExprNode* result = m_parserArena.makeNode<FuncExprNode>(location, *functionInfo.name, functionInfo.body, source);
            if (!name.isNull())
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
                result->metadata()->setEcmaName(name);
            functionInfo.body->setStartOffset(location.startOffset);
            return result;
        }
        FuncExprNode* result =  static_cast<FuncExprNode*>(createFunctionExpr(location, functionInfo));
        if (name)
            result->metadata()->setEcmaName(name);
        return result;
    }

    ExpressionNode* createMethodDefinition(const JSTokenLocation& location, const ParserFunctionInfo<ASTBuilder>& functionInfo)
    {
<<<<<<< HEAD
        SUPPRESS_UNCOUNTED_ARG MethodDefinitionNode* result = new (m_parserArena) MethodDefinitionNode(location, functionInfo.name, functionInfo.body,
            m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset));
        functionInfo.body->setStartOffset(location.startOffset);
=======
        MethodDefinitionNode* result = m_parserArena.makeNode<MethodDefinitionNode>(location, *functionInfo.name, functionInfo.body,
            m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset, functionInfo.startLine, functionInfo.parametersStartColumn));
        functionInfo.body->setLoc(functionInfo.startLine, functionInfo.endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }
    
    FunctionMetadataNode* createFunctionMetadata(
        const JSTokenLocation& startLocation, const JSTokenLocation& endLocation, 
        unsigned functionStart, int functionNameStart,
        int parametersStart, ImplementationVisibility implementationVisibility, LexicallyScopedFeatures lexicallyScopedFeatures,
        ConstructorKind constructorKind, SuperBinding superBinding,
        unsigned parameterCount,
        SourceParseMode mode, bool isArrowFunctionBodyExpression)
    {
<<<<<<< HEAD
        return new (m_parserArena) FunctionMetadataNode(
            m_parserArena, startLocation, endLocation, functionStart,
=======
        return m_parserArena.makeNode<FunctionMetadataNode>(
            m_parserArena, startLocation, endLocation, startColumn, endColumn, functionStart,
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
            functionNameStart, parametersStart, implementationVisibility,
            lexicallyScopedFeatures, constructorKind, superBinding,
            parameterCount, mode, isArrowFunctionBodyExpression);
    }

    ExpressionNode* createArrowFunctionExpr(const JSTokenLocation& location, const ParserFunctionInfo<ASTBuilder>& functionInfo)
    {
        usesArrowFunction();
<<<<<<< HEAD
        SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.body->isArrowFunctionBodyExpression() ? functionInfo.endOffset - 1 : functionInfo.endOffset);
        SUPPRESS_UNCOUNTED_ARG ArrowFuncExprNode* result = new (m_parserArena) ArrowFuncExprNode(location, functionInfo.name, functionInfo.body, source);
        functionInfo.body->setStartOffset(location.startOffset);
=======
        SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.body->isArrowFunctionBodyExpression() ? functionInfo.endOffset - 1 : functionInfo.endOffset, functionInfo.startLine, functionInfo.parametersStartColumn);
        ArrowFuncExprNode* result = m_parserArena.makeNode<ArrowFuncExprNode>(location, *functionInfo.name, functionInfo.body, source);
        functionInfo.body->setLoc(functionInfo.startLine, functionInfo.endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    ArgumentsNode* createArguments() { return m_parserArena.makeNode<ArgumentsNode>(); }
    ArgumentsNode* createArguments(ArgumentListNode* args, bool hasAssignments) { return m_parserArena.makeNode<ArgumentsNode>(args, hasAssignments); }
    ArgumentListNode* createArgumentsList(const JSTokenLocation& location, ExpressionNode* arg) { return m_parserArena.makeNode<ArgumentListNode>(location, arg); }
    ArgumentListNode* createArgumentsList(const JSTokenLocation& location, ArgumentListNode* args, ExpressionNode* arg) { return m_parserArena.makeNode<ArgumentListNode>(location, args, arg); }

    NEVER_INLINE PropertyNode* createGetterOrSetterProperty(const JSTokenLocation& location, PropertyNode::Type type,
        UniquedStringImpl* name, const ParserFunctionInfo<ASTBuilder>& functionInfo, ClassElementTag tag)
    {
        ASSERT(name);
<<<<<<< HEAD
        functionInfo.body->setStartOffset(location.startOffset);
        functionInfo.body->setEcmaName(name);
        SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset);
        MethodDefinitionNode* methodDef = new (m_parserArena) MethodDefinitionNode(location, nullptr, functionInfo.body, source);
        return new (m_parserArena) PropertyNode(name, methodDef, type, SuperBinding::Needed, tag);
=======
        functionInfo.body->setLoc(functionInfo.startLine, functionInfo.endLine, location.startOffset, location.lineStartOffset);
        functionInfo.body->setEcmaName(*name);
        SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset, functionInfo.startLine, functionInfo.parametersStartColumn);
        MethodDefinitionNode* methodDef = m_parserArena.makeNode<MethodDefinitionNode>(location, m_vm.propertyNames->nullIdentifier, functionInfo.body, source);
        return m_parserArena.makeNode<PropertyNode>(*name, methodDef, type, SuperBinding::Needed, tag);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    NEVER_INLINE PropertyNode* createGetterOrSetterProperty(const JSTokenLocation& location, PropertyNode::Type type,
        ExpressionNode* name, const ParserFunctionInfo<ASTBuilder>& functionInfo, ClassElementTag tag)
    {
        ASSERT(name);
<<<<<<< HEAD
        functionInfo.body->setStartOffset(location.startOffset);
        SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset);
        MethodDefinitionNode* methodDef = new (m_parserArena) MethodDefinitionNode(location, nullptr, functionInfo.body, source);
        return new (m_parserArena) PropertyNode(name, methodDef, type, SuperBinding::Needed, tag);
=======
        functionInfo.body->setLoc(functionInfo.startLine, functionInfo.endLine, location.startOffset, location.lineStartOffset);
        SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset, functionInfo.startLine, functionInfo.parametersStartColumn);
        MethodDefinitionNode* methodDef = m_parserArena.makeNode<MethodDefinitionNode>(location, m_vm.propertyNames->nullIdentifier, functionInfo.body, source);
        return m_parserArena.makeNode<PropertyNode>(name, methodDef, type, SuperBinding::Needed, tag);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    NEVER_INLINE PropertyNode* createGetterOrSetterProperty(VM& vm, ParserArena& parserArena, const JSTokenLocation& location, PropertyNode::Type type,
        double name, const ParserFunctionInfo<ASTBuilder>& functionInfo, ClassElementTag tag)
    {
<<<<<<< HEAD
        functionInfo.body->setStartOffset(location.startOffset);
        SUPPRESS_UNCOUNTED_LOCAL UniquedStringImpl* uid = parserArena.identifierArena().makeNumericIdentifier(vm, name);
        functionInfo.body->setEcmaName(uid);
        SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset);
        MethodDefinitionNode* methodDef = new (m_parserArena) MethodDefinitionNode(location, nullptr, functionInfo.body, source);
        return new (m_parserArena) PropertyNode(uid, methodDef, type, SuperBinding::Needed, tag);
=======
        functionInfo.body->setLoc(functionInfo.startLine, functionInfo.endLine, location.startOffset, location.lineStartOffset);
        const Identifier& ident = parserArena.identifierArena().makeNumericIdentifier(vm, name);
        functionInfo.body->setEcmaName(ident);
        SourceCode source = m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset, functionInfo.startLine, functionInfo.parametersStartColumn);
        MethodDefinitionNode* methodDef = m_parserArena.makeNode<MethodDefinitionNode>(location, vm.propertyNames->nullIdentifier, functionInfo.body, source);
        return m_parserArena.makeNode<PropertyNode>(ident, methodDef, type, SuperBinding::Needed, tag);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    PropertyNode* createProperty(UniquedStringImpl* propertyName, PropertyNode::Type type, SuperBinding superBinding, ClassElementTag tag)
    {
<<<<<<< HEAD
        return new (m_parserArena) PropertyNode(propertyName, type, superBinding, tag);
=======
        return m_parserArena.makeNode<PropertyNode>(*propertyName, type, superBinding, tag);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }
    PropertyNode* createProperty(UniquedStringImpl* propertyName, ExpressionNode* node, PropertyNode::Type type, SuperBinding superBinding, InferName inferName, ClassElementTag tag)
    {
        if (inferName == InferName::Allowed) {
            if (node->isBaseFuncExprNode()) {
                auto metadata = static_cast<BaseFuncExprNode*>(node)->metadata();
                metadata->setEcmaName(propertyName);
            } else if (node->isClassExprNode())
                static_cast<ClassExprNode*>(node)->setEcmaName(propertyName);
        }
<<<<<<< HEAD
        return new (m_parserArena) PropertyNode(propertyName, node, type, superBinding, tag);
=======
        return m_parserArena.makeNode<PropertyNode>(*propertyName, node, type, superBinding, tag);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }
    PropertyNode* createProperty(ExpressionNode* node, PropertyNode::Type type, SuperBinding superBinding, ClassElementTag tag)
    {
        return m_parserArena.makeNode<PropertyNode>(node, type, superBinding, tag);
    }
    PropertyNode* createProperty(VM& vm, ParserArena& parserArena, double propertyName, ExpressionNode* node, PropertyNode::Type type, SuperBinding superBinding, ClassElementTag tag)
    {
        return m_parserArena.makeNode<PropertyNode>(parserArena.identifierArena().makeNumericIdentifier(vm, propertyName), node, type, superBinding, tag);
    }
<<<<<<< HEAD
    PropertyNode* createProperty(ExpressionNode* propertyName, ExpressionNode* node, PropertyNode::Type type, SuperBinding superBinding, ClassElementTag tag) { return new (m_parserArena) PropertyNode(propertyName, node, type, superBinding, tag); }
    PropertyNode* createProperty(UniquedStringImpl* identifier, ExpressionNode* propertyName, ExpressionNode* node, PropertyNode::Type type, SuperBinding superBinding, ClassElementTag tag) { return new (m_parserArena) PropertyNode(identifier, propertyName, node, type, superBinding, tag); }
    PropertyListNode* createPropertyList(const JSTokenLocation& location, PropertyNode* property) { return new (m_parserArena) PropertyListNode(location, property); }
    PropertyListNode* createPropertyList(const JSTokenLocation& location, PropertyNode* property, PropertyListNode* tail) { return new (m_parserArena) PropertyListNode(location, property, tail); }
=======
    PropertyNode* createProperty(ExpressionNode* propertyName, ExpressionNode* node, PropertyNode::Type type, SuperBinding superBinding, ClassElementTag tag) { return m_parserArena.makeNode<PropertyNode>(propertyName, node, type, superBinding, tag); }
    PropertyNode* createProperty(const Identifier* identifier, ExpressionNode* propertyName, ExpressionNode* node, PropertyNode::Type type, SuperBinding superBinding, ClassElementTag tag) { return m_parserArena.makeNode<PropertyNode>(*identifier, propertyName, node, type, superBinding, tag); }
    PropertyListNode* createPropertyList(const JSTokenLocation& location, PropertyNode* property) { return m_parserArena.makeNode<PropertyListNode>(location, property); }
    PropertyListNode* createPropertyList(const JSTokenLocation& location, PropertyNode* property, PropertyListNode* tail) { return m_parserArena.makeNode<PropertyListNode>(location, property, tail); }
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)

    ElementNode* createElementList(int elisions, ExpressionNode* expr) { return m_parserArena.makeNode<ElementNode>(elisions, expr); }
    ElementNode* createElementList(ElementNode* elems, int elisions, ExpressionNode* expr) { return m_parserArena.makeNode<ElementNode>(elems, elisions, expr); }
    ElementNode* createElementList(ArgumentListNode* elems)
    {
        ElementNode* head = m_parserArena.makeNode<ElementNode>(0, elems->m_expr);
        ElementNode* tail = head;
        elems = elems->m_next;
        while (elems) {
            tail = m_parserArena.makeNode<ElementNode>(tail, 0, elems->m_expr);
            elems = elems->m_next;
        }
        return head;
    }

    FormalParameterList createFormalParameterList() { return m_parserArena.makeNode<FunctionParameters>(); }
    void appendParameter(FormalParameterList list, DestructuringPattern pattern, ExpressionNode* defaultValue) 
    { 
        list->append(pattern, defaultValue); 
        tryInferNameInPattern(pattern, defaultValue);
    }

    CaseClauseNode* createClause(ExpressionNode* expr, JSC::SourceElements* statements) { return m_parserArena.makeNode<CaseClauseNode>(expr, statements); }
    ClauseListNode* createClauseList(CaseClauseNode* clause) { return m_parserArena.makeNode<ClauseListNode>(clause); }
    ClauseListNode* createClauseList(ClauseListNode* tail, CaseClauseNode* clause) { return m_parserArena.makeNode<ClauseListNode>(tail, clause); }

    StatementNode* createFuncDeclStatement(const JSTokenLocation& location, const ParserFunctionInfo<ASTBuilder>& functionInfo)
    {
<<<<<<< HEAD
        SUPPRESS_UNCOUNTED_ARG FuncDeclNode* decl = new (m_parserArena) FuncDeclNode(location, functionInfo.name, functionInfo.body,
            m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset));
        if (functionInfo.name == Identifiers::argumentsAtom().impl())
=======
        FuncDeclNode* decl = m_parserArena.makeNode<FuncDeclNode>(location, *functionInfo.name, functionInfo.body,
            m_sourceCode->subExpression(functionInfo.startOffset, functionInfo.endOffset, functionInfo.startLine, functionInfo.parametersStartColumn));
        if (*functionInfo.name == m_vm.propertyNames->arguments)
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
            usesArguments();
        functionInfo.body->setStartOffset(location.startOffset);
        return decl;
    }

    StatementNode* createClassDeclStatement(const JSTokenLocation& location, ClassExprNode* classExpression,
        const JSTextPosition& classStart, const JSTextPosition& classEnd)
    {
<<<<<<< HEAD
        SUPPRESS_UNCOUNTED_ARG ExpressionNode* assign = createAssignResolve(location, classExpression->name(), classExpression, classStart, classStart + 1, classEnd, AssignmentContext::DeclarationStatement);
        ClassDeclNode* decl = new (m_parserArena) ClassDeclNode(location, assign);
        decl->setStartOffset(location.startOffset);
=======
        ExpressionNode* assign = createAssignResolve(location, classExpression->name(), classExpression, classStart, classStart + 1, classEnd, AssignmentContext::DeclarationStatement);
        ClassDeclNode* decl = m_parserArena.makeNode<ClassDeclNode>(location, assign);
        decl->setLoc(startLine, endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return decl;
    }

    StatementNode* createBlockStatement(const JSTokenLocation& location, JSC::SourceElements* elements, VariableEnvironment&& lexicalVariables, DeclarationStacks::FunctionStack&& functionStack)
    {
<<<<<<< HEAD
        BlockNode* block = new (m_parserArena) BlockNode(location, elements, WTF::move(lexicalVariables), WTF::move(functionStack));
        block->setStartOffset(location.startOffset);
=======
        BlockNode* block = m_parserArena.makeNode<BlockNode>(location, elements, WTF::move(lexicalVariables), WTF::move(functionStack));
        block->setLoc(startLine, endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return block;
    }

    StatementNode* createExprStatement(const JSTokenLocation& location, ExpressionNode* expr, const JSTextPosition& start)
    {
<<<<<<< HEAD
        ExprStatementNode* result = new (m_parserArena) ExprStatementNode(location, expr);
        result->setStartOffset(start);
=======
        ExprStatementNode* result = m_parserArena.makeNode<ExprStatementNode>(location, expr);
        result->setLoc(start.line, end, start.offset, start.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    StatementNode* createIfStatement(const JSTokenLocation& location, ExpressionNode* condition, StatementNode* trueBlock, StatementNode* falseBlock)
    {
<<<<<<< HEAD
        IfElseNode* result = new (m_parserArena) IfElseNode(location, condition, trueBlock, falseBlock);
        result->setStartOffset(location.startOffset);
=======
        IfElseNode* result = m_parserArena.makeNode<IfElseNode>(location, condition, trueBlock, falseBlock);
        result->setLoc(start, end, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    StatementNode* createForLoop(const JSTokenLocation& location, ExpressionNode* initializer, ExpressionNode* condition, ExpressionNode* iter, StatementNode* statements, VariableEnvironment&& lexicalVariables, bool initializerContainsClosure)
    {
<<<<<<< HEAD
        ForNode* result = new (m_parserArena) ForNode(location, initializer, condition, iter, statements, WTF::move(lexicalVariables), initializerContainsClosure);
        result->setStartOffset(location.startOffset);
=======
        ForNode* result = m_parserArena.makeNode<ForNode>(location, initializer, condition, iter, statements, WTF::move(lexicalVariables), initializerContainsClosure);
        result->setLoc(start, end, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    StatementNode* createForInLoop(const JSTokenLocation& location, ExpressionNode* lhs, ExpressionNode* iter, StatementNode* statements, const JSTokenLocation&, const JSTextPosition& eStart, const JSTextPosition& eDivot, const JSTextPosition& eEnd, VariableEnvironment&& lexicalVariables)
    {
<<<<<<< HEAD
        ForInNode* result = new (m_parserArena) ForInNode(location, lhs, iter, statements, WTF::move(lexicalVariables));
        result->setStartOffset(location.startOffset);
=======
        ForInNode* result = m_parserArena.makeNode<ForInNode>(location, lhs, iter, statements, WTF::move(lexicalVariables));
        result->setLoc(start, end, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        setExceptionLocation(result, eStart, eDivot, eEnd);
        return result;
    }
    
    StatementNode* createForInLoop(const JSTokenLocation& location, DestructuringPatternNode* pattern, ExpressionNode* iter, StatementNode* statements, const JSTokenLocation& declLocation, const JSTextPosition& eStart, const JSTextPosition& eDivot, const JSTextPosition& eEnd, VariableEnvironment&& lexicalVariables)
    {
<<<<<<< HEAD
        auto lexpr = new (m_parserArena) DestructuringAssignmentNode(declLocation, pattern, nullptr);
        return createForInLoop(location, lexpr, iter, statements, declLocation, eStart, eDivot, eEnd, WTF::move(lexicalVariables));
=======
        auto lexpr = m_parserArena.makeNode<DestructuringAssignmentNode>(declLocation, pattern, nullptr);
        return createForInLoop(location, lexpr, iter, statements, declLocation, eStart, eDivot, eEnd, start, end, WTF::move(lexicalVariables));
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }
    
    StatementNode* createForOfLoop(bool isForAwait, const JSTokenLocation& location, ExpressionNode* lhs, ExpressionNode* iter, StatementNode* statements, const JSTokenLocation&, const JSTextPosition& eStart, const JSTextPosition& eDivot, const JSTextPosition& eEnd, VariableEnvironment&& lexicalVariables)
    {
<<<<<<< HEAD
        ForOfNode* result = new (m_parserArena) ForOfNode(isForAwait, location, lhs, iter, statements, WTF::move(lexicalVariables));
        result->setStartOffset(location.startOffset);
=======
        ForOfNode* result = m_parserArena.makeNode<ForOfNode>(isForAwait, location, lhs, iter, statements, WTF::move(lexicalVariables));
        result->setLoc(start, end, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        setExceptionLocation(result, eStart, eDivot, eEnd);
        if (isForAwait)
            usesAwait();
        return result;
    }
    
    StatementNode* createForOfLoop(bool isForAwait, const JSTokenLocation& location, DestructuringPatternNode* pattern, ExpressionNode* iter, StatementNode* statements, const JSTokenLocation& declLocation, const JSTextPosition& eStart, const JSTextPosition& eDivot, const JSTextPosition& eEnd, VariableEnvironment&& lexicalVariables)
    {
<<<<<<< HEAD
        auto lexpr = new (m_parserArena) DestructuringAssignmentNode(declLocation, pattern, nullptr);
        return createForOfLoop(isForAwait, location, lexpr, iter, statements, declLocation, eStart, eDivot, eEnd, WTF::move(lexicalVariables));
=======
        auto lexpr = m_parserArena.makeNode<DestructuringAssignmentNode>(declLocation, pattern, nullptr);
        return createForOfLoop(isForAwait, location, lexpr, iter, statements, declLocation, eStart, eDivot, eEnd, start, end, WTF::move(lexicalVariables));
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    bool isBindingNode(const DestructuringPattern& pattern)
    {
        return pattern->isBindingNode();
    }

    bool isLocation(const Expression& node)
    {
        return node->isLocation();
    }

    bool isAssignmentLocation(const Expression& node)
    {
        return node->isAssignmentLocation();
    }

    bool isPrivateLocation(const Expression& node)
    {
        return node->isPrivateLocation();
    }

    bool isObjectLiteral(const Expression& node)
    {
        return node->isObjectLiteral();
    }

    bool isArrayLiteral(const Expression& node)
    {
        return node->isArrayLiteral();
    }

    bool isObjectOrArrayLiteral(const Expression& node)
    {
        return isObjectLiteral(node) || isArrayLiteral(node);
    }

    bool isFunctionCall(const Expression& node)
    {
        return node->isFunctionCall();
    }

    bool shouldSkipPauseLocation(StatementNode* statement) const
    {
        return !statement || statement->isLabel();
    }

    StatementNode* createEmptyStatement(const JSTokenLocation& location) { return m_parserArena.makeNode<EmptyStatementNode>(location); }

    StatementNode* createDeclarationStatement(const JSTokenLocation& location, ExpressionNode* expr)
    {
        StatementNode* result;
<<<<<<< HEAD
        result = new (m_parserArena) DeclarationStatement(location, expr);
        result->setStartOffset(location.startOffset);
=======
        result = m_parserArena.makeNode<DeclarationStatement>(location, expr);
        result->setLoc(start, end, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    ExpressionNode* createEmptyVarExpression(const JSTokenLocation& location, UniquedStringImpl* uid)
    {
<<<<<<< HEAD
        return new (m_parserArena) EmptyVarExpression(location, uid);
=======
        return m_parserArena.makeNode<EmptyVarExpression>(location, identifier);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    ExpressionNode* createEmptyLetExpression(const JSTokenLocation& location, UniquedStringImpl* uid)
    {
<<<<<<< HEAD
        return new (m_parserArena) EmptyLetExpression(location, uid);
=======
        return m_parserArena.makeNode<EmptyLetExpression>(location, identifier);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    StatementNode* createReturnStatement(const JSTokenLocation& location, ExpressionNode* expression, const JSTextPosition& start, const JSTextPosition& end)
    {
        ReturnNode* result = m_parserArena.makeNode<ReturnNode>(location, expression);
        setExceptionLocation(result, start, end, end);
        result->setStartOffset(start);
        return result;
    }

    StatementNode* createBreakStatement(const JSTokenLocation& location, UniquedStringImpl* uid, const JSTextPosition& start, const JSTextPosition& end)
    {
<<<<<<< HEAD
        BreakNode* result = new (m_parserArena) BreakNode(location, uid);
=======
        BreakNode* result = m_parserArena.makeNode<BreakNode>(location, *ident);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        setExceptionLocation(result, start, end, end);
        result->setStartOffset(start);
        return result;
    }

    StatementNode* createContinueStatement(const JSTokenLocation& location, UniquedStringImpl* uid, const JSTextPosition& start, const JSTextPosition& end)
    {
<<<<<<< HEAD
        ContinueNode* result = new (m_parserArena) ContinueNode(location, uid);
=======
        ContinueNode* result = m_parserArena.makeNode<ContinueNode>(location, *ident);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        setExceptionLocation(result, start, end, end);
        result->setStartOffset(start);
        return result;
    }

    StatementNode* createTryStatement(const JSTokenLocation& location, StatementNode* tryBlock, DestructuringPatternNode* catchPattern, StatementNode* catchBlock, StatementNode* finallyBlock, VariableEnvironment&& catchEnvironment)
    {
<<<<<<< HEAD
        TryNode* result = new (m_parserArena) TryNode(location, tryBlock, catchPattern, catchBlock, WTF::move(catchEnvironment), finallyBlock);
        result->setStartOffset(location.startOffset);
=======
        TryNode* result = m_parserArena.makeNode<TryNode>(location, tryBlock, catchPattern, catchBlock, WTF::move(catchEnvironment), finallyBlock);
        result->setLoc(startLine, endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    StatementNode* createSwitchStatement(const JSTokenLocation& location, ExpressionNode* expr, ClauseListNode* firstClauses, CaseClauseNode* defaultClause, ClauseListNode* secondClauses, VariableEnvironment&& lexicalVariables, DeclarationStacks::FunctionStack&& functionStack)
    {
<<<<<<< HEAD
        CaseBlockNode* cases = new (m_parserArena) CaseBlockNode(firstClauses, defaultClause, secondClauses);
        SwitchNode* result = new (m_parserArena) SwitchNode(location, expr, cases, WTF::move(lexicalVariables), WTF::move(functionStack));
        result->setStartOffset(location.startOffset);
=======
        CaseBlockNode* cases = m_parserArena.makeNode<CaseBlockNode>(firstClauses, defaultClause, secondClauses);
        SwitchNode* result = m_parserArena.makeNode<SwitchNode>(location, expr, cases, WTF::move(lexicalVariables), WTF::move(functionStack));
        result->setLoc(startLine, endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    StatementNode* createWhileStatement(const JSTokenLocation& location, ExpressionNode* expr, StatementNode* statement)
    {
<<<<<<< HEAD
        WhileNode* result = new (m_parserArena) WhileNode(location, expr, statement);
        result->setStartOffset(location.startOffset);
=======
        WhileNode* result = m_parserArena.makeNode<WhileNode>(location, expr, statement);
        result->setLoc(startLine, endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    StatementNode* createDoWhileStatement(const JSTokenLocation& location, StatementNode* statement, ExpressionNode* expr)
    {
<<<<<<< HEAD
        DoWhileNode* result = new (m_parserArena) DoWhileNode(location, statement, expr);
        result->setStartOffset(location.startOffset);
=======
        DoWhileNode* result = m_parserArena.makeNode<DoWhileNode>(location, statement, expr);
        result->setLoc(startLine, endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    StatementNode* createLabelStatement(const JSTokenLocation& location, UniquedStringImpl* uid, StatementNode* statement, const JSTextPosition& start, const JSTextPosition& end)
    {
<<<<<<< HEAD
        LabelNode* result = new (m_parserArena) LabelNode(location, uid, statement);
=======
        LabelNode* result = m_parserArena.makeNode<LabelNode>(location, *ident, statement);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        setExceptionLocation(result, start, end, end);
        return result;
    }

    StatementNode* createWithStatement(const JSTokenLocation& location, ExpressionNode* expr, StatementNode* statement, unsigned start, const JSTextPosition& end)
    {
        usesWith();
<<<<<<< HEAD
        WithNode* result = new (m_parserArena) WithNode(location, expr, statement, end, end - start);
        result->setStartOffset(location.startOffset);
=======
        WithNode* result = m_parserArena.makeNode<WithNode>(location, expr, statement, end, end - start);
        result->setLoc(startLine, endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }    
    
    StatementNode* createThrowStatement(const JSTokenLocation& location, ExpressionNode* expr, const JSTextPosition& start, const JSTextPosition& end)
    {
<<<<<<< HEAD
        ThrowNode* result = new (m_parserArena) ThrowNode(location, expr);
        result->setStartOffset(start);
=======
        ThrowNode* result = m_parserArena.makeNode<ThrowNode>(location, expr);
        result->setLoc(start.line, end.line, start.offset, start.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        setExceptionLocation(result, start, end, end);
        return result;
    }
    
    StatementNode* createDebugger(const JSTokenLocation& location)
    {
<<<<<<< HEAD
        DebuggerStatementNode* result = new (m_parserArena) DebuggerStatementNode(location);
        result->setStartOffset(location.startOffset);
=======
        DebuggerStatementNode* result = m_parserArena.makeNode<DebuggerStatementNode>(location);
        result->setLoc(startLine, endLine, location.startOffset, location.lineStartOffset);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        return result;
    }

    ModuleNameNode* createModuleName(const JSTokenLocation& location, UniquedStringImpl* moduleName)
    {
        return m_parserArena.makeNode<ModuleNameNode>(location, moduleName);
    }

    ImportSpecifierNode* createImportSpecifier(const JSTokenLocation& location, UniquedStringImpl* importedName, UniquedStringImpl* localName)
    {
        return m_parserArena.makeNode<ImportSpecifierNode>(location, importedName, localName);
    }

    ImportSpecifierListNode* createImportSpecifierList()
    {
        return m_parserArena.makeNode<ImportSpecifierListNode>();
    }

    void appendImportSpecifier(ImportSpecifierListNode* specifierList, ImportSpecifierNode* specifier)
    {
        specifierList->append(specifier);
    }

    ImportAttributesListNode* createImportAttributesList()
    {
        return m_parserArena.makeNode<ImportAttributesListNode>();
    }

    void appendImportAttribute(ImportAttributesListNode* attributesList, UniquedStringImpl* key, UniquedStringImpl* value)
    {
        attributesList->append(key, value);
    }

    StatementNode* createImportDeclaration(const JSTokenLocation& location, ImportDeclarationNode::ImportType type, ImportSpecifierListNode* importSpecifierList, ModuleNameNode* moduleName, ImportAttributesListNode* importAttributesList)
    {
        return m_parserArena.makeNode<ImportDeclarationNode>(location, type, importSpecifierList, moduleName, importAttributesList);
    }

    StatementNode* createExportAllDeclaration(const JSTokenLocation& location, ModuleNameNode* moduleName, ImportAttributesListNode* importAttributesList)
    {
        return m_parserArena.makeNode<ExportAllDeclarationNode>(location, moduleName, importAttributesList);
    }

    StatementNode* createExportDefaultDeclaration(const JSTokenLocation& location, StatementNode* declaration, UniquedStringImpl* localName)
    {
        return m_parserArena.makeNode<ExportDefaultDeclarationNode>(location, declaration, localName);
    }

    StatementNode* createExportLocalDeclaration(const JSTokenLocation& location, StatementNode* declaration)
    {
        return m_parserArena.makeNode<ExportLocalDeclarationNode>(location, declaration);
    }

    StatementNode* createExportNamedDeclaration(const JSTokenLocation& location, ExportSpecifierListNode* exportSpecifierList, ModuleNameNode* moduleName, ImportAttributesListNode* importAttributesList)
    {
        return m_parserArena.makeNode<ExportNamedDeclarationNode>(location, exportSpecifierList, moduleName, importAttributesList);
    }

    ExportSpecifierNode* createExportSpecifier(const JSTokenLocation& location, UniquedStringImpl* localName, UniquedStringImpl* exportedName)
    {
        return m_parserArena.makeNode<ExportSpecifierNode>(location, localName, exportedName);
    }

    ExportSpecifierListNode* createExportSpecifierList()
    {
        return m_parserArena.makeNode<ExportSpecifierListNode>();
    }

    void appendExportSpecifier(ExportSpecifierListNode* specifierList, ExportSpecifierNode* specifier)
    {
        specifierList->append(specifier);
    }

    void appendStatement(JSC::SourceElements* elements, JSC::StatementNode* statement)
    {
        elements->append(statement);
    }

    CommaNode* createCommaExpr(const JSTokenLocation& location, ExpressionNode* node)
    {
        return m_parserArena.makeNode<CommaNode>(location, node);
    }

    CommaNode* appendToCommaExpr(const JSTokenLocation& location, ExpressionNode* tail, ExpressionNode* next)
    {
        ASSERT(tail->isCommaNode());
        ASSERT(next);
        CommaNode* newTail = m_parserArena.makeNode<CommaNode>(location, next);
        static_cast<CommaNode*>(tail)->setNext(newTail);
        return newTail;
    }

    int evalCount() const { return m_evalCount; }

    void appendBinaryExpressionInfo(int& operandStackDepth, ExpressionNode* current, const JSTextPosition& exprStart, const JSTextPosition& lhs, const JSTextPosition& rhs, bool hasAssignments)
    {
        operandStackDepth++;
        m_binaryOperandStack.append(std::make_pair(current, BinaryOpInfo(exprStart, lhs, rhs, hasAssignments)));
    }

    // Logic to handle datastructures used during parsing of binary expressions
    void operatorStackPop(int& operatorStackDepth)
    {
        operatorStackDepth--;
        m_binaryOperatorStack.removeLast();
    }
    bool operatorStackShouldReduce(int precedence)
    {
        // If the current precedence of the operator stack is the same to the one of the given operator,
        // it depends on the associative whether we reduce the stack.
        // If the operator is right associative, we should not reduce the stack right now.
        if (precedence == m_binaryOperatorStack.last().second)
            return !(m_binaryOperatorStack.last().first & RightAssociativeBinaryOpTokenFlag);
        return precedence < m_binaryOperatorStack.last().second;
    }
    const BinaryOperand& getFromOperandStack(int i) { return m_binaryOperandStack[m_binaryOperandStack.size() + i]; }
    void shrinkOperandStackBy(int& operandStackDepth, int amount)
    {
        operandStackDepth -= amount;
        ASSERT(operandStackDepth >= 0);
        m_binaryOperandStack.shrink(m_binaryOperandStack.size() - amount);
    }
    void appendBinaryOperation(const JSTokenLocation& location, int& operandStackDepth, int&, const BinaryOperand& lhs, const BinaryOperand& rhs)
    {
        operandStackDepth++;
        m_binaryOperandStack.append(std::make_pair(makeBinaryNode(location, m_binaryOperatorStack.last().first, lhs, rhs), BinaryOpInfo(lhs.second, rhs.second)));
    }
    void operatorStackAppend(int& operatorStackDepth, int op, int precedence)
    {
        operatorStackDepth++;
        m_binaryOperatorStack.append(std::make_pair(op, precedence));
    }
    ExpressionNode* popOperandStack(int&)
    {
        ExpressionNode* result = m_binaryOperandStack.last().first;
        m_binaryOperandStack.removeLast();
        return result;
    }
    
    void appendUnaryToken(int& tokenStackDepth, int type, const JSTextPosition& start)
    {
        tokenStackDepth++;
        m_unaryTokenStack.append(std::make_pair(type, start));
    }

    int unaryTokenStackLastType(int&)
    {
        return m_unaryTokenStack.last().first;
    }
    
    const JSTextPosition& unaryTokenStackLastStart(int&)
    {
        return m_unaryTokenStack.last().second;
    }
    
    void unaryTokenStackRemoveLast(int& tokenStackDepth)
    {
        tokenStackDepth--;
        m_unaryTokenStack.removeLast();
    }

    int unaryTokenStackDepth() const
    {
        return m_unaryTokenStack.size();
    }

    void setUnaryTokenStackDepth(int oldDepth)
    {
        m_unaryTokenStack.shrink(oldDepth);
    }
    
    void assignmentStackAppend(int& assignmentStackDepth, ExpressionNode* node, const JSTextPosition& start, const JSTextPosition& divot, int assignmentCount, Operator op)
    {
        assignmentStackDepth++;
        m_assignmentInfoStack.append(AssignmentInfo(node, start, divot, assignmentCount, op));
    }

    ExpressionNode* createAssignment(const JSTokenLocation& location, int& assignmentStackDepth, ExpressionNode* rhs, int initialAssignmentCount, int currentAssignmentCount, const JSTextPosition& lastTokenEnd)
    {
        AssignmentInfo& info = m_assignmentInfoStack.last();
        checkArgumentsLengthModification(info.m_node);
        // The parser counts this assignment itself right after recording m_initAssignments.
        bool rightHasAssignments = info.m_initAssignments + 1 != currentAssignmentCount;
        ExpressionNode* result = makeAssignNode(location, info.m_node, info.m_op, rhs, info.m_initAssignments != initialAssignmentCount, rightHasAssignments, info.m_start, info.m_divot + 1, lastTokenEnd);
        m_assignmentInfoStack.removeLast();
        assignmentStackDepth--;
        return result;
    }

    PropertyNode::Type getType(const Property& property) const { return property->type(); }
    bool isUnderscoreProtoSetter(const Property& property) const { return PropertyNode::isUnderscoreProtoSetter(*property); }
    bool isResolve(ExpressionNode* expr) const { return expr->isResolveNode(); }

    ExpressionNode* createDestructuringAssignment(const JSTokenLocation& location, DestructuringPattern pattern, ExpressionNode* initializer)
    {
        return m_parserArena.makeNode<DestructuringAssignmentNode>(location, pattern, initializer);
    }
    
    ArrayPattern createArrayPattern(const JSTokenLocation&)
    {
        return m_parserArena.makeNode<ArrayPatternNode>();
    }
    
    void appendArrayPatternSkipEntry(ArrayPattern node, const JSTokenLocation& location)
    {
        node->appendIndex(ArrayPatternNode::BindingType::Elision, location, nullptr, nullptr);
    }

    void appendArrayPatternEntry(ArrayPattern node, const JSTokenLocation& location, DestructuringPattern pattern, ExpressionNode* defaultValue)
    {
        node->appendIndex(ArrayPatternNode::BindingType::Element, location, pattern, defaultValue);
        tryInferNameInPattern(pattern, defaultValue);
    }

    void appendArrayPatternRestEntry(ArrayPattern node, const JSTokenLocation& location, DestructuringPattern pattern)
    {
        node->appendIndex(ArrayPatternNode::BindingType::RestElement, location, pattern, nullptr);
    }

    void finishArrayPattern(ArrayPattern node, const JSTextPosition& divotStart, const JSTextPosition& divot, const JSTextPosition& divotEnd)
    {
        setExceptionLocation(node, divotStart, divot, divotEnd);
    }
    
    ObjectPattern createObjectPattern(const JSTokenLocation&)
    {
        return m_parserArena.makeNode<ObjectPatternNode>();
    }

    void appendObjectPatternEntry(ObjectPattern node, const JSTokenLocation& location, bool wasString, UniquedStringImpl* identifier, DestructuringPattern pattern, ExpressionNode* defaultValue)
    {
        node->appendEntry(location, identifier, wasString, pattern, defaultValue, ObjectPatternNode::BindingType::Element);
        tryInferNameInPattern(pattern, defaultValue);
    }

    void appendObjectPatternEntry(ObjectPattern node, const JSTokenLocation& location, ExpressionNode* propertyExpression, DestructuringPattern pattern, ExpressionNode* defaultValue)
    {
        node->appendEntry(location, propertyExpression, pattern, defaultValue, ObjectPatternNode::BindingType::Element);
        tryInferNameInPattern(pattern, defaultValue);
    }
    
    void appendObjectPatternRestEntry(ObjectPattern node, const JSTokenLocation& location, DestructuringPattern pattern)
    {
        node->appendEntry(location, nullptr, pattern, nullptr, ObjectPatternNode::BindingType::RestElement);
    }

    void setContainsObjectRestElement(ObjectPattern node, bool containsRestElement)
    {
        node->setContainsRestElement(containsRestElement);
    }
    
    void setContainsComputedProperty(ObjectPattern node, bool containsComputedProperty)
    {
        node->setContainsComputedProperty(containsComputedProperty);
    }

    void finishObjectPattern(ObjectPattern node, const JSTextPosition& divotStart, const JSTextPosition& divot, const JSTextPosition& divotEnd)
    {
        setExceptionLocation(node, divotStart, divot, divotEnd);
    }

    BindingPattern createBindingLocation(const JSTokenLocation&, UniquedStringImpl* boundProperty, const JSTextPosition& start, const JSTextPosition& end, AssignmentContext context)
    {
        if (context == AssignmentContext::AwaitUsingDeclarationStatement)
            usesAwait();
        return m_parserArena.makeNode<BindingNode>(boundProperty, start, end, context);
    }

    RestParameterNode* createRestParameter(DestructuringPatternNode* pattern, size_t numParametersToSkip)
    {
        return m_parserArena.makeNode<RestParameterNode>(pattern, numParametersToSkip);
    }

    AssignmentElement createAssignmentElement(const Expression& assignmentTarget, const JSTextPosition& start, const JSTextPosition& end)
    {
        checkArgumentsLengthModification(assignmentTarget);
        return m_parserArena.makeNode<AssignmentElementNode>(assignmentTarget, start, end);
    }

    void setEndOffset(Node* node, int offset)
    {
        node->setEndOffset(offset);
    }

    int endOffset(Node* node)
    {
        return node->endOffset();
    }

    void setStartOffset(CaseClauseNode* node, int offset)
    {
        node->setStartOffset(offset);
    }

    void setStartOffset(Node* node, int offset)
    {
        node->setStartOffset(offset);
    }

    JSTextPosition breakpointLocation(Node* node)
    {
        node->setNeedsDebugHook();
        return node->position();
    }

    void propagateArgumentsUse() { usesArguments(); }

    bool hasArgumentsFeature() const { return m_scope.m_features & ArgumentsFeature; }

private:
    struct Scope {
        Scope() = default;

        int m_features { 0 };
    };

    void checkArgumentsLengthModification(const ExpressionNode* node)
    {
        // Since we exclude pattern `arguments.length` to enable ArgumentsFeature,
        // we need re-enable ArgumentsFeature for `arguments.length` modification.
        if (node && node->isArgumentsLengthAccess())
            usesArguments();
    }

    static void setExceptionLocation(ThrowableExpressionData* node, const JSTextPosition& divotStart, const JSTextPosition& divot, const JSTextPosition& divotEnd)
    {
        ASSERT(divot && divotStart && divotEnd);
        node->setExceptionSourceCode(divot, divotStart, divotEnd);
    }

    void usesThis() { m_scope.m_features |= ThisFeature; }
    void usesArrowFunction() { m_scope.m_features |= ArrowFunctionFeature; }
    void usesArguments() { m_scope.m_features |= ArgumentsFeature; }
    void usesWith() { m_scope.m_features |= WithFeature; }
    void usesSuperCall() { m_scope.m_features |= SuperCallFeature; }
    void usesSuperProperty() { m_scope.m_features |= SuperPropertyFeature; }
    void usesEval() 
    {
        m_evalCount++;
        m_scope.m_features |= EvalFeature;
    }
    void usesNewTarget() { m_scope.m_features |= NewTargetFeature; }
    void usesAwait() { m_scope.m_features |= AwaitFeature; }
    ExpressionNode* createIntegerLikeNumber(const JSTokenLocation& location, double d)
    {
        return m_parserArena.makeNode<IntegerNode>(location, d);
    }
    ExpressionNode* createDoubleLikeNumber(const JSTokenLocation& location, double d)
    {
        return m_parserArena.makeNode<DoubleNode>(location, d);
    }
    ExpressionNode* createBigIntWithSign(const JSTokenLocation& location, UniquedStringImpl* bigInt, uint8_t radix, bool sign)
    {
        return m_parserArena.makeNode<BigIntNode>(location, bigInt, radix, sign);
    }
    ExpressionNode* createNumberFromBinaryOperation(const JSTokenLocation& location, double value, const NumberNode& originalNodeA, const NumberNode& originalNodeB)
    {
        if (originalNodeA.isIntegerNode() && originalNodeB.isIntegerNode())
            return createIntegerLikeNumber(location, value);
        return createDoubleLikeNumber(location, value);
    }
    ExpressionNode* createNumberFromUnaryOperation(const JSTokenLocation& location, double value, const NumberNode& originalNode)
    {
        if (originalNode.isIntegerNode())
            return createIntegerLikeNumber(location, value);
        return createDoubleLikeNumber(location, value);
    }
    ExpressionNode* createBigIntFromUnaryOperation(const JSTokenLocation& location, bool sign, const BigIntNode& originalNode)
    {
        return createBigIntWithSign(location, originalNode.identifier(), originalNode.radix(), sign);
    }

    void tryInferNameInPattern(DestructuringPattern pattern, ExpressionNode* defaultValue)
    {
        if (!defaultValue)
            return;

        if (pattern->isBindingNode()) {
            SUPPRESS_UNCOUNTED_LOCAL UniquedStringImpl* uid = static_cast<BindingNode*>(pattern)->boundProperty();
            tryInferNameInPatternWithIdentifier(uid, defaultValue);
        } else if (pattern->isAssignmentElementNode()) {
            const ExpressionNode* assignmentTarget = static_cast<AssignmentElementNode*>(pattern)->assignmentTarget();
            if (assignmentTarget->isResolveNode() && !assignmentTarget->isParenthesized()) {
                SUPPRESS_UNCOUNTED_LOCAL UniquedStringImpl* uid = static_cast<const ResolveNode*>(assignmentTarget)->ident();
                tryInferNameInPatternWithIdentifier(uid, defaultValue);
            }
        }
    }

    void tryInferNameInPatternWithIdentifier(UniquedStringImpl* uid, ExpressionNode* defaultValue)
    {
        if (defaultValue->isBaseFuncExprNode()) {
            auto metadata = static_cast<BaseFuncExprNode*>(defaultValue)->metadata();
            metadata->setEcmaName(uid);
        } else if (defaultValue->isClassExprNode())
            static_cast<ClassExprNode*>(defaultValue)->setEcmaName(uid);
    }

    VM& m_vm;
    ParserArena& m_parserArena;
    SourceCode* m_sourceCode;
    Scope m_scope;
    Vector<BinaryOperand, 10, UnsafeVectorOverflow> m_binaryOperandStack;
    Vector<AssignmentInfo, 10, UnsafeVectorOverflow> m_assignmentInfoStack;
    Vector<std::pair<int, int>, 10, UnsafeVectorOverflow> m_binaryOperatorStack;
    Vector<std::pair<int, JSTextPosition>, 10, UnsafeVectorOverflow> m_unaryTokenStack;
    int m_evalCount;
};

ExpressionNode* ASTBuilder::makeTypeOfNode(const JSTokenLocation& location, ExpressionNode* expr, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
{
    if (expr->isResolveNode()) {
        ResolveNode* resolve = static_cast<ResolveNode*>(expr);
<<<<<<< HEAD
        return new (m_parserArena) TypeOfResolveNode(location, resolve->ident(), start, divot, end);
=======
        return m_parserArena.makeNode<TypeOfResolveNode>(location, resolve->identifier(), start, divot, end);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }
    return m_parserArena.makeNode<TypeOfValueNode>(location, expr);
}

ExpressionNode* ASTBuilder::makeDeleteNode(const JSTokenLocation& location, ExpressionNode* expr, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
{
    if (expr->isOptionalChain()) {
        OptionalChainNode* optionalChain = static_cast<OptionalChainNode*>(expr);
        if (optionalChain->expr()->isLocation()) {
            ASSERT(!optionalChain->expr()->isResolveNode());
            optionalChain->setExpr(makeDeleteNode(location, optionalChain->expr(), start, divot, end));
            return optionalChain;
        }
    }

    if (!expr->isLocation())
        return m_parserArena.makeNode<DeleteValueNode>(location, expr);
    if (expr->isResolveNode()) {
        ResolveNode* resolve = static_cast<ResolveNode*>(expr);
<<<<<<< HEAD
        return new (m_parserArena) DeleteResolveNode(location, resolve->ident(), divot, start, end);
=======
        return m_parserArena.makeNode<DeleteResolveNode>(location, resolve->identifier(), divot, start, end);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }
    if (expr->isBracketAccessorNode()) {
        BracketAccessorNode* bracket = static_cast<BracketAccessorNode*>(expr);
        return m_parserArena.makeNode<DeleteBracketNode>(location, bracket->base(), bracket->subscript(), divot, start, end);
    }
    ASSERT(expr->isDotAccessorNode());
    checkArgumentsLengthModification(expr);
    DotAccessorNode* dot = static_cast<DotAccessorNode*>(expr);
<<<<<<< HEAD
    return new (m_parserArena) DeleteDotNode(location, dot->base(), dot->ident(), divot, start, end);
=======
    return m_parserArena.makeNode<DeleteDotNode>(location, dot->base(), dot->identifier(), divot, start, end);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
}

ExpressionNode* ASTBuilder::makeNegateNode(const JSTokenLocation& location, ExpressionNode* n)
{
    if (n->isNumber()) {
        const NumberNode& numberNode = static_cast<const NumberNode&>(*n);
        return createNumberFromUnaryOperation(location, -numberNode.value(), numberNode);
    }

    if (n->isBigInt()) {
        const BigIntNode& bigIntNode = static_cast<const BigIntNode&>(*n);
        return createBigIntFromUnaryOperation(location, !bigIntNode.sign(), bigIntNode);
    }

    return m_parserArena.makeNode<NegateNode>(location, n);
}

ExpressionNode* ASTBuilder::makeBitwiseNotNode(const JSTokenLocation& location, ExpressionNode* expr)
{
    if (expr->isNumber())
        return createIntegerLikeNumber(location, ~toInt32(static_cast<NumberNode*>(expr)->value()));
    return m_parserArena.makeNode<BitwiseNotNode>(location, expr);
}

ExpressionNode* ASTBuilder::makePowNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createNumberFromBinaryOperation(location, operationMathPow(numberExpr1.value(), numberExpr2.value()), numberExpr1, numberExpr2);
    }

<<<<<<< HEAD
    return new (m_parserArena) PowNode(location, expr1, expr2, rightHasAssignments);
=======
    if (strippedExpr1->isNumber())
        expr1 = strippedExpr1;
    if (strippedExpr2->isNumber())
        expr2 = strippedExpr2;

    return m_parserArena.makeNode<PowNode>(location, expr1, expr2, rightHasAssignments);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
}

ExpressionNode* ASTBuilder::makeMultNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createNumberFromBinaryOperation(location, numberExpr1.value() * numberExpr2.value(), numberExpr1, numberExpr2);
    }

    if (expr1->isNumber() && static_cast<NumberNode*>(expr1)->value() == 1)
<<<<<<< HEAD
        return createUnaryPlus(location, expr2);

    if (expr2->isNumber() && static_cast<NumberNode*>(expr2)->value() == 1)
        return createUnaryPlus(location, expr1);
=======
        return m_parserArena.makeNode<UnaryPlusNode>(location, expr2);

    if (expr2->isNumber() && static_cast<NumberNode*>(expr2)->value() == 1)
        return m_parserArena.makeNode<UnaryPlusNode>(location, expr1);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)

    return m_parserArena.makeNode<MultNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeDivNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        double result = numberExpr1.value() / numberExpr2.value();
        if (truncateDoubleToInt64(result) == result)
            return createNumberFromBinaryOperation(location, result, numberExpr1, numberExpr2);
        return createDoubleLikeNumber(location, result);
    }
    return m_parserArena.makeNode<DivNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeModNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createIntegerLikeNumber(location, fmod(numberExpr1.value(), numberExpr2.value()));
    }
    return m_parserArena.makeNode<ModNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeAddNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{

    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createNumberFromBinaryOperation(location, numberExpr1.value() + numberExpr2.value(), numberExpr1, numberExpr2);
    }
    return m_parserArena.makeNode<AddNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeSubNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createNumberFromBinaryOperation(location, numberExpr1.value() - numberExpr2.value(), numberExpr1, numberExpr2);
    }
    return m_parserArena.makeNode<SubNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeLeftShiftNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createIntegerLikeNumber(location, toInt32(numberExpr1.value()) << (toUInt32(numberExpr2.value()) & 0x1f));
    }
    return m_parserArena.makeNode<LeftShiftNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeRightShiftNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createIntegerLikeNumber(location, toInt32(numberExpr1.value()) >> (toUInt32(numberExpr2.value()) & 0x1f));
    }
    return m_parserArena.makeNode<RightShiftNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeURightShiftNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createIntegerLikeNumber(location, toUInt32(numberExpr1.value()) >> (toUInt32(numberExpr2.value()) & 0x1f));
    }
    return m_parserArena.makeNode<UnsignedRightShiftNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeBitOrNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createIntegerLikeNumber(location, toInt32(numberExpr1.value()) | toInt32(numberExpr2.value()));
    }
    return m_parserArena.makeNode<BitOrNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeBitAndNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createIntegerLikeNumber(location, toInt32(numberExpr1.value()) & toInt32(numberExpr2.value()));
    }
    return m_parserArena.makeNode<BitAndNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeBitXOrNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2, bool rightHasAssignments)
{
    if (expr1->isNumber() && expr2->isNumber()) {
        const NumberNode& numberExpr1 = static_cast<NumberNode&>(*expr1);
        const NumberNode& numberExpr2 = static_cast<NumberNode&>(*expr2);
        return createIntegerLikeNumber(location, toInt32(numberExpr1.value()) ^ toInt32(numberExpr2.value()));
    }
    return m_parserArena.makeNode<BitXOrNode>(location, expr1, expr2, rightHasAssignments);
}

ExpressionNode* ASTBuilder::makeCoalesceNode(const JSTokenLocation& location, ExpressionNode* expr1, ExpressionNode* expr2)
{
    // Optimization for `x?.y ?? z`.
    if (expr1->isOptionalChain()) {
        OptionalChainNode* optionalChain = static_cast<OptionalChainNode*>(expr1);
        if (!optionalChain->expr()->isDeleteNode()) {
            constexpr bool hasAbsorbedOptionalChain = true;
            return m_parserArena.makeNode<CoalesceNode>(location, optionalChain->expr(), expr2, hasAbsorbedOptionalChain);
        }
    }
    constexpr bool hasAbsorbedOptionalChain = false;
    return m_parserArena.makeNode<CoalesceNode>(location, expr1, expr2, hasAbsorbedOptionalChain);
}

ExpressionNode* ASTBuilder::makeStaticBlockFunctionCallNode(const JSTokenLocation& location, ExpressionNode* func, const JSTextPosition& divot, const JSTextPosition& divotStart, const JSTextPosition& divotEnd)
{
    return m_parserArena.makeNode<StaticBlockFunctionCallNode>(location, func, divot, divotStart, divotEnd);
}

ExpressionNode* ASTBuilder::makeFunctionCallNode(const JSTokenLocation& location, ExpressionNode* func, bool previousBaseWasSuper, ArgumentsNode* args, const JSTextPosition& divotStart, const JSTextPosition& divot, const JSTextPosition& divotEnd, size_t callOrApplyChildDepth, bool isOptionalCall)
{
    if (func->isSuperNode())
        usesSuperCall();

    if (func->isBytecodeIntrinsicNode()) {
        ASSERT(!isOptionalCall);
        BytecodeIntrinsicNode* intrinsic = static_cast<BytecodeIntrinsicNode*>(func);
        if (intrinsic->type() == BytecodeIntrinsicNode::Type::Constant && intrinsic->entry().type() == BytecodeIntrinsicRegistry::Type::Emitter)
<<<<<<< HEAD
            return new (m_parserArena) BytecodeIntrinsicNode(BytecodeIntrinsicNode::Type::Function, location, intrinsic->entry(), intrinsic->ident(), args, divot, divotStart, divotEnd);
=======
            return m_parserArena.makeNode<BytecodeIntrinsicNode>(BytecodeIntrinsicNode::Type::Function, location, intrinsic->entry(), intrinsic->identifier(), args, divot, divotStart, divotEnd);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    if (isOptionalCall && func->isOptionalChain()) {
        OptionalChainNode* optionalChain = static_cast<OptionalChainNode*>(func);
        if (optionalChain->expr()->isLocation()) {
            ASSERT(!optionalChain->expr()->isResolveNode());
            // We must take care to preserve our `this` value in cases like `a?.b?.()`.
            return makeFunctionCallNode(location, optionalChain->expr(), previousBaseWasSuper, args, divotStart, divot, divotEnd, callOrApplyChildDepth, isOptionalCall);
        }
    }

    if (!func->isLocation())
        return m_parserArena.makeNode<FunctionCallValueNode>(location, func, args, divot, divotStart, divotEnd, isOptionalCall);
    if (func->isResolveNode()) {
        ResolveNode* resolve = static_cast<ResolveNode*>(func);
        UniquedStringImpl* uid = resolve->ident();
        if (uid == Identifiers::evalAtom().impl() && !isOptionalCall) {
            usesEval();
            return m_parserArena.makeNode<EvalFunctionCallNode>(location, args, divot, divotStart, divotEnd);
        }
<<<<<<< HEAD
        return new (m_parserArena) FunctionCallResolveNode(location, uid, args, divot, divotStart, divotEnd, isOptionalCall);
=======
        return m_parserArena.makeNode<FunctionCallResolveNode>(location, identifier, args, divot, divotStart, divotEnd, isOptionalCall);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }
    if (func->isBracketAccessorNode()) {
        BracketAccessorNode* bracket = static_cast<BracketAccessorNode*>(func);
        FunctionCallBracketNode* node = m_parserArena.makeNode<FunctionCallBracketNode>(location, bracket->base(), bracket->subscript(), bracket->subscriptHasAssignments(), args, divot, divotStart, divotEnd, isOptionalCall);
        node->setSubexpressionInfo(bracket->divot(), bracket->divotEnd().offset);
        return node;
    }
    ASSERT(func->isDotAccessorNode());
    DotAccessorNode* dot = static_cast<DotAccessorNode*>(func);
    FunctionCallDotNode* node = nullptr;
<<<<<<< HEAD
    if (!previousBaseWasSuper && (dot->ident() == Identifiers::callAtom().impl() || dot->ident() == Identifiers::callPrivateName().impl()))
        node = new (m_parserArena) CallFunctionCallDotNode(location, dot->base(), dot->ident(), dot->type(), args, divot, divotStart, divotEnd, isOptionalCall, callOrApplyChildDepth);
    else if (!previousBaseWasSuper && (dot->ident() == Identifiers::applyAtom().impl() || dot->ident() == Identifiers::applyPrivateName().impl())) {
        // FIXME: This check is only needed because we haven't taught the bytecode generator to inline
        // Reflect.apply yet. See https://bugs.webkit.org/show_bug.cgi?id=190668.
        if (!dot->base()->isResolveNode() || static_cast<ResolveNode*>(dot->base())->ident() != Identifiers::ReflectAtom().impl())
            node = new (m_parserArena) ApplyFunctionCallDotNode(location, dot->base(), dot->ident(), dot->type(), args, divot, divotStart, divotEnd, isOptionalCall, callOrApplyChildDepth);
    } else if (!previousBaseWasSuper
        && dot->ident() == Identifiers::hasOwnPropertyAtom().impl()
=======
    if (!previousBaseWasSuper && (dot->identifier() == m_vm.propertyNames->builtinNames().callPublicName() || dot->identifier() == m_vm.propertyNames->builtinNames().callPrivateName()))
        node = m_parserArena.makeNode<CallFunctionCallDotNode>(location, dot->base(), dot->identifier(), dot->type(), args, divot, divotStart, divotEnd, isOptionalCall, callOrApplyChildDepth);
    else if (!previousBaseWasSuper && (dot->identifier() == m_vm.propertyNames->builtinNames().applyPublicName() || dot->identifier() == m_vm.propertyNames->builtinNames().applyPrivateName())) {
        // FIXME: This check is only needed because we haven't taught the bytecode generator to inline
        // Reflect.apply yet. See https://bugs.webkit.org/show_bug.cgi?id=190668.
        if (!dot->base()->isResolveNode() || static_cast<ResolveNode*>(dot->base())->identifier() != m_vm.propertyNames->Reflect)
            node = m_parserArena.makeNode<ApplyFunctionCallDotNode>(location, dot->base(), dot->identifier(), dot->type(), args, divot, divotStart, divotEnd, isOptionalCall, callOrApplyChildDepth);
    } else if (!previousBaseWasSuper 
        && dot->identifier() == m_vm.propertyNames->hasOwnProperty
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        && args->m_listNode
        && args->m_listNode->m_expr
        && args->m_listNode->m_expr->isResolveNode()
        && !args->m_listNode->m_next
        && (dot->base()->isResolveNode() || dot->base()->isThisNode())) {
        // We match the AST pattern:
        // <resolveNode|thisNode>.hasOwnProperty(<resolveNode>)
        // i.e:
        // o.hasOwnProperty(p)
<<<<<<< HEAD
        node = new (m_parserArena) HasOwnPropertyFunctionCallDotNode(location, dot->base(), dot->ident(), dot->type(), args, divot, divotStart, divotEnd, isOptionalCall);
    } else if (dot->ident() == Identifiers::constructAtom().impl()
        && dot->base()->isResolveNode()
        && static_cast<ResolveNode*>(dot->base())->ident() == Identifiers::ReflectAtom().impl()
        && args->m_listNode
        && args->m_listNode->m_next) {
        node = new (m_parserArena) ReflectConstructFunctionCallDotNode(location, dot->base(), dot->ident(), dot->type(), args, divot, divotStart, divotEnd, isOptionalCall);
    }
    if (!node)
        node = new (m_parserArena) FunctionCallDotNode(location, dot->base(), dot->ident(), dot->type(), args, divot, divotStart, divotEnd, isOptionalCall);
=======
        node = m_parserArena.makeNode<HasOwnPropertyFunctionCallDotNode>(location, dot->base(), dot->identifier(), dot->type(), args, divot, divotStart, divotEnd, isOptionalCall);
    }
    if (!node)
        node = m_parserArena.makeNode<FunctionCallDotNode>(location, dot->base(), dot->identifier(), dot->type(), args, divot, divotStart, divotEnd, isOptionalCall);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    node->setSubexpressionInfo(dot->divot(), dot->divotEnd().offset);
    return node;
}

ExpressionNode* ASTBuilder::makeBinaryNode(const JSTokenLocation& location, int token, std::pair<ExpressionNode*, BinaryOpInfo> lhs, std::pair<ExpressionNode*, BinaryOpInfo> rhs)
{
    switch (token) {
    case COALESCE:
        return makeCoalesceNode(location, lhs.first, rhs.first);

    case OR:
        return m_parserArena.makeNode<LogicalOpNode>(location, lhs.first, rhs.first, LogicalOperator::Or);

    case AND:
        return m_parserArena.makeNode<LogicalOpNode>(location, lhs.first, rhs.first, LogicalOperator::And);

    case BITOR:
        return makeBitOrNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case BITXOR:
        return makeBitXOrNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case BITAND:
        return makeBitAndNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case EQEQ:
        return m_parserArena.makeNode<EqualNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case NE:
        return m_parserArena.makeNode<NotEqualNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case STREQ:
        return m_parserArena.makeNode<StrictEqualNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case STRNEQ:
        return m_parserArena.makeNode<NotStrictEqualNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case LT:
        return m_parserArena.makeNode<LessNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case GT:
        return m_parserArena.makeNode<GreaterNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case LE:
        return m_parserArena.makeNode<LessEqNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case GE:
        return m_parserArena.makeNode<GreaterEqNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case INSTANCEOF: {
        InstanceOfNode* node = m_parserArena.makeNode<InstanceOfNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);
        setExceptionLocation(node, lhs.second.start, rhs.second.start, rhs.second.end);
        return node;
    }

    case INTOKEN: {
        InNode* node = m_parserArena.makeNode<InNode>(location, lhs.first, rhs.first, rhs.second.hasAssignment);
        setExceptionLocation(node, lhs.second.start, rhs.second.start, rhs.second.end);
        return node;
    }

    case LSHIFT:
        return makeLeftShiftNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case RSHIFT:
        return makeRightShiftNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case URSHIFT:
        return makeURightShiftNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case PLUS:
        return makeAddNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case MINUS:
        return makeSubNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case TIMES:
        return makeMultNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case DIVIDE:
        return makeDivNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case MOD:
        return makeModNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);

    case POW:
        return makePowNode(location, lhs.first, rhs.first, rhs.second.hasAssignment);
    }
    CRASH();
    return nullptr;
}

ExpressionNode* ASTBuilder::makeAssignNode(const JSTokenLocation& location, ExpressionNode* loc, Operator op, ExpressionNode* expr, bool locHasAssignments, bool exprHasAssignments, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
{
    if (!loc->isLocation()) {
        ASSERT(loc->isFunctionCall());
        return m_parserArena.makeNode<AssignErrorNode>(location, loc, divot, start, end);
    }

    if (loc->isResolveNode()) {
        ResolveNode* resolve = static_cast<ResolveNode*>(loc);

        if (op == Operator::Equal) {
<<<<<<< HEAD
            if (!resolve->isParenthesized()) {
                if (expr->isBaseFuncExprNode()) {
                    auto metadata = static_cast<BaseFuncExprNode*>(expr)->metadata();
                    SUPPRESS_UNCOUNTED_ARG metadata->setEcmaName(resolve->ident());
                } else if (expr->isClassExprNode())
                    SUPPRESS_UNCOUNTED_ARG static_cast<ClassExprNode*>(expr)->setEcmaName(resolve->ident());
            }
            AssignResolveNode* node = new (m_parserArena) AssignResolveNode(location, resolve->ident(), expr, AssignmentContext::AssignmentExpression);
=======
            if (expr->isBaseFuncExprNode()) {
                auto metadata = static_cast<BaseFuncExprNode*>(expr)->metadata();
                metadata->setEcmaName(resolve->identifier());
            } else if (expr->isClassExprNode())
                static_cast<ClassExprNode*>(expr)->setEcmaName(resolve->identifier());
            AssignResolveNode* node = m_parserArena.makeNode<AssignResolveNode>(location, resolve->identifier(), expr, AssignmentContext::AssignmentExpression);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
            setExceptionLocation(node, start, divot, end);
            return node;
        }

        if (op == Operator::CoalesceEq || op == Operator::OrEq || op == Operator::AndEq) {
<<<<<<< HEAD
            if (!resolve->isParenthesized()) {
                if (expr->isBaseFuncExprNode()) {
                    auto metadata = static_cast<BaseFuncExprNode*>(expr)->metadata();
                    SUPPRESS_UNCOUNTED_ARG metadata->setEcmaName(resolve->ident());
                } else if (expr->isClassExprNode())
                    SUPPRESS_UNCOUNTED_ARG static_cast<ClassExprNode*>(expr)->setEcmaName(resolve->ident());
            }
            return new (m_parserArena) ShortCircuitReadModifyResolveNode(location, resolve->ident(), op, expr, exprHasAssignments, divot, start, end);
        }

        return new (m_parserArena) ReadModifyResolveNode(location, resolve->ident(), op, expr, exprHasAssignments, divot, start, end);
=======
            if (expr->isBaseFuncExprNode()) {
                auto metadata = static_cast<BaseFuncExprNode*>(expr)->metadata();
                metadata->setEcmaName(resolve->identifier());
            } else if (expr->isClassExprNode())
                static_cast<ClassExprNode*>(expr)->setEcmaName(resolve->identifier());
            return m_parserArena.makeNode<ShortCircuitReadModifyResolveNode>(location, resolve->identifier(), op, expr, exprHasAssignments, divot, start, end);
        }

        return m_parserArena.makeNode<ReadModifyResolveNode>(location, resolve->identifier(), op, expr, exprHasAssignments, divot, start, end);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    }

    if (loc->isBracketAccessorNode()) {
        BracketAccessorNode* bracket = static_cast<BracketAccessorNode*>(loc);

        if (op == Operator::Equal)
            return m_parserArena.makeNode<AssignBracketNode>(location, bracket->base(), bracket->subscript(), expr, locHasAssignments, exprHasAssignments, bracket->divot(), start, end);

        if (op == Operator::CoalesceEq || op == Operator::OrEq || op == Operator::AndEq) {
            auto* node = m_parserArena.makeNode<ShortCircuitReadModifyBracketNode>(location, bracket->base(), bracket->subscript(), op, expr, locHasAssignments, exprHasAssignments, divot, start, end);
            node->setSubexpressionInfo(bracket->divot(), bracket->divotEnd().offset);
            return node;
        }

        ReadModifyBracketNode* node = m_parserArena.makeNode<ReadModifyBracketNode>(location, bracket->base(), bracket->subscript(), op, expr, locHasAssignments, exprHasAssignments, divot, start, end);
        node->setSubexpressionInfo(bracket->divot(), bracket->divotEnd().offset);
        return node;
    }

    ASSERT(loc->isDotAccessorNode());
    DotAccessorNode* dot = static_cast<DotAccessorNode*>(loc);

<<<<<<< HEAD
    if (op == Operator::Equal) {
        if (expr->isBaseFuncExprNode()) {
            auto metadata = static_cast<BaseFuncExprNode*>(expr)->metadata();
            SUPPRESS_UNCOUNTED_ARG metadata->setInferredName(dot->ident());
        }
        return new (m_parserArena) AssignDotNode(location, dot->base(), dot->ident(), dot->type(), expr, exprHasAssignments, dot->divot(), start, end);
    }

    if (op == Operator::CoalesceEq || op == Operator::OrEq || op == Operator::AndEq) {
        auto* node = new (m_parserArena) ShortCircuitReadModifyDotNode(location, dot->base(), dot->ident(), dot->type(), op, expr, exprHasAssignments, divot, start, end);
=======
    if (op == Operator::Equal)
        return m_parserArena.makeNode<AssignDotNode>(location, dot->base(), dot->identifier(), dot->type(), expr, exprHasAssignments, dot->divot(), start, end);

    if (op == Operator::CoalesceEq || op == Operator::OrEq || op == Operator::AndEq) {
        auto* node = m_parserArena.makeNode<ShortCircuitReadModifyDotNode>(location, dot->base(), dot->identifier(), dot->type(), op, expr, exprHasAssignments, divot, start, end);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
        node->setSubexpressionInfo(dot->divot(), dot->divotEnd().offset);
        return node;
    }

<<<<<<< HEAD
    ReadModifyDotNode* node = new (m_parserArena) ReadModifyDotNode(location, dot->base(), dot->ident(), dot->type(), op, expr, exprHasAssignments, divot, start, end);
=======
    ReadModifyDotNode* node = m_parserArena.makeNode<ReadModifyDotNode>(location, dot->base(), dot->identifier(), dot->type(), op, expr, exprHasAssignments, divot, start, end);
>>>>>>> cbbd1ea675f9 ([JSC] Better enforce Parser arena rules)
    node->setSubexpressionInfo(dot->divot(), dot->divotEnd().offset);
    return node;
}

ExpressionNode* ASTBuilder::makePrefixNode(const JSTokenLocation& location, ExpressionNode* expr, Operator op, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
{
    checkArgumentsLengthModification(expr);
    return m_parserArena.makeNode<PrefixNode>(location, expr, op, divot, start, end);
}

ExpressionNode* ASTBuilder::makePostfixNode(const JSTokenLocation& location, ExpressionNode* expr, Operator op, const JSTextPosition& start, const JSTextPosition& divot, const JSTextPosition& end)
{
    checkArgumentsLengthModification(expr);
    return m_parserArena.makeNode<PostfixNode>(location, expr, op, divot, start, end);
}

}
