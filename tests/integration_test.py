#!/usr/bin/env python3
"""End-to-end integration test suite for the C11 HTTP/1.1 server."""

import concurrent.futures
import http.client
import json
import os
import signal
import socket
import subprocess
import sys
import time
import unittest


PORT = 18080
SERVER_BIN = os.environ.get(
    "HTTP_SERVER_BIN",
    os.path.join(os.path.dirname(__file__), "..", "build", "debug", "http-server"),
)
DOC_ROOT = os.path.join(os.path.dirname(__file__), "..", "www")


class TestHttpServer(unittest.TestCase):
    proc = None

    @classmethod
    def setUpClass(cls):
        cls.proc = subprocess.Popen(
            [SERVER_BIN, "-p", str(PORT), "-w", "4", "-d", DOC_ROOT, "-t", "2"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        # Wait for port to become ready
        deadline = time.time() + 5.0
        while time.time() < deadline:
            try:
                with socket.create_connection(("127.0.0.1", PORT), timeout=0.2):
                    return
            except OSError:
                time.sleep(0.05)
        raise RuntimeError("Server failed to start in time")

    @classmethod
    def tearDownClass(cls):
        if cls.proc:
            cls.proc.send_signal(signal.SIGTERM)
            _, stderr = cls.proc.communicate(timeout=5)
            if cls.proc.returncode != 0:
                print(stderr.decode(errors="replace"), file=sys.stderr)
                raise AssertionError(f"Server exited with code {cls.proc.returncode}")

    def test_static_index_and_css(self):
        conn = http.client.HTTPConnection("127.0.0.1", PORT, timeout=3)
        conn.request("GET", "/")
        resp = conn.getresponse()
        body = resp.read()
        self.assertEqual(resp.status, 200)
        self.assertIn("text/html", resp.getheader("Content-Type"))
        self.assertIn(b"Concurrent HTTP/1.1 Server", body)

        conn.request("GET", "/style.css")
        resp2 = conn.getresponse()
        body2 = resp2.read()
        self.assertEqual(resp2.status, 200)
        self.assertIn("text/css", resp2.getheader("Content-Type"))
        self.assertIn(b"background:", body2)
        conn.close()

    def test_head_and_404(self):
        conn = http.client.HTTPConnection("127.0.0.1", PORT, timeout=3)
        conn.request("HEAD", "/index.html")
        resp = conn.getresponse()
        body = resp.read()
        self.assertEqual(resp.status, 200)
        self.assertEqual(len(body), 0)
        self.assertGreater(int(resp.getheader("Content-Length")), 0)

        conn.request("GET", "/does-not-exist.txt")
        resp404 = conn.getresponse()
        resp404.read()
        self.assertEqual(resp404.status, 404)
        conn.close()

    def test_health_metrics_echo(self):
        conn = http.client.HTTPConnection("127.0.0.1", PORT, timeout=3)
        conn.request("GET", "/health")
        r1 = conn.getresponse()
        self.assertEqual(r1.status, 200)
        self.assertEqual(json.loads(r1.read()), {"status": "ok"})

        payload = b"hello from integration test"
        conn.request("POST", "/echo", body=payload, headers={"Content-Type": "text/plain"})
        r2 = conn.getresponse()
        self.assertEqual(r2.status, 200)
        self.assertEqual(r2.read(), payload)

        conn.request("GET", "/metrics")
        r3 = conn.getresponse()
        self.assertEqual(r3.status, 200)
        metrics = json.loads(r3.read())
        self.assertGreaterEqual(metrics["total_requests"], 2)
        conn.close()

    def test_keep_alive_multiple_requests(self):
        conn = http.client.HTTPConnection("127.0.0.1", PORT, timeout=3)
        for _ in range(10):
            conn.request("GET", "/health")
            r = conn.getresponse()
            self.assertEqual(r.status, 200)
            r.read()
        conn.close()

    def test_path_traversal_rejected(self):
        with socket.create_connection(("127.0.0.1", PORT), timeout=3) as s:
            s.sendall(b"GET /../../etc/passwd HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n")
            data = s.recv(4096)
            self.assertIn(b"403 Forbidden", data)

    def test_fragmented_request(self):
        req = b"GET /health HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"
        with socket.create_connection(("127.0.0.1", PORT), timeout=3) as s:
            for i in range(0, len(req), 3):
                s.sendall(req[i : i + 3])
                time.sleep(0.002)
            resp = b""
            while True:
                chunk = s.recv(4096)
                if not chunk:
                    break
                resp += chunk
            self.assertIn(b"200 OK", resp)
            self.assertIn(b'{"status":"ok"}', resp)

    def test_concurrent_clients(self):
        def worker(idx):
            conn = http.client.HTTPConnection("127.0.0.1", PORT, timeout=5)
            for _ in range(5):
                conn.request("GET", "/health")
                r = conn.getresponse()
                assert r.status == 200
                r.read()
            conn.close()
            return idx

        with concurrent.futures.ThreadPoolExecutor(max_workers=32) as ex:
            results = list(ex.map(worker, range(64)))
        self.assertEqual(len(results), 64)

    def test_idle_timeout_eviction(self):
        with socket.create_connection(("127.0.0.1", PORT), timeout=5) as s:
            # Server configured with -t 2; wait slightly over 3s for sweeper
            time.sleep(3.2)
            data = s.recv(1024)
            self.assertEqual(data, b"")


if __name__ == "__main__":
    unittest.main(verbosity=2)
