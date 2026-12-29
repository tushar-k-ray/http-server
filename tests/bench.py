#!/usr/bin/env python3
"""Lightweight HTTP/1.1 keep-alive benchmark for the C11 server."""

import concurrent.futures
import http.client
import os
import signal
import socket
import statistics
import subprocess
import time

PORT = 18081
SERVER_BIN = os.environ.get(
    "HTTP_SERVER_BIN",
    os.path.join(os.path.dirname(__file__), "..", "build", "http-server"),
)
DOC_ROOT = os.path.join(os.path.dirname(__file__), "..", "www")

CONCURRENCY = 32
REQS_PER_CLIENT = 250


def bench_client(_):
    latencies_ms = []
    conn = http.client.HTTPConnection("127.0.0.1", PORT, timeout=5)
    for _ in range(REQS_PER_CLIENT):
        t0 = time.perf_counter()
        conn.request("GET", "/health")
        r = conn.getresponse()
        r.read()
        t1 = time.perf_counter()
        if r.status != 200:
            raise RuntimeError(f"Unexpected status {r.status}")
        latencies_ms.append((t1 - t0) * 1000.0)
    conn.close()
    return latencies_ms


def main():
    proc = subprocess.Popen(
        [SERVER_BIN, "-p", str(PORT), "-w", "4", "-d", DOC_ROOT, "-t", "30"],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    try:
        deadline = time.time() + 5.0
        while time.time() < deadline:
            try:
                with socket.create_connection(("127.0.0.1", PORT), timeout=0.2):
                    break
            except OSError:
                time.sleep(0.05)

        t_start = time.perf_counter()
        all_lat = []
        with concurrent.futures.ThreadPoolExecutor(max_workers=CONCURRENCY) as ex:
            for lats in ex.map(bench_client, range(CONCURRENCY)):
                all_lat.extend(lats)
        elapsed = time.perf_counter() - t_start

        total_reqs = len(all_lat)
        all_lat.sort()
        p50 = statistics.median(all_lat)
        p95 = all_lat[int(0.95 * total_reqs)]
        p99 = all_lat[int(0.99 * total_reqs)]

        print(f"Benchmark ({CONCURRENCY} clients x {REQS_PER_CLIENT} keep-alive reqs = {total_reqs} total):")
        print(f"  Elapsed:    {elapsed:.3f} s")
        print(f"  Throughput: {total_reqs / elapsed:,.1f} req/sec")
        print(f"  Latency:    p50={p50:.3f} ms  p95={p95:.3f} ms  p99={p99:.3f} ms")
    finally:
        proc.send_signal(signal.SIGTERM)
        proc.wait(timeout=5)


if __name__ == "__main__":
    main()
