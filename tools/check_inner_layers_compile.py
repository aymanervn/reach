from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import check_architecture

ROOT = check_architecture.ROOT

PORTABLE_INCLUDE_RE = re.compile(
    r"/vc/tools/msvc/[^/]+/include$|/windows kits/10/include/[^/]+/ucrt$"
)

LANGUAGES = (
    (".cpp", ["/std:c++17", "/EHsc"]),
    (".c", []),
)


def portable_environment() -> dict[str, str]:
    kept = [
        entry
        for entry in os.environ.get("INCLUDE", "").split(";")
        if PORTABLE_INCLUDE_RE.search(entry.replace("\\", "/").rstrip("/").lower())
    ]
    environment = {
        name: value
        for name, value in os.environ.items()
        if name.upper() not in {"INCLUDE", "EXTERNAL_INCLUDE", "CL", "_CL_"}
    }
    environment["INCLUDE"] = ";".join(kept)
    return environment


def inner_sources(suffix: str) -> list[Path]:
    return sorted(
        path
        for layer in check_architecture.INNER_LAYERS
        for path in (ROOT / "src" / layer).rglob(f"*{suffix}")
    )


def compile_only(
    compiler: str, arguments: list[str], sources: list[Path], environment: dict[str, str]
) -> subprocess.CompletedProcess[str]:
    with tempfile.TemporaryDirectory() as directory:
        response = Path(directory) / "sources.rsp"
        response.write_text("\n".join(f'"{path}"' for path in sources), encoding="utf-8")
        return subprocess.run(
            [compiler, "/nologo", "/Zs", "/MP", "/utf-8", *arguments, f"@{response}"],
            cwd=directory,
            env=environment,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
        )


def sdk_is_hidden(compiler: str, environment: dict[str, str]) -> bool:
    with tempfile.TemporaryDirectory() as directory:
        standard = Path(directory) / "standard.cpp"
        native = Path(directory) / "native.cpp"
        standard.write_text("#include <vector>\n#include <math.h>\n", encoding="utf-8")
        native.write_text("#include <windows.h>\n", encoding="utf-8")
        flags = ["/std:c++17", "/EHsc"]
        return (
            compile_only(compiler, flags, [standard], environment).returncode == 0
            and compile_only(compiler, flags, [native], environment).returncode != 0
        )


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    generated = parser.parse_args().build.resolve() / "generated" / "include"

    compiler = shutil.which("cl")
    if compiler is None:
        print("cl was not found; run from a Visual Studio developer prompt")
        return 1
    if not (generated / "reach" / "protocol" / "version.h").is_file():
        print(f"{generated} has no generated headers; configure the build first")
        return 1

    environment = portable_environment()
    if not sdk_is_hidden(compiler, environment):
        print("The Windows SDK could not be hidden from the compiler, so nothing was checked")
        return 1

    includes = [f"/I{ROOT / 'include'}", f"/I{generated}", "/DUNICODE", "/D_UNICODE"]
    total = 0
    failed = False
    for suffix, flags in LANGUAGES:
        sources = inner_sources(suffix)
        if not sources:
            print(f"No {suffix} files were found in the inner layers")
            return 1
        result = compile_only(compiler, [*flags, *includes], sources, environment)
        total += len(sources)
        if result.returncode != 0:
            failed = True
            print("\n".join(line for line in result.stdout.splitlines() if "error" in line))

    if failed:
        print("The inner layers need more than the C++ standard library to compile")
        return 1
    print(f"{total} inner-layer files compile without the Windows SDK.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
