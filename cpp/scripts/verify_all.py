#!/usr/bin/env python3
"""桌宠 C++ 全量验证（构建 + 12 套 QtTest + 自检）——并行化、计时、失败即非零退出。

用法（任意目录均可，路径相对仓库根解析）：
    python cpp/scripts/verify_all.py                 # 增量构建 + 全量测试 + 自检
    python cpp/scripts/verify_all.py --clean         # clean-first 全量重建（最坏情况）
    python cpp/scripts/verify_all.py --skip-build    # 只跑测试 + 自检
    python cpp/scripts/verify_all.py --skip-selftest # 不跑主程序自检
    python cpp/scripts/verify_all.py --jobs 8        # 限制并行度

为什么比纯串行快（4.5.3 起，16 核实测，见台账 R75 / M4-T145）：
- 构建：`cmake --build --parallel`（MSBuild 工程级并行）+ 工程内 MSVC `/MP`（源文件级并行）
  + `pet_cpp_core` 预编译头（Qt/STL 头只解析一次）。clean 全量构建约 78s（原先 218s）。
- 测试：12 套 QtTest 里 `pet_cpp_tests` 占绝大部分（约 76s）。脚本用 `-functions` 列出
  函数后轮转拆组并行（每组单进程串行），其余 `pet_cpp_*_tests` 各占一个并行任务；
  全套从约 95s 压到约 15s。
- 自检：主程序 `--self-test` 约 2s（串行跑即可）。
"""
from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_BUILD_DIR = REPO_ROOT / "cpp" / "build"
EXE_SUFFIX = ".exe" if os.name == "nt" else ""
TOTALS_RE = re.compile(r"Totals:\s*(\d+) passed,\s*(\d+) failed,\s*(\d+) skipped")
FUNC_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*\(\)$")


def log(tag: str, message: str) -> None:
    print(f"[verify] {tag}: {message}", flush=True)


def read_cmake_cache(build_dir: Path) -> dict[str, str]:
    """读 CMakeCache.txt 里少量如需的变量（Qt 路径 / cmake 自身路径）。"""
    values: dict[str, str] = {}
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        return values
    for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
        if not line or line.startswith("#") or ":" not in line or "=" not in line:
            continue
        key, _, rest = line.partition(":")
        _, _, value = rest.partition("=")
        values[key.strip()] = value.strip()
    return values


def find_cmake(explicit: str | None, cache: dict[str, str]) -> str:
    candidates = (
        explicit,
        os.environ.get("PET_CMAKE"),
        os.environ.get("CMAKE"),
        cache.get("CMAKE_COMMAND"),
        shutil.which("cmake"),
    )
    for candidate in candidates:
        if candidate and Path(candidate).is_file():
            return candidate
    raise SystemExit(
        "未找到 cmake：请用 --cmake 或环境变量 PET_CMAKE 指定，或先把 cmake 加入 PATH"
    )


def locate_exe_dir(build_dir: Path, config: str) -> Path:
    """多配置生成器（VS/Xcode）在 <build>/<config>；Ninja/Makefiles 在 <build> 本身。"""
    configured = build_dir / config
    if configured.is_dir():
        return configured
    return build_dir


def build_child_env(cache: dict[str, str]) -> dict[str, str]:
    """测试子进程环境：offscreen 平台插件 + 从 CMakeCache 推导的 Qt bin 加入 PATH。"""
    env = os.environ.copy()
    qt6_dir = cache.get("Qt6_DIR") or cache.get("Qt6Core_DIR") or ""
    if qt6_dir:
        try:
            # <prefix>/lib/cmake/Qt6 → <prefix>
            prefix = Path(qt6_dir).resolve().parents[2]
            qt_bin = prefix / "bin"
            if qt_bin.is_dir():
                env["PATH"] = str(qt_bin) + os.pathsep + env.get("PATH", "")
        except (IndexError, OSError):
            pass
    env.setdefault("QT_QPA_PLATFORM", "offscreen")
    if os.name == "nt" and "QT_QPA_PLATFORM_FONTDIR" not in env:
        fonts = Path("C:/Windows/Fonts")
        if fonts.is_dir():
            env["QT_QPA_PLATFORM_FONTDIR"] = str(fonts)
    return env


def run_capture(cmd: list[str], env: dict[str, str], cwd: Path, timeout: float) -> tuple[int, float, str]:
    """运行子进程并合并 stdout/stderr；返回 (退出码, 秒, 输出文本)。超时记为 -9。"""
    started = time.time()
    try:
        proc = subprocess.run(
            cmd, env=env, cwd=str(cwd), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            timeout=timeout,
        )
        return proc.returncode, time.time() - started, proc.stdout.decode("utf-8", "replace")
    except subprocess.TimeoutExpired as exc:
        out = (exc.stdout or b"").decode("utf-8", "replace")
        return -9, time.time() - started, out + f"\n[TIMEOUT after {timeout}s]"


def list_test_functions(exe: Path, env: dict[str, str]) -> list[str]:
    """用 `-functions` 取主套测试函数（QtTest 逐行输出 `name()`）。"""
    rc, _, out = run_capture([str(exe), "-functions"], env, exe.parent, 60)
    funcs: list[str] = []
    for line in out.splitlines():
        token = line.strip()
        if FUNC_RE.match(token):
            name = token[:-2]
            if name not in ("initTestCase", "cleanupTestCase"):
                funcs.append(name)
    if rc != 0 or not funcs:
        raise RuntimeError(f"无法枚举 {exe.name} 测试函数（rc={rc}）")
    return funcs


def run_qt_test_task(
    label: str, exe: Path, funcs: list[str], env: dict[str, str], out_dir: Path, timeout: float,
) -> dict:
    """跑一个 QtTest 任务（一个可执行文件，或主套的一个函数分组），输出写独立文件。"""
    out_file = out_dir / f"{label}.txt"
    cmd = [str(exe), *funcs, "-o", f"{out_file},txt"]
    rc, seconds, console = run_capture(cmd, env, exe.parent, timeout)
    text = console
    if out_file.is_file():
        text = out_file.read_text(encoding="utf-8", errors="replace")
    match = TOTALS_RE.search(text)
    passed, failed, skipped = (map(int, match.groups()) if match else (0, 0, 0))
    # 分组后每个进程都会自带 initTestCase/cleanupTestCase，从 passed 里扣掉避免虚高。
    for line in text.splitlines():
        if line.startswith("PASS   : ") and (
            "::initTestCase()" in line or "::cleanupTestCase()" in line
        ):
            passed = max(0, passed - 1)
    fail_lines = [
        line for line in text.splitlines()
        if line.startswith("FAIL!") or line.strip().startswith("Loc:")
    ]
    return {
        "label": label,
        "seconds": seconds,
        "rc": rc,
        "passed": passed,
        "failed": failed,
        "skipped": skipped,
        "fail_lines": fail_lines[:20],
        "log": str(out_file) if out_file.is_file() else "",
    }


def run_selftest(exe: Path, env: dict[str, str]) -> tuple[int, float, int, str]:
    rc, seconds, out = run_capture([str(exe), "--self-test"], env, exe.parent, 300)
    pass_count = len(re.findall(r"\[self-test\] PASS ", out))
    return rc, seconds, pass_count, out


def discover_test_executables(exe_dir: Path) -> tuple[Path | None, list[Path]]:
    """找出主套 pet_cpp_tests 与其余 pet_cpp_*_tests 可执行文件。"""
    main_suite: Path | None = None
    others: list[Path] = []
    for exe in sorted(exe_dir.glob(f"pet_cpp*_tests{EXE_SUFFIX}")):
        if exe.stem == "pet_cpp_tests":
            main_suite = exe
        else:
            others.append(exe)
    return main_suite, others


def main() -> int:
    parser = argparse.ArgumentParser(
        description="C++ 桌宠全量验证：构建 + 12 套 QtTest + 自检（并行 + 计时）"
    )
    parser.add_argument("--build-dir", default=str(DEFAULT_BUILD_DIR), help="CMake 构建目录")
    parser.add_argument("--config", default="Release", help="构建配置（默认 Release）")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4, help="并行任务数")
    parser.add_argument("--clean", action="store_true", help="构建前 clean-first（全量重编）")
    parser.add_argument("--skip-build", action="store_true", help="跳过构建，直接跑测试 + 自检")
    parser.add_argument("--skip-selftest", action="store_true", help="跳过主程序 --self-test")
    parser.add_argument("--cmake", default=None, help="cmake 可执行文件路径")
    parser.add_argument("--test-timeout", type=float, default=300.0, help="单个测试任务超时秒数")
    args = parser.parse_args()

    build_dir = Path(args.build_dir).resolve()
    cache = read_cmake_cache(build_dir)
    timings: list[tuple[str, float]] = []
    t_total = time.time()

    # ---- 1. 构建 ----------------------------------------------------------
    if not args.skip_build:
        cmake = find_cmake(args.cmake, cache)
        if not (build_dir / "CMakeCache.txt").is_file():
            log("build", "未找到 CMakeCache.txt，先做首次配置…")
            configure = [
                cmake, "-S", str(REPO_ROOT / "cpp"), "-B", str(build_dir),
                "-DCMAKE_BUILD_TYPE=" + args.config,
            ]
            if subprocess.run(configure, cwd=str(REPO_ROOT)).returncode != 0:
                log("build", "首次配置失败：请先设置 Qt6 路径（CMAKE_PREFIX_PATH / Qt6_DIR）")
                return 1
            cache = read_cmake_cache(build_dir)
        cmd = [
            cmake, "--build", str(build_dir), "--config", args.config,
            "--parallel", str(max(1, args.jobs)),
        ]
        if args.clean:
            cmd.append("--clean-first")
        log("build", f"cmake --build {' '.join(cmd[2:])}")
        started = time.time()
        rc = subprocess.run(cmd, cwd=str(REPO_ROOT)).returncode
        seconds = time.time() - started
        timings.append(("build", seconds))
        if rc != 0:
            log("build", f"失败（{seconds:.1f}s，rc={rc}）")
            return 1
        log("build", f"通过（{seconds:.1f}s）" + ("（clean-first 全量）" if args.clean else ""))

    # ---- 2. 测试：主套拆组并行 + 其余各套并行 ----------------------------
    exe_dir = locate_exe_dir(build_dir, args.config)
    main_suite, others = discover_test_executables(exe_dir)
    if main_suite is None:
        log("tests", f"在 {exe_dir} 未找到 pet_cpp_tests（先执行构建或传 --config）")
        return 1
    env = build_child_env(cache)
    out_root = Path(tempfile.mkdtemp(prefix="dsh-pet-verify-"))
    started = time.time()
    try:
        funcs = list_test_functions(main_suite, env)
    except RuntimeError as exc:
        log("tests", str(exc))
        return 1
    group_count = max(1, min(args.jobs, len(funcs)))
    groups = [funcs[i::group_count] for i in range(group_count)]
    tasks: list[tuple[str, Path, list[str]]] = [
        (f"main_g{i:02d}", main_suite, group) for i, group in enumerate(groups)
    ]
    tasks += [(exe.stem, exe, []) for exe in others]

    log("tests", f"启动 {len(tasks)} 个并行任务（主套 {len(funcs)} 函数拆 {group_count} 组 + {len(others)} 套）")
    results: list[dict] = []
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futures = [
            pool.submit(run_qt_test_task, label, exe, fn_list, env, out_root, args.test_timeout)
            for label, exe, fn_list in tasks
        ]
        for future in futures:
            results.append(future.result())
    test_seconds = time.time() - started
    timings.append(("tests", test_seconds))

    failed_tasks = [r for r in results if r["rc"] != 0 or r["failed"] > 0]
    total_passed = sum(r["passed"] for r in results)
    total_skipped = sum(r["skipped"] for r in results)
    slowest = max(results, key=lambda r: r["seconds"])
    if failed_tasks:
        log("tests", f"失败（{test_seconds:.1f}s）：{len(failed_tasks)} 个任务未通过")
        for item in failed_tasks:
            log("tests", f"  [{item['label']}] rc={item['rc']} failed={item['failed']} log={item['log']}")
            for line in item["fail_lines"][:12]:
                print("    " + line, flush=True)
        log("tests", f"失败任务的输出保留在 {out_root}")
        return 1
    log(
        "tests",
        f"通过（{test_seconds:.1f}s）：{len(others) + 1} 套 / {len(tasks)} 任务 / "
        f"{total_passed} passed / {total_skipped} skipped（最慢任务 {slowest['label']} {slowest['seconds']:.1f}s）",
    )

    # ---- 3. 主程序自检 ----------------------------------------------------
    if not args.skip_selftest:
        app = exe_dir / f"dsh-pet-desktop-cpp{EXE_SUFFIX}"
        if not app.is_file():
            log("self-test", f"未找到 {app}")
            return 1
        rc, seconds, pass_count, out = run_selftest(app, env)
        timings.append(("self-test", seconds))
        if rc != 0 or f"[self-test] OK" not in out:
            log("self-test", f"失败（{seconds:.1f}s，rc={rc}）")
            for line in out.splitlines():
                if "[self-test] FAIL" in line:
                    print("    " + line, flush=True)
            return 1
        log("self-test", f"通过（{seconds:.1f}s，{pass_count} PASS）")

    # ---- 汇总 -------------------------------------------------------------
    total = time.time() - t_total
    if out_root.exists():
        shutil.rmtree(out_root, ignore_errors=True)
    log("TOTAL", "  ".join(f"{name}={seconds:.1f}s" for name, seconds in timings) + f"  total={total:.1f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
