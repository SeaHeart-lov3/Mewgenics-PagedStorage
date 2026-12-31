param([Parameter(Mandatory=$true)][string]$Loader)
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot\.."
try{
    & .\build.ps1
    $dest=[IO.Path]::GetFullPath("$PWD\dist")
    $name='PagedStorage-0.2.17-Steam'
    $stage="$dest\$name"
    $data="$stage\data"
    $files="$data\files"
    $null=[IO.Directory]::CreateDirectory("$files\mods\PagedStorage\swfs")
    $zig=(Get-Command zig -CommandType Application).Source
    & $zig cc -DPS_STEAM_PACKAGE=1 -target x86_64-windows-gnu -shared -O2 -s -Wall -Wextra -Werror src/native/paged_storage.c -o build/PagedStorage-Steam.dll -lbcrypt -luser32 -lshell32
    if($LASTEXITCODE){throw 'Steam build failed'}
    if((Get-FileHash -LiteralPath "$Loader").Hash -ne '545694A143FB2E082AD7F17AD848E26E3D62165EE79E3F83EE183EA88909C1E5'){throw 'Mewjector mismatch'}
    Copy-Item -LiteralPath "$Loader" -Destination $files -Force
    "[Chainloader]`r`nScanPath=mods`r`nScanGameDir=0`r`nEnabled=1`r`nLogging=1`r`nEnableEPFallback="|Set-Content "$files\chainloader.ini" -Encoding ASCII
    Copy-Item build/PagedStorage-Steam.dll "$files\mods\PagedStorage.dll" -Force
    Copy-Item build/assets/modinfo.gon "$files\mods\PagedStorage" -Force
    Copy-Item build/assets/swfs/paged_storage.swf,build/assets/swfs/swflist.gon.append "$files\mods\PagedStorage\swfs" -Force
    Copy-Item licenses/ImprovedInventory-LICENSE.txt "$data\ImprovedInventory-LICENSE.txt" -Force
    Copy-Item licenses/Mewjector-LICENSE.txt "$data\Mewjector-LICENSE.txt" -Force
    Copy-Item package/setup.ps1 $data -Force
    foreach($mode in 'install','uninstall','restore'){
        $label=if($mode -eq 'install'){'Install'}elseif($mode -eq 'restore'){'Restore'}else{'Uninstall'}
        @('@echo off','setlocal',('powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0data\setup.ps1" '+$mode),'set "rc=%errorlevel%"','pause','exit /b %rc%') -join "`r`n"|Set-Content "$stage\$label.bat" -Encoding ASCII
    }
    Copy-Item package/README.txt $stage -Force
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $temp="$dest\$name-$([guid]::NewGuid()).zip"
    [IO.Compression.ZipFile]::CreateFromDirectory($stage,$temp,[IO.Compression.CompressionLevel]::Optimal,$true,[Text.Encoding]::UTF8)
    Move-Item -LiteralPath $temp -Destination "$dest\$name.zip" -Force
}finally{Pop-Location}