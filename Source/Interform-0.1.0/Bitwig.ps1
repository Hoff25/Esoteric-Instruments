# Replay works with Bitwig closed. Arm applies only to a newly loaded private copy.
param(
 [ValidateSet('Replay','Arm','Read','Stop')][string]$Action='Replay',
 [ValidatePattern('^\d{4}-\d{2}-\d{2}-[A-Za-z0-9-]+$')][string]$Copy='2026-12-24-Host'
)
$ErrorActionPreference='Stop'
Set-Location -LiteralPath $PSScriptRoot
$folder="playtests/$Copy"
$bundle="$folder/Interform.vst3"
$dll="$bundle/Contents/x86_64-win/Interform.vst3"
$marker="$folder/Bitwig.arm"
if(!(Test-Path -LiteralPath $dll -PathType Leaf)){throw "No private VST3 in $folder"}
Write-Output ("VST3 "+(Get-FileHash -LiteralPath $dll).Hash+"  "+$bundle)
switch($Action){
 'Replay' {
    $fixture='../EsotericInstruments/docs/logs/checkpoint-c/host-sync/bitwig-137bpm-192.csv'
    if((Get-FileHash -LiteralPath $fixture).Hash -ne '22DBD2F642B1DC9439DA92B04DD19CDD5980ADC26046B954149A3B73686DDEBF'){throw 'Unexpected transport fixture'}
    if(!(Test-Path -LiteralPath 'b/Release/Probe.exe')){throw 'Build the Probe target first.'}
    & .\run.ps1 "$Copy-replay" b/Release/Probe.exe $bundle $fixture
    if($LASTEXITCODE){throw 'Replay failed. See docs/logs.'}
 }
 'Arm' {
    $end=[DateTimeOffset]::UtcNow.AddMinutes(10)
    Set-Content -LiteralPath $marker -Encoding ascii -Value $end.ToUnixTimeMilliseconds()
    Write-Output ("Armed for new Bitwig instances until "+$end.ToLocalTime().ToString('HH:mm:ss')+". Load the dated copy in a test project. No changes were made to Bitwig.")
 }
 'Stop' {
    if(Test-Path -LiteralPath $marker){Set-Content -LiteralPath $marker -Encoding ascii -Value '0'}
    Write-Output 'Disarmed. Active observers stop on their next one-second check.'
 }
 'Read' {
    $files=Get-ChildItem -LiteralPath $folder -Filter 'Bitwig-*.json' -File | Sort-Object LastWriteTime -Descending
    if(!$files){Write-Output 'No live Bitwig evidence for this copy yet.'}
    foreach($file in $files){
        $r=Get-Content -LiteralPath $file.FullName -Raw | ConvertFrom-Json
        if($r.host -ne 'Bitwig'){continue}
        Write-Output $file.Name
        if($r.bothSignals -gt 0){Write-Output 'A and external B were active in the same blocks.'}
        elseif(!$r.externalBus){Write-Output 'No external B bus observed. Check Dual mono and sidechain routing.'}
        elseif(!$r.externalSignal){Write-Output 'External bus present, B stayed quiet.'}
        else {Write-Output 'B reached the effect, with no simultaneous A signal.'}
        $r | Format-List
    }
 }
}
