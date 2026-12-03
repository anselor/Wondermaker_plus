import asyncio
import ast
import weakref
import pytest
import sys
from pathlib import Path
from types import SimpleNamespace


class WebRequest:
    def __init__(self, endpoint, args, transport=None):
        self.args, self.conn = args, transport

    def get_args(self):
        return self.args

    def get_subscribable(self):
        return self.conn


class Peer:
    pass


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from moonraker_subscription_patch import candidate

source = ast.parse(
    candidate(
        (
            Path(__file__).parent / "fixtures/moonraker_klippy_connection_compat.py"
        ).read_text()
    )
)
cls = next(n for n in source.body if getattr(n, "name", "") == "KlippyConnection")
keep = {"_request_subscripton", "remove_subscription", "_refresh_after_disconnect"}
cls.body = [n for n in cls.body if getattr(n, "name", "") in keep]
scope = dict(
    WebRequest=WebRequest,
    ServerError=RuntimeError,
    CACHE_EXCLUSIONS={},
    asyncio=asyncio,
)
exec("from __future__ import annotations\n" + ast.unparse(cls), scope)


async def exercise_subscriptions():
    obj = scope["KlippyConnection"]()
    obj._closed_subscribers = weakref.WeakSet()
    obj._active_subscriber = obj._subscription_refresh = None
    obj.writer = object()
    obj.is_connected = lambda: True
    obj.subscriptions = {}
    obj.subscription_cache = {}
    obj.subscription_lock = asyncio.Lock()
    obj.event_loop = asyncio.get_running_loop()
    obj.server = SimpleNamespace(error=RuntimeError)
    calls = []
    gate = None

    async def send(req, timeout):
        subs = req.get_args()["objects"]
        calls.append(subs)
        if gate:
            await gate.wait()
        return {
            "status": {
                k: {field: 1 for field in (v or ["x", "y"])} for k, v in subs.items()
            },
            "eventtime": 1,
        }

    obj._request_standard = send

    async def sub(peer, items):
        return await obj._request_subscripton(WebRequest("", {"objects": items}, peer))

    a, b, c = Peer(), Peer(), Peer()
    await sub(a, {"temp": ["x"]})
    await sub(b, {"temp": None, "big": None})
    reply = await sub(b, {"temp": ["y"]})
    assert reply["status"] == {"temp": {"y": 1}}
    assert set(calls[-1]) == {"temp"} and set(calls[-1]["temp"]) == {"x", "y"}
    obj.remove_subscription(b)
    await obj._subscription_refresh
    assert calls[-1] == {"temp": ["x"]}
    with pytest.raises(RuntimeError, match="No connection"):
        await sub(b, {"big": None})
    gate = asyncio.Event()
    adding = asyncio.create_task(sub(c, {"big": None}))
    await asyncio.sleep(0)
    obj.remove_subscription(c)
    refresh = obj._subscription_refresh
    gate.set()
    await adding
    await refresh
    assert calls[-1] == {"temp": ["x"]} and c not in obj.subscriptions
    obj.remove_subscription(a)
    await obj._subscription_refresh
    assert calls[-1] == {} and not obj.subscriptions

    replacement = Peer()
    await sub(replacement, {"temp": ["x"]})
    obj.remove_subscription(replacement)
    obj.writer = object()
    await obj._subscription_refresh
    assert calls[-1] == {"temp": ["x"]}  # Never write to a new Klipper connection.



def test_replacement_and_disconnect_refresh_only_live_subscriptions():
    asyncio.run(exercise_subscriptions())
