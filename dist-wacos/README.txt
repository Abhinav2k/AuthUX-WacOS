AuthUX for WacOS - macOS-style lock and sign-in screen (EXPERIMENTAL)
=====================================================================

What it is
  AuthUX replaces the Windows lock/sign-in screen with a macOS-style one (clock, photo, password pill).
  It works by pointing two Windows registry values to C:\Windows\System32\AuthUX.dll.

Requirements
  - Windows 11 24H2 or 25H2, 64-bit (builds 26100, 26120, 26200, or Insider build 26300).
    Other builds are refused by the installer.
  - A Windows feature update can switch the lock screen back to Windows' own. Run instalar.ps1 again to
    turn AuthUX back on.
  - BitLocker: if your system drive uses BitLocker, have your recovery key at hand before installing.
  - Tested with local accounts and PIN/password. Microsoft-account sign-in is not fully tested yet.
  - Fonts: the lock screen runs as SYSTEM, so it only sees fonts installed for all users. Without SF Pro Text
    there, it uses Windows fonts and Segoe Fluent Icons (no empty boxes).

Language
  The screen's own texts (password/PIN hints, power menu, Ctrl+Alt+Del screen, warnings, date) follow the
  Windows display language: English, Portuguese, German, Spanish, French, Italian, Japanese, Korean, Polish,
  Russian, Turkish, Vietnamese or Chinese (Simplified). Any other language shows English.
  To force one of them (run as administrator; "de" = German, "ja" = Japanese, etc.):
      reg add HKLM\SOFTWARE\AuthUX /v Idioma /t REG_SZ /d de /f
  It applies the next time the lock screen opens. To go back to the display language:
      reg delete HKLM\SOFTWARE\AuthUX /v Idioma /f

Install / uninstall
  - Install:   right-click instalar.ps1 > Run with PowerShell (asks for administrator).
               It creates a System Restore point first, then installs. Log: C:\AuthUX-backup\install.log
  - Uninstall: desinstalar.ps1 (asks for administrator). Works even if AuthUX is broken.
               Log: C:\AuthUX-backup\uninstall.log
  - Quick switch back to the Windows lock screen (keeps AuthUX files):
               Start menu > AuthUX > "Windows default sign-in screen" (named in your Windows language)

Safety nets (installed automatically)
  - Emergency exit: on the AuthUX screen press Ctrl+Alt+Shift+W twice (within 2 seconds).
    The normal Windows lock screen comes back in about a second.
  - If the AuthUX screen crashes 3 times in a row, Windows' own screen is used automatically.
  - If the lock screen hangs or stays black for about a minute, it switches back to Windows' screen.
  - If nobody manages to sign in within 10 minutes after boot, Windows' screen is restored and the PC restarts once.
  - Safe Mode always shows the normal Windows screen.

If the lock screen is broken
  1. Try Ctrl+Alt+Shift+W twice, or wait 1 minute.
  2. Restart into Safe Mode (Shift + click Restart on the sign-in screen > Troubleshoot > Advanced options >
     Startup Settings), sign in, run C:\AuthUX-backup\desinstalar.ps1 as administrator.
  3. From the recovery Command Prompt (Troubleshoot > Advanced options > Command Prompt):
         C:\AuthUX-backup\restaurar.cmd
     (the drive letter may be D: or E: in recovery), then: wpeutil reboot
  4. Or use System Restore and pick "Before AuthUX (WacOS lock screen)".

Credits and license
  AuthUX is made by the World Windows Federation and contributors
  (https://github.com/world-windows-federation/AuthUX), based on the ConsoleLogon decompilation
  (https://github.com/world-windows-federation/ConsoleLogon). The macOS-style changes were made for WacOS.
  Full list of authors: CREDITS.txt.
  Free software under the GNU General Public License v3.0 (see LICENSE.txt). The complete source code of
  this AuthUX.dll is the AuthUX-source zip attached to the same GitHub release. No warranty: use at your
  own risk.
