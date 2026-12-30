"""Exercise the system disk-image backend with an ephemeral fixture only.

No application launch, Mac login, Keychain read, user archive or hard-coded
passphrase. The passphrase goes only to hdiutil's standard input.
"""
from pathlib import Path
import os
import plistlib
import shutil
import subprocess
import tempfile


def test_private_library():
    root = Path(tempfile.mkdtemp(prefix="breathless-vault-test-")).resolve()
    image = root / "Sample.sparsebundle"
    mount = root / "Mounted"
    secret = os.urandom(32).hex().encode("ascii") + b"\0"
    mounted = False

    def disk(*arguments, password=False):
        result = subprocess.run(
            ["/usr/bin/hdiutil", *map(str, arguments)],
            input=secret if password else b"",
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=False,
            timeout=120,
        )
        if result.returncode:
            raise RuntimeError(result.stderr.decode(errors="replace").strip())
        return result.stdout

    try:
        disk("create", "-size", "192m", "-type", "SPARSEBUNDLE", "-fs", "APFS",
             "-volname", "Private fixture", "-encryption", "AES-256",
             "-stdinpass", image, password=True)
        status = plistlib.loads(disk("isencrypted", "-plist", image))
        assert status.get("encrypted"), list(status)
        for first in (True, False):
            mount.mkdir(exist_ok=True)
            output = disk("attach", "-nobrowse", "-noautoopen", "-mountpoint",
                          mount, "-stdinpass", "-plist", image, password=True)
            mounted = True
            mounted_paths = [entity.get("mount-point") for entity in
                             plistlib.loads(output)["system-entities"]]
            assert str(mount) in mounted_paths
            data = mount / "breathless.noindex" / "synthetic.txt"
            if first:
                data.parent.mkdir()
                data.write_text("synthetic")
            assert data.read_text() == "synthetic"
            disk("detach", mount)
            mounted = False
        print("Encrypted image creation, status, private writes, detach and reopen passed.")
    finally:
        if mounted or mount.is_mount():
            disk("detach", mount)
        if not mount.is_mount():
            shutil.rmtree(root)


if __name__ == "__main__":
    test_private_library()
