#!/usr/bin/env python3
"""Fail CI if the sample's release APK includes its test harness."""
from pathlib import Path
from zipfile import ZipFile

apk, = Path("app/build/outputs/apk/release").glob("*.apk")
with ZipFile(apk) as archive:
    libraries = [name for name in archive.namelist() if name.endswith(".so")]
    if not any(name.endswith("/libapp.so") for name in libraries):
        raise SystemExit("Missing native app library")
    for name in libraries:
        if name.endswith(("/libapp_tests.so", "/libjunit-gtest.so")):
            raise SystemExit(f"Test library in release APK: {name}")
    for name in archive.namelist():
        if name.endswith(".dex"):
            dex = archive.read(name)
            for marker in (b"Lorg/junit/Test;", b"Landroidx/test/ext/junitgtest/GtestRunner;"):
                if marker in dex:
                    raise SystemExit(f"Test class in release APK: {marker.decode()}")
print(f"{apk}: {apk.stat().st_size:,} bytes, no test harness")
