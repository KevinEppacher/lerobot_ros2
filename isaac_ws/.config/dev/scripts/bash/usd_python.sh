#!/usr/bin/env bash
# Load Isaac's bundled OpenUSD without launching Kit.
set -e
usd=(/isaac-sim/extscache/omni.usd.libs-*)
export PYTHONPATH="${usd[0]}:$PYTHONPATH"
export LD_LIBRARY_PATH="${usd[0]}/bin:$LD_LIBRARY_PATH"
exec /isaac-sim/python.sh "$@"
