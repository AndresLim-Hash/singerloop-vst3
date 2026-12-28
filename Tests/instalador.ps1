<# Prueba el instalador de dist\ aislado: no toca los plugins del sistema, ni el registro, ni la User Library de Live.
   .\Tests\instalador.ps1 -Carpeta C:\una\carpeta\nueva -Anterior <Singer Loop.vst3 de una version anterior>
   La carpeta tiene que ser nueva: al terminar bien se borra. #>
param([Parameter(Mandatory)] [string] $Carpeta, [Parameter(Mandatory)] [string] $Anterior)
$ErrorActionPreference = 'Stop'; [Console]::OutputEncoding = [Text.Encoding]::UTF8
if (Test-Path $Carpeta) { throw "$Carpeta ya existe: aqui se borra al terminar, asi que tiene que ser nueva." }
$raiz = Split-Path $PSScriptRoot; $app = "$Carpeta\app"; $fallos = 0
$exe = (Get-ChildItem "$raiz\dist\Instalar Singer Loop *.exe" | Sort-Object LastWriteTime | Select-Object -Last 1).FullName
$nueva = (Get-Item $exe).VersionInfo.FileVersion.Trim()
function Ok([bool] $bien, [string] $que) { if ($bien) { "[ok]    $que" } else { "[FALLO] $que"; $script:fallos++ } }
function Instala([string] $log, [string] $mas = '') { (Start-Process $exe -ArgumentList "/CURRENTUSER /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /PRUEBA=`"$Carpeta`" /DIR=`"$app`" /LOG=`"$Carpeta\$log`" $mas" -PassThru -Wait).ExitCode }
function Version([string] $vst3) { $f = "$vst3\Contents\x86_64-win\Singer Loop.vst3"; if (Test-Path $f) { (Get-Item $f).VersionInfo.FileVersion } else { 'no esta' } }
function Rastro { $real = [IO.Path]::Combine([Environment]::GetFolderPath('MyDocuments'), 'Ableton'); "$(@(Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*' -ErrorAction SilentlyContinue | Where-Object { $_.DisplayName -like 'Singer Loop*' }).Count) $(@(Get-ChildItem $real -Recurse -Filter 'MASTER LINK.amxd' -ErrorAction SilentlyContinue | ForEach-Object { $_.LastWriteTime.Ticks }) -join ',') $((Get-Item "$env:CommonProgramFiles\VST3\Blackpanda\Singer Loop.vst3" -ErrorAction SilentlyContinue).LastWriteTime.Ticks)" }
$antes = Rastro; $viejo = Version $Anterior
"$exe  ($nueva)"
$puesto = "$Carpeta\VST3\Blackpanda\Singer Loop.vst3"
New-Item -ItemType Directory "$Carpeta\VST3\Blackpanda\Otro.vst3" -Force | Out-Null
Copy-Item $Anterior "$Carpeta\VST3\Singer Loop.vst3" -Recurse
$c = Instala 'primera.txt'
Ok ($c -eq 0 -and (Version $puesto) -like "$nueva*") "instala el VST3 $(Version $puesto)"
Ok (-not (Test-Path "$Carpeta\VST3\Singer Loop.vst3") -and (Version "$Carpeta\copia_anterior\Singer Loop.vst3") -eq $viejo) "retira la $viejo de la raiz, y la guarda antes"
Ok ((Test-Path "$Carpeta\CLAP\Blackpanda\Singer Loop.clap") -and (Get-Item "$app\Manual\Singer Loop — Guía rápida.pdf").Length -gt 100000 -and (Get-Item "$app\Manual\Singer Loop — Guía completa.pdf").Length -gt 100000) 'pone el CLAP, y las dos guias'
$link = "$Carpeta\User Library\Presets\MIDI Effects\Max MIDI Effect\MASTER LINK.amxd"; $bueno = (Get-FileHash "$raiz\Tools\master_link\MASTER LINK.amxd").Hash
Ok ((Get-FileHash $link).Hash -eq $bueno -and (Get-FileHash "$app\MASTER LINK\MASTER LINK.amxd").Hash -eq $bueno -and (Test-Path "$app\MASTER LINK\LEEME.txt")) 'pone MASTER LINK en la biblioteca de Live y en su carpeta'
Set-Content $link 'uno mas viejo'; (Get-Item $link).LastWriteTime = [datetime] '2026-01-01'
$c = Instala 'encima.txt'
Ok ($c -eq 0 -and (Get-FileHash $link).Hash -eq $bueno -and (Version "$Carpeta\copia_anterior\Singer Loop.vst3") -like "$nueva*") 'encima de si mismo: actualiza un MASTER LINK mas viejo'
Set-Content $link 'uno mas nuevo'; (Get-Item $link).LastWriteTime = (Get-Date).AddDays(1)
$c = Instala 'tercera.txt'
Ok ($c -eq 0 -and (Get-Content $link) -eq 'uno mas nuevo') 'uno mas nuevo se respeta'
Remove-Item $link; $c = Instala 'cuarta.txt' '/TYPE=custom /COMPONENTS="vst3"'
Ok ($c -eq 0 -and -not (Test-Path $link)) 'si se desmarca, no lo pone'
$c = Instala 'quinta.txt' '/TYPE=full'
Set-Content "$app\mis notas.txt" 'esto no es de Singer Loop'
$c = (Start-Process (Get-ChildItem "$app\unins*.exe" | Select-Object -Last 1).FullName -ArgumentList "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /PRUEBA=`"$Carpeta`"" -PassThru -Wait).ExitCode
for ($i = 0; $i -lt 30 -and (Get-ChildItem $app -Force).Count -gt 1; ++$i) { Start-Sleep 1 }
Ok ($c -eq 0 -and ((Get-ChildItem $app -Force).Name -join ',') -eq 'mis notas.txt') 'al desinstalar solo queda lo que no era suyo'
Ok (((Get-ChildItem "$Carpeta\VST3\Blackpanda").Name -join ',') -eq 'Otro.vst3' -and -not (Test-Path "$Carpeta\CLAP\Blackpanda\Singer Loop.clap") -and (Test-Path $link)) 'quita su plugin, y deja los demas y MASTER LINK'
$despues = Rastro; if ($despues -ne $antes) { "antes:   $antes"; "despues: $despues" }
Ok ($despues -eq $antes) 'la lista de programas, el plugin instalado y la biblioteca de Live de verdad estan como antes'
if ($fallos -eq 0) { Remove-Item $Carpeta -Recurse -Force; 'TODO CORRECTO' } else { "FALLOS: $fallos (los registros quedan en $Carpeta)"; exit 1 }
