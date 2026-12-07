import argparse
import hashlib
import json
import re
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


def digest(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("tag")
    parser.add_argument("--repository", default="Efeumut0/gta6-vice-trainer")
    args = parser.parse_args()
    if not re.fullmatch(r"v\d+\.\d+\.\d+", args.tag):
        parser.error("Use a vMAJOR.MINOR.PATCH release tag")
    if not re.fullmatch(r"[\w.-]+/[\w.-]+", args.repository):
        parser.error("Expected owner/repository")

    root = Path(__file__).resolve().parents[1]
    version_file = root / "VERSION.txt"
    if version_file.read_text(encoding="utf-8").strip() != args.tag[1:]:
        parser.error("Tag and VERSION.txt must agree")
    build = root / "build"
    dist = root / "dist"
    dist.mkdir(exist_ok=True)
    package = {
        "mods/gta6-mod-sdk.dll": build / "sdk-input/Release/gta6-mod-sdk.dll",
        "mods/PlayerVitals.dll": build / "vice-reference/Release/PlayerVitals.dll",
        "mods/gta6-mod-sdk/GTA6ViceTrainer.dll": build / "cheat-source/Release/GTA6ViceTrainer.dll",
        "mods/gta6-mod-sdk/menu_focus.exe": build / "sdk-input/Release/menu_focus.exe",
        "INSTALL.txt": root / "cheat-source/INSTALL.txt",
        "Update.ps1": root / "scripts/Update.ps1",
        "ReleasePublicKey.xml": root / "scripts/ReleasePublicKey.xml",
        "VERSION.txt": version_file,
        "mods/gta6-mod-sdk/updater/Update.ps1": root / "scripts/Update.ps1",
        "mods/gta6-mod-sdk/updater/ReleasePublicKey.xml": root / "scripts/ReleasePublicKey.xml",
        "mods/gta6-mod-sdk/updater/VERSION.txt": version_file,
        "mods/gta6-mod-sdk/trainer-version.txt": version_file,
        "licenses/Trainer.txt": root / "cheat-source/LICENSE",
        "licenses/VictorySDK.txt": root / "sdk-input/LICENSE",
        "licenses/ViceHook.txt": root / "vice-reference/LICENSE",
        "licenses/ViceHook-Notices.txt": root / "vice-reference/NOTICE.txt",
        "licenses/NativeDB.txt": root / "vice-reference/data/LICENSE-nativedb",
    }
    package.update({f"licenses/{p.name}": p for p in (root / "licenses").iterdir() if p.is_file()})
    content = {path: source.read_bytes() for path, source in package.items()}
    content["mods/gta6-mod-sdk/external-window.txt"] = b""
    archive = dist / f"GTA6ViceTrainer-{args.tag}-win-x64.zip"
    with ZipFile(archive, "w", ZIP_DEFLATED) as zip_file:
        for path, data in content.items():
            zip_file.writestr(path, data)
    with ZipFile(archive) as zip_file:
        if zip_file.testzip() or any(zip_file.read(path) != data for path, data in content.items()):
            raise RuntimeError("Archive verification failed")
    manifest = {
        "schema": 1,
        "version": args.tag[1:],
        "platform": "windows-x64",
        "game_build": 1794606036,
        "archive": archive.name,
        "size": archive.stat().st_size,
        "sha256": digest(archive.read_bytes()),
        "url": f"https://github.com/{args.repository}/releases/download/{args.tag}/{archive.name}",
        "files": {path: digest(data) for path, data in content.items()},
    }
    (dist / "manifest.json").write_bytes((json.dumps(manifest, indent=2) + "\n").encode("utf-8"))
    print(archive)


if __name__ == "__main__":
    main()
