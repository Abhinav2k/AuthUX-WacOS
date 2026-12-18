#pragma once
// Fontes Apple SF Pro para Session 0 (carregadas via IDWriteFactory3/5 sem depender do registro de usuário)
// e matemática óptica compartilhada do Liquid Glass (lente convexa de Snell, dispersão cromática, brilho especular).
#include <windows.h>
#include <d2d1_1.h>
#include <dwrite_3.h>
#include <math.h>
#include <stdlib.h>

static inline float MacGMin(float a, float b) { return a < b ? a : b; }
static inline float MacGMax(float a, float b) { return a > b ? a : b; }
static inline int MacGClampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float MacGClamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline float MacGlassIncl(float t)
{
	float x = MacGMax(t, 1e-4f);
	float u = 1.0f - x;
	float u3 = u * u * u;
	float base = MacGMax(1.0f - u3 * u, 1e-6f);
	return (u3 / powf(base, 0.75f)) * 2.5f;
}

static inline float MacGlassSnell(float t)
{
	float th = atanf(MacGlassIncl(t));
	float tr = asinf(sinf(th) / 1.5f);
	return tanf(th - tr);
}

static void MacAddFontPattern(IDWriteFactory3* dw3, IDWriteFontSetBuilder1* b1, const wchar_t* pattern, int* added)
{
	if (!dw3 || !b1 || !pattern)
		return;
	wchar_t dir[MAX_PATH] = {};
	const wchar_t* slash = wcsrchr(pattern, L'\\');
	if (!slash)
		return;
	size_t dlen = (size_t)(slash - pattern + 1);
	if (dlen >= MAX_PATH)
		return;
	wcsncpy_s(dir, pattern, dlen);

	WIN32_FIND_DATAW fd = {};
	HANDLE h = FindFirstFileW(pattern, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		wchar_t full[MAX_PATH] = {};
		swprintf_s(full, L"%s%s", dir, fd.cFileName);
		IDWriteFontFile* ff = nullptr;
		if (SUCCEEDED(dw3->CreateFontFileReference(full, nullptr, &ff)) && ff)
		{
			if (SUCCEEDED(b1->AddFontFile(ff)))
				++(*added);
			ff->Release();
		}
	} while (FindNextFileW(h, &fd));
	FindClose(h);
}

// Coleção DirectWrite contendo SF Pro Display e SF Pro Text mesmo quando instaladas só no perfil do usuário
static IDWriteFontCollection* MacSfFontCollection(IDWriteFactory* dw)
{
	static IDWriteFontCollection1* s_col = nullptr;
	static bool s_init = false;
	static CRITICAL_SECTION s_cs;
	static BOOL s_csInit = []() { InitializeCriticalSection(&s_cs); return TRUE; }();
	(void)s_csInit;

	if (s_init)
		return s_col;
	EnterCriticalSection(&s_cs);
	if (!s_init && dw)
	{
		s_init = true;
		bool sysHas = false;
		IDWriteFontCollection* sys = nullptr;
		if (SUCCEEDED(dw->GetSystemFontCollection(&sys)) && sys)
		{
			UINT32 idx = 0;
			BOOL ex = FALSE;
			if (SUCCEEDED(sys->FindFamilyName(L"SF Pro Display", &idx, &ex)) && ex)
				sysHas = true;
			sys->Release();
		}
		if (!sysHas)
		{
			IDWriteFactory3* dw3 = nullptr;
			if (SUCCEEDED(dw->QueryInterface(__uuidof(IDWriteFactory3), (void**)&dw3)) && dw3)
			{
				IDWriteFontSetBuilder* b0 = nullptr;
				IDWriteFontSetBuilder1* b1 = nullptr;
				if (SUCCEEDED(dw3->CreateFontSetBuilder(&b0)) && b0
					&& SUCCEEDED(b0->QueryInterface(__uuidof(IDWriteFontSetBuilder1), (void**)&b1)) && b1)
				{
					int added = 0;
					MacAddFontPattern(dw3, b1, L"C:\\Windows\\Web\\Screen\\macOS\\Fonts\\SF-Pro-Display-*.otf", &added);
					MacAddFontPattern(dw3, b1, L"C:\\Windows\\Web\\Screen\\macOS\\Fonts\\SF-Pro-Text-*.otf", &added);
					MacAddFontPattern(dw3, b1, L"C:\\Windows\\Web\\Screen\\macOS\\Fonts\\Inter*.ttf", &added);

					WIN32_FIND_DATAW ufd = {};
					HANDLE uh = FindFirstFileW(L"C:\\Users\\*", &ufd);
					if (uh != INVALID_HANDLE_VALUE)
					{
						do
						{
							if (!(ufd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
								continue;
							if (ufd.cFileName[0] == L'.')
								continue;
							wchar_t p1[MAX_PATH] = {}, p2[MAX_PATH] = {}, p3[MAX_PATH] = {};
							swprintf_s(p1, L"C:\\Users\\%s\\AppData\\Local\\Microsoft\\Windows\\Fonts\\SF-Pro-Display-*.otf", ufd.cFileName);
							swprintf_s(p2, L"C:\\Users\\%s\\AppData\\Local\\Microsoft\\Windows\\Fonts\\SF-Pro-Text-*.otf", ufd.cFileName);
							swprintf_s(p3, L"C:\\Users\\%s\\AppData\\Local\\Microsoft\\Windows\\Fonts\\Inter*.ttf", ufd.cFileName);
							int before = added;
							MacAddFontPattern(dw3, b1, p1, &added);
							MacAddFontPattern(dw3, b1, p2, &added);
							MacAddFontPattern(dw3, b1, p3, &added);
							if (added > before)
								break;
						} while (FindNextFileW(uh, &ufd));
						FindClose(uh);
					}

					if (added > 0)
					{
						IDWriteFontSet* fs = nullptr;
						if (SUCCEEDED(b1->CreateFontSet(&fs)) && fs)
						{
							dw3->CreateFontCollectionFromFontSet(fs, &s_col);
							fs->Release();
						}
					}
				}
				if (b1) b1->Release();
				if (b0) b0->Release();
				dw3->Release();
			}
		}
	}
	LeaveCriticalSection(&s_cs);
	return s_col;
}

static inline HRESULT MacCreateTextFormatSF(
	IDWriteFactory* dw,
	const wchar_t* preferredFamily,
	DWRITE_FONT_WEIGHT weight,
	float size,
	const wchar_t* locale,
	IDWriteTextFormat** outTf)
{
	if (!dw || !outTf)
		return E_INVALIDARG;
	*outTf = nullptr;
	if (preferredFamily && wcsncmp(preferredFamily, L"SF Pro", 6) == 0)
	{
		if (IDWriteFontCollection* col = MacSfFontCollection(dw))
		{
			UINT32 idx = 0;
			BOOL ex = FALSE;
			if (SUCCEEDED(col->FindFamilyName(preferredFamily, &idx, &ex)) && ex)
			{
				if (SUCCEEDED(dw->CreateTextFormat(preferredFamily, col, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, locale, outTf)))
					return S_OK;
			}
		}
	}
	return dw->CreateTextFormat(preferredFamily ? preferredFamily : L"Segoe UI", nullptr, weight,
		DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, locale, outTf);
}

static inline HRESULT MacCreateTextFormatVar(
	IDWriteFactory* dw,
	const wchar_t* family,
	float weightVal,
	float opszVal,
	float size,
	const wchar_t* locale,
	IDWriteTextFormat** outTf)
{
	if (!dw || !outTf)
		return E_INVALIDARG;
	*outTf = nullptr;
	DWRITE_FONT_WEIGHT wt = (weightVal >= 650.0f) ? DWRITE_FONT_WEIGHT_BOLD :
		(weightVal >= 550.0f ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR);

	IDWriteFontCollection* customCol = MacSfFontCollection(dw);
	const wchar_t* fams[4] = { family ? family : L"Inter", L"Inter", L"Segoe UI Variable Display", L"Segoe UI" };
	for (int fi = 0; fi < 4; ++fi)
	{
		IDWriteFontCollection* useCol = nullptr;
		BOOL exists = FALSE;
		UINT32 idx = 0;
		if (customCol && SUCCEEDED(customCol->FindFamilyName(fams[fi], &idx, &exists)) && exists)
			useCol = customCol;
		else
		{
			IDWriteFontCollection* sys = nullptr;
			if (SUCCEEDED(dw->GetSystemFontCollection(&sys)) && sys)
			{
				if (SUCCEEDED(sys->FindFamilyName(fams[fi], &idx, &exists)) && exists)
					useCol = nullptr; // system collection
				sys->Release();
			}
		}
		if (!exists && fi < 3)
			continue;

		IDWriteFactory6* dw6 = nullptr;
		if (SUCCEEDED(dw->QueryInterface(__uuidof(IDWriteFactory6), (void**)&dw6)) && dw6)
		{
			DWRITE_FONT_AXIS_VALUE axes[2] = {
				{ DWRITE_FONT_AXIS_TAG_WEIGHT, weightVal },
				{ DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, opszVal },
			};
			IDWriteTextFormat3* tf3 = nullptr;
			HRESULT hr = dw6->CreateTextFormat(fams[fi], useCol, axes, 2, size, locale, &tf3);
			dw6->Release();
			if (SUCCEEDED(hr) && tf3)
			{
				hr = tf3->QueryInterface(IID_PPV_ARGS(outTf));
				tf3->Release();
				if (SUCCEEDED(hr) && *outTf)
					return S_OK;
			}
		}

		IDWriteTextFormat* tf = nullptr;
		if (SUCCEEDED(dw->CreateTextFormat(fams[fi], useCol, wt, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, locale, &tf)) && tf)
		{
			IDWriteTextFormat3* tf3 = nullptr;
			if (SUCCEEDED(tf->QueryInterface(__uuidof(IDWriteTextFormat3), (void**)&tf3)) && tf3)
			{
				DWRITE_FONT_AXIS_VALUE axes[2] = {
					{ DWRITE_FONT_AXIS_TAG_WEIGHT, weightVal },
					{ DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, opszVal },
				};
				tf3->SetFontAxisValues(axes, 2);
				tf3->Release();
			}
			*outTf = tf;
			return S_OK;
		}
	}
	return dw->CreateTextFormat(L"Segoe UI", nullptr, wt, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, locale, outTf);
}

// Liquid Glass real de retângulo arredondado em resolução nativa (F=1, blur mínimo ~1.0d, lente de Snell + dispersão RGB + aro especular)
static BYTE* MacRenderRoundedLiquidGlass(
	const BYTE* bgBits, int bw, int bh, int bgStride, bool bottomUp,
	RECT rc, float rad, float d, float hazeDark,
	int* outW, int* outH)
{
	*outW = 0;
	*outH = 0;
	if (!bgBits || bw <= 0 || bh <= 0)
		return nullptr;
	int w = rc.right - rc.left, h = rc.bottom - rc.top;
	if (w <= 0 || h <= 0)
		return nullptr;

	// nitidez máxima (F=1, sigma ~1.0d) com refração convexa intensa nas bordas Liquid Glass
	const float sigma = 1.05f * d;
	const float bezel = MacGMin(24.0f * d, MacGMin((float)w, (float)h) * 0.30f);
	const float dmax = 36.0f * d;
	const float kk = 0.115f;
	const float lupa = 0.032f;
	const float lupaTeto = 0.085f * MacGMin((float)w, (float)h);
	const int M = (int)ceilf(3.0f * sigma + dmax * (1.0f + kk) + lupaTeto + 4.0f);
	int rw = w + 2 * M, rh = h + 2 * M;
	size_t nPix = (size_t)rw * rh;
	float* blurH = (float*)malloc(sizeof(float) * nPix * 3);
	float* blurV = (float*)malloc(sizeof(float) * nPix * 3);
	BYTE* out = (BYTE*)malloc((size_t)w * h * 4);
	if (!blurH || !blurV || !out)
	{
		free(blurH); free(blurV); free(out);
		return nullptr;
	}

	const int kr = MacGClampI((int)ceilf(2.4f * sigma), 1, 5);
	float kw[11] = {};
	float ksum = 0.0f;
	for (int i = -kr; i <= kr; ++i)
	{
		float wt = expf(-(i * i) / (2.0f * sigma * sigma));
		kw[i + kr] = wt;
		ksum += wt;
	}
	for (int i = -kr; i <= kr; ++i) kw[i + kr] /= ksum;

	// passada horizontal direto do framebuffer do papel (F=1, zero perda por subamostragem)
	for (int sy = 0; sy < rh; ++sy)
	{
		int py = MacGClampI(rc.top - M + sy, 0, bh - 1);
		const BYTE* row = bgBits + (size_t)(bottomUp ? (bh - 1 - py) : py) * bgStride;
		float* dp = &blurH[(size_t)sy * rw * 3];
		for (int sx = 0; sx < rw; ++sx)
		{
			float c0 = 0, c1 = 0, c2 = 0;
			int cx0 = rc.left - M + sx;
			for (int i = -kr; i <= kr; ++i)
			{
				int px = MacGClampI(cx0 + i, 0, bw - 1);
				const BYTE* p = row + (size_t)px * 4;
				float w0 = kw[i + kr];
				c0 += p[0] * w0; c1 += p[1] * w0; c2 += p[2] * w0;
			}
			dp[sx * 3 + 0] = c0 * (1.0f / 255.0f);
			dp[sx * 3 + 1] = c1 * (1.0f / 255.0f);
			dp[sx * 3 + 2] = c2 * (1.0f / 255.0f);
		}
	}
	for (int sy = 0; sy < rh; ++sy)
	{
		float* dp = &blurV[(size_t)sy * rw * 3];
		for (int sx = 0; sx < rw; ++sx)
		{
			float c0 = 0, c1 = 0, c2 = 0;
			for (int j = -kr; j <= kr; ++j)
			{
				int yy = MacGClampI(sy + j, 0, rh - 1);
				const float* sp = &blurH[((size_t)yy * rw + sx) * 3];
				float w0 = kw[j + kr];
				c0 += sp[0] * w0; c1 += sp[1] * w0; c2 += sp[2] * w0;
			}
			dp[sx * 3 + 0] = c0;
			dp[sx * 3 + 1] = c1;
			dp[sx * 3 + 2] = c2;
		}
	}

	auto sampleBGR = [&](float qx, float qy, int ch) -> float {
		float fx = qx + M - 0.5f;
		float fy = qy + M - 0.5f;
		int x0 = MacGClampI((int)floorf(fx), 0, rw - 1), y0 = MacGClampI((int)floorf(fy), 0, rh - 1);
		int x1 = MacGClampI(x0 + 1, 0, rw - 1), y1 = MacGClampI(y0 + 1, 0, rh - 1);
		float tx = MacGClamp(fx - x0, 0.0f, 1.0f), ty = MacGClamp(fy - y0, 0.0f, 1.0f);
		float a = blurV[((size_t)y0 * rw + x0) * 3 + ch] * (1.0f - tx) + blurV[((size_t)y0 * rw + x1) * 3 + ch] * tx;
		float b = blurV[((size_t)y1 * rw + x0) * 3 + ch] * (1.0f - tx) + blurV[((size_t)y1 * rw + x1) * 3 + ch] * tx;
		return a * (1.0f - ty) + b * ty;
	};

	const float snMax = MacGMax(MacGlassSnell(0.0f), 0.1f);
	const float hsX = w * 0.5f, hsY = h * 0.5f;
	const float r = MacGMin(rad, MacGMin(hsX, hsY));
	const float lx = -0.70710678f, ly = -0.70710678f;
	const float faixa = 5.2f * d;

	for (int y = 0; y < h; ++y)
	{
		float py = y + 0.5f;
		float cpy = py - hsY;
		for (int x = 0; x < w; ++x)
		{
			float px = x + 0.5f;
			float cpx = px - hsX;
			float qx = fabsf(cpx) - (hsX - r);
			float qy = fabsf(cpy) - (hsY - r);
			float sdRect, nx, ny;
			if (qx > 0.0f && qy > 0.0f)
			{
				float l = sqrtf(qx * qx + qy * qy);
				sdRect = l - r;
				float invL = 1.0f / MacGMax(l, 1e-4f);
				nx = qx * invL; ny = qy * invL;
			}
			else if (qx > qy)
			{
				sdRect = qx - r;
				nx = 1.0f; ny = 0.0f;
			}
			else
			{
				sdRect = qy - r;
				nx = 0.0f; ny = 1.0f;
			}
			nx *= (cpx < 0.0f ? -1.0f : 1.0f);
			ny *= (cpy < 0.0f ? -1.0f : 1.0f);

			float cov = MacGClamp(0.5f - sdRect, 0.0f, 1.0f);
			BYTE* o = out + ((size_t)y * w + x) * 4;
			if (cov <= 0.001f)
			{
				o[0] = o[1] = o[2] = o[3] = 0;
				continue;
			}

			float dd = MacGMax(-sdRect, 0.0f);
			float t = MacGClamp(dd / MacGMax(bezel, 1e-3f), 0.0f, 1.0f);
			float mag = dmax * MacGlassSnell(t) / snMax;
			float magX = MacGClamp(-cpx * lupa, -lupaTeto, lupaTeto);
			float magY = MacGClamp(-cpy * lupa, -lupaTeto, lupaTeto);
			float dx = -nx * mag + magX;
			float dy = -ny * mag + magY;

			float rCol = sampleBGR(px + dx * (1.0f + kk), py + dy * (1.0f + kk), 2);
			float gCol = sampleBGR(px + dx, py + dy, 1);
			float bCol = sampleBGR(px + dx * (1.0f - kk), py + dy * (1.0f - kk), 0);

			// vibrância alta + leve vidro fumê cristalino para contraste branco sem virar vidro fosco cinza
			float lum = 0.2126f * rCol + 0.7152f * gCol + 0.0722f * bCol;
			const float sat = 1.46f;
			rCol = MacGClamp(lum + (rCol - lum) * sat, 0.0f, 1.0f);
			gCol = MacGClamp(lum + (gCol - lum) * sat, 0.0f, 1.0f);
			bCol = MacGClamp(lum + (bCol - lum) * sat, 0.0f, 1.0f);
			float l2 = MacGMax(0.2126f * rCol + 0.7152f * gCol + 0.0722f * bCol, 1e-3f);
			float targetL = 0.03f + (0.68f - 0.03f) * l2;
			float dl = (targetL - l2) * 0.34f;
			rCol = MacGClamp(rCol + dl, 0.0f, 1.0f) * (1.0f - hazeDark) + 0.04f * hazeDark;
			gCol = MacGClamp(gCol + dl, 0.0f, 1.0f) * (1.0f - hazeDark) + 0.05f * hazeDark;
			bCol = MacGClamp(bCol + dl, 0.0f, 1.0f) * (1.0f - hazeDark) + 0.09f * hazeDark;

			// fio de luz especular cristalino da borda Apple Liquid Glass (halo curvo de lente + linha viva na borda)
			float an = nx * lx + ny * ly;
			float p1 = MacGMax(an, 0.0f);
			float p2 = MacGMax(-an, 0.0f);
			float luz = 0.26f + 0.90f * (p1 * p1) + 0.74f * (p2 * p2);
			float fio = expf(-dd / (0.95f * d));
			float dentro = dd < faixa ? (1.0f - dd / faixa) : 0.0f;
			float al = MacGClamp((0.92f * fio + 0.28f * dentro * dentro) * luz * 0.90f, 0.0f, 1.0f);
			rCol = rCol + (1.0f - rCol) * al;
			gCol = gCol + (1.0f - gCol) * al;
			bCol = bCol + (1.0f - bCol) * al;

			o[0] = (BYTE)MacGMin(255.0f, bCol * cov * 255.0f + 0.5f);
			o[1] = (BYTE)MacGMin(255.0f, gCol * cov * 255.0f + 0.5f);
			o[2] = (BYTE)MacGMin(255.0f, rCol * cov * 255.0f + 0.5f);
			o[3] = (BYTE)MacGMin(255.0f, cov * 255.0f + 0.5f);
		}
	}

	free(blurH); free(blurV);
	*outW = w;
	*outH = h;
	return out;
}
