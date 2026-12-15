#!/bin/bash
ls /home/dev/ff/gecko/dom/script/ | head -30
echo ===
grep -rn "mURI" /home/dev/ff/gecko/dom/script/*.h | head -10
