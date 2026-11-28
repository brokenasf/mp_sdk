import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

from headless_smoke import launch, port_for, stop


def expect(process, *patterns):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        lines = tuple(process.lines)
        matches = [next((match for line in lines if (match := re.fullmatch(pattern, line))),
                        None) for pattern in patterns]
        if all(matches):
            return matches
        if process.child.poll() is not None:
            break
        time.sleep(0.01)
    raise RuntimeError(f"Did not see {patterns} in {process.child.args[0]}")


def launch_client(headless, cache, port, name="client", log=None, key="F2"):
    options = ("--log", log, "--trace-packets") if log else ("--log", cache.with_suffix(".log"))
    return launch(headless, "--sandbox", "--resource-cache", cache, "--key", key, *options,
                  "127.0.0.1", port, name, "/tp", cwd=cache.parent)


def ready(client, *, alternate=False):
    patterns = [
        r"resources ready bytes=(\d+)", r"local world 0 3", r"local world 0 7",
        r".*: sandbox adapter", r".*: F2 received", r".*: resource timer", r".*: teleported",
        r".*: server reply", r".*: F2 without player argument",
    ]
    if alternate:
        patterns.append(r".*: alternate resource")
    return int(expect(client, *patterns)[0][1])


def check_log(path, *entries):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        data = path.read_text(encoding="utf-8")
        if "Previous run" in data:
            raise RuntimeError(f"Log was appended to: {path}")
        if all(entry in data for entry in entries):
            return
        time.sleep(0.02)
    raise RuntimeError(f"Missing {entries!r} in {path}: {data}")


def expect_invalid_manifest(server, config, path, diagnostic, **changes):
    original = path.read_text(encoding="utf-8")
    try:
        path.write_text(json.dumps({**json.loads(original), **changes}), encoding="utf-8")
        with launch(server, "--bind", "127.0.0.1", "--port", "0", "--resources", config, cwd=config.parent) as rejected:
            if rejected.child.wait(10) == 0:
                raise RuntimeError(f"Invalid manifest accepted: {changes}")
            rejected.reader.join(5)
            if not any(diagnostic in line for line in rejected.lines):
                raise RuntimeError(f"Missing startup diagnostic: {diagnostic}")
    finally:
        path.write_text(original, encoding="utf-8")


def command(host, line):
    host.child.stdin.write(line + "\n")
    host.child.stdin.flush()


def reload_generations(server, headless, config, resources, cache):
    manifest = resources / "demo/resource.json"
    manifest_text = manifest.read_text(encoding="utf-8")
    server_lua = resources / "demo/server/main.lua"
    server_text = server_lua.read_text(encoding="utf-8")
    client_lua = resources / "demo/client/main.lua"
    client_text = client_lua.read_text(encoding="utf-8")
    server_lua.write_text(server_text + """
local marker = assert(mp.world.createObject(0))
local hits, timers = 0, 0
mp.events.onRemote("requestInfo", function() hits = hits + 1 end)
mp.timers.after(1, function() timers = timers + 1 end)
mp.commands.add("sdk_generation", function()
    local count = 0
    for _, entity in ipairs(mp.entities.list()) do
        if entity:getKind() == "object" then count = count + 1 end
    end
    mp.log(("sdk generation %d %d %d %d"):format(marker:getId(), hits, timers, count))
end, "console")
""", encoding="utf-8")
    initial_client = client_text + """
local player = assert(mp.players.localPlayer())
assert(player:getPosition() == 3)
"""
    keys = ("G", "Space", "Numpad1")
    client_lua.write_text(initial_client.replace('bind("F2"', f'bind("{keys[0]}"'), encoding="utf-8")
    try:
        with launch(server, "--bind", "127.0.0.1", "--port", "0", "--resources", config,
                    stdin=subprocess.PIPE, cwd=config.parent) as host:
            port = port_for(host)
            previous = 0
            for generation, key in enumerate(keys, 1):
                if generation > 1:
                    client_lua.write_text(initial_client.replace('bind("F2"', f'bind("{key}"'), encoding="utf-8")
                    command(host, "resources restart")
                    expect(host, rf"Resources ready, generation {generation}")
                with launch_client(headless, cache, port, key=key) as client:
                    ready(client)
                    command(host, "sdk_generation")
                    marker = int(host.wait_for(r"Lua: sdk generation (\d+) 1 1 1")[1])
                    if marker == previous:
                        raise RuntimeError("Reload reused the previous resource object")
                    previous = marker
                    if generation == 1:
                        manifest.write_text("{", encoding="utf-8")
                        command(host, "resources restart")
                        host.wait_for(r"Resource restart failed: .*")
                        command(host, "sdk_status")
                        client.wait_for(r".*: console command")
                        manifest.write_text(manifest_text, encoding="utf-8")
                    if generation == 2:
                        wrong = {**json.loads(manifest_text), "capabilities": {"server": ["unavailable"]}}
                        manifest.write_text(json.dumps(wrong), encoding="utf-8")
                        command(host, "resources restart")
                        host.wait_for(r"Resource restart failed: .*requires server capability unavailable")
                        command(host, "sdk_status")
                        client.wait_for(r".*: console command")
                        manifest.write_text(manifest_text, encoding="utf-8")
            server_lua.write_text(server_text + '\nassert(mp.world.createObject(0))\nerror("startup failure")\n',
                                  encoding="utf-8")
            command(host, "resources restart")
            host.wait_for(r"Resource restart failed: Unable to start Lua resource demo")
            with launch_client(headless, cache, port) as rejected:
                expect(rejected, r"rejected by server rules")
                if rejected.child.wait(5) == 0:
                    raise RuntimeError("Startup failure left admission open")
            server_lua.write_text(server_text, encoding="utf-8")
            client_lua.write_text(client_text, encoding="utf-8")
            command(host, "resources restart")
            expect(host, r"Resources ready, generation 4")
            with launch_client(headless, cache, port) as recovered:
                ready(recovered)
            stop(host)
    finally:
        manifest.write_text(manifest_text, encoding="utf-8")
        server_lua.write_text(server_text, encoding="utf-8")
        client_lua.write_text(client_text, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description="Run the Lua and resource SDK through real ENet clients")
    parser.add_argument("build_dir", type=Path, nargs="?")
    parser.add_argument("--server", type=Path)
    parser.add_argument("--sandbox", type=Path)
    parser.add_argument("--client", type=Path)
    parser.add_argument("--config", default="")
    parser.add_argument("--adapter", type=Path)
    args = parser.parse_args()
    if args.build_dir:
        build = args.build_dir.resolve()
        examples = build / "sdk/examples" / args.config
        dedicated = build / "server/src/dedicated" / args.config
        suffix = ".exe" if os.name == "nt" else ""
        adapter_suffix = "dll" if suffix else "so"
        args.adapter = args.adapter or next(examples.glob(f"*mp_sandbox_server_adapter.{adapter_suffix}"))
        args.client = args.client or examples / f"mp_headless{suffix}"
        args.server = args.server or dedicated / f"server_dedicated{suffix}"
        args.sandbox = args.sandbox or examples / f"mp_sandbox_server{suffix}"
    if not all((args.adapter, args.client, args.server, args.sandbox)):
        parser.error("Pass build_dir or all four binary paths")
    adapter, headless, server, sandbox = (p.resolve() for p in
                                       (args.adapter, args.client, args.server, args.sandbox))
    source = Path(__file__).resolve().parents[1] / "sdk/examples/sandbox/resources"
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        resources = root / "resources"
        shutil.copytree(source, resources)
        config = root / "launch.json"
        config.write_text(json.dumps({"root": "resources", "resources": ["demo"],
                                      "serverAdapter": str(adapter.resolve())}), encoding="utf-8")
        cache = root / "cache"
        message = resources / "demo/assets/message.txt"
        original = message.read_bytes()
        server_script = (resources / "demo/server/main.lua").read_bytes()

        demo_manifest = resources / "demo/resource.json"
        expect_invalid_manifest(server, config, demo_manifest, "cyclic resource dependency",
                                dependencies=[{"name": "alternate", "version": "1.0.0"}])
        expect_invalid_manifest(server, config, demo_manifest, "resource is missing",
                                dependencies=[{"name": "missing", "version": "1.0.0"}])
        expect_invalid_manifest(server, config, demo_manifest, "resource version conflict",
                                dependencies=[{"name": "alternate", "version": "2.0.0"}])
        expect_invalid_manifest(server, config, demo_manifest, "unsupported resource API version", apiVersion=99)
        expect_invalid_manifest(server, config, demo_manifest, "requires server capability unavailable",
                                capabilities={"server": ["unavailable"], "client": []})
        for path in ("assets/../server/main.lua", "assets/example.EXE"):
            expect_invalid_manifest(server, config, demo_manifest, "invalid client files", clientFiles=[path])

        client_log = root / "client.log"
        server_log = root / "server.log"
        for path in (client_log, server_log):
            path.write_text("Previous run\n", encoding="utf-8")
        with launch(server, "--bind", "127.0.0.1", "--port", "0", "--resources", config, "--log", server_log,
                    "--trace-packets", stdin=subprocess.PIPE, cwd=root) as host:
            port = port_for(host)
            with launch_client(headless, cache, port, log=client_log) as first, \
                    launch_client(headless, root / "peer-cache", port, "peer") as second:
                if min(ready(first), ready(second)) <= 0:
                    raise RuntimeError("The cold clients should retrieve files")
                host.child.stdin.write("sdk_status\n")
                host.child.stdin.flush()
                expect(first, r".*: console command")
                expect(second, r".*: console command")
                check_log(client_log, "[client] Session accepted", "[lua.call] demo F2",
                          "[lua] Sandbox client ready", "[packet] tx hello id=1 channel=control",
                          "[packet] rx welcome id=2 channel=control", "version:u16@2=4",
                          "nickname:utf8.bytes@4=6", "position.x:f32")
                check_log(server_log, "[server] Listening on port", "[lua.call] demo adapter.sandbox.describe",
                          "[lua.call] demo requestInfo", "[lua.call] demo tp", "[lua] Sandbox server ready",
                          "[packet] rx hello id=1 channel=control", "[packet] tx welcome id=2 channel=control",
                          "payload:raw.bytes@", "generation:u32@2=")
            names = {p.name: p for p in cache.rglob("*") if p.is_file()}
            if hashlib.sha256(server_script).hexdigest() in names:
                raise RuntimeError("Server script was delivered to the client")
            before = {p: p.stat().st_mtime_ns for p in names.values()}
            with launch_client(headless, cache, port) as warm:
                if ready(warm) != 0 or any(p.stat().st_mtime_ns != t for p, t in before.items()):
                    raise RuntimeError("Warm reconnect downloaded or rewrote verified files")
            asset = names[hashlib.sha256(original).hexdigest()]
            asset.write_bytes(b"corrupted")
            with launch_client(headless, cache, port) as repaired:
                if ready(repaired) != len(original) or asset.read_bytes() != original:
                    raise RuntimeError("The client should repair exactly the corrupted file")
            changed = b"hello from cache, updated\n"
            message.write_bytes(changed)
            host.child.stdin.write("resources restart\n")
            host.child.stdin.flush()
            expect(host, r"Resources ready, generation 2")
            with launch_client(headless, cache, port) as updated:
                if ready(updated) != len(changed):
                    raise RuntimeError("Only the modified file should be downloaded")
            stop(host)

        reload_generations(server, headless, config, resources, cache)

        config.write_text(json.dumps({"root": "resources", "resources": ["alternate"],
                                      "serverAdapter": str(adapter.resolve())}), encoding="utf-8")
        with launch(sandbox, "--input", "--resources", config, "--exit-after-clients", "2", cwd=root) as input_host:
            other_port = port_for(input_host)
            if other_port == port:
                raise RuntimeError("Host isolation check requires different server ports")
            with launch_client(headless, cache, other_port) as alternate, \
                    launch_client(headless, root / "input-peer-cache", other_port, "peer") as peer:
                if min(ready(alternate, alternate=True), ready(peer, alternate=True)) <= len(changed):
                    raise RuntimeError("A different host should have its own cold cache")
                alternate.wait_success(20)
                peer.wait_success(20)
            input_host.wait_success(5)

        main_lua = resources / "demo/server/main.lua"
        original_script = main_lua.read_text(encoding="utf-8")
        main_lua.write_text(original_script + """
mp.commands.add("fail_required", function()
    while true do end
end, "console")
""", encoding="utf-8")
        with launch(server, "--bind", "127.0.0.1", "--port", "0", "--resources", config,
                    stdin=subprocess.PIPE, cwd=root) as host:
            recovery_port = port_for(host)
            with launch_client(headless, cache, recovery_port) as before_failure:
                ready(before_failure, alternate=True)
                host.child.stdin.write("fail_required\n")
                host.child.stdin.flush()
                expect(host, r"Required Lua resource failed: demo")
                if before_failure.child.wait(10) == 0:
                    raise RuntimeError("Losing a required dependency must terminate the current generation")
            options = ("--sandbox", "--resource-cache", cache, "127.0.0.1", recovery_port, "rejected")
            with launch(headless, *options, cwd=root) as rejected:
                expect(rejected, r"rejected by server rules")
                if rejected.child.wait(10) == 0:
                    raise RuntimeError("Admission remained open after losing a required dependency")
            main_lua.write_text(original_script, encoding="utf-8")
            host.child.stdin.write("resources restart\n")
            host.child.stdin.flush()
            expect(host, r"Resources ready, generation 2")
            with launch_client(headless, cache, recovery_port) as recovered:
                ready(recovered, alternate=True)
            stop(host)

        # A hard failure in the first client Lua event must suppress readiness.
        client_lua = resources / "demo/client/main.lua"
        original_client_script = client_lua.read_text(encoding="utf-8")
        client_lua.write_text(original_client_script + """
for i = 1, 128 do
    mp.events.on("worldChanged", function() end)
end
mp.events.on("playerReady", function()
    while true do end
end)
""", encoding="utf-8")
        with launch(server, "--bind", "127.0.0.1", "--port", "0", "--resources", config, stdin=subprocess.PIPE, cwd=root) as host:
            with launch_client(headless, cache, port_for(host)) as broken_client:
                broken_client.wait_for(r"Client Lua resource stopped: demo")
                status = broken_client.child.wait(10)
                broken_client.reader.join(5)
                if status == 0 or any(line.startswith("resources ready ") for line in broken_client.lines):
                    raise RuntimeError("Client announced readiness after its mandatory Lua resource failed")
            stop(host)
        client_lua.write_text(original_client_script, encoding="utf-8")

        # Let the transfer advance before killing the client. A reconnect
        # should request the whole unfinished file and reuse the small hits.
        bulk = bytes(range(256)) * 2048
        (resources / "demo/assets/bulk.bin").write_bytes(bulk)
        manifest = json.loads(demo_manifest.read_text(encoding="utf-8"))
        manifest["clientFiles"].append("assets/bulk.bin")
        demo_manifest.write_text(json.dumps(manifest), encoding="utf-8")
        with launch(server, "--bind", "127.0.0.1", "--port", "0", "--resources", config,
                    "--metrics-interval", "1", stdin=subprocess.PIPE, cwd=root) as host:
            transfer_port = port_for(host)
            with launch_client(headless, cache, transfer_port) as interrupted:
                deadline = time.monotonic() + 5
                while time.monotonic() < deadline:
                    sample = host.wait_for(r".* resources_tx=\d+/([1-9]\d{4,}) .*", timeout=5)
                    if 10_000 < int(sample[1]) < len(bulk):
                        break
                else:
                    raise RuntimeError("Did not observe an unfinished transfer")
                interrupted.child.kill()
                interrupted.child.wait(5)
            host_cache = cache / f"127.0.0.1_{transfer_port}"
            digest = hashlib.sha256(bulk).hexdigest()
            if (host_cache / digest).exists():
                raise RuntimeError("An unfinished download was written into the verified cache")
            with launch_client(headless, cache, transfer_port) as resumed:
                if ready(resumed, alternate=True) != len(bulk):
                    raise RuntimeError("Reconnect did not reuse verified cache entries")
            stop(host)
    print("Lua, adapter, host-isolated cache and state/input Sandbox passed")


if __name__ == "__main__":
    main()
