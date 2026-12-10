"""Resolve a PCI domain:bus:device.function to a local bmsophon device ID."""
import argparse
import os
from pathlib import Path
import stat
import sys


def devices():
    for entry in sorted(Path("/sys/class/bm-sophon").glob("bm-sophon[0-9]*")):
        suffix = entry.name[len("bm-sophon"):]
        if not suffix.isdigit():
            continue
        node = Path("/dev") / entry.name
        try:
            pci = (entry / "device").resolve(strict=True)
            driver = (pci / "driver").resolve(strict=True)
            info = node.stat()
            dev = "{}:{}".format(os.major(info.st_rdev), os.minor(info.st_rdev))
            if (driver.name != "bmdrv" or not stat.S_ISCHR(info.st_mode)
                    or dev != (entry / "dev").read_text().strip()
                    or os.minor(info.st_rdev) != int(suffix)):
                raise ValueError("driver or character device mismatch")
            if not os.access(str(node), os.R_OK | os.W_OK):
                raise PermissionError("read/write permission required")
            yield int(suffix), str(node), dev, pci.name, driver.name
        except (OSError, ValueError) as exc:
            print("{}: {}".format(node, exc), file=sys.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bdf", help="full PCI address, e.g. 0001:11:00.0")
    args = parser.parse_args()
    rows = list(devices())
    if args.bdf is not None:
        ids = [row[0] for row in rows if row[3] == args.bdf.lower()]
        if len(ids) != 1:
            sys.exit("No unique accessible bmdrv device for " + args.bdf)
        print(ids[0])
    else:
        if not rows:
            sys.exit("No accessible bmdrv devices")
        print("ID NODE MAJOR:MINOR BDF DRIVER")
        for row in sorted(rows):
            print(*row)
