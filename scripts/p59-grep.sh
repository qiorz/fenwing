#!/bin/bash
cd /home/dev/ff/gecko/dom/script
grep -n "StartLoad\|OnStopRequest\|RunScript\|ProcessRequest" ScriptLoader.cpp | head -20
echo ===
grep -n "RunScript\|StartScript" /home/dev/ff/gecko/parser/html/nsHtml5TreeOpExecutor.cpp | head -20
