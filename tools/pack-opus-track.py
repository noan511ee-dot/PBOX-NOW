#!/usr/bin/env python3
"""Pack the Opus packets from an Ogg Opus file for PBOX-NOW's streaming loop reader."""
from __future__ import annotations
import argparse
import struct
from pathlib import Path

MAGIC = b"PBOXOP1\0"


def packets_from_ogg(data: bytes) -> tuple[list[bytes], int, int, int]:
    packets: list[bytes] = []
    pending = bytearray()
    offset = 0
    final_granule = 0
    channels = 0
    pre_skip = 0
    header_packets = 0
    while offset < len(data):
        if len(data) - offset < 27 or data[offset:offset + 4] != b"OggS":
            raise ValueError(f"invalid Ogg page at byte {offset}")
        if data[offset + 4] != 0:
            raise ValueError("unsupported Ogg bitstream version")
        segments = data[offset + 26]
        header_end = offset + 27 + segments
        if header_end > len(data):
            raise ValueError("truncated Ogg lacing table")
        lacing = data[offset + 27:header_end]
        body_end = header_end + sum(lacing)
        if body_end > len(data):
            raise ValueError("truncated Ogg page body")
        granule = struct.unpack_from("<Q", data, offset + 6)[0]
        if granule != 0xFFFFFFFFFFFFFFFF:
            final_granule = granule
        cursor = header_end
        for size in lacing:
            pending.extend(data[cursor:cursor + size])
            cursor += size
            if size < 255:
                packet = bytes(pending)
                pending.clear()
                if header_packets == 0:
                    if len(packet) < 19 or packet[:8] != b"OpusHead":
                        raise ValueError("missing OpusHead packet")
                    channels = packet[9]
                    pre_skip = struct.unpack_from("<H", packet, 10)[0]
                    header_packets += 1
                elif header_packets == 1:
                    if not packet.startswith(b"OpusTags"):
                        raise ValueError("missing OpusTags packet")
                    header_packets += 1
                else:
                    if not packet:
                        raise ValueError("empty Opus audio packet")
                    packets.append(packet)
        offset = body_end
    if pending or not packets or channels != 2 or final_granule <= pre_skip:
        raise ValueError("incomplete or unsupported stereo Opus track")
    valid_frames = final_granule - pre_skip
    return packets, pre_skip, valid_frames, channels


def pack(source: Path, destination: Path) -> None:
    packets, pre_skip, frames, channels = packets_from_ogg(source.read_bytes())
    with destination.open("wb") as out:
        out.write(MAGIC)
        out.write(struct.pack("<IIIII", 48000, channels, pre_skip, frames, len(packets)))
        for packet in packets:
            if len(packet) > 65535:
                raise ValueError("Opus packet exceeds format limit")
            out.write(struct.pack("<H", len(packet)))
            out.write(packet)
    print(f"{destination}: {len(packets)} packets, {frames} decoded frames ({frames / 48000:.3f}s), pre-skip {pre_skip}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    pack(args.input, args.output)
