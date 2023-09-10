@echo off
setlocal

set "folder=tests\"
set "pattern=test_"

for %%F in ("%folder%\%pattern%*.exe") do (
    echo Running %%F
    %%F
)

endlocal