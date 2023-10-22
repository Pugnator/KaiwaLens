@echo off
setlocal

set "folder=tests\lua"
set "pattern=test_"

:: List of tests to skip
set "skip_tests=test_update.lua, test_kana.lua"

for %%F in ("%folder%\%pattern%*.lua") do (
    :: Extract just the file name from the full path
    set "fileName=%%~nxF"
    :: Check if test is in the skip list
    echo.|set /p="Checking %%F... "
    set "skip_this_test=0"
    for %%S in (%skip_tests%) do (
        if "!fileName!"=="%%S" (
            set "skip_this_test=1"
            break
        )
    )
    
    :: If skip_this_test is set to 1, skip the test
    if "!skip_this_test!"=="1" (
        echo Skipped.
    ) else (
        echo Running...
        build\bin\wakacmd.exe --script="%%F"
    )
)
endlocal
