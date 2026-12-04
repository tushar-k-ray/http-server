#include "router.h"
#include "http_response.h"

#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool is_safe_subpath(const char *root_real, const char *candidate_real) {
    size_t root_len = strlen(root_real);
    if (strncmp(candidate_real, root_real, root_len) != 0) {
        return false;
    }
    return candidate_real[root_len] == '\0' || candidate_real[root_len] == '/';
}

static bool has_dotdot_segment(const char *path) {
    const char *p = path;
    while (*p) {
        if (p[0] == '.' && p[1] == '.' && (p[2] == '/' || p[2] == '\0')) {
            return true;
        }
        const char *slash = strchr(p, '/');
        if (!slash) {
            break;
        }
        p = slash + 1;
    }
    return false;
}

void router_handle(const http_request_t *req, const char *doc_root_real,
                   const server_metrics_t *metrics, buffer_t *out, route_result_t *res) {
    res->file_fd = -1;
    res->file_size = 0;

    bool headers_only = (req->method == HTTP_HEAD);

    if (req->method == HTTP_OPTIONS) {
        http_response_write_headers(out, 204, "text/plain", 0, req->keep_alive);
        return;
    }

    if (strcmp(req->path, "/health") == 0) {
        if (req->method != HTTP_GET && req->method != HTTP_HEAD) {
            http_response_build_error(out, 405, "Method Not Allowed", req->keep_alive);
            return;
        }
        static const char body[] = "{\"status\":\"ok\"}\n";
        http_response_build(out, 200, "application/json; charset=utf-8",
                            body, sizeof(body) - 1, req->keep_alive, headers_only);
        return;
    }

    if (strcmp(req->path, "/metrics") == 0) {
        if (req->method != HTTP_GET && req->method != HTTP_HEAD) {
            http_response_build_error(out, 405, "Method Not Allowed", req->keep_alive);
            return;
        }
        uint64_t active = metrics ? atomic_load(&metrics->active_connections) : 0;
        uint64_t total_req = metrics ? atomic_load(&metrics->total_requests) : 0;
        uint64_t bytes = metrics ? atomic_load(&metrics->total_bytes_sent) : 0;
        char body[256];
        int n = snprintf(body, sizeof(body),
                         "{\"active_connections\":%llu,\"total_requests\":%llu,\"total_bytes_sent\":%llu}\n",
                         (unsigned long long)active,
                         (unsigned long long)total_req,
                         (unsigned long long)bytes);
        http_response_build(out, 200, "application/json; charset=utf-8",
                            body, (size_t)n, req->keep_alive, headers_only);
        return;
    }

    if (strcmp(req->path, "/echo") == 0) {
        if (req->method != HTTP_POST) {
            http_response_build_error(out, 405, "Method Not Allowed", req->keep_alive);
            return;
        }
        const char *ct = http_request_get_header(req, "Content-Type");
        http_response_build(out, 200, ct ? ct : "application/octet-stream",
                            req->body, req->body_len, req->keep_alive, false);
        return;
    }

    /* Static file fallback (GET / HEAD only) */
    if (req->method != HTTP_GET && req->method != HTTP_HEAD) {
        http_response_build_error(out, 405, "Method Not Allowed", req->keep_alive);
        return;
    }

    if (!doc_root_real || req->path[0] != '/' || has_dotdot_segment(req->path)) {
        http_response_build_error(out, 403, "Forbidden", req->keep_alive);
        return;
    }

    char candidate[PATH_MAX];
    if (strcmp(req->path, "/") == 0) {
        snprintf(candidate, sizeof(candidate), "%s/index.html", doc_root_real);
    } else {
        snprintf(candidate, sizeof(candidate), "%s%s", doc_root_real, req->path);
    }

    char resolved[PATH_MAX];
    if (!realpath(candidate, resolved)) {
        http_response_build_error(out, 404, "Not Found", req->keep_alive);
        return;
    }

    if (!is_safe_subpath(doc_root_real, resolved)) {
        http_response_build_error(out, 403, "Forbidden", req->keep_alive);
        return;
    }

    struct stat st;
    if (stat(resolved, &st) != 0) {
        http_response_build_error(out, 404, "Not Found", req->keep_alive);
        return;
    }

    if (S_ISDIR(st.st_mode)) {
        char index_path[PATH_MAX];
        int len = snprintf(index_path, sizeof(index_path), "%s/index.html", resolved);
        if (len < 0 || (size_t)len >= sizeof(index_path) || stat(index_path, &st) != 0 || !S_ISREG(st.st_mode)) {
            http_response_build_error(out, 404, "Not Found", req->keep_alive);
            return;
        }
        memcpy(resolved, index_path, (size_t)len + 1);
    } else if (!S_ISREG(st.st_mode)) {
        http_response_build_error(out, 403, "Forbidden", req->keep_alive);
        return;
    }

    int fd = open(resolved, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        http_response_build_error(out, 404, "Not Found", req->keep_alive);
        return;
    }

    const char *mime = http_mime_type(resolved);
    if (!http_response_write_headers(out, 200, mime, (size_t)st.st_size, req->keep_alive)) {
        close(fd);
        http_response_build_error(out, 500, "Internal Server Error", req->keep_alive);
        return;
    }

    if (headers_only || st.st_size == 0) {
        close(fd);
    } else {
        res->file_fd = fd;
        res->file_size = st.st_size;
    }
}
