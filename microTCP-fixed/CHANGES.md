# Revision notes

- Consolidated duplicated client/server implementation into one shared source file.
- Replaced fragile transport internals with bounded go-back-N transfer, cumulative acknowledgements, receive-window updates, retransmissions, CRC-32 verification and FIN state handling. This is a substantial rewrite of the protocol internals, not only a compilation patch.
- Kept the original public API and packet header, with added per-socket close state and `microtcp_close()` for error cleanup.
- Repaired Make/CMake target paths, modernized Dockerfile, and corrected the accept call and interactive client/server turn order.
- Implemented the previously empty microTCP file-transfer and traffic-receiver examples.
- Added regression tests and removed duplicated source, generated executables, local Git metadata and the separate student report from the distribution. Original ZIP remains unchanged.

See `README.md` for remaining protocol limitations and publication considerations.
