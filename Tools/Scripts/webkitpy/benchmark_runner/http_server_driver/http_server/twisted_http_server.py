#!/usr/bin/env python3

import argparse
import logging
import os
import sys

# Since we execute this script directly as a subprocess, we need to ensure
# that Tools/Scripts is in sys.path for the next imports to work correctly.
script_dir = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../..'))
if script_dir not in sys.path:
    sys.path.insert(0, script_dir)

from webkitpy.autoinstalled import twisted

from twisted.web import static, server
from twisted.web.resource import Resource
from twisted.internet import reactor
from twisted.internet.error import ReactorNotRunning  # noqa: E402
from twisted.web.http import HTTPChannel  # noqa: E402

_log = logging.getLogger(__name__)


def stop_reactor():
    try:
        reactor.stop()
    except ReactorNotRunning:
        _log.info('Reactor is already stopping')


class StopReactorWhenClosedHTTPChannel(HTTPChannel):
    stop_reactor_when_closed = False

    def connectionLost(self, reason):
        super().connectionLost(reason)
        if self.stop_reactor_when_closed:
            stop_reactor()


class ServerControl(Resource):
    isLeaf = True

    def stop_reactor_after_response_is_sent(self, request):
        channel = request.channel
        channel.stop_reactor_when_closed = True
        request.notifyFinish().addBoth(lambda _: channel.transport.loseConnection())

    def render_GET(self, request):
        _log.info("Serving request %s" % request)
        self.stop_reactor_after_response_is_sent(request)
        return b''

    def render_POST(self, request):
        _log.info("Serving request %s" % request)
        sys.stdout.write(request.content.read().decode('utf-8'))
        sys.stdout.flush()
        self.stop_reactor_after_response_is_sent(request)
        return b'OK'


class StaticFileWithHeader(static.File):

    def render_GET(self, request):
        request.setHeader('Cross-Origin-Embedder-Policy', 'require-corp')
        request.setHeader('Cross-Origin-Opener-Policy', 'same-origin')
        return super().render_GET(request)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='python twisted_http_server.py web_root')
    parser.add_argument('web_root')
    parser.add_argument('--port', type=int, default=0)
    parser.add_argument('--interface', default='')
    parser.add_argument('--log-path', default='/tmp/run-benchmark-http.log')
    args = parser.parse_args()
    web_root = StaticFileWithHeader(args.web_root)
    serverControl = ServerControl()
    web_root.putChild('shutdown'.encode('utf-8'), serverControl)
    web_root.putChild('report'.encode('utf-8'), serverControl)
    site = server.Site(web_root, logPath=args.log_path)
    site.protocol = StopReactorWhenClosedHTTPChannel
    reactor.listenTCP(args.port, site, interface=args.interface)
    reactor.run()
