# Rede de segurança do AuthUX (tarefa AuthUX-RedeDeSeguranca, roda como SISTEMA ao ligar o PC).
# Se em 10 minutos nenhuma sessão de usuário ficar ativa (= ninguém conseguiu entrar), volta a tela de logon
# padrão do Windows e, se o AuthUX estava mesmo ligado, reinicia UMA vez para o logon padrão aparecer.
# Sem loop: depois de restaurar, os valores já são os padrões e a tarefa só sai.
# Log: C:\AuthUX-backup\rede.log. Tirar a rede: Unregister-ScheduledTask AuthUX-RedeDeSeguranca -Confirm:$false
$bk = 'C:\AuthUX-backup'
function L($t) { Add-Content "$bk\rede.log" "$(Get-Date -Format s) $t" -Encoding utf8 }
$chave = 'HKLM:\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LogonUX'
function AuthUXLigado { (Get-Item $chave).GetValue('DllPath', '', 'DoNotExpandEnvironmentNames') -match 'AuthUX' }

if (-not (AuthUXLigado)) { L 'AuthUX desligado: nada a fazer'; exit }
L 'ligou: esperando alguém entrar (10 min)'
$fim = (Get-Date).AddMinutes(10)
while ((Get-Date) -lt $fim) {
    # sihost.exe numa sessão de usuário = alguém entrou (vale também com o WacOS no lugar do explorer)
    $ativo = Get-CimInstance Win32_Process -Filter "Name='sihost.exe'" -ErrorAction SilentlyContinue | Where-Object SessionId -gt 0
    if ($ativo) { L "entrou (sihost na sessão $(@($ativo)[0].SessionId)): rede fica de lado"; exit }
    Start-Sleep 10
}
L 'ninguém entrou em 10 min: voltando o logon padrão'
& "$bk\authux-logon.exe" /restaurar | ForEach-Object { L "  $_" }
if (-not (AuthUXLigado)) { L 'restaurado; reiniciando'; shutdown.exe /r /t 5 /c "AuthUX: restoring the default Windows sign-in screen" }
else { L 'NÃO consegui restaurar' }
