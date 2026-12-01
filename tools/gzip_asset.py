#!/usr/bin/env python3
"""Compress one web asset for embedding in the firmware.

The output is deterministic (no file name, mtime 0) so identical sources
produce identical firmware images.
"""
import gzip
import sys


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: gzip_asset.py <src> <dst.gz>", file=sys.stderr)
        return 2
    src, dst = sys.argv[1], sys.argv[2]
    with open(src, "rb") as f:
        data = f.read()
    with open(dst, "wb") as raw:
        with gzip.GzipFile(filename="", mode="wb", fileobj=raw, compresslevel=9, mtime=0) as gz:
            gz.write(data)
    return 0


if __name__ == "__main__":
    sys.exit(main())
