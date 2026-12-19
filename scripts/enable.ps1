# Adds the input method to the current user's Chinese (Traditional) keyboard list. Run as the normal user.
$tip = '0404:{7C1E3B52-9A64-4F0B-8E21-5D3A6B0F4C11}{7C1E3B53-9A64-4F0B-8E21-5D3A6B0F4C11}'
$list = Get-WinUserLanguageList
$zh = $list | Where-Object { $_.LanguageTag -like 'zh-Hant*' -or $_.LanguageTag -eq 'zh-TW' } | Select-Object -First 1
if (-not $zh) { Write-Host 'Chinese (Traditional) is not in the language list. Add the keyboard in Settings > Time & Language.'; exit 0 }
if ($zh.InputMethodTips -contains $tip) { Write-Host 'Already in the keyboard list.'; exit 0 }
$zh.InputMethodTips.Add($tip)
Set-WinUserLanguageList $list -Force
Write-Host 'Added to the keyboard list.'
