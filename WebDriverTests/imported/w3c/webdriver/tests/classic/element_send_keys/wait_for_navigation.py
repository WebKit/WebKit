from tests.support.classic.asserts import assert_error


def element_send_keys(session, element, text):
    return session.transport.send(
        "POST", "/session/{session_id}/element/{element_id}/value".format(
            session_id=session.session_id,
            element_id=element.id),
        {"text": text})


def test_navigation_started_by_script(session, inline):
    session.url = inline("<input>")
    element = session.find.css("input", all=False)

    # The new page's response is held back, so the navigation is still in progress when the command arrives.
    new_url = inline("<input>", parameters={"pipe": "trickle(d1)"})
    session.execute_script("location.href = arguments[0]", args=[new_url])

    response = element_send_keys(session, element, "foo")
    assert_error(response, "stale element reference")
