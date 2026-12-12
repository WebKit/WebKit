from tests.support.classic.asserts import assert_error


def element_click(session, element):
    return session.transport.send(
        "POST", "session/{session_id}/element/{element_id}/click".format(
            session_id=session.session_id,
            element_id=element.id))


def test_navigation_started_by_script(session, inline):
    session.url = inline("<button>old</button>")
    element = session.find.css("button", all=False)

    # The new page's response is held back, so the navigation is still in progress when the command arrives.
    new_url = inline("<button>new</button>", parameters={"pipe": "trickle(d1)"})
    session.execute_script("location.href = arguments[0]", args=[new_url])

    response = element_click(session, element)
    assert_error(response, "stale element reference")
