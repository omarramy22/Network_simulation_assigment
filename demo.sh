#!/bin/bash
# Usage: demo.sh <payload>   - shows ns-3 version, the exact command, then the full ping output
D=~/ns-allinone-3.42/ns-3.42
export LD_LIBRARY_PATH=$D/build/lib
cd "$D"
echo "ns-3 version: $(cat VERSION)"
echo "Command: ./build/scratch/ns3.42-lan-ping --payload=${1:-72} --stop=11"
echo "-----------------------------------------------"
./build/scratch/ns3.42-lan-ping --payload=${1:-72} --stop=11
