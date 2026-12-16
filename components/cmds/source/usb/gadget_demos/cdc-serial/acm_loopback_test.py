#!/usr/bin/env python3
"""CDC ACM loopback test tool -- run on the Windows PC side.

Target device: a single-function CDC ACM USB gadget created by the HcRTOS
Composite Manager (VID:PID 0xABCD:0x0007, started on the board with
``g_cdc_serial -p 0``). The board echoes every byte received on /dev/ttyGS0
back verbatim as a raw, unframed binary byte stream: no packet headers, no
terminators, no text encoding. Windows enumerates the device as a COM port
through the inbox ``usbser.sys`` driver.

This tool sends deterministic binary payloads over the COM port and verifies
the accumulated echo byte-for-byte. It never assumes that a single write()
or read() moves a whole payload, and it never uses readline() or text
comparison.

Usage:
    python acm_loopback_test.py --port COM7
    python acm_loopback_test.py --port COM7 --rounds 5 --io-timeout 8.0
    python acm_loopback_test.py --list
    python acm_loopback_test.py --port loop://      (local self-test, no HW)

Dependency:
    Python 3.6+ with pyserial:
        py -m pip install --upgrade pyserial

Serial settings are fixed by the test contract:
    115200 baud, 8 data bits, no parity, 1 stop bit (8N1),
    no hardware or software flow control.

I/O timeout policy:
    TX always writes at most 4096 bytes per call and RX requests at most
    4096 bytes per read.  Every write, empty read, and flush has the same
    fixed --io-timeout (default 8.0 s); a timeout means that operation made
    no progress and the case fails immediately.  The timeout does not grow
    with payload length, so a 10 MiB stress case cannot hide a stalled link
    behind an excessively long overall deadline.  Windows/pyserial has no
    timed flush (win32 flush polls out_waiting forever), so flush runs in a
    helper thread and is awaited for exactly --io-timeout seconds.

Payload generation (deterministic, reproducible, always contains 0x00):
    payload[i] = (i * 73 + length + round_index * 29) & 0xff
    payload[0] = 0x00
    round_index is 0-based; consecutive rounds use different payloads.

Failure classification:
    - open/config error          port missing, busy, driver problem -> exit 2
    - write timeout / short write
    - flush timeout              TX did not drain within the fixed timeout
    - read timeout               a read made no progress within the timeout
    - extra data                 bytes beyond the expected length
    - mismatch                   first error offset + hex snippets
    - fatal COM I/O error        port vanished/re-enumerated mid-run ->
                                 remaining cases aborted -> exit 2
    Anything else is an unexpected internal error: it propagates to the
    top-level handler (traceback) -> exit 3.

Exit codes:
    0    all rounds and all lengths passed
    1    at least one loopback case failed (write/flush/read timeout, short
         write/read, extra data or content mismatch)
    2    argument, dependency, COM enumeration, open or serial configuration
         failure; the test was not fully executed (including a fatal COM
         port error that aborted the remaining cases)
    3    user interrupt (Ctrl+C) or unexpected internal error
"""

import argparse
import queue
import sys
import threading
import time
import traceback

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.stderr.write(
        "ERROR: pyserial is not installed.\n"
        "Install it with:  py -m pip install --upgrade pyserial\n")
    sys.exit(2)

# Fixed serial contract (do not rely on driver/terminal defaults).
BAUDRATE = 115200
BYTESIZE = serial.EIGHTBITS
PARITY = serial.PARITY_NONE
STOPBITS = serial.STOPBITS_ONE
XONXOFF = False
RTSCTS = False
DSRDTR = False

TARGET_VID = 0xABCD
TARGET_PID = 0x0007

# Exact per-round pressure matrix: 4/32/64-byte alignment edges, historical
# 1024-byte receive-stall edge, 4 KiB I/O edges, and sustained transfers up
# to 10 MiB.  Each important power-of-two boundary uses -1/aligned/+1 bytes.
LENGTH_MATRIX = (
    1, 2, 3, 4, 5, 7, 8, 15, 16, 31, 32, 33, 63, 64, 65,
    127, 128, 129, 255, 256, 257, 511, 512, 513, 1023, 1024,
    1025, 2047, 2048, 2049, 4095, 4096, 4097, 8191, 8192,
    8193, 16383, 16384, 16385, 65535, 65536, 65537, 262143,
    262144, 262145, 1048575, 1048576, 1048577, 5 * 1024 * 1024,
    10 * 1024 * 1024,
)

DEFAULT_ROUNDS = 10
DEFAULT_IO_TIMEOUT = 8.0   # fixed no-progress timeout, seconds
GUARD_INTERVAL = 0.1       # wait after expected length to catch extra bytes
READ_CHUNK = 4096          # max bytes requested per read() call
WRITE_CHUNK = 4096         # max bytes supplied to one write() call
REGRESSION_PAYLOAD_SIZE = 64 * 1024
EXTRA_DATA_CAP = 1024 * 1024
SNIPPET_SPAN = 16          # hex context bytes shown around a mismatch

EXIT_PASS = 0
EXIT_CASE_FAIL = 1
EXIT_ENV_FAIL = 2
EXIT_INTERRUPT = 3


def make_payload(length, round_index):
    """Deterministic binary payload for one case; index 0 is always 0x00."""
    payload = bytearray(
        (i * 73 + length + round_index * 29) & 0xFF for i in range(length))
    payload[0] = 0x00
    return bytes(payload)


def hex_bytes(data):
    return " ".join("%02x" % b for b in data)


def snippet(data, center, span=SNIPPET_SPAN):
    lo = max(0, center - span)
    hi = min(len(data), center + span + 1)
    return hex_bytes(data[lo:hi])


def first_mismatch(expected, actual):
    for i in range(len(expected)):
        if expected[i] != actual[i]:
            return i
    return None


def enumerate_ports():
    try:
        return list(list_ports.comports())
    except Exception:
        return []


def port_present(name):
    name = name.lower()
    for p in enumerate_ports():
        if p.device and p.device.lower() == name:
            return True
    return False


def print_port_list():
    ports = enumerate_ports()
    if not ports:
        print("No serial ports found. Check the USB cable, run 'g_cdc_serial -p 0' "
              "on the board, then re-plug the USB cable.")
        return
    for p in ports:
        line = "%-12s %s" % (p.device, p.description)
        if p.vid is not None and p.pid is not None:
            line += "  VID:PID=%04X:%04X" % (p.vid, p.pid)
            if p.vid == TARGET_VID and p.pid == TARGET_PID:
                line += "   <-- target gadget"
        print(line)


PORT_KWARGS = dict(
    baudrate=BAUDRATE,
    bytesize=BYTESIZE,
    parity=PARITY,
    stopbits=STOPBITS,
    xonxoff=XONXOFF,
    rtscts=RTSCTS,
    dsrdtr=DSRDTR,
    timeout=DEFAULT_IO_TIMEOUT,
    write_timeout=DEFAULT_IO_TIMEOUT)


def open_port(name):
    try:
        if name.lower().startswith("loop://"):
            # Local self-test only: loop:// simulates the peer with a small
            # (4096-byte) bounded buffer and nothing drains it while we are
            # still writing, so enlarge it to cover the 65536-byte case.
            ser = serial.serial_for_url(name, do_not_open=True, **PORT_KWARGS)
            ser.buffer_size = 1024 * 1024
            ser.open()
        else:
            ser = serial.serial_for_url(name, **PORT_KWARGS)
        return ser, None
    except (serial.SerialException, ValueError, OSError) as exc:
        return None, str(exc)


def finish_case(res, start):
    res["elapsed"] = time.perf_counter() - start
    return res


def _flush_worker(ser, box):
    """Run ser.flush() and record completion/error. Runs as a daemon thread
    so the caller can bound the wait: Windows flush has no timeout (win32
    flush polls out_waiting in an endless loop)."""
    try:
        ser.flush()
        box["error"] = None
    except Exception as exc:
        box["error"] = exc
    finally:
        box["done"] = True


def run_driver_regression(ser, io_timeout):
    """Send the board's fixed 64 KiB no-echo regression payload."""
    payload = make_payload(REGRESSION_PAYLOAD_SIZE, 0)
    sent = 0
    try:
        ser.reset_input_buffer()
        ser.reset_output_buffer()
        while sent < len(payload):
            ser.write_timeout = io_timeout
            n = ser.write(payload[sent:sent + WRITE_CHUNK])
            if not n:
                return False, "write() made no progress at byte %d" % sent
            sent += n
        box = {}
        worker = threading.Thread(
            target=_flush_worker, args=(ser, box), daemon=True)
        worker.start()
        worker.join(io_timeout)
        if not box.get("done"):
            return False, "flush timed out after %.1fs" % io_timeout
        if box["error"] is not None:
            raise box["error"]
        return True, "sent %d bytes; check board log for regression PASS" % sent
    except serial.SerialTimeoutException as exc:
        return False, "write timeout: %s" % exc
    except (serial.SerialException, OSError) as exc:
        return False, "COM I/O error: %s" % exc


def run_case(ser, round_index, length, io_timeout):
    """Send one payload, accumulate the echo with fixed I/O timeouts, compare.

    Returns a dict: ok, fatal, tx, rx, extra, elapsed, fail_kind, fail_detail.
    """
    payload = make_payload(length, round_index)
    res = {
        "ok": False, "fatal": None, "tx": 0, "rx": 0, "extra": 0,
        "elapsed": 0.0, "fail_kind": "", "fail_detail": "",
    }

    start = time.perf_counter()
    phase = "prepare"
    sent = 0
    try:
        ser.reset_input_buffer()
        ser.reset_output_buffer()

        # ---- Start RX before TX.  A CDC ACM loopback has finite board-side
        # TX buffering.  Writing a whole large payload before reading its echo
        # can therefore deadlock: the board blocks while echoing and stops
        # accepting OUT data, while Windows blocks in write(). ----
        phase = "stream"
        buf = bytearray()
        buf_lock = threading.Lock()
        reader_stop = threading.Event()
        reader_done = threading.Event()
        reader_error = []

        def read_echo():
            try:
                while not reader_stop.is_set():
                    with buf_lock:
                        wanted = length - len(buf)
                    if wanted <= 0:
                        return
                    ser.timeout = io_timeout
                    chunk = ser.read(min(READ_CHUNK, wanted))
                    if chunk:
                        with buf_lock:
                            buf.extend(chunk)
                    else:
                        reader_error.append((
                            "read timeout",
                            "no echo data within the fixed %.1fs I/O timeout"
                            % io_timeout))
                        return
            except (serial.SerialException, OSError) as exc:
                reader_error.append(exc)
            finally:
                reader_done.set()

        reader = threading.Thread(target=read_echo, daemon=True)
        reader.start()

        # ---- TX: fixed-size checked writes, partial-write safe.
        # The reader above drains echoes concurrently, so this remains valid
        # for transfers larger than either endpoint's local ring buffer. ----
        phase = "write"
        while sent < length:
            if reader_error:
                item = reader_error[0]
                if isinstance(item, tuple):
                    res["fail_kind"], res["fail_detail"] = item
                    break
                raise item
            chunk_end = min(sent + WRITE_CHUNK, length)
            ser.write_timeout = io_timeout
            n = ser.write(payload[sent:chunk_end])
            if not n:
                res["fail_kind"] = "write short"
                res["fail_detail"] = (
                    "write() returned %r at offset %d of %d bytes"
                    % (n, sent, length))
                break
            sent += n
        res["tx"] = sent
        if res["fail_kind"]:
            reader_stop.set()
            reader.join(0.2)
            return finish_case(res, start)
        # ---- flush, bounded by the fixed I/O timeout. ----
        phase = "flush"
        box = {}
        worker = threading.Thread(
            target=_flush_worker, args=(ser, box), daemon=True)
        worker.start()
        worker.join(io_timeout)
        if not box.get("done"):
            res["fail_kind"] = "flush timeout"
            res["fail_detail"] = (
                "TX did not drain within the fixed %.1fs I/O timeout; "
                "the device/driver stopped accepting data (flush is bounded "
                "by a helper thread because Windows flush has no timeout)"
                % io_timeout)
            return finish_case(res, start)
        if box["error"] is not None:
            # Port-level errors from the worker (device gone) -> fatal via
            # the handlers below; anything else -> top level -> exit 3.
            raise box["error"]

        # ---- RX: the reader reports an error after one fixed no-progress
        # timeout; otherwise wait until it has accumulated the full echo. ----
        phase = "read"
        while True:
            with buf_lock:
                received = len(buf)
            if received >= length:
                break
            reader_done.wait(0.1)
            if reader_error:
                item = reader_error[0]
                if isinstance(item, tuple):
                    res["rx"] = received
                    res["fail_kind"], res["fail_detail"] = item
                    return finish_case(res, start)
                raise item
        reader_stop.set()
        reader.join(io_timeout)
        if reader_error:
            item = reader_error[0]
            if isinstance(item, tuple):
                res["fail_kind"], res["fail_detail"] = item
                return finish_case(res, start)
            raise item
        with buf_lock:
            buf = bytes(buf)
        res["rx"] = len(buf)

        # ---- guard interval: any byte beyond the expected length is a fail ----
        phase = "guard"
        ser.timeout = GUARD_INTERVAL
        extra = bytearray()
        while len(extra) <= EXTRA_DATA_CAP:
            chunk = ser.read(READ_CHUNK)
            if not chunk:
                break
            extra.extend(chunk)
        res["extra"] = len(extra)
        if extra:
            res["fail_kind"] = "extra data"
            res["fail_detail"] = (
                "%d unexpected byte(s) after the expected %d; first bytes: %s"
                % (len(extra), length, hex_bytes(extra[:32])))
            return finish_case(res, start)

        # ---- full byte-for-byte comparison ----
        phase = "compare"
        offset = first_mismatch(payload, buf)
        if offset is None:
            res["ok"] = True
            return finish_case(res, start)
        lo = max(0, offset - SNIPPET_SPAN)
        res["fail_kind"] = "mismatch"
        res["fail_detail"] = (
            "first error at offset %d: expected 0x%02x, got 0x%02x\n"
            "  expected[%d..]: %s\n"
            "  actual  [%d..]: %s"
            % (offset, payload[offset], buf[offset],
               lo, snippet(payload, offset),
               lo, snippet(buf, offset)))
    except serial.SerialTimeoutException as exc:
        res["tx"] = sent
        res["fail_kind"] = "write timeout"
        res["fail_detail"] = "SerialTimeoutException: %s" % exc
    except queue.Full:
        # Known quirk of pyserial's loop:// self-test port: a TX stall raises
        # the raw queue.Full instead of SerialTimeoutException. Classify it
        # as a write timeout (data-plane failure, exit code 1).
        res["tx"] = sent
        res["fail_kind"] = "write timeout"
        res["fail_detail"] = "TX stalled (raw queue.Full from the loop:// port)"
    except (serial.SerialException, OSError) as exc:
        kind = "COM port I/O error" if isinstance(
            exc, serial.SerialException) else "OS error"
        res["fatal"] = "%s during %s phase: %s" % (kind, phase, exc)
    # Deliberately NO catch-all: genuinely unexpected exceptions propagate to
    # the top-level handler (traceback + exit code 3) instead of being
    # misreported as loopback data failures (exit code 1).
    return finish_case(res, start)


def build_arg_parser():
    parser = argparse.ArgumentParser(
        description="CDC ACM binary loopback test for the HcRTOS USB serial "
                    "gadget (VID:PID 0xABCD:0x0007). Run on the Windows PC.",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter)
    parser.add_argument(
        "--port",
        help="COM port of the gadget, e.g. COM7 (required unless --list)")
    parser.add_argument(
        "--rounds", type=int, default=DEFAULT_ROUNDS,
        help="number of full rounds over the length matrix")
    parser.add_argument(
        "--io-timeout", "--timeout", dest="io_timeout", type=float,
        default=DEFAULT_IO_TIMEOUT,
        help="fixed no-progress timeout for each <=4096-byte read/write and "
             "flush; --timeout is a compatibility alias")
    parser.add_argument(
        "--list", action="store_true",
        help="list serial ports (marks the 0xABCD:0x0007 gadget) and exit")
    parser.add_argument(
        "--driver-regression", action="store_true",
        help="send the board's fixed 64 KiB no-echo driver-regression payload")
    return parser


def main(argv=None):
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    raw_argv = sys.argv[1:] if argv is None else argv

    if args.list:
        print_port_list()
        return EXIT_PASS

    if not args.port:
        parser.error("--port is required (try --list to enumerate ports)")
    if args.rounds < 1:
        parser.error("--rounds must be >= 1")
    if args.io_timeout <= 0:
        parser.error("--io-timeout must be > 0")
    if args.driver_regression and any(
            arg == "--rounds" or arg.startswith("--rounds=")
            for arg in raw_argv):
        parser.error("--driver-regression cannot be combined with --rounds")

    ser, err = open_port(args.port)
    if ser is None:
        print("ERROR: cannot open serial port %s: %s" % (args.port, err))
        print("Open/config failure -> the test was NOT executed.")
        print("Currently enumerated ports:")
        print_port_list()
        print("Hints: close other serial terminals using the port, check the "
              "USB data cable, confirm 'g_cdc_serial -p 0' is running, and look "
              "for VID_ABCD&PID_0007 in Device Manager.")
        return EXIT_ENV_FAIL

    if args.driver_regression:
        try:
            ok, message = run_driver_regression(ser, args.io_timeout)
        finally:
            ser.close()
        print("Driver regression: %s" % message)
        return EXIT_PASS if ok else EXIT_CASE_FAIL

    total_cases = args.rounds * len(LENGTH_MATRIX)
    total_bytes = sum(LENGTH_MATRIX) * args.rounds
    print("Serial port : %s  (fixed 115200 8N1, no flow control)" % args.port)
    print("Payload     : deterministic binary, "
          "payload[i]=(i*73+length+round*29)&0xff, payload[0]=0x00")
    print("Lengths (%d): %s" % (len(LENGTH_MATRIX),
                                ", ".join(str(n) for n in LENGTH_MATRIX)))
    print("Rounds      : %d  ->  %d cases, %d bytes per direction"
          % (args.rounds, total_cases, total_bytes))
    print("I/O timeout : %.1fs fixed per <=%d-byte read/write and flush "
          "(no length-scaled total deadline)"
          % (args.io_timeout, WRITE_CHUNK))
    print("-" * 72)
    sys.stdout.flush()

    case_no = 0
    passed = 0
    failed = 0
    tx_total = 0
    rx_total = 0
    extra_total = 0
    failures = []
    aborted = None
    run_start = time.perf_counter()

    try:
        for round_index in range(args.rounds):
            for length in LENGTH_MATRIX:
                case_no += 1
                res = run_case(ser, round_index, length, args.io_timeout)
                tx_total += res["tx"]
                rx_total += res["rx"]
                extra_total += res["extra"]
                status = "PASS" if res["ok"] else "FAIL"
                print("case %3d/%d  round %d/%d  len=%-6d tx=%-6d rx=%-6d "
                      "extra=%-3d t=%8.3fs  %s"
                      % (case_no, total_cases, round_index + 1, args.rounds,
                         length, res["tx"], res["rx"], res["extra"],
                         res["elapsed"], status), flush=True)
                if res["ok"]:
                    passed += 1
                    continue
                failed += 1
                failures.append((round_index + 1, length, res["fail_kind"]))
                print("    reason: %s" % res["fail_kind"])
                if res["fail_detail"]:
                    for line in res["fail_detail"].splitlines():
                        print("    " + line)
                if res["fatal"]:
                    aborted = (round_index + 1, length, res["fatal"])
                    break
            if aborted:
                break
    finally:
        try:
            ser.close()
        except Exception:
            pass

    run_time = time.perf_counter() - run_start
    print("-" * 72)
    print("Summary")
    print("  cases executed : %d of %d planned  (passed %d, failed %d)"
          % (case_no, total_cases, passed, failed))
    print("  total TX bytes : %d" % tx_total)
    print("  total RX bytes : %d  (plus %d unexpected extra byte(s))"
          % (rx_total, extra_total))
    print("  total test time: %.3f s" % run_time)
    if failures:
        print("  failed cases   :")
        for r, length, kind in failures:
            print("    round %d, length %d: %s" % (r, length, kind))
    if aborted:
        r, length, msg = aborted
        print("  ABORTED at round %d, length %d:" % (r, length))
        print("    %s" % msg)
        if port_present(args.port):
            print("    Port %s is still enumerated; close/reopen may be needed. "
                  "Re-run this script to continue." % args.port)
        else:
            print("    Port %s is no longer enumerated (USB unplugged, "
                  "re-enumerated with another number, or 'g_cdc_serial -s' was "
                  "run). Check Device Manager and re-run with the current "
                  "--port." % args.port)
        return EXIT_ENV_FAIL

    if failed:
        print("RESULT: FAIL  (%d of %d cases failed)" % (failed, total_cases))
        return EXIT_CASE_FAIL

    print("RESULT: PASS  (all %d cases passed)" % total_cases)
    return EXIT_PASS


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("\nInterrupted by user (Ctrl+C).")
        sys.exit(EXIT_INTERRUPT)
    except SystemExit:
        raise
    except Exception:
        traceback.print_exc()
        print("Unexpected internal error -> see traceback above.")
        sys.exit(EXIT_INTERRUPT)
