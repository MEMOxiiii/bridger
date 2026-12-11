#!/usr/bin/env python3
"""Fetches the mapping inputs that are not git submodules, verifying pinned hashes.

Inputs (docs/adr/0007-mapping-data-sources.md):
  1. Java block states: generated locally by Mojang's official data generator from the
     26.4 server jar (SHA-1 from Mojang's launcher manifest). Requires Java 25+.
     The jar and its reports are never committed.
  2. Bedrock block palette (names, typed states, block version) for 26.70, from the
     GeyserMC/Geyser repository (MIT) at a pinned commit.
  3. Legacy (pre-1.13) block ids, from PrismarineJS/minecraft-data (MIT) at a pinned commit.
GeyserMC/mappings (Java <-> Bedrock mapping) is the git submodule sources/geyser-mappings.

    python tools/mapgen/fetch_sources.py        # writes tools/mapgen/sources/cache/ (gitignored)
"""

import hashlib
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
CACHE = HERE / "sources" / "cache"

JAVA_SERVER_URL = "https://piston-data.mojang.com/v1/objects/61082a6d523bb729ae1e775a0c3c74bdee576c27/server.jar"
JAVA_SERVER_SHA1 = "61082a6d523bb729ae1e775a0c3c74bdee576c27"  # Minecraft Java 26.4, from Mojang's manifest

GEYSER_COMMIT = "2f9088c2c962b17ac7dbbbe81b6f8cda3e257f4b"
PALETTE_URL = (f"https://raw.githubusercontent.com/GeyserMC/Geyser/{GEYSER_COMMIT}"
               "/core/src/main/resources/bedrock/block_palette.26_70.nbt")
PALETTE_SHA256 = "83dd32cb7d43d76d9968f32f255351e7695236a71eeb71c6462783b57583198d"

# Pre-1.13 numeric block ids (id:data) -> 1.13 block states, PrismarineJS/minecraft-data (MIT).
MCDATA_COMMIT = "dd01127457231e7da629d645b3c6738068018eb0"
LEGACY_URL = f"https://raw.githubusercontent.com/PrismarineJS/minecraft-data/{MCDATA_COMMIT}/data/pc/common/legacy.json"
LEGACY_SHA256 = "0d7aec9a3107a62e322f8839ea2b96d24e2945c461c7aa29c6a77f854609a2e9"


def download(url, dest, algo, expected):
    if dest.exists() and hashlib.new(algo, dest.read_bytes()).hexdigest() == expected:
        print(f"ok (cached)  {dest.name}")
        return
    print(f"downloading  {url}")
    data = urllib.request.urlopen(url, timeout=120).read()
    digest = hashlib.new(algo, data).hexdigest()
    if digest != expected:
        sys.exit(f"hash mismatch for {url}: {digest} != {expected}")
    dest.write_bytes(data)
    print(f"ok           {dest.name}")


def main():
    CACHE.mkdir(parents=True, exist_ok=True)
    download(PALETTE_URL, CACHE / "block_palette.26_70.nbt", "sha256", PALETTE_SHA256)
    download(LEGACY_URL, CACHE / "legacy.json", "sha256", LEGACY_SHA256)

    jar = CACHE / "server-26.4.jar"
    download(JAVA_SERVER_URL, jar, "sha1", JAVA_SERVER_SHA1)
    reports = CACHE / "java-26.4-generated"
    if not (reports / "reports" / "blocks.json").exists():
        print("running Mojang's data generator (reports only)...")
        subprocess.run(["java", "-DbundlerMainClass=net.minecraft.data.Main", "-jar", str(jar),
                        "--reports", "--output", str(reports)], cwd=CACHE, check=True,
                       stdout=subprocess.DEVNULL)
    # version.json (id, world_version = DataVersion) sits at the root of the server jar.
    with zipfile.ZipFile(jar) as z:
        (reports / "version.json").write_bytes(z.read("version.json"))
    print(f"ok           {reports / 'reports' / 'blocks.json'}")


if __name__ == "__main__":
    main()
