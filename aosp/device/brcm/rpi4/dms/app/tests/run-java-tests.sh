#!/usr/bin/env bash
# aosp/device/brcm/rpi4/dms/app/tests/run-java-tests.sh
#
# Test JVM cho các lớp thuần logic của DmsMonitor (không đụng android.*).
# Biên dịch đúng những tệp cần thiết thay vì cả cây java/: phần còn lại cần
# android.jar, và một test logic không nên phụ thuộc vào SDK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../java/com/android/car/dmsmonitor"
AOSP="${AOSP:-/home/huynn/aosp/source}"
JUNIT="${JUNIT:-$AOSP/out/soong/.intermediates/external/junit/junit/android_common/javac/junit.jar}"
HAMCREST="${HAMCREST:-$AOSP/out/soong/.intermediates/external/hamcrest/hamcrest-core/hamcrest/android_common/javac/hamcrest.jar}"
CP="$JUNIT:$HAMCREST"

OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

javac -encoding UTF-8 -d "$OUT" -cp "$CP" \
    "$SRC/DmsProps.java" "$SRC/HealthVector.java" "$SRC/DriverStatus.java" \
    "$HERE/DriverStatusTest.java"
java -cp "$OUT:$CP" org.junit.runner.JUnitCore com.android.car.dmsmonitor.DriverStatusTest
