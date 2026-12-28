#!/bin/sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_i2c_probe.c -o "$tmp/test"
"$tmp/test"
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_bridge.c -o "$tmp/bridge"
"$tmp/bridge"
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_rxcheck.c -o "$tmp/rx"
"$tmp/rx"
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_rxtrial.c -o "$tmp/trial"
"$tmp/trial"
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_rxphy.c -o "$tmp/phy"
"$tmp/phy"
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_dma_audit.c -o "$tmp/dma"
"$tmp/dma"
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_capture.c -o "$tmp/capture"
"$tmp/capture"
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_cli.c -o "$tmp/cli"
"$tmp/cli"
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_pcie_audit.c -o "$tmp/pcie"
"$tmp/pcie"
${CC:-cc} -std=c99 -Wall -Wextra -Werror -O2 scripts/unicam/tests/test_c790_isolation.c -o "$tmp/isolation"
"$tmp/isolation"
