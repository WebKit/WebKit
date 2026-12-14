import asyncio
import json

import pytest
import websockets

import webdriver
from webdriver.bidi.modules.script import ContextTarget

pytestmark = pytest.mark.asyncio


# WebDriver HTTP session with BiDi upgrade path. Intended to be the first
# test in this file.
@pytest.mark.capabilities({"webSocketUrl": True})
async def test_websocket_url_connect(session):
    websocket_url = session.capabilities["webSocketUrl"]
    async with websockets.connect(websocket_url) as websocket:
        await websocket.send("Hello world!")


# Test bidi_session fixture to send a command.
async def test_bidi_session(bidi_session):
    await bidi_session.session.status()


# Test bidi_session fixture for session recreation.
@pytest.mark.capabilities({"acceptInsecureCerts": True})
async def test_bidi_session_with_different_capability(bidi_session):
    await bidi_session.session.status()


@pytest.mark.capabilities({"webSocketUrl": True})
async def test_script_channel_survives_reconnect(session, configuration):
    websocket_url = session.capabilities["webSocketUrl"]
    context = session.window_handle
    async with webdriver.bidi.BidiSession(websocket_url, session_id=session.session_id) as bidi_session:
        await bidi_session.session.subscribe(events=["script.message"])
        result = await bidi_session.script.call_function(
            raw_result=True,
            function_declaration="channel => { globalThis.testChannel = channel; }",
            arguments=[{"type": "channel", "value": {"channel": "saved"}}],
            await_promise=False,
            target=ContextTarget(context),
        )
        assert result["type"] == "success"

    session.execute_script("testChannel('disconnected')")

    async with websockets.connect(websocket_url) as first, websockets.connect(websocket_url) as second:
        session.execute_script("testChannel('reconnected')")
        timeout = 2 * configuration["timeout_multiplier"]
        messages = await asyncio.gather(
            asyncio.wait_for(first.recv(), timeout),
            asyncio.wait_for(second.recv(), timeout),
            return_exceptions=True,
        )

    for name, message in zip(("first", "second"), messages):
        assert isinstance(message, (str, bytes)), f"The {name} socket failed to deliver the event ({message!r})"
        event = json.loads(message)
        assert event["method"] == "script.message"
        assert event["params"]["channel"] == "saved"
        assert event["params"]["data"] == {"type": "string", "value": "reconnected"}
        assert event["params"]["source"]["context"] == context
        assert event["params"]["source"]["realm"] == result["realm"]


# Test session fixture following an upgraded BiDi session to test session
# recreation without BiDi upgrade. Intended to be the last test in this file
# to make sure HTTP-only session is not impacted by BiDi tests.
async def test_classic_after_bidi_session(session):
    assert not isinstance(session, webdriver.bidi.BidiSession)
