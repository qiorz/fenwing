#!/bin/bash
cd /home/dev/ff/gecko/ports/ohos
grep -n 'show\|hide' geckoview.cpp | grep -i 'ime\|InputMethod\|callback' | head -20
echo ===
grep -n 'gComponent\|gNativeWindow\|static.*OH_NativeXComponent' geckoview.cpp | head -20
