#pragma once
// estilo Mac: os ícones (SF Symbols) vêm da fonte SF Pro Text, que o AuthUX não traz (é da Apple). O LogonUI roda
// como SISTEMA e só enxerga as fontes instaladas para todos (C:\Windows\Fonts); sem ela os ícones saíam como
// quadrados vazios (issues #7 e #18 do WacOS). Então: se a SF Pro Text (ou a SF Pro) do sistema tem o símbolo, usa;
// senão, o ícone parecido da Segoe Fluent Icons, que vem no Windows 11.
#include <windows.h>
#include <dwrite.h>

struct MacSimb { const wchar_t* texto; const wchar_t* familia; };

// a família SF com o símbolo (código do plano 16 em UTF-16), ou nullptr
inline const wchar_t* MacFamiliaSF(IDWriteFactory* dw, const wchar_t* sf)
{
	if (!dw || !sf || !sf[0] || !sf[1])
		return nullptr;
	UINT32 cp = 0x10000 + (((UINT32)sf[0] - 0xD800) << 10) + ((UINT32)sf[1] - 0xDC00);
	IDWriteFontCollection* col = nullptr;
	if (FAILED(dw->GetSystemFontCollection(&col, FALSE)) || !col)
		return nullptr;
	const wchar_t* achou = nullptr;
	for (const wchar_t* fam : { L"SF Pro Text", L"SF Pro" })
	{
		UINT32 i = 0;
		BOOL existe = FALSE;
		if (FAILED(col->FindFamilyName(fam, &i, &existe)) || !existe)
			continue;
		IDWriteFontFamily* ff = nullptr;
		IDWriteFont* f = nullptr;
		BOOL tem = FALSE;
		if (SUCCEEDED(col->GetFontFamily(i, &ff)) && ff &&
			SUCCEEDED(ff->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &f)) && f)
			f->HasCharacter(cp, &tem);
		if (f) f->Release();
		if (ff) ff->Release();
		if (tem)
		{
			achou = fam;
			break;
		}
	}
	col->Release();
	return achou;
}

inline MacSimb MacSimbolo(IDWriteFactory* dw, const wchar_t* sf)
{
	// SF Symbols -> Segoe Fluent Icons
	static const struct { const wchar_t* sf; const wchar_t* fluent; } mapa[] = {
		{ L"\xDBC0\xDC7C", L"\xE72A" },  // arrow.right.circle -> Forward
		{ L"\xDBC0\xDE6B", L"\xE716" },  // person.2 -> People
		{ L"\xDBC0\xDE6A", L"\xE77B" },  // person.fill -> Contact
		{ L"\xDBC0\xDDF3", L"\xE765" },  // keyboard -> KeyboardClassic
		{ L"\xDBC0\xDDFF", L"\xE7BA" },  // exclamationmark.triangle.fill -> Warning
		{ L"\xDBC0\xDFA1", L"\xE72E" },  // lock.fill -> Lock
		{ L"\xDBC0\xDE6C", L"\xE748" },  // person.2.fill -> SwitchUser
		{ L"\xDBC3\xDEF5", L"\xF3B1" },  // rectangle.portrait.and.arrow.right -> SignOut
		{ L"\xDBC1\xDFD6", L"\xE8D7" },  // key.fill -> Permissions
		{ L"\xDBC1\xDC8A", L"\xE711" },  // xmark.octagon.fill -> Cancel
	};
	// a resposta não muda enquanto o LogonUI está aberto: guarda por símbolo
	static const wchar_t* cache[ARRAYSIZE(mapa)] = {};
	static bool feito[ARRAYSIZE(mapa)] = {};
	for (size_t i = 0; i < ARRAYSIZE(mapa); ++i)
	{
		if (wcscmp(sf, mapa[i].sf) != 0)
			continue;
		if (!feito[i])
		{
			cache[i] = MacFamiliaSF(dw, sf);
			feito[i] = true;
		}
		if (cache[i])
			return { sf, cache[i] };
		return { mapa[i].fluent, L"Segoe Fluent Icons" };
	}
	const wchar_t* fam = MacFamiliaSF(dw, sf);  // símbolo fora do mapa
	return { sf, fam ? fam : L"SF Pro Text" };
}
