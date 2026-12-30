Import("env")  # type: ignore  # noqa: F821  provided by PlatformIO

import os
import shutil
import subprocess


def _esptool_cmd():
    platform = env.PioPlatform()
    for pkg_name in ("tool-esptool", "tool-esptoolpy"):
        try:
            pkg = platform.get_package_dir(pkg_name)
        except Exception:
            pkg = None
        if not pkg:
            continue
        for candidate in (
            os.path.join(pkg, "esptool"),
            os.path.join(pkg, "esptool.py"),
        ):
            if os.path.isfile(candidate):
                if candidate.endswith(".py"):
                    return [env.subst("$PYTHONEXE"), candidate]
                return [candidate]
    return ["esptool"]


def merge_firmware(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    project_dir = env.subst("$PROJECT_DIR")
    release_dir = os.path.join(project_dir, "release")
    os.makedirs(release_dir, exist_ok=True)

    bootloader = os.path.join(build_dir, "bootloader.bin")
    partitions = os.path.join(build_dir, "partitions.bin")
    firmware = os.path.join(build_dir, "firmware.bin")
    merged = os.path.join(release_dir, "firmware-merged.bin")
    update_hex = os.path.join(release_dir, "firmware-update.hex")
    update_bin = os.path.join(release_dir, "firmware-update.bin")

    for src, name in (
        (bootloader, "bootloader.bin"),
        (partitions, "partitions.bin"),
        (firmware, "firmware.bin"),
        (firmware, "firmware-update.bin"),
    ):
        if os.path.isfile(src):
            shutil.copy2(src, os.path.join(release_dir, name))

    boot_app0 = None
    framework_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
    if framework_dir:
        candidate = os.path.join(framework_dir, "tools", "partitions", "boot_app0.bin")
        if os.path.isfile(candidate):
            boot_app0 = candidate
            shutil.copy2(candidate, os.path.join(release_dir, "boot_app0.bin"))

    if not (os.path.isfile(bootloader) and os.path.isfile(partitions) and os.path.isfile(firmware)):
        print("merge: missing binaries, skip")
        return

    cmd = _esptool_cmd() + [
        "--chip",
        "esp32s3",
        "merge-bin",
        "-o",
        merged,
        "--flash-mode",
        "keep",
        "--flash-freq",
        "80m",
        "--flash-size",
        "16MB",
        "0x0",
        bootloader,
        "0x8000",
        partitions,
    ]
    if boot_app0:
        cmd += ["0xe000", boot_app0]
    cmd += ["0x10000", firmware]

    print("Merging firmware:", " ".join(cmd))
    subprocess.check_call(cmd)
    shutil.copy2(merged, os.path.join(build_dir, "firmware-merged.bin"))
    print("Wrote", merged)

    # Intel HEX keeps address gaps, so flashing it does not write 0xFF over NVS
    # at 0x9000. The raw merged image pads that gap and erases saved config.
    hex_cmd = list(cmd)
    hex_cmd[hex_cmd.index("-o") + 1] = update_hex
    hex_cmd.extend(["--format", "hex"])
    print("Merging update image:", " ".join(hex_cmd))
    subprocess.check_call(hex_cmd)
    print("Wrote", update_hex)
    print("Wrote", update_bin)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_firmware)
