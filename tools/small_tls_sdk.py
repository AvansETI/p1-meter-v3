#!/usr/bin/env python3
"""Make a copy of the ESP32-C3 SDK of the Arduino core in which TLS has a 4 KB send buffer instead of 16 KB.

    python3 tools/small_tls_sdk.py OUT_DIR

Prints the path of the SDK; give it to arduino-cli with --build-property compiler.sdk.path=<path>.
Without that property the build uses the stock SDK: the installed core is not changed.

Only the TLS objects (libmbedtls_2.a) are compiled again, from the mbedTLS commit of the ESP-IDF version in the
core. The receive buffer stays 16 KB, because a server may send records of that size. Everything else in OUT_DIR
is a link to the installed SDK. The design is in docs/design/2026-12-28-small-tls-buffers.md.
"""
import pathlib
import shutil
import subprocess
import sys

CORE_VERSION = "3.3.12"
IDF_COMMIT = "b774170ff46"  # From versions.txt of the SDK
MBEDTLS_COMMIT = "9d669eadb1955d348986b9280156710aaaadf79f"  # Submodule of that ESP-IDF commit
MBEDTLS_REPO = "https://github.com/espressif/mbedtls.git"
OUT_LEN = 4096


def run(*args, **kwargs):
    return subprocess.run([str(a) for a in args], check=True, capture_output=True, text=True, **kwargs).stdout


def link_all(source, target, skip):
    target.mkdir()
    for entry in source.iterdir():
        if entry.name != skip:
            (target / entry.name).symlink_to(entry)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = pathlib.Path(sys.argv[1]).resolve()
    data = pathlib.Path(run("arduino-cli", "config", "get", "directories.data").strip())
    tools = data / "packages" / "esp32" / "tools"
    sdk = tools / "esp32c3-libs" / CORE_VERSION
    if IDF_COMMIT not in (sdk / "versions.txt").read_text():
        sys.exit(f"The SDK is not ESP-IDF {IDF_COMMIT}: update IDF_COMMIT and MBEDTLS_COMMIT in {__file__}")
    bin_dir = next((tools / "esp-rv32").glob("*/bin"))
    gcc, ar = bin_dir / "riscv32-esp-elf-gcc", bin_dir / "riscv32-esp-elf-ar"

    work = out.with_name(out.name + "-work")
    for path in (out, work):
        shutil.rmtree(path, ignore_errors=True)
        path.mkdir(parents=True)

    # git checks the content against the commit hash
    source = work / "mbedtls"
    run("git", "init", "-q", source)
    run("git", "-C", source, "fetch", "-q", "--depth", "1", MBEDTLS_REPO, MBEDTLS_COMMIT)
    run("git", "-C", source, "checkout", "-q", "FETCH_HEAD")

    # An sdkconfig.h that comes before the stock one and changes only the buffer sizes
    override = work / "include"
    override.mkdir()
    (override / "sdkconfig.h").write_text(
        "#pragma once\n"
        "#include_next \"sdkconfig.h\"\n"
        "#define CONFIG_MBEDTLS_ASYMMETRIC_CONTENT_LEN 1\n"
        "#define CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN 16384\n"
        f"#define CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN {OUT_LEN}\n"
    )

    flags = sdk / "flags"
    compile_args = [
        gcc, "-c", f"@{flags}/c_flags", "-Os", "-w", f"@{flags}/defines", f"-I{override}",
        "-iprefix", f"{sdk}/include/", f"@{flags}/includes", f"-I{sdk}/qio_qspi/include", f"-I{source}/library",
    ]

    macros = run(*compile_args[:1], "-E", "-dM", *compile_args[2:], "-include", "mbedtls/build_info.h",
                 "-include", "mbedtls/ssl.h", "-x", "c", "/dev/null")
    if f"#define CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN {OUT_LEN}\n" not in macros:
        sys.exit("The smaller send buffer is not active in the compiler settings")

    library = work / "libmbedtls_2.a"
    shutil.copy(sdk / "lib" / library.name, library)
    objects = []
    for member in run(ar, "t", library).split():
        c_file = source / "library" / member.removesuffix(".obj")
        # The other members are port files of ESP-IDF, also net_sockets.c which mbedTLS has a file of its own for
        if member.startswith(("ssl_", "mps_", "debug.")) and c_file.exists():
            objects.append(work / member)
            run(*compile_args, c_file, "-o", work / member)
    if work / "ssl_tls.c.obj" not in objects:
        sys.exit("ssl_tls.c.obj not found in libmbedtls_2.a")
    run(ar, "rs", library, *objects)

    out.rmdir()
    link_all(sdk, out, "lib")
    link_all(sdk / "lib", out / "lib", library.name)
    shutil.copy(library, out / "lib" / library.name)
    print(out)


main()
