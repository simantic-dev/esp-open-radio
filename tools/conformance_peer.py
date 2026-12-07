# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# The air-side stimulus of tools/conformance.py: a simulator Wireless.ScriptedBlePeer driven by PLAN, which conformance.py
# prepends to a copy of this file. Uses only the peer's public API (ctx.pair/encrypt/update_connection/
# request_connection_params/disconnect/go_silent/now_us, on_adv/on_connect/on_disconnect/on_encrypted/...).
# Every hook logs one "EV <us> <what>" line; conformance.py judges those plus the --frames air log, nothing internal.
#
# PLAN keys: steps  [(delay_us after connect, action, args)]   action: pair | update | param_req | disconnect | silent
#            connects  how many links to open (central role; 0 = stay a peripheral that only advertises)
#            watch_us  only listen to advertising until this virtual time, so advertising timing can be judged
#            attrs     Peer class attributes (CONNECT_IND fields, clock_ppm, chsel), read by the peer when it connects
#            ctrl (opcode, hex args): send one well-formed LL control PDU;  pdu (hex, keep_seq): send raw bytes as given
#            chmap (map): Channel Map Update
#            swallow   LL control opcodes the peer acknowledges but never answers (on_ll_pdu), so a DUT procedure stalls (5.2)
#            att (n): data exchange, n Find Information requests one at a time, handle i in request i; each response's
#            handle is logged ("att-rsp i") so a lost, repeated or stale response shows up on the peer side

PLAN = globals().get("PLAN", {"steps": [], "connects": 1})


class Peer:
    def __init__(self, ctx):
        self.ctx, self.links, self.queue = ctx, 0, []
        self.ev("init")

    def ev(self, what):
        self.ctx.info(f"EV {self.ctx.now_us} {what}")

    if PLAN["connects"]:  # central role only when the script defines on_adv
        def on_adv(self, addr, data):
            if self.links >= PLAN["connects"] or self.ctx.state == "connected" or self.ctx.now_us < PLAN.get("watch_us", 0):
                return False
            self.ev(f"adv {addr} {bytes(data).hex()}")
            return True

    def on_connect(self):
        self.links += 1
        self.ev(f"connect {self.links}")
        self.queue = list(PLAN["steps"])
        self.next()

    def next(self):
        if self.queue:
            self.ctx.schedule_oneshot(self.queue[0][0])

    def on_timer(self):
        if not self.queue:
            return
        _, action, args = self.queue.pop(0)
        self.ev(f"do {action} {list(args)}")
        try:
            {"pair": self.ctx.pair, "encrypt": self.ctx.encrypt, "update": self.ctx.update_connection,
             "param_req": self.ctx.request_connection_params, "disconnect": self.ctx.disconnect,
             "silent": self.ctx.go_silent, "att": self.att, "chmap": self.ctx.update_channel_map,
             "ctrl": lambda op, a="": self.ctx.send_control(op, bytes.fromhex(a)),
             "pdu": lambda h, k=False: self.ctx.send_pdu(bytes.fromhex(h), k)}[action](*args)
        except Exception as e:  # the peer refusing an action is a test-bed fault, not a DUT verdict
            self.ev(f"peer-error {action} {type(e).__name__}: {e}")
        self.next()

    def att(self, n):
        self.att_left, self.att_i = n, 0
        self.att_next()

    def att_next(self):
        if getattr(self, "att_left", 0):
            self.att_left -= 1
            self.att_i += 1
            self.ctx.send(bytes([0x04, self.att_i & 0xFF, self.att_i >> 8, self.att_i & 0xFF, self.att_i >> 8]))

    def on_ll_pdu(self, pdu):
        pdu = bytes(pdu)
        if pdu[0] & 3 == 3 and len(pdu) > 2 and pdu[2] in PLAN.get("swallow", ()):
            self.ev(f"swallow 0x{pdu[2]:02x}")
            return True
        return False

    def on_disconnect(self, reason):
        self.ctx.cancel_timer()
        self.queue = []
        self.ev(f"disconnect 0x{reason:02x}")

    def on_paired(self, keys):
        self.ev(f"paired sc={keys.get('sc')}")

    def on_encrypted(self):
        self.ev("encrypted")

    def on_conn_param_rejected(self, code):
        self.ev(f"param-rejected 0x{code:02x}")

    def on_att(self, pdu):  # serve nothing: every request gets Attribute Not Found
        pdu = bytes(pdu)
        if pdu[:1] == b"\x05" or pdu[:2] == b"\x01\x04":  # Find Information response or its Error Response
            h = pdu[2] | pdu[3] << 8
            self.ev(f"att-rsp {h}")
            self.att_next()
            return
        if pdu and pdu[0] in (0x02,):  # Exchange MTU: answer with the default so the host goes on
            self.ctx.send(bytes([0x03, 23, 0]))
        elif pdu and pdu[0] in (0x04, 0x06, 0x08, 0x0A, 0x0C, 0x0E, 0x10, 0x12, 0x16, 0x18, 0x20):
            self.ctx.send(bytes([0x01, pdu[0]]) + (pdu[1:3] if len(pdu) >= 3 else b"\0\0") + bytes([0x0A]))


for _k, _v in PLAN.get("attrs", {}).items():
    setattr(Peer, _k, _v)
