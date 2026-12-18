// authux-logon.exe: instala, desfaz e mostra o AuthUX na tela de logon/bloqueio do Windows.
// Feito para funcionar também quando a tela de logon quebrou:
//  - no Windows normal (como administrador);
//  - no WinRE (Shift+Reiniciar > Solução de problemas > Prompt de Comando), onde o Windows instalado está
//    desligado e o registro dele é um arquivo (X:\Windows\System32\config\SOFTWARE): /restaurar acha a
//    pasta do Windows sozinho, carrega o arquivo, conserta e descarrega.
// As chaves são da TrustedInstaller (Administradores e SISTEMA só leem), então a gravação usa
// SeRestorePrivilege com REG_OPTION_BACKUP_RESTORE, que ignora a ACL sem mudar dono nem permissões.
//
// Uso:
//   authux-logon.exe /estado                 mostra os 2 DllPath
//   authux-logon.exe /restaurar              volta os padrões do Windows (no WinRE: no Windows instalado)
//   authux-logon.exe /restaurar D:           idem, no Windows da unidade D: (offline)
//   authux-logon.exe /restaurar C:\x\SOFTWARE idem, num arquivo de registro (teste numa cópia: reg save)
//   authux-logon.exe /instalar               aponta os 2 DllPath para %SystemRoot%\System32\AuthUX.dll
// Compilar: cl /O2 /MT /EHsc authux-logon.cpp advapi32.lib
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

// escreve texto: no console direto em UTF-16 (acentos certos, também no WinRE); redirecionado, em UTF-8
static void Out(const wchar_t* fmt, ...)
{
	wchar_t b[1024];
	va_list a;
	va_start(a, fmt);
	int n = _vsnwprintf_s(b, _TRUNCATE, fmt, a);
	va_end(a);
	if (n < 0)
		n = (int)wcslen(b);
	HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
	DWORD w, modo;
	if (GetConsoleMode(h, &modo))
		WriteConsoleW(h, b, n, &w, nullptr);
	else
	{
		char u[4096];
		int m = WideCharToMultiByte(CP_UTF8, 0, b, n, u, sizeof(u), nullptr, nullptr);
		WriteFile(h, u, m, &w, nullptr);
	}
}

static const wchar_t* CHAVE = L"Microsoft\\WindowsRuntime\\ActivatableClassId\\Windows.Internal.UI.Logon.Controller.";
static const wchar_t* NOMES[2] = { L"LogonUX", L"LockScreenHost" };
static const wchar_t* PADRAO[2] = { L"%SystemRoot%\\system32\\Windows.UI.Logon.dll", L"%SystemRoot%\\system32\\logoncontroller.dll" };
static const wchar_t* AUTHUX = L"%SystemRoot%\\System32\\AuthUX.dll";
static const wchar_t* HIVE_TEMP = L"AuthUX_Offline";

static bool Privilegio(const wchar_t* nome)
{
	HANDLE tok;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok))
		return false;
	TOKEN_PRIVILEGES tp = { 1 };
	tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
	bool ok = LookupPrivilegeValueW(nullptr, nome, &tp.Privileges[0].Luid) &&
		AdjustTokenPrivileges(tok, FALSE, &tp, 0, nullptr, nullptr) && GetLastError() == ERROR_SUCCESS;
	CloseHandle(tok);
	return ok;
}

// raiz = L"SOFTWARE\\" (registro ligado) ou L"AuthUX_Offline\\" (arquivo carregado)
static void Mostrar(const wchar_t* raiz)
{
	for (int i = 0; i < 2; i++)
	{
		wchar_t sub[512], val[512] = L"(não existe)";
		swprintf_s(sub, L"%s%s%s", raiz, CHAVE, NOMES[i]);
		DWORD tam = sizeof(val);
		RegGetValueW(HKEY_LOCAL_MACHINE, sub, L"DllPath", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, val, &tam);
		Out(L"  %-15s %s\n", NOMES[i], val);
	}
}

static bool Gravar(const wchar_t* raiz, const wchar_t* const valores[2])
{
	bool ok = true;
	for (int i = 0; i < 2; i++)
	{
		wchar_t sub[512];
		swprintf_s(sub, L"%s%s%s", raiz, CHAVE, NOMES[i]);
		HKEY h;
		DWORD disp;
		LONG r = RegCreateKeyExW(HKEY_LOCAL_MACHINE, sub, 0, nullptr, REG_OPTION_BACKUP_RESTORE, KEY_SET_VALUE, nullptr, &h, &disp);
		if (r == ERROR_SUCCESS)
		{
			r = RegSetValueExW(h, L"DllPath", 0, REG_EXPAND_SZ, (const BYTE*)valores[i], (DWORD)((wcslen(valores[i]) + 1) * sizeof(wchar_t)));
			// grava já no disco: na VM, um reinício forçado logo depois perdeu a mudança (o registro grava com atraso)
			if (r == ERROR_SUCCESS)
				RegFlushKey(h);
			RegCloseKey(h);
		}
		Out(L"  %-15s -> %s  [%s, código %ld]\n", NOMES[i], valores[i], r == ERROR_SUCCESS ? L"ok" : L"ERRO", r);
		ok = ok && r == ERROR_SUCCESS;
	}
	return ok;
}

// No WinRE o próprio WinRE está em X:; o Windows instalado é a outra unidade com Windows\System32\config\SOFTWARE
static wchar_t AcharWindowsOffline()
{
	wchar_t sis[MAX_PATH] = L"";
	GetSystemDirectoryW(sis, MAX_PATH);
	for (wchar_t d = L'C'; d <= L'Z'; d++)
	{
		if (towupper(sis[0]) == d)
			continue;
		wchar_t p[64];
		swprintf_s(p, L"%c:\\Windows\\System32\\config\\SOFTWARE", d);
		if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES)
			return d;
	}
	return 0;
}

static bool NoWinRE()
{
	// o WinRE roda de um disco na memória montado em X:
	wchar_t sis[MAX_PATH] = L"";
	GetSystemDirectoryW(sis, MAX_PATH);
	return towupper(sis[0]) == L'X';
}

int wmain(int argc, wchar_t** argv)
{
	const wchar_t* acao = argc > 1 ? argv[1] : L"/estado";
	// 2º argumento: a unidade do Windows desligado (D:) ou um arquivo de registro (para testar numa cópia)
	wchar_t unidade = 0;
	const wchar_t* arquivoHive = nullptr;
	if (argc > 2 && wcslen(argv[2]) > 3)
		arquivoHive = argv[2];
	else if (argc > 2)
		unidade = (wchar_t)towupper(argv[2][0]);
	if (!unidade && !arquivoHive && NoWinRE())
		unidade = AcharWindowsOffline();

	bool restore = Privilegio(SE_RESTORE_NAME);
	Privilegio(SE_BACKUP_NAME);
	if (!restore && _wcsicmp(acao, L"/estado") != 0)
	{
		Out(L"Precisa rodar como administrador (ou no Prompt de Comando do WinRE).\n");
		return 2;
	}

	wchar_t raiz[64] = L"SOFTWARE\\";
	bool carregado = false;
	if (unidade || arquivoHive)
	{
		wchar_t arq[MAX_PATH];
		if (arquivoHive)
			wcscpy_s(arq, arquivoHive);
		else
			swprintf_s(arq, L"%c:\\Windows\\System32\\config\\SOFTWARE", unidade);
		LONG r = RegLoadKeyW(HKEY_LOCAL_MACHINE, HIVE_TEMP, arq);
		if (r != ERROR_SUCCESS)
		{
			Out(L"Não consegui abrir o registro do Windows em %s (código %ld).\n", arq, r);
			return 3;
		}
		carregado = true;
		swprintf_s(raiz, L"%s\\", HIVE_TEMP);
		Out(L"Registro de um Windows desligado, carregado de %s\n", arq);
	}

	int ret = 0;
	if (_wcsicmp(acao, L"/restaurar") == 0)
	{
		Out(L"Voltando a tela de logon padrão do Windows:\n");
		ret = Gravar(raiz, PADRAO) ? 0 : 1;
	}
	else if (_wcsicmp(acao, L"/instalar") == 0)
	{
		if (carregado)
		{
			Out(L"/instalar só no Windows ligado.\n");
			ret = 4;
		}
		else
		{
			wchar_t dll[MAX_PATH];
			ExpandEnvironmentStringsW(AUTHUX, dll, MAX_PATH);
			if (GetFileAttributesW(dll) == INVALID_FILE_ATTRIBUTES)
			{
				Out(L"Falta %s.\n", dll);
				ret = 5;
			}
			else
			{
				Out(L"Ligando o AuthUX:\n");
				const wchar_t* v[2] = { AUTHUX, AUTHUX };
				ret = Gravar(raiz, v) ? 0 : 1;
			}
		}
	}
	Out(L"Valores atuais:\n");
	Mostrar(raiz);

	if (carregado)
		RegUnLoadKeyW(HKEY_LOCAL_MACHINE, HIVE_TEMP);
	return ret;
}
