#!/usr/bin/env python3
"""MSYS2's UCRT64 libraries, unpacked for a cross build from macOS or Linux.

The Windows build takes OpenSSL, libarchive and their dependencies from an
MSYS2 UCRT64 prefix. A cross build (mingw-w64's GCC, which also targets
UCRT) gets the very same packages here: MSYS2's packages are archives, and
its index says what each depends on and its SHA-256.

    tools/msys2_sysroot.py lock      resolve the roots below against today's
                                     index and write tools/msys2-ucrt64.lock
    tools/msys2_sysroot.py install DIR
                                     download what the lock names (checked
                                     against its SHA-256) and unpack it into
                                     DIR, which then holds ucrt64/{include,lib,bin}

The lock is what a build uses, so a build is the same until it is renewed.
The toolchain's own runtime (gcc, libstdc++, winpthreads, the CRT) comes
from the cross compiler, never from here.
"""

import hashlib
import io
import os
import shutil
import subprocess
import sys
import tarfile
import urllib.request

REPO = "https://repo.msys2.org/mingw/ucrt64/"
PREFIX = "mingw-w64-ucrt-x86_64-"
# What the Windows build links from the prefix (.github/workflows/tests.yml's
# pacman line, less the tools and what the tree vendors).
ROOTS = ["openssl", "libarchive", "bzip2", "zlib", "nlohmann-json"]
# The cross compiler brings these; MSYS2's copies would only shadow them.
TOOLCHAIN = {"gcc-libs", "libwinpthread", "libwinpthread-git", "crt", "crt-git", "headers", "headers-git",
             "winpthreads", "winpthreads-git", "gcc", "binutils", "cc-libs", "libgcc", "libstdc++",
             "libatomic", "libquadmath", "libgomp"}
HERE = os.path.dirname(os.path.abspath(__file__))
LOCK = os.path.join(HERE, "msys2-ucrt64.lock")


def fetch(url):
    with urllib.request.urlopen(url, timeout=120) as response:
        return response.read()


def unzstd(data):
    if data[:4] == b"\x28\xb5\x2f\xfd":
        return subprocess.run(["zstd", "-dc"], input=data, capture_output=True, check=True).stdout
    return data  # gzip/xz tars are handled by tarfile


def index():
    """name -> {version, filename, sha256, depends, provides} from the repo's db."""
    packages = {}
    with tarfile.open(fileobj=io.BytesIO(unzstd(fetch(REPO + "ucrt64.db")))) as db:
        for member in db.getmembers():
            if not member.name.endswith("/desc"):
                continue
            fields, key = {}, None
            for line in db.extractfile(member).read().decode().splitlines():
                if line.startswith("%") and line.endswith("%"):
                    key = line.strip("%")
                    fields[key] = []
                elif line and key:
                    fields[key].append(line)
            packages[fields["NAME"][0]] = {
                "version": fields["VERSION"][0],
                "filename": fields["FILENAME"][0],
                "sha256": fields["SHA256SUM"][0],
                "depends": fields.get("DEPENDS", []),
                "provides": fields.get("PROVIDES", []),
            }
    return packages


def bare(spec):
    """A dependency spec without its version constraint."""
    for op in (">=", "<=", "=", "<", ">"):
        spec = spec.split(op)[0]
    return spec


def lock():
    packages = index()
    provided = {}
    for name, pkg in packages.items():
        for spec in pkg["provides"]:
            provided.setdefault(bare(spec), name)
    wanted, queue = {}, [PREFIX + root for root in ROOTS]
    while queue:
        name = queue.pop()
        name = name if name in packages else provided.get(name, name)
        if name in wanted:
            continue
        if not name.startswith(PREFIX) or name[len(PREFIX):] in TOOLCHAIN:
            continue
        if name not in packages:
            sys.exit(f"{name}: not in the UCRT64 index")
        wanted[name] = packages[name]
        queue.extend(bare(dep) for dep in packages[name]["depends"])
    with open(LOCK, "w") as out:
        out.write("# MSYS2 UCRT64 packages for the Windows cross build (tools/msys2_sysroot.py lock).\n")
        out.write("# filename sha256\n")
        for name in sorted(wanted):
            out.write(f"{wanted[name]['filename']} {wanted[name]['sha256']}\n")
    print(f"{len(wanted)} packages -> {LOCK}")


def install(root):
    cache = os.path.join(root, "packages")
    os.makedirs(cache, exist_ok=True)
    target = os.path.join(root, "ucrt64")
    shutil.rmtree(target, ignore_errors=True)
    for line in open(LOCK):
        if not line.strip() or line.startswith("#"):
            continue
        filename, sha256 = line.split()
        path = os.path.join(cache, filename)
        if not os.path.exists(path) or hashlib.sha256(open(path, "rb").read()).hexdigest() != sha256:
            data = fetch(REPO + filename)
            if hashlib.sha256(data).hexdigest() != sha256:
                sys.exit(f"{filename}: SHA-256 does not match the lock")
            with open(path, "wb") as out:
                out.write(data)
        with tarfile.open(fileobj=io.BytesIO(unzstd(open(path, "rb").read()))) as package:
            members = [m for m in package.getmembers() if m.name.startswith("ucrt64/")]
            package.extractall(root, members=members)
        print(f"  {filename}")
    print(f"sysroot: {target}")


if __name__ == "__main__":
    if len(sys.argv) == 2 and sys.argv[1] == "lock":
        lock()
    elif len(sys.argv) == 3 and sys.argv[1] == "install":
        install(os.path.abspath(sys.argv[2]))
    else:
        sys.exit(__doc__)
