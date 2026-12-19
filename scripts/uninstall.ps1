# Unregisters the input method. Run elevated (uninstall.bat does this).
$dst = Join-Path $env:ProgramFiles 'KeyKeyTSF'
foreach ($a in 'x64','x86') {
  $dll = Join-Path $dst "$a\kktsf.dll"
  if (Test-Path $dll) {
    $reg = if ($a -eq 'x64') { "$env:WINDIR\System32\regsvr32.exe" } else { "$env:WINDIR\SysWOW64\regsvr32.exe" }
    Start-Process -FilePath $reg -ArgumentList "/u /s `"$dll`"" -Wait
    Rename-Item $dll ("kktsf.dll.removed-" + (Get-Date -Format 'yyyyMMddHHmmss'))
  }
}
Write-Host 'Unregistered. Remaining files can be deleted after the next restart.'
