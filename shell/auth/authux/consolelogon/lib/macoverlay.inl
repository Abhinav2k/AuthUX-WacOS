// Camada estilo Mac por cima do AuthUX (incluído em logonframe.cpp, depois dos globais g_mac*).
// Foto, nome, pílula de vidro, pontos do PIN e a dica são desenhados com Direct2D numa janela em camadas
// (UpdateLayeredWindow, alfa por pixel). O DirectUI continua cuidando de entrada e links; o campo nativo do
// Windows fica invisível (pinta só o fundo) e é usado só para receber o PIN.
// Animações: bloco sobe (g_macDy -> 0) e a pílula aparece (g_macPillAlpha); o "jiggle" mexe só a pílula (g_macDx).

static wchar_t g_macUserName[256] = L"";
static BYTE* g_macAvatarPix = nullptr;  // PBGRA (pré-multiplicado), quadrado
static int g_macAvatarSize = 0;


void MacCompLog(const wchar_t* msg) { MacLog(L"%s", msg); }

void MacSetUserName(const wchar_t* name)
{
	if (name && *name)
		wcsncpy_s(g_macUserName, name, _TRUNCATE);
	if (g_macCompOk)
		MacCompSetUser(g_macUserName, nullptr, 0);
}

void MacCompSetPin(bool pin);
void MacSetFieldHint(const wchar_t* fieldLabel)
{
	// campo do PIN (Windows Hello) ou de senha: a dica da pílula acompanha
	bool pin = fieldLabel && (wcsstr(fieldLabel, L"PIN") || wcsstr(fieldLabel, L"pin"));
	if (g_macCompOk)
		MacCompSetPin(pin);
}

void MacSetAvatar(const BYTE* pbgra, int size)
{
	free(g_macAvatarPix);
	g_macAvatarPix = (BYTE*)malloc((size_t)size * size * 4);
	if (g_macAvatarPix)
	{
		memcpy(g_macAvatarPix, pbgra, (size_t)size * size * 4);
		g_macAvatarSize = size;
	}
	if (g_macCompOk)
		MacCompSetUser(nullptr, g_macAvatarPix, g_macAvatarSize);
}

struct MacOverlay
{
	HWND hwnd = nullptr;
	RECT rc = {};            // janela (tela)
	RECT pill = {};          // pílula na posição final (tela)
	HWND edit = nullptr;
	IWICImagingFactory* wic = nullptr;
	ID2D1Factory1* factory = nullptr;
	IDWriteFactory* dw = nullptr;
	IWICBitmap* target = nullptr;
	ID2D1RenderTarget* rt = nullptr;
	ID2D1DeviceContext* dc = nullptr;
	ID2D1Bitmap1* glass = nullptr;  // fundo desfocado da região (coordenadas da janela)
	ID2D1Bitmap* avatar = nullptr;
	HBITMAP glassSource = nullptr;  // de qual fundo o vidro foi feito
	UINT_PTR tick = 0;
};
static MacOverlay g_ov;

static void MacOverlayFreeTarget()
{
	SafeRelease(&g_ov.avatar);
	SafeRelease(&g_ov.glass);
	SafeRelease(&g_ov.dc);
	SafeRelease(&g_ov.rt);
	SafeRelease(&g_ov.target);
	g_ov.glassSource = nullptr;
}

static float MacD() { UINT d = GetDpiForSystem(); return (d ? d : 96) / 96.f; }

static HWND MacVisibleEdit()
{
	for (auto& e : g_macEdits)
		if (e.hwnd && IsWindow(e.hwnd) && IsWindowVisible(e.hwnd))
			return e.hwnd;
	return nullptr;
}

static bool MacOverlayPrepare(HWND frameHwnd)
{
	if (!g_ov.wic && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_ov.wic))))
		return false;
	if (!g_ov.factory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, (void**)&g_ov.factory)))
		return false;
	if (!g_ov.dw && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&g_ov.dw)))
		return false;
	if (!g_ov.hwnd)
	{
		WNDCLASSW wc = {};
		wc.lpfnWndProc = DefWindowProcW;
		wc.hInstance = HINST_THISCOMPONENT;
		wc.lpszClassName = L"MacLogonOverlay";
		RegisterClassW(&wc);
		g_ov.hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
			L"MacLogonOverlay", L"", WS_POPUP, 0, 0, 1, 1, frameHwnd, nullptr, HINST_THISCOMPONENT, nullptr);
		MacLog(L"camada Mac criada: %p", g_ov.hwnd);
	}
	return g_ov.hwnd != nullptr;
}

// posiciona a camada a partir do campo (a pílula é o retângulo do elemento do campo: 176 x 30)
static bool MacOverlayLayout(HWND frameHwnd, HWND edit)
{
	float d = MacD();
	RECT er;
	GetWindowRect(edit, &er);
	int cx = (er.left + er.right) / 2, cy = (er.top + er.bottom) / 2;
	int pw = (int)(176 * d), ph = (int)(30 * d);
	RECT pill = { cx - pw / 2, cy - ph / 2, cx - pw / 2 + pw, cy - ph / 2 + ph };
	RECT rc = { cx - (int)(220 * d), pill.top - (int)(150 * d), cx + (int)(220 * d), pill.bottom + (int)(MacLift() + 24 * d) };
	bool moved = !EqualRect(&rc, &g_ov.rc) || g_ov.edit != edit;
	g_ov.pill = pill;
	g_ov.edit = edit;
	if (moved || !g_ov.target)
	{
		if (!EqualRect(&rc, &g_ov.rc))
			MacOverlayFreeTarget();
		g_ov.rc = rc;
	}
	return true;
}

static bool MacOverlayEnsureTarget()
{
	int w = g_ov.rc.right - g_ov.rc.left, h = g_ov.rc.bottom - g_ov.rc.top;
	if (w <= 0 || h <= 0)
		return false;
	if (!g_ov.target)
	{
		if (FAILED(g_ov.wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &g_ov.target)))
			return false;
		if (FAILED(g_ov.factory->CreateWicBitmapRenderTarget(g_ov.target, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
			D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &g_ov.rt)))
			return false;
		if (FAILED(g_ov.rt->QueryInterface(IID_PPV_ARGS(&g_ov.dc))))
			return false;
		g_ov.dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
	}
	// vidro: pedaço do fundo atual (nítido) desfocado, no tamanho da camada
	if (g_macBackground && g_ov.glassSource != g_macBackground)
	{
		SafeRelease(&g_ov.glass);
		g_ov.glassSource = g_macBackground;
		IWICBitmap* wb = nullptr;
		IWICFormatConverter* conv = nullptr;
		ID2D1Bitmap* full = nullptr;
		if (SUCCEEDED(g_ov.wic->CreateBitmapFromHBITMAP(g_macBackground, nullptr, WICBitmapIgnoreAlpha, &wb))
			&& SUCCEEDED(g_ov.wic->CreateFormatConverter(&conv))
			&& SUCCEEDED(conv->Initialize(wb, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
			&& SUCCEEDED(g_ov.dc->CreateBitmapFromWicBitmap(conv, nullptr, &full))
			&& SUCCEEDED(g_ov.dc->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0,
				D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &g_ov.glass)))
		{
			ID2D1Image* old = nullptr;
			g_ov.dc->GetTarget(&old);
			g_ov.dc->SetTarget(g_ov.glass);
			g_ov.dc->BeginDraw();
			ID2D1Effect* blur = nullptr;
			g_ov.dc->CreateEffect(CLSID_D2D1GaussianBlur, &blur);
			if (blur)
			{
				blur->SetInput(0, full);
				blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 26.f * MacD());
				blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
				g_ov.dc->DrawImage(blur, D2D1::Point2F(-(float)g_ov.rc.left, -(float)g_ov.rc.top));
				blur->Release();
			}
			if (FAILED(g_ov.dc->EndDraw()))
				SafeRelease(&g_ov.glass);
			g_ov.dc->SetTarget(old);
			SafeRelease(&old);
		}
		SafeRelease(&full);
		SafeRelease(&conv);
		SafeRelease(&wb);
	}
	if (!g_ov.avatar && g_macAvatarPix && g_macAvatarSize > 0)
		g_ov.dc->CreateBitmap(D2D1::SizeU(g_macAvatarSize, g_macAvatarSize), g_macAvatarPix, g_macAvatarSize * 4,
			D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &g_ov.avatar);
	return true;
}

static void MacText(ID2D1DeviceContext* dc, IDWriteFactory* dw, const wchar_t* s, const wchar_t* fam, float size, DWRITE_FONT_WEIGHT wt,
	float cx, float cy, ID2D1SolidColorBrush* br, float alpha, bool shadow)
{
	if (!s || !*s || alpha <= 0.01f)
		return;
	if (auto* l = MacLayout(dw, s, fam, size, wt, 600))
	{
		if (shadow)
		{
			br->SetColor(D2D1::ColorF(0, 0, 0, 0.22f * alpha));
			MacDrawInkCentered(dc, l, cx, cy + MacD(), br);
		}
		br->SetColor(D2D1::ColorF(1, 1, 1, 0.96f * alpha));
		MacDrawInkCentered(dc, l, cx, cy, br);
		l->Release();
	}
}

static void MacOverlayDrawLayered();

// vidro em pílula/cartão: pedaço do fundo atrás do retângulo, desfocado na CPU (reduz 8x com média e amplia)
static BYTE* MacBlurRegion(RECT rc, int* outW, int* outH)
{
	*outW = 0;
	*outH = 0;
	DIBSECTION ds = {};
	if (!g_macBackground || GetObjectW(g_macBackground, sizeof(ds), &ds) != sizeof(ds) || !ds.dsBm.bmBits)
		return nullptr;
	const BYTE* bg = (const BYTE*)ds.dsBm.bmBits;
	int bw = ds.dsBm.bmWidth, bh = ds.dsBm.bmHeight, bs = ds.dsBm.bmWidthBytes;
	bool bottomUp = ds.dsBmih.biHeight > 0;
	int w = rc.right - rc.left, h = rc.bottom - rc.top;
	if (w <= 0 || h <= 0)
		return nullptr;
	const int F = 8, M = 48;
	int rx = rc.left - M, ry = rc.top - M, rw = w + 2 * M, rh = h + 2 * M;
	int sw = (rw + F - 1) / F, sh = (rh + F - 1) / F;
	float* lowres = (float*)malloc(sizeof(float) * sw * sh * 3);
	BYTE* out = (BYTE*)malloc((size_t)w * h * 4);
	if (!lowres || !out)
	{
		free(lowres);
		free(out);
		return nullptr;
	}
	for (int sy = 0; sy < sh; ++sy)
		for (int sx = 0; sx < sw; ++sx)
		{
			float acc[3] = {};
			int n = 0;
			for (int y = 0; y < F; y += 2)
				for (int x = 0; x < F; x += 2)
				{
					int px = min(max(rx + sx * F + x, 0), bw - 1), py = min(max(ry + sy * F + y, 0), bh - 1);
					const BYTE* p = bg + (bottomUp ? (bh - 1 - py) : py) * bs + px * 4;
					acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2];
					++n;
				}
			for (int c = 0; c < 3; ++c)
				lowres[(sy * sw + sx) * 3 + c] = acc[c] / n;
		}
	// segunda passada: média 3x3 no reduzido (desfoque mais largo)
	float* lowres2 = (float*)malloc(sizeof(float) * sw * sh * 3);
	if (lowres2)
	{
		for (int sy = 0; sy < sh; ++sy)
			for (int sx = 0; sx < sw; ++sx)
				for (int c = 0; c < 3; ++c)
				{
					float acc = 0;
					int n = 0;
					for (int j = -2; j <= 2; ++j)
						for (int i = -2; i <= 2; ++i)
						{
							int xx = min(max(sx + i, 0), sw - 1), yy = min(max(sy + j, 0), sh - 1);
							acc += lowres[(yy * sw + xx) * 3 + c];
							++n;
						}
					lowres2[(sy * sw + sx) * 3 + c] = acc / n;
				}
		free(lowres);
		lowres = lowres2;
	}
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x)
		{
			float fx = (x + M) / (float)F - 0.5f, fy = (y + M) / (float)F - 0.5f;
			int x0 = min(max((int)floorf(fx), 0), sw - 1), y0 = min(max((int)floorf(fy), 0), sh - 1);
			int x1 = min(x0 + 1, sw - 1), y1 = min(y0 + 1, sh - 1);
			float tx = min(max(fx - x0, 0.f), 1.f), ty = min(max(fy - y0, 0.f), 1.f);
			BYTE* o = out + (y * w + x) * 4;
			for (int c = 0; c < 3; ++c)
			{
				float a = lowres[(y0 * sw + x0) * 3 + c] * (1 - tx) + lowres[(y0 * sw + x1) * 3 + c] * tx;
				float b = lowres[(y1 * sw + x0) * 3 + c] * (1 - tx) + lowres[(y1 * sw + x1) * 3 + c] * tx;
				o[c] = (BYTE)min(255.f, a * (1 - ty) + b * ty);
			}
			o[3] = 255;
		}
	free(lowres);
	*outW = w;
	*outH = h;
	return out;
}

static BYTE* MacLiquidGlassRegion(RECT rc, float rad, float d, float hazeDark, int* outW, int* outH)
{
	DIBSECTION ds = {};
	if (!g_macBackground || GetObjectW(g_macBackground, sizeof(ds), &ds) != sizeof(ds) || !ds.dsBm.bmBits)
		return nullptr;
	return MacRenderRoundedLiquidGlass(
		(const BYTE*)ds.dsBm.bmBits, ds.dsBm.bmWidth, ds.dsBm.bmHeight, ds.dsBm.bmWidthBytes,
		ds.dsBmih.biHeight > 0, rc, rad, d, hazeDark, outW, outH);
}

static void MacCompGlassFor(RECT pill)
{
	int w = 0, h = 0;
	float d = MacD();
	float rad = (pill.bottom - pill.top) * 0.5f;
	if (BYTE* out = MacLiquidGlassRegion(pill, rad, d, 0.08f, &w, &h))
	{
		MacCompSetGlass(out, w, h);
		free(out);
		return;
	}
	if (BYTE* out = MacBlurRegion(pill, &w, &h))
	{
		MacCompSetGlass(out, w, h);
		free(out);
	}
}

static void MacSyncMusicWidget()
{
	if (!g_macCompOk)
		return;
	auto frame = CLogonFrame::GetSingleton();
	static ULONGLONG s_listSince = 0;
	bool rawList = MacListaAberta();
	if (!rawList && frame)
		if (UserList* ul = frame->m_activeUserList ? frame->m_activeUserList : frame->m_LogonUserList)
			rawList = !ul->GetVisible() || !ul->GetZoomedTile() || ul->MacVisibleTiles() > 1;
	if (!rawList)
		s_listSince = 0;
	else if (!s_listSince)
		s_listSince = GetTickCount64();
	bool list = rawList && (g_macPedidoLista || (GetTickCount64() - s_listSince >= 450ULL));
	bool allow = frame && IsWindowVisible(frame->GetHWND()) && !g_macStatus && !g_macSeguranca && !list && !MacCompMenuOpen();
	RECT cardRc = {}, popRc = {};
	if (MacCompMusicSync(allow, &cardRc, &popRc))
	{
		static RECT s_lastMusicRc = {}, s_lastPopRc = {};
		static HBITMAP s_lastMusicBg = nullptr, s_lastPopBg = nullptr;
		float d = MacD();
		if (!IsRectEmpty(&cardRc) && (!EqualRect(&cardRc, &s_lastMusicRc) || s_lastMusicBg != g_macBackground))
		{
			s_lastMusicRc = cardRc;
			s_lastMusicBg = g_macBackground;
			int gw = 0, gh = 0;
			if (BYTE* pix = MacLiquidGlassRegion(cardRc, 24.0f * d, d, 0.26f, &gw, &gh))
			{
				MacCompMusicSetGlass(pix, gw, gh);
				free(pix);
			}
		}
		if (!IsRectEmpty(&popRc) && (!EqualRect(&popRc, &s_lastPopRc) || s_lastPopBg != g_macBackground))
		{
			s_lastPopRc = popRc;
			s_lastPopBg = g_macBackground;
			int pw = 0, ph = 0;
			if (BYTE* pix = MacLiquidGlassRegion(popRc, 20.0f * d, d, 0.30f, &pw, &ph))
			{
				MacCompMusicSetPopGlass(pix, pw, ph);
				free(pix);
			}
		}
	}
}

void MacOverlayDraw()
{
	auto frame = CLogonFrame::GetSingleton();
	if (!frame)
		return;
	HWND fh = frame->GetHWND();
	static bool tried = false;
	if (!tried)
	{
		tried = true;
		g_macCompOk = MacCompInit(fh);
		if (g_macCompOk)
			MacCompSetUser(g_macUserName, g_macAvatarPix, g_macAvatarSize);
	}
	if (!g_macCompOk)
	{
		MacOverlayDrawLayered();
		return;
	}
	HWND edit = MacVisibleEdit();
	// na lista de usuários (nenhum aberto) o bloco do Mac não aparece: ao trocar de usuário ele ficava por cima
	// da lista, no meio das fotos
	if (auto f = CLogonFrame::GetSingleton())
		if (UserList* ul = f->m_activeUserList ? f->m_activeUserList : f->m_LogonUserList; MacListaAberta() || (ul && (!ul->GetZoomedTile() || ul->MacVisibleTiles() > 1)))
		{
			// (com um usuário aberto e as outras fotos ainda na tela — a troca de usuário passa por isso — também)
			MacCompLayout(RECT{}, false);
			return;
		}
	static DWORD goneSince = 0;  // desde quando o campo sumiu (0 = está na tela)
	static RECT lastPill = {};
	static RECT lockedPill = {};
	static bool locked = false;
	static DWORD lockShownAt = 0;
	static HBITMAP lastBg = nullptr;
	if (!edit || !IsWindowVisible(fh))
	{
		// enviando o PIN ou o Windows recriando o campo (no PIN errado): o bloco do Mac fica parado; só some
		// se o campo não voltar em 1,5 s (outra tela) — antes ele sumia por alguns quadros e "pulava"
		if (!goneSince)
			goneSince = GetTickCount();
		// "Desligando"/"Reiniciando" (sem campo e sem PIN enviado) ou bloco nunca posicionado: esconde
		bool keep = IsWindowVisible(fh) && !IsRectEmpty(&lastPill) &&
			((g_macStatus && g_macRevealed) || GetTickCount() - goneSince < 1500);
		MacCompLayout(lastPill, keep);
		if (keep && !g_macStatus)
			SetTimer(nullptr, 0, 1600, [](HWND, UINT, UINT_PTR id, DWORD) { KillTimer(nullptr, id); MacOverlayDraw(); });
		return;
	}
	goneSince = 0;
	// posição pela tela, nas proporções do Mac (pílula com centro a 91,2% da altura, 144 x 23 em 1080p)
	RECT frc;
	GetClientRect(fh, &frc);
	float d = MacEscala(frc.bottom, GetDpiForSystem());
	int cx = frc.right / 2, cy = (int)lroundf(frc.bottom * 0.913f);
	int pw = (int)lroundf(155 * d), ph = (int)lroundf(26 * d);
	RECT pill = { cx - pw / 2, cy - ph / 2, cx - pw / 2 + pw, cy - ph / 2 + ph };
	if (lockShownAt != g_macShownAt)
	{
		locked = false;
		lockShownAt = g_macShownAt;
	}
	// com o campo aberto (ou enviando) a posição fica travada: depois de um PIN errado o Windows recria vários
	// campos e eles nascem por um instante em outro lugar — seguir isso fazia o bloco pular
	if (locked && (g_macRevealed || g_macStatus))
		pill = lockedPill;
	else if (locked && abs(pill.top - lockedPill.top) < (int)(80 * d) && abs(pill.left - lockedPill.left) < (int)(80 * d))
		pill = lockedPill;  // pequenos deslocamentos do layout do Windows: ignora
	else
	{
		lockedPill = pill;
		locked = true;
	}
	if (!EqualRect(&pill, &lastPill) || lastBg != g_macBackground)
	{
		lastPill = pill;
		lastBg = g_macBackground;
		MacCompGlassFor(pill);
	}
	MacCompLayout(pill, true);
	MacCompDots(GetWindowTextLengthW(edit));
	MacSyncMusicWidget();
}

static void MacOverlayDrawLayered()
{
	auto frame = CLogonFrame::GetSingleton();
	if (!frame)
		return;
	HWND fh = frame->GetHWND();
	HWND edit = MacVisibleEdit();
	if (!edit || !IsWindowVisible(fh))
	{
		if (g_ov.hwnd && IsWindowVisible(g_ov.hwnd))
			ShowWindow(g_ov.hwnd, SW_HIDE);
		return;
	}
	if (!MacOverlayPrepare(fh) || !MacOverlayLayout(fh, edit) || !MacOverlayEnsureTarget())
		return;

	float d = MacD();
	int w = g_ov.rc.right - g_ov.rc.left, h = g_ov.rc.bottom - g_ov.rc.top;
	float ox = (float)g_ov.rc.left, oy = (float)g_ov.rc.top;
	D2D1_RECT_F pill = D2D1::RectF(g_ov.pill.left - ox, g_ov.pill.top - oy, g_ov.pill.right - ox, g_ov.pill.bottom - oy);
	float dy = g_macDy, dx = g_macDx;
	float pa = min(1.f, max(0.f, g_macPillAlpha));
	float cx = w / 2.f;

	auto* dc = g_ov.dc;
	ID2D1SolidColorBrush* br = nullptr;
	dc->BeginDraw();
	dc->Clear(D2D1::ColorF(0, 0, 0, 0));
	dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &br);
	if (br)
	{
		// foto (53 pt) e nome: sobem juntos
		float ar = 28 * d, acy = pill.top - 66 * d + dy;
		D2D1_ELLIPSE av = D2D1::Ellipse({ cx, acy }, ar, ar);
		br->SetColor(D2D1::ColorF(0, 0, 0, 0.16f));
		dc->FillEllipse(D2D1::Ellipse({ cx, acy + 1.5f * d }, ar + 0.5f * d, ar + 0.5f * d), br);
		if (g_ov.avatar)
			dc->DrawBitmap(g_ov.avatar, D2D1::RectF(cx - ar, acy - ar, cx + ar, acy + ar), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
		else
		{
			br->SetColor(D2D1::ColorF(0.62f, 0.62f, 0.66f, 1));
			dc->FillEllipse(av, br);
		}
		MacText(dc, g_ov.dw, g_macUserName, L"SF Pro Text", 14 * d, DWRITE_FONT_WEIGHT_BOLD, cx, pill.top - 21 * d + dy, br, 1.f, true);

		// dica antes de abrir: "Enter Password" no lugar da pílula (some quando a pílula aparece)
		MacText(dc, g_ov.dw, MacTxt(MT_DigiteSenha), L"SF Pro Text", 11 * d, DWRITE_FONT_WEIGHT_SEMI_BOLD,
			cx, (pill.top + pill.bottom) / 2 + dy, br, 0.85f * (1 - pa), true);

		// pílula: vidro desfocado + véu + fio de luz; o jiggle mexe só ela
		if (pa > 0.01f)
		{
			D2D1_RECT_F p = D2D1::RectF(pill.left + dx, pill.top + dy, pill.right + dx, pill.bottom + dy);
			float rad = (p.bottom - p.top) / 2;
			D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(p, rad, rad);
			if (g_ov.glass)
			{
				ID2D1BitmapBrush* glass = nullptr;
				dc->CreateBitmapBrush(g_ov.glass, &glass);
				if (glass)
				{
					glass->SetOpacity(pa);
					dc->FillRoundedRectangle(rr, glass);
					glass->Release();
				}
			}
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.26f * pa));
			dc->FillRoundedRectangle(rr, br);
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.24f * pa));
			dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(p.left + 0.5f, p.top + 0.5f, p.right - 0.5f, p.bottom - 0.5f), rad - 0.5f, rad - 0.5f), br, 1.f);

			int len = GetWindowTextLengthW(edit);
			float my = (p.top + p.bottom) / 2;
			if (len == 0)
			{
				if (auto* l = MacLayout(g_ov.dw, L"PIN", L"SF Pro Text", 12 * d, DWRITE_FONT_WEIGHT_MEDIUM, 200 * d))
				{
					DWRITE_TEXT_METRICS tm{};
					l->GetMetrics(&tm);
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.62f * pa));
					MacDrawInkCentered(dc, l, p.left + 14 * d + tm.width / 2, my, br);
					l->Release();
				}
			}
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.97f * pa));
			for (int i = 0; i < len && p.left + 18 * d + i * 11 * d < p.right - 34 * d; ++i)
				dc->FillEllipse(D2D1::Ellipse({ p.left + 18 * d + i * 11 * d, my }, 3.2f * d, 3.2f * d), br);
			// seta num círculo
			float ccx = p.right - rad, cr = rad * 0.62f;
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.6f * pa));
			dc->DrawEllipse(D2D1::Ellipse({ ccx, my }, cr, cr), br, 1.2f * d);
			float a = cr * 0.45f;
			dc->DrawLine({ ccx - a, my }, { ccx + a, my }, br, 1.3f * d);
			dc->DrawLine({ ccx + a * 0.1f, my - a * 0.85f }, { ccx + a, my }, br, 1.3f * d);
			dc->DrawLine({ ccx + a * 0.1f, my + a * 0.85f }, { ccx + a, my }, br, 1.3f * d);
		}
		br->Release();
	}
	if (FAILED(dc->EndDraw()))
	{
		MacOverlayFreeTarget();
		return;
	}

	// WIC -> DIB -> UpdateLayeredWindow
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void* bits = nullptr;
	HDC screen = GetDC(nullptr);
	HDC mem = CreateCompatibleDC(screen);
	HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (dib && SUCCEEDED(g_ov.target->CopyPixels(nullptr, w * 4, w * h * 4, (BYTE*)bits)))
	{
		HGDIOBJ old = SelectObject(mem, dib);
		POINT dst = { g_ov.rc.left, g_ov.rc.top }, src = { 0, 0 };
		SIZE sz = { w, h };
		BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
		UpdateLayeredWindow(g_ov.hwnd, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
		SelectObject(mem, old);
		if (!IsWindowVisible(g_ov.hwnd))
			SetWindowPos(g_ov.hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
	}
	if (dib)
		DeleteObject(dib);
	DeleteDC(mem);
	ReleaseDC(nullptr, screen);
}

// a cada 200 ms: acompanha o campo (some/volta com as telas do Windows, refaz quando o fundo muda)
static VOID CALLBACK MacOverlayTick(HWND, UINT, UINT_PTR, DWORD)
{
	MacHideLinks();  // até o 3º erro
	// barra de baixo (Trocar Usuário / Repouso / Reiniciar / Desligar): some fora da tela de usuários; durante
	// o PIN sendo conferido ou "Desligando" também (g_macStatus)
	if (g_macCompOk)
	{
		auto frame = CLogonFrame::GetSingleton();
		int mask = frame && IsWindowVisible(frame->GetHWND()) && !g_macStatus && !g_macSeguranca ? frame->MacBarMask() : 0;
		RECT opts = mask && frame ? frame->MacOptionsRect() : RECT{};
		if (IsRectEmpty(&opts))
			mask = 0;  // sem os ícones do canto, não há onde pôr o Trocar Usuário
		MacCompBar(mask, opts);
	}
	MacSyncMusicWidget();
	static int lastLen = -1;
	static HWND lastEdit = nullptr;
	static HBITMAP lastBg = nullptr;
	static RECT lastRc = {};
	HWND edit = MacVisibleEdit();
	RECT er = {};
	if (edit)
		GetWindowRect(edit, &er);
	// a pílula fica sempre aberta: se alguma coisa fechou (tela refeita, troca de usuário), abre de novo
	if (edit && !g_macRevealed && !g_macStatus && !MacListaAberta() && GetTickCount() - g_macShownAt > 220)
		MacReveal(L"sempre aberta");
	int len = edit ? GetWindowTextLengthW(edit) : -1;
	// lista de usuários na tela (Trocar Usuário na tela de logon): o campo do usuário que estava aberto continua
	// lá, igual, então nada abaixo mudaria — esconde o bloco aqui mesmo, a cada 200 ms
	static bool lastList = false;
	bool list = false;
	if (auto f = CLogonFrame::GetSingleton())
		if (UserList* ul = f->m_activeUserList ? f->m_activeUserList : f->m_LogonUserList)
			list = MacListaAberta() || !ul->GetZoomedTile() || ul->MacVisibleTiles() > 1;
	if (list != lastList)
	{
		lastList = list;
		lastEdit = (HWND)-1;  // força refazer
	}
	// (com o compositor a camada antiga nunca aparece: antes isso refazia tudo a cada 200 ms)
	bool shown = g_macCompOk ? true : (g_ov.hwnd && IsWindowVisible(g_ov.hwnd));
	if (edit != lastEdit || len != lastLen || g_macBackground != lastBg || !EqualRect(&er, &lastRc) || (!g_macCompOk && ((!edit && shown) || (edit && !shown))))
	{
		lastEdit = edit;
		lastLen = len;
		lastBg = g_macBackground;
		lastRc = er;
		if (!g_macAnimTimer)
			MacOverlayDraw();
	}
}

static void MacOverlayStart()
{
	if (!g_ov.tick)
		g_ov.tick = SetTimer(nullptr, 0, 200, MacOverlayTick);
}
