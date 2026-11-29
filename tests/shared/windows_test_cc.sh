#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

if (($# == 0)); then
    printf 'usage: windows_test_cc.sh <gcc> [arguments...]\n' >&2
    exit 2
fi

compiler=$1
shift

if [[ "${MANGROVE_WINDOWS_TEST_PROFILE:-}" == "heap" ]]; then
    arguments=()
    for argument in "$@"; do
        case "$argument" in
            -fsanitize=*|-fno-sanitize=*|-fsanitize-recover=*|-fno-sanitize-recover=*)
                ;;
            *)
                arguments+=("$argument")
                ;;
        esac
    done
    exec "$compiler" "${arguments[@]}" \
        -fsanitize=undefined -fno-sanitize-recover=all \
        -DMANGROVE_HOST_UBSAN_PROFILE=1
fi

exec "$compiler" "$@"
