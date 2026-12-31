# SPDX-License-Identifier: AGPL-3.0-only
"""Stage a native RevE IDF build for offline inspection. Never opens USB."""
from pathlib import Path
import argparse
import shutil
import subprocess
import sys
import json


def stage(build, output):
    project = json.loads((build / "project_description.json").read_text(encoding="utf-8"))
    if project["target"] != "esp32s3" or project["project_name"] != "arduino-lib-builder":
        raise ValueError("Wrong target or OTA application identity")
    target = output / "out/gen2-reve"
    target.mkdir(parents=True, exist_ok=True)
    for name, source in (("firmware.bin", project["app_bin"]),
                         ("partitions.bin", "partition_table/partition-table.bin"),
                         ("bootloader.bin", "bootloader/bootloader.bin")):
        shutil.copyfile(build / source, target / name)
    package = output / f"Thymos_OS_Gen2_RevE_v{project['project_version']}_USB.zip"
    flasher = Path(__file__).with_name("flash_gen2.py")
    subprocess.run([sys.executable, flasher, "pack", target, build / "ota_data_initial.bin", package], check=True)
    subprocess.run([sys.executable, flasher, "check", package], check=True)
    return package


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("build", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    print(stage(args.build.resolve(), args.output.resolve()))
