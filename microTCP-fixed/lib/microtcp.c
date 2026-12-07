/*
 * microtcp, a lightweight implementation of TCP for teaching,
 * and academic purposes.
 *
 * Copyright (C) 2015-2017  Manolis Surligas <surligas@gmail.com>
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


#include "microtcp.h"
#include "utils/crc32.h"
#include <arpa/inet.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Shared implementation for both endpoints. All wire fields use network byte order. */
#define FIN 0x0001u
#define SYN 0x0002u
#define RST 0x0004u
#define ACK 0x0008u
#define PROBE 0x0010u /* educational extension: request a fresh window advertisement */
#define RTO_MS (MICROTCP_ACK_TIMEOUT_US / 1000)
#define RETRIES 12
#define MAX_PACKET (sizeof(microtcp_header_t) + MICROTCP_MSS)
_Static_assert(sizeof(microtcp_header_t) == 32, "unexpected wire header size");

typedef struct {
    uint32_t seq, ack;
    uint16_t flags, window;
    size_t len;
    uint8_t data[MICROTCP_MSS];
} packet_t;

static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static uint32_t next_seq(void) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return (uint32_t)t.tv_nsec ^ (uint32_t)t.tv_sec ^ ((uint32_t)getpid() << 16);
}
static size_t min_size(size_t a, size_t b) { return a < b ? a : b; }
static int fail(int error) { errno = error; return -1; }
static int same_peer(const struct sockaddr_in *a, const struct sockaddr_in *b) {
    return a->sin_family == b->sin_family && a->sin_port == b->sin_port &&
           a->sin_addr.s_addr == b->sin_addr.s_addr;
}
static void set_peer(microtcp_sock_t *s, const struct sockaddr_in *a) {
    s->remote_addr = *a; s->remote_addr_len = sizeof(*a);
    s->ip_address = a->sin_addr.s_addr; s->port = ntohs(a->sin_port);
}
static int emit(microtcp_sock_t *s, uint16_t flags, uint32_t seq, uint32_t ack,
                const uint8_t *data, size_t len) {
    uint8_t wire[MAX_PACKET];
    microtcp_header_t h = {0};
    h.seq_number = htonl(seq); h.ack_number = htonl(ack);
    h.control = htons(flags); h.window = htons((uint16_t)(MICROTCP_RECVBUF_LEN - s->buf_fill_level));
    h.data_len = htonl((uint32_t)len);
    memcpy(wire, &h, sizeof(h));
    if (len) memcpy(wire + sizeof(h), data, len);
    h.checksum = htonl(crc32(wire, sizeof(h) + len));
    memcpy(wire, &h, sizeof(h));
    ssize_t n;
    do { n = sendto(s->sd, wire, sizeof(h) + len, 0,
                    (const struct sockaddr *)&s->remote_addr, s->remote_addr_len); }
    while (n < 0 && errno == EINTR);
    if (n < 0) return -1;
    if ((size_t)n != sizeof(h) + len) return fail(EIO);
    s->packets_send++; s->bytes_send += (size_t)n;
    return 0;
}
static int ack_peer(microtcp_sock_t *s) {
    return emit(s, ACK, (uint32_t)s->seq_number, (uint32_t)s->ack_number, NULL, 0);
}
/* 1 = valid packet, 0 = timeout, -1 = system error. Invalid datagrams are discarded. */
static int receive_packet(microtcp_sock_t *s, packet_t *p, struct sockaddr_in *from,
                          int64_t deadline, int filter_peer) {
    for (;;) {
        int timeout = -1;
        if (deadline >= 0) {
            int64_t left = deadline - now_ms();
            if (left <= 0) return 0;
            timeout = left > INT_MAX ? INT_MAX : (int)left;
        }
        struct pollfd fd = { .fd = s->sd, .events = POLLIN };
        int ready = poll(&fd, 1, timeout);
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0) return ready;
        uint8_t wire[MAX_PACKET + 1];
        struct sockaddr_in a = {0}; socklen_t alen = sizeof(a);
        ssize_t n = recvfrom(s->sd, wire, sizeof(wire), MSG_DONTWAIT, (struct sockaddr *)&a, &alen);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (n < 0) return -1;
        if (filter_peer && !same_peer(&a, &s->remote_addr)) continue;
        if (alen != sizeof(a) || a.sin_family != AF_INET || (size_t)n < sizeof(microtcp_header_t) || (size_t)n > MAX_PACKET) continue;
        microtcp_header_t h; memcpy(&h, wire, sizeof(h));
        size_t len = ntohl(h.data_len); uint32_t checksum = ntohl(h.checksum);
        uint16_t flags = ntohs(h.control);
        if (len > MICROTCP_MSS || (size_t)n != sizeof(h) + len) continue;
        if (flags != SYN && flags != (SYN|ACK) && flags != ACK && flags != (FIN|ACK) && flags != (PROBE|ACK) && flags != RST) continue;
        if (len && flags != ACK) continue;
        h.checksum = 0; memcpy(wire, &h, sizeof(h));
        if (crc32(wire, (size_t)n) != checksum) continue;
        p->seq = ntohl(h.seq_number); p->ack = ntohl(h.ack_number);
        p->flags = flags; p->window = ntohs(h.window); p->len = len;
        if (len) memcpy(p->data, wire + sizeof(h), len);
        if (from) *from = a;
        s->packets_received++; s->bytes_received += (size_t)n;
        return 1;
    }
}

microtcp_sock_t microtcp_socket(int domain, int type, int protocol) {
    microtcp_sock_t s = {0}; s.sd = -1; s.state = INVALID;
    if (domain != AF_INET || (type != 0 && type != SOCK_DGRAM) || (protocol != 0 && protocol != IPPROTO_UDP)) {
        errno = EPROTONOSUPPORT; return s;
    }
    s.sd = socket(domain, SOCK_DGRAM, IPPROTO_UDP);
    if (s.sd < 0) return s;
    s.recvbuf = malloc(MICROTCP_RECVBUF_LEN);
    if (!s.recvbuf) { int error = errno; close(s.sd); s.sd = -1; errno = error; return s; }
    s.state = LISTEN; s.init_win_size = s.curr_win_size = MICROTCP_WIN_SIZE;
    s.cwnd = MICROTCP_INIT_CWND; s.ssthresh = MICROTCP_INIT_SSTHRESH;
    s.seq_number = next_seq();
    return s;
}
void microtcp_close(microtcp_sock_t *s) {
    if (!s) return;
    if (s->sd >= 0) close(s->sd);
    free(s->recvbuf); s->recvbuf = NULL; s->sd = -1;
    s->buf_fill_level = 0; s->state = CLOSED;
}
int microtcp_bind(microtcp_sock_t *s, const struct sockaddr *address, socklen_t len) {
    if (!s || s->sd < 0 || !address || len < sizeof(struct sockaddr_in) || address->sa_family != AF_INET) return fail(EINVAL);
    return bind(s->sd, address, len);
}
int microtcp_connect(microtcp_sock_t *s, const struct sockaddr *address, socklen_t len) {
    if (!s || s->sd < 0 || s->state != LISTEN || !address || len < sizeof(struct sockaddr_in) || address->sa_family != AF_INET) return fail(EINVAL);
    struct sockaddr_in a; memcpy(&a, address, sizeof(a)); set_peer(s, &a);
    uint32_t initial = (uint32_t)s->seq_number;
    for (int attempt = 0; attempt < RETRIES; ++attempt) {
        if (emit(s, SYN, initial, 0, NULL, 0) < 0) return -1;
        int64_t deadline = now_ms() + RTO_MS; packet_t p; int r;
        while ((r = receive_packet(s, &p, NULL, deadline, 1)) > 0) {
            if (p.flags != (SYN|ACK) || p.ack != initial + 1) continue;
            s->seq_number = initial + 1; s->ack_number = p.seq + 1;
            s->init_win_size = s->curr_win_size = p.window;
            if (ack_peer(s) < 0) return -1;
            s->state = ESTABLISHED; return 0;
        }
        if (r < 0) return -1;
    }
    return fail(ETIMEDOUT);
}
int microtcp_accept(microtcp_sock_t *s, struct sockaddr *address, socklen_t len) {
    if (!s || s->sd < 0 || s->state != LISTEN || (address && len < sizeof(struct sockaddr_in))) return fail(EINVAL);
    packet_t p; struct sockaddr_in a; int r;
    do { r = receive_packet(s, &p, &a, -1, 0); if (r < 0) return -1; } while (p.flags != SYN);
    set_peer(s, &a);
    uint32_t initial = (uint32_t)s->seq_number;
    s->ack_number = p.seq + 1; s->init_win_size = s->curr_win_size = p.window;
    for (int attempt = 0; attempt < RETRIES; ++attempt) {
        if (emit(s, SYN|ACK, initial, (uint32_t)s->ack_number, NULL, 0) < 0) return -1;
        int64_t deadline = now_ms() + RTO_MS;
        while ((r = receive_packet(s, &p, NULL, deadline, 1)) > 0) {
            if (!(p.flags & ACK) || p.ack != initial + 1 || p.seq != (uint32_t)s->ack_number) continue;
            s->seq_number = initial + 1; s->curr_win_size = p.window; s->state = ESTABLISHED;
            if (address) memcpy(address, &a, sizeof(a));
            /* Data or FIN can serve as the third handshake packet if the ACK was lost. */
            if (p.len) { memcpy(s->recvbuf, p.data, p.len); s->buf_fill_level = p.len; s->ack_number = p.seq + (uint32_t)p.len; }
            if (p.flags == (FIN|ACK)) { s->peer_fin = 1; s->ack_number = p.seq + 1; s->state = CLOSING_BY_PEER; }
            if ((p.len || p.flags == (FIN|ACK) || p.flags == (PROBE|ACK)) && ack_peer(s) < 0) return -1;
            return 0;
        }
        if (r < 0) return -1;
    }
    return fail(ETIMEDOUT);
}
/* Process incoming data while waiting for ACKs as well as during recv().
 * Out-of-order packets are discarded and the cumulative ACK is repeated (go-back-N). */
static int process(microtcp_sock_t *s, const packet_t *p) {
    if (p->flags == RST) return fail(ECONNRESET);
    if (p->flags == (SYN|ACK)) return ack_peer(s); /* lost third handshake packet */
    if (!(p->flags & ACK)) return 0;
    s->curr_win_size = p->window;
    if (p->flags == (PROBE|ACK)) return ack_peer(s);
    if (p->len) {
        if (!s->peer_fin && p->seq == (uint32_t)s->ack_number && p->len <= MICROTCP_RECVBUF_LEN - s->buf_fill_level) {
            memcpy(s->recvbuf + s->buf_fill_level, p->data, p->len);
            s->buf_fill_level += p->len; s->ack_number = p->seq + (uint32_t)p->len;
        }
        return ack_peer(s);
    }
    if (p->flags == (FIN|ACK)) {
        if (!s->peer_fin && p->seq == (uint32_t)s->ack_number) {
            s->peer_fin = 1; s->ack_number = p->seq + 1;
            if (!s->local_fin) s->state = CLOSING_BY_PEER;
        }
        return ack_peer(s);
    }
    return 0;
}
static void congestion_loss(microtcp_sock_t *s, int fast) {
    s->ssthresh = s->cwnd / 2;
    if (s->ssthresh < 2 * MICROTCP_MSS) s->ssthresh = 2 * MICROTCP_MSS;
    s->cwnd = fast ? s->ssthresh : MICROTCP_MSS;
}
static void congestion_ack(microtcp_sock_t *s, size_t bytes) {
    size_t increase = s->cwnd < s->ssthresh ? bytes : (MICROTCP_MSS * bytes) / s->cwnd;
    s->cwnd = min_size(MICROTCP_WIN_SIZE, s->cwnd + (increase ? increase : 1));
}
ssize_t microtcp_send(microtcp_sock_t *s, const void *buffer, size_t length, int flags) {
    if (!s || s->sd < 0 || (s->state != ESTABLISHED && s->state != CLOSING_BY_PEER) || s->local_fin) return fail(ENOTCONN);
    if (flags || (!buffer && length) || length > (size_t)SSIZE_MAX) return fail(EINVAL);
    const uint8_t *data = buffer; size_t done = 0, highwater = 0; int retries = 0;
    while (done < length) {
        if (!s->curr_win_size) {
            if (++retries > RETRIES) { errno = ETIMEDOUT; return done ? (ssize_t)done : -1; }
            if (emit(s, PROBE|ACK, (uint32_t)s->seq_number, (uint32_t)s->ack_number, NULL, 0) < 0) return done ? (ssize_t)done : -1;
            int64_t deadline = now_ms() + RTO_MS; packet_t p; int r;
            while ((r = receive_packet(s, &p, NULL, deadline, 1)) > 0) {
                if (process(s, &p) < 0) return done ? (ssize_t)done : -1;
                if ((p.flags & ACK) && !(p.flags & SYN)) {
                    uint32_t advance = p.ack - (uint32_t)s->seq_number;
                    if (advance && advance <= highwater - done) {
                        done += advance; s->seq_number = p.ack;
                        congestion_ack(s, advance); retries = 0;
                    }
                }
                if (s->curr_win_size || done == length) { retries = 0; break; }
            }
            if (r < 0) return done ? (ssize_t)done : -1;
            continue;
        }
        size_t batch = min_size(length - done, min_size(s->cwnd, s->curr_win_size));
        uint32_t base = (uint32_t)s->seq_number;
        if (done + batch > highwater) highwater = done + batch;
        for (size_t offset = 0; offset < batch;) {
            size_t n = min_size(MICROTCP_MSS, batch - offset);
            if (emit(s, ACK, base + (uint32_t)offset, (uint32_t)s->ack_number, data + done + offset, n) < 0) return done ? (ssize_t)done : -1;
            offset += n;
        }
        /* seq_number is advanced only for cumulatively acknowledged bytes. */
        size_t acked = 0; unsigned duplicates = 0; int fast = 0;
        int64_t deadline = now_ms() + RTO_MS; packet_t p; int r = 0;
        while (acked < batch && (r = receive_packet(s, &p, NULL, deadline, 1)) > 0) {
            if (process(s, &p) < 0) return done + acked ? (ssize_t)(done + acked) : -1;
            if (!(p.flags & ACK) || (p.flags & SYN)) continue;
            uint32_t advance = p.ack - base;
            if (advance > highwater - done) continue;
            if (advance > acked) {
                congestion_ack(s, advance - acked); acked = advance;
                s->seq_number = base + (uint32_t)acked; duplicates = 0;
                deadline = now_ms() + RTO_MS;
            } else if (advance == acked && p.flags == ACK && !p.len && ++duplicates >= 3) { fast = 1; break; }
        }
        done += acked;
        if (r < 0) return done ? (ssize_t)done : -1;
        if (acked >= batch) { retries = 0; continue; }
        if (acked) retries = 0;
        if (++retries > RETRIES) { errno = ETIMEDOUT; return done ? (ssize_t)done : -1; }
        /* Resend from the first unacknowledged byte on the next iteration. */
        s->packets_lost += (batch - acked + MICROTCP_MSS - 1) / MICROTCP_MSS;
        s->bytes_lost += batch - acked; congestion_loss(s, fast);
    }
    return (ssize_t)done;
}
ssize_t microtcp_recv(microtcp_sock_t *s, void *buffer, size_t length, int flags) {
    if (!s || s->sd < 0 || (s->state != ESTABLISHED && s->state != CLOSING_BY_PEER && s->state != CLOSING_BY_HOST)) return fail(ENOTCONN);
    if ((flags & ~MSG_DONTWAIT) || (!buffer && length)) return fail(EINVAL);
    if (!length) return 0;
    while (!s->buf_fill_level && !s->peer_fin) {
        packet_t p; int r = receive_packet(s, &p, NULL, flags & MSG_DONTWAIT ? now_ms() + 1 : -1, 1);
        if (r < 0) return -1;
        if (!r) return fail(EAGAIN);
        if (process(s, &p) < 0) return -1;
    }
    if (!s->buf_fill_level) return 0;
    size_t n = min_size(length, s->buf_fill_level);
    memcpy(buffer, s->recvbuf, n); s->buf_fill_level -= n;
    memmove(s->recvbuf, s->recvbuf + n, s->buf_fill_level);
    /* Advertise newly freed capacity; duplicate ACKs are harmless. */
    if (ack_peer(s) < 0) return -1;
    return (ssize_t)n;
}
int microtcp_shutdown(microtcp_sock_t *s, int how) {
    (void)how; /* The original project uses a full, two-way close. */
    if (!s || s->sd < 0 || (s->state != ESTABLISHED && s->state != CLOSING_BY_PEER)) return fail(ENOTCONN);
    uint32_t fin_seq = (uint32_t)s->seq_number;
    s->local_fin = 1; s->state = CLOSING_BY_HOST;
    int fin_acked = 0, error = ETIMEDOUT;
    for (int attempt = 0; attempt < RETRIES && !(fin_acked && s->peer_fin); ++attempt) {
        if (!fin_acked && emit(s, FIN|ACK, fin_seq, (uint32_t)s->ack_number, NULL, 0) < 0) { error = errno; goto failed; }
        int64_t deadline = now_ms() + RTO_MS; packet_t p; int r = 0;
        while (!(fin_acked && s->peer_fin) && (r = receive_packet(s, &p, NULL, deadline, 1)) > 0) {
            if (process(s, &p) < 0) { error = errno; goto failed; }
            if ((p.flags & ACK) && p.ack == fin_seq + 1) { fin_acked = 1; s->seq_number = fin_seq + 1; }
        }
        if (r < 0) { error = errno; goto failed; }
    }
    if (!(fin_acked && s->peer_fin)) goto failed;
    /* Brief TIME-WAIT: answer duplicate FINs if our final ACK was lost. */
    { int64_t deadline = now_ms() + 3 * RTO_MS; packet_t p; int r;
      while ((r = receive_packet(s, &p, NULL, deadline, 1)) > 0) {
          if (p.flags == (FIN|ACK)) { if (ack_peer(s) < 0) break; deadline = now_ms() + 3 * RTO_MS; }
      }
    }
    microtcp_close(s); return 0;
failed:
    microtcp_close(s); return fail(error);
}
