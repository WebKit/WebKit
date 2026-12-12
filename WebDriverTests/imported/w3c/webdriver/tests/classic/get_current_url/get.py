import pytest

from tests.support.classic.asserts import assert_error, assert_success
from tests.support.sync import Poll


@pytest.fixture
def doc(inline):
    return inline("<p>frame")


def get_current_url(session):
    return session.transport.send(
        "GET", "session/{session_id}/url".format(**vars(session)))


def test_no_top_browsing_context(session, closed_window):
    response = get_current_url(session)
    assert_error(response, "no such window")


def test_no_browsing_context(session, closed_frame):
    response = get_current_url(session)
    assert_error(response, "no such window")


def test_get_current_url_matches_location(session, doc):
    session.url = doc

    response = get_current_url(session)
    assert_success(response, doc)


def test_get_current_url_payload(session):
    session.start()

    response = get_current_url(session)
    value = assert_success(response)
    assert isinstance(value, str)


def test_get_current_url_special_pages(session):
    session.url = "about:blank"

    response = get_current_url(session)
    assert_success(response, "about:blank")


# TODO(ato): Test for http:// and https:// protocols.
# We need to expose a fixture for accessing
# documents served by wptserve in order to test this.


def test_set_malformed_url(session):
    response = session.transport.send(
        "POST",
        "session/%s/url" % session.session_id, {"url": "foo"})

    assert_error(response, "invalid argument")


def test_get_current_url_after_modified_location(session, doc):
    session.url = doc

    response = get_current_url(session)
    assert_success(response, doc)

    hash_doc = "{}#foo".format(doc)
    session.url = hash_doc

    response = get_current_url(session)
    assert_success(response, hash_doc)


@pytest.mark.capabilities({"pageLoadStrategy": "none"})
def test_get_current_url_while_navigating(session, url, doc):
    session.url = doc
    Poll(session, message="The first page did not load").until(
        lambda s: s.execute_script(
            "return location.href == arguments[0] && document.readyState == 'complete';", args=[doc]))

    # The new page holds back its body, so the navigation is still in progress when Get Current URL runs. Browsers
    # replace the document at different points of a load, but the URL has to be that of the document scripts run in.
    session.url = url("/webdriver/tests/support/html/default.html", query="pipe=trickle(d2)")

    response = get_current_url(session)
    assert_success(response, session.execute_script("return location.href;"))
