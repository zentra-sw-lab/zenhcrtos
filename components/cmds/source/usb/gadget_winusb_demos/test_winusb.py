import argparse
import os
import random
import sys
from typing import Optional, Tuple

import usb.core
import usb.util
import usb.backend.libusb1


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser()
    p.add_argument("--vid", type=lambda s: int(s, 0), default=0xABCD)
    p.add_argument("--pid", type=lambda s: int(s, 0), default=0x1234)
    p.add_argument("--serial", type=str, default=None)
    p.add_argument("--bus", type=int, default=None)
    p.add_argument("--addr", type=int, default=None)
    p.add_argument("--list-only", action="store_true")
    p.add_argument("--timeout", type=int, default=5000)
    p.add_argument("--count", type=int, default=100)
    p.add_argument("--read-chunk", type=int, default=65536)
    p.add_argument(
        "--lengths",
        type=str,
        default=None,
        help="Comma-separated fixed test lengths, e.g. 512,1024,1536,4096,32768,2097152",
    )
    return p.parse_args()


def get_backend():
    return usb.backend.libusb1.get_backend()


def safe_get_string(dev: usb.core.Device, index: int) -> str:
    try:
        return usb.util.get_string(dev, index) or ""
    except Exception:
        return ""


def get_devices(backend) -> list[usb.core.Device]:
    devices = usb.core.find(find_all=True, backend=backend)
    if devices is None:
        return []
    return list(devices)


def describe_device(d: usb.core.Device) -> str:
    vid = getattr(d, "idVendor", None)
    pid = getattr(d, "idProduct", None)
    man = safe_get_string(d, getattr(d, "iManufacturer", 0))
    prod = safe_get_string(d, getattr(d, "iProduct", 0))
    ser = safe_get_string(d, getattr(d, "iSerialNumber", 0))
    addr = getattr(d, "address", None)
    bus = getattr(d, "bus", None)
    return (
        f"Device vid=0x{vid:04x} pid=0x{pid:04x} "
        f"bus={bus} addr={addr} manufacturer='{man}' "
        f"product='{prod}' serial='{ser}'"
    )


def list_devices(devices: list[usb.core.Device]) -> None:
    for d in devices:
        print(describe_device(d))


def match_device(d: usb.core.Device, args: argparse.Namespace) -> bool:
    if getattr(d, "idVendor", None) != args.vid:
        return False
    if getattr(d, "idProduct", None) != args.pid:
        return False
    if args.serial is not None:
        serial = safe_get_string(d, getattr(d, "iSerialNumber", 0))
        if serial != args.serial:
            return False
    if args.bus is not None and getattr(d, "bus", None) != args.bus:
        return False
    if args.addr is not None and getattr(d, "address", None) != args.addr:
        return False
    return True


def find_bulk_pair(dev: usb.core.Device) -> Optional[Tuple[int, int, int]]:
    cfg = dev.get_active_configuration()
    for intf in cfg:
        bnum = intf.bInterfaceNumber
        try:
            usb.util.claim_interface(dev, bnum)
        except Exception:
            pass
        in_ep = None
        out_ep = None
        for ep in intf:
            etype = usb.util.endpoint_type(ep.bmAttributes)
            if etype != usb.util.ENDPOINT_TYPE_BULK:
                continue
            direction = usb.util.endpoint_direction(ep.bEndpointAddress)
            if direction == usb.util.ENDPOINT_IN:
                in_ep = ep.bEndpointAddress
            elif direction == usb.util.ENDPOINT_OUT:
                out_ep = ep.bEndpointAddress
        if in_ep is not None and out_ep is not None:
            return bnum, out_ep, in_ep
    return None


def generate_lengths(count: int) -> list[int]:
    lo = 10
    hi = 2 * 1024 * 1024
    if count <= 0:
        return []
    if count == 1:
        base = [hi]
    else:
        base = [int(round(lo + (hi - lo) * i / (count - 1))) for i in range(count)]
    idx = list(range(count))
    random.shuffle(idx)
    snap_count = min(count, int(round(count * 0.65)))
    snap_idx = set(idx[:snap_count])
    lengths = []
    for i, l in enumerate(base):
        if i in snap_idx:
            snapped = max(512, min(hi, int(round(l / 512) * 512)))
            lengths.append(snapped)
        else:
            lengths.append(l)
    return lengths


def parse_fixed_lengths(lengths_arg: Optional[str]) -> list[int]:
    if not lengths_arg:
        return []

    values: list[int] = []
    for raw in lengths_arg.split(","):
        item = raw.strip()
        if not item:
            continue
        try:
            value = int(item, 0)
        except ValueError as exc:
            raise ValueError(f"invalid length value: {item}") from exc
        if value <= 0:
            raise ValueError(f"length must be greater than 0: {item}")
        values.append(value)

    if not values:
        raise ValueError("no valid lengths provided")
    return values


def main() -> int:
    args = parse_args()
    backend = get_backend()
    devices = get_devices(backend)
    print("Listing current USB devices:")
    list_devices(devices)
    if args.list_only:
        return 0

    candidates = [d for d in devices if match_device(d, args)]
    if not candidates:
        print(
            f"Target device not found for vid=0x{args.vid:04x} "
            f"pid=0x{args.pid:04x}"
        )
        return 1
    if len(candidates) > 1:
        print("Multiple matching devices found. Please add --serial or --bus/--addr:")
        for d in candidates:
            print(f"  {describe_device(d)}")
        return 1
    dev = candidates[0]

    try:
        dev.set_configuration()
    except Exception:
        pass
    pair = find_bulk_pair(dev)
    if pair is None:
        print("No bulk in/out endpoint pair found")
        return 2
    bnum, out_ep, in_ep = pair
    print(f"Using interface={bnum} out_ep=0x{out_ep:02x} in_ep=0x{in_ep:02x}")
    try:
        lengths = parse_fixed_lengths(args.lengths)
    except ValueError as e:
        print(f"Invalid --lengths: {e}")
        return 6

    if not lengths:
        lengths = generate_lengths(args.count)
    for idx, length in enumerate(lengths, 1):
        data = os.urandom(length)
        try:
            dev.write(out_ep, data, timeout=args.timeout)
        except Exception as e:
            print(f"Write failed at iter={idx} len={length}: {e}")
            return 3
        received = bytearray()
        remaining = length
        while remaining > 0:
            chunk = min(remaining, max(1, args.read_chunk))
            try:
                r = dev.read(in_ep, chunk, timeout=args.timeout)
            except Exception as e:
                print(f"Read failed at iter={idx} len={length}: {e}")
                return 4
            received.extend(bytes(r))
            remaining -= len(r)
        if received != data:
            print(f"Mismatch at iter={idx} len={length}")
            return 5
        print(f"{idx}/{len(lengths)} ok len={length}")
    usb.util.dispose_resources(dev)
    print(f"All {len(lengths)} iterations passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
