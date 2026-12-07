# Exporte tous les schémas .drawio en PNG (dans ../images).
# Prérequis : draw.io Desktop (C:\Program Files\draw.io\draw.io.exe).
# Usage : powershell -File exporter-images.ps1
$ErrorActionPreference = "Stop"
$drawio = "C:\Program Files\draw.io\draw.io.exe"
$racine = Split-Path -Parent $MyInvocation.MyCommand.Path

Get-ChildItem "$racine\schemas\*.drawio" | ForEach-Object {
  $sortie = "$racine\images\" + $_.BaseName + ".png"
  & $drawio -x -f png -s 2 -o $sortie $_.FullName
  Write-Output "OK : $sortie"
}
