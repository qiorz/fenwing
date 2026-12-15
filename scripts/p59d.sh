#!/bin/bash
grep -rln "class ScriptLoadRequest" /home/dev/ff/gecko --include=*.h | head -5
echo ===
grep -rn "mURI" /home/dev/ff/gecko/dom/script/ScriptLoader.h | head -5
grep -rn "GetURI()" /home/dev/ff/gecko/dom/script/ScriptLoader.cpp | head -5
