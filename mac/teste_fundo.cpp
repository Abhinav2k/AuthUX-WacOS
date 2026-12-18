// Teste no PC do fundo estilo Mac do AuthUX (lib\macfundo.h): monta o fundo com um papel de parede e uma pílula
// e grava em PNG, sem precisar da VM.  Uso: teste_fundo.exe <papel.jpg> <saida.png>
#include <windows.h>
#include <objbase.h>
#include <gdiplus.h>
#include "..\shell\auth\authux\consolelogon\lib\macfundo.h"
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")

static void Log(const wchar_t* m) { wprintf(L"%s\n", m); }

static int PngClsid(CLSID* clsid)
{
	UINT n = 0, size = 0;
	Gdiplus::GetImageEncodersSize(&n, &size);
	auto* info = (Gdiplus::ImageCodecInfo*)malloc(size);
	Gdiplus::GetImageEncoders(n, size, info);
	for (UINT i = 0; i < n; ++i)
		if (wcscmp(info[i].MimeType, L"image/png") == 0) { *clsid = info[i].Clsid; free(info); return 0; }
	free(info);
	return -1;
}

int wmain(int argc, wchar_t** argv)
{
	if (argc < 3) { wprintf(L"uso: teste_fundo <papel.jpg> <saida.png>\n"); return 1; }
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	Gdiplus::GdiplusStartupInput in;
	ULONG_PTR tok;
	Gdiplus::GdiplusStartup(&tok, &in, nullptr);
	HBITMAP wall = nullptr;
	{
		Gdiplus::Bitmap b(argv[1]);
		b.GetHBITMAP(Gdiplus::Color(255, 0, 0, 0), &wall);
	}
	RECT pill = { 872, 983, 1048, 1013 };
	DWORD t = GetTickCount();
	int W = argc > 3 ? _wtoi(argv[3]) : 1920, H = argc > 4 ? _wtoi(argv[4]) : 1080;
	bool rev = argc > 5 && argv[5][0] == L'1';
	HBITMAP out = MacComposeBackground(wall, W, H, &pill, 1, rev, Log);
	wprintf(L"tempo: %lu ms, resultado: %s\n", GetTickCount() - t, out ? L"ok" : L"falhou");
	if (out)
	{
		Gdiplus::Bitmap r(out, nullptr);
		CLSID png;
		PngClsid(&png);
		r.Save(argv[2], &png, nullptr);
	}
	Gdiplus::GdiplusShutdown(tok);
	return out ? 0 : 2;
}
