#!/bin/bash
grep -n "OnStreamComplete\|RunScript\|EvaluateScript\|void ScriptLoader::" /home/dev/ff/gecko/dom/script/ScriptLoader.cpp | head -30
