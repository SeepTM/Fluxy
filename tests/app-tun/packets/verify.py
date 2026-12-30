"""Verify raw IP PCAPs independently of the rule engine and Go generator."""
from collections import Counter
from pathlib import Path
import argparse
import struct


def packets(file):
    with file.open("rb") as f:
        assert struct.unpack("<IHHIIII", f.read(24)) == (0xA1B2C3D4, 2, 4, 0, 0, 65535, 101)
        while record := f.read(16):
            _, _, size, original = struct.unpack("<IIII", record)
            ip = f.read(size)
            assert len(ip) == original == size
            version = ip[0] >> 4
            if version == 4:
                assert int.from_bytes(ip[2:4], "big") == size
                proto, segment = ip[9], ip[(ip[0] & 15) * 4:]
            else:
                assert version == 6 and int.from_bytes(ip[4:6], "big") + 40 == size
                proto, segment = ip[6], ip[40:]
            assert proto in (6, 17)
            port = int.from_bytes(segment[2:4], "big")
            data = segment[(segment[12] >> 4) * 4:] if proto == 6 else segment[8:]
            if not data:
                continue
            if port == 53:
                if proto == 6:
                    assert int.from_bytes(data[:2], "big") == len(data) - 2
                    data = data[2:]
                assert data[4:6] == b"\x00\x01"
                n = data[12]
                name = data[13:13+n].decode("ascii")
                assert data[13+n:] == b"\x04test\0" + struct.pack("!HH", 1 if version == 4 else 28, 1)
            else:
                assert port == 443 and data.endswith(b".test")
                name = data[:-5].decode("ascii")
            yield version, proto, port, name


def verify(folder, before):
    actual = Counter((link, *packet) for link in ("direct", "proxy")
                     for packet in packets(folder / (link + ".pcap")))
    expected = Counter()
    for version in (4, 6):
        for proto in (6, 17):
            for port in (53, 443):
                for owner in ("selected", "shared", "discord", "outage"):
                    if owner == "outage" and proto != 17:
                        continue
                    protected = owner in ("selected", "outage") or (
                        owner == "shared" and port == 53 and not before)
                    expected["proxy" if protected else "direct", version, proto, port, owner] += 1
    assert actual == expected, (actual - expected, expected - actual)
    print("Verified", sum(actual.values()), "payloads")
    for link in ("direct", "proxy"):
        print(link, dict(Counter((owner, port) for path, _, _, port, owner in actual.elements()
                                 if path == link)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("--before", action="store_true", help="expect the R7 shared DNS issue")
    args = parser.parse_args()
    verify(args.folder, args.before)
