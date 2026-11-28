"""Native Windows launcher acceptance against locally built SDK fixtures."""

import argparse
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile

from headless_smoke import launch, player_id, port_for
from sandbox_smoke import expect_motion


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("launcher", type=Path)
    parser.add_argument("build", type=Path)
    parser.add_argument("--server-build", type=Path, help="Use a separately built Sandbox server")
    args = parser.parse_args()
    build = args.build.resolve()
    examples = build / "sdk/examples"
    server = (args.server_build or build).resolve() / "sdk/examples/Release/mp_sandbox_server.exe"
    game = examples / "game_adapter/Release/mp_adapter_sandbox.exe"
    adapter = game.with_name("mp_sandbox_adapter.dll")
    early_exit = examples / "Release/mp_game_smoke.exe"
    incompatible = build / "tests/Release/mp_adapter_fixture_2.dll"

    with tempfile.TemporaryDirectory(prefix="mp launcher ") as root:
        directory = Path(root)
        shutil.copyfile(adapter, directory / adapter.name)
        shutil.copyfile(incompatible, directory / incompatible.name)
        catalog = directory / "catalogs.json"

        def check(executable, filename, port, expected, *options, method=None):
            entry = {"name": "Sandbox", "adapter": filename}
            if method is not None:
                entry["launch"] = method
            catalog.write_text(json.dumps([entry]), encoding="utf-8")
            command = [args.launcher.resolve(), "--sdk-launch-test", catalog, executable, "127.0.0.1", str(port)]
            command.extend(options)
            result = subprocess.run(command, timeout=45, check=False, env={**os.environ, "TMP": root})
            if list(directory.glob("mp-adapter-*")):
                raise RuntimeError(f"{filename}: staged DLL was left on disk")
            if result.returncode != expected:
                raise RuntimeError(f"{filename}: expected exit {expected}, got {result.returncode}")

        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as unused_server:
            unused_server.bind(("127.0.0.1", 0))
            check(game, adapter.name, unused_server.getsockname()[1], 16, "--cancel-startup")

        for mode in ("state", "input"):
            with launch(server, *(["--input"] if mode == "input" else [])) as instance:
                port = port_for(instance)
                if mode == "state":
                    check(game, "../bad.dll", port, 10)
                    check(game, "missing.dll", port, 11)
                    check(game, incompatible.name, port, 12)
                    check(game, incompatible.name, port, 12, method="inject")
                    check(game, adapter.name, port, 10, method="unknown")
                    check(early_exit, adapter.name, port, 13)
                    check(game, adapter.name, port, 16, "--cancel-staging")
                check(game, adapter.name, port, 0, *(["--cancel-after-ready"] if mode == "state" else []))
                instance.wait_for(r"owned [1-9]\d* [1-9]\d*")
                print(f"Launcher, native patch, and SDK connection passed in {mode} mode")

                client_args = (game, adapter, "127.0.0.1", port)
                with launch(*client_args, "observer") as observer, launch(*client_args, "driver") as driver:
                    if player_id(observer) == player_id(driver):
                        raise RuntimeError("Both Sandbox clients received the same player ID")
                    expect_motion(observer, "driver")
                    expect_motion(driver, "observer")
                    if mode == "input":
                        for client in (observer, driver):
                            if not any(line.startswith("input settled ") for line in client.lines):
                                client.wait_for(r"input settled \d+ [0-9.]+")
                    observer.wait_success(20)
                    driver.wait_success(20)
                print(f"Two native Sandbox clients exchanged motion in {mode} mode")


if __name__ == "__main__":
    main()
