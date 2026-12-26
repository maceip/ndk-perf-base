#!/usr/bin/env bash
# Builds the native benchmarks in release mode and runs them on the connected
# device. To compare them with the main branch, use
# `./gradlew compareNativeBenchmarks` instead. Arguments are passed on to Google Benchmark, for example:
#   ./benchmark.sh --benchmark_filter=matmul --benchmark_repetitions=5
# Set CPUS to a hex mask to stay on certain cores, which makes short benchmarks
# much more repeatable. CPUS=40 is only cpu6, the fastest core of a Pixel 11.
set -euo pipefail
cd "$(dirname "$0")"

./gradlew -q :app:buildNativeBenchmarks
adb push app/build/native-checks/app_benchmarks/app_benchmarks /data/local/tmp/ >/dev/null
adb shell ${CPUS:+taskset "$CPUS"} /data/local/tmp/app_benchmarks "$@"
