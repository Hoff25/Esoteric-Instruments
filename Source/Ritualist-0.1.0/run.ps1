param([string]$Label,[string]$Program)
$Arguments = @($args)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
Set-Location -LiteralPath $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC not found' }
$bin = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
$compilers = Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe" | Sort-Object FullName -Descending
$selected = Get-ChildItem -LiteralPath 'b\CMakeFiles' -Filter CMakeCXXCompiler.cmake -File -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
$compilerVersion = if ($selected) { ((Get-Content -LiteralPath $selected.FullName | Select-String '^set\(CMAKE_CXX_COMPILER_VERSION "' | Select-Object -First 1).Line -split '"')[1] } else { 'See configure output' }
if($Program -in 'cmake','ctest'){ $Program = Join-Path $bin "$Program.exe" }
$logFolder = Join-Path $PSScriptRoot 'docs\logs'
New-Item -ItemType Directory -Force -Path $logFolder | Out-Null
$log=Join-Path $logFolder ((Get-Date -Format 'yyyyMMdd-HHmmss-fff')+'-'+$Label+'.log')
$files = Get-ChildItem -Path 'core\*','app\*','tests\*','shared/core/*.h','shared/core/*.cpp','shared/app/Wav.h','shared/app/Wav.cpp','CMakeLists.txt','run.ps1' -File -ErrorAction SilentlyContinue | Sort-Object FullName
@(
  "Command: $Program $($Arguments -join ' ')"
  "Date: $(Get-Date -Format o)"
  "Compiler: MSVC $compilerVersion x64. Installed compiler files $($compilers.VersionInfo.FileVersion -join ', ')."
  "Sources SHA256:"
  foreach($file in $files){ "$((Get-FileHash -LiteralPath $file.FullName).Hash)  $(Resolve-Path -Relative -LiteralPath $file.FullName)" }
  if(Test-Path -LiteralPath $Program){ "Binary $((Get-FileHash -LiteralPath $Program).Hash)" }
  '---'
) | Set-Content -LiteralPath $log -Encoding utf8
Write-Output "Log: $log"
if ((Split-Path -Leaf $Program) -in 'Ritualist.exe' -and $Arguments[0] -in '--check','--soak','--guide-check','--edit-check') {
  if ($Arguments[1] -match '[^a-zA-Z0-9._/\\-]') {throw 'Use a relative output path without spaces for diagnostic mode'}
  $process = Start-Process -FilePath $Program -ArgumentList $Arguments -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -Wait -PassThru
  $result = $process.ExitCode
  $report = if ($Arguments[0] -in '--check','--guide-check','--edit-check') { Join-Path $Arguments[1] 'checks.txt' } else {$Arguments[1]}
  if (Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Encoding UTF8 | ForEach-Object { Add-Content -LiteralPath $log -Value $_ -Encoding UTF8; $_ } }
  else { "No diagnostic report written." | Add-Content -LiteralPath $log -Encoding utf8; $result=3 }
} else {
  $ErrorActionPreference="Continue"
  & $Program @Arguments 2>&1 | ForEach-Object { "$_" } | ForEach-Object { Add-Content -LiteralPath $log -Value $_ -Encoding UTF8; $_ }
  $result=$LASTEXITCODE
}
"Exit: $result" | Add-Content -LiteralPath $log -Encoding utf8
exit $result
