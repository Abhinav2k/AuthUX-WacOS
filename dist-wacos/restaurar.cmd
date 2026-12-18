@echo off
rem Volta a tela de logon/bloqueio padrao do Windows (desfaz o AuthUX).
rem Funciona: no Windows (como administrador), no Modo de Seguranca e no Prompt de Comando do WinRE
rem (la ele acha o Windows desligado sozinho e conserta o registro dele).
rem No WinRE a unidade pode nao ser C: -> veja com: dir D:\AuthUX-backup  (ou E:, F:...)
"%~dp0authux-logon.exe" /restaurar %1
echo.
echo Se apareceu "ok" nas duas linhas, reinicie: wpeutil reboot (no WinRE) ou reinicie normalmente.
pause
