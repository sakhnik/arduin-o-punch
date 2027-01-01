#!/usr/bin/env python3
"""Flash a firmware zip to every nearby (or the closest) device whose BLE name
starts with "AOP ", using recrof/nrf_dfu_py. Put this file next to dfu_cli.py.

  python dfu_any.py                          # .pio/build/promicro/firmware.zip, closest AOP
  python dfu_any.py firmware.zip             # explicit package
  python dfu_any.py --all                    # every AOP found, one by one
  python dfu_any.py --prn 4                  # unknown options go to dfu_cli.py
"""
import argparse
import asyncio
import subprocess
import sys
from pathlib import Path

from bleak import BleakScanner

CLI = (Path(__file__).parent / "../external/nrf_dfu/dfu_cli.py").resolve()
DEFAULT_FW = Path(".pio/build/promicro/firmware.zip")  # relative to the current directory


async def find_targets(prefix, timeout, adapter):
    scanner = BleakScanner(adapter=adapter) if adapter else BleakScanner()
    found = await scanner.discover(timeout=timeout, return_adv=True)
    targets = []
    for dev, adv in found.values():
        name = adv.local_name or dev.name or ""
        if name.startswith(prefix):
            targets.append((adv.rssi, name, dev.address))
    targets.sort(reverse=True)  # strongest signal first
    return targets


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 epilog=f"Firmware package: any *.zip argument, default {DEFAULT_FW}",
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--all", action="store_true", help="update every device found")
    ap.add_argument("--prefix", default="AOP ", help='name prefix (default "AOP ")')
    ap.add_argument("--timeout", type=float, default=8.0, help="scan seconds")
    ap.add_argument("--adapter", default=None, help="Linux adapter, e.g. hci0")

    # The package is any *.zip argument. Taking it out first stops argparse from
    # mistaking the value of a pass-through option (e.g. "--prn 4") for the file.
    argv = sys.argv[1:]
    zips = [a for a in argv if a.lower().endswith(".zip")]
    if zips:
        argv.remove(zips[0])
    args, extra = ap.parse_known_args(argv)
    args.file = zips[0] if zips else str(DEFAULT_FW)

    if not Path(args.file).is_file():
        sys.exit(f"Firmware package not found: {Path(args.file).resolve()}")

    targets = asyncio.run(find_targets(args.prefix, args.timeout, args.adapter))
    if not targets:
        sys.exit(f'No devices named "{args.prefix}*" found. Is Bluetooth switched on '
                 "and the device not connected to something else?")

    print("Found:")
    for rssi, name, addr in targets:
        print(f"  {name:<10} {addr}  {rssi} dBm")

    if not args.all:
        targets = targets[:1]

    failed = 0
    for rssi, name, addr in targets:
        print(f"\n=== Updating {name} ({addr}) ===")
        cmd = [sys.executable, str(CLI), args.file, addr, *extra]
        if args.adapter:
            cmd += ["--adapter", args.adapter]
        if subprocess.call(cmd) != 0:
            failed += 1
            print(f"!!! {name} failed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
