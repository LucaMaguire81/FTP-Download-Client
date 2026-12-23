#!/usr/bin/env bash
#
# Build the download client and run its tests:
#   1. URL parsing and usage (checked through the exit status)
#   2. integration against a mock FTP server (mock_ftp_server.py)
#
# The build uses -Werror and the address/undefined sanitizers, so the tests also
# act as a compiler warning check and a memory-safety check.

set -u

cd "$(dirname "$0")/.."

CC=${CC:-cc}
CFLAGS=${CFLAGS:-"-Wall -Wextra -Werror -std=gnu11 -g -fsanitize=address,undefined -fno-sanitize=alignment -fno-omit-frame-pointer"}

outdir=$(mktemp -d)
trap 'rm -rf "$outdir"' EXIT
bin="$outdir/download"

echo "== Building (warnings as errors, address/undefined sanitizers) =="
# shellcheck disable=SC2086
if ! $CC $CFLAGS -o "$bin" src/download.c; then
  echo "BUILD FAILED"
  exit 1
fi

export ASAN_OPTIONS=detect_leaks=0
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1

fail=0

# run_exit <expected-status> [args...]
run_exit() {
  local expected=$1
  shift
  "$bin" "$@" >/dev/null 2>&1
  local got=$?
  if [ "$got" -eq "$expected" ]; then
    echo "PASS exit $expected: $*"
  else
    echo "FAIL exit $expected, got $got: $*"
    fail=1
  fi
}

echo
echo "== URL parsing and usage (exit status) =="
run_exit 1
run_exit 1 -q
run_exit 1 -q a b
run_exit 2 "http://host/file"
run_exit 2 "ftp://"
run_exit 2 "ftp://host"
run_exit 2 "ftp:///file"
run_exit 2 "ftp://host:0/file"
run_exit 2 "ftp://host:70000/file"
run_exit 2 "ftp://host/file;type=d"
run_exit 2 "ftp://host/file;type=x"
run_exit 2 "ftp://user@/file"
run_exit 3 "ftp://nonexistent.invalid/file"

echo
echo "== Integration against a mock FTP server =="
if ! python3 tests/mock_ftp_server.py "$bin"; then
  fail=1
fi

echo
if [ "$fail" -ne 0 ]; then
  echo "TESTS FAILED"
  exit 1
fi
echo "ALL TESTS PASSED"
