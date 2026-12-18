# Transforma o layout DirectUI do Windows 7 (resources\authui.xml do git) no estilo da tela de bloqueio do Mac
# (o mesmo da tela de bloqueio do SequoiaShell, modo Tahoe) e grava em authui.xml, authui2.xml e authui3.xml.
# Data, relógio de vidro e fonte de entrada não estão aqui: o código desenha no fundo (logonframe.cpp).
# Medidas em 1080p: foto de 53 com o centro 164 acima da borda de baixo, nome em 13 negrito, campo em pílula
# de 120 x 22; botões de energia e acessibilidade no canto de cima à direita, só o símbolo.
# Uso: python mac\layout_mac.py
import os, re, subprocess

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
s = subprocess.run(['git', 'show', 'HEAD:resources/authui.xml'], cwd=RAIZ, capture_output=True).stdout.decode('utf-8')
s = s.replace('\r\n', '\n')

TOPO_BLOCO = 620  # espaço acima do bloco de baixo (rp); 700rp transbordava em DPI >=125% (1080p) e gerava barra de rolagem


def rep(a, b):
    global s
    assert a in s, a[:80]
    s = s.replace(a, b, 1)


# bloco do usuário lá embaixo
rep('''			<element layout="borderlayout()">
				<element layoutpos="client" layout="verticalflowlayout(1,2,2,2)">''',
    '''			<element layout="borderlayout()">
				<element id="atom(MacBloco)" layoutpos="client" layout="verticalflowlayout(1,2,2,2)" padding="rect(0rp,%drp,0rp,0rp)">''' % TOPO_BLOCO)

# opções: no canto de cima à direita (acessibilidade junto com a energia); a camada delas vai para o topo
s, n = re.subn(r'(<element layout="borderlayout\(\)")(>\s*<element id="atom\(SoftKeyboardParent\)")', r'\1 layoutpos="top" height="36rp"\2', s, count=1)
assert n == 1
# Trocar Usuário logo abaixo do campo
rep('<element id="atom(DialogButtonFrame)" layout="flowlayout(0,1,2,2)" sheet="OptionsStyle" padding="rect(0rp, 10rp, 0rp, 0rp)" margin="rect(0rp, 30rp, 0rp, 5rp)">',
    '<element id="atom(DialogButtonFrame)" layout="flowlayout(0,1,2,2)" sheet="OptionsStyle" padding="rect(0rp, 0rp, 0rp, 0rp)" margin="rect(0rp, 0rp, 0rp, 0rp)">')
rep('<element id="atom(Options)" layoutpos="bottom" visible="true" enabled="true" sheet="OptionsStyle" layout="filllayout()" height="96rp">',
    '<element id="atom(Options)" layoutpos="top" visible="true" enabled="true" sheet="OptionsStyle" layout="filllayout()" height="36rp">')
rep('<element id="atom(OptionsButton)" layout="borderlayout()" padding="rect(34rp, 34rp, 34rp, 34rp)">',
    '<element id="atom(OptionsButton)" layout="borderlayout()" padding="rect(0rp, 3rp, 10rp, 0rp)">')
s, n = re.subn(r'[ \t]*<button id="atom\(Accessibility\)" tooltip="true" layoutpos="left"/>\n', '', s, count=1)
assert n == 1
s, n = re.subn(r'([ \t]*)(<button id="atom\(ShowPLAP\)")', r'\1<button id="atom(Accessibility)" tooltip="true"/>\n\1\2', s, count=1)
assert n == 1

# botões genéricos (Trocar Usuário, OK...): pílula de vidro de 22 de altura
rep('<button minsize="size(93rp,28rp)" padding="rect(10rp, 0rp, 10rp, 2rp)" borderthickness="rect(4rp, 3rp, 4rp, 3rp)" background="resbmp(12263,7,-1,0,0,1,1)" bordercolor="gray" borderstyle="raised"/>',
    '<button minsize="size(84rp,22rp)" padding="rect(0rp, 0rp, 0rp, 1rp)" borderthickness="rect(11rp, 3rp, 11rp, 3rp)" background="resbmp(12263,7,-1,0,0,1,1)"/>')


def icone(ident, glifo, tam):
    # só o símbolo; ao passar o mouse aparece um círculo de vidro
    return ('''			<if id="atom(%s)">
				<button width="%drp" height="30rp" padding="rect(0,0,0,0)" margin="rect(2rp,0rp,2rp,0rp)" content="resbmp(%d,2,-1,0,0,0,1)" contentalign="middlecenter" borderthickness="rect(0,0,0,0)" background="argb(0,0,0,0)"/>
				<if keyfocused="true">
					<button background="resbmp(13004,7,-1,0,0,1,1)"/>
				</if>
				<if mousefocused="true">
					<button background="resbmp(13002,7,-1,0,0,1,1)"/>
				</if>
				<if pressed="true">
					<button background="resbmp(13003,7,-1,0,0,1,1)"/>
				</if>
			</if>
''' % (ident, tam, glifo))


# (depois, à mão nos authui*.xml: ShutdownOptions virou um espaço vazio de 22rp, sem desenho nem destaque — no Mac
#  não há a setinha; o próprio botão de energia abre o menu Repouso/Reiniciar/Desligar. O espaço fica para os
#  ícones não andarem: o "Brasileiro ⌨" é desenhado pelo sistema num ponto fixo)
for ident, glifo, tam in (('Accessibility', 12213, 30), ('Shutdown', 12215, 30), ('ShutdownOptions', 12217, 22)):
    s, n = re.subn(r'\t\t\t<if id="atom\(%s\)">.*?\n\t\t\t</if>\n' % ident, lambda m: icone(ident, glifo, tam), s, count=1, flags=re.S)
    assert n == 1, ident
rep('''			<if id="atom(ShutdownFrame)">
				<element margin="rect(6rp, 0rp, 6rp, 0rp)"/>''', '''			<if id="atom(ShutdownFrame)">
				<element margin="rect(0rp, 0rp, 0rp, 0rp)"/>''')

# fundo de reserva (quando não há imagem): o azul do Sequoia
rep('<MainFrame background="gradient(rgb(0,132,217), rgb(0,36,58), 1)"', '<MainFrame background="gradient(rgb(40,48,140), rgb(16,20,70), 1)"')

# foto redonda pequena
rep('<element height="0rp" width="80rp"/>', '<element height="0rp" width="40rp"/>')
rep('<UserTile resid="UserTileTemplate" margin="rect(0rp,10rp,0rp,10rp)"', '<UserTile resid="UserTileTemplate" margin="rect(0rp,0rp,0rp,0rp)"')
rep('<ZoomableElement width="190rp" height="190rp"/>', '<ZoomableElement width="53rp" height="53rp" margin="rect(0rp,0rp,0rp,8rp)"/>')
# na lista (sem zoom) a foto é maior, como no Mac (72 em 1080p); o usuário aberto continua com 53
rep('<ZoomableElement width="80rp" height="80rp"/>', '<ZoomableElement width="72rp" height="72rp"/>')
rep('<ZoomableElement padding="rect(32rp, 32rp, 32rp, 32rp)"/>', '<ZoomableElement padding="rect(0rp, 0rp, 0rp, 0rp)"/>')
rep('<ZoomableElement padding="rect(16rp, 16rp, 16rp, 16rp)"/>', '<ZoomableElement padding="rect(0rp, 0rp, 0rp, 0rp)"/>')
rep('<ZoomableElement width="190rp" height="190rp" borderthickness="rect(1rp, 1rp, 1rp, 1rp)" background="resbmp(12223,7,-1,0,0,1,1)"/>',
    '<ZoomableElement width="53rp" height="53rp" borderthickness="rect(0rp, 0rp, 0rp, 0rp)" background="resbmp(12223,7,-1,0,0,1,1)"/>')
rep('<ZoomableElement width="80rp" height="80rp" borderthickness="rect(1rp, 1rp, 1rp, 1rp)" background="resbmp(12222,7,-1,0,0,1,1)"/>',
    '<ZoomableElement width="72rp" height="72rp" borderthickness="rect(0rp, 0rp, 0rp, 0rp)" background="resbmp(12222,7,-1,0,0,1,1)"/>')
# foto do usuário aberto: quem desenha é a camada estilo Mac (a do DirectUI some); na lista ela aparece
rep('<ZoomableElement width="126rp" height="126rp"/>', '<ZoomableElement width="0rp" height="0rp"/>')
rep('<ZoomableElement width="48rp" height="48rp" accessible="true"', '<ZoomableElement width="72rp" height="72rp" accessible="true"')
# (lista de usuários: o código sobe os blocos acima da barra de baixo — UserList::MacListMode)
rep('<if TileZoomed="false">\n\t\t\t\t<UserTile height="123rp"/>', '<if TileZoomed="false">\n\t\t\t\t<UserTile height="120rp"/>')

rep('<element layoutpos="left" width="0rp" height="sysmetric(50)"/>', '<element layoutpos="left" width="0rp" height="0rp"/>')
rep('<Viewer layoutpos="nineclient" margin="rect(0rp,  0rp, 12rp,  0rp)"/>', '<Viewer layoutpos="nineclient" margin="rect(0rp, 0rp, 0rp, 0rp)"/>')
rep('''\t\t\t<Scrollbar padding="rect(0, 0, 0, 0)"/>
\t\t\t<if visible="false">
\t\t\t\t<Scrollbar layoutpos="none"/>
\t\t\t\t<RepeatButton accessible="false"/>
\t\t\t\t<Thumb accessible="false"/>
\t\t\t</if>
\t\t\t<if vertical="true">
\t\t\t\t<ScrollBar layoutpos="nineright"/>
\t\t\t</if>''',
    '''\t\t\t<Scrollbar padding="rect(0, 0, 0, 0)" layoutpos="none"/>
\t\t\t<if visible="false">
\t\t\t\t<Scrollbar layoutpos="none"/>
\t\t\t\t<RepeatButton accessible="false"/>
\t\t\t\t<Thumb accessible="false"/>
\t\t\t</if>''')

# campo de senha em pílula de 120 x 22 (o miolo é o EDIT nativo, pintado de vidro pelo código)
rep('<RestrictedEdit width="225rp" height="25rp" font="resstr(11800)" shadowintensity="75" margin="rect(0rp, 3rp, 0rp, 3rp)" padding="rect(0rp, 1rp, 0rp, 0rp)" borderthickness="rect(4, 4, 4, 4)" bordercolor="gray"',
    '<RestrictedEdit width="176rp" height="30rp" font="resstr(11800)" shadowintensity="0" margin="rect(0rp, 0rp, 0rp, 0rp)" padding="rect(0rp, 0rp, 0rp, 0rp)" borderthickness="rect(0, 0, 0, 0)" bordercolor="white"')
# a pílula é desenhada no fundo pelo código: o elemento não pinta nada
s = s.replace('background="resbmp(11003, 7,-1,0,0,1,1)"', 'background="argb(0,0,0,0)"')
rep('<RestrictedEdit background="resbmp(11002, 7,-1,0,0,1,1)" bordercolor="windowtext"/>', '<RestrictedEdit background="argb(0,0,0,0)"/>')
rep('<RestrictedEdit background="resbmp(11001, 7,-1,0,0,1,1)" bordercolor="windowtext"/>', '<RestrictedEdit background="argb(0,0,0,0)"/>')
rep('<RestrictedEdit background="resbmp(11000, 7,-1,0,0,1,1)"/>', '<RestrictedEdit background="argb(0,0,0,0)"/>')
rep('<DUIComboBox width="225rp" height="24rp"', '<DUIComboBox width="176rp" height="26rp"')

# seta de enviar: círculo pequeno ao lado do campo
rep('<element id="atom(ForceCenter)" width="34rp" height="30rp" layoutpos="None"/>', '<element id="atom(ForceCenter)" width="0rp" height="30rp" layoutpos="None"/>')
rep('<Button id="atom(Submit)" width="30rp" height="30rp"', '<Button id="atom(Submit)" width="0rp" height="0rp"')
rep('<Button background="resbmp(12288,7,-1,0,0,1,1)" margin="rect(4rp, 0rp, 0rp, 0rp)" visible="false" enabled="false" borderthickness="rect(1rp, 1rp, 1rp, 1rp)" bordercolor="gray" borderstyle="raised"/>',
    '<Button background="argb(0,0,0,0)" margin="rect(0rp, 0rp, 0rp, 0rp)" width="0rp" height="0rp" visible="false" enabled="false" borderthickness="rect(0rp, 0rp, 0rp, 0rp)"/>')
s = re.sub(r'(<Button background="resbmp\(122(?:86|87),7,-1,0,0,1,1\)") bordercolor="windowtext" borderstyle="(?:solid|sunken)"/>', r'\1/>', s)

# Ctrl+Alt+Del: pílulas de vidro com o texto centralizado
rep('<button layoutpos="top" contentalign="bottomleft" content="resbmp(12227,2,-1,0,0,1,1)" padding="rect(6,5,11,5)" accessible="true" accrole="43" minsize="size(190rp,26rp)" bordercolor="gray" borderstyle="raised"/>',
    '<button layoutpos="top" contentalign="middlecenter" background="resbmp(12263,7,-1,0,0,1,1)" borderthickness="rect(11,3,11,3)" padding="rect(0,1,0,1)" accessible="true" accrole="43" minsize="size(220rp,26rp)"/>')
rep('<element font="resstr(11802)" shadowintensity="75" contentalign="middleleft" padding="rect(20rp,0rp,0rp,1rp)" background="argb(0,0,0,0)"/>',
    '<element font="resstr(11803)" shadowintensity="30" contentalign="middlecenter" padding="rect(0rp,0rp,0rp,1rp)" background="argb(0,0,0,0)"/>')
for a, b in (('12224', '12228'), ('12225', '12229'), ('12226', '12230')):
    s, n = re.subn(r'<button content="resbmp\(%s,2,-1,0,0,1,1\)" background="resbmp\(%s,7,-1,0,0,1,1\)"[^/]*/>' % (a, b),
                   '<button background="resbmp(%s,7,-1,0,0,1,1)"/>' % b, s, count=1)
    assert n == 1, a
s = s.replace('layoutpos="none" layout="flowlayout()" margin="rect(0rp, 0rp, 0rp, 6rp)" class="SecurityCommandLink"',
              'layoutpos="none" layout="flowlayout(0,2,2,2)" margin="rect(0rp, 0rp, 0rp, 8rp)" class="SecurityCommandLink"')

# Trocar Usuário: só texto, discreto (o Mac não tem botão ali)
s = s.replace('''			<if id="atom(Accessibility)">''', '''			<if id="atom(SwitchUser)">
				<button background="argb(0,0,0,0)" borderthickness="rect(0,0,0,0)" minsize="size(0rp,18rp)" font="10;normal;shadow;SF Pro Text" foreground="argb(210,255,255,255)"/>
				<if mousefocused="true">
					<button foreground="white" fontstyle="underline"/>
				</if>
			</if>
			<if id="atom(Accessibility)">''', 1)

# nome do DirectUI invisível: a camada estilo Mac desenha nome e foto
s, n = re.subn(r'(<if class="LargeText">\s*<ZoomableElement) font=', r'\1 height="0rp" foreground="argb(0,0,0,0)" font=', s, count=1)
assert n == 1
s, n = re.subn(r'(<if class="LargeText">.*?<if ElementZoomed="true">\s*<ZoomableElement) cursor="arrow"', r'\1 height="0rp" foreground="argb(0,0,0,0)" cursor="arrow"', s, count=1, flags=re.S)
assert n == 1

s = s.replace('<ZoomableElement foreground="argb(0,0,0,0)" font="resstr(11800)" shadowintensity="30"', '<ZoomableElement foreground="argb(0,0,0,0)" font="resstr(11800)" shadowintensity="0"')
s = s.replace('<ZoomableElement foreground="argb(0,0,0,0)" cursor="arrow" font="resstr(11804)" shadowintensity="30"', '<ZoomableElement foreground="argb(0,0,0,0)" cursor="arrow" font="resstr(11804)" shadowintensity="0"')

# "Switch User" e links (esqueci o PIN) do DirectUI fora da tela: a camada estilo Mac desenha o que precisa
s, n = re.subn(r'<button id="atom\(SwitchUser\)" content="resstr\(12123\)" accname="resstr\(12140\)" class="GenericButton" visible="false" shortcut="auto"/>',
               '<button id="atom(SwitchUser)" content="resstr(12123)" accname="resstr(12140)" class="GenericButton" visible="false" shortcut="auto" layoutpos="none" width="0rp" height="0rp"/>', s, count=1)
assert n == 1
s, n = re.subn(r'(<if class="Link">\s*<button) ', r'\1 height="0rp" width="0rp" foreground="argb(0,0,0,0)" ', s, count=1)
assert n == 1

# estilo Mac: sem o "Locked" (texto pequeno embaixo do nome) no usuário aberto. Na lista de usuários (depois de
# "Trocar Usuário") o texto pequeno é o NOME de cada um: fica branco, embaixo da foto
s, n = re.subn(r'(<if class="SmallText">\s*<ZoomableElement) font="resstr\(11800\)"', r'\1 foreground="white" font="resstr(11800)"', s, count=1)
assert n == 1
s, n = re.subn(r'(<if class="SmallText">.*?<if ElementZoomed="true">\s*<ZoomableElement) cursor="arrow"', r'\1 height="0rp" foreground="argb(0,0,0,0)" cursor="arrow"', s, count=1, flags=re.S)
assert n == 1

# sem bordas desenhadas por cima das pílulas
s = re.sub(r'(<button background="resbmp\(122(?:59|60|61|62),7,-1,0,0,1,1\)") bordercolor="windowtext" borderstyle="(?:solid|sunken)"/>', r'\1/>', s)
s = s.replace('shadowintensity="75"', 'shadowintensity="30"')  # sombra do DirectUI mais leve

# textos escondidos (nome e "Locked", desenhados pela camada) sem sombra do DirectUI
s = re.sub(r'(foreground="argb\(0,0,0,0\)"[^>]*?)shadowintensity="\d+"', r'\1shadowintensity="0"', s)

s = s.replace('\n', '\r\n')
for nome in ('authui.xml', 'authui2.xml', 'authui3.xml'):
    with open(os.path.join(RAIZ, 'resources', nome), 'w', encoding='utf-8', newline='') as f:
        f.write(s)
print('ok')
