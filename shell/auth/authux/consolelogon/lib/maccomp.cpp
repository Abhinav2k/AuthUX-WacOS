// Estilo Mac com Windows.UI.Composition: foto, nome, dica e pílula do PIN viram visuais do compositor presos à
// própria janela da tela de logon (DesktopWindowTarget por cima do DirectUI). As animações (subida com mola,
// pílula aparecendo, tremida só da pílula) rodam no compositor, fora do laço de pintura do DirectUI.
// O conteúdo de cada visual é desenhado com Direct2D em superfícies de composição.
#include <windows.h>
#include <timeapi.h>  // timeBeginPeriod: animações com passo fino
#pragma comment(lib, "winmm.lib")
#include <unknwn.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#pragma comment(lib, "dxgi.lib")
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <dwrite.h>
#include <wincodec.h>
#include <DispatcherQueue.h>
#include <windows.ui.composition.interop.h>
#include <windows.ui.composition.desktop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cwchar>
#include <string>
#include <vector>
#include <shlwapi.h>
#include <cstdio>
#include <share.h>
#include "macidioma.h"
#include "macsimbolo.h"
#include "macglass.h"
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "CoreMessaging.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace wuc = winrt::Windows::UI::Composition;
namespace wfn = winrt::Windows::Foundation::Numerics;
using winrt::com_ptr;

void MacCompLog(const wchar_t* msg);  // logonframe.cpp

// escala dos elementos para qualquer resolução: tamanho em pontos (DPI) como no Mac, ajustado de leve pela altura
// lógica da tela (1080 = 1; 768 -> 0,85; 1440 -> 1,15; 2160 lógico -> 1,25). Posições ficam em fração da altura.
static float MacEscala(int alturaPx, UINT dpi)
{
	float k = (dpi ? dpi : 96) / 96.f;
	// como no Mac: tamanhos fixos em pontos, só seguem o DPI (antes cresciam/encolhiam com a altura da tela;
	// em 1440x900 o relógio e a pílula ficavam menores que os do macOS 27)
	(void)alturaPx;
	return k;
}


void MacCompTryFadeIn(bool force);
namespace
{
	struct State
	{
		HWND host = nullptr;
		winrt::Windows::System::DispatcherQueueController queue{ nullptr };
		wuc::Compositor compositor{ nullptr };
		wuc::Desktop::DesktopWindowTarget target{ nullptr };
		wuc::CompositionGraphicsDevice gfx{ nullptr };
		com_ptr<ID2D1Factory1> d2d;
		com_ptr<ID2D1Device> d2dDevice;
		com_ptr<IDWriteFactory> dw;
		com_ptr<IWICImagingFactory> wic;
		wuc::ContainerVisual root{ nullptr };
		wuc::ContainerVisual block{ nullptr };  // foto + nome + dica + pílula: é ele que sobe
		wuc::SpriteVisual avatar{ nullptr }, name{ nullptr }, hint{ nullptr }, pill{ nullptr }, link{ nullptr };
		wuc::CompositionDrawingSurface avatarS{ nullptr }, nameS{ nullptr }, hintS{ nullptr }, pillS{ nullptr }, linkS{ nullptr };
		bool linkShown = false;
		std::wstring aviso;  // aviso no lugar do "esqueci o PIN" (ex.: muitas tentativas, espere)
		bool pin = true;  // o campo aberto é de PIN (senão é senha): muda a dica da pílula
		wuc::SpriteVisual caret{ nullptr };
		wuc::SpriteVisual black{ nullptr };  // desligar/reiniciar: a tela escurece como no Mac
		bool wantIn = true;      // falta o fade in de entrada (espera o 1º quadro do vídeo)
		int frames = 0;          // quadros do vídeo já desenhados
		UINT_PTR inTimer = 0;
		UINT_PTR caretTimer = 0;
		bool caretOn = true;
		RECT pillRc = {};       // pílula na posição final (cliente da janela)
		// vídeo de fundo (papel dinâmico) e a camada com relógio/data/ícones por cima dele
		wuc::SpriteVisual video{ nullptr }, top{ nullptr }, limpo{ nullptr };  // limpo: só o papel, para a saída
		wuc::CompositionDrawingSurface videoS{ nullptr }, topS{ nullptr }, limpoS{ nullptr };
		com_ptr<IMFSourceReader> reader;
		UINT vw = 0, vh = 0;
		LONGLONG vStart = 0;   // relógio do vídeo
		DWORD vTick0 = 0;
		UINT_PTR vTimer = 0;
		std::wstring videoPath;
		float d = 1;            // escala do DPI
		float lift = 56;        // quanto o bloco fica mais baixo antes de abrir
		bool revealed = false, visible = false, ok = false;
		int dots = 0;
		// conferindo a senha: o "girador" da Apple (12 raios) no lugar da seta
		wuc::SpriteVisual spin{ nullptr };
		wuc::CompositionDrawingSurface spinS{ nullptr };
		UINT_PTR spinTimer = 0;
		int spinStep = 0;
		bool busy = false;
		std::wstring userName;
		com_ptr<ID2D1Bitmap> glassSrc;  // não usado entre dispositivos; o vidro vem em pixels
		BYTE* glassPix = nullptr; int glassW = 0, glassH = 0;  // fundo desfocado já pronto do pedaço da pílula
		BYTE* avatarPix = nullptr; int avatarSize = 0;
		// barra de baixo: Trocar Usuário, Repouso, Reiniciar, Desligar (ícone + nome, centrada)
		wuc::SpriteVisual bar{ nullptr };
		wuc::CompositionDrawingSurface barS{ nullptr };
		int barMask = -1;
		float barW = 0, barH = 0, barD = 0;
		RECT barOpts = {};  // ícones do Windows no canto de cima (o Trocar Usuário fica à esquerda deles)
		// menu de energia estilo Mac (no lugar do menu do Windows)
		wuc::SpriteVisual menu{ nullptr };
		wuc::CompositionDrawingSurface menuS{ nullptr };
		std::wstring menuItems[8];
		int menuCount = 0, menuSep = -1, menuHot = -1;
		RECT menuRc = {};          // na janela
		float menuRowY[8] = {};    // topo de cada linha, relativo ao menu
		float menuRowH = 0;
		// aviso estilo Mac (alerta no centro com dois botões)
		wuc::SpriteVisual alert{ nullptr };
		wuc::CompositionDrawingSurface alertS{ nullptr };
		bool alertOpen = false;
		RECT alertBtn[2] = {};  // 0 = Cancelar, 1 = confirmar (na janela)
		RECT barHit[4] = {};
		wuc::SpriteVisual music{ nullptr };
		wuc::CompositionDrawingSurface musicS{ nullptr };
		wuc::SpriteVisual musicProg{ nullptr };
		wuc::CompositionDrawingSurface musicProgS{ nullptr };
		wuc::SpriteVisual musicCtrl{ nullptr };
		wuc::CompositionDrawingSurface musicCtrlS{ nullptr };
		wuc::SpriteVisual musicEq{ nullptr };
		wuc::CompositionDrawingSurface musicEqS{ nullptr };
		wuc::SpriteVisual musicPop{ nullptr };
		wuc::CompositionDrawingSurface musicPopS{ nullptr };
		UINT_PTR musicEqTimer = 0;
		bool musicEqActive = false;
		bool musicEqDirty = true;
		float musicEqCur[6] = { 3.5f, 3.5f, 3.5f, 3.5f, 3.5f, 3.5f };
		float musicEqW = 0;
		ULONGLONG musicLastEqHb = 0;
		const void* musicShmView = nullptr;
		RECT musicRc = {};
		RECT musicPopRc = {};
		RECT musicBtn[5] = {};
		RECT musicProgHit = {};
		float musicProgX0 = 0, musicProgX1 = 0;
		RECT musicPopHit[8] = {};
		int musicPopHitCount = 0;
		RECT musicVolBar = {};
		int musicPopMode = 0; // 0=fechado, 1=fila/modos, 2=saída de áudio/volume
		int musicPopHot = -1;
		int musicPopDown = -1;
		int musicPopDrawnHot = -2;
		int musicPopDrawnDown = -2;
		int musicPopDrawnMode = 0;
		bool musicProgHot = false;
		bool musicProgDrawnHot = false;
		bool musicScrubbing = false;
		UINT32 musicScrubMs = 0;
		bool musicVolDragging = false;
		ULONGLONG musicLastVolSendTick = 0;
		int musicHot = -1;
		int musicDown = -1;
		bool musicVisible = false;
		bool musicExiting = false;
		bool musicHas = false;
		bool musicAllowHoldPaused = false;
		bool musicPlaying = false;
		bool musicCanShuffle = false;
		bool musicShuffle = false;
		bool musicCanRepeat = false;
		int musicRepeat = 0;
		bool musicLiked = false;
		ULONGLONG musicLikeToastUntil = 0;
		bool musicMuted = false;
		int musicVol = 100;
		UINT32 musicDevCount = 0;
		UINT32 musicActiveDev = 0;
		std::wstring musicDevs[4];
		UINT32 musicTintRgb = 0xFFFFFF;
		UINT32 musicPosMs = 0;
		UINT32 musicLenMs = 0;
		ULONGLONG musicTickMs = 0;
		UINT32 musicArtGen = 0;
		UINT32 musicArtW = 0, musicArtH = 0;
		std::wstring musicTitle, musicArtist;
		std::vector<BYTE> musicArtPix;
		std::vector<BYTE> musicGlassPix;
		int musicGlassW = 0, musicGlassH = 0;
		std::vector<BYTE> musicPopGlassPix;
		int musicPopGlassW = 0, musicPopGlassH = 0;
		UINT32 musicDrawnSec = 0xFFFFFFFFu;
		bool musicDirty = true;
		bool musicProgDirty = true;
		bool musicCtrlDirty = true;
		bool musicPopDirty = true;
		bool musicBasePlaying = false;
		int musicCtrlHot = -2;
		int musicCtrlDown = -2;
		int musicCtrlPopMode = -1;
		bool musicCtrlPlaying = false;
		bool musicProgPlaying = false;
		float musicDrawnW = 0, musicDrawnH = 0;
		float musicProgW = 0, musicCtrlW = 0;
		float musicPopDrawnW = 0, musicPopDrawnH = 0;
		bool musicArtHot = false;
		bool musicArtDown = false;
		bool musicBaseArtHot = false;
		RECT musicArtRc = {};
		std::wstring musicAlbum;

		// Modo capa expandida (segundo screenshot: fundo desfocado do álbum, capa ampliada, controles e drawer de PIN)
		wuc::SpriteVisual expBg{ nullptr };
		wuc::CompositionDrawingSurface expBgS{ nullptr };
		wuc::SpriteVisual expTop{ nullptr };
		wuc::CompositionDrawingSurface expTopS{ nullptr };
		wuc::SpriteVisual expPanel{ nullptr };
		wuc::CompositionDrawingSurface expPanelS{ nullptr };
		wuc::SpriteVisual expBot{ nullptr };
		wuc::CompositionDrawingSurface expBotS{ nullptr };
		wuc::SpriteVisual expArt{ nullptr };
		wuc::CompositionDrawingSurface expArtS{ nullptr };
		wuc::SpriteVisual expPop{ nullptr };
		wuc::CompositionDrawingSurface expPopS{ nullptr };
		wuc::SpriteVisual expPin{ nullptr };
		wuc::CompositionDrawingSurface expPinS{ nullptr };

		bool musicExpanded = false;
		bool expPinOpen = false;
		int expPopMode = 0; // 0=fechado, 1=saídas de áudio, 2=modos/fila
		bool expExiting = false;
		float expProg = 0.f;
		float expPinProg = 0.f;
		float expBigX = 0.f, expBigY = 0.f, expBigSz = 0.f;
		float expMiniX = 0.f, expMiniY = 0.f, expMiniSz = 0.f;
		float expPanelX = 0.f, expPanelY = 0.f, expPanelW = 0.f, expPanelH = 0.f;
		float expBotX = 0.f, expBotY = 0.f, expBotW = 0.f, expBotH = 0.f;
		float expTrackX0 = 0.f, expTrackX1 = 0.f;
		float expVolX0 = 0.f, expVolX1 = 0.f;
		RECT expArtRc = {};
		RECT expTopHit[3] = {};
		RECT expPanelHit[9] = {};
		RECT expBotHit[3] = {};
		RECT expPopRc = {};
		RECT expPopHit[6] = {};
		int expPopHitCount = 0;
		RECT expPinRc = {};
		RECT expPinSubmitRc = {};
		int expTopHot = -1, expTopDown = -1;
		int expPanelHot = -1, expPanelDown = -1;
		int expBotHot = -1, expBotDown = -1;
		int expPopHot = -1, expPopDown = -1;
		bool expScrubbing = false;
		bool expVolDragging = false;
		UINT32 expBgArtGen = 0xFFFFFFFFu;
		UINT32 expBgTint = 0xFFFFFFFFu;
		UINT32 expArtDrawnGen = 0xFFFFFFFFu;
		bool expArtDrawnPlaying = false;
		bool expBgDirty = true;
		bool expArtDirty = true;
		bool expTopDirty = true;
		bool expPanelDirty = true;
		bool expBotDirty = true;
		bool expPopDirty = true;
		bool expPinDirty = true;
		float expDrawnW = 0.f, expDrawnH = 0.f;
		float expPopDrawnW = 0.f, expPopDrawnH = 0.f;
		int expPopDrawnMode = 0;
		UINT32 expPanelDrawnSec = 0xFFFFFFFFu;
		bool expTopDrawnAnim = true;
		bool expTopDrawnAvail = false;
		int expTopDrawnState = -1;
		int expTopDrawnPct = -1;
		float expPauseScale = 1.f;
		bool expAnimEnabled = true;
		bool expAnimAvail = false;
		int expAnimState = 0; // 0=idle, 1=downloading, 2=ready, 3=unavailable
		int expAnimPct = 0;
		UINT32 musicAnimGen = 0;
		std::wstring musicAnimPath;
		com_ptr<IMFSourceReader> expArtReader;
		UINT expArtVw = 0, expArtVh = 0;
		DWORD expArtTick0 = 0;
		DWORD expArtPausedAt = 0;
		bool expArtFirstFrame = false;
		LONGLONG expArtPts0 = -1;
		UINT_PTR expArtTimer = 0;
		std::wstring expArtLoadedPath;
	};
	State g;
	void DrawExpPinIfOpen();
	void ExpArtVideoStop();
	void ApplyExpandedLayout(float v);
	void ApplyExpPinLayout(float v);
	void SetExpVisualScale(float sc, float alphaMul);

	void Log(const wchar_t* fmt, ...)
	{
		wchar_t m[512];
		va_list a;
		va_start(a, fmt);
		_vsnwprintf_s(m, _TRUNCATE, fmt, a);
		va_end(a);
		MacCompLog(m);
	}

	wuc::CompositionDrawingSurface NewSurface(float w, float h)
	{
		return g.gfx.CreateDrawingSurface({ w, h }, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
			winrt::Windows::Graphics::DirectX::DirectXAlphaMode::Premultiplied);
	}

	template <class F> void Draw(wuc::CompositionDrawingSurface const& s, F&& fn)
	{
		auto interop = s.as<ABI::Windows::UI::Composition::ICompositionDrawingSurfaceInterop>();
		com_ptr<ID2D1DeviceContext> dc;
		POINT off{};
		if (FAILED(interop->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), dc.put_void(), &off)))
			return;
		dc->SetTransform(D2D1::Matrix3x2F::Translation((float)off.x, (float)off.y));
		dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
		dc->Clear(D2D1::ColorF(0, 0, 0, 0));
		fn(dc.get());
		interop->EndDraw();
	}

	com_ptr<IDWriteTextLayout> Layout(const wchar_t* s, const wchar_t* fam, float size, DWRITE_FONT_WEIGHT wt, float boxW)
	{
		com_ptr<IDWriteTextFormat> tf;
		if (FAILED(MacCreateTextFormatSF(g.dw.get(), fam, wt, size, MacIdiomaLocale(), tf.put())))
			return nullptr;
		tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
		tf->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
		com_ptr<IDWriteTextLayout> l;
		g.dw->CreateTextLayout(s, (UINT32)wcslen(s), tf.get(), boxW, 4000, l.put());
		return l;
	}

	// texto centrado em (cx, cy) pela tinta, com sombra leve
	void Text(ID2D1DeviceContext* dc, const wchar_t* s, const wchar_t* fam, float size, DWRITE_FONT_WEIGHT wt, float cx, float cy, float a, float boxW)
	{
		auto l = Layout(s, fam, size, wt, boxW);
		if (!l)
			return;
		DWRITE_OVERHANG_METRICS om{};
		DWRITE_TEXT_METRICS tm{};
		l->GetOverhangMetrics(&om);
		l->GetMetrics(&tm);
		float top = -om.top, bottom = tm.layoutHeight + om.bottom;
		D2D1_POINT_2F p{ cx - boxW / 2, cy - (top + bottom) / 2 };
		com_ptr<ID2D1SolidColorBrush> br;
		dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.22f * a), br.put());
		dc->DrawTextLayout({ p.x, p.y + g.d }, l.get(), br.get());
		br->SetColor(D2D1::ColorF(1, 1, 1, 0.96f * a));
		dc->DrawTextLayout(p, l.get(), br.get());
	}

	wuc::SpriteVisual Sprite(wuc::CompositionDrawingSurface const& s, float w, float h)
	{
		auto v = g.compositor.CreateSpriteVisual();
		v.Size({ w, h });
		auto b = g.compositor.CreateSurfaceBrush(s);
		b.Stretch(wuc::CompositionStretch::None);
		v.Brush(b);
		return v;
	}

	bool InitDevice()
	{
		UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
		com_ptr<ID3D11Device> d3d;
		// segurança: se a tela anterior caiu antes de funcionar (contador de falhas da dllmain.cpp: esta carga já
		// somou 1, então 2+ = houve queda antes), desenha sem a placa de vídeo (WARP). Na VM, com a placa
		// dividida, o LogonUI chegou a cair em sequência; sem a placa ele não caiu.
		int falhas = 0;
		if (FILE* f = _wfsopen(L"C:\\ProgramData\\AuthUX\\falhas", L"rb", _SH_DENYNO))
		{
			fscanf_s(f, "%d", &falhas);
			fclose(f);
		}
		HRESULT hr = falhas >= 2 ? E_ABORT : D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr);
		const wchar_t* kind = L"GPU";
		if (FAILED(hr))
		{
			hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr);
			kind = L"WARP (sem GPU)";
		}
		if (FAILED(hr))
			return false;
		Log(L"composição: Direct3D em %s", kind);
		if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, g.d2d.put_void())))
			return false;
		auto dxgi = d3d.as<IDXGIDevice>();
		if (FAILED(g.d2d->CreateDevice(dxgi.get(), g.d2dDevice.put())))
			return false;
		auto interop = g.compositor.as<ABI::Windows::UI::Composition::ICompositorInterop>();
		winrt::com_ptr<ABI::Windows::UI::Composition::ICompositionGraphicsDevice> dev;
		if (FAILED(interop->CreateGraphicsDevice(g.d2dDevice.get(), dev.put())))
			return false;
		g.gfx = dev.as<wuc::CompositionGraphicsDevice>();
		return true;
	}

	void RedrawPill()
	{
		if (!g.pillS)
			return;
		float w = (float)(g.pillRc.right - g.pillRc.left), h = (float)(g.pillRc.bottom - g.pillRc.top);
		float d = g.d;
		int dots = g.dots;
		Draw(g.pillS, [&](ID2D1DeviceContext* dc) {
			float rad = h / 2;
			D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(0, 0, w, h), rad, rad);
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), br.put());
			if (g.glassPix)
			{
				com_ptr<ID2D1Bitmap> glass;
				dc->CreateBitmap(D2D1::SizeU(g.glassW, g.glassH), g.glassPix, g.glassW * 4,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), glass.put());
				if (glass)
				{
					com_ptr<ID2D1BitmapBrush> gb;
					dc->CreateBitmapBrush(glass.get(), gb.put());
					if (gb)
						dc->FillRoundedRectangle(rr, gb.get());
				}
			}
			br->SetColor(D2D1::ColorF(0.03f, 0.04f, 0.07f, g.glassPix ? 0.10f : 0.22f));  // vidro claro transparente
			dc->FillRoundedRectangle(rr, br.get());
			br->SetColor(D2D1::ColorF(1, 1, 1, g.glassPix ? 0.06f : 0.12f));
			dc->FillRoundedRectangle(rr, br.get());
			if (!g.glassPix)
			{
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.14f));
				dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), rad - 0.5f, rad - 0.5f), br.get(), 1.f);
			}
			float my = h / 2;
			if (dots == 0)
			{
				const wchar_t* hintIn = MacTxt(g.pin ? MT_DigitePin : MT_DigiteSenha);
				float fs = 12.5f * d;
				if (auto l = Layout(hintIn, L"SF Pro Text", fs, DWRITE_FONT_WEIGHT_REGULAR, 200 * d))
				{
					DWRITE_TEXT_METRICS tm{};
					l->GetMetrics(&tm);
					DWRITE_LINE_METRICS lm{};
					UINT32 lines = 0;
					l->GetLineMetrics(&lm, 1, &lines);
					// centro pela altura das maiúsculas (como o Mac): a perna do "g" não puxa o texto para cima
					float cap = 0.70f * fs;
					com_ptr<IDWriteFontCollection> fc;
					if (SUCCEEDED(g.dw->GetSystemFontCollection(fc.put())))
					{
						UINT32 idx = 0;
						BOOL exists = FALSE;
						com_ptr<IDWriteFontFamily> fam;
						com_ptr<IDWriteFont> font;
						if (SUCCEEDED(fc->FindFamilyName(L"SF Pro Text", &idx, &exists)) && exists
							&& SUCCEEDED(fc->GetFontFamily(idx, fam.put()))
							&& SUCCEEDED(fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, font.put())))
						{
							DWRITE_FONT_METRICS fm{};
							font->GetMetrics(&fm);
							if (fm.designUnitsPerEm)
								cap = fs * fm.capHeight / fm.designUnitsPerEm;
						}
					}
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.62f));
					// começa logo depois do cursor (que fica em 15d), no mesmo lugar da primeira bolinha
					float left = 19 * d;
					dc->DrawTextLayout({ left + tm.width / 2 - 100 * d, my + cap / 2 - lm.baseline }, l.get(), br.get());
				}
			}
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.97f));
			for (int i = 0; i < dots && i < 16 && 18 * d + i * 11 * d < w - 34 * d; ++i)
				dc->FillEllipse(D2D1::Ellipse({ 18 * d + i * 11 * d, my }, 3.2f * d, 3.2f * d), br.get());
			if (dots == 0 || g.busy)
				return;  // seta só com algo digitado (e não enquanto confere: lá fica o girador)
			// arrow.right.circle (SF Symbols, de dentro da SF Pro)
			{ auto s = MacSimbolo(g.dw.get(), L"\xDBC0\xDC7C"); Text(dc, s.texto, s.familia, rad * 1.25f, DWRITE_FONT_WEIGHT_REGULAR, w - rad, my, 0.62f, rad * 4); }
		});
	}

	void RedrawStatic()
	{
		float d = g.d;
		float aw = 55 * d;
		Draw(g.avatarS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.16f), br.put());
			float c = aw / 2 + 2 * d, r = aw / 2;
			dc->FillEllipse(D2D1::Ellipse({ c, c + 1.5f * d }, r + 0.5f * d, r + 0.5f * d), br.get());
			com_ptr<ID2D1Bitmap> bmp;
			if (g.avatarPix)
				dc->CreateBitmap(D2D1::SizeU(g.avatarSize, g.avatarSize), g.avatarPix, g.avatarSize * 4,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), bmp.put());
			if (bmp)
				dc->DrawBitmap(bmp.get(), D2D1::RectF(c - r, c - r, c + r, c + r), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
			else
			{
				br->SetColor(D2D1::ColorF(0.62f, 0.62f, 0.66f, 1));
				dc->FillEllipse(D2D1::Ellipse({ c, c }, r, r), br.get());
			}
		});
		Draw(g.nameS, [&](ID2D1DeviceContext* dc) {
			Text(dc, g.userName.c_str(), L"SF Pro Text", 14 * d, DWRITE_FONT_WEIGHT_BOLD, 200 * d, 14 * d, 1.f, 400 * d);
		});
		Draw(g.linkS, [&](ID2D1DeviceContext* dc) {
			if (!g.aviso.empty())
				Text(dc, g.aviso.c_str(), L"SF Pro Text", 11 * d, DWRITE_FONT_WEIGHT_SEMI_BOLD, 200 * d, 14 * d, 0.9f, 400 * d);
			else
				Text(dc, MacTxt(MT_EsqueciPin), L"SF Pro Text", 11 * d, DWRITE_FONT_WEIGHT_SEMI_BOLD, 200 * d, 14 * d, 0.8f, 400 * d);
		});
		Draw(g.hintS, [&](ID2D1DeviceContext* dc) {
			const wchar_t* h = MacTxt(g.pin ? MT_DigitePin : MT_DigiteSenha);
			Text(dc, h, L"SF Pro Text", 11 * d, DWRITE_FONT_WEIGHT_SEMI_BOLD, 200 * d, 14 * d, 0.85f, 400 * d);
		});
	}

	// posições (relativas ao bloco, cuja origem é o canto da pílula final)
	void Place()
	{
		float d = g.d;
		float pw = (float)(g.pillRc.right - g.pillRc.left), ph = (float)(g.pillRc.bottom - g.pillRc.top);
		g.block.Offset({ (float)g.pillRc.left, (float)g.pillRc.top + (g.revealed ? 0.f : g.lift), 0 });
		float aw = 55 * d + 4 * d;
		// relativo ao topo da pílula (aberto, 1080p): foto centro 896, nome 950, pílula 986 (referência do MacBook)
		// fechado (bloco 21 px abaixo): foto 917, nome 971, dica 1011
		g.avatar.Offset({ pw / 2 - aw / 2, -77 * d - aw / 2, 0 });
		g.name.Offset({ pw / 2 - 200 * d, -23 * d - 14 * d, 0 });
		g.hint.Offset({ pw / 2 - 200 * d, 17 * d - 14 * d, 0 });
		g.link.Offset({ pw / 2 - 200 * d, ph + 16 * d - 14 * d, 0 });  // "esqueci o PIN" embaixo da pílula
		g.pill.Offset({ 0, 0, 0 });
		g.pill.Size({ pw, ph });
	}
}

void MacCompBusy(bool busy);

// ---------------------------------------------------------------- API para o resto do AuthUX
bool MacCompInit(HWND host)
{
	if (g.ok || g.host)
		return g.ok;
	g.host = host;
	try
	{
		if (!winrt::Windows::System::DispatcherQueue::GetForCurrentThread())
		{
			DispatcherQueueOptions o{ sizeof(o), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA };
			ABI::Windows::System::IDispatcherQueueController* c = nullptr;
			if (SUCCEEDED(CreateDispatcherQueueController(o, &c)))
				winrt::attach_abi(g.queue, c);
		}
		g.compositor = wuc::Compositor();
		auto interop = g.compositor.as<ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop>();
		winrt::com_ptr<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget> t;
		winrt::check_hresult(interop->CreateDesktopWindowTarget(host, TRUE, t.put()));
		g.target = t.as<wuc::Desktop::DesktopWindowTarget>();
		winrt::check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)g.dw.put()));
		if (!InitDevice())
		{
			Log(L"composição: falhou o dispositivo gráfico");
			return false;
		}
		UINT dpi = GetDpiForWindow(host);
		RECT hrc;
		GetClientRect(host, &hrc);
		g.d = MacEscala(hrc.bottom > 0 ? hrc.bottom : 1080, dpi);
		g.lift = 21 * g.d;  // fechado: o bloco fica 36 px abaixo e sobe ao abrir (medidas das referências)
		g.root = g.compositor.CreateContainerVisual();
		g.root.RelativeSizeAdjustment({ 1, 1 });  // a raiz tem o tamanho da janela (o preto usa tamanho relativo)
		g.target.Root(g.root);
		g.block = g.compositor.CreateContainerVisual();
		{
			RECT hrc2;
			GetClientRect(host, &hrc2);
			float W = (float)hrc2.right, H = (float)hrc2.bottom;
			g.videoS = NewSurface(W, H);
			g.video = Sprite(g.videoS, W, H);
			g.video.Opacity(0.f);
			g.topS = NewSurface(W, H);
			g.top = Sprite(g.topS, W, H);
			g.top.Opacity(0.f);
			g.root.Children().InsertAtBottom(g.top);
			g.root.Children().InsertAtBottom(g.video);
			// por cima do fundo e embaixo do bloco do usuário: o papel sem relógio/data, que aparece na saída
			g.limpoS = NewSurface(W, H);
			g.limpo = Sprite(g.limpoS, W, H);
			g.limpo.Opacity(0.f);
			g.root.Children().InsertAbove(g.limpo, g.top);
		}
		g.root.Children().InsertAtTop(g.block);
		g.black = g.compositor.CreateSpriteVisual();
		g.black.Brush(g.compositor.CreateColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(255, 0, 0, 0)));
		{
			RECT hb;
			GetClientRect(host, &hb);
			g.black.Size({ (float)(hb.right > 0 ? hb.right : 8192), (float)(hb.bottom > 0 ? hb.bottom : 8192) });
		}
		g.black.Opacity(1.f);
		g.root.Children().InsertAtTop(g.black);
		float d = g.d;
		g.avatarS = NewSurface(60 * d, 62 * d);
		g.nameS = NewSurface(400 * d, 28 * d);
		g.hintS = NewSurface(400 * d, 28 * d);
		g.pillS = NewSurface(155 * d, 26 * d);
		g.linkS = NewSurface(400 * d, 28 * d);
		g.avatar = Sprite(g.avatarS, 60 * d, 62 * d);
		g.name = Sprite(g.nameS, 400 * d, 28 * d);
		g.hint = Sprite(g.hintS, 400 * d, 28 * d);
		g.pill = Sprite(g.pillS, 155 * d, 26 * d);
		g.link = Sprite(g.linkS, 400 * d, 28 * d);
		g.link.Opacity(0.f);
		g.caret = g.compositor.CreateSpriteVisual();
		g.caret.Brush(g.compositor.CreateColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(235, 255, 255, 255)));
		g.caret.Size({ 1.6f * d, 15 * d });
		g.caret.Opacity(0.f);
		g.pill.Opacity(0.f);
		for (auto v : { (wuc::Visual)g.avatar, (wuc::Visual)g.name, (wuc::Visual)g.hint, (wuc::Visual)g.pill, (wuc::Visual)g.link })
			g.block.Children().InsertAtTop(v);
		g.pill.Children().InsertAtTop(g.caret);
		g.block.Opacity(0.f);
		g.ok = true;
		Log(L"composição pronta (DPI %u)", dpi);
	}
	catch (winrt::hresult_error const& e)
	{
		Log(L"composição: erro 0x%08X %s", (unsigned)e.code(), e.message().c_str());
		g.ok = false;
	}
	return g.ok;
}

void MacCompSetUser(const wchar_t* name, const BYTE* avatarPbgra, int avatarSize)
{
	if (name && *name)
		g.userName = name;
	if (avatarPbgra && avatarSize > 0)
	{
		free(g.avatarPix);
		g.avatarPix = (BYTE*)malloc((size_t)avatarSize * avatarSize * 4);
		if (g.avatarPix)
		{
			memcpy(g.avatarPix, avatarPbgra, (size_t)avatarSize * avatarSize * 4);
			g.avatarSize = avatarSize;
		}
	}
	if (g.ok)
		RedrawStatic();
}

// campo de PIN ou de senha: refaz as dicas ("Digite o PIN" / "Digite a Senha")
void MacCompSetPin(bool pin)
{
	if (!g.ok || pin == g.pin)
		return;
	g.pin = pin;
	RedrawStatic();
	RedrawPill();
}

// pedaço do fundo (já desfocado) atrás da pílula, PBGRA de cima para baixo
void MacCompSetGlass(const BYTE* pbgra, int w, int h)
{
	free(g.glassPix);
	g.glassPix = (BYTE*)malloc((size_t)w * h * 4);
	if (!g.glassPix)
		return;
	memcpy(g.glassPix, pbgra, (size_t)w * h * 4);
	g.glassW = w;
	g.glassH = h;
	if (g.ok)
		RedrawPill();
}

// resolução mudou: refaz as superfícies do bloco no tamanho novo
static void Rescale()
{
	RECT hrc;
	GetClientRect(g.host, &hrc);
	if (hrc.bottom <= 0)
		return;
	float d = MacEscala(hrc.bottom, GetDpiForWindow(g.host));
	if (fabsf(d - g.d) < 0.01f)
		return;
	Log(L"escala %.2f -> %.2f (%dx%d)", g.d, d, (int)hrc.right, (int)hrc.bottom);
	g.d = d;
	g.lift = 21 * d;
	auto remake = [&](wuc::SpriteVisual& v, wuc::CompositionDrawingSurface& srf, float w, float h) {
		srf = NewSurface(w, h);
		v.Brush(g.compositor.CreateSurfaceBrush(srf));
		v.Size({ w, h });
	};
	remake(g.avatar, g.avatarS, 60 * d, 62 * d);
	remake(g.name, g.nameS, 400 * d, 28 * d);
	remake(g.hint, g.hintS, 400 * d, 28 * d);
	remake(g.pill, g.pillS, 155 * d, 26 * d);
	remake(g.link, g.linkS, 400 * d, 28 * d);
	g.caret.Size({ 1.6f * d, 15 * d });
}

void MacCompLayout(RECT pillClient, bool visible)
{
	if (!g.ok)
		return;
	if (!visible)  // só esconde: não refaz nada (quem esconde pode não ter a posição, ex.: na lista de usuários)
	{
		g.visible = false;
		MacCompBusy(false);
		g.block.Opacity(0.f);  // sempre: outra parte pode ter mostrado o bloco no meio tempo
		return;
	}
	float before = g.d;
	Rescale();
	bool changed = !EqualRect(&pillClient, &g.pillRc) || before != g.d;
	g.pillRc = pillClient;
	if (changed)
	{
		RedrawStatic();
		RedrawPill();
		Place();
		// o cursor fica no meio da altura da pílula: se ele foi posto antes de o campo ter tamanho (altura 0, no
		// logon depois de escolher a conta), ficava 7 px acima da pílula até a primeira tecla
		void MacCompCaret(bool restart);
		MacCompCaret(false);
	}
	bool MacCompBlocoEntra();
	bool MacBlockFadeActive();
	bool MacPillFadeActive();
	if (visible != g.visible)
	{
		g.visible = visible;
		if (!visible)
			g.block.Opacity(0.f);
		else if (!MacCompBlocoEntra())
			g.block.Opacity((g.musicExpanded || g.expProg > 0.01f) ? (1.f - g.expProg) : 1.f);
	}
	if (g.visible && !MacBlockFadeActive() && !g.musicExpanded && g.expProg < 0.01f && g.block.Opacity() < 0.99f)
		g.block.Opacity(1.f);
	if (g.revealed && !MacPillFadeActive())
	{
		g.pill.Opacity(1.f);
		g.hint.Opacity(0.f);
	}
}

void MacCompDots(int n)
{
	if (!g.ok || n == g.dots)
		return;
	g.dots = n;
	RedrawPill();
	if (g.expPinOpen)
		DrawExpPinIfOpen();
	void MacCompCaret(bool restart);
	MacCompCaret(true);
}

// ---- animações por quadro (a área segura do logon não roda as animações do compositor)
namespace
{
	enum Prop { BlockY, AvatarScale, HintOpacity, PillOpacity, PillScale, PillX, NameOpacity, BlackOpacity, BlockOpacity, LimpoOpacity, MusicOpacity, ExpT, ExpPinT, LimpoScale, ExpExit, ExpPauseScale };
	struct Tween { bool on; Prop prop; float from, to; DWORD start, dur; int ease; };
	Tween g_tw[24] = {};
	UINT_PTR g_twTimer = 0;
	const float* g_shakeKeys = nullptr;

	float Ease(int kind, float u)
	{
		u = u < 0 ? 0 : (u > 1 ? 1 : u);
		switch (kind)
		{
		case 1: return 1 - powf(1 - u, 4);                          // sai rápido e assenta (ease-out quart)
		case 2: return u < 0.5f ? 4 * u * u * u : 1 - powf(-2 * u + 2, 3) / 2;  // in-out cúbico
		default: return u;
		}
	}

	void SetProp(Prop p, float v)
	{
		switch (p)
		{
		case BlockY: g.block.Offset({ (float)g.pillRc.left, (float)g.pillRc.top + v, 0 }); break;
		case AvatarScale: g.avatar.Scale({ v, v, 1 }); break;
		case HintOpacity: g.hint.Opacity(v); break;
		case PillOpacity: g.pill.Opacity(v); break;
		case PillScale: g.pill.Scale({ v, v, 1 }); break;
		case PillX:
			if (g.musicExpanded && g.expPin)
				g.expPin.Offset({ g.expPinRc.left - 16.f * g.d + v, g.expPinRc.top - 16.f * g.d, 0.f });
			else if (g.pill)
				g.pill.Offset({ v, 0, 0 });
			break;
		case NameOpacity: g.name.Opacity(v); break;
		case BlackOpacity: g.black.Opacity(v); break;
		case BlockOpacity: g.block.Opacity(v); break;
		case LimpoOpacity: if (g.limpo) g.limpo.Opacity(v); break;
		case MusicOpacity:
			if (g.music) g.music.Opacity(v);
			if (g.musicPop && g.musicPopMode) g.musicPop.Opacity(v);
			break;
		case ExpT: ApplyExpandedLayout(v); break;
		case ExpPinT: ApplyExpPinLayout(v); break;
		case LimpoScale:
			if (g.limpo)
			{
				RECT hrc{};
				if (g.host) GetClientRect(g.host, &hrc);
				g.limpo.CenterPoint({ hrc.right * 0.5f, hrc.bottom * 0.5f, 0.f });
				g.limpo.Scale({ v, v, 1.f });
			}
			break;
		case ExpExit: SetExpVisualScale(1.0f + v * 0.045f, 1.0f - v); break;
		case ExpPauseScale: g.expPauseScale = v; ApplyExpandedLayout(g.expProg); break;
		}
	}

	// tremida: amplitude que cai, 3 idas e voltas
	float ShakeAt(float u)
	{
		const float k[] = { 0, -1.f, 0.85f, -0.62f, 0.4f, -0.2f, 0 };
		const float t[] = { 0, 0.12f, 0.30f, 0.48f, 0.64f, 0.80f, 1.f };
		for (int i = 0; i < 6; ++i)
			if (u <= t[i + 1])
			{
				float f = Ease(2, (u - t[i]) / (t[i + 1] - t[i]));
				return k[i] + (k[i + 1] - k[i]) * f;
			}
		return 0;
	}

	// relógio fino (QPC): o GetTickCount anda de 15,6 em 15,6 ms e o SetTimer também, então os quadros saíam
	// com 16 ou 31 ms, irregulares — no PC (3440x1440) o fade de entrada dava trancos. Durante as animações o
	// timer do sistema fica em 1 ms (timeBeginPeriod) e o passo é de ~10 ms.
	DWORD AgoraMs()
	{
		static LARGE_INTEGER f = {};
		if (!f.QuadPart)
			QueryPerformanceFrequency(&f);
		LARGE_INTEGER c;
		QueryPerformanceCounter(&c);
		return (DWORD)(c.QuadPart * 1000 / f.QuadPart);
	}
	DWORD g_quadroAnt = 0, g_maiorPasso = 0, g_quadros = 0;

	VOID CALLBACK TweenTick(HWND, UINT, UINT_PTR, DWORD)
	{
		DWORD now = AgoraMs();
		if (g_quadroAnt && now - g_quadroAnt > g_maiorPasso)
			g_maiorPasso = now - g_quadroAnt;
		g_quadroAnt = now;
		++g_quadros;
		bool any = false;
		for (auto& t : g_tw)
		{
			if (!t.on)
				continue;
			// com sinal: um atraso (start no futuro) dá u < 0 e espera; sem sinal virava um número enorme e a animação
			// pulava direto para o fim (o dissolver da saída, que começa 60 ms depois, nunca aparecia)
			float u = t.dur ? (LONG)(now - t.start) / (float)t.dur : 1.f;
			if (u < 0)
			{
				any = true;
				continue;
			}
			if (t.ease == 9)  // tremida
				SetProp(t.prop, u >= 1 ? 0.f : ShakeAt(u) * t.to);
			else
				SetProp(t.prop, t.from + (t.to - t.from) * Ease(t.ease, u));
			if (u >= 1)
			{
				t.on = false;
				if (t.prop == BlackOpacity && t.to == 0.f)
					Log(L"fade de entrada: %lu quadros em %lu ms, maior intervalo %lu ms", g_quadros, t.dur, g_maiorPasso);
			}
			else
				any = true;
		}
		if (!any && g_twTimer)
		{
			KillTimer(nullptr, g_twTimer);
			g_twTimer = 0;
			timeEndPeriod(1);
		}
	}

	void Animate(Prop p, float from, float to, int delayMs, int durMs, int ease)
	{
		for (auto& t : g_tw)
			if (t.on && t.prop == p)
				t.on = false;
		for (auto& t : g_tw)
			if (!t.on)
			{
				t = { true, p, from, to, AgoraMs() + delayMs, (DWORD)durMs, ease };
				break;
			}
		SetProp(p, from);
		if (p == BlackOpacity)
			g_quadros = 0, g_maiorPasso = 0, g_quadroAnt = 0;
		if (!g_twTimer)
		{
			timeBeginPeriod(1);
			g_twTimer = SetTimer(nullptr, 0, USER_TIMER_MINIMUM, TweenTick);
		}
	}

	bool HasTween(Prop p)
	{
		for (auto& t : g_tw)
			if (t.on && t.prop == p)
				return true;
		return false;
	}

	void StopTween(Prop p)
	{
		for (auto& t : g_tw)
			if (t.on && t.prop == p)
				t.on = false;
	}

	void StopRevealTweens()
	{
		for (auto& t : g_tw)
			if (t.on && (t.prop == BlockY || t.prop == AvatarScale || t.prop == HintOpacity ||
				t.prop == PillOpacity || t.prop == PillScale || t.prop == PillX || t.prop == NameOpacity))
				t.on = false;
	}
}

bool MacBlockFadeActive() { return HasTween(BlockOpacity); }
bool MacPillFadeActive() { return HasTween(PillOpacity); }

// abrir (como no Mac): o bloco sobe desacelerando (~0,55 s), a foto cresce um pouco, a dica some e a pílula
// surge esticando de leve; fechar: volta sem animação
void MacCompReveal(bool reveal)
{
	if (!g.ok || reveal == g.revealed)
		return;
	g.revealed = reveal;
	float pw = (float)(g.pillRc.right - g.pillRc.left), ph = (float)(g.pillRc.bottom - g.pillRc.top);
	g.pill.CenterPoint({ pw / 2, ph / 2, 0 });
	float aw = 60 * g.d;
	g.avatar.CenterPoint({ aw / 2, aw / 2, 0 });
	// Nunca cancelar BlackOpacity/BlockOpacity/MusicOpacity durante o fade de entrada
	StopRevealTweens();
	if (!reveal)
	{
		MacCompBusy(false);
		Place();
		if (!HasTween(BlockOpacity))
			g.block.Opacity((g.visible && !g.musicExpanded && g.expProg < 0.01f) ? 1.f : (g.visible ? (1.f - g.expProg) : 0.f));  // (escondido na lista de usuários: continua escondido)
		g.pill.Opacity(0.f);
		g.pill.Scale({ 1, 1, 1 });
		g.pill.Offset({ 0, 0, 0 });
		g.avatar.Scale({ 1, 1, 1 });
		g.hint.Opacity(1.f);
		g.name.Opacity(1.f);
		void MacCompCaret(bool restart);
		MacCompCaret(false);
		return;
	}
	if (g.visible && !HasTween(BlockOpacity) && !g.musicExpanded && g.expProg < 0.01f && g.block.Opacity() < 0.99f)
		g.block.Opacity(1.f);
	Animate(BlockY, g.lift, 0, 0, 380, 1);
	Animate(AvatarScale, 0.92f, 1, 0, 380, 1);
	Animate(HintOpacity, 1, 0, 0, 120, 2);
	Animate(PillOpacity, 0, 1, 0, 220, 2);
	Animate(PillScale, 0.90f, 1, 0, 260, 1);
	void MacCompCaret(bool restart);
	MacCompCaret(true);
}

// PIN errado: só a pílula balança (jiggle) — ~0,75 s, 3 idas e voltas perdendo força
void MacCompShake()
{
	if (!g.ok || (!g.visible && !g.musicExpanded))
		return;
	MacCompBusy(false);  // errou: o girador para
	if (!g.musicExpanded && g.expProg < 0.01f)
	{
		g.block.Opacity(1.f);
		Animate(PillOpacity, g.pill.Opacity(), 1, 0, 150, 2);
	}
	Animate(PillX, 0, 14 * g.d, 0, 750, 9);
}

// girador da Apple: 12 raios, o mais forte gira um passo a cada 83 ms (uma volta por segundo)
namespace
{
	void DrawSpin()
	{
		float d = g.d, s = 16 * d;
		int step = g.spinStep;
		Draw(g.spinS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), br.put());
			com_ptr<ID2D1StrokeStyle> round;
			com_ptr<ID2D1Factory> f;
			dc->GetFactory(f.put());
			f->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, round.put());
			float c = s / 2, r0 = s * 0.24f, r1 = s * 0.46f;
			for (int i = 0; i < 12; ++i)
			{
				int age = (step - i + 12) % 12;  // 0 = o raio da vez
				br->SetOpacity(0.95f - age * 0.065f);
				float a = i * 3.14159265f / 6 - 3.14159265f / 2;
				dc->DrawLine({ c + cosf(a) * r0, c + sinf(a) * r0 }, { c + cosf(a) * r1, c + sinf(a) * r1 }, br.get(), 1.6f * d, round.get());
			}
		});
	}
	VOID CALLBACK SpinTick(HWND, UINT, UINT_PTR, DWORD)
	{
		g.spinStep = (g.spinStep + 1) % 12;
		DrawSpin();
	}
	void ShowSpin(bool on)
	{
		if (on == (g.spinTimer != 0))
			return;
		float d = g.d, s = 16 * d;
		if (on)
		{
			if (!g.spin)
			{
				g.spinS = NewSurface(s, s);
				g.spin = Sprite(g.spinS, s, s);
				g.pill.Children().InsertAtTop(g.spin);
			}
			float h = (float)(g.pillRc.bottom - g.pillRc.top), w = (float)(g.pillRc.right - g.pillRc.left);
			g.spin.Offset({ w - h / 2 - s / 2, h / 2 - s / 2, 0 });  // no lugar da seta
			DrawSpin();
			g.spin.Opacity(1.f);
			g.spinTimer = SetTimer(nullptr, 0, 83, SpinTick);
		}
		else
		{
			KillTimer(nullptr, g.spinTimer);
			g.spinTimer = 0;
			if (g.spin)
				g.spin.Opacity(0.f);
		}
	}
}

// conferindo o PIN/senha: a pílula fica um pouco apagada e o girador roda no lugar da seta (some no erro ou
// quando a tela muda)
void MacCompBusy(bool busy)
{
	if (!g.ok)
		return;
	if (busy != g.busy)
	{
		g.busy = busy;
		RedrawPill();
	}
	ShowSpin(busy && g.revealed && g.visible);
	if (!g.revealed)
		return;
	Animate(PillOpacity, g.pill.Opacity(), busy ? 0.8f : 1.f, 0, 180, 2);
}
void MacCompLeave() { MacCompBusy(true); }

// "esqueci o PIN" (desenhado pela camada) aparece a partir do 3º erro e some numa tela nova
void MacCompShowLink(bool show)
{
	if (!g.ok || show == g.linkShown)
		return;
	g.linkShown = show;
	g.link.Opacity(show ? 1.f : 0.f);
}

// aviso embaixo da pílula, como o macOS faz depois de muitas tentativas erradas ("tente de novo em…"). Fica no
// lugar do "esqueci o PIN"; nullptr ou "" tira o aviso e o link volta ao que era.
void MacCompAviso(const wchar_t* texto)
{
	if (!g.ok)
		return;
	std::wstring novo = texto ? texto : L"";
	if (novo == g.aviso)
		return;
	g.aviso = novo;
	RedrawStatic();
	g.link.Opacity(!g.aviso.empty() || g.linkShown ? 1.f : 0.f);
}

// o clique caiu no "esqueci o PIN"? (coordenadas da janela)
bool MacCompLinkHit(POINT pt)
{
	if (!g.ok || !g.linkShown || !g.revealed || !g.aviso.empty())
		return false;
	float d = g.d;
	float cx = (g.pillRc.left + g.pillRc.right) / 2.f, cy = g.pillRc.bottom + 16 * d;
	return fabsf(pt.x - cx) < 70 * d && fabsf(pt.y - cy) < 11 * d;
}

// Trocar Usuário no canto de cima, como no Mac: um ícone sem texto à esquerda dos ícones do Windows
// (teclado, acessibilidade, energia). Repouso/Reiniciar/Desligar ficam no botão de energia de lá.
// mask: bit 0 Trocar Usuário; 0 esconde. options: onde estão os ícones do Windows. Só redesenha se mudar.
void MacCompBar(int mask, RECT options)
{
	if (!g.ok)
		return;
	RECT rc;
	GetClientRect(g.host, &rc);
	float W = (float)rc.right, H = (float)rc.bottom;
	if (W <= 0 || H <= 0)
		return;
	if (mask == g.barMask && W == g.barW && H == g.barH && g.d == g.barD && EqualRect(&options, &g.barOpts))
		return;
	g.barMask = mask;
	g.barW = W;
	g.barH = H;
	g.barD = g.d;
	g.barOpts = options;
	for (auto& r : g.barHit)
		SetRectEmpty(&r);
	if (!g.bar)
	{
		g.bar = g.compositor.CreateSpriteVisual();
		g.root.Children().InsertAbove(g.bar, g.top);  // em cima do fundo/relógio, embaixo do bloco e do preto
	}
	if (!(mask & 1))
	{
		g.bar.Opacity(0.f);
		return;
	}
	float d = g.d, box = 32 * d;
	// à esquerda dos ícones do Windows fica o indicador de teclado ("Brasileiro ⌨"), que o sistema desenha por
	// cima e não aparece para a gente: desconta a largura dele (nome do teclado + ícone + espaços, medidos no 1080p)
	float kbd = 0;
	{
		wchar_t klid[KL_NAMELENGTH] = L"";
		wchar_t nome[128] = L"";
		if (GetKeyboardLayoutNameW(klid))
		{
			wchar_t key[160];
			swprintf_s(key, L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\%s", klid);
			wchar_t ind[256] = L"";
			DWORD cb = sizeof(ind);
			if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"Layout Display Name", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, ind, &cb) == ERROR_SUCCESS)
				SHLoadIndirectString(ind, nome, ARRAYSIZE(nome), nullptr);
			if (!*nome)
			{
				cb = sizeof(nome);
				RegGetValueW(HKEY_LOCAL_MACHINE, key, L"Layout Text", RRF_RT_REG_SZ, nullptr, nome, &cb);
			}
		}
		// o nome do registro ("Portuguese (Brazil ABNT2)") é mais comprido que o rótulo curto que aparece na tela
		// ("Brasileiro"); a largura do indicador, medida na tela de bloqueio em 1080p, é de 89 px até os ícones
		if (*klid)
			kbd = 89 * d;
		static float s_kbd = -1;
		if (s_kbd != kbd)
		{
			s_kbd = kbd;
			Log(L"indicador de teclado \"%s\": %.0f px", nome, kbd);
		}
	}
	// mesma linha do "Brasileiro ⌨": o meio dos botões fica 1,5 px abaixo do meio do texto do sistema (medido na VM)
	float cx = options.left - kbd - 18 * d, cy = (options.top + options.bottom) / 2.f - 1.5f * d;
	g.barS = NewSurface(box, box);
	g.bar.Brush(g.compositor.CreateSurfaceBrush(g.barS));
	g.bar.Size({ box, box });
	g.bar.Offset({ cx - box / 2, cy - box / 2, 0 });
	Draw(g.barS, [&](ID2D1DeviceContext* dc) {
		// person.2 (SF Symbols, de dentro da SF Pro), no tamanho dos ícones ao lado
		{ auto s = MacSimbolo(g.dw.get(), L"\xDBC0\xDE6B"); Text(dc, s.texto, s.familia, 13 * d, DWRITE_FONT_WEIGHT_REGULAR, box / 2, box / 2, 0.95f, box); }
	});
	g.barHit[0] = { (LONG)(cx - 14 * d), (LONG)(cy - 14 * d), (LONG)(cx + 14 * d), (LONG)(cy + 14 * d) };
	g.bar.Opacity((g.musicExpanded || g.expProg > 0.01f) ? (1.f - g.expProg) : 1.f);
	Log(L"trocar usuário no canto: %d,%d (ícones do Windows em %d..%d)", (int)cx, (int)cy, (int)options.left, (int)options.right);
}

// ---------------------------------------------------------------- Ctrl+Alt+Del estilo Mac (estado)
// A tela usa o estado do menu (itens, destaque, contagem): o logonframe.cpp a trata como o menu
namespace
{
	struct SecScreen
	{
		bool on = false;
		std::wstring glyph[8];
		std::wstring name;
		BYTE* photo = nullptr;   // BGRA opaco, de cima para baixo
		int photoW = 0, photoH = 0;
		RECT hit[8] = {};        // botões (janela); o último é o Cancelar
	} sec;
	void DrawSecurity();
}

// ---------------------------------------------------------------- menu de energia estilo Mac
// Vidro escuro com cantos de 10 pt, borda fina, sombra; itens em SF Pro 13; o item sob o mouse ganha a pílula
// azul do Mac. Não é modal: o gancho do mouse/teclado do logonframe.cpp encaminha cliques, movimento e teclas.
namespace
{
	void DrawMenu()
	{
		float d = g.d, W = (float)(g.menuRc.right - g.menuRc.left), H = (float)(g.menuRc.bottom - g.menuRc.top);
		float pad = 12 * d;  // margem da sombra em volta
		Draw(g.menuS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.18f), br.put());
			float r = 10 * d;
			// sombra suave (camadas)
			for (int i = 6; i >= 1; --i)
			{
				float s = i * 1.6f * d;
				br->SetColor(D2D1::ColorF(0, 0, 0, 0.035f));
				dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pad - s, pad - s + 3 * d, pad + W + s, pad + H + s + 3 * d), r + s, r + s), br.get());
			}
			D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(pad, pad, pad + W, pad + H), r, r);
			br->SetColor(D2D1::ColorF(0.13f, 0.13f, 0.15f, 0.86f));  // vidro escuro (vibrancy do Mac)
			dc->FillRoundedRectangle(box, br.get());
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.16f));
			dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pad + 0.5f, pad + 0.5f, pad + W - 0.5f, pad + H - 0.5f), r - 0.5f, r - 0.5f), br.get(), 1.f);
			for (int i = 0; i < g.menuCount; ++i)
			{
				float y = pad + g.menuRowY[i];
				if (i == g.menuHot)
				{
					br->SetColor(D2D1::ColorF(0.04f, 0.47f, 1.f, 1));  // azul de destaque do Mac
					dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pad + 5 * d, y, pad + W - 5 * d, y + g.menuRowH), 5 * d, 5 * d), br.get());
				}
				if (auto l = Layout(g.menuItems[i].c_str(), L"SF Pro Text", 13 * d, DWRITE_FONT_WEIGHT_REGULAR, W))
				{
					l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
					DWRITE_LINE_METRICS lm{};
					UINT32 n = 0;
					l->GetLineMetrics(&lm, 1, &n);
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.92f));
					dc->DrawTextLayout({ pad + 14 * d, y + (g.menuRowH - lm.height) / 2 }, l.get(), br.get());
				}
				if (i == g.menuSep)
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.14f));
					float sy = y + g.menuRowH + 4.5f * d;
					dc->DrawLine({ pad + 14 * d, sy }, { pad + W - 14 * d, sy }, br.get(), 1.f);
				}
			}
		});
	}
}

// abre o menu com o canto de cima à direita em 'anchor' (janela). sepAfter: separador depois desse item (-1 nenhum)
void MacCompMenu(const wchar_t* const* items, int n, int sepAfter, POINT anchor, bool centerX)
{
	if (!g.ok || n <= 0)
		return;
	sec.on = false;
	float d = g.d;
	g.menuCount = (std::min)(n, 8);
	g.menuSep = sepAfter;
	g.menuHot = -1;
	float wmax = 0;
	for (int i = 0; i < g.menuCount; ++i)
	{
		g.menuItems[i] = items[i];
		if (auto l = Layout(items[i], L"SF Pro Text", 13 * d, DWRITE_FONT_WEIGHT_REGULAR, 600 * d))
		{
			DWRITE_TEXT_METRICS tm{};
			l->GetMetrics(&tm);
			wmax = (std::max)(wmax, tm.width);
		}
	}
	g.menuRowH = 22 * d;
	float y = 5 * d;
	for (int i = 0; i < g.menuCount; ++i)
	{
		g.menuRowY[i] = y;
		y += g.menuRowH + (i == sepAfter ? 9 * d : 0);
	}
	float W = (std::max)(150 * d, wmax + 28 * d + 20 * d), H = y + 5 * d;
	RECT rc;
	GetClientRect(g.host, &rc);
	// centerX: centrado em anchor.x com o topo em anchor.y (Ctrl+Alt+Del); senão o canto de cima à direita em anchor
	LONG left = centerX ? (LONG)(anchor.x - W / 2) : (std::max)(8L, (std::min)((LONG)(anchor.x - W), rc.right - (LONG)W - 8));
	LONG top = centerX ? anchor.y : anchor.y + (LONG)(6 * d);
	g.menuRc = { left, top, left + (LONG)W, top + (LONG)H };
	float pad = 12 * d;
	g.menuS = NewSurface(W + 2 * pad, H + 2 * pad);
	if (!g.menu)
	{
		g.menu = g.compositor.CreateSpriteVisual();
		g.root.Children().InsertAtTop(g.menu);  // por cima de tudo
	}
	g.menu.Brush(g.compositor.CreateSurfaceBrush(g.menuS));
	g.menu.Size({ W + 2 * pad, H + 2 * pad });
	g.menu.Offset({ g.menuRc.left - pad, g.menuRc.top - pad, 0 });
	DrawMenu();
	g.menu.Opacity(1.f);
	Log(L"menu de energia aberto (%d itens)", g.menuCount);
}

bool MacCompMenuOpen() { return g.ok && g.menuCount > 0; }

void MacCompMenuClose()
{
	if (!g.ok || !g.menuCount)
		return;
	g.menuCount = 0;
	g.menuHot = -1;
	sec.on = false;
	if (g.menu)
		g.menu.Opacity(0.f);
}

// item sob o ponto (janela): 0..n-1, -1 dentro do menu mas fora de um item, -2 fora do menu
int MacCompMenuHit(POINT pt)
{
	if (!MacCompMenuOpen())
		return -2;
	if (sec.on)
	{
		for (int i = 0; i < g.menuCount; ++i)
			if (PtInRect(&sec.hit[i], pt))
				return i;
		return -2;
	}
	if (!PtInRect(&g.menuRc, pt))
		return -2;
	float y = (float)(pt.y - g.menuRc.top);
	for (int i = 0; i < g.menuCount; ++i)
		if (y >= g.menuRowY[i] && y < g.menuRowY[i] + g.menuRowH)
			return i;
	return -1;
}

void MacCompMenuSetHot(int i)
{
	if (!MacCompMenuOpen() || i == g.menuHot)
		return;
	g.menuHot = i;
	if (sec.on)
		DrawSecurity();
	else
		DrawMenu();
}

int MacCompMenuHot() { return MacCompMenuOpen() ? g.menuHot : -1; }
int MacCompMenuCount() { return MacCompMenuOpen() ? g.menuCount : 0; }

// ---------------------------------------------------------------- Ctrl+Alt+Del estilo Mac (tela)
// Tela inteira no lugar do menu do Windows: véu escuro por cima do papel (relógio e data continuam), foto e nome de
// quem está na sessão no centro, uma fileira de botões redondos de vidro com o SF Symbol de cada ação e o nome
// embaixo (como Repouso/Reiniciar/Desligar na janela de login do Mac) e o Cancelar em cápsula. Medidas em pt (d).
namespace
{
	struct SecGeo
	{
		float W, H, cx, avY, avR, nameY, rowY, r, step, labY, canY, canW, canH;
		int nb;
	};

	SecGeo SecLayout()
	{
		RECT rc;
		GetClientRect(g.host, &rc);
		float d = g.d;
		SecGeo k{};
		k.W = (float)rc.right;
		k.H = (float)rc.bottom;
		k.cx = k.W / 2;
		k.nb = g.menuCount - 1;  // o último é o Cancelar
		k.avR = 38 * d;
		k.avY = k.H * 0.43f;
		k.nameY = k.avY + k.avR + 20 * d;
		k.r = 27 * d;
		k.rowY = k.nameY + 34 * d + k.r;
		k.step = 124 * d;
		k.labY = k.rowY + k.r + 9 * d;
		k.canW = 112 * d;
		k.canH = 28 * d;
		k.canY = k.labY + 52 * d;
		return k;
	}

	com_ptr<IDWriteTextLayout> SecLabel(const wchar_t* s, float size, float boxW)
	{
		com_ptr<IDWriteTextFormat> tf;
		if (FAILED(g.dw->CreateTextFormat(L"SF Pro Text", nullptr, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, MacIdiomaLocale(), tf.put())))
			return nullptr;
		tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
		tf->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
		com_ptr<IDWriteTextLayout> l;
		g.dw->CreateTextLayout(s, (UINT32)wcslen(s), tf.get(), boxW, 4000, l.put());
		return l;
	}

	void DrawSecurity()
	{
		if (!g.menuS)
			return;
		SecGeo k = SecLayout();
		float d = g.d;
		Draw(g.menuS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.30f), br.put());
			dc->FillRectangle(D2D1::RectF(0, 0, k.W, k.H), br.get());  // véu

			// foto: a da sessão; senão a do bloco do usuário; senão o avatar cinza do Mac
			br->SetColor(D2D1::ColorF(0, 0, 0, 0.18f));
			dc->FillEllipse(D2D1::Ellipse({ k.cx, k.avY + 2 * d }, k.avR + 1 * d, k.avR + 1 * d), br.get());
			const BYTE* px = sec.photo;
			int pw = sec.photoW, ph = sec.photoH;
			if (!px && g.avatarPix)
			{
				px = g.avatarPix;
				pw = ph = g.avatarSize;
			}
			com_ptr<ID2D1Bitmap> bmp;
			if (px)
				dc->CreateBitmap(D2D1::SizeU(pw, ph), px, pw * 4,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), bmp.put());
			com_ptr<ID2D1BitmapBrush> bb;
			if (bmp)
				dc->CreateBitmapBrush(bmp.get(), D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
					D2D1_BITMAP_INTERPOLATION_MODE_LINEAR), bb.put());
			if (bb)
			{
				float side = (float)(std::min)(pw, ph), sc = 2 * k.avR / side;
				bb->SetTransform(D2D1::Matrix3x2F::Translation(-(pw - side) / 2, -(ph - side) / 2) *
					D2D1::Matrix3x2F::Scale(sc, sc) * D2D1::Matrix3x2F::Translation(k.cx - k.avR, k.avY - k.avR));
				dc->FillEllipse(D2D1::Ellipse({ k.cx, k.avY }, k.avR, k.avR), bb.get());
			}
			else
			{
				br->SetColor(D2D1::ColorF(0.62f, 0.62f, 0.66f, 1));
				dc->FillEllipse(D2D1::Ellipse({ k.cx, k.avY }, k.avR, k.avR), br.get());
				{ auto s = MacSimbolo(g.dw.get(), L"\xDBC0\xDE6A"); Text(dc, s.texto, s.familia, k.avR * 0.95f, DWRITE_FONT_WEIGHT_REGULAR, k.cx, k.avY + 2 * d, 0.95f, 4 * k.avR); }  // person.fill
			}
			if (!sec.name.empty())
				Text(dc, sec.name.c_str(), L"SF Pro Text", 15 * d, DWRITE_FONT_WEIGHT_BOLD, k.cx, k.nameY, 1.f, 600 * d);

			// fileira de botões redondos
			for (int i = 0; i < k.nb; ++i)
			{
				float x = k.cx + (i - (k.nb - 1) / 2.f) * k.step;
				bool hot = i == g.menuHot;
				br->SetColor(D2D1::ColorF(0, 0, 0, 0.10f));
				dc->FillEllipse(D2D1::Ellipse({ x, k.rowY + 1.5f * d }, k.r + 1 * d, k.r + 1 * d), br.get());
				br->SetColor(hot ? D2D1::ColorF(1, 1, 1, 0.36f) : D2D1::ColorF(0.10f, 0.10f, 0.12f, 0.34f));
				dc->FillEllipse(D2D1::Ellipse({ x, k.rowY }, k.r, k.r), br.get());
				br->SetColor(D2D1::ColorF(1, 1, 1, hot ? 0.10f : 0.14f));
				dc->FillEllipse(D2D1::Ellipse({ x, k.rowY }, k.r, k.r), br.get());
				br->SetColor(D2D1::ColorF(1, 1, 1, hot ? 0.45f : 0.20f));
				dc->DrawEllipse(D2D1::Ellipse({ x, k.rowY }, k.r - 0.5f, k.r - 0.5f), br.get(), 1.f);
				{ auto s = MacSimbolo(g.dw.get(), sec.glyph[i].c_str()); Text(dc, s.texto, s.familia, 21 * d, DWRITE_FONT_WEIGHT_REGULAR, x, k.rowY, 1.f, 4 * k.r); }
				if (auto l = SecLabel(g.menuItems[i].c_str(), 12 * d, k.step - 10 * d))
				{
					br->SetColor(D2D1::ColorF(0, 0, 0, 0.25f));
					dc->DrawTextLayout({ x - (k.step - 10 * d) / 2, k.labY + 1 * d }, l.get(), br.get());
					br->SetColor(D2D1::ColorF(1, 1, 1, hot ? 1.f : 0.90f));
					dc->DrawTextLayout({ x - (k.step - 10 * d) / 2, k.labY }, l.get(), br.get());
				}
			}

			// Cancelar
			int ci = g.menuCount - 1;
			D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(k.cx - k.canW / 2, k.canY, k.cx + k.canW / 2, k.canY + k.canH), k.canH / 2, k.canH / 2);
			br->SetColor(ci == g.menuHot ? D2D1::ColorF(1, 1, 1, 0.34f) : D2D1::ColorF(0.10f, 0.10f, 0.12f, 0.30f));
			dc->FillRoundedRectangle(rr, br.get());
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.14f));
			dc->FillRoundedRectangle(rr, br.get());
			br->SetColor(D2D1::ColorF(1, 1, 1, ci == g.menuHot ? 0.45f : 0.20f));
			dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(k.cx - k.canW / 2 + 0.5f, k.canY + 0.5f, k.cx + k.canW / 2 - 0.5f, k.canY + k.canH - 0.5f),
				k.canH / 2 - 0.5f, k.canH / 2 - 0.5f), br.get(), 1.f);
			Text(dc, g.menuItems[ci].c_str(), L"SF Pro Text", 13 * d, DWRITE_FONT_WEIGHT_MEDIUM, k.cx, k.canY + k.canH / 2, 1.f, k.canW * 2);
		});
	}
}

// abre a tela do Ctrl+Alt+Del: items[n-1] é o Cancelar; glyphs (SF Symbols) para os outros. photo: foto de quem está
// na sessão (pode ser nula: usa a do bloco do usuário ou o avatar cinza)
void MacCompSecurity(const wchar_t* const* items, const wchar_t* const* glyphs, int n, const wchar_t* name, HBITMAP photo)
{
	if (!g.ok || n <= 1)
		return;
	g.menuCount = (std::min)(n, 8);
	g.menuSep = -1;
	g.menuHot = -1;
	for (int i = 0; i < g.menuCount; ++i)
	{
		g.menuItems[i] = items[i];
		sec.glyph[i] = (i < g.menuCount - 1 && glyphs[i]) ? glyphs[i] : L"";
	}
	sec.name = name ? name : L"";
	free(sec.photo);
	sec.photo = nullptr;
	sec.photoW = sec.photoH = 0;
	BITMAP bm{};
	if (photo && GetObjectW(photo, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0)
	{
		BITMAPINFO bi{};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = bm.bmWidth;
		bi.bmiHeader.biHeight = -bm.bmHeight;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		sec.photo = (BYTE*)malloc((size_t)bm.bmWidth * bm.bmHeight * 4);
		HDC dcs = GetDC(nullptr);
		if (sec.photo && GetDIBits(dcs, photo, 0, bm.bmHeight, sec.photo, &bi, DIB_RGB_COLORS) == bm.bmHeight)
		{
			for (size_t i = 0; i < (size_t)bm.bmWidth * bm.bmHeight; ++i)
				sec.photo[i * 4 + 3] = 255;  // a foto da conta não tem alfa útil: opaca (o círculo recorta)
			sec.photoW = bm.bmWidth;
			sec.photoH = bm.bmHeight;
			// a foto padrão do Windows (pessoa cinza no fundo branco) vira o avatar cinza do Mac, como na tela de bloqueio
			int claro = 0, cor = 0, n = 0;
			for (int y = 0; y < 8; ++y)
				for (int x = 0; x < 8; ++x)
				{
					const BYTE* q = sec.photo + ((size_t)(bm.bmHeight * (2 * y + 1) / 16) * bm.bmWidth + bm.bmWidth * (2 * x + 1) / 16) * 4;
					int mx = (std::max)(q[0], (std::max)(q[1], q[2])), mn = (std::min)(q[0], (std::min)(q[1], q[2]));
					if (mx - mn > 18) ++cor;
					if (mn > 200) ++claro;
					++n;
				}
			if (cor == 0 && claro > n / 3)
			{
				free(sec.photo);
				sec.photo = nullptr;
				sec.photoW = sec.photoH = 0;
			}
		}
		else
		{
			free(sec.photo);
			sec.photo = nullptr;
		}
		ReleaseDC(nullptr, dcs);
	}
	SecGeo k = SecLayout();
	float d = g.d;
	for (int i = 0; i < k.nb; ++i)
	{
		float x = k.cx + (i - (k.nb - 1) / 2.f) * k.step;
		sec.hit[i] = { (LONG)(x - k.step / 2 + 4 * d), (LONG)(k.rowY - k.r - 4 * d), (LONG)(x + k.step / 2 - 4 * d), (LONG)(k.labY + 32 * d) };
	}
	sec.hit[g.menuCount - 1] = { (LONG)(k.cx - k.canW / 2), (LONG)k.canY, (LONG)(k.cx + k.canW / 2), (LONG)(k.canY + k.canH) };
	g.menuRc = { 0, 0, (LONG)k.W, (LONG)k.H };
	sec.on = true;
	g.musicVisible = false;
	if (g.music)
		g.music.Opacity(0.f);
	g.menuS = NewSurface(k.W, k.H);
	if (!g.menu)
	{
		g.menu = g.compositor.CreateSpriteVisual();
		g.root.Children().InsertAtTop(g.menu);
	}
	g.menu.Brush(g.compositor.CreateSurfaceBrush(g.menuS));
	g.menu.Size({ k.W, k.H });
	g.menu.Offset({ 0, 0, 0 });
	DrawSecurity();
	g.menu.Opacity(1.f);
	Log(L"Ctrl+Alt+Del: tela Mac com %d botões (%s, foto %dx%d)", k.nb, sec.name.c_str(), sec.photoW, sec.photoH);
}

// ---------------------------------------------------------------- aviso estilo Mac
// Painel de vidro escuro (cantos 16 pt) no centro: símbolo ⚠ (SF Symbols), título em negrito, texto menor e dois
// botões em cápsula lado a lado (Cancelar cinza; o de confirmar em azul). Quem espera a resposta é o logonframe.
namespace
{
	com_ptr<IDWriteTextLayout> WrapLayout(const wchar_t* s, float size, DWRITE_FONT_WEIGHT wt, float boxW)
	{
		com_ptr<IDWriteTextFormat> tf;
		if (FAILED(MacCreateTextFormatSF(g.dw.get(), L"SF Pro Text", wt, size, MacIdiomaLocale(), tf.put())))
			return nullptr;
		tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
		tf->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
		com_ptr<IDWriteTextLayout> l;
		g.dw->CreateTextLayout(s, (UINT32)wcslen(s), tf.get(), boxW, 4000, l.put());
		return l;
	}
}

void MacCompAlert(const wchar_t* title, const wchar_t* msg, const wchar_t* cancel, const wchar_t* ok)
{
	if (!g.ok)
		return;
	float d = g.d, W = 260 * d, pad = 16 * d, sh = 24 * d;  // sh: margem para a sombra
	auto lt = WrapLayout(title, 13 * d, DWRITE_FONT_WEIGHT_BOLD, W - 2 * pad);
	auto lm = WrapLayout(msg, 11 * d, DWRITE_FONT_WEIGHT_REGULAR, W - 2 * pad);
	DWRITE_TEXT_METRICS mt{}, mm{};
	if (lt) lt->GetMetrics(&mt);
	if (lm) lm->GetMetrics(&mm);
	float icon = 44 * d, btnH = 28 * d;
	float yIcon = pad + 4 * d, yTitle = yIcon + icon + 12 * d, yMsg = yTitle + mt.height + 6 * d;
	float yBtn = yMsg + mm.height + 18 * d, H = yBtn + btnH + pad;
	RECT rc;
	GetClientRect(g.host, &rc);
	float left = (rc.right - W) / 2, top = (rc.bottom - H) / 2 - 40 * d;
	float bw = (W - 2 * pad - 8 * d) / 2;
	g.alertBtn[0] = { (LONG)(left + pad), (LONG)(top + yBtn), (LONG)(left + pad + bw), (LONG)(top + yBtn + btnH) };
	g.alertBtn[1] = { (LONG)(left + pad + bw + 8 * d), (LONG)(top + yBtn), (LONG)(left + W - pad), (LONG)(top + yBtn + btnH) };
	g.alertS = NewSurface(W + 2 * sh, H + 2 * sh);
	Draw(g.alertS, [&](ID2D1DeviceContext* dc) {
		com_ptr<ID2D1SolidColorBrush> br;
		dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.04f), br.put());
		float r = 16 * d;
		for (int i = 10; i >= 1; --i)  // sombra
		{
			float s = i * 2.f * d;
			dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sh - s, sh - s + 6 * d, sh + W + s, sh + H + s + 6 * d), r + s, r + s), br.get());
		}
		br->SetColor(D2D1::ColorF(0.15f, 0.15f, 0.17f, 0.9f));
		dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sh, sh, sh + W, sh + H), r, r), br.get());
		br->SetColor(D2D1::ColorF(1, 1, 1, 0.16f));
		dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sh + 0.5f, sh + 0.5f, sh + W - 0.5f, sh + H - 0.5f), r - 0.5f, r - 0.5f), br.get(), 1.f);
		// exclamationmark.triangle.fill em amarelo do Mac
		auto simbAviso = MacSimbolo(g.dw.get(), L"\xDBC0\xDDFF");
		if (auto li = Layout(simbAviso.texto, simbAviso.familia, 36 * d, DWRITE_FONT_WEIGHT_REGULAR, W))
		{
			DWRITE_TEXT_METRICS m{};
			li->GetMetrics(&m);
			br->SetColor(D2D1::ColorF(1.f, 0.8f, 0.04f, 1));
			dc->DrawTextLayout({ sh, sh + yIcon + (icon - m.height) / 2 }, li.get(), br.get());
		}
		br->SetColor(D2D1::ColorF(1, 1, 1, 0.95f));
		if (lt) dc->DrawTextLayout({ sh + pad, sh + yTitle }, lt.get(), br.get());
		br->SetColor(D2D1::ColorF(1, 1, 1, 0.78f));
		if (lm) dc->DrawTextLayout({ sh + pad, sh + yMsg }, lm.get(), br.get());
		const wchar_t* lbl[2] = { cancel, ok };
		for (int i = 0; i < 2; ++i)
		{
			float x0 = sh + pad + i * (bw + 8 * d), y0 = sh + yBtn;
			D2D1_ROUNDED_RECT b = D2D1::RoundedRect(D2D1::RectF(x0, y0, x0 + bw, y0 + btnH), btnH / 2, btnH / 2);
			br->SetColor(i == 1 ? D2D1::ColorF(0.04f, 0.47f, 1.f, 1) : D2D1::ColorF(1, 1, 1, 0.16f));
			dc->FillRoundedRectangle(b, br.get());
			if (auto l = Layout(lbl[i], L"SF Pro Text", 13 * d, i == 1 ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR, bw))
			{
				DWRITE_LINE_METRICS lmx{};
				UINT32 n = 0;
				l->GetLineMetrics(&lmx, 1, &n);
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.96f));
				dc->DrawTextLayout({ x0, y0 + (btnH - lmx.height) / 2 }, l.get(), br.get());
			}
		}
	});
	if (!g.alert)
	{
		g.alert = g.compositor.CreateSpriteVisual();
		g.root.Children().InsertAtTop(g.alert);
	}
	g.alert.Brush(g.compositor.CreateSurfaceBrush(g.alertS));
	g.alert.Size({ W + 2 * sh, H + 2 * sh });
	g.alert.Offset({ left - sh, top - sh, 0 });
	g.alert.Opacity(1.f);
	g.alertOpen = true;
	Log(L"aviso aberto: %s", title);
}

bool MacCompAlertOpen() { return g.ok && g.alertOpen; }

void MacCompAlertClose()
{
	if (!g.ok || !g.alertOpen)
		return;
	g.alertOpen = false;
	if (g.alert)
		g.alert.Opacity(0.f);
}

// botão sob o ponto (janela): 0 Cancelar, 1 confirmar, -1 nenhum
int MacCompAlertHit(POINT pt)
{
	if (!MacCompAlertOpen())
		return -1;
	for (int i = 0; i < 2; ++i)
		if (PtInRect(&g.alertBtn[i], pt))
			return i;
	return -1;
}

// clique no Trocar Usuário do canto? (coordenadas da janela) -> 0 ou -1
int MacCompBarHit(POINT pt)
{
	if (!g.ok || g.barMask <= 0)
		return -1;
	for (int i = 0; i < 4; ++i)
		if (PtInRect(&g.barHit[i], pt))
			return i;
	return -1;
}

// ---------------------------------------------------------------- vídeo de fundo
namespace
{
	bool VideoOpen(const wchar_t* path)
	{
		static bool mfStarted = false;
		if (!mfStarted)
		{
			if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE)))
				return false;
			mfStarted = true;
		}
		g.reader = nullptr;
		com_ptr<IMFAttributes> attr;
		MFCreateAttributes(attr.put(), 2);
		attr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
		if (FAILED(MFCreateSourceReaderFromURL(path, attr.get(), g.reader.put())))
			return false;
		com_ptr<IMFMediaType> mt;
		MFCreateMediaType(mt.put());
		mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		mt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
		if (FAILED(g.reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, mt.get())))
			return false;
		com_ptr<IMFMediaType> cur;
		g.reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, cur.put());
		MFGetAttributeSize(cur.get(), MF_MT_FRAME_SIZE, &g.vw, &g.vh);
		return g.vw > 0 && g.vh > 0;
	}

	void VideoRestart()
	{
		PROPVARIANT pv;
		PropVariantInit(&pv);
		pv.vt = VT_I8;
		pv.hVal.QuadPart = 0;
		g.reader->SetCurrentPosition(GUID_NULL, pv);
		g.vTick0 = GetTickCount();
	}

	// desenha um quadro (RGB32 de baixo para cima ou de cima para baixo) cobrindo a tela
	void VideoPresent(IMFSample* sample)
	{
		com_ptr<IMFMediaBuffer> buf;
		if (FAILED(sample->ConvertToContiguousBuffer(buf.put())))
			return;
		BYTE* data = nullptr;
		DWORD len = 0;
		if (FAILED(buf->Lock(&data, nullptr, &len)))
			return;
		UINT stride = g.vw * 4;
		if (len >= stride * g.vh)
		{
			Draw(g.videoS, [&](ID2D1DeviceContext* dc) {
				com_ptr<ID2D1Bitmap> bmp;
				dc->CreateBitmap(D2D1::SizeU(g.vw, g.vh), data, stride,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), bmp.put());
				if (!bmp)
					return;
				auto sz = g.videoS.Size();
				float s = (std::max)(sz.Width / g.vw, sz.Height / g.vh);
				float w = g.vw * s, h = g.vh * s;
				dc->DrawBitmap(bmp.get(), D2D1::RectF((sz.Width - w) / 2, (sz.Height - h) / 2, (sz.Width + w) / 2, (sz.Height + h) / 2),
					1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
			});
		}
		buf->Unlock();
	}

	int g_vFrames = 0, g_vErr = 0, g_vHidden = 0;
	DWORD g_vLastLog = 0;
	HRESULT g_vLastHr = S_OK;
	VOID CALLBACK VideoTick(HWND, UINT, UINT_PTR, DWORD)
	{
		if (GetTickCount() - g_vLastLog > 5000)
		{
			g_vLastLog = GetTickCount();
			Log(L"vídeo: %d quadros, %d erros (último 0x%08X), %d ticks escondido", g_vFrames, g_vErr, (unsigned)g_vLastHr, g_vHidden);
		}
		if (!g.reader)
			return;
		if (!g.visible || (g.musicExpanded && g.expProg >= 0.99f))
		{
			++g_vHidden;
			return;
		}
		LONGLONG now = (LONGLONG)(GetTickCount() - g.vTick0) * 10000;  // 100 ns
		com_ptr<IMFSample> last;
		for (int i = 0; i < 4; ++i)  // pula quadros se estiver atrasado
		{
			DWORD flags = 0;
			LONGLONG ts = 0;
			com_ptr<IMFSample> smp;
			HRESULT hr = g.reader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, smp.put());
			if (FAILED(hr))
			{
				++g_vErr;
				g_vLastHr = hr;
				return;
			}
			if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
			{
				VideoRestart();
				break;
			}
			if (smp)
			{
				if (g.expArtPts0 < 0)
				{
					g.expArtPts0 = ts;
					g.expArtTick0 = GetTickCount();
					now = 0;
				}
				last = smp;
			}
			if (g.expArtPts0 >= 0 && (ts - g.expArtPts0) >= now)
				break;
		}
		if (last)
		{
			VideoPresent(last.get());
			++g_vFrames;
			++g.frames;
			void MacCompTryFadeIn(bool force);
			MacCompTryFadeIn(false);
		}
	}
}

// vídeo e camada do relógio do tamanho da janela (na criação a janela ainda podia estar sem tamanho)
static void EnsureFullSize()
{
	RECT rc;
	GetClientRect(g.host, &rc);
	float W = (float)rc.right, H = (float)rc.bottom;
	if (W <= 0 || H <= 0)
		return;
	auto sz = g.video.Size();
	if (sz.x == W && sz.y == H)
		return;
	Log(L"vídeo/camada: tamanho %.0fx%.0f -> %.0fx%.0f", sz.x, sz.y, W, H);
	g.videoS = NewSurface(W, H);
	g.video.Brush(g.compositor.CreateSurfaceBrush(g.videoS));
	g.video.Size({ W, H });
	g.topS = NewSurface(W, H);
	g.top.Brush(g.compositor.CreateSurfaceBrush(g.topS));
	g.top.Size({ W, H });
	g.limpoS = NewSurface(W, H);
	g.limpo.Brush(g.compositor.CreateSurfaceBrush(g.limpoS));
	g.limpo.Size({ W, H });
	g.black.Size({ W, H });
}

// liga o papel dinâmico (vídeo em loop) — caminho de um MP4 H.264; vazio desliga
void MacCompVideo(const wchar_t* path)
{
	if (!g.ok)
		return;
	EnsureFullSize();
	if (path && g.videoPath == path && g.reader)
		return;
	if (g.vTimer)
	{
		KillTimer(nullptr, g.vTimer);
		g.vTimer = 0;
	}
	g.reader = nullptr;
	g.videoPath = path ? path : L"";
	if (!path || !*path || !VideoOpen(path))
	{
		Log(L"vídeo de fundo: %s", path && *path ? L"não abriu" : L"desligado");
		g.video.Opacity(0.f);
		return;
	}
	{
		auto vs = g.video.Size();
		auto hs = g.host ? IsWindowVisible(g.host) : 0;
		Log(L"vídeo de fundo: %s (%ux%u), visual %.0fx%.0f, janela visível %d, filhos da raiz %d", path, g.vw, g.vh, vs.x, vs.y, hs, (int)g.root.Children().Count());
	}
	VideoRestart();
	VideoTick(nullptr, 0, 0, 0);
	g.video.Opacity(1.f);
	g.vTimer = SetTimer(nullptr, 0, 33, VideoTick);
}

// a imagem para onde a tela dissolve ao desbloquear: o papel sem relógio, data e teclado (macfundo.h, modo 3)
void MacCompLimpo(const BYTE* pbgra, int w, int h)
{
	if (!g.ok || !pbgra || w <= 0 || h <= 0)
		return;
	EnsureFullSize();
	Draw(g.limpoS, [&](ID2D1DeviceContext* dc) {
		com_ptr<ID2D1Bitmap> bmp;
		dc->CreateBitmap(D2D1::SizeU(w, h), pbgra, w * 4,
			D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), bmp.put());
		if (bmp)
			dc->DrawBitmap(bmp.get());
	});
	g.limpo.Opacity(0.f);
}

// saída do desbloqueio, como no macOS 27 (medido quadro a quadro num vídeo de um MacBook): aceita a senha, o
// bloco do usuário some na hora (~0,1 s) e o relógio, a data e o canto se dissolvem em ~0,45 s
void MacCompSaida()
{
	if (!g.ok)
		return;
	Log(L"saída: bloco some, relógio e data se dissolvem");
	g.musicExiting = true;
	g.musicVisible = false;
	g.musicAllowHoldPaused = false;
	g.musicScrubbing = false;
	g.musicVolDragging = false;
	if (g.musicEqTimer && g.host)
	{
		KillTimer(g.host, g.musicEqTimer);
		g.musicEqTimer = 0;
	}
	g.musicEqActive = false;
	ExpArtVideoStop();
	Animate(BlockOpacity, g.block.Opacity(), 0.f, 0, 100, 0);
	if (g.music)
		Animate(MusicOpacity, g.music.Opacity(), 0.f, 0, 100, 0);
	if (g.musicPop)
		g.musicPop.Opacity(0.f);
	if (g.musicExpanded || g.expProg > 0.01f)
	{
		g.expExiting = true;
		g.musicExpanded = false;
		g.expPinOpen = false;
		Animate(ExpExit, 0.f, 1.f, 0, 200, 1);
	}
	Animate(LimpoOpacity, 0.f, 1.f, 0, 200, 1);
	Animate(LimpoScale, 1.0f, 1.045f, 0, 210, 1);
}

// camada com relógio, data e ícones (fundo transparente, pré-multiplicado) por cima do vídeo
void MacCompTop(const BYTE* pbgra, int w, int h, bool show)
{
	if (!g.ok)
		return;
	EnsureFullSize();
	if (pbgra && w > 0 && h > 0)
		Draw(g.topS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1Bitmap> bmp;
			dc->CreateBitmap(D2D1::SizeU(w, h), pbgra, w * 4,
				D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), bmp.put());
			if (bmp)
				dc->DrawBitmap(bmp.get());
		});
	g.top.Opacity(show ? ((g.musicExpanded || g.expProg > 0.01f) ? (1.f - g.expProg) : 1.f) : 0.f);
}

// ---- cursor de texto piscando (como no Mac: 530 ms aceso, 530 ms apagado; reinicia aceso a cada tecla)
namespace
{
	void PlaceCaret()
	{
		float d = g.d, h = (float)(g.pillRc.bottom - g.pillRc.top);
		float x = g.dots > 0 ? 18 * d + (std::min)(g.dots, 16) * 11 * d - 4 * d : 15 * d;
		g.caret.Offset({ x, h / 2 - 7.5f * d, 0 });
	}
	VOID CALLBACK CaretTick(HWND, UINT, UINT_PTR, DWORD)
	{
		g.caretOn = !g.caretOn;
		g.caret.Opacity(g.revealed && g.caretOn ? 1.f : 0.f);
	}
}

void MacCompCaret(bool restart)
{
	if (!g.ok)
		return;
	PlaceCaret();
	if (!g.revealed)
	{
		g.caret.Opacity(0.f);
		if (g.caretTimer)
		{
			KillTimer(nullptr, g.caretTimer);
			g.caretTimer = 0;
		}
		return;
	}
	if (restart || !g.caretTimer)
	{
		g.caretOn = true;
		g.caret.Opacity(1.f);
		if (g.caretTimer)
			KillTimer(nullptr, g.caretTimer);
		g.caretTimer = SetTimer(nullptr, 0, 530, CaretTick);
	}
}

// desligar/reiniciar (como no Mac): relógio, foto e fundo somem num escurecer suave até ficar preto
// a tela está sendo montada/refeita (fundo, lista). As animações são por quadro nesta mesma thread; no PC
// (3440x1440) o Windows refaz a tela logo depois de ela abrir (375 ms + 141 ms de fundo) e uma animação nesse
// meio para e pula. Esperar tudo assentar para tirar o preto deixava ~1,5 s de tela preta, então: o preto sai
// logo e curto (o papel e o relógio já estão prontos) e a foto, o nome e a pílula entram depois, quando assenta.
static ULONGLONG g_ocupadoAte = 0;
static ULONGLONG g_entradaAte = 0;
// a lista de usuários já foi montada nesta tela: no PC o Windows a entrega ~10 ms depois de a tela abrir e montar
// as fotos e nomes leva 350 ms na mesma thread; o fade de entrada que começasse antes parava no meio
static bool g_listaPronta = false;
void MacCompListaPronta()
{
	if (g_listaPronta)
		return;
	g_listaPronta = true;
	MacCompTryFadeIn(false);
}  // até quando o bloco ainda entra com fade (a tela acabou de abrir)
void MacCompOcupado()
{
	g_ocupadoAte = GetTickCount64() + 180;  // entre um pedaço e outro da montagem o Windows leva até ~150 ms (PC)
}

// o fade de entrada (saída do preto) está andando: quem pode esperar (remontar o fundo) espera ele terminar
bool MacCompEntrando()
{
	for (auto& t : g_tw)
		if (t.on && t.prop == BlackOpacity && t.to == 0.f)
			return true;
	return false;
}

// o bloco (foto, nome, pílula) apareceu logo depois de a tela abrir: entra com fade quando a tela assentar
bool MacCompBlocoEntra()
{
	ULONGLONG agora = GetTickCount64();
	if (!g.ok || agora > g_entradaAte)
		return false;
	g.block.Opacity(0.f);
	Animate(BlockOpacity, 0.f, 1.f, g_ocupadoAte > agora ? (int)(g_ocupadoAte - agora) : 0, 350, 2);
	return true;
}

void MacCompTryFadeIn(bool force)
{
	if (!g.ok || !g.wantIn)
		return;
	bool videoOk = !g.reader || g.frames > 0;
	if (!videoOk && !force)
		return;
	if (!force && !g_listaPronta && g.black.Opacity() > 0.5f)
		return;  // espera a lista (MacCompListaPronta) ou o tempo-limite de 2 s
	g.wantIn = false;
	if (g.black.Opacity() > 0.5f)
	{
		g_entradaAte = GetTickCount64() + 4000;
		if (g.visible)  // o bloco já está na tela: entra junto, depois de assentar
		{
			g.block.Opacity(0.f);
			ULONGLONG agora = GetTickCount64();
			Animate(BlockOpacity, 0.f, 1.f, g_ocupadoAte > agora ? (int)(g_ocupadoAte - agora) : 0, 350, 2);
		}
	}
	if (g.inTimer)
	{
		KillTimer(nullptr, g.inTimer);
		g.inTimer = 0;
	}
	Log(L"fade in (%s)", force ? L"tempo esgotado" : L"pronto");
	// macOS 27: a tela de bloqueio entra num dissolver de ~0,45 s (medido no vídeo); antes 120 ms + 650 ms
	// curto: termina antes de o Windows refazer a tela (no PC isso vem ~170 ms depois de ela abrir)
	Animate(BlackOpacity, g.black.Opacity(), 0.f, 0, 250, 2);
	if (g.limpo)
		g.limpo.Opacity(0.f);  // tela nova: o relógio volta
}

// on: desligar/reiniciar escurece; off: tela nova — aparece com fade quando o vídeo tiver o 1º quadro (até 2 s)
void MacCompFadeBlack(bool on)
{
	if (!g.ok)
		return;
	if (on)
	{
		g.wantIn = false;
		Animate(BlackOpacity, g.black.Opacity(), 1.f, 0, 700, 2);
		return;
	}
	// Windows refaz a lista de credenciais a cada ~31 s com a tela já visível; não reiniciar mídia/capa expandida nesses ciclos.
	bool fromBlack = (g.black.Opacity() > 0.15f) || HasTween(BlackOpacity) || g.wantIn || g.musicExiting || g.expExiting;
	if (!fromBlack)
		return;
	g.musicExiting = false;
	g.musicAllowHoldPaused = false;
	g.expExiting = false;
	g.musicExpanded = false;
	g.expPinOpen = false;
	g.expPopMode = 0;
	g.expProg = 0.f;
	g.expPinProg = 0.f;
	StopTween(ExpT);
	StopTween(ExpPinT);
	StopTween(ExpPauseScale);
	StopTween(ExpExit);
	ExpArtVideoStop();
	if (g.limpo) { g.limpo.Scale({ 1.f, 1.f, 1.f }); g.limpo.Opacity(0.f); }
	if (g.expBg) { g.expBg.CenterPoint({ 0.f, 0.f, 0.f }); g.expBg.Scale({ 1.f, 1.f, 1.f }); g.expBg.Opacity(0.f); }
	if (g.expArt) { g.expArt.CenterPoint({ 0.f, 0.f, 0.f }); g.expArt.Scale({ 1.f, 1.f, 1.f }); g.expArt.Opacity(0.f); }
	if (g.expTop) { g.expTop.Scale({ 1.f, 1.f, 1.f }); g.expTop.Opacity(0.f); }
	if (g.expPanel) { g.expPanel.Scale({ 1.f, 1.f, 1.f }); g.expPanel.Opacity(0.f); }
	if (g.expBot) { g.expBot.Scale({ 1.f, 1.f, 1.f }); g.expBot.Opacity(0.f); }
	if (g.expPop) { g.expPop.Scale({ 1.f, 1.f, 1.f }); g.expPop.Opacity(0.f); }
	if (g.expPin) { g.expPin.Scale({ 1.f, 1.f, 1.f }); g.expPin.Opacity(0.f); }
	if (g.top) g.top.Opacity(1.f);
	if (g.bar && (g.barMask & 1)) g.bar.Opacity(1.f);
	if (g.music && g.musicVisible) g.music.Opacity(1.f);
	if (g.block && g.visible) g.block.Opacity(1.f);
	g.wantIn = true;
	if (g.black.Opacity() > 0.5f)
		MacCompOcupado();  // tela entrando: o Windows costuma refazer a lista logo em seguida, espera assentar
	if (g.inTimer)
		KillTimer(nullptr, g.inTimer);
	g.inTimer = SetTimer(nullptr, 0, 2000, [](HWND, UINT, UINT_PTR, DWORD) { MacCompTryFadeIn(true); });
	MacCompTryFadeIn(false);
}







// ---------------------------------------------------------------- reprodutor de música WacOS Liquid Glass (100% réplica da referência)
namespace
{
	static constexpr UINT32 WACOS_MEDIA_MAGIC = 0x57414D44;  // 'WAMD'
	static constexpr UINT32 WACOS_MEDIA_VER = 4;
	static constexpr int WACOS_MEDIA_MAX_STR = 128;
	static constexpr int WACOS_MEDIA_MAX_ART = 600;
	static constexpr int WACOS_MEDIA_MAX_DEVS = 4;
	static constexpr int WACOS_MEDIA_DEV_STR = 48;
	static constexpr int WACOS_MEDIA_ANIM_PATH = 260;

	struct WacOSAuthMediaCmd
	{
		volatile UINT32 seq;
		UINT32 cmd;
		UINT32 arg;
		volatile UINT32 ack;
	};
	static_assert(sizeof(WacOSAuthMediaCmd) == 16, "cmd size");

	struct WacOSAuthMediaState
	{
		UINT32 seq;
		UINT32 magic;
		UINT32 version;
		UINT32 has;
		UINT32 playing;
		UINT32 tint_rgb;
		UINT32 pos_ms;
		UINT32 len_ms;
		ULONGLONG updated_tick_ms;
		UINT32 art_gen;
		UINT32 art_w;
		UINT32 art_h;
		UINT32 reserved;
		WCHAR title[WACOS_MEDIA_MAX_STR];
		WCHAR artist[WACOS_MEDIA_MAX_STR];
		WCHAR album[WACOS_MEDIA_MAX_STR];
		BYTE art_pbgra[WACOS_MEDIA_MAX_ART * WACOS_MEDIA_MAX_ART * 4];
		UINT32 dev_count;
		UINT32 active_dev;
		WCHAR dev_names[WACOS_MEDIA_MAX_DEVS][WACOS_MEDIA_DEV_STR];
		BYTE eq_bars[8];
		UINT32 anim_gen;
		WCHAR anim_path[WACOS_MEDIA_ANIM_PATH];
	};
	static_assert(offsetof(WacOSAuthMediaState, seq) == 0, "seq offset");
	static_assert(offsetof(WacOSAuthMediaState, updated_tick_ms) == 32, "tick offset");
	static_assert(offsetof(WacOSAuthMediaState, title) == 56, "title offset");
	static_assert(offsetof(WacOSAuthMediaState, artist) == 312, "artist offset");
	static_assert(offsetof(WacOSAuthMediaState, album) == 568, "album offset");
	static_assert(offsetof(WacOSAuthMediaState, art_pbgra) == 824, "art offset");
	static_assert(offsetof(WacOSAuthMediaState, dev_count) == 1440824, "dev_count offset");
	static_assert(offsetof(WacOSAuthMediaState, active_dev) == 1440828, "active_dev offset");
	static_assert(offsetof(WacOSAuthMediaState, dev_names) == 1440832, "dev_names offset");
	static_assert(offsetof(WacOSAuthMediaState, eq_bars) == 1441216, "eq offset");
	static_assert(offsetof(WacOSAuthMediaState, anim_gen) == 1441224, "anim_gen offset");
	static_assert(offsetof(WacOSAuthMediaState, anim_path) == 1441228, "anim_path offset");
	static_assert(sizeof(WacOSAuthMediaState) == 1441752, "shm size");

	void FormatTrackTime(UINT32 ms, bool remaining, wchar_t* out, size_t n)
	{
		UINT32 s = ms / 1000;
		UINT32 h = s / 3600;
		UINT32 m = (s % 3600) / 60;
		UINT32 sec = s % 60;
		if (h > 0)
			swprintf_s(out, n, L"%s%u:%02u:%02u", remaining ? L"-" : L"", h, m, sec);
		else
			swprintf_s(out, n, L"%s%u:%02u", remaining ? L"-" : L"", m, sec);
	}

	com_ptr<IDWriteTextLayout> EllipsisLayout(const wchar_t* text, float size, DWRITE_FONT_WEIGHT wt, float maxW)
	{
		com_ptr<IDWriteTextFormat> tf;
		if (!g.dw || FAILED(MacCreateTextFormatSF(g.dw.get(), L"SF Pro Text", wt, size, MacIdiomaLocale(), tf.put())))
			return nullptr;
		tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
		tf->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
		com_ptr<IDWriteInlineObject> trim;
		if (SUCCEEDED(g.dw->CreateEllipsisTrimmingSign(tf.get(), trim.put())))
		{
			DWRITE_TRIMMING tr{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
			tf->SetTrimming(&tr, trim.get());
		}
		com_ptr<IDWriteTextLayout> l;
		g.dw->CreateTextLayout(text, (UINT32)wcslen(text), tf.get(), (std::max)(1.f, maxW), size * 2.f, l.put());
		return l;
	}

	void DrawHeartIcon(ID2D1DeviceContext* dc, float cx, float cy, float d, bool filled, ID2D1Brush* br)
	{
		com_ptr<ID2D1PathGeometry> geo;
		com_ptr<ID2D1GeometrySink> sink;
		if (SUCCEEDED(g.d2d->CreatePathGeometry(geo.put())) && SUCCEEDED(geo->Open(sink.put())))
		{
			float s = d * 1.05f;
			sink->BeginFigure({ cx, cy + 5.6f * s }, filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
			sink->AddBezier(D2D1::BezierSegment(
				{ cx - 2.4f * s, cy + 3.6f * s },
				{ cx - 6.8f * s, cy + 0.8f * s },
				{ cx - 6.8f * s, cy - 2.3f * s }));
			sink->AddBezier(D2D1::BezierSegment(
				{ cx - 6.8f * s, cy - 4.7f * s },
				{ cx - 4.8f * s, cy - 6.2f * s },
				{ cx - 2.8f * s, cy - 6.2f * s }));
			sink->AddBezier(D2D1::BezierSegment(
				{ cx - 1.3f * s, cy - 6.2f * s },
				{ cx - 0.3f * s, cy - 5.2f * s },
				{ cx, cy - 4.0f * s }));
			sink->AddBezier(D2D1::BezierSegment(
				{ cx + 0.3f * s, cy - 5.2f * s },
				{ cx + 1.3f * s, cy - 6.2f * s },
				{ cx + 2.8f * s, cy - 6.2f * s }));
			sink->AddBezier(D2D1::BezierSegment(
				{ cx + 4.8f * s, cy - 6.2f * s },
				{ cx + 6.8f * s, cy - 4.7f * s },
				{ cx + 6.8f * s, cy - 2.3f * s }));
			sink->AddBezier(D2D1::BezierSegment(
				{ cx + 6.8f * s, cy + 0.8f * s },
				{ cx + 2.4f * s, cy + 3.6f * s },
				{ cx, cy + 5.6f * s }));
			sink->EndFigure(D2D1_FIGURE_END_CLOSED);
			if (SUCCEEDED(sink->Close()))
			{
				if (filled)
					dc->FillGeometry(geo.get(), br);
				else
					dc->DrawGeometry(geo.get(), br, 1.35f * d);
			}
		}
	}

	void DrawAirPlayIcon(ID2D1DeviceContext* dc, float cx, float cy, float d, ID2D1Brush* br)
	{
		D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(cx - 6.0f * d, cy - 4.8f * d, cx + 6.0f * d, cy + 3.2f * d), 1.6f * d, 1.6f * d);
		dc->DrawRoundedRectangle(rr, br, 1.3f * d);
		com_ptr<ID2D1PathGeometry> geo;
		com_ptr<ID2D1GeometrySink> sink;
		if (SUCCEEDED(g.d2d->CreatePathGeometry(geo.put())) && SUCCEEDED(geo->Open(sink.put())))
		{
			sink->BeginFigure({ cx - 3.4f * d, cy + 5.4f * d }, D2D1_FIGURE_BEGIN_FILLED);
			sink->AddLine({ cx, cy + 1.2f * d });
			sink->AddLine({ cx + 3.4f * d, cy + 5.4f * d });
			sink->EndFigure(D2D1_FIGURE_END_CLOSED);
			if (SUCCEEDED(sink->Close()))
				dc->FillGeometry(geo.get(), br);
		}
	}

	void DrawTransportIcon(ID2D1DeviceContext* dc, int idx, bool playing, float cx, float cy, float s, ID2D1Brush* br)
	{
		if (idx == 1 && playing)
		{
			float bw = 4.2f * s, bh = 15.0f * s, gap = 3.8f * s;
			dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - gap / 2 - bw, cy - bh / 2, cx - gap / 2, cy + bh / 2), 1.3f * s, 1.3f * s), br);
			dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + gap / 2, cy - bh / 2, cx + gap / 2 + bw, cy + bh / 2), 1.3f * s, 1.3f * s), br);
			return;
		}
		if (idx == 1)
		{
			com_ptr<ID2D1PathGeometry> geo;
			com_ptr<ID2D1GeometrySink> sink;
			if (SUCCEEDED(g.d2d->CreatePathGeometry(geo.put())) && SUCCEEDED(geo->Open(sink.put())))
			{
				float ox = cx + 1.2f * s, h = 7.4f * s, w = 6.2f * s;
				sink->BeginFigure({ ox - w + 0.5f * s, cy - h }, D2D1_FIGURE_BEGIN_FILLED);
				sink->AddLine({ ox + w, cy });
				sink->AddLine({ ox - w + 0.5f * s, cy + h });
				sink->EndFigure(D2D1_FIGURE_END_CLOSED);
				if (SUCCEEDED(sink->Close()))
					dc->FillGeometry(geo.get(), br);
			}
			return;
		}
		float dir = (idx == 0) ? -1.f : 1.f;
		float tw = 6.6f * s, th = 5.0f * s;
		for (int t = 0; t < 2; ++t)
		{
			float shift = (t == 0 ? -3.1f : 3.1f) * s;
			float xTip = cx + shift + dir * (tw * 0.5f);
			float xBase = cx + shift - dir * (tw * 0.5f);
			com_ptr<ID2D1PathGeometry> geo;
			com_ptr<ID2D1GeometrySink> sink;
			if (SUCCEEDED(g.d2d->CreatePathGeometry(geo.put())) && SUCCEEDED(geo->Open(sink.put())))
			{
				sink->BeginFigure({ xBase, cy - th }, D2D1_FIGURE_BEGIN_FILLED);
				sink->AddLine({ xTip, cy });
				sink->AddLine({ xBase, cy + th });
				sink->EndFigure(D2D1_FIGURE_END_CLOSED);
				if (SUCCEEDED(sink->Close()))
					dc->FillGeometry(geo.get(), br);
			}
		}
	}

	void DrawNoteGlyph(ID2D1DeviceContext* dc, float cx, float cy, float s, ID2D1Brush* br)
	{
		dc->FillEllipse(D2D1::Ellipse({ cx - 3.0f * s, cy + 4.5f * s }, 3.0f * s, 2.3f * s), br);
		dc->FillEllipse(D2D1::Ellipse({ cx + 4.5f * s, cy + 3.5f * s }, 3.0f * s, 2.3f * s), br);
		dc->FillRectangle(D2D1::RectF(cx - 1.3f * s, cy - 6.5f * s, cx + 0.2f * s, cy + 4.5f * s), br);
		dc->FillRectangle(D2D1::RectF(cx + 6.2f * s, cy - 8.0f * s, cx + 7.7f * s, cy + 3.5f * s), br);
		com_ptr<ID2D1PathGeometry> geo;
		com_ptr<ID2D1GeometrySink> sink;
		if (SUCCEEDED(g.d2d->CreatePathGeometry(geo.put())) && SUCCEEDED(geo->Open(sink.put())))
		{
			sink->BeginFigure({ cx - 1.3f * s, cy - 6.5f * s }, D2D1_FIGURE_BEGIN_FILLED);
			sink->AddLine({ cx + 7.7f * s, cy - 8.2f * s });
			sink->AddLine({ cx + 7.7f * s, cy - 5.2f * s });
			sink->AddLine({ cx - 1.3f * s, cy - 3.5f * s });
			sink->EndFigure(D2D1_FIGURE_END_CLOSED);
			if (SUCCEEDED(sink->Close()))
				dc->FillGeometry(geo.get(), br);
		}
	}

	UINT32 CurrentMusicPosMs()
	{
		UINT32 cur = g.musicPosMs;
		if (g.musicPlaying && g.musicLenMs > 0 && g.musicTickMs > 0)
		{
			ULONGLONG now = GetTickCount64();
			ULONGLONG dt = (now > g.musicTickMs) ? (now - g.musicTickMs) : 0;
			if (dt < 300000ULL)
				cur = (UINT32)(std::min)((ULONGLONG)g.musicLenMs, (ULONGLONG)g.musicPosMs + dt);
		}
		return cur;
	}

	void DrawMusicBase()
	{
		if (!g.ok || !g.musicS || IsRectEmpty(&g.musicRc))
			return;
		float d = g.d;
		float W = (float)(g.musicRc.right - g.musicRc.left);
		float H = (float)(g.musicRc.bottom - g.musicRc.top);
		float pad = 16 * d;
		float rad = 24 * d;

		if (!g.musicDirty && g.musicBasePlaying == g.musicPlaying && g.musicBaseArtHot == g.musicArtHot
			&& fabsf(g.musicDrawnW - W) < 0.5f && fabsf(g.musicDrawnH - H) < 0.5f)
			return;

		g.musicDirty = false;
		g.musicBasePlaying = g.musicPlaying;
		g.musicBaseArtHot = g.musicArtHot;
		g.musicDrawnW = W;
		g.musicDrawnH = H;

		float tr = ((g.musicTintRgb >> 16) & 0xFF) / 255.f;
		float tg = ((g.musicTintRgb >> 8) & 0xFF) / 255.f;
		float tb = (g.musicTintRgb & 0xFF) / 255.f;
		bool hasArt = g.musicArtW > 0 && g.musicArtH > 0 && !g.musicArtPix.empty();

		Draw(g.musicS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.05f), br.put());

			br->SetColor(D2D1::ColorF(0, 0, 0, 0.045f));
			dc->FillRoundedRectangle(D2D1::RoundedRect(
				D2D1::RectF(pad - 3 * d, pad + 1 * d, pad + W + 3 * d, pad + H + 7 * d), rad + 3 * d, rad + 3 * d), br.get());
			br->SetColor(D2D1::ColorF(0, 0, 0, 0.06f));
			dc->FillRoundedRectangle(D2D1::RoundedRect(
				D2D1::RectF(pad - 1 * d, pad + 1 * d, pad + W + 1 * d, pad + H + 3.5f * d), rad + 1 * d, rad + 1 * d), br.get());

			D2D1_ROUNDED_RECT card = D2D1::RoundedRect(D2D1::RectF(pad, pad, pad + W, pad + H), rad, rad);
			com_ptr<ID2D1RoundedRectangleGeometry> clipGeo;
			bool clipped = SUCCEEDED(g.d2d->CreateRoundedRectangleGeometry(card, clipGeo.put()));
			if (clipped)
				dc->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), clipGeo.get()), nullptr);

			bool hasGlass = !g.musicGlassPix.empty() && g.musicGlassW > 0 && g.musicGlassH > 0;
			if (hasGlass)
			{
				com_ptr<ID2D1Bitmap> glass;
				dc->CreateBitmap(D2D1::SizeU(g.musicGlassW, g.musicGlassH), g.musicGlassPix.data(), g.musicGlassW * 4,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), glass.put());
				if (glass)
					dc->DrawBitmap(glass.get(), D2D1::RectF(pad, pad, pad + W, pad + H), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
			}

			// leve brilho da capa sem cobrir o Liquid Glass cristalino (g.musicGlassPix já traz F=1 + lente + borda especular)
			if (!hasGlass)
			{
				br->SetColor(D2D1::ColorF(0.05f, 0.06f, 0.10f, 0.28f));
				dc->FillRectangle(D2D1::RectF(pad, pad, pad + W, pad + H), br.get());
			}
			{
				D2D1_GRADIENT_STOP gs[2] = {
					{ 0.f, D2D1::ColorF(tr, tg, tb, hasArt ? 0.06f : 0.03f) },
					{ 1.f, D2D1::ColorF(tr * 0.5f, tg * 0.5f, tb * 0.5f, 0.0f) },
				};
				com_ptr<ID2D1GradientStopCollection> gsc;
				com_ptr<ID2D1RadialGradientBrush> rgb;
				if (SUCCEEDED(dc->CreateGradientStopCollection(gs, 2, gsc.put())) &&
					SUCCEEDED(dc->CreateRadialGradientBrush(
						D2D1::RadialGradientBrushProperties({ pad + 38 * d, pad + 34 * d }, { 0, 0 }, W * 0.55f, H * 0.85f),
						gsc.get(), rgb.put())))
				{
					dc->FillRectangle(D2D1::RectF(pad, pad, pad + W, pad + H), rgb.get());
				}
			}

			if (clipped)
				dc->PopLayer();

			if (!hasGlass)
			{
				D2D1_GRADIENT_STOP gs[3] = {
					{ 0.f, D2D1::ColorF(1, 1, 1, 0.48f) },
					{ 0.52f, D2D1::ColorF(1, 1, 1, 0.14f) },
					{ 1.f, D2D1::ColorF(1, 1, 1, 0.28f) },
				};
				com_ptr<ID2D1GradientStopCollection> gsc;
				com_ptr<ID2D1LinearGradientBrush> bbr;
				if (SUCCEEDED(dc->CreateGradientStopCollection(gs, 3, gsc.put())) &&
					SUCCEEDED(dc->CreateLinearGradientBrush(
						D2D1::LinearGradientBrushProperties({ pad, pad }, { pad + W, pad + H }), gsc.get(), bbr.put())))
				{
					dc->DrawRoundedRectangle(D2D1::RoundedRect(
						D2D1::RectF(pad + 0.5f, pad + 0.5f, pad + W - 0.5f, pad + H - 0.5f), rad - 0.5f, rad - 0.5f), bbr.get(), 1.f);
				}
			}

			// Linha 1: capa 44x44 + título/artista + waveform de 6 barrinhas coloridas à direita
			float artSz = 44 * d, artX = pad + 16 * d, artY = pad + 14 * d, artRad = 9 * d;
			g.musicArtRc = {
				g.musicRc.left + (LONG)lroundf(16 * d),
				g.musicRc.top + (LONG)lroundf(14 * d),
				g.musicRc.left + (LONG)lroundf(60 * d),
				g.musicRc.top + (LONG)lroundf(58 * d),
			};
			D2D1_RECT_F artRc = D2D1::RectF(artX, artY, artX + artSz, artY + artSz);
			br->SetColor(D2D1::ColorF(0, 0, 0, 0.14f));
			dc->FillRoundedRectangle(D2D1::RoundedRect(
				D2D1::RectF(artX, artY + 2 * d, artX + artSz, artY + artSz + 2 * d), artRad, artRad), br.get());

			com_ptr<ID2D1RoundedRectangleGeometry> artClip;
			bool hasArtClip = SUCCEEDED(g.d2d->CreateRoundedRectangleGeometry(D2D1::RoundedRect(artRc, artRad, artRad), artClip.put()));
			if (hasArtClip)
				dc->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), artClip.get()), nullptr);
			if (hasArt)
			{
				com_ptr<ID2D1Bitmap> art;
				dc->CreateBitmap(D2D1::SizeU(g.musicArtW, g.musicArtH), g.musicArtPix.data(), g.musicArtW * 4,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), art.put());
				if (art)
					dc->DrawBitmap(art.get(), artRc, 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
			}
			else
			{
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.14f));
				dc->FillRectangle(artRc, br.get());
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.90f));
				DrawNoteGlyph(dc, artX + artSz / 2, artY + artSz / 2, d * 0.95f, br.get());
			}
			if (hasArtClip)
				dc->PopLayer();
			br->SetColor(D2D1::ColorF(1, 1, 1, g.musicArtHot ? 0.48f : 0.18f));
			dc->DrawRoundedRectangle(D2D1::RoundedRect(
				D2D1::RectF(artX + 0.5f, artY + 0.5f, artX + artSz - 0.5f, artY + artSz - 0.5f), artRad - 0.5f, artRad - 0.5f), br.get(), g.musicArtHot ? 1.4f : 1.f);

			float tx = artX + artSz + 12 * d;
			float eqReserve = 34 * d;
			float tw = (pad + W - 16 * d - eqReserve) - tx;
			if (!g.musicTitle.empty())
			{
				if (auto l = EllipsisLayout(g.musicTitle.c_str(), 14.f * d, DWRITE_FONT_WEIGHT_SEMI_BOLD, tw))
				{
					float ty = artY + (g.musicArtist.empty() ? 13 * d : 3 * d);
					br->SetColor(D2D1::ColorF(0, 0, 0, 0.24f));
					dc->DrawTextLayout({ tx, ty + 1 * d }, l.get(), br.get());
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.98f));
					dc->DrawTextLayout({ tx, ty }, l.get(), br.get());
				}
			}
			if (!g.musicArtist.empty())
			{
				if (auto l = EllipsisLayout(g.musicArtist.c_str(), 12.5f * d, DWRITE_FONT_WEIGHT_REGULAR, tw))
				{
					br->SetColor(D2D1::ColorF(0, 0, 0, 0.20f));
					dc->DrawTextLayout({ tx, artY + 24 * d }, l.get(), br.get());
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.72f));
					dc->DrawTextLayout({ tx, artY + 23 * d }, l.get(), br.get());
				}
			}

		});
	}

	void DrawMusicEq()
	{
		if (!g.ok || !g.musicEqS || IsRectEmpty(&g.musicRc))
			return;
		float d = g.d;
		float tr = ((g.musicTintRgb >> 16) & 0xFF) / 255.f;
		float tg = ((g.musicTintRgb >> 8) & 0xFF) / 255.f;
		float tb = (g.musicTintRgb & 0xFF) / 255.f;
		g.musicEqDirty = false;
		Draw(g.musicEqS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.38f), br.put());
			float eqMid = 10.f * d;
			for (int i = 0; i < 6; ++i)
			{
				float bh = g.musicEqCur[i] * d;
				float bw = 2.0f * d;
				float bx = 1.0f * d + i * 3.6f * d;
				if (g.musicPlaying)
				{
					float boost = (std::min)(1.0f, (std::max)(0.0f, (g.musicEqCur[i] - 3.5f) / 12.0f));
					float rC = (tr * 0.55f + 0.45f) * (1.f - 0.35f * boost) + 0.35f * boost;
					float gC = (tg * 0.40f + 0.42f) * (1.f - 0.35f * boost) + 0.35f * boost;
					float bC = (tb * 0.40f + 0.42f) * (1.f - 0.35f * boost) + 0.35f * boost;
					br->SetColor(D2D1::ColorF(rC, gC, bC, 0.96f));
				}
				else
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.38f));
				dc->FillRoundedRectangle(D2D1::RoundedRect(
					D2D1::RectF(bx, eqMid - bh * 0.5f, bx + bw, eqMid + bh * 0.5f), 1.0f * d, 1.0f * d), br.get());
			}
		});
	}

	void DrawSpeakerIcon(ID2D1DeviceContext* dc, float cx, float cy, float d, bool muted, ID2D1Brush* br)
	{
		com_ptr<ID2D1PathGeometry> geo;
		com_ptr<ID2D1GeometrySink> sink;
		if (SUCCEEDED(g.d2d->CreatePathGeometry(geo.put())) && SUCCEEDED(geo->Open(sink.put())))
		{
			sink->BeginFigure({ cx - 6.0f * d, cy - 2.4f * d }, D2D1_FIGURE_BEGIN_FILLED);
			sink->AddLine({ cx - 3.0f * d, cy - 2.4f * d });
			sink->AddLine({ cx + 0.6f * d, cy - 5.2f * d });
			sink->AddLine({ cx + 0.6f * d, cy + 5.2f * d });
			sink->AddLine({ cx - 3.0f * d, cy + 2.4f * d });
			sink->AddLine({ cx - 6.0f * d, cy + 2.4f * d });
			sink->EndFigure(D2D1_FIGURE_END_CLOSED);
			if (SUCCEEDED(sink->Close()))
				dc->FillGeometry(geo.get(), br);
		}
		if (!muted)
		{
			com_ptr<ID2D1PathGeometry> arc;
			com_ptr<ID2D1GeometrySink> s2;
			if (SUCCEEDED(g.d2d->CreatePathGeometry(arc.put())) && SUCCEEDED(arc->Open(s2.put())))
			{
				s2->BeginFigure({ cx + 2.6f * d, cy - 2.6f * d }, D2D1_FIGURE_BEGIN_HOLLOW);
				s2->AddArc(D2D1::ArcSegment({ cx + 2.6f * d, cy + 2.6f * d }, D2D1::SizeF(3.5f * d, 3.5f * d), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
				s2->EndFigure(D2D1_FIGURE_END_OPEN);
				s2->BeginFigure({ cx + 4.8f * d, cy - 4.4f * d }, D2D1_FIGURE_BEGIN_HOLLOW);
				s2->AddArc(D2D1::ArcSegment({ cx + 4.8f * d, cy + 4.4f * d }, D2D1::SizeF(6.2f * d, 6.2f * d), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
				s2->EndFigure(D2D1_FIGURE_END_OPEN);
				if (SUCCEEDED(s2->Close()))
					dc->DrawGeometry(arc.get(), br, 1.25f * d);
			}
		}
		else
		{
			dc->DrawLine({ cx + 2.5f * d, cy - 2.5f * d }, { cx + 6.5f * d, cy + 2.5f * d }, br, 1.4f * d);
			dc->DrawLine({ cx + 6.5f * d, cy - 2.5f * d }, { cx + 2.5f * d, cy + 2.5f * d }, br, 1.4f * d);
		}
	}

	void DrawMusicProg()
	{
		if (!g.ok || !g.musicProgS || IsRectEmpty(&g.musicRc))
			return;
		float d = g.d;
		float W = (float)(g.musicRc.right - g.musicRc.left);
		UINT32 curMs = g.musicScrubbing ? g.musicScrubMs : CurrentMusicPosMs();
		UINT32 curSec = curMs / 1000;
		bool active = g.musicProgHot || g.musicScrubbing;

		if (!g.musicProgDirty && !g.musicScrubbing && g.musicDrawnSec == curSec && g.musicProgPlaying == g.musicPlaying
			&& g.musicProgDrawnHot == active && fabsf(g.musicProgW - W) < 0.5f)
			return;

		g.musicProgDirty = false;
		g.musicDrawnSec = curSec;
		g.musicProgPlaying = g.musicPlaying;
		g.musicProgDrawnHot = active;
		g.musicProgW = W;

		float tr = ((g.musicTintRgb >> 16) & 0xFF) / 255.f;
		float tg = ((g.musicTintRgb >> 8) & 0xFF) / 255.f;
		float tb = (g.musicTintRgb & 0xFF) / 255.f;

		Draw(g.musicProgS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, active ? 0.36f : 0.24f), br.put());

			// barra em linha única: [0:05] --------●---------------- [-3:18]
			float cy = 12 * d, th = active ? 5.2f * d : 4.0f * d;
			float xL = 16 * d, timeWL = 32 * d, timeWR = 36 * d;
			float xR = W - 16 * d;
			float tr0 = xL + timeWL + 4 * d, tr1 = xR - timeWR - 4 * d;
			g.musicProgX0 = tr0;
			g.musicProgX1 = tr1;
			g.musicProgHit = {
				g.musicRc.left + (LONG)lroundf(tr0 - 8 * d),
				g.musicRc.top + (LONG)lroundf(61 * d),
				g.musicRc.left + (LONG)lroundf(tr1 + 8 * d),
				g.musicRc.top + (LONG)lroundf(91 * d),
			};

			D2D1_ROUNDED_RECT bgTr = D2D1::RoundedRect(D2D1::RectF(tr0, cy - th / 2, tr1, cy + th / 2), th / 2, th / 2);
			dc->FillRoundedRectangle(bgTr, br.get());

			if (g.musicLenMs > 1000)
			{
				float frac = (std::min)(1.f, (std::max)(0.f, curMs / (float)g.musicLenMs));
				float fx = tr0 + (tr1 - tr0) * frac;
				if (fx > tr0 + th * 0.5f)
				{
					if (active)
						br->SetColor(D2D1::ColorF(1, 1, 1, 0.96f));
					else if (g.musicPlaying)
						br->SetColor(D2D1::ColorF(tr * 0.55f + 0.45f, tg * 0.40f + 0.42f, tb * 0.40f + 0.42f, 0.96f));
					else
						br->SetColor(D2D1::ColorF(1, 1, 1, 0.72f));
					dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr0, cy - th / 2, fx, cy + th / 2), th / 2, th / 2), br.get());
					dc->FillEllipse(D2D1::Ellipse({ fx, cy }, active ? 5.2f * d : 3.4f * d, active ? 5.2f * d : 3.4f * d), br.get());
				}

				wchar_t tL[24], tR[24];
				FormatTrackTime(curMs, false, tL, ARRAYSIZE(tL));
				FormatTrackTime(g.musicLenMs > curMs ? g.musicLenMs - curMs : 0, true, tR, ARRAYSIZE(tR));
				if (auto l = EllipsisLayout(tL, 10.5f * d, DWRITE_FONT_WEIGHT_MEDIUM, timeWL))
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, active ? 0.92f : 0.72f));
					dc->DrawTextLayout({ xL, cy - 7 * d }, l.get(), br.get());
				}
				com_ptr<IDWriteTextFormat> tfR;
				com_ptr<IDWriteTextLayout> lR;
				if (SUCCEEDED(MacCreateTextFormatSF(g.dw.get(), L"SF Pro Text", DWRITE_FONT_WEIGHT_MEDIUM,
					10.5f * d, MacIdiomaLocale(), tfR.put())))
				{
					tfR->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
					tfR->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
					if (SUCCEEDED(g.dw->CreateTextLayout(tR, (UINT32)wcslen(tR), tfR.get(), timeWR, 18 * d, lR.put())))
					{
						br->SetColor(D2D1::ColorF(1, 1, 1, active ? 0.92f : 0.72f));
						dc->DrawTextLayout({ xR - timeWR, cy - 7 * d }, lR.get(), br.get());
					}
				}
			}
		});
	}

	void DrawCtrlPill(ID2D1DeviceContext* dc, D2D1_RECT_F r, float bgAlpha, float rimAlpha, ID2D1SolidColorBrush* br)
	{
		float rad = (r.bottom - r.top) * 0.5f;
		if (bgAlpha > 0.001f)
		{
			br->SetColor(D2D1::ColorF(1, 1, 1, bgAlpha));
			dc->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), br);
		}
		if (rimAlpha > 0.001f)
		{
			D2D1_GRADIENT_STOP gs[3] = {
				{ 0.f, D2D1::ColorF(1, 1, 1, (std::min)(1.0f, rimAlpha * 1.45f)) },
				{ 0.5f, D2D1::ColorF(1, 1, 1, rimAlpha * 0.35f) },
				{ 1.f, D2D1::ColorF(1, 1, 1, rimAlpha * 0.90f) },
			};
			com_ptr<ID2D1GradientStopCollection> gsc;
			com_ptr<ID2D1LinearGradientBrush> rbr;
			if (SUCCEEDED(dc->CreateGradientStopCollection(gs, 3, gsc.put())) &&
				SUCCEEDED(dc->CreateLinearGradientBrush(
					D2D1::LinearGradientBrushProperties({ r.left, r.top }, { r.right, r.bottom }), gsc.get(), rbr.put())))
			{
				dc->DrawRoundedRectangle(D2D1::RoundedRect(
					D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), rad - 0.5f, rad - 0.5f), rbr.get(), 1.f);
			}
		}
	}

	void DrawMusicCtrl()
	{
		if (!g.ok || !g.musicCtrlS || IsRectEmpty(&g.musicRc))
			return;
		float d = g.d;
		float W = (float)(g.musicRc.right - g.musicRc.left);

		static bool s_drawnLiked = false;
		if (!g.musicCtrlDirty && g.musicCtrlHot == g.musicHot && g.musicCtrlDown == g.musicDown
			&& g.musicCtrlPopMode == g.musicPopMode && g.musicCtrlPlaying == g.musicPlaying
			&& s_drawnLiked == g.musicLiked && fabsf(g.musicCtrlW - W) < 0.5f)
			return;

		g.musicCtrlDirty = false;
		g.musicCtrlHot = g.musicHot;
		g.musicCtrlDown = g.musicDown;
		g.musicCtrlPopMode = g.musicPopMode;
		g.musicCtrlPlaying = g.musicPlaying;
		s_drawnLiked = g.musicLiked;
		g.musicCtrlW = W;

		Draw(g.musicCtrlS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.45f), br.put());

			float cx = W / 2.f, ctrlY = 18 * d;
			float sideX[2] = { 28 * d, W - 28 * d };
			int sideIdx[2] = { 3, 4 };
			for (int k = 0; k < 2; ++k)
			{
				int id = sideIdx[k];
				bool activeSide = (k == 0 && g.musicLiked) || (k == 1 && g.musicPopMode == 2);
				D2D1_RECT_F r = D2D1::RectF(sideX[k] - 17 * d, ctrlY - 14 * d, sideX[k] + 17 * d, ctrlY + 14 * d);
				g.musicBtn[id] = {
					g.musicRc.left + (LONG)lroundf(r.left),
					g.musicRc.top + (LONG)lroundf(90 * d + r.top),
					g.musicRc.left + (LONG)lroundf(r.right),
					g.musicRc.top + (LONG)lroundf(90 * d + r.bottom),
				};
				float bgAlpha = (g.musicDown == id) ? 0.26f : (activeSide ? 0.20f : (g.musicHot == id ? 0.13f : 0.f));
				float rimAlpha = (g.musicHot == id || g.musicDown == id || activeSide) ? 0.24f : 0.f;
				DrawCtrlPill(dc, r, bgAlpha, rimAlpha, br.get());
				if (k == 0)
				{
					if (g.musicLiked)
						br->SetColor(D2D1::ColorF(1.0f, 0.24f, 0.40f, 0.98f));
					else
						br->SetColor(D2D1::ColorF(1, 1, 1, (g.musicHot == id || g.musicDown == id) ? 0.98f : 0.68f));
					DrawHeartIcon(dc, sideX[k], ctrlY, d, g.musicLiked, br.get());
				}
				else
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, activeSide || g.musicHot == id || g.musicDown == id ? 0.98f : 0.62f));
					DrawAirPlayIcon(dc, sideX[k], ctrlY, d, br.get());
				}
			}

			float xs[3] = { cx - 44 * d, cx, cx + 44 * d };
			float bws[3] = { 38 * d, 42 * d, 38 * d };
			float bhs[3] = { 32 * d, 32 * d, 32 * d };
			for (int i = 0; i < 3; ++i)
			{
				D2D1_RECT_F r = D2D1::RectF(xs[i] - bws[i] / 2, ctrlY - bhs[i] / 2, xs[i] + bws[i] / 2, ctrlY + bhs[i] / 2);
				g.musicBtn[i] = {
					g.musicRc.left + (LONG)lroundf(r.left),
					g.musicRc.top + (LONG)lroundf(90 * d + r.top),
					g.musicRc.left + (LONG)lroundf(r.right),
					g.musicRc.top + (LONG)lroundf(90 * d + r.bottom),
				};
				float bgAlpha = (g.musicDown == i) ? 0.24f : (g.musicHot == i ? 0.12f : 0.f);
				float rimAlpha = (g.musicHot == i || g.musicDown == i) ? 0.22f : 0.f;
				DrawCtrlPill(dc, r, bgAlpha, rimAlpha, br.get());
				br->SetColor(D2D1::ColorF(1, 1, 1, (g.musicHot == i || g.musicDown == i) ? 1.f : 0.98f));
				DrawTransportIcon(dc, i, g.musicPlaying, xs[i], ctrlY, d * (i == 1 ? 1.0f : 0.95f), br.get());
			}
		});
	}

	void DrawMusicPop()
	{
		if (!g.ok || !g.musicPop)
			return;
		if (g.musicPopMode == 0 || !g.musicVisible || IsRectEmpty(&g.musicPopRc) || !g.musicPopS)
		{
			g.musicPopHitCount = 0;
			g.musicPop.Opacity(0.f);
			return;
		}
		float d = g.d;
		float W = (float)(g.musicPopRc.right - g.musicPopRc.left);
		float H = (float)(g.musicPopRc.bottom - g.musicPopRc.top);
		float pad = 16 * d;
		float rad = 20 * d;

		if (!g.musicPopDirty && g.musicPopDrawnHot == g.musicPopHot && g.musicPopDrawnDown == g.musicPopDown
			&& g.musicPopDrawnMode == g.musicPopMode && fabsf(g.musicPopDrawnW - W) < 0.5f && fabsf(g.musicPopDrawnH - H) < 0.5f)
			return;

		g.musicPopDirty = false;
		g.musicPopDrawnHot = g.musicPopHot;
		g.musicPopDrawnDown = g.musicPopDown;
		g.musicPopDrawnMode = g.musicPopMode;
		g.musicPopDrawnW = W;
		g.musicPopDrawnH = H;

		Draw(g.musicPopS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.05f), br.put());

			br->SetColor(D2D1::ColorF(0, 0, 0, 0.06f));
			dc->FillRoundedRectangle(D2D1::RoundedRect(
				D2D1::RectF(pad - 2 * d, pad + 1 * d, pad + W + 2 * d, pad + H + 5 * d), rad + 2 * d, rad + 2 * d), br.get());

			D2D1_ROUNDED_RECT card = D2D1::RoundedRect(D2D1::RectF(pad, pad, pad + W, pad + H), rad, rad);
			com_ptr<ID2D1RoundedRectangleGeometry> clipGeo;
			bool clipped = SUCCEEDED(g.d2d->CreateRoundedRectangleGeometry(card, clipGeo.put()));
			if (clipped)
				dc->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), clipGeo.get()), nullptr);

			bool hasGlass = !g.musicPopGlassPix.empty() && g.musicPopGlassW > 0 && g.musicPopGlassH > 0;
			if (hasGlass)
			{
				com_ptr<ID2D1Bitmap> glass;
				dc->CreateBitmap(D2D1::SizeU(g.musicPopGlassW, g.musicPopGlassH), g.musicPopGlassPix.data(), g.musicPopGlassW * 4,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), glass.put());
				if (glass)
					dc->DrawBitmap(glass.get(), D2D1::RectF(pad, pad, pad + W, pad + H), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
			}
			else
			{
				br->SetColor(D2D1::ColorF(0.06f, 0.07f, 0.12f, 0.42f));
				dc->FillRectangle(D2D1::RectF(pad, pad, pad + W, pad + H), br.get());
			}

			g.musicPopHitCount = 0;
			if (g.musicPopMode == 1)
			{
				D2D1_RECT_F hr = D2D1::RectF(pad + 12 * d, pad + 9 * d, pad + 28 * d, pad + 25 * d);
				br->SetColor(g.musicLiked ? D2D1::ColorF(1.0f, 0.24f, 0.40f, 0.98f) : D2D1::ColorF(1, 1, 1, 0.85f));
				DrawHeartIcon(dc, (hr.left + hr.right) * 0.5f, (hr.top + hr.bottom) * 0.5f, d * 0.88f, g.musicLiked, br.get());
				const wchar_t* msg = g.musicLiked ? L"Liked" : L"Unliked";
				if (auto l = EllipsisLayout(msg, 12.0f * d, DWRITE_FONT_WEIGHT_SEMI_BOLD, W - 36 * d))
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.96f));
					dc->DrawTextLayout({ pad + 34 * d, pad + 9.5f * d }, l.get(), br.get());
				}
			}
			else if (g.musicPopMode == 2)
			{
				D2D1_RECT_F muteR = D2D1::RectF(pad + 12 * d, pad + 10 * d, pad + 40 * d, pad + 38 * d);
				g.musicPopHit[0] = {
					g.musicPopRc.left + (LONG)lroundf(muteR.left - pad),
					g.musicPopRc.top + (LONG)lroundf(muteR.top - pad),
					g.musicPopRc.left + (LONG)lroundf(muteR.right - pad),
					g.musicPopRc.top + (LONG)lroundf(muteR.bottom - pad),
				};
				DrawCtrlPill(dc, muteR, g.musicPopDown == 0 ? 0.26f : (g.musicPopHot == 0 ? 0.14f : 0.06f),
					(g.musicPopHot == 0 || g.musicMuted) ? 0.25f : 0.10f, br.get());
				br->SetColor(D2D1::ColorF(1, 1, 1, g.musicMuted ? 0.65f : 0.96f));
				DrawSpeakerIcon(dc, (muteR.left + muteR.right) * 0.5f, (muteR.top + muteR.bottom) * 0.5f, d * 0.9f, g.musicMuted, br.get());

				float slX0 = pad + 46 * d, slX1 = pad + W - 48 * d, slY = pad + 24 * d;
				g.musicPopHit[1] = {
					g.musicPopRc.left + (LONG)lroundf(slX0 - pad - 4 * d),
					g.musicPopRc.top + (LONG)lroundf(10 * d),
					g.musicPopRc.left + (LONG)lroundf(slX1 - pad + 4 * d),
					g.musicPopRc.top + (LONG)lroundf(38 * d),
				};
				g.musicVolBar = g.musicPopHit[1];
				bool slActive = g.musicVolDragging || g.musicPopHot == 1;
				float th = slActive ? 6.5f * d : 5.0f * d;
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.22f));
				dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(slX0, slY - th * 0.5f, slX1, slY + th * 0.5f), th * 0.5f, th * 0.5f), br.get());
				float vf = g.musicMuted ? 0.f : (std::min)(1.f, (std::max)(0.f, g.musicVol / 100.f));
				float vx = slX0 + (slX1 - slX0) * vf;
				if (vx > slX0 + 1 * d)
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.94f));
					dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(slX0, slY - th * 0.5f, vx, slY + th * 0.5f), th * 0.5f, th * 0.5f), br.get());
				}
				br->SetColor(D2D1::ColorF(1, 1, 1, 1.f));
				dc->FillEllipse(D2D1::Ellipse({ vx, slY }, slActive ? 6.2f * d : 5.0f * d, slActive ? 6.2f * d : 5.0f * d), br.get());

				wchar_t vTxt[16];
				swprintf_s(vTxt, L"%d%%", g.musicMuted ? 0 : g.musicVol);
				com_ptr<IDWriteTextFormat> tfV;
				com_ptr<IDWriteTextLayout> lV;
				if (SUCCEEDED(MacCreateTextFormatSF(g.dw.get(), L"SF Pro Text", DWRITE_FONT_WEIGHT_SEMI_BOLD, 10.5f * d, MacIdiomaLocale(), tfV.put())))
				{
					tfV->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
					tfV->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
					if (SUCCEEDED(g.dw->CreateTextLayout(vTxt, (UINT32)wcslen(vTxt), tfV.get(), 36 * d, 20 * d, lV.put())))
					{
						br->SetColor(D2D1::ColorF(1, 1, 1, 0.80f));
						dc->DrawTextLayout({ pad + W - 46 * d, pad + 17 * d }, lV.get(), br.get());
					}
				}

				br->SetColor(D2D1::ColorF(1, 1, 1, 0.14f));
				dc->DrawLine({ pad + 14 * d, pad + 44 * d }, { pad + W - 14 * d, pad + 44 * d }, br.get(), 1.f);

				UINT32 nDevs = (std::min)(g.musicDevCount, (UINT32)WACOS_MEDIA_MAX_DEVS);
				g.musicPopHitCount = 2 + (int)nDevs;
				if (nDevs == 0)
				{
					if (auto l = EllipsisLayout(L"No output devices", 11.5f * d, DWRITE_FONT_WEIGHT_REGULAR, W - 28 * d))
					{
						br->SetColor(D2D1::ColorF(1, 1, 1, 0.60f));
						dc->DrawTextLayout({ pad + 14 * d, pad + 54 * d }, l.get(), br.get());
					}
				}
				for (UINT32 i = 0; i < nDevs; ++i)
				{
					int hid = 2 + (int)i;
					float ry = pad + 49 * d + i * 30 * d;
					D2D1_RECT_F rr = D2D1::RectF(pad + 10 * d, ry, pad + W - 10 * d, ry + 27 * d);
					g.musicPopHit[hid] = {
						g.musicPopRc.left + (LONG)lroundf(rr.left - pad),
						g.musicPopRc.top + (LONG)lroundf(rr.top - pad),
						g.musicPopRc.left + (LONG)lroundf(rr.right - pad),
						g.musicPopRc.top + (LONG)lroundf(rr.bottom - pad),
					};
					bool isAct = (i == g.musicActiveDev);
					float bgA = (g.musicPopDown == hid) ? 0.24f : (isAct ? 0.18f : (g.musicPopHot == hid ? 0.12f : 0.f));
					float rimA = (isAct || g.musicPopHot == hid) ? 0.22f : 0.f;
					DrawCtrlPill(dc, rr, bgA, rimA, br.get());

					float cxDot = rr.left + 13 * d, cyDot = (rr.top + rr.bottom) * 0.5f;
					if (isAct)
					{
						br->SetColor(D2D1::ColorF(1, 1, 1, 0.98f));
						dc->FillEllipse(D2D1::Ellipse({ cxDot, cyDot }, 4.0f * d, 4.0f * d), br.get());
					}
					else
					{
						br->SetColor(D2D1::ColorF(1, 1, 1, 0.45f));
						dc->DrawEllipse(D2D1::Ellipse({ cxDot, cyDot }, 3.8f * d, 3.8f * d), br.get(), 1.2f * d);
					}
					if (auto l = EllipsisLayout(g.musicDevs[i].c_str(), 11.5f * d, isAct ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR, W - 46 * d))
					{
						br->SetColor(D2D1::ColorF(1, 1, 1, isAct ? 0.98f : 0.80f));
						dc->DrawTextLayout({ rr.left + 25 * d, ry + 6 * d }, l.get(), br.get());
					}
				}
			}

			if (clipped)
				dc->PopLayer();
		});
		g.musicPop.Opacity(g.music ? g.music.Opacity() : 1.f);
	}

	void SendMediaCmd(UINT32 cmd, UINT32 arg);

	void StepMusicEq()
	{
		if (!g.ok || !g.musicVisible || !g.musicEqS)
			return;
		BYTE eq[8] = {};
		bool vivo = false;
		if (const auto* view = (const WacOSAuthMediaState*)g.musicShmView)
		{
			if (view->magic == WACOS_MEDIA_MAGIC && view->version >= 2)
			{
				memcpy(eq, (const void*)view->eq_bars, sizeof(eq));
				vivo = (eq[6] == 1);
			}
		}
		if (g.musicPlaying)
		{
			ULONGLONG now = GetTickCount64();
			if (now - g.musicLastEqHb >= 1500ULL)
			{
				g.musicLastEqHb = now;
				SendMediaCmd(11, 1);
			}
		}
		bool dirty = g.musicEqDirty;
		bool stillMoving = false;
		for (int i = 0; i < 6; ++i)
		{
			float tgt = 3.5f;
			if (g.musicPlaying && vivo)
				tgt = 3.5f + (eq[i] / 255.0f) * 13.0f;
			float k = (tgt > g.musicEqCur[i]) ? 0.58f : 0.28f;
			float nxt = g.musicEqCur[i] + (tgt - g.musicEqCur[i]) * k;
			if (fabsf(nxt - tgt) < 0.08f) nxt = tgt;
			if (fabsf(nxt - g.musicEqCur[i]) > 0.04f)
			{
				g.musicEqCur[i] = nxt;
				dirty = true;
			}
			if (fabsf(nxt - 3.5f) > 0.08f)
				stillMoving = true;
		}
		if (dirty)
			DrawMusicEq();
		if (!g.musicPlaying && !stillMoving && g.musicEqTimer && g.host)
		{
			KillTimer(g.host, g.musicEqTimer);
			g.musicEqTimer = 0;
			g.musicEqActive = false;
			SendMediaCmd(11, 0);
		}
	}

	static VOID CALLBACK OnMusicEqTimer(HWND, UINT, UINT_PTR, DWORD)
	{
		StepMusicEq();
	}

	void EnsureMusicEqTimer(bool want)
	{
		if (want && g.host)
		{
			if (!g.musicEqActive)
			{
				g.musicEqActive = true;
				g.musicLastEqHb = GetTickCount64();
				SendMediaCmd(11, 1);
				g.musicEqTimer = SetTimer(g.host, 0x4D455131ULL, 33, OnMusicEqTimer);
			}
		}
		else if (!want && g.musicEqActive)
		{
			if (g.musicEqTimer && g.host)
			{
				KillTimer(g.host, g.musicEqTimer);
				g.musicEqTimer = 0;
			}
			g.musicEqActive = false;
			g.musicLastEqHb = 0;
			SendMediaCmd(11, 0);
		}
	}

	void DrawMoreDotsIcon(ID2D1DeviceContext* dc, float cx, float cy, float d, ID2D1Brush* br)
	{
		for (int i = -1; i <= 1; ++i)
			dc->FillEllipse(D2D1::Ellipse({ cx + i * 4.0f * d, cy }, 1.25f * d, 1.25f * d), br);
	}

	void DrawChevronDownIcon(ID2D1DeviceContext* dc, float cx, float cy, float d, ID2D1Brush* br)
	{
		com_ptr<ID2D1PathGeometry> geo;
		com_ptr<ID2D1GeometrySink> sink;
		if (SUCCEEDED(g.d2d->CreatePathGeometry(geo.put())) && SUCCEEDED(geo->Open(sink.put())))
		{
			sink->BeginFigure({ cx - 4.5f * d, cy - 1.8f * d }, D2D1_FIGURE_BEGIN_HOLLOW);
			sink->AddLine({ cx, cy + 2.6f * d });
			sink->AddLine({ cx + 4.5f * d, cy - 1.8f * d });
			sink->EndFigure(D2D1_FIGURE_END_OPEN);
			if (SUCCEEDED(sink->Close()))
				dc->DrawGeometry(geo.get(), br, 1.6f * d);
		}
	}

	void DrawShuffleIcon(ID2D1DeviceContext* dc, float cx, float cy, float d, ID2D1Brush* br)
	{
		float w = 5.6f * d, h = 3.2f * d;
		dc->DrawLine({ cx - w, cy - h }, { cx - 1.f * d, cy - h }, br, 1.3f * d);
		dc->DrawLine({ cx - 1.f * d, cy - h }, { cx + 1.5f * d, cy + h }, br, 1.3f * d);
		dc->DrawLine({ cx + 1.5f * d, cy + h }, { cx + w, cy + h }, br, 1.3f * d);
		dc->DrawLine({ cx - w, cy + h }, { cx - 1.f * d, cy + h }, br, 1.3f * d);
		dc->DrawLine({ cx - 1.f * d, cy + h }, { cx + 1.5f * d, cy - h }, br, 1.3f * d);
		dc->DrawLine({ cx + 1.5f * d, cy - h }, { cx + w, cy - h }, br, 1.3f * d);
	}

	void DrawExpBg()
	{
		if (!g.ok || !g.expBgS)
			return;
		if (!g.expBgDirty && g.expBgArtGen == g.musicArtGen && g.expBgTint == g.musicTintRgb)
			return;
		g.expBgDirty = false;
		g.expBgArtGen = g.musicArtGen;
		g.expBgTint = g.musicTintRgb;

		const int bw = 320, bh = 180;
		std::vector<float> buf((size_t)bw * bh * 3, 0.f);
		std::vector<float> tmp((size_t)bw * bh * 3, 0.f);
		std::vector<BYTE> out((size_t)bw * bh * 4, 255);
		bool hasArt = g.musicArtW > 0 && g.musicArtH > 0 && !g.musicArtPix.empty();
		float tr = ((g.musicTintRgb >> 16) & 0xFF) / 255.f;
		float tg = ((g.musicTintRgb >> 8) & 0xFF) / 255.f;
		float tb = (g.musicTintRgb & 0xFF) / 255.f;

		if (hasArt)
		{
			int aw = (int)g.musicArtW, ah = (int)g.musicArtH;
			for (int y = 0; y < bh; ++y)
			{
				float fy = ((y + 0.5f) / (float)bh) * (ah - 1);
				int y0 = (std::min)(ah - 1, (std::max)(0, (int)floorf(fy)));
				int y1 = (std::min)(ah - 1, y0 + 1);
				float ty = fy - y0;
				for (int x = 0; x < bw; ++x)
				{
					float fx = ((x + 0.5f) / (float)bw) * (aw - 1);
					int x0 = (std::min)(aw - 1, (std::max)(0, (int)floorf(fx)));
					int x1 = (std::min)(aw - 1, x0 + 1);
					float tx = fx - x0;
					for (int c = 0; c < 3; ++c)
					{
						float c00 = g.musicArtPix[((size_t)y0 * aw + x0) * 4 + c] / 255.f;
						float c10 = g.musicArtPix[((size_t)y0 * aw + x1) * 4 + c] / 255.f;
						float c01 = g.musicArtPix[((size_t)y1 * aw + x0) * 4 + c] / 255.f;
						float c11 = g.musicArtPix[((size_t)y1 * aw + x1) * 4 + c] / 255.f;
						float v0 = c00 * (1.f - tx) + c10 * tx;
						float v1 = c01 * (1.f - tx) + c11 * tx;
						buf[((size_t)y * bw + x) * 3 + c] = v0 * (1.f - ty) + v1 * ty;
					}
				}
			}
		}
		else
		{
			for (int y = 0; y < bh; ++y)
			{
				float fy = y / (float)bh;
				for (int x = 0; x < bw; ++x)
				{
					float fx = x / (float)bw;
					float gmix = 0.55f * (1.f - fy) + 0.45f * (1.f - fx);
					buf[((size_t)y * bw + x) * 3 + 0] = tb * gmix + 0.08f;
					buf[((size_t)y * bw + x) * 3 + 1] = tg * gmix + 0.06f;
					buf[((size_t)y * bw + x) * 3 + 2] = tr * gmix + 0.07f;
				}
			}
		}

		auto boxBlur = [&](int rx, int ry) {
			for (int y = 0; y < bh; ++y)
			{
				for (int x = 0; x < bw; ++x)
				{
					float c0 = 0, c1 = 0, c2 = 0;
					int n = 0;
					for (int k = -rx; k <= rx; ++k)
					{
						int xx = (std::min)(bw - 1, (std::max)(0, x + k));
						const float* p = &buf[((size_t)y * bw + xx) * 3];
						c0 += p[0]; c1 += p[1]; c2 += p[2]; ++n;
					}
					float* d = &tmp[((size_t)y * bw + x) * 3];
					d[0] = c0 / n; d[1] = c1 / n; d[2] = c2 / n;
				}
			}
			for (int y = 0; y < bh; ++y)
			{
				for (int x = 0; x < bw; ++x)
				{
					float c0 = 0, c1 = 0, c2 = 0;
					int n = 0;
					for (int k = -ry; k <= ry; ++k)
					{
						int yy = (std::min)(bh - 1, (std::max)(0, y + k));
						const float* p = &tmp[((size_t)yy * bw + x) * 3];
						c0 += p[0]; c1 += p[1]; c2 += p[2]; ++n;
					}
					float* d = &buf[((size_t)y * bw + x) * 3];
					d[0] = c0 / n; d[1] = c1 / n; d[2] = c2 / n;
				}
			}
		};
		boxBlur(26, 18);
		boxBlur(20, 14);
		boxBlur(14, 10);

		for (int y = 0; y < bh; ++y)
		{
			float ny = (y + 0.5f) / (float)bh - 0.5f;
			for (int x = 0; x < bw; ++x)
			{
				float nx = (x + 0.5f) / (float)bw - 0.5f;
				const float* s = &buf[((size_t)y * bw + x) * 3];
				float lum = 0.0722f * s[0] + 0.7152f * s[1] + 0.2126f * s[2];
				float vig = 1.0f - (std::min)(0.42f, (nx * nx * 0.55f + ny * ny * 0.65f) * 1.15f);
				float tone = 0.35f * vig;
				float b = (std::min)(1.f, (std::max)(0.f, (lum + (s[0] - lum) * 1.18f) * tone + 0.030f));
				float gf = (std::min)(1.f, (std::max)(0.f, (lum + (s[1] - lum) * 1.18f) * tone + 0.028f));
				float r = (std::min)(1.f, (std::max)(0.f, (lum + (s[2] - lum) * 1.18f) * tone + 0.034f));
				BYTE* o = &out[((size_t)y * bw + x) * 4];
				o[0] = (BYTE)(b * 255.f + 0.5f);
				o[1] = (BYTE)(gf * 255.f + 0.5f);
				o[2] = (BYTE)(r * 255.f + 0.5f);
				o[3] = 255;
			}
		}
		Draw(g.expBgS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1Bitmap> bmp;
			dc->CreateBitmap(D2D1::SizeU(bw, bh), out.data(), bw * 4,
				D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), bmp.put());
			if (bmp)
				dc->DrawBitmap(bmp.get(), D2D1::RectF(0, 0, (float)bw, (float)bh), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
		});
	}

	void DrawExpArt()
	{
		if (!g.ok || !g.expArtS || g.expBigSz <= 1.f)
			return;
		if (g.expArtReader && g.expAnimEnabled)
			return;
		if (!g.expArtDirty && g.expArtDrawnGen == g.musicArtGen)
			return;
		g.expArtDirty = false;
		g.expArtDrawnGen = g.musicArtGen;

		float sz = g.expBigSz;
		float rad = 16.f * g.d;
		bool hasArt = g.musicArtW > 0 && g.musicArtH > 0 && !g.musicArtPix.empty();
		Draw(g.expArtS, [&](ID2D1DeviceContext* dc) {
			D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(0, 0, sz, sz), rad, rad);
			com_ptr<ID2D1RoundedRectangleGeometry> clipGeo;
			bool clipped = SUCCEEDED(g.d2d->CreateRoundedRectangleGeometry(rr, clipGeo.put()));
			if (clipped)
				dc->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), clipGeo.get()), nullptr);
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.14f), br.put());
			if (hasArt)
			{
				com_ptr<ID2D1Bitmap> art;
				dc->CreateBitmap(D2D1::SizeU(g.musicArtW, g.musicArtH), g.musicArtPix.data(), g.musicArtW * 4,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), art.put());
				if (art)
					dc->DrawBitmap(art.get(), D2D1::RectF(0, 0, sz, sz), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
			}
			else
			{
				br->SetColor(D2D1::ColorF(0.14f, 0.14f, 0.18f, 1.f));
				dc->FillRectangle(D2D1::RectF(0, 0, sz, sz), br.get());
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.85f));
				DrawNoteGlyph(dc, sz * 0.5f, sz * 0.5f, g.d * 3.8f, br.get());
			}
			if (clipped)
				dc->PopLayer();
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.16f));
			dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, sz - 0.5f, sz - 0.5f), rad - 0.5f, rad - 0.5f), br.get(), 1.f);
		});
	}

	void ExpArtVideoStop()
	{
		if (g.expArtTimer && g.host)
		{
			KillTimer(g.host, g.expArtTimer);
			g.expArtTimer = 0;
		}
		g.expArtReader = nullptr;
		g.expArtVw = 0;
		g.expArtVh = 0;
		g.expArtLoadedPath.clear();
	}

	void ExpArtVideoRestart()
	{
		if (!g.expArtReader)
			return;
		PROPVARIANT pv;
		PropVariantInit(&pv);
		pv.vt = VT_I8;
		pv.hVal.QuadPart = 0;
		g.expArtReader->SetCurrentPosition(GUID_NULL, pv);
		g.expArtTick0 = GetTickCount();
		g.expArtPausedAt = g.musicPlaying ? 0 : g.expArtTick0;
		g.expArtPts0 = -1;
	}

	void ExpArtVideoPresent(IMFSample* sample)
	{
		if (!g.ok || !g.expArtS || g.expBigSz <= 1.f || !sample)
			return;
		com_ptr<IMFMediaBuffer> buf;
		if (FAILED(sample->ConvertToContiguousBuffer(buf.put())))
			return;
		BYTE* data = nullptr;
		DWORD len = 0;
		if (FAILED(buf->Lock(&data, nullptr, &len)))
			return;
		UINT stride = g.expArtVw * 4;
		if (len >= stride * g.expArtVh && g.expArtVw > 0 && g.expArtVh > 0)
		{
			float sz = g.expBigSz, rad = 16.f * g.d;
			Draw(g.expArtS, [&](ID2D1DeviceContext* dc) {
				D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(0, 0, sz, sz), rad, rad);
				com_ptr<ID2D1RoundedRectangleGeometry> clipGeo;
				bool clipped = SUCCEEDED(g.d2d->CreateRoundedRectangleGeometry(rr, clipGeo.put()));
				if (clipped)
					dc->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), clipGeo.get()), nullptr);
				com_ptr<ID2D1Bitmap> frame;
				dc->CreateBitmap(D2D1::SizeU(g.expArtVw, g.expArtVh), data, stride,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), frame.put());
				if (frame)
					dc->DrawBitmap(frame.get(), D2D1::RectF(0, 0, sz, sz), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
				if (clipped)
					dc->PopLayer();
				com_ptr<ID2D1SolidColorBrush> br;
				dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.16f), br.put());
				if (br)
					dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, sz - 0.5f, sz - 0.5f), rad - 0.5f, rad - 0.5f), br.get(), 1.f);
			});
		}
		buf->Unlock();
	}

	VOID CALLBACK ExpArtVideoTick(HWND, UINT, UINT_PTR, DWORD)
	{
		if (!g.ok || !g.expArtReader || !g.musicExpanded || !g.expAnimEnabled)
			return;
		bool forceFirst = g.expArtFirstFrame;
		g.expArtFirstFrame = false;
		if (!g.musicPlaying && !forceFirst)
		{
			if (g.expArtPausedAt == 0)
				g.expArtPausedAt = GetTickCount();
			return;
		}
		if (g.expArtPausedAt != 0 && g.musicPlaying)
		{
			g.expArtTick0 += GetTickCount() - g.expArtPausedAt;
			g.expArtPausedAt = 0;
		}
		LONGLONG now = forceFirst ? 0 : (LONGLONG)(GetTickCount() - g.expArtTick0) * 10000;
		com_ptr<IMFSample> last;
		for (int i = 0; i < 4; ++i)
		{
			DWORD flags = 0;
			LONGLONG ts = 0;
			com_ptr<IMFSample> smp;
			HRESULT hr = g.expArtReader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, smp.put());
			if (FAILED(hr))
				return;
			if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
			{
				ExpArtVideoRestart();
				break;
			}
			if (smp)
			{
				if (g.expArtPts0 < 0)
				{
					g.expArtPts0 = ts;
					g.expArtTick0 = GetTickCount();
					now = 0;
				}
				last = smp;
			}
			if (forceFirst || (g.expArtPts0 >= 0 && (ts - g.expArtPts0) >= now))
				break;
		}
		if (last)
			ExpArtVideoPresent(last.get());
	}

	bool ExpArtVideoOpen(const std::wstring& path)
	{
		if (path.empty())
			return false;
		if (g.expArtReader && g.expArtLoadedPath == path)
			return true;
		ExpArtVideoStop();
		static bool s_mfStarted = false;
		if (!s_mfStarted)
		{
			MFStartup(MF_VERSION, MFSTARTUP_LITE);
			s_mfStarted = true;
		}
		com_ptr<IMFAttributes> attr;
		MFCreateAttributes(attr.put(), 1);
		if (attr)
			attr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
		if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), attr.get(), g.expArtReader.put())))
		{
			g.expArtReader = nullptr;
			return false;
		}
		com_ptr<IMFMediaType> mt;
		MFCreateMediaType(mt.put());
		mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		mt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
		if (FAILED(g.expArtReader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, mt.get())))
		{
			g.expArtReader = nullptr;
			return false;
		}
		com_ptr<IMFMediaType> cur;
		g.expArtReader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, cur.put());
		MFGetAttributeSize(cur.get(), MF_MT_FRAME_SIZE, &g.expArtVw, &g.expArtVh);
		if (g.expArtVw == 0 || g.expArtVh == 0)
		{
			g.expArtReader = nullptr;
			return false;
		}
		g.expArtLoadedPath = path;
		g.expArtFirstFrame = true;
		ExpArtVideoRestart();
		ExpArtVideoTick(nullptr, 0, 0, 0);
		if (g.host)
			g.expArtTimer = SetTimer(g.host, 0x45585041ULL, 33, ExpArtVideoTick);
		return true;
	}

	void SyncExpArtVideo()
	{
		bool want = g.ok && g.musicExpanded && !g.expExiting && g.expAnimEnabled && !g.musicAnimPath.empty();
		if (want)
		{
			if (!ExpArtVideoOpen(g.musicAnimPath))
				DrawExpArt();
		}
		else if (g.expArtReader)
		{
			ExpArtVideoStop();
			g.expArtDirty = true;
			DrawExpArt();
		}
	}

	void DrawExpTop(float W)
	{
		if (!g.ok || !g.expTopS)
			return;
		if (!g.expTopDirty && g.expTopDrawnAnim == g.expAnimEnabled && g.expTopDrawnAvail == g.expAnimAvail
			&& g.expTopDrawnState == g.expAnimState && g.expTopDrawnPct == g.expAnimPct)
			return;
		g.expTopDirty = false;
		g.expTopDrawnAnim = g.expAnimEnabled;
		g.expTopDrawnAvail = g.expAnimAvail;
		g.expTopDrawnState = g.expAnimState;
		g.expTopDrawnPct = g.expAnimPct;
		float d = g.d;
		Draw(g.expTopS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.12f), br.put());

			auto drawCircleBtn = [&](int idx, float cx, float cy, bool active) {
				float r = 15.f * d;
				g.expTopHit[idx] = { (LONG)lroundf(cx - r), (LONG)lroundf(cy - r), (LONG)lroundf(cx + r), (LONG)lroundf(cy + r) };
				float a = (g.expTopDown == idx) ? 0.26f : (active ? 0.20f : (g.expTopHot == idx ? 0.16f : 0.08f));
				br->SetColor(D2D1::ColorF(1, 1, 1, a));
				dc->FillEllipse(D2D1::Ellipse({ cx, cy }, r, r), br.get());
				br->SetColor(D2D1::ColorF(1, 1, 1, active ? 0.36f : 0.22f));
				dc->DrawEllipse(D2D1::Ellipse({ cx, cy }, r - 0.5f, r - 0.5f), br.get(), 1.f);
			};

			drawCircleBtn(0, 32 * d, 26 * d, false);
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.90f));
			DrawChevronDownIcon(dc, 32 * d, 26 * d, d, br.get());
			SetRectEmpty(&g.expTopHit[1]);

			// Top-right: toggleable Animated Album Cover button + circular canvas download ring (crossed out if unavailable or off)
			float ax = W - 32 * d, ay = 26 * d;
			bool hasOrDl = g.expAnimEnabled && (g.expAnimAvail || g.expAnimState == 1 || g.expAnimState == 2);
			drawCircleBtn(2, ax, ay, hasOrDl);
			if (g.expAnimEnabled && g.expAnimState == 1)
			{
				float rp = 16.5f * d;
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.18f));
				dc->DrawEllipse(D2D1::Ellipse({ ax, ay }, rp, rp), br.get(), 1.6f * d);
				float frac = (std::min)(1.f, (std::max)(0.02f, g.expAnimPct / 100.f));
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.96f));
				if (frac >= 0.997f)
				{
					dc->DrawEllipse(D2D1::Ellipse({ ax, ay }, rp, rp), br.get(), 2.0f * d);
				}
				else
				{
					float ang = frac * 6.28318530718f - 1.57079632679f;
					D2D1_POINT_2F p0{ ax, ay - rp };
					D2D1_POINT_2F p1{ ax + rp * cosf(ang), ay + rp * sinf(ang) };
					com_ptr<ID2D1PathGeometry> arcGeo; com_ptr<ID2D1GeometrySink> arcSink;
					if (SUCCEEDED(g.d2d->CreatePathGeometry(arcGeo.put())) && SUCCEEDED(arcGeo->Open(arcSink.put())))
					{
						arcSink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
						arcSink->AddArc(D2D1::ArcSegment(p1, D2D1::SizeF(rp, rp), 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE,
							frac >= 0.5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
						arcSink->EndFigure(D2D1_FIGURE_END_OPEN);
						if (SUCCEEDED(arcSink->Close()))
						{
							D2D1_STROKE_STYLE_PROPERTIES ssp = D2D1::StrokeStyleProperties(
								D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND);
							com_ptr<ID2D1StrokeStyle> ss;
							g.d2d->CreateStrokeStyle(&ssp, nullptr, 0, ss.put());
							dc->DrawGeometry(arcGeo.get(), br.get(), 2.0f * d, ss.get());
						}
					}
				}
			}
			bool crossedOut = !g.expAnimEnabled || (g.expAnimState == 3 && !g.expAnimAvail);
			br->SetColor(D2D1::ColorF(1, 1, 1, crossedOut ? 0.44f : (g.expAnimAvail ? 0.98f : 0.80f)));
			dc->DrawEllipse(D2D1::Ellipse({ ax, ay }, 5.5f * d, 5.5f * d), br.get(), 1.3f * d);
			com_ptr<ID2D1PathGeometry> pgeo; com_ptr<ID2D1GeometrySink> psink;
			if (SUCCEEDED(g.d2d->CreatePathGeometry(pgeo.put())) && SUCCEEDED(pgeo->Open(psink.put())))
			{
				psink->BeginFigure({ ax - 1.6f * d, ay - 2.6f * d }, D2D1_FIGURE_BEGIN_FILLED);
				psink->AddLine({ ax + 2.8f * d, ay });
				psink->AddLine({ ax - 1.6f * d, ay + 2.6f * d });
				psink->EndFigure(D2D1_FIGURE_END_CLOSED);
				if (SUCCEEDED(psink->Close()))
					dc->FillGeometry(pgeo.get(), br.get());
			}
			if (crossedOut)
			{
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.72f));
				dc->DrawLine({ ax - 6.f * d, ay + 6.f * d }, { ax + 6.f * d, ay - 6.f * d }, br.get(), 1.4f * d);
			}
		});
	}

	void DrawExpPanel()
	{
		if (!g.ok || !g.expPanelS)
			return;
		UINT32 curMs = g.expScrubbing ? g.musicScrubMs : CurrentMusicPosMs();
		UINT32 curSec = curMs / 1000;
		if (!g.expPanelDirty && !g.expScrubbing && g.expPanelDrawnSec == curSec)
			return;
		g.expPanelDirty = false;
		g.expPanelDrawnSec = curSec;

		float d = g.d;
		float W = g.expPanelW, px = g.expPanelX, py = g.expPanelY;
		Draw(g.expPanelS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.55f), br.put());

			if (auto l = EllipsisLayout(L"Now Playing", 11.5f * d, DWRITE_FONT_WEIGHT_SEMI_BOLD, W - 20 * d))
				dc->DrawTextLayout({ 0.f, 16 * d }, l.get(), br.get());

			float btnSz = 28 * d;
			float bxLike = W - btnSz, byMeta = 38 * d;
			{
				D2D1_RECT_F r = D2D1::RectF(bxLike, byMeta, bxLike + btnSz, byMeta + btnSz);
				g.expPanelHit[0] = { (LONG)lroundf(px + r.left), (LONG)lroundf(py + r.top), (LONG)lroundf(px + r.right), (LONG)lroundf(py + r.bottom) };
				SetRectEmpty(&g.expPanelHit[1]);
				bool act = g.musicLiked;
				float a = (g.expPanelDown == 0) ? 0.24f : (act ? 0.20f : (g.expPanelHot == 0 ? 0.16f : 0.08f));
				br->SetColor(D2D1::ColorF(1, 1, 1, a));
				dc->FillEllipse(D2D1::Ellipse({ bxLike + btnSz * 0.5f, byMeta + btnSz * 0.5f }, btnSz * 0.5f, btnSz * 0.5f), br.get());
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.18f));
				dc->DrawEllipse(D2D1::Ellipse({ bxLike + btnSz * 0.5f, byMeta + btnSz * 0.5f }, btnSz * 0.5f - 0.5f, btnSz * 0.5f - 0.5f), br.get(), 1.f);
				br->SetColor(g.musicLiked ? D2D1::ColorF(1.0f, 0.24f, 0.40f, 0.98f) : D2D1::ColorF(1, 1, 1, 0.90f));
				DrawHeartIcon(dc, bxLike + btnSz * 0.5f, byMeta + btnSz * 0.5f + 0.5f * d, d * 0.92f, g.musicLiked, br.get());
			}

			float metaW = bxLike - 12 * d;
			if (!g.musicTitle.empty())
			{
				if (auto l = EllipsisLayout(g.musicTitle.c_str(), 21.f * d, DWRITE_FONT_WEIGHT_BOLD, metaW))
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.98f));
					dc->DrawTextLayout({ 0.f, 34 * d }, l.get(), br.get());
				}
			}
			std::wstring sub = g.musicArtist;
			if (!g.musicAlbum.empty())
				sub = sub.empty() ? g.musicAlbum : (sub + L"  \x2022  " + g.musicAlbum);
			if (!sub.empty())
			{
				if (auto l = EllipsisLayout(sub.c_str(), 15.f * d, DWRITE_FONT_WEIGHT_REGULAR, metaW))
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.66f));
					dc->DrawTextLayout({ 0.f, 64 * d }, l.get(), br.get());
				}
			}

			// Timeline scrubber full width
			float scY = 120 * d;
			g.expTrackX0 = px;
			g.expTrackX1 = px + W;
			g.expPanelHit[2] = { (LONG)lroundf(px - 6 * d), (LONG)lroundf(py + scY - 14 * d), (LONG)lroundf(px + W + 6 * d), (LONG)lroundf(py + scY + 18 * d) };
			bool scAct = g.expScrubbing || g.expPanelHot == 2;
			float scH = scAct ? 6.f * d : 4.5f * d;
			br->SetColor(D2D1::ColorF(1, 1, 1, scAct ? 0.34f : 0.20f));
			dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0, scY - scH * 0.5f, W, scY + scH * 0.5f), scH * 0.5f, scH * 0.5f), br.get());
			if (g.musicLenMs > 1000)
			{
				float frac = (std::min)(1.f, (std::max)(0.f, curMs / (float)g.musicLenMs));
				float fx = W * frac;
				br->SetColor(D2D1::ColorF(1, 1, 1, scAct ? 0.98f : 0.80f));
				if (fx > 1.f)
					dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0, scY - scH * 0.5f, fx, scY + scH * 0.5f), scH * 0.5f, scH * 0.5f), br.get());
				if (scAct)
					dc->FillEllipse(D2D1::Ellipse({ fx, scY }, 6.f * d, 6.f * d), br.get());

				wchar_t tL[24], tR[24];
				FormatTrackTime(curMs, false, tL, ARRAYSIZE(tL));
				FormatTrackTime(g.musicLenMs > curMs ? g.musicLenMs - curMs : 0, true, tR, ARRAYSIZE(tR));
				if (auto l = EllipsisLayout(tL, 11.f * d, DWRITE_FONT_WEIGHT_MEDIUM, 60 * d))
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.58f));
					dc->DrawTextLayout({ 0, scY + 9 * d }, l.get(), br.get());
				}
				com_ptr<IDWriteTextFormat> tfR; com_ptr<IDWriteTextLayout> lR;
				if (SUCCEEDED(MacCreateTextFormatSF(g.dw.get(), L"SF Pro Text", DWRITE_FONT_WEIGHT_MEDIUM, 11.f * d, MacIdiomaLocale(), tfR.put())))
				{
					tfR->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
					tfR->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
					if (SUCCEEDED(g.dw->CreateTextLayout(tR, (UINT32)wcslen(tR), tfR.get(), 64 * d, 20 * d, lR.put())))
					{
						br->SetColor(D2D1::ColorF(1, 1, 1, 0.58f));
						dc->DrawTextLayout({ W - 64 * d, scY + 9 * d }, lR.get(), br.get());
					}
				}
			}

			// Big Transport Row
			float ctrlY = 186 * d;
			float xs[3] = { W * 0.22f, W * 0.50f, W * 0.78f };
			for (int i = 0; i < 3; ++i)
			{
				int hid = 3 + i;
				float bw = 60 * d, bh = 52 * d;
				D2D1_RECT_F r = D2D1::RectF(xs[i] - bw * 0.5f, ctrlY - bh * 0.5f, xs[i] + bw * 0.5f, ctrlY + bh * 0.5f);
				g.expPanelHit[hid] = { (LONG)lroundf(px + r.left), (LONG)lroundf(py + r.top), (LONG)lroundf(px + r.right), (LONG)lroundf(py + r.bottom) };
				float bgA = (g.expPanelDown == hid) ? 0.24f : (g.expPanelHot == hid ? 0.12f : 0.f);
				if (bgA > 0.f) DrawCtrlPill(dc, r, bgA, 0.20f, br.get());
				br->SetColor(D2D1::ColorF(1, 1, 1, (g.expPanelHot == hid || g.expPanelDown == hid) ? 1.f : 0.96f));
				DrawTransportIcon(dc, i, g.musicPlaying, xs[i], ctrlY, d * (i == 1 ? 1.72f : 1.55f), br.get());
			}

			// Volume Row
			float volY = 250 * d;
			g.expPanelHit[6] = { (LONG)lroundf(px), (LONG)lroundf(py + volY - 14 * d), (LONG)lroundf(px + 28 * d), (LONG)lroundf(py + volY + 14 * d) };
			br->SetColor(D2D1::ColorF(1, 1, 1, g.expPanelHot == 6 ? 0.95f : 0.62f));
			DrawSpeakerIcon(dc, 12 * d, volY, d * 0.88f, g.musicMuted, br.get());

			float vx0 = 32 * d, vx1 = W - 32 * d;
			g.expVolX0 = px + vx0; g.expVolX1 = px + vx1;
			g.expPanelHit[7] = { (LONG)lroundf(g.expVolX0 - 4 * d), (LONG)lroundf(py + volY - 14 * d), (LONG)lroundf(g.expVolX1 + 4 * d), (LONG)lroundf(py + volY + 14 * d) };
			bool vAct = g.expVolDragging || g.expPanelHot == 7;
			float vth = vAct ? 6.f * d : 4.5f * d;
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.22f));
			dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vx0, volY - vth * 0.5f, vx1, volY + vth * 0.5f), vth * 0.5f, vth * 0.5f), br.get());
			float vf = g.musicMuted ? 0.f : (std::min)(1.f, (std::max)(0.f, g.musicVol / 100.f));
			float vx = vx0 + (vx1 - vx0) * vf;
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.92f));
			if (vx > vx0 + 1.f)
				dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vx0, volY - vth * 0.5f, vx, volY + vth * 0.5f), vth * 0.5f, vth * 0.5f), br.get());
			dc->FillEllipse(D2D1::Ellipse({ vx, volY }, vAct ? 6.f * d : 4.5f * d, vAct ? 6.f * d : 4.5f * d), br.get());

			g.expPanelHit[8] = { (LONG)lroundf(px + W - 28 * d), (LONG)lroundf(py + volY - 14 * d), (LONG)lroundf(px + W), (LONG)lroundf(py + volY + 14 * d) };
			br->SetColor(D2D1::ColorF(1, 1, 1, g.expPanelHot == 8 ? 0.95f : 0.62f));
			DrawSpeakerIcon(dc, W - 12 * d, volY, d * 0.88f, false, br.get());
		});
	}

	void DrawExpBot()
	{
		if (!g.ok || !g.expBotS || !g.expBotDirty)
			return;
		g.expBotDirty = false;
		float d = g.d, W = g.expBotW, bx = g.expBotX, by = g.expBotY;
		Draw(g.expBotS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.55f), br.put());
			SetRectEmpty(&g.expBotHit[0]);
			SetRectEmpty(&g.expBotHit[2]);
			float cx = W * 0.50f, cy = 22 * d;
			D2D1_RECT_F r = D2D1::RectF(cx - 20 * d, cy - 16 * d, cx + 20 * d, cy + 16 * d);
			g.expBotHit[1] = { (LONG)lroundf(bx + r.left), (LONG)lroundf(by + r.top), (LONG)lroundf(bx + r.right), (LONG)lroundf(by + r.bottom) };
			bool act = (g.expPopMode == 1);
			float bgA = (g.expBotDown == 1) ? 0.24f : (act ? 0.18f : (g.expBotHot == 1 ? 0.12f : 0.f));
			if (bgA > 0.f) DrawCtrlPill(dc, r, bgA, 0.22f, br.get());
			br->SetColor(D2D1::ColorF(1, 1, 1, (act || g.expBotHot == 1) ? 0.98f : 0.62f));
			DrawAirPlayIcon(dc, cx, cy, d, br.get());
			std::wstring devName = (g.musicActiveDev < g.musicDevCount && !g.musicDevs[g.musicActiveDev].empty())
				? g.musicDevs[g.musicActiveDev] : L"Audio Output";
			com_ptr<IDWriteTextFormat> tf; com_ptr<IDWriteTextLayout> l;
			if (SUCCEEDED(MacCreateTextFormatSF(g.dw.get(), L"SF Pro Text", DWRITE_FONT_WEIGHT_MEDIUM, 10.5f * d, MacIdiomaLocale(), tf.put())))
			{
				tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
				tf->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
				if (SUCCEEDED(g.dw->CreateTextLayout(devName.c_str(), (UINT32)devName.size(), tf.get(), W - 16 * d, 20 * d, l.put())))
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.62f));
					dc->DrawTextLayout({ 8 * d, 42 * d }, l.get(), br.get());
				}
			}
		});
	}

	void DrawExpPop()
	{
		if (!g.ok || !g.expPop)
			return;
		if (g.expPopMode == 0 || !g.musicExpanded || IsRectEmpty(&g.expPopRc) || !g.expPopS)
		{
			g.expPopHitCount = 0;
			g.expPop.Opacity(0.f);
			return;
		}
		if (!g.expPopDirty)
			return;
		g.expPopDirty = false;
		float d = g.d, W = (float)(g.expPopRc.right - g.expPopRc.left), H = (float)(g.expPopRc.bottom - g.expPopRc.top), pad = 16 * d, rad = 18 * d;
		Draw(g.expPopS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.08f, 0.11f, 0.86f), br.put());
			D2D1_ROUNDED_RECT card = D2D1::RoundedRect(D2D1::RectF(pad, pad, pad + W, pad + H), rad, rad);
			dc->FillRoundedRectangle(card, br.get());
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.22f));
			dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pad + 0.5f, pad + 0.5f, pad + W - 0.5f, pad + H - 0.5f), rad - 0.5f, rad - 0.5f), br.get(), 1.f);
			g.expPopHitCount = 0;
			if (g.expPopMode == 1)
			{
				UINT32 nDevs = (std::min)(g.musicDevCount, (UINT32)WACOS_MEDIA_MAX_DEVS);
				g.expPopHitCount = (int)nDevs;
				for (UINT32 i = 0; i < nDevs; ++i)
				{
					float ry = pad + 10 * d + i * 30 * d;
					D2D1_RECT_F rr = D2D1::RectF(pad + 10 * d, ry, pad + W - 10 * d, ry + 27 * d);
					g.expPopHit[i] = { g.expPopRc.left + (LONG)lroundf(rr.left - pad), g.expPopRc.top + (LONG)lroundf(rr.top - pad),
						g.expPopRc.left + (LONG)lroundf(rr.right - pad), g.expPopRc.top + (LONG)lroundf(rr.bottom - pad) };
					bool act = (i == g.musicActiveDev);
					DrawCtrlPill(dc, rr, g.expPopDown == (int)i ? 0.24f : (act ? 0.16f : (g.expPopHot == (int)i ? 0.11f : 0.f)), act ? 0.22f : 0.f, br.get());
					br->SetColor(D2D1::ColorF(1, 1, 1, act ? 0.98f : 0.52f));
					if (act) dc->FillEllipse(D2D1::Ellipse({ rr.left + 12 * d, ry + 13.5f * d }, 3.8f * d, 3.8f * d), br.get());
					else dc->DrawEllipse(D2D1::Ellipse({ rr.left + 12 * d, ry + 13.5f * d }, 3.8f * d, 3.8f * d), br.get(), 1.2f * d);
					if (auto l = EllipsisLayout(g.musicDevs[i].c_str(), 11.5f * d, act ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR, W - 44 * d))
					{
						br->SetColor(D2D1::ColorF(1, 1, 1, act ? 0.98f : 0.80f));
						dc->DrawTextLayout({ rr.left + 24 * d, ry + 6 * d }, l.get(), br.get());
					}
				}
			}
			else if (g.expPopMode == 2)
			{
				const wchar_t* rptLbl = (g.musicRepeat == 1) ? L"Repeat: One" : (g.musicRepeat == 2 ? L"Repeat: All" : L"Repeat: Off");
				const wchar_t* lbls[2] = { g.musicShuffle ? L"Shuffle: On" : L"Shuffle: Off", rptLbl };
				bool act[2] = { g.musicShuffle, g.musicRepeat != 0 };
				g.expPopHitCount = 2;
				for (int i = 0; i < 2; ++i)
				{
					float ry = pad + 10 * d + i * 32 * d;
					D2D1_RECT_F rr = D2D1::RectF(pad + 10 * d, ry, pad + W - 10 * d, ry + 28 * d);
					g.expPopHit[i] = { g.expPopRc.left + (LONG)lroundf(rr.left - pad), g.expPopRc.top + (LONG)lroundf(rr.top - pad),
						g.expPopRc.left + (LONG)lroundf(rr.right - pad), g.expPopRc.top + (LONG)lroundf(rr.bottom - pad) };
					DrawCtrlPill(dc, rr, g.expPopDown == i ? 0.24f : (act[i] ? 0.20f : (g.expPopHot == i ? 0.12f : 0.05f)), act[i] ? 0.26f : 0.10f, br.get());
					if (auto l = EllipsisLayout(lbls[i], 12.f * d, DWRITE_FONT_WEIGHT_SEMI_BOLD, W - 28 * d))
					{
						br->SetColor(D2D1::ColorF(1, 1, 1, act[i] ? 1.f : 0.84f));
						dc->DrawTextLayout({ rr.left + 12 * d, ry + 6 * d }, l.get(), br.get());
					}
				}
			}
		});
		g.expPop.Opacity(1.f);
	}

	void DrawExpPin()
	{
		if (!g.ok || !g.expPinS)
			return;
		float d = g.d, W = 256 * d, H = 56 * d, pad = 16 * d;
		g.expPinDirty = false;
		Draw(g.expPinS, [&](ID2D1DeviceContext* dc) {
			com_ptr<ID2D1SolidColorBrush> br;
			dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.24f), br.put());
			dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pad - 2 * d, pad + 2 * d, pad + W + 2 * d, pad + H + 6 * d), 28 * d, 28 * d), br.get());
			br->SetColor(D2D1::ColorF(0.11f, 0.11f, 0.15f, 0.78f));
			dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pad, pad, pad + W, pad + H), 26 * d, 26 * d), br.get());
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.24f));
			dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pad + 0.5f, pad + 0.5f, pad + W - 0.5f, pad + H - 0.5f), 25.5f * d, 25.5f * d), br.get(), 1.f);

			// Mini avatar left + inner glass PIN pill
			float avSz = 30 * d, avX = pad + 12 * d, avY = pad + (H - avSz) * 0.5f;
			if (g.avatarPix && g.avatarSize > 0)
			{
				com_ptr<ID2D1Bitmap> abmp;
				dc->CreateBitmap(D2D1::SizeU(g.avatarSize, g.avatarSize), g.avatarPix, g.avatarSize * 4,
					D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), abmp.put());
				if (abmp)
				{
					com_ptr<ID2D1RoundedRectangleGeometry> ac;
					if (SUCCEEDED(g.d2d->CreateRoundedRectangleGeometry(D2D1::RoundedRect(D2D1::RectF(avX, avY, avX + avSz, avY + avSz), avSz * 0.5f, avSz * 0.5f), ac.put())))
					{
						dc->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), ac.get()), nullptr);
						dc->DrawBitmap(abmp.get(), D2D1::RectF(avX, avY, avX + avSz, avY + avSz), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
						dc->PopLayer();
					}
				}
			}
			else
			{
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.22f));
				dc->FillEllipse(D2D1::Ellipse({ avX + avSz * 0.5f, avY + avSz * 0.5f }, avSz * 0.5f, avSz * 0.5f), br.get());
			}

			float px0 = avX + avSz + 10 * d, pw = W - (px0 - pad) - 12 * d, ph = 30 * d, py0 = pad + (H - ph) * 0.5f;
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.14f));
			dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(px0, py0, px0 + pw, py0 + ph), ph * 0.5f, ph * 0.5f), br.get());
			br->SetColor(D2D1::ColorF(1, 1, 1, 0.28f));
			dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(px0 + 0.5f, py0 + 0.5f, px0 + pw - 0.5f, py0 + ph - 0.5f), ph * 0.5f - 0.5f, ph * 0.5f - 0.5f), br.get(), 1.f);

			if (g.dots > 0)
			{
				int nd = (std::min)(g.dots, 12);
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.96f));
				for (int i = 0; i < nd; ++i)
					dc->FillEllipse(D2D1::Ellipse({ px0 + 16 * d + i * 11 * d, py0 + ph * 0.5f }, 3.2f * d, 3.2f * d), br.get());
				float cr = ph * 0.34f, cx = px0 + pw - 15 * d, cy = py0 + ph * 0.5f;
				br->SetColor(D2D1::ColorF(1, 1, 1, 0.85f));
				dc->DrawEllipse(D2D1::Ellipse({ cx, cy }, cr, cr), br.get(), 1.2f * d);
				float a = cr * 0.45f;
				dc->DrawLine({ cx - a, cy }, { cx + a, cy }, br.get(), 1.3f * d);
				dc->DrawLine({ cx + a * 0.1f, cy - a * 0.85f }, { cx + a, cy }, br.get(), 1.3f * d);
				dc->DrawLine({ cx + a * 0.1f, cy + a * 0.85f }, { cx + a, cy }, br.get(), 1.3f * d);
				g.expPinSubmitRc = {
					g.expPinRc.left + (LONG)lroundf((cx - cr - 6 * d) - pad),
					g.expPinRc.top + (LONG)lroundf((cy - cr - 6 * d) - pad),
					g.expPinRc.left + (LONG)lroundf((cx + cr + 6 * d) - pad),
					g.expPinRc.top + (LONG)lroundf((cy + cr + 6 * d) - pad),
				};
			}
			else
			{
				SetRectEmpty(&g.expPinSubmitRc);
				const wchar_t* hint = g.pin ? L"Enter PIN" : L"Enter Password";
				if (auto l = EllipsisLayout(hint, 12.f * d, DWRITE_FONT_WEIGHT_SEMI_BOLD, pw - 24 * d))
				{
					br->SetColor(D2D1::ColorF(1, 1, 1, 0.65f));
					dc->DrawTextLayout({ px0 + 14 * d, py0 + 7.5f * d }, l.get(), br.get());
				}
			}
		});
	}

	void DrawExpPinIfOpen()
	{
		DrawExpPin();
	}

	void EnsureExpandedLayers()
	{
		if (!g.ok || !g.host || !g.root || !g.compositor)
			return;
		RECT hrc{};
		GetClientRect(g.host, &hrc);
		float W = (float)hrc.right, H = (float)hrc.bottom, d = g.d;
		if (W <= 0 || H <= 0)
			return;

		float bigSz = (float)lroundf((std::min)(H * 0.510f, W * 0.287f));
		g.expBigSz = bigSz;
		g.expBigX = (float)lroundf(W * 0.194f);
		g.expBigY = (float)lroundf(H * 0.189f);
		g.expArtRc = { (LONG)g.expBigX, (LONG)g.expBigY, (LONG)(g.expBigX + bigSz), (LONG)(g.expBigY + bigSz) };
		g.expMiniX = !IsRectEmpty(&g.musicArtRc) ? (float)g.musicArtRc.left : (g.musicRc.left + 16 * d);
		g.expMiniY = !IsRectEmpty(&g.musicArtRc) ? (float)g.musicArtRc.top : (g.musicRc.top + 14 * d);
		g.expMiniSz = 44 * d;

		g.expPanelX = (float)lroundf(W * 0.515f);
		g.expPanelY = (float)lroundf(H * 0.260f);
		g.expPanelW = (float)lroundf(W * 0.295f);
		g.expPanelH = (float)lroundf(H * 0.480f);

		g.expBotW = 300 * d;
		g.expBotH = 64 * d;
		g.expBotX = (W - g.expBotW) * 0.5f;
		g.expBotY = H * 0.825f;

		bool resized = fabsf(g.expDrawnW - W) >= 0.5f || fabsf(g.expDrawnH - H) >= 0.5f;
		if (!g.expBg)
		{
			g.expBgS = NewSurface(320.f, 180.f);
			g.expBg = Sprite(g.expBgS, W, H);
			{
				auto bgBrush = g.compositor.CreateSurfaceBrush(g.expBgS);
				bgBrush.Stretch(wuc::CompositionStretch::Fill);
				g.expBg.Brush(bgBrush);
			}
			g.expBg.Opacity(0.f);

			g.expTopS = NewSurface(W, 56 * d);
			g.expTop = Sprite(g.expTopS, W, 56 * d);
			g.expTop.Opacity(0.f);

			g.expBotS = NewSurface(g.expBotW, g.expBotH);
			g.expBot = Sprite(g.expBotS, g.expBotW, g.expBotH);
			g.expBot.Offset({ g.expBotX, g.expBotY, 0 });
			g.expBot.Opacity(0.f);

			g.expPanelS = NewSurface(g.expPanelW, g.expPanelH);
			g.expPanel = Sprite(g.expPanelS, g.expPanelW, g.expPanelH);
			g.expPanel.Offset({ g.expPanelX, g.expPanelY, 0 });
			g.expPanel.Opacity(0.f);

			g.expArtS = NewSurface(bigSz, bigSz);
			g.expArt = Sprite(g.expArtS, bigSz, bigSz);
			g.expArt.Opacity(0.f);

			float pw = 256 * d, ph = 56 * d, pad = 16 * d;
			g.expPinS = NewSurface(pw + 2 * pad, ph + 2 * pad);
			g.expPin = Sprite(g.expPinS, pw + 2 * pad, ph + 2 * pad);
			g.expPin.Offset({ (W - pw) * 0.5f - pad, H, 0 });
			g.expPin.Opacity(0.f);

			for (auto v : { (wuc::Visual)g.expBg, (wuc::Visual)g.expTop, (wuc::Visual)g.expBot, (wuc::Visual)g.expPanel, (wuc::Visual)g.expArt, (wuc::Visual)g.expPin })
				g.root.Children().InsertBelow(v, g.black);

			g.expBgDirty = g.expArtDirty = g.expTopDirty = g.expPanelDirty = g.expBotDirty = g.expPinDirty = true;
		}
		else if (resized)
		{
			g.expBg.Size({ W, H });
			g.expTopS = NewSurface(W, 56 * d); g.expTop.Brush(g.compositor.CreateSurfaceBrush(g.expTopS)); g.expTop.Size({ W, 56 * d });
			g.expBotS = NewSurface(g.expBotW, g.expBotH); g.expBot.Brush(g.compositor.CreateSurfaceBrush(g.expBotS)); g.expBot.Size({ g.expBotW, g.expBotH });
			g.expBot.Offset({ g.expBotX, g.expBotY, 0 });
			g.expPanelS = NewSurface(g.expPanelW, g.expPanelH); g.expPanel.Brush(g.compositor.CreateSurfaceBrush(g.expPanelS)); g.expPanel.Size({ g.expPanelW, g.expPanelH });
			g.expPanel.Offset({ g.expPanelX, g.expPanelY, 0 });
			g.expArtS = NewSurface(bigSz, bigSz); g.expArt.Brush(g.compositor.CreateSurfaceBrush(g.expArtS)); g.expArt.Size({ bigSz, bigSz });
			g.expBgDirty = g.expArtDirty = g.expTopDirty = g.expPanelDirty = g.expBotDirty = g.expPinDirty = true;
		}
		g.expDrawnW = W; g.expDrawnH = H;

		if (g.expPopMode != 0)
		{
			float popW = 240 * d, pad = 16 * d;
			float popH = (g.expPopMode == 1)
				? (20 * d + (float)(std::max)(1u, (std::min)(g.musicDevCount, (UINT32)WACOS_MEDIA_MAX_DEVS)) * 30 * d)
				: (20 * d + 64 * d);
			float popX = (W - popW) * 0.5f, popY = g.expBotY - popH - 8 * d;
			RECT nrc = { (LONG)lroundf(popX), (LONG)lroundf(popY), (LONG)lroundf(popX + popW), (LONG)lroundf(popY + popH) };
			if (!g.expPop)
			{
				g.expPopS = NewSurface(popW + 2 * pad, popH + 2 * pad);
				g.expPop = Sprite(g.expPopS, popW + 2 * pad, popH + 2 * pad);
				g.expPop.Opacity(0.f);
				g.root.Children().InsertBelow(g.expPop, g.expPin);
				g.expPopDirty = true;
			}
			else if (fabsf(g.expPopDrawnW - popW) >= 0.5f || fabsf(g.expPopDrawnH - popH) >= 0.5f)
			{
				g.expPopS = NewSurface(popW + 2 * pad, popH + 2 * pad);
				g.expPop.Brush(g.compositor.CreateSurfaceBrush(g.expPopS));
				g.expPop.Size({ popW + 2 * pad, popH + 2 * pad });
				g.expPopDirty = true;
			}
			g.expPopDrawnW = popW; g.expPopDrawnH = popH;
			if (!EqualRect(&nrc, &g.expPopRc))
			{
				g.expPopRc = nrc;
				g.expPop.Offset({ nrc.left - pad, nrc.top - pad, 0 });
				g.expPopDirty = true;
			}
		}
		else if (g.expPop)
		{
			SetRectEmpty(&g.expPopRc);
			g.expPop.Opacity(0.f);
		}
	}

	void ApplyExpandedLayout(float v)
	{
		g.expProg = v;
		if (g.expExiting)
			return;
		float aBg = (std::min)(1.f, (std::max)(0.f, v * 1.15f));
		if (g.expBg) { g.expBg.Scale({ 1.f, 1.f, 1.f }); g.expBg.Opacity(aBg); }
		if (g.expArt && g.expBigSz > 1.f)
		{
			float pauseMul = 1.f - (1.f - g.expPauseScale) * v;
			float curSz = (g.expMiniSz + (g.expBigSz - g.expMiniSz) * v) * pauseMul;
			float miniCx = g.expMiniX + g.expMiniSz * 0.5f;
			float miniCy = g.expMiniY + g.expMiniSz * 0.5f;
			float bigCx = g.expBigX + g.expBigSz * 0.5f;
			float bigCy = g.expBigY + g.expBigSz * 0.5f;
			float curX = (miniCx + (bigCx - miniCx) * v) - curSz * 0.5f;
			float curY = (miniCy + (bigCy - miniCy) * v) - curSz * 0.5f;
			float sc = curSz / g.expBigSz;
			g.expArt.CenterPoint({ 0.f, 0.f, 0.f });
			g.expArt.Offset({ curX, curY, 0.f });
			g.expArt.Scale({ sc, sc, 1.f });
			g.expArt.Opacity(v <= 0.004f ? 0.f : 1.f);
		}
		float uiA = (std::min)(1.f, (std::max)(0.f, (v - 0.22f) / 0.78f));
		if (g.expTop) { g.expTop.Scale({ 1.f, 1.f, 1.f }); g.expTop.Opacity(uiA); }
		if (g.expBot) { g.expBot.Scale({ 1.f, 1.f, 1.f }); g.expBot.Opacity(uiA); }
		if (g.expPanel)
		{
			g.expPanel.Scale({ 1.f, 1.f, 1.f });
			g.expPanel.Opacity(uiA);
			g.expPanel.Offset({ g.expPanelX, g.expPanelY + (1.f - uiA) * 14.f * g.d, 0.f });
		}
		float bgOutA = 1.f - v;
		if (g.music && !g.musicExiting && g.musicVisible)
			g.music.Opacity(bgOutA);
		if (g.block && !g.expExiting && g.visible)
			g.block.Opacity(bgOutA);
		if (g.top && !g.expExiting)
			g.top.Opacity(bgOutA);
		if (g.bar && !g.expExiting && (g.barMask & 1))
			g.bar.Opacity(bgOutA);
		if (v <= 0.004f && !g.musicExpanded)
		{
			if (g.expPop) g.expPop.Opacity(0.f);
			if (g.expPin) g.expPin.Opacity(0.f);
		}
	}

	void ApplyExpPinLayout(float v)
	{
		g.expPinProg = v;
		if (!g.expPin || g.expExiting || !g.host)
			return;
		RECT hrc{}; GetClientRect(g.host, &hrc);
		float d = g.d, pw = 256 * d, ph = 56 * d, pad = 16 * d;
		float W = (float)hrc.right, H = (float)hrc.bottom;
		float left = (W - pw) * 0.5f;
		float top = H - v * (ph + 26.f * d);
		g.expPinRc = { (LONG)lroundf(left), (LONG)lroundf(top), (LONG)lroundf(left + pw), (LONG)lroundf(top + ph) };
		g.expPin.Scale({ 1.f, 1.f, 1.f });
		g.expPin.Offset({ left - pad, top - pad, 0.f });
		g.expPin.Opacity((std::min)(1.f, (std::max)(0.f, v * 1.4f)));
		if (g.dots > 0)
		{
			float cx = g.expPinRc.right - 27.f * d;
			float cy = (g.expPinRc.top + g.expPinRc.bottom) * 0.5f;
			float r = 17.f * d;
			g.expPinSubmitRc = { (LONG)lroundf(cx - r), (LONG)lroundf(cy - r), (LONG)lroundf(cx + r), (LONG)lroundf(cy + r) };
		}
		else
			SetRectEmpty(&g.expPinSubmitRc);
	}

	void SetExpPinOpen(bool open)
	{
		if (!g.ok || !g.musicExpanded)
			open = false;
		if (g.expPinOpen == open)
			return;
		g.expPinOpen = open;
		if (open && g.expPopMode != 0)
		{
			g.expPopMode = 0;
			g.expPanelDirty = g.expBotDirty = true;
			DrawExpPanel();
			DrawExpBot();
			if (g.expPop) g.expPop.Opacity(0.f);
		}
		EnsureExpandedLayers();
		g.expPinDirty = true;
		DrawExpPin();
		Animate(ExpPinT, g.expPinProg, open ? 1.f : 0.f, 0, open ? 260 : 180, 1);
	}

	void SetExpVisualScale(float sc, float alphaMul)
	{
		float a = (std::min)(1.f, (std::max)(0.f, alphaMul));
		if (g.expBg) g.expBg.Opacity(a);
		if (g.expArt)
		{
			float eff = g.expPauseScale * sc;
			g.expArt.CenterPoint({ g.expBigSz * 0.5f, g.expBigSz * 0.5f, 0 });
			g.expArt.Offset({ g.expBigX, g.expBigY, 0 });
			g.expArt.Scale({ eff, eff, 1 });
			g.expArt.Opacity(a);
		}
		if (g.expPanel) g.expPanel.Opacity(a);
		if (g.expTop) g.expTop.Opacity(a);
		if (g.expBot) g.expBot.Opacity(a);
		if (g.expPop && g.expPopMode) g.expPop.Opacity(a);
		if (g.expPin && g.expPinOpen) g.expPin.Opacity(a);
	}

	void SetMusicExpanded(bool on)
	{
		if (!g.ok || g.musicExpanded == on)
			return;
		g.musicExpanded = on;
		g.musicPopMode = 0;
		g.expPopMode = 0;
		if (g.musicPop) g.musicPop.Opacity(0.f);
		EnsureExpandedLayers();
		if (on)
		{
			g.expPinOpen = false;
			g.expPinProg = 0.f;
			g.expPauseScale = g.musicPlaying ? 1.0f : 0.86f;
			g.expBgDirty = g.expArtDirty = g.expTopDirty = g.expPanelDirty = g.expBotDirty = g.expPinDirty = true;
			DrawExpBg();
			DrawExpArt();
			SyncExpArtVideo();
			DrawExpTop(g.expDrawnW);
			DrawExpPanel();
			DrawExpBot();
			DrawExpPin();
			Animate(ExpT, g.expProg, 1.f, 0, 420, 1);
		}
		else
		{
			ExpArtVideoStop();
			g.expPinOpen = false;
			g.expScrubbing = false;
			g.expVolDragging = false;
			if (g.expPop) g.expPop.Opacity(0.f);
			if (g.expPin) Animate(ExpPinT, g.expPinProg, 0.f, 0, 180, 1);
			Animate(ExpT, g.expProg, 0.f, 0, 340, 1);
		}
	}

	void DrawMusic()
	{
		DrawMusicBase();
		DrawMusicEq();
		DrawMusicProg();
		DrawMusicCtrl();
		if (g.musicPopMode != 0)
			DrawMusicPop();
	}

	bool ReadSharedMusic()
	{
		static HANDLE s_map = nullptr;
		static const WacOSAuthMediaState* s_view = nullptr;
		static ULONGLONG s_lastOpen = 0;
		static ULONGLONG s_lastReprobe = 0;

		if (s_view)
		{
			ULONGLONG now = GetTickCount64();
			ULONGLONG viewTick = s_view->updated_tick_ms;
			bool viewStale = (s_view->magic != WACOS_MEDIA_MAGIC)
				|| (s_view->playing && viewTick > 0 && now > viewTick && (now - viewTick) > 15000ULL)
				|| (!s_view->has && viewTick > 0 && now > viewTick && (now - viewTick) > 20000ULL);
			if (viewStale && (now - s_lastReprobe) >= 5000ULL)
			{
				s_lastReprobe = now;
				if (HANDLE nm = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\WacOSAuthMediaState"))
				{
					if (const auto* nv = (const WacOSAuthMediaState*)MapViewOfFile(nm, FILE_MAP_READ, 0, 0, sizeof(WacOSAuthMediaState)))
					{
						if (nv->updated_tick_ms != viewTick || nv->magic == WACOS_MEDIA_MAGIC)
						{
							UnmapViewOfFile(s_view);
							CloseHandle(s_map);
							s_map = nm;
							s_view = nv;
						}
						else
						{
							UnmapViewOfFile(nv);
							CloseHandle(nm);
						}
					}
					else
					{
						CloseHandle(nm);
					}
				}
			}
		}

		if (!s_view)
		{
			ULONGLONG now = GetTickCount64();
			if (now - s_lastOpen < 800)
				return false;
			s_lastOpen = now;
			s_map = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\WacOSAuthMediaState");
			if (!s_map)
				return false;
			s_view = (const WacOSAuthMediaState*)MapViewOfFile(s_map, FILE_MAP_READ, 0, 0, sizeof(WacOSAuthMediaState));
			if (!s_view)
			{
				CloseHandle(s_map);
				s_map = nullptr;
				return false;
			}
		}
		g.musicShmView = s_view;

		for (int attempt = 0; attempt < 4; ++attempt)
		{
			UINT32 s1 = *(const volatile UINT32*)&s_view->seq;
			if (s1 & 1)
			{
				YieldProcessor();
				continue;
			}
			MemoryBarrier();

			UINT32 magic = s_view->magic;
			UINT32 ver = s_view->version;
			UINT32 has = s_view->has;
			UINT32 playing = s_view->playing;
			UINT32 tint = s_view->tint_rgb;
			UINT32 posMs = s_view->pos_ms;
			UINT32 lenMs = s_view->len_ms;
			ULONGLONG tickMs = s_view->updated_tick_ms;
			UINT32 artGen = s_view->art_gen;
			UINT32 aw = (std::min)(s_view->art_w, (UINT32)WACOS_MEDIA_MAX_ART);
			UINT32 ah = (std::min)(s_view->art_h, (UINT32)WACOS_MEDIA_MAX_ART);
			UINT32 flags = s_view->reserved;
			UINT32 devCount = (std::min)(s_view->dev_count, (UINT32)WACOS_MEDIA_MAX_DEVS);
			UINT32 activeDev = s_view->active_dev;

			WCHAR titleBuf[WACOS_MEDIA_MAX_STR] = {};
			WCHAR artistBuf[WACOS_MEDIA_MAX_STR] = {};
			WCHAR albumBuf[WACOS_MEDIA_MAX_STR] = {};
			WCHAR animBuf[WACOS_MEDIA_ANIM_PATH] = {};
			UINT32 animGen = 0;
			std::wstring devTmp[WACOS_MEDIA_MAX_DEVS];
			if (has && magic == WACOS_MEDIA_MAGIC && ver >= 1 && ver <= WACOS_MEDIA_VER)
			{
				memcpy(titleBuf, (const void*)s_view->title, sizeof(titleBuf));
				memcpy(artistBuf, (const void*)s_view->artist, sizeof(artistBuf));
				titleBuf[WACOS_MEDIA_MAX_STR - 1] = 0;
				artistBuf[WACOS_MEDIA_MAX_STR - 1] = 0;
				if (ver >= 3)
				{
					memcpy(albumBuf, (const void*)s_view->album, sizeof(albumBuf));
					albumBuf[WACOS_MEDIA_MAX_STR - 1] = 0;
				}
				if (ver >= 4)
				{
					animGen = s_view->anim_gen;
					memcpy(animBuf, (const void*)s_view->anim_path, sizeof(animBuf));
					animBuf[WACOS_MEDIA_ANIM_PATH - 1] = 0;
				}
				if (ver >= 2)
				{
					for (UINT32 di = 0; di < devCount; ++di)
					{
						WCHAR dbuf[WACOS_MEDIA_DEV_STR] = {};
						memcpy(dbuf, (const void*)s_view->dev_names[di], sizeof(dbuf));
						dbuf[WACOS_MEDIA_DEV_STR - 1] = 0;
						devTmp[di] = dbuf;
					}
				}
			}

			bool needArt = has && aw > 0 && ah > 0 && (artGen != g.musicArtGen || g.musicArtW != aw || g.musicArtH != ah || g.musicArtPix.empty());
			std::vector<BYTE> artTmp;
			if (needArt)
			{
				size_t bytes = (size_t)aw * ah * 4;
				artTmp.resize(bytes);
				memcpy(artTmp.data(), s_view->art_pbgra, bytes);
			}

			MemoryBarrier();
			UINT32 s2 = *(const volatile UINT32*)&s_view->seq;
			if (s1 != s2)
				continue;

			if (magic != WACOS_MEDIA_MAGIC || ver < 1 || ver > WACOS_MEDIA_VER)
				return false;
			bool validTitle = (has != 0) && titleBuf[0] != 0;
			if (!validTitle)
			{
				if (g.musicAllowHoldPaused && !g.musicTitle.empty())
				{
					if (g.musicPlaying || !g.musicHas)
					{
						g.musicPlaying = false;
						g.musicHas = true;
						g.musicDirty = true;
						g.musicProgDirty = true;
						g.musicCtrlDirty = true;
						g.expPanelDirty = true;
						g.expBotDirty = true;
						if (g.musicExpanded)
							Animate(ExpPauseScale, g.expPauseScale, 0.86f, 0, 280, 1);
					}
					return true;
				}
				g.musicHas = false;
				g.musicPlaying = false;
				g.musicTitle.clear();
				g.musicArtist.clear();
				g.musicAlbum.clear();
				g.musicAnimPath.clear();
				g.expAnimAvail = false;
				g.musicArtW = 0;
				g.musicArtH = 0;
				g.musicArtPix.clear();
				ExpArtVideoStop();
				g.expBgDirty = g.expArtDirty = g.expPanelDirty = g.expBotDirty = g.expPopDirty = g.expTopDirty = true;
				if (g.musicExpanded)
					SetMusicExpanded(false);
				return true;
			}
			ULONGLONG nowTick = GetTickCount64();
			bool stalePlaying = playing && tickMs > 0 && nowTick > tickMs && (nowTick - tickMs) > 300000ULL;
			bool nowPlaying = (playing != 0) && !stalePlaying;
			UINT32 newTint = tint ? tint : 0xFFFFFF;
			bool canShuffle = (flags & (1u << 0)) != 0;
			bool shuffle = (flags & (1u << 1)) != 0;
			bool canRepeat = (flags & (1u << 2)) != 0;
			int repeat = (int)((flags >> 3) & 0x3u);
			bool muted = (flags & (1u << 5)) != 0;
			bool liked = (flags & (1u << 6)) != 0;
			bool animEnabled = (ver >= 4) ? ((flags & (1u << 7)) != 0) : g.expAnimEnabled;
			bool animAvail = (ver >= 4) ? ((flags & (1u << 16)) != 0) : false;
			int animState = (ver >= 4) ? (int)((flags >> 17) & 0x3u) : 0;
			int animPct = (ver >= 4) ? (int)((flags >> 19) & 0x7Fu) : 0;
			if (animPct > 100) animPct = 100;
			int vol = (ver >= 2) ? (int)((flags >> 8) & 0xFFu) : g.musicVol;
			if (vol > 100) vol = 100;

			bool devsChanged = (g.musicDevCount != devCount || g.musicActiveDev != activeDev);
			if (!devsChanged)
			{
				for (UINT32 di = 0; di < devCount; ++di)
					if (g.musicDevs[di] != devTmp[di]) { devsChanged = true; break; }
			}
			bool popChanged = !g.musicHas || g.musicShuffle != shuffle || g.musicCanShuffle != canShuffle
				|| g.musicRepeat != repeat || g.musicCanRepeat != canRepeat
				|| g.musicLiked != liked
				|| g.musicMuted != muted || (!g.musicVolDragging && g.musicVol != vol) || devsChanged;
			bool animChanged = (ver >= 4) && (g.expAnimEnabled != animEnabled || g.expAnimAvail != animAvail
				|| g.expAnimState != animState || g.expAnimPct != animPct
				|| g.musicAnimPath != animBuf || g.musicAnimGen != animGen);

			bool expMetaChanged = !g.musicHas || g.musicAlbum != albumBuf;
			bool baseChanged = !g.musicHas
				|| g.musicPlaying != nowPlaying
				|| g.musicTintRgb != newTint
				|| g.musicTitle != titleBuf
				|| g.musicArtist != artistBuf
				|| needArt
				|| (aw == 0 && (g.musicArtW != 0 || g.musicArtH != 0));
			bool progChanged = baseChanged
				|| g.musicLenMs != lenMs
				|| (lenMs > 1000 && posMs / 1000 != g.musicDrawnSec);
			bool ctrlChanged = !g.musicHas || g.musicPlaying != nowPlaying || g.musicLiked != liked;
			bool playingToggled = g.musicPlaying != nowPlaying;
			g.musicHas = true;
			g.musicAllowHoldPaused = true;
			g.musicPlaying = nowPlaying;
			if (playingToggled && g.musicExpanded)
				Animate(ExpPauseScale, g.expPauseScale, nowPlaying ? 1.0f : 0.86f, 0, 280, 1);
			g.musicTintRgb = newTint;
			if (!g.musicScrubbing && !g.expScrubbing)
			{
				bool samePlaying = g.musicHas && g.musicPlaying && nowPlaying
					&& g.musicTitle == titleBuf && g.musicArtist == artistBuf;
				bool smallBackJitter = false;
				if (samePlaying && lenMs > 1000)
				{
					UINT32 curShown = CurrentMusicPosMs();
					ULONGLONG dtIn = (tickMs > 0 && nowTick > tickMs && (nowTick - tickMs) < 300000ULL) ? (nowTick - tickMs) : 0ULL;
					UINT32 incomingNow = (UINT32)(std::min)((ULONGLONG)lenMs, (ULONGLONG)posMs + dtIn);
					if (curShown > incomingNow && (curShown - incomingNow) < 2000u)
						smallBackJitter = true;
				}
				if (!smallBackJitter)
				{
					g.musicPosMs = posMs;
					g.musicTickMs = tickMs;
				}
			}
			g.musicLenMs = lenMs;
			g.musicTitle = titleBuf;
			g.musicArtist = artistBuf;
			g.musicAlbum = albumBuf;
			if (ver >= 4)
			{
				g.expAnimEnabled = animEnabled;
				g.expAnimAvail = animAvail;
				g.expAnimState = animState;
				g.expAnimPct = animPct;
				g.musicAnimGen = animGen;
				g.musicAnimPath = animBuf;
			}
			if (ver >= 2)
			{
				g.musicCanShuffle = canShuffle;
				g.musicShuffle = shuffle;
				g.musicCanRepeat = canRepeat;
				g.musicRepeat = repeat;
				g.musicLiked = liked;
				g.musicMuted = muted;
				if (!g.musicVolDragging && !g.expVolDragging)
					g.musicVol = vol;
				g.musicDevCount = devCount;
				g.musicActiveDev = activeDev;
				for (UINT32 di = 0; di < WACOS_MEDIA_MAX_DEVS; ++di)
					g.musicDevs[di] = (di < devCount) ? devTmp[di] : std::wstring();
			}
			if (needArt)
			{
				g.musicArtPix = std::move(artTmp);
				g.musicArtW = aw;
				g.musicArtH = ah;
				g.musicArtGen = artGen;
			}
			else if (aw == 0 || ah == 0)
			{
				g.musicArtW = 0;
				g.musicArtH = 0;
				g.musicArtPix.clear();
				g.musicArtGen = artGen;
			}
			if (baseChanged)
			{
				g.musicDirty = true;
				g.expBgDirty = true;
				g.expArtDirty = true;
				g.expPanelDirty = true;
				g.expBotDirty = true;
			}
			if (progChanged || expMetaChanged)
			{
				g.musicProgDirty = true;
				g.expPanelDirty = true;
			}
			if (ctrlChanged)
			{
				g.musicCtrlDirty = true;
				g.expPanelDirty = true;
				g.expBotDirty = true;
			}
			if (popChanged)
			{
				g.musicPopDirty = true;
				g.expPanelDirty = true;
				g.expBotDirty = true;
				g.expPopDirty = true;
			}
			if (animChanged)
			{
				g.expTopDirty = true;
				g.expArtDirty = true;
			}
			return true;
		}
		return false;
	}

	void TriggerMediaEvent(int idx)
	{
		static const wchar_t* const names[3] = {
			L"Local\\WacOSAuthMediaPrev",
			L"Local\\WacOSAuthMediaToggle",
			L"Local\\WacOSAuthMediaNext",
		};
		if (idx < 0 || idx > 2)
			return;
		if (HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, names[idx]))
		{
			SetEvent(ev);
			CloseHandle(ev);
		}
	}

	void SendMediaCmd(UINT32 cmd, UINT32 arg)
	{
		static HANDLE s_cmdMap = nullptr;
		static WacOSAuthMediaCmd* s_cmdView = nullptr;
		static ULONGLONG s_lastTry = 0;
		if (!s_cmdView)
		{
			ULONGLONG now = GetTickCount64();
			if (now - s_lastTry >= 500)
			{
				s_lastTry = now;
				s_cmdMap = OpenFileMappingW(FILE_MAP_WRITE | FILE_MAP_READ, FALSE, L"Local\\WacOSAuthMediaCmd");
				if (s_cmdMap)
				{
					s_cmdView = (WacOSAuthMediaCmd*)MapViewOfFile(s_cmdMap, FILE_MAP_WRITE | FILE_MAP_READ, 0, 0, sizeof(WacOSAuthMediaCmd));
					if (!s_cmdView) { CloseHandle(s_cmdMap); s_cmdMap = nullptr; }
				}
			}
		}
		bool sent = false;
		if (s_cmdView)
		{
			if (HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\WacOSAuthMediaCmdEvt"))
			{
				s_cmdView->cmd = cmd;
				s_cmdView->arg = arg;
				MemoryBarrier();
				s_cmdView->seq = s_cmdView->seq + 1;
				MemoryBarrier();
				SetEvent(ev);
				CloseHandle(ev);
				sent = true;
			}
		}
		if (!sent && cmd >= 1 && cmd <= 3)
			TriggerMediaEvent(cmd == 3 ? 0 : (cmd == 1 ? 1 : 2));
	}

	UINT32 ScrubMsFromX(int px)
	{
		if (g.musicLenMs <= 1000)
			return 0;
		float x0 = g.musicRc.left + g.musicProgX0;
		float x1 = g.musicRc.left + g.musicProgX1;
		float frac = (x1 > x0 + 1.f) ? (std::min)(1.f, (std::max)(0.f, (px - x0) / (x1 - x0))) : 0.f;
		return (UINT32)lroundf(frac * (float)g.musicLenMs);
	}

	int VolFromX(int px)
	{
		float x0 = (float)g.musicVolBar.left + 4.f * g.d;
		float x1 = (float)g.musicVolBar.right - 4.f * g.d;
		float frac = (x1 > x0 + 1.f) ? (std::min)(1.f, (std::max)(0.f, (px - x0) / (x1 - x0))) : 0.f;
		return (int)lroundf(frac * 100.f);
	}

	UINT32 ExpScrubMsFromX(int px)
	{
		if (g.musicLenMs <= 1000)
			return 0;
		float frac = (g.expTrackX1 > g.expTrackX0 + 1.f)
			? (std::min)(1.f, (std::max)(0.f, (px - g.expTrackX0) / (g.expTrackX1 - g.expTrackX0)))
			: 0.f;
		return (UINT32)lroundf(frac * (float)g.musicLenMs);
	}

	int ExpVolFromX(int px)
	{
		float frac = (g.expVolX1 > g.expVolX0 + 1.f)
			? (std::min)(1.f, (std::max)(0.f, (px - g.expVolX0) / (g.expVolX1 - g.expVolX0)))
			: 0.f;
		return (int)lroundf(frac * 100.f);
	}
}

void MacCompMusicSetGlass(const BYTE* pbgra, int w, int h)
{
	if (!pbgra || w <= 0 || h <= 0)
		return;
	size_t bytes = (size_t)w * h * 4;
	g.musicGlassPix.assign(pbgra, pbgra + bytes);
	g.musicGlassW = w;
	g.musicGlassH = h;
	g.musicDirty = true;
	if (g.ok && g.musicVisible)
		DrawMusicBase();
}

void MacCompMusicSetPopGlass(const BYTE* pbgra, int w, int h)
{
	if (!pbgra || w <= 0 || h <= 0)
		return;
	size_t bytes = (size_t)w * h * 4;
	g.musicPopGlassPix.assign(pbgra, pbgra + bytes);
	g.musicPopGlassW = w;
	g.musicPopGlassH = h;
	g.musicPopDirty = true;
	if (g.ok && g.musicVisible && g.musicPopMode != 0)
		DrawMusicPop();
}

bool MacCompMusicExpanded()
{
	return g.ok && (g.musicExpanded || g.expProg > 0.01f);
}

bool MacCompExpPinOpen()
{
	return g.ok && g.musicExpanded && g.expPinOpen;
}

void MacCompSetExpPin(bool open)
{
	SetExpPinOpen(open);
}

void MacCompMusicSetExpanded(bool open)
{
	SetMusicExpanded(open);
}

bool MacCompMusicPtInCard(POINT pt)
{
	if (!g.ok || !g.musicVisible)
		return false;
	if (g.musicExpanded || g.expProg > 0.01f)
		return true;
	if (g.musicScrubbing || g.musicVolDragging)
		return true;
	if (PtInRect(&g.musicRc, pt))
		return true;
	if (g.musicPopMode != 0 && PtInRect(&g.musicPopRc, pt))
		return true;
	return false;
}

bool MacCompMusicSync(bool allowShow, RECT* outCardRc, RECT* outPopRc)
{
	if (outCardRc)
		SetRectEmpty(outCardRc);
	if (outPopRc)
		SetRectEmpty(outPopRc);
	if (!g.ok || !g.host)
		return false;
	ReadSharedMusic();
	bool want = allowShow && g.musicHas && !sec.on && !g.musicExiting;
	if (!want)
	{
		bool dropExpanded = !g.musicHas || sec.on || g.musicExiting;
		if (g.musicVisible || (dropExpanded && (g.musicExpanded || g.expProg > 0.004f)))
		{
			g.musicVisible = false;
			g.musicHot = -1;
			g.musicDown = -1;
			g.musicArtHot = false;
			g.musicArtDown = false;
			g.musicPopMode = 0;
			g.musicPopHot = -1;
			g.musicPopDown = -1;
			g.musicProgHot = false;
			g.musicScrubbing = false;
			g.musicVolDragging = false;
			g.expPopMode = 0;
			g.expScrubbing = false;
			g.expVolDragging = false;
			StopTween(MusicOpacity);
			EnsureMusicEqTimer(false);
			ExpArtVideoStop();
			if (dropExpanded)
			{
				g.musicExpanded = false;
				g.expPinOpen = false;
				g.expProg = 0.f;
				g.expPinProg = 0.f;
				StopTween(ExpT);
				StopTween(ExpPinT);
				StopTween(ExpPauseScale);
			}
			if (g.music)
				g.music.Opacity(0.f);
			if (g.musicPop)
				g.musicPop.Opacity(0.f);
			if (!g.expExiting)
			{
				if (g.expBg) g.expBg.Opacity(0.f);
				if (g.expArt) g.expArt.Opacity(0.f);
				if (g.expTop) g.expTop.Opacity(0.f);
				if (g.expPanel) g.expPanel.Opacity(0.f);
				if (g.expBot) g.expBot.Opacity(0.f);
				if (g.expPop) g.expPop.Opacity(0.f);
				if (g.expPin) g.expPin.Opacity(0.f);
				if (dropExpanded && !sec.on)
				{
					if (g.top) g.top.Opacity(1.f);
					if (g.bar && (g.barMask & 1)) g.bar.Opacity(1.f);
					if (g.block && g.visible) g.block.Opacity(1.f);
				}
			}
		}
		return false;
	}

	RECT hrc{};
	GetClientRect(g.host, &hrc);
	float W = (float)hrc.right, H = (float)hrc.bottom;
	if (W <= 0 || H <= 0)
		return false;
	float d = g.d;
	float cardW = (std::min)(284 * d, (std::max)(240 * d, W - 32 * d));
	float cardH = 136 * d;
	float pad = 16 * d;

	float cyPill = !IsRectEmpty(&g.pillRc) ? (g.pillRc.top + g.pillRc.bottom) * 0.5f : H * 0.913f;
	float pillTop = !IsRectEmpty(&g.pillRc) ? (float)g.pillRc.top : (cyPill - 13 * d);
	float avatarTop = pillTop - 107 * d;
	float minTop = 235 * d;
	float maxBottom = (std::max)(minTop + cardH, avatarTop - 32 * d);
	float cardTop = (std::max)(minTop, maxBottom - cardH);
	float cardLeft = (W - cardW) * 0.5f;

	RECT newRc = {
		(LONG)lroundf(cardLeft),
		(LONG)lroundf(cardTop),
		(LONG)lroundf(cardLeft + cardW),
		(LONG)lroundf(cardTop + cardH),
	};

	bool needSurface = !g.music || fabsf(g.musicDrawnW - cardW) >= 0.5f || fabsf(g.musicDrawnH - cardH) >= 0.5f;
	if (!g.music)
	{
		g.musicS = NewSurface(cardW + 2 * pad, cardH + 2 * pad);
		g.music = Sprite(g.musicS, cardW + 2 * pad, cardH + 2 * pad);
		g.music.Opacity(0.f);

		g.musicProgS = NewSurface(cardW, 24 * d);
		g.musicProg = Sprite(g.musicProgS, cardW, 24 * d);
		g.musicProg.Offset({ pad, pad + 65 * d, 0 });
		g.music.Children().InsertAtTop(g.musicProg);

		g.musicCtrlS = NewSurface(cardW, 40 * d);
		g.musicCtrl = Sprite(g.musicCtrlS, cardW, 40 * d);
		g.musicCtrl.Offset({ pad, pad + 90 * d, 0 });
		g.music.Children().InsertAtTop(g.musicCtrl);

		g.musicEqS = NewSurface(24 * d, 20 * d);
		g.musicEq = Sprite(g.musicEqS, 24 * d, 20 * d);
		g.musicEq.Offset({ pad + cardW - 38 * d, pad + 26 * d, 0 });
		g.music.Children().InsertAtTop(g.musicEq);
		g.musicEqW = cardW;

		if (g.block)
			g.root.Children().InsertBelow(g.music, g.block);
		else
			g.root.Children().InsertAtTop(g.music);
		g.musicDirty = g.musicProgDirty = g.musicCtrlDirty = g.musicEqDirty = true;
	}
	else if (needSurface)
	{
		g.musicS = NewSurface(cardW + 2 * pad, cardH + 2 * pad);
		g.music.Brush(g.compositor.CreateSurfaceBrush(g.musicS));
		g.music.Size({ cardW + 2 * pad, cardH + 2 * pad });

		g.musicProgS = NewSurface(cardW, 24 * d);
		g.musicProg.Brush(g.compositor.CreateSurfaceBrush(g.musicProgS));
		g.musicProg.Size({ cardW, 24 * d });
		g.musicProg.Offset({ pad, pad + 65 * d, 0 });

		g.musicCtrlS = NewSurface(cardW, 40 * d);
		g.musicCtrl.Brush(g.compositor.CreateSurfaceBrush(g.musicCtrlS));
		g.musicCtrl.Size({ cardW, 40 * d });
		g.musicCtrl.Offset({ pad, pad + 90 * d, 0 });

		g.musicEqS = NewSurface(24 * d, 20 * d);
		g.musicEq.Brush(g.compositor.CreateSurfaceBrush(g.musicEqS));
		g.musicEq.Size({ 24 * d, 20 * d });
		g.musicEq.Offset({ pad + cardW - 38 * d, pad + 26 * d, 0 });
		g.musicEqW = cardW;
		g.musicDirty = g.musicProgDirty = g.musicCtrlDirty = g.musicEqDirty = true;
	}
	if (!EqualRect(&newRc, &g.musicRc))
	{
		g.musicRc = newRc;
		g.music.Offset({ newRc.left - pad, newRc.top - pad, 0 });
		g.musicDirty = g.musicProgDirty = g.musicCtrlDirty = true;
	}
	if (outCardRc)
		*outCardRc = newRc;

	if (g.musicPopMode == 1 && g.musicLikeToastUntil > 0 && GetTickCount64() >= g.musicLikeToastUntil)
	{
		g.musicLikeToastUntil = 0;
		g.musicPopMode = 0;
	}

	if (g.musicPopMode != 0)
	{
		float popW = (g.musicPopMode == 1) ? (102 * d) : (240 * d);
		float popH = (g.musicPopMode == 1)
			? (34 * d)
			: (56 * d + (float)(std::max)(1u, (std::min)(g.musicDevCount, (UINT32)WACOS_MEDIA_MAX_DEVS)) * 30 * d);
		float popLeft = (g.musicPopMode == 1)
			? (cardLeft - 12 * d - popW)
			: (cardLeft + cardW + 12 * d);
		if (popLeft < 12 * d) popLeft = 12 * d;
		if (popLeft + popW > W - 12 * d) popLeft = W - 12 * d - popW;
		float popTop = (g.musicPopMode == 1)
			? (cardTop + cardH - 42 * d)
			: (cardTop + cardH - popH);
		if (popTop < 12 * d) popTop = 12 * d;
		RECT newPopRc = {
			(LONG)lroundf(popLeft),
			(LONG)lroundf(popTop),
			(LONG)lroundf(popLeft + popW),
			(LONG)lroundf(popTop + popH),
		};
		bool needPop = !g.musicPop || fabsf(g.musicPopDrawnW - popW) >= 0.5f || fabsf(g.musicPopDrawnH - popH) >= 0.5f;
		if (!g.musicPop)
		{
			g.musicPopS = NewSurface(popW + 2 * pad, popH + 2 * pad);
			g.musicPop = Sprite(g.musicPopS, popW + 2 * pad, popH + 2 * pad);
			g.musicPop.Opacity(0.f);
			if (g.block)
				g.root.Children().InsertBelow(g.musicPop, g.block);
			else
				g.root.Children().InsertAtTop(g.musicPop);
			g.musicPopDirty = true;
		}
		else if (needPop)
		{
			g.musicPopS = NewSurface(popW + 2 * pad, popH + 2 * pad);
			g.musicPop.Brush(g.compositor.CreateSurfaceBrush(g.musicPopS));
			g.musicPop.Size({ popW + 2 * pad, popH + 2 * pad });
			g.musicPopDirty = true;
		}
		if (!EqualRect(&newPopRc, &g.musicPopRc))
		{
			g.musicPopRc = newPopRc;
			g.musicPop.Offset({ newPopRc.left - pad, newPopRc.top - pad, 0 });
			g.musicPopDirty = true;
		}
		if (outPopRc)
			*outPopRc = newPopRc;
	}
	else
	{
		SetRectEmpty(&g.musicPopRc);
		g.musicPopHitCount = 0;
		if (g.musicPop)
			g.musicPop.Opacity(0.f);
	}

	DrawMusic();
	if (!g.musicVisible)
	{
		g.musicVisible = true;
		Animate(MusicOpacity, g.music.Opacity(), (g.musicExpanded || g.expProg > 0.01f) ? (1.f - g.expProg) : 1.f, 0, 220, 2);
		if (g.musicExpanded)
		{
			EnsureExpandedLayers();
			ApplyExpandedLayout(g.expProg > 0.01f ? g.expProg : 1.f);
		}
	}
	else if (!HasTween(MusicOpacity) && !HasTween(ExpT) && !g.expExiting && !g.musicExiting)
	{
		float targetA = (g.musicExpanded || g.expProg > 0.01f) ? (1.f - g.expProg) : 1.f;
		if (g.music && fabsf(g.music.Opacity() - targetA) > 0.01f)
			g.music.Opacity(targetA);
		if (!g.musicExpanded && g.expProg <= 0.004f && g.top && g.top.Opacity() < 0.99f)
			g.top.Opacity(1.f);
	}
	if (g.musicExpanded || g.expProg > 0.004f)
	{
		EnsureExpandedLayers();
		DrawExpBg();
		DrawExpArt();
		SyncExpArtVideo();
		DrawExpTop(g.expDrawnW);
		DrawExpPanel();
		DrawExpBot();
		if (g.expPopMode != 0)
			DrawExpPop();
		else if (g.expPop)
			g.expPop.Opacity(0.f);
		if (g.expPinOpen || g.expPinProg > 0.004f)
			DrawExpPin();
		if (g.musicExpanded && !HasTween(ExpT) && !g.expExiting && g.expProg < 0.99f)
			ApplyExpandedLayout(1.f);
	}
	EnsureMusicEqTimer(g.musicVisible && g.musicPlaying && !g.musicExpanded);
	return true;
}

bool MacCompMusicHover(POINT pt)
{
	if (!g.ok || !g.musicVisible)
		return false;
	if (g.musicExpanded)
	{
		if (g.expScrubbing)
		{
			g.musicScrubMs = ExpScrubMsFromX(pt.x);
			g.expPanelDirty = true;
			DrawExpPanel();
			DrawExpTop(g.expDrawnW);
			return true;
		}
		if (g.expVolDragging)
		{
			int nv = ExpVolFromX(pt.x);
			if (nv != g.musicVol)
			{
				g.musicVol = nv;
				g.musicMuted = (nv == 0);
				g.expPanelDirty = true;
				DrawExpPanel();
				ULONGLONG now = GetTickCount64();
				if (now - g.musicLastVolSendTick >= 40)
				{
					g.musicLastVolSendTick = now;
					SendMediaCmd(7, (UINT32)nv);
				}
			}
			return true;
		}
		int topHot = -1;
		for (int i = 0; i < 3; ++i)
			if (PtInRect(&g.expTopHit[i], pt)) { topHot = i; break; }
		if (topHot != g.expTopHot)
		{
			g.expTopHot = topHot;
			g.expTopDirty = true;
			DrawExpTop(g.expDrawnW);
		}
		int panHot = -1;
		for (int i = 0; i < 9; ++i)
		{
			if (i == 2 && g.musicLenMs <= 1000)
				continue;
			if (PtInRect(&g.expPanelHit[i], pt)) { panHot = i; break; }
		}
		if (panHot != g.expPanelHot)
		{
			g.expPanelHot = panHot;
			g.expPanelDirty = true;
			DrawExpPanel();
		}
		int botHot = -1;
		for (int i = 0; i < 3; ++i)
			if (PtInRect(&g.expBotHit[i], pt)) { botHot = i; break; }
		if (botHot != g.expBotHot)
		{
			g.expBotHot = botHot;
			g.expBotDirty = true;
			DrawExpBot();
		}
		if (g.expPopMode != 0)
		{
			int ph = -1;
			for (int i = 0; i < g.expPopHitCount; ++i)
				if (PtInRect(&g.expPopHit[i], pt)) { ph = i; break; }
			if (ph != g.expPopHot)
			{
				g.expPopHot = ph;
				g.expPopDirty = true;
				DrawExpPop();
			}
		}
		return true;
	}
	if (g.musicScrubbing)
	{
		g.musicScrubMs = ScrubMsFromX(pt.x);
		g.musicProgDirty = true;
		DrawMusicProg();
		return true;
	}
	if (g.musicVolDragging)
	{
		int nv = VolFromX(pt.x);
		if (nv != g.musicVol)
		{
			g.musicVol = nv;
			g.musicMuted = (nv == 0);
			g.musicPopDirty = true;
			DrawMusicPop();
			ULONGLONG now = GetTickCount64();
			if (now - g.musicLastVolSendTick >= 40)
			{
				g.musicLastVolSendTick = now;
				SendMediaCmd(7, (UINT32)nv);
			}
		}
		return true;
	}
	bool artHot = PtInRect(&g.musicArtRc, pt) != FALSE;
	if (artHot != g.musicArtHot)
	{
		g.musicArtHot = artHot;
		g.musicDirty = true;
		DrawMusicBase();
	}
	int hit = -1;
	for (int i = 0; i < 5; ++i)
		if (PtInRect(&g.musicBtn[i], pt))
		{
			hit = i;
			break;
		}
	if (hit != g.musicHot)
	{
		g.musicHot = hit;
		g.musicCtrlDirty = true;
		DrawMusicCtrl();
	}
	bool progHot = (g.musicLenMs > 1000) && PtInRect(&g.musicProgHit, pt) != FALSE;
	if (progHot != g.musicProgHot)
	{
		g.musicProgHot = progHot;
		g.musicProgDirty = true;
		DrawMusicProg();
	}
	if (g.musicPopMode != 0)
	{
		int ph = -1;
		for (int i = 0; i < g.musicPopHitCount; ++i)
			if (PtInRect(&g.musicPopHit[i], pt)) { ph = i; break; }
		if (ph != g.musicPopHot)
		{
			g.musicPopHot = ph;
			g.musicPopDirty = true;
			DrawMusicPop();
		}
	}
	return MacCompMusicPtInCard(pt);
}

int MacCompMusicMouse(POINT pt, bool down)
{
	if (!g.ok || !g.musicVisible)
		return -1;
	if (g.musicExpanded)
	{
		int topHit = -1;
		for (int i = 0; i < 3; ++i)
			if (PtInRect(&g.expTopHit[i], pt)) { topHit = i; break; }
		int panHit = -1;
		for (int i = 0; i < 9; ++i)
		{
			if (i == 2 && g.musicLenMs <= 1000)
				continue;
			if (PtInRect(&g.expPanelHit[i], pt)) { panHit = i; break; }
		}
		int botHit = -1;
		for (int i = 0; i < 3; ++i)
			if (PtInRect(&g.expBotHit[i], pt)) { botHit = i; break; }
		int ePopHit = -1;
		if (g.expPopMode != 0)
		{
			for (int i = 0; i < g.expPopHitCount; ++i)
				if (PtInRect(&g.expPopHit[i], pt)) { ePopHit = i; break; }
		}
		bool onArt = PtInRect(&g.expArtRc, pt) != FALSE;

		if (down)
		{
			if (g.expPinOpen)
			{
				if (g.dots > 0 && PtInRect(&g.expPinSubmitRc, pt))
					return 40;
				if (PtInRect(&g.expPinRc, pt))
					return 41;
				SetExpPinOpen(false);
			}
			if (g.expPopMode != 0 && ePopHit >= 0)
			{
				g.expPopDown = ePopHit;
				g.expPopDirty = true;
				DrawExpPop();
				return 50 + ePopHit;
			}
			if (panHit == 2)
			{
				g.expScrubbing = true;
				g.musicScrubMs = ExpScrubMsFromX(pt.x);
				g.expPanelDirty = true;
				DrawExpPanel();
				return 10;
			}
			if (panHit == 7)
			{
				g.expVolDragging = true;
				g.musicVol = ExpVolFromX(pt.x);
				g.musicMuted = (g.musicVol == 0);
				g.musicLastVolSendTick = GetTickCount64();
				g.expPanelDirty = true;
				DrawExpPanel();
				SendMediaCmd(7, (UINT32)g.musicVol);
				return 21;
			}
			if (g.expPopMode != 0 && !PtInRect(&g.expPopRc, pt) && panHit != 1 && botHit != 1 && botHit != 2)
			{
				g.expPopMode = 0;
				g.expPanelDirty = g.expBotDirty = true;
				DrawExpPanel();
				DrawExpBot();
				DrawExpPop();
			}
			if (g.expTopDown != topHit) { g.expTopDown = topHit; g.expTopDirty = true; DrawExpTop(g.expDrawnW); }
			if (g.expPanelDown != panHit) { g.expPanelDown = panHit; g.expPanelDirty = true; DrawExpPanel(); }
			if (g.expBotDown != botHit) { g.expBotDown = botHit; g.expBotDirty = true; DrawExpBot(); }
			g.musicArtDown = onArt;
			return (topHit >= 0) ? (60 + topHit) : (panHit >= 0 ? (70 + panHit) : (botHit >= 0 ? (80 + botHit) : (onArt ? 31 : 99)));
		}

		if (g.expScrubbing)
		{
			g.expScrubbing = false;
			g.musicScrubMs = ExpScrubMsFromX(pt.x);
			g.musicPosMs = g.musicScrubMs;
			g.musicTickMs = GetTickCount64();
			g.expPanelDirty = true;
			DrawExpPanel();
			DrawExpTop(g.expDrawnW);
			SendMediaCmd(5, g.musicScrubMs);
			return 10;
		}
		if (g.expVolDragging)
		{
			g.expVolDragging = false;
			g.musicVol = ExpVolFromX(pt.x);
			g.musicMuted = (g.musicVol == 0);
			g.expPanelDirty = true;
			DrawExpPanel();
			SendMediaCmd(7, (UINT32)g.musicVol);
			return 21;
		}
		int pPopDown = g.expPopDown;
		if (g.expPopDown != -1)
		{
			g.expPopDown = -1;
			g.expPopDirty = true;
			DrawExpPop();
		}
		if (g.expPopMode != 0 && pPopDown >= 0 && pPopDown == ePopHit)
		{
			if (g.expPopMode == 1)
			{
				UINT32 di = (UINT32)pPopDown;
				if (di < g.musicDevCount)
				{
					g.musicActiveDev = di;
					g.expPopMode = 0;
					g.expBotDirty = g.expPopDirty = true;
					DrawExpBot();
					DrawExpPop();
					SendMediaCmd(9, di);
				}
			}
			else if (g.expPopMode == 2)
			{
				if (pPopDown == 0)
				{
					g.musicShuffle = !g.musicShuffle;
					g.expBotDirty = g.expPopDirty = true;
					DrawExpBot();
					DrawExpPop();
					SendMediaCmd(4, g.musicShuffle ? 1u : 0u);
				}
				else if (pPopDown == 1)
				{
					g.musicRepeat = (g.musicRepeat == 0) ? 2 : (g.musicRepeat == 2 ? 1 : 0);
					g.expPopDirty = true;
					DrawExpPop();
					SendMediaCmd(6, (UINT32)g.musicRepeat);
				}
			}
			return 50 + pPopDown;
		}
		int pTop = g.expTopDown, pPan = g.expPanelDown, pBot = g.expBotDown;
		bool pArt = g.musicArtDown;
		g.expTopDown = -1;
		g.expPanelDown = -1;
		g.expBotDown = -1;
		g.musicArtDown = false;
		if (pTop != -1) { g.expTopDirty = true; DrawExpTop(g.expDrawnW); }
		if (pPan != -1) { g.expPanelDirty = true; DrawExpPanel(); }
		if (pBot != -1) { g.expBotDirty = true; DrawExpBot(); }
		if (g.expPinOpen && PtInRect(&g.expPinRc, pt))
			return (g.dots > 0 && PtInRect(&g.expPinSubmitRc, pt)) ? 40 : 41;

		if ((pTop == 0 || pTop == 1) && pTop == topHit)
		{
			SetMusicExpanded(false);
			return 31;
		}
		if (pTop == 2 && topHit == 2)
		{
			if (g.expAnimEnabled && !g.expAnimAvail && g.musicAnimPath.empty() && g.expAnimState != 1)
				return 62;
			g.expAnimEnabled = !g.expAnimEnabled;
			g.expTopDirty = true;
			DrawExpTop(g.expDrawnW);
			SendMediaCmd(12, g.expAnimEnabled ? 1u : 0u);
			SyncExpArtVideo();
			return 62;
		}
		if (pArt && onArt)
		{
			SetMusicExpanded(false);
			return 31;
		}
		if (pPan >= 0 && pPan == panHit)
		{
			if (pPan == 0)
			{
				g.musicLiked = !g.musicLiked;
				g.expPanelDirty = g.expBotDirty = g.musicCtrlDirty = true;
				DrawExpPanel();
				DrawExpBot();
				SendMediaCmd(10, g.musicLiked ? 1u : 0u);
				return 3;
			}
			if (pPan == 1)
			{
				g.expPopMode = (g.expPopMode == 2) ? 0 : 2;
				g.expPopHot = -1;
				g.expPopDown = -1;
				EnsureExpandedLayers();
				g.expPanelDirty = g.expBotDirty = g.expPopDirty = true;
				DrawExpPanel();
				DrawExpBot();
				DrawExpPop();
				return 71;
			}
			if (pPan >= 3 && pPan <= 5)
			{
				TriggerMediaEvent(pPan - 3);
				return pPan - 3;
			}
			if (pPan == 6)
			{
				g.musicMuted = !g.musicMuted;
				g.expPanelDirty = true;
				DrawExpPanel();
				SendMediaCmd(8, 0);
				return 20;
			}
			if (pPan == 8)
			{
				g.musicMuted = false;
				g.musicVol = (g.musicVol < 100) ? (std::min)(100, g.musicVol + 10) : 100;
				g.expPanelDirty = true;
				DrawExpPanel();
				SendMediaCmd(7, (UINT32)g.musicVol);
				return 21;
			}
		}
		if (pBot >= 0 && pBot == botHit)
		{
			if (pBot == 0)
			{
				g.musicLiked = !g.musicLiked;
				g.expPanelDirty = g.expBotDirty = g.musicCtrlDirty = true;
				DrawExpPanel();
				DrawExpBot();
				SendMediaCmd(10, g.musicLiked ? 1u : 0u);
				return 3;
			}
			if (pBot == 1 || pBot == 2)
			{
				int targetMode = (pBot == 1) ? 1 : 2;
				g.expPopMode = (g.expPopMode == targetMode) ? 0 : targetMode;
				g.expPopHot = -1;
				g.expPopDown = -1;
				EnsureExpandedLayers();
				g.expPanelDirty = g.expBotDirty = g.expPopDirty = true;
				DrawExpPanel();
				DrawExpBot();
				DrawExpPop();
				return 80 + pBot;
			}
		}
		return 99;
	}
	int hit = -1;
	for (int i = 0; i < 5; ++i)
		if (PtInRect(&g.musicBtn[i], pt))
		{
			hit = i;
			break;
		}
	int popHit = -1;
	if (g.musicPopMode != 0)
	{
		for (int i = 0; i < g.musicPopHitCount; ++i)
			if (PtInRect(&g.musicPopHit[i], pt)) { popHit = i; break; }
	}
	bool onProg = (g.musicLenMs > 1000) && PtInRect(&g.musicProgHit, pt) != FALSE;

	if (down)
	{
		if (g.musicPopMode == 2 && popHit == 1)
		{
			g.musicArtDown = false;
			g.musicVolDragging = true;
			g.musicVol = VolFromX(pt.x);
			g.musicMuted = (g.musicVol == 0);
			g.musicLastVolSendTick = GetTickCount64();
			g.musicPopDirty = true;
			DrawMusicPop();
			SendMediaCmd(7, (UINT32)g.musicVol);
			return 21;
		}
		if (g.musicPopMode != 0 && popHit >= 0)
		{
			g.musicArtDown = false;
			g.musicPopDown = popHit;
			g.musicPopDirty = true;
			DrawMusicPop();
			return 20 + popHit;
		}
		if (onProg)
		{
			g.musicArtDown = false;
			g.musicScrubbing = true;
			g.musicScrubMs = ScrubMsFromX(pt.x);
			g.musicProgDirty = true;
			DrawMusicProg();
			return 10;
		}
		if (hit < 0 && PtInRect(&g.musicArtRc, pt))
		{
			g.musicArtDown = true;
			return 30;
		}
		g.musicArtDown = false;
		if (g.musicDown != hit)
		{
			g.musicDown = hit;
			g.musicCtrlDirty = true;
			DrawMusicCtrl();
		}
		if (g.musicPopMode != 0 && !PtInRect(&g.musicRc, pt) && !PtInRect(&g.musicPopRc, pt))
		{
			g.musicPopMode = 0;
			g.musicCtrlDirty = true;
			DrawMusicCtrl();
			DrawMusicPop();
			return -1;
		}
		return PtInRect(&g.musicRc, pt) ? (hit >= 0 ? hit : 99) : -1;
	}

	if (g.musicScrubbing)
	{
		g.musicScrubbing = false;
		g.musicScrubMs = ScrubMsFromX(pt.x);
		g.musicPosMs = g.musicScrubMs;
		g.musicTickMs = GetTickCount64();
		g.musicProgDirty = true;
		DrawMusicProg();
		SendMediaCmd(5, g.musicScrubMs);
		return 10;
	}
	if (g.musicVolDragging)
	{
		g.musicVolDragging = false;
		g.musicVol = VolFromX(pt.x);
		g.musicMuted = (g.musicVol == 0);
		g.musicPopDirty = true;
		DrawMusicPop();
		SendMediaCmd(7, (UINT32)g.musicVol);
		return 21;
	}
	if (g.musicArtDown)
	{
		bool onArt = PtInRect(&g.musicArtRc, pt) != FALSE;
		g.musicArtDown = false;
		if (onArt)
		{
			SetMusicExpanded(true);
			return 30;
		}
	}

	int pPopDown = g.musicPopDown;
	if (g.musicPopDown != -1)
	{
		g.musicPopDown = -1;
		g.musicPopDirty = true;
		DrawMusicPop();
	}
	if (g.musicPopMode != 0 && pPopDown >= 0 && pPopDown == popHit)
	{
		if (g.musicPopMode == 1)
		{
			if (pPopDown == 0)
			{
				g.musicShuffle = !g.musicShuffle;
				g.musicPopDirty = true;
				DrawMusicPop();
				SendMediaCmd(4, g.musicShuffle ? 1u : 0u);
			}
			else if (pPopDown == 1)
			{
				g.musicRepeat = (g.musicRepeat == 0) ? 2 : (g.musicRepeat == 2 ? 1 : 0);
				g.musicPopDirty = true;
				DrawMusicPop();
				SendMediaCmd(6, (UINT32)g.musicRepeat);
			}
			else if (pPopDown == 2 || pPopDown == 3)
			{
				if (g.musicLenMs > 1000)
				{
					UINT32 cur = CurrentMusicPosMs();
					UINT32 dst = (pPopDown == 2) ? (cur > 10000u ? cur - 10000u : 0u) : (std::min)(g.musicLenMs, cur + 10000u);
					g.musicPosMs = dst;
					g.musicTickMs = GetTickCount64();
					g.musicProgDirty = true;
					DrawMusicProg();
					SendMediaCmd(5, dst);
				}
			}
		}
		else if (g.musicPopMode == 2)
		{
			if (pPopDown == 0)
			{
				g.musicMuted = !g.musicMuted;
				g.musicPopDirty = true;
				DrawMusicPop();
				SendMediaCmd(8, 0);
			}
			else if (pPopDown >= 2)
			{
				UINT32 di = (UINT32)(pPopDown - 2);
				if (di < g.musicDevCount)
				{
					g.musicActiveDev = di;
					g.musicPopDirty = true;
					DrawMusicPop();
					SendMediaCmd(9, di);
				}
			}
		}
		return 20 + pPopDown;
	}

	int pressed = g.musicDown;
	if (g.musicDown != -1)
	{
		g.musicDown = -1;
		g.musicCtrlDirty = true;
		DrawMusicCtrl();
	}
	if (pressed >= 0 && pressed == hit)
	{
		if (hit >= 0 && hit <= 2)
		{
			TriggerMediaEvent(hit);
			return hit;
		}
		if (hit == 3)
		{
			g.musicLiked = !g.musicLiked;
			g.musicPopMode = 1;
			g.musicLikeToastUntil = GetTickCount64() + 1600ULL;
			g.musicPopHot = -1;
			g.musicPopDown = -1;
			g.musicPopGlassPix.clear();
			g.musicCtrlDirty = true;
			g.musicPopDirty = true;
			DrawMusicCtrl();
			SendMediaCmd(10, g.musicLiked ? 1u : 0u);
			return 3;
		}
		if (hit == 4)
		{
			g.musicLikeToastUntil = 0;
			g.musicPopMode = (g.musicPopMode == 2) ? 0 : 2;
			g.musicPopHot = -1;
			g.musicPopDown = -1;
			g.musicPopGlassPix.clear();
			g.musicCtrlDirty = true;
			g.musicPopDirty = true;
			DrawMusicCtrl();
			return 4;
		}
	}
	return -1;
}
