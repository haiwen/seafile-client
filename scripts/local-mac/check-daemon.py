"""Start only the bundled daemon with a fresh profile and check its RPC socket."""
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import time


def read_exact(conn, count):
    buf = bytearray()
    while len(buf) < count:
        block = conn.recv(count - len(buf))
        if not block:
            raise RuntimeError("RPC connection closed")
        buf.extend(block)
    return buf


def rpc(path, *args):
    body = json.dumps({"service": "seafile-rpcserver", "request": json.dumps(args)}).encode()
    with socket.socket(socket.AF_UNIX) as conn:
        conn.settimeout(5)
        conn.connect(str(path))
        conn.sendall(struct.pack("=I", len(body)) + body)
        size, = struct.unpack("=I", read_exact(conn, 4))
        if size > 1024 * 1024:
            raise RuntimeError("Unexpectedly large reply from fresh profile")
        result = json.loads(read_exact(conn, size))
        if "err_code" in result:
            raise RuntimeError(result)
        return result["ret"]


def check(binary):
    with TemporaryDirectory(prefix="seaf-check-", dir="/tmp") as tmp:
        root = Path(tmp)
        for folder in ("config/logs", "data", "work"):
            (root / folder).mkdir(parents=True)
        env = dict(HOME=tmp, CFFIXED_USER_HOME=tmp, PATH="/usr/bin:/bin")
        proc = subprocess.Popen([binary, "-c", root/"config", "-d", root/"data",
                                 "-w", root/"work"], cwd=tmp, env=env)
        try:
            path = root/"data/seafile.sock"
            deadline = time.monotonic() + 15
            while not path.is_socket():
                if proc.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError("No RPC socket in disposable profile")
                time.sleep(0.1)
            if rpc(path, "seafile_get_repo_list", 0, 0) not in (None, []):
                raise RuntimeError("Disposable profile was not empty")
            if rpc(path, "seafile_get_config", "wktree") != str(root/"work"):
                raise RuntimeError("Unexpected worktree")
            print("Bundled daemon RPC and disposable profile verified")
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()


if __name__ == "__main__":
    check(str(Path(sys.argv[1]).resolve(strict=True)))
