#!/bin/sh
# Builds the Swift writing's test programs for this Mac, with the names of the C++ ones in core/build:
#   out/native/swift/{fit_cli,texture_cli,avatar_cli,capture_cli,speech_cli}
# Hold them to the same checks as the C++:  AVC_CLI_DIR=out/native/swift .venv/bin/python tests/run.py
set -e
cd "$(dirname "$0")/../.."
N=ios-capture/NativeCore
T=ios-capture/NativeCoreTools
OUT=out/native/swift
mkdir -p $OUT
for tool in fit texture avatar capture speech; do
    swiftc -O -wmo $N/*.swift $T/$tool/main.swift -o $OUT/${tool}_cli
done
echo "built $OUT/fit_cli, texture_cli, avatar_cli, capture_cli and speech_cli"
