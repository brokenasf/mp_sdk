import argparse
import queue
import re
import signal
import subprocess
import threading
import time
from contextlib import contextmanager
from pathlib import Path


class Process:
    def __init__(self, args, stdin, cwd):
        self.child = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                      stdin=stdin, cwd=cwd, encoding="utf-8", errors="replace")
        self.lines = []
        self.pending = queue.Queue()
        self.reader = threading.Thread(target=self.read_output)
        self.reader.start()

    def read_output(self):
        try:
            for line in self.child.stdout:
                line = line.rstrip("\n")
                self.lines.append(line)
                self.pending.put(line)
        finally:
            self.pending.put(None)

    def wait_for(self, pattern, timeout=5):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                line = self.pending.get(timeout=max(0, deadline - time.monotonic()))
            except queue.Empty:
                break
            if line is None:
                break
            match = re.fullmatch(pattern, line)
            if match:
                return match
        raise RuntimeError(f"Expected {pattern!r} from {self.child.args[0]}")

    def wait_success(self, timeout):
        status = self.child.wait(timeout)
        if status != 0:
            raise RuntimeError(f"{self.child.args[0]} exited with status {status}")


@contextmanager
def launch(*args, stdin=subprocess.DEVNULL, cwd=None):
    process = Process(args, stdin, cwd)
    failed = True
    try:
        yield process
        failed = False
    finally:
        if process.child.poll() is None:
            process.child.kill()
        process.child.wait()
        process.reader.join()
        process.child.stdout.close()
        if process.child.stdin is not None:
            process.child.stdin.close()
        if failed:
            print(f"{' '.join(map(str, args))}\n" + "\n".join(process.lines), flush=True)


def port_for(server):
    return server.wait_for(r"listening 127\.0\.0\.1:([1-9]\d*) capacity=\d+")[1]


def player_id(client):
    return int(client.wait_for(r"connected as ([1-9]\d*)")[1])


def stop(server):
    if server.child.stdin is not None:
        server.child.stdin.write("shutdown\n")
        server.child.stdin.flush()
    else:
        server.child.terminate()
    server.wait_success(5)


def exchange_chat(dedicated, headless):
    with launch(*dedicated, "--capacity", "2") as server:
        port = port_for(server)
        with launch(*headless, port, "observer") as observer:
            observer_id = player_id(observer)
            with launch(*headless, port, "sender", "phase1-smoke") as sender:
                if player_id(sender) == observer_id:
                    raise RuntimeError("Both active clients received the same player ID")
                observer.wait_for(r"sender: phase1-smoke", timeout=15)
                observer.wait_success(15)
                sender.wait_success(15)
        stop(server)
    print("Two clients received distinct IDs and exchanged chat")


def reconnect_after_timeout(dedicated, headless):
    with launch(*dedicated, "--capacity", "1") as server:
        port = port_for(server)
        with launch(*headless, port, "victim") as victim:
            original = player_id(victim)
            server.wait_for(r"metrics players=1 .*")
            started = time.monotonic()
            victim.child.kill()
            if victim.child.wait(5) != -signal.SIGKILL:
                raise RuntimeError("The active client did not exit from SIGKILL")
        server.wait_for(r"metrics players=0 .*", timeout=40 - (time.monotonic() - started))
        elapsed = time.monotonic() - started
        with launch(*headless, port, "victim") as replacement:
            if player_id(replacement) == original:
                raise RuntimeError("The replacement session reused the original player ID")
            replacement.wait_success(15)
        stop(server)
    print(f"Timed-out slot released in {elapsed:.1f}s, reconnect received a new ID")


def main():
    parser = argparse.ArgumentParser(description="Run Phase 1 smoke checks on a macOS or Linux build")
    parser.add_argument("build_dir", type=Path)
    build = parser.parse_args().build_dir.resolve()
    dedicated = (build / "server/src/dedicated/server_dedicated",
                 "--bind", "127.0.0.1", "--port", "0", "--metrics-interval", "1")
    headless = (build / "sdk/examples/mp_headless", "127.0.0.1")
    exchange_chat(dedicated, headless)
    reconnect_after_timeout(dedicated, headless)


if __name__ == "__main__":
    main()
