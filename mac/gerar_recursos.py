# Gera as imagens do AuthUX no estilo do login do Mac (Tahoe) por cima das originais do Windows 7 em resources\.
# Bitmaps de 32 bits com alfa direto (o DirectUI pré-multiplica; resbmp tipo 2/7 = alfa por pixel).
# Uso: python mac\gerar_recursos.py <papel-de-parede.jpg>
import math, os, struct, sys
from PIL import Image, ImageDraw, ImageFilter

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = os.path.join(RAIZ, 'resources')
S = 4  # superamostragem para bordas suaves


def salvar_bmp32(img, nome, premultiplicado=False):
    """RGBA -> BMP 32 bits BI_RGB, de baixo para cima, alfa direto (não pré-multiplicado)."""
    img = img.convert('RGBA')
    w, h = img.size
    px = img.load()
    linhas = []
    for y in range(h - 1, -1, -1):
        row = bytearray()
        for x in range(w):
            r, g, b, a = px[x, y]
            if premultiplicado:  # ImageList (giro de espera) desenha com AlphaBlend: quer pré-multiplicado
                row += bytes((b * a // 255, g * a // 255, r * a // 255, a))
            else:
                row += bytes((b, g, r, a))  # alfa direto: o DirectUI pré-multiplica sozinho
        linhas.append(bytes(row))
    dados = b''.join(linhas)
    cab = struct.pack('<IiiHHIIiiII', 40, w, h, 1, 32, 0, len(dados), 2835, 2835, 0, 0)
    arq = struct.pack('<2sIHHI', b'BM', 14 + 40 + len(dados), 0, 0, 14 + 40)
    with open(os.path.join(RES, nome), 'wb') as f:
        f.write(arq + cab + dados)


def tela(w, h):
    return Image.new('RGBA', (w * S, h * S), (0, 0, 0, 0))


def reduzir(im, w, h):
    return im.resize((w, h), Image.LANCZOS)


def arredondado(w, h, raio, cor, borda=None):
    im = tela(w, h)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, w * S - 1, h * S - 1), raio * S, fill=cor,
                        outline=borda, width=(S if borda else 0))
    return reduzir(im, w, h)


def circulo(n, cor, borda=None):
    im = tela(n, n)
    d = ImageDraw.Draw(im)
    d.ellipse((0, 0, n * S - 1, n * S - 1), fill=cor, outline=borda, width=(S if borda else 0))
    return reduzir(im, n, n)


def vazio(w, h):
    # alfa 1 (invisível): o DirectUI recusa bitmap com alfa todo zero ("Unable to load graphics")
    return Image.new('RGBA', (w, h), (0, 0, 0, 1))


BRANCO = (255, 255, 255)


def glifo_power(n):
    im = tela(n, n); d = ImageDraw.Draw(im); m = n * S
    lw = int(m * 0.09)
    pad = int(m * 0.18)
    d.arc((pad, pad, m - pad, m - pad), start=-55, end=235, fill=BRANCO + (255,), width=lw)
    d.line((m // 2, int(m * 0.12), m // 2, m // 2), fill=BRANCO + (255,), width=lw)
    return reduzir(im, n, n)


def glifo_acessibilidade(n):
    im = tela(n, n); d = ImageDraw.Draw(im); m = n * S
    lw = int(m * 0.08)
    d.ellipse((int(m * .42), int(m * .1), int(m * .58), int(m * .26)), fill=BRANCO + (255,))
    d.line((int(m * .18), int(m * .36), int(m * .82), int(m * .36)), fill=BRANCO + (255,), width=lw)
    d.line((m // 2, int(m * .36), m // 2, int(m * .62)), fill=BRANCO + (255,), width=lw)
    d.line((m // 2, int(m * .6), int(m * .33), int(m * .9)), fill=BRANCO + (255,), width=lw)
    d.line((m // 2, int(m * .6), int(m * .67), int(m * .9)), fill=BRANCO + (255,), width=lw)
    return reduzir(im, n, n)


def glifo_teclado(w, h):
    im = tela(w, h); d = ImageDraw.Draw(im)
    d.rounded_rectangle((S, S * 3, w * S - S, h * S - S * 3), 3 * S, outline=BRANCO + (255,), width=int(1.5 * S))
    for fila, y in enumerate((0.38, 0.55)):
        for i in range(6):
            x = 0.2 + i * 0.12
            d.rectangle((int(x * w * S), int(y * h * S), int((x + 0.06) * w * S), int((y + 0.08) * h * S)), fill=BRANCO + (255,))
    d.rectangle((int(.3 * w * S), int(.72 * h * S), int(.7 * w * S), int(.78 * h * S)), fill=BRANCO + (255,))
    return reduzir(im, w, h)


def glifo_chevron(w, h):
    im = tela(w, h); d = ImageDraw.Draw(im)
    d.line((S, S, w * S // 2, h * S - S * 2, w * S - S, S), fill=BRANCO + (255,), width=int(1.6 * S), joint='curve')
    return reduzir(im, w, h)


def icones_proprios():
    """Ícones brancos desenhados aqui (sem SF Symbols: a licença da Apple não deixa usar fora das plataformas dela)."""
    def traco(n):
        return max(S, int(n * S * 0.075))

    def energia(n):
        im = tela(n, n); d = ImageDraw.Draw(im); m = n * S; lw = traco(n)
        pad = int(m * 0.07)
        d.arc((pad, pad, m - pad, m - pad), start=-60, end=240, fill=BRANCO + (255,), width=lw)
        d.line((m // 2, int(m * 0.02), m // 2, int(m * 0.48)), fill=BRANCO + (255,), width=lw)
        return reduzir(im, n, n)

    def seta_baixo(w, h):
        im = tela(w, h); d = ImageDraw.Draw(im)
        d.line((int(w * S * .12), int(h * S * .2), w * S // 2, int(h * S * .8), int(w * S * .88), int(h * S * .2)),
               fill=BRANCO + (255,), width=max(S, int(h * S * 0.22)), joint='curve')
        return reduzir(im, w, h)

    def acessibilidade(n):
        im = tela(n, n); d = ImageDraw.Draw(im); m = n * S; lw = traco(n)
        d.ellipse((lw // 2, lw // 2, m - lw // 2, m - lw // 2), outline=BRANCO + (255,), width=lw)
        c = m / 2; r = m * 0.075
        d.ellipse((c - r, m * 0.2, c + r, m * 0.2 + 2 * r), fill=BRANCO + (255,))
        d.line((m * 0.27, m * 0.42, m * 0.73, m * 0.42), fill=BRANCO + (255,), width=lw)
        d.line((c, m * 0.42, c, m * 0.6), fill=BRANCO + (255,), width=lw)
        d.line((c, m * 0.6, m * 0.36, m * 0.8), fill=BRANCO + (255,), width=lw)
        d.line((c, m * 0.6, m * 0.64, m * 0.8), fill=BRANCO + (255,), width=lw)
        return reduzir(im, n, n)

    def teclado(w, h):
        im = tela(w, h); d = ImageDraw.Draw(im); W, H = w * S, h * S; lw = max(S, int(H * 0.07))
        x0, y0, x1, y1 = W * 0.08, H * 0.22, W * 0.92, H * 0.78
        d.rounded_rectangle((x0, y0, x1, y1), radius=H * 0.1, outline=BRANCO + (255,), width=lw)
        kw = (x1 - x0) / 9
        for linha, y in enumerate((0.36, 0.5)):
            for k in range(7):
                cx = x0 + kw * (1 + k)
                d.rectangle((cx, H * y, cx + kw * 0.55, H * y + H * 0.07), fill=BRANCO + (255,))
        d.rectangle((x0 + kw * 2.2, H * 0.63, x1 - kw * 2.2, H * 0.68), fill=BRANCO + (255,))
        return reduzir(im, w, h)

    salvar_bmp32(energia(16), '12215.bmp')
    salvar_bmp32(energia(16), '12216.bmp')
    salvar_bmp32(seta_baixo(10, 6), '12217.bmp')
    salvar_bmp32(acessibilidade(16), '12213.bmp')
    salvar_bmp32(teclado(26, 20), '12214.bmp')


def fundo_proprio(w, h):
    """Fundo padrão (só aparece sem papel instalado): degradê azul-violeta com uma onda clara, feito aqui."""
    import random
    pequeno = Image.new('RGB', (160, 120))
    px = pequeno.load()
    for y in range(120):
        for x in range(160):
            u, v = x / 159, y / 119
            onda = math.exp(-((v - 0.55 - 0.18 * math.sin(u * 3.2)) ** 2) / 0.02)
            r = 22 + 70 * u * v + 60 * onda
            g = 30 + 25 * u + 55 * onda
            b = 78 + 55 * (1 - v) + 70 * onda
            px[x, y] = (int(min(255, r)), int(min(255, g)), int(min(255, b)))
    im = pequeno.resize((w, h), Image.BICUBIC).filter(ImageFilter.GaussianBlur(max(w, h) / 120))
    # um pouco de grão para não formar faixas no degradê
    rnd = random.Random(7)
    ruido = Image.effect_noise((w, h), 6).convert('RGB')
    return Image.blend(im, ruido, 0.02) if rnd else im


def botao_seta(n, alfa_fundo):
    im = tela(n, n); d = ImageDraw.Draw(im); m = n * S
    d.ellipse((0, 0, m - 1, m - 1), fill=(255, 255, 255, alfa_fundo), outline=(255, 255, 255, 110), width=S)
    lw = int(m * 0.075)
    d.line((int(m * .28), m // 2, int(m * .72), m // 2), fill=BRANCO + (255,), width=lw)
    d.line((int(m * .52), int(m * .3), int(m * .73), m // 2, int(m * .52), int(m * .7)), fill=BRANCO + (255,), width=lw, joint='curve')
    return reduzir(im, n, n)


def avatar_padrao(n):
    im = Image.new('RGB', (n * S, n * S))
    d = ImageDraw.Draw(im); m = n * S
    for y in range(m):  # cinza do Mac, mais claro em cima
        c = int(168 - 40 * y / m)
        d.line((0, y, m, y), fill=(c, c, c + 4))
    d.ellipse((int(m * .33), int(m * .2), int(m * .67), int(m * .54)), fill=(240, 240, 242))
    d.ellipse((int(m * .14), int(m * .6), int(m * .86), int(m * 1.25)), fill=(240, 240, 242))
    im = im.resize((n, n), Image.LANCZOS)
    im.save(os.path.join(RES, 'usertile1.bmp'))


def main():
    papel = sys.argv[1] if len(sys.argv) > 1 else None

    # campo de senha (nine-grid 7px): normal, hover, ativo, desabilitado
    # vidro: o miolo tem o mesmo branco (60) que o código aplica no fundo do EDIT (MAC_GLASS_ALPHA)
    # pílula de 30 x 22 (nine-grid 11/3; sobra miolo de 8 para esticar): o miolo é o EDIT, pintado pelo código com o mesmo branco (92 = 36%)
    for nome, fundo, borda in (('11003.bmp', 92, 40), ('11002.bmp', 92, 70), ('11001.bmp', 92, 110), ('11000.bmp', 46, 30)):
        salvar_bmp32(arredondado(30, 22, 11, (255, 255, 255, fundo), (255, 255, 255, borda)), nome)

    # botão de enviar (seta num círculo)
    for nome, n, a in (('12282.bmp', 22, 92), ('12288.bmp', 22, 92), ('12286.bmp', 22, 120), ('12287.bmp', 22, 150),
                       ('12291.bmp', 28, 92), ('12289.bmp', 28, 120), ('12290.bmp', 28, 150)):
        salvar_bmp32(botao_seta(n, a), nome)

    # moldura do Windows 7 em volta da foto: some (a foto já sai redonda no código)
    for nome, n in (('12218.bmp', 80), ('12219.bmp', 80), ('12220.bmp', 80), ('12222.bmp', 80),
                    ('12233.bmp', 100), ('12234.bmp', 100), ('12235.bmp', 100), ('12237.bmp', 100),
                    ('12223.BMP', 190), ('12238.BMP', 238)):
        salvar_bmp32(vazio(n, n), nome)

    # marca do Windows: vazia
    for nome, (w, h) in (('Bitmap120.bmp', (350, 50)), ('Bitmap1120.bmp', (438, 63)), ('Bitmap2120.bmp', (525, 75))):
        salvar_bmp32(vazio(w, h), nome)

    # botões genéricos e da tela Ctrl+Alt+Del: pílula de vidro (nine-grid 8px)
    for nome, a in (('12263.bmp', 70), ('12260.bmp', 100), ('12259.bmp', 90), ('12261.bmp', 110), ('12262.bmp', 135)):
        salvar_bmp32(arredondado(30, 22, 11, (255, 255, 255, a), (255, 255, 255, 50)), nome)
    for nome, a in (('12228.bmp', 90), ('12229.bmp', 100), ('12230.bmp', 135)):
        salvar_bmp32(arredondado(30, 22, 11, (255, 255, 255, a), (255, 255, 255, 50)), nome)
    for nome in ('12227.BMP', '12224.BMP', '12225.BMP', '12226.BMP'):
        salvar_bmp32(vazio(20, 20), nome)

    # botões redondos de baixo (desligar, acessibilidade, opções): círculo de vidro
    for nome, a in (('13001.bmp', 50), ('13002.bmp', 60), ('13003.bmp', 95), ('13004.bmp', 55)):
        salvar_bmp32(circulo(30, (255, 255, 255, a)), nome)
    for nome in ('12296.bmp', '12293.bmp', '12294.bmp', '12292.bmp', '12295.bmp',
                 '12302.bmp', '12299.bmp', '12300.bmp', '12298.bmp', '12301.bmp'):
        salvar_bmp32(vazio(4, 4), nome)

    # glifos brancos
    icones_proprios()  # energia, menu, acessibilidade e teclado: desenhados aqui

    avatar_padrao(128)

    # indicador de atividade do Mac: 12 tracinhos brancos, o da frente forte e os de trás sumindo; 18 quadros por tira
    for nome, n in (('Bitmap5000.bmp', 12), ('Bitmap5001.bmp', 16), ('Bitmap5002.bmp', 20), ('Bitmap5003.bmp', 25), ('Bitmap5004.bmp', 30)):
        quadros = 18
        tira = Image.new('RGBA', (n * quadros, n), (0, 0, 0, 0))
        for q in range(quadros):
            im = tela(n, n); d = ImageDraw.Draw(im); m = n * S; c = m / 2
            giro = q / quadros * 2 * math.pi
            for k in range(12):
                ang = giro - k * 2 * math.pi / 12
                alfa = int(255 * max(0.18, 1 - k / 12))
                r0, r1 = m * 0.22, m * 0.46
                x0, y0 = c + r0 * math.sin(ang), c - r0 * math.cos(ang)
                x1, y1 = c + r1 * math.sin(ang), c - r1 * math.cos(ang)
                d.line((x0, y0, x1, y1), fill=(255, 255, 255, alfa), width=max(S, int(m * 0.085)))
            tira.paste(reduzir(im, n, n), (q * n, 0))
        salvar_bmp32(tira, nome, premultiplicado=True)

    # fundos padrão (o código desfoca; só aparecem sem papel instalado): degradê próprio em cada resolução, ou um
    # papel passado na linha de comando (só para uso pessoal: não distribuir imagem de terceiros na DLL)
    if not papel:
        for i in range(5031, 5057):
            p = os.path.join(RES, '%d.jpg' % i)
            w, h = Image.open(p).size
            fundo_proprio(w, h).save(p, quality=88)
    if papel:
        src = Image.open(papel).convert('RGB')
        for i in range(5031, 5057):
            p = os.path.join(RES, '%d.jpg' % i)
            w, h = Image.open(p).size
            esc = max(w / src.width, h / src.height)
            r = src.resize((max(w, int(src.width * esc + 0.5)), max(h, int(src.height * esc + 0.5))), Image.LANCZOS)
            x, y = (r.width - w) // 2, (r.height - h) // 2
            r.crop((x, y, x + w, y + h)).save(p, quality=84)
    print('ok')


if __name__ == '__main__':
    main()
