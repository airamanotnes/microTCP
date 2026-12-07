# microTCP — Reliable transport over UDP

An academic implementation of a lightweight TCP-inspired transport protocol in C, developed for CS-335 (Computer Networks), University of Crete. This revised edition builds on the original team submission and consolidates the client and server into a shared library. It is an educational project, not a production TCP stack.

## Features

- IPv4 UDP sockets, three-way SYN/SYN-ACK/ACK connection establishment and retry handling.
- Byte sequence numbers, cumulative acknowledgements, segmented data and ordered delivery.
- Go-back-N retransmission on timeout or three duplicate ACKs, with simplified slow start, additive increase and congestion-window reduction.
- Receive buffer and advertised flow-control window, including zero-window probes.
- CRC-32 verification of the full header and payload; datagram length and peer-address validation.
- Two-sided FIN/ACK shutdown and a short linger period for retransmitted FINs.
- Interactive chat, file-transfer utility, and traffic-generator examples.
- Automated loopback and deterministic packet-fault tests.

## Build and test

Linux or WSL (Ubuntu/Debian):

```sh
sudo apt update
sudo apt install build-essential cmake python3
make
make test
```

Alternatively:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Python 3 is required for the packet-fault tests; the C loopback tests can run without it. No database or web server is required.

### Interactive demo

Open two terminals in the project root. Start the server first:

```sh
./build/test/test_microtcp_server
```

Then start the client:

```sh
./build/test/test_microtcp_client
```

The client sends the first message; the server replies. Type `exit` in either terminal on its turn to close the connection. Optional arguments are `PORT IP` (default: `8080 127.0.0.1`).

### File transfer

In the server terminal:

```sh
./build/test/bandwidth_test -s -m -p 8081 -f received.bin
```

In the client terminal (use an existing file):

```sh
./build/test/bandwidth_test -m -p 8081 -a 127.0.0.1 -f source.bin
```

Verify the received bytes with `cmp source.bin received.bin`. The `-m` option selects microTCP; omit it to use the ordinary TCP baseline.

### Docker (optional)

```sh
docker build -t microtcp .
docker run --rm microtcp
```

This runs the automated tests inside one container. The Docker configuration is provided but was not executed in the revision environment.

## Layout

```text
lib/microtcp.c         Shared transport implementation
lib/microtcp.h         Public API and original 32-byte packet header
lib/utils/             Original CRC-32 and logging helpers
test/chat_demo.c       Interactive client/server (same source, two targets)
test/bandwidth_test.c  File-transfer example and TCP baseline
test/traffic_generator* Traffic generator and receiver
test/protocol_test.c   Bidirectional transfer and close tests
test/window_test.c     Slow-reader/flow-control test
test/fault_test.py     UDP proxy injecting controlled packet faults
```

## Protocol scope and limitations

- This is a revised implementation, not a drop-in wire-compatible replacement for the submitted version: all header fields now use network byte order, CRC-32 is enforced, and the zero-window probe uses an additional control bit (0x0010). The public function signatures and original header layout are retained.
- It uses bounded batches and cumulative ACKs (go-back-N), not a full RFC TCP implementation. Out-of-order packets are discarded and retransmitted; there is no selective ACK, adaptive RTO, full Reno fast recovery or TCP interoperability.
- IPv4 only; one peer per socket; no background I/O or thread-safe shared socket access. A peer must call receive/send/shutdown to process packets. Applications should not have both endpoints issue large blocking sends simultaneously without reading. `microtcp_send` may return a short count on timeout/error; abort the connection with `microtcp_close` if delivery state is uncertain.
- `microtcp_accept` and blocking `microtcp_recv` wait for input; connection setup, send retries and FIN exchange use bounded retry counts. Full two-way shutdown is supported, not independent half-close semantics. The CRC detects accidental corruption, not malicious tampering.
- Tests are local, controlled scenarios; they do not prove correctness under all network conditions or compliance with the original course specification. No official grading tests were available.

## Credits and license

Original microTCP teaching framework: Manolis Surligas and upstream contributors (2015–2017); original Docker template also credited Antonios Chariton. Original CS-335 implementation: the two student collaborators who authored the submitted project. This archive is a subsequently revised version, not the original submission. Preserve the actual team attribution when publishing; confirm permission from both collaborators and applicable course rules before making it public.

The original GPL-3.0-or-later notices and `COPYING` are retained. The revisions are distributed under the same license. No original Git history, student-ID-bearing report, editor metadata or prebuilt executables are included in this archive.

## Contributors

- Maria Sentona
- Katerina Karintzi

Originally developed as a team project for CS-335 (Computer Networks), University of Crete.
