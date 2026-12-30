param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$ProjectRoot
)
$ErrorActionPreference = 'Stop'
$appRoot = Split-Path (Resolve-Path $Executable).Path -Parent
$config = Join-Path $appRoot 'config\rdlit.toml'
$backup = [System.IO.File]::ReadAllText($config)
# Keep this raw-capture/CLI test independent from the local model runtime.
$cliTestConfig = [regex]::Replace($backup, '(?m)^enabled\s*=\s*true\s*$', 'enabled = false')
[System.IO.File]::WriteAllText($config, $cliTestConfig, [System.Text.UTF8Encoding]::new($false))
$tempRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("RDLIT CLI Test " + [guid]::NewGuid().ToString('N'))
$rawLine = '  CLI raw text with leading and trailing spaces  '
$commandLookingRaw = '  :status'
$storageLookingRaw = '  :storage set "not-a-command"'
$plainAliasRaw = 'help'
$contextText = 'CLI context is separate from original text'
try {
    $psi = [System.Diagnostics.ProcessStartInfo]::new()
    $psi.FileName = (Resolve-Path $Executable).Path
    $psi.WorkingDirectory = $ProjectRoot
    $psi.UseShellExecute = $false
    $psi.RedirectStandardInput = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $psi.StandardErrorEncoding = [System.Text.Encoding]::UTF8
    $p = [System.Diagnostics.Process]::new()
    $p.StartInfo = $psi
    if (-not $p.Start()) { throw 'Could not start RDLIT.' }

    $p.StandardInput.WriteLine(':storage set "' + $tempRoot + '"')
    $p.StandardInput.WriteLine($rawLine)
    $p.StandardInput.WriteLine($commandLookingRaw)
    $p.StandardInput.WriteLine($storageLookingRaw)
    $p.StandardInput.WriteLine($plainAliasRaw)
    $p.StandardInput.WriteLine(':capture --context "' + $contextText + '"')
    $p.StandardInput.WriteLine('First line')
    $p.StandardInput.WriteLine('')
    $p.StandardInput.WriteLine('::end')
    $p.StandardInput.WriteLine(':end')
    $p.StandardInput.WriteLine(':capture')
    $p.StandardInput.WriteLine(':cancel')
    $p.StandardInput.WriteLine(':input list')
    $p.StandardInput.WriteLine(':person add "CLI Integration Person" "cli@example.invalid" "First line and spaces"')
    $p.StandardInput.WriteLine(':person list')
    $p.StandardInput.WriteLine(':person search "Integration Person"')
    $p.StandardInput.WriteLine(':delivery 3 5 2 2 3 1')
    $p.StandardInput.WriteLine(':delivery -1 0 0 0 0 0')
    $p.StandardInput.WriteLine(':quit')
    $p.StandardInput.Close()
    $stdout = $p.StandardOutput.ReadToEnd()
    $stderr = $p.StandardError.ReadToEnd()
    if ($stdout.Contains([char]27) -or $stderr.Contains([char]27)) { throw "ANSI escape sequence leaked into redirected output." }
    $p.WaitForExit()
    if ($p.ExitCode -ne 0) { throw "RDLIT exited $($p.ExitCode). $stderr $stdout" }
    if ($stdout -notmatch '\[OK\] Storage path changed') { throw "Storage switch failed. Output: $stdout" }
    if ($stdout -notmatch 'Person record created') { throw "CLI add failed. Output: $stdout" }
    if ($stdout -notmatch 'PEOPLE \(1\)') { throw "CLI list failed. Output: $stdout" }
    if ($stdout -notmatch 'SEARCH RESULTS \(1\)') { throw "CLI search failed. Output: $stdout" }
    if ($stdout -notmatch '\[CANCELLED\] No input was stored') { throw "Capture cancellation failed. Output: $stdout" }
    if ($stdout -notmatch 'RAW INPUTS \(5\)') { throw "Raw input listing failed. Output: $stdout" }

    $capturedMatches = [regex]::Matches($stdout, '\[CAPTURED\]\s+(I-[0-9-]+)')
    if ($capturedMatches.Count -ne 5) { throw "Expected five committed raw inputs, got $($capturedMatches.Count). Output: $stdout" }
    if ($stdout -notmatch 'VALUES\s+\u2022\s+Edited\s+:\s+3\s+\u2022\s+Added\s+:\s+\+5\s+\u2022\s+Removed\s+:\s+-2') { throw "Delivery values bullet list failed. Output: $stdout" }
    if ($stdout -notmatch 'DOCUMENTS\s+\u2022\s+Edited\s+:\s+2\s+\u2022\s+Added\s+:\s+\+3\s+\u2022\s+Removed\s+:\s+-1') { throw "Delivery documents bullet list failed. Output: $stdout" }
    if ($stdout -notmatch 'Delivery counters must be non-negative integers') { throw "Delivery summary accepted a negative counter. Output: $stdout" }
    $contextId = $capturedMatches[4].Groups[1].Value
    $inbox = Join-Path $tempRoot 'Raw Data\Inbox'
    $entries = @(Get-ChildItem -LiteralPath $inbox -Directory)
    if ($entries.Count -ne 5) { throw "Expected five committed entry directories, got $($entries.Count)." }

    $foundRawLine = $false
    $foundCommandLikeRaw = $false
    $foundStorageLookingRaw = $false
    $foundPlainAliasRaw = $false
    $foundContextEntry = $false
    foreach ($entry in $entries) {
        $manifestPath = Join-Path $entry.FullName 'manifest.txt'
        $originalPath = Join-Path $entry.FullName 'original.txt'
        if (-not (Test-Path -LiteralPath $manifestPath)) { throw "Manifest missing in $($entry.Name)." }
        if (-not (Test-Path -LiteralPath $originalPath)) { throw "Original missing in $($entry.Name)." }
        $manifest = [System.IO.File]::ReadAllText($manifestPath)
        if ($manifest -notmatch '^RDLIT_RAW_INPUT_V2') { throw "Manifest version invalid in $($entry.Name)." }
        $actualHash = (Get-FileHash -LiteralPath $originalPath -Algorithm SHA256).Hash.ToLowerInvariant()
        $originalBytes = ([System.IO.File]::ReadAllBytes($originalPath)).Length
        if ($manifest -notmatch "(?m)^original_sha256=$([regex]::Escape($actualHash))$") { throw "Original SHA-256 manifest mismatch in $($entry.Name)." }
        if ($manifest -notmatch "(?m)^original_bytes=$originalBytes$") { throw "Original byte count mismatch in $($entry.Name)." }
        $original = [System.IO.File]::ReadAllText($originalPath)
        if ($original -ceq $rawLine) { $foundRawLine = $true }
        if ($original -ceq $commandLookingRaw) { $foundCommandLikeRaw = $true }
        if ($original -ceq $storageLookingRaw) { $foundStorageLookingRaw = $true }
        if ($original -ceq $plainAliasRaw) { $foundPlainAliasRaw = $true }
        if ($entry.Name -eq $contextId) {
            $expectedMultiline = 'First line' + [char]10 + [char]10 + ':end'
            if ($original -cne $expectedMultiline) { throw "Multiline original was not preserved exactly." }
            $storedContext = [System.IO.File]::ReadAllText((Join-Path $entry.FullName 'context.txt'))
            if ($storedContext -cne $contextText) { throw "Context was not stored separately and exactly." }
            $foundContextEntry = $true
        }
    }
    if (-not $foundRawLine) { throw 'Single-line raw input did not preserve leading/trailing spaces.' }
    if (-not $foundCommandLikeRaw) { throw 'Leading whitespace followed by a colon was misinterpreted as a command.' }
    if (-not $foundStorageLookingRaw) { throw 'Leading whitespace before :storage set changed the storage root instead of capturing text.' }
    if (-not $foundPlainAliasRaw) { throw 'Unprefixed help alias was interpreted as a command instead of raw text.' }
    if (-not $foundContextEntry) { throw 'Context-bearing input directory was not found.' }

    $profile = Get-ChildItem (Join-Path $tempRoot 'Personas') -Filter profile.meta.txt -Recurse | Select-Object -First 1
    if (-not $profile) { throw 'Profile file was not created.' }
    $personIdLine = Get-Content -LiteralPath $profile.FullName | Where-Object { $_ -like 'id=*' } | Select-Object -First 1
    $personId = $personIdLine.Substring(3)
    $personDirectory = $profile.DirectoryName
    $visibleProfile = Join-Path $personDirectory 'profile.txt'
    $dossierTemplate = Join-Path $personDirectory 'dossier.template.txt'
    if (-not (Test-Path -LiteralPath $visibleProfile)) { throw 'Human-readable profile.txt dossier was not created.' }
    if (Test-Path -LiteralPath $dossierTemplate) { throw 'A generated fixed dossier template must not exist.' }
    $visibleText = [System.IO.File]::ReadAllText($visibleProfile)
    if ($visibleText -cne "Full Name: CLI Integration Person`nEmail: cli@example.invalid`nNotes: First line and spaces`n") { throw ("New dossier must contain only explicitly supplied attributes. Actual: " + $visibleText) }

    $psi2 = [System.Diagnostics.ProcessStartInfo]::new()
    $psi2.FileName = (Resolve-Path $Executable).Path
    $psi2.WorkingDirectory = $ProjectRoot
    $psi2.UseShellExecute = $false
    $psi2.RedirectStandardInput = $true
    $psi2.RedirectStandardOutput = $true
    $psi2.RedirectStandardError = $true
    $psi2.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $psi2.StandardErrorEncoding = [System.Text.Encoding]::UTF8
    $p2 = [System.Diagnostics.Process]::new()
    $p2.StartInfo = $psi2
    if (-not $p2.Start()) { throw 'Could not start RDLIT verification process.' }
    $p2.StandardInput.WriteLine(':storage set "' + $tempRoot + '"')
    $p2.StandardInput.WriteLine(':input verify ' + $contextId)
    $p2.StandardInput.WriteLine(':input show ' + $contextId)
    $p2.StandardInput.WriteLine(':person edit ' + $personId + ' email "edited@example.invalid"')
    $p2.StandardInput.WriteLine(':person show ' + $personId)
    $p2.StandardInput.WriteLine(':quit')
    $p2.StandardInput.Close()
    $out2 = $p2.StandardOutput.ReadToEnd()
    $err2 = $p2.StandardError.ReadToEnd()
    if ($out2.Contains([char]27) -or $err2.Contains([char]27)) { throw "ANSI escape sequence leaked into second redirected process." }
    $p2.WaitForExit()
    if ($p2.ExitCode -ne 0) { throw "Verification process exited $($p2.ExitCode). $err2 $out2" }
    if ($out2 -notmatch '\[VERIFIED\]') { throw "Raw integrity verification failed. Output: $out2" }
    if ($out2 -notmatch 'CLI context is separate from original text') { throw "Raw input show did not return separate context. Output: $out2" }
    if ($out2 -notmatch 'profile dossier updated') { throw "CLI edit failed. Output: $out2" }
    if ($out2 -notmatch 'edited@example\.invalid') { throw "CLI show did not return updated email. Output: $out2" }
    $after = [System.IO.File]::ReadAllText($profile.FullName)
    if ($after -notmatch 'email=edited@example\.invalid') { throw 'Updated value was not persisted to disk.' }
    $afterVisible = [System.IO.File]::ReadAllText($visibleProfile)
    if ($afterVisible -notmatch '(?m)^Email: edited@example\.invalid$') { throw 'Updated email was not rendered into profile.txt.' }
    Write-Output 'CLI INTEGRATION PASSED: storage switch, raw auto-capture, multiline capture, exact text preservation, separate context, cancel, listing, verification, person CRUD and persistence.'
}
finally {
    [System.IO.File]::WriteAllText($config, $backup, [System.Text.UTF8Encoding]::new($false))
    if (Test-Path $tempRoot) { Remove-Item $tempRoot -Recurse -Force }
}