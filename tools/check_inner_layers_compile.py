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


PURE_INNER_LIBS = (
    "reach_support.lib",
    "reach_core.lib",
    "reach_services.lib",
    "reach_features.lib",
    "reach_composition.lib",
)


def inner_public_headers() -> list[Path]:
    return sorted(
        path
        for layer in check_architecture.INNER_LAYERS
        if (ROOT / "include" / "reach" / layer).is_dir()
        for path in (ROOT / "include" / "reach" / layer).rglob("*.h")
    )


def verify_standalone_inner_headers(
    compiler: str, includes: list[str], environment: dict[str, str]
) -> tuple[bool, int]:
    headers = inner_public_headers()
    if not headers:
        return False, 0
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        tus: list[Path] = []
        for idx, header in enumerate(headers):
            inc = header.relative_to(ROOT / "include").as_posix()
            tu = tmp / f"h_{idx:03d}.cpp"
            tu.write_text(f'#include "{inc}"\n', encoding="utf-8")
            tus.append(tu)
        result = compile_only(compiler, ["/std:c++17", "/EHsc", *includes], tus, environment)
        if result.returncode != 0:
            print("\n".join(line for line in result.stdout.splitlines() if "error" in line))
            return False, len(headers)
    return True, len(headers)


def find_inner_lib_dir(build_dir: Path, config: str | None) -> Path | None:
    candidates = [build_dir / config] if config else [build_dir, build_dir / "Debug", build_dir / "Release"]
    for candidate in candidates:
        if all((candidate / name).is_file() for name in PURE_INNER_LIBS):
            return candidate
    return None


def verify_pure_inner_link(compiler: str, lib_dir: Path, environment: dict[str, str]) -> bool:
    linker = shutil.which("link")
    if linker is None:
        print("link was not found; run from a Visual Studio developer prompt")
        return False

    is_debug = lib_dir.name.lower() == "debug" or (
        (lib_dir / "CMakeCache.txt").is_file()
        and "CMAKE_BUILD_TYPE:STRING=Debug"
        in (lib_dir / "CMakeCache.txt").read_text(encoding="utf-8", errors="ignore")
    )
    crt_flag = "/MDd" if is_debug else "/MD"

    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        stub = tmp / "stub.cpp"
        stub.write_text("int main() { return 0; }\n", encoding="utf-8")
        stub_obj = tmp / "stub.obj"
        compile_res = subprocess.run(
            [compiler, "/nologo", "/c", crt_flag, "/std:c++17", "/EHsc", str(stub), f"/Fo{stub_obj}"],
            cwd=directory,
            env=environment,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
        )
        if compile_res.returncode != 0:
            print(compile_res.stdout)
            return False

        rsp = tmp / "link.rsp"
        entries = [f'"{stub_obj}"'] + [f'/WHOLEARCHIVE:"{lib_dir / name}"' for name in PURE_INNER_LIBS]
        rsp.write_text("\n".join(entries), encoding="utf-8")
        link_res = subprocess.run(
            [linker, "/nologo", "/SUBSYSTEM:CONSOLE", f"/OUT:{tmp / 'pure_inner_smoke.exe'}", f"@{rsp}"],
            cwd=directory,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
        )
        if link_res.returncode != 0:
            print(link_res.stdout)
            return False
    return True


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--config", type=str, default=None)
    args = parser.parse_args()
    build_dir = args.build.resolve()
    generated = build_dir / "generated" / "include"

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

    headers_ok, header_count = verify_standalone_inner_headers(compiler, includes, environment)
    if not headers_ok:
        print("One or more public inner headers failed standalone compilation without the Windows SDK")
        return 1
    print(f"{header_count} public inner headers compile standalone without the Windows SDK.")

    lib_dir = find_inner_lib_dir(build_dir, args.config)
    if lib_dir is None:
        print(f"Inner-layer libraries not found under {build_dir}; build Debug or Release first")
        return 1
    if not verify_pure_inner_link(compiler, lib_dir, environment):
        print("Pure inner layers failed to link without Windows/adapter libraries")
        return 1
    print(f"Pure inner layers ({len(PURE_INNER_LIBS)} libs) link without Windows or adapters.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
