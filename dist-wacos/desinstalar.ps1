# AuthUX — desinstalador para o pacote do WacOS. Volta a tela de bloqueio/logon do Windows.
# Uso: powershell -ExecutionPolicy Bypass -File desinstalar.ps1 [-Quiet]
# Não carrega a DLL do AuthUX: só mexe no registro e em arquivos, então funciona com o AuthUX quebrado (também no
# Modo de Segurança). Pede administrador sozinho. Log: C:\AuthUX-backup\uninstall.log
# Códigos de saída: 0 ok | 1 sem administrador | 4 as chaves não voltaram (veja o log e o README)
param([switch]$Quiet)
$ErrorActionPreference = 'Continue'

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
    $args2 = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($Quiet) { $args2 += '-Quiet' }
    try { $p = Start-Process powershell.exe -Verb RunAs -ArgumentList $args2 -Wait -PassThru } catch { Write-Host 'Administrator permission was not granted.' -ForegroundColor Red; exit 1 }
    exit $p.ExitCode
}

$bk = 'C:\AuthUX-backup'
New-Item -ItemType Directory -Force $bk | Out-Null
$log = Join-Path $bk 'uninstall.log'
function L($t, $cor = 'Gray') { Write-Host $t -ForegroundColor $cor; Add-Content $log "$(Get-Date -Format s) $t" -Encoding utf8 }
L '== AuthUX uninstall' 'Cyan'

$base = 'HKLM:\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.'
$padrao = @{ LogonUX = '%SystemRoot%\system32\Windows.UI.Logon.dll'; LockScreenHost = '%SystemRoot%\system32\logoncontroller.dll' }
function Ligado { foreach ($k in $padrao.Keys) { if ((Get-Item ($base + $k)).GetValue('DllPath', '', 'DoNotExpandEnvironmentNames') -match 'AuthUX') { return $true } }; return $false }

# 1. as 2 chaves de volta aos valores do Windows. Primeiro a ferramenta (entra nas chaves da TrustedInstaller sem
#    mudar dono nem permissões); se ela não existir, reg.exe; por último os .reg do backup.
$ferr = @("$PSScriptRoot\authux-logon.exe", "$bk\authux-logon.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if ($ferr) { & $ferr /restaurar | ForEach-Object { L "  $_" } }
if (Ligado) {
    foreach ($k in $padrao.Keys) {
        & reg.exe add ("HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller." + $k) /v DllPath /t REG_EXPAND_SZ /d $padrao[$k] /f 2>&1 | ForEach-Object { L "  reg: $_" }
    }
}
if (Ligado) {
    foreach ($k in $padrao.Keys) { $r = "$bk\original-$k.reg"; if (Test-Path $r) { & reg.exe import $r 2>&1 | ForEach-Object { L "  import: $_" } } }
}
if (Ligado) {
    L 'Could NOT restore the Windows lock screen keys. See README.txt (section "If the lock screen is broken").' 'Red'
    if (-not $Quiet) { Start-Sleep 8 }
    exit 4
}
L 'Windows lock screen restored.' 'Green'

# 2. o LogonUI aberto com a DLL (se houver) e as tarefas de proteção
Get-Process LogonUI -ErrorAction SilentlyContinue | ForEach-Object { try { Stop-Process -Id $_.Id -Force -ErrorAction Stop; L "  closed LogonUI $($_.Id)" } catch {} }
foreach ($t in 'AuthUX-Vigia', 'AuthUX-RedeDeSeguranca') {
    try { Stop-ScheduledTask -TaskName $t -ErrorAction Stop } catch {}
    try { Unregister-ScheduledTask -TaskName $t -Confirm:$false -ErrorAction Stop; L "  removed task $t" } catch {}
}
Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" -ErrorAction SilentlyContinue | Where-Object CommandLine -match 'AuthUX-backup\\vigia\.ps1' |
    ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue; L "  stopped vigia $($_.ProcessId)" }

# 3. arquivos: a DLL (se estiver em uso, sai no próximo reinício), dados do AuthUX e atalhos antigos do menu
Add-Type -Namespace AuthUX -Name K -MemberDefinition '[DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] public static extern bool MoveFileExW(string a, string b, int f);'
foreach ($dll in @("$env:SystemRoot\System32\AuthUX.dll") + @(Get-ChildItem "$env:SystemRoot\System32\AuthUX-old-*.dll", "$env:SystemRoot\System32\AuthUX-velha-*.dll" -ErrorAction SilentlyContinue | ForEach-Object FullName)) {
    if (-not (Test-Path $dll)) { continue }
    try { Remove-Item $dll -Force -ErrorAction Stop; L "  deleted $dll" }
    catch { [void][AuthUX.K]::MoveFileExW($dll, $null, 4); L "  $dll is in use: it will be deleted on the next restart" }
}
Remove-Item 'C:\ProgramData\AuthUX' -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item 'HKLM:\SOFTWARE\AuthUX' -Recurse -Force -ErrorAction SilentlyContinue   # idioma forçado (README)
Remove-Item "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\AuthUX" -Recurse -Force -ErrorAction SilentlyContinue
L 'AuthUX removed. (C:\AuthUX-backup keeps the logs and the original .reg backups.)' 'Green'
if (-not $Quiet) { Start-Sleep 6 }
exit 0
