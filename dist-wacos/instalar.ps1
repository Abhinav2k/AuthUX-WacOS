# AuthUX (tela de bloqueio/logon estilo macOS) — instalador para o pacote do WacOS (experimental).
# Uso: powershell -ExecutionPolicy Bypass -File instalar.ps1 [-Quiet] [-SemPontoDeRestauracao]
# Pede administrador sozinho (UAC). Ordem: confere o Windows -> ponto de restauração -> backup das chaves ->
# proteções (vigia, rede de segurança, atalho de saída) -> copia a DLL e troca as 2 chaves. Log: C:\AuthUX-backup\install.log
# Códigos de saída: 0 ok | 1 sem administrador | 2 Windows não suportado | 3 ponto de restauração falhou
#                   4 falhou ao instalar (já voltou as chaves do Windows) | 5 falta arquivo no pacote
param([switch]$Quiet, [switch]$SemPontoDeRestauracao)
$ErrorActionPreference = 'Stop'
$aqui = $PSScriptRoot

# administrador: se não for, reabre a si mesmo elevado e devolve o código de saída
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
    $args2 = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($Quiet) { $args2 += '-Quiet' }
    if ($SemPontoDeRestauracao) { $args2 += '-SemPontoDeRestauracao' }
    try { $p = Start-Process powershell.exe -Verb RunAs -ArgumentList $args2 -Wait -PassThru } catch { Write-Host 'Administrator permission was not granted.' -ForegroundColor Red; exit 1 }
    exit $p.ExitCode
}

$bk = 'C:\AuthUX-backup'
$dados = 'C:\ProgramData\AuthUX'
New-Item -ItemType Directory -Force $bk, $dados | Out-Null
$log = Join-Path $bk 'install.log'
function L($t, $cor = 'Gray') { Write-Host $t -ForegroundColor $cor; Add-Content $log "$(Get-Date -Format s) $t" -Encoding utf8 }
function Fim($codigo) { L "end (code $codigo)"; if (-not $Quiet) { Start-Sleep 6 }; exit $codigo }
L "== AuthUX install ($aqui)" 'Cyan'

# 1. Windows suportado: a DLL foi feita para o Windows 11 24H2/25H2 (builds 26100/26120/26200), 64 bits; a 26300
#    (Insider) foi testada na VM em 02/12/2026
$v = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
$build = [int]$v.CurrentBuild
if ($build -notin 26100, 26120, 26200, 26300 -or -not [Environment]::Is64BitOperatingSystem) {
    L "Unsupported Windows (build $build). AuthUX supports Windows 11 24H2/25H2 x64 (builds 26100, 26120, 26200, 26300). Nothing was changed." 'Red'
    Fim 2
}
L "Windows build $build.$($v.UBR): supported"
foreach ($f in 'AuthUX.dll', 'authux-logon.exe', 'vigia.ps1', 'rede-de-seguranca.ps1', 'restaurar.cmd', 'desinstalar.ps1', 'README.txt', 'CREDITS.txt', 'LICENSE.txt') {
    if (-not (Test-Path (Join-Path $aqui $f))) { L "Missing $f in the package. Nothing was changed." 'Red'; Fim 5 }
}

# 2. ponto de restauração (o Windows só cria 1 a cada 24 h: libera só para este e volta como estava)
if (-not $SemPontoDeRestauracao) {
    L 'Creating a System Restore point...'
    try {
        Enable-ComputerRestore -Drive "$env:SystemDrive\"
        $k = 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\SystemRestore'
        $antes = (Get-ItemProperty $k -ErrorAction SilentlyContinue).SystemRestorePointCreationFrequency
        Set-ItemProperty $k SystemRestorePointCreationFrequency 0 -Type DWord
        $inicio = Get-Date
        try { Checkpoint-Computer -Description 'Before AuthUX (WacOS lock screen)' -RestorePointType MODIFY_SETTINGS }
        finally { if ($null -eq $antes) { Remove-ItemProperty $k SystemRestorePointCreationFrequency -ErrorAction SilentlyContinue } else { Set-ItemProperty $k SystemRestorePointCreationFrequency $antes -Type DWord } }
        $ponto = Get-ComputerRestorePoint | Where-Object { $_.Description -like 'Before AuthUX*' -and [Management.ManagementDateTimeConverter]::ToDateTime($_.CreationTime) -ge $inicio.AddMinutes(-1) }
        if (-not $ponto) { throw 'the restore point did not appear' }
        L "  restore point $($ponto.SequenceNumber) created"
    } catch {
        L "Could not create a restore point ($($_.Exception.Message)). Nothing was changed. (Run with -SemPontoDeRestauracao to skip it.)" 'Red'
        Fim 3
    }
}

# 3. ferramentas de volta e backup das chaves originais (o backup não é sobrescrito numa reinstalação)
L 'Backing up the original Windows values...'
Copy-Item (Join-Path $aqui 'authux-logon.exe'), (Join-Path $aqui 'restaurar.cmd'), (Join-Path $aqui 'vigia.ps1'), (Join-Path $aqui 'rede-de-seguranca.ps1'), (Join-Path $aqui 'desinstalar.ps1'), (Join-Path $aqui 'README.txt') $bk -Force
$base = 'HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.'
foreach ($k in 'LogonUX', 'LockScreenHost') {
    $arq = Join-Path $bk "original-$k.reg"
    if (-not (Test-Path $arq)) { reg.exe export ($base + $k) $arq /y | Out-Null }
}
& "$bk\authux-logon.exe" /estado | ForEach-Object { L "  $_" }

# 4. proteções: vigia (tela travada/preta e atalho Ctrl+Alt+Shift+W duas vezes -> tela do Windows) e rede de
#    segurança ao ligar (ninguém entrou em 10 min -> tela do Windows e reinicia uma vez)
L 'Installing the safety tasks...'
$pri = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -RunLevel Highest
$acao = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File `"$bk\vigia.ps1`""
$cfg = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) `
    -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) -MultipleInstances IgnoreNew
Register-ScheduledTask -TaskName 'AuthUX-Vigia' -Action $acao -Trigger (New-ScheduledTaskTrigger -AtStartup) -Principal $pri -Settings $cfg -Force | Out-Null
Start-ScheduledTask -TaskName 'AuthUX-Vigia'
$acao = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$bk\rede-de-seguranca.ps1`""
$cfg = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Minutes 20)
Register-ScheduledTask -TaskName 'AuthUX-RedeDeSeguranca' -Action $acao -Trigger (New-ScheduledTaskTrigger -AtStartup) -Principal $pri -Settings $cfg -Force | Out-Null
L '  AuthUX-Vigia (running) and AuthUX-RedeDeSeguranca (at startup)'

# atalho no Menu Iniciar > AuthUX > "Windows default sign-in screen" no idioma do Windows (o mesmo da tela, ou o
# HKLM\SOFTWARE\AuthUX\Idioma), roda restaurar.cmd como administrador. O texto dos Ajustes do WacOS cita a pasta.
# O WScript.Shell grava o nome pela página de código ANSI: num Windows russo/chinês o "ã" virava "a" e o instalador
# parava (issue #537). Por isso grava com nome ASCII e renomeia pelo .NET (Unicode). Atalho é conveniência: se
# falhar, só avisa no log e a instalação segue.
$menu = "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\AuthUX"
try {
    $nomes = @{
        pt = 'Tela de logon padrão do Windows'; en = 'Windows default sign-in screen'
        es = 'Pantalla de inicio de sesión predeterminada de Windows'; fr = 'Écran de connexion par défaut de Windows'
        de = 'Standard-Anmeldebildschirm von Windows'; it = 'Schermata di accesso predefinita di Windows'
        ja = 'Windows の標準サインイン画面'; zh = 'Windows 默认登录界面'; ko = 'Windows 기본 로그인 화면'
        ru = 'Стандартный экран входа Windows'; pl = 'Domyślny ekran logowania systemu Windows'
        tr = 'Windows varsayılan oturum açma ekranı'; vi = 'Màn hình đăng nhập mặc định của Windows'
    }
    $lg = (Get-ItemProperty 'HKLM:\SOFTWARE\AuthUX' -ErrorAction SilentlyContinue).Idioma
    if (-not $lg) { $lg = (Get-UICulture).TwoLetterISOLanguageName }
    $nome = if ($nomes.ContainsKey("$lg".ToLower())) { $nomes["$lg".ToLower()] } else { $nomes.en }
    if (Test-Path $menu) { Get-ChildItem $menu -Filter *.lnk | Remove-Item -Force -ErrorAction SilentlyContinue }   # de instalação antiga
    New-Item -ItemType Directory -Force $menu | Out-Null
    $tmp = Join-Path $menu 'AuthUX-restore.lnk'
    $sh = New-Object -ComObject WScript.Shell
    $a = $sh.CreateShortcut($tmp); $a.TargetPath = "$bk\restaurar.cmd"; $a.WorkingDirectory = $bk
    $a.Description = 'Turns AuthUX off and brings back the Windows sign-in screen'; $a.Save()
    $b = [IO.File]::ReadAllBytes($tmp); $b[0x15] = $b[0x15] -bor 0x20; [IO.File]::WriteAllBytes($tmp, $b)   # "executar como administrador"
    $lnk = Join-Path $menu "$nome.lnk"
    [IO.File]::Move($tmp, $lnk)
    L "  Start menu: $lnk"
} catch {
    L "  Start menu shortcut not created ($($_.Exception.Message)). To undo AuthUX later run $bk\restaurar.cmd as administrator." 'Yellow'
}

# 5. a DLL e as 2 chaves. A antiga pode estar em uso pelo LogonUI: renomeia em vez de sobrescrever
L 'Installing AuthUX.dll...'
try {
    $alvo = "$env:SystemRoot\System32\AuthUX.dll"
    Get-ChildItem "$env:SystemRoot\System32\AuthUX-old-*.dll" -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
    if (Test-Path $alvo) { Rename-Item $alvo ('AuthUX-old-{0}-{1}.dll' -f (Get-Date -Format 'HHmmss'), [guid]::NewGuid().ToString('N').Substring(0, 6)) }
    Copy-Item (Join-Path $aqui 'AuthUX.dll') $alvo -Force
    # instalação nova: zera o contador de quedas e o interruptor da volta automática
    Remove-Item "$dados\falhas", "$dados\desligado", "$dados\caiu-para-windows", "$dados\pedido-padrao", "$dados\restaurado-em" -Force -ErrorAction SilentlyContinue
    & "$bk\authux-logon.exe" /instalar | ForEach-Object { L "  $_" }
    if ($LASTEXITCODE -ne 0) { throw "authux-logon /instalar returned $LASTEXITCODE" }
} catch {
    L "Install failed ($($_.Exception.Message)): restoring the Windows lock screen." 'Red'
    & "$bk\authux-logon.exe" /restaurar | ForEach-Object { L "  $_" }
    Fim 4
}
L 'AuthUX installed. Test it with Win+L. Emergency exit on the AuthUX screen: press Ctrl+Alt+Shift+W twice.' 'Green'
Fim 0
