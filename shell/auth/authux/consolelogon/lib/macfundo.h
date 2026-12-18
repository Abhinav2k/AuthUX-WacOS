#pragma once
// estilo Mac: fundo da tela de logon desenhado com Direct2D (papel nítido, data, relógio de vidro, fonte de entrada,
// pílulas dos campos de senha). Só depende do Windows: usado pelo AuthUX (logonframe.cpp) e pelo teste mac\teste_fundo.cpp.
#include <windows.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <dwrite_3.h>
#include <wincodec.h>
#include <stdio.h>
#include <wchar.h>
#include "macidioma.h"
#include "macsimbolo.h"
#include "macglass.h"
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "dxguid.lib")

#ifndef MAC_SAFERELEASE
#define MAC_SAFERELEASE
template <class T> static void SafeRelease(T** p)
{
	if (*p)
	{
		(*p)->Release();
		*p = nullptr;
	}
}
#endif

// ---- estilo Mac (o mesmo da tela de bloqueio do SequoiaShell, modo Tahoe, medidas em 1080p):
// papel de parede nítido com 4% de escuro; data "Wed Nov 11" em SF Pro Display Semibold 25 (base y = 122);
// relógio em SF Pro Display Regular 124 (base y = 238) de vidro: o papel desfocado e clareado através dos
// algarismos, um véu branco, um fio de luz na borda e uma sombra suave; no canto de cima, a fonte de entrada.
// Tudo é desenhado com Direct2D numa imagem só, que vira o fundo; o relógio refaz a imagem a cada minuto.


static void MacDateTime(wchar_t* dateText, size_t dateLen, wchar_t* timeText, size_t timeLen)
{
	SYSTEMTIME st;
	GetLocalTime(&st);
	// curta, como no macOS 27 ("Thu Sep 10", captura do 512 Pixels): "ter. 1 de dez." / "Tue Dec 1" / "12月1日 火",
	// no idioma de exibição (o mesmo dos outros textos da tela, macidioma.h)
	const wchar_t* loc = MacIdiomaLocale();
	MacLingua lg = MacIdioma();
	if (lg == ML_pt)
		GetDateFormatEx(loc, 0, &st, L"dddd, d 'de' MMMM", dateText, (int)dateLen, nullptr);
	else
	{
		const wchar_t* fmt = L"dddd, d MMMM";
		if (lg == ML_en) fmt = L"dddd, MMMM d";
		else if (lg == ML_de) fmt = L"dddd, d. MMMM";
		else if (lg == ML_ja || lg == ML_zh) fmt = L"M月d日 dddd";
		else if (lg == ML_ko) fmt = L"M월 d일 dddd";
		GetDateFormatEx(loc, 0, &st, fmt, dateText, (int)dateLen, nullptr);
	}
	swprintf_s(timeText, timeLen, L"%d:%02d", st.wHour, st.wMinute);
}

static const wchar_t* MacInputName()
{
	switch (PRIMARYLANGID(LOWORD((UINT_PTR)GetKeyboardLayout(0))))
	{
	case LANG_PORTUGUESE: return L"Brasileiro";
	case LANG_SPANISH: return L"Español";
	default: return L"ABC";
	}
}

static IDWriteTextLayout* MacLayout(IDWriteFactory* dw, const wchar_t* s, const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight, float boxW)
{
	IDWriteTextFormat* tf = nullptr;
	if (FAILED(MacCreateTextFormatSF(dw, family, weight, size, MacIdiomaLocale(), &tf)))
		return nullptr;
	tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
	tf->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
	IDWriteTextLayout* l = nullptr;
	dw->CreateTextLayout(s, (UINT32)wcslen(s), tf, boxW, 4000, &l);
	tf->Release();
	return l;
}

static IDWriteTextLayout* MacLayoutInter(
	IDWriteFactory* dw, const wchar_t* s, float weightVal, float opszVal, float size,
	float letterSpacingEm, bool caseFeature, float boxW)
{
	IDWriteTextFormat* tf = nullptr;
	if (FAILED(MacCreateTextFormatVar(dw, L"Inter", weightVal, opszVal, size, MacIdiomaLocale(), &tf)))
		return nullptr;
	tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
	tf->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
	IDWriteTextLayout* l = nullptr;
	UINT32 len = (UINT32)wcslen(s);
	dw->CreateTextLayout(s, len, tf, boxW, 4000, &l);
	tf->Release();
	if (l && len > 0)
	{
		if (fabsf(letterSpacingEm) > 1e-5f)
		{
			IDWriteTextLayout1* l1 = nullptr;
			if (SUCCEEDED(l->QueryInterface(__uuidof(IDWriteTextLayout1), (void**)&l1)) && l1)
			{
				float sp = letterSpacingEm * size;
				l1->SetCharacterSpacing(sp * 0.5f, sp * 0.5f, 0.f, { 0, len });
				l1->Release();
			}
		}
		if (caseFeature)
		{
			IDWriteTypography* typ = nullptr;
			if (SUCCEEDED(dw->CreateTypography(&typ)) && typ)
			{
				DWRITE_FONT_FEATURE feat = {};
				feat.nameTag = (DWRITE_FONT_FEATURE_TAG)((UINT32)'c' | ((UINT32)'a' << 8) | ((UINT32)'s' << 16) | ((UINT32)'e' << 24));
				feat.parameter = 1;
				typ->AddFontFeature(feat);
				l->SetTypography(typ, { 0, len });
				typ->Release();
			}
		}
	}
	return l;
}

static bool MacMeasureInkBoundsY(IWICImagingFactory* wic, ID2D1Factory1* factory, IDWriteTextLayout* l, float* outTop, float* outBot)
{
	*outTop = *outBot = 0.f;
	if (!wic || !factory || !l)
		return false;
	DWRITE_TEXT_METRICS tm{};
	DWRITE_OVERHANG_METRICS om{};
	l->GetMetrics(&tm);
	l->GetOverhangMetrics(&om);
	float maxW = l->GetMaxWidth();
	int mw = MacGClampI((int)ceilf(MacGMax(tm.width, 64.f)) + 32, 64, 1400);
	int mh = MacGClampI((int)ceilf(tm.height + om.bottom + 16.f) + 16, 32, 480);
	IWICBitmap* bmp = nullptr;
	ID2D1RenderTarget* rt = nullptr;
	ID2D1SolidColorBrush* br = nullptr;
	if (FAILED(wic->CreateBitmap(mw, mh, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp)))
		return false;
	bool ok = false;
	if (SUCCEEDED(factory->CreateWicBitmapRenderTarget(bmp, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
		D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &rt)))
	{
		rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
		rt->BeginDraw();
		rt->Clear(D2D1::ColorF(0, 0, 0, 0));
		if (SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &br)))
		{
			rt->DrawTextLayout({ mw * 0.5f - maxW * 0.5f, 0.f }, l, br);
			br->Release();
		}
		ok = SUCCEEDED(rt->EndDraw());
		rt->Release();
	}
	bool found = false;
	if (ok)
	{
		IWICBitmapLock* lk = nullptr;
		if (SUCCEEDED(bmp->Lock(nullptr, WICBitmapLockRead, &lk)))
		{
			UINT sz = 0, st = 0; BYTE* ptr = nullptr;
			lk->GetStride(&st);
			lk->GetDataPointer(&sz, &ptr);
			int firstY = mh, lastY = -1;
			for (int y = 0; y < mh && ptr; ++y)
			{
				const BYTE* row = ptr + (size_t)y * st;
				for (int x = 0; x < mw; ++x)
				{
					if (row[x * 4 + 3] >= 24)
					{
						if (y < firstY) firstY = y;
						if (y > lastY) lastY = y;
						break;
					}
				}
			}
			lk->Release();
			if (lastY >= firstY)
			{
				*outTop = (float)firstY;
				*outBot = (float)(lastY + 1);
				found = true;
			}
		}
	}
	bmp->Release();
	return found;
}

// desenha centrado em cx com a primeira linha de base em `base`
static void MacDrawAt(ID2D1DeviceContext* dc, IDWriteTextLayout* l, float cx, float base, ID2D1Brush* br)
{
	DWRITE_LINE_METRICS lm[4];
	UINT32 n = 0;
	l->GetLineMetrics(lm, 4, &n);
	float b = n ? lm[0].baseline : 0;
	dc->DrawTextLayout({ cx - l->GetMaxWidth() / 2, base - b }, l, br);
}

// desenha centrado em (cx, cy) pela tinta (o desenho das letras), não pela caixa da linha
static void MacDrawInkCentered(ID2D1DeviceContext* dc, IDWriteTextLayout* l, float cx, float cy, ID2D1Brush* br)
{
	DWRITE_OVERHANG_METRICS om{};
	DWRITE_TEXT_METRICS tm{};
	l->GetOverhangMetrics(&om);
	l->GetMetrics(&tm);
	float inkTop = -om.top, inkBottom = tm.layoutHeight + om.bottom;
	dc->DrawTextLayout({ cx - l->GetMaxWidth() / 2, cy - (inkTop + inkBottom) / 2 }, l, br);
}

struct MacGP { short dx, dy; };

static inline int MacGPD2(MacGP p) { return (int)p.dx * p.dx + (int)p.dy * p.dy; }

static void MacRun8SSEDT(MacGP* g, int w, int h)
{
	auto chk = [&](int x, int y, MacGP& cur, int ox, int oy) {
		int sx = x + ox, sy = y + oy;
		if (sx < 0 || sx >= w || sy < 0 || sy >= h) return;
		MacGP cand = g[(size_t)sy * w + sx];
		cand.dx = (short)(cand.dx + ox);
		cand.dy = (short)(cand.dy + oy);
		if (MacGPD2(cand) < MacGPD2(cur)) cur = cand;
	};
	for (int y = 0; y < h; ++y)
	{
		for (int x = 0; x < w; ++x)
		{
			MacGP p = g[(size_t)y * w + x];
			chk(x, y, p, -1, 0); chk(x, y, p, 0, -1); chk(x, y, p, -1, -1); chk(x, y, p, 1, -1);
			g[(size_t)y * w + x] = p;
		}
		for (int x = w - 1; x >= 0; --x)
		{
			MacGP p = g[(size_t)y * w + x];
			chk(x, y, p, 1, 0);
			g[(size_t)y * w + x] = p;
		}
	}
	for (int y = h - 1; y >= 0; --y)
	{
		for (int x = w - 1; x >= 0; --x)
		{
			MacGP p = g[(size_t)y * w + x];
			chk(x, y, p, 1, 0); chk(x, y, p, 0, 1); chk(x, y, p, -1, 1); chk(x, y, p, 1, 1);
			g[(size_t)y * w + x] = p;
		}
		for (int x = 0; x < w; ++x)
		{
			MacGP p = g[(size_t)y * w + x];
			chk(x, y, p, -1, 0);
			g[(size_t)y * w + x] = p;
		}
	}
}

// Gera o buffer pré-multiplicado de Liquid Glass cristalino supersampled (2x) para o relógio
static BYTE* MacBuildOpticalTextGlass(
	IWICImagingFactory* wic, ID2D1Factory1* factory,
	IWICBitmap* bgTarget, int W, int H, IDWriteTextLayout* l, float cx, float base, float sc,
	float stretchX, float stretchY, bool isDate, int* outX, int* outY, int* outW, int* outH)
{
	*outX = *outY = *outW = *outH = 0;
	if (!wic || !factory || !bgTarget || !l)
		return nullptr;

	DWRITE_LINE_METRICS lm[4] = {};
	UINT32 nl = 0;
	l->GetLineMetrics(lm, 4, &nl);
	DWRITE_TEXT_METRICS tm{};
	l->GetMetrics(&tm);
	DWRITE_OVERHANG_METRICS om{};
	l->GetOverhangMetrics(&om);

	float xOrg = cx - l->GetMaxWidth() * 0.5f;
	float yOrg = base - (nl ? lm[0].baseline : 0.f);
	float uInkL = xOrg + MacGMin(tm.left, -om.left);
	float uInkR = xOrg + MacGMax(tm.left + tm.width, l->GetMaxWidth() + om.right);
	float uInkT = yOrg + MacGMin(tm.top, -om.top);
	float uInkB = yOrg + MacGMax(tm.top + tm.height, tm.layoutHeight + om.bottom);
	float inkL = cx + (uInkL - cx) * stretchX;
	float inkR = cx + (uInkR - cx) * stretchX;
	float inkT = base + (uInkT - base) * stretchY;
	float inkB = base + (uInkB - base) * stretchY;
	if (inkR <= inkL || inkB <= inkT)
		return nullptr;

	int pad = (int)ceilf((isDate ? 10.0f : 22.0f) * sc);
	int boxX = MacGClampI((int)floorf(inkL) - pad, 0, W);
	int boxY = MacGClampI((int)floorf(inkT) - pad, 0, H);
	int boxR = MacGClampI((int)ceilf(inkR) + pad, boxX + 1, W);
	int boxB = MacGClampI((int)ceilf(inkB) + pad, boxY + 1, H);
	int bw = boxR - boxX, bh = boxB - boxY;
	if (bw < 8 || bh < 8 || bw > W || bh > H)
		return nullptr;

	const int SS = 2;
	int mw = bw * SS, mh = bh * SS;
	IWICBitmap* maskWic = nullptr;
	ID2D1RenderTarget* mrt = nullptr;
	ID2D1SolidColorBrush* mbr = nullptr;
	if (FAILED(wic->CreateBitmap(mw, mh, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &maskWic)))
		return nullptr;
	bool drewMask = false;
	if (SUCCEEDED(factory->CreateWicBitmapRenderTarget(maskWic, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
		D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &mrt)))
	{
		mrt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
		mrt->BeginDraw();
		mrt->Clear(D2D1::ColorF(0, 0, 0, 0));
		if (SUCCEEDED(mrt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &mbr)))
		{
			D2D1::Matrix3x2F xf = D2D1::Matrix3x2F::Scale(stretchX, stretchY, { cx - boxX, base - boxY })
				* D2D1::Matrix3x2F::Scale((float)SS, (float)SS);
			mrt->SetTransform(xf);
			mrt->DrawTextLayout({ xOrg - boxX, yOrg - boxY }, l, mbr);
			mrt->SetTransform(D2D1::Matrix3x2F::Identity());
			mbr->Release();
		}
		drewMask = SUCCEEDED(mrt->EndDraw());
		mrt->Release();
	}
	if (!drewMask) { maskWic->Release(); return nullptr; }

	IWICBitmapLock* mLock = nullptr;
	IWICBitmapLock* bLock = nullptr;
	if (FAILED(maskWic->Lock(nullptr, WICBitmapLockRead, &mLock)))
	{
		maskWic->Release();
		return nullptr;
	}
	if (FAILED(bgTarget->Lock(nullptr, WICBitmapLockRead, &bLock)))
	{
		mLock->Release();
		maskWic->Release();
		return nullptr;
	}

	UINT mBufSz = 0, mStride = 0, bBufSz = 0, bStride = 0;
	BYTE* mPtr = nullptr;
	BYTE* bPtr = nullptr;
	mLock->GetStride(&mStride);
	mLock->GetDataPointer(&mBufSz, &mPtr);
	bLock->GetStride(&bStride);
	bLock->GetDataPointer(&bBufSz, &bPtr);

	size_t nMask = (size_t)mw * mh;
	size_t nPix = (size_t)bw * bh;
	MacGP* gIn = (MacGP*)malloc(sizeof(MacGP) * nMask);
	MacGP* gOut = (MacGP*)malloc(sizeof(MacGP) * nMask);
	float* sd = (float*)malloc(sizeof(float) * nMask);
	float* acc = (float*)calloc(nPix * 4, sizeof(float));
	BYTE* out = (BYTE*)malloc(nPix * 4);
	const int M = (int)ceilf(32.0f * sc);
	int rw = bw + 2 * M, rh = bh + 2 * M;
	float* blurH = (float*)malloc(sizeof(float) * rw * rh * 3);
	float* blurV = (float*)malloc(sizeof(float) * rw * rh * 3);

	bool ok = gIn && gOut && sd && acc && out && blurH && blurV && mPtr && bPtr;
	if (ok)
	{
		for (int my = 0; my < mh; ++my)
		{
			const BYTE* mr = mPtr + (size_t)my * mStride;
			for (int mx = 0; mx < mw; ++mx)
			{
				BYTE a = mr[mx * 4 + 3];
				size_t idx = (size_t)my * mw + mx;
				if (a >= 128)
				{
					gIn[idx] = { 0, 0 };
					gOut[idx] = { 10000, 10000 };
				}
				else
				{
					gIn[idx] = { 10000, 10000 };
					gOut[idx] = { 0, 0 };
				}
			}
		}
		MacRun8SSEDT(gIn, mw, mh);
		MacRun8SSEDT(gOut, mw, mh);
		for (int my = 0; my < mh; ++my)
		{
			const BYTE* mr = mPtr + (size_t)my * mStride;
			for (int mx = 0; mx < mw; ++mx)
			{
				size_t idx = (size_t)my * mw + mx;
				float di = sqrtf((float)MacGPD2(gIn[idx]));
				float do_ = sqrtf((float)MacGPD2(gOut[idx]));
				float dVal = (di > 0.f ? di - 0.5f : 0.f) - (do_ > 0.f ? do_ - 0.5f : 0.f);
				BYTE a = mr[mx * 4 + 3];
				if (a > 4 && a < 251 && fabsf(dVal) <= 1.25f)
					dVal = 0.5f - a / 255.0f;
				sd[idx] = dVal / (float)SS;
			}
		}

		// micro-suavização 1.05*sc em resolução 1:1 no recorte atrás da hora para o vidro continuar cristalino
		const float sigma = 1.05f * sc;
		const int kr = MacGClampI((int)ceilf(2.4f * sigma), 1, 5);
		float kw[11] = {}, ksum = 0.f;
		for (int i = -kr; i <= kr; ++i) { kw[i + kr] = expf(-(i * i) / (2.f * sigma * sigma)); ksum += kw[i + kr]; }
		for (int i = -kr; i <= kr; ++i) kw[i + kr] /= ksum;

		for (int sy = 0; sy < rh; ++sy)
		{
			int wy = MacGClampI(boxY - M + sy, 0, H - 1);
			const BYTE* row = bPtr + (size_t)wy * bStride;
			float* dp = &blurH[(size_t)sy * rw * 3];
			for (int sx = 0; sx < rw; ++sx)
			{
				float c0 = 0, c1 = 0, c2 = 0;
				int cx0 = boxX - M + sx;
				for (int i = -kr; i <= kr; ++i)
				{
					int wx = MacGClampI(cx0 + i, 0, W - 1);
					const BYTE* p = row + (size_t)wx * 4;
					float w0 = kw[i + kr];
					c0 += p[0] * w0; c1 += p[1] * w0; c2 += p[2] * w0;
				}
				dp[sx * 3 + 0] = c0 / 255.f; dp[sx * 3 + 1] = c1 / 255.f; dp[sx * 3 + 2] = c2 / 255.f;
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
				dp[sx * 3 + 0] = c0; dp[sx * 3 + 1] = c1; dp[sx * 3 + 2] = c2;
			}
		}

		auto sampleBGR = [&](float qx, float qy, int ch) -> float {
			float fx = qx + M - 0.5f, fy = qy + M - 0.5f;
			int x0 = MacGClampI((int)floorf(fx), 0, rw - 1), y0 = MacGClampI((int)floorf(fy), 0, rh - 1);
			int x1 = MacGClampI(x0 + 1, 0, rw - 1), y1 = MacGClampI(y0 + 1, 0, rh - 1);
			float tx = MacGClamp(fx - x0, 0.f, 1.f), ty = MacGClamp(fy - y0, 0.f, 1.f);
			float a = blurV[((size_t)y0 * rw + x0) * 3 + ch] * (1.f - tx) + blurV[((size_t)y0 * rw + x1) * 3 + ch] * tx;
			float b = blurV[((size_t)y1 * rw + x0) * 3 + ch] * (1.f - tx) + blurV[((size_t)y1 * rw + x1) * 3 + ch] * tx;
			return a * (1.f - ty) + b * ty;
		};

		const float snMax = MacGMax(MacGlassSnell(0.0f), 0.1f);
		const float bezel = (isDate ? 2.0f : 9.5f) * sc, dmax = (isDate ? 4.0f : 24.0f) * sc, kk = isDate ? 0.04f : 0.105f;
		const float lx = -0.70710678f, ly = -0.70710678f;
		const float glyphTop = inkT - boxY, glyphH = MacGMax(inkB - inkT, 1.f);
		const float glyphMidX = (inkL + inkR) * 0.5f - boxX, glyphMidY = (inkT + inkB) * 0.5f - boxY;
		const int shShiftY = (int)lroundf((isDate ? 1.5f : 2.5f) * sc * SS);

		for (int my = 0; my < mh; ++my)
		{
			const BYTE* mr = mPtr + (size_t)my * mStride;
			float y1 = (my + 0.5f) / (float)SS;
			int oy = my / SS;
			for (int mx = 0; mx < mw; ++mx)
			{
				BYTE a = mr[mx * 4 + 3];
				float cov = a / 255.0f;
				int sySh = MacGClampI(my - shShiftY, 0, mh - 1);
				float sdSh = sd[(size_t)sySh * mw + mx];
				float shSig = (isDate ? 2.5f : 4.5f) * sc;
				float shA = (sdSh > -0.5f) ? (isDate ? 0.16f : 0.17f) * expf(-(MacGMax(sdSh, 0.f) * MacGMax(sdSh, 0.f)) / (2.f * shSig * shSig)) : 0.f;

				float outR = 0.f, outG = 0.f, outB = 0.f, outA = shA;
				if (cov > 0.002f)
				{
					float x1 = (mx + 0.5f) / (float)SS;
					int xm = MacGClampI(mx - 2, 0, mw - 1), xp = MacGClampI(mx + 2, 0, mw - 1);
					int ym = MacGClampI(my - 2, 0, mh - 1), yp = MacGClampI(my + 2, 0, mh - 1);
					float gx = sd[(size_t)my * mw + xp] - sd[(size_t)my * mw + xm];
					float gy = sd[(size_t)yp * mw + mx] - sd[(size_t)ym * mw + mx];
					float gl = sqrtf(gx * gx + gy * gy);
					float nx = gl > 1e-4f ? gx / gl : 0.f;
					float ny = gl > 1e-4f ? gy / gl : -1.f;

					float dd = MacGMax(-sd[(size_t)my * mw + mx], 0.f);
					float t = MacGClamp(dd / MacGMax(bezel, 1e-3f), 0.f, 1.f);
					float mag = dmax * MacGlassSnell(t) / snMax;
					float magX = -((x1 - glyphMidX) / MacGMax(inkR - inkL, 1.f)) * (isDate ? 1.8f : 4.0f) * sc;
					float magY = -((y1 - glyphMidY) / glyphH) * (isDate ? 2.2f : 7.5f) * sc;
					float dx = -nx * mag + magX;
					float dy = -ny * mag + magY;

					float rC = sampleBGR(x1 + dx * (1.f + kk), y1 + dy * (1.f + kk), 2);
					float gC = sampleBGR(x1 + dx, y1 + dy, 1);
					float bC = sampleBGR(x1 + dx * (1.f - kk), y1 + dy * (1.f - kk), 0);

					// vidro claro cristalino com brilho sutil de fresnel para manter leitura nítida sobre fundo escuro ou claro
					float lum = 0.2126f * rC + 0.7152f * gC + 0.0722f * bC;
					const float sat = 1.48f;
					rC = MacGClamp(lum + (rC - lum) * sat, 0.f, 1.f);
					gC = MacGClamp(lum + (gC - lum) * sat, 0.f, 1.f);
					bC = MacGClamp(lum + (bC - lum) * sat, 0.f, 1.f);
					float l2 = MacGMax(0.2126f * rC + 0.7152f * gC + 0.0722f * bC, 1e-3f);
					float targetL = 0.14f + (0.86f - 0.14f) * l2;
					float dl = (targetL - l2) * (isDate ? 0.30f : 0.26f);
					rC = MacGClamp(rC + dl, 0.f, 1.f);
					gC = MacGClamp(gC + dl, 0.f, 1.f);
					bC = MacGClamp(bC + dl, 0.f, 1.f);

					float yRel = MacGClamp((y1 - glyphTop) / glyphH, 0.f, 1.f);
					float skyMix = isDate ? (0.44f - 0.12f * yRel) : (0.20f - 0.10f * yRel);
					rC = rC * (1.f - skyMix) + 0.92f * skyMix;
					gC = gC * (1.f - skyMix) + 0.96f * skyMix;
					bC = bC * (1.f - skyMix) + 1.00f * skyMix;

					// borda especular supersampled suave e nítida
					float an = nx * lx + ny * ly;
					float p1 = MacGMax(an, 0.f), p2 = MacGMax(-an, 0.f);
					float luz = 0.26f + 0.86f * (p1 * p1) + 0.56f * (p2 * p2);
					float fio = expf(-dd / ((isDate ? 0.50f : 0.85f) * sc));
					float faixa = (isDate ? 1.6f : 3.2f) * sc;
					float caustic = dd < faixa ? (1.f - dd / faixa) : 0.f;
					float al = MacGClamp(((isDate ? 0.84f : 0.88f) * fio + (isDate ? 0.14f : 0.20f) * caustic * caustic) * luz, 0.f, 1.f);
					rC = rC + (1.f - rC) * al;
					gC = gC + (1.f - gC) * al;
					bC = bC + (1.f - bC) * al;

					// compõe vidro (cov) sobre a sombra (shA) pré-multiplicada
					outR = rC * cov;
					outG = gC * cov;
					outB = bC * cov;
					outA = cov + shA * (1.f - cov);
				}

				float* ap = acc + ((size_t)oy * bw + (mx / SS)) * 4;
				ap[0] += outB;
				ap[1] += outG;
				ap[2] += outR;
				ap[3] += outA;
			}
		}

		const float invSS2 = 1.0f / (float)(SS * SS);
		for (size_t i = 0; i < nPix; ++i)
		{
			const float* ap = acc + i * 4;
			BYTE* o = out + i * 4;
			o[0] = (BYTE)MacGMin(255.f, ap[0] * invSS2 * 255.f + 0.5f);
			o[1] = (BYTE)MacGMin(255.f, ap[1] * invSS2 * 255.f + 0.5f);
			o[2] = (BYTE)MacGMin(255.f, ap[2] * invSS2 * 255.f + 0.5f);
			o[3] = (BYTE)MacGMin(255.f, ap[3] * invSS2 * 255.f + 0.5f);
		}

		*outX = boxX;
		*outY = boxY;
		*outW = bw;
		*outH = bh;
	}
	else
	{
		free(out);
		out = nullptr;
	}

	free(gIn); free(gOut); free(sd); free(acc); free(blurH); free(blurV);
	bLock->Release();
	mLock->Release();
	maskWic->Release();
	return out;
}

static void MacGlassText(ID2D1DeviceContext* dc, IDWriteTextLayout* l, float cx, float base, ID2D1BitmapBrush* vib, float sc)
{
	ID2D1SolidColorBrush* white = nullptr;
	dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &white);
	if (!white)
		return;
	ID2D1CommandList* mask = nullptr;
	ID2D1Image* old = nullptr;
	dc->CreateCommandList(&mask);
	if (mask)
	{
		dc->GetTarget(&old);
		dc->SetTarget(mask);
		MacDrawAt(dc, l, cx, base, white);
		dc->SetTarget(old);
		mask->Close();
	}
	ID2D1Effect *shadow = nullptr;
	if (mask && SUCCEEDED(dc->CreateEffect(CLSID_D2D1Shadow, &shadow)) && shadow)
	{
		shadow->SetInput(0, mask);
		shadow->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, 6.f * sc);
		shadow->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(0, 0, 0, 0.18f));
		dc->DrawImage(shadow, D2D1::Point2F(0, 2.5f * sc));
		shadow->Release();
	}
	if (vib)
	{
		vib->SetOpacity(1.f);
		MacDrawAt(dc, l, cx, base, vib);
	}
	white->SetOpacity(vib ? 0.24f : 0.88f);
	MacDrawAt(dc, l, cx, base, white);
	if (mask) mask->Release();
	if (old) old->Release();
	white->Release();
}


// escala dos elementos para qualquer resolução: tamanho em pontos (DPI) como no Mac, ajustado de leve pela altura
// lógica da tela (1080 = 1; 768 -> 0,85; 1440 -> 1,15; 2160 lógico -> 1,25). Posições ficam em fração da altura.
static float MacEscala(int alturaPx, UINT dpi)
{
	float k = (dpi ? dpi : 96) / 96.f;
	// como no Mac: tamanhos fixos em pontos, só seguem o DPI (veja maccomp.cpp)
	(void)alturaPx;
	return k;
}

static bool g_macFundoCamada = false;  // true: só relógio/data/teclado em fundo transparente (vai por cima do vídeo)

static HBITMAP MacComposeBackground(HBITMAP wallpaper, int W, int H, const RECT* pills, int pillCount, int mode, void (*log)(const wchar_t*))
{
	HBITMAP result = nullptr;
	IWICImagingFactory* wic = nullptr;
	ID2D1Factory1* factory = nullptr;
	IDWriteFactory* dw = nullptr;
	IWICBitmap* target = nullptr;
	ID2D1RenderTarget* rt = nullptr;
	ID2D1DeviceContext* dc = nullptr;
	IWICBitmap* srcWic = nullptr;
	IWICFormatConverter* conv = nullptr;
	ID2D1Bitmap* src = nullptr;
	ID2D1Bitmap1* vibBmp = nullptr;
	ID2D1Bitmap1* blurBmp = nullptr;
	ID2D1Image* mainTarget = nullptr;
	ID2D1SolidColorBrush* br = nullptr;
	ID2D1BitmapBrush* vib = nullptr;
	float sc = MacEscala(H, GetDpiForSystem());  // tamanhos
	float sy = H / 1080.f;                       // posições

	do
	{
		if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) break;
		if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, (void**)&factory))) break;
		if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dw))) break;
		if (FAILED(wic->CreateBitmap(W, H, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &target))) break;
		if (FAILED(factory->CreateWicBitmapRenderTarget(target, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
			D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &rt))) break;
		if (FAILED(rt->QueryInterface(IID_PPV_ARGS(&dc)))) break;
		dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

		if (wallpaper && SUCCEEDED(wic->CreateBitmapFromHBITMAP(wallpaper, nullptr, WICBitmapIgnoreAlpha, &srcWic))
			&& SUCCEEDED(wic->CreateFormatConverter(&conv))
			&& SUCCEEDED(conv->Initialize(srcWic, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
			dc->CreateBitmapFromWicBitmap(conv, nullptr, &src);

		D2D1_MATRIX_3X2_F cover = D2D1::Matrix3x2F::Identity();
		D2D1_SIZE_F ss = src ? src->GetSize() : D2D1::SizeF(1, 1);
		if (src)
		{
			float s = max(W / ss.width, H / ss.height);
			cover = D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation((W - ss.width * s) / 2, (H - ss.height * s) / 2);
		}

		// o papel de parede desfocado (28 px): vidro da pílula; com 42% de branco por cima: tinta do relógio.
		// Feito numa cópia 1/4 do tamanho e ampliado pelos pincéis (q): com desfoque tão forte não muda nada na tela,
		// e em 3440x1440 (tudo no processador) cada montagem caía de ~1 s para uma fração — bloquear dava uma travada.
		// O modo 3 (só o papel, para a saída) não usa o desfoque: pula.
		const int q = 4;
		const UINT32 qw = (UINT32)(W + q - 1) / q, qh = (UINT32)(H + q - 1) / q;
		dc->GetTarget(&mainTarget);
		auto targetProps = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
		ID2D1Bitmap1* reduzido = nullptr;
		if (src && mode != 3 && SUCCEEDED(dc->CreateBitmap(D2D1::SizeU(qw, qh), nullptr, 0, targetProps, &reduzido)))
		{
			dc->SetTarget(reduzido);
			dc->BeginDraw();
			dc->Clear(D2D1::ColorF(0.10f, 0.12f, 0.45f));
			dc->SetTransform(cover * D2D1::Matrix3x2F::Scale(1.f / q, 1.f / q));
			dc->DrawBitmap(src, D2D1::RectF(0, 0, ss.width, ss.height), 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
			dc->SetTransform(D2D1::Matrix3x2F::Identity());
			if (FAILED(dc->EndDraw()))
				SafeRelease(&reduzido);
			dc->SetTarget(mainTarget);
		}
		if (reduzido && SUCCEEDED(dc->CreateBitmap(D2D1::SizeU(qw, qh), nullptr, 0, targetProps, &blurBmp)))
		{
			dc->SetTarget(blurBmp);
			dc->BeginDraw();
			dc->Clear(D2D1::ColorF(0.10f, 0.12f, 0.45f));
			ID2D1Effect* blur = nullptr;
			dc->CreateEffect(CLSID_D2D1GaussianBlur, &blur);
			if (blur)
			{
				blur->SetInput(0, reduzido);
				blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 28 * sc / q);
				blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
				dc->DrawImage(blur);
				blur->Release();
			}
			if (FAILED(dc->EndDraw()))
				SafeRelease(&blurBmp);
			dc->SetTarget(mainTarget);
		}
		SafeRelease(&reduzido);
		if (blurBmp && SUCCEEDED(dc->CreateBitmap(D2D1::SizeU(qw, qh), nullptr, 0, targetProps, &vibBmp)))
		{
			dc->SetTarget(vibBmp);
			dc->BeginDraw();
			dc->DrawBitmap(blurBmp);
			ID2D1SolidColorBrush* veil = nullptr;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.55f), &veil);  // tinta: cor do papel, bem clara
			if (veil) { dc->FillRectangle(D2D1::RectF(0, 0, (float)qw, (float)qh), veil); veil->Release(); }
			if (FAILED(dc->EndDraw()))
				SafeRelease(&vibBmp);
			dc->SetTarget(mainTarget);
		}

		if (log)
		{
			wchar_t m[200];
			swprintf_s(m, L"fundo Mac: papel %s, desfoque %s, tinta %s, pilulas %d", src ? L"ok" : L"-", blurBmp ? L"ok" : L"-", vibBmp ? L"ok" : L"-", pillCount);
			log(m);
		}
		dc->BeginDraw();
		dc->Clear(g_macFundoCamada ? D2D1::ColorF(0, 0, 0, 0) : D2D1::ColorF(0.10f, 0.12f, 0.45f));  // sem papel: o azul do Sequoia
		if (src && !g_macFundoCamada)
		{
			dc->SetTransform(cover);
			dc->DrawBitmap(src, D2D1::RectF(0, 0, ss.width, ss.height), 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
			dc->SetTransform(D2D1::Matrix3x2F::Identity());
		}
		// a janela de login do macOS 27 escurece o papel: medido no mesmo papel (Golden Gate claro), em 8 pontos, o
		// do Mac sai ~16% mais escuro que o nosso com 4% -> 19%
		dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.19f), &br);
		if (br)
		{
			if (!g_macFundoCamada)
				dc->FillRectangle(D2D1::RectF(0, 0, (float)W, (float)H), br);

			// pílulas dos campos de senha (como no vídeo do Sonoma): o papel desfocado por dentro, um véu branco,
			// um fio claro na borda e a seta de entrar num círculo à direita
			for (int i = 0; i < pillCount; ++i)
			{
				const RECT& p = pills[i];
				if (mode == 2)
					continue;
				if (mode == 0)
				{
					const wchar_t* hint = MacTxt(MT_DigiteSenha);
					UINT dpi = GetDpiForSystem();
					float dd = (dpi ? dpi : 96) / 96.f;
					if (auto* l = MacLayout(dw, hint, L"SF Pro Text", 11 * dd, DWRITE_FONT_WEIGHT_SEMI_BOLD, 400 * dd))
					{
						br->SetColor(D2D1::ColorF(0, 0, 0, 0.18f));  // sombra leve, como os outros textos
						MacDrawInkCentered(dc, l, (p.left + p.right) / 2.f, (p.top + p.bottom) / 2.f + 1, br);
						br->SetColor(D2D1::ColorF(1, 1, 1, 0.82f));
						MacDrawInkCentered(dc, l, (p.left + p.right) / 2.f, (p.top + p.bottom) / 2.f, br);
						l->Release();
					}
					continue;
				}
				float rad = (p.bottom - p.top) / 2.f;
				D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF((float)p.left, (float)p.top, (float)p.right, (float)p.bottom), rad, rad);
				if (blurBmp)
				{
					ID2D1BitmapBrush* glass = nullptr;
					dc->CreateBitmapBrush(blurBmp, &glass);
					if (glass)
					{
						glass->SetTransform(D2D1::Matrix3x2F::Scale((float)q, (float)q));  // o desfoque é 1/4 do tamanho
						dc->FillRoundedRectangle(rr, glass);
						glass->Release();
					}
				}
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.26f));
				dc->FillRoundedRectangle(rr, br);
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.22f));
				D2D1_ROUNDED_RECT edge = D2D1::RoundedRect(D2D1::RectF(rr.rect.left + 0.5f, rr.rect.top + 0.5f, rr.rect.right - 0.5f, rr.rect.bottom - 0.5f), rad - 0.5f, rad - 0.5f);
				dc->DrawRoundedRectangle(edge, br, 1.f);
				// seta num círculo
				float cr = rad * 0.62f, cx = p.right - rad, cy = (p.top + p.bottom) / 2.f;
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.55f));
				dc->DrawEllipse(D2D1::Ellipse({ cx, cy }, cr, cr), br, 1.2f * sc);
				float a = cr * 0.45f;
				dc->DrawLine({ cx - a, cy }, { cx + a, cy }, br, 1.3f * sc);
				dc->DrawLine({ cx + a * 0.1f, cy - a * 0.85f }, { cx + a, cy }, br, 1.3f * sc);
				dc->DrawLine({ cx + a * 0.1f, cy + a * 0.85f }, { cx + a, cy }, br, 1.3f * sc);
			}

			// modo 3: só o papel (escurecido), sem data, relógio nem teclado — a imagem para onde a tela dissolve ao
			// desbloquear (macOS 27: o relógio e a data somem num esmaecer de ~0,45 s)
			if (mode != 3)
			{
			wchar_t dateText[128] = L"", timeText[32] = L"";
			MacDateTime(dateText, ARRAYSIZE(dateText), timeText, ARRAYSIZE(timeText));
			if (vibBmp && SUCCEEDED(dc->CreateBitmapBrush(vibBmp, &vib)))
				vib->SetTransform(D2D1::Matrix3x2F::Scale((float)q, (float)q));  // a tinta é 1/4 do tamanho
			auto* ld = MacLayoutInter(dw, dateText, 600.0f, 22.0f, 22.0f * sc, -0.015f, false, (float)W);
			auto* lt = MacLayoutInter(dw, timeText, 700.0f, 32.0f, 110.0f * sc, -0.03f, true, (float)W);
			float dInkTop = 0.f, dInkBot = 0.f, cInkTop = 0.f, cInkBot = 0.f;
			if (!ld || !MacMeasureInkBoundsY(wic, factory, ld, &dInkTop, &dInkBot))
			{
				dInkTop = 4.0f * sc;
				dInkBot = 24.0f * sc;
			}
			if (!lt || !MacMeasureInkBoundsY(wic, factory, lt, &cInkTop, &cInkBot))
			{
				cInkTop = 18.0f * sc;
				cInkBot = 98.0f * sc;
			}
			float dateLayoutY = 38.0f * sc - dInkTop;
			float dateVisualBot = 38.0f * sc + (dInkBot - dInkTop);
			float clkVisualTop = dateVisualBot + 10.0f * sc;
			float clkLayoutY = clkVisualTop - cInkTop;
			DWRITE_LINE_METRICS dlm[4] = {}, clm[4] = {};
			UINT32 dnl = 0, cnl = 0;
			if (ld) ld->GetLineMetrics(dlm, 4, &dnl);
			if (lt) lt->GetLineMetrics(clm, 4, &cnl);
			float dateBaseY = dateLayoutY + (dnl ? dlm[0].baseline : 20.0f * sc);
			float clkBaseY = clkLayoutY + (cnl ? clm[0].baseline : 98.0f * sc);

			BYTE *clkBuf = nullptr;
			int cX = 0, cY = 0, cW = 0, cH = 0;
			if (!g_macFundoCamada && lt)
			{
				dc->EndDraw();
				clkBuf = MacBuildOpticalTextGlass(wic, factory, target, W, H, lt, W / 2.f, clkBaseY, sc, 1.0f, 1.0f, false, &cX, &cY, &cW, &cH);
				dc->BeginDraw();
			}
			if (ld)
			{
				float dxOrg = W / 2.f - ld->GetMaxWidth() * 0.5f;
				bool drewShadow = false;
				ID2D1CommandList* shCmd = nullptr;
				ID2D1Image* oldTgt = nullptr;
				if (SUCCEEDED(dc->CreateCommandList(&shCmd)) && shCmd)
				{
					dc->GetTarget(&oldTgt);
					dc->SetTarget(shCmd);
					br->SetColor(D2D1::ColorF(1, 1, 1, 1));
					dc->DrawTextLayout({ dxOrg, dateLayoutY }, ld, br);
					dc->SetTarget(oldTgt);
					SafeRelease(&oldTgt);
					shCmd->Close();
					ID2D1Effect* shFx = nullptr;
					if (SUCCEEDED(dc->CreateEffect(CLSID_D2D1Shadow, &shFx)) && shFx)
					{
						shFx->SetInput(0, shCmd);
						shFx->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, 3.0f * sc);
						shFx->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(0.f, 0.f, 0.f, 0.30f));
						dc->DrawImage(shFx, D2D1::Point2F(0.f, 1.0f * sc));
						shFx->Release();
						drewShadow = true;
					}
					shCmd->Release();
				}
				if (!drewShadow)
				{
					br->SetColor(D2D1::ColorF(0, 0, 0, 0.30f));
					MacDrawAt(dc, ld, W / 2.f, dateBaseY + 1.0f * sc, br);
				}
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.92f));
				MacDrawAt(dc, ld, W / 2.f, dateBaseY, br);
				ld->Release();
			}
			if (lt)
			{
				bool drawnC = false;
				if (clkBuf && cW > 0 && cH > 0)
				{
					ID2D1Bitmap* clkBmp = nullptr;
					if (SUCCEEDED(dc->CreateBitmap(D2D1::SizeU(cW, cH), clkBuf, cW * 4,
						D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &clkBmp)) && clkBmp)
					{
						dc->DrawBitmap(clkBmp, D2D1::RectF((float)cX, (float)cY, (float)(cX + cW), (float)(cY + cH)));
						clkBmp->Release();
						drawnC = true;
					}
					free(clkBuf);
				}
				if (!drawnC)
					MacGlassText(dc, lt, W / 2.f, clkBaseY, vib, sc);
				lt->Release();
			}
			(void)sy;

			// canto de cima: fonte de entrada e o ícone do teclado, na mesma linha dos botões de acessibilidade/energia
			// do layout (que ficam à direita: 30 de altura, 3 do topo, ~104 de largura; medidas em DIP, seguem o DPI)
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.92f));
			UINT dpi = GetDpiForSystem();
			float d = (dpi ? dpi : 96) / 96.f;
			float cy = 18 * d, gx = W - 122 * d;
			MacSimb teclado = MacSimbolo(dw, L"\xDBC0\xDDF3");
			if (auto* l = MacLayout(dw, teclado.texto, teclado.familia, 13 * d, DWRITE_FONT_WEIGHT_NORMAL, 60 * d))  // keyboard (SF Symbols)
			{
				MacDrawInkCentered(dc, l, gx, cy, br);
				l->Release();
			}
			if (auto* l = MacLayout(dw, MacInputName(), L"SF Pro Text", 12 * d, DWRITE_FONT_WEIGHT_SEMI_BOLD, 200 * d))
			{
				DWRITE_TEXT_METRICS tm{};
				l->GetMetrics(&tm);
				MacDrawInkCentered(dc, l, gx - 14 * d - tm.width / 2, cy, br);
				l->Release();
			}
			}  // mode != 3
		}
		if (FAILED(dc->EndDraw())) break;

		// WIC -> DIB de 32 bits para o DirectUI
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bi.bmiHeader.biWidth = W;
		bi.bmiHeader.biHeight = -H;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		void* bits = nullptr;
		HBITMAP dib = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
		if (!dib) break;
		if (FAILED(target->CopyPixels(nullptr, W * 4, W * H * 4, (BYTE*)bits)))
		{
			DeleteObject(dib);
			break;
		}
		result = dib;
	} while (false);

	SafeRelease(&vib);
	SafeRelease(&br);
	SafeRelease(&mainTarget);
	SafeRelease(&vibBmp);
	SafeRelease(&blurBmp);
	SafeRelease(&src);
	SafeRelease(&conv);
	SafeRelease(&srcWic);
	SafeRelease(&dc);
	SafeRelease(&rt);
	SafeRelease(&target);
	SafeRelease(&dw);
	SafeRelease(&factory);
	SafeRelease(&wic);
	return result;
}

