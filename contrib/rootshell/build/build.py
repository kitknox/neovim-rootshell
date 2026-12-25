"""Build an arm64 Neovim framework from a clean, pinned tree and host Ninja build."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import plistlib
import shutil
import subprocess
import sys

native = Path(__file__).resolve().parents[1] / "src"
source, output = (Path(x).resolve() for x in sys.argv[1:3])
sdk = sys.argv[3]
sim = sdk == "iphonesimulator"
assert sdk in ("iphoneos", "iphonesimulator")
deps = source / ".deps/build/src"
build = source / "build"
output.mkdir(parents=True, exist_ok=True)
os.chdir(output)


def run(*args, cwd=None):
    subprocess.run(args, check=True, cwd=cwd)


def copy(src, dest):
    if Path(dest).exists():
        shutil.rmtree(dest)
    shutil.copytree(src, dest)


def edit(file, old, new):
    path = Path(file)
    text = path.read_text()
    if old not in text:
        raise ValueError(f"{old} not found in {file}")
    path.write_text(text.replace(old, new))


copy(source / "src", "src")
copy(build / "src/nvim/auto", "auto")
copy(build / "include", "include")
shutil.copytree(build / "cmake.config/auto", "auto", dirs_exist_ok=True)
for name in ["HAVE_SYS_SDT_H", "HAVE_WORKING_LIBINTL"]:
    p = Path("auto/config.h")
    p.write_text(p.read_text().replace("#define " + name, "#undef " + name))
run("git", "apply", "--whitespace=nowarn", native / "editor.patch")
sdkpath = subprocess.check_output(["xcrun", "--sdk", sdk, "--show-sdk-path"], text=True).strip()
target = "arm64-apple-ios18.0" + ("-simulator" if sim else "")
cc = ["clang", "-target", target, "-isysroot", sdkpath, "-fPIC", "-O2"]
copy(deps / "libuv", "uv")
run(sys.executable, Path(__file__).resolve().with_name("uv.py"), cwd="uv")
run(
    "cmake",
    "-S",
    "uv",
    "-B",
    "uv-build",
    "-G",
    "Ninja",
    "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_SYSTEM_NAME=iOS",
    "-DCMAKE_OSX_SYSROOT=" + sdk,
    "-DCMAKE_OSX_ARCHITECTURES=arm64",
    "-DCMAKE_OSX_DEPLOYMENT_TARGET=18.0",
    "-DCMAKE_C_FLAGS=-I" + str(native),
    "-DLIBUV_BUILD_SHARED=OFF",
    "-DLIBUV_BUILD_TESTS=OFF",
    "-DLIBUV_BUILD_BENCH=OFF",
    "-DBUILD_TESTING=OFF",
)
run("cmake", "--build", "uv-build", "-j10")
copy(deps / "luajit", "luajit")
run("make", "TARGET_SYS=iOS", "clean", cwd="luajit")
for name in ("lib_io.c", "lj_load.c", "lib_package.c"):
    path = Path("luajit/src") / name
    if "fopen(" in path.read_text():
        path.write_text(
            "#include <stdio.h>\nextern FILE *rs_fopen(const char *, const char *);\n"
            + path.read_text().replace("fopen(", "rs_fopen(")
        )
for name in ("lib_io.c", "lib_base.c", "lj_load.c"):
    path = Path("luajit/src") / name
    text = path.read_text()
    for fd, stream in enumerate(("stdin", "stdout", "stderr")):
        text = text.replace("io_std_new(L, " + stream + ",", f"io_std_new(L, rs_stdio({fd}),")
    text = text.replace("size, stdout);", "size, rs_stdio(1));").replace(
        " = stdin;", " = rs_stdio(0);"
    )
    text = text.replace("putchar('\\t');", "fputc('\\t', rs_stdio(1));").replace(
        "putchar('\\n');", "fputc('\\n', rs_stdio(1));"
    )
    path.write_text("#include <stdio.h>\nextern FILE *rs_stdio(int);\n" + text)
edit(
    "luajit/src/lib_os.c",
    "LJLIB_CF(os_remove)",
    "extern int rs_remove(const char *);\nextern int rs_rename(const char *, const char *);\nLJLIB_CF(os_remove)",
)
edit("luajit/src/lib_os.c", "remove(filename)", "rs_remove(filename)")
edit("luajit/src/lib_os.c", "rename(fromname, toname)", "rs_rename(fromname, toname)")
edit(
    "luajit/src/lib_os.c",
    "LJLIB_CF(os_getenv)",
    "extern char *rs_getenv(const char *);\n#define getenv rs_getenv\nLJLIB_CF(os_getenv)",
)
edit(
    "luajit/src/lib_os.c",
    "  exit(status);",
    "  extern void rs_exit(int); rs_exit(status); return 0;",
)
edit(
    "luajit/src/lib_os.c",
    "  int status;\n  if (L->base < L->top && tvisbool(L->base))",
    '  int status;\n  lua_getfield(L, LUA_REGISTRYINDEX, "nvim.thread");\n'
    '  if (lua_toboolean(L, -1)) return luaL_error(L, "os.exit is unavailable in a worker");\n'
    "  lua_pop(L, 1);\n"
    "  if (L->base < L->top && tvisbool(L->base))",
)
edit(
    "luajit/src/lib_os.c",
    '#if LJ_TARGET_PSVITA\n  lua_pushliteral(L, "C");',
    '#if 1\n  lua_pushliteral(L, "C");',
)
# Desktop Neovim exits without closing its Lua state, so scripts never see their
# finalizers run during teardown. Here the state does close. Release its native
# objects, but do not run Lua code against an editor that is gone.
edit(
    "luajit/src/lj_gc.c",
    "  while (gcref(G(L)->gc.mmudata) != NULL)\n    gc_finalize(L);\n",
    """  global_State *g = G(L);
  while (gcref(g->gc.mmudata) != NULL) {
    GCudata *ud = gco2ud(gcnext(gcref(g->gc.mmudata)));
    cTValue *mo = lj_meta_fastg(g, tabref(ud->metatable), MM_gc);
    /* newproxy() objects are empty. */
    if (mo && (ud->len == 0 || !tvisfunc(mo) || isluafunc(funcV(mo))))
      setgcrefnull(ud->metatable);
    gc_finalize(L);
  }
""",
)
run(
    "make",
    "-C",
    "src",
    "libluajit.a",
    "-j10",
    "BUILDMODE=static",
    "TARGET_SYS=iOS",
    "HOST_CC=clang",
    "CC=" + " ".join(cc),
    "TARGET_AR=ar rcus",
    "TARGET_STRIP=strip -x",
    "XCFLAGS=-DLUAJIT_DISABLE_JIT -DLUAJIT_DISABLE_FFI -DLUAJIT_DISABLE_BUFFER",
    cwd="luajit",
)
copy(deps / "luv/src", "include/luv")
run(sys.executable, Path(__file__).resolve().with_name("luv.py"), cwd="include/luv")
ts = deps / "treesitter/lib"
incs = [
    "-I" + str(p)
    for p in [
        "src",
        "auto",
        "include",
        ".",
        native,
        "uv/include",
        "luajit/src",
        deps / "lua_compat53/c-api",
        deps / "utf8proc",
        deps / "unibilium",
        ts / "include",
    ]
]
flags = [
    "-DMAKE_LIB",
    "-DEXITFREE",
    "-DIOS_BUILD",
    "-DIOS_STATIC_PARSERS",
    "-DHAVE_UNIBILIUM",
    "-DUTF8PROC_STATIC",
    "-D_GNU_SOURCE",
    "-DNDEBUG",
    "-std=gnu11",
]
files = [
    p
    for p in Path("src/nvim").rglob("*.c")
    if p.name not in ("os_win_console.c", "pty_conpty_win.c", "pty_proc_win.c")
]
for folder in ["src/mpack", "src/cjson", "src/xdiff", "src/lpeg", deps / "unibilium"]:
    files.extend(Path(folder).glob("*.c"))
files.extend(
    [
        native / "session.c",
        native / "parsers.c",
        deps / "utf8proc/utf8proc.c",
        ts / "src/lib.c",
        Path("include/luv/luv.c"),
    ]
)
for name in ("query", "vim", "vimdoc"):
    files.extend((deps / ("treesitter_" + name) / "src").glob("*.c"))
Path("obj").mkdir(exist_ok=True)


def compile_one(item):
    i, p = item
    obj = f"obj/{i}.o"
    extra = []
    if p.parent.name == "unibilium":
        extra = ['-DTERMINFO=""', '-DTERMINFO_DIRS=""', "-Dgetenv=rs_getenv"]
    if p.name == "lib.c":
        extra = ["-I" + str(ts / "src")]
    run(*cc, *flags, *incs, *extra, "-c", p, "-o", obj)
    return obj


with ThreadPoolExecutor(10) as pool:
    objects = list(pool.map(compile_one, enumerate(sorted(files))))
fw = Path("nvim.framework")
fw.mkdir(exist_ok=True)
run(
    *cc,
    "-dynamiclib",
    "-install_name",
    "@rpath/nvim.framework/nvim",
    *objects,
    "luajit/src/libluajit.a",
    "uv-build/libuv.a",
    "-framework",
    "CoreFoundation",
    "-framework",
    "CoreServices",
    "-liconv",
    "-o",
    fw / "nvim",
)
with (fw / "Info.plist").open("wb") as f:
    plistlib.dump(
        dict(
            CFBundleExecutable="nvim",
            CFBundleIdentifier="org.neovim.nvim",
            CFBundleName="nvim",
            CFBundlePackageType="FMWK",
            CFBundleShortVersionString="0.13.0",
            CFBundleVersion="1",
            MinimumOSVersion="18.0",
            CFBundleSupportedPlatforms=["iPhoneSimulator" if sim else "iPhoneOS"],
        ),
        f,
    )
headers = fw / "Headers"
headers.mkdir(exist_ok=True)
for header in ("rootshell.h", "SharedGrammars.h"):
    shutil.copyfile(native / header, headers / header)
modules = fw / "Modules"
modules.mkdir(exist_ok=True)
(modules / "module.modulemap").write_text(
    'framework module nvim { header "rootshell.h" export * }\n'
)
