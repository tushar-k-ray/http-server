# Concurrent HTTP/1.1 Server in C11

A modular, event-driven HTTP/1.1 server written from scratch in C11 using Linux `epoll` (`EPOLLET | EPOLLONESHOT`), a bounded POSIX thread pool, and zero-copy `sendfile(2)` static file serving.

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

Sample benchmark (`32` concurrent Python `http.client` threads × `250` keep-alive requests = `8,000` requests):
- **Throughput**: `526.8 req/sec`
- **Latency**: `p50=42.560 ms`, `p95=156.074 ms`, `p99=234.285 ms` *(client-side limited by Python `http.client`)*
