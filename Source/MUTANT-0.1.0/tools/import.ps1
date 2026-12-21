$ErrorActionPreference='Stop'
$root='https://raw.githubusercontent.com/moffenzeefmodular'
$g='3f5be31886b78dd7e680d37101bbf11d99cb2601'
$m='fed276e7f9cab1a1b79c74ac290cfe2a18e04830'
$files=@('Code/MOF-MSG-CODE-v2.0-4.6.19.ino','Code/MSG_Wavetable_Amplitude_Modulation.ino')
$urls=@('one','two','three','four','five','six','seven','eight') | ForEach-Object {"$root/GMO/$g/AlternateFirmware/Wavetables/bell$($_)_int8.h"}
$urls+=$files | ForEach-Object {"$root/MSG/$m/$_"}
foreach($url in $urls){
  $file='build/'+$url.Split('/')[-1]
  Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $file
  Write-Output "$url $((Get-FileHash $file).Hash)"
}
