# Vigia do AuthUX (tarefa AuthUX-Vigia, roda como SISTEMA o tempo todo desde que o PC liga).
# Protege contra a tela de logon/bloqueio travada ou preta:
#  - o AuthUX grava C:\ProgramData\AuthUX\vivo-<sessão> a cada segundo enquanto a tela está viva;
#  - se a tela de bloqueio/logon estiver à mostra há mais de 60 s e esse sinal parar por mais de 45 s (ou nunca
#    começar), o vigia volta a tela padrão do Windows (authux-logon.exe /restaurar) e fecha o LogonUI travado;
#    o Windows abre o LogonUI dele na hora, sem reiniciar;
#  - atalho de emergência: Ctrl+Alt+Shift+W duas vezes (em até 2 s) na tela do AuthUX cria C:\ProgramData\AuthUX\pedido-padrao, e o vigia
#    faz o mesmo em até 3 s.
# Depois de restaurar, o AuthUX fica desligado (os valores voltam aos padrões) e o vigia só observa, até instalar de
# novo. Log: C:\AuthUX-backup\vigia.log. Tirar: Unregister-ScheduledTask AuthUX-Vigia -Confirm:$false
$bk = 'C:\AuthUX-backup'
$dados = 'C:\ProgramData\AuthUX'
function L($t) { Add-Content "$bk\vigia.log" "$(Get-Date -Format s) $t" -Encoding utf8 }
$chave = 'HKLM:\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LogonUX'
function AuthUXLigado { (Get-Item $chave).GetValue('DllPath', '', 'DoNotExpandEnvironmentNames') -match 'AuthUX' }

Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Sessao {
  [DllImport("kernel32.dll")] public static extern uint WTSGetActiveConsoleSessionId();
  [DllImport("wtsapi32.dll", SetLastError=true)] static extern bool WTSQuerySessionInformationW(IntPtr srv, uint id, int cls, out IntPtr buf, out uint bytes);
  [DllImport("wtsapi32.dll")] static extern void WTSFreeMemory(IntPtr p);
  // usuário da sessão ("" = ninguém entrou: tela de logon)
  public static string Usuario(uint id) {
    IntPtr b; uint n; if (!WTSQuerySessionInformationW(IntPtr.Zero, id, 5, out b, out n)) return "";
    string s = Marshal.PtrToStringUni(b); WTSFreeMemory(b); return s ?? "";
  }
  // WTSSessionInfoEx (25): SessionFlags 0 = bloqueada, 1 = desbloqueada, -1 = desconhecido
  public static int Flags(uint id) {
    IntPtr b; uint n; if (!WTSQuerySessionInformationW(IntPtr.Zero, id, 25, out b, out n)) return -1;
    int f = Marshal.ReadInt32(b, 16); WTSFreeMemory(b); return f;   // Level(4) + alinhamento(4) + SessionId(4) + SessionState(4) -> SessionFlags
  }
}
'@

New-Item -ItemType Directory -Force $dados | Out-Null
# um vivo-<sessão> por sessão aberta: os de sessões antigas (mais de 1 dia sem sinal) saem
Get-ChildItem "$dados\vivo-*" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -lt (Get-Date).AddDays(-1) | Remove-Item -Force -ErrorAction SilentlyContinue
L "vigia no ar (AuthUX ligado: $(AuthUXLigado))"
$desde = $null   # desde quando a tela de logon/bloqueio está à mostra (relógio do vigia)
$ultimaOlhadaQuedas = [datetime]::MinValue
# quedas antigas (de antes do vigia subir ou de antes do AuthUX ser ligado de novo) não contam
$instaladoEm = Get-Date
$ultimaSessao = $null

function Restaurar($porque, $sessao) {
    L "voltando a tela padrão do Windows: $porque"
    & "$bk\authux-logon.exe" /restaurar | ForEach-Object { L "  $_" }
    if (AuthUXLigado) { L '  NÃO consegui restaurar o registro'; return }
    Get-Process LogonUI -ErrorAction SilentlyContinue | Where-Object { $null -eq $sessao -or $_.SessionId -eq $sessao } | ForEach-Object {
        try { Stop-Process -Id $_.Id -Force -ErrorAction Stop; L "  LogonUI $($_.Id) fechado (o Windows abre o dele)" }
        catch { L "  LogonUI $($_.Id) não fechou: $($_.Exception.Message) (a tela padrão vem no próximo bloqueio/boot)" }
    }
    Set-Content "$dados\restaurado-em" (Get-Date -Format s) -Encoding utf8
}

while ($true) {
    Start-Sleep 3
    try {
        if (-not (AuthUXLigado)) { $desde = $null; $instaladoEm = Get-Date; Remove-Item "$dados\pedido-padrao" -ErrorAction SilentlyContinue; Start-Sleep 7; continue }
        $s = [Sessao]::WTSGetActiveConsoleSessionId()
        if ($s -eq 0xFFFFFFFF) { continue }
        if (Test-Path "$dados\caiu-para-windows") {
            # o próprio AuthUX já passou a tela para a do Windows (modo de segurança, 3 falhas seguidas, Windows
            # diferente ou interruptor): só deixa o registro nos padrões, sem fechar a tela que está à mostra
            $m = (Get-Content "$dados\caiu-para-windows" -Raw -ErrorAction SilentlyContinue).Trim()
            Remove-Item "$dados\caiu-para-windows" -Force -ErrorAction SilentlyContinue
            L "o AuthUX passou para a tela do Windows sozinho: $m"
            if ($m -notmatch 'modo de seguranca') {
                & "$bk\authux-logon.exe" /restaurar | ForEach-Object { L "  $_" }
                Set-Content "$dados\restaurado-em" (Get-Date -Format s) -Encoding utf8
            }
            continue
        }
        if (Test-Path "$dados\pedido-padrao") {
            Remove-Item "$dados\pedido-padrao" -Force -ErrorAction SilentlyContinue
            Restaurar 'atalho Ctrl+Alt+Shift+W' $s
            continue
        }
        # LogonUI caindo e voltando em sequência (a tela nunca fica 60 s de pé, então a regra do sinal de vida
        # não pega): 3 quedas em 2 min com o AuthUX ligado = tela padrão do Windows. Na VM houve 45 quedas
        # seguidas, uma a cada 2-3 s.
        if (((Get-Date) - $ultimaOlhadaQuedas).TotalSeconds -ge 6) {
            $ultimaOlhadaQuedas = Get-Date
            $quedas = @(Get-WinEvent -FilterHashtable @{ LogName = 'Application'; ProviderName = 'Application Error'; Id = 1000; StartTime = (Get-Date).AddMinutes(-2) } -MaxEvents 20 -ErrorAction SilentlyContinue |
                Where-Object { $_.TimeCreated -gt $instaladoEm -and $_.Properties[0].Value -eq 'LogonUI.exe' })
            if ($quedas.Count -ge 3) {
                Restaurar "LogonUI caiu $($quedas.Count) vezes em 2 min (última: $($quedas[0].Properties[3].Value) $('{0:x8}' -f [uint32]$quedas[0].Properties[6].Value))" $null
                $desde = $null
                continue
            }
        }
        # tela de logon/bloqueio à mostra: ninguém entrou ou a sessão está bloqueada, e há LogonUI nela
        $usuario = [Sessao]::Usuario($s)
        $bloqueada = $usuario -eq '' -or [Sessao]::Flags($s) -eq 0
        $lu = Get-Process LogonUI -ErrorAction SilentlyContinue | Where-Object SessionId -eq $s | Sort-Object StartTime -Descending | Select-Object -First 1
        if (-not $bloqueada -or -not $lu -or $s -ne $ultimaSessao) { $desde = $null; $ultimaSessao = $s }
        if (-not $bloqueada -or -not $lu) { continue }
        if (-not $desde) { $desde = Get-Date }
        $agora = Get-Date
        if (($agora - $desde).TotalSeconds -lt 60 -or ($agora - $lu.StartTime).TotalSeconds -lt 60) { continue }
        $vivo = Get-Item "$dados\vivo-$s" -ErrorAction SilentlyContinue
        $ultimo = if ($vivo) { $vivo.LastWriteTime } else { [datetime]::MinValue }
        if ($ultimo -lt $lu.StartTime -or ($agora - $ultimo).TotalSeconds -gt 45) {
            $quando = if ($vivo) { "último sinal $([int]($agora - $ultimo).TotalSeconds) s atrás" } else { 'nenhum sinal' }
            Restaurar "tela travada na sessão $s ($quando; LogonUI $($lu.Id) desde $($lu.StartTime.ToString('T')))" $s
            $desde = $null
        }
    } catch { L "erro: $($_.Exception.Message)"; Start-Sleep 10 }
}
