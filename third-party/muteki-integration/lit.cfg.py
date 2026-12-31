import os
import shutil
import subprocess
import sys

import lit.formats

config.name = "Besta"
config.test_format = lit.formats.ShTest()
config.suffixes = [".test"]
config.excludes = ["Inputs"]

if not getattr(config, "llvm_tools_dir", None):
    lit_config.fatal("Configure LLVM with -DLLVM_ENABLE_BESTA_TESTS=ON first")

# Use this build's driver, linker and inspection tools, never a host Clang or
# stock ld.lld (which does not implement the armelf_besta emulation).
for tool in ("clang", "ld.lld", "llvm-readelf", "FileCheck"):
    if not shutil.which(tool, path=config.llvm_tools_dir):
        lit_config.fatal(f"Missing {tool} in {config.llvm_tools_dir}; build check-besta")
config.environment["PATH"] = os.pathsep.join(
    [config.llvm_tools_dir, config.environment["PATH"]]
)
config.environment["LC_ALL"] = "C"


def find(tool):
    path = shutil.which(tool, path=config.environment["PATH"])
    return os.path.abspath(path) if path else None


# Probe at test time so changing PATH does not require reconfiguring LLVM.
if find("arm-none-bestaeabi-gcc") and find("arm-none-bestaeabi-ld"):
    config.available_features.add("muteki-sdk")
if find("arm-none-bestaeabi-g++"):
    config.available_features.add("muteki-cxx")
converter = find("elf2bestape")
if converter:
    config.available_features.add("elf2bestape")
qemu = find(os.environ.get("QEMU_ARM", "qemu-arm"))
if qemu:
    config.available_features.add("qemu-arm")
    config.substitutions.append(("%qemu", f'"{qemu}"'))

# A pip/uv installation of the converter already has pyelftools and pefile.
# Preserve the Python symlink so the interpreter uses the right virtualenv.
python = sys.executable
if "BESTA_PYTHON" in os.environ:
    python = find(os.environ["BESTA_PYTHON"])
    if not python:
        lit_config.fatal("BESTA_PYTHON does not name an executable interpreter")
elif converter:
    bindir = os.path.dirname(os.path.realpath(converter))
    python = find(os.path.join(bindir, "python")) or python

for feature, module in (
    ("pyelftools", "elftools"),
    ("pefile", "pefile"),
    ("unicorn", "unicorn"),
):
    probe = subprocess.run(
        [python, "-B", "-c", f"import {module}"],
        env=config.environment,
        stderr=subprocess.DEVNULL,
    )
    if probe.returncode == 0:
        config.available_features.add(feature)

config.substitutions.extend(
    [
        ("%clang", "clang --target=arm-besta-none-eabi"),
        ("%gcc", "arm-none-bestaeabi-gcc"),
        ("%gxx", "arm-none-bestaeabi-g++"),
        ("%verify", f'"{python}" -B %S/Inputs/verify.py'),
        ("%run_applet", f'"{python}" -B %S/Inputs/run-applet.py'),
    ]
)
