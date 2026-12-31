# SPDX-License-Identifier: AGPL-3.0-only
"""Actual TLS and MCP transports, simulated RevE. Needs an openssl CLI."""
import asyncio
import json
import os
from pathlib import Path
import secrets
import socket
import ssl
import subprocess
import sys
import tempfile

from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client
from wsproto import WSConnection, ConnectionType
from wsproto.events import Request, TextMessage, AcceptConnection, Ping, CloseConnection


async def board(port, cert, token, ready):
    tls = ssl.create_default_context(cafile=cert)
    for attempt in range(80):
        try:
            reader, writer = await asyncio.open_connection(
                "127.0.0.1", port, ssl=tls, server_hostname="localhost")
            break
        except ConnectionRefusedError:
            await asyncio.sleep(0.1)
    else:
        raise RuntimeError("Listener did not start")
    ws = WSConnection(ConnectionType.CLIENT)
    writer.write(ws.send(Request(host=f"localhost:{port}", target="/thymos",
                                 extra_headers=[(b"authorization", b"Bearer " + token.encode())])))
    try:
        connected = False
        while data := await reader.read(8192):
            ws.receive_data(data)
            for frame in ws.events():
                if isinstance(frame, AcceptConnection):
                    connected = True
                if isinstance(frame, CloseConnection):
                    return
                if isinstance(frame, Ping):
                    writer.write(ws.send(frame.response()))
                if not isinstance(frame, TextMessage):
                    continue
                assert connected and frame.message_finished
                req = json.loads(frame.data)
                assert req["v"] == 1
                op = req["op"]
                answer = dict(v=1, status=200, pending=None)
                if op == "open":
                    answer["session"] = "simulation"
                else:
                    assert req["session"] == "simulation"
                    ready.set()
                    if op == "body.get_state":
                        answer.update(valid=True, contacts=[{"part": "left hand", "age_ms": 15}],
                                      interaction_id="demo-1", session="must-not-leak")
                    elif op == "body.get_capabilities":
                        answer.update(contact=True, haptic=False)
                    elif op in ("haptic.play", "haptic.result"):
                        assert req["id"] == "demo-1"
                        answer.update(id=req["id"], output="disabled")
                    else:
                        assert op == "poll"
                writer.write(ws.send(TextMessage(data=json.dumps(answer))))
                await writer.drain()
    finally:
        writer.close()


async def main():
    with tempfile.TemporaryDirectory() as directory:
        cert, key = (str(Path(directory) / name) for name in ("test.pem", "key.pem"))
        cfg = Path(directory) / "test.cnf"
        cfg.write_text("[req]\ndistinguished_name=dn\n[dn]\n", encoding="ascii")
        subprocess.run(["openssl", "req", "-config", str(cfg), "-x509", "-nodes", "-newkey", "rsa:2048",
                        "-keyout", key, "-out", cert, "-days", "1", "-subj", "/CN=localhost",
                        "-addext", "subjectAltName=DNS:localhost"], check=True, capture_output=True)
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        token = secrets.token_hex(20)
        server = Path(__file__).resolve().parents[1] / "gateway/server.py"
        command = StdioServerParameters(
            command=sys.executable, args=[str(server), "--mcp", "--cert", cert, "--key", key,
                                          "--port", str(port)],
            env=dict(PATH=os.environ["PATH"], THYMOS_GATEWAY_TOKEN=token,
                     THYMOS_MODEL_URL="https://example.invalid/model",
                     THYMOS_MODEL_KEY="not-used", THYMOS_MODEL="unused"))
        async with stdio_client(command) as (r, w), ClientSession(r, w) as client:
            await client.initialize()
            tools = {t.name for t in (await client.list_tools()).tools}
            assert tools == {"body.get_state", "body.get_capabilities", "haptic.play", "haptic.result"}

            async def call(name, **args):
                result = await client.call_tool(name, args)
                assert not result.isError, result
                return result.structuredContent or json.loads(result.content[0].text)

            assert (await call("body.get_state"))["error"] == "offline"
            ready = asyncio.Event()
            device = asyncio.create_task(board(port, cert, token, ready))
            try:
                await asyncio.wait_for(ready.wait(), 12)
                assert (await call("body.get_capabilities"))["haptic"] is False
                state = await call("body.get_state")
                assert state["valid"] and state["interaction_id"] == "demo-1"
                assert "session" not in state and "pending" not in state
                assert (await call("haptic.play", interaction_id="demo-1", ttl_ms=0))["output"] == "rejected"
                assert (await call("haptic.play", interaction_id="demo-1", ttl_ms=500))["output"] == "disabled"
                assert (await call("haptic.result", interaction_id="demo-1"))["output"] == "disabled"
            finally:
                device.cancel()
                try:
                    await device
                except asyncio.CancelledError:
                    pass
            for _ in range(25):
                if (await call("body.get_state")).get("error") == "offline":
                    break
                await asyncio.sleep(0.1)
            else:
                raise AssertionError("Stale snapshot survived disconnect")
    print("PASS localhost TLS + WSS + MCP stdio, simulated device, no model request")


if __name__ == "__main__":
    asyncio.run(asyncio.wait_for(main(), 90))
