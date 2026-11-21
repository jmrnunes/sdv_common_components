# sdv_common_components

Components shared by the SDV QNX demonstrator that do not depend on a particular operating system or hypervisor.

| Folder | What | Where it is described |
|---|---|---|
| `link/` | The frame every message carries (header, CRC-16, COBS framing, stream decoder), with its native self test: `link/build_selftest.sh` | [docs/architecture/link_frame.md](https://github.com/jmrnunes/sdv_qnx_demonstrator/blob/main/docs/architecture/link_frame.md) |
