#!/usr/bin/env python3
"""BLE NUS receiver/config client for the Solana Badge datalogger demo.

Requires:  pip install bleak

Examples:
    # connect by advertised name and print NDJSON records
    python3 tools/ble_receiver.py

    # send configuration commands (can be repeated with --cmd)
    python3 tools/ble_receiver.py --cmd '{"cmd":"status"}'
    python3 tools/ble_receiver.py \
        --cmd '{"cmd":"set","scan_ms":3000,"send_ms":10000}' \
        --cmd '{"cmd":"wifi","ssid":"MyAP","pass":"secret","host":"192.168.1.50","port":8080}'

Press Ctrl-C to disconnect.
"""
import argparse
import asyncio
import sys

from bleak import BleakClient, BleakScanner

NUS_SVC = "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
NUS_RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"  # write to badge
NUS_TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"  # notify from badge


async def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--name", default="Solana-Datalogger")
    ap.add_argument("--address", default=None)
    ap.add_argument("--cmd", action="append", default=[],
                    help="JSON command line to send after connecting")
    ap.add_argument("--scan-timeout", type=float, default=10.0)
    args = ap.parse_args()

    if args.address:
        target = args.address
    else:
        devices = await BleakScanner.discover(timeout=args.scan_timeout)
        target = None
        for dev in devices:
            if dev.name and dev.name.lower() == args.name.lower():
                target = dev
                break
        if target is None:
            print(f"Could not find '{args.name}'. Saw {len(devices)} device(s):",
                  file=sys.stderr)
            for dev in devices:
                print(f"  {dev.address}  {dev.name}", file=sys.stderr)
            print("Try --address <addr>, a phone BLE app (nRF Connect), or "
                  "the serial CLI (type: help).", file=sys.stderr)
            return 1
        target = target

    print(f"Connecting to {target} ...")
    buf = ""

    def on_notify(_, data):
        nonlocal buf
        buf += data.decode("utf-8", errors="replace")
        while "\n" in buf:
            line, buf = buf.split("\n", 1)
            print(line, flush=True)

    async with BleakClient(target) as client:
        print(f"Connected: {client.address}")
        await client.start_notify(NUS_TX, on_notify)
        for cmd in args.cmd:
            await client.write_gatt_char(NUS_RX, (cmd + "\n").encode(),
                                         response=False)
            await asyncio.sleep(0.2)
        if not args.cmd:
            print("Listening for NDJSON records (Ctrl-C to quit) ...")
            while True:
                await asyncio.sleep(1)
        else:
            print("Waiting 2s for replies ...")
            await asyncio.sleep(2)
        await client.stop_notify(NUS_TX)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(asyncio.run(main()))
    except KeyboardInterrupt:
        pass
