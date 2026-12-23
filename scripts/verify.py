"""Use isolated Git worktrees and temporary loopback listeners as ground truth."""
import json
import os
import pty
import select
import socket
import subprocess
import sys
import tempfile
import time
from contextlib import contextmanager
from pathlib import Path

BINARY = Path(__file__).resolve().parents[1] / "portwho"
SERVER = """
import socket
import sys
s = socket.socket()
s.bind(('127.0.0.1', 0))
s.listen()
extra = socket.socket()
extra.bind(('127.0.0.1', 0))
extra.listen()
if sys.platform.startswith("linux") and "odd" in sys.argv:
    with open("/proc/self/comm", "w") as comm:
        comm.write('example,pid=1,')
print(s.getsockname()[1], flush=True)
sys.stdin.read()
"""


@contextmanager
def listener(directory, odd=False):
    with subprocess.Popen([sys.executable, "-c", SERVER, "odd" if odd else "normal"], cwd=directory,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        try:
            yield process.pid, int(process.stdout.readline())
        finally:
            process.stdin.close()


def git(directory, *args):
    subprocess.run(["git", "-C", directory, *args], check=True, stdout=subprocess.DEVNULL)


def cli(*args, cwd=None):
    return subprocess.check_output([BINARY, *args], text=True, cwd=cwd)


def rows(*args, cwd=None):
    return json.loads(cli("--json", *args, cwd=cwd))


def verify(backend):
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp).resolve()
        primary = base / "example"
        linked = base / "feature branch"
        primary.mkdir()
        git(primary, "init", "-q")
        git(primary, "-c", "user.name=Check", "-c", "user.email=check@example.com",
            "commit", "-qm", "Initial", "--allow-empty")
        git(primary, "worktree", "add", "-q", "--detach", linked)
        inner = linked / "web"
        inner.mkdir()
        (inner / "package.json").write_text("{}")
        with listener(primary) as first, listener(inner) as second:
            all_rows = rows(*backend)
            for (pid, port), root, cwd in [(first, primary, primary), (second, linked, inner)]:
                result = rows(*backend, str(port))
                assert len(result) == 1, "the port filter should isolate one listener"
                row, = result
                assert row in all_rows, "filtered listener missing in full listing"
                assert row["address"] == "127.0.0.1" and row["port"] == port
                assert row["pid"] == pid and row["process"]
                assert row["project"] == str(root) and row["cwd"] == str(cwd)
                text = cli(*backend, str(port))
                assert root.name in text and str(pid) in text
                assert str(root) in cli(*backend, str(port), "--full")
            assert cli(*backend, "--pid", "--here", cwd=inner) == f"{second[0]}\n"
            alias = base / "alias"
            alias.symlink_to(primary, target_is_directory=True)
            selected = rows(*backend, "--project", alias)
            assert len(selected) == 2 and {r["pid"] for r in selected} == {first[0]}
            assert rows(*backend, str(first[1]), "--here", cwd=linked) == []
        with socket.socket() as idle:
            idle.bind(("127.0.0.1", 0))
            assert rows(*backend, str(idle.getsockname()[1])) == []
        nested = base / "src"
        nested.mkdir()
        (nested / ".git").mkdir()
        (base / "package.blood").touch()
        with listener(nested) as (pid, port):
            row, = rows(*backend, str(port))
            assert row["project"] == str(base) and row["pid"] == pid
    print("Worktree, project, filter and bound-but-idle checks passed", backend or "default")


@contextmanager
def interactive(directory, *args):
    pid, fd = pty.fork()
    if pid == 0:
        os.chdir(directory)
        os.execv(BINARY, [str(BINARY), *args])

    def expect(fragment):
        data = bytearray()
        deadline = time.monotonic() + 10
        while fragment.encode() not in data or (
            fragment == "[y/N]" and b"\x1b[?2004h" not in data.split(b"[y/N]")[-1]
        ):
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([fd], [], [], left)[0]:
                raise AssertionError((fragment, bytes(data)))
            try:
                chunk = os.read(fd, 8192)
            except OSError:
                chunk = b""
            assert chunk, (fragment, bytes(data))
            data.extend(chunk)
        return bytes(data)

    try:
        yield expect, lambda key: os.write(fd, key.encode())
    finally:
        os.close(fd)
        os.waitpid(pid, 0)


def verify_actions():
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp).resolve()
        (base / "package.json").write_text("{}")
        with listener(base) as (pid, port), listener(base) as (other, second):
            number = str(port)
            if port < 65535:
                assert int(cli("next", number)) > port
            with interactive(base, number, "--here") as (expect, send):
                detail = expect("Quit")
                assert f"Port {port} is occupied".encode() in detail and str(pid).encode() in detail
                send("q")
            refused = subprocess.run([BINARY, "kill", number, "--force"],
                                     input="y\n", capture_output=True, text=True)
            assert refused.returncode and cli(number, "--pid").strip() == str(pid)
            with interactive(base, "watch", "--here") as (expect, send):
                expect("LIVE")
                with listener(base) as (new_pid, new_port):
                    expect(str(new_port))
                    send("/" + str(new_port) + "\r")
                    expect("1/1")
                    send("k")
                    review = expect("[y/N]")
                    assert str(new_pid).encode() in review
                    send("n")
                    expect("Cancelled")
            with interactive(base, "kill", "--here") as (expect, send):
                review = expect("[y/N]")
                assert str(pid).encode() in review and str(other).encode() in review
                send("n")
                expect("Cancelled")
            assert set(cli("--here", "--pid", cwd=base).split()) == {str(pid), str(other)}
            with interactive(base, "free", number, str(second), "--here") as (expect, send):
                review = expect("[y/N]")
                assert b"SIGTERM" in review and str(other).encode() in review
                send("y")
                expect("is free.")
            assert not rows("--here", cwd=base)
            assert cli("next", number).strip() == number
        with listener(base) as (pid, port):
            with interactive(base, "kill", str(port), "--force", "--here") as (expect, send):
                review = expect("[y/N]")
                assert b"SIGKILL" in review and str(pid).encode() in review
                send("y")
                expect(f"Port {port} is free.")
        # A listener disappearing during review invalidates the entire batch.
        with listener(base) as (survivor, port):
            with listener(base) as (gone, other_port):
                with interactive(base, "kill", "--here") as (expect, send):
                    review = expect("[y/N]")
                    assert str(gone).encode() in review and str(survivor).encode() in review
                    with interactive(base, "kill", str(other_port), "--here") as (confirm, approve):
                        assert str(gone).encode() in confirm("[y/N]")
                        approve("y")
                        confirm("is free.")
                    send("y")
                    expect("Nothing stopped")
                    assert cli(str(port), "--pid").strip() == str(survivor)
    print("Port probing, confirmation, project selection and batch stop checks passed")


if __name__ == "__main__":
    verify([])
    verify_actions()
    if sys.platform.startswith("linux"):
        verify(["--lsof"])
        with tempfile.TemporaryDirectory() as tmp, listener(tmp, odd=True) as (pid, port):
            assert cli(str(port), "--pid") == f"{pid}\n"
        print("Process names containing PID text cannot add another socket owner")
    for args in (["kill"], ["free"], ["next"], ["next", "65536"], ["--force"], ["kill", "--json", "3000"], ["-1"], ["0"], ["65536"], ["8080", "8000"], ["--stop"], ["--project"], ["--pid", "--json"], ["--here", "--project", "."]):
        result = subprocess.run([BINARY, *args], capture_output=True)
        assert result.returncode == 2 and not result.stdout
    print("Invalid argument checks passed")
