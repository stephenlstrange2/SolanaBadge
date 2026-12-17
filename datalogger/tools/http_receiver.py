#!/usr/bin/env python3
"""HTTP receiver for the Solana Badge datalogger demo.

Listens for POSTed JSON batches from the badge and appends every scan record
as one JSON line to a log file.

    python3 tools/http_receiver.py --port 8080 --out datalog.jsonl

Configure the badge over BLE with:

    {"cmd":"wifi","ssid":"YourAP","pass":"YourPass","host":"192.168.1.50","port":8080,"path":"/ingest"}
"""
import argparse
import json
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--out", default="datalog.jsonl")
    args = ap.parse_args()

    out = open(args.out, "a", encoding="utf-8")

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *a):
            pass

        def do_POST(self):
            length = int(self.headers.get("Content-Length", "0"))
            raw = self.rfile.read(length)
            try:
                batch = json.loads(raw)
            except Exception as exc:
                self.send_response(400)
                self.end_headers()
                self.wfile.write(str(exc).encode())
                return

            records = batch.get("records", [])
            ts = batch.get("ts_ms")
            for rec in records:
                out.write(json.dumps(rec, separators=(",", ":")) + "\n")
            out.flush()
            print(
                f"[{time.strftime('%H:%M:%S')}] batch seq={batch.get('seq')} "
                f"count={len(records)} ts={ts} from {self.client_address[0]}",
                flush=True,
            )

            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            body = b'{"ok":true}'
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    server = ThreadingHTTPServer((args.host, args.port), Handler)
    print(f"Listening on http://{args.host}:{args.port}/ingest -> {args.out}")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        out.close()


if __name__ == "__main__":
    main()
