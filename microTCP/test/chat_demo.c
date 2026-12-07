#include "microtcp.h"
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifndef DEMO_SERVER
#define DEMO_SERVER 0
#endif
static int send_line(microtcp_sock_t *s) {
    char line[1024];
    printf("Enter message (exit to close): "); fflush(stdout);
    if (!fgets(line, sizeof(line), stdin) || !strcmp(line, "exit\n") || !strcmp(line, "exit")) return 0;
    size_t n = strlen(line);
    return microtcp_send(s, line, n, 0) == (ssize_t)n ? 1 : -1;
}
static int recv_line(microtcp_sock_t *s) {
    char line[1024]; size_t n = 0;
    while (n + 1 < sizeof(line)) {
        ssize_t r = microtcp_recv(s, line+n, 1, 0);
        if (r <= 0) return (int)r;
        if (line[n++] == '\n') break;
    }
    line[n] = 0; printf("Received: %s%s", line, line[n-1] == '\n' ? "" : "\n"); return 1;
}
int main(int argc, char **argv) {
    char *end; long port = argc > 1 ? strtol(argv[1], &end, 10) : 8080;
    if (argc > 1 && (*end || port < 1 || port > 65535)) { fprintf(stderr, "Invalid port\n"); return 1; }
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, argc > 2 ? argv[2] : "127.0.0.1", &a.sin_addr) != 1) return 1;
    microtcp_sock_t s = microtcp_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s.sd < 0) { perror("socket"); return 1; }
    int r;
    if (DEMO_SERVER) {
        r = microtcp_bind(&s, (struct sockaddr *)&a, sizeof(a));
        if (!r) { puts("Waiting for client..."); fflush(stdout); r = microtcp_accept(&s, NULL, 0); }
    } else r = microtcp_connect(&s, (struct sockaddr *)&a, sizeof(a));
    if (r < 0) { perror("connect/accept"); microtcp_close(&s); return 1; }
    puts("Connection established.");
    while (1) {
        r = DEMO_SERVER ? recv_line(&s) : send_line(&s);
        if (r <= 0) break;
        r = DEMO_SERVER ? send_line(&s) : recv_line(&s);
        if (r <= 0) break;
    }
    if (r < 0) { perror("transfer"); microtcp_close(&s); return 1; }
    if (microtcp_shutdown(&s, SHUT_RDWR) < 0) { perror("shutdown"); return 1; }
    puts("Connection closed."); return 0;
}
