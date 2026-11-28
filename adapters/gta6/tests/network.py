import json
import shutil
import subprocess
import sys
import tempfile
import uuid
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tests"))
from headless_smoke import launch


def run(root, client, adapter_dll, mode):
    with launch(root / "gta6_server.exe", "0x1234567887654321", "2", "0", cwd=root) as server:
        port = server.wait_for(r"GTA VI server listening on UDP ([1-9]\d*)")[1]
        subprocess.run([client, port, mode, adapter_dll], cwd=root, timeout=35, check=True)
        if mode == "adapter":
            event = f"Local\\mp-adapter-ready-gta6-{uuid.uuid4().hex}"
            subprocess.run([client, adapter_dll, "127.0.0.1", port, "launcher-test", "--ready-event", event],
                           cwd=root, timeout=15, check=True)


def main():
    server, client, adapter_dll = map(Path, sys.argv[1:])
    adapter = Path(__file__).resolve().parent.parent
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        shutil.copyfile(server, root / server.name)
        for dll in server.parent.glob("*.dll"):
            shutil.copyfile(dll, root / dll.name)
        shutil.copyfile(adapter / "configs/resources.json", root / "resources.json")
        shutil.copytree(adapter / "resources", root / "resources")
        try:
            run(root, client, adapter_dll, "full")
            run(root, client, adapter_dll, "empty")
            config_file = root / "resources.json"
            config = json.loads(config_file.read_text(encoding="utf-8"))
            config["resources"].append("test_sync")
            config_file.write_text(json.dumps(config), encoding="utf-8")
            resource = root / "resources" / "test_sync"
            (resource / "server").mkdir(parents=True)
            (resource / "resource.json").write_text(json.dumps({
                "name": "test_sync", "version": "1.0.0", "apiVersion": 1,
                "server": ["server/main.lua"],
            }), encoding="utf-8")
            (resource / "server" / "main.lua").write_text(
                'assert(mp.commands.add("testteleport", function(player)\n'
                '    assert(player:teleport(1, 0, 0))\n'
                'end))\n',
                encoding="utf-8",
            )
            run(root, client, adapter_dll, "adapter")
        except Exception:
            for log in root.glob("*.log"):
                print(log.name, log.read_text(encoding="utf-8"), file=sys.stderr)
            raise


if __name__ == "__main__":
    main()
