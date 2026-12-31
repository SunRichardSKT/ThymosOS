# SPDX-License-Identifier: AGPL-3.0-only
import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from gateway.server import application, valid
from starlette.testclient import TestClient
from starlette.websockets import WebSocketDisconnect


class Gateway(unittest.TestCase):
    def test_auth_and_release(self):
        calls = []

        async def judge(event):
            calls.append(event["id"])
            return {"mood": 2, "level": 30, "minutes": 5, "beat": True}

        key = "fixture-key-for-simulation-only"
        with TestClient(application(key, judge)) as client:
            with self.assertRaises(WebSocketDisconnect):
                with client.websocket_connect("wss://testserver/thymos"):
                    pass
            with client.websocket_connect("wss://testserver/thymos",
                                          headers={"Authorization": "Bearer " + key}) as ws:
                self.assertEqual(ws.receive_json()["op"], "open")
                pending = {"id": "fake-1", "uptime_ms": 20, "event_ms": 10,
                           "current": {"ttl_ms": 100, "beat": True, "phase": "active"}}
                ws.send_json(dict(v=1, status=200, session="lease", pending=pending))
                self.assertEqual(ws.receive_json()["op"], "poll")
                pending["current"]["phase"] = "ended"
                ws.send_json(dict(v=1, status=200, pending=pending))
                request = ws.receive_json()
                self.assertEqual((request["op"], request["id"], request["session"]),
                                 ("decide", "fake-1", "lease"))
                self.assertFalse(request["decision"]["beat"])
                self.assertEqual(calls, ["fake-1"])
                ws.send_json(dict(v=1, status=200, pending=None))

    def test_permissions(self):
        self.assertFalse(valid(dict(mood=1, level=1, minutes=1, beat=True, raw_gpio=1)))
        self.assertFalse(valid(dict(mood=True, level=1, minutes=1, beat=True)))
        self.assertTrue(valid(dict(mood=1, level=1, minutes=1, beat=False)))


if __name__ == "__main__":
    unittest.main()
