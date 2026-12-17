# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""A simulator central (`Wireless.ScriptedBlePeer`, public API only) that relays raw ATT to a host process over TCP.

The host process owns the GATT client: every ATT PDU it sends goes to the image unchanged and every ATT PDU from the
image comes back unchanged, so a real phone stack on the other side of the socket (tools/phone/android_bridge.py) does
its own MTU exchange, discovery, reads, writes and subscriptions against the image. This peer only scans and holds the link.

    blepeer: Wireless.ScriptedBlePeer @ sysbus 0x21000000
        file: ".../relay.py"       # PORT = 9552; exec(compile(open("tools/phone/att_relay_peer.py").read(), ...))

Newline-delimited JSON on 127.0.0.1:PORT, one client at a time. A request is applied at the next 1 ms tick of
simulated time, so runs are not repeatable to the tick.

| client sends                       | peer sends                                                                  |
|------------------------------------|-----------------------------------------------------------------------------|
| {"op":"connect","name":"SUBSTR"}   | {"event":"connected"} or {"event":"disconnected","reason":N} (0 = timeout)  |
| {"op":"disconnect"}                | {"event":"disconnected","reason":N}                                         |
| {"att":"hex"}                      | {"att":"hex"} for each ATT PDU from the image                               |
|                                    | {"event":"adv","addr","name","data":"hex","scan_rsp":"hex"} when either changes |
"""
import json
import queue
import socket
import threading

PORT = globals().get("PORT", 9552)
CONNECT_TIMEOUT_US = 10_000_000


def adv_name(data):
    i = 0
    while i + 1 < len(data) and data[i]:
        if data[i + 1] in (0x08, 0x09):
            return bytes(data[i + 2:i + 1 + data[i]]).decode("utf-8", "replace")
        i += 1 + data[i]
    return ""


class Peer:
    active_scan = True  # SCAN_REQ, so the scan response reaches on_scan_rsp

    def __init__(self, ctx):
        self.ctx, self.inbox, self.client, self.lock = ctx, queue.Queue(), None, threading.Lock()
        self.seen = {}        # addr -> [adv hex, scan response hex]
        self.want = None      # name substring to connect to
        self.deadline = None
        self.connected = False
        ctx.schedule_periodic(1000)
        srv = socket.socket()
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(("127.0.0.1", PORT))
        srv.listen(1)
        threading.Thread(target=self._accept, args=(srv,), daemon=True).start()
        ctx.info(f"att_relay: listening on 127.0.0.1:{PORT}")

    # --- socket threads only move lines into `inbox`; the rest runs in the simulator's callbacks ---
    def _accept(self, srv):
        while True:
            conn, _ = srv.accept()
            with self.lock:
                self.client = conn
            self.inbox.put({"op": "hello"})
            for line in conn.makefile("rb"):
                try:
                    self.inbox.put(json.loads(line))
                except ValueError:
                    pass
            with self.lock:
                self.client = None
            self.inbox.put({"op": "disconnect"})  # the client left: drop its link

    def _emit(self, obj):
        with self.lock:
            conn = self.client
        if conn:
            try:
                conn.sendall((json.dumps(obj) + "\n").encode())
            except OSError:
                pass

    def _adv(self, addr):
        adv, rsp = self.seen[addr]
        self._emit({"event": "adv", "addr": addr, "name": adv_name(bytes.fromhex(adv)), "data": adv, "scan_rsp": rsp})

    def on_timer(self):
        while True:
            try:
                m = self.inbox.get_nowait()
            except queue.Empty:
                break
            if "att" in m:
                if self.connected:
                    self.ctx.send(bytes.fromhex(m["att"]))
            elif m.get("op") == "hello":
                for addr in self.seen:
                    self._adv(addr)
            elif m.get("op") == "connect" and not self.connected:
                self.want, self.deadline = m.get("name", ""), self.ctx.now_us + CONNECT_TIMEOUT_US
                if hasattr(self.ctx, "start_scan"):
                    self.ctx.start_scan()
            elif m.get("op") == "disconnect":
                self.want = None
                if self.connected:
                    self.ctx.disconnect()
        if self.want is not None and self.ctx.now_us >= self.deadline:
            self.want = None
            self._emit({"event": "disconnected", "reason": 0})

    def on_adv(self, addr, data):
        old = self.seen.get(addr)
        if old is None or old[0] != bytes(data).hex():
            self.seen[addr] = [bytes(data).hex(), old[1] if old else ""]
            self._adv(addr)
        return self.want is not None and self.want in adv_name(data)

    def on_scan_rsp(self, addr, data):
        if addr in self.seen and self.seen[addr][1] != bytes(data).hex():
            self.seen[addr][1] = bytes(data).hex()
            self._adv(addr)

    def on_connect(self):
        self.connected, self.want = True, None
        self._emit({"event": "connected"})

    def on_disconnect(self, reason):
        self.connected = False
        self._emit({"event": "disconnected", "reason": reason})

    def on_att(self, pdu):
        self._emit({"att": bytes(pdu).hex()})
