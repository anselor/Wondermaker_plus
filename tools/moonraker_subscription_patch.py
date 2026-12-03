# SPDX-License-Identifier: GPL-3.0-or-later
"""Construct the subscription cleanup patch for the known printer Moonraker."""
import hashlib

SOURCE_SHA256 = '23f8fad5fc7a83b1787587624328cd534fb90a8dc5c29c56d501afd2206737f2'


def candidate(source):
    if hashlib.sha256(source.encode()).hexdigest() != SOURCE_SHA256:
        raise ValueError('Unsupported Moonraker subscription implementation')
    source = source.replace('import pathlib\n', 'import pathlib\nimport weakref\n')
    source = source.replace('from ..common import KlippyState, RequestType',
                            'from ..common import KlippyState, RequestType, WebRequest')
    source = source.replace('from ..common import WebRequest, APITransport',
                            'from ..common import APITransport')
    source = source.replace('self.subscription_lock = asyncio.Lock()', '''self.subscription_lock = asyncio.Lock()
        self._closed_subscribers = weakref.WeakSet()
        self._active_subscriber = None
        self._subscription_refresh = None''')
    source = source.replace('_request_subscripton(self, web_request: WebRequest)',
                            '_request_subscripton(self, web_request: WebRequest, refresh_writer=None)')
    source = source.replace('            if conn is None:', '''            if refresh_writer is not None:
                self._subscription_refresh = None
                if self.writer is not refresh_writer or not self.is_connected():
                    return {}
            elif conn is None or conn in self._closed_subscribers:''')
    source = source.replace('for sub in self.subscriptions.values():', '''for client, sub in self.subscriptions.items():
                if client is conn:
                    continue''')
    source = source.replace('            result = await self._request_standard(web_request, 20.0)', '''            self._active_subscriber = conn
            try:
                result = await self._request_standard(web_request, 20.0)
            finally:
                self._active_subscriber = None''')
    source = source.replace('            self.subscriptions[conn] = requested_sub', '''            if conn is not None and conn not in self._closed_subscribers:
                self.subscriptions[conn] = requested_sub''')
    source = source.replace('        self.subscriptions.pop(conn, None)', '''        self._closed_subscribers.add(conn)
        removed = self.subscriptions.pop(conn, None)
        if removed or self._active_subscriber is conn:
            if self._subscription_refresh is None and self.is_connected():
                self._subscription_refresh = self.event_loop.create_task(
                    self._refresh_after_disconnect(self.writer))

    async def _refresh_after_disconnect(self, writer):
        try:
            await self._request_subscripton(WebRequest("objects/subscribe", {}), writer)
        except ServerError:
            logging.exception("Unable to refresh Klipper subscriptions after disconnect")''')
    compile(source, 'klippy_connection.py', 'exec')
    return source
