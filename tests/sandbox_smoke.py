import argparse
from contextlib import ExitStack
import time
from pathlib import Path

from headless_smoke import launch, player_id, port_for, stop
from udp_profile import UdpProfile


def expect_motion(observer, name):
    observer.wait_for(rf"animation {name} 0 0 0")
    moving = observer.wait_for(rf"animation {name} 1 ([0-9.e+-]+) ([0-9.e+-]+)")
    idle = observer.wait_for(rf"animation {name} 0 ([0-9.e+-]+) 0")
    if float(moving[2]) <= 0 or float(idle[1]) <= float(moving[1]):
        raise RuntimeError(f"Invalid movement for {name}: {moving[0]}, {idle[0]}")


def main():
    parser = argparse.ArgumentParser(description="Check multiplayer world replication through SDK examples")
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("--adapter", type=Path)
    parser.add_argument("--input", action="store_true")
    parser.add_argument("--impaired", action="store_true")
    parser.add_argument("--snapshot-hz", type=int, choices=(5, 10, 20), default=10)
    args = parser.parse_args()
    examples = args.build_dir.resolve() / "sdk/examples"
    server_options = ["--snapshot-hz", str(args.snapshot_hz)]
    if args.input:
        server_options.append("--input")
    with launch(examples / "mp_sandbox_server", *server_options) as server, ExitStack() as stack:
        port = port_for(server)
        durable = server.wait_for(r"durable ([1-9]\d*)")[1]
        if args.adapter:
            client_args = (examples / "game_adapter/mp_adapter_sandbox", args.adapter.resolve(), "127.0.0.1")
        else:
            client_args = (examples / "mp_headless", "--sandbox", "127.0.0.1")
        proxies = [stack.enter_context(UdpProfile(port)) for _ in range(2)] if args.impaired else []
        observer_port, driver_port = [proxy.port for proxy in proxies] if proxies else [port, port]
        with launch(*client_args, observer_port, "observer") as observer, \
             launch(*client_args, driver_port, "driver") as driver:
            observer_id = player_id(observer)
            driver_id = player_id(driver)
            if observer_id == driver_id:
                raise RuntimeError("Both clients received the same player ID")
            temporary = server.wait_for(r"temporary ([1-9]\d*)")[1]
            expect_motion(observer, "driver")
            expect_motion(driver, "observer")
            for client in (observer, driver):
                client.wait_for(rf"entity despawned {temporary}")
                if f"entity spawned {temporary} object 13" not in client.lines:
                    raise RuntimeError("An existing client missed the temporary object spawn")

            if args.impaired:
                samples = [line for line in server.lines if line.startswith("peer ")]
                if not samples:
                    raise RuntimeError("No server RTT sample during impairment")
                print("During impairment: " + samples[-1])
            for proxy in proxies:
                proxy.clean.set()
            if args.input:
                for client in (observer, driver):
                    if not any(line.startswith("input settled ") for line in client.lines):
                        client.wait_for(r"input settled \d+ [0-9.]+")
            with launch(*client_args, port, "late") as late:
                late_id = player_id(late)
                late.wait_for(rf"entity spawned {durable} object 42")
                owned = server.wait_for(rf"owned {late_id} ([1-9]\d*)")[1]
                observer.wait_for(rf"entity spawned {owned} object 30")
                late.child.kill()
                late.child.wait(5)

                started = time.monotonic()
                observer.wait_for(rf"entity despawned {owned}", timeout=12)
                if f"entity spawned {temporary} object 13" in late.lines:
                    raise RuntimeError("Late client saw a deleted entity")
                print(f"Timeout removed the late player's object in {time.monotonic() - started:.1f}s")
            observer.wait_success(15)
            driver.wait_success(15)
        stop(server)
        sync = next(line for line in server.lines if line.startswith("sync "))
        print(sync)
        values = dict(pair.split("=") for pair in sync.split()[1:])
        if not int(values["delta_packets"]) or not int(values["full_packets"]):
            raise RuntimeError("Sandbox did not send both full and delta snapshots")
        if args.impaired:
            seen = sum(proxy.seen for proxy in proxies)
            lost = sum(proxy.lost for proxy in proxies)
            reordered = sum(proxy.reordered for proxy in proxies)
            if not lost or not reordered:
                raise RuntimeError("UDP profile did not exercise loss and reordering")
            print(f"UDP profile dropped {lost}/{seen} datagrams and delivered {reordered} out of order")
    print("Both Sandbox clients received movement, animation, spawn and despawn; late join saw the current world")


if __name__ == "__main__":
    main()
