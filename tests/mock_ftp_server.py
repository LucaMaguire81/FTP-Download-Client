#!/usr/bin/env python3
"""Mock FTP server and integration tests for the download client.

The laboratory does not hand out an FTP server to test against, so this script
starts a small, purpose-built server that speaks just enough of RFC 959
(greeting, USER/PASS, TYPE, CWD, PASV, RETR, QUIT) to drive the client end to
end. It then runs the client over the whole use case and checks the file that
was saved.

Usage:
    python3 tests/mock_ftp_server.py path/to/download
"""

import os
import random
import socket
import subprocess
import sys
import tempfile
import threading


class MockFTP(threading.Thread):
    """One control connection, one passive transfer."""

    def __init__(self, root, reject_password=False, multiline_greeting=False):
        super().__init__(daemon=True)
        self.root = root
        self.reject_password = reject_password
        self.multiline_greeting = multiline_greeting
        self.cur = ""
        self.error = None
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(1)
        self.port = self.sock.getsockname()[1]

    def run(self):
        try:
            self._serve()
        except Exception as exc:  # pragma: no cover - reported by the caller
            self.error = exc
        finally:
            self.sock.close()

    def _serve(self):
        conn, _ = self.sock.accept()
        stream = conn.makefile("rwb")
        if self.multiline_greeting:
            stream.write(b"220-Welcome to the mock FTP server\r\n")
            stream.write(b"220-All transfers are logged\r\n")
            stream.write(b"220 Ready\r\n")
        else:
            stream.write(b"220 Mock FTP server ready\r\n")
        stream.flush()

        data_sock = None
        while True:
            raw = stream.readline()
            if not raw:
                break
            verb, _, arg = raw.decode("latin-1").rstrip("\r\n").partition(" ")
            verb = verb.upper()

            if verb == "USER":
                stream.write(b"331 Password required\r\n")
            elif verb == "PASS":
                if self.reject_password:
                    stream.write(b"530 Login incorrect\r\n")
                else:
                    stream.write(b"230 Logged in\r\n")
            elif verb == "TYPE":
                stream.write(b"200 Type set\r\n")
            elif verb == "CWD":
                self.cur = arg.lstrip("/")
                stream.write(b"250 CWD successful\r\n")
            elif verb == "PASV":
                data_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                data_sock.bind(("127.0.0.1", 0))
                data_sock.listen(1)
                port = data_sock.getsockname()[1]
                stream.write(
                    b"227 Entering Passive Mode (127,0,0,1,%d,%d)\r\n"
                    % (port >> 8, port & 0xFF)
                )
            elif verb == "RETR":
                stream.write(b"150 Opening data connection\r\n")
                stream.flush()
                with open(os.path.join(self.root, self.cur, arg), "rb") as handle:
                    payload = handle.read()
                data_conn, _ = data_sock.accept()
                data_conn.sendall(payload)
                data_conn.close()
                data_sock.close()
                stream.write(b"226 Transfer complete\r\n")
            elif verb == "QUIT":
                stream.write(b"221 Goodbye\r\n")
                stream.flush()
                break
            else:
                stream.write(b"500 Unknown command\r\n")
            stream.flush()
        conn.close()


def write_file(root, relative, payload):
    path = os.path.join(root, relative)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as handle:
        handle.write(payload)


def run_case(binary, label, relative, saved, url_authority="", reject_password=False,
             multiline_greeting=False, expect_exit=0):
    root = tempfile.mkdtemp()
    payload = CASES[label]
    write_file(root, relative, payload)

    server = MockFTP(root, reject_password=reject_password,
                     multiline_greeting=multiline_greeting)
    server.start()

    outdir = tempfile.mkdtemp()
    url = "ftp://%s127.0.0.1:%d/%s" % (url_authority, server.port, relative)
    proc = subprocess.run([binary, "-q", url], cwd=outdir, capture_output=True)
    server.join(timeout=5)

    problems = []
    if server.error is not None:
        problems.append("mock server error: %r" % (server.error,))
    if proc.returncode != expect_exit:
        problems.append("exit %d, expected %d" % (proc.returncode, expect_exit))

    saved_path = os.path.join(outdir, saved)
    if expect_exit == 0:
        if not os.path.exists(saved_path):
            problems.append("file %r was not saved" % saved)
        else:
            with open(saved_path, "rb") as handle:
                got = handle.read()
            if got != payload:
                problems.append("saved %d bytes, expected %d" % (len(got), len(payload)))
        if proc.stderr.strip():
            problems.append("unexpected stderr: %r" % proc.stderr[:200])
    else:
        if os.path.exists(saved_path):
            problems.append("file %r should not exist" % saved)

    if problems:
        print("FAIL %s" % label)
        for problem in problems:
            print("     %s" % problem)
        return False
    print("PASS %s" % label)
    return True


CASES = {
    "small": b"hello, ftp\n",
    "binary": bytes(range(256)) * 4,
    "large": bytes(random.Random(7).randrange(256) for _ in range(1 << 20)),
}

# (label, relative path, saved name, authority, reject, multiline, expect_exit)
CASES_PLAN = [
    ("small", "hello.txt", "hello.txt", "", False, False, 0),
    ("binary", "dir/data.bin", "data.bin", "", False, False, 0),
    ("small", "pub/note.txt", "note.txt", "rcom:rcom@", False, False, 0),
    ("small", "greet.txt", "greet.txt", "", False, True, 0),
    ("large", "big.bin", "big.bin", "", False, False, 0),
    ("small", "secret.txt", "secret.txt", "rcom:wrong@", True, False, 6),
]


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: mock_ftp_server.py path/to/download")
    binary = sys.argv[1]

    ok = True
    for label, relative, saved, authority, reject, multiline, expect_exit in CASES_PLAN:
        ok &= run_case(binary, label, relative, saved, url_authority=authority,
                       reject_password=reject, multiline_greeting=multiline,
                       expect_exit=expect_exit)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
