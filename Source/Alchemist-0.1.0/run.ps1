param([string]$Label,[string]$Program)
$Arguments=@($args)
$ErrorActionPreference='Stop'
Set-Location -LiteralPath $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC not found' }
$bin = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
$compilers=Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe" | Sort-Object FullName -Descending
if($Program -in 'cmake','ctest'){ $Program = Join-Path $bin "$Program.exe" }
$log=Join-Path $PSScriptRoot ('docs\logs\'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff')+'-'+$Label+'.log')
$files=Get-ChildItem -Path 'app\*','core\*','tests\*','CMakeLists.txt','run.ps1','Bitwig.ps1' -File | Sort-Object FullName
@(
"Command: $Program $($Arguments -join ' ')"
"Date: $(Get-Date -Format o)"
"Compiler: MSVC x64 $($compilers.VersionInfo.FileVersion -join ', ')"
"Sources SHA256:"
foreach($f in $files){ "$((Get-FileHash -LiteralPath $f.FullName).Hash)  $($f.FullName.Substring($PSScriptRoot.Length+1))" }
if(Test-Path -LiteralPath $Program){ "Binary $((Get-FileHash -LiteralPath $Program).Hash)" }
foreach($argument in $Arguments){
 if($argument -like '*.vst3'){ $binary=Join-Path $argument ('Contents/x86_64-win/'+(Split-Path -Leaf $argument)); "VST3 SHA256 $((Get-FileHash -LiteralPath $binary).Hash)" }
 if($argument -like '*.csv'){ "Transport SHA256 $((Get-FileHash -LiteralPath $argument).Hash)" }
}
'---'
) | Set-Content -LiteralPath $log -Encoding utf8
Write-Output "Log: $log"
$ErrorActionPreference='Continue'
if((Split-Path -Leaf $Program) -eq 'Alchemist.exe') {
 $proc=Start-Process -FilePath $Program -ArgumentList $Arguments -WindowStyle Hidden -WorkingDirectory $PSScriptRoot -Wait -PassThru
 $result=$proc.ExitCode
 if(Test-Path -LiteralPath $Arguments[1]){ Get-Content -LiteralPath $Arguments[1] | ForEach-Object { Add-Content -LiteralPath $log -Value $_ -Encoding utf8; $_ } }
 else{$result=3}
} else {
 & $Program @Arguments 2>&1 | ForEach-Object { "$_" } | ForEach-Object {Add-Content -LiteralPath $log -Value $_ -Encoding utf8; $_}
 $result=$LASTEXITCODE
}
"Exit: $result" | Add-Content -LiteralPath $log -Encoding utf8
exit $result
