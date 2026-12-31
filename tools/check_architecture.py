from __future__ import annotations

import importlib.util
import io
import re
import subprocess
import sys
import tokenize
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

SOURCE_EXTENSIONS = {".c", ".cc", ".cpp", ".h", ".hpp"}

RED = "\033[31m"
GREEN = "\033[32m"
YELLOW = "\033[33m"
RESET = "\033[0m"

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.MULTILINE)

UNREADABLE_INCLUDE_RE = re.compile(
    r'^\s*#\s*(?:include\s*[^\s<"]|include_next\b|import\b).*$', re.MULTILINE
)

TARGET_LINK_LIBRARIES_RE = re.compile(
    r"target_link_libraries\s*\(\s*([A-Za-z0-9_:\-\.]+)\s+(.+?)\)",
    re.IGNORECASE | re.DOTALL,
)

ADD_EXECUTABLE_RE = re.compile(
    r"add_executable\s*\(\s*([A-Za-z0-9_:\-\.]+)\s+(.+?)\)",
    re.IGNORECASE | re.DOTALL,
)

CMAKE_SCOPE_KEYWORDS = {
    "PUBLIC",
    "PRIVATE",
    "INTERFACE",
    "debug",
    "optimized",
    "general",
}

ALLOWED_SRC_LAYER_DIRS = {

    "core",
    "protocol",
    "ports",
    "services",
    "features",
    "adapters",
    "composition",
    "tools",
    "apps",

    "support",
}

ALLOWED_INCLUDE_LAYER_DIRS = {

    "core",
    "protocol",
    "ports",
    "services",
    "features",
    "adapters",
    "composition",
    "tools",
    "apps",

    "support",
}

ALLOWED_LAYER_DEPENDENCIES: dict[str, set[str]] = {

    "core": {"support"},
    "protocol": {"core", "support"},
    "ports": {"core", "protocol", "support"},
    "services": {"ports", "protocol", "core", "support"},
    "features": {"services", "ports", "protocol", "core", "support"},
    "adapters": {"ports", "protocol", "core", "support"},
    "composition": {
        "features",
        "services",
        "adapters",
        "ports",
        "protocol",
        "core",

        "support",
    },
    "tools": {
        "composition",
        "adapters",
        "features",
        "services",
        "ports",
        "protocol",
        "core",

        "support",
    },

    "apps": {
        "features",
        "services",
        "adapters",
        "ports",
        "protocol",
        "core",
        "support",
    },

    "support": set(),
    "tests": {
        "composition",
        "apps",
        "features",
        "services",
        "ports",
        "protocol",
        "core",
        "support",
        "adapters",
    },
}

INNER_LAYERS = {
    "support",
    "core",
    "protocol",
    "ports",
    "services",
    "features",
    "composition",
}
OUTER_LAYERS = {
    "apps",
    "adapters",
    "tools",
    "tests",
}
WINDOWS_ALLOWED_LAYERS = OUTER_LAYERS

EXACT_TARGET_LAYERS = {
    "reach_support": "support",
    "reach_core": "core",
    "reach_protocol": "protocol",
    "reach_services": "services",
    "reach_features": "features",
    "reach_windows_support": "adapters",
    "reach_windows_service_core": "adapters",
    "reach_windows_config": "adapters",
    "reach_windows_adapters": "adapters",
    "reach_windows_deploy": "adapters",
    "reach_composition": "composition",
    "reach": "tools",
    "reach_settings": "apps",
    "reach_settings_feature": "apps",
    "reach_settings_feature_tests": "tests",
    "reachctl": "tools",
    "reach_service": "tools",
    "reach_uwp": "tools",
    "reach_menu": "tools",
    "reach_installer": "tools",
    "uninstall_reach": "tools",
    "reach_elevate": "tools",
    "reach_update_helper": "tools",
    "reach_tray_probe": "tools",
    "reach_desktop_probe": "tools",
}

TARGET_LAYER_PATTERNS: list[tuple[re.Pattern[str], str]] = [
    (re.compile(r"(^|::|_|-)(support)(_|-|$)", re.IGNORECASE), "support"),
    (
        re.compile(r"(^|::|_|-)(core|domain|entity|entities)(_|-|$)", re.IGNORECASE),
        "core",
    ),
    (
        re.compile(r"(^|::|_|-)(protocol|protocols|ipc)(_|-|$)", re.IGNORECASE),
        "protocol",
    ),
    (
        re.compile(r"(^|::|_|-)(port|ports|boundary|boundaries)(_|-|$)", re.IGNORECASE),
        "ports",
    ),
    (
        re.compile(r"(^|::|_|-)(service|services)(_|-|$)", re.IGNORECASE),
        "services",
    ),
    (
        re.compile(r"(^|::|_|-)(composition|compositionroot)(_|-|$)", re.IGNORECASE),
        "composition",
    ),
    (
        re.compile(
            r"(^|::|_|-)(feature|features|usecase|usecases|interactor|interactors)(_|-|$)",
            re.IGNORECASE,
        ),
        "features",
    ),
    (
        re.compile(
            r"(^|::|_|-)(adapter|adapters|gateway|gateways|presenter|presenters|controller|controllers)(_|-|$)",
            re.IGNORECASE,
        ),
        "adapters",
    ),
    (
        re.compile(
            r"(^|::|_|-)(platform|win32|windows|linux|macos|os)(_|-|$)", re.IGNORECASE
        ),
        "adapters",
    ),
    (re.compile(r"(^|::|_|-)(tool|tools|cli)(_|-|$)", re.IGNORECASE), "tools"),
    (re.compile(r"(^|::|_|-)(test|tests|testing)(_|-|$)", re.IGNORECASE), "tests"),
]

INNER_LAYER_SYSTEM_HEADERS = {
    "algorithm",
    "array",
    "assert.h",
    "atomic",
    "chrono",
    "cmath",
    "cstddef",
    "cstdlib",
    "cstring",
    "deque",
    "filesystem",
    "float.h",
    "fstream",
    "initializer_list",
    "iterator",
    "limits",
    "math.h",
    "memory",
    "new",
    "stdarg.h",
    "stddef.h",
    "stdint.h",
    "stdio.h",
    "stdlib.h",
    "string",
    "string.h",
    "time.h",
    "utility",
    "vector",
}

THREADING_SYSTEM_HEADERS = {
    "condition_variable",
    "mutex",
    "thread",
}

THREADING_ALLOWED_INNER_LAYERS = {
    "support",
    "services",
}

WINDOWS_TOKEN_PATTERNS = [
    r"\bHWND\b",
    r"\bHICON\b",
    r"\bHBITMAP\b",
    r"\bHDC\b",
    r"\bHMODULE\b",
    r"\bHHOOK\b",
    r"\bHRESULT\b",
    r"\bIUnknown\b",
    r"\bIDWrite\w*\b",
    r"\bID2D1\w*\b",
    r"\bIDComposition\w*\b",
    r"\bDWRITE_[A-Z0-9_]+\b",
    r"\bSetCapture\b",
    r"\bReleaseCapture\b",
    r"\bGetCapture\b",
    r"\bSetWindowsHookEx[A-Z]?\b",
    r"\bUnhookWindowsHookEx\b",
    r"\bWindowFromPoint\b",
    r"\bPathFindFileNameW\b",
    r"\b__declspec\b",
    r"\b_{1,2}(?:stdcall|cdecl|fastcall|vectorcall|thiscall)\b",
    r"\b(?:WINAPI|WINAPIV|APIENTRY|CALLBACK|STDMETHODCALLTYPE)\b",
    r"#\s*pragma\s+comment\b",
    r"\b__pragma\b",
]

STRING_OR_CHAR_RE = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'')

WIDE_TEXT_LAYERS = INNER_LAYERS - {"protocol"}

WIDE_TEXT_RE = re.compile(r'\bL""|\bwchar_t\b|\bwcs\w+|\bv?swprintf\w*|\bwmem\w+')

NATIVE_CALL_RE = re.compile(r"\b(?=\w*[A-Z])(?=\w*[a-z])(?!reach_)[A-Za-z_]\w*(?=\s*\()")

TEMPLATE_PARAMETER_RE = re.compile(r"\b(?:typename|class)\s+(\w+)|\(\s*\*\s*(\w+)\s*\)\s*\(")

PUBLIC_INNER_FORBIDDEN_TOKEN_PATTERNS: dict[str, list[str]] = {
    "support": [
        r"\bController\b",
        r"\bPresenter\b",
        r"\bView(Model)?\b",
        r"\bRepository\b",
        r"\bSql\w*\b",
        r"\bHttp\w*\b",
        r"\bJson\w*\b",
        r"\bXml\w*\b",
        r"\bWindow\w*\b",
        r"\bWidget\w*\b",
    ],
    "core": [
        r"\bController\b",
        r"\bPresenter\b",
        r"\bView(Model)?\b",
        r"\bRepository(Impl|Implementation)?\b",
        r"\bGateway(Impl|Implementation)?\b",
        r"\bSql\w*\b",
        r"\bDatabase\b",
        r"\bDb\b",
        r"\bHttp\w*\b",
        r"\bJson\w*\b",
        r"\bXml\w*\b",
        r"\bWindow\w*\b",
        r"\bWidget\w*\b",
        r"\bScreen\b",
        r"\bButton\b",
        r"\bMouse\b",
        r"\bKeyboard\b",
    ],
    "ports": [
        r"\bController\b",
        r"\bPresenter\b",
        r"\bView(Model)?\b",
        r"\bRepositoryImpl\b",
        r"\bGatewayImpl\b",
        r"\bSql\w*\b",
        r"\bDatabase\b",
        r"\bDbConnection\b",
        r"\bHttpClient\b",
        r"\bWin32\b",
        r"\bWindows\b",
        r"\bNative(Window|Handle|View|Widget)\b",
        r"\bWindow\w*\b",
        r"\bWidget\w*\b",
    ],
    "features": [
        r"\bController\b",
        r"\bPresenterImpl\b",
        r"\bView(Model)?Impl\b",
        r"\bRepositoryImpl\b",
        r"\bGatewayImpl\b",
        r"\bSql\w*\b",
        r"\bDatabase\b",
        r"\bDbConnection\b",
        r"\bHttpClient\b",
        r"\bWin32\b",
        r"\bWindows\b",
        r"\bWindow\w*\b",
        r"\bWidget\w*\b",
    ],
}

PUBLIC_INNER_WARNING_TOKEN_PATTERNS: dict[str, list[str]] = {
    "ports": [
        r"\buintptr_t\b",
        r"\bintptr_t\b",
        r"\bnative_handle\b",
        r"\bsurface_handle\b",
    ],
}

PUBLIC_C_ABI_LAYERS = {"support", "core", "protocol", "ports", "services"}

PUBLIC_FORBIDDEN_STL_HEADERS = {
    "algorithm",
    "array",
    "atomic",
    "chrono",
    "condition_variable",
    "deque",
    "filesystem",
    "fstream",
    "initializer_list",
    "iterator",
    "limits",
    "memory",
    "mutex",
    "new",
    "string",
    "thread",
    "utility",
    "vector",
}

PUBLIC_INNER_FORBIDDEN_INCLUDE_PATTERNS = [
    r"(^|/)(windows|win32|d2d|dwrite|dxgi|dcomp)(/|\.|$)",
    r"(^|/)(sqlite|mysql|postgres|pqxx|odbc)(/|\.|$)",
    r"(^|/)(curl|boost/asio|asio|httplib)(/|\.|$)",
    r"(^|/)(nlohmann|rapidjson|jsoncpp)(/|\.|$)",
    r"(^|/)(qt|gtk|wx|imgui|sdl)(/|\.|$)",
]

INTERFEATURE_ROUTES_SEAM = "src/composition/interfeature_routes.cpp"

CALLED_SYMBOL_RE = re.compile(r"\b(reach_[a-z0-9_]+)\s*\(")

FEATURE_PORT_RE = re.compile(r"\breach_(?!text_measure_port\b)\w+_port\b(?!\.h)")

POSITIONAL_TABLE_RE = re.compile(r"\b(reach_\w+_ops)\s+\w+(?:\[\w*\])?\s*=\s*\{\s*[^}\s]")

SHELL_WINDOW_RE = re.compile(r"WorkerW|Progman", re.IGNORECASE)

COMPOSITION_ROOT_SEAM = "src/composition/composition_root.cpp"

GRAPHICS_OWNERS = ("src/adapters/windows/render_d2d/",)

GRAPHICS_TOOL_OWNERS = ("src/tools/reach_setup/setup_ui.cpp",)

GRAPHICS_HEADER_RE = re.compile(
    r"(?:^|/)(?:d2d1|dwrite|dcomp|dcomptypes|windows\.ui\.composition)[\w.]*$", re.IGNORECASE
)

GRAPHICS_TOKEN_RE = re.compile(
    r"\b(?:ID2D1|D2D1|IDWrite|DWRITE_|DWrite|IDComposition|DCOMPOSITION_|DComposition)\w*"
    r"|\bUI::Composition\b"
)


FEATURE_ACTION_ENUM_RE = re.compile(r"REACH_[A-Z_]+_POINTER_ACTION_[A-Z_]+")

FEATURE_ACTION_POLICY_ALLOWED: set[str] = set()

GENERIC_SURFACE_LOOPS = (
    ("src/composition/host_lifecycle.cpp", "reach_host_create_registered_features", "lifecycle"),
    (
        "src/composition/host_surfaces.cpp",
        "reach_host_create_registered_surface_ports",
        "surface creation",
    ),
    ("src/composition/host_surfaces.cpp", "reach_host_init_layout", "layout"),
    ("src/composition/host_update.cpp", "reach_host_finish_surface_presentations", "presentation"),
    ("src/composition/host_pointer.cpp", "reach_host_pointer_order", "input"),
    ("src/composition/host_update.cpp", "reach_host_frame_surfaces", "frame"),
)

SURFACE_TABLE_LOOP_RE = re.compile(
    r"for\s*\([^;]*;[^;]*<\s*host\s*->\s*surface_count\s*;[^)]*\)"
)

FEATURE_REGISTRY_SEAM = "src/composition/feature_registry.cpp"

COMPOSITION_FEATURE_SEAMS = {
    FEATURE_REGISTRY_SEAM,
    INTERFEATURE_ROUTES_SEAM,
}




LEGACY_FEATURE_RUNTIME_RE = re.compile(
    r"\b(reach_surface_desc|surface_descs|frame_priority)\b"
)

FEATURE_RUNTIME_STRUCT_RE = re.compile(
    r"typedef\s+struct\s+reach_feature_runtime\s*\{(?P<body>.*?)"
    r"\}\s*reach_feature_runtime\s*;",
    re.DOTALL,
)

TYPED_CAPSULE_ALIAS_RE = re.compile(r"\b\w+_capsule\s*;")

PROCESS_START_RE = re.compile(
    r"(?:ShellExecute(?:Ex)?[AW]?|CreateProcess(?:AsUser|WithToken|WithLogon)?[AW]?|"
    r"WinExec|_w?system|ActivateApplication)\s*\("
)

PROCESS_START_OWNERS = {
    "src/adapters/windows/user_launch_win32.cpp",
    "src/adapters/windows/shell_registration_win32.cpp",
    "src/adapters/windows/startup_apps_win32.cpp",
    "src/adapters/windows/watchdog_retirement_win32.cpp",
    "src/adapters/windows/deploy/deploy_processes_win32.cpp",
    "src/adapters/windows/windows_update_wua.cpp",
    "src/adapters/windows/window_management/window_manager_win32.cpp",
    "src/apps/settings/app/settings_app.cpp",
    "src/tools/reachctl/reachctl_session_commands.cpp",
    "src/tools/reach_setup/installer_main.cpp",
    "src/tools/reach_setup/uninstaller_main.cpp",
}

IMMUTABLE_RUNTIME_FIELDS = (
    "id",
    "key",
    "capsule_owner",
    "lifecycle",
    "capsule_ops",
    "surface_ops",
    "pointer_flags",
    "shadow",
    "behavior_flags",
    "redraw_on",
    "plane",
    "layer",
    "window_flags",
    "dismiss",
    "dismiss_guard_surface",
    "opening_origin",
    "layout_anchor",
    "frame_priority",
    "toggle_events",
    "routed_events",
    "window_events",
    "refresh_world_before_event",
    "frame",
)

@dataclass(frozen=True)
class Include:
    delimiter: str
    value: str

def rel(path: Path) -> str:
    return path.relative_to(ROOT).as_posix()

def read(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="ignore") if path.exists() else ""

def is_source(path: Path) -> bool:
    return path.suffix.lower() in SOURCE_EXTENSIONS

def iter_source_files() -> list[Path]:
    paths: list[Path] = []
    for base in ("include", "src", "tests"):
        root = ROOT / base
        if root.exists():
            paths.extend(
                path for path in root.rglob("*") if path.is_file() and is_source(path)
            )
    return paths

def iter_cmake_files() -> list[Path]:
    return [
        p
        for p in ROOT.rglob("CMakeLists.txt")
        if not any(part.startswith(".") for part in p.relative_to(ROOT).parts)
    ]

def layer_for_path(path: Path) -> str | None:
    relative = rel(path)

    if relative.startswith("include/reach/"):
        parts = relative.split("/")
        if len(parts) >= 3:
            layer = parts[2]
            if layer in ALLOWED_INCLUDE_LAYER_DIRS:
                return layer

    if relative.startswith("src/"):
        parts = relative.split("/")
        if len(parts) >= 2:
            layer = parts[1]
            if layer in ALLOWED_SRC_LAYER_DIRS:
                return layer

    if relative.startswith("tests/"):
        return "tests"

    return None

def layer_for_reach_include(include: str) -> str | None:
    if not include.startswith("reach/"):
        return None

    parts = include.split("/")
    if len(parts) < 2:
        return None

    layer = parts[1]
    if layer in ALLOWED_INCLUDE_LAYER_DIRS:
        return layer
    return None

def resolve_local_include(source: Path, include: str) -> Path | None:
    candidates = [
        source.parent / include,
        ROOT / include,
        ROOT / "include" / include,
        ROOT / "src" / include,
    ]

    for candidate in candidates:
        if candidate.exists() and candidate.is_file():
            return candidate.resolve()

    return None

def layer_for_include(source: Path, include: Include) -> str | None:
    reach_layer = layer_for_reach_include(include.value)
    if reach_layer is not None:
        return reach_layer

    resolved = resolve_local_include(source, include.value)
    if resolved is not None:
        return layer_for_path(resolved)

    return None

def includes_from(text: str) -> list[Include]:
    return [Include(delimiter, value) for delimiter, value in INCLUDE_RE.findall(text)]


def concrete_feature_headers() -> dict[str, str]:
    source_root = ROOT / "src" / "features"
    include_root = ROOT / "include" / "reach" / "features"
    if not source_root.exists() or not include_root.exists():
        return {}

    headers: dict[str, str] = {}
    for feature_dir in source_root.iterdir():
        if not feature_dir.is_dir() or feature_dir.name == "common":
            continue
        header = include_root / f"{feature_dir.name}.h"
        if header.exists():
            headers[f"reach/features/{header.name}"] = feature_dir.name
    return headers


def concrete_feature_symbols(headers: dict[str, str]) -> dict[str, str]:
    symbols: dict[str, str] = {}
    for include, feature in headers.items():
        header = ROOT / "include" / include
        for symbol in re.findall(r"\b(reach_[a-z0-9_]+)\s*\(", strip_comments(read(header))):
            symbols[symbol] = feature
    return symbols

def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)
    return re.sub(r"//.*", "", text)

def is_public_header(path: Path) -> bool:
    return rel(path).startswith("include/reach/") and path.suffix.lower() in {
        ".h",
        ".hpp",
    }

def target_layer(target: str) -> str | None:
    simplified = target.split("/")[-1]
    if simplified in EXACT_TARGET_LAYERS:
        return EXACT_TARGET_LAYERS[simplified]
    for pattern, layer in TARGET_LAYER_PATTERNS:
        if pattern.search(simplified):
            return layer
    return None

def cmake_tokens(body: str) -> list[str]:
    body = re.sub(r"#.*", "", body)
    raw = re.split(r"[\s\n\r\t]+", body.strip())
    return [
        token.strip('"')
        for token in raw
        if token and token not in CMAKE_SCOPE_KEYWORDS and not token.startswith("$<")
    ]

def validate_layer_directories() -> list[str]:
    violations: list[str] = []

    src_root = ROOT / "src"
    if src_root.exists():
        for path in src_root.iterdir():
            if path.is_dir() and path.name not in ALLOWED_SRC_LAYER_DIRS:
                violations.append(f"{rel(path)}: unexpected source layer directory")
            elif path.is_file() and is_source(path):
                violations.append(
                    f"{rel(path)}: source file must live inside a layer folder"
                )

    include_root = ROOT / "include" / "reach"
    if include_root.exists():
        for path in include_root.iterdir():
            if path.is_dir() and path.name not in ALLOWED_INCLUDE_LAYER_DIRS:
                violations.append(
                    f"{rel(path)}: unexpected public include layer directory"
                )
            elif path.is_file() and is_source(path):
                violations.append(
                    f"{rel(path)}: header must live inside a layer folder"
                )

    return violations

def validate_imports(path: Path, text: str) -> list[str]:
    violations: list[str] = []
    source_layer = layer_for_path(path)
    relative = rel(path)

    if source_layer is None:
        return violations

    allowed = ALLOWED_LAYER_DEPENDENCIES[source_layer]

    for include in includes_from(text):
        imported_layer = layer_for_include(path, include)
        if imported_layer is None:
            continue
        if imported_layer == source_layer:
            continue
        if include.value.startswith("../") and source_layer != "tests":
            violations.append(
                f"{relative}: {include.value} is private to {imported_layer}; use its public header"
            )
            continue
        if imported_layer not in allowed:
            violations.append(
                f"{relative}: {source_layer} must not include {imported_layer} "
                f"dependency {include.value}"
            )

    return violations

def validate_windows_boundary(path: Path, text: str) -> list[str]:
    violations: list[str] = []
    source_layer = layer_for_path(path)
    relative = rel(path)

    if source_layer is None or source_layer in WINDOWS_ALLOWED_LAYERS:
        return violations

    scan_text = strip_comments(text)
    for pattern in WINDOWS_TOKEN_PATTERNS:
        if re.search(pattern, scan_text):
            violations.append(
                f"{relative}: {source_layer} must not use Windows/native token {pattern}"
            )

    return violations

def validate_inner_includes(path: Path, text: str) -> list[str]:
    source_layer = layer_for_path(path)
    if source_layer not in INNER_LAYERS:
        return []

    relative = rel(path)
    violations = [
        f"{relative}: {source_layer} must name its include directly: {match.group(0).strip()}"
        for match in UNREADABLE_INCLUDE_RE.finditer(text)
    ]
    for include in includes_from(text):
        if layer_for_include(path, include) is not None:
            continue
        if include.value in INNER_LAYER_SYSTEM_HEADERS:
            continue
        if include.value in THREADING_SYSTEM_HEADERS:
            if source_layer in THREADING_ALLOWED_INNER_LAYERS:
                continue
            violations.append(
                f"{relative}: {source_layer} must not include <{include.value}>; "
                "threading primitives belong in support, services, or adapters"
            )
            continue
        violations.append(
            f"{relative}: {source_layer} must not include {include.value}; only Reach headers "
            "and INNER_LAYER_SYSTEM_HEADERS are allowed outside adapters"
        )
    return violations

def validate_inner_native_calls(path: Path, text: str) -> list[str]:
    source_layer = layer_for_path(path)
    if source_layer not in INNER_LAYERS:
        return []

    scan_text = STRING_OR_CHAR_RE.sub('""', strip_comments(text))
    parameters = {
        name for match in TEMPLATE_PARAMETER_RE.findall(scan_text) for name in match if name
    }
    names = sorted(set(NATIVE_CALL_RE.findall(scan_text)) - parameters)
    return [
        f"{rel(path)}: {source_layer} must not declare or call native function {name}; "
        "go through a port"
        for name in names
    ]

def validate_wide_text(path: Path, text: str) -> list[str]:
    source_layer = layer_for_path(path)
    if source_layer not in WIDE_TEXT_LAYERS:
        return []

    scan_text = STRING_OR_CHAR_RE.sub('""', strip_comments(text))
    return [
        f"{rel(path)}: {source_layer} must not use wide text {found}; wchar_t is not 16-bit "
        'everywhere, use u"" literals and reach_format_utf16'
        for found in sorted(set(WIDE_TEXT_RE.findall(scan_text)))
    ]

def validate_composition_root(path: Path, text: str) -> list[str]:
    relative = rel(path).replace("\\", "/")
    if layer_for_path(path) != "composition" or relative == COMPOSITION_ROOT_SEAM:
        return []

    return [
        f"{relative}: {include.value} is allowed only in {COMPOSITION_ROOT_SEAM}; "
        "use the port passed through reach_host_dependencies"
        for include in includes_from(text)
        if layer_for_include(path, include) == "adapters"
    ]

def validate_graphics_owners(path: Path, text: str) -> list[str]:
    relative = rel(path).replace("\\", "/")
    if (
        layer_for_path(path) == "tests"
        or relative.startswith(GRAPHICS_OWNERS)
        or relative in GRAPHICS_TOOL_OWNERS
    ):
        return []

    found = {
        include.value for include in includes_from(text) if GRAPHICS_HEADER_RE.search(include.value)
    }
    found.update(
        GRAPHICS_TOKEN_RE.findall(STRING_OR_CHAR_RE.sub('""', strip_comments(text)))
    )
    return [
        f"{relative}: {name} belongs to the renderer; draw through reach_render_backend_port"
        for name in sorted(found)
    ]

def validate_capsule_state_encapsulation(path: Path, text: str) -> list[str]:
    """Feature capsule state is compiler-enforced const outside the feature:
    the internal mutable accessors (reach_<f>_state_mut) must never appear
    outside src/features/. A hit means someone re-opened the hole the
    class-driven capsule interface closed."""
    violations: list[str] = []
    relative = rel(path)
    if relative.replace("\\", "/").startswith("src/features/"):
        return violations
    scan_text = strip_comments(text)
    if re.search(r"\b\w+_state_mut\s*\(", scan_text):
        violations.append(
            f"{relative}: capsule state must stay const outside src/features/ "
            f"(found a *_state_mut( accessor use)"
        )
    return violations

def feature_owner_for_path(path: Path, headers: dict[str, str]) -> str | None:
    relative = rel(path).replace("\\", "/")
    if relative.startswith("src/features/"):
        parts = relative.split("/")
        if len(parts) >= 3 and parts[2] != "common":
            return parts[2]
    if relative.startswith("include/reach/features/"):
        include = relative.removeprefix("include/")
        return headers.get(include)
    return None


def validate_feature_peer_dependencies(
    path: Path, text: str, headers: dict[str, str], symbols: dict[str, str]
) -> list[str]:
    owner = feature_owner_for_path(path, headers)
    if owner is None:
        return []

    relative = rel(path).replace("\\", "/")
    violations: list[str] = []
    for include in includes_from(text):
        peer = headers.get(include.value.replace("\\", "/"))
        if peer is not None and peer != owner:
            violations.append(
                f"{relative}: feature {owner} must not include peer feature {peer} "
                f"through {include.value}; use a features/common contract or a routed slot"
            )

    scan_text = strip_comments(text)
    called = set(CALLED_SYMBOL_RE.findall(scan_text))
    for symbol, peer in symbols.items():
        if peer != owner and symbol in called:
            violations.append(
                f"{relative}: feature {owner} must not call peer feature {peer} symbol {symbol}"
            )
    return violations


def validate_feature_internals(path: Path, text: str) -> list[str]:
    relative = rel(path).replace("\\", "/")
    if relative.startswith("tests/"):
        return []

    violations: list[str] = []
    for include in includes_from(text):
        target = resolve_local_include(path, include.value)
        if target is None:
            continue
        parts = rel(target).replace("\\", "/").split("/")
        if parts[:2] != ["src", "features"] or len(parts) < 4 or parts[2] == "common":
            continue
        if not relative.startswith(f"src/features/{parts[2]}/"):
            violations.append(
                f"{relative}: {include.value} is private to {parts[2]}; "
                f"use reach/features/{parts[2]}.h"
            )
    return violations


def validate_public_feature_api(headers: dict[str, str]) -> list[str]:
    used = {
        word
        for path in (ROOT / "src" / "composition").glob("*")
        if is_source(path)
        for word in re.findall(r"\breach_\w+", strip_comments(read(path)))
    }
    violations: list[str] = []
    for header in headers:
        text = re.sub(r"\btypedef\b[^;{]*;", "", strip_comments(read(ROOT / "include" / header)))
        declared = set(re.findall(r"\b(reach_\w+)\([^;{}]*\);", text))
        violations.extend(
            f"include/{header}: {symbol} is not used by composition; "
            "declare it in the feature's internal header"
            for symbol in sorted(declared - used)
        )
    return violations


def core_consumer(path: Path) -> str:
    parts = rel(path).replace("\\", "/").split("/")
    layer = layer_for_path(path) or parts[0]
    if layer != "features":
        return layer
    owner = Path(parts[-1]).stem if parts[0] == "include" else parts[2]
    return "features/common" if "common" in parts else f"features/{owner}"


def validate_core_is_shared_warnings() -> list[str]:
    core = ROOT / "include" / "reach" / "core"
    consumers: dict[str, set[str]] = {}
    for path in iter_source_files():
        layer = layer_for_path(path)
        if layer in {"core", "tests"}:
            continue
        for word in set(re.findall(r"\b(?:reach|REACH)_\w+", strip_comments(read(path)))):
            consumers.setdefault(word, set()).add(core_consumer(path))

    warnings: list[str] = []
    for header in sorted(core.glob("*.h")):
        text = strip_comments(read(header))
        declared = set(
            re.findall(
                r"\b(reach_\w+)\([^;{}]*\)\s*[;{]|\}\s*(reach_\w+);|#define (REACH_\w+)"
                r"|typedef [^;{]*?\b(reach_\w+);",
                text,
            )
        )
        users = set().union(
            *(consumers.get(name, set()) for group in declared for name in group if name)
        )
        if len(users) == 1:
            warnings.append(
                f"{rel(header)}: only {next(iter(users))} uses it; move it there "
                "unless planned work in another layer needs it"
            )
    return warnings


def validate_feature_ports(path: Path, text: str) -> list[str]:
    if layer_for_path(path) != "features":
        return []
    headers = set(re.findall(r'#include "reach/ports/(\w+)\.h"', text)) - {"text_measure"}
    violations = [
        f"{rel(path)}: features must not include reach/ports/{found}.h; describe shared data in core"
        for found in sorted(headers)
    ]
    return violations + [
        f"{rel(path)}: features must not use {found}; ask a service, or return an action"
        for found in sorted(set(FEATURE_PORT_RE.findall(strip_comments(text))))
    ]


def validate_named_tables(path: Path, text: str) -> list[str]:
    if layer_for_path(path) not in INNER_LAYERS:
        return []
    return [
        f"{rel(path)}: fill {found} by field name; positional entries shift silently"
        for found in sorted(set(POSITIONAL_TABLE_RE.findall(strip_comments(text))))
    ]


def validate_shell_window_names(path: Path, text: str) -> list[str]:
    if layer_for_path(path) not in INNER_LAYERS:
        return []
    return [
        f"{rel(path)}: {found} is a Windows shell window; only adapters may know it"
        for found in sorted(set(SHELL_WINDOW_RE.findall(strip_comments(text))))
    ]


def validate_composition_feature_boundary(
    path: Path, text: str, headers: dict[str, str], symbols: dict[str, str]
) -> list[str]:
    relative = rel(path).replace("\\", "/")
    if not relative.startswith("src/composition/") or relative in COMPOSITION_FEATURE_SEAMS:
        return []

    violations: list[str] = []
    for include in includes_from(text):
        normalized = include.value.replace("\\", "/")
        if normalized in headers:
            violations.append(
                f"{relative}: concrete feature header {normalized} is allowed only in "
                f"{FEATURE_REGISTRY_SEAM} and {INTERFEATURE_ROUTES_SEAM}"
            )

    scan_text = strip_comments(text)
    called = set(CALLED_SYMBOL_RE.findall(scan_text))
    for symbol in symbols:
        if symbol in called:
            violations.append(
                f"{relative}: {symbol} is a concrete feature API and is allowed only in "
                f"{FEATURE_REGISTRY_SEAM} and {INTERFEATURE_ROUTES_SEAM}"
            )
    return violations


def composition_feature_helper_pattern(headers: dict[str, str]) -> re.Pattern[str] | None:
    features = sorted(set(headers.values()), key=len, reverse=True)
    if not features:
        return None
    return re.compile(
        r"\breach_host_[a-z0-9_]*(?:" + "|".join(features) + r")[a-z0-9_]*\b"
    )


def validate_composition_feature_helpers(
    path: Path, text: str, pattern: re.Pattern[str] | None
) -> list[str]:
    """Composition v0 wants generic composition code. A reach_host helper named after a
    concrete feature is per-feature orchestration wearing a host prefix, so the remaining
    ones are an explicit baseline that may only shrink."""
    relative = rel(path).replace("\\", "/")
    if (
        pattern is None
        or not relative.startswith("src/composition/")
        or relative in COMPOSITION_FEATURE_SEAMS
    ):
        return []

    seen: set[str] = set()
    violations: list[str] = []
    for symbol in pattern.findall(strip_comments(text)):
        if symbol in seen:
            continue
        seen.add(symbol)
        violations.append(
            f"{relative}: {symbol} is feature-specific composition; move it behind a "
            "generic contract"
        )
    return violations


def validate_feature_config_ownership(path: Path, text: str) -> list[str]:
    relative = rel(path).replace("\\", "/")
    if not relative.startswith("src/features/") and not relative.startswith(
        "include/reach/features/"
    ):
        return []
    if "config_store" not in strip_comments(text):
        return []
    return [
        f"{relative}: features must consume reach_config_service snapshots, not config_store"
    ]


def validate_feature_action_vocabulary(path: Path, text: str) -> list[str]:
    """Composition dispatches the shared reach_feature_action_kind vocabulary. A
    feature-private action enum outside the input-policy file means a translator
    came back."""
    relative = rel(path).replace("\\", "/")
    if (
        not relative.startswith("src/composition/")
        or relative in FEATURE_ACTION_POLICY_ALLOWED
    ):
        return []
    match = FEATURE_ACTION_ENUM_RE.search(strip_comments(text))
    if match is None:
        return []
    return [
        f"{relative}: {match.group(0)} is a feature-private action kind; dispatch the "
        "shared reach_feature_action_kind vocabulary instead"
    ]


def function_body(text: str, name: str) -> str | None:
    match = re.search(rf"^[A-Za-z_][A-Za-z0-9_ *]*\s+{name}\s*\(", text, re.MULTILINE)
    if match is None:
        return None
    open_brace = text.find("{", match.end())
    if open_brace < 0:
        return None
    depth = 0
    for index in range(open_brace, len(text)):
        if text[index] == "{":
            depth += 1
        elif text[index] == "}":
            depth -= 1
            if depth == 0:
                return text[open_brace : index + 1]
    return None


def validate_generic_surface_loops() -> list[str]:
    """Every registered surface joins lifecycle, layout, transition, input, and frame
    work by being in the runtime table. Each loop must iterate the whole table, so a
    hand-maintained feature list cannot come back."""
    violations: list[str] = []
    for relative, function, loop in GENERIC_SURFACE_LOOPS:
        text = strip_comments(read(ROOT / relative))
        body = function_body(text, function)
        if body is None:
            violations.append(f"{relative}: missing the generic {loop} entry point {function}")
            continue
        if SURFACE_TABLE_LOOP_RE.search(body) is None:
            violations.append(
                f"{relative}: {function} must iterate the whole runtime table so every "
                f"registered surface joins the {loop} loop automatically"
            )
    return violations


def validate_uniform_feature_runtime(path: Path, text: str) -> list[str]:
    relative = rel(path).replace("\\", "/")
    if not relative.startswith("src/composition/"):
        return []

    scan_text = strip_comments(text)
    violations: list[str] = []
    legacy = LEGACY_FEATURE_RUNTIME_RE.search(scan_text)
    if legacy is not None:
        violations.append(
            f"{relative}: {legacy.group(0)} is obsolete; use the canonical feature "
            "definition and runtime"
        )
    surface_id = re.search(r"\bREACH_SURFACE_ID_(?!INVALID\b)[A-Z0-9_]+\b", scan_text)
    if surface_id is not None:
        violations.append(
            f"{relative}: {surface_id.group(0)} names a numeric surface ID; use a surface key"
        )
    if relative not in COMPOSITION_FEATURE_SEAMS:
        surface_key = re.search(
            r"\b(?:reach_surface_key_for|reach_host_find_surface)\s*<\s*reach_\w+",
            scan_text,
        )
        if surface_key is not None:
            violations.append(
                f"{relative}: concrete surface keys belong in {FEATURE_REGISTRY_SEAM} "
                f"and {INTERFEATURE_ROUTES_SEAM}"
            )
    return violations


def validate_feature_registry_contract() -> list[str]:
    violations: list[str] = []
    host_internal_text = strip_comments(
        read(ROOT / "src" / "composition" / "host_internal.h")
    )

    runtime_match = FEATURE_RUNTIME_STRUCT_RE.search(host_internal_text)
    if runtime_match is None:
        violations.append(
            "src/composition/host_internal.h: missing reach_feature_runtime declaration"
        )
    else:
        runtime_body = runtime_match.group("body")
        for field in IMMUTABLE_RUNTIME_FIELDS:
            if re.search(rf"\b{field}\s*(?:=|\[|;)", runtime_body) is not None:
                violations.append(
                    "src/composition/host_internal.h: immutable feature policy field "
                    f"{field} belongs in reach_feature_definition"
                )

    capsule_alias = TYPED_CAPSULE_ALIAS_RE.search(host_internal_text)
    if capsule_alias is not None:
        violations.append(
            "src/composition/host_internal.h: typed capsule alias "
            f"{capsule_alias.group(0)[:-1]} duplicates reach_feature_runtime"
        )

    return violations


def validate_surface_traits() -> list[str]:
    contract = ROOT / "include" / "reach" / "features" / "feature_contract.h"
    registry = ROOT / "src" / "composition" / "feature_registry.cpp"
    match = re.search(
        r"typedef struct reach_surface_traits\s*\{(.*?)\}", strip_comments(read(contract)), re.S
    )
    if match is None:
        return [f"{rel(contract)}: missing reach_surface_traits"]
    traits = "|".join(re.findall(r"(\w+);", match.group(1)))
    return [
        f"{rel(registry)}: surface.{field} is the feature's own; set it in <feature>_surface_traits"
        for field in re.findall(
            rf"definition\.surface\.({traits})\s*\|?=[^=]", strip_comments(read(registry))
        )
    ]


def validate_public_inner_api(path: Path, text: str) -> list[str]:
    violations: list[str] = []
    source_layer = layer_for_path(path)
    relative = rel(path)

    if source_layer not in INNER_LAYERS or not is_public_header(path):
        return violations

    scan_text = strip_comments(text)

    for include in includes_from(scan_text):
        normalized = include.value.replace("\\", "/").lower()
        if source_layer in PUBLIC_C_ABI_LAYERS and normalized in PUBLIC_FORBIDDEN_STL_HEADERS:
            violations.append(
                f"{relative}: public {source_layer} header must stay C-ABI clean and not include "
                f"<{include.value}>; move C++ STL usage to its .cpp file"
            )
        for pattern in PUBLIC_INNER_FORBIDDEN_INCLUDE_PATTERNS:
            if re.search(pattern, normalized, re.IGNORECASE):
                violations.append(
                    f"{relative}: public {source_layer} header exposes forbidden include {include.value}"
                )

    for pattern in PUBLIC_INNER_FORBIDDEN_TOKEN_PATTERNS.get(source_layer, []):
        if re.search(pattern, scan_text):
            violations.append(
                f"{relative}: public {source_layer} header exposes suspicious outer-layer token {pattern}"
            )

    return violations

def validate_public_inner_api_warnings(path: Path, text: str) -> list[str]:
    warnings: list[str] = []
    source_layer = layer_for_path(path)
    relative = rel(path)

    if source_layer not in INNER_LAYERS or not is_public_header(path):
        return warnings

    scan_text = strip_comments(text)

    for pattern in PUBLIC_INNER_WARNING_TOKEN_PATTERNS.get(source_layer, []):
        if re.search(pattern, scan_text):
            warnings.append(
                f"{relative}: public {source_layer} header uses opaque handle token {pattern}; "
                "prefer a project-owned named handle typedef if practical"
            )

    return warnings

def validate_cmake_dependencies() -> list[str]:
    violations: list[str] = []

    for cmake_file in iter_cmake_files():
        text = read(cmake_file)
        relative = rel(cmake_file)

        for match in TARGET_LINK_LIBRARIES_RE.finditer(text):
            target = match.group(1)
            deps = cmake_tokens(match.group(2))
            target_arch_layer = target_layer(target)

            if target_arch_layer is None:
                continue

            allowed = ALLOWED_LAYER_DEPENDENCIES[target_arch_layer]
            if target_arch_layer == "composition":
                allowed = allowed - {"adapters"}

            for dep in deps:
                dep_layer = target_layer(dep)
                if dep_layer is None or dep_layer == target_arch_layer:
                    continue
                if dep_layer not in allowed:
                    violations.append(
                        f"{relative}: CMake target {target} ({target_arch_layer}) "
                        f"must not link {dep} ({dep_layer})"
                    )

        for match in ADD_EXECUTABLE_RE.finditer(text):
            target = match.group(1)
            if target_layer(target) != "tools":
                continue
            for token in cmake_tokens(match.group(2)):
                if not token.startswith("src/"):
                    continue
                if token.startswith("src/tools/"):
                    continue
                if target == "reach" and token == COMPOSITION_ROOT_SEAM:
                    continue
                violations.append(
                    f"{relative}: tool target {target} must link a library instead of "
                    f"compiling {token} directly"
                )

    return violations

def validate_process_starts(path: Path, text: str) -> list[str]:
    path_rel = rel(path)
    if path_rel in PROCESS_START_OWNERS or not PROCESS_START_RE.search(strip_comments(text)):
        return []
    return [
        f"{path_rel} starts a process directly; open things for the user through "
        "reach_windows_launch_for_user"
    ]


def validate_theme_palette() -> list[str]:
    spec = importlib.util.spec_from_file_location("theme_palette", ROOT / "tools" / "theme_palette.py")
    palette = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(palette)
    return palette.check()


def theme_color_paths(header: str) -> list[str]:
    structs = {
        name: re.findall(r"(?m)^\s+(\w+) (\w+);", body)
        for body, name in re.findall(r"typedef struct \w+\s*\{(.*?)\}\s*(\w+);", header, re.S)
    }

    def leaves(struct: str, prefix: str) -> list[str]:
        paths: list[str] = []
        for kind, field in structs[struct]:
            if kind.startswith("reach_theme_") and kind in structs:
                paths.extend(leaves(kind, f"{prefix}{field}."))
            else:
                paths.append(prefix + field)
        return paths

    return leaves("reach_theme", "")


def unread_theme_colors(header: str, sources: str) -> list[str]:
    return [
        path
        for path in theme_color_paths(header)
        if not re.search(r"(?:\.|->)\s*" + r"\s*\.\s*".join(path.split(".")) + r"\b", sources)
    ]


def validate_unused_port_functions_warnings() -> list[str]:
    sources = "\n".join(strip_comments(read(path)) for path in iter_source_files())
    used = set(re.findall(r"(?:\.|->)(\w+)\b(?!\s*=[^=])", sources))
    warnings: list[str] = []
    for header in sorted((ROOT / "include" / "reach" / "ports").glob("*.h")):
        text = re.sub(r"typedef [^;{]*\(\*\w+\)[^;]*;", "", strip_comments(read(header)))
        warnings.extend(
            f"{rel(header)}: nothing calls {name}; delete it unless planned work needs it"
            for name in re.findall(r"(?m)(?:^|[;{])\s*[\w \*]+\(\*(\w+)\)\(", text)
            if name not in used and not name.startswith("changed_on_")
        )
    return warnings


def validate_service_only_functions_warnings() -> list[str]:
    users: dict[str, set[str]] = {}
    for path in iter_source_files():
        for word in set(re.findall(r"\breach_\w+", strip_comments(read(path)))):
            users.setdefault(word, set()).add(layer_for_path(path))
    return [
        f"{rel(header)}: only services call {name}; declare it in a private header in src/services"
        for header in sorted((ROOT / "include" / "reach" / "services").glob("*.h"))
        for name in re.findall(r"\b(reach_\w+)\([^;{}]*\)\s*;", strip_comments(read(header)))
        if users.get(name, set()) == {"services"}
    ]


def validate_theme_colors_warnings() -> list[str]:
    header = ROOT / "include" / "reach" / "core" / "theme.h"
    sources = "\n".join(
        strip_comments(read(path))
        for path in iter_source_files()
        if layer_for_path(path) not in {"core", "tests"}
    )
    return [
        f"{rel(header)}: nothing reads {path}; use it, or delete it if no planned work needs it"
        for path in unread_theme_colors(strip_comments(read(header)), sources)
    ]

COMMENT_C_SUFFIXES = {".c", ".cpp", ".h", ".hpp", ".rc", ".idl"}
COMMENT_HASH_NAMES = {"CMakeLists.txt", ".gitignore", ".clang-format", "CODEOWNERS"}
COMMENT_HASH_SUFFIXES = {".cmake", ".yml", ".yaml"}
COMMENT_XML_SUFFIXES = {".manifest", ".svg", ".xml"}
COMMENT_TAGS = ("WORKAROUND: ", "WIP: ")
COMMENT_BANNER = "Generated by "

def c_comments(text: str) -> list[tuple[int, str]]:
    found: list[tuple[int, str]] = []
    i, n, line = 0, len(text), 1
    while i < n:
        ch = text[i]
        if ch == "\n":
            line += 1
            i += 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            found.append((line, text[i + 2 : j]))
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            found.append((line, text[i + 2 : j - 2]))
            line += text.count("\n", i, j)
            i = j
        elif ch == "R" and text.startswith('R"', i) and (i == 0 or not text[i - 1].isalnum()):
            match = re.match(r'R"([^(\s]*)\(', text[i:])
            if match is None:
                i += 1
                continue
            j = text.find(")" + match.group(1) + '"', i + match.end())
            j = n if j < 0 else j + len(match.group(1)) + 2
            line += text.count("\n", i, j)
            i = j
        elif ch == '"' or (ch == "'" and not (i > 0 and text[i - 1].isalnum())):
            j = i + 1
            while j < n and text[j] != ch and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            i = j if j < n and text[j] == "\n" else min(n, j + 1)
        else:
            i += 1
    return found

def hash_comments(text: str) -> list[tuple[int, str]]:
    found: list[tuple[int, str]] = []
    for number, content in enumerate(text.split("\n"), 1):
        quoted = False
        for k, ch in enumerate(content):
            if ch == '"':
                quoted = not quoted
            elif ch == "#" and not quoted:
                found.append((number, content[k + 1 :]))
                break
    return found

def python_comments(text: str) -> list[tuple[int, str]]:
    return [
        (token.start[0], token.string[1:])
        for token in tokenize.generate_tokens(io.StringIO(text).readline)
        if token.type == tokenize.COMMENT
    ]

def xml_comments(text: str) -> list[tuple[int, str]]:
    return [
        (text.count("\n", 0, match.start()) + 1, match.group(1))
        for match in re.finditer(r"<!--(.*?)-->", text, re.S)
    ]

def comment_lexer(relative: str):
    name = relative.rsplit("/", 1)[-1]
    suffix = Path(name).suffix.lower()
    if suffix in COMMENT_C_SUFFIXES or name.endswith(".h.in"):
        return c_comments
    if suffix == ".py":
        return python_comments
    if name in COMMENT_HASH_NAMES or suffix in COMMENT_HASH_SUFFIXES:
        return hash_comments
    if suffix in COMMENT_XML_SUFFIXES:
        return xml_comments
    return None

def is_generated_banner(content: str) -> bool:
    match = re.match(re.escape(COMMENT_BANNER) + r"(tools/[\w/-]+\.\w+)", content)
    return match is not None and (ROOT / match.group(1)).is_file()

def validate_comments() -> list[str]:
    violations: list[str] = []
    listed = subprocess.run(
        ["git", "-C", str(ROOT), "ls-files", "--cached", "--others", "--exclude-standard"],
        capture_output=True,
        text=True,
        check=True,
    ).stdout.splitlines()
    for relative in listed:
        lexer = comment_lexer(relative)
        path = ROOT / relative
        if relative.startswith("third_party/") or lexer is None or not path.is_file():
            continue
        allowed_line = 0
        for line, body in lexer(read(path).replace("\r\n", "\n")):
            content = body.strip().lstrip("*").strip()
            if content.startswith(COMMENT_TAGS) or (line == 1 and is_generated_banner(content)):
                allowed_line = line + body.count("\n")
            elif line == allowed_line + 1 and allowed_line != 0:
                allowed_line = line
            else:
                violations.append(
                    f"{relative}:{line}: comment without a WORKAROUND: or WIP: tag (CONTRIBUTING.md)"
                )
    return violations

def folder_key_for_path(path: Path) -> str | None:
    relative = rel(path).replace("\\", "/")
    parts = relative.split("/")
    if parts[0] == "include" and len(parts) >= 3 and parts[1] == "reach":
        layer = parts[2]
        if layer == "features" and len(parts) >= 5 and parts[3] == "common":
            return f"features/common/{parts[4]}"
        if layer == "features" and len(parts) == 4:
            stem = Path(parts[3]).stem
            if (ROOT / "src" / "features" / stem).is_dir():
                return f"features/{stem}"
            return "features/_contracts"
        if layer == "services" and len(parts) == 4:
            stem = Path(parts[3]).stem
            if (ROOT / "src" / "services" / stem).is_dir():
                return f"services/{stem}"
            return "services"
        if layer == "adapters" and len(parts) >= 4:
            return f"adapters/{parts[3]}/_public"
        if layer == "apps" and len(parts) >= 4:
            return f"apps/{parts[3]}"
        return layer
    if parts[0] == "src" and len(parts) >= 2:
        layer = parts[1]
        if layer == "features" and len(parts) >= 4 and parts[2] == "common":
            return f"features/common/{parts[3]}"
        if layer == "features" and len(parts) >= 3:
            return f"features/{parts[2]}"
        if layer == "services" and len(parts) >= 4 and (ROOT / "src" / "services" / parts[2]).is_dir():
            return f"services/{parts[2]}"
        if layer == "adapters" and len(parts) >= 4 and (ROOT / "src" / "adapters" / parts[2] / parts[3]).is_dir():
            return f"adapters/{parts[2]}/{parts[3]}"
        if layer == "adapters" and len(parts) >= 3:
            return f"adapters/{parts[2]}"
        if layer == "tools" and len(parts) >= 3 and (ROOT / "src" / "tools" / parts[2]).is_dir():
            return f"tools/{parts[2]}"
        if layer == "apps" and len(parts) >= 4:
            return f"apps/{parts[2]}/{parts[3]}"
        return layer
    return None


def flat_module_key_for_path(path: Path) -> str | None:
    folder = folder_key_for_path(path)
    if folder not in {"support", "core", "protocol", "ports", "services", "adapters/windows"}:
        return None
    stem = path.stem
    for suffix in ("_internal", "_private"):
        if stem.endswith(suffix):
            stem = stem[: -len(suffix)]
    return f"{folder}:{stem}"


def find_strongly_connected_cycles(graph: dict[str, set[str]]) -> list[list[str]]:
    index = 0
    stack: list[str] = []
    on_stack: set[str] = set()
    indices: dict[str, int] = {}
    lowlink: dict[str, int] = {}
    cycles: list[list[str]] = []

    def visit(node: str) -> None:
        nonlocal index
        indices[node] = index
        lowlink[node] = index
        index += 1
        stack.append(node)
        on_stack.add(node)
        for neighbor in sorted(graph.get(node, set())):
            if neighbor not in indices:
                visit(neighbor)
                lowlink[node] = min(lowlink[node], lowlink[neighbor])
            elif neighbor in on_stack:
                lowlink[node] = min(lowlink[node], indices[neighbor])
        if lowlink[node] == indices[node]:
            component: list[str] = []
            while True:
                member = stack.pop()
                on_stack.remove(member)
                component.append(member)
                if member == node:
                    break
            if len(component) > 1:
                cycles.append(sorted(component))

    for node in sorted(graph):
        if node not in indices:
            visit(node)
    return cycles


def validate_dependency_cycles(source_files: list[Path]) -> list[str]:
    file_graph: dict[str, set[str]] = {}
    folder_graph: dict[str, set[str]] = {}
    module_graph: dict[str, set[str]] = {}
    violations: list[str] = []

    for path in source_files:
        relative = rel(path).replace("\\", "/")
        if relative.startswith(("tests/", "src/apps/settings/", "include/reach/apps/settings/")):
            continue
        src_folder = folder_key_for_path(path)
        src_module = flat_module_key_for_path(path)
        file_graph.setdefault(relative, set())
        if src_folder is not None:
            folder_graph.setdefault(src_folder, set())
        if src_module is not None:
            module_graph.setdefault(src_module, set())

        for include in includes_from(strip_comments(read(path))):
            target = resolve_local_include(path, include.value)
            if target is None:
                continue
            try:
                target_rel = rel(target).replace("\\", "/")
            except ValueError:
                continue
            if target_rel == relative:
                continue
            file_graph[relative].add(target_rel)
            dst_folder = folder_key_for_path(target)
            if src_folder is not None and dst_folder is not None and dst_folder != src_folder:
                folder_graph[src_folder].add(dst_folder)
                if (
                    src_folder.startswith("features/common/")
                    and dst_folder.startswith("features/")
                    and not dst_folder.startswith("features/common/")
                    and dst_folder != "features/_contracts"
                ):
                    violations.append(
                        f"{relative}: shared control {src_folder} must not depend on concrete "
                        f"feature {dst_folder} ({include.value})"
                    )
                if (
                    target_rel.startswith("src/adapters/windows/render_d2d/")
                    and src_folder != "adapters/windows/render_d2d"
                ):
                    violations.append(
                        f"{relative}: {include.value} is private to render_d2d; keep renderer "
                        "internals behind render_adapters.h"
                    )
            dst_module = flat_module_key_for_path(target)
            if src_module is not None and dst_module is not None and dst_module != src_module:
                module_graph[src_module].add(dst_module)

    for cycle in find_strongly_connected_cycles(file_graph):
        violations.append(f"include file cycle: {' -> '.join(cycle)}")
    for cycle in find_strongly_connected_cycles(folder_graph):
        violations.append(f"folder dependency cycle: {' -> '.join(cycle)}")
    for cycle in find_strongly_connected_cycles(module_graph):
        violations.append(f"module dependency cycle: {' -> '.join(cycle)}")
    return violations


PORT_RULE_3_OPS_RE = re.compile(
    r"(?:->|\.)ops\.\w+\s*[!=]=\s*(?:nullptr|NULL|0)\b"
)


def validate_port_rule_3(path: Path, text: str) -> list[str]:
    relative = rel(path)
    if not (relative.startswith("src/services/") or relative.startswith("src/composition/")):
        return []
    violations: list[str] = []
    for match in PORT_RULE_3_OPS_RE.finditer(strip_comments(text)):
        violations.append(
            f"{relative}: per-function port null check '{match.group(0)}' violates whole-port "
            "presence (docs/architecture.md); use REACH_PORT_PRESENT or REACH_FLAT_PORT_PRESENT "
            "from reach/ports/port_contract.h"
        )
    return violations


def main() -> int:
    violations: list[str] = []
    warnings: list[str] = []
    feature_headers = concrete_feature_headers()
    feature_symbols = concrete_feature_symbols(feature_headers)
    feature_helper_pattern = composition_feature_helper_pattern(feature_headers)
    source_files = iter_source_files()
    violations.extend(validate_layer_directories())
    violations.extend(validate_cmake_dependencies())
    violations.extend(validate_dependency_cycles(source_files))
    violations.extend(validate_feature_registry_contract())
    violations.extend(validate_surface_traits())
    violations.extend(validate_generic_surface_loops())
    violations.extend(validate_public_feature_api(feature_headers))
    warnings.extend(validate_core_is_shared_warnings())
    violations.extend(validate_theme_palette())
    warnings.extend(validate_theme_colors_warnings())
    warnings.extend(validate_unused_port_functions_warnings())
    warnings.extend(validate_service_only_functions_warnings())
    violations.extend(validate_comments())

    for path in source_files:
        text = read(path)
        violations.extend(validate_imports(path, text))
        violations.extend(validate_windows_boundary(path, text))
        violations.extend(validate_inner_includes(path, text))
        violations.extend(validate_inner_native_calls(path, text))
        violations.extend(validate_wide_text(path, text))
        violations.extend(validate_feature_internals(path, text))
        violations.extend(validate_feature_ports(path, text))
        violations.extend(validate_named_tables(path, text))
        violations.extend(validate_shell_window_names(path, text))
        violations.extend(validate_composition_root(path, text))
        violations.extend(validate_graphics_owners(path, text))
        violations.extend(validate_public_inner_api(path, text))
        violations.extend(validate_capsule_state_encapsulation(path, text))
        violations.extend(
            validate_feature_peer_dependencies(path, text, feature_headers, feature_symbols)
        )
        violations.extend(
            validate_composition_feature_boundary(path, text, feature_headers, feature_symbols)
        )
        violations.extend(
            validate_composition_feature_helpers(path, text, feature_helper_pattern)
        )
        violations.extend(validate_feature_config_ownership(path, text))
        violations.extend(validate_uniform_feature_runtime(path, text))
        violations.extend(validate_process_starts(path, text))
        violations.extend(validate_feature_action_vocabulary(path, text))
        violations.extend(validate_port_rule_3(path, text))
        warnings.extend(validate_public_inner_api_warnings(path, text))

    if violations:
        print(f"{RED}Architecture check failed:{RESET}")
        for violation in violations:
            print(f"{RED}  {violation}{RESET}")
        if warnings:
            print(f"{YELLOW}Architecture warnings:{RESET}")
            for warning in warnings:
                print(f"{YELLOW}  {warning}{RESET}")
        return 1

    if warnings:
        print(f"{YELLOW}Architecture warnings:{RESET}")
        for warning in warnings:
            print(f"{YELLOW}  {warning}{RESET}")

    print(f"{GREEN}Architecture check passed.{RESET}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
