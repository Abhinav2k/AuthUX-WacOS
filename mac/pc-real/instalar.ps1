# Instala o AuthUX (tela de logon/bloqueio estilo Mac) NO PC, com backup e rollback prontos ANTES de mudar algo.
# Rodar como administrador:  powershell -ExecutionPolicy Bypass -File mac\pc-real\instalar.ps1 [-SemRede]
# Ordem:
#  1. C:\AuthUX-backup: .reg com os valores originais, authux-logon.exe, restaurar.cmd e LEIA-ME.txt
#  2. teste do rollback offline: salva uma CÓPIA do registro SOFTWARE e roda /restaurar nela (como no WinRE)
#  3. rede de segurança: tarefa "AuthUX-RedeDeSeguranca" (SISTEMA, ao ligar). Se em 10 min ninguém entrar,
#     volta o logon padrão e reinicia uma vez (só se o AuthUX estava ligado). -SemRede pula.
#  4. copia AuthUX.dll para System32 e troca os 2 DllPath.
# Desfazer: C:\AuthUX-backup\restaurar.cmd (Windows, Modo de Segurança ou Prompt de Comando do WinRE).
# -SemTesteOffline: pula o passo 2. No PC do usuário (26200, SOFTWARE de 147 MB) o Windows ligado não carrega a
# cópia ("filename too long", também no reg load), embora na VM carregue; aí a saída de último caso é o ponto de
# restauração, e o resto (atalho, vigia, volta automática, Modo de Segurança) continua valendo.
param([switch]$SemRede, [switch]$SemTesteOffline)
$ErrorActionPreference = 'Stop'
$aqui = $PSScriptRoot
$raiz = Split-Path (Split-Path $aqui -Parent) -Parent
$bk = 'C:\AuthUX-backup'
$ferr = Join-Path $aqui 'authux-logon.exe'
$dll = Join-Path $raiz 'x64\Release.GE\AuthUX.dll'
$log = Join-Path $bk 'instalacao.log'

if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host 'Abra o PowerShell como administrador.' -ForegroundColor Red; exit 1
}
foreach ($f in $ferr, $dll) { if (-not (Test-Path $f)) { Write-Host "Falta $f" -ForegroundColor Red; exit 1 } }
$v = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
if ([int]$v.CurrentBuild -notin 26100, 26120, 26200) { Write-Host "Build $($v.CurrentBuild): este AuthUX é só para 26100/26120/26200." -ForegroundColor Red; exit 1 }

function Passo($t) { Write-Host "`n== $t" -ForegroundColor Cyan; Add-Content $log "$(Get-Date -Format s) $t" -Encoding utf8 }
New-Item -ItemType Directory -Force $bk | Out-Null

Passo '1. backup dos valores originais'
$base = 'HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.'
foreach ($k in 'LogonUX', 'LockScreenHost') {
    $arq = Join-Path $bk "original-$k.reg"
    if (-not (Test-Path $arq)) { reg.exe export ($base + $k) $arq /y | Out-Null }   # não sobrescreve o 1º backup
    Write-Host "  $arq"
}
Copy-Item $ferr, (Join-Path $aqui 'restaurar.cmd'), (Join-Path $aqui 'rede-de-seguranca.ps1'), (Join-Path $aqui 'vigia.ps1') $bk -Force
Copy-Item (Join-Path $aqui 'LEIA-ME.txt') $bk -Force
& "$bk\authux-logon.exe" /estado

if ($SemTesteOffline) {
    Passo '2. teste do rollback offline PULADO (-SemTesteOffline): saída de último caso = ponto de restauração'
} else {
Passo '2. teste do rollback numa cópia do registro (como no WinRE)'
$copia = Join-Path $bk 'teste-SOFTWARE'
Remove-Item $copia -Force -ErrorAction SilentlyContinue
reg.exe save HKLM\SOFTWARE $copia /y | Out-Null
& "$bk\authux-logon.exe" /restaurar $copia
$okOffline = $LASTEXITCODE -eq 0
Remove-Item $copia, "$copia.LOG1", "$copia.LOG2" -Force -ErrorAction SilentlyContinue
if (-not $okOffline) { Write-Host 'O rollback offline falhou: NADA foi instalado.' -ForegroundColor Red; exit 1 }
Write-Host '  rollback offline ok' -ForegroundColor Green
}

if (-not $SemRede) {
    Passo '3. rede de segurança (tarefa ao ligar)'
    $acao = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$bk\rede-de-seguranca.ps1`""
    $gat = New-ScheduledTaskTrigger -AtStartup
    $pri = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -RunLevel Highest
    $cfg = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Minutes 20)
    Register-ScheduledTask -TaskName 'AuthUX-RedeDeSeguranca' -Action $acao -Trigger $gat -Principal $pri -Settings $cfg -Force | Out-Null
    Write-Host '  tarefa AuthUX-RedeDeSeguranca criada'

    Passo '3b. vigia (tela travada/preta -> tela padrão do Windows; atalho Ctrl+Alt+Shift+W)'
    $acao = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File `"$bk\vigia.ps1`""
    $cfg = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) `
        -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) -MultipleInstances IgnoreNew
    Register-ScheduledTask -TaskName 'AuthUX-Vigia' -Action $acao -Trigger (New-ScheduledTaskTrigger -AtStartup) -Principal $pri -Settings $cfg -Force | Out-Null
    Start-ScheduledTask -TaskName 'AuthUX-Vigia'   # já agora, sem esperar o próximo boot
    Write-Host '  tarefa AuthUX-Vigia criada e ligada'
}

Passo '3c. atalhos no menu Iniciar (pasta AuthUX)'
$menu = "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\AuthUX"
New-Item -ItemType Directory -Force $menu | Out-Null
$sh = New-Object -ComObject WScript.Shell
function Atalho($nome, $alvo, $argumentos, $desc) {
    $lnk = Join-Path $menu "$nome.lnk"
    $a = $sh.CreateShortcut($lnk); $a.TargetPath = $alvo; $a.Arguments = $argumentos; $a.Description = $desc; $a.Save()
    $b = [IO.File]::ReadAllBytes($lnk); $b[0x15] = $b[0x15] -bor 0x20; [IO.File]::WriteAllBytes($lnk, $b)   # "executar como administrador"
}
Atalho 'Tela de logon padrão do Windows' "$bk\restaurar.cmd" '' 'Desfaz o AuthUX e volta a tela de logon/bloqueio do Windows'
Atalho 'Tela de logon estilo Mac' 'powershell.exe' "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`"" 'Instala (ou reinstala) o AuthUX'
Write-Host "  $menu"

Passo '4. AuthUX.dll -> System32 e troca dos DllPath'
$alvo = "$env:SystemRoot\System32\AuthUX.dll"
Get-ChildItem "$env:SystemRoot\System32\AuthUX-velha-*.dll" -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
if (Test-Path $alvo) { Rename-Item $alvo ('AuthUX-velha-{0}.dll' -f (Get-Date -Format 'HHmmss')) }   # a antiga pode estar em uso pelo LogonUI
Copy-Item $dll $alvo -Force
Write-Host "  $alvo ($((Get-Item $alvo).Length) bytes)"
# instalação nova: zera o contador de falhas e o interruptor da volta automática (dllmain.cpp)
Remove-Item 'C:\ProgramData\AuthUX\falhas', 'C:\ProgramData\AuthUX\desligado', 'C:\ProgramData\AuthUX\caiu-para-windows' -Force -ErrorAction SilentlyContinue
& "$bk\authux-logon.exe" /instalar
if ($LASTEXITCODE -ne 0) {
    Write-Host 'Falhou ao trocar: voltando os padrões.' -ForegroundColor Red
    & "$bk\authux-logon.exe" /restaurar; exit 1
}
Passo 'pronto'
Write-Host "`nTeste seguro primeiro: Ctrl+Alt+Del (se não abrir, rode C:\AuthUX-backup\restaurar.cmd como administrador)." -ForegroundColor Green
Write-Host "Se a tela travar ou ficar preta, o vigia volta a tela do Windows sozinho em ~1 min." -ForegroundColor Green
Write-Host "Atalho na tela do AuthUX: Ctrl+Alt+Shift+W duas vezes = tela padrão do Windows. Menu Iniciar > AuthUX tem os dois atalhos." -ForegroundColor Green
