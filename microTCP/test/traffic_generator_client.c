/*
 * microtcp, a lightweight implementation of TCP for teaching,
 * and academic purposes.
 *
 * Copyright (C) 2017  Manolis Surligas <surligas@gmail.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/* Companion to the original GPL-3.0-or-later traffic generator. */
#include "microtcp.h"
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <time.h>
static volatile sig_atomic_t running = 1;
static void stop(int sig) { (void)sig; running = 0; }
int main(int argc, char **argv) {
    if (argc != 3) { fprintf(stderr, "Usage: %s IP PORT\n", argv[0]); return 1; }
    char *end; long port = strtol(argv[2], &end, 10);
    struct sockaddr_in a = {0}; a.sin_family = AF_INET;
    if (*end || port < 1 || port > 65535 || inet_pton(AF_INET, argv[1], &a.sin_addr) != 1) return 1;
    a.sin_port = htons((uint16_t)port); signal(SIGINT, stop);
    microtcp_sock_t s = microtcp_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s.sd < 0 || microtcp_connect(&s, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("connect"); microtcp_close(&s); return 1; }
    unsigned char buf[2048]; unsigned long long total = 0; ssize_t n = 0;
    while (running) {
        n = microtcp_recv(&s, buf, sizeof(buf), MSG_DONTWAIT);
        if (n > 0) total += (unsigned long long)n;
        else if (!n) break;
        else if (errno == EAGAIN) { struct timespec delay = {0, 1000000}; nanosleep(&delay, NULL); }
        else { perror("recv"); microtcp_close(&s); return 1; }
    }
    printf("Received %llu bytes\n", total);
    if (microtcp_shutdown(&s, SHUT_RDWR) < 0) { perror("shutdown"); return 1; }
    return 0;
}
