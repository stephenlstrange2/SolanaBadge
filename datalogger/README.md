# Datalogger demo

Standalone PlatformIO/ESP-IDF project for the Solana Badge v1. It scans
2.4 GHz Wi-Fi access points and BLE advertisements, stores the scan snapshots
in a small RAM queue, and streams them over BLE (Nordic UART Service) or
HTTP POST when Wi-Fi is connected.

ESP32-S3 has Wi-Fi and **BLE only** — no Classic Bluetooth/SPP, Thread or
Zigbee. Both scans share the 2.4 GHz radio, so each scan cycle runs BLE for
700 ms and then an active Wi-Fi AP scan sequentially.

## Build / flash

```sh
cd datalogger
pio run
pio run -t upload
pio device monitor
```

Keep slide switch S1 on the CH340C side for flashing/monitor.

## Defaults

- Scan every **5 s**, send every **15 s**
- Wi-Fi disabled until credentials + target are configured
- BLE NUS advertising as `Solana-Datalogger`
- Up to 32 APs and 48 BLE devices per scan snapshot; up to 8 snapshots
  queued in RAM (oldest dropped when full)

## Buttons

| Button | Action |
| --- | --- |
| LEFT / RIGHT | select menu row (`SCAN EVERY`, `SEND EVERY`, `WIFI`, `SEND NOW`) |
| UP / DOWN | change selected row: scan interval, send interval, Wi-Fi on/off |
| SELECT | scan now; when `SEND NOW` is selected, send now |
| CANCEL | pause / resume scheduled scanning |

UI intervals cycle through `2, 3, 5, 10, 15, 30, 60 s` for scan and
`5, 10, 15, 30, 60, 120, 300 s` for send. Settings are stored in NVS.
The two RGB LEDs show Wi-Fi (green = connected, dim = enabled/connecting)
and BLE (purple = NUS subscribed, blue = connected, dim = advertising).
All RGB output is capped at 5% brightness (`rgb_set_max_brightness`).

## Serial configuration CLI (no BLE needed)

The badge also accepts config commands on the normal console (UART0 via the
CH340C, exposed by `pio device monitor`). Type `help` to list commands:

```
wifi <ssid> <password|-> <host> [port] [path]
set <scan_seconds> <send_seconds>
status
wifi on | wifi off
pause | resume | scan | send | reset
```

Example: `wifi MyAP secret 192.168.1.50 8080 /ingest` (use `-` for an open
network). Raw JSON lines such as `{"cmd":"status"}` are accepted too. This is
useful if the phone/PC BLE scan does not see `Solana-Datalogger` yet, or for
initial Wi-Fi provisioning from a serial terminal.

## BLE NUS protocol

Service `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`
RX write `6E400002-...` (commands, newline-terminated JSON)
TX notify `6E400003-...` (NDJSON scan records and command replies)

Connect with nRF Connect / a BLE serial terminal, or use
`tools/ble_receiver.py` (needs `pip install bleak`):

```sh
python3 tools/ble_receiver.py
python3 tools/ble_receiver.py --cmd '{"cmd":"status"}'
```

### Commands

```json
{"cmd":"status"}
{"cmd":"set","scan_ms":3000,"send_ms":10000}
{"cmd":"wifi","ssid":"MyAP","pass":"secret","host":"192.168.1.50","port":8080,"path":"/ingest"}
{"cmd":"wifi","host":"192.168.1.50","port":8080,"path":"/ingest"}
{"cmd":"wifi","enable":false}
{"cmd":"pause","paused":true}
{"cmd":"scan"}
{"cmd":"send"}
{"cmd":"reset"}
```

Ranges: `scan_ms` 2000..60000, `send_ms` 5000..600000. Unknown or invalid
commands return `{"ok":false,"error":"..."}`.

## Wi-Fi / HTTP upload

Set the Wi-Fi credentials and receiver target over BLE; the badge connects
in station mode and retries every 5 s while disconnected. Each send interval
builds a batch and POSTs it to `http://<host>:<port><path>`:

```json
{
  "type": "batch",
  "device": "solana-badge",
  "seq": 1,
  "ts_ms": 123456,
  "battery_mv": 4030,
  "count": 3,
  "records": [ { "type": "scan", "...": "..." } ]
}
```

If Wi-Fi is enabled + connected and a target host is configured, the batch is
POSTed over HTTP. If a BLE NUS client is also subscribed, the same records
are sent over BLE during the same send tick (the status line shows
`both`). If HTTP fails, BLE still delivers; if no transport is available the
records stay queued until the next send attempt (oldest records are dropped
if the queue overflows).

A test receiver is included:

```sh
python3 tools/http_receiver.py --port 8080 --out datalog.jsonl
```

Over BLE, each queued scan record is sent as one NDJSON line (chunked across
ATT notifications), followed by a newline. HTTP posts the same records inside
a batch object.

## Scan record format

```json
{
  "type": "scan",
  "device": "solana-badge",
  "seq": 12,
  "ts_ms": 120345,
  "duration_ms": 1980,
  "scan_interval_ms": 5000,
  "battery_mv": 4020,
  "ap_total": 23,
  "ap_count": 23,
  "ble_total": 41,
  "ble_count": 41,
  "aps": [
    {"bssid":"aa:bb:cc:dd:ee:ff","ssid":"DEFCON","rssi":-54,"ch":6,"auth":"wpa2/wpa3","auth_id":6}
  ],
  "ble": [
    {"addr":"01:02:03:04:05:06","addr_type":1,"rssi":-61,"name":"Flipper","adv":"020106..."}
  ]
}
```

`*_total` is the total number observed; `*_count` is how many fit in the
stored record (AP list sorted by the Wi-Fi driver, strongest first). BLE
addresses are merged across advertisements within a scan; the strongest RSSI
is kept, names discovered via active scan responses are filled in, and `adv`
is the raw advertisement payload in hex.

## Limits / next steps

- Queue is RAM-only in this demo; the `storage` partition (SPIFFS) is unused
  and ready if you want persistent JSONL logging on flash.
- No authentication/encryption on BLE NUS or HTTP; it is a demo sensor node.
- Classic Bluetooth scan is not possible on ESP32-S3.
- `scan_ms` is the start-to-start target; a scan round itself takes roughly
  `700 ms + Wi-Fi active scan`, so 2–3 s intervals can be tight when many
  networks/BLE devices are around. Scanning uses the controller's default
  active timing, which ESP-IDF requires while Bluetooth is enabled.
