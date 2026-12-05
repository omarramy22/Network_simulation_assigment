#!/bin/bash
# Usage: demo.sh <program> [args...]   e.g. demo.sh q2c --maxMiB=64
# Prints the ns-3 version and the exact command, then runs it (output files go to ~/screens).
D=~/ns-allinone-3.42/ns-3.42
export LD_LIBRARY_PATH=$D/build/lib
mkdir -p ~/screens && cd ~/screens
prog=$1; shift
echo "ns-3 version: $(cat $D/VERSION)"
echo "Command: $D/build/scratch/ns3.42-$prog $*"
echo "-----------------------------------------------"
$D/build/scratch/ns3.42-$prog "$@"
