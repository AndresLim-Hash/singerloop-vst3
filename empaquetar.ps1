# Crea dist\Instalar Singer Loop <version>.exe a partir de lo compilado con build.bat y de los PDF de docs\manual.
#   powershell -ExecutionPolicy Bypass -File empaquetar.ps1 [-Compilado <carpeta>]
param([string] $Compilado = (Join-Path $PSScriptRoot 'build'))
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$version = [regex]::Match((Get-Content (Join-Path $root 'CMakeLists.txt') -Raw), 'project\(SingerLoop VERSION ([\d.]+)').Groups[1].Value
$iscc = @((Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 7\ISCC.exe'), (Join-Path $env:ProgramFiles 'Inno Setup 7\ISCC.exe')) | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'No encuentro Inno Setup 7 (ISCC.exe): https://jrsoftware.org/isdl.php' }
$art = Join-Path $Compilado 'SingerLoop_artefacts\Release'
$stage = Join-Path $env:TEMP ('SingerLoopInno_' + [guid]::NewGuid().ToString('N'))
$out = Join-Path $root 'dist'
New-Item -ItemType Directory -Force $out, "$stage\VST3", "$stage\CLAP", "$stage\Manual", "$stage\MASTER LINK" | Out-Null
try {
    Copy-Item "$art\VST3\Singer Loop.vst3" "$stage\VST3" -Recurse
    Copy-Item "$art\CLAP\Singer Loop.clap" "$stage\CLAP"
    Copy-Item "$root\docs\manual\*.pdf" "$stage\Manual"
    if ((Get-ChildItem "$stage\Manual").Count -ne 2) { throw 'Faltan los manuales: python docs/manual/construir.py' }
    # MASTER LINK, con su fecha: la copia de la User Library solo se cambia por una mas nueva
    $link = "$root\Tools\master_link"
    Copy-Item "$link\MASTER LINK.amxd", "$link\LEEME.txt" "$stage\MASTER LINK"
    (Get-Item "$stage\MASTER LINK\MASTER LINK.amxd").LastWriteTime = [datetime]::ParseExact((Get-Content "$link\fecha.txt" -Raw).Trim(), 'yyyy-MM-dd HH:mm:ss', [Globalization.CultureInfo]::InvariantCulture)
    $lic = "Singer Loop $version - Blackpanda`r`n`r`nSinger Loop es software libre bajo la GNU Affero General Public License, version 3. Puedes usarlo, estudiarlo, modificarlo y redistribuirlo bajo esa misma licencia; quien lo reciba tiene derecho a su codigo fuente. Se ofrece SIN NINGUNA GARANTIA.`r`n`r`n"
    $lic += (Get-Content "$root\LICENCIAS_TERCEROS.md" -Raw -Encoding UTF8) + "`r`n`r`n" + (Get-Content "$root\LICENSE.md" -Raw -Encoding UTF8)
    [IO.File]::WriteAllText("$stage\licencia.txt", $lic, (New-Object Text.UTF8Encoding $true))
    & $iscc /Q "/DVersion=$version" "/DOrigen=$stage" "/DSalida=$out" "$root\installers\windows\singerloop.iss"
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup fallo ($LASTEXITCODE)" }
}
finally { Remove-Item $stage -Recurse -Force }
Write-Host "Listo: $out\Instalar Singer Loop $version.exe"
