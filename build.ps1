$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $zig = (Get-Command zig -CommandType Application).Source
    $null = New-Item -ItemType Directory -Force build/assets
    Copy-Item package/modinfo.gon build/assets -Force
    py -3.11 -X utf8 tools/build_assets.py
    if ($LASTEXITCODE) { throw 'Asset build failed' }
    foreach ($test in @('test_pages','test_integration')) {
        & $zig cc -O2 -Wall -Wextra -Werror -UNDEBUG "tools/$test.c" -o "build/$test.exe" -lbcrypt -luser32 -lshell32
        if ($LASTEXITCODE) { throw "Cannot compile $test" }
        & ".\build\$test.exe"
        if ($LASTEXITCODE) { throw "$test failed" }
    }
    & $zig cc -target x86_64-windows-gnu -shared -O2 -Wall -Wextra -Werror src/native/paged_storage.c -o build/PagedStorage.dll -lbcrypt -luser32 -lshell32
    if ($LASTEXITCODE) { throw 'DLL build failed' }
} finally { Pop-Location }
