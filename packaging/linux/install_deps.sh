#!/bin/bash
# Install the Ubuntu 26.04 packages KaiwaLens builds with, from the one list
# beside this script (ubuntu-26.04.packages).
#
# Usage: install_deps.sh [--list] [group ...]
#
#   (no group)   base gcc libs test package: a developer's whole build,
#                tests and .deb
#   group ...    only those groups, e.g. `base clang libs` for the strict job
#   --list       print the packages, one per line, and install nothing
#
# Runs apt-get as root, or through sudo when it is not root. It installs and
# never removes; packages already present are left as they are.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
list="$here/ubuntu-26.04.packages"
[[ -f "$list" ]] || { echo "install_deps.sh: $list is missing" >&2; exit 1; }

print_only=0
groups=()
for arg in "$@"; do
    case "$arg" in
        --list) print_only=1 ;;
        -h|--help) sed -n '2,13p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        -*) echo "install_deps.sh: unknown option $arg" >&2; exit 2 ;;
        *) groups+=("$arg") ;;
    esac
done
[[ ${#groups[@]} -gt 0 ]] || groups=(base gcc libs test package)

# The groups the list defines, so a misspelt one fails rather than
# installing nothing.
mapfile -t known < <(sed -n 's/^\[\([a-z0-9_-]*\)\][[:space:]]*$/\1/p' "$list")
for g in "${groups[@]}"; do
    [[ " ${known[*]} " == *" $g "* ]] || { echo "install_deps.sh: no group [$g] in $list (have: ${known[*]})" >&2; exit 2; }
done

# Each wanted group's packages, comments and blank lines dropped, in list
# order, each once.
mapfile -t packages < <(awk -v want=" ${groups[*]} " '
    { sub(/#.*/, ""); gsub(/^[ \t]+|[ \t]+$/, "") }
    $0 == "" { next }
    /^\[.*\]$/ { group = substr($0, 2, length($0) - 2); next }
    index(want, " " group " ") && !seen[$0]++ { print }
' "$list")

if [[ $print_only -eq 1 ]]; then
    printf '%s\n' "${packages[@]}"
    exit 0
fi

# Other releases are best effort: say so, and go on.
if [[ -r /etc/os-release ]]; then
    . /etc/os-release
    if [[ "${ID:-}" != ubuntu || "${VERSION_ID:-}" != 26.04 ]]; then
        echo "install_deps.sh: this list is for Ubuntu 26.04; this is ${PRETTY_NAME:-unknown}. Package names may differ." >&2
    fi
fi

sudo=()
if [[ $(id -u) -ne 0 ]]; then
    command -v sudo > /dev/null || { echo "install_deps.sh: run as root, or install sudo" >&2; exit 1; }
    sudo=(sudo)
fi

echo "Installing ${#packages[@]} packages (groups: ${groups[*]})"
export DEBIAN_FRONTEND=noninteractive
"${sudo[@]}" apt-get update -y
"${sudo[@]}" apt-get install -y --no-install-recommends "${packages[@]}"
