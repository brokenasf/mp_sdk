"""Native Windows launcher acceptance against locally built SDK fixtures."""

from concurrent.futures import ThreadPoolExecutor
import argparse
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import struct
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
    game_fixture = build / "tests/Release/mp_launcher_fixture.exe"
    dll_fixture = build / "tests/Release/mp_launcher_adapter_fixture.dll"
    with game_fixture.open("rb") as image:
        image.seek(0x3C)
        image.seek(struct.unpack("<I", image.read(4))[0] + 4)
        architecture = {0x14C: "x86", 0x8664: "x64"}[struct.unpack("<H", image.read(2))[0]]
    client_dll = build / "client/Release" / f"mp_client_{architecture}.dll"
    game_dll = build / "core/src/runtime/Release/mp_game.dll"

    def check(filename, port, expected, *options, method=None, nickname="LauncherTest",
              expected_nickname=None, sdk="present"):
        with tempfile.TemporaryDirectory(prefix="mp launcher ") as root:
            directory = Path(root)
            shutil.copyfile(dll_fixture, directory / dll_fixture.name)
            game_directory = directory / "game"
            game_directory.mkdir()
            executable = game_directory / game_fixture.name
            shutil.copyfile(game_fixture, executable)
            shutil.copyfile(game_dll, directory / f"mp_game_{architecture}.dll")
            sdk_path = directory / client_dll.name
            if sdk == "present":
                shutil.copyfile(client_dll, sdk_path)
            elif sdk == "invalid":
                sdk_path.write_bytes(b"not a DLL")
            (directory / "invalid.dll").write_bytes(b"not a DLL")
            entry = {"name": "Launcher fixture", "adapter": filename}
            if method is not None:
                entry["launch"] = method
            catalog = directory / "catalog.json"
            catalog.write_text(json.dumps([entry]), encoding="utf-8")
            command = [args.launcher.resolve(), "--sdk-launch-test", catalog, executable,
                       "127.0.0.1", str(port), nickname, *options]
            env = {key: value for key, value in os.environ.items()
                   if key.upper() not in {"ORVEX_MP_ADDRESS", "ORVEX_MP_PORT", "ORVEX_MP_NICKNAME"}}
            env.update(TMP=root, TEMP=root, MP_EXPECTED_PORT=str(port),
                       MP_EXPECTED_NICKNAME=expected_nickname or nickname,
                       ORVEX_MP_ADDRESS="invalid inherited address", ORVEX_MP_PORT="0",
                       ORVEX_MP_NICKNAME="inherited nickname")
            result = subprocess.run(command, timeout=45, check=False, env=env)
            if list(directory.glob("mp-adapter-*")):
                raise RuntimeError(f"{filename}: staged DLL was left on disk")
            if result.returncode != expected:
                raise RuntimeError(f"{filename}: expected exit {expected}, got {result.returncode}")

    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as first, \
         socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as second:
        first.bind(("127.0.0.1", 0))
        second.bind(("127.0.0.1", 0))
        port = first.getsockname()[1]
        check("../bad.dll", port, 10)
        check("missing.dll", port, 11)
        check("invalid.dll", port, 12)
        check(dll_fixture.name, port, 17, sdk="missing")
        check(dll_fixture.name, port, 18, sdk="invalid")
        check(dll_fixture.name, port, 10, method="direct")
        check(dll_fixture.name, port, 10, method="unknown")
        check(dll_fixture.name, port, 13, expected_nickname="WrongNickname")
        check(dll_fixture.name, port, 16, "--cancel-staging")
        check(dll_fixture.name, port, 16, "--cancel-startup")
        with ThreadPoolExecutor(max_workers=2) as pool:
            one = pool.submit(check, dll_fixture.name, port, 0, "--cancel-after-load", nickname="First")
            two = pool.submit(check, dll_fixture.name, second.getsockname()[1], 0,
                              method="inject", nickname="Second")
            one.result()
            two.result()
        print("Launcher loaded the SDK and adapters in both processes and cleaned up with no server running")

    for mode in ("state", "input"):
        with launch(server, *(["--input"] if mode == "input" else [])) as instance:
            port = port_for(instance)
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
