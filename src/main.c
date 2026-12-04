#include "logger.h"
#include "server.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static server_t g_server;

static void handle_signal(int sig) {
    (void)sig;
    server_stop(&g_server);
}

static void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [-p port] [-w workers] [-d doc_root] [-t timeout_sec] [-v]\n",
            prog);
}

int main(int argc, char **argv) {
    server_config_t cfg = {
        .port = 8080,
        .num_workers = 4,
        .doc_root = "./www",
        .idle_timeout_sec = 30
    };

    int opt;
    while ((opt = getopt(argc, argv, "p:w:d:t:vh")) != -1) {
        switch (opt) {
            case 'p':
                cfg.port = atoi(optarg);
                break;
            case 'w':
                cfg.num_workers = (size_t)atoi(optarg);
                break;
            case 'd':
                cfg.doc_root = optarg;
                break;
            case 't':
                cfg.idle_timeout_sec = atoi(optarg);
                break;
            case 'v':
                log_set_level(LOG_DEBUG);
                break;
            case 'h':
            default:
                print_usage(argv[0]);
                return (opt == 'h') ? 0 : 1;
        }
    }

    if (cfg.port <= 0 || cfg.port > 65535 || cfg.num_workers == 0) {
        print_usage(argv[0]);
        return 1;
    }

    /* Ignore SIGPIPE so client disconnects return EPIPE instead of crashing */
    signal(SIGPIPE, SIG_IGN);

    struct sigaction sa = {0};
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    if (!server_init(&g_server, &cfg)) {
        return 1;
    }

    server_run(&g_server);
    LOG_INFO("Shutting down gracefully...");
    server_destroy(&g_server);
    return 0;
}
