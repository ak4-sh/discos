"""Boot the actual test kernel and propagate assertion failures/timeouts."""

import subprocess
import sys


def main():
    qemu, kernel = sys.argv[1:]
    command = [
        qemu, "-m", "1024", "-kernel", kernel,
        "-display", "none", "-serial", "none", "-monitor", "none",
        "-debugcon", "stdio", "-global", "isa-debugcon.iobase=0xe9",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04", "-no-reboot",
    ]
    try:
        result = subprocess.run(command, capture_output=True, timeout=30)
    except subprocess.TimeoutExpired as error:
        sys.stdout.write((error.stdout or b"").decode(errors="replace"))
        sys.stderr.write((error.stderr or b"").decode(errors="replace"))
        sys.stderr.write("FAIL: test kernel did not finish within 30 seconds\n")
        return 1
    except OSError as error:
        sys.stderr.write(f"Cannot start QEMU: {error}\n")
        return 1
    output = result.stdout.decode(errors="replace")
    sys.stdout.write(output)
    sys.stderr.write(result.stderr.decode(errors="replace"))
    if result.returncode == 33 and "ALL RAMDISK TESTS PASSED" in output:
        return 0
    sys.stderr.write(f"FAIL: QEMU exited with status {result.returncode}\n")
    return 1


if __name__ == "__main__":
    sys.exit(main())
