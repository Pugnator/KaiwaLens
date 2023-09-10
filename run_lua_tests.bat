@echo off
setlocal

set "folder=tests\lua"
set "pattern=test_"

for %%F in ("%folder%\%pattern%*.lua") do (
    echo Running %%F
    wakacmd --script="%%F"
)

endlocal