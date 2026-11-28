# Build ChainsOfDominion.dll (releasedbg, AE 1.6.1170). Run from anywhere: powershell -File tools\build.ps1
# Output: build\windows\x64\releasedbg\ChainsOfDominion.dll ; the full compiler output goes to build.log.
$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
if (-not (Test-Path "$root\.xmake")) {
    xmake f -y -m releasedbg --skyrim_vr=n 2>&1 | Out-File "$root\build-config.log" -Encoding utf8
}
xmake build 2>&1 | Out-File "$root\build.log" -Encoding utf8
$code = $LASTEXITCODE
$errors = Select-String -Path "$root\build.log" -Pattern 'error' -SimpleMatch
if ($code -ne 0 -or $errors) {
    Write-Output "BUILD FAILED (exit $code)"
    $errors | Select-Object -First 40 | ForEach-Object { $_.Line }
    exit 1
}
$dll = Get-ChildItem "$root\build" -Recurse -Filter ChainsOfDominion.dll | Sort-Object LastWriteTime -Descending | Select-Object -First 1
Write-Output ("BUILD OK " + $dll.FullName + " " + $dll.Length + " bytes, MD5 " + (Get-FileHash $dll.FullName -Algorithm MD5).Hash)
