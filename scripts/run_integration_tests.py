#!/usr/bin/env python3
"""Unified runner for KaiwaLens Lua and C++ integration suites."""

from __future__ import annotations

import argparse
import os
import platform
import subprocess
import sys
from pathlib import Path
from typing import Iterable, List, Sequence

PROJECT_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BUILD_DIR = PROJECT_ROOT / "build"
LUA_TEST_DIR = PROJECT_ROOT / "tests" / "lua"
PREPARE_SCRIPT = LUA_TEST_DIR / "prepare_dict.lua"
CLEANUP_SCRIPT = LUA_TEST_DIR / "cleanup_dict.lua"
LUA_SKIP = {PREPARE_SCRIPT.name, CLEANUP_SCRIPT.name}


class CommandError(RuntimeError):
    def __init__(self, command: Sequence[str], returncode: int):
        super().__init__(f"Command '{' '.join(command)}' failed with code {returncode}")
        self.command = command
        self.returncode = returncode


def run_command(
    command: Sequence[str],
    *,
    cwd: Path | None = None,
    env: dict[str, str] | None = None,
) -> None:
    print(f"-> {' '.join(command)}")
    completed = subprocess.run(command, cwd=cwd, env=env)
    if completed.returncode != 0:
        raise CommandError(command, completed.returncode)


def detect_executable(path_without_suffix: Path) -> Path:
    if path_without_suffix.exists():
        return path_without_suffix
    exe_path = path_without_suffix.with_suffix(path_without_suffix.suffix + ".exe")
    if exe_path.exists():
        return exe_path
    raise FileNotFoundError(f"Executable not found: {path_without_suffix}")


def ensure_lua_suffix(name: str) -> str:
    return name if name.endswith(".lua") else f"{name}.lua"


def gather_lua_tests(selected: Sequence[str] | None) -> List[Path]:
    if selected:
        resolved: List[Path] = []
        for item in selected:
            candidate = Path(ensure_lua_suffix(item))
            if not candidate.is_absolute():
                candidate = LUA_TEST_DIR / candidate
            if not candidate.exists():
                raise FileNotFoundError(f"Lua test not found: {item}")
            resolved.append(candidate)
        return resolved

    tests = sorted(p for p in LUA_TEST_DIR.glob("*.lua") if p.name not in LUA_SKIP)
    return tests


def configure_env(build_dir: Path) -> dict[str, str]:
    env = os.environ.copy()
    bin_dir = build_dir / "bin"
    lib_dir = build_dir / "lib"
    lua_bytecode_dir = build_dir / "kaiwa_core" / "lua"
    project_lua_dir = PROJECT_ROOT / "src" / "kaiwa_core" / "lua"
    tests_lua_dir = PROJECT_ROOT / "tests" / "lua"

    if platform.system() == "Windows":
        path_parts = [str(bin_dir), str(lib_dir), env.get("PATH", "")]
        env["PATH"] = os.pathsep.join(part for part in path_parts if part)
        lua_cpath_suffix = ".dll"
    else:
        ld_path = env.get("LD_LIBRARY_PATH", "")
        env["LD_LIBRARY_PATH"] = os.pathsep.join(
            part for part in (str(lib_dir), ld_path) if part
        )
        lua_cpath_suffix = ".so"

    env.setdefault("LUA_CPATH", f"{lib_dir.as_posix()}/?{lua_cpath_suffix};;")

    lua_path_entries: list[str] = [
        f"{tests_lua_dir.as_posix()}/?.lua",
        f"{tests_lua_dir.as_posix()}/?/?.lua",
        f"{lua_bytecode_dir.as_posix()}/?.luac",
        f"{lua_bytecode_dir.as_posix()}/?.lua",
        f"{lua_bytecode_dir.as_posix()}/?/?.luac",
        f"{lua_bytecode_dir.as_posix()}/?/?.lua",
        f"{project_lua_dir.as_posix()}/?.lua",
        f"{project_lua_dir.as_posix()}/?/init.lua",
        f"{project_lua_dir.as_posix()}/?/?.lua",
    ]
    existing_lua_path = env.get("LUA_PATH", "")
    if existing_lua_path:
        lua_path_entries.append(existing_lua_path)
    lua_path_entries.append(";;")
    env["LUA_PATH"] = ";".join(entry for entry in lua_path_entries if entry)

    lua_init_snippet = (
        'package.preload["luaunit"]=function(...)\n'
        '  local mod = require("LuaUnit")\n'
        "  _G.luaunit = mod\n"
        "  return mod\n"
        "end"
    )
    existing_lua_init = env.get("LUA_INIT")
    if existing_lua_init:
        env["LUA_INIT"] = existing_lua_init + "\n" + lua_init_snippet
    else:
        env["LUA_INIT"] = lua_init_snippet
    return env


def run_lua_suite(build_dir: Path, selected: Sequence[str] | None) -> None:
    cli = detect_executable(build_dir / "bin" / "kaiwa_cli")
    env = configure_env(build_dir)

    if not PREPARE_SCRIPT.exists() or not CLEANUP_SCRIPT.exists():
        raise FileNotFoundError("Missing Lua prepare/cleanup scripts.")

    tests = gather_lua_tests(selected)

    run_command([str(cli), "script", f"{PREPARE_SCRIPT.as_posix()}"], env=env)
    try:
        for test in tests:
            print(f"Running Lua test {test.name}")
            run_command([str(cli), "script", f"{test.as_posix()}"], env=env)
    finally:
        run_command([str(cli), "script", f"{CLEANUP_SCRIPT.as_posix()}"], env=env)


def build_targets(build_dir: Path, config: str, targets: Iterable[str]) -> None:
    if not targets:
        return
    for target in targets:
        run_command(
            [
                "cmake",
                "--build",
                str(build_dir),
                "--target",
                target,
                "--config",
                config,
            ]
        )


def run_cpp_suite(build_dir: Path) -> None:
    binary = detect_executable(build_dir / "bin" / "cpp_tests")
    env = configure_env(build_dir)
    run_command([str(binary)], env=env)


def parse_args(argv: Sequence[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Run KaiwaLens integration suites")
    parser.add_argument("--build-dir", type=Path, default=DEFAULT_BUILD_DIR)
    parser.add_argument("--config", default="Debug")
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--skip-lua", action="store_true")
    parser.add_argument("--skip-cpp", action="store_true")
    parser.add_argument("--lua-test", action="append", dest="lua_tests")
    parser.add_argument("--lua-target", default="LuaBytecode")
    parser.add_argument("--cpp-target", default="KaiwaCPP_tests")
    parser.add_argument(
        "--fresh-dict",
        action="store_true",
        help="Drop and rebuild dictionaries before running tests",
    )
    return parser.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv or sys.argv[1:])
    build_dir: Path = args.build_dir.resolve()

    if not args.skip_build:
        targets: List[str] = []
        if not args.skip_lua:
            targets.append(args.lua_target)
        if not args.skip_cpp:
            targets.append(args.cpp_target)
        build_targets(build_dir, args.config, targets)

    if args.fresh_dict:
        os.environ["KAIWA_FORCE_DICT_RESET"] = "1"

    if not args.skip_lua:
        run_lua_suite(build_dir, args.lua_tests)

    if not args.skip_cpp:
        run_cpp_suite(build_dir)

    print("All requested integration tests completed successfully.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except CommandError as exc:
        print(exc, file=sys.stderr)
        sys.exit(exc.returncode)
    except FileNotFoundError as exc:
        print(f"Error: {exc}", file=sys.stderr)
        sys.exit(1)
