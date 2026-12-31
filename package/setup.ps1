$ErrorActionPreference='Stop'
$utf8=New-Object Text.UTF8Encoding($false,$true)
function Find-Game($root) {
    $libs=@($root)
    $index=Join-Path $root 'steamapps\libraryfolders.vdf'
    if(Test-Path -LiteralPath $index){
        foreach($line in [IO.File]::ReadAllLines($index)){
            if($line -match '^\s*"path"\s+"([^"]+)"'){ $libs+=$Matches[1].Replace('\\','\') }
        }
    }
    foreach($lib in $libs){
        $acf=Join-Path $lib 'steamapps\appmanifest_686060.acf'
        if(!(Test-Path -LiteralPath $acf)){continue}
        if([IO.File]::ReadAllText($acf) -match '(?im)^\s*"installdir"\s+"([^"\\/]+)"'){
            $game=Join-Path $lib ('steamapps\common\'+$Matches[1])
            if(Test-Path -LiteralPath "$game\Mewgenics.exe"){return (Get-Item -LiteralPath $game).FullName}
        }
    }
    throw '没有找到 Steam 版喵喵的结合。'
}
function Read-Options($file){
    $raw=$utf8.GetString([IO.File]::ReadAllBytes($file))
    # Match structural lines only. Quoted values can contain braces and escaped quotes.
    $target='UserLocalConfigStore/Software/Valve/Steam/apps/686060'
    $stack=New-Object 'System.Collections.Generic.List[string]'
    $pattern='(?im)^([ \t]*)(?:"([^"\r\n]*)"\s*\{[ \t]*\r?\n|\}[ \t]*\r?$|"LaunchOptions"([^\r\n]*))'
    $found=$false;$inside=$false;$exists=$false
    foreach($m in [regex]::Matches($raw.TrimStart([char]0xfeff),$pattern)){
        if($m.Groups[2].Success){
            $stack.Add($m.Groups[2].Value)
            if($stack.Count -eq 6 -and ($stack -join '/') -eq $target){
                if($found){throw 'Steam 的 apps 下存在多个喵喵的结合配置，未修改。'}
                $found=$true;$inside=$true
                $pos=$m.Index+$m.Length
                $nl=if($m.Value.EndsWith("`r`n")){"`r`n"}else{"`n"}
                $prefix=$m.Groups[1].Value+"`t`"LaunchOptions`"`t`t`""
                $suffix='"'+$nl;$val=''
            }
        }elseif($m.Groups[3].Success){
            if(!$inside -or $stack.Count -ne 6){continue}
            $line=$m.Groups[3]
            $opt=[regex]::Match($line.Value,'^[ \t]+"((?:\\.|[^"\\\r\n])*)"[ \t]*$')
            if($exists -or !$opt.Success){throw '启动选项重复或格式不支持，未修改。'}
            $exists=$true;$prefix='';$suffix=''
            $pos=$line.Index+$opt.Groups[1].Index;$val=$opt.Groups[1].Value
        }else{
            if(!$stack.Count){throw 'Steam 配置括号不匹配，未修改。'}
            if($stack.Count -eq 6){$inside=$false}
            $stack.RemoveAt($stack.Count-1)
        }
    }
    if($stack.Count){throw 'Steam 配置未闭合，未修改。'}
    if(!$found){return}
    if($raw.StartsWith([string][char]0xfeff,[StringComparison]::Ordinal)){$pos++}
    [pscustomobject]@{File=$file;Raw=$raw;Pos=$pos;Value=$val;Prefix=$prefix;Suffix=$suffix;Exists=$exists}
}
function Set-OptionsText($o,$value,$removeLine){
    if($removeLine -and $o.Exists -and !$value){
        $a=$o.Raw.LastIndexOf("`n",$o.Pos)+1;$b=$o.Raw.IndexOf("`n",$o.Pos)+1
        return $o.Raw.Remove($a,$b-$a)
    }
    return $o.Raw.Remove($o.Pos,$o.Value.Length).Insert($o.Pos,$o.Prefix+$value+$o.Suffix)
}
function Write-Options($o,$text){
    if($text -ceq $o.Raw){return}
    if($utf8.GetString([IO.File]::ReadAllBytes($o.File)) -cne $o.Raw){throw 'Steam 配置已变化，请退出 Steam 后重试。'}
    $tmp=$o.File+'.'+[guid]::NewGuid()
    try{
        [IO.File]::WriteAllText($tmp,$text,$utf8)
        if(!(Read-Options $tmp)){throw '写入前校验失败。'}
        [IO.File]::Replace($tmp,$o.File,($tmp+'.bak'))
        [IO.File]::Delete($tmp+'.bak')
    }finally{if([IO.File]::Exists($tmp)){[IO.File]::Delete($tmp)}}
}
function Add-ModPath($o,$path){
    $arg='\"'+$path.Replace('\','\\')+'\"'
    $old=$o.Value
    if($old -match '(?i)PagedStorage|%command%'){throw '已有分页仓库路径或自定义启动器，请先检查 Steam 启动选项。'}
    $m=[regex]::Match($old,'(?i)(?:^|\s)-modpaths(?=\s|$)')
    if($m.Success){$at=$m.Index+$m.Length;$part=' '+$arg}
    else{$at=$old.Length;$part='-modpaths '+$arg;if($old){$part=' '+$part}}
    [pscustomobject]@{Old=$old;New=$old.Insert($at,$part);Part=$part;Arg=$arg;Created=!$o.Exists}
}
function Remove-ModPath($o,$state){
    if($o.Value -ceq $state.New){return Set-OptionsText $o $state.Old $state.Created}
    $arg=[string]$state.Arg
    $v=$o.Value
    if(!$v.Contains($arg)){
        if($v -match 'PagedStorage'){throw '启动路径已手动更改，请先从 Steam 启动选项中移除 PagedStorage。'}
        return $o.Raw
    }
    $v=$v.Replace(' '+$arg,'')
    if($v.Contains($arg)){throw '启动选项已更改，请先移除 PagedStorage 路径。'}
    if($state.Part -match '-modpaths'){$v=$v -replace '(?i)(^|\s)-modpaths(?=\s+-|\s*$)',''}
    return Set-OptionsText $o $v.Trim() $state.Created
}
function Copy-Checked($src,$dst){
    $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dst))
    [IO.File]::Copy($src,$dst,$true)
    if((Get-FileHash -LiteralPath $src).Hash -ne (Get-FileHash -LiteralPath $dst).Hash){throw "文件验证失败 $dst"}
}
function Restore-Original($game,$backup,$files){
    foreach($rel in $files){
        $dest=Join-Path $game $rel
        if([IO.File]::Exists("$backup\$rel")){Copy-Checked "$backup\$rel" $dest}
        else{[IO.File]::Delete($dest)}
    }
    foreach($sub in 'mods\PagedStorage\swfs','mods\PagedStorage','mods'){
        $dir=Join-Path $game $sub
        if([IO.Directory]::Exists($dir) -and ![IO.Directory]::GetFileSystemEntries($dir).Length){[IO.Directory]::Delete($dir)}
    }
}
function Update-PagedStorage($game,$store,$payload){
    $manifest="$store\state.json"
    $state=Get-Content -LiteralPath $manifest -Raw -Encoding UTF8|ConvertFrom-Json
    $paths=@('mods\PagedStorage.dll','mods\PagedStorage\modinfo.gon','mods\PagedStorage\swfs\swflist.gon.append','mods\PagedStorage\swfs\paged_storage.swf')
    $changes=@()
    foreach($rel in $paths){
        $entry=@($state.Files|Where-Object {$_.Name -eq $rel})
        if($entry.Count -ne 1 -or (Get-FileHash -LiteralPath "$game\$rel").Hash -ne $entry[0].Hash){
            throw "安装记录与文件不一致，未覆盖 $rel"
        }
        $hash=(Get-FileHash -LiteralPath "$payload\$rel").Hash
        if($hash -ne $entry[0].Hash){
            $changes+=$rel
            $entry[0].Hash=$hash
        }
    }
    if(!$changes.Count){Write-Host '已安装此版本。';return}
    $backup=Join-Path $game ('.PagedStorage-backups\'+(Get-Date -Format 'yyyyMMdd-HHmmss-fffffff'))
    Copy-Checked $manifest "$backup\state.json"
    $layouts="$game\mods\PagedStorageLayouts"
    if([IO.Directory]::Exists($layouts)){
        foreach($layout in [IO.Directory]::GetFiles($layouts,'*.pages')){
            Copy-Checked $layout (Join-Path "$backup\PagedStorageLayouts" ([IO.Path]::GetFileName($layout)))
        }
    }
    foreach($rel in $changes){Copy-Checked "$game\$rel" "$backup\$rel"}
    $id=[guid]::NewGuid()
    $pending="$store\update-$id.json"
    $done=@()
    try{
        $state|ConvertTo-Json -Depth 5|Set-Content -LiteralPath $pending -Encoding UTF8
        foreach($rel in $changes){
            Copy-Checked "$payload\$rel" "$game\$rel.$id.pending"
            [IO.File]::Replace("$game\$rel.$id.pending","$game\$rel","$backup\$rel.rollback")
            $done+=$rel
        }
        [IO.File]::Replace($pending,$manifest,"$backup\state.rollback")
    }catch{
        foreach($rel in $done){Copy-Checked "$backup\$rel" "$game\$rel"}
        throw
    }finally{
        if([IO.File]::Exists($pending)){[IO.File]::Delete($pending)}
        foreach($rel in $changes){
            if([IO.File]::Exists("$game\$rel.$id.pending")){[IO.File]::Delete("$game\$rel.$id.pending")}
        }
    }
    Write-Host "更新完成。已保留分页布局，备份位于 $backup"
}
function Get-LayoutInfo($file){
    $bytes=[IO.File]::ReadAllBytes($file.FullName)
    if($bytes.Length -lt 44 -or [BitConverter]::ToUInt32($bytes,0) -ne 0x4B425350){return}
    $version=[BitConverter]::ToInt32($bytes,4)
    if($version -notin 1,2){return}
    $start=16+4*$version
    $count=[BitConverter]::ToInt32($bytes,8)
    if($count -lt 1 -or $count -gt 400 -or $bytes.Length -ne $start+24*$count){return}
    if($version -eq 2 -and [BitConverter]::ToInt32($bytes,20) -ne 0){return}
    $seen=@{};$last=-1
    for($i=$start;$i -lt $bytes.Length;$i+=24){
        $id=[BitConverter]::ToUInt64($bytes,$i)
        $page=[BitConverter]::ToInt32($bytes,($i+20))
        if(!$id -or $seen.ContainsKey($id) -or ![BitConverter]::ToUInt64($bytes,($i+8)) -or $page -lt 0 -or $page -lt $last -or $page -gt $last+1){return}
        $seen[$id]=1;$last=$page
    }
    $current=[BitConverter]::ToInt32($bytes,12)
    if($current -lt 0 -or $current -gt $last+1 -or [BitConverter]::ToInt32($bytes,16) -notin 0,1){return}
    $name=$file.Name -replace '\.history-\d$',''
    if($name -notmatch '^campaign\d\d-[0-9a-f]{16}\.pages$'){return}
    [pscustomobject]@{Name=$name;File=$file.FullName;Date=$file.LastWriteTime;Count=$count;Pages=$last+1;Hash=(Get-FileHash -LiteralPath $file.FullName).Hash}
}
function Get-LayoutChoices($game){
    $all=@()
    $base="$game\mods\PagedStorageLayouts"
    if(Test-Path -LiteralPath $base){
        $all+=@(Get-ChildItem -LiteralPath $base -File -Filter '*.pages.history-*')
    }
    if(Test-Path -LiteralPath "$game\.PagedStorage-backups"){
        foreach($dir in Get-ChildItem -LiteralPath "$game\.PagedStorage-backups" -Directory){
            $folder=Join-Path $dir.FullName 'PagedStorageLayouts'
            if(Test-Path -LiteralPath $folder){$all+=@(Get-ChildItem -LiteralPath $folder -File -Filter '*.pages')}
        }
    }
    $seen=@{}
    foreach($file in $all|Sort-Object LastWriteTime -Descending){
        $record=Get-LayoutInfo $file
        if(!$record){continue}
        $key=$record.Name+$record.Hash
        if(!$seen[$key]){$seen[$key]=1;$record}
    }
}
function Request-LayoutRestore($game,$record){
    if(Get-Process Mewgenics -ErrorAction SilentlyContinue){throw '请先退出游戏 / Exit the game first.'}
    $name=$record.Name
    $check=Get-LayoutInfo (Get-Item -LiteralPath $record.File)
    if(!$check -or $check.Name -ne $name -or $check.Hash -ne $record.Hash){throw 'Backup changed.'}
    $target="$game\mods\PagedStorageLayouts\$name"
    $backup=Join-Path $game ('.PagedStorage-backups\before-restore-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fffffff'))
    if([IO.File]::Exists($target)){Copy-Checked $target "$backup\PagedStorageLayouts\$name"}
    $tmp="$target.$([guid]::NewGuid()).tmp"
    Copy-Checked $record.File $tmp
    try{[IO.File]::Move($tmp,"$target.restore")}
    finally{if([IO.File]::Exists($tmp)){[IO.File]::Delete($tmp)}}
    Write-Host "已排队 / Queued $name. Open home storage to merge. 进入普通仓库后合并。"
}
function Show-LayoutRestore($game){
    $dll='mods\PagedStorage.dll'
    if((Get-FileHash -LiteralPath "$game\$dll").Hash -ne (Get-FileHash -LiteralPath "$PSScriptRoot\files\$dll").Hash){throw '请先安装此版本 / Install this version first.'}
    $choices=@(Get-LayoutChoices $game)
    if(!$choices.Count){throw '没有找到有效备份 / No valid backups found.'}
    for($i=0;$i -lt $choices.Count;$i++){
        $x=$choices[$i]
        Write-Host ('[{0}] Slot {1}   {2:yyyy-MM-dd HH:mm:ss}   {3} items   {4} pages' -f ($i+1),$x.Name.Substring(8,2),$x.Date,$x.Count,$x.Pages)
    }
    $answer=Read-Host '恢复布局将替换当前分类，物品以当前库存为准。Choose a layout to replace current sorting (Enter to cancel)'
    if(!$answer){return}
    if($answer -notmatch '^[1-9]\d*$' -or [int]$answer -gt $choices.Count){throw 'Invalid selection.'}
    Request-LayoutRestore $game $choices[([int]$answer-1)]
}
function Invoke-Package($root,$mode){
    $game=Find-Game $root
    $store=Join-Path $game '.PagedStorage-install'
    $manifest="$store\state.json"
    $files=@('mods\PagedStorage.dll','mods\PagedStorage\modinfo.gon','mods\PagedStorage\swfs\swflist.gon.append','mods\PagedStorage\swfs\paged_storage.swf','version.dll','chainloader.ini')
    Write-Host $game
    if($mode -eq 'restore'){Show-LayoutRestore $game;return}
    if($mode -eq 'uninstall'){
        if(![IO.File]::Exists($manifest)){throw '未找到本安装包的安装记录，未删除任何游戏文件。'}
        $state=Get-Content -LiteralPath $manifest -Raw -Encoding UTF8|ConvertFrom-Json
        if($state.Account -notmatch '^\d+$'){throw '账号记录异常。'}
        $o=Read-Options "$root\userdata\$($state.Account)\config\localconfig.vdf"
        if(!$o){throw '找不到原账号的游戏配置。'}
        $new=Remove-ModPath $o $state.Options
        $owned=@()
        foreach($item in $state.Files){
            $rel=$item.Name
            if($files -notcontains $rel){throw '安装清单异常。'}
            $dst=Join-Path $game $rel
            if([IO.File]::Exists($dst) -and (Get-FileHash -LiteralPath $dst).Hash -ne $item.Hash){throw "安装后文件已改变，已停止以免覆盖 $rel"}
            $owned+=$rel
        }
        $rollback="$store\undo"
        foreach($rel in $owned){if([IO.File]::Exists("$game\$rel")){Copy-Checked "$game\$rel" "$rollback\$rel"}}
        try{
            Restore-Original $game "$store\original" $owned
            Write-Options $o $new
        }catch{Restore-Original $game $rollback $owned;throw}
        [IO.File]::Delete($manifest)
        foreach($sub in 'undo','original'){
            foreach($rel in $owned){
                $path=Join-Path "$store\$sub" $rel
                if([IO.File]::Exists($path)){[IO.File]::Delete($path)}
            }
            foreach($folder in 'mods\PagedStorage\swfs','mods\PagedStorage','mods',''){
                $dir="$store\$sub\$folder"
                if([IO.Directory]::Exists($dir) -and ![IO.Directory]::GetFileSystemEntries($dir).Length){[IO.Directory]::Delete($dir)}
            }
        }
        if(![IO.Directory]::GetFileSystemEntries($store).Length){[IO.Directory]::Delete($store)}
        Write-Host '卸载完成。已保留存档和分页数据。'
        return
    }
    if((Get-FileHash -LiteralPath "$game\Mewgenics.exe").Hash -ne '75FD129BD50CB7FC056530032F8846166795BAED48B3A0A745FC3E1DDB230428'){throw '游戏版本不匹配，仅支持 1.2.21765（27561992）。'}
    if([IO.File]::Exists($manifest)){
        Update-PagedStorage $game $store "$PSScriptRoot\files"
        return
    }
    if([IO.Directory]::Exists($store)){throw '原安装记录缺失，未覆盖文件。'}
    $accounts=@(foreach($dir in Get-ChildItem -LiteralPath "$root\userdata" -Directory){
        $cfg=Join-Path $dir.FullName 'config\localconfig.vdf'
        if($dir.Name -match '^\d+$' -and [IO.File]::Exists($cfg) -and (Read-Options $cfg)){$dir.Name}
    })
    if(!$accounts.Count){throw '请先用 Steam 启动一次原版游戏，退出游戏和 Steam 后再安装。'}
    $account=$accounts[0]
    if($accounts.Count -gt 1){
        Write-Host "可选 Steam 账号 ID  $($accounts -join '  ')"
        $account=Read-Host '输入要安装的账号 ID'
        if($accounts -notcontains $account){throw '账号不匹配。'}
    }
    $o=Read-Options "$root\userdata\$account\config\localconfig.vdf"
    $opts=Add-ModPath $o "$game\mods\PagedStorage"
    $new=Set-OptionsText $o $opts.New $false
    $payload="$PSScriptRoot\files"
    $list=@()
    foreach($rel in $files){
        $hash=(Get-FileHash -LiteralPath "$payload\$rel").Hash
        if($rel -eq 'version.dll' -and [IO.File]::Exists("$game\$rel")){
            if((Get-FileHash -LiteralPath "$game\$rel").Hash -ne $hash){throw '现有 version.dll 与随包加载器不同，未覆盖。'}
            continue
        }
        if($rel -eq 'chainloader.ini' -and [IO.File]::Exists("$game\$rel")){
            $ini=[IO.File]::ReadAllText("$game\$rel")
            if($ini -match '(?im)^\s*Enabled\s*=\s*[0nf]' -or ($ini -match '(?im)^\s*ScanPath\s*=\s*([^\r\n]+)' -and $Matches[1].Trim() -ne 'mods')){throw '现有加载器未启用 mods 目录。'}
            continue
        }
        $list+=[pscustomobject]@{Name=$rel;Hash=$hash}
    }
    $null=[IO.Directory]::CreateDirectory($store)
    $changed=@()
    try{
        foreach($item in $list){
            $rel=$item.Name
            if([IO.File]::Exists("$game\$rel")){Copy-Checked "$game\$rel" "$store\original\$rel"}
            $changed+=$rel
            Copy-Checked "$payload\$rel" "$game\$rel"
        }
        @{Account=$account;Options=$opts;Files=$list}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath $manifest -Encoding UTF8
        Write-Options $o $new
    }catch{
        Restore-Original $game "$store\original" $changed
        [IO.Directory]::Move($store,$store+'.failed-'+[guid]::NewGuid())
        throw
    }
    Write-Host '安装完成。请从 Steam 启动游戏。'
}
if($MyInvocation.InvocationName -ne '.'){
    try{
        if($args[0] -notin 'install','uninstall','restore'){throw '请运行安装或卸载脚本。'}
        if($args[0] -ne 'restore' -and (Get-Process -Name steam,Mewgenics -ErrorAction SilentlyContinue)){throw '请完全退出游戏和 Steam（托盘右键退出），再运行本脚本。'}
        $root=(Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam').SteamPath
        Invoke-Package $root $args[0]
    }catch{Write-Host $_.Exception.Message -ForegroundColor Red;exit 1}
}

