param([Parameter(Mandatory=$true)][string]$Label,[Parameter(Mandatory=$true)][string]$Command)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$vc='C:\Program Files\Microsoft Visual Studio\18\Community\VC'
$avr="$env:LOCALAPPDATA\Arduino15\packages\arduino\tools\avr-gcc\7.3.0-atmel3.6.1-arduino7\bin"
$py="$HOME/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe"
$node="$HOME/.cache/codex-runtimes/codex-primary-runtime/dependencies/node/bin/node.exe"
$env:NODE_PATH="$HOME/.cache/codex-runtimes/codex-primary-runtime/dependencies/node/node_modules"
$env:PATH="C:\Program Files (x86)\Microsoft Visual Studio\Installer;$avr;$(Split-Path $py);$(Split-Path $node);$env:PATH"
$version=(Get-Content "$vc\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt" -Raw).Trim()
$cl=(Get-Item "$vc\Tools\MSVC\$version\bin\Hostx64\x64\cl.exe").VersionInfo.FileVersion
$log="docs/logs/$(Get-Date -Format yyyyMMdd-HHmmss-fff)-$Label.log"
@("Command $Command","Date $(Get-Date -Format o)","MSVC $cl / $((avr-g++ --version)[0]) / $( & $py -V) / Node $( & $node -v)",'Source SHA-256') | Set-Content $log -Encoding utf8
Get-ChildItem core,platform,tools,tests,data,check.ps1,docs/package.py -File -Recurse | Sort-Object FullName | ForEach-Object {"$((Get-FileHash -LiteralPath $_.FullName).Hash) $($_.FullName.Substring($PSScriptRoot.Length+1))"} | Add-Content $log -Encoding utf8
$ErrorActionPreference='Continue'
Write-Output $log
& cmd.exe /d /c "call ""$vc\Auxiliary\Build\vcvars64.bat"" >nul && ($Command) 2>&1" | Tee-Object -Variable lines
$rc=$LASTEXITCODE
$lines | Add-Content $log -Encoding utf8
"exit $rc" | Add-Content $log -Encoding utf8
exit $rc

