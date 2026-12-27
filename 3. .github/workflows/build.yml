name: Build iOS Dylib

on:
  push:
    branches: [ main, master ]
  workflow_dispatch:

jobs:
  build:
    runs-on: macos-latest
    steps:
      - name: Checkout code
        uses: actions/checkout@v4

      - name: Compile Unity120FPS.dylib
        run: |
          SDK_PATH=$(xcrun --sdk iphoneos --show-sdk-path)
          clang -arch arm64 -isysroot "$SDK_PATH" -miphoneos-version-min=15.0 -dynamiclib -install_name @rpath/Unity120FPS.dylib Tweak.c -o Unity120FPS.dylib
          codesign -f -s - Unity120FPS.dylib

      - name: Upload Artifact
        uses: actions/upload-artifact@v4
        with:
          name: Unity120FPS
          path: Unity120FPS.dylib
