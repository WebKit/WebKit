# Copyright (C) 2026 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#     notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#     notice, this list of conditions and the following disclaimer in the
#     documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
# "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
# LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
# A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
# OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
# SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
# LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
# DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
# THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

"""Unit tests for gc_dom_node_members.py."""

import unittest

from webkitpy.style.checkers import gc_dom_node_members
from webkitpy.style.checkers.gc_dom_node_members import GCDOMNodeMembersChecker, Model, parse_allowlist, parse_source, unexpected_hits, stale_allowlist_entries


NODE_H = '''
class Node : public EventTarget {
    WTF_MAKE_NONCOPYABLE(Node)
public:
    Node* parentNode() const { return m_parentNode.get(); }
private:
    NodeLink<ContainerNode> m_parentNode;
    CompactUniquePtrTuple<NodeRareData, uint16_t> m_rareDataWithBitfields;
};
class ContainerNode : public Node {
    NodeLink<Node> m_firstChild;
};
class Element : public ContainerNode {
public:
    void setFoo(RefPtr<Element>&& m_notAMember);
    RefPtr<ShadowRoot> shadowRootForBindings() const { return m_shadowRoot.get(); }
private:
    GCMember<ShadowRoot> m_shadowRoot;
};
class ShadowRoot final : public DocumentFragment, public TreeScope {
    WeakPtr<Element, WeakPtrImplWithEventTargetData> m_weakHost;
    std::unique_ptr<Style::Scope> m_styleScope;
};
class DocumentFragment : public ContainerNode { };
class Document : public ContainerNode, public TreeScope { };
class HTMLElement : public Element { };
class HTMLDivElement final : public HTMLElement { };
'''

RARE_DATA_H = '''
class NodeRareData {
    Vector<RefPtr<Node>> m_nodeLists; // Not a strong node member of a node-owned class? It is.
};
class ElementRareData : public NodeRareData {
    RefPtr<PseudoElement> m_beforePseudoElement;
    GCMember<PseudoElement> m_afterPseudoElement;
};
class PseudoElement final : public Element { };
'''

SCOPE_H = '''
namespace Style {
class Scope {
public:
    explicit Scope(Document&);
private:
    const CheckedRef<Document> m_document;
    const GCOwnedPtr<ShadowRoot> m_shadowRoot;
    Vector<Ref<Element>> m_pendingElements WTF_GUARDED_BY_LOCK(m_lock);
    struct Nested {
        RefPtr<Element> m_insideNestedClass;
    };
};
}
'''

UNRELATED_H = '''
class Unrelated {
    RefPtr<Element> m_element;
};
'''


def make_model(extra=None):
    classes = []
    for path, text in [('dom/Node.h', NODE_H), ('dom/ElementRareData.h', RARE_DATA_H), ('style/StyleScope.h', SCOPE_H), ('dom/Unrelated.h', UNRELATED_H)] + (extra or []):
        classes.extend(parse_source(path, text))
    return Model(classes)


class ParseTest(unittest.TestCase):
    def test_members_and_bases(self):
        classes = {info.name: info for info in parse_source('dom/Node.h', NODE_H)}
        self.assertEqual(['EventTarget'], classes['Node'].bases)
        self.assertEqual(['DocumentFragment', 'TreeScope'], classes['ShadowRoot'].bases)
        self.assertEqual(['m_parentNode', 'm_rareDataWithBitfields'], [m.name for m in classes['Node'].members])
        # Parameters and function bodies are not members.
        self.assertEqual(['m_shadowRoot'], [m.name for m in classes['Element'].members])

    def test_guarded_members_and_nested_classes(self):
        classes = {info.name: info for info in parse_source('style/StyleScope.h', SCOPE_H)}
        self.assertEqual(['m_document', 'm_shadowRoot', 'm_pendingElements'], [m.name for m in classes['Scope'].members])
        self.assertEqual(['m_insideNestedClass'], [m.name for m in classes['Nested'].members])

    def test_comments_and_strings_are_ignored(self):
        classes = parse_source('x.h', 'class Node { /* RefPtr<Node> m_a; */ const char* m_b { "RefPtr<Node> m_c;" }; };')
        self.assertEqual(['m_b'], [m.name for m in classes[0].members])


class ModelTest(unittest.TestCase):
    def test_node_classes(self):
        model = make_model()
        self.assertTrue({'Node', 'ContainerNode', 'Element', 'ShadowRoot', 'HTMLDivElement', 'PseudoElement'} <= model.node_classes)
        self.assertNotIn('Unrelated', model.node_classes)

    def test_owned_closure(self):
        model = make_model()
        # CompactUniquePtrTuple, then the subclass of an owned class.
        self.assertIn('NodeRareData', model.owned)
        self.assertIn('ElementRareData', model.owned)
        # std::unique_ptr<Style::Scope>.
        self.assertIn('Scope', model.owned)
        self.assertNotIn('Unrelated', model.owned)

    def test_hits(self):
        model = make_model()
        hits = {(hit.class_name, hit.member): hit for hit in model.hits()}
        self.assertIn(('ElementRareData', 'm_beforePseudoElement'), hits)
        self.assertIn(('NodeRareData', 'm_nodeLists'), hits)
        self.assertIn(('Scope', 'm_document'), hits)
        self.assertIn(('Scope', 'm_pendingElements'), hits)
        self.assertEqual('owned', hits[('Scope', 'm_document')].kind)
        self.assertEqual('ShadowRoot', hits[('Scope', 'm_document')].owner)
        # Expressed forms are not hits.
        for key in [('Node', 'm_parentNode'), ('Element', 'm_shadowRoot'), ('ElementRareData', 'm_afterPseudoElement'), ('Scope', 'm_shadowRoot'), ('ShadowRoot', 'm_weakHost')]:
            self.assertNotIn(key, hits)
        # Not node-owned.
        self.assertNotIn(('Unrelated', 'm_element'), hits)

    def test_strong_member_in_node_class(self):
        model = make_model([('html/HTMLFooElement.h', 'class HTMLFooElement final : public HTMLElement { RefPtr<HTMLDivElement> m_part; CheckedPtr<Document> m_document; };')])
        hits = {(hit.class_name, hit.member): hit for hit in model.hits()}
        self.assertEqual('node', hits[('HTMLFooElement', 'm_part')].kind)
        self.assertEqual('HTMLDivElement', hits[('HTMLFooElement', 'm_part')].target)
        self.assertIn(('HTMLFooElement', 'm_document'), hits)


class AllowlistTest(unittest.TestCase):
    def test_parse(self):
        allowlist = parse_allowlist(['# comment', '', 'Scope::m_document back-pointer  # trailing', 'NodeRareData::m_nodeLists weak-cache reason text'])
        self.assertEqual({'Scope::m_document': 'back-pointer', 'NodeRareData::m_nodeLists': 'weak-cache'}, allowlist)

    def test_unexpected_and_stale(self):
        model = make_model()
        allowlist = {'Scope::m_document': 'back-pointer', 'Scope::m_pendingElements': 'queue-pin', 'NodeRareData::m_nodeLists': 'x', 'Gone::m_member': 'x'}
        self.assertEqual([('ElementRareData', 'm_beforePseudoElement')], [(hit.class_name, hit.member) for hit in unexpected_hits(model, allowlist)])
        self.assertEqual(['Gone::m_member'], stale_allowlist_entries(model, allowlist))


class CheckerTest(unittest.TestCase):
    def _errors(self, path, lines, line_numbers=None, allowlist=None):
        errors = []

        def record(line_number, category, confidence, message):
            errors.append((line_number, category, confidence, message))

        model = make_model()
        GCDOMNodeMembersChecker(path, record, (model, allowlist or {})).check(lines, line_numbers)
        return errors

    def test_flags_changed_line(self):
        lines = RARE_DATA_H.split('\n')
        line = next(index for index, text in enumerate(lines, start=1) if 'm_beforePseudoElement' in text)
        errors = self._errors('dom/ElementRareData.h', lines, {line})
        self.assertEqual(1, len(errors))
        self.assertEqual((line, 'runtime/gc-dom-node-member', 4), errors[0][:3])
        self.assertIn('ElementRareData::m_beforePseudoElement', errors[0][3])
        self.assertIn('GCMember', errors[0][3])

    def test_unchanged_lines_and_allowlisted_members_are_not_flagged(self):
        lines = RARE_DATA_H.split('\n')
        line = next(index for index, text in enumerate(lines, start=1) if 'm_beforePseudoElement' in text)
        self.assertEqual([], self._errors('dom/ElementRareData.h', lines, {line + 1}))
        self.assertEqual([], self._errors('dom/ElementRareData.h', lines, {line}, {'ElementRareData::m_beforePseudoElement': 'queue-pin'}))
        self.assertEqual(2, len(self._errors('dom/ElementRareData.h', lines, None)))

    def test_non_webcore_files_are_skipped(self):
        errors = []
        GCDOMNodeMembersChecker('Source/WebKit/Foo.h', lambda *args: errors.append(args)).check(['class Foo { RefPtr<Node> m_node; };'])
        self.assertEqual([], errors)

    def test_webcore_root(self):
        self.assertTrue(gc_dom_node_members._webcore_root_for('/a/b/Source/WebCore/dom/Node.h').endswith('/a/b/Source/WebCore'))
        self.assertIsNone(gc_dom_node_members._webcore_root_for('/a/b/Source/WebKit/Foo.h'))


if __name__ == '__main__':
    unittest.main()
