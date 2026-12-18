// Estilo Mac na sessão do usuário: transições pretas ao entrar e ao sair.
// Roda por rundll32 (sem exe próprio): Winlogon\Userinit inclui
//   rundll32.exe C:\Windows\System32\AuthUX.dll,MacFadeIn
// - entrar: uma janela preta cobre a tela desde o início da sessão e some num fade quando a barra de tarefas
//   (Shell_TrayWnd) aparece (no máximo 6 s);
// - sair/desligar/reiniciar: a mesma janela fica escondida esperando; no WM_QUERYENDSESSION ela escurece a tela
//   (fade out para o preto) antes da tela de desligamento do Windows, que também começa preta.
#include <windows.h>

namespace
{
	HWND g_wnd = nullptr;
	BYTE g_alpha = 255;

	void SetAlpha(BYTE a)
	{
		g_alpha = a;
		SetLayeredWindowAttributes(g_wnd, 0, a, LWA_ALPHA);
	}

	void Cover()
	{
		int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
		int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
		SetWindowPos(g_wnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
	}

	// anima o alfa de "de" para "para" em ms milissegundos (curva suave), bombeando mensagens
	void Fade(int de, int para, DWORD ms)
	{
		DWORD t0 = GetTickCount();
		for (;;)
		{
			float u = (GetTickCount() - t0) / (float)ms;
			if (u > 1)
				u = 1;
			float e = u < 0.5f ? 4 * u * u * u : 1 - (-2 * u + 2) * (-2 * u + 2) * (-2 * u + 2) / 2;
			SetAlpha((BYTE)(de + (para - de) * e));
			MSG m;
			while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
			{
				TranslateMessage(&m);
				DispatchMessageW(&m);
			}
			if (u >= 1)
				break;
			Sleep(10);
		}
	}

	LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
	{
		switch (msg)
		{
		case WM_QUERYENDSESSION:
			// saindo: escurece a tela antes da tela de desligamento (não impede a saída)
			SetAlpha(0);
			Cover();
			Fade(0, 255, 450);
			return TRUE;
		case WM_ENDSESSION:
			if (wp)
				return 0;
			// saída cancelada: volta a mostrar a área de trabalho
			Fade(255, 0, 300);
			ShowWindow(h, SW_HIDE);
			return 0;
		case WM_NCHITTEST:
			return HTTRANSPARENT;
		case WM_ERASEBKGND:
		{
			RECT rc;
			GetClientRect(h, &rc);
			FillRect((HDC)wp, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
			return 1;
		}
		}
		return DefWindowProcW(h, msg, wp, lp);
	}
}

extern "C" __declspec(dllexport) void CALLBACK MacFadeIn(HWND, HINSTANCE, LPSTR, int)
{
	HINSTANCE hi = GetModuleHandleW(L"AuthUX.dll");
	WNDCLASSW wc = {};
	wc.lpfnWndProc = Proc;
	wc.hInstance = hi;
	wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	wc.lpszClassName = L"MacSessaoFade";
	RegisterClassW(&wc);
	g_wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
		wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, hi, nullptr);
	if (!g_wnd)
		return;
	// avisa o sistema para mandar o fim de sessão a esta janela cedo (antes dos apps comuns)
	SetProcessShutdownParameters(0x3FF, SHUTDOWN_NORETRY);

	// entrar: preto por cima até a barra de tarefas existir e assentar
	SetAlpha(255);
	Cover();
	DWORD t0 = GetTickCount();
	while (GetTickCount() - t0 < 6000)
	{
		// barra do Windows ou, com o SequoiaShell como shell, a barra de menus e o Dock dele
		HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
		HWND dock = FindWindowW(L"ShellDock", nullptr), bar = FindWindowW(L"ShellBarraDeMenus", nullptr);
		if ((tray && IsWindowVisible(tray)) || (dock && IsWindowVisible(dock) && bar && IsWindowVisible(bar)))
			break;
		MSG m;
		while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
			DispatchMessageW(&m);
		Sleep(50);
	}
	Sleep(350);  // papel de parede e ícones terminam de pintar
	Fade(255, 0, 700);
	ShowWindow(g_wnd, SW_HIDE);

	// fica esperando o fim da sessão
	MSG m;
	while (GetMessageW(&m, nullptr, 0, 0) > 0)
	{
		TranslateMessage(&m);
		DispatchMessageW(&m);
	}
}
