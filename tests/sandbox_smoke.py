import argparse
import time
from pathlib import Path

from headless_smoke import launch, player_id, port_for, stop


def expect_motion(observer, name):
    observer.wait_for(rf"animation {name} 0 0 0")
    moving = observer.wait_for(rf"animation {name} 1 ([0-9.e+-]+) ([0-9.e+-]+)")
    idle = observer.wait_for(rf"animation {name} 0 ([0-9.e+-]+) 0")
    if float(moving[2]) <= 0 or float(idle[1]) <= float(moving[1]):
        raise RuntimeError(f"Invalid movement for {name}: {moving[0]}, {idle[0]}")


def main():
    parser = argparse.ArgumentParser(description="Check multiplayer world replication through SDK examples")
    parser.add_argument("build_dir", type=Path)
    args = parser.parse_args()
    examples = args.build_dir.resolve() / "sdk/examples"
    with launch(examples / "mp_sandbox_server") as server:
        port = port_for(server)
        durable = server.wait_for(r"durable ([1-9]\d*)")[1]
        client_args = (examples / "mp_headless", "--sandbox", "127.0.0.1", port)
        with launch(*client_args, "observer") as observer, launch(*client_args, "driver") as driver:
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

            with launch(*client_args, "late") as late:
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
    print("Both Sandbox clients received movement, animation, spawn and despawn; late join saw the current world")


if __name__ == "__main__":
    main()
