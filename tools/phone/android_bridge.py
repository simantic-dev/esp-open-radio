#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Puts the image running in the simulator on the Android Emulator's virtual radio, for tools/phone/run.sh android.

A Bumble (github.com/google/bumble) virtual device joins the emulator's radio (netsim), advertises what the image
advertises, and relays raw ATT both ways between the phone's link and the simulator central of
tools/phone/att_relay_peer.py. Android's own Bluetooth stack therefore does the MTU exchange, discovery, reads, writes
and subscriptions against the image. There are two links: Android <-> this device over netsim, and the simulator
central <-> the image. Connect and disconnect on the first are repeated on the second; pairing does not cross.

usage: android_bridge.py PORT NAME    (needs `pip install 'bumble[android]'` and a running emulator)"""
import asyncio
import json
import sys

from bumble import att
from bumble.device import Device
from bumble.hci import Address
from bumble.transport import open_transport


async def main(port, name):
    for _ in range(150):  # the simulator may still be starting
        try:
            reader, writer = await asyncio.open_connection("127.0.0.1", port)
            break
        except OSError:
            await asyncio.sleep(0.2)

    def relay(obj):
        writer.write((json.dumps(obj) + "\n").encode())

    async def event():
        line = await reader.readline()
        if not line:
            raise SystemExit("the simulator went away")
        return json.loads(line)

    adv = await event()
    while not (adv.get("event") == "adv" and name in adv["name"]):
        adv = await event()

    async with await open_transport("android-netsim:name=open-radio-image") as t:
        dev = Device.with_hci(name, Address("F0:F1:F2:F3:F4:F7"), t.source, t.sink)
        phone = None      # connection handle of the phone's link
        image_up = False  # the simulator central holds its link to the image
        held = []         # ATT from the phone that arrived before the image's link was up

        def on_att(handle, pdu):  # replaces Bumble's GATT server: it never sees the PDU
            if image_up:
                relay({"att": bytes(pdu).hex()})
            else:
                held.append(bytes(pdu))

        def on_connection(c):
            nonlocal phone
            phone = c.handle
            relay({"op": "connect", "name": name})
            c.on("disconnection", lambda reason: on_phone_gone())
            print(f"phone connected ({c.peer_address})", flush=True)

        def on_phone_gone():
            nonlocal phone, image_up
            phone, image_up = None, False
            held.clear()
            relay({"op": "disconnect"})
            print("phone disconnected", flush=True)

        dev.l2cap_channel_manager.register_fixed_channel(att.ATT_CID, on_att)
        dev.advertising_data = bytes.fromhex(adv["data"])
        dev.scan_response_data = bytes.fromhex(adv["scan_rsp"])
        dev.on("connection", on_connection)
        await dev.power_on()
        await dev.start_advertising(auto_restart=True)
        print(f"advertising {name} on the emulator's radio", flush=True)

        while True:
            m = await event()
            if "att" in m:
                if phone is not None:
                    dev.send_l2cap_pdu(phone, att.ATT_CID, bytes.fromhex(m["att"]))
            elif m.get("event") == "connected":
                image_up = True
                for pdu in held:
                    relay({"att": pdu.hex()})
                held.clear()
            elif m.get("event") == "disconnected" and phone is not None and (image_up or m["reason"] == 0):
                image_up = False  # the image ended its link (or never answered): end the phone's too
                c = dev.lookup_connection(phone)
                if c:
                    await c.disconnect()


asyncio.run(main(int(sys.argv[1]), sys.argv[2]))
