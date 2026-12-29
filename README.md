# Concurrent HTTP/1.1 Server in C11

A modular, event-driven HTTP/1.1 server written from scratch in C11 using Linux `epoll` (`EPOLLET | EPOLLONESHOT`), a bounded POSIX thread pool, and zero-copy `sendfile(2)` static file serving.

## Preview

![http-server live endpoint demo](docs/preview.png)

## Architecture

```
Clients (TCP)
   │
   ▼ accept4(SOCK_NONBLOCK)
Main Reactor Thread (epoll_wait) ◄── SIGINT / SIGTERM (eventfd)
   │
   ├──► Bounded Thread-Safe Task Queue (pthread_mutex + pthread_cond)
   │       ├──► Worker 1 ──► parse -> route -> write / sendfile(2) ──► re-arm EPOLLONESHOT
   │       ├──► Worker 2
   │       └──► Worker N
   │
   └──► Idle Connection Sweeper (atomic in_flight guard)
```

### Key Design Highlights
- **Reactor + Worker Pool (`EPOLLET | EPOLLONESHOT`)**: Edge-triggered `epoll` with `EPOLLONESHOT` ensures a socket is never processed concurrently by two worker threads.
- **Lock-Free Timeout Guard**: Workers set an atomic `in_flight` flag while handling a connection so the reactor's idle sweeper only evicts quiescent sockets.
- **Zero-Copy Static Files**: Static file bodies are streamed directly from the kernel page cache via `sendfile(2)` with `EAGAIN` offset tracking.
- **Incremental HTTP/1.1 Parser**: Handles arbitrary TCP fragmentation, pipelined requests, `Keep-Alive` / `Connection: close`, `Content-Length` bodies, and strict header/payload limits.
- **Path Traversal Protection**: Canonicalizes paths with `realpath(3)` and rejects `..` segments or paths escaping `doc_root` with `403 Forbidden`.

## Build & Run

```bash
# Release build (-O2)
make release
./build/http-server -p 8080 -w 4 -d ./www -t 30

# Debug build with AddressSanitizer & UndefinedBehaviorSanitizer
make debug
./build/debug/http-server -p 8080 -w 4 -d ./www -t 30
```

### CLI Flags
- `-p <port>`: Listen port (default: `8080`)
- `-w <workers>`: Worker thread count (default: `4`)
- `-d <doc_root>`: Static document root (default: `./www`)
- `-t <timeout_sec>`: Idle connection timeout in seconds (default: `30`)
- `-v`: Enable `DEBUG` logging

## Endpoints
- `GET /` & `GET /<file>`: Static files from `doc_root` (`GET` and `HEAD`)
- `GET /health`: `{"status":"ok"}`
- `GET /metrics`: Live atomic counters (`active_connections`, `total_requests`, `total_bytes_sent`)
- `POST /echo`: Echoes the request body with its `Content-Type`

## Testing & Benchmarks

```bash
# Run C unit tests (ASan + UBSan)
make test-unit

# Run Python end-to-end integration tests (ASan + UBSan + clean SIGTERM leak check)
make test-integration

# Run both suites, as in the GitHub Actions CI workflow
make test

# Run keep-alive benchmark (release build)
make bench
```

### Release benchmark results

The benchmark ran on December 29, 2026 against commit `176cdb7`, using the `-O2` release build from `make bench`.

- **Hardware** — AMD A6-9220e, 2 cores and 2 hardware threads, with 7.2 GiB of RAM visible to the OS.
- **Software** — Debian 13.8 (x86-64), Linux `6.12.122+deb13-amd64`, GCC 14.2.0, and Python 3.13.5.
- **Workload** — Four server workers and 32 Python `http.client` threads on the same machine over loopback. Each client sent 250 sequential HTTP/1.1 `GET /health` requests over a persistent connection, for 8,000 requests per run.

| Run | Elapsed (s) | Throughput (req/s) | p50 (ms) | p95 (ms) | p99 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1 | 4.169 | 1,918.9 | 12.746 | 40.412 | 60.294 |
| 2 | 4.005 | 1,997.6 | 12.516 | 37.740 | 55.069 |
| 3 | 3.802 | 2,104.4 | 11.325 | 35.882 | 60.448 |

Median throughput across the three runs was **1,997.6 req/s**. Latencies are client-observed round trips for `/health`, including reading the response body.
