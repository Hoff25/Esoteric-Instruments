$ErrorActionPreference='Stop'
$root='https://raw.githubusercontent.com/moffenzeefmodular'
$m='fed276e7f9cab1a1b79c74ac290cfe2a18e04830'
$urls=@("$root/MSG/$m/Code/MSG_Wavetable_Amplitude_Modulation.ino")
foreach($url in $urls){
  $file='build/'+$url.Split('/')[-1]
  Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $file
  Write-Output "$url $((Get-FileHash $file).Hash)"
}
