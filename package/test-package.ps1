$ErrorActionPreference='Stop'
$dir=[IO.Directory]::CreateDirectory("$PWD\build\安装 测试-$([guid]::NewGuid())").FullName
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory("$PWD\dist\PagedStorage-0.2.15-Steam.zip",$dir)
$stage="$dir\PagedStorage-0.2.15-Steam"
. "$stage\data\setup.ps1"
$steam="$dir\Steam"
$lib="$dir\游戏 库"
$game="$lib\steamapps\common\Mewgenics"
$cfg="$steam\userdata\123\config\localconfig.vdf"
foreach($d in "$steam\steamapps","$game\mods\PagedStorageLayouts",(Split-Path $cfg)){$null=[IO.Directory]::CreateDirectory($d)}
$real=Find-Game (Get-ItemProperty HKCU:\Software\Valve\Steam).SteamPath
Copy-Item "$real\Mewgenics.exe" $game
('"path" "'+$lib.Replace('\','\\')+'"')|Set-Content "$steam\steamapps\libraryfolders.vdf" -Encoding UTF8
'"installdir" "Mewgenics"'|Set-Content "$lib\steamapps\appmanifest_686060.acf" -Encoding ASCII
$layout="$game\mods\PagedStorageLayouts\test.pages"
'TEST'|Set-Content $layout
foreach($prior in '','-windowed -modpaths \"D:\\other mod\"','-windowed'){
    $launch=if($prior){"`t`t`"LaunchOptions`"`t`"$prior`"`r`n"}else{''}
    $raw="`"apps`"`r`n{`r`n`t`"686060`"`r`n`t{`r`n"+$launch+"`t`t`"cloud`"`r`n`t`t{`r`n`t`t}`r`n`t}`r`n}`r`n"
    [IO.File]::WriteAllText($cfg,$raw,$utf8)
    if($prior){
        Copy-Item "$stage\data\files\version.dll" $game -Force
        'Enabled=1'|Set-Content "$game\chainloader.ini"
        'old'|Set-Content "$game\mods\PagedStorage.dll"
    }
    Invoke-Package $steam install
    $o=Read-Options $cfg
    Write-Host $o.Value
    if(([regex]::Matches($o.Value,'-modpaths')).Count -ne 1 -or !$o.Value.Contains('PagedStorage') -or !(Test-Path "$game\mods\PagedStorage.dll")){throw 'bad install'}
    if([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes("$game\mods\PagedStorage.dll")).Contains('page-test')){throw 'marker'}
    Invoke-Package $steam uninstall
    if([IO.File]::ReadAllText($cfg) -cne $raw -or (Get-Content $layout) -ne 'TEST'){throw 'config'}
    if($prior){if((Get-Content "$game\mods\PagedStorage.dll") -ne 'old' -or !(Test-Path "$game\version.dll")){throw 'old'}}
    elseif((Test-Path "$game\version.dll") -or (Test-Path "$game\mods\PagedStorage.dll")){throw 'clean'}
}
[IO.File]::Delete("$game\Mewgenics.exe")
'PASS'
