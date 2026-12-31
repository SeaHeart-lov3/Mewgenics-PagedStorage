$ErrorActionPreference='Stop'
$dir=[IO.Directory]::CreateDirectory("$PWD\build\安装 测试-$([guid]::NewGuid())").FullName
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory("$PWD\dist\PagedStorage-0.2.19-Steam.zip",$dir)
$stage="$dir\PagedStorage-0.2.19-Steam"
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
    $other='"686060"|{|"LaunchOptions" "ignore { }"|}|'
    $head='"UserLocalConfigStore"|{|"Other"|{|'+$other+'}|"Software"|{|"Valve"|{|"Steam"|{|"Apps"|{|'
    $app='"686060"|{|"cloud"|{|"LaunchOptions" "nested"|}|'+$launch+'}|'
    $tail='}|}|}|}|"Extra"|{|'+$other+'}|}|'
    $nl=if($prior){"`n"}else{"`r`n"}
    $raw=($head+$app+$tail).Replace('|',"`r`n").Replace("`r`n",$nl)
    foreach($bad in (($head+$app+$app+$tail),($head+'"686060"|{|"LaunchOptions" "a"|"LaunchOptions" "b"|}|'+$tail))){
        [IO.File]::WriteAllText($cfg,$bad.Replace('|',$nl),$utf8)
        try{Read-Options $cfg;throw 'duplicate accepted'}catch{if($_.Exception.Message -notmatch '多个|重复'){throw}}
    }
    [IO.File]::WriteAllText($cfg,($head+$tail).Replace('|',$nl),$utf8)
    if(Read-Options $cfg){throw 'wrong branch'}
    [IO.File]::WriteAllText($cfg,$raw,$utf8)
    if($prior){
        Copy-Item "$stage\data\files\version.dll" $game -Force
        'Enabled=1'|Set-Content "$game\chainloader.ini"
        'old'|Set-Content "$game\mods\PagedStorage.dll"
    }
    Invoke-Package $steam install
    $o=Read-Options $cfg
    if(($prior -and $o.Value.Replace((Add-ModPath ([pscustomobject]@{Value=$prior;Exists=$true}) "$game\mods\PagedStorage").Part,'') -cne $prior) -or !$o.Raw.Contains($other.Replace('|',$nl)) -or !$o.Raw.Contains('"nested"')){throw 'unrelated settings changed'}
    Write-Host $o.Value
    if(([regex]::Matches($o.Value,'-modpaths')).Count -ne 1 -or !$o.Value.Contains('PagedStorage') -or !(Test-Path "$game\mods\PagedStorage.dll")){throw 'bad install'}
    if([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes("$game\mods\PagedStorage.dll")).Contains('page-test')){throw 'marker'}
    $installed=[IO.File]::ReadAllText($cfg)
    $manifest="$game\.PagedStorage-install\state.json"
    $dll="$game\mods\PagedStorage.dll"
    $expected=(Get-FileHash $dll).Hash
    $state=Get-Content $manifest -Raw -Encoding UTF8|ConvertFrom-Json
    'previous release'|Set-Content $dll
    ($state.Files|Where-Object Name -eq 'mods\PagedStorage.dll').Hash=(Get-FileHash $dll).Hash
    $state|ConvertTo-Json -Depth 5|Set-Content $manifest -Encoding UTF8
    if(!$prior){
        $swf="$game\mods\PagedStorage\swfs\paged_storage.swf"
        'old swf'|Set-Content $swf
        ($state.Files|Where-Object Name -eq 'mods\PagedStorage\swfs\paged_storage.swf').Hash=(Get-FileHash $swf).Hash
        $state|ConvertTo-Json -Depth 5|Set-Content $manifest -Encoding UTF8
        $before=(Get-FileHash $manifest).Hash
        $handle=[IO.File]::Open($swf,'Open','Read','Read')
        $failed=$false
        try{Invoke-Package $steam install}catch{$failed=$true}finally{$handle.Dispose()}
        if(!$failed -or (Get-Content $dll) -ne 'previous release' -or (Get-FileHash $manifest).Hash -ne $before){throw 'rollback'}
    }
    Invoke-Package $steam install
    if((Get-FileHash $dll).Hash -ne $expected -or [IO.File]::ReadAllText($cfg) -cne $installed){throw 'upgrade'}
    $last=Get-ChildItem "$game\.PagedStorage-backups" -Directory|Where-Object Name -match '^\d{8}-'|Sort-Object Name|Select-Object -Last 1
    if((Get-Content "$($last.FullName)\PagedStorageLayouts\test.pages") -ne 'TEST'){throw 'layout backup'}
    Invoke-Package $steam install
    if(!$prior){
        $name='campaign01-1234567890abcdef.pages'
        $target="$game\mods\PagedStorageLayouts\$name"
        $bytes=New-Object byte[] 48
        [BitConverter]::GetBytes([int]0x4B425350).CopyTo($bytes,0)
        $bytes[4]=2;$bytes[8]=1;$bytes[24]=7;$bytes[32]=17
        [IO.File]::WriteAllBytes("$target.history-0",$bytes)
        $bytes[20]=2;$bytes[44]=1
        [IO.File]::WriteAllBytes($target,$bytes)
        [IO.File]::WriteAllBytes("$target.history-1",$bytes)
        $choices=@(Get-LayoutChoices $game)
        if($choices.Count -ne 1 -or $choices[0].Count -ne 1){throw 'backup filtering'}
        $hash=(Get-FileHash $target).Hash
        # Only the disposable fixture is involved, independent of a live Steam session.
        & {
            function Get-Process { param($Name,$ErrorAction) }
            Request-LayoutRestore $game $choices[0]
        }
        if((Get-FileHash $target).Hash -ne $hash -or (Get-FileHash "$target.restore").Hash -ne $choices[0].Hash){throw 'restore request'}
    }
    Invoke-Package $steam uninstall
    if([IO.File]::ReadAllText($cfg) -cne $raw -or (Get-Content $layout) -ne 'TEST'){throw 'config'}
    if($prior){if((Get-Content "$game\mods\PagedStorage.dll") -ne 'old' -or !(Test-Path "$game\version.dll")){throw 'old'}}
    elseif((Test-Path "$game\version.dll") -or (Test-Path "$game\mods\PagedStorage.dll")){throw 'clean'}
}
[IO.File]::Delete("$game\Mewgenics.exe")
'PASS'
