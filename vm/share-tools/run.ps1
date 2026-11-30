# Runs cmd.ps1 from the shared folder and writes all output to out.txt (driven by tools/vm.sh exec).
$d = "\\host.lan\Data"; $o = "$d/out.txt"
try { & "$d/cmd.ps1" *>&1 | Out-String -Width 220 | Set-Content $o } catch { $_ | Out-String | Set-Content $o }
Add-Content $o "#done"
