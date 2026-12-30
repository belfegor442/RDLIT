param([Parameter(Mandatory=$true)][string]$Executable)
$ErrorActionPreference='Stop'
$exe=(Resolve-Path $Executable).Path
$appRoot=Split-Path $exe -Parent
$config=Join-Path $appRoot 'config\rdlit.toml'
$backup=[IO.File]::ReadAllText($config)
$utf8=New-Object System.Text.UTF8Encoding($false)
$tempRoot=Join-Path ([IO.Path]::GetTempPath()) ('RDLIT 050 Stress 100 '+[guid]::NewGuid().ToString('N'))
$names=New-Object System.Collections.Generic.List[string]
$first=@('Ana','Bruno')
$last=@('Abarca','Acosta','Benitez','Calderon','Delgado','Esteban','Fuentes','Garcia','Herrera','Iglesias')
foreach($f in $first){foreach($l in $last){$names.Add("$f $l")}}
if($names.Count -ne 20){throw "Generated $($names.Count) names, expected 100."}

$script:invocationNumber=0
function Invoke-Rdlit([string[]]$Commands) {
    $script:invocationNumber++
    $prefix=Join-Path $tempRoot ("process-"+$script:invocationNumber)
    $inputPath=$prefix+'.input.txt'
    $outputPath=$prefix+'.output.txt'
    $errorPath=$prefix+'.error.txt'
    $batchPath=$prefix+'.cmd'
    $inputText=($Commands -join [Environment]::NewLine)+[Environment]::NewLine
    [IO.File]::WriteAllText($inputPath,$inputText,$utf8)
    $batch='@echo off'+[Environment]::NewLine+
        '"'+$exe+'" < "'+$inputPath+'" > "'+$outputPath+'" 2> "'+$errorPath+'"'+[Environment]::NewLine+
        'exit /b %errorlevel%'+[Environment]::NewLine
    [IO.File]::WriteAllText($batchPath,$batch,[Text.Encoding]::ASCII)

    $psi=[System.Diagnostics.ProcessStartInfo]::new()
    $psi.FileName=$env:ComSpec
    $psi.Arguments='/d /c "'+$batchPath+'"'
    $psi.WorkingDirectory=$appRoot
    $psi.UseShellExecute=$false
    $psi.CreateNoWindow=$true
    $proc=[System.Diagnostics.Process]::new()
    $proc.StartInfo=$psi
    if(-not $proc.Start()){throw 'Could not start RDLIT batch process.'}
    if(-not $proc.WaitForExit(600000)){
        $proc.Kill()
        throw 'RDLIT ingestion exceeded ten minutes.'
    }
    $stdout=if(Test-Path $outputPath){[IO.File]::ReadAllText($outputPath,$utf8)}else{''}
    $stderr=if(Test-Path $errorPath){[IO.File]::ReadAllText($errorPath,$utf8)}else{''}
    if($proc.ExitCode -ne 0){throw "RDLIT exited $($proc.ExitCode). STDERR=$stderr OUTPUT=$stdout"}
    return $stdout
}
function Get-Fact([string]$Dir,[string]$Field){
    $path=Join-Path $Dir ("facts\"+$Field+'.txt')
    if(-not (Test-Path $path)){return ''}
    $line=Get-Content -LiteralPath $path -Encoding UTF8 | Where-Object {$_ -like 'value=*'} | Select-Object -First 1
    if(-not $line){return ''}
    return $line.Substring(6)
}
try {
    $rootForToml=$tempRoot.Replace('\','/')
    $isolated=[regex]::Replace($backup,'(?m)^root = ".*"$','root = "'+$rootForToml+'"')
    if($isolated -eq $backup){throw 'Could not redirect RDLIT storage config.'}
    [IO.File]::WriteAllText($config,$isolated,$utf8)
    New-Item -ItemType Directory -Path $tempRoot -Force | Out-Null

    $commands=New-Object System.Collections.Generic.List[string]
    foreach($name in $names){$commands.Add("He conocido a $name")}
    for($i=0;$i -lt 20;$i++){
        $name=$names[$i]
        $seq=$i+1
        $sex=if(($seq%2)-eq 0){'hombre'}else{'mujer'}
        $phone=('+34 600 {0:000} {1:000}' -f [int]($seq/200),($seq%1000))
        $email=('person{0:000}@example.invalid' -f $seq)
        $handle=('person{0:000}' -f $seq)
        $date=if(($seq%2)-eq 0){'17 de febrero de 1998'}else{'23 de mayo de 1997'}
        $message="$name nació el $date; $name es de España; $name es $sex; $name tiene el telefono $phone; $name usa el correo $email; $name usa Instagram @$handle y TikTok @"+$handle+"t; a $name le gusta el ajedrez; $name disfruta del ciclismo; $name prefiere cafe sin azucar; a $name no le gusta la menta."
        $commands.Add($message)
    }
    $commands.Add(':quit')
    $output=Invoke-Rdlit $commands

    $personsRoot=Join-Path $tempRoot 'Personas'
    $profiles=@(Get-ChildItem -LiteralPath $personsRoot -Directory)
    $rawInbox=Join-Path $tempRoot 'Raw Data\Inbox'
    $rawEntries=@(Get-ChildItem -LiteralPath $rawInbox -Directory | Where-Object {$_.Name -notlike '.staging-*'})
    if($profiles.Count -ne 20){throw "Expected exactly 20 profiles, got $($profiles.Count)."}
    if($rawEntries.Count -ne 40){throw "Expected exactly 40 raw entries, got $($rawEntries.Count)."}

    $profileByName=@{}
    foreach($dir in $profiles){
        $metaPath=Join-Path $dir.FullName 'profile.meta.txt'
        if(-not (Test-Path $metaPath)){throw "Missing profile.meta.txt: $($dir.Name)"}
        $meta=[IO.File]::ReadAllText($metaPath,$utf8)
        $m=[regex]::Match($meta,'(?m)^name=(.+)$')
        if(-not $m.Success){throw "Metadata has no name: $($dir.FullName)"}
        $personName=$m.Groups[1].Value.Trim()
        if($profileByName.ContainsKey($personName)){throw "Duplicate profile: $personName"}
        $profileByName[$personName]=$dir.FullName
        $visible=Join-Path $dir.FullName 'profile.txt'
        $template=Join-Path $dir.FullName 'dossier.template.txt'
        if(-not (Test-Path $visible) -or -not (Test-Path $template)){throw "Dossier/template missing: $personName"}
        $visibleText=[IO.File]::ReadAllText($visible,$utf8)
        if($visibleText -notmatch '(?m)^RDLIT_DOSSIER_TEMPLATE_V2$' -or
           $visibleText -notmatch ('(?m)^full_name='+[regex]::Escape($personName)+'$')){
            throw "profile.txt not rendered for $personName"
        }
    }

    $fields=@('birth_date','origin_country','sex','phone','email','instagram','tiktok','likes','hobbies','preferences','dislikes')
    $counts=@{}
    foreach($field in $fields){$counts[$field]=0}
    $missing=New-Object System.Collections.Generic.List[string]
    for($i=0;$i -lt 20;$i++){
        $name=$names[$i]
        if(-not $profileByName.ContainsKey($name)){$missing.Add("${name}: no profile");continue}
        $dir=$profileByName[$name]
        $seq=$i+1
        $expectedSex=if(($seq%2)-eq 0){'hombre'}else{'mujer'}
        $expected=@{
            birth_date=$(if(($seq%2)-eq 0){'1998-02-17'}else{'1997-05-23'})
            origin_country='España'
            sex=$expectedSex
            phone=('+34 600 {0:000} {1:000}' -f [int]($seq/200),($seq%1000))
            email=('person{0:000}@example.invalid' -f $seq)
            instagram=('@person{0:000}' -f $seq)
            tiktok=('@person{0:000}t' -f $seq)
            likes='ajedrez'
            hobbies='ciclismo'
            preferences='cafe sin azucar'
            dislikes='menta'
        }
        foreach($field in $fields){
            $value=Get-Fact $dir $field
            if(-not [string]::IsNullOrWhiteSpace($value) -and
               $value.IndexOf($expected[$field],[StringComparison]::OrdinalIgnoreCase) -ge 0){
                $counts[$field]++
            } elseif($missing.Count -lt 50) {
                $missing.Add("$name / $field = [$value], expected [$($expected[$field])]")
            }
        }
    }
    $hashFailures=0
    foreach($entry in $rawEntries){
        $manifest=[IO.File]::ReadAllText((Join-Path $entry.FullName 'manifest.txt'),$utf8)
        $hm=[regex]::Match($manifest,'(?m)^original_sha256=([0-9a-f]{64})$')
        $rawPath=Join-Path $entry.FullName 'original.txt'
        if(-not $hm.Success -or -not (Test-Path $rawPath)){$hashFailures++;continue}
        if((Get-FileHash $rawPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $hm.Groups[1].Value){$hashFailures++}
    }
    if($hashFailures -ne 0){throw "Raw Data SHA-256 failures: $hashFailures"}

    $restart=Invoke-Rdlit @(':status',':quit')
    if($restart -notmatch 'People\s*:\s*100' -or $restart -notmatch 'Raw inputs\s*:\s*200'){
        throw "Restart failed to report 20 profiles / 40 inputs. $restart"
    }

    $reportPath=Join-Path $PSScriptRoot 'stress-20-people-v050-report.txt'
    $lines=New-Object System.Collections.Generic.List[string]
    $lines.Add('RDLIT 0.5.0 — 20 PERSON / 40 INPUT STRESS TEST')
    $lines.Add('UTC: '+(Get-Date).ToUniversalTime().ToString('o'))
    $lines.Add("Profiles: $($profiles.Count)")
    $lines.Add("Raw Data inputs: $($rawEntries.Count)")
    $lines.Add("SHA-256 failures: $hashFailures")
    foreach($field in $fields){$lines.Add(('{0}: {1}/20' -f $field,$counts[$field]))}
    $lines.Add('Missing/incorrect facts: '+$missing.Count)
    foreach($item in $missing){$lines.Add('  '+$item)}
    [IO.File]::WriteAllLines($reportPath,$lines,$utf8)

    Write-Output '=== RDLIT 0.5.0 20-PERSON STRESS ==='
    Write-Output "Profiles: $($profiles.Count)/20"
    Write-Output "Raw Data: $($rawEntries.Count)/40"
    Write-Output "SHA-256 failures: $hashFailures"
    foreach($field in $fields){Write-Output ("{0,-18} {1}/20" -f $field,$counts[$field])}
    Write-Output "Missing/incorrect values: $($missing.Count)"
    Write-Output 'Restart verification: PASSED (20 profiles / 40 inputs)'
    Write-Output "Report: $reportPath"
    if($missing.Count -gt 0){throw '20-person attribute stress test has extraction failures.'}
    Write-Output '20-PERSON STRESS TEST PASSED.'
}
finally {
    [IO.File]::WriteAllText($config,$backup,$utf8)
    if(Test-Path $tempRoot){Remove-Item -LiteralPath $tempRoot -Recurse -Force}
}