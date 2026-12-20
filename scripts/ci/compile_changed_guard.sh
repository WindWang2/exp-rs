#!/usr/bin/env sh
# GCC same-pattern scanner: flags test sources passing a const double buffer
# to an API taking double* (the [-fpermissive] class that broke master CI,
# run 50308062127). Parses with the sibling Python script; exit 1 on any hit.
exec python3 "$(dirname "$0")/compile_changed_guard.py" "${1:-.}"
