#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs an SDK-free C executable with one dylib dependency through the
# launcher, in both fixup encodings.
set -eu
launcher=$1
stub_writer=$2
clang=$3
linker=$4
python=${5:-python3}
fixtures=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export LOGIC_COMPAT_HOME=$scratch/home
mkdir "$scratch/stubs"
"$stub_writer" --stubs "$scratch/stubs"
"$clang" -target x86_64-apple-macos13 -fno-builtin -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_allocation_error.c" -o "$scratch/allocation_error.o"
"$clang" -target x86_64-apple-macos13 -c "$fixtures/swiftui-unitpoint/guest-caller.s" \
    -o "$scratch/center.o"
"$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_iokit_app.c" -o "$scratch/iokit.o"
"$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_console_user_app.c" -o "$scratch/console_user.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_weak_library_app.c" -o "$scratch/weak_library.o"
"$clang" -target x86_64-apple-macos13 -fobjc-arc -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_process_name_app.m" -o "$scratch/process_name.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_zero_rect_app.c" -o "$scratch/zero_rect.o"
"$clang" -target x86_64-apple-macos13 -O1 -fstack-protector-all -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_stack_protector_app.c" -o "$scratch/stack_protector.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_assert_app.c" -o "$scratch/assert.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_dlsym_app.c" -o "$scratch/dlsym.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_fchown_app.c" -o "$scratch/fchown.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_xattr_app.c" -o "$scratch/xattr.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_remove_xattr_app.c" -o "$scratch/remove_xattr.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_temp_paths_app.c" -o "$scratch/temp_paths.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_mach_time_app.c" -o "$scratch/mach_time.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_math_app.c" -o "$scratch/math.o"
"$clang" -target x86_64-apple-macos13 -O1 -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_open_app.c" -o "$scratch/open.o"
"$clang" -target x86_64-apple-macos13 -O1 -fno-builtin-fopen -fno-builtin-fwrite -fno-builtin-fread \
    -Wall -Wextra -Wpedantic -Werror \
    -c "$fixtures/macho_fclose_app.c" -o "$scratch/fclose.o"

build() {
    directory=$scratch/$1
    fixups=$2
    layout=$3
    shift 3
    mkdir "$directory"
    app_dir=$directory
    library=$directory/libdep.dylib
    install_name=@executable_path/libdep.dylib
    if [ "$layout" != standalone ]; then
        contents=$directory/Fixture.app/Contents
        app_dir=$contents/MacOS
        framework=$contents/Frameworks/Fixture.framework
        mkdir -p "$app_dir" "$framework/Versions/A"
        library=$framework/Versions/A/Fixture
        ln -s A "$framework/Versions/Current"
        ln -s Versions/Current/Fixture "$framework/Fixture"
        cat > "$contents/Info.plist" <<'PLIST'
<plist version="1.0"><dict>
    <key>CFBundleExecutable</key><string>LaunchApp</string>
</dict></plist>
PLIST
        if [ "$layout" = rpath ]; then
            install_name=@rpath/Fixture.framework/Fixture
        else
            install_name=@executable_path/../Frameworks/Fixture.framework/Fixture
        fi
    fi
    for source in dep app; do
        "$clang" -target x86_64-apple-macos13 -O1 -fno-stack-protector \
            -Wall -Wextra -Wpedantic -Werror "$@" \
            -c "$fixtures/macho_launch_$source.c" -o "$directory/$source.o"
    done
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 -dylib "$fixups" \
        -install_name "$install_name" -o "$library" "$directory/dep.o"
    set --
    if [ "$layout" = rpath ]; then
        set -- -rpath @executable_path/../Frameworks
    fi
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" -e _main \
        "$@" -o "$app_dir/LaunchApp" "$directory/app.o" "$library" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    rm "$directory/dep.o" "$directory/app.o"
}

expect() {
    wanted=$1
    shift
    status=0
    "$@" > "$scratch/out" 2> "$scratch/log" || status=$?
    if [ "$status" -ne "$wanted" ]; then
        echo "Expected status $wanted from $*, got $status:" >&2
        cat "$scratch/out" "$scratch/log" >&2
        exit 1
    fi
}

cat > "$scratch/compression-import.tbd" <<'STUB'
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libcompression.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ '_compression_stream_init' ]
...
STUB
cat > "$scratch/compression.c" <<'SOURCE'
#ifdef IMPORT_COMPRESSION
extern int compression_stream_init(void*, int, unsigned)
#ifdef WEAK_IMPORT
    __attribute__((weak_import))
#endif
    ;
// Keep a real bind without calling or simulating a compression API.
static int (*volatile import)(void*, int, unsigned) = compression_stream_init;
#endif

int main(void)
{
#ifdef IMPORT_COMPRESSION
    return import ? 57 : 58;
#else
    return 57;
#endif
}
SOURCE

check_compression_deferral() {
    compression_fixups=$1
    shift
    "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
        -c "$scratch/compression.c" -o "$scratch/compression.o" "$@"
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$compression_fixups" -e _main \
        -o "$scratch/Compression" "$scratch/compression.o" \
        -needed_library "$scratch/stubs/libcompression.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 57 "$launcher" "$scratch/Compression"

    for import_kind in strong weak; do
        set --
        if [ "$import_kind" = weak ]; then
            set -- -DWEAK_IMPORT
        fi
        "$clang" -target x86_64-apple-macos13 -Wall -Wextra -Wpedantic -Werror \
            -DIMPORT_COMPRESSION "$@" -c "$scratch/compression.c" -o "$scratch/compression.o"
        "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$compression_fixups" -e _main \
            -o "$scratch/Compression" "$scratch/compression.o" \
            "$scratch/compression-import.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
        expect 1 "$launcher" "$scratch/Compression"
        grep -F 'cannot defer /usr/lib/libcompression.dylib: imports _compression_stream_init' \
            "$scratch/log"
    done
    echo "libcompression deferral ($compression_fixups): unused load accepted, strong and weak imports rejected"
}

check_process_names() {
    process_fixups=$1
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$process_fixups" -e _main \
        -o "$scratch/ProcessName" "$scratch/process_name.o" "$scratch/stubs/ApplicationServices.tbd" \
        "$scratch/stubs/Foundation.tbd" "$scratch/stubs/CoreFoundation.tbd" \
        "$scratch/stubs/libobjc.A.dylib.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    other_executable=$(readlink "/proc/$$/exe")
    expect 0 "$launcher" "$scratch/ProcessName" ProcessName "$$" "${other_executable##*/}"
    process_contents=$scratch/ProcessName.app/Contents
    mkdir -p "$process_contents/MacOS"
    cp "$scratch/ProcessName" "$process_contents/MacOS/ProcessName"
    cat > "$process_contents/Info.plist" <<'PLIST'
<?xml version="1.0"?><plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>ProcessName</string>
<key>CFBundleDisplayName</key><string>Visible Process</string>
<key>CFBundleName</key><string>Bundle Fallback</string>
</dict></plist>
PLIST
    expect 0 "$launcher" "$process_contents/MacOS/ProcessName" "Visible Process" "$$" "${other_executable##*/}"
    sed -i '/CFBundleDisplayName/d' "$process_contents/Info.plist"
    expect 0 "$launcher" "$process_contents/MacOS/ProcessName" "Bundle Fallback" "$$" "${other_executable##*/}"
    echo "ApplicationServices ($process_fixups): guest and host process names, ownership and error paths verified"
}

check_fchown() {
    fchown_dir=$1
    fchown_fixups=$2
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fchown_fixups" -e _main \
        -o "$fchown_dir/Fchown" "$scratch/fchown.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    "$python" - "$launcher" "$fchown_dir" <<'PY'
import os
from pathlib import Path
import stat
import subprocess
import sys

launcher, directory = sys.argv[1:]
root = Path(directory)
file = root / "ownership-file"
link = root / "ownership-link"
link.symlink_to("missing-target")
owner = os.geteuid()
group = os.getegid()
with file.open("wb") as stream:
    os.fchmod(stream.fileno(), 0o4600)
    if not os.fstat(stream.fileno()).st_mode & stat.S_ISUID:
        raise SystemExit("could not set the ownership fixture's mode")
    link_fd = os.open(link, os.O_PATH | os.O_NOFOLLOW)
    try:
        descriptors = (stream.fileno(), link_fd)
        subprocess.run([launcher, root / "Fchown", *map(str, (*descriptors, owner, group))],
                       pass_fds=descriptors, check=True, timeout=10)
    finally:
        os.close(link_fd)
regular = file.stat()
symlink = link.lstat()
if regular.st_mode & stat.S_ISUID or (regular.st_uid, regular.st_gid) != (owner, group):
    raise SystemExit("guest did not apply the expected regular-file ownership")
if not stat.S_ISLNK(symlink.st_mode) or (symlink.st_uid, symlink.st_gid) != (owner, group):
    raise SystemExit("guest did not apply the expected symlink ownership")
PY
    echo "libSystem ($fchown_fixups): fchown updates file and symlink descriptors, honors ID sentinels and reports EBADF"
}

check_xattr() {
    xattr_dir=$1
    xattr_fixups=$2
    "$linker" -arch x86_64 -platform_version macos 13 13 "$xattr_fixups" -e _main \
        -o "$xattr_dir/Xattr" "$scratch/xattr.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$xattr_fixups" -e _main \
        -o "$xattr_dir/RemoveXattr" "$scratch/remove_xattr.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    "$python" - "$launcher" "$xattr_dir" <<'PY'
import os
from pathlib import Path
import subprocess
import sys

launcher, directory = sys.argv[1:]
root = Path(directory)
target = root / "attribute-file"
link = root / "attribute-link"
target.touch()
link.symlink_to(target.name)
os.setxattr(target, "user.com.apple.quarantine", b"x\x00y")
os.setxattr(target, "user.security.maccompat-control", b"c")
os.setxattr(target, "user.maccompat-keep", b"keep")
subprocess.run([launcher, root / "Xattr", target, link, root / "missing"],
               check=True, timeout=10)
remaining = set(os.listxattr(target))
if {"user.com.apple.quarantine", "user.security.maccompat-control"} & remaining:
    raise SystemExit("guest did not remove the expected user attributes")
if os.getxattr(target, "user.maccompat-keep") != b"keep" or not link.is_symlink():
    raise SystemExit("guest changed the control attribute or link")

dangling = root / "dangling"
dangling.symlink_to("missing")
suffix = "\u0080\u0800\U0001f600".encode("utf-8")
limit = b"x" * (127 - len(suffix)) + suffix
too_long = limit + b"!"
for name in [limit, too_long, b"\xff"]:
    os.setxattr(target, b"user." + name, b"value")
subprocess.run([launcher, root / "RemoveXattr", target, dangling, limit, too_long],
               check=True, timeout=10)
if os.fsdecode(b"user." + limit) in os.listxattr(target):
    raise SystemExit("guest did not remove the 127-byte UTF-8 name")
for name in [too_long, b"\xff"]:
    if os.getxattr(target, b"user." + name) != b"value":
        raise SystemExit(f"rejection changed the host attribute {name!r}")
PY
    echo "libSystem ($xattr_fixups): getxattr and removexattr verify binary data, symlinks and Darwin errors"
}

effective_uid=$(id -u)
for fixups in -fixup_chains -no_fixup_chains; do
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/AllocationError" "$scratch/allocation_error.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    for operation in m c r; do
        expect 73 env "ASAN_OPTIONS=${ASAN_OPTIONS:+$ASAN_OPTIONS:}allocator_may_return_null=1" \
            "$launcher" "$scratch/AllocationError" "$operation"
    done
    expect 2 "$launcher" "$scratch/AllocationError" z
    name=valid$fixups
    build "$name" "$fixups" standalone
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/$name/Center" "$scratch/center.o" "$scratch/stubs/SwiftUI.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 0 "$launcher" "$scratch/$name/Center"
    grep -F 'guest main returned 0' "$scratch/log"
    echo "SwiftUI ($fixups): framework getter returned center in both registers"
    app=$scratch/$name/LaunchApp
    expect 0 "$launcher" "$app"
    grep -F 'guest main returned 0' "$scratch/log"
    expect 41 "$launcher" "$app" status
    expect 16 "$launcher" "$app" unexpected arguments
    # The shell's PID becomes the launcher's, which the guest must report.
    expect 0 sh -c 'exec "$0" "$1" pid "$$"' "$launcher" "$app"
    expect 0 "$launcher" "$app" euid "$effective_uid"
    echo "libSystem ($fixups): geteuid reports the host effective UID ($effective_uid) and preserves guest errno"
    expect 0 "$launcher" "$app" write
    test "$(cat "$scratch/out")" = 'guest wrote this line'
    expect 0 "$launcher" "$app" memory ab/defgh/i
    echo "libSystem ($fixups): __bzero clears the exact range and returns the destination in RAX"
    expect 0 "$launcher" "$app" random
    echo "libSystem ($fixups): arc4random_uniform handles zero and unit bounds and stays below positive bounds through UINT32_MAX"
    expect 0 "$launcher" "$app" scan 13.5.1
    echo "libSystem ($fixups): sscanf verifies version parsing, partial matches, EOF and stack varargs"
    expect 0 "$launcher" "$app" close 9>"$scratch/close-output"
    test "$(cat "$scratch/close-output")" = 'before close'
    echo "libSystem ($fixups): close releases fd 9, preserves guest errno on success and sets EBADF on a repeated close"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main -export_dynamic \
        -o "$scratch/$name/Dlsym" "$scratch/dlsym.o" "$scratch/$name/libdep.dylib" \
        "$scratch/stubs/libSystem.B.dylib.tbd" "$scratch/stubs/CoreFoundation.tbd"
    expect 0 "$launcher" "$scratch/$name/Dlsym"
    echo "libSystem ($fixups): dlsym from initializer and LC_MAIN verifies guest and host exports and misses"
    check_fchown "$scratch/$name" "$fixups"
    check_xattr "$scratch/$name" "$fixups"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/$name/MachTime" "$scratch/mach_time.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 0 "$launcher" "$scratch/$name/MachTime"
    echo "libSystem ($fixups): Mach monotonic ticks and 1:1 timebase verified"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/$name/Math" "$scratch/math.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 0 "$launcher" "$scratch/$name/Math"
    echo "libSystem ($fixups): pow and Darwin double classification verified"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/$name/TempPaths" "$scratch/temp_paths.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    (
        cd "$scratch/$name"
        umask 077
        expect 0 "$launcher" "$scratch/$name/TempPaths"
        set -- dir??????
        test "$#" -eq 1
        test -d "$1"
        test "$(stat -c %a -- "$1")" = 700
        set -- file??????.png
        test "$#" -eq 2
        for file do
            test -f "$file"
            test "$(stat -c %a -- "$file")" = 600
        done
        test "$(cat -- "$@")" = 'guest temporary file'
    )
    echo "libSystem ($fixups): mkdtemp and mkstemps verify names, modes, suffixes and Darwin errors"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/$name/Open" "$scratch/open.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    (
        cd "$scratch/$name"
        umask 027
        ln -s absent-target open-link
        expect 0 "$launcher" "$scratch/$name/Open"
        test -L open-link
        test ! -e absent-target
        test "$(stat -c %a -- open-created)" = 640
        test "$(cat open-created)" = ab
        "$python" "$fixtures/open_lock_peer.py" "$launcher" "$scratch/$name/Open"
    )
    echo "libSystem ($fixups): open verifies Darwin flags, variadic mode and dangling-link descriptors"
    "$linker" -arch x86_64 -platform_version macos 13 13 "$fixups" -e _main \
        -o "$scratch/$name/Fclose" "$scratch/fclose.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 0 "$launcher" "$scratch/$name/Fclose" "$scratch/$name/buffered-output" "$scratch/absent"
    test "$(cat "$scratch/$name/buffered-output")" = 'buffered guest output'
    echo "libSystem ($fixups): fclose flushes output and consumes streams on success and ENOSPC"
    echo "libSystem ($fixups): fread distinguishes EOF from errors; fseek, ftell and rewind preserve 64-bit positions"

    # An initializer pointer outside code is refused before any guest code
    # runs: the dependency's initializer would trap.
    build "invalid$fixups" "$fixups" standalone -DLAUNCH_INVALID_PLAN
    expect 1 "$launcher" "$scratch/invalid$fixups/LaunchApp"
    grep -F 'initializer' "$scratch/log"

    weak_app=$scratch/$name/WeakLibrary
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" -e _main \
        -o "$weak_app" "$scratch/weak_library.o" -weak_library "$scratch/$name/libdep.dylib" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 27 "$launcher" "$weak_app"
    rm "$scratch/$name/libdep.dylib"
    expect 0 "$launcher" "$weak_app"
    expect 1 "$launcher" "$app"
    grep -F 'missing dependency @executable_path/libdep.dylib' "$scratch/log"
    echo "Weak library ($fixups): bound when present, null when missing; required load still rejected"

    for layout in executable-path rpath; do
        build "bundle-$layout$fixups" "$fixups" "$layout"
        expect 0 "$launcher" "$app_dir/LaunchApp"
        grep -F 'guest main returned 0' "$scratch/log"
        if [ "$layout" = rpath ]; then
            mkdir "$directory/alias"
            ln -s "$app_dir/LaunchApp" "$directory/alias/LaunchApp"
            expect 0 "$launcher" "$directory/alias/LaunchApp"
        fi

        # A version symlink within the bundle may not redirect outside it.
        mv "$library" "$directory/OutsideFramework"
        ln -s "$directory/OutsideFramework" "$library"
        expect 1 "$launcher" "$app_dir/LaunchApp"
        grep -F 'path is outside the dependency root' "$scratch/log"
    done
    check_compression_deferral "$fixups"
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" -e _main \
        -o "$scratch/PowerAssertions" "$scratch/iokit.o" "$scratch/stubs/IOKit.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 0 "$launcher" "$scratch/PowerAssertions"
    echo "IOKit ($fixups): missing power service and null argument returned Darwin errors"
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" -e _main \
        -o "$scratch/ConsoleUser" "$scratch/console_user.o" \
        "$scratch/stubs/SystemConfiguration.tbd" "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 0 env USER=fixture-host-user LOGNAME=fixture-host-user "$launcher" "$scratch/ConsoleUser"
    echo "SystemConfiguration ($fixups): no console user and UID/GID slots unchanged"
    check_process_names "$fixups"
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" -e _main \
        -o "$scratch/ZeroRect" "$scratch/zero_rect.o" "$scratch/stubs/Foundation.tbd" \
        "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 0 "$launcher" "$scratch/ZeroRect"
    echo "Foundation ($fixups): NSZeroRect and its height addend bind to positive zero"
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" -e _main \
        -o "$scratch/StackProtector" "$scratch/stack_protector.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    expect 0 "$launcher" "$scratch/StackProtector"
    "$linker" -arch x86_64 -platform_version macos 13.0 13.0 "$fixups" -e _main \
        -o "$scratch/Assert" "$scratch/assert.o" "$scratch/stubs/libSystem.B.dylib.tbd"
    (ulimit -c 0; "$python" - "$launcher" "$scratch/StackProtector" "$scratch/Assert" <<'PY'
import signal
import subprocess
import sys

launcher, stack_protector, assertion = sys.argv[1:]
cases = [
    (stack_protector, "fail", b"logic-compat: guest stack protector failure\n"),
    (assertion, "modern",
     b"Assertion failed: (modern condition), function check_fixture, file fixture.c, line 44.\n"),
    (assertion, "no-function", b"Assertion failed: (unnamed condition), file fixture.c, line 43.\n"),
    (assertion, "legacy", b"fixture.c:42: failed assertion `legacy condition'\n"),
]
for executable, mode, diagnostic in cases:
    result = subprocess.run([launcher, executable, mode], capture_output=True, timeout=8)
    if result.returncode != -signal.SIGABRT or diagnostic not in result.stderr.splitlines(True):
        print(f"{executable} ({mode}): expected {diagnostic!r} and SIGABRT; "
              f"got status {result.returncode}", file=sys.stderr)
        sys.stderr.buffer.write(result.stderr)
        sys.exit(1)
PY
    )
    echo "Stack protector ($fixups): initialized before guest constructors; failure terminates with SIGABRT"
    echo "Assertions ($fixups): named, null and legacy function arguments print diagnostics and terminate with SIGABRT"
    echo "launch fixture ($fixups): all cases behaved as expected"
done
expect 1 "$launcher" "$scratch/does-not-exist"
