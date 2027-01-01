# Source this to get idf.py. Everything it needs is in ../toolkit (not in git; see board/README.md).
H="$(cd "$(dirname "${BASH_SOURCE[0]:-${(%):-%x}}")/.." && pwd)"
export IDF_TOOLS_PATH="$H/toolkit/espressif" PATH="/opt/homebrew/opt/python@3.13/libexec/bin:/opt/homebrew/bin:$PATH"
. "$H/toolkit/esp-idf-v5.5.7/export.sh" > /dev/null 2>&1
export PATH="$H/toolkit/espressif/tools/ninja/1.12.1:$PATH"
