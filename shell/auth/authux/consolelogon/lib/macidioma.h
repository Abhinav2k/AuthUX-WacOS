#pragma once
// estilo Mac: textos da tela de bloqueio/logon no idioma de exibição do Windows (o mesmo das mensagens do próprio
// Windows nesta tela). Os 13 idiomas do WacOS: português, inglês, alemão, espanhol, francês, italiano, japonês,
// coreano, polonês, russo, turco, vietnamita e chinês (simplificado). Outro idioma: inglês.
// Só depende do Windows: usado pelo AuthUX e pelo teste mac\teste_fundo.cpp.
#include <windows.h>
#include <shlwapi.h>
#include <cwchar>

enum MacTexto
{
	MT_DigitePin, MT_DigiteSenha, MT_EsqueciPin, MT_MuitasTentativas,
	MT_Repouso, MT_Hibernar, MT_Reiniciar, MT_Desligar, MT_AtualizarReiniciar, MT_AtualizarDesligar,
	MT_Cancelar, MT_OutrasPessoas, MT_PerderReiniciar, MT_PerderDesligar,
	MT_BloquearTela, MT_TrocarUsuario, MT_EncerrarSessao, MT_AlterarSenha, MT_ForcarEncerrarApps, MT_ForcarEncerrar,
	MT_Bloqueado, MT_Conectado, MT_Desconectado, MT_SegurancaWindows, MT_Usuario,
	MT_Total
};

enum MacLingua { ML_pt, ML_en, ML_de, ML_es, ML_fr, ML_it, ML_ja, ML_ko, ML_pl, ML_ru, ML_tr, ML_vi, ML_zh, ML_Total };

// idioma de exibição desta tela (no LogonUI é o da tela de boas-vindas). O valor HKLM\SOFTWARE\AuthUX\Idioma
// (REG_SZ, ex.: "de") força um dos 13; serve para testes e para quem quiser a tela num idioma diferente do Windows.
inline MacLingua MacIdioma()
{
	static int s = -1;
	if (s >= 0)
		return (MacLingua)s;
	LANGID id = GetUserDefaultUILanguage();
	wchar_t forca[8] = L"";
	DWORD cb = sizeof(forca);
	if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\AuthUX", L"Idioma", RRF_RT_REG_SZ, nullptr, forca, &cb) == ERROR_SUCCESS)
	{
		static const wchar_t* cod[ML_Total] = { L"pt", L"en", L"de", L"es", L"fr", L"it", L"ja", L"ko", L"pl", L"ru", L"tr", L"vi", L"zh" };
		for (int i = 0; i < ML_Total; ++i)
			if (_wcsicmp(forca, cod[i]) == 0)
				return (MacLingua)(s = i);
	}
	switch (PRIMARYLANGID(id))
	{
	case LANG_PORTUGUESE: s = ML_pt; break;
	case LANG_GERMAN: s = ML_de; break;
	case LANG_SPANISH: s = ML_es; break;
	case LANG_FRENCH: s = ML_fr; break;
	case LANG_ITALIAN: s = ML_it; break;
	case LANG_JAPANESE: s = ML_ja; break;
	case LANG_KOREAN: s = ML_ko; break;
	case LANG_POLISH: s = ML_pl; break;
	case LANG_RUSSIAN: s = ML_ru; break;
	case LANG_TURKISH: s = ML_tr; break;
	case LANG_VIETNAMESE: s = ML_vi; break;
	case LANG_CHINESE: s = ML_zh; break;
	default: s = ML_en; break;
	}
	return (MacLingua)s;
}

// nome do idioma para o DirectWrite (escolhe a fonte certa para japonês/chinês/coreano quando falta o glifo)
inline const wchar_t* MacIdiomaLocale()
{
	static const wchar_t* nomes[ML_Total] = { L"pt-br", L"en-us", L"de-de", L"es-es", L"fr-fr", L"it-it", L"ja-jp",
		L"ko-kr", L"pl-pl", L"ru-ru", L"tr-tr", L"vi-vn", L"zh-cn" };
	return nomes[MacIdioma()];
}

inline const wchar_t* MacTxt(MacTexto t)
{
	// ordem das colunas = MacLingua. Nomes como no macOS de cada idioma; Repouso/Hibernar como no Windows.
	static const wchar_t* const k[MT_Total][ML_Total] = {
		// MT_DigitePin
		{ L"Digite o PIN", L"Enter PIN", L"PIN eingeben", L"Introduce el PIN", L"Saisir le code PIN", L"Inserisci il PIN",
		  L"PINを入力", L"PIN 입력", L"Wprowadź PIN", L"Введите PIN-код", L"PIN'i girin", L"Nhập mã PIN", L"输入 PIN" },
		// MT_DigiteSenha
		{ L"Digite a Senha", L"Enter Password", L"Passwort eingeben", L"Introduce la contraseña", L"Saisir le mot de passe",
		  L"Inserisci la password", L"パスワードを入力", L"암호 입력", L"Wprowadź hasło", L"Введите пароль", L"Parolayı girin",
		  L"Nhập mật khẩu", L"输入密码" },
		// MT_EsqueciPin
		{ L"Esqueci o PIN", L"I forgot my PIN", L"PIN vergessen", L"He olvidado mi PIN", L"J’ai oublié mon code PIN",
		  L"Ho dimenticato il PIN", L"PINを忘れた場合", L"PIN을 잊어버렸습니다", L"Nie pamiętam kodu PIN", L"Я не помню PIN-код",
		  L"PIN'imi unuttum", L"Tôi quên mã PIN", L"我忘记了 PIN" },
		// MT_MuitasTentativas
		{ L"Muitas tentativas. Aguarde para tentar de novo.", L"Too many attempts. Wait to try again.",
		  L"Zu viele Versuche. Warte, bevor du es erneut versuchst.", L"Demasiados intentos. Espera para volver a intentarlo.",
		  L"Trop de tentatives. Patientez avant de réessayer.", L"Troppi tentativi. Attendi prima di riprovare.",
		  L"試行回数が多すぎます。しばらくしてから再試行してください。", L"시도 횟수가 너무 많습니다. 잠시 후 다시 시도하십시오.",
		  L"Zbyt wiele prób. Zaczekaj, aby spróbować ponownie.", L"Слишком много попыток. Подождите и повторите.",
		  L"Çok fazla deneme. Tekrar denemek için bekleyin.", L"Quá nhiều lần thử. Hãy đợi để thử lại.",
		  L"尝试次数过多。请稍后再试。" },
		// MT_Repouso
		{ L"Repouso", L"Sleep", L"Energie sparen", L"Suspender", L"Mettre en veille", L"Sospendi", L"スリープ", L"잠자기",
		  L"Uśpij", L"Спящий режим", L"Uyku", L"Ngủ", L"睡眠" },
		// MT_Hibernar
		{ L"Hibernar", L"Hibernate", L"Ruhezustand", L"Hibernar", L"Mettre en veille prolongée", L"Iberna", L"休止状態",
		  L"최대 절전", L"Hibernuj", L"Гибернация", L"Hazırda beklet", L"Ngủ đông", L"休眠" },
		// MT_Reiniciar
		{ L"Reiniciar", L"Restart", L"Neustart", L"Reiniciar", L"Redémarrer", L"Riavvia", L"再起動", L"재시동",
		  L"Uruchom ponownie", L"Перезагрузить", L"Yeniden Başlat", L"Khởi động lại", L"重新启动" },
		// MT_Desligar
		{ L"Desligar", L"Shut Down", L"Ausschalten", L"Apagar", L"Éteindre", L"Spegni", L"システム終了", L"시스템 종료",
		  L"Wyłącz", L"Выключить", L"Kapat", L"Tắt máy", L"关机" },
		// MT_AtualizarReiniciar
		{ L"Atualizar e Reiniciar", L"Update and Restart", L"Aktualisieren und neu starten", L"Actualizar y reiniciar",
		  L"Mettre à jour et redémarrer", L"Aggiorna e riavvia", L"アップデートして再起動", L"업데이트 후 재시동",
		  L"Zaktualizuj i uruchom ponownie", L"Обновить и перезагрузить", L"Güncelle ve Yeniden Başlat",
		  L"Cập nhật và khởi động lại", L"更新并重新启动" },
		// MT_AtualizarDesligar
		{ L"Atualizar e Desligar", L"Update and Shut Down", L"Aktualisieren und ausschalten", L"Actualizar y apagar",
		  L"Mettre à jour et éteindre", L"Aggiorna e spegni", L"アップデートしてシステム終了", L"업데이트 후 시스템 종료",
		  L"Zaktualizuj i wyłącz", L"Обновить и выключить", L"Güncelle ve Kapat", L"Cập nhật và tắt máy", L"更新并关机" },
		// MT_Cancelar
		{ L"Cancelar", L"Cancel", L"Abbrechen", L"Cancelar", L"Annuler", L"Annulla", L"キャンセル", L"취소", L"Anuluj",
		  L"Отменить", L"Vazgeç", L"Hủy", L"取消" },
		// MT_OutrasPessoas
		{ L"Outras pessoas estão conectadas a este computador", L"Other people are logged on to this computer",
		  L"Andere Personen sind an diesem Computer angemeldet", L"Hay otras personas conectadas a este ordenador",
		  L"D’autres personnes sont connectées à cet ordinateur", L"Altre persone hanno eseguito l’accesso a questo computer",
		  L"ほかのユーザがこのコンピュータにログインしています", L"다른 사용자가 이 컴퓨터에 로그인되어 있습니다",
		  L"Inne osoby są zalogowane na tym komputerze", L"На этом компьютере работают другие пользователи",
		  L"Bu bilgisayarda oturum açmış başka kişiler var", L"Có người khác đang đăng nhập vào máy tính này",
		  L"其他用户已登录到这台电脑" },
		// MT_PerderReiniciar
		{ L"Se você reiniciar agora, elas podem perder trabalhos não salvos.", L"Restarting now could cause them to lose unsaved work.",
		  L"Wenn du jetzt neu startest, verlieren sie möglicherweise nicht gesicherte Arbeit.",
		  L"Si reinicias ahora, podrían perder el trabajo no guardado.",
		  L"Si vous redémarrez maintenant, elles risquent de perdre leur travail non enregistré.",
		  L"Se riavvii ora, potrebbero perdere il lavoro non salvato.",
		  L"今すぐ再起動すると、保存されていない作業が失われる可能性があります。",
		  L"지금 재시동하면 저장하지 않은 작업이 손실될 수 있습니다.",
		  L"Ponowne uruchomienie teraz może spowodować utratę niezapisanej pracy.",
		  L"При перезагрузке сейчас они могут потерять несохраненные данные.",
		  L"Şimdi yeniden başlatırsanız kaydedilmemiş çalışmalarını kaybedebilirler.",
		  L"Nếu khởi động lại bây giờ, họ có thể mất công việc chưa lưu.",
		  L"现在重新启动可能会导致他们丢失未保存的工作。" },
		// MT_PerderDesligar
		{ L"Se você desligar agora, elas podem perder trabalhos não salvos.", L"Shutting down now could cause them to lose unsaved work.",
		  L"Wenn du jetzt ausschaltest, verlieren sie möglicherweise nicht gesicherte Arbeit.",
		  L"Si apagas ahora, podrían perder el trabajo no guardado.",
		  L"Si vous éteignez maintenant, elles risquent de perdre leur travail non enregistré.",
		  L"Se spegni ora, potrebbero perdere il lavoro non salvato.",
		  L"今すぐシステム終了すると、保存されていない作業が失われる可能性があります。",
		  L"지금 시스템을 종료하면 저장하지 않은 작업이 손실될 수 있습니다.",
		  L"Wyłączenie teraz może spowodować utratę niezapisanej pracy.",
		  L"При выключении сейчас они могут потерять несохраненные данные.",
		  L"Şimdi kapatırsanız kaydedilmemiş çalışmalarını kaybedebilirler.",
		  L"Nếu tắt máy bây giờ, họ có thể mất công việc chưa lưu.",
		  L"现在关机可能会导致他们丢失未保存的工作。" },
		// MT_BloquearTela
		{ L"Bloquear Tela", L"Lock Screen", L"Bildschirm sperren", L"Bloquear pantalla", L"Verrouiller l’écran",
		  L"Blocca schermo", L"画面をロック", L"화면 잠금", L"Zablokuj ekran", L"Заблокировать экран", L"Ekranı Kilitle",
		  L"Khóa màn hình", L"锁定屏幕" },
		// MT_TrocarUsuario
		{ L"Trocar de Usuário", L"Switch User", L"Benutzer wechseln", L"Cambiar de usuario", L"Changer d’utilisateur",
		  L"Cambia utente", L"ユーザを切り替える", L"사용자 전환", L"Przełącz użytkownika", L"Сменить пользователя",
		  L"Kullanıcı Değiştir", L"Chuyển người dùng", L"切换用户" },
		// MT_EncerrarSessao
		{ L"Encerrar Sessão", L"Log Out", L"Abmelden", L"Cerrar sesión", L"Fermer la session", L"Termina sessione",
		  L"ログアウト", L"로그아웃", L"Wyloguj", L"Завершить сеанс", L"Oturumu Kapat", L"Đăng xuất", L"退出登录" },
		// MT_AlterarSenha
		{ L"Alterar Senha", L"Change Password", L"Passwort ändern", L"Cambiar contraseña", L"Modifier le mot de passe",
		  L"Modifica password", L"パスワードを変更", L"암호 변경", L"Zmień hasło", L"Изменить пароль", L"Parolayı Değiştir",
		  L"Đổi mật khẩu", L"更改密码" },
		// MT_ForcarEncerrarApps
		{ L"Forçar Encerrar Aplicativos…", L"Force Quit Applications…", L"Apps sofort beenden …", L"Forzar salida de aplicaciones…",
		  L"Forcer à quitter des apps…", L"Uscita forzata applicazioni…", L"アプリケーションを強制終了…", L"응용 프로그램 강제 종료…",
		  L"Wymuś zakończenie aplikacji…", L"Принудительно завершить программы…", L"Uygulamalardan Zorla Çık…",
		  L"Buộc thoát ứng dụng…", L"强制退出应用程序…" },
		// MT_ForcarEncerrar
		{ L"Forçar Encerrar", L"Force Quit", L"Sofort beenden", L"Forzar salida", L"Forcer à quitter", L"Uscita forzata",
		  L"強制終了", L"강제 종료", L"Wymuś koniec", L"Завершить", L"Zorla Çık", L"Buộc thoát", L"强制退出" },
		// MT_Bloqueado
		{ L"Bloqueado", L"Locked", L"Gesperrt", L"Bloqueado", L"Verrouillé", L"Bloccato", L"ロック中", L"잠김",
		  L"Zablokowany", L"Заблокировано", L"Kilitli", L"Đã khóa", L"已锁定" },
		// MT_Conectado
		{ L"Conectado", L"Signed in", L"Angemeldet", L"Conectado", L"Connecté", L"Connesso", L"サインイン済み", L"로그인됨",
		  L"Zalogowany", L"Выполнен вход", L"Oturum açık", L"Đã đăng nhập", L"已登录" },
		// MT_Desconectado
		{ L"Desconectado", L"Disconnected", L"Getrennt", L"Desconectado", L"Déconnecté", L"Disconnesso", L"切断",
		  L"연결 끊김", L"Rozłączony", L"Отключено", L"Bağlantı kesildi", L"Đã ngắt kết nối", L"已断开连接" },
		// MT_SegurancaWindows (título das mensagens de erro)
		{ L"Segurança do Windows", L"Windows Security", L"Windows-Sicherheit", L"Seguridad de Windows", L"Sécurité Windows",
		  L"Sicurezza di Windows", L"Windows セキュリティ", L"Windows 보안", L"Zabezpieczenia Windows", L"Безопасность Windows",
		  L"Windows Güvenliği", L"Bảo mật Windows", L"Windows 安全中心" },
		// MT_Usuario (credencial sem nome)
		{ L"Usuário", L"User", L"Benutzer", L"Usuario", L"Utilisateur", L"Utente", L"ユーザ", L"사용자", L"Użytkownik",
		  L"Пользователь", L"Kullanıcı", L"Người dùng", L"用户" },
	};
	return k[t][MacIdioma()];
}

// a mensagem do Windows diz "PIN incorreto"? O provedor do PIN só devolve o texto, no idioma de exibição;
// procura "PIN" e a palavra "incorreto" de cada idioma (em minúsculas, inclusive acentos e cirílico)
inline bool MacMsgPinErrado(const wchar_t* msg)
{
	wchar_t m[512];
	wcsncpy_s(m, msg, _TRUNCATE);
	CharLowerBuffW(m, (DWORD)wcslen(m));
	if (!wcsstr(m, L"pin"))
		return false;
	static const wchar_t* errado[] = { L"incorret", L"incorrect", L"falsch", L"ungültig", L"non è corrett", L"errat",
		L"nieprawidłow", L"неправильн", L"неверн", L"yanlış", L"hatalı", L"không đúng", L"không chính xác",
		L"正しくありません", L"間違", L"올바르지", L"잘못", L"不正确", L"错误" };
	for (auto e : errado)
		if (wcsstr(m, e))
			return true;
	return false;
}

// o status do Windows diz "credenciais inválidas, atrasando a próxima tentativa"? (radicais de "atrasar/aguardar")
inline bool MacMsgAtrasando(const wchar_t* m)
{
	static const wchar_t* k[] = { L"delay", L"atras", L"aguard", L"verzöger", L"retard", L"retras", L"ritard",
		L"opóźn", L"задерж", L"gecik", L"trì hoãn", L"遅延", L"지연", L"延迟" };
	for (auto e : k)
		if (StrStrIW(m, e))
			return true;
	return false;
}
