#!/bin/bash
# Double-click to build (if anything changed) and open the display simulator.
cd "$(dirname "$0")" || exit
echo "Building the simulator (about 10 seconds the first time)..."
make -s -j"$(sysctl -n hw.ncpu)" all && exec ./build/simulator
echo; read -rp "It didn't build. Press Return to close. "
