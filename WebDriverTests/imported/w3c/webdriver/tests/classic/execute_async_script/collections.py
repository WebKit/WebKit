import os

import pytest

from tests.support.classic.asserts import assert_same_element, assert_success
from . import execute_async_script


def test_arguments(session):
    response = execute_async_script(session, """
        let resolve = arguments[0];
        function func() {
            return arguments;
        }
        resolve(func("foo", "bar"));
        """)
    assert_success(response, [u"foo", u"bar"])


def test_array(session):
    response = execute_async_script(
        session, "arguments[0]([1, 2])")
    assert_success(response, [1, 2])


def test_array_in_array(session):
    response = execute_async_script(
        session, "const arr = [1]; arguments[0]([arr, arr])")
    assert_success(response, [[1], [1]])


def test_dom_token_list(session, inline):
    session.url = inline("""<div class="no cheese">foo</div>""")
    element = session.find.css("div", all=False)

    response = execute_async_script(
        session, "arguments[1](arguments[0].classList)", args=[element])
    value = assert_success(response)

    assert value == ["no", "cheese"]


def test_file_list(session, tmpdir, inline):
    files = [tmpdir.join("foo.txt"), tmpdir.join("bar.txt")]

    session.url = inline("<input type=file multiple>")
    upload = session.find.css("input", all=False)
    for file in files:
        file.write("morn morn")
        upload.send_keys(str(file))

    response = execute_async_script(session, """
        let resolve = arguments[0];
        resolve(document.querySelector('input').files);
        """)
    value = assert_success(response)
    assert isinstance(value, list)
    assert len(value) == len(files)
    for expected, actual in zip(files, value):
        assert isinstance(actual, dict)
        assert "name" in actual
        assert isinstance(actual["name"], str)
        assert os.path.basename(str(expected)) == actual["name"]


def test_html_all_collection(session, inline):
    session.url = inline("""
        <p>foo
        <p>bar
        """)
    html = session.find.css("html", all=False)
    head = session.find.css("head", all=False)
    meta = session.find.css("meta", all=False)
    body = session.find.css("body", all=False)
    ps = session.find.css("p")

    response = execute_async_script(session, """
        let resolve = arguments[0];
        resolve(document.all);
        """)
    value = assert_success(response)
    assert isinstance(value, list)
    # <html>, <head>, <meta>, <body>, <p>, <p>
    assert len(value) == 6

    assert_same_element(session, html, value[0])
    assert_same_element(session, head, value[1])
    assert_same_element(session, meta, value[2])
    assert_same_element(session, body, value[3])
    assert_same_element(session, ps[0], value[4])
    assert_same_element(session, ps[1], value[5])


def test_html_collection(session, inline):
    session.url = inline("""
        <p>foo
        <p>bar
        """)
    ps = session.find.css("p")

    response = execute_async_script(session, """
        let resolve = arguments[0];
        resolve(document.getElementsByTagName('p'));
        """)
    value = assert_success(response)
    assert isinstance(value, list)
    assert len(value) == 2
    for expected, actual in zip(ps, value):
        assert_same_element(session, expected, actual)


def test_html_form_controls_collection(session, inline):
    session.url = inline("""
        <form>
            <input>
            <input>
        </form>
        """)
    inputs = session.find.css("input")

    response = execute_async_script(session, """
        let resolve = arguments[0];
        resolve(document.forms[0].elements);
        """)
    value = assert_success(response)
    assert isinstance(value, list)
    assert len(value) == 2
    for expected, actual in zip(inputs, value):
        assert_same_element(session, expected, actual)


def test_html_options_collection(session, inline):
    session.url = inline("""
        <select>
            <option>
            <option>
        </select>
        """)
    options = session.find.css("option")

    response = execute_async_script(session, """
        let resolve = arguments[0];
        resolve(document.querySelector('select').options);
        """)
    value = assert_success(response)
    assert isinstance(value, list)
    assert len(value) == 2
    for expected, actual in zip(options, value):
        assert_same_element(session, expected, actual)


def test_node_list(session, inline):
    session.url = inline("""
        <p>foo
        <p>bar
        """)
    ps = session.find.css("p")

    response = execute_async_script(session, """
        let resolve = arguments[0];
        resolve(document.querySelectorAll('p'));
        """)
    value = assert_success(response)
    assert isinstance(value, list)
    assert len(value) == 2
    for expected, actual in zip(ps, value):
        assert_same_element(session, expected, actual)


# The page's changes to built-ins last until it goes away, and a later test can use the same window without navigating it.
@pytest.fixture
def navigate_away_after_test(session):
    yield
    session.url = "about:blank"


def page_length_script(interface, length):
    return """<script>Object.defineProperty({}.prototype, "length", {{ get() {{ return {}; }} }});</script>""".format(
        interface, length)


# https://w3c.github.io/webdriver/#dfn-clone-an-object gets the length of a collection with Get(). For DOM collections, that
# runs a getter on their prototype, here one that the page replaced with a greater length, past which the items are null.
@pytest.mark.usefixtures("navigate_away_after_test")
@pytest.mark.parametrize("interface, page, expression", [
    ("HTMLAllCollection", "<p>foo<p>bar", "document.all"),
    ("HTMLCollection", "<p>foo<p>bar", "document.getElementsByTagName('p')"),
    ("HTMLCollection", "<form><input><input></form>", "document.forms[0].elements"),
    ("HTMLOptionsCollection", "<select><option><option></select>", "document.querySelector('select').options"),
    ("NodeList", "<p>foo<p>bar", "document.querySelectorAll('p')"),
], ids=["HTMLAllCollection", "HTMLCollection", "HTMLFormControlsCollection", "HTMLOptionsCollection", "NodeList"])
def test_dom_collection_with_page_length(session, inline, interface, page, expression):
    length = 10
    session.url = inline(page + page_length_script(interface, length))
    # Indexed properties, unlike the length, are the collection's own.
    item_count = assert_success(execute_async_script(
        session, "let i = 0; while ({}[i]) ++i; arguments[0](i);".format(expression)))
    assert 0 < item_count < length

    response = execute_async_script(session, "arguments[0]({})".format(expression))
    value = assert_success(response)
    assert isinstance(value, list)
    assert len(value) == length
    for i in range(item_count):
        expected = assert_success(execute_async_script(session, "arguments[0]({}[{}])".format(expression, i)))
        assert_same_element(session, expected, value[i])
    assert value[item_count:] == [None] * (length - item_count)


@pytest.mark.usefixtures("navigate_away_after_test")
def test_file_list_with_page_length(session, tmpdir, inline):
    files = [tmpdir.join("foo.txt"), tmpdir.join("bar.txt")]

    session.url = inline("<input type=file multiple>" + page_length_script("FileList", 4))
    upload = session.find.css("input", all=False)
    for file in files:
        file.write("morn morn")
        upload.send_keys(str(file))

    response = execute_async_script(session, "arguments[0](document.querySelector('input').files)")
    value = assert_success(response)
    assert isinstance(value, list)
    assert len(value) == 4
    for expected, actual in zip(files, value):
        assert isinstance(actual, dict)
        assert os.path.basename(str(expected)) == actual["name"]
    assert value[len(files):] == [None, None]
