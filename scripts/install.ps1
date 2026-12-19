# Copies the built DLLs to Program Files and registers them. Run elevated (install.bat does this).
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$dst = Join-Path $env:ProgramFiles 'KeyKeyTSF'
$ts = Get-Date -Format 'yyyyMMddHHmmss'
foreach ($a in 'x64','x86') {
  $src = Join-Path $root "build\$a\kktsf.dll"
  if (-not (Test-Path $src)) { throw "Missing $src - run build.bat first." }
  $dir = Join-Path $dst $a
  New-Item -ItemType Directory -Force -Path $dir | Out-Null
  $dll = Join-Path $dir 'kktsf.dll'
  if (Test-Path $dll) { Rename-Item $dll "kktsf.dll.old-$ts" }      # a loaded DLL can be renamed but not overwritten
  Copy-Item $src $dll
  Get-ChildItem $dir -Filter 'kktsf.dll.old-*' | ForEach-Object { Remove-Item $_.FullName -Force -ErrorAction SilentlyContinue }
  $reg = if ($a -eq 'x64') { "$env:WINDIR\System32\regsvr32.exe" } else { "$env:WINDIR\SysWOW64\regsvr32.exe" }
  $p = Start-Process -FilePath $reg -ArgumentList "/s `"$dll`"" -Wait -PassThru
  Write-Host "$a registered (exit code $($p.ExitCode))"
}
