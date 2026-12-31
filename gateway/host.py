# SPDX-License-Identifier: AGPL-3.0-only
"""Optional local stdio MCP facade. No credentials or model context in tool results."""
import asyncio

from mcp.server.fastmcp import FastMCP
from starlette.websockets import WebSocketDisconnect


class Host:
    def __init__(self):
        self.exchange = None
        self.busy = False
        self.mcp = FastMCP("Thymos OS")

        @self.mcp.tool(name="body.get_capabilities")
        async def capabilities() -> dict:
            """Check the current device's contact and haptic permissions."""
            return await self.call("body.get_capabilities")

        @self.mcp.tool(name="body.get_state")
        async def state() -> dict:
            """Query live authorized contacts. Invalid samples do not mean released.
            Only a fresh interaction_id permits a single haptic request."""
            return await self.call("body.get_state")

        @self.mcp.tool(name="haptic.play")
        async def play(interaction_id: str, ttl_ms: int) -> dict:
            """Request one local double beat for an active authorized interaction.
            TTL is measured from detection. Never retry an unknown result."""
            if not 1 <= ttl_ms <= 3000:
                return {"output": "rejected"}
            return await self.call("haptic.play", id=interaction_id, ttl_ms=ttl_ms)

        @self.mcp.tool(name="haptic.result")
        async def result(interaction_id: str) -> dict:
            """Read the original device acknowledgement without replaying the request."""
            return await self.call("haptic.result", id=interaction_id)

    async def call(self, op, **fields):
        if self.exchange is None:
            return {"error": "offline"}
        if self.busy:
            return {"error": "busy"}
        if "id" in fields and not 1 <= len(fields["id"]) <= 96:
            return {"output": "rejected"}
        self.busy = True
        try:
            # Always query the current connection. Never cache a previous snapshot.
            packet = await self.exchange(op, **fields)
            allowed = {
                "body.get_state": ("valid", "uptime_ms", "contacts", "interaction_id", "remaining_ms"),
                "body.get_capabilities": ("contact", "haptic"),
            }.get(op, ("id", "output", "replayed"))
            return {k: packet[k] for k in allowed if k in packet}
        except (WebSocketDisconnect, OSError, RuntimeError, ValueError, TimeoutError, KeyError, TypeError):
            if op.startswith("haptic."):
                return {"id": fields["id"], "output": "unknown"}
            return {"error": "offline"}
        finally:
            self.busy = False


async def run(config, host):
    import uvicorn
    server = uvicorn.Server(config)
    listener = asyncio.create_task(server.serve())
    stdio = asyncio.create_task(host.mcp.run_stdio_async())
    try:
        await asyncio.wait({listener, stdio}, return_when=asyncio.FIRST_COMPLETED)
    finally:
        server.should_exit = True
        if not stdio.done():
            stdio.cancel()
        await asyncio.gather(stdio, return_exceptions=True)
        await listener
