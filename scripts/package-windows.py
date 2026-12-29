#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Prepare a relocatable Windows x64 runtime from the validated native install."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import zipfile

DLL = re.compile(r"DLL Name:\s*(\S+)", re.IGNORECASE)


def dependencies(objdump, binary):
    result = subprocess.run([str(objdump), "-p", str(binary)],
                            check=True, capture_output=True, text=True,
                            errors="replace")
    return DLL.findall(result.stdout)


def copy_tree(source, destination):
    if source.is_dir():
        shutil.copytree(source, destination, dirs_exist_ok=True)


def build_runtime(prefix, root, destination):
    if destination.exists():
        raise RuntimeError(f"Refusing to reuse existing runtime directory: {destination}")
    destination.mkdir(parents=True)
    binary_dir = prefix / "bin"
    objdump = next((p for p in (binary_dir / "llvm-objdump.exe",
                               binary_dir / "objdump.exe") if p.is_file()), None)
    if objdump is None:
        raise RuntimeError("PE dependency inspector not installed")
    dlls = {p.name.lower(): p for p in binary_dir.glob("*.dll")}
    bin_out = destination / "bin"
    bin_out.mkdir()
    pending = []
    for name in ("rebuild-studio.exe", "rebuild-engine-smoke.exe", "rebuild-ui-smoke.exe"):
        source = binary_dir / name
        if not source.is_file():
            raise RuntimeError(f"Missing validated binary: {source}")
        shutil.copy2(source, bin_out / name)
        pending.append(source)

    # Native resources and plugins intentionally preserve their relative
    # locations: KoResourcePaths and KoJsonTrader resolve them from bin/../.
    native_plugins = prefix / "lib" / "kritaplugins"
    if not native_plugins.is_dir():
        raise RuntimeError("Missing native Krita plugins")
    plugin_out = destination / "lib" / "kritaplugins"
    copy_tree(native_plugins, plugin_out)
    pending += list(native_plugins.rglob("*.dll"))

    # Qt platform, codecs and SQL plugins are dynamically loaded. Take the
    # exact Qt plugin roots from the installed runtime, not another Qt version.
    query = binary_dir / "qmake6.exe"
    if not query.exists():
        query = binary_dir / "qmake.exe"
    qt_candidates = [prefix / "share" / "qt6" / "plugins",
                     prefix / "lib" / "qt6" / "plugins"]
    if query.exists():
        result = subprocess.run([str(query), "-query", "QT_INSTALL_PLUGINS"],
                                check=True, capture_output=True, text=True)
        qt_candidates.insert(0, Path(result.stdout.strip()))
    qt_plugins = next((p for p in qt_candidates if (p / "platforms" / "qwindows.dll").is_file()), None)
    if qt_plugins is None:
        raise RuntimeError("Missing Qt 6 Windows platform plugin")
    qt_out = destination / "lib" / "qt6" / "plugins"
    for category in ("platforms", "imageformats", "sqldrivers", "iconengines",
                     "styles", "platforminputcontexts", "tls", "networkinformation",
                     "generic", "platformthemes", "multimedia"):
        source = qt_plugins / category
        copy_tree(source, qt_out / category)
        pending += list(source.rglob("*.dll"))
    (bin_out / "qt.conf").write_text("[Paths]\nPrefix=..\nPlugins=lib/qt6/plugins\n",
                                      encoding="utf-8")

    # Collect the closed graph of imported DLLs in the validated prefix.
    # System libraries are resolved by Windows; missing non-system imports
    # are detected by the clean-PATH execution below.
    # Common runtime-loaded libraries may not appear in PE imports.
    for pattern in ("libssl-*.dll", "libcrypto-*.dll", "libsqlite3*.dll"):
        for source in binary_dir.glob(pattern):
            if not (bin_out / source.name).exists():
                shutil.copy2(source, bin_out / source.name)
                pending.append(source)
    visited = set()
    while pending:
        source = pending.pop()
        key = str(source).lower()
        if key in visited:
            continue
        visited.add(key)
        for dependency in dependencies(objdump, source):
            dep = dlls.get(dependency.lower())
            if dep is not None and not (bin_out / dep.name).exists():
                shutil.copy2(dep, bin_out / dep.name)
                pending.append(dep)
    for rel in ("share/krita", "share/color", "share/icc", "share/mime", "share/fonts",
                "share/fontconfig", "share/kservices6", "etc/fonts", "share/licenses",
                "share/locale/pt_BR", "share/locale/en_US"):
        copy_tree(prefix / rel, destination / rel)
    if not (destination / "share" / "krita").is_dir():
        raise RuntimeError("Native resource tree missing")
    for name in ("COPYING", "COPYING-CMAKE-SCRIPTS", "AUTHORS"):
        source = root / "upstream" / "krita" / name
        if source.is_file():
            shutil.copy2(source, destination / ("Krita-" + name))
    commit = subprocess.run(["git", "-C", str(root), "rev-parse", "HEAD"],
                            check=True, capture_output=True, text=True).stdout.strip()
    (destination / "SOURCE.txt").write_text(
        "Rebuild Studio and pinned Krita source / recipe:\n"
        f"https://github.com/SrTristeSad/Ibis-Rebuild-Windows/tree/{commit}\n"
        "See UPSTREAM.lock and scripts/msys2-recipe.\n"
        "Runtime DLL/plugin licenses: share/licenses.\n", encoding="utf-8")
    shutil.copy2(root / "UPSTREAM.lock", destination / "UPSTREAM.lock")


def verify_runtime(destination):
    env = dict(os.environ)
    for key in ("QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "KRITA_PLUGIN_PATH",
                "KIS_TEST_PREFIX_PATH", "QML2_IMPORT_PATH", "QML_IMPORT_PATH"):
        env.pop(key, None)
    windows = Path(env.get("SystemRoot", r"C:\Windows"))
    env["PATH"] = os.pathsep.join(map(str, (destination / "bin", windows / "System32", windows)))
    env["QT_QPA_PLATFORM"] = "offscreen"
    env["QT_FORCE_STDERR_LOGGING"] = "1"
    # The full suite already ran using the installed engine. Repeat key
    # groups after relocation, without the MSYS2 binary path.
    for binary, groups in (("rebuild-engine-smoke.exe", ("layers", "formats", "presets")),
                           ("rebuild-ui-smoke.exe", ("--list",))):
        for group in groups:
            command = [str(destination / "bin" / binary), group]
            result = subprocess.run(command, cwd=destination, env=env,
                                    capture_output=True, timeout=240)
            output = result.stdout + b"\n" + result.stderr
            print(output.decode("utf-8", errors="replace"), flush=True)
            if result.returncode or (group != "--list" and
                                     f"PASS {group}".encode() not in output.splitlines()):
                raise RuntimeError(f"Relocated runtime failed: {binary} {group}")
    for name in ("rebuild-engine-smoke.exe", "rebuild-ui-smoke.exe"):
        (destination / "bin" / name).unlink()


def archive_runtime(root, destination, output):
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED, compresslevel=4) as archive:
        for file in sorted(destination.rglob("*")):
            if file.is_file():
                archive.write(file, Path("RebuildStudio") / file.relative_to(destination))
        archive.writestr("LEIA-ME.txt",
                         "Extraia toda a pasta RebuildStudio. Execute RebuildStudio/bin/rebuild-studio.exe.\n"
                         "Nao e necessario instalar MSYS2. Para instalar atalhos e desinstalador, use o Setup.exe.\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--prefix", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--destination", type=Path, required=True)
    parser.add_argument("--archive", type=Path, required=True)
    args = parser.parse_args()
    build_runtime(args.prefix.resolve(), args.root.resolve(), args.destination.resolve())
    verify_runtime(args.destination.resolve())
    archive_runtime(args.root.resolve(), args.destination.resolve(), args.archive.resolve())
